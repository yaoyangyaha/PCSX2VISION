# PCSX2VISION — PS2 emulation with NVIDIA DLSS and AMD FSR

**English** · [简体中文](README.zh-CN.md)

PCSX2VISION is an independent Windows x64 fork of [PCSX2](https://github.com/PCSX2/pcsx2), the open-source PlayStation 2 emulator. It adds experimental super resolution and frame generation to the Direct3D 12 renderer. The integration draws on [Veyra-NRVideo](https://github.com/Likely7/Veyra-NRVideo) as a technical reference.

## What changes on screen

- **Super resolution** uses NVIDIA DLSS or AMD FSR to reconstruct a higher-resolution image. Start with **Quality** or choose **Native AA** to smooth edges at the original resolution.
- **Frame generation** inserts intermediate frames for smoother motion. It leaves game logic and input sampling at their original rates. You can choose it independently of super resolution.
- **Motion estimation** tracks movement between rendered frames. **Auto** uses NVIDIA Optical Flow when available and falls back to GPU compute shaders.

PCSX2VISION estimates motion from the final image and uses a fixed depth value. Fast camera movements, subtitles and HUD elements can show ghosting. If that happens, try disabling frame generation first.

## Get started on Windows x64

You need a Direct3D 12 GPU, a compatible driver and a [BIOS dumped from your own PS2](https://pcsx2.net/docs/setup/bios/). The [upstream compatibility list](https://pcsx2.net/compat/) covers base game emulation.

1. Build the emulator using the steps below. Place the official runtime DLLs for your chosen features in the folders shown relative to `PCSX2VISION.exe`. The repository does not include these DLLs.
2. Start `PCSX2VISION.exe` and select **Direct3D 12** under **Settings → Graphics → Renderer**.
3. Open **Graphics → Post-Processing → AI Super Resolution & Frame Generation (PCSX2VISION)**. Both features are off by default. Enable super resolution first, then try frame generation.

| Feature | Folder | Required DLLs |
| --- | --- | --- |
| DLSS Super Resolution | `vision/nvidia/` | `nvngx_dlss.dll` |
| DLSS Frame Generation | `vision/nvidia/` | `nvngx_dlssg.dll` |
| FSR Super Resolution | `vision/amd/` | `amd_fidelityfx_loader_dx12.dll`, `amd_fidelityfx_upscaler_dx12.dll` |
| FSR Frame Generation | `vision/amd/` | `amd_fidelityfx_loader_dx12.dll`, `amd_fidelityfx_framegeneration_dx12.dll` |

DLSS Frame Generation requires a compatible GeForce RTX 40 series or newer GPU. On an RTX 3060 Ti, you can try DLSS Super Resolution with AMD FSR 2× frame generation. See the [configuration guide in Chinese](VISION_SETUP.md) for presets and per-game settings.

## Build from source

Install Visual Studio with **Desktop development with C++**, a Windows SDK, CMake and Ninja. Extract the [PCSX2 Windows x64 dependencies](https://github.com/PCSX2/pcsx2-windows-dependencies/releases/tag/latest-windows-dependencies) into `deps/` so that `deps/bin/` and `deps/include/` exist. Run these commands from the repository root in an **x64 Native Tools Command Prompt**.

```bat
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="%CD%\deps" -DDISABLE_ADVANCE_SIMD=ON
cmake --build build --config Release
cmake --install build --config Release
```

The installed executable is `bin\PCSX2VISION.exe`.

## License

PCSX2VISION continues under the [GNU GPL v3 or later](COPYING.GPLv3). Third-party runtime libraries have their own licenses.
