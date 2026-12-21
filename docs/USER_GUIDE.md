# User guide

- [Play files](#play-files)
- [Find duplicates](#find-duplicates)
- [Copy text from a video or picture](#copy-text-from-a-video-or-picture)
- [Save a clip](#save-a-clip)
- [Shortcuts](#shortcuts)
- [Settings and files](#settings-and-files)
- [Troubleshooting](#troubleshooting)
- [Questions](#questions)

## Play files

Drop a file on the window, press `Ctrl+O`, or use *Open with* in Explorer. `Ctrl+Shift+O` opens a folder. The other media in the same folder become the playlist (`Ctrl+L`).

- Double-click the middle for full screen, or the left or right third to jump 10 seconds.
- Middle-click plays or pauses. Right-click opens the menu.
- To make DVEXO the default player: **Settings > Default player > Choose**. Windows asks you to confirm.

## Find duplicates

1. Open **Duplicates** and choose one or more folders.
2. Results are split into **Videos** and **Images**. *Exact* means every byte matches. A percentage means the files look alike.
3. Click cards to select them, or use **Select all**, which leaves the copy marked *Keep best* in every group.
4. **Delete selected** asks once, then moves the files to the Recycle Bin one by one. Files that are locked, missing or read-only are skipped and listed at the end.

Look-alikes can be different photos of the same scene, such as a burst. Check them before you delete, and before you empty the Recycle Bin.

The Recycle Bin itself is never scanned. A scan pauses when you leave the page and continues when you return. A second scan of the same folder is much faster, because unchanged files are remembered.

## Copy text from a video or picture

Press `Ctrl+E` on a paused frame and drag over the text, or open **Text capture** and use the current frame or an image file. DVEXO uses the OCR languages installed in Windows. Add more in *Windows Settings > Time & language > Language & region*. Windows has no Bangla recognizer, so Bangla text cannot be read yet.

## Save a clip

Press `Ctrl+[` at the start, `Ctrl+]` at the end, then `Ctrl+Shift+E`. The clip is copied without re-encoding, so quality is unchanged. It starts at the nearest keyframe, which can be slightly before your mark.

## Shortcuts

| Action | Keys | Name in `shortcuts.json` |
|---|---|---|
| Play / pause | `Space`, `K` | `play_pause` |
| Jump back / forward | `←` / `→` | `seek_back` / `seek_forward` |
| Large jump back / forward | `Ctrl+←`, `J` / `Ctrl+→`, `L` | `seek_back_large` / `seek_forward_large` |
| Previous / next frame | `,` / `.` | `frame_prev` / `frame_next` |
| Slower / faster / normal speed | `[` / `]` / `\` | `speed_down` / `speed_up` / `speed_reset` |
| Volume, mute | `↑` `↓`, `M` | `volume_up` / `volume_down` / `mute` |
| Full screen | `F`, `F11`, `Alt+Enter` | `fullscreen` |
| Mini player, always on top | `Ctrl+M`, `Ctrl+T` | `mini_player` / `always_on_top` |
| Previous / next file | `PageUp` / `PageDown` | `previous` / `next` |
| Previous / next chapter | `Ctrl+PageUp` / `Ctrl+PageDown` | `chapter_prev` / `chapter_next` |
| Next audio / subtitle track | `A` / `S` | `cycle_audio` / `cycle_subtitle` |
| Subtitle delay − / + | `Z` / `X` | `sub_delay_minus` / `sub_delay_plus` |
| A-B loop | `B` | `ab_loop` |
| Bookmark | `Ctrl+D` | `add_bookmark` |
| Screenshot, without subtitles | `Ctrl+S`, `Ctrl+Shift+S` | `screenshot` / `screenshot_no_subs` |
| Capture text, copy subtitle | `Ctrl+E`, `Ctrl+Shift+C` | `capture_text` / `copy_subtitle` |
| Clip start, end, export | `Ctrl+[`, `Ctrl+]`, `Ctrl+Shift+E` | `mark_in` / `mark_out` / `export_clip` |
| Playlist, shuffle, repeat | `Ctrl+L`, `Ctrl+H`, `Ctrl+R` | `playlist` / `toggle_shuffle` / `cycle_repeat` |
| Media information | `I` | `media_info` |
| Duplicates, settings | `Ctrl+Shift+U`, `Ctrl+,` | `duplicates` / `settings` |
| Open file, open folder | `Ctrl+O`, `Ctrl+Shift+O` | `open_file` / `open_folder` |
| Quit | `Ctrl+Q`, `Ctrl+W` | `quit` |

`Ctrl+1` to `Ctrl+4` switch between Player, Duplicates, Text capture, and Audio & Mini.

To change keys, use **Settings > Change shortcuts**, edit the file, and restart DVEXO. Actions you leave out keep their default keys.

```json
{
  "play_pause": ["Space", "K"],
  "screenshot": "F12"
}
```

## Settings and files

| What | Installed | Portable |
|---|---|---|
| `settings.json`, `shortcuts.json` | `%APPDATA%\DvexoPlayer\` | the `data` folder next to `player.exe` |
| Cache, database, logs | `%LOCALAPPDATA%\DvexoPlayer\` | the same `data` folder |

A copy is portable when a file named `portable.flag` sits next to `player.exe`. The portable zip already has it.

## Troubleshooting

| Problem | Try this |
|---|---|
| Windows warns before the first start | The files are not signed yet. Only use downloads from this repository's Releases page. |
| Video looks wrong or flickers | Turn off **Settings > Hardware decoding**. |
| HEIC or AVIF pictures do not open | Install Microsoft's HEIF or AV1 extension from the Microsoft Store. |
| No text is found | Check that the text's language is installed in Windows, then drag over a smaller area. |
| A file is listed as unreadable in a scan | It is damaged, or its format cannot be decoded. It is never selected for deletion. |
| Something went wrong | Open **Settings > Logs** and attach `player.log` to an [issue](https://github.com/Mahdi-hasan-shuvo/dvexo-player/issues). Logs can contain file names, so read them first. |

## Questions

**Is it a VLC alternative?** For playing local files on Windows, yes. VLC also runs on other systems and handles network streams, discs and casting, which DVEXO does not.

**How is it different from mpv, mpv.net or MPC-HC?** DVEXO uses the same playback engine as mpv, and adds a picture viewer, a duplicate finder and text capture in one interface. mpv is far more configurable, and MPC-HC is far more mature.

**Does it send any data?** No. DVEXO's code makes no network calls.

**Will it change my default apps?** No. You choose that in Windows Settings.

**Linux or macOS?** Not planned. The interface is built directly on Windows APIs.
