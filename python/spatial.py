"""Read-only LAS/LAZ access. Each run has a sparse 3-D grid of contiguous source records."""

from pathlib import Path
import sys, os, json, time, shutil, zlib

sys.path.insert(0, str(Path(__file__).resolve().parent))
import numpy as np
import laspy
from formats import record

node = np.dtype(
    [
        ("start", "<u8"),
        ("size", "<u4"),
        ("low", "<f8", 3),
        ("high", "<f8", 3),
        ("crc", "<u4"),
    ]
)
packed = np.dtype(
    [("xyz", "<i4", 3), ("id", "<u8"), ("rgb", "<u2", 3), ("i", "<u2"), ("c", "u1")]
)


def identity(p):
    s = p.stat()
    return [str(p.resolve()), s.st_size, s.st_mtime_ns, 3]


def open_index(p, folder):
    meta = json.loads((folder / "grid.json").read_text("utf8"))
    if (
        meta["identity"] != identity(p)
        or (folder / "cells.bin").stat().st_size != meta["count"] * packed.itemsize
    ):
        raise ValueError("点云或缓存已变化")
    if (folder / "nodes.bin").stat().st_size > 256 * 1024**2:
        raise ValueError("节点表超限")
    nodes = np.fromfile(folder / "nodes.bin", node)
    if (
        not len(nodes)
        or nodes["size"].sum() != meta["count"]
        or zlib.crc32(nodes) != meta["crc"]
    ):
        raise ValueError("节点表损坏")
    return meta, nodes


def build(p, folder, force=False, transform=None):
    from crs import replay
    operation = replay(transform)
    folder.mkdir(exist_ok=True, parents=True)
    if not force:
        try:
            cached = open_index(p, folder)[0]
            if cached.get("operation") == transform:
                return dict(cached, hit=True)
        except (OSError, ValueError, KeyError):
            pass
    stamp = identity(p)
    t = time.perf_counter()
    with laspy.open(p, read_evlrs=False) as f:
        h = f.header
        if (
            shutil.disk_usage(folder).free
            < packed.itemsize * h.point_count + 256 * 1024**2
        ):
            raise ValueError("索引磁盘空间不足")
        meta = dict(
            operation=transform,
            identity=stamp,
            scale=h.scales.tolist(),
            offset=h.offsets.tolist(),
            count=h.point_count,
            rgb="red" in h.point_format.dimension_names,
            shift=0,
        )
        step = np.maximum((h.maxs - h.mins) / [64, 64, 16], h.scales)
        start = 0
        crc = 0
        with (folder / "cells.part").open("wb") as raw, (folder / "nodes.part").open(
            "wb"
        ) as idx:
            for chunk in f.chunk_iterator(1000000):
                a = chunk.array
                buf = np.empty(len(a), packed)
                buf["id"] = np.arange(start, start + len(a))
                keys = np.zeros(len(a), "i4")
                for j, k in enumerate("XYZ"):
                    buf["xyz"][:, j] = a[k]
                    axis = (a[k] * h.scales[j] + h.offsets[j] - h.mins[j]) / step[j]
                    keys = keys * [64, 64, 16][j] + np.clip(
                        axis.astype("i4"), 0, [63, 63, 15][j]
                    )
                buf["i"] = a["intensity"]
                buf["c"] = (
                    a["classification"]
                    if "classification" in a.dtype.names
                    else a["raw_classification"] & 31
                )
                if meta["rgb"]:
                    for j, k in enumerate(("red", "green", "blue")):
                        buf["rgb"][:, j] = a[k]
                    if buf["rgb"].max() > 255:
                        meta["shift"] = 8
                else:
                    buf["rgb"] = 0
                order = keys.argsort(kind="stable")
                keys = keys[order]
                buf = buf[order]
                # Limit individual reads even for coincident points.
                starts = np.union1d(
                    np.r_[0, 1 + np.flatnonzero(np.diff(keys))],
                    np.arange(0, len(a), 32768),
                )
                table = np.empty(len(starts), node)
                table["size"] = np.diff(np.r_[starts, len(a)])
                table["start"] = start + starts
                xyz = buf["xyz"] * h.scales + h.offsets
                if operation:
                    operation.apply(xyz)
                for name, op in [("low", np.minimum), ("high", np.maximum)]:
                    table[name] = op.reduceat(xyz, starts, axis=0)
                table["crc"] = [
                    zlib.crc32(buf[i : i + n]) for i, n in zip(starts, table["size"])
                ]
                crc = zlib.crc32(table, crc)
                table.tofile(idx)
                buf.tofile(raw)
                start += len(a)
                print(int(100 * start / h.point_count), flush=True)
        if not start or start != h.point_count or identity(p) != stamp:
            raise ValueError("源变更或截断")
    meta.update(crc=crc, seconds=time.perf_counter() - t)
    (folder / "grid.part").write_text(json.dumps(meta), encoding="utf8")
    for name in ("cells.bin", "nodes.bin", "grid.json"):
        (folder / (name.split(".")[0] + ".part")).replace(folder / name)
    return meta


def candidates(nodes, opts):
    if "box" in opts:
        low, high = np.array(opts["box"]).reshape(2, 3)
        if np.any(low > high):
            raise ValueError("无效范围")
        return nodes[((nodes["high"] >= low) & (nodes["low"] <= high)).all(1)]
    matrix = np.array(opts["matrix"]).reshape(4, 4)
    mask = np.ones(len(nodes), bool)
    for row in matrix[:3]:
        for side in (1, -1):
            plane = matrix[3] + side * row
            dist = np.full(len(nodes), plane[3])
            for k in range(3):
                dist += (
                    nodes["high" if plane[k] >= 0 else "low"][:, k] - opts["origin"][k]
                ) * plane[k]
            mask &= dist >= -1e-8
    return nodes[mask]


def blocks(folder, meta, nodes):
    with (folder / "cells.bin").open("rb") as f:
        for n in nodes:
            f.seek(int(n["start"]) * packed.itemsize)
            raw = f.read(int(n["size"]) * packed.itemsize)
            if zlib.crc32(raw) != n["crc"]:
                raise ValueError("点块损坏，请重建索引")
            yield np.frombuffer(raw, packed)


def range_query(p, folder, box):
    from crs import replay
    meta, nodes = open_index(p, folder)
    operation = replay(meta.get("operation"))
    for a in blocks(folder, meta, candidates(nodes, dict(box=box))):
        xyz = a["xyz"] * meta["scale"] + meta["offset"]
        if operation:
            operation.apply(xyz)
        keep = np.all((xyz >= box[:3]) & (xyz <= box[3:]), axis=1)
        if keep.any():
            yield a[keep], xyz[keep]


def source_blocks(path):
    with laspy.open(path, read_evlrs=False) as src:
        yield from src.chunk_iterator(200000)


def query(p, folder, opts, out):
    from crs import replay
    meta, nodes = open_index(p, folder)
    operation = replay(meta.get("operation"))
    nodes = candidates(nodes, opts)
    budget = max(1, min(15000000, int(opts["budget"])))
    total = int(nodes["size"].sum())
    exact = bool(opts.get("exact"))
    if total > budget and exact and "box" not in opts:
        return dict(estimated=total, overflow=True)
    if "matrix" in opts:
        matrix = np.array(opts["matrix"]).reshape(4, 4)
    count = 0
    offset = 0
    # Each intersecting leaf is an independent part of a non-overlapping partition.
    # Sample over the concatenation, never draw parent and child simultaneously.
    step = 1 if exact else max(1, math.ceil(total / budget))
    with (out / "raw").open("wb") as target:
        batch = []
        length = 0

        def convert(arrays):
            a = np.concatenate(arrays)
            xyz = a["xyz"] * meta["scale"] + meta["offset"]
            if operation:
                operation.apply(xyz)
            if "box" in opts:
                box = opts["box"]
                keep = ((xyz >= box[:3]) & (xyz <= box[3:])).all(1)
            else:
                clip = (xyz - opts["origin"]) @ matrix[:, :3].T + matrix[:, 3]
                keep = (np.abs(clip[:, :3]) <= clip[:, 3:] + 1e-8).all(1)
            a = a[keep]
            b = np.empty(len(a), record)
            b["xyz"] = xyz[keep]
            b["index"] = a["id"]
            b["rgb"] = a["rgb"] >> meta["shift"]
            b["i"] = a["i"]
            b["c"] = a["c"]
            if count + len(b) <= budget:
                b.tofile(target)
            return len(b)

        for a in blocks(folder, meta, nodes):
            chosen = a[(-offset) % step :: step]
            offset += len(a)
            if len(chosen):
                batch.append(chosen.copy())
                length += len(chosen)
            if length >= 100000:
                count += convert(batch)
                batch = []
                length = 0
        if length:
            count += convert(batch)
    return dict(
        estimated=total,
        visible=count,
        overflow=count > budget,
        step=step,
        exact=step == 1,
        blocks=len(nodes),
    )


import math

if __name__ == "__main__":
    p, folder, out = map(Path, sys.argv[1:4])
    opts = json.loads((out / "request").read_text("utf8"))
    if "datasetOptions" in opts:
        from datasets import spatial_dataset
        result = spatial_dataset(p, folder, opts, out)
    elif opts.get("build"):
        result = build(p, folder, opts.get("force", False), opts.get("operation"))
    else:
        result = query(p, folder, opts, out)
    (out / "result").write_text(json.dumps(result), encoding="utf8")
