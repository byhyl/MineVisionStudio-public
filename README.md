# 矿境 MineVision Studio

面向露天矿的 Windows 桌面平台，支持在同一工程中浏览点云、正射影像、高程栅格和矢量数据。可通过多视口对照、相机联动、标量着色和原始点回查分析矿区地形。

**V2.0 验证版** · C++20 / Qt 6 / VTK 9.6 / Python

## 构建与运行

默认 Conda 环境名为 `mvs-sdk` 和 `mvs-python`。外部数据回归需要自行准备与测试条件匹配的文件，目录结构见 [验证脚本](scripts/verify-real.ps1)。运行前设置环境变量 `MVS_DOM_CENTER`（中心像素，例如 `10, 20, 30, 255`）与 `MVS_DEM_CENTER`（中心高程，例如 `100.250`），格式须与界面显示一致。历史测试结果仅供参考。

按[编译部署说明](docs/V2/16_编译部署说明.md)准备 Windows x64 工具链、Qt、VTK 和 Python 环境后，在项目根目录运行以下 PowerShell 命令。

```powershell
./scripts/build.ps1 -Config Release
./dist/MineVisionStudio_V2/MineVisionStudio.exe
```

[总体架构](docs/V2/03_总体软件架构.md) · [功能测试](docs/V2/17_功能测试报告.md) · [已知限制](docs/V2/19_已知问题与后续计划.md) · [升级报告](docs/V2/20_V2升级总报告.md)

仓库包含源码、构建脚本、合成样例及测试代码。真实矿区数据、运行截图、原始测试日志和本机编译产物保留在本地，文档中的相关文件链接仅适用于原验证工作区。

## 早期版本说明

### MineVision Studio 0.2.0

Windows x64 矿山三维桌面工作台。构建命令 `pwsh -File scripts/build.ps1 Release`。启动 `dist/MineVisionStudio_V0.2.0/MineVisionStudio.exe`。

[操作手册](docs/v0.2/17_软件使用手册.md) · [支持矩阵](docs/v0.2/07_多源数据格式支持矩阵.md) · [部署](docs/v0.2/16_第三方依赖与部署说明.md) · [验收](docs/v0.2/19_V0.2最终验收报告.md)

## 历史版本

### MineVision Studio 0.1.0

Windows 原生矿山三维研究工作台。直接启动 dist/MineVisionStudio_V0.1.0/MineVisionStudio.exe。内置台阶和灰度影像均为模拟示例。

- 操作见 [指南](docs/16_软件使用说明.md)
- 环境见 [部署说明](docs/01_开发环境部署说明.md)
- 验收见 [测试报告](docs/12_测试与验收报告.md) 和 [性能记录](docs/13_性能测试报告.md)
- 开发进度在 [状态文件](DEVELOPMENT_STATUS.md)
