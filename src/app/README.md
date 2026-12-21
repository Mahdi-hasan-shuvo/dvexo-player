# app

`player.exe`: the entry point (`main.cpp`) handles single instance and the command line. `MainWindow` owns the window, input mapping (keys → `core::Action`), the mpv player, the overlay and per-user state.

Command line: `player.exe [files or folders...] [--perf-report out.json] [--perf-exit] [--perf-full]`.

`MainWindow` is split by topic into `main_window_*.cpp`. `docs/ARCHITECTURE.md` lists which file does what.

libmpv is delay-loaded, so the window paints before the 100 MB DLL is mapped.
