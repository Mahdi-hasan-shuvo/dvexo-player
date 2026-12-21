"""Fetch pinned, checksum-verified third-party binaries into .deps/.

Only official release pages are used, and every archive is checked against a
pinned SHA-256 before extraction. Re-running is a no-op when the version
marker already matches.

Usage: python tools/fetch_deps.py
"""
from __future__ import annotations

import hashlib
import os
import struct
import subprocess
import shutil
import sys
import urllib.request
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
DEPS = ROOT / ".deps"
CACHE = DEPS / "_downloads"

# name -> (url, sha256, archive kind, folder to strip inside archive or "")
PINNED = {
    # libmpv under LGPLv2.1+ (mpv built with -Dgpl=false; FFmpeg linked statically under LGPL).
    "libmpv": (
        "https://github.com/zhongfly/mpv-winbuild/releases/download/2026-12-19-af46702b05/"
        "mpv-dev-lgpl-x86_64-20261219-git-af46702b05.7z",
        "af91fbd64da407caa519c5df7ac045e7306bba08fe71e839b154d835d08012c3",
        "7z",
        "",
    ),
}


def sha256_of(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def download(url: str, dest: Path) -> None:
    print(f"  downloading {url}")
    tmp = dest.with_suffix(dest.suffix + ".part")
    req = urllib.request.Request(url, headers={"User-Agent": "dvexo-build"})
    with urllib.request.urlopen(req) as r, tmp.open("wb") as f:
        shutil.copyfileobj(r, f, 1 << 20)
    tmp.replace(dest)


def extract(archive: Path, kind: str, strip: str, out: Path) -> None:
    staging = out.with_name(out.name + "_staging")
    shutil.rmtree(staging, ignore_errors=True)
    staging.mkdir(parents=True)
    if kind == "zip":
        with zipfile.ZipFile(archive) as z:
            z.extractall(staging)
    elif kind == "7z":
        # 7-Zip when installed. Otherwise the tar.exe in Windows 11 (libarchive), which handles the BCJ2
        # filter used by these archives; py7zr does not, and older Windows builds of tar lack LZMA.
        installed = Path(os.environ.get("ProgramFiles", r"C:\Program Files")) / "7-Zip" / "7z.exe"
        seven = shutil.which("7z") or (str(installed) if installed.exists() else None)
        if seven:
            cmd = [seven, "x", "-y", "-bso0", "-bsp0", f"-o{staging}", str(archive)]
        else:
            tar = Path(os.environ.get("SystemRoot", r"C:\Windows")) / "System32" / "tar.exe"
            cmd = [str(tar), "-xf", str(archive), "-C", str(staging)]
        subprocess.run(cmd, check=True)
    src = staging / strip if strip else staging
    shutil.rmtree(out, ignore_errors=True)
    shutil.move(str(src), str(out))
    shutil.rmtree(staging, ignore_errors=True)


def pe_exports(dll: Path) -> list[str]:
    """Return exported symbol names of a PE32+ DLL (used to make an MSVC .def)."""
    b = dll.read_bytes()
    pe = struct.unpack_from("<I", b, 0x3C)[0]
    nsec = struct.unpack_from("<H", b, pe + 6)[0]
    opt_size = struct.unpack_from("<H", b, pe + 20)[0]
    opt = pe + 24
    exp_rva = struct.unpack_from("<I", b, opt + 112)[0]  # PE32+ data dir 0
    secs = []
    for i in range(nsec):
        o = opt + opt_size + i * 40
        vsize, va, rsize, raw = struct.unpack_from("<IIII", b, o + 8)
        secs.append((va, max(vsize, rsize), raw))

    def off(rva: int) -> int:
        for va, size, raw in secs:
            if va <= rva < va + size:
                return rva - va + raw
        raise ValueError("rva not mapped")

    e = off(exp_rva)
    n_names = struct.unpack_from("<I", b, e + 24)[0]
    names_rva = struct.unpack_from("<I", b, e + 32)[0]
    names = []
    for i in range(n_names):
        nrva = struct.unpack_from("<I", b, off(names_rva) + 4 * i)[0]
        s0 = off(nrva)
        names.append(b[s0 : b.index(b"\0", s0)].decode())
    return names


def write_def(dll: Path, out: Path) -> None:
    names = [n for n in pe_exports(dll) if n.startswith("mpv_")]
    out.write_text(f"LIBRARY {dll.name}\nEXPORTS\n" + "".join(f"    {n}\n" for n in names))
    print(f"  wrote {out.name} ({len(names)} exports)")


def main() -> int:
    CACHE.mkdir(parents=True, exist_ok=True)
    for name, (url, sha, kind, strip) in PINNED.items():
        out = DEPS / name
        marker = out / ".pinned"
        if marker.exists() and marker.read_text().strip() == sha:
            print(f"[{name}] up to date")
            continue
        print(f"[{name}]")
        archive = CACHE / url.rsplit("/", 1)[1]
        if not archive.exists() or sha256_of(archive) != sha:
            download(url, archive)
        got = sha256_of(archive)
        if got != sha:
            archive.unlink(missing_ok=True)
            print(f"  CHECKSUM MISMATCH for {name}: expected {sha}, got {got}", file=sys.stderr)
            return 1
        print("  sha256 ok, extracting")
        extract(archive, kind, strip, out)
        if name == "libmpv":
            write_def(out / "libmpv-2.dll", out / "mpv.def")
        marker.write_text(sha)
    print("deps ready in", DEPS)
    return 0


if __name__ == "__main__":
    sys.exit(main())
