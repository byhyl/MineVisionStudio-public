"""Check the GUI pick against a direct, zero-based source seek, without its index."""
import json
import math
from pathlib import Path
import sys

import laspy

log, source = map(Path, sys.argv[1:])
rows = [s for s in log.read_text(encoding="utf8").splitlines() if s.startswith("T26 T27 precise ms ")]
if len(rows) != 1:
    raise ValueError("Expected a single precision test result")
mark, = json.loads(rows[0].split(" ", 5)[5])
index = int(mark["id"])
with laspy.open(source) as reader:
    if not 0 <= index < reader.header.point_count:
        raise ValueError("Invalid original point ID")
    reader.seek(index)
    record = reader.read_points(1)
    xyz = [float(record[k][0]) for k in "xyz"]
    if not all(math.isclose(v, mark[k], rel_tol=0, abs_tol=1e-9) for v, k in zip(xyz, "xyz")):
        raise ValueError((mark, xyz))
    print("PASS direct source ID", index, xyz)
