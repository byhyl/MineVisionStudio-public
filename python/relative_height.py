"""v1: read source ID and XYZ doubles, emit ID and height above the minimum Z."""
import json
import math
from pathlib import Path
import struct

point = struct.Struct("<Qddd")
scalar = struct.Struct("<Qd")


def main():
    task = json.loads(Path("task.json").read_text("utf8"))
    n = task["count"]
    if task["version"] != 1 or n < 1 or Path("points").stat().st_size != point.size*n:
        raise ValueError("点记录数量或协议版本不符")
    with open("points", "rb") as src, open("result", "xb") as dst:
        def chunks():
            while block := src.read(point.size * 32768):
                yield point.iter_unpack(block)

        minimum = min(row[3] for chunk in chunks() for row in chunk)
        src.seek(0)
        for chunk in chunks():
            buf = bytearray()
            for key, x, y, z in chunk:
                if not math.isfinite(z - minimum):
                    raise ValueError("无效高程")
                buf.extend(scalar.pack(key, z - minimum))
            dst.write(buf)
    print(json.dumps(dict(resource=task["resource"], count=n, minimum=minimum)))


if __name__ == "__main__":
    main()
