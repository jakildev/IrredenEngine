#!/usr/bin/env python3
"""Render the Irreden Mono specimen images used by docs/design/native-text.md.

Every image is drawn 1 strike pixel to 1 image pixel (or a whole-number zoom
of that), which is how the engine is meant to display the strikes.
"""

from __future__ import annotations

import argparse
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).parent))
import irreden_mono  # noqa: E402
from render_metric_util import read_png, write_png  # noqa: E402

ROOT = Path(__file__).resolve().parent.parent
TRIXEL_REFERENCE = (
    ROOT / "creations/demos/shape_debug/test/references/macos-debug/text_size_sample.png"
)

BG = (14, 16, 22)
FG = (226, 230, 238)
DIM = (120, 128, 146)
ACCENT = (232, 163, 61)
BLUE = (110, 160, 235)
CELL = (34, 38, 50)
PANEL, EDGE, HILITE, TRACK = (38, 42, 56), (72, 80, 104), (70, 96, 150), (58, 64, 84)

SAMPLE = (
    "The quick brown fox jumps over the lazy dog. 0123456789\n"
    "SPHINX OF BLACK QUARTZ, JUDGE MY VOW! O0 Il1| 5S 8B rn m {[()]}\n"
    "gain = 0.25; lod_min -> 3; pos.x += dt * 1.5e-3  // #4a90e2 @id"
)

INSPECTOR = [
    ("▾ Entity 4812  lantern_post", FG),
    ("  ▸ C_LocalTransform", FG),
    ("  ▾ C_VoxelSetNew", FG),
    ("      size          12 x 30 x 12", DIM),
    ("      lod band      0 .. 3", DIM),
    ("      gpu slot      static", DIM),
    ("  ▾ C_ShapeDescriptor", FG),
    ("      shape         SDF_ROUNDED_BOX", DIM),
    ("      half extents  0.50  1.25  0.50", DIM),
    ("      color         #e8a33d", DIM),
    ("      lod min/max   0 / 2", DIM),
    ("  ▾ C_TextStyle", FG),
    ("      font          Irreden Mono", DIM),
    ("      size          8 px cap, 1x", DIM),
    ("      align         left / top", DIM),
    ("  ▸ C_Modifiers", FG),
    ("  ▸ C_CanvasResidency", FG),
    ("▾ Entity 4813  crate_small", FG),
    ("  ▸ C_LocalTransform", FG),
    ("  ▾ C_VoxelSetNew", FG),
    ("      size          8 x 8 x 8", DIM),
    ("      lod band      0 .. 4", DIM),
    ("      gpu slot      17", DIM),
    ("  ▸ C_HitBox2DGui", FG),
    ("▸ Entity 4814  path_marker", FG),
    ("▸ Entity 4815  path_marker", FG),
    ("▸ Entity 4816  water_tile  (settled)", FG),
]


class Canvas:
    """An RGB image with the few operations the specimen sheets need."""

    def __init__(self, width: int, height: int, fill=BG):
        self.width, self.height = width, height
        self.rows = [bytearray(bytes(fill) * width) for _ in range(height)]

    @classmethod
    def load(cls, path: Path) -> "Canvas":
        width, height, bpp, pixels = read_png(str(path))
        canvas = cls(width, height)
        for y in range(height):
            row = pixels[y * width * bpp : (y + 1) * width * bpp]
            canvas.rows[y] = bytearray(
                row if bpp == 3 else b"".join(row[i : i + 3] for i in range(0, len(row), 4))
            )
        return canvas

    def put(self, x: int, y: int, color) -> None:
        if 0 <= x < self.width and 0 <= y < self.height:
            self.rows[y][x * 3 : x * 3 + 3] = bytes(color)

    def rectangle(self, box, fill=None, outline=None) -> None:
        """Both corners are inside the rectangle."""
        x0, y0, x1, y1 = box
        x0c, x1c = max(x0, 0), min(x1, self.width - 1)
        if fill is not None and x1c >= x0c:
            span = bytes(fill) * (x1c - x0c + 1)
            for y in range(max(y0, 0), min(y1, self.height - 1) + 1):
                self.rows[y][x0c * 3 : (x1c + 1) * 3] = span
        if outline is not None:
            for x in range(x0, x1 + 1):
                self.put(x, y0, outline)
                self.put(x, y1, outline)
            for y in range(y0, y1 + 1):
                self.put(x0, y, outline)
                self.put(x1, y, outline)

    def paste(self, source: "Canvas", box, at) -> None:
        x0, y0, x1, y1 = box
        for dy in range(y1 - y0):
            if 0 <= at[1] + dy < self.height:
                self.rows[at[1] + dy][at[0] * 3 : (at[0] + x1 - x0) * 3] = source.rows[y0 + dy][
                    x0 * 3 : x1 * 3
                ]

    def zoomed(self, factor: int) -> "Canvas":
        out = Canvas(self.width * factor, self.height * factor)
        for y, row in enumerate(self.rows):
            wide = bytearray()
            for x in range(self.width):
                wide += row[x * 3 : x * 3 + 3] * factor
            for dy in range(factor):
                out.rows[y * factor + dy] = bytearray(wide)
        return out

    def save(self, path: Path) -> None:
        write_png(str(path), self.width, self.height, b"".join(self.rows), 3)


_fonts: dict[str, dict] = {}


def font(name: str) -> dict:
    if name not in _fonts:
        _fonts[name] = irreden_mono.build(irreden_mono.MASTERS[name])
    return _fonts[name]


def draw_text(img, name, text, x, y, color=FG, scale=1) -> int:
    """Draw with the cell's top-left at (x, y); returns the y below the block."""
    m = irreden_mono.MASTERS[name]
    glyphs = font(name)
    pen_y = y
    for line in text.split("\n"):
        pen_x = x
        for ch in line:
            for gx, gy in glyphs.get(ch, glyphs["?"]):
                for sy in range(scale):
                    for sx in range(scale):
                        img.put(pen_x + gx * scale + sx, pen_y + (gy + m.top) * scale + sy, color)
            pen_x += m.adv * scale
        pen_y += m.line * scale
    return pen_y


def glyph_sheet(name: str, zoom: int, cols: int = 16) -> Canvas:
    m = irreden_mono.MASTERS[name]
    chars = irreden_mono.CHARSET
    sheet_rows = (len(chars) + cols - 1) // cols
    cell_w, cell_h = (m.adv + 1) * zoom, (m.line + 1) * zoom
    img = Canvas(cols * cell_w + zoom, sheet_rows * cell_h + zoom)
    draw = img
    for i, ch in enumerate(chars):
        ox = (i % cols) * cell_w + zoom
        oy = (i // cols) * cell_h + zoom
        draw.rectangle(
            [ox, oy + m.top * zoom, ox + m.W * zoom - 1, oy + (m.top + m.CAP) * zoom - 1],
            fill=CELL,
        )
        for gx, gy in font(name)[ch]:
            x0, y0 = ox + gx * zoom, oy + (gy + m.top) * zoom
            draw.rectangle([x0, y0, x0 + zoom - 1, y0 + zoom - 1], fill=FG)
    return img


def text_block(names: list[str], width: int) -> Canvas:
    height = 10 + sum(irreden_mono.MASTERS[n].line * 3 + 26 for n in names)
    img = Canvas(width, height)
    y = 8
    for n in names:
        m = irreden_mono.MASTERS[n]
        caption = f"IRREDEN MONO {n}  cell {m.adv}x{m.line}  cap {m.CAP}  x {m.XH}  stem {m.s}"
        draw_text(img, "7", caption, 8, y, ACCENT)
        y = draw_text(img, n, SAMPLE, 8, y + 14) + 12
    return img


def ladder() -> Canvas:
    names = list(irreden_mono.MASTERS)
    line = "Voxel 0.25  O0 Il1 5S 8B  {x += dt}"
    height = sum(irreden_mono.MASTERS[n].line + 6 for n in names) + 16
    img = Canvas(1000, height)
    y = 8
    for n in names:
        m = irreden_mono.MASTERS[n]
        draw_text(img, "7", f"{n:>3}  {m.adv}x{m.line}", 8, y + (m.line - 11) // 2, ACCENT)
        draw_text(img, n, line, 90, y)
        y += m.line + 6
    return img


def widget_column(img, x0, y0, name, scale=1) -> None:
    """The reference capture's widget column, redrawn in mixed case."""
    m = irreden_mono.MASTERS[name]
    draw = img
    line_h = m.line * scale
    row = line_h + 8
    width = 300

    def run_width(text: str) -> int:
        return len(text) * m.adv * scale

    def label(text, x, y, color=FG) -> None:
        draw_text(img, name, text, x, y, color, scale)

    y = y0
    label("Label 0.50", x0, y)
    y += row
    draw.rectangle([x0, y - 3, x0 + 180, y + line_h + 1], fill=PANEL, outline=EDGE)
    label("Button", x0 + (180 - run_width("Button")) // 2, y)
    y += row + 4
    label("Gain", x0, y)
    label("0.25", x0 + width - run_width("0.25"), y)
    y += line_h + 2
    draw.rectangle([x0, y, x0 + width, y + 5], fill=TRACK)
    draw.rectangle([x0 + 70, y - 2, x0 + 86, y + 7], fill=(170, 178, 196))
    y += 16
    draw.rectangle([x0, y, x0 + line_h, y + line_h - 2], fill=PANEL, outline=EDGE)
    draw.rectangle([x0 + 4, y + 4, x0 + line_h - 4, y + line_h - 6], fill=(150, 196, 250))
    label("Lock", x0 + line_h + 10, y)
    y += row + 2
    items = ["Triangle", "Ramp", "Triangle", "Sine"]
    draw.rectangle(
        [x0, y - 3, x0 + width, y + len(items) * (line_h + 2) + 1], fill=PANEL, outline=EDGE
    )
    for i, item in enumerate(items):
        if i == 2:
            draw.rectangle([x0 + 2, y - 1, x0 + width - 2, y + line_h - 1], fill=HILITE)
        label(item, x0 + 12, y)
        if i == 0:
            label("▾", x0 + width - 12 - m.adv * scale, y)
        y += line_h + 2


def inspector_column(img, x0, y0, name, max_height) -> int:
    m = irreden_mono.MASTERS[name]
    y = y0
    count = 0
    for text, color in INSPECTOR:
        if y + m.line > y0 + max_height:
            break
        draw_text(img, name, text, x0, y, color)
        y += m.line
        count += 1
    return count


def comparison() -> Canvas:
    panel_w, panel_h, pad, head, gap = 500, 350, 16, 30, 24
    reference = Canvas.load(TRIXEL_REFERENCE)
    width = 3 * panel_w + 4 * gap
    height = 2 * (panel_h + head) + gap + 26
    img = Canvas(width, height)
    draw = img
    xs = [gap + i * (panel_w + gap) for i in range(3)]
    ys = [head, head + panel_h + head + gap]

    def frame(x, y, title) -> None:
        draw.rectangle([x - 1, y - 1, x + panel_w, y + panel_h], outline=(40, 44, 58))
        draw_text(img, "8", title, x, y - 18, ACCENT)

    frame(xs[0], ys[0], "CURRENT  trixel LARGE, fontSize 1   32x28 device px per cell")
    img.paste(reference, (20, 100, 520, 450), (xs[0], ys[0]))
    frame(xs[0], ys[1], "CURRENT  trixel SMALL, fontSize 1   24x20 device px per cell")
    img.paste(reference, (755, 80, 1255, 430), (xs[0], ys[1]))

    frame(xs[1], ys[0], "IRREDEN MONO 14   12x24 device px per cell")
    widget_column(img, xs[1] + pad, ys[0] + pad, "14")
    frame(xs[1], ys[1], "IRREDEN MONO 8 at 2x   12x24 device px per cell")
    widget_column(img, xs[1] + pad, ys[1] + pad, "8", 2)

    frame(xs[2], ys[0], "IRREDEN MONO 14   12x24 device px per cell")
    inspector_column(img, xs[2] + pad, ys[0] + pad, "14", panel_h - 2 * pad)
    frame(xs[2], ys[1], "IRREDEN MONO 8 at 1x   6x12 device px per cell")
    inspector_column(img, xs[2] + pad, ys[1] + pad, "8", panel_h - 2 * pad)
    note = (
        "Every panel is 500x350 device px, shown 1:1. Current-font panels are crops of the "
        "committed shape_debug reference: a 1280x720 window on a 2x display, gui_scale 1."
    )
    draw_text(img, "8", note, gap, height - 20, DIM)
    return img


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", type=Path, default=ROOT / "docs/design/assets/native-text")
    args = parser.parse_args()
    args.out.mkdir(parents=True, exist_ok=True)

    small = text_block(["7", "8", "10", "10b", "12"], 950)
    images = {
        "ladder.png": ladder(),
        "specimen-small-2x.png": small.zoomed(2),
        "specimen-large.png": text_block(["14", "20", "21", "28"], 1900),
        "glyphs-8-6x.png": glyph_sheet("8", 6),
        "glyphs-14-3x.png": glyph_sheet("14", 3),
        "comparison.png": comparison(),
    }
    for name, image in images.items():
        image.save(args.out / name)
        print(args.out / name, (image.width, image.height))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
