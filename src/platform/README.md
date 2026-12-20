# src/platform

Windows integration for `player.exe` and `worker.exe`, as the static library `dvexo_platform`. It depends only on `dvexo_common` and the Windows SDK. It has no UI and does no playback.

| File | Responsibility |
|---|---|
| `file_types.h` | Canonical video, audio and image extension lists as constexpr data. `installer/file_types.txt` mirrors them, and a unit test checks the two are equal. |
| `single_instance.h` | Per-user named mutex, plus forwarding of the command line to the running window through `WM_COPYDATA`. |
| `associations.h` | Registers and unregisters ProgIDs, OpenWithProgids, Capabilities and RegisteredApplications. Opens Settings > Default apps. Checks whether DVEXO is the current default (read-only). |
| `smtc.h` | System Media Transport Controls for an HWND (lazy WinRT), plus the `WM_APPCOMMAND` media-key decoder. |
| `taskbar.h` | `ITaskbarList3` progress and the thumbnail toolbar (prev, play/pause, next), plus runtime-drawn glyph icons. |
| `jump_list.h` | AppUserModelID, recent documents and the jump list "Recent" category. |
| `shell.h` | Show-in-folder, and clipboard text and image (`CF_DIBV5`). |
| `crash_handler.h` | Unhandled-exception minidumps into `cache_dir()/crashes`, keeping the newest 5, plus the "closed unexpectedly" marker. |
| `dpi.h` | DPI scale helpers, plus the reduce-motion and high-contrast settings. |
| `app.manifest` | PerMonitorV2, longPathAware, UTF-8 code page, SegmentHeap, Win10/11 supportedOS, Common Controls v6. Executables list `${DVEXO_APP_MANIFEST}` in their sources. |

Rules:
- Keep WinRT out of the headers. C++/WinRT is used only inside `smtc.cpp`.
- Anything that writes the registry takes a `RegistryTarget`, so tests can write under a scratch key and never touch real associations.
- The registry layout here must match `installer/dvexo.iss` and `shellext/registration.cpp`.
- Recycle-bin deletion lives in `src/dupes`, not here.
