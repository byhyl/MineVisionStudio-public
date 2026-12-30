"""Disposable, synthetic dataset fixtures. Never touch user data."""

import json
import sys
import subprocess
import tempfile
from pathlib import Path
import time
import numpy as np
from PIL import Image
from PIL.TiffImagePlugin import IFDRational
import laspy
import rasterio
from pyproj import CRS

adapters = Path(__file__).resolve().parents[1] / "python"
sys.path.insert(0, str(adapters))
import datasets as ds
from formats import record


def run(root):
    out = root / "out"
    out.mkdir()

    def read(kind, names, limit=500):
        cfg = dict(
            dataset=kind,
            members=[
                str((root / n).relative_to((root / names[0]).parent)) for n in names
            ],
        )
        (out / "request").write_text(json.dumps(cfg), encoding="utf8")
        subprocess.run(
            [
                sys.executable,
                "-B",
                "-I",
                "-X",
                "utf8",
                str(adapters / "read.py"),
                str(root / names[0]),
                str(out),
                str(limit),
            ],
            check=True,
            stdout=subprocess.PIPE,
        )
        return cfg, json.loads((out / "meta").read_text("utf8"))

    t = time.monotonic()
    image = Image.new("RGB", (24, 20), (170, 90, 90))
    names = [f"航片 {i}.jpg" for i in range(1002)]
    tags = Image.Exif()
    tags[272] = "Camera"
    tags[34853] = {
        1: "N",
        2: tuple(map(IFDRational, (20, 30, 0))),
        3: "W",
        4: tuple(map(IFDRational, (104, 15, 0))),
        5: b"\1",
        6: IFDRational(4),
    }
    image.save(root / names[0], exif=tags)
    image.save(root / names[1])
    raw = (root / names[1]).read_bytes()
    for p in names[2:-1]:
        (root / p).write_bytes(raw)
    (root / names[-1]).write_bytes(b"invalid jpeg")
    (root / names[0]).with_suffix(".xmp").write_text(
        '<x FlightYawDegree="50" RtkFlag="16"/>'
    )
    _, m = read("photos", names)
    a = m["photos"][0]
    assert (
        a["经度"] == -104.25 and a["纬度"] == 20.5 and a["GPS 高度 m (基准待核)"] == -4
    )
    assert (
        a["FlightYawDegree"] == "50" and a["RtkFlag"] == "16" and a["机型"] == "Camera"
    )
    assert (
        m["missingGPS"] == 1001
        and m["errors"] == 1
        and len(m["photos"]) == 1002
        and "crs" not in m
    )
    print(
        "1002 files synthetic JPEG including 1 corrupt, GPS/XMP, creation+adapter seconds",
        round(time.monotonic() - t, 3),
    )
    tile = root / "Data" / "Tile_001"
    tile.mkdir(parents=True)
    (root / "metadata.xml").write_text(
        "<Model><SRS>EPSG:32650</SRS><SRSOrigin>1,2,3</SRSOrigin></Model>"
    )
    node = tile / "Tile_001.osgb"
    node.write_bytes(b"directory probe only")
    _, m = read("osgb", [node.relative_to(root).as_posix()])
    assert (
        m["SRS"] == "EPSG:32650"
        and m["SRSOrigin"] == "1,2,3"
        and m["roots"] == [node.name]
    )
    print("OSGB directory metadata only")
    names = ["测区 A.tif", "测区 B.tif"]
    for i, name in enumerate(names):
        with rasterio.open(
            root / name,
            "w",
            driver="GTiff",
            width=8,
            height=8,
            dtype="uint16",
            count=1,
            crs="EPSG:32650",
            nodata=65535,
            transform=rasterio.transform.from_origin(500000 + i * 8, 4000000, 1, 1),
        ) as f:
            f.write(np.full((8, 8), 100 + i, "uint16"), 1)
    cfg, m = read("mosaic", names)
    assert m["width"] == 16 and m["height"] == 8 and m["driver"] == "VRT"
    (out / "request").write_text(json.dumps(dict(options=cfg, meta=m)), encoding="utf8")
    res = subprocess.run(
        [
            sys.executable,
            "-B",
            "-I",
            "-X",
            "utf8",
            str(adapters / "tiles.py"),
            str(root / names[0]),
            str(root),
            str(out),
        ],
        check=True,
        input=b'{"id":1,"pixel":[7,1]}\n{"id":2,"pixel":[8,1]}\n',
        capture_output=True,
    )
    assert [json.loads(line)["value"] for line in res.stdout.splitlines()] == [
        ["100"],
        ["101"],
    ]
    print("VRT seam and pixel IPC")
    names = ["一区.las", "二区.laz"]
    for i, name in enumerate(names):
        h = laspy.LasHeader(point_format=3, version="1.2")
        h.add_crs(CRS.from_epsg(32650))
        d = laspy.LasData(h)
        d.x = np.arange(100) + 500000.0 + i * 200
        d.y = np.arange(100) + 4000000.0
        d.z = np.arange(100) + 30.0
        d.write(root / name)
    cfg, m = read("cloud", names, 50)
    assert m["count"] == 200 and m["tiles"][1]["first"] == 100
    assert np.array_equal(
        np.fromfile(out / "raw", record)["index"], np.arange(0, 200, 4)
    )
    cache = root / "cache"
    req = dict(datasetOptions=cfg)
    assert (
        ds.spatial_dataset(root / names[0], cache, dict(req, build=True), out)["count"]
        == 200
    )
    req.update(box=[500200, 4000000, 30, 500209, 4000099, 130], exact=True, budget=11)
    hit = ds.spatial_dataset(root / names[0], cache, req, out)
    assert hit["visible"] == 10 and hit["exact"]
    assert np.array_equal(
        np.sort(np.fromfile(out / "raw", record)["index"]), np.arange(100, 110)
    )
    try:
        ds.members(root / names[0], dict(cfg, members=names * 2))
        raise AssertionError("duplicate accepted")
    except ValueError:
        pass
    print("LAS/LAZ preview, global IDs, tile index, exact ROI, duplicate rejection")


with tempfile.TemporaryDirectory() as folder:
    run(Path(folder))
