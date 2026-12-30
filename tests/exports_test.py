"""Exercise the same isolated process protocol as Window::savePoints."""
import csv
import json
from pathlib import Path
import subprocess
import sys
import tempfile
import fiona
import openpyxl

script = Path(__file__).resolve().parents[1] / "python" / "export_marks.py"
marks = [
    dict(x=500000.0, y=0.0, z=100.12345678901234, crs="EPSG:32650", id=str(2**64 - 1),
         source_fid="9007199254740999", layer="data-1", name="矿区", view=0, type="索引回查 · 前沿点"),
    dict(x=500000.5, y=10.0, z=None, crs="EPSG:32650", id="13",
         layer="data-2", name="=1+1", view=1, type="显示样本"),
]


def run(path, rows=marks, ok=True):
    p = subprocess.run([sys.executable, "-B", "-I", "-X", "utf8", str(script), str(path)],
                       input=json.dumps(rows).encode(), capture_output=True, timeout=30)
    assert (not p.returncode) == ok, p.stderr.decode("utf8", "replace")


with tempfile.TemporaryDirectory() as tmp:
    root = Path(tmp)
    for ext in ("csv", "xlsx", "geojson", "gpkg", "shp"):
        dst = root / ("矿区 查询 " + ext + "." + ext)
        run(dst)
        data = dst.read_bytes()
        run(dst, ok=False)
        assert dst.read_bytes() == data
        if ext == "csv":
            r = list(csv.DictReader(data.decode("utf-8-sig").splitlines()))
            assert r[0]["source_fid"]=="9007199254740999"
            assert r[1]["name"] == "'=1+1" and r[1]["z"] == ""
        elif ext == "xlsx":
            wb = openpyxl.load_workbook(dst)
            sheet = wb.active
            keys, *rows = sheet.values
            r = [dict(zip(keys, row)) for row in rows]
            assert r[1]["z"] is None and sheet["D3"].data_type == "s"
            wb.close()
        elif ext == "geojson":
            features = json.loads(data)["features"]
            assert abs(features[0]["geometry"]["coordinates"][0] - 117) < 1e-9
            assert len(features[1]["geometry"]["coordinates"]) == 2
            r = [f["properties"] for f in features]
        else:
            with fiona.open(dst) as ds:
                assert ds.crs.to_epsg() == 32650
                features = list(ds)
                assert len(features[1].geometry.coordinates) == 2
                r = [f.properties for f in features]
                assert r[1]["z"] is None
            dst = root / ("三维." + ext)
            run(dst, marks[:1])
            with fiona.open(dst) as ds:
                assert list(ds)[0].geometry.coordinates[2] == marks[0]["z"]
        assert r[0]["id"] == marks[0]["id"] and r[0]["name"] == "矿区"
        assert r[0]["source_fid"] == marks[0]["source_fid"] and r[1]["source_fid"] in (None, "")
        assert float(r[0]["z"]) == marks[0]["z"]
        print(ext, "PASS")
    (root / "protected.dbf").write_bytes(b"keep")
    run(root / "protected.shp", ok=False)
    assert (root / "protected.dbf").read_bytes() == b"keep"
    for ext in ("geojson", "shp", "gpkg"):
        dst = root / ("bad." + ext)
        run(dst, [dict(marks[0], crs="未知")], ok=False)
        assert not dst.exists()
    run(root / "bad.csv", [dict(marks[0], x=float("nan"))], ok=False)
    assert not (root / "bad.csv").exists()
    print("PASS no-clobber sidecars, unknown reference, invalid coordinate")
