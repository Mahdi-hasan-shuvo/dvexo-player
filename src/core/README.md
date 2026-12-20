# core

Playback and its state. Depends only on `common` (plus libmpv, SQLite and nlohmann-json, privately).

- `mpv_player.*`: UI-thread wrapper around libmpv (embedded with `wid`). Observes properties and reports changes as a bitmask.
- `playlist.*`: items, queue, shuffle order, repeat modes, folder auto-playlist (natural order).
- `media_store.*`: SQLite (WAL) resume positions, recents and bookmarks. Opened lazily.
- `settings.*`: `settings.json` with schema migration and atomic save.
- `shortcuts.*`: action ⇄ key-chord map with JSON overrides.
- `frame_grabber.*`: single-frame decode to BGRA through libmpv's SW renderer (shared with worker and shellext).
