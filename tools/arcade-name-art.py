#!/usr/bin/env python3
"""Prepare native-size Spikeout fighter name art for a new character.

This tool creates only source artwork and an optional SVG preview. The game
still draws the name through NativeCharacterArtSpec.arcade_name_mask in TileGen.
"""

from __future__ import annotations

import argparse
import re
from pathlib import Path


# Eight native scanlines. H, I, K, E, N, P, S, T and W were traced from the
# game's existing fighter names; A, L and M are the approved Mikhail artwork.
# The remaining letters use the same two-pixel strokes and must be reviewed
# against the arcade UI when a new name first uses them.
GLYPHS: dict[str, tuple[str, ...]] = {
    "A": ("..######..", ".##....##.", "##......##", "##########", "##########", "##......##", "##......##", "##......##"),
    "B": ("########..", "#########.", "##......##", "#########.", "#########.", "##......##", "#########.", "########.."),
    "C": (".#########", "##########", "##........", "##........", "##........", "##........", "##########", ".#########"),
    "D": ("########..", "#########.", "##......##", "##......##", "##......##", "##......##", "#########.", "########.."),
    "E": ("##########", "##########", "##........", "#########.", "#########.", "##........", "##########", "##########"),
    "F": ("##########", "##########", "##........", "#########.", "#########.", "##........", "##........", "##........"),
    "G": (".#########", "##########", "##........", "##...#####", "##...#####", "##......##", "##########", ".#########"),
    "H": ("##......##", "##......##", "##......##", "##########", "##########", "##......##", "##......##", "##......##"),
    "I": ("##", "##", "##", "##", "##", "##", "##", "##"),
    "J": ("..########", "..########", "......##..", "......##..", "......##..", "##....##..", "########..", ".######..."),
    "K": ("##......##", "##....####", "##..####..", "######....", "######....", "##..####..", "##....####", "##......##"),
    "L": ("##........", "##........", "##........", "##........", "##........", "##........", "##########", "##########"),
    "M": ("##......##", "###....###", "####..####", "##.####.##", "##..##..##", "##......##", "##......##", "##......##"),
    "N": ("###.....##", "####....##", "#####...##", "##.###..##", "##..###.##", "##...#####", "##....####", "##.....###"),
    "O": (".########.", "##########", "##......##", "##......##", "##......##", "##......##", "##########", ".########."),
    "P": ("#########.", "##########", "##......##", "##########", "#########.", "##........", "##........", "##........"),
    "Q": (".########.", "##########", "##......##", "##......##", "##...##.##", "##....####", "##########", ".#########"),
    "R": ("#########.", "##########", "##......##", "##########", "#########.", "##..####..", "##....####", "##......##"),
    "S": (".#########", "##########", "##........", "#########.", ".#########", "........##", "##########", "#########."),
    "T": ("##########", "##########", "....##....", "....##....", "....##....", "....##....", "....##....", "....##...."),
    "U": ("##......##", "##......##", "##......##", "##......##", "##......##", "##......##", "##########", ".########."),
    "V": ("##......##", "##......##", "##......##", ".##....##.", ".##....##.", "..##..##..", "...####...", "....##...."),
    "W": ("##......##", "##..##..##", "##..##..##", "##..##..##", "##..##..##", "##..##..##", "##########", ".###..###."),
    "X": ("##......##", ".##....##.", "..##..##..", "...####...", "...####...", "..##..##..", ".##....##.", "##......##"),
    "Y": ("##......##", ".##....##.", "..##..##..", "...####...", "....##....", "....##....", "....##....", "....##...."),
    "Z": ("##########", "##########", "......##..", "....##....", "...##.....", "..##......", "##########", "##########"),
}


def make_rows(name: str, max_width: int) -> list[str]:
    if not re.fullmatch(r"[A-Z]+", name):
        raise ValueError("name must contain only A-Z")
    glyphs = [GLYPHS[letter] for letter in name]
    for letter, rows in GLYPHS.items():
        if len(rows) != 8 or len({len(row) for row in rows}) != 1 or any(set(row) - {"#", "."} for row in rows):
            raise ValueError(f"invalid glyph: {letter}")
    rows = [".".join(glyph[y] for glyph in glyphs) for y in range(8)]
    width = len(rows[0])
    if width > max_width:
        # One fixed source column is selected per output column for every row.
        # This keeps vertical strokes straight even for a long fighter name.
        rows = ["".join(row[(2 * x + 1) * width // (2 * max_width)] for x in range(max_width)) for row in rows]
    return rows


def header(rows: list[str], symbol: str) -> str:
    if not re.fullmatch(r"[A-Za-z_][A-Za-z_0-9]*", symbol):
        raise ValueError("symbol must be a C++ identifier")
    body = "\n".join(f'    "{row}",' for row in rows)
    return ("#pragma once\n\n#include <string_view>\n\nnamespace m3::games {\n\n"
            f"// Native-size gameplay name: {len(rows[0])} x 8 pixels.\n"
            f"inline constexpr std::string_view {symbol}[] = {{\n{body}\n}};\n\n"
            "} // namespace m3::games\n")


def svg(rows: list[str]) -> str:
    width, scale = len(rows[0]), 8
    filled = {(x + 2, y + 2) for y, row in enumerate(rows) for x, pixel in enumerate(row) if pixel == "#"}
    edge = {(x + dx, y + dy) for x, y in filled for dx in (-1, 0, 1) for dy in (-1, 0, 1)}
    edge.update((x + 2, y + 2) for x, y in filled)
    parts = [f'<svg xmlns="http://www.w3.org/2000/svg" width="{(width + 4) * scale}" height="{12 * scale}" '
             f'viewBox="0 0 {width + 4} 12" shape-rendering="crispEdges">',
             f'<rect width="{width + 4}" height="12" fill="#55555a"/>']
    parts += [f'<rect x="{x}" y="{y}" width="1" height="1" fill="#000"/>' for x, y in sorted(edge)]
    for x, y in sorted(filled):
        shade = (x - 2) * 7 // max(1, width - 1)
        green = (213 * (7 - shade) + 74 * shade + 3) // 7
        blue = (205 * (7 - shade) + 74 * shade + 3) // 7
        parts.append(f'<rect x="{x}" y="{y}" width="1" height="1" fill="#{255:02x}{green:02x}{blue:02x}"/>')
    return "\n".join(parts + ["</svg>", ""])


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("name", help="fighter name, A-Z")
    parser.add_argument("--max-width", type=int, default=60, help="local gameplay cell width (default: 60)")
    parser.add_argument("--header", type=Path, help="write a new C++ artwork header")
    parser.add_argument("--symbol", help="C++ artwork symbol; defaults to k<Name>ArcadeName")
    parser.add_argument("--check-header", type=Path, help="verify an existing header has identical artwork")
    parser.add_argument("--preview", type=Path, help="write an enlarged SVG artwork preview")
    args = parser.parse_args()
    name = args.name.upper()
    if args.max_width < 1 or args.max_width > 60:
        parser.error("max width must be from 1 to 60 pixels for the current local name cell")
    try:
        rows = make_rows(name, args.max_width)
        symbol = args.symbol or f"k{name.capitalize()}ArcadeName"
        if args.check_header:
            existing = re.findall(r'"([#.]+)"', args.check_header.read_text())
            if rows != existing:
                raise ValueError(f"artwork differs from {args.check_header}")
        if args.header:
            if args.header.exists():
                raise ValueError(f"refusing to overwrite {args.header}")
            args.header.write_text(header(rows, symbol))
        if args.preview:
            args.preview.write_text(svg(rows))
    except (OSError, ValueError) as exc:
        parser.error(str(exc))
    print(f"{name}: {len(rows[0])} x 8 native pixels")
    if args.check_header:
        print(f"matches {args.check_header}")
    natural_width = sum(len(GLYPHS[letter][0]) for letter in name) + len(name) - 1
    if natural_width > len(rows[0]):
        print("review the compressed name at native size before using it in a character")
    if not (args.header or args.preview):
        print("\n".join(rows))


if __name__ == "__main__":
    main()
