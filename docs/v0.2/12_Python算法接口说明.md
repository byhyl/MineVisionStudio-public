# Python算法接口说明

## 调用与约束

工具 → 源数据统计（Python）传入已就绪的 laspy 与 GDAL 资源。脚本 python/examples/demo_algorithm/main.py 从标准输入读取一行 JSON。C++ 的 Console::demo 检查内置 manifest 后以 -I -B -X utf8 启动独立进程。当前工作目录是 AppLocalDataLocation/runs 下的独立 UUID 目录。不会从项目 JSON 执行指定的脚本。

```json
{"sample_size":1000,"context":{"projectId":"example","targetCRS":"","resources":[{"id":"r1","path":"D:/data/source.las","type":"激光点云","provider":"laspy","options":{}}]}}
```

点云读取头部点数、边界与原始首点 Z。栅格读取尺寸和原始中心像素。输出 log、progress、result 或 error 事件，结果限本任务的 result.json，最大 64 KiB，超时 30 秒。另一个菜单 Python 接口测试保留小样本求和功能。

后续算法可导入 python/spatial.py 的 source_blocks(path) 迭代完整 laspy 记录，或 range_query(path,folder,box) 按索引查询。box 为世界坐标 [xmin,ymin,zmin,xmax,ymax,zmax]。python/raster.py 的 dataset(path) 配合 original(f,x,y,w,h) 返回原 dtype 的波段、高、宽数组。每次最多 1600 万个波段样本。接口使用 pathlib.Path。大数组不经 JSON 传输。

当前仅实现受信任的统计示例，未实现通用脚本注册、派生成果自动入库、目标 CRS 转换或 AI 推理。
