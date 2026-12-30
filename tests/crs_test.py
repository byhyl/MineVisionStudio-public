"""Offline numerical controls and a real round trip through the display index."""
import json
import math
import subprocess
import sys
import tempfile
from pathlib import Path

import laspy
import numpy as np
import pyproj

base = Path(__file__).resolve().parents[1] / "python"
sys.path.insert(0, str(base))
from crs import Horizontal, catalogue, details, resolve
from formats import record
from spatial import build, range_query


def project(src, dst, x, y):
    a = np.array([[x, y, 12.3456789]], dtype="f8")
    Horizontal("EPSG:"+str(src), "EPSG:"+str(dst)).apply(a)
    assert a[0, 2] == 12.3456789
    return a[0, :2]


rows = catalogue()
print("EPSG", len(rows), pyproj.__version__, pyproj.__proj_version__)
assert len(rows) > 4000
for key in ["EPSG:4326", "EPSG:4490", "EPSG:4547", "EPSG:32650", "EPSG:4978", "EPSG:5773"]:
    d = details(key)
    assert resolve(d["projjson"]) == resolve(d["wkt"]) == resolve(key)
x, y = project(4326, 3857, 90, 45)
assert abs(x - math.pi * 6378137 / 2) < 1e-7
assert abs(y - 6378137 * math.asinh(1)) < 1e-7
assert np.allclose(project(3857, 4326, x, y), [90, 45], atol=1e-11, rtol=0)
assert np.allclose(project(4326, 32650, 117, 0), [500000, 0], atol=1e-7, rtol=0)
for epsg, x0 in [(4547, 500000), (4526, 38500000)]:
    x, y = project(4490, epsg, 114, 30)
    assert abs(x - x0) < 1e-7
    assert np.allclose(project(epsg, 4490, x, y), [114, 30], atol=1e-11, rtol=0)
for case in [(4214, 4326, 116, 40), (4326, 32650, 110, 5), (4979, 3857, 110, 20),
             (4326, 4490, 110, 20), (4267, 4326, -93, 45)]:
    try:
        project(*case)
        raise AssertionError(case)
    except ValueError as err:
        print(case, str(err))
try:
    resolve("")
    raise AssertionError()
except ValueError:
    pass
with tempfile.TemporaryDirectory() as tmp:
    folder = Path(tmp)
    path = folder / "空间 样例.las"
    head = laspy.LasHeader(point_format=6, version="1.4")
    head.add_crs(resolve("EPSG:4490"))
    head.scales = np.array([1e-7, 1e-7, 1e-5])
    points = laspy.LasData(head)
    points.x = np.array([114.0, 114.0000001])
    points.y = np.array([30., 30.])
    points.z = np.array([20.12345, -5.6789])
    points.write(path)
    before = path.read_bytes()
    (folder / "request").write_text('{"targetCRS":"EPSG:4526"}', encoding="utf8")
    subprocess.run([sys.executable, "-I", "-B", "-X", "utf8", base / "read.py", path,
                    folder, "100"], check=True)
    m = json.loads((folder / "meta").read_text("utf8"))
    assert m["originalCRS"] == "EPSG:4490" and m["crs"] == "EPSG:4526"
    assert not m["verticalUnified"]
    raw = np.fromfile(folder / "raw", record)
    assert raw["xyz"][1, 0] > raw["xyz"][0, 0]
    assert np.array_equal(raw["xyz"][:, 2], points.z)
    build(path, folder, transform=m["operation"])
    assert build(path, folder, transform=m["operation"])["hit"]
    results = list(range_query(path, folder, m["low"] + m["high"]))
    for a, xyz in results:
        assert np.array_equal(xyz, raw["xyz"][a["id"]])
    assert sum(len(a) for a, _ in results) == 2 and before == path.read_bytes()
print("PASS synthetic controls / LAS display / index / source bytes")
