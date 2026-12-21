# Technology decisions

Researched 2026-12-20. Each entry gives the choice, why, and the license. Anything that needs the owner's sign-off is parked in `QUESTIONS.md`.

## D1. UI: native Win32 + Direct2D/DirectWrite + DirectComposition (deviation from Qt 6 QML)

The spec allows a native option if it meets the budgets better. It does:

| | Qt 6 Quick | Native Win32/D2D |
|---|---|---|
| Deploy size | ~59 MB for a Quick hello-world after windeployqt (2025 measurement). With libmpv (~100 MB uncompressed) the 80 MB installer target is out of reach. | ~1 MB of our code. Everything else is part of Windows. |
| Idle RAM | ~13 MB for a hello-world, more with real QML scenes and the scene-graph thread | A few MB above the D3D/DComp baseline |
| Cold start | QML engine plus plugin loading | No interpreter. The window can show before mpv loads. |
| Toolchain | Qt not installed here (multi-GB download) | MSVC + Windows SDK, already present |
| Bangla | Good (HarfBuzz) | Good. DirectWrite shapes Bengali natively. Custom font fallback to the bundled Noto Sans Bengali. |

Cost: more hand-written UI code (layout, hit testing, animation). This is contained in `src/ui` behind a small retained-mode widget layer, and every visual value comes from `src/ui/tokens.h` (which mirrors `docs/DESIGN_SYSTEM.md`).

Consequence: the `src/ui/qml/` folder stays, but it holds only a README saying no QML is used. Parked as Q1.

## D2. Playback: libmpv (client API 2.7), embedded with `wid`, overlay through DirectComposition

- libmpv's render API offers OpenGL, SW and a new D3D11 backend. The prebuilt dev package does **not** ship `render_d3d11.h`, and guessing struct layouts is unsafe. OpenGL via WGL would force a GL path and lose mpv's well-tested D3D11 flip-model swapchain.
- Chosen: mpv renders with `vo=gpu-next`, `gpu-api=d3d11`, `hwdec=auto-safe` into a child HWND that we own and keep **disabled**. Windows does not hit-test disabled windows or their children, so all mouse and keyboard input reaches our main window. The overlay UI is a DirectComposition visual tree on the main window, created with `topmost = TRUE`, so it composes above the child swapchain at no extra cost while the UI is still.
- Hardware decoding: `hwdec=auto-safe`, which falls back to software automatically.
- Pitch-correct speed: mpv's `scaletempo2` audio filter (the default for speed changes since 0.34).

## D3. libmpv binary: zhongfly/mpv-winbuild `mpv-dev-lgpl-x86_64` (pinned 2026-12-19, sha256 pinned in `tools/fetch_deps.py`)

- An LGPLv2.1+ build (mpv `-Dgpl=false`, FFmpeg statically linked under LGPLv3). The maintainer states they cannot guarantee every GPL component is excluded. Parked as Q2 (option: build libmpv ourselves in CI).
- MSVC import library: `tools/fetch_deps.py` writes `mpv.def` from the DLL's export table, and CMake runs `lib.exe` on it.
- License: LGPL-2.1+ / LGPL-3.0 (FFmpeg). Dynamically linked. Notices ship in `installer/licenses/` and in About > Licenses.

## D4. No separate FFmpeg shared libraries (deviation)

The spec puts FFmpeg libs in helpers and the shell extension. The LGPL shared FFmpeg 8.1 build is 179 MB uncompressed, and libmpv already contains the same FFmpeg. So:
- `worker.exe` and `thumbhost.dll` use libmpv's software render API (`vo=libmpv`, `MPV_RENDER_API_TYPE_SW`): frames are rendered straight into a small BGRA buffer in memory, with no window, no files and no GPU.
- Lossless cut uses mpv's demuxer-level remux (`--stream-record` / `dump-cache`). No re-encode, and it is keyframe-bounded.
- Result: one copy of FFmpeg, one version, one license notice. Estimated installer: ~35 MB compressed (to be measured, see `docs/PERFORMANCE.md`).

`thumbhost.dll` itself stays tiny. It delay-loads `libmpv-2.dll` from the install folder only when Explorer asks for a thumbnail, and runs it in the COM surrogate with a hard timeout.

## D5. Storage: SQLite 3 (vcpkg, WAL mode). License: public domain.

## D6. Hashing: xxHash XXH3-64/128 (vcpkg). License: BSD-2-Clause.

BLAKE3 is not needed. Exact-duplicate grouping is a non-adversarial check, and XXH3-128 has negligible collision risk at this scale.

## D7. Perceptual hashing: dHash 64-bit per frame, 5 frames per video, multi-index search

- dHash (9x8 grayscale, horizontal gradient) is the cheapest robust hash for re-encodes and rescales. pHash (DCT) is more robust to gamma shifts but costs more. dHash ships first, with the hash type stored in the DB so pHash can be added later.
- Videos: frames at 10/30/50/70/90% of the duration. The video distance is the mean Hamming distance over frames, and candidates must match within a duration tolerance (default ±2% or ±2 s). Videos are sorted by duration and compared only inside that window.
- Images: one dHash, searched with multi-index hashing. The first plan was a BK-tree, but `bench_dupes` measured it about 35 times slower at a radius of 10. The BK-tree stays in the code as a tested alternative.

## D8. OCR: Windows.Media.Ocr via C++/WinRT, loaded on demand

- `OcrEngine.AvailableRecognizerLanguages` decides what can be used. Bangla is not documented as a Windows OCR language, so the code checks at runtime and, when the language is missing, shows the exact Settings steps (Language > add language > OCR feature).
- Tesseract (Apache-2.0) as an optional on-demand download for `ben`/`eng` traineddata: interface and download prompt only. The binaries are not bundled this session (Q4).

## D9. Installer: Inno Setup 6. License: free, including commercial use.

- Per-user (`PrivilegesRequiredOverridable`) and all-users installs. ProgIDs, `Capabilities` and `RegisteredApplications` are registered for Default Apps. The "Make default" button opens `ms-settings:defaultapps?registeredAppUser=DVEXO Player`, because Windows 10/11 forbid silent default changes.
- WiX v5 was considered. It suits MSI-based enterprise deployment, but Inno is smaller, simpler and handles the per-user/all-users split well.

## D10. Dependencies: vcpkg manifest mode, baseline pinned (`builtin-baseline` in `vcpkg.json`). vcpkg is cloned into `.deps/vcpkg` by `tools/bootstrap.ps1`.

## D11. Tests: doctest (MIT). Header-only, fast compile.

## D12. Fonts: Inter 4.1 (variable, OFL-1.1) for the UI. Noto Sans Bengali 3.011 (OFL-1.1) as the Bengali fallback. Both bundled in `src/ui/assets/fonts`. Inter provides `tnum` for time readouts.

## D13. Vulkan loader: shipped as a fallback in `vulkan\` (vcpkg `vulkan-loader`)

`libmpv-2.dll` imports `vulkan-1.dll`, although we render with D3D11. PCs without a graphics driver that installs the loader (some virtual machines, basic display adapters) could not load libmpv at all.

- The system copy is always tried first. Only if it is missing do we load `vulkan\vulkan-1.dll` from our own folder. It sits in a subfolder so it can never shadow the system copy.
- `DVEXO_BUNDLED_VULKAN=1` forces our copy. The `test_framegrab_bundled_vulkan` test uses it.
- Decided as option (b) of `QUESTIONS.md` Q7.

## D14. Our own code: MIT, public

Decided 2026-12-21. Dependencies stay LGPL or more permissive, and libmpv stays a separate DLL that anyone can replace.

## Dependency license table

| Dependency | Version | License | Linking |
|---|---|---|---|
| libmpv | git af46702b05 (2026-12-19) | LGPL-2.1+ | dynamic (DLL) |
| FFmpeg (inside libmpv) | git | LGPL-3.0 | inside libmpv DLL |
| SQLite | vcpkg baseline | Public domain | static |
| xxHash | vcpkg baseline | BSD-2-Clause | static |
| Vulkan loader | 1.4.363 (vcpkg) | Apache-2.0, with MIT parts | dynamic (DLL, fallback only) |
| doctest | vcpkg baseline | MIT | tests only |
| Inter | 4.1 | OFL-1.1 | font file |
| Noto Sans Bengali | 3.011 | OFL-1.1 | font file |
| Inno Setup | 6.x | Inno Setup License (free, commercial OK) | build tool |
