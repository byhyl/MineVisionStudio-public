"""Offline CRS catalogue and conservative horizontal transformations."""
import json
import sys

import pyproj as proj
from pyproj.transformer import TransformerGroup

proj.network.set_network_enabled(False)


def resolve(value):
    if not value or len(value) > 262144:
        raise ValueError("坐标系未知或定义过长")
    return proj.CRS.from_user_input(value)


def catalogue():
    names = dict(GEOGRAPHIC_2D_CRS="地理", GEOGRAPHIC_3D_CRS="地理",
                 PROJECTED_CRS="投影", VERTICAL_CRS="垂直", COMPOUND_CRS="复合",
                 GEOCENTRIC_CRS="地心", ENGINEERING_CRS="工程")
    return [["EPSG:" + x.code, x.name, names.get(x.type.name, "其他")]
            for x in proj.database.query_crs_info(auth_name="EPSG")]


def details(key):
    c = resolve(key)
    op = c.coordinate_operation
    area = c.area_of_use
    rows = [f"{c.name}   {c.to_authority() or '自定义'}",
            f"基准   {c.datum or '未知'}", f"椭球   {c.ellipsoid or '未知'}",
            "轴   " + " / ".join(f"{x.name} ({x.direction}, {x.unit_name})" for x in c.axis_info),
            f"适用范围   {area or '未知'}"]
    if op:
        rows.append(f"投影或操作   {op.method_name}")
        rows.extend(f"{p.name}   {p.value} {p.unit_name}" for p in op.params)
    return dict(key=key if key.startswith("EPSG:") else c.to_wkt(),
                title=c.name, summary="\n".join(rows), wkt=c.to_wkt(pretty=True),
                projjson=c.to_json(pretty=True),
                horizontal=(c.is_projected or c.is_geographic) and len(c.axis_info) == 2)


class Horizontal:
    def __init__(self, source, target):
        a, b = resolve(source), resolve(target)
        if not all((c.is_geographic or c.is_projected) and len(c.axis_info) == 2
                   and not c.is_bound and c.area_of_use for c in (a, b)):
            raise ValueError("仅自动转换适用范围明确的二维水平坐标系")
        group = TransformerGroup(a, b, always_xy=True, allow_ballpark=False)
        if not group.best_available:
            grids = {g.short_name for op in group.unavailable_operations
                     for g in op.grids if not g.available}
            raise ValueError("缺少转换网格 " + ", ".join(sorted(grids)[:6]))
        if not a.geodetic_crs.equals(b.geodetic_crs, ignore_axis_order=True):
            raise ValueError("基准不同，须人工确认区域参数")
        if len(group.transformers) != 1 or group.transformers[0].accuracy < 0:
            raise ValueError("操作不唯一、缺参数或精度未知")
        self.op = group.transformers[0]
        self.geo = proj.Transformer.from_crs(a, a.geodetic_crs, always_xy=True,
                                              allow_ballpark=False)
        self.areas = [x.area_of_use.bounds for x in (a, b, self.op) if x.area_of_use]
        self.record = dict(source=source, target=target, definition=self.op.definition,
                           name=self.op.description, accuracy=self.op.accuracy,
                           areas=self.areas, axis="XY", vertical="保留源 Z，未统一",
                           proj=proj.__proj_version__)

    def apply(self, xyz):
        import numpy as np
        x, y = xyz[:, 0], xyz[:, 1]
        lon, lat = self.geo.transform(x, y, errcheck=True)
        for west, south, east, north in self.areas:
            inside = ((lon >= west - 1e-10) & (lon <= east + 1e-10) if west <= east
                      else (lon >= west - 1e-10) | (lon <= east + 1e-10))
            if not np.all(inside & (lat >= south - 1e-10) & (lat <= north + 1e-10)):
                raise ValueError("数据超出坐标系或操作适用范围，已停止显示转换")
        x[:], y[:] = self.op.transform(x, y, errcheck=True)
        if not np.isfinite(xyz).all():
            raise ValueError("坐标计算异常")
        return xyz


def apply_crs(m, out, opts):
    import numpy as np
    from formats import record
    original = m.get("crs", "")
    source = opts.get("crs") or original
    target = opts.get("targetCRS") or source
    m.update(originalCRS=original, sourceCRS=source, crs=source, verticalUnified=False)
    if not source:
        m.update(referenceStatus="坐标系未知")
        return
    c = resolve(source)
    m.update(unit=c.axis_info[0].unit_name if c.axis_info else "",
             reliableHorizontal=bool(c.to_authority() and len(c.axis_info) == 2
                                     and (c.is_projected or c.is_geographic)),
             referenceStatus="已定义，垂直基准未统一")
    if source == target or "count" not in m:
        return
    op = Horizontal(source, target)
    raw = np.memmap(out / "raw", record, "r+")
    for start in range(0, len(raw), 100000):
        op.apply(raw["xyz"][start:start+100000])
    m.update(low=raw["xyz"].min(axis=0).tolist(), high=raw["xyz"].max(axis=0).tolist(),
             extentScope="显示样本", crs=target, unit=resolve(target).axis_info[0].unit_name,
             operation=op.record, referenceStatus="已动态转换，保留源 Z，垂直基准未统一")
    raw.flush()


def replay(record):
    if record:
        op = Horizontal(record["source"], record["target"])
        if (op.op.definition != record["definition"] or
                proj.__proj_version__ != record["proj"]):
            raise ValueError("转换环境已变，请重建缓存")
        return op


if __name__ == "__main__":
    for line in sys.stdin:
        req = json.loads(line)
        try:
            result = (dict(entries=catalogue(), version=proj.__proj_version__)
                      if "list" in req else details(req["key"]))
        except Exception as exc:
            result = dict(error="空间参考解析失败，请检查定义与 proj.db。 " + str(exc)[:300])
        print(json.dumps(dict(result, revision=req["revision"])), flush=True)
