"""Read-only bounded Fiona pages with exact string serialization of identifiers."""
import csv
import json
import os
import tempfile
import sqlite3
import sys
from contextlib import closing, contextmanager
from pathlib import Path

import fiona


def source(path, opts):
    args = {}
    if opts.get("subLayer"):
        args["layer"] = opts["subLayer"]
    if path.suffix.lower() == ".shp" and opts.get("vectorEncoding"):
        args["encoding"] = opts["vectorEncoding"]
    return fiona.open(path, mode="r", enabled_drivers=["ESRI Shapefile", "GeoJSON", "GPKG",
                                                        "DXF", "OpenFileGDB"], **args)


def text(v):
    return None if v is None else v.hex() if isinstance(v, bytes) else str(v)


def page(path, opts):
    if opts.get("layers"):
        return dict(layers=fiona.listlayers(path), drivers=fiona.supported_drivers)
    begin = max(0, int(opts.get("offset", 0)))
    size = 128
    with source(path, opts) as f:
        fields = list(f.schema["properties"])
        if len(fields) > 2048:
            raise ValueError("字段数超过分页预算")
        rows = []
        serial = []
        criteria = opts.get("term", "").casefold()
        field = opts.get("field")
        if field and field not in fields:
            raise ValueError("字段不存在")
        try:
            count = len(f)
        except TypeError:
            count = -1
        if opts.get("selected"):
            return export_features(f, opts)
        if opts.get("stats"):
            return statistics(f, field)
        if opts.get("csv"):
            return join(f, field, opts)
        where = {}
        if criteria and field:
            escaped = field.replace('"', '""')
            pattern = opts["term"].replace("'", "''")
            where["where"] = f"\"{escaped}\" LIKE '%{pattern}%'"
            count = -1
        if "bbox" in opts:
            where["bbox"] = tuple(opts["bbox"])
            count = -1
        # Use native page positioning for unfiltered requests. For client text
        # matching, ordinal positions still refer to the original feature stream.
        local = criteria and not field
        stream = f.items() if local else f.items(begin, begin + size + 1, **where)
        matched = 0
        volume = 0
        for ordinal, (_, rec) in enumerate(stream, 0 if local else begin):
            if rec is None:
                continue
            values = [str(rec.id), rec.geometry.type if rec.geometry else None]
            values += [text(rec.properties[k]) for k in fields]
            if local:
                if not any(criteria in v.casefold() for v in values if v):
                    continue
                matched += 1
                if matched <= begin:
                    continue
                count = -1
            volume += sum(len(x) for x in values if x)
            if volume > 4000000:
                raise ValueError("属性页超过 4 百万字符，请先拆分长字段")
            rows.append(values)
            serial.append(ordinal if not where else -1)
            if len(rows) > size:
                break
        return dict(header=["FID", "几何"] + fields, rows=rows[:size], ordinals=serial[:size],
                    count=count, offset=begin, more=len(rows) > size)


def statistics(f, field):
    with closing(sqlite3.connect("")) as db:
        db.execute("CREATE TABLE vals (v TEXT PRIMARY KEY)")
        empty = total = 0
        lo = hi = None
        for rec in f:
            v = rec.properties[field]
            total += 1
            if v is None:
                empty += 1
                continue
            db.execute("INSERT OR IGNORE INTO vals VALUES (?)", (text(v),))
            if isinstance(v, (float, int)):
                lo = v if lo is None else min(v, lo)
                hi = v if hi is None else max(v, hi)
        unique = db.execute("SELECT COUNT(*) FROM vals").fetchone()[0]
        return dict(report=f"{field}   总数 {total}   唯一值 {unique}   空值 {empty}   "
                           f"数值范围 {lo} – {hi}")


@contextmanager
def new_file(name, ext):
    dest = Path(name)
    if dest.suffix.lower() != ext:
        raise ValueError("文件扩展名应为 " + ext)
    suffixes = ("", "-wal", "-shm", "-journal") if ext == ".gpkg" else ("",)
    if any(os.path.lexists(str(dest) + s) for s in suffixes):
        raise FileExistsError("已存在同名文件，请另选名称")
    with tempfile.TemporaryDirectory(dir=dest.parent) as temp:
        staged = Path(temp) / ("selection" + ext)
        yield staged
        if os.name == "nt":
            os.rename(staged, dest)
        else:
            os.link(staged, dest)


def export_features(f, opts):
    ids = set(map(str, opts["selected"]))
    if not 1 <= len(ids) <= 128:
        raise ValueError("请选择本页要素")
    # Keep the provider's identifier separately from the new layer's primary key.
    fields = f.schema["properties"]
    names = {k.casefold() for k in fields}
    label = "source_fid"
    while label.casefold() in names:
        label += "_"
    pk, geom = "mvs_pk", "mvs_geometry"
    while pk in names:
        pk += "_"
    while geom in names:
        geom += "_"
    schema = dict(geometry="Unknown", properties={label: "str", **fields})
    count = 0
    with new_file(opts["output"], ".gpkg") as path:
        with fiona.open(path, "w", driver="GPKG", layer="selection", schema=schema,
                        crs_wkt=f.crs_wkt or None, FID=pk, GEOMETRY_NAME=geom) as dst:
            for rec in f:
                fid = str(rec.id)
                if fid not in ids:
                    continue
                dst.write(dict(geometry=rec.geometry, properties={label: fid, **rec.properties}))
                count += 1
                ids.remove(fid)
                if not ids:
                    break
            if ids:
                raise ValueError("选择与源文件不一致，请刷新后重试")
    return dict(report=f"已导出 {count} 个原始要素，源 FID 字段 {label}   " + opts["output"])


def safe_csv(row):
    for v in row:
        if isinstance(v, str) and v.lstrip().startswith(("=", "+", "-", "@")):
            yield "'" + v
        else:
            yield v


def join(f, field, opts):
    if opts.get("output"):
        with new_file(opts["output"], ".csv") as path:
            with path.open("x", encoding="utf-8-sig", newline="") as out:
                result = join_rows(f, field, opts, csv.writer(out))
        return dict(report=result["note"].replace("左连接预览", "已导出左连接") + "   " + opts["output"])
    return join_rows(f, field, opts)


def join_rows(f, field, opts, writer=None):
    # A non-unique index deliberately keeps repeated CSV keys.
    with closing(sqlite3.connect("")) as db, Path(opts["csv"]).open(
            encoding="utf-8-sig", newline="") as handle:
        db.execute("CREATE TABLE extra (k TEXT, payload TEXT)")
        data = csv.reader(handle)
        header = next(data)
        if not header or len(header) != len(set(header)):
            raise ValueError("CSV 字段为空或重复")
        idx = header.index(opts["csvKey"])
        fields = list(f.schema["properties"])
        if writer:
            writer.writerow(["FID"] + ["src." + n for n in fields] + ["csv." + n for n in header])
        for values in data:
            if len(values) != len(header):
                raise ValueError(f"CSV 第 {data.line_num} 行列数有误")
            db.execute("INSERT INTO extra VALUES (?, ?)", (values[idx] or None, json.dumps(values)))
        db.execute("CREATE INDEX keys ON extra(k)")
        repeats = db.execute("SELECT COUNT(*) FROM (SELECT k FROM extra WHERE k IS NOT NULL "
                             "GROUP BY k HAVING COUNT(*)>1)").fetchone()[0]
        matched = missed = output = 0
        preview = []
        for rec in f:
            key = text(rec.properties[field])
            if writer:
                source_values = [str(rec.id)] + [rec.properties[k] for k in fields]
            found = False
            for (row,) in db.execute("SELECT payload FROM extra WHERE k=?", (key,)):
                if writer:
                    writer.writerow(safe_csv(source_values + json.loads(row)))
                found = True
                output += 1
                if len(preview) < 128:
                    preview.append([str(rec.id), key] + json.loads(row))
            if found:
                matched += 1
            else:
                if writer:
                    writer.writerow(safe_csv(source_values + [None] * len(header)))
                missed += 1
                output += 1
                if len(preview) < 128:
                    preview.append([str(rec.id), key] + [None] * len(header))
        return dict(header=["FID", field] + header, rows=preview, duplicates=repeats,
                    matched=matched, unmatched=missed, count=output, more=False, offset=0,
                    note=f"左连接预览   匹配 {matched}   未匹配 {missed}   CSV 重复键 {repeats}   结果 {output}")


if __name__ == "__main__":
    path = Path(sys.argv[1])
    for line in sys.stdin:
        opts = json.loads(line)
        try:
            response = page(path, opts)
        except Exception as e:
            response = dict(error="属性查询失败 " + str(e)[:300])
        print(json.dumps(dict(response, revision=opts["revision"])), flush=True)
