# V0.2 执行记录
00 已检查 早期版本 与未跟踪 .vscode 和学习材料，保留原状。桌面授权目录发现 81,471,473 点 LAS 和两份 EPSG:3857 TIFF，正在用独立副本测量基线。

00 通过，9 次实测，见 01–04 和 evidence/v01.csv。下一步 UUID 注册与迁移。
01 目录和资源 schema 2、catalog.cpp、project.cpp、checks 测试 4/4。02 catalog_ui.cpp、session.cpp 编译通过，CTest 4/4，后续验证 GUI 目录移动。下一步分类导入和缓存。
03–04 分类向导及显示缓存落地。修复小 LAZ 抽样 ID 回归、GDAL 驱动参数和透明波段 shape。s04 4/4 通过。实测 DOM/DEM，瓦片优先 256，下一步后台视口细化。

05 rasterview.cpp、tiles.py、raster.py，s05 4/4。独立 TIFF 校核 150 像素，首次 DEM 双线性开销过高，改为无金字塔远景最近邻。继续测试 LOD。
06 spatial.py、lod.cpp、view.cpp，s06b 4/4，解决 QWidget 同名函数遮蔽。真实 LAS / LAZ 六个范围校核完成。恢复项目时访问冲突，转入 07 排查。
07 session.cpp、actions.cpp 与 rasterview.cpp，先解除滚动条回调并分离场景，恢复时回到三维标签。s07 5/5，v02-real 检查通过。赋值和冲突检查已接入，未做跨 CRS 重投影。
08 inspection.cpp、window.cpp 资源属性和监控，tests/formats_test.py 修正无色 PLY；s07 含属性测试，继续缓存与接口回归。
09 survey、tasks.cpp、demo_algorithm 支持源数据统计，补充 v1 和损坏缓存测试，等待 s09。
09 s09 4/5，定位读取缺省 JSON 键导致预览缓存签名改变，改为 value 查询后 s09b 5/5，覆盖迁移备份、损坏预览重算、格式夹具和统计协议。进入真实界面复测。
10 已完成。tests/real.py 逐字段比较点号、XYZ、分类、强度、RGB，六个三维范围通过。150 个 TIFF 像素和原始层拼接通过。s10 Release 5/5，部署版真实向导、项目重开与源统计通过。下一步扩充 UI 路径。
11 已完成。tests/validation.inc 经三个目录右键动作、Shift 鼠标框选并核对中心像素。tests/gui.cpp 覆盖同名不同目录、中文空格路径、模拟文件移动、批量、取消和恢复。s11 5/5，两次部署测试均退出 0。性能记录见 14。未测试硬件资源耗尽。下一步跨进程恢复和最终打包。
12 本地交付完成，CONDITIONAL_PASS。scripts/build.ps1 Release 和 Debug 构建通过，各 5/5。scripts/verify.ps1 和 verify-real.ps1 -SkipScan 在部署目录外启动通过，后者在第二个进程恢复三源工程。另独立运行 tests/real.py 和 tests/scale.py。截图与日志在 evidence，原始科研文件未写入。未完成的内容及后续优先级见 18、19。
