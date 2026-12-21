# Roadmap

## In the spec, not built yet

Playback
- Drag to reorder the playlist.
- Waveform in audio mode. The spec marks it as optional.
- A test for gapless playback between tracks. mpv's default behaviour is used and has not been checked.

Duplicate finder. The worker already supports the first two, but the page has no controls for them.
- Scan options: subfolders, minimum size, similarity, file types, excluded folders.
- A pause button (a scan already pauses while another page is open), and "Move to folder".
- Modified date on each card, and changing which copy is kept.
- "Find duplicates here" when right-clicking a folder in Explorer.

Text capture and clips
- Bangla text capture. Windows has no Bangla recognizer, so this needs the optional Tesseract download (`QUESTIONS.md` Q4).
- GIF or WebP export of a short segment.
- Precise clip export with re-encoding. Export today is lossless and starts at a keyframe.
- Notes on bookmarks.

Release
- Update check. The app makes no network calls today.
- Translations. UI text is still in the source files and has to be moved out first.
- Keyboard focus (Tab, Enter) on the section pages and in Settings. Playback itself is fully keyboard-driven.
- Screen reader support (UI Automation).
- Our own libmpv build before the first public release (`QUESTIONS.md` Q2).
- A code signing certificate. The signing step in the packaging script is ready.
- The installer checklist in `docs/RELEASE.md` on clean Windows 10 and 11 machines.

## Later ideas

HDR tone-mapping controls, equalizer presets, network streams, subtitle download, A/V sync tools, casting, and a library view with tags.
