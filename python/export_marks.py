"""Read the locked marks JSON array from stdin. Never replace destination files."""
import csv
import json
import math
import os
from pathlib import Path
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parent))

FIELDS = ("number", "id", "layer", "name", "type", "view", "crs", "x", "y", "z", "vertical", "source_fid")


def records(marks):
    if not isinstance(marks, list) or not marks:
        raise ValueError("无有效查询点")
    for n, m in enumerate(marks, 1):
        for axis in ("x", "y", "z"):
            if axis == "z" and m.get(axis) is None:
                continue
            if type(m.get(axis)) not in (float, int) or not math.isfinite(m[axis]):
                raise ValueError(f"第 {n} 个点的 {axis} 坐标无效")
        row = {key: m.get(key) for key in FIELDS}
        if row["source_fid"] is not None:
            row["source_fid"] = str(row["source_fid"])
        row.update(number=n, id=str(m["id"]), vertical="未统一")
        if not row["id"].isascii() or not row["id"].isdecimal():
            raise ValueError("缺失或无效的原始 ID")
        if not all(isinstance(row[key], str) for key in ("layer", "name", "type", "crs")):
            raise ValueError("查询记录缺失字段")
        yield row


def spreadsheet(path, rows):
    if path.suffix.lower() == ".csv":
        def safe(value):
            if isinstance(value, str) and value.lstrip().startswith(("=", "+", "-", "@")):
                return "'" + value
            return value
        with path.open("x", encoding="utf-8-sig", newline="") as stream:
            writer = csv.writer(stream)
            writer.writerow(FIELDS)
            for row in rows:
                writer.writerow([safe(row[k]) for k in FIELDS])
        return

    from openpyxl import Workbook
    from openpyxl.cell import WriteOnlyCell

    book = Workbook(write_only=True)
    sheet = book.create_sheet("空间查询")
    sheet.freeze_panes = "A2"
    sheet.append(FIELDS)
    for row in rows:
        values = []
        for key, value in row.items():
            if value is not None and key in ("x", "y", "z"):
                value = str(value)  # Preserve the full double, not Excel's 15-digit display.
            if isinstance(value, str):
                if len(value) > 32767:
                    raise ValueError("字段超出 Excel 文本长度限制，请使用 CSV")
                cell = WriteOnlyCell(sheet, value=value)
                cell.data_type = "s"
                value = cell
            values.append(value)
        sheet.append(values)
    book.save(path)


def geojson(path, rows):
    from crs import Horizontal
    import numpy as np

    operations = {}
    with path.open("x", encoding="utf8") as out:
        out.write('{"type":"FeatureCollection","features":[')
        for n, row in enumerate(rows):
            crs = row["crs"]
            x, y = row["x"], row["y"]
            if crs != "EPSG:4326":
                if crs not in operations:
                    operations[crs] = Horizontal(crs, "EPSG:4326")
                x, y = operations[crs].apply(np.array([[x, y]], dtype=float))[0]
            if not (-180 <= x <= 180 and -90 <= y <= 90):
                raise ValueError("经纬度超出合法范围")
            if n:
                out.write(",")
            feature = dict(type="Feature", properties=row,
                           geometry=dict(type="Point", coordinates=[x, y]))
            json.dump(feature, out, ensure_ascii=False, allow_nan=False)
        out.write("]}")


def vector(path, rows):
    import fiona
    from crs import resolve

    crs_set = {r["crs"] for r in rows}
    if len(crs_set) != 1:
        raise ValueError("无法将混合坐标系写入同一图层，请分开导出或使用 CSV")
    reference = resolve(crs_set.pop())
    if len(reference.axis_info) != 2:
        raise ValueError("当前仅支持二维水平参考，其他参考请使用 CSV")
    shp = path.suffix.lower() == ".shp"
    schema = {k: "str:254" if shp else "str" for k in FIELDS}
    schema.update(number="int", view="int")
    if not shp:
        schema.update(x="float", y="float", z="float")
    use_z = all(row["z"] is not None for row in rows)
    with fiona.open(path, "w", driver="ESRI Shapefile" if shp else "GPKG",
                    encoding="UTF-8", crs_wkt=reference.to_wkt(),
                    schema=dict(geometry="3D Point" if use_z else "Point", properties=schema)) as ds:
        for row in rows:
            coords = [row[key] for key in ("x", "y", "z")[:3 if use_z else 2]]
            props = row.copy()
            if shp:
                for k, v in props.items():
                    if schema[k].startswith("str") and v is not None:
                        props[k] = str(v)
                        if len(props[k].encode("utf8")) > 254:
                            raise ValueError("DBF 字段超过 254 字节，请改用 GeoPackage")
            ds.write(dict(properties=props, geometry=dict(type="Point", coordinates=coords)))


def export(dest, marks):
    ext = dest.suffix.lower()
    writer = {".csv": spreadsheet, ".xlsx": spreadsheet, ".geojson": geojson,
              ".gpkg": vector, ".shp": vector}.get(ext)
    if not writer:
        raise ValueError("请选择受支持的文件扩展名")
    related = [dest]
    if ext == ".shp":
        related.extend(dest.with_suffix(s) for s in (
            ".shx", ".dbf", ".prj", ".cpg", ".sbn", ".sbx", ".qix", ".qpj", ".shp.xml"))
    if ext == ".gpkg":
        related.extend(Path(str(dest)+s) for s in ("-wal", "-shm", "-journal"))
    if any(os.path.lexists(p) for p in related):
        raise FileExistsError("输出文件或同名配套文件已存在，请另选名称")
    with tempfile.TemporaryDirectory(dir=dest.parent) as folder:
        staged = Path(folder) / ("marks" + ext)
        writer(staged, list(records(marks)))
        # Publish the primary file last. Windows rename and POSIX link both refuse collisions.
        created = []
        try:
            for p in sorted(staged.parent.iterdir(), key=lambda p: p == staged):
                target = dest if p == staged else dest.with_suffix(p.suffix)
                if os.name == "nt":
                    os.rename(p, target)
                else:
                    os.link(p, target)
                created.append((target, target.stat()))
        except Exception:
            for path, stat in reversed(created):
                if path.exists() and os.path.samestat(stat, path.stat()):
                    path.unlink()
            raise


if __name__ == "__main__":
    try:
        export(Path(sys.argv[1]), json.load(sys.stdin))
    except Exception as exc:
        sys.exit("未能写入查询记录，请核实坐标系和目标文件。 " + str(exc)[:220])
