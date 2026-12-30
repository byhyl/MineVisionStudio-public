# 用 VS Code 开发 MineVision Studio

在 PowerShell 输入 `code "."`。要打开含 CMakePresets.json 和 .vscode 的根文件夹。首次打开时，如果已核对并信任工程来源，可在 VS Code 中信任此文件夹。受限模式会阻止任务和调试。

## 日常开发

1. 扩展面板确认 Microsoft C/C++ 与 CMake Tools 在这个工作区启用。CMake Tools 如询问 Configure Preset，选 win。它使用 VS 2022 x64 多配置生成器。
2. 按 Ctrl+Shift+B 执行默认任务 MVS: Build Debug。首次会先配置 CMake。编译输出在 build/win/Debug，开发时不需要重新打包。
3. 打开 src/main.cpp，在 Window w(test) 行按 F9。按 Ctrl+Shift+D，在运行和调试面板顶部选 MineVision Studio (Debug)，按 F5。它会先编译。命中断点时 F10 单步跳过，F11 进入函数，F5 继续，Shift+F5 停止。Ctrl+F5 可直接运行。
4. 通过 Ctrl+Shift+P 搜索 Run Task（运行任务），再输入 MVS，选择下表中的任务。若要重编译，请先关闭正在运行的同一配置的程序，避免链接器无法替换 EXE。

|目的|任务或调试配置|结果|
|---|---|---|
|普通编译|MVS: Build Debug|生成 EXE 和 PDB|
|运行自动化测试|MVS: Test Debug|依次配置、编译、执行 CTest，结果在终端|
|窗口验收|MVS: GUI Test Debug|先执行 CTest，再打开并自动操作窗口，观察结束后查看 build/vscode-gui/gui0.txt 和 PNG|
|发行版检查|MVS: Test Release|编译并执行 Release 测试，保留现有 dist|
|调试模型测试|F5 选择 模型测试 (checks)|在 tests/checks.cpp 下断点，默认只执行 model 部分|
|调试窗口验收|F5 选择 MineVision Studio (GUI 自动测试)|在 tests/gui.cpp 的 runGui 中下断点|

## 定位问题

- 运行与调试面板使用 .vscode/launch.json。编辑器右上角的单文件编译按钮不使用这个多目标工程。不要直接编译 main.cpp。
- 有红色波浪线时，先从命令面板执行 CMake: Configure，选择 win 以生成 IntelliSense 配置信息。
- launch.json 和任务中的 Qt、VTK 路径来自当前用户的 anaconda3/envs/mvs-sdk/Library。若改变 CMake 的 SDK，需同步改这两处。数据适配器默认用 mvs-python。无须修改全局 PATH。
- 确认测试总数为 4。若仅显示 model，请核对 build/win/CMakeCache.txt 中的 ADAPTER 路径。单独重跑读取测试可在集成终端使用 `ctest --test-dir build/win -C Debug -R adapters --output-on-failure`。
- 调试真实数据时在 src/session.cpp 的 Window::importFile 下断点，按 Ctrl+I 选择文件。检查点拾取则在 src/view.cpp 的 View::pick 下断点。
- 发布前用集成终端运行 `pwsh -File scripts/build.ps1 Release`，会更新 dist 下的发布目录。此命令不更新已有 ZIP。
