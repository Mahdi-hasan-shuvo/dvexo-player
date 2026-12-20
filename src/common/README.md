# common

Lowest layer. No dependency on any other `src/` module.

- `strings.h`: UTF-8 ⇄ UTF-16 conversion and case folding for paths.
- `paths.h`: settings, cache and log folders (`%APPDATA%`, `%LOCALAPPDATA%`, or next to the exe when `portable.flag` exists) and long-path helpers.
- `log.h`: small rotating log file (`dvexo.log`, 2 × 1 MB). No personal content beyond file paths.
- `result.h`: `Result<T>`, a value or an error message.
- `clock.h`: monotonic milliseconds.
