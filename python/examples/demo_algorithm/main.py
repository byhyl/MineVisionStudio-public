import json, sys, time
from pathlib import Path


def send(kind, **kwargs):
    print(json.dumps(dict(type=kind, **kwargs), ensure_ascii=False), flush=True)


try:
    cfg = json.loads(sys.stdin.readline())
    n = cfg["sample_size"]
    if type(n) != int or not 1 <= n <= 100000:
        raise ValueError("样本数量越界")
    send("log", message="正在计算样本统计")
    context = cfg.get("context", {})
    resources = context.get("resources", [])
    if resources:
        sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
        results = []
        for i, r in enumerate(resources):
            path = Path(r["path"])
            if r["provider"] == "laspy":
                import laspy

                with laspy.open(path, read_evlrs=False) as f:
                    h = f.header
                    sample = f.read_points(min(n, h.point_count))
                    summary = dict(
                        count=h.point_count,
                        bounds=[*h.mins.tolist(), *h.maxs.tolist()],
                        first_z=float(sample.z[0]),
                    )
            else:
                from raster import dataset, original

                with dataset(path) as f:
                    summary = dict(
                        width=f.width,
                        height=f.height,
                        bands=f.count,
                        center=[
                            str(v)
                            for v in original(f, f.width // 2, f.height // 2)[:, 0, 0]
                        ],
                    )
            results.append(dict(id=r["id"], type=r["type"], **summary))
            send("progress", value=100 * (i + 1) // len(resources))
        Path("result.json").write_text(
            json.dumps(
                dict(projectId=context["projectId"], resources=results),
                ensure_ascii=False,
            ),
            encoding="utf8",
        )
        send("result", path="result.json")
        sys.exit(0)
    if cfg.get("input"):
        with open(cfg["input"], "rb") as fp:
            values = fp.read(n)
    else:
        values = range(n)
    total = 0
    for i in range(10):
        total += sum(values[i::10])
        send("progress", value=(i + 1) * 10)
        time.sleep(0.04)
    report = dict(count=len(values), total=total, mean=total / len(values))
    Path("result.json").write_text(json.dumps(report), encoding="utf8")
    send("result", path="result.json")
except Exception as exc:
    send("error", message=str(exc))
    sys.exit(2)
