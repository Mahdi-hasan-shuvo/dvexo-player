# Contributing

Thank you for helping. Small, focused changes are the easiest to review. For anything large, open an issue first.

## Set up

Follow [Build from source](README.md#build-from-source). Then:

```powershell
python tools\make_samples.py                          # test media (needs ffmpeg; set DVEXO_FFMPEG to its path)
tools\dev.cmd cmake --preset debug                    # configure
tools\dev.cmd cmake --build --preset debug            # build
tools\dev.cmd ctest --preset debug -j 6               # all tests
build\debug\bin\test_core.exe -tc="*playlist*"        # one test case
```

`tools\dev.cmd` runs a command inside the Visual Studio environment. `player.exe --data-root <folder>` starts a separate copy with its own settings and cache, so tests never touch yours.

## Rules

- **The UI thread never waits.** File access, decoding, hashing and deleting go to `worker.exe` or a helper thread.
- **Deleting files:** Recycle Bin only, always confirmed, always leaving another copy. Add a test for any change here.
- **Performance:** run `python tests\perf\run_perf.py` when you touch startup, playback or drawing.
- **Privacy:** no network calls, accounts or telemetry.
- **Dependencies:** LGPL or more permissive only. Record new ones in [docs/DECISIONS.md](docs/DECISIONS.md).
- **Looks:** use the tokens in [docs/DESIGN_SYSTEM.md](docs/DESIGN_SYSTEM.md), not raw colours or sizes.
- **Style:** `clang-format` settings are in the repository. Warnings are errors.

Each folder in `src/` has a short README. Start with [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md).

By contributing you agree that your work is released under the [MIT license](LICENSE).
