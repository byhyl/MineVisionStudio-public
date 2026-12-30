# ExampleDataset真实数据测试

## 数据与读取方式

输入为外部测试数据（文件名为示例），测试输出独立存放于工程 build。tests/real.py 验证前后比较源长度和纳秒修改时间，五个文件均未变化。未对源做全文件哈希。运行脚本见 [回归说明](15_异常测试与回归测试.md)。

|真实源|属性|独立校验|
|---|---|---|
|image.tif|15,228 × 14,171，4 波段 uint8，EPSG:3857，外部概览 2 到 64|50 个像素，L0 拼接通过|
|elevation.tif|15,364 × 14,385，float32，EPSG:3857，NoData = −9999，无概览|50 个像素，L0 拼接通过|
|surface.tif|512 × 512，float32，无 CRS|50 个像素，L0 拼接通过|
|points.las|81,471,473 点，2,770,030,555 B，无 CRS|三个范围 127679、124004、127393 点|
|compressed.laz|439,854 点|三个范围 1623、393、1349 点|

大 TIFF 使用 tifffile 的行偏移直接读取未压缩源字节，小 TIFF 独立解码。随机种子 51。比较全部波段，另将两个相邻原始块与同范围整块比较。256 与 512 的三次耗时都在 [原始记录](evidence/real.json)。大 DOM 的 256/512 中位耗时分别为 54.81 / 79.27 ms，DEM 为 45.49 / 57.48 ms，顺序固定，未隔离系统读缓存。

LAS/LAZ 另以 laspy 每 50 万点扫描全部源记录，按三个世界坐标闭区间筛选。索引结果按源点号排序后，逐点验证点号、双精度 XYZ、强度、分类和 RGB，并断言无重复。首次建索引内部计时 LAS 17.236 秒、LAZ 0.137 秒。命中时 openOrBuild 只反映打开成本。[较早的完整桌面建索引日志](evidence/initial-index-gui.txt) 记录 LAS 17.915 秒，含启动子进程。

## 部署版本

从 TEMP 工作目录、精简 PATH 启动，保留本机配置的独立解释器。验收运行使用已有磁盘缓存。日志见 [桌面测试](evidence/real-gui.txt) 与 [另一进程恢复](evidence/reopen.txt)。右键菜单进入三个导入向导，输入路径由测试提供。连续缩放后切至 L0。

- LAS 远景 299528 点。顶视 25 倍后 947 ms 加载 87 块，候选 419521，步长 1，精确裁剪为 254440 点。Shift 拖框得到 141494 点。早期直接传矩形的结果为 141483，鼠标事件矩形包含不同边界，不能跨框比较点数。
- 移到机载激光点云目录、保存、重开、源统计及退出后的新进程恢复均通过。重开检查三份资源的父目录、加载状态、缓存命中、LAS 索引命中和视口细化。两次启动退出码均为 0。

## 本地截图

[向导](evidence/wizard.png) · [项目树](evidence/tree.png) · [全局点云](evidence/cloud-overview.png) · [局部原始点](evidence/cloud-local.png) · [拖框](evidence/cloud-ROI.png) · [DOM 全图](evidence/DOM-overview.png) · [DOM 1:1](evidence/DOM-native.png) · [DEM 全图](evidence/DEM-overview.png) · [DEM 1:1](evidence/DEM-native.png) · [任务](evidence/tasks.png) · [性能](evidence/performance.png) · [源统计](evidence/source-stats.png) · [恢复](evidence/restore.png) · [跨进程](evidence/reopen.png)

证据仅保存在工程 docs/v0.2/evidence，安装目录排除了含科研影像和本机路径的证据。
