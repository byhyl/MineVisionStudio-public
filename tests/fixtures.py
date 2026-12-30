from pathlib import Path
import numpy as np, rasterio, laspy
root=Path("build/样例 数据")
root.mkdir(exist_ok=True,parents=True)
h=laspy.LasHeader(point_format=3,version='1.2')
d=laspy.LasData(h)
d.x=np.arange(10000)+400000.
d.y=np.arange(10000)+4240000.
d.z=np.sin(np.arange(10000))*5
d.intensity=np.full(10000,1234,dtype=np.uint16)
d.write(root/'test.las')
d.write(root/'test.laz')
with rasterio.open(root/'test.tif','w',driver='GTiff',width=512,height=512,count=1,dtype='float32',crs='EPSG:32650',transform=rasterio.transform.from_origin(400000,4240000,1,1)) as f:
    f.write(np.arange(512*512,dtype='float32').reshape(512,512),1)
