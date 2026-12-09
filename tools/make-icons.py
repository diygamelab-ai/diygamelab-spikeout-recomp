#!/usr/bin/env python3
"""Regenerate the platform icons from the master PNG on macOS using Pillow."""

from hashlib import sha256
import io
import json
from pathlib import Path
from struct import pack
import subprocess
from tempfile import TemporaryDirectory

from PIL import Image


ICON_DIR = Path(__file__).resolve().parents[1] / "assets" / "icon"
ICO_SIZES = (16, 20, 24, 32, 40, 48, 64, 96, 128, 256)
ICONSET_SIZES = (16, 32, 128, 256, 512)


def png_at(image, size):
    thumbnail = image.resize((size, size), Image.Resampling.LANCZOS)
    data = io.BytesIO()
    thumbnail.save(data, format="PNG")
    return data.getvalue()


def make_ico(images):
    header = pack("<HHH", 0, 1, len(ICO_SIZES))
    entries = []
    offset = len(header) + 16 * len(ICO_SIZES)
    for size in ICO_SIZES:
        length = len(images[size])
        entries.append(pack("<BBBBHHII", size % 256, size % 256, 0, 0, 1, 32, length, offset))
        offset += length
    return header + b"".join(entries) + b"".join(images[size] for size in ICO_SIZES)


def make_icns(images):
    with TemporaryDirectory(prefix="diygamelab-icon-") as directory:
        iconset = Path(directory) / "diygamelab.iconset"
        iconset.mkdir()
        for size in ICONSET_SIZES:
            (iconset / f"icon_{size}x{size}.png").write_bytes(images[size])
            (iconset / f"icon_{size}x{size}@2x.png").write_bytes(images[size * 2])
        output = Path(directory) / "diygamelab.icns"
        subprocess.run(["/usr/bin/iconutil", "-c", "icns", str(iconset), "-o", str(output)], check=True)
        return output.read_bytes()


def main():
    master = (ICON_DIR / "diygamelab.png").read_bytes()
    with Image.open(io.BytesIO(master)) as source:
        image = source.convert("RGBA")
    side = max(image.size)
    square = Image.new("RGBA", (side, side))
    square.paste(image, ((side - image.width) // 2, (side - image.height) // 2))
    sizes = set(ICO_SIZES) | set(ICONSET_SIZES) | {size * 2 for size in ICONSET_SIZES}
    images = {size: png_at(square, size) for size in sorted(sizes)}
    icons = {
        "diygamelab.png": master,
        "diygamelab.ico": make_ico(images),
        "diygamelab.icns": make_icns(images),
    }
    for name in ("diygamelab.ico", "diygamelab.icns"):
        (ICON_DIR / name).write_bytes(icons[name])
    manifest = {name: sha256(data).hexdigest() for name, data in icons.items()}
    (ICON_DIR / "diygamelab-icons.json").write_text(json.dumps(manifest, indent=2, sort_keys=True) + "\n")


if __name__ == "__main__":
    main()
