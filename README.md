# AutoDDC — Lightweight Ambient Screen Brightness Controller

**English** | [Tiếng Việt](README.vi.md)

An ultra-lightweight native Windows C++20 utility (Win32 API + Media Foundation + DXVA2) that automatically adjusts the brightness of multiple external monitors via **DDC/CI** based on ambient room lighting measured from your **webcam**.

## Why AutoDDC is Ultra-Lightweight

- **Zero heavy runtimes** (no Electron, no Python/OpenCV, no .NET, no Qt) — standalone static executable is only **~320 KB** and uses **~3.8 MB Private RAM** in the background.
- **Lightest native camera stream**: automatically selects uncompressed YUV (`YUY2` / `NV12` / `I420`) at the lowest resolution & frame rate (e.g., `160x120` or `320x240`), reading the luminance (`Y`) channel directly with zero JPEG/RGB decoding.
- **No GPU/D3D11 overhead**: disables Media Foundation hardware transforms (`MF_READWRITE_ENABLE_HARDWARE_TRANSFORMS = FALSE`) to avoid allocating ~15–30 MB of GPU context memory.
- **Sparse grid sampling (~1,200 pixels)**: computes frame brightness in under 5 microseconds.
- **Auto-Exposure Compensation**: reads hardware exposure EV via `IAMCameraControl` (`EV_scene = log2(Y) - exposure`) so ambient readings stay accurate in both dark and bright rooms even when webcam auto-exposure is active.
- **0% CPU when idle in System Tray**: UI timers stop completely when minimized to tray; the camera is released immediately (turning off the webcam LED) when paused or when the display turns off.

## Key Features

- **Multi-monitor DDC/CI luminance matching (nits)**: reads real EDID monitor names (`QueryDisplayConfig`) and maps target luminance (in nits) to each monitor's individual DDC% using per-monitor `Max nit`, `Min nit`, and `Offset` (with ceiling locked to the brightest monitor).
- **Tray icon scroll-wheel offset control**: hover over the numeric offset icon in the System Tray and scroll up/down (`±3%` per notch) with an instant lightweight OSD pill — hooks mouse input **only** while hovering the tray icon.
- **Numeric offset tray icon**: displays your live offset (`0`, `+3`, `-6`, ...) directly in the tray with color-coded feedback.
- **Smooth & flicker-free**: EMA smoothing, perceptual brightness curve, hysteresis deadband, and gentle DDC stepping.
- **Bilingual UI**: English (default) & Vietnamese, switchable live in the Control Panel.

## Project Structure

```text
├── src/
│   ├── main.cpp               # WinMain entry point, single-instance mutex
│   ├── i18n.h                 # Zero-allocation EN/VI string table
│   ├── config.h / .cpp        # INI config persistence & Windows autostart
│   ├── ddc_controller.h/.cpp  # Multi-monitor DDC/CI (DXVA2) + EDID names + nit mapping
│   ├── camera_sensor.h/.cpp   # Low-FPS Media Foundation light sensor + EV compensation
│   ├── brightness_engine.h/.cpp # EMA filter, perceptual curve, background worker
│   └── ui_window.h / .cpp     # Compact Win32 UI, numeric tray icon, hover scroll OSD
├── res/
│   ├── app.manifest           # PerMonitorV2 DPI awareness + Common Controls v6
│   └── app.rc                 # Resource script embedding manifest
├── build.ps1                  # One-command MSYS2 g++ build script
└── README.md
```

## Build Instructions

Requires MSYS2 UCRT64 (`g++`, `windres`) in `PATH`.

```powershell
# Release build (optimized size, static linking, standalone .exe)
powershell -ExecutionPolicy Bypass -File .\build.ps1

# Debug build
powershell -ExecutionPolicy Bypass -File .\build.ps1 -DebugBuild
```

## Usage

1. Make sure **DDC/CI** is enabled in your external monitor's OSD menu.
2. Run `AutoDDC.exe` (download from [Releases](https://github.com/badat16/auto-ddc/releases) or build from source).
3. Configure in the compact Control Panel:
   - **Per-Monitor Luminance Matching (nits)**: select each monitor, set its `Max nit` (e.g., `350` for primary, `250` for secondary), `Min nit`, and fine `Offset (%)`, then click **Save**.
   - **Auto-Brightness Tuning**: adjust `Min`/`Max` brightness, global `Offset`, `Sample interval`, `Smoothing`, and `Deadband`.
   - **Language**: switch live between `English` and `Tiếng Việt`.
4. Close (`X`) or click **Hide to Tray** to run silently in the background:
   - **Hover & scroll wheel** over the tray icon to quickly adjust brightness offset (`±3%`).
   - **Left-click** the tray icon to toggle the Control Panel; **Right-click** for quick actions (Pause/Resume, Rescan, Start with Windows, Exit).

## Configuration File

Settings are saved automatically in `autoddc.ini` alongside `AutoDDC.exe`.
Pass `--minimized` on the command line to start hidden directly in the System Tray.
