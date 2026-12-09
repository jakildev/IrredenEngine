#!/usr/bin/env python3
"""Compare the native-text fixture with the committed BDF coverage, without tolerance."""

from __future__ import annotations

import argparse
import math
from pathlib import Path

import render_metric_util as util

FONT_ROOT = Path(__file__).resolve().parents[1] / "engine/data/fonts/irreden_mono"
SAMPLE = "Agjp 0159 ->"
LATER = "After gj 09"
WHITE = (255, 255, 255)
GREEN = (20, 255, 80)


def bdf_ink(path: Path, text: str) -> set[tuple[int, int]]:
    """Rasterize BBX/bearing/advance independently of the engine's loader."""
    glyphs = {}
    ascent = 0
    lines = iter(path.read_text().splitlines())
    for line in lines:
        words = line.split()
        if not words:
            continue
        if words[0] == "FONT_ASCENT":
            ascent = int(words[1])
        elif words[0] == "STARTCHAR":
            codepoint = advance = 0
            width = height = x_offset = y_offset = 0
            for field in lines:
                values = field.split()
                if values[0] == "ENCODING":
                    codepoint = int(values[1])
                elif values[0] == "DWIDTH":
                    advance = int(values[1])
                elif values[0] == "BBX":
                    width, height, x_offset, y_offset = map(int, values[1:])
                elif values[0] == "BITMAP":
                    rows = [int(next(lines), 16) for _ in range(height)]
                    bits = ((width + 7) // 8) * 8
                    ink = {(x + x_offset, y + ascent - height - y_offset)
                           for y, row in enumerate(rows) for x in range(width)
                           if row & (1 << (bits - x - 1))}
                    glyphs[codepoint] = (advance, ink)
                elif values[0] == "ENDCHAR":
                    break
    pen = 0
    result = set()
    for char in text:
        advance, ink = glyphs[ord(char)]
        result.update((pen + x, y) for x, y in ink)
        pen += advance
    if not result:
        raise ValueError("BDF fixture has no ink")
    return result


def fixture(width: int, height: int) -> dict:
    # The fixture uses the default 1280x720 game resolution and GUI scale 1.
    scale_x, scale_y = width / 1280, height / 720
    if scale_x != scale_y or scale_x not in (1, 2, 3):
        raise ValueError("native-text fixture requires a 1280x720 window at integer content scale")

    def origin(x, y):
        return (math.floor(width / 2 + x * 2 * scale_x + .5),
                math.floor(height / 2 + y * scale_y + .5))

    blocks = {}
    for size, y, filename in ((12, -80, "6x12"), (24, -40, "12x24")):
        ox, oy = origin(-80, y)
        ink = bdf_ink(FONT_ROOT / f"irreden_mono_{filename}.bdf", SAMPLE)
        blocks[str(size)] = {"ink": {(ox + x, oy + y) for x, y in ink},
                             "rect": (ox - 2, oy - 2, 12 * len(SAMPLE) + 4, size + 4)}
    ox, oy = origin(-79, 41)
    later = {(ox + x, oy + y)
             for x, y in bdf_ink(FONT_ROOT / "irreden_mono_6x12.bdf", LATER)}
    left, top = origin(-82, 38)
    right, bottom = origin(18, 68)
    return {"blocks": blocks, "later": later, "cover": (left, top, right - left, bottom - top)}


def score(width: int, height: int, bpp: int, pixels: bytes) -> dict:
    expected = fixture(width, height)

    def rgb(point):
        x, y = point
        return tuple(pixels[(y * width + x) * bpp:(y * width + x) * bpp + 3])

    def rectangle(rect):
        x, y, w, h = rect
        return ((i, j) for j in range(y, y + h) for i in range(x, x + w))

    result = {}
    for size, block in expected["blocks"].items():
        ink = block["ink"]
        result[size] = {
            "expected_lit": len(ink),
            "missing": sum(rgb(p) != WHITE for p in ink),
            "unexpected": sum(rgb(p) != (0, 0, 0)
                              for p in rectangle(block["rect"]) if p not in ink),
        }
    later = expected["later"]
    result["cover"] = {
        "ink_inside_cover": sum(rgb(p)[0] > 80
                                for p in rectangle(expected["cover"]) if p not in later),
        "later_text_expected": len(later),
        "later_text_missing": sum(rgb(p) != GREEN for p in later),
        "later_text_unexpected": sum(rgb(p) == GREEN
                                     for p in rectangle(expected["cover"]) if p not in later),
    }
    result["pass"] = all(row["missing"] == row["unexpected"] == 0 for row in
                         (result["12"], result["24"])) and all(
        result["cover"][key] == 0 for key in
        ("ink_inside_cover", "later_text_missing", "later_text_unexpected"))
    return result


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("image")
    parser.add_argument("--max-errors", type=int, choices=[0], default=0,
                        help="Exact equality requires zero pixel errors")
    args = parser.parse_args()
    return util.run_sweep_metric(lambda: score(*util.read_png(args.image)))


if __name__ == "__main__":
    raise SystemExit(main())
