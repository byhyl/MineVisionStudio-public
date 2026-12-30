# CMake工程与依赖管理

CMakePresets.json 为 Visual Studio 17 2022 x64 多配置生成器设置 build/win。配置用 cmake --preset win，构建用 cmake --build --preset Release，测试用 ctest --test-dir build/win -C Release --output-on-failure。另有 Debug 和 RelWithDebInfo 预设。

cmake/sdk.cmake 显式选择同源导入库，接口目标 sdk 向下游传递头文件及链接依赖。缺少 VTK 组件会在配置阶段停止。未使用 vcpkg 自动安装。仅有 Release 第三方库，Debug 对业务代码启用 /Zi /Od，运行时仍为 /MD、QT_NO_DEBUG、_ITERATOR_DEBUG_LEVEL=0。不要在此配置下引入 /MDd 构建的容器跨库传参。

install 先放入 EXE、文档和资源。scripts/deploy.py 从程序及 Qt 插件递归检查 PE 普通导入表并复制 SDK DLL，系统 opengl32 留给 Windows。延迟加载依赖依靠运行验收，新增插件必须更新入口列表。重新发布优先用全新暂存目录，避免旧动态库遮蔽系统驱动。
