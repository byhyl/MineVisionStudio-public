"""Synthetic vector fixtures, no access to external mine data."""
import csv
import json
import sqlite3
import sys
import tempfile
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "python"))
from attributes import page
from formats import clouds
import fiona


with tempfile.TemporaryDirectory() as tmp:
    root = Path(tmp)
    p = root / "矢量 测试.geojson"
    features = [
        ("Point", [1, 1]),
        ("LineString", [[0, 1], [2, 2]]),
        ("Polygon", [[[0, 0], [4, 0], [4, 4], [0, 4], [0, 0]],
                     [[1, 1], [1, 2], [2, 2], [2, 1], [1, 1]]]),
        ("MultiPoint", [[1, 2, 3], [2, 3, 4]]),
        ("GeometryCollection", [{"type": "Point", "coordinates": [1, 1]}]),
        (None, None),
    ]
    collection = []
    for i, (kind, values) in enumerate(features):
        key = "geometries" if kind == "GeometryCollection" else "coordinates"
        geom = {"type": kind, key: values} if kind else None
        collection.append(dict(type="Feature", id=i, geometry=geom,
                               properties={"矿区": "南区" if i else None, "m_ID": 2**53 + 1 + i}))
    p.write_text(json.dumps(dict(type="FeatureCollection", features=collection)), encoding="utf8")
    before = p.read_bytes()
    m = clouds(p, root, 100, {})
    assert len(m["featureRanges"]) == 5 and m["nullGeometry"] == 1
    assert m["edges"] == 9 and not m["hasZ"]
    r = page(p, {})
    assert r["rows"][0][2:] == [None, str(2**53 + 1)]
    assert r["rows"][5][1] is None
    assert len(page(p, dict(term="南区"))["rows"]) == 5
    assert len(page(p, dict(term="南区", field="矿区"))["rows"]) == 5
    assert "空值 1" in page(p, dict(field="矿区", stats=True))["report"]
    csv_path = root / "表.csv"
    csv_path.write_text("ID,属性\n9007199254740993,a\n9007199254740993,b\n", encoding="utf8")
    j = page(p, dict(field="m_ID", csv=str(csv_path), csvKey="ID"))
    assert (j["matched"], j["unmatched"], j["duplicates"], j["count"]) == (1, 5, 1, 7)
    joined = root / "完整关联.csv"
    selected = root / "选择 中文.gpkg"
    tasks = [dict(output=str(joined), field="m_ID", csv=str(csv_path), csvKey="ID"),
             dict(output=str(selected), selected=[r["rows"][i][0] for i in (2, 3, 5)])]
    for task in tasks:
        assert "report" in page(p, task)
        snapshot = Path(task["output"]).read_bytes()
        try:
            page(p, task)
            raise AssertionError("overwrote existing output")
        except FileExistsError:
            pass
        assert Path(task["output"]).read_bytes() == snapshot
    with joined.open(encoding="utf-8-sig", newline="") as stream:
        rows = list(csv.DictReader(stream))
        assert len(rows) == 7 and [v["csv.属性"] for v in rows[:2]] == ["a", "b"]
        assert rows[-1]["csv.属性"] == "" and rows[-1]["FID"] == r["rows"][5][0]
    with fiona.open(selected) as layer:
        records = list(layer)
        assert len(records) == 3 and records[2].geometry is None
        assert len(records[0].geometry.coordinates) == 2
        assert len(records[1].geometry.coordinates[0]) == 3
        assert records[0].properties["m_ID"] == 2**53 + 3
        assert records[0].properties["source_fid"] == r["rows"][2][0]
    print("PASS exact selected features GPKG, joined CSV, no overwrite")
    assert p.read_bytes() == before
    print("PASS mixed geometries, hole, null, Chinese, int64, duplicate keys")
    p = root / "百万.gpkg"
    with fiona.open(p, "w", driver="GPKG", layer="points", SPATIAL_INDEX="NO",
                    schema=dict(geometry="Point", properties={"n": "int"})) as f:
        f.write(dict(geometry=dict(type="Point", coordinates=[0, 1]), properties={"n": 1}))
    db = sqlite3.connect(p)
    with db:
        db.execute("WITH RECURSIVE n(i) AS (VALUES(2) UNION ALL SELECT i+1 FROM n WHERE i<1000000) "
                   "INSERT INTO points (geom,n) SELECT points.geom, i FROM n, points WHERE points.fid=1")
    db.close()
    start = time.perf_counter()
    first = page(p, dict(subLayer="points"))
    elapsed = time.perf_counter() - start
    assert first["count"] == 1000000 and len(first["rows"]) == 128 and first["more"]
    last = page(p, dict(offset=999936))
    assert last["rows"][-1][2] == "1000000" and not last["more"]
    print("PASS GPKG million first 128 rows, adapter warm %.3f ms" % (elapsed * 1000))

    # Exercise the same isolated preflight process and UTF-8 payload used by the import dialog.
    import subprocess
    with fiona.open(p, "w", driver="GPKG", layer="采区二",
                    schema=dict(geometry="Point", properties={"n": "int"})) as f:
        f.write(dict(geometry=dict(type="Point", coordinates=[5, 6]), properties={"n": 23}))
    probe = Path(__file__).resolve().parents[1] / "python" / "datasets.py"
    run = subprocess.run([sys.executable, "-I", "-B", "-X", "utf8", str(probe)],
                         input=json.dumps([str(p), str(root / "缺失.gpkg")], ensure_ascii=False),
                         capture_output=True, encoding="utf8", check=True, timeout=20)
    good, missing = map(json.loads, run.stdout.splitlines())
    assert set(good["layers"]) == {"points", "采区二"} and good["row"] == 0
    assert missing["row"] == 1 and "error" in missing
    assert page(p, dict(subLayer="采区二"))["rows"][0][2] == "23"
    print("PASS preflight two sublayers, selected page and missing file")
