# PCSX2VISION — NVIDIA DLSS & AMD FSR Integration Guide

**PCSX2VISION** 是基于开源 PS2 模拟器 PCSX2 定制增强分支，在 Direct3D 12 渲染后端中原生集成了 **NVIDIA DLSS 超分辨率 / 帧生成 (含 DLSS 4/4.5 与多帧生成 2x–4x)** 与 **AMD FSR 超分辨率 / 帧生成 (FSR 3.1 / 4.x)**，并结合了硬件 **NVIDIA Optical Flow** 与通用 **GPU 计算光流** 运动矢量估算。

---

## 一、 功能概览 / Features

- **Super Resolution (超分辨率 / AI 抗锯齿)**：
  - 支持 **Target Resolution (目标分辨率)**：`Window / Display (Auto)`、`1080p`、`1440p`、`2160p (4K UHD)`、`2x Source`、`3x Source`。低分辨率或原生 `1x` 画面直接超分至 4K 时自动启用 **2-Pass 级联 AI 超分**；高内部分辨率高于目标分辨率时自动启用线性光 **Lanczos-2 + DLAA / Native AA**，且窗口缩小展示时自动采用 **`4xRGSS` / `NxAGSS`** 超采样呈现。
  - **NVIDIA DLSS**：支持 Preset K (DLSS 4)、Preset M (DLSS 4.5)、Preset L (DLSS 4.5 Ultra Performance)，支持 `Native AA`（原生抗锯齿）、`Quality`、`Balanced`、`Performance`、`Ultra Performance` 与融合在转换 Pass 中的抗振铃 **RCAS 锐化** (`SR Sharpness`)。
  - **AMD FSR**：基于 FidelityFX API 2.x（兼容 `FSR 3.1` 与 `FSR 4.x`），支持自适应版本检索排序、原生 RCAS 锐化及与 DLSS 一致的质量档位。
- **Frame Generation (帧生成)**：
  - **NVIDIA DLSS Frame Generation**：支持 `2x` 以及 RTX 50 系列多帧生成（`3x` / `4x` MFG），需要开启 Windows 硬件加速 GPU 计划 (HAGS)。
  - **AMD FSR Frame Generation**：支持 `2x` 帧生成（通过 `FFX_FRAMEGENERATION_FLAG_NO_SWAPCHAIN_CONTEXT_NOTIFY` 无交换链侵入式离屏生成并由 PCSX2VISION 队列按子帧时间均匀调度呈现，仿真速度保持 `100%` 并实时展示 `[FG]` 翻倍帧率）。
- **Motion Estimation (运动矢量估计)**：
  - **Auto (自动)**：在 NVIDIA 显卡上优先使用硬件 **NVIDIA Optical Flow SDK 5.0** (`nvofapi64.dll`)，其余 GPU 或回退模式自动使用基于 D3D12 Compute Shader 的双尺度金字塔 GPU 计算光流 (`VisionComputeShaders`)。
  - 支持在设置中手动切换 `NVIDIA Optical Flow`、`GPU Compute Optical Flow` 或 `Disabled`。
- **已验证硬件 / Tested Hardware**：已在 **NVIDIA GeForce RTX 3060 Ti** 与 **NVIDIA GeForce RTX 4070 Ti SUPER** 上完成测试验证。

---

## 二、 用户设置入口 / UI Settings Location

打开 **PCSX2VISION**：
- **桌面界面 (Qt)**：`设置 (Settings)` → `图形 (Graphics)` → `后置处理 (Post-Processing)` → **`AI 超分辨率与帧生成 (PCSX2VISION)`**
- **大屏界面 (FullscreenUI / ImGui)**：`图形设置` → `后置处理` → **`AI 超分辨率与帧生成 (PCSX2VISION)`**
- **图形 API 要求**：Windows 下的 `自动 (默认)`（在现代 NVIDIA/AMD/Intel 显卡上默认选择 Direct3D 12）或手动选择 `Direct3D 12`。

所有新界面文本与屏幕提示 (OSD) 均已适配多语言翻译（包括简体中文 `zh-CN`、繁体中文 `zh-TW`、日语 `ja-JP`、韩语 `ko-KR` 及英文）。

---

## 三、 运行时 DLL 放置说明 / Runtime DLL Placement

为保证编译和仓库轻量化，PCSX2VISION 通过 ABI 动态加载运行时库，请将对应厂商的官方 DLL 放在 **`PCSX2VISION.exe` 同级目录**（或 PCSX2 数据目录 `DataRoot`）下的子目录中：

### NVIDIA DLSS 目录 (`vision/nvidia/`)
```text
<PCSX2VISION.exe 所在目录>/
└── vision/
    └── nvidia/
        ├── nvngx_dlss.dll      # NVIDIA DLSS Super Resolution 运行时
        └── nvngx_dlssg.dll     # NVIDIA DLSS Frame Generation 运行时
```
> 注：驱动级核心库 `_nvngx.dll` 与 `nvofapi64.dll` 会自动从 NVIDIA 显卡驱动注册表路径及 `System32` 中检索加载（也可在需要覆盖时放入 `vision/nvidia/`）。

### AMD FidelityFX 目录 (`vision/amd/`)
```text
<PCSX2VISION.exe 所在目录>/
└── vision/
    └── amd/
        ├── amd_fidelityfx_loader_dx12.dll           # 必需：FidelityFX API 2.x Loader
        ├── amd_fidelityfx_upscaler_dx12.dll         # FSR 超分辨率驱动模块
        └── amd_fidelityfx_framegeneration_dx12.dll  # FSR 帧生成驱动模块
```

---

## 四、 从源码构建 (Windows) / Building from Source

### 1. 准备依赖库 (`deps/`)
PCSX2VISION 依赖 PCSX2 官方 Windows 预编译依赖包（Qt6、SDL3、FFmpeg、DirectX-Headers 等）：
从 [PCSX2 官方依赖发布页](https://github.com/PCSX2/pcsx2-windows-dependencies/releases/tag/latest-windows-dependencies) 下载 Windows x64 依赖包，并解压到 `PCSX2VISION\deps\`。

### 2. CMake + Ninja 构建命令示例
在 Visual Studio 的 x64 本机工具命令提示符中进入仓库根目录，执行以下命令。
```bat
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="%CD%\deps" -DDISABLE_ADVANCE_SIMD=ON
cmake --build build --config Release
cmake --install build --config Release
```

### 3. 可选官方 SDK 头文件参数 / Optional SDK Header CMake Options
PCSX2VISION 已内置二进制兼容的 `VisionNgxApi.h`、`VisionFfxApi.h` 与 `VisionNvofApi.h` ABI 定义，无需官方 SDK 即可直接编译。如果希望针对本地官方 SDK 头文件编译，可传入以下 CMake 参数：
- `-DPCSX2VISION_DLSS_SDK_ROOT="<path-to-DLSS-SDK>"`（定义 `PCSX2VISION_HAS_NGX_SDK_HEADERS=1`）
- `-DPCSX2VISION_FIDELITYFX_SDK_ROOT="<path-to-FidelityFX-SDK>"`（定义 `PCSX2VISION_HAS_FFX_SDK_HEADERS=1`）
- `-DPCSX2VISION_NVOF_SDK_ROOT="<path-to-OpticalFlow-SDK>"`（定义 `PCSX2VISION_HAS_NVOF_SDK_HEADERS=1`）

### 4. Visual Studio 工程构建
也可使用根目录解决方案 `PCSX2_qt.slnx`（目标输出已配置为 `PCSX2VISION-*.exe`）。

---

## 五、 配置文件键值说明 / Configuration Keys (`EmuCore/GS`)

配置文件（`PCSX2.ini` 及游戏独立配置）的 `[EmuCore/GS]` 节下保存以下选项：
- `VisionSRMode`: `0` = Disabled, `1` = NVIDIA DLSS, `2` = AMD FSR
- `VisionSRTargetRes`: `0` = Window/Auto, `1` = 1080p, `2` = 1440p, `3` = 2160p (4K UHD), `4` = 2x Source, `5` = 3x Source
- `VisionSRQuality`: `0` = Native AA, `1` = Quality, `2` = Balanced, `3` = Performance, `4` = Ultra Performance
- `VisionSRSharpness`: `0`–`100`（默认 `50`）
- `VisionDLSSModel`: `0` = Preset K (DLSS 4), `1` = Preset M (DLSS 4.5), `2` = Preset L (DLSS 4.5 Ultra Perf)
- `VisionFSRVersion`: `0` = Auto, `1` = FSR 3.1, `2` = FSR 4.x
- `VisionFGMode`: `0` = Disabled, `1` = NVIDIA DLSS FG, `2` = AMD FSR FG
- `VisionFGMultiplier`: `2`–`4`（默认 `2`，`3`/`4` 用于 DLSS MFG）
- `VisionOpticalFlowMode`: `0` = Auto, `1` = NVIDIA Optical Flow, `2` = GPU Compute Optical Flow, `3` = Disabled
