#!/usr/bin/env python3
"""Generate small sample media for tests into tests/samples/generated/.

Uses the system ffmpeg.exe ONLY to synthesise test media (it is never shipped or
linked). Path from the DVEXO_FFMPEG environment variable, else the default below.
Idempotent: existing outputs are kept unless --force is given.

    python tools/make_samples.py [--force]
"""
from __future__ import annotations

import argparse
import os
import random
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "tests" / "samples" / "generated"
DEFAULT_FFMPEG = r"C:/ffmpeg-8.1.1-full_build-shared/bin/ffmpeg.exe"

# A non-black, moving pattern; first second fades in from black so tests can
# check that representative-frame selection skips a black opening.
VIDEO_SRC = "testsrc2=size={w}x{h}:rate=30:duration={d}"
FADE = "fade=t=in:st=0:d=0.5"
AUDIO_SRC = "sine=frequency=440:duration={d}"

LONG_DIR_PARTS = ["long_" + "d" * 60 + f"_{i}" for i in range(4)]  # > 260 chars total


def long_prefix(p: Path) -> str:
    s = str(p.resolve())
    return s if s.startswith("\\\\?\\") else "\\\\?\\" + s


def run(ffmpeg: str, args: list[str]) -> None:
    cmd = [ffmpeg, "-hide_banner", "-loglevel", "error", "-y", *args]
    subprocess.run(cmd, check=True)


def video(ffmpeg: str, out: Path, codec_args: list[str], w=1920, h=1080, d=3,
          audio=True) -> None:
    args = ["-f", "lavfi", "-i", VIDEO_SRC.format(w=w, h=h, d=d)]
    if audio:
        args += ["-f", "lavfi", "-i", AUDIO_SRC.format(d=d)]
    args += ["-vf", FADE, *codec_args]
    if audio:
        args += ["-c:a", "aac", "-b:a", "96k", "-shortest"]
    args += [str(out)]
    run(ffmpeg, args)


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--force", action="store_true", help="regenerate everything")
    opts = ap.parse_args()

    ffmpeg = os.environ.get("DVEXO_FFMPEG", DEFAULT_FFMPEG)
    if not Path(ffmpeg).is_file():
        print(f"ffmpeg not found at {ffmpeg}; set DVEXO_FFMPEG", file=sys.stderr)
        return 1
    OUT.mkdir(parents=True, exist_ok=True)

    def need(name: str) -> Path | None:
        p = OUT / name
        if p.exists() and not opts.force:
            return None
        return p

    jobs = {
        "h264_1080p.mp4": lambda p: video(ffmpeg, p, ["-c:v", "libx264", "-preset", "veryfast",
                                                      "-pix_fmt", "yuv420p", "-movflags", "+faststart"]),
        "hevc_720p.mkv": lambda p: video(ffmpeg, p, ["-c:v", "libx265", "-preset", "ultrafast",
                                                     "-pix_fmt", "yuv420p", "-x265-params", "log-level=error"],
                                         w=1280, h=720),
        "vp9_480p.webm": lambda p: video(ffmpeg, p, ["-c:v", "libvpx-vp9", "-deadline", "realtime",
                                                     "-cpu-used", "8", "-b:v", "500k", "-c:a", "libopus"],
                                         w=854, h=480, audio=False),
        "audio_only.m4a": lambda p: run(ffmpeg, ["-f", "lavfi", "-i", AUDIO_SRC.format(d=3),
                                                 "-c:a", "aac", str(p)]),
        "still.png": lambda p: run(ffmpeg, ["-f", "lavfi", "-i", "testsrc2=size=640x360:rate=1",
                                            "-frames:v", "1", str(p)]),
        # Portrait, black for the first 40% (fraction 0.1 hits black -> fallback must kick in).
        "black_start.mp4": lambda p: run(ffmpeg, [
            "-f", "lavfi", "-i", "testsrc2=size=360x640:rate=30:duration=5",
            "-vf", "drawbox=c=black:t=fill:enable='lt(t,2)'", "-c:v", "libx264", "-preset", "veryfast",
            "-g", "15", "-pix_fmt", "yuv420p", str(p)]),
    }
    for name, make in jobs.items():
        p = need(name)
        if p:
            print("make", name)
            make(p)

    p = need("zero_byte.mp4")
    if p:
        p.write_bytes(b"")

    p = need("corrupt_random.mp4")
    if p:
        rnd = random.Random(1234)  # deterministic
        p.write_bytes(bytes(rnd.getrandbits(8) for _ in range(256 * 1024)))

    p = need("corrupt_truncated.mp4")
    if p:
        src = (OUT / "h264_1080p.mp4").read_bytes()
        # Keep the header (ftyp+moov at the front thanks to faststart) but cut the media data.
        p.write_bytes(src[: max(1024, len(src) // 20)])

    p = need("corrupt_header.mkv")
    if p:
        src = bytearray((OUT / "hevc_720p.mkv").read_bytes())
        rnd = random.Random(99)
        for i in range(64, min(len(src), 64 + 4096)):
            src[i] = rnd.getrandbits(8)
        p.write_bytes(bytes(src))

    p = need("বাংলা ভিডিও.mp4")
    if p:
        p.write_bytes((OUT / "h264_1080p.mp4").read_bytes())

    long_dir = OUT.joinpath(*LONG_DIR_PARTS)
    long_file = long_dir / ("long_path_video_" + "x" * 20 + ".webm")
    if not os.path.exists(long_prefix(long_file)) or opts.force:
        os.makedirs(long_prefix(long_dir), exist_ok=True)
        with open(long_prefix(long_file), "wb") as f:
            f.write((OUT / "vp9_480p.webm").read_bytes())
        print("make long path file:", len(str(long_file)), "chars")

    print("samples ready in", OUT)
    return 0


if __name__ == "__main__":
    sys.exit(main())
