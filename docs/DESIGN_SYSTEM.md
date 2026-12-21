# Design system: "quiet luxury"

Single source of truth for every visual value. The code mirror is `src/ui/tokens.h`, and no UI code may use a literal color, size or duration that is not a token. When a token changes, update both files in the same commit.

Mood: premium audio hardware. Calm, precise, expensive. Dark, warm-neutral surfaces, one restrained champagne accent, generous spacing, thin lines.

Rejected recommendations (ui-ux-pro-max suggested "Liquid Glass" and a Bodoni display face): animated blur, morphing and 400–600 ms curves conflict with spec §6 (no decorative motion, no GPU cost during playback). A serif display face does not suit a dense control surface.

## Color

Warm "stone" neutrals. Pure `#000000` is used only behind video.

| Token | Hex / RGBA | Use |
|---|---|---|
| `color.video_bg` | `#000000` | letterbox behind video |
| `color.bg` | `#0F0E0D` | window background, empty state |
| `color.surface` | `#1A1817` | panels, popovers, menus |
| `color.surface_raised` | `#24211F` | hovered rows, inputs |
| `color.overlay_scrim` | `#0F0E0D` at 72% | control bar backing over video |
| `color.line` | `#FFFFFF` at 10% | hairline dividers, borders |
| `color.line_strong` | `#FFFFFF` at 18% | focused borders, seek track |
| `color.text` | `#EDE9E3` | primary text (contrast 15.6:1 on bg) |
| `color.text_muted` | `#A39E97` | secondary text, times (7.2:1 on bg) |
| `color.text_faint` | `#6E6963` | disabled, hints (3.6:1, never for essential text) |
| `color.accent` | `#C8B38A` | champagne: progress fill, active toggle, focus ring (9.3:1 on bg) |
| `color.accent_hover` | `#D8C6A0` | accent hover |
| `color.accent_on` | `#14120F` | text and icons on accent fills |
| `color.danger` | `#D98068` | destructive confirmation only |
| `color.seek_buffered` | `#FFFFFF` at 26% | demuxer cache range |
| `color.accent_soft` | `#C8B38A` at 14% | match-percentage pill, current queue row, recommended tint |
| `color.danger_soft` | `#D98068` at 14% | "Move to Recycle Bin" button fill (text in `danger`) |
| `color.dialog_scrim` | `#000000` at 55% | behind confirmation dialogs |
| `color.danger_hover` / `danger_soft_hover` | `#E39580` / `#D98068` at 22% | hover for solid / soft destructive buttons |
| `color.danger_line` | `#D98068` at 45% | error card border |
| `color.accent_line` | `#C8B38A` at 55% | OCR line boxes (full `accent` when hovered) |
| `color.hover_tint` | `#FFFFFF` at 5% | hover on transparent (ghost) controls |
| `color.image_scrim` | `#000000` at 35% | thumbnail hover behind the play affordance |
| `color.removed_veil` | `#0F0E0D` at 60% | dims a card whose file was moved to the Recycle Bin |

Rules: the accent appears at most twice per view (progress plus one active state). No gradients except the bottom scrim (`#000` 0% → 60%, 160 px), which exists for legibility, not decoration. No glows, no neon, no shadows except `shadow.popover`.

## Typography

- UI face: **Inter** (variable, bundled). Bengali fallback: **Noto Sans Bengali** (bundled), then the system fallback (Nirmala UI).
- Numerals: `tnum` on for every time, speed and size readout, so digits don't jitter.
- Never smaller than 12 px. Body line height 1.45.

| Token | Size / weight / tracking | Use |
|---|---|---|
| `type.caption` | 12 / 450 / +0.2 | badges, keycaps, metadata |
| `type.body` | 14 / 400 / 0 | lists, menus, settings |
| `type.body_strong` | 14 / 550 / 0 | selected rows, buttons |
| `type.title` | 16 / 550 / −0.1 | file title in the overlay, panel headers |
| `type.time` | 13 / 500 / +0.3, tnum | current / total time |
| `type.display` | 28 / 300 / −0.4 | the speed/volume badge (OSD) |
| `type.headline` | 22 / 600 / −0.2 | section page titles |
| `type.label` | 13 / 500 / +0.1 | buttons, tabs, badges, navigation |
| `type.meta` | 12 / 450 / +0.1, tnum | resolution · bitrate · size rows |

## Spacing (4/8 grid)

`space.1` 4 · `space.2` 8 · `space.3` 12 · `space.4` 16 · `space.5` 24 · `space.6` 32 · `space.7` 48

- Control bar: 16 px side padding, 12 px between icon buttons, 64 px total height.
- Hit targets: at least 32×32 px (desktop pointer). Icons are drawn at 20 px.

## Sections and navigation

The app has four sections in one window: **Player**, **Duplicates**, **Text capture**, **Audio & Mini**. **Settings** is a fifth page. It is not in the pill: it opens from the sliders icon at the right of the page strip, the More menu, or Ctrl+,.

- Navigation is a segmented pill (`size.nav_pill_h` 32, `radius.md`, 4 px inset; selected item on `surface_raised` with an accent icon). In the Player section it sits centred in the top bar and auto-hides with the player chrome; on the other pages it lives in a 56 px strip (`size.nav_h`) on `bg` with a hairline below and the DVEXO wordmark on the left. Below about 460 px it shows icons only. It is hidden in the mini player and while a video or picture is full screen; pages keep it in full screen (Esc leaves full screen first).
- Pages: content column capped at `size.page_max_w` 1120, 24 px padding, `type.headline` title, a `type.caption` summary line, then a hairline.
- Buttons (`size.button_h` 32, `radius.sm`): primary = accent fill with `accent_on` text (one per view); secondary = `surface` + `line` border; destructive = `danger_soft` fill + `danger` text; confirm-destructive (dialog only) = solid `danger`; ghost = text only.
- Duplicate cards: `surface`, 1 px `line` border; the recommended copy gets a 1.5 px `accent` border and a "Keep best" badge (accent fill). The Duplicates page uses the full window width instead of the 1120 column, and text, thumbnails and buttons grow with the window. Groups are packed side by side, with as many columns of `size.card_min_w` as fit. Thumbnails are cropped 16:9. Clicking a card selects it (checkbox top right, `accent` when on, card on `surface_raised`); the last unselected copy of a group cannot be selected. A toolbar above the groups holds Select all / Deselect all, the count, and Delete selected; while files are moved it becomes a progress line with Stop, and files that could not be moved are listed under it. Removed cards dim to 40 % and say "In Recycle Bin".
- Settings: one centred column (`size.settings_max_w` 720), a search field at the right of the title (typing anywhere searches), `type.overline` group labels, then rows with a label, a one-line hint and one control at the right: toggle, stepper, choice or button. Changes apply at once. Clearing history needs a second click on the same button.
- Picture viewer: same top and control bar as video. The seek bar is replaced by previous, next, zoom, fit, rotate, then position in the folder, size and zoom level.
- Seek preview: 16:9 frame above a time chip, centred on the pointer and kept inside the window. The time chip shows at once and the frame follows.
- Confirmation dialog: `size.dialog_w` 440, `surface_raised`, `radius.lg`, the popover shadow, over `dialog_scrim`. Esc cancels; Enter never confirms a deletion.
- Pages switch instantly (no slide); only the player-chrome fade animates. Playback continues underneath every page.

## Radii

`radius.sm` 4 (keycaps, badges) · `radius.md` 8 (buttons, inputs, list rows) · `radius.lg` 12 (popovers, panels) · `radius.pill` 999 (seek thumb, toggles)

## App icon

The owner's artwork: a glass tile with a cyan-to-violet play triangle. Source: `src/app/assets/app_icon_source.jpeg`. `python tools/make_icon.py` builds `app.ico` from it. Sizes up to 32 px use a close-up of the triangle.

- Windows: exe files, title bar, taskbar, shortcuts, file types, installer.
- In the app: beside the wordmark on pages (`size.app_icon` 24) and in the empty player (`size.app_icon_large` 88). Nowhere else. Its blue and violet are not UI colours: controls keep the line icons and the champagne accent.

## Lines and icons

- Icon stroke **1.5 px**, round caps and joins, 20 px box on a 24 grid. Drawn as Direct2D path geometry from `src/ui/icons.cpp`. The SVG sources live in `src/ui/assets/icons/`.
- Seek track: 3 px idle, 6 px on hover. The thumb (12 px) appears only on hover or drag.

## Elevation

`shadow.popover`: one soft shadow, `#000` at 40%, blur 24, y-offset 8. Used for popovers and menus only.

## Motion

| Token | Value | Use |
|---|---|---|
| `motion.fast` | 120 ms | hover color, seek-bar grow |
| `motion.base` | 160 ms | overlay show |
| `motion.slow` | 200 ms | overlay hide, panel slide |
| `motion.osd_hold` | 900 ms | speed/volume badge visible before fade |
| `motion.idle_hide` | 2000 ms | pointer idle → hide controls |
| easing | cubic-bezier(0.2, 0, 0, 1) (ease-out) | everything |

- Only opacity and translate are animated. While playback runs and the UI is hidden, **no** frames are composed by us (the DComp tree is static).
- With Windows "Show animations" off (`SPI_GETCLIENTAREAANIMATION` = false), all durations become 0.

## States

- Hover: the background moves one surface step up (`surface` → `surface_raised`), or icon color `text_muted` → `text`.
- Focus (keyboard): a 1.5 px `accent` ring, offset 2 px, shown only after keyboard navigation.
- Pressed: 85% opacity. Disabled: `text_faint`, no hover.

## Copy tone

Short, plain, honest. Example: "Windows lets you choose the default player yourself. Open Default Apps?" Not: "Make DVEXO your default now!"
