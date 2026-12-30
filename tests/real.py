"""Real-data integration harness. Pass paths explicitly. Never write next to inputs."""

from pathlib import Path
import time, sys, json, os

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "python"))
import spatial
from raster import dataset, describe, window, original, preview
import laspy, numpy as np, rasterio

output = Path(sys.argv[1])
output.mkdir(parents=True, exist_ok=True)
rng = np.random.default_rng(51)
report = {}
for path in map(Path, sys.argv[2:]):
    stat = path.stat()
    r = report[path.name] = dict(bytes=stat.st_size)
    if path.suffix.lower() in (".las", ".laz"):
        folder = output / path.stem
        start = time.perf_counter()
        info = spatial.build(path, folder)
        r["openOrBuild"] = time.perf_counter() - start
        r["initialBuild"] = info["seconds"]
        start = time.perf_counter()
        spatial.open_index(path, folder)
        r["reuse"] = time.perf_counter() - start
        with laspy.open(path) as src:
            h = src.header
            r["points"] = h.point_count
            r["scales"] = h.scales.tolist()
            r["offsets"] = h.offsets.tolist()
            r["crs"] = str(h.parse_crs())
            rgb = "red" in h.point_format.dimension_names
            r["checkedFields"] = ["id", "x", "y", "z", "intensity", "class"] + (
                ["red", "green", "blue"] if rgb else []
            )
            boxes = []
            for t in (0.25, 0.5, 0.75):
                center = h.mins + (h.maxs - h.mins) * t
                radius = (h.maxs - h.mins) * [0.019, 0.018, 1.0]
                boxes.append(np.r_[center - radius, center + radius])
            refs = [[] for _ in boxes]
            offset = 0
            for chunk in src.chunk_iterator(500000):
                xyz = np.column_stack((chunk.x, chunk.y, chunk.z))
                for box, parts in zip(boxes, refs):
                    mask = (
                        (xyz[:, 0] >= box[0])
                        & (xyz[:, 0] <= box[3])
                        & (xyz[:, 1] >= box[1])
                        & (xyz[:, 1] <= box[4])
                        & (xyz[:, 2] >= box[2])
                        & (xyz[:, 2] <= box[5])
                    )
                    if mask.any():
                        ids = np.flatnonzero(mask)
                        parts.append(
                            np.column_stack(
                                (
                                    ids + offset,
                                    xyz[ids],
                                    chunk.intensity[ids],
                                    np.asarray(chunk.classification)[ids],
                                    *(
                                        [
                                            chunk.red[ids],
                                            chunk.green[ids],
                                            chunk.blue[ids],
                                        ]
                                        if rgb
                                        else []
                                    ),
                                )
                            )
                        )
                offset += len(chunk)
            assert offset == h.point_count
            r["queries"] = []
            for box, parts in zip(boxes, refs):
                expected = (
                    np.concatenate(parts)
                    if parts
                    else np.empty((0, len(r["checkedFields"])))
                )
                result = [
                    np.column_stack(
                        (a["id"], xyz, a["i"], a["c"], *([a["rgb"]] if rgb else []))
                    )
                    for a, xyz in spatial.range_query(path, folder, box)
                ]
                actual = (
                    np.concatenate(result)
                    if result
                    else np.empty((0, len(r["checkedFields"])))
                )
                assert np.array_equal(expected, actual[actual[:, 0].argsort()])
                assert len(np.unique(actual[:, 0])) == len(actual)
                r["queries"].append(len(actual))
            r["disk"] = sum(p.stat().st_size for p in folder.iterdir())
    else:
        with dataset(path) as f, rasterio.open(path) as ref:
            r.update(describe(f))
            r["tiles"] = {}
            r.update(preview(path, output, {}))
            for size in (256, 512):
                times = []
                for _ in range(3):
                    t = time.perf_counter()
                    for y in range(0, min(1024, f.width, f.height), size):
                        for x in range(0, min(1024, f.width, f.height), size):
                            window(f, [x, y, size, size], [size, size], {}, r)
                    times.append(round((time.perf_counter() - t) * 1000, 2))
                r["tiles"][size] = times
            import tifffile

            tiff = tifffile.TiffFile(path)
            page = tiff.pages[0]
            small = page.asarray() if stat.st_size < 10000000 else None
            raw = path.open("rb")
            for _ in range(50):
                x, y = int(rng.integers(f.width)), int(rng.integers(f.height))
                value = original(f, x, y)[:, 0, 0]
                independent = ref.read(window=((y, y + 1), (x, x + 1)))[:, 0, 0]
                assert np.array_equal(value, independent, equal_nan=True)
                if small is None:
                    assert (
                        page.rowsperstrip == 1
                        and page.compression == 1
                        and page.planarconfig == 1
                    )
                    raw.seek(page.dataoffsets[y] + x * f.count * page.dtype.itemsize)
                    compare = np.frombuffer(
                        raw.read(f.count * page.dtype.itemsize), page.dtype
                    )
                else:
                    compare = np.atleast_1d(small[y, x])
                assert np.array_equal(value, compare, equal_nan=True)
            tiff.close()
            raw.close()
            r["pixels"] = 50
            span = min(f.width // 2, 512)
            full = window(f, [0, 0, 2 * span, 512], [512, 2 * span], {}, r)
            halves = np.hstack(
                [window(f, [x, 0, span, 512], [512, span], {}, r) for x in (0, span)]
            )
            assert np.array_equal(full, halves)
            r["seam"] = "PASS"
    assert (stat.st_size, stat.st_mtime_ns) == (
        path.stat().st_size,
        path.stat().st_mtime_ns,
    )
    r["sourceSizeAndTimeUnchanged"] = True
    print(path.name, r, flush=True)
    (output / "real.json").write_text(json.dumps(report, indent=2), encoding="utf8")
