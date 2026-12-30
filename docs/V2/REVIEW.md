# V2 集成前独立代码复核

本报告记录复核当时的工作树。主开发分支仍在修改，问题关闭以重新编译和实际回归为准。复核范围包括 src/panes.cpp、src/view.cpp、src/session.cpp、src/picking.cpp，以及它们调用的模型、窗口、LOD、属性和格式代码。复核者只读源码及 build/v2efg.log，未运行构建、GUI 或数据测试。下列风险属于静态发现，不能据此声称复现或通过。

## 构建阻断

build/v2efg.log 的 C2280 对应 Window::overlay 复制 vtkNew<vtkRenderer>。复读时已改为引用。需重新编译并验证四个视口的 HUD 都能绘制。

## 高优先级风险

|位置|触发条件与影响|修正与验证建议|
|---|---|---|
|session.cpp · Window::importFile|恢复或重新关联先移除旧 actor、影像和 meshes，随后才检查工程与其他资源的 CRS。冲突时旧 Source 仍在，但显示数据已被移除。|先准备新对象、几何与坐标校验，成功再替换。用一个有可靠 CRS 的文件替换为未知 CRS 的文件，确认拒绝后原引用、actor、标记、相机与缓存仍一致。|
|view.cpp · geometry，window.cpp · addLayer，inspection.cpp 与 symbology.cpp|二维矢量或无 Z 表格会用占位坐标构建高程列。仅有强度或分类之一时，合并的 fields 标志会使另一列也可选。|以 hasZ、intensity、classification 和字段名逐一检查。不可用字段不得在界面、图例、回写和工程重开时被当作有效数值。T19、T29、T43–49。|
|picking.cpp · lockPoint、overlay，python/formats.py · clouds|Fiona 顶点的 index 是预览内连续下标。直接作为要素 ID 导出会丢失真实 FID。卡片可保存空 Z，但 overlay 将空 Z 转成数值零后用于其他三维视口。|按 featureRanges 查询字符串 FID，并保留顶点序号。无高程时仅允许同源显示平面投影，其他三维窗口应提示无法定位。使用带孔面和超过 2^53 的 ID 验证卡片、属性与导出。|
|picking.cpp · savePoints，project.cpp · read|项目标记未经字段类型、图层是否仍存在和 CRS 一致性复核即交付导出。移除图层后 HUD 隐藏，但记录仍可能导出。|为历史记录完整保存来源与空间参考，失去来源时明确标为历史，或排除失效记录。异常项目标记应拒绝或跳过，禁止缺失 XY 默认为零。T30、T69、T77。|
|panes.cpp · updatePane、checkpoint|已保存的影像暂未就绪时，会选中第一幅已加载影像，并把保存的像素中心与缩放用于后者。重新加载异步完成顺序可能改变显示。|区分尚未加载与已被移除。只对所保存的 imageId 应用像素相机。在两个尺寸不同影像的反序恢复中断言 ID、中心、比例。T12、T67。|

## 交互与资源风险

|位置|触发条件与影响|修正与验证建议|
|---|---|---|
|session.cpp · importFile 的 last 及新资源回调|每次重新加载都会恢复工程保存时相机。新资源完成时给所有 View 定向并复制当前相机，会破坏独立视图和正交俯视。|只在首次恢复时重放相机，普通重载只调裁剪范围。将二维地图独立设为正交俯视。T03、T08、T09、T12。|
|panes.cpp · initPanes|复制到隐藏目标时，类型变化会触发 activatePane，使隐藏窗口成为键盘操作目标。恢复时阻断类型信号也可能保留上次的符号按钮显隐。|复制后恢复操作源为活动视口。通过统一刷新同步按钮。T08、T10、T11。|
|window.cpp · v->locate|反复停止再启动 25 ms 单次计时器会使高频移动期间没有悬停结果。|保留最新位置并在计时器空闲时启动，点击、退出、项目变更取消。按 8 ms 发送 50 次移动，松开前应多次更新。T23、T28。|
|lod.cpp · exactPoint，picking.cpp · pointAt|粗选必须先命中已显示顶点。回查比较整个吸附半径内的深度，未验证屏幕中心线、其他图层遮挡或表面交点。|保持“前沿点”标签，不宣称射线表面或测量精度。以偏离光标的近点、中心远点、缺块与异步取消组合测试 T26、T27、T29。|
|panes.cpp · changedCamera，view.cpp · mouseMoveEvent|同组逻辑状态会分发；源视口由交互器处理，从属视口由排队回调渲染。revision 更新不证明各窗口同时实际显示。|同时测量松开前的相机数组、版本、帧交换和像素变化。不以定时器触发或相机赋值替代显示时延。T06–09。|
|lod.cpp · refine，session.cpp · importFile|每个源与视口按同一剩余额度并发申请。估算不完全包含扩展列、管线对象、子进程与纹理。|按全局额度预留任务，失败取消和资源移除归还。多源四屏同时细化时记录峰值工作集、显存、超限策略与恢复。T71–74、T79。|

## 已见的保护措施

- Project 使用资源 ID 共享对象，分离图层和视口样式。View::updateLayer 会检查 mapper 输入指针，避免继续使用过期细节几何。
- geometry 从 CPU 双精度坐标减局部原点再生成显示顶点。属性坐标可通过原记录索引回查。
- 导入回调按工程 epoch 与源对象判失效。LOD 回调另校验当前请求。精确回查使用 pickToken 和资源身份校验。仍应测试退出、删除、改路径时的异步返回。
- Project::save 使用 QSaveFile。保存成功只证明配置落盘，不能证明底层来源、视口状态和派生字段均可重建。

## 集成后主程序复查

C2280 已消除。session.cpp 当前先检查 CRS 再移除旧 actor，冲突替换时旧层的全部状态仍需专测。model.h 及符号入口分别检查字段。picking.cpp 增加 source_fid、失效图层和 XY 导出检查，跨三维视口要求同参考和有效 Z。panes.cpp 对目标影像仍在加载的情形有等待判断，未强制乱序。tests/v2gui.inc 复核拖动期间逻辑与像素，tests/check_pick.py 按原始 ID 定位。全局预算、遮挡和真实显示延时仍开放，不能以通过构建关闭这些风险。
