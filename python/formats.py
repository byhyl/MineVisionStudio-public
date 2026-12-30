"""Bounded import adapters. Topology indices always address the returned vertex array."""

from pathlib import Path
import csv
import xml.etree.ElementTree as ET
import numpy as np

record = np.dtype(
    [("xyz", "<f8", 3), ("index", "<u8"), ("rgb", "u1", 3), ("i", "<u2"), ("c", "u1")]
)


def clouds(path, out, limit, opts):
    suffix = path.suffix.lower()
    info = {"kind": "点云", "fields": False, "rgb": False}
    vertices = []
    faces = []
    lines = []
    colors = None
    if suffix in (".txt", ".csv", ".xyz", ".pts", ".pos", ".xlsx"):
        sep = opts.get("sep", "")
        if sep == "空白":
            sep = " "
        if sep == "Tab":
            sep = "\t"
        encoding = opts.get("encoding", "utf-8-sig")
        if suffix == ".xlsx":
            import openpyxl

            with path.open("rb") as f:
                book = openpyxl.load_workbook(f, read_only=True, data_only=True)
                rows = list_limited(book.active.values, limit + 1000)
                book.close()
        else:
            with path.open(encoding=encoding) as f:
                first = f.readline()
                sep = sep or next((s for s in ",;\t" if s in first), " ")
                f.seek(0)
                rows = list_limited(
                    (
                        (s.split() for s in f if s.strip())
                        if sep == " "
                        else csv.reader(f, delimiter=sep)
                    ),
                    limit + 1000,
                )
        skip = int(opts.get("skip", 0))
        if suffix == ".pts" and rows and len(rows[0]) == 1:
            skip = max(1, skip)
        rows = rows[skip:]
        if not rows:
            raise ValueError("没有数据行")
        keys = opts.get("columns", "").strip()
        names = [str(s).lower().strip() for s in rows[0]]
        if keys:
            cols = [int(k) - 1 if k.strip() else -1 for k in keys.split(",")]
            if len(cols) < 2 or min(cols[:2]) < 0:
                raise ValueError("至少指定 X 和 Y 列")
        elif "x" in names and "y" in names:
            cols = [
                names.index(k) if k in names else -1
                for k in ("x", "y", "z", "r", "g", "b", "intensity", "classification")
            ]
            rows = rows[1:]
        elif suffix in (".xyz", ".pts"):
            cols = [0, 1, 2]
        else:
            raise ValueError("需要指定坐标列和跳过行数，未将文本推断为 XYZ")
        cols = (cols + [-1] * 8)[:8]
        if not rows or len(rows) > limit:
            raise ValueError("文本为空或超出预览行数，请分块")
        data = np.zeros(len(rows), record)
        for i, row in enumerate(rows):
            if not row:
                raise ValueError(f"空行 {i+1}")
            values = [float(row[j]) if j >= 0 else 0 for j in cols]
            data[i] = (values[:3], i, values[3:6], values[6], values[7])
        info.update(
            provider="表格",
            count=len(rows),
            rgb=min(cols[3:6]) >= 0,
            intensity=cols[6] >= 0,
            classification=cols[7] >= 0,
            fields=max(cols[6:]) >= 0,
            columns=cols,
            hasZ=cols[2] >= 0,
            header=names,
        )
        data.tofile(out / "raw")
        return info
    if path.stat().st_size > 128 * 1024**2 and suffix not in (".shp", ".gpkg"):
        raise ValueError("此类型目前限制 128 MiB，请先分块")
    if suffix in (".shp", ".geojson", ".gpkg", ".kml", ".dxf"):
        info.update(kind="矢量", provider="Fiona", hasZ=True)

        def append(pts, line=False):
            start = len(vertices)
            if len(pts) + start > limit:
                raise ValueError("矢量顶点超出预算")
            for p in pts:
                if len(p) < 2 or not all(np.isfinite(k) for k in p[:3]):
                    raise ArithmeticError("无效坐标")
                if len(p) < 3:
                    info["hasZ"] = False
                vertices.append(list(p[:3]) + [0.0] * (3 - len(p[:3])))
            if line:
                lines.extend((j - 1, j) for j in range(start + 1, len(vertices)))

        def shape(t, c):
            if t == "GeometryCollection":
                for g in c:
                    shape(g.type, g.geometries if g.type == "GeometryCollection" else g.coordinates)
            elif t == "Point":
                append([c])
            elif t == "LineString":
                append(c, True)
            elif t == "Polygon":
                for part in c:
                    append(part, True)
            elif t.startswith("Multi"):
                for part in c:
                    shape(t[5:], part)
            else:
                raise ValueError("暂不支持 " + t)

        if suffix == ".kml":
            info.update(provider="KML", crs="EPSG:4326")
            for _, el in ET.iterparse(path):
                if el.tag.split("}")[-1] == "coordinates":
                    pts = [
                        tuple(map(float, s.split(","))) for s in (el.text or "").split()
                    ]
                    append(pts, len(pts) > 1)
                el.clear()
        else:
            from attributes import source
            with source(path, opts) as f:
                try:
                    total = len(f)
                except TypeError:
                    total = -1
                info.update(
                    crs=f.crs.to_string() if f.crs else "",
                    driver=f.driver,
                    attributes=list(f.schema["properties"]),
                    fieldTypes=f.schema["properties"],
                    subLayer=f.name,
                    featureCount=total,
                    featureRanges=[],
                    geometryTypes={},
                    nullGeometry=0,
                    invalidGeometry=0,
                )
                start = max(0, int(opts.get("featureStart", 0)))
                preview = min(limit, 20000)
                for pos, (_, item) in enumerate(f.items(start, start+preview), start):
                    g = item.geometry
                    if not g:
                        info["nullGeometry"] += 1
                        continue
                    before, edges = len(vertices), len(lines)
                    try:
                        shape(g.type, g.geometries if g.type == "GeometryCollection" else g.coordinates)
                    except (ArithmeticError, TypeError, IndexError, ValueError) as exc:
                        del vertices[before:]
                        del lines[edges:]
                        if "预算" in str(exc) and before:
                            break
                        info["invalidGeometry"] += 1
                        continue
                    if len(vertices) > before:
                        info["featureRanges"].append([before, len(vertices), str(item.id), pos])
                        types = info["geometryTypes"]
                        types[g.type] = types.get(g.type, 0) + 1
                info["geometryPreview"] = total < 0 or total > len(info["featureRanges"])
    elif suffix == ".pcd":
        with path.open("rb") as f:
            header = {}
            for _ in range(80):
                line = f.readline(4096).decode("ascii").split()
                if not line or line[0].startswith("#"):
                    continue
                header[line[0]] = line[1:]
                if line[0] == "DATA":
                    break
            n = int(header["POINTS"][0])
            if not 0 < n <= limit:
                raise ValueError("PCD 点数超出预算")
            if any(int(c) != 1 for c in header.get("COUNT", [])):
                raise ValueError("不支持多分量 PCD")
            dt = np.dtype(
                [
                    (k, t.lower() + s)
                    for k, t, s in zip(header["FIELDS"], header["TYPE"], header["SIZE"])
                ]
            )
            mode = header["DATA"][0]
            if mode == "ascii":
                a = np.atleast_1d(np.loadtxt(f, dtype=dt, max_rows=n))
            elif mode == "binary":
                a = np.fromfile(f, dtype=dt, count=n)
            else:
                raise ValueError("暂不支持压缩 PCD")
            if len(a) != n:
                raise ValueError("PCD 截断")
            vertices = np.column_stack([a[k] for k in "xyz"])
            if "rgb" in dt.names:
                c = a["rgb"].view("uint32")
                colors = np.column_stack([c >> k & 255 for k in (16, 8, 0)])
            info.update(provider="PCD", attributes=list(dt.names))
    else:
        import trimesh

        if suffix in (".ply", ".stl", ".obj"):
            with path.open("rb") as f:
                mesh = trimesh.load(
                    f,
                    file_type=suffix[1:],
                    process=False,
                    skip_materials=True,
                    force=None,
                )
        else:
            if suffix not in (".glb",):
                raise ValueError("不支持的模型格式")
            mesh = trimesh.load(path, process=False)
        if isinstance(mesh, trimesh.Scene):
            mesh = mesh.to_geometry()
        vertices = mesh.vertices
        faces = getattr(mesh, "faces", [])
        if (
            hasattr(mesh, "visual")
            and mesh.visual.kind == "vertex"
            and np.ndim(mesh.visual.vertex_colors) == 2
        ):
            colors = mesh.visual.vertex_colors[:, :3]
        if isinstance(mesh, trimesh.points.PointCloud) and len(mesh.colors) == len(
            vertices
        ):
            colors = mesh.colors[:, :3]
        info.update(provider="trimesh", kind="网格" if len(faces) else "点云")
    n = len(vertices)
    if not 0 < n <= limit or len(faces) > limit * 4:
        raise ValueError("空几何或超预算，未截断拓扑")
    data = np.zeros(n, record)
    data["xyz"] = vertices
    data["index"] = np.arange(n)
    if colors is not None:
        data["rgb"] = colors
        info["rgb"] = True
    data.tofile(out / "raw")
    for key, cells in [("faces", faces), ("edges", lines)]:
        if len(cells):
            a = np.asarray(cells)
            if a.min() < 0 or a.max() >= n:
                raise ValueError("顶点索引越界")
            a.astype("<u4").tofile(out / key)
            info[key] = len(a)
    return dict(info, count=n)


def list_limited(it, n):
    import itertools

    a = list(itertools.islice(it, n + 1))
    if len(a) > n:
        raise ValueError("超过文本行预算")
    return a
