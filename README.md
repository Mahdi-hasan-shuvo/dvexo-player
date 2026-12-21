<p align="center"><img src="docs/images/logo.png" width="112" alt="DVEXO Player logo"></p>
<h1 align="center">DVEXO Player</h1>
<p align="center">
  A fast, light, open-source media player for Windows 10 and 11.<br>
  It plays video, music and pictures, finds duplicate photos and videos, and copies text out of any frame.
</p>
<p align="center">
  <a href="https://github.com/Mahdi-hasan-shuvo/dvexo-player/actions/workflows/build.yml"><img src="https://github.com/Mahdi-hasan-shuvo/dvexo-player/actions/workflows/build.yml/badge.svg" alt="Build status"></a>
  <a href="LICENSE"><img src="https://img.shields.io/badge/license-MIT-c9b483" alt="MIT license"></a>
  <img src="https://img.shields.io/badge/Windows-10%20%7C%2011%20x64-3a352c" alt="Windows 10 and 11, 64-bit">
  <img src="https://img.shields.io/badge/C%2B%2B-20-3a352c" alt="C++20">
</p>
<p align="center">
  <a href="#install">Install</a> · <a href="docs/USER_GUIDE.md">User guide</a> · <a href="#build-from-source">Build</a> · <a href="docs/ARCHITECTURE.md">Architecture</a> · <a href="docs/ROADMAP.md">Roadmap</a>
</p>

![DVEXO Player playing a video](docs/images/player.webp)

> **Status: 0.1, early.** Developed and tested on one fast Windows 11 PC so far. The binaries are not code-signed yet. [Bug reports](https://github.com/Mahdi-hasan-shuvo/dvexo-player/issues) are very welcome.

## Features

**Playback**
- Video and audio through [libmpv](https://mpv.io): MP4, MKV, WebM, AVI, MOV, MP3, FLAC, Opus and [many more](installer/file_types.txt), with hardware decoding.
- Resume where you left off, chapters, bookmarks, A-B loop, frame stepping, speed control, and volume up to 200%.
- Frame previews on the seek bar, subtitle and audio track switching, a playlist with shuffle and repeat.
- Mini player, always on top, media keys and taskbar buttons.
- Save a part of a video without re-encoding it.

**Pictures**
- JPEG, PNG, GIF, WebP, HEIC, AVIF and more, with zoom, rotate and folder browsing. HEIC and AVIF use the codecs installed in Windows.

**Duplicate photo and video finder**
- Finds byte-identical copies, and look-alikes that were resized or re-encoded.
- Suggests the best copy to keep. Select many at once and remove the rest.
- Files go to the Recycle Bin, never straight to deletion, and a file is only moved while another copy still exists on disk.

**Text capture**
- Reads text from the current video frame or a picture with the OCR built into Windows, fully offline.

**Private by design**
- No account, no ads, no telemetry, and no network calls from DVEXO's own code.

| Duplicate finder | Text capture |
|---|---|
| ![Duplicate photo finder showing groups and the best copy](docs/images/duplicate-photos.webp) | ![Text read from a video frame](docs/images/text-capture.webp) |

## Install

**[Download the latest version](https://github.com/Mahdi-hasan-shuvo/dvexo-player/releases/latest)**, then choose one file:

| File | For |
|---|---|
| `DvexoPlayer-…-setup-x64.exe` | Most people. Installs with a Start menu entry and *Open with* support. |
| `DvexoPlayer-…-portable-x64.zip` | No installation. Unpack and run `player.exe`. |

- **Needs:** 64-bit Windows 10 version 2004 or later, or Windows 11.
- **Installer:** installs for your user without administrator rights, or for all users if you choose that.
- **Portable zip:** unpack it anywhere. Settings and cache stay in its own folder.
- Windows may show a SmartScreen warning, because the files are not signed yet. Choose *More info > Run anyway* only if the file came from this page.

## Shortcuts

| Key | Action | Key | Action |
|---|---|---|---|
| `Space` | Play / pause | `F` or `F11` | Full screen |
| `←` `→` | Jump 5 s | `Ctrl+M` | Mini player |
| `↑` `↓` | Volume | `Ctrl+E` | Capture text |
| `[` `]` | Speed | `Ctrl+Shift+U` | Duplicate finder |
| `,` `.` | Step one frame | `Ctrl+,` | Settings |

[All shortcuts, and how to change them](docs/USER_GUIDE.md#shortcuts)

## Performance

Measured on a fast PC (Ryzen 9 9950X, RTX 5070 Ti). Expect slower times on an average one, which has not been measured yet.

| | Median |
|---|---|
| Start to window | 37 ms |
| Start to first 1080p frame | 382 ms |
| Memory when idle | 25 MB |
| Memory playing 1080p | 93 MB |

Method, worst cases and limits: [docs/PERFORMANCE.md](docs/PERFORMANCE.md).

## How it works

```mermaid
flowchart LR
  P["player.exe<br>window, playback, pictures, OCR"] -- "named pipe" --> W["worker.exe<br>duplicate scans, previews"]
  E["Windows Explorer"] --> T["thumbhost.dll<br>video thumbnails"]
  P --> M["libmpv"]
  W --> M
  T --> M
  W --> S[("SQLite cache")]
```

Native C++20 with a Direct2D interface, no browser engine and no UI framework. Risky work runs in its own process, so a damaged file cannot take the player down. More in [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md), and the reasons behind each choice in [docs/DECISIONS.md](docs/DECISIONS.md).

## Build from source

You need Visual Studio 2022 Build Tools (C++ workload and a Windows SDK), Python 3, Git, CMake 3.25+ and Ninja. On Windows 10, also install [7-Zip](https://www.7-zip.org).

```powershell
git clone https://github.com/Mahdi-hasan-shuvo/dvexo-player.git
cd dvexo-player
powershell -ExecutionPolicy Bypass -File tools\build.ps1
```

The result is `build\release\bin\player.exe`. The first run downloads a pinned, checksum-verified libmpv and sets up vcpkg.

## Contributing

Start with [CONTRIBUTING.md](CONTRIBUTING.md). Good first areas are in the [roadmap](docs/ROADMAP.md): translations, screen reader support, and testing on ordinary laptops. Report security problems privately, as described in [SECURITY.md](SECURITY.md).

## License

DVEXO Player's own code is [MIT](LICENSE). It uses libmpv and FFmpeg under the LGPL as a separate, replaceable DLL, plus other libraries listed in the [third-party notices](installer/licenses/THIRD_PARTY_NOTICES.txt).

Screenshots show *Big Buck Bunny*, © 2008 Blender Foundation, [CC BY 3.0](https://creativecommons.org/licenses/by/3.0/), [peach.blender.org](https://peach.blender.org).

---

Made by [Mahdi Hasan Shuvo](https://github.com/Mahdi-hasan-shuvo) in Sylhet, Bangladesh · [Portfolio](https://mahdi-hasan-shuvo.github.io/) · Also for Windows: [Unravel Uninstaller](https://github.com/Mahdi-hasan-shuvo/unravel-uninstaller)
