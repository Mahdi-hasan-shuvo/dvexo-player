# Architecture

Three binaries, isolated from each other:

| Binary | Source | Job |
|---|---|---|
| `player.exe` | `src/app`, `src/core`, `src/ui`, `src/imageview`, `src/ocr`, `src/clip`, `src/platform` | Window, playback, pictures, text capture, clip export |
| `worker.exe` | `src/worker`, `src/dupes`, `src/core` (frame grabber) | Duplicate scans and seek-bar previews. Starts on demand, exits after 30 s idle (60 s while a player is connected) |
| `thumbhost.dll` | `shellext` | Explorer thumbnails, in the COM surrogate, with a hard timeout |

All three load the same `libmpv-2.dll`, and only when it is needed (delay-load). A crash in `worker.exe` ends the request with `worker_disconnected`. The player keeps running, and the page offers "Try again".

The player's UI thread never touches media files, hashes, decodes or deletes. An exception that reaches the window procedure is logged and shown as a short message, and a message that blocks the UI for more than 100 ms is logged as `slow message`.

## Player

`MainWindow` (`src/app`) is the controller. It is one class split by topic:

| File | Topic |
|---|---|
| `main_window.cpp` | Startup, window messages, view-model updates |
| `main_window_actions.cpp` | `core::Action` dispatch, menus |
| `main_window_media.cpp` | Opening files, playlist, resume, bookmarks |
| `main_window_image.cpp` | Picture mode |
| `main_window_preview.cpp` | Seek-bar previews |
| `main_window_sections.cpp` | Duplicates, Text capture and Audio pages |
| `main_window_settings.cpp` | Settings page |
| `main_window_perf.cpp` | Scripted benchmark for `tests/perf/run_perf.py` |

Views (`src/ui`) are pure: they take a view model, draw it, and return events. They never touch files or playback.

### How the picture reaches the screen

libmpv draws into a child window that we own and keep disabled, so all input reaches the main window. The UI is a DirectComposition tree above it. Layers, bottom to top: picture viewer, empty state, top bar, control bar, seek preview, section page, navigation, on-screen badge, region select, menu. A layer is redrawn only when its content changes, so a hidden UI costs nothing during playback.

### Startup order

1. Settings are read and the window is shown.
2. Graphics start on a helper thread.
3. The file opens. For a video or audio file, libmpv loads now. For a picture it does not load at all until the first video is opened.

### Threads

The UI thread owns all state. Slow work (picture decoding, OCR, clip export, cache size) runs on helper threads and comes back as a `WM_APP + n` message. mpv events arrive the same way. SQLite is used from the UI thread, and is opened lazily.

### Pictures

`src/imageview` decodes through Windows Imaging Component. The first decode is limited to 2560 px on the long side. The full-size picture is decoded only when the user zooms in far enough to need it. libmpv is the fallback when Windows has no codec for the file type.

### Seek previews

One request at a time goes to the worker, for the newest pointer position. The worker answers with a small bitmap file from `previews\` in the cache folder, which it keeps under the size limit from Settings. The player also holds the last 24 previews in memory.

## Worker protocol

Named pipe, limited to the current user. Length-prefixed JSON. Messages and limits are in `src/worker/README.md`. The duplicate pipeline is in `src/dupes/README.md`.

## Data

| What | Installed | Portable |
|---|---|---|
| `settings.json`, shortcuts | `%APPDATA%\DvexoPlayer\` | `<exe>\data\` |
| History, bookmarks, hash cache, previews, logs, crash dumps | `%LOCALAPPDATA%\DvexoPlayer\` | `<exe>\data\cache\` |

The app makes no network calls.
