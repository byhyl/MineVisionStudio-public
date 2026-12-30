"""Trusted adapter, fixed entry point. IPC uses a private task directory."""

import sys, json, math
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import numpy as np
from formats import record, clouds


def point_preview(path, out, limit):
    import laspy

    with laspy.open(path, read_evlrs=False) as f:
        h = f.header
        n = h.point_count
        if not 0 < n <= 10**11:
            raise ValueError("无效点数")
        dims = list(h.point_format.dimension_names)
        meta = dict(
            provider="laspy",
            kind="点云",
            count=n,
            rgb="red" in dims,
            attributes=dims,
            fields=True,
            classification=True,
            intensity=True,
            scales=h.scales.tolist(),
            offsets=h.offsets.tolist(),
            low=h.mins.tolist(),
            high=h.maxs.tolist(),
        )
        meta.update(lasVersion=str(h.version), pointFormat=h.point_format.id,
                    vlrCount=len(h.vlrs), evlrCount=h.number_of_evlrs)
        if h.number_of_evlrs:
            # Skip COPC hierarchy and waveform payloads. Read only projection EVLRs.
            if not h.start_of_first_evlr or h.number_of_evlrs > 100000:
                raise ValueError("EVLR 头异常")
            from laspy.vlrs.vlrlist import VLRList
            h.evlrs = VLRList()
            size = path.stat().st_size
            with path.open("rb") as stream:
                stream.seek(h.start_of_first_evlr)
                budget = 8 * 1024**2
                for _ in range(h.number_of_evlrs):
                    header = stream.read(60)
                    length = int.from_bytes(header[20:28], "little")
                    end = stream.tell() + length
                    if len(header) != 60 or end > size:
                        raise ValueError("EVLR 截断")
                    if header[2:18].rstrip(b"\0 ") == b"LASF_Projection":
                        budget -= length + 60
                        if budget < 0:
                            raise ValueError("空间参考 EVLR 超限")
                        stream.seek(-60, 1)
                        h.evlrs.extend(VLRList.read_from(stream, 1, extended=True))
                    stream.seek(end)
        crs = h.parse_crs()
        if crs and not crs.equals(h.parse_crs(prefer_wkt=False), ignore_axis_order=True):
            raise ValueError("LAS WKT 与 GeoTIFF Keys 冲突")
        if crs:
            meta.update(crs=crs.to_string(), unit=crs.axis_info[0].unit_name)
        # A dispersed first view for LAS. Ordinary compressed streams start from a bounded prefix.
        if not h.are_points_compressed:
            if path.stat().st_size < h.offset_to_point_data + n * h.point_format.size:
                raise ValueError("LAS 截断")
            # Sequential chunks avoid faulting almost every page of a huge mapping on Windows.
            ids = np.arange(0, n, math.ceil(n / limit), dtype=np.int64)
            dtype = h.point_format.dtype()
            a = np.empty(len(ids), dtype)
            with path.open("rb") as src:
                src.seek(h.offset_to_point_data)
                for offset in range(0, n, 1000000):
                    count = min(1000000, n - offset)
                    chunk = np.fromfile(src, dtype, count)
                    if len(chunk) != count:
                        raise ValueError("LAS 截断")
                    lo, hi = ids.searchsorted([offset, offset + count])
                    a[lo:hi] = chunk[ids[lo:hi] - offset]
                    print(int(95 * (offset + count) / n), flush=True)
        else:
            size = n if n <= 200000 else min(n, limit)
            a = f.read_points(size).array
            if len(a) != size:
                raise ValueError("LAZ 截断")
            ids = np.arange(0, size, math.ceil(size / limit))
            a = a[ids]
            meta["prefix"] = n > size
        raw = np.zeros(len(ids), record)
        raw["index"] = ids
        for j, k in enumerate("XYZ"):
            raw["xyz"][:, j] = a[k] * h.scales[j] + h.offsets[j]
        if meta["rgb"]:
            shift = 8 if max(a[c].max() for c in ("red", "green", "blue")) > 255 else 0
            meta["displayShift"] = shift
            for j, c in enumerate(("red", "green", "blue")):
                raw["rgb"][:, j] = a[c] >> shift
        raw["i"] = a["intensity"]
        raw["c"] = (
            a["classification"]
            if "classification" in a.dtype.names
            else a["raw_classification"] & 31
        )
        raw.tofile(out / "raw")
        # Columns follow the preview ID order. Bound memory independently
        # of how many Extra Bytes dimensions the source advertises.
        samples = laspy.ScaleAwarePointRecord(a, h.point_format, h.scales, h.offsets)
        names = ["return_number", "number_of_returns", "gps_time"]
        excluded = {"X", "Y", "Z", "red", "green", "blue", "intensity", "classification"}
        names += [key for key in dims if key not in excluded and key not in names]
        meta["scalarFields"] = []
        with (out / "scalars").open("wb") as dst:
            for key in names:
                if key not in dims or dst.tell() + len(ids) * 8 > 128 * 1024**2:
                    continue
                column = np.asarray(samples[key])
                if column.ndim != 1 or column.dtype.kind not in "biuf":
                    continue
                if column.dtype.kind in "ui" and column.dtype.itemsize >= 8:
                    continue  # Never round integer identifiers through float64.
                column.astype("<f8", copy=False).tofile(dst)
                meta["scalarFields"].append(key)
        return meta


if __name__ == "__main__":
    path, out = map(Path, sys.argv[1:3])
    limit = int(sys.argv[3])
    options = (
        json.loads((out / "request").read_text("utf8"))
        if (out / "request").exists()
        else {}
    )
    ext = path.suffix.lower()
    if options.get("dataset"):
        from datasets import preview_dataset
        m = preview_dataset(path, out, limit, options)
    elif ext in (".las", ".laz"):
        m = point_preview(path, out, limit)
    elif ext in (
        ".tif",
        ".tiff",
        ".img",
        ".asc",
        ".vrt",
        ".png",
        ".bmp",
        ".jpg",
        ".jpeg",
    ):
        from raster import preview

        m = preview(path, out, options)
    else:
        m = clouds(path, out, limit, options)
    if m.get("crs") or options.get("crs") or options.get("targetCRS"):
        from crs import apply_crs
        apply_crs(m, out, options)
    (out / "meta").write_text(json.dumps(m, allow_nan=False), encoding="utf8")
