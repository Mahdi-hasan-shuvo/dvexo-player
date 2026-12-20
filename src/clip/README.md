# clip

Pure planning logic for lossless cut and GIF/WebP export (spec M4). No mpv and no file I/O
here. The app runs the plan through mpv (stream copy for `Lossless`, encoder for `Reencode`)
and runs animation export in `worker.exe`.

- `plan_cut`: validates in/out marks. In `Lossless` mode it snaps the start back to the
  previous keyframe and reports `snap_delta_s` so the UI can say "starts 1.2 s earlier at the
  keyframe". With no keyframe list, `keyframes_known = false`.
- `clip_file_name` / `unique_output_path`: produce `<name> [00-01-23 – 00-02-10].<ext>`, and
  never overwrite an existing file (adds ` (2)`, ` (3)` ...).
- `bound_anim_export`: caps width, fps and duration, then shrinks width and fps until the
  heuristic size estimate fits `max_bytes`.
