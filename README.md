# Quantum Break Raw Input Mouse Fix

> [!WARNING]
> This patch has been pretty much entirely been generated using AI; 
> I won't and will never claim to have enough knowledge or expertise to do this 
> kind of reverse-engineering by myself; I've tested a couple hours of gameplay and so far spotted 
> no major issues (on my machine ofc, if you have issues feel free to open an Issue)
> this patch currently probably only works for the latest Steam version of the game.
> If you're interested and want more (human generated) info, I have a blog post [here](https://slop-blog.enkhayzomachines.net/posts/quantum-break-raw-input-mouse-fix) :)
> 
> Special thanks to [mdeford09's fork](https://github.com/mdeford09/QuantumBreak-RawInputMouseFix) and his opened PR for fixing the recoil stutter issue :)

An ASI plugin for the PC version of Quantum Break that fixes the stepped,
low-rate feel of turning the camera with the mouse, lowers input latency, and
adds precise mouse sensitivity settings.

Current release: **v1.1.0**

## What it fixes

- **Stepped mouse look.** The game registers for raw mouse input, but it only
  receives `WM_INPUT` when its window thread processes messages, about 115
  times per second and out of step with the frame rate. At ~180 FPS only
  about half of the frames got any camera rotation; the rest got none and the
  next got double. Keyboard movement was unaffected, which is why strafing
  looked smoother than turning. The plugin reads the mouse on a dedicated
  thread at the mouse's full polling rate and feeds every report to the game
  each time it reads input, so the camera turns on every frame.
- **Input latency.** The game never sets DXGI's maximum frame latency, so up to
  3 frames can be queued ahead of the GPU. The plugin sets it to 1.
- **Sensitivity.** The in-game setting only has 10% steps. The plugin adds float
  multipliers: global, horizontal and vertical, and separate values while
  aiming that fade in and out with the game's aim zoom.
- **Stepped recoil recovery** (since v1.1.0, by
  [mdeford09](https://github.com/mdeford09)). After a heavy pistol or shotgun
  shot the camera returns in ~30 Hz steps, which shows at high frame rates.
  The plugin smooths the visible return between the game's updates. See
  [Recoil smoothing](#recoil-smoothing).

## Compatibility

| Build | `QuantumBreak.exe` SHA-256 | Status |
| --- | --- | --- |
| Steam, DirectX 11 (`dx11` folder, October 2016) | `2E3BAF80750F8462469FEE270B6054496BDA73DE541BB19E72AD1EA26DE4715B` | Tested |
| Microsoft Store / Xbox app, DirectX 12 | | Not supported |

The mouse fix uses signatures. Recoil smoothing also checks file hashes for
`QuantumBreak.exe`, `renderer_x64_f.dll` and `rl_x64_f.dll`. The executable is
wrapped in SteamStub DRM, so its code is still encrypted when ASI plugins load.
The plugin therefore only redirects two imports at load time
(`RegisterRawInputDevices`, `EnumDisplaySettingsA`); the first call through
either one comes from decrypted game code, and that's when it installs its code
hooks. Each hook site is found by its byte pattern and checked once. A site
that doesn't match is skipped and logged, and the game runs unmodified.

## Recoil smoothing

Adapted from [QBCamera](https://github.com/mdeford09/QBCamera) by mdeford09
with AI assistance. The integrated version reads mouse counters directly
from QBMouseFix. Existing INI files work without a `[Recoil]` section.

With raw input active, hold the right mouse button to aim and click the left
button to fire. If you lower the sights immediately, the plugin can still
match a recent aimed click to a delayed kick for up to 150 ms after the last
aimed sample. A confirmed recovery can finish with aim released while the
camera and weapon timers stay valid.

After a heavy pistol or shotgun blast, the camera normally returns in steps
at about 30 Hz. The plugin smooths this movement on a temporary copy of the
rendered view. The initial kick, simulated aim and firing timing are unchanged.
The displayed view can briefly differ from simulated aim. Controllers and
remapped aim or fire buttons are unsupported. Allow a few seconds for the
plugin to find the camera after a level change. This may cause a brief hitch.

Set `Enabled=0` under `[Recoil]` and restart to disable the feature entirely.
With logging enabled, check `QBCamera.log` for `ACTIVE` after entering gameplay.
F7 toggles smoothing silently. Optional diagnostic captures use audible
cues and are disabled by default. See the sample INI.
Recoil hotkeys yield to existing mouse, latency and reload bindings.
F10 continues to reload sensitivity settings only.

## Install

If upgrading, close the game and move standalone `QBCamera.asi` and any
backup copies of `QBMouseFix.asi` out of the game directory first. Renaming
a backup while keeping the `.asi` extension can load both copies. Keep your
existing `QBMouseFix.ini` to preserve custom settings.

Download a release archive:

- **with Ultimate ASI Loader**: copy `winmm.dll`, `QBMouseFix.asi` and
  `QBMouseFix.ini` into `...\steamapps\common\QuantumBreak\dx11\`.
- **plugin only**: if you already have an x64 ASI loader for the game, copy only
  `QBMouseFix.asi` and `QBMouseFix.ini`.

Launch the game normally. Everything is enabled by default. `README.txt` in the
archive covers installation, hotkeys and uninstallation; every setting is
described in `QBMouseFix.ini`.

| Key | Effect (only while the game is focused) |
| --- | --- |
| F7 | Toggle recoil smoothing for this session |
| F8 | Mouse fix off/on (off = the game's original mouse input) |
| F9 | Frame latency: the fix's value (1) / the game's (3) |
| F10 | Re-read `[Sensitivity]` from the ini |

## How it works

| Part | Where | What |
| --- | --- | --- |
| Raw input reader | `src/rawinput.cpp` | A high-priority thread with a message-only window takes the process' mouse raw-input registration (`RIDEV_INPUTSINK`; the keyboard stays with the game) and accumulates every report. |
| Input latch hook | `src/mousefix.cpp` | Right before the game's keyboard/mouse device latches its per-pass mouse delta, the plugin delivers everything the reader received through the device's own raw-input handler. Deltas latched on passes without a world update are carried into the next latch, because the game reads look input from a per-frame peak-hold table that would otherwise keep only one of several feeds. |
| Mouse aim hook | `src/mousefix.cpp` | Scales the yaw/pitch speed of the game's mouse-aim function by the `[Sensitivity]` multipliers, blended by the camera zoom it already reads. |
| Frame latency | `src/latency.cpp` | Import hooks on the renderer's `D3D11CreateDevice(AndSwapChain)` call `IDXGIDevice1::SetMaximumFrameLatency`. |
| Recoil smoothing | `src/recoil/` | Matches the camera and weapon timers, then interpolates the visible recovery between simulation updates. |
| Bootstrap | `src/main.cpp` | The SteamStub-safe deferred install described above. |

## Offline recoil tests

Run `ASAN_OPTIONS=detect_leaks=0 python3 -B tests/recoil/test.py` from the
repository root on Linux with GCC and Python 3.10+. These tests simulate the
Windows APIs and mouse input state. They do not exercise live Windows hooks.
For an in-game check compare F7 on/off with both weapons, test a level change,
and verify F8, F9 and F10 retain their original functions.

## Build

Install Visual Studio 2022 or newer with the **Desktop development with C++**
workload, then run:

```bat
build.cmd
```

It configures and builds `build\Release\QBMouseFix.asi` with CMake (the copy
bundled with Visual Studio is used). The CRT is linked statically, so no
Visual C++ redistributable is needed. MinHook 1.3.4 is vendored in
`third_party/minhook`.

To make the release archives in `dist\` (the version comes from
`CMakeLists.txt`):

```powershell
.\package-release.ps1 -LoaderPath <path to Ultimate ASI Loader v9.7.4 NoPDB x64 dinput8.dll>
```

Without `-LoaderPath` only the plugin-only archive is made.

## License

MIT, see [LICENSE](LICENSE). Includes QBCamera (MIT), MinHook (BSD 2-Clause) and,
in the convenience archive, Ultimate ASI Loader (MIT); see
[THIRD-PARTY-NOTICES.txt](THIRD-PARTY-NOTICES.txt).

## Misc

For more game fixes, visit: https://slop-blog.enkhayzomachines.net/fixes :)
