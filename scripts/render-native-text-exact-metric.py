#!/usr/bin/env python3
"""Compare the native-text fixture with the committed BDF coverage, without tolerance.

At a text scale above 1 each run is the strike the selection rule picks for
its device size, every pixel replicated by the strike's whole factor."""

from __future__ import annotations

import argparse
import math
from pathlib import Path

import render_metric_util as util

FONT_ROOT = Path(__file__).resolve().parents[1] / "engine/data/fonts/irreden_mono"
# Irreden Mono's regular strikes by pixel size.
STRIKES = {11: "6x11", 12: "6x12", 16: "8x16", 20: "10x20", 24: "12x24", 32: "16x32",
           36: "18x36", 48: "24x48"}
SAMPLE = "Agjp 0159 ->"
HIDDEN = "HIDDEN BEFORE"
LATER = "After gj 09"
WHITE = (255, 255, 255)
GREEN = (20, 255, 80)


def select_strike(target: int) -> tuple[int, int]:
    """The strike S and whole factor k with S * k <= target that maximize the
    product, then S: an independent statement of the engine's selection rule."""
    fits = [(size * (target // size), size) for size in STRIKES if size <= target]
    if not fits:
        raise ValueError(f"no Irreden Mono strike at or below {target} px")
    _, size = max(fits)
    return size, target // size


def bdf_run(path: Path, text: str, factor: int):
    """Rasterize BBX/bearing/advance independently of the engine's loader, each
    pixel replicated by `factor`. Returns the ink and the run's bounds (the
    advance box by the line height, united with the ink)."""
    glyphs = {}
    ascent = descent = 0
    lines = iter(path.read_text().splitlines())
    for line in lines:
        words = line.split()
        if not words:
            continue
        if words[0] == "FONT_ASCENT":
            ascent = int(words[1])
        elif words[0] == "FONT_DESCENT":
            descent = int(words[1])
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
    unit = set()
    for char in text:
        advance, ink = glyphs[ord(char)]
        unit.update((pen + x, y) for x, y in ink)
        pen += advance
    if not unit:
        raise ValueError("BDF fixture has no ink")
    result = {(x * factor + i, y * factor + j)
              for x, y in unit for j in range(factor) for i in range(factor)}
    left = min(0, min(x for x, _ in result))
    top = min(0, min(y for _, y in result))
    right = max(pen * factor, max(x for x, _ in result) + 1)
    bottom = max((ascent + descent) * factor, max(y for _, y in result) + 1)
    return result, (right - left, bottom - top)


def run_at(text: str, size: int, text_scale: int):
    strike, factor = select_strike(size * text_scale)
    return bdf_run(FONT_ROOT / f"irreden_mono_{STRIKES[strike]}.bdf", text, factor)


def fixture(width: int, height: int, text_scale: int = 1, extra_size: int = 0) -> dict:
    # The fixture uses the default 1280x720 game resolution and GUI scale 1:
    # a GUI texel is 2x1 game pixels.
    scale_x, scale_y = width / 1280, height / 720
    if scale_x != scale_y or scale_x not in (1, 2, 3):
        raise ValueError("native-text fixture requires a 1280x720 window at integer content scale")
    texel_x, texel_y = 2 * scale_x, scale_y

    def origin(x, y):
        return (math.floor(width / 2 + x * texel_x + .5),
                math.floor(height / 2 + y * texel_y + .5))

    blocks = {}
    runs = [(12, -80), (24, -40)]
    if extra_size:
        runs.append((extra_size, -140))
    for size, y in runs:
        ox, oy = origin(-80, y)
        ink, (run_width, run_height) = run_at(SAMPLE, size, text_scale)
        check_width = max(run_width, 12 * len(SAMPLE) * text_scale)
        blocks[str(size)] = {"ink": {(ox + x, oy + y) for x, y in ink},
                             "rect": (ox - 2, oy - 2, check_width + 4, run_height + 4)}
    ox, oy = origin(-79, 41)
    later = {(ox + x, oy + y) for x, y in run_at(LATER, 12, text_scale)[0]}
    # The cover keeps a 2-texel margin round the hidden run, and is never
    # smaller than 100x30 texels.
    _, (hidden_w, hidden_h) = run_at(HIDDEN, 24, text_scale)
    cover_w = max(100, math.ceil(hidden_w / texel_x) + 4)
    cover_h = max(30, math.ceil(hidden_h / texel_y) + 4)
    left, top = origin(-82, 38)
    right, bottom = origin(-82 + cover_w, 38 + cover_h)
    return {"blocks": blocks, "later": later, "cover": (left, top, right - left, bottom - top)}


def score(width: int, height: int, bpp: int, pixels: bytes,
          text_scale: int = 1, extra_size: int = 0) -> dict:
    expected = fixture(width, height, text_scale, extra_size)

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
    exact = all(row["missing"] == row["unexpected"] == 0 for row in result.values())
    later = expected["later"]
    result["cover"] = {
        "ink_inside_cover": sum(rgb(p)[0] > 80
                                for p in rectangle(expected["cover"]) if p not in later),
        "later_text_expected": len(later),
        "later_text_missing": sum(rgb(p) != GREEN for p in later),
        "later_text_unexpected": sum(rgb(p) == GREEN
                                     for p in rectangle(expected["cover"]) if p not in later),
    }
    result["pass"] = exact and all(
        result["cover"][key] == 0 for key in
        ("ink_inside_cover", "later_text_missing", "later_text_unexpected"))
    return result


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("image")
    parser.add_argument("--max-errors", type=int, choices=[0], default=0,
                        help="Exact equality requires zero pixel errors")
    parser.add_argument("--text-scale", type=int, choices=[1, 2, 3, 4], default=1,
                        help="The --text-scale the sample was captured at")
    parser.add_argument("--extra-size", type=int, choices=[16, 32], default=0,
                        help="Additional sample size on the second capture")
    args = parser.parse_args()
    return util.run_sweep_metric(
        lambda: score(*util.read_png(args.image), args.text_scale, args.extra_size))


if __name__ == "__main__":
    raise SystemExit(main())
