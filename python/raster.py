"""Source windows, never write to the source dataset."""

from pathlib import Path
import numpy as np
import rasterio as rio
from rasterio.windows import Window
from rasterio.enums import Resampling
from contextlib import contextmanager


@contextmanager
def dataset(path):
    if path.suffix.lower() == ".vrt":
        import xml.etree.ElementTree as ET

        if path.stat().st_size > 8_000_000:
            raise ValueError("VRT 过大")
        root = ET.parse(path).getroot()
        for tag in root.iter():
            if tag.tag in ("SourceFilename", "SourceDataset"):
                ref = tag.text or ""
                if (
                    ":" in ref
                    or ".." in Path(ref).parts
                    or Path(ref).is_absolute()
                    or tag.get("relativeToVRT") != "1"
                    or Path(ref).suffix.lower()
                    not in (".tif", ".tiff", ".img", ".asc", ".png", ".jpg")
                ):
                    raise ValueError("仅允许目录内相对 VRT 栅格路径")
            if (
                tag.tag in ("PixelFunctionCode", "VRTRawRasterBand")
                or tag.get("subClass") == "VRTRawRasterBand"
            ):
                raise ValueError("不支持脚本或裸文件 VRT")
    with rio.Env(
        GDAL_CACHEMAX=96 * 1024**2,
        GDAL_PAM_ENABLED="NO",
        GDAL_VRT_ENABLE_PYTHON="NO",
        GDAL_NUM_THREADS="1",
    ):
        with rio.open(
            path,
            driver={
                ".img": "HFA",
                ".asc": "AAIGrid",
                ".vrt": "VRT",
                ".png": "PNG",
                ".bmp": "BMP",
                ".jpg": "JPEG",
                ".jpeg": "JPEG",
            }.get(path.suffix.lower(), "GTiff"),
        ) as f:
            yield f


def describe(f):
    gcps, gcp_crs = f.gcps
    return dict(
        provider="GDAL",
        kind="影像",
        driver=f.driver,
        width=f.width,
        height=f.height,
        bands=f.count,
        dtype=f.dtypes[0],
        crs=str(f.crs or ""),
        gcpCount=len(gcps),
        gcpCRS=str(gcp_crs or ""),
        gcpSample=[[p.col, p.row, p.x, p.y, p.z] for p in gcps[:64]],
        rpc=f.tags(ns="RPC"),
        res=str(f.res) if f.crs else "",
        geo=list(f.transform)[:6],
        affineValid=not f.transform.is_identity and not f.transform.is_degenerate,
        bounds=list(f.bounds),
        nodata=str(f.nodata),
        overview=f.overviews(1),
        levels=max(0, int(np.ceil(np.log2(max(f.shape) / 512)))),
    )


def window(f, box, shape, opts, meta):
    opts = {k: v for k, v in opts.items() if v is not None}
    bands = opts.get("bands") or ([1, 2, 3] if f.count >= 3 else [1])
    if len(bands) not in (1, 3) or min(bands) < 1 or max(bands) > f.count:
        raise ValueError("波段序号无效")
    category = opts.get("type") in (
        "语义分割成果",
        "实例分割成果",
        "标注数据",
        "分类成果",
    )
    method = (
        Resampling.nearest
        if category
        or (not meta.get("overview") and box[2] >= 4 * shape[1])
        or tuple(shape) == (box[3], box[2])
        else Resampling.bilinear
    )
    # GDAL only sees this bounded output window. Alpha and explicit NoData remain transparent.
    data = f.read(
        bands,
        window=Window(*box),
        out_shape=(len(bands), *shape),
        resampling=method,
        masked=True,
    )
    alpha = ~np.ma.getmaskarray(data).any(axis=0)
    a = data.filled(0)
    if f.count == 4 and str(f.colorinterp[3].name) == "alpha":
        alpha &= f.read(4, window=Window(*box), out_shape=tuple(shape)) > 0
    alpha &= np.isfinite(a).all(axis=0)
    if category:
        k = a[0].astype("int64")
        rgb = np.stack([(k * i + 37) % 256 for i in (73, 151, 211)], axis=-1)
    else:
        if "stretch" not in meta:
            meta["stretch"] = []
            for band in a:
                valid = band[alpha]
                meta["stretch"].append(
                    [0, 255]
                    if a.dtype == np.uint8 or not len(valid)
                    else np.percentile(valid, [1, 99]).tolist()
                )
        values = []
        for band, (lo, hi) in zip(a, meta["stretch"]):
            v = np.where(alpha, band, 0).astype("float64")
            v = (v - lo) / max(hi - lo, 1e-12)
            v = np.clip(
                (v - 0.5) * opts.get("contrast", 1) + 0.5 + opts.get("brightness", 0),
                0,
                1,
            )
            values.append(v ** (1 / max(0.1, opts.get("gamma", 1))))
        if len(values) == 1:
            x = values[0]
            if opts.get("type") in ("DEM", "DTM", "DSM") and not opts.get("gray"):
                values = [
                    np.clip(2 * x - 0.3, 0, 1),
                    1 - abs(2 * x - 1) * 0.65,
                    np.clip(1.3 - 2 * x, 0, 1),
                ]
            else:
                values = [x] * 3
        rgb = np.stack(values, axis=-1) * 255
    return np.dstack((rgb, alpha * 255)).astype("uint8")


def preview(path, out, opts):
    with dataset(path) as f:
        m = describe(f)
        scale = min(1, 1280 / max(f.shape))
        h, w = max(1, round(f.height * scale)), max(1, round(f.width * scale))
        rgba = window(f, [0, 0, f.width, f.height], [h, w], opts, m)
        rgba.tofile(out / "raw")
        return dict(m, h=h, w=w, channels=4)


def original(f, x, y, w=1, h=1):
    if x < 0 or y < 0 or w < 1 or h < 1 or x + w > f.width or y + h > f.height:
        raise ValueError("像素范围越界")
    if w * h * f.count > 16_000_000:
        raise ValueError("请拆分窗口")
    return f.read(window=Window(x, y, w, h))
