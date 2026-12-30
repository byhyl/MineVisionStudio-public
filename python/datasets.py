"""Virtual datasets. Persist relative member names, regenerate all derived files."""

import json
import math
import sys
from contextlib import contextmanager
from pathlib import Path
import xml.etree.ElementTree as ET
import numpy as np
if __name__ == "__main__":
    sys.path.insert(0, str(Path(__file__).resolve().parent))
from formats import record

EXT = dict(
    photos={".jpg", ".jpeg", ".tif", ".tiff", ".dng"},
    osgb={".osgb"},
    cloud={".las", ".laz"},
    mosaic={".tif", ".tiff"},
)


def members(path, opts):
    files = opts["members"]
    if not 0 < len(files) <= 50000:
        raise ValueError("数据集文件数量异常")
    result = []
    for name in files:
        rel = Path(name)
        if rel.anchor or ":" in name or rel.suffix.lower() not in EXT[opts["dataset"]]:
            raise ValueError("成员路径或格式无效")
        p = (path.parent / rel).resolve()
        if str(p).startswith(("\\\\", "//")):
            raise ValueError("不支持网络成员路径")
        result.append(p)
    if path.resolve() != result[0] or len(set(result)) != len(files):
        raise ValueError("请重新选择正确的首文件或移除重复文件")
    return result


def stamps(files):
    return [[s.st_size, str(s.st_mtime_ns)] for s in map(Path.stat, files)]


def position(gps):
    def coord(k, labels, bound):
        a, b, c = map(float, gps[k])
        label = gps[k - 1]
        if label not in labels or not (
            a >= 0 and 0 <= b < 60 and 0 <= c < 60 and a + b / 60 + c / 3600 <= bound
        ):
            raise ValueError("无效 GPS")
        return (a + b / 60 + c / 3600) * (1 if label == labels[0] else -1)

    return coord(4, ("E", "W"), 180), coord(2, ("N", "S"), 90)


def photo(path):
    from PIL import Image

    with Image.open(path) as f:
        exif = f.getexif()
        info = exif.get_ifd(0x8769)
        data = {
            "像素": f"{f.width} × {f.height}",
            "机型": str(exif.get(272, "")),
            "时间": str(info.get(36867, exif.get(36867, ""))),
        }
        for tag, label in ((37386, "焦距 mm"), (33434, "曝光 s"), (34855, "ISO")):
            val = info.get(tag, exif.get(tag))
            if val is not None:
                data[label] = str(val)
        gps = exif.get_ifd(0x8825)
        if gps:
            try:
                data["经度"], data["纬度"] = position(gps)
                if 6 in gps and gps.get(5) in (0, 1, b"\0", b"\1"):
                    alt = float(gps[6]) * (-1 if gps[5] in (1, b"\1") else 1)
                    if math.isfinite(alt):
                        data["GPS 高度 m (基准待核)"] = alt
            except (ValueError, TypeError, KeyError, ZeroDivisionError):
                data["警告"] = "GPS 不完整"
        xmp = f.info.get("xmp")
        side = next(
            (
                p
                for p in [path.with_suffix(".xmp"), path.with_suffix(".XMP")]
                if p.is_file()
            ),
            None,
        )
        if side and side.stat().st_size <= 2_000_000:
            xmp = side.read_bytes()
        if xmp and len(xmp) <= 2_000_000:
            try:
                for node in ET.fromstring(xmp).iter():
                    for k, v in [*node.attrib.items(), (node.tag, node.text)]:
                        field = k.split("}")[-1]
                        if (
                            field
                            in (
                                "FlightYawDegree",
                                "FlightRollDegree",
                                "FlightPitchDegree",
                                "GimbalYawDegree",
                                "GimbalRollDegree",
                                "GimbalPitchDegree",
                                "RelativeAltitude",
                                "AbsoluteAltitude",
                                "RtkFlag",
                                "RtkStdLon",
                                "RtkStdLat",
                                "RtkStdHgt",
                                "BandName",
                            )
                            and v
                        ):
                            data[field] = v[:120]
            except ET.ParseError:
                data["XMP"] = "解析失败"
        return data


def photographs(files, out):
    from PIL import Image

    rows = []
    first = None
    for i, p in enumerate(files):
        try:
            row = photo(p)
            if first is None and p.suffix.lower() in (".jpg", ".jpeg"):
                with Image.open(p) as f:
                    f.draft("RGB", (160, 120))
                    f.thumbnail((320, 240))
                    first = f.convert("RGBA")
        except Exception as e:
            row = {"错误": str(e)[:160]}
        rows.append(row)
        if (i + 1) % 50 == 0:
            print(int((i + 1) * 100 / len(files)), flush=True)
    if first is None:
        # TIFF may be too large to decode in Pillow. Use a bounded GDAL window.
        from raster import preview

        for i, p in enumerate(files):
            if "错误" not in rows[i] and p.suffix.lower() in (".tif", ".tiff"):
                m = preview(p, out, {})
                size = (m["w"], m["h"])
                break
        else:
            raise ValueError("无可显示航片，DNG 仅尝试读取元数据")
    else:
        size = first.size
        (out / "raw").write_bytes(first.tobytes())
    return dict(
        kind="航测任务",
        provider="EXIF/XMP",
        photos=rows,
        w=size[0],
        h=size[1],
        width=size[0],
        height=size[1],
        missingGPS=sum("经度" not in row for row in rows),
        errors=sum("错误" in row for row in rows),
    )


def osgb(files, out):
    info = dict(kind="OSGB 目录", provider="目录清单 · 未解码场景")
    roots = []
    parents = {p.parent for p in files}
    for path in files:
        if (
            path.stem.casefold() == path.parent.name.casefold()
            or path.parent.parent not in parents
            and path.stem.lower() == "root"
        ):
            roots.append(path.name)
    parent = files[0].parent
    for folder in [parent, *list(parent.parents)[:4]]:
        if folder == folder.parent:
            break
        xml = folder / "metadata.xml"
        if xml.is_file():
            if xml.stat().st_size > 2_000_000:
                raise ValueError("metadata.xml 过大")
            for item in ET.parse(xml).iter():
                name = item.tag.split("}")[-1]
                if name in ("SRS", "SRSOrigin") and item.text:
                    info[name] = item.text.strip()
            break
    (out / "raw").touch()
    return dict(info, roots=roots, tiles=len(parents))


def cloud(files, out, limit, opts):
    import laspy
    from read import point_preview

    if len(files) > limit:
        raise ValueError("每文件至少需要一个预览点，请增大显示预算")
    tiles = []
    offset = 0
    fields = None
    crs = None
    prefix = False
    with (out / "combined").open("wb") as merged:
        for i, path in enumerate(files):
            with laspy.open(path, read_evlrs=False) as src:
                version = str(src.header.version)
                fmt = src.header.point_format.id
            m = point_preview(path, out, limit // len(files))
            this = m.get("crs", "")
            if (not this and not opts.get("crs")) or (i and this != crs):
                raise ValueError("分块 CRS 不一致或未知，请先核实空间参考")
            crs = this
            fields = (
                set(m["attributes"])
                if fields is None
                else fields.intersection(m["attributes"])
            )
            a = np.fromfile(out / "raw", record)
            a["index"] += offset
            a.tofile(merged)
            tiles.append(
                dict(
                    low=m["low"],
                    high=m["high"],
                    version=version,
                    format=fmt,
                    first=offset,
                    count=m["count"],
                    attributes=m["attributes"],
                )
            )
            offset += m["count"]
            prefix |= m.get("prefix", False)
    (out / "combined").replace(out / "raw")
    return dict(
        provider="laspy",
        kind="点云",
        count=offset,
        crs=crs,
        low=np.min([t["low"] for t in tiles], axis=0).tolist(),
        high=np.max([t["high"] for t in tiles], axis=0).tolist(),
        tiles=tiles,
        fields=True,
        intensity=True,
        classification=True,
        unit=m.get("unit", ""),
        rgb="red" in fields,
        attributes=sorted(fields),
        prefix=prefix,
    )


def spatial_dataset(path, folder, req, out):
    import spatial

    files = members(path, req["datasetOptions"])
    table = folder / "dataset.json"
    if req.get("build"):
        tiles = []
        offset = 0
        hit = True
        for i, p in enumerate(files):
            directory = folder / str(i)
            m = spatial.build(
                p, directory, req.get("force", False), req.get("operation")
            )
            hit &= bool(m.get("hit", False))
            _, nodes = spatial.open_index(p, directory)
            tiles.append(
                dict(
                    low=nodes["low"].min(0).tolist(),
                    high=nodes["high"].max(0).tolist(),
                    first=offset,
                )
            )
            offset += m["count"]
        tmp = table.with_suffix(".part")
        tmp.write_text(
            json.dumps(dict(tiles=tiles, stamps=stamps(files))), encoding="utf8"
        )
        tmp.replace(table)
        return dict(
            count=offset,
            hit=hit,
            indexBytes=sum(
                (folder / str(i) / name).stat().st_size
                for i in range(len(files))
                for name in ("nodes.bin", "cells.bin")
            ),
        )
    meta = json.loads(table.read_text("utf8"))
    if stamps(files) != meta["stamps"]:
        raise ValueError("数据集已更改，请重建索引")
    nodes = np.zeros(len(files), spatial.node)
    for i, t in enumerate(meta["tiles"]):
        nodes[i]["start"], nodes[i]["low"], nodes[i]["high"] = i, t["low"], t["high"]
    visible = spatial.candidates(nodes, req)
    budget = int(req["budget"])
    total = blocks = estimated = 0
    exact = True
    with (out / "combined").open("wb") as merged:
        for i in visible["start"].tolist():
            share = budget - total if req.get("exact") else budget // len(visible)
            if share <= 0:
                return dict(overflow=True, estimated=total + 1)
            result = spatial.query(
                files[i], folder / str(i), dict(req, budget=share), out
            )
            estimated += result["estimated"]
            if result["overflow"]:
                return dict(overflow=True, estimated=estimated)
            a = np.fromfile(out / "raw", record)
            a["index"] += meta["tiles"][i]["first"]
            a.tofile(merged)
            total += len(a)
            blocks += result["blocks"]
            exact &= result["exact"]
    (out / "combined").replace(out / "raw")
    return dict(
        visible=total, blocks=blocks, estimated=estimated, exact=exact, overflow=False
    )


@contextmanager
def mosaic(files, expected=None):
    """Same CRS, north-up pixel-aligned tiles. Supply internally generated XML only."""
    import rasterio as rio
    from rasterio.io import MemoryFile
    from raster import dataset

    if expected and stamps(files) != expected:
        raise ValueError("镶嵌成员已改变，请重新加载")
    tiles = []
    for path in files:
        with dataset(path) as f:
            t = f.transform
            schema = (f.crs, t.a, t.e, f.dtypes, f.nodata)
            if (
                not f.crs
                or t.b
                or t.d
                or t.a <= 0
                or t.e >= 0
                or (tiles and schema != first)
            ):
                raise ValueError(
                    "仅支持同 CRS、同分辨率、同波段和 NoData 的北向 GeoTIFF"
                )
            first = schema
            tiles.append((path, t.c, t.f, f.width, f.height))
    crs, dx, dy, dtypes, nodata = first
    x = min(t[1] for t in tiles)
    y = max(t[2] for t in tiles)
    width = height = 0
    vrt = ET.Element("VRTDataset")
    ET.SubElement(vrt, "SRS").text = crs.to_wkt()
    ET.SubElement(vrt, "GeoTransform").text = ",".join(map(str, (x, dx, 0, y, 0, dy)))
    for i, dtype in enumerate(dtypes, 1):
        dt = dict(
            uint8="Byte",
            uint16="UInt16",
            int16="Int16",
            uint32="UInt32",
            int32="Int32",
            float32="Float32",
            float64="Float64",
        ).get(dtype)
        if not dt:
            raise ValueError("不支持的镶嵌像素类型")
        band = ET.SubElement(vrt, "VRTRasterBand", dataType=dt, band=str(i))
        if nodata is not None:
            ET.SubElement(band, "NoDataValue").text = str(nodata)
        for path, x0, y0, w, h in tiles:
            u, v = (x0 - x) / dx, (y0 - y) / dy
            if abs(u - round(u)) > 1e-6 or abs(v - round(v)) > 1e-6:
                raise ValueError("栅格像素网格未对齐")
            width = max(width, round(u) + w)
            height = max(height, round(v) + h)
            src = ET.SubElement(band, "ComplexSource")
            ET.SubElement(src, "SourceFilename", relativeToVRT="0").text = (
                path.as_posix()
            )
            ET.SubElement(src, "SourceBand").text = str(i)
            if nodata is not None:
                ET.SubElement(src, "NODATA").text = str(nodata)
            ET.SubElement(
                src, "SrcRect", xOff="0", yOff="0", xSize=str(w), ySize=str(h)
            )
            ET.SubElement(
                src,
                "DstRect",
                xOff=str(round(u)),
                yOff=str(round(v)),
                xSize=str(w),
                ySize=str(h),
            )
    if max(width, height) > 1_000_000_000:
        raise ValueError("镶嵌跨度超出显示范围")
    vrt.attrib.update(rasterXSize=str(width), rasterYSize=str(height))
    with rio.Env(
        GDAL_PAM_ENABLED="NO", GDAL_VRT_ENABLE_PYTHON="NO", GDAL_CACHEMAX=96 * 1024**2
    ), MemoryFile(ET.tostring(vrt, encoding="utf-8"), ext=".vrt") as mem:
        with mem.open(driver="VRT") as f:
            yield f


def preview_dataset(path, out, limit, opts):
    files = members(path, opts)
    stamp = stamps(files)
    kind = opts["dataset"]
    if kind == "photos":
        m = photographs(files, out)
    elif kind == "osgb":
        m = osgb(files, out)
    elif kind == "cloud":
        m = cloud(files, out, limit, opts)
    else:
        from raster import describe, window

        with mosaic(files, stamp) as f:
            m = describe(f)
            scale = min(1, 1280 / max(f.shape))
            h, w = max(1, round(f.height * scale)), max(1, round(f.width * scale))
            window(f, [0, 0, f.width, f.height], (h, w), opts, m).tofile(out / "raw")
            m.update(w=w, h=h, channels=4, stamps=stamp)
    return dict(
        m, dataset=kind, fileCount=len(files), totalBytes=sum(s[0] for s in stamp)
    )


def preflight(path):
    ext=path.suffix.lower()
    if ext in EXT["cloud"]:
        import laspy
        with laspy.open(path,read_evlrs=False) as f:
            h=f.header
            c=h.parse_crs()
            return dict(crs=c.to_string() if c else "",bounds=[*h.mins,*h.maxs],summary=f"{h.point_count} 点")
    if ext in (".tif",".tiff",".img",".asc",".vrt"):
        from raster import dataset
        with dataset(path) as f:
            return dict(crs=str(f.crs or ""),bounds=list(f.bounds),summary=f"{f.width} × {f.height}")
    if ext in (".shp",".gpkg",".geojson",".dxf"):
        import fiona
        names=fiona.listlayers(path) if ext==".gpkg" else []
        with fiona.open(path,mode="r",enabled_drivers=["GPKG","GeoJSON","ESRI Shapefile","DXF"]) as f:
            info=dict(crs=f.crs.to_string() if f.crs else "",layers=names,summary="首层 "+str(f.schema["geometry"]))
            try:
                info.update(bounds=list(f.bounds))
            except Exception:
                pass
            return info
    if ext in EXT["photos"]:
        m=photo(path)
        return dict(summary=m["像素"]+(" 相机 GPS" if "经度" in m else " 无 GPS"))
    return dict(summary="未预读")


if __name__=="__main__":
    for i,p in enumerate(json.load(sys.stdin)):
        try:
            data=json.dumps(dict(row=i,**preflight(Path(p))),allow_nan=False)
        except Exception as exc:
            data=json.dumps(dict(row=i,error=str(exc)[:200]))
        print(data,flush=True)
