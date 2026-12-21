# Parked questions

Each entry: question, options, default chosen, files affected. Resolve with the owner at the end of each session before starting new work.

## Q1. UI toolkit: native Win32/Direct2D instead of Qt 6 QML?
- **Options:** (a) native Win32 + Direct2D/DirectWrite + DirectComposition; (b) Qt 6 Quick as in the spec.
- **Default chosen:** (a). Qt Quick deploys about 59 MB on its own, which together with libmpv breaks the 80 MB installer target. It also adds startup and RAM cost, and Qt is not installed in this environment. See `docs/DECISIONS.md` D1.
- **Files:** `src/ui/**`, `src/ui/qml/README.md` (kept empty to preserve the §4 layout).

## Q2. Use a third-party prebuilt LGPL libmpv, or build our own?
- **Options:** (a) zhongfly/mpv-winbuild `mpv-dev-lgpl` (pinned, sha256-verified; the maintainer does not guarantee every GPL part is excluded); (b) build libmpv and FFmpeg ourselves with `-Dgpl=false` in CI, so we hold the exact configure flags for LGPL compliance.
- **Default chosen:** (a), also for 0.1.0. Checked 2026-12-21: the DLL reports `-Dgpl=false`, FFmpeg rejects the GPL-only filters, and x264, x265, rubberband and the DVD libraries are absent. The LGPL sources are attached to the release. (b) remains the better long-term choice.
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
- **Context:** the brief asked for the OCR and Audio/Mini pages to follow files in `Reference-ui/`, and `ocr_text_capture.html` and `main_video_player.html` are there. The first version of this entry wrongly said they were missing, so the Text capture page was built without its reference. There is no file for Audio & Mini.
- **Options:** (a) keep the layouts built from the design system and the duplicate-finder reference (header, segmented controls, cards); (b) supply reference files and restyle these two pages to match.
- **Default chosen:** (a).
- **Files:** `src/ui/sections.cpp` (`draw_ocr`, `draw_audio`).

## Q6. Navigation in the Player section
- **Context:** the brief asked for a top navigation bar without changing the approved player UI.
- **Options:** (a) the nav pill sits centred in the player's existing top bar and auto-hides with the controls (current); (b) a permanent strip above the video (always visible, but it takes 56 px of video area and changes the player layout).
- **Default chosen:** (a). It is hidden in fullscreen and in the mini player. Ctrl+1…4 switch sections from the keyboard.
- **Files:** `src/ui/sections.cpp` (`draw_nav`), `src/app/main_window.cpp`.

## Q7. libmpv-2.dll hard-imports vulkan-1.dll
- **Context:** on a PC without the Vulkan loader, libmpv could not load, so there was no playback and no thumbnails.
- **Options:** (a) the installer warns; (b) ship the Khronos Vulkan loader (Apache-2.0) as a fallback; (c) use a libmpv build without Vulkan.
- **Default chosen:** (b), built and tested. It adds one small DLL. See D13.
- **Files:** `src/common/vulkan_loader.*`, `cmake/mpv.cmake`, `tools/package.ps1`, `installer/dvexo.iss`.

## Q8. Publisher name and licence agreement for the installer
- **Licence resolved 2026-12-21:** the code is public under the MIT license (`LICENSE`). The publisher name and code signing are still open.
- **Options:** (a) keep the current publisher text and show no agreement page; (b) supply the legal company name and an EULA text.
- **Default chosen:** (a). Needed before a public release, together with a code signing certificate.
- **Files:** `installer/dvexo.iss`.

## Q9. Should pictures be offered to Windows Default apps from the start?
- **Options:** (a) offer video, audio and pictures, each with its own checkbox in the installer; (b) leave the picture checkbox off by default.
- **Default chosen:** (a). Windows still asks the user before anything changes.
- **Files:** `installer/dvexo.iss`, `installer/file_types.txt`.
