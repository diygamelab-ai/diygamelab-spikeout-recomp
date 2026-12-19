#!/usr/bin/env python3
"""Reuse only the matching, already shipped FFmpeg and notices for CI packaging."""
import hashlib
from pathlib import Path
import shutil
import sys
import urllib.request
from zipfile import ZipFile

ASSETS = {
    "macos-arm64": ("cfcd271ff0ad4cb30b3550fa0e26dcb404a2d7b5fdf1b5d79569c9fd50f1c67e", "ffmpeg"),
    "windows-x64": ("5421b8c9b6460bc260825a612b936bcdffc59e0ed93d65e837deafa3d97ae97e", "ffmpeg.exe"),
}


def prepare(platform, output):
    digest, binary = ASSETS[platform]
    output.mkdir(parents=True, exist_ok=True)
    name = f"diygamelab-spikeout-recomp-0.2.122-{platform}.zip"
    url = "https://github.com/diygamelab-ai/diygamelab-spikeout-recomp/releases/download/v0.2.122/" + name
    archive = output / "source.zip"
    with urllib.request.urlopen(url, timeout=120) as source, archive.open("wb") as dest:
        shutil.copyfileobj(source, dest)
    if hashlib.sha256(archive.read_bytes()).hexdigest() != digest:
        raise ValueError("The published encoder source archive does not match the pinned SHA-256")
    with ZipFile(archive) as source:
        for filename in (binary, "FFMPEG-NOTICES.txt"):
            matches = [entry for entry in source.infolist() if Path(entry.filename).name == filename and not entry.is_dir()]
            if len(matches) != 1:
                raise ValueError(f"Expected exactly one {filename}, got {len(matches)}")
            (output / filename).write_bytes(source.read(matches[0]))
    (output / binary).chmod(0o755)
    archive.unlink()
    (output / "ENCODER-SOURCE.txt").write_text(f"Only FFmpeg and its notices reused from:\n{url}\nSHA256: {digest}\nGame executable compiled separately from source by this workflow.\n", encoding="utf-8")
    print(f"Verified {platform} FFmpeg and notices from 0.2.122; no game executable extracted.")


if __name__ == "__main__":
    prepare(sys.argv[1], Path(sys.argv[2]))
