# DVEXO Player

A fast, light Windows media player (video, audio, images). Native C++20 on libmpv, with a Direct2D UI. Offline, no telemetry.

## Build (one command)

Requirements: Windows 10/11 x64, Visual Studio 2022 Build Tools (C++ workload, Windows SDK), Python 3, Git, CMake 3.25+, Ninja.

```powershell
powershell -ExecutionPolicy Bypass -File tools\build.ps1            # release build + tests
powershell -ExecutionPolicy Bypass -File tools\build.ps1 -Config debug
```

Output: `build\<config>\bin\player.exe`. The first run fetches the pinned, checksum-verified libmpv into `.deps\` and bootstraps vcpkg.

## Layout

See `PROJECT_SPEC.md` §4 and `docs/ARCHITECTURE.md`. Decisions are in `docs/DECISIONS.md`, measurements in `docs/PERFORMANCE.md` and open questions in `QUESTIONS.md`.
