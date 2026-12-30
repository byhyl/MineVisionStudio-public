# V2 开发状态
A 基线构建、5 项测试及 GUI 完成。B 资源与实例分离见 build/v2b.log。C/D 构建与原 GUI 回归见 build/v2cd.log、build/v2cdgui。E–H 修复 vtkNew 复制编译问题后 9 项通过，见 build/v2h.log。I/J 集成后 10 项通过，见 build/v2ij.log。以上为联合编译检查点，部分阶段未单独构建。

## K 阶段交付检查点

已完成验证版集成和本机回归。完整验收 FAIL。Release 构建 build/v2release.log，最终 CTest 11/11，24.97 s，含新增子图层预检。部署目录 dist/MineVisionStudio_V2。build/v2releasegui 中 -2、0 及 10 万、50 万、100 万、500 万四组运行均退出 0。build/v2-real 的真实导入和独立进程重开均退出 0。原文件 SHA-256 一致，原始 ID 独立核对通过。详见 17、18、20 和 evidence。

K 修复了相机二次归一化、原始点回查重复工作、同路径子图层去重、栅格锁定测试半像素偏移。增加图例拖动、同参考指针、双源投影、千张航片扫描取消及重试检查。尚未进行现场精度与 T1000 测试。

## 工作树涉及文件

- CMakeLists.txt、scripts/build.ps1、deploy.py、verify.ps1、verify-real.ps1、README.md、CHANGELOG.md 和 docs/V2。
- src 下 main、window、actions、model、project、session、catalog、catalog_ui、tasks、budget、cache、panes、view、rasterview、inspection、symbology、ramps、crs、picking、lod、import_ui、datasets、attributes 与 algorithm 的源文件及相关头文件。
- python 下 read、formats、crs、spatial、raster、tiles、datasets、attributes、export_marks、relative_height、requirements-v2 和 examples/demo_algorithm。tests 下 checks、gui、v2gui、validation、measurement、cache、ramps、real、scale、check_pick 及 Python 格式、坐标、数据集、属性、导出测试。
- 该清单含复用和修改的原有未提交文件，不代表每个文件都是本次新建。保留旧发布目录，未提交或推送。

## 待办与下一步

按 19 的 P0 顺序建立可解码的 OSGB 夹具与读取后端、坐标模型与真实控制点、完整拾取和矢量空间分页。引入全局资源预留和跨窗帧时间跟踪，完成 T58、59 与 21 项部分覆盖的回归。多进程内存、磁盘索引及 GPU 仍有预算风险。无后台自动续跑任务。
