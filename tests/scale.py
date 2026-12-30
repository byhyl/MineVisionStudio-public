"""Synthetic LAS streaming test. Only disposable generated fixtures live in the temp directory."""
import csv, sys, tempfile, time
from pathlib import Path
import numpy as np
import laspy

root = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(root / "python"))
import spatial
from read import point_preview

output = root / "build" / "v2-synthetic-scale.csv"
with output.open("w", newline="") as f:
    writer = csv.writer(f)
    writer.writerow(["points","source_bytes","preview_points","preview_s","index_s","index_bytes","query_s","exact_points","reused","bad_node_rejected"])
    for n in (1_000_000,10_000_000,50_000_000,100_000_000):
        with tempfile.TemporaryDirectory(dir=output.parent) as temp:
            dest = Path(temp)
            source = dest / "generated.las"
            cache = dest / "index"
            h = laspy.LasHeader(point_format=2, version="1.2")
            h.scales = np.full(3,0.01)
            h.offsets = np.array([400000.,5400000.,0.])
            with laspy.open(source, mode="w", header=h) as stream:
                pts=laspy.ScaleAwarePointRecord.zeros(1_000_000,header=h)
                ids=np.arange(len(pts),dtype="int32")
                pts.X=(ids%10000)*10
                pts.Z=ids%100
                for offset in range(0,n,len(pts)):
                    pts.Y=((ids+offset)//10000)*10
                    stream.write_points(pts)
            start=time.perf_counter()
            meta=point_preview(source,dest,300000)
            preview=time.perf_counter()-start
            size=(dest/"raw").stat().st_size//38
            assert meta["count"]==n and 0<size<=300000
            index=spatial.build(source,cache)
            assert index["count"]==n
            hit=spatial.build(source,cache)["hit"]
            assert hit
            start=time.perf_counter()
            box=[400009.99,5400000.99,-1,400019.91,5400004.91,1]
            result=np.concatenate([a["id"] for a,_ in spatial.range_query(source,cache,box)])
            duration=time.perf_counter()-start
            expected=(np.arange(10,50)[:,None]*10000+np.arange(100,200)).ravel()
            assert np.array_equal(np.sort(result),expected)
            disk=sum(p.stat().st_size for p in cache.iterdir())
            with (cache/"nodes.bin").open("r+b") as table:
                value=table.read(1)[0]
                table.seek(0)
                table.write(bytes([value^1]))
            try:
                spatial.open_index(source,cache)
                raise AssertionError("corrupt node table accepted")
            except ValueError:
                pass
            writer.writerow([n,source.stat().st_size,size,round(preview,4),round(index["seconds"],4),disk,round(duration,4),len(result),hit,True])
            f.flush()
