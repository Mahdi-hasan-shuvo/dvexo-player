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
