# Quantum Break Raw Input Mouse Fix v1.1.0

## New: recoil smoothing

Contributed by [mdeford09](https://github.com/mdeford09), adapted from
[QBCamera](https://github.com/mdeford09/QBCamera) (MIT), pull request #1.

After a heavy pistol or shotgun shot, the camera returns from the kick in
steps at about 30 Hz, which is very visible on high refresh rate displays.
The plugin now smooths that return between the game's updates, on a
temporary copy of the rendered view. The kick itself, firing timing,
simulated aim and mouse input are unchanged; the displayed view can briefly
differ from the simulated aim during the recovery.

- Works while aiming with the right mouse button and firing with the left
  one, with raw input active. Controllers and remapped aim/fire buttons are
  not supported.
- Shots fired right after raising the sights are smoothed too, while the
  aim zoom is still easing in.
- On by default. **F7** toggles it for the session; `Enabled=0` under
  `[Recoil]` in `QBMouseFix.ini` turns it off at startup. Existing ini files
  work unchanged (the section is optional).
- After loading a level the plugin takes a few seconds to find the camera;
  a brief hitch is possible.
- With logging enabled, `QBCamera.log` beside the plugin shows `ACTIVE`
  once smoothing is running.

If you used the standalone `QBCamera.asi`, remove it: the plugin refuses to
run recoil smoothing while it is loaded. Move any backup copies of
`QBMouseFix.asi` out of the game folder as well (a renamed `.asi` still
loads).

## Compatibility

Unchanged: the Steam DirectX 11 build (`dx11\QuantumBreak.exe`, SHA-256
`2E3BAF80750F8462469FEE270B6054496BDA73DE541BB19E72AD1EA26DE4715B`). The
mouse fix still relies on per-hook byte patterns only. Recoil smoothing
additionally checks the exact files `QuantumBreak.exe`, `renderer_x64_f.dll`
and `rl_x64_f.dll`; on any other build it stays off and the mouse fix keeps
working.

## Release archives

- `QuantumBreak-RawInputMouseFix-v1.1.0-plugin-only.zip`: the ASI,
  configuration, project license, third-party notices (MinHook and QBCamera
  are compiled into the ASI), documentation, and payload hashes, for
  installations that already have an x64 ASI loader.
- `QuantumBreak-RawInputMouseFix-v1.1.0-with-Ultimate-ASI-Loader-v9.7.4.zip`:
  the same files plus Ultimate ASI Loader x64 v9.7.4 as `winmm.dll`.

Each archive contains `SHA256SUMS.txt`; each `.zip` has a `.zip.sha256` beside
it.
