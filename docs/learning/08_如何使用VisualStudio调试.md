# 如何使用VisualStudio调试

运行 cmake --preset win 和 cmake --build --preset Debug。用 VS 2022 打开 build/win/MineVisionStudio.sln，配置 Debug x64，把 MineVisionStudio 设为启动项目。在调试环境设置 PATH 为 mvs-sdk 的 Library/bin 加原 PATH，QT_PLUGIN_PATH 为同一 Library/lib/qt6/plugins。也可在已设置这两个进程变量的 PowerShell 内启动 VS。

在 src/session.cpp 的 generation 判断、src/view.cpp 的 pick 和 src/tasks.cpp 的 finished 回调下断点。F5 继续，F10 单步，查看线程窗口确认图形提交在 GUI 线程。第三方库为发行版，通常不能逐行单步进入 Qt 或 VTK。
