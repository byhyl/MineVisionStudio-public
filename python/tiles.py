"""A single raster handle per active view. Disk tiles are disposable, bounded by source levels."""

from pathlib import Path
import json, sys, os, zlib, math

sys.path.insert(0, str(Path(__file__).resolve().parent))
from raster import dataset, window, original

path, folder, out = map(Path, sys.argv[1:4])
cfg = json.loads((out / "request").read_text("utf8"))
opts = cfg["options"]
meta = cfg["meta"]
stamp = path.stat()
cache = opts.get("cache", True) and path.suffix.lower() != ".vrt"
if opts.get("dataset") == "mosaic":
    from datasets import mosaic, members
    source = mosaic(members(path, opts), meta["stamps"])
    cache = False
else:
    source = dataset(path)
with source as f:
    for line in sys.stdin:
        req = json.loads(line)
        result = dict(id=req["id"])
        try:
            stat = path.stat()
            if (stamp.st_size, stamp.st_mtime_ns) != (stat.st_size, stat.st_mtime_ns):
                raise ValueError("源影像已改变，请重新加载")
            if "pixel" in req:
                x, y = req["pixel"]
                val = original(f, x, y)[:, 0, 0]
                if "token" in req:
                    result.update(token=req["token"], multi=req["multi"])
                valid = bool(f.read_masks(1, window=((y,y+1),(x,x+1)))[0,0])
                scale = f.scales[0] if f.scales[0] is not None else 1
                offset = f.offsets[0] if f.offsets[0] is not None else 0
                z = float(val[0])*scale+offset if f.count==1 and valid else None
                if z is not None and not math.isfinite(z):
                    z = None
                result.update(pixel=[x, y], xy=f.xy(y, x), value=[str(v) for v in val],
                              valid=valid, elevation=z)
            else:
                x, y, w, h, step = req["tile"]
                cols, rows = math.ceil(w / step), math.ceil(h / step)
                name = f"t{step}_{x}_{y}_{w}_{h}.rgba"
                disk = folder / name
                raw = None
                if (
                    cache
                    and disk.exists()
                    and disk.stat().st_size == cols * rows * 4 + 4
                ):
                    block = disk.read_bytes()
                    if zlib.crc32(block[4:]) == int.from_bytes(block[:4], "little"):
                        raw = block[4:]
                result["hit"] = raw is not None
                if raw is None:
                    raw = window(f, [x, y, w, h], (rows, cols), opts, meta).tobytes()
                    if cache:
                        try:
                            tmp = folder / (name + str(os.getpid()) + ".part")
                            tmp.write_bytes(zlib.crc32(raw).to_bytes(4, "little") + raw)
                            tmp.replace(disk)
                        except OSError:
                            pass
                (out / "tile").write_bytes(raw)
                result.update(tile=req["tile"], rows=rows, cols=cols)
        except Exception as e:
            result["error"] = str(e)
        print(json.dumps(result), flush=True)
