# ui

The presentation layer, a pure view. It renders a `ViewModel` and translates pointer input into `UiEvent`s. It never touches playback or files.

- `tokens.h`: design tokens (mirror of `docs/DESIGN_SYSTEM.md`). UI code uses only these.
- `graphics.*`: D3D11/D2D/DirectWrite/DirectComposition devices and `Layer` (a composition visual with its own surface). Fades are compositor animations. Bundled fonts plus the Bengali fallback chain.
- `icons.*`: 1.5 px line icons as SVG path data (mirrored in `assets/icons/*.svg`).
- `overlay.*`: player chrome (top bar, control bar, seek bar, OSD badge, popover menus, empty state, seek preview).
- `sections.*`: navigation pill and the Duplicates, Text capture and Audio pages. `settings_page.cpp`: the Settings page.
- `image_view.*`: picture viewer layer (fit, zoom, pan, rotate).
- `qml/`: unused. The UI is native Direct2D (see `docs/DECISIONS.md` D1 and `QUESTIONS.md` Q1).
