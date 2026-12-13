"""Bake the test-room wallpaper and cut-out wreath to a small RGB5 atlas."""

import argparse
from pathlib import Path
import struct

from PIL import Image, ImageChops, ImageDraw


SIZE = 128
STRIDE = 512


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("wallpaper", type=Path)
    parser.add_argument("wreath", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    wall = Image.open(args.wallpaper).convert("RGB").resize((SIZE, SIZE), Image.Resampling.LANCZOS)
    red, green, blue = wall.split()
    # Darken the red fabric and give the pale pattern a muted gold tint.
    warm_red = ImageChops.add(red.point(lambda v: round(v * 0.47 + 15)), green.point(lambda v: round(v * 0.18)))
    wall = Image.merge("RGB", (warm_red, green.point(lambda v: round(v * 0.47 + 8)),
                               blue.point(lambda v: round(v * 0.34 + 13)))).convert("RGBA")
    wreath = Image.open(args.wreath).convert("RGBA")
    wreath = wreath.crop(wreath.getbbox())
    wreath.thumbnail((116, 112), Image.Resampling.LANCZOS)
    emblem = Image.new("RGBA", (SIZE, SIZE))
    emblem.alpha_composite(wreath, ((SIZE - wreath.width) // 2, (SIZE - wreath.height) // 2 + 3))
    # Add the red bow at the top, leaving the bell and the centre visible.
    bow = ImageDraw.Draw(emblem)
    bow.polygon([(62, 19), (44, 11), (43, 25), (62, 22), (56, 33), (61, 31), (64, 23),
                 (70, 33), (74, 31), (67, 22), (84, 25), (83, 11), (67, 19)], fill=(137, 20, 31, 255))
    bow.polygon([(47, 13), (61, 19), (48, 18), (45, 23)], fill=(194, 44, 49, 255))
    bow.polygon([(81, 13), (68, 19), (79, 18), (82, 23)], fill=(194, 44, 49, 255))
    bow.rounded_rectangle((60, 17, 68, 24), radius=2, fill=(170, 31, 38, 255))
    atlas = bytearray(STRIDE * SIZE * 2)
    for layer, image in enumerate((wall, emblem)):
        for level in range(5):
            size = SIZE >> level
            x0 = layer * 2 * SIZE + 2 * (SIZE - size)
            mip = image.resize((size, size), Image.Resampling.LANCZOS)
            for i, (r, g, b, a) in enumerate(mip.getdata()):
                value = (0x8000 if a < 128 else 0) | ((r >> 3) << 10) | ((g >> 3) << 5) | (b >> 3)
                struct.pack_into("<H", atlas, 2 * (i // size * STRIDE + x0 + i % size), value)
    args.output.write_bytes(atlas)


if __name__ == "__main__":
    main()
