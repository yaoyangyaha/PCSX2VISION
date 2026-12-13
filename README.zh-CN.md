# PCSX2VISION — 集成 NVIDIA DLSS 和 AMD FSR 的 PS2 模拟器

[English](README.md) · **简体中文**

PCSX2VISION 是从开源 PlayStation 2 模拟器 [PCSX2](https://github.com/PCSX2/pcsx2) 派生的独立分支（Fork），面向 Windows x64。本项目参考了 [Veyra-NRVideo](https://github.com/Likely7/Veyra-NRVideo) 的实现，在 Direct3D 12 渲染器中加入了实验性的超分辨率和帧生成功能。

## 画面增强功能

- **超分辨率**使用 NVIDIA DLSS 或 AMD FSR 重建更高分辨率的画面。建议先试用“质量”档。如果想在原分辨率下平滑锯齿，可选择原生抗锯齿（Native AA）。
- **帧生成**在相邻画面之间插入中间帧，让运动看起来更流畅。游戏逻辑与输入采样仍按原有速率运行。帧生成和超分辨率可以分别选择，也可以混用不同厂商的方案。
- **运动估计**跟踪相邻画面中物体的移动。选择“自动”时，程序会优先使用 NVIDIA 硬件光流，不可用时改用 GPU 计算着色器。

PCSX2VISION 从最终画面估算运动，并使用固定深度值。快速转动镜头时，物体边缘、字幕和游戏界面可能出现重影。遇到这种情况，可以先关闭帧生成再比较画面。

## 在 Windows x64 上开始使用

请准备支持 Direct3D 12 的显卡、兼容的驱动程序，以及[从自己的 PS2 主机导出的 BIOS](https://pcsx2.net/docs/setup/bios/)。游戏的基础兼容性可参考 [PCSX2 兼容性列表](https://pcsx2.net/compat/)。

1. 按下方说明构建程序。根据要启用的功能，将厂商提供的运行库放入下表所列目录。路径从 `PCSX2VISION.exe` 所在目录算起，仓库不包含这些 DLL。
2. 启动 `PCSX2VISION.exe`，在 **设置 → 图形 → 渲染器** 中选择 **Direct3D 12**。
3. 打开 **图形 → 后置处理 → AI 超分辨率与帧生成 (PCSX2VISION)**。两项功能默认关闭，建议先启用超分辨率，确认画面正常后再开启帧生成。

| 功能 | 目录 | 所需 DLL |
| --- | --- | --- |
| DLSS 超分辨率 | `vision/nvidia/` | `nvngx_dlss.dll` |
| DLSS 帧生成 | `vision/nvidia/` | `nvngx_dlssg.dll` |
| FSR 超分辨率 | `vision/amd/` | `amd_fidelityfx_loader_dx12.dll`、`amd_fidelityfx_upscaler_dx12.dll` |
| FSR 帧生成 | `vision/amd/` | `amd_fidelityfx_loader_dx12.dll`、`amd_fidelityfx_framegeneration_dx12.dll` |

DLSS 帧生成需要兼容的 GeForce RTX 40 系列或更新型号的显卡。具体针对显卡性能对标的配置详见[配置指南](VISION_SETUP.md)。
已在 Nvidia GeForce 4070ti super 以及 Nvidia GeForce 3060ti 平台上测试，工作正常

## 从源码构建

安装 Visual Studio，勾选“使用 C++ 的桌面开发”，并安装 Windows SDK、CMake 和 Ninja。将 [PCSX2 Windows x64 依赖包](https://github.com/PCSX2/pcsx2-windows-dependencies/releases/tag/latest-windows-dependencies) 解压至 `deps/`，确认其中有 `bin/` 和 `include/`。使用 Visual Studio 的 **x64 本机工具命令提示符**，在仓库根目录执行以下命令。

```bat
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="%CD%\deps" -DDISABLE_ADVANCE_SIMD=ON
cmake --build build --config Release
cmake --install build --config Release
```

安装完成后，主程序位于 `bin\PCSX2VISION.exe`。

## 许可证

PCSX2VISION 沿用 [GNU GPL 第 3 版或更高版本](COPYING.GPLv3)。第三方运行库适用各自的许可条款。
