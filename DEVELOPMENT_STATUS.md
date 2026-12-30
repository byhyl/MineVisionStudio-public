# V0.1.0
P01 环境检查完成，最小渲染验证中。MSVC 14.44 / Qt 6.11.1 / VTK 9.6.2，复用 mvs-sdk。数据目录未找到，采用模拟台阶。
P01 通过。cmake -S tests/probe -B build/probe -G "Visual Studio 17 2022" -A x64 后 cmake --build build/probe --config Release。P02 已建立，下一步数据与渲染。
P10/P11 模型、项目序列化、读取器已通过 Release checks 和三类生成文件验证。P06/P07 编译中。
P03–P09、P11–14 窗口及任务接线中。scene 编译通过，待整机运行。
Release 首次整机验收退出 0，三次相机恢复，模拟点 900000；见 docs/screenshots/gui0.txt。已修正小屏和坡道，部署脚本解析 94 DLL，复验中。
Debug 和 Release 通过，发布包移除 Mesa 替代库，干净路径确认 NVIDIA 加载。首轮提交速度无效，改用 frameSwapped。
Release/Debug 4 项 CTest 均通过。首次等待帧交换使用隐藏窗口超时，改用正常窗口通过，追加逐帧像素比对和 GUI 适配器验证。

## 当前交付状态
P19/P20 本机归档完成，CONDITIONAL_PASS。可执行文件 dist/MineVisionStudio_V0.1.0/MineVisionStudio.exe。无需激活环境启动。最终 92 个随包 DLL 含 6 个插件。本机干净进程普通启动、关闭、Debug 与 Release GUI、125% 测试退出 0。四档模拟性能每档 40/40 画面变化，见 docs/testing。没有未解决的构建阻断。
构建目录 build/win。命令 cmake --preset win，cmake --build --preset Release 或 Debug，ctest --test-dir build/win -C Release，cmake --install build/win --config Release --prefix dist/MineVisionStudio_V0.1.0，再用 mvs-sdk Python 执行 scripts/deploy.py。可用 pwsh -File scripts/build.ps1 Release 一次执行。GUI 复验见 scripts/verify.ps1。
架构决定和问题见 docs/development，优先处理 docs/14 与 15 中的真实切片、预览数值、工作空间和内存限制。未发现 D 盘目标矿区目录，未进行实测地理精度验收。
