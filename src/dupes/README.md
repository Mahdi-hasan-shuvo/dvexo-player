# dupes: duplicate finder logic

Static library `dvexo_dupes`. It has no UI and no libmpv dependency, and it runs inside `worker.exe`.

Pipeline (cheap first, stop early): `duplicate_finder.h` → `find_duplicates()`

1. **Enumerate** (`scanner.h`). Uses `FindFirstFileExW` with large fetch. Long paths go through `paths::long_path`. Junctions, symlinks, offline and cloud-placeholder files are skipped. Supports excludes (case-insensitive), a minimum size, and type toggles by extension family (`media_kind.h`). Zero-byte files are never reported. Unreadable folders go to `skipped`.
2. **Exact** (`hashing.h`). Files are grouped by (size, family). Within each group the next step is XXH3-64 of size plus the first and last 64 KB. Files that still collide get a streaming XXH3-128 of the whole file (1 MB reads, `FILE_FLAG_SEQUENTIAL_SCAN`).
3. **Perceptual** (`dhash.h`, `similarity.h`). Frames come from an `IFrameSource` (`frame_source.h`), so the library is testable without media.
   - Video signature: dHash-64 at 10/30/50/70/90 % plus the duration. Two videos match when the mean Hamming distance is ≤ threshold (default 10) and the durations agree within ±2 % or ±2 s. Videos are sorted by duration and compared only inside that window.
   - Images: one dHash each. Search uses multi-index hashing (`multi_index.h`, exact). `bk_tree.h` is kept as a tested alternative, but the benchmark showed it is about 35× slower at r = 10 (see `tests/perf/dupes`). Flat images (dHash 0) are left out of similarity matching.
   - Only one representative of each exact group is decoded.
4. **Grouping.** Union-find over matching pairs. `best_copy.h` picks the copy to keep: highest resolution, then bitrate, then file size, then the oldest mtime.

Cache (`media_cache.h`): SQLite in WAL mode at `paths::cache_dir()/media_cache.db`. Rows are keyed by the case-folded path and are valid only while (size, mtime) match, so a rescan reads only new or changed files. The `p_state` column records `Attempting` before each decode. If the worker crashes inside a decoder, the next scan sees the marker and skips that file (`retry_failed` overrides this). The DB has a schema version table plus `migrate_cache_schema()`.

Actions (`actions.h`): `recycle_files()` uses `IFileOperation` with `FOF_ALLOWUNDO | FOFX_RECYCLEONDELETE`. Any item the shell would delete permanently (network share, Recycle Bin disabled, file too big for the bin) is aborted in `PreDeleteItem`. `move_files()` never overwrites. Both act only on the exact paths passed in, report a result per file (locked, read-only, missing), and append to `cache_dir()/logs/dupes_actions.log` (UTF-8, tab-separated).

Control: `ScanControl` (cancel, pause, resume) and `ProgressFn` (phase, files, bytes, current file), throttled to about 10 calls per second.

## Safety rules

- The Recycle Bin and System Volume Information are never scanned, so a deleted file can never be "the copy that is kept".
- Every file in a similar group matches the suggested best copy directly. Chains (A like B, B like C) are split.
- Cancelling or pausing takes effect between frames, and a cancelled file is not marked as unreadable.
