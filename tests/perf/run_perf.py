#!/usr/bin/env python3
"""Measure player.exe against the budgets in PROJECT_SPEC.md section 7 (about one minute).

    python tests/perf/run_perf.py [--exe build/release/bin/player.exe] [--runs 5] [--json out.json]

Needs a release build and ffmpeg (DVEXO_FFMPEG, see tools/make_samples.py) to make the test clip once.
The player runs in portable mode during the test, so your own settings and history are not used.
Close other heavy programs first. Exit code 1 when a budget is missed.
"""
from __future__ import annotations

import argparse
import json
import os
import statistics
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
CLIP = ROOT / "tests" / "samples" / "generated" / "perf_1080p_60s.mp4"
DEFAULT_FFMPEG = r"C:/ffmpeg-8.1.1-full_build-shared/bin/ffmpeg.exe"


def ffmpeg(args: list[str]) -> None:
    exe = os.environ.get("DVEXO_FFMPEG", DEFAULT_FFMPEG)
    if not Path(exe).is_file():
        sys.exit(f"ffmpeg not found: {exe} (set DVEXO_FFMPEG)")
    subprocess.run([exe, "-hide_banner", "-loglevel", "error", "-y", *args], check=True)


def make_media(tmp: Path) -> Path:
    CLIP.parent.mkdir(parents=True, exist_ok=True)
    if not CLIP.exists():  # H.264, 30 fps, about 6 Mbit/s, keyframe every 2 s, stereo AAC
        ffmpeg(["-f", "lavfi", "-i", "testsrc2=size=1920x1080:rate=30:duration=60", "-f", "lavfi", "-i",
                "sine=frequency=440:duration=60", "-c:v", "libx264", "-preset", "veryfast", "-b:v", "6M", "-g", "60",
                "-pix_fmt", "yuv420p", "-c:a", "aac", "-ac", "2", "-shortest", str(CLIP)])
    picture = tmp / "picture 12MP.jpg"
    ffmpeg(["-f", "lavfi", "-i", "testsrc2=size=4000x3000", "-frames:v", "1", "-q:v", "3", str(picture)])
    return picture


def launch(exe: Path, tmp: Path, *args: str) -> dict:
    report = tmp / "report.json"
    report.unlink(missing_ok=True)
    subprocess.run([str(exe), *args, "--perf-report", str(report)], check=True, timeout=60)
    return json.loads(report.read_text())


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--exe", type=Path, default=ROOT / "build/release/bin/player.exe")
    ap.add_argument("--runs", type=int, default=5, help="cold-start and first-frame launches")
    ap.add_argument("--json", type=Path, help="also write the raw numbers here")
    o = ap.parse_args()
    exe = o.exe.resolve()
    if not exe.is_file():
        sys.exit(f"build the release first: {exe}")

    flag = exe.parent / "portable.flag"
    made_flag = not flag.exists()
    if made_flag:
        flag.touch()
    try:
        with tempfile.TemporaryDirectory() as t:
            tmp = Path(t)
            picture = make_media(tmp)
            launch(exe, tmp, str(CLIP), "--perf-exit")  # warm-up: shader and disk caches
            opens = [launch(exe, tmp, str(CLIP), "--perf-exit") for _ in range(o.runs)]
            images = [launch(exe, tmp, str(picture), "--perf-exit") for _ in range(3)]
            idle = launch(exe, tmp, "--perf-exit")
            full = launch(exe, tmp, str(CLIP), "--perf-full")
    finally:
        if made_flag:
            flag.unlink(missing_ok=True)

    med = lambda rows, key: statistics.median(r[key] for r in rows)
    worst = lambda rows, key: max(r[key] for r in rows)
    rows = [  # name, value, budget (None = information only), unit, worst run
        ("Start to window visible", med(opens, "window_shown_ms"), 250, "ms", worst(opens, "window_shown_ms")),
        ("Start to first video frame (1080p H.264)", med(opens, "first_frame_ms"), 400, "ms",
         worst(opens, "first_frame_ms")),
        ("Start to first picture (12 MP JPEG)", med(images, "first_frame_ms"), 400, "ms",
         worst(images, "first_frame_ms")),
        ("Seek to frame on screen", statistics.median(full["seek_ms"]), 150, "ms", max(full["seek_ms"])),
        ("Idle memory (private working set)", idle["private_working_set_mb"], 60, "MB", None),
        ("Idle memory (total working set)", idle["working_set_mb"], None, "MB", None),
        ("1080p playback memory (private working set)", full["playback_private_working_set_mb"], 120, "MB", None),
        ("1080p playback CPU (all cores = 100%)", full["playback_cpu_percent"], 5, "%", None),
    ]
    print(f"| Metric | Median | Worst | Budget | Result |\n|---|---|---|---|---|")
    ok = True
    for name, value, budget, unit, high in rows:
        good = budget is None or value <= budget
        ok &= good
        print(f"| {name} | {value:.1f} {unit} | {'' if high is None else f'{high:.1f} {unit}'} | "
              f"{'' if budget is None else f'{budget} {unit}'} | {'info' if budget is None else 'pass' if good else 'FAIL'} |")
    print(f"\nDecoder: {full['hwdec']}. {o.runs} video launches, 3 picture launches, 10 seeks, 10 s of playback.")
    if o.json:
        o.json.write_text(json.dumps({"opens": opens, "images": images, "idle": idle, "full": full}, indent=1))
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
