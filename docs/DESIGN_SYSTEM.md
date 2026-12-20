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

## Spacing (4/8 grid)

`space.1` 4 · `space.2` 8 · `space.3` 12 · `space.4` 16 · `space.5` 24 · `space.6` 32 · `space.7` 48

- Control bar: 16 px side padding, 12 px between icon buttons, 64 px total height.
- Hit targets: at least 32×32 px (desktop pointer). Icons are drawn at 20 px.

## Radii

`radius.sm` 4 (keycaps, badges) · `radius.md` 8 (buttons, inputs, list rows) · `radius.lg` 12 (popovers, panels) · `radius.pill` 999 (seek thumb, toggles)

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
