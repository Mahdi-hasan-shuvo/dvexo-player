# Parked questions

Each entry: question, options, default chosen, files affected. Resolve with the owner at the end of each session before starting new work.

## Q1. UI toolkit: native Win32/Direct2D instead of Qt 6 QML?
- **Options:** (a) native Win32 + Direct2D/DirectWrite + DirectComposition; (b) Qt 6 Quick as in the spec.
- **Default chosen:** (a). Qt Quick deploys about 59 MB on its own, which together with libmpv breaks the 80 MB installer target. It also adds startup and RAM cost, and Qt is not installed in this environment. See `docs/DECISIONS.md` D1.
- **Files:** `src/ui/**`, `src/ui/qml/README.md` (kept empty to preserve the §4 layout).

## Q2. Use a third-party prebuilt LGPL libmpv, or build our own?
- **Options:** (a) zhongfly/mpv-winbuild `mpv-dev-lgpl` (pinned, sha256-verified; the maintainer does not guarantee every GPL part is excluded); (b) build libmpv and FFmpeg ourselves with `-Dgpl=false` in CI, so we hold the exact configure flags for LGPL compliance.
- **Default chosen:** (a) for development. Recommend (b) before the first public release.
- **Files:** `tools/fetch_deps.py`, `cmake/mpv.cmake`, `docs/DECISIONS.md`.

## Q3. Drop the separate FFmpeg shared libraries and use libmpv for thumbnails and frame grabs?
- **Options:** (a) libmpv only (one FFmpeg copy); (b) add the LGPL FFmpeg 8.1 shared DLLs (+179 MB uncompressed) for the worker and the shell extension, as in the spec.
- **Default chosen:** (a). See D4.
- **Files:** `src/core/frame_grabber.*`, `shellext/`, `src/worker/`.

## Q4. Bangla OCR: Windows OCR has no Bangla recognizer. Add the optional Tesseract `ben` pack?
- **Options:** (a) Windows OCR only, and tell the user that Bangla needs a language pack (current behaviour: the Text capture page lists the installed languages and shows install steps); (b) offer an opt-in download of Tesseract (Apache-2.0) plus `ben`/`eng` traineddata into `%LOCALAPPDATA%\DvexoPlayer\ocr\tesseract` (the sizes in `tesseract_backend.h` are placeholders until measured).
- **Default chosen:** (a). Nothing is downloaded.
- **Files:** `src/ocr/tesseract_backend.*`, `src/app/main_window_sections.cpp`.

## Q5. Section pages without a reference design (Text capture, Audio & Mini)
- **Context:** the brief asked for the OCR and Audio/Mini pages to follow files in `Reference-ui/`, but that folder contains only `duplicate_finder.html`.
- **Options:** (a) keep the layouts built from the design system and the duplicate-finder reference (header, segmented controls, cards); (b) supply reference files and restyle these two pages to match.
- **Default chosen:** (a).
- **Files:** `src/ui/sections.cpp` (`draw_ocr`, `draw_audio`).

## Q6. Navigation in the Player section
- **Context:** the brief asked for a top navigation bar without changing the approved player UI.
- **Options:** (a) the nav pill sits centred in the player's existing top bar and auto-hides with the controls (current); (b) a permanent strip above the video (always visible, but it takes 56 px of video area and changes the player layout).
- **Default chosen:** (a). It is hidden in fullscreen and in the mini player. Ctrl+1…4 switch sections from the keyboard.
- **Files:** `src/ui/sections.cpp` (`draw_nav`), `src/app/main_window.cpp`.

## Q7. libmpv-2.dll hard-imports vulkan-1.dll
- **Context:** found by the thumbnail-provider work. On a PC without the Vulkan loader, thumbnails and playback fail to load libmpv ("module not found"). They do not crash.
- **Options:** (a) the installer checks for `vulkan-1.dll` and warns; (b) ship the Khronos Vulkan loader (Apache-2.0) next to libmpv; (c) switch to a libmpv build without Vulkan.
- **Default chosen:** none yet. Behaviour today is (a)-style failure messages only.
- **Files:** `installer/dvexo.iss`, `tools/fetch_deps.py`.
