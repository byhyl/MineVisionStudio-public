"""Small generated fixtures, independent of ExampleDataset."""

import sys, tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "python"))
from formats import clouds, record
from raster import preview, dataset, original
import numpy as np
import rasterio as rio
import trimesh, fiona, openpyxl
from rasterio.transform import from_origin


def check(root):
    out = root / "out"
    out.mkdir()

    def test(name, data=None, opts=None):
        p = root / name
        if data is not None:
            p.write_text(data, encoding="utf8")
        meta = clouds(p, out, 100, opts or {})
        points = np.fromfile(out / "raw", dtype=record)
        assert len(points) == meta["count"] and np.isfinite(points["xyz"]).all()
        print(name, meta["provider"], len(points))
        return meta

    for ext in ("csv", "txt", "pos"):
        test("a." + ext, "x,y,z\n1,2,3\n")
    test("a.xyz", "1 2 3\n")
    test("a.pts", "1\n1 2 3\n")
    book = openpyxl.Workbook()
    book.active.append(["x", "y"])
    book.active.append([4, 5])
    book.save(root / "a.xlsx")
    test("a.xlsx")
    header = "FIELDS x y z\nSIZE 4 4 4\nTYPE F F F\nPOINTS 1\nDATA "
    test("a.pcd", header + "ascii\n1 2 3\n")
    (root / "b.pcd").write_bytes(
        (header + "binary\n").encode() + np.array([1, 2, 3], "<f4").tobytes()
    )
    test("b.pcd")
    for ext in ("obj", "ply", "stl", "glb"):
        trimesh.creation.box().export(root / ("a." + ext))
        assert test("a." + ext)["faces"] == 12
    trimesh.points.PointCloud([[1, 2, 3], [4, 5, 6]]).export(root / "pts.ply")
    assert test("pts.ply")["count"] == 2
    for ext, driver in [
        ("shp", "ESRI Shapefile"),
        ("geojson", "GeoJSON"),
        ("gpkg", "GPKG"),
        ("dxf", "DXF"),
    ]:
        with fiona.open(
            root / ("a." + ext),
            "w",
            driver=driver,
            schema=dict(geometry="LineString", properties={}),
        ) as f:
            f.write(
                dict(
                    geometry=dict(type="LineString", coordinates=[(0, 0), (3, 5)]),
                    properties={},
                )
            )
        assert test("a." + ext)["edges"] == 1
    test(
        "a.kml",
        "<kml><LineString><coordinates>0,0 2,3</coordinates></LineString></kml>",
    )
    for ext, driver in [
        ("tif", "GTiff"),
        ("tiff", "GTiff"),
        ("img", "HFA"),
        ("asc", "AAIGrid"),
        ("png", "PNG"),
        ("bmp", "BMP"),
        ("jpg", "JPEG"),
        ("jpeg", "JPEG"),
        ("vrt", "VRT"),
    ]:
        p = root / ("a." + ext)
        if ext == "vrt":
            p.write_text(
                '<VRTDataset rasterXSize="8" rasterYSize="8"><VRTRasterBand dataType="Byte" band="1"><SimpleSource><SourceFilename relativeToVRT="1">a.tif</SourceFilename><SourceBand>1</SourceBand></SimpleSource></VRTRasterBand></VRTDataset>'
            )
        else:
            with rio.open(
                p,
                "w",
                driver=driver,
                width=8,
                height=8,
                count=1,
                dtype="uint8",
                transform=from_origin(100, 100, 1, 1),
            ) as f:
                f.write(np.full((8, 8), 70, "uint8"), 1)
        m = preview(p, out, {})
        with dataset(p) as f:
            assert abs(float(original(f, 3, 3)[0, 0, 0]) - 70) <= 1
        print(ext, m["driver"], m["width"])
    for name, content in [("bad.txt", "3 4 5"), ("bad.pcd", header + "binary\n")]:
        try:
            test(name, content)
        except ValueError:
            continue
        raise AssertionError(name)


with tempfile.TemporaryDirectory() as temp:
    check(Path(temp))
