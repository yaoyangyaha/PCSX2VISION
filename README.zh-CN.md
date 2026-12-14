# PCSX2VISION — 集成 NVIDIA DLSS 和 AMD FSR 的 PS2 模拟器

[English](README.md) · **简体中文**

PCSX2VISION 是从开源 PlayStation 2 模拟器 [PCSX2](https://github.com/PCSX2/pcsx2) 派生的独立分支（Fork），面向 Windows x64。本项目参考了 [Veyra-NRVideo](https://github.com/Likely7/Veyra-NRVideo) 的实现，在 Direct3D 12 渲染器中加入了实验性的超分辨率和帧生成功能。

## 画面增强功能

- **超分辨率**：使用 NVIDIA DLSS（支持 DLSS 4 / 4.5 预设）或 AMD FSR（3.1 / 4.x）重建更高分辨率的画面，支持手动选择 **目标分辨率**（`窗口/显示器(自动)`、`1080p`、`1440p`、`2160p (4K UHD)`、`2×` / `3×` 源分辨率）。原生/低分辨率直接超分至 4K 时自动启用 **2-Pass 级联 AI 超分**，消除双线性预放大模糊；当内部分辨率已高于或等于目标分辨率时，改用线性光 **Lanczos-2 超采样 + DLAA / Native AA**。DLSS 还内置了随 **SR 锐化** 滑块实时生效的抗振铃 **RCAS 锐化**，在较低分辨率窗口下展示 4K 画面时会自动开启 **`4xRGSS` / `NxAGSS`** 超采样呈现以消除缩窗锯齿。
- **帧生成**：支持 NVIDIA DLSS 帧生成（`2×` / `3×` / `4×` 多帧生成）及 AMD FSR `2×` 帧生成，内置时间均匀调度与 VSync 队列保护机制，保证游戏仿真速度锁定 **100%**，并在 OSD 与底部状态栏实时显示合成后的 `[FG]` 输出帧率。帧生成和超分辨率可独立启用，也可混用不同厂商方案。
- **运动估计**：跟踪相邻画面中物体的移动。选择“自动”时，程序会优先使用 NVIDIA 硬件光流，不可用时自动回退至 GPU 计算着色器。

PCSX2VISION 从最终画面估算运动，并使用固定深度值。快速转动镜头时，物体边缘、字幕和游戏界面可能出现重影。遇到这种情况，可以先关闭帧生成再比较画面。

## 在 Windows x64 上开始使用

请准备支持 Direct3D 12 的显卡、兼容的驱动程序，以及[从自己的 PS2 主机导出的 BIOS](https://pcsx2.net/docs/setup/bios/)。游戏的基础兼容性可参考 [PCSX2 兼容性列表](https://pcsx2.net/compat/)。

1. 按下方说明构建程序。根据要启用的功能，将厂商提供的运行库放入下表所列目录。路径从 `PCSX2VISION.exe` 所在目录算起，仓库不包含这些 DLL。
2. 启动 `PCSX2VISION.exe`，在 **设置 → 图形 → 渲染器** 中选择 **Direct3D 12**（或 **自动**）。
3. 打开 **图形 → 后置处理 → AI 超分辨率与帧生成 (PCSX2VISION)**。两项功能默认关闭，建议先启用超分辨率，确认画面正常后再开启帧生成。

| 功能 | 目录 | 所需 DLL |
| --- | --- | --- |
| DLSS 超分辨率 | `vision/nvidia/` | `nvngx_dlss.dll` |
| DLSS 帧生成 | `vision/nvidia/` | `nvngx_dlssg.dll` |
| FSR 超分辨率 | `vision/amd/` | `amd_fidelityfx_loader_dx12.dll`、`amd_fidelityfx_upscaler_dx12.dll` |
| FSR 帧生成 | `vision/amd/` | `amd_fidelityfx_loader_dx12.dll`、`amd_fidelityfx_framegeneration_dx12.dll` |

- **已验证硬件**：已在 **NVIDIA GeForce RTX 3060 Ti** 和 **NVIDIA GeForce RTX 4070 Ti SUPER** 平台上完成测试，工作正常。
- DLSS 帧生成需要兼容的 GeForce RTX 40 系列或更新型号显卡（需开启 Windows 硬件加速 GPU 计划）。使用 RTX 3060 Ti 等 RTX 30 系显卡时，建议搭配 **NVIDIA DLSS 超分辨率 + AMD FSR 2× 帧生成**。
- **4K 清晰度推荐设置**：将 **目标分辨率** 设为 `2160p (4K UHD)` 时，建议把 PCSX2 **内部分辨率** 设为 **`2×–3×`**（或 `1× 原生` 触发 2-Pass AI 超分）并关闭 **FXAA**，以兼顾最佳锐利度与 100% 满速。更多预设与配置键值见[配置指南](VISION_SETUP.md)。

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
