#!/usr/bin/env python3
"""Build every icon file from src/app/assets/app_icon_source.jpeg (needs Pillow).

    python tools/make_icon.py

Writes src/app/assets/app.ico (16 to 256 px). It is committed, so the
normal build does not need this script. Up to 32 px the film strip and sound waves would be noise, so
those sizes use a tighter crop around the play triangle.
"""
from __future__ import annotations

import io
import struct
from pathlib import Path

from PIL import Image, ImageDraw, ImageEnhance

ROOT = Path(__file__).resolve().parent.parent
SRC = ROOT / "src/app/assets/app_icon_source.jpeg"
FULL = (205, 205, 820, 820)    # the glass tile
SMALL = (318, 303, 738, 723)   # the play triangle


def tile(img: Image.Image, box: tuple[int, int, int, int], radius: float, px: int) -> Image.Image:
    """Crop, round the corners (radius as a share of the side), scale to px."""
    c = img.crop(box).resize((1024, 1024), Image.LANCZOS).convert("RGBA")
    mask = Image.new("L", (4096, 4096), 0)
    ImageDraw.Draw(mask).rounded_rectangle((8, 8, 4087, 4087), radius * 4096, fill=255)
    c.putalpha(mask.resize((1024, 1024), Image.LANCZOS))
    return c.resize((px, px), Image.LANCZOS, reducing_gap=3)


def icon(img: Image.Image, px: int) -> Image.Image:
    if px > 32:
        return tile(img, FULL, 0.205, px)
    return tile(ImageEnhance.Brightness(img).enhance(1.25), SMALL, 0.2, px)


def main() -> None:
    img = Image.open(SRC).convert("RGB")
    sizes = [16, 20, 24, 32, 40, 48, 64, 128, 256]
    blobs = []
    for px in sizes:
        b = io.BytesIO()
        icon(img, px).save(b, "PNG", optimize=True)
        blobs.append(b.getvalue())
    out = struct.pack("<HHH", 0, 1, len(sizes))
    at = 6 + 16 * len(sizes)
    for px, b in zip(sizes, blobs):
        out += struct.pack("<BBBBHHII", px % 256, px % 256, 0, 0, 1, 32, len(b), at)
        at += len(b)
    (ROOT / "src/app/assets/app.ico").write_bytes(out + b"".join(blobs))
    print("app.ico", at, "bytes")


if __name__ == "__main__":
    main()
