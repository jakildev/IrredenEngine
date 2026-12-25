"""Shared helpers for the structural render-metric suite.

``render-shadow-metric.py`` sets the pattern: a backend-agnostic,
zoom-stable structural property of a single capture, gated by render-verify's
``structural`` manifest block. Its three sibling metrics are
``render-coverage-metric.py`` (interior holes), ``render-silhouette-metric.py``
(edge raggedness) and ``render-clip-metric.py`` (bbox occupancy). They share
the same primitives, so the per-pixel classification, the ROI math and the
4-connected flood fill live here once rather than triplicated across the three
dashed-name scripts.

``read_png`` / ``write_png`` live in the dashed-name ``render-compare.py``;
this module does the ``importlib`` dance once so a metric script can simply
``import render_metric_util`` (its own ``scripts/`` dir is ``sys.path[0]``
when run as ``python3 scripts/render-<metric>-metric.py``).

Pure stdlib — this module is on the gating path (a manifest's structural
metrics import it), so it must run on a host without Pillow; see the
"Harness dependency contract" in ``docs/agents/VALIDATION.md``.
"""

from __future__ import annotations

import argparse
import importlib.machinery
import importlib.util
import json
import math
import re
import struct
import sys
import zlib
from array import array
from collections import deque
from pathlib import Path

# read_png / write_png live in the sibling render-compare.py (dashed name ->
# importlib). Centralised here so the metric scripts don't each repeat it.
_CMP = Path(__file__).with_name("render-compare.py")
_loader = importlib.machinery.SourceFileLoader("render_compare", str(_CMP))
_spec = importlib.util.spec_from_loader("render_compare", _loader)
_mod = importlib.util.module_from_spec(_spec)
sys.modules["render_compare"] = _mod
_loader.exec_module(_mod)
read_png = _mod.read_png
write_png = _mod.write_png

# A capture's empty field is the engine's clear colour — black in every demo
# that feeds these gates (verified against the committed shape_debug
# references). ``bg_tol`` absorbs the AA gradient where the silhouette meets
# the field; it is deliberately loose enough to swallow edge anti-aliasing but
# tight enough that a lit interior face (the dimmest sampled ~ (40,80,88)) still
# reads as foreground.
DEFAULT_BG = (0, 0, 0)
DEFAULT_BG_TOL = 16

# Flood fill / component passes are O(ROI pixels). A full 2560x1440 retina
# frame is ~3.7M px which is tractable in pure Python (a few seconds); guard a
# pathological ROI so a tool never hangs silently. Production manifest gates
# should ROI-scope to the solid to stay fast — full-frame is for calibration.
MAX_FLOOD_PX = 4_000_000


# SHADOW debug-overlay classification (engine render mode ``SHADOW``: magenta
# = shadowed, black = lit; see ``engine/render/CLAUDE.md``). The bounds are
# loose enough to absorb AA / FP jitter on the overlay's flat fills. Shared so
# the shadow oracles all binarize the same capture the same way — two metrics
# reading different masks off one PNG cannot be compared.
SHADOW_MIN_RB = 180   # magenta: high red AND blue
SHADOW_MAX_G = 90     # magenta: low green
LIT_MAX = 70          # lit: all channels near zero


def newest_captures(directory: Path, count: int, crop: str = "") -> list[Path]:
    """The newest ``count`` auto-screenshot captures in ``directory``, in shot order.

    ``crop`` names a shot's ROI crop, whose files are read instead of the full frames.
    """
    suffix = rf"(?:_.*)?__crop_{re.escape(crop)}" if crop else ""
    capture = re.compile(rf"screenshot_(\d+){suffix}\.png$")
    found = sorted((int(m.group(1)), path) for path in directory.iterdir()
                   if (m := capture.search(path.name)))
    if len(found) < count:
        raise ValueError(f"{directory}: {len(found)} captures, sweep needs {count}")
    return [path for _, path in found[-count:]]


def color_share(path: Path, colors) -> float:
    """Percentage of pixels exactly matching one of ``colors`` (RGB; alpha ignored)."""
    width, height, bpp, pixels = read_png(str(path))
    count = width * height
    rgba = bytearray(pixels) if bpp == 4 else bytearray(count * 4)
    if bpp == 3:
        for channel in range(3):
            rgba[channel::4] = pixels[channel::3]
    elif bpp != 4:
        raise ValueError(f"{path}: unsupported {bpp} bytes per pixel")
    rgba[3::4] = b"\xff" * count
    words = array("I")
    if words.itemsize != 4:
        raise ValueError("array 'I' is not 32-bit on this interpreter")
    words.frombytes(bytes(rgba))
    hits = sum(words.count(int.from_bytes(bytes((*rgb, 255)), sys.byteorder))
               for rgb in colors)
    return 100.0 * hits / count


def run_sweep_metric(measure) -> int:
    """Run a capture-sweep metric: print ``measure()``'s JSON result and return
    0 when it passes, 1 when it fails, 2 when the sweep could not be read."""
    try:
        result = measure()
    except (OSError, ValueError, struct.error, IndexError, zlib.error) as error:
        print(json.dumps({"error": str(error)}))
        return 2
    print(json.dumps(result))
    return 0 if result["pass"] else 1


def parse_roi(s: str | None) -> tuple[int, int, int, int] | None:
    """``"x,y,w,h"`` -> tuple, or None. Raises argparse error on a bad form."""
    if not s:
        return None
    parts = [int(p) for p in s.split(",")]
    if len(parts) != 4:
        raise argparse.ArgumentTypeError("roi must be x,y,w,h")
    return tuple(parts)  # type: ignore[return-value]


def parse_rgb(s: str) -> tuple[int, int, int]:
    """``"r,g,b"`` -> tuple. Raises argparse error on a bad form."""
    parts = [int(p) for p in s.split(",")]
    if len(parts) != 3:
        raise argparse.ArgumentTypeError("colour must be r,g,b")
    return tuple(parts)  # type: ignore[return-value]


def resolve_roi(
    roi: tuple[int, int, int, int] | None, w: int, h: int
) -> tuple[int, int, int, int]:
    """Clamp/validate an ROI against image bounds (None -> whole image)."""
    if roi is None:
        return 0, 0, w, h
    rx, ry, rw, rh = roi
    if rx < 0 or ry < 0 or rx + rw > w or ry + rh > h or rw <= 0 or rh <= 0:
        raise ValueError(f"roi {roi} out of bounds for {w}x{h} image")
    return rx, ry, rw, rh


def foreground_mask(
    path: str,
    roi: tuple[int, int, int, int] | None = None,
    bg: tuple[int, int, int] = DEFAULT_BG,
    bg_tol: int = DEFAULT_BG_TOL,
) -> tuple[bytearray, int, int, int, tuple[int, int, int, int]]:
    """Build a 0/1 foreground mask over the ROI of a capture.

    A pixel is foreground (mask == 1) when it differs from ``bg`` by more than
    ``bg_tol`` on any channel — i.e. it is the rendered solid, not the cleared
    field. Returns ``(mask, rw, rh, fg_px, (rx, ry, rw, rh))`` where ``mask``
    is row-major over the ROI grid.
    """
    w, h, bpp, pix = read_png(path)
    px = array("B", pix)
    rx, ry, rw, rh = resolve_roi(roi, w, h)
    br, bg_g, bb = bg
    mask = bytearray(rw * rh)
    fg = 0
    for j in range(rh):
        row = (ry + j) * w
        mbase = j * rw
        for i in range(rw):
            o = (row + rx + i) * bpp
            if (abs(px[o] - br) > bg_tol or abs(px[o + 1] - bg_g) > bg_tol
                    or abs(px[o + 2] - bb) > bg_tol):
                mask[mbase + i] = 1
                fg += 1
    return mask, rw, rh, fg, (rx, ry, rw, rh)


def classify_shadow(r: int, g: int, b: int) -> int:
    """1 = shadowed (magenta), -1 = lit (black), 0 = neither (bg/entity)."""
    if r >= SHADOW_MIN_RB and b >= SHADOW_MIN_RB and g <= SHADOW_MAX_G:
        return 1
    if r <= LIT_MAX and g <= LIT_MAX and b <= LIT_MAX:
        return -1
    return 0


def shadow_mask(
    path: str,
    roi: tuple[int, int, int, int] | None = None,
) -> tuple[bytearray, int, int, int, int, tuple[int, int, int, int]]:
    """Build a 0/1 shadow mask over the ROI of a SHADOW-overlay capture.

    Returns ``(mask, rw, rh, shadow_px, lit_px, (rx, ry, rw, rh))`` where
    ``mask`` is row-major over the ROI grid. Pixels that are neither shadowed
    nor lit (entities, background) are 0 in the mask and counted in neither
    tally, so ``shadow_px + lit_px`` is the classified population, not the ROI.
    """
    w, h, bpp, pix = read_png(path)
    px = array("B", pix)
    rx, ry, rw, rh = resolve_roi(roi, w, h)
    mask = bytearray(rw * rh)
    shadow_px = 0
    lit_px = 0
    for j in range(rh):
        row = (ry + j) * w
        mbase = j * rw
        for i in range(rw):
            o = (row + rx + i) * bpp
            c = classify_shadow(px[o], px[o + 1], px[o + 2])
            if c == 1:
                mask[mbase + i] = 1
                shadow_px += 1
            elif c == -1:
                lit_px += 1
    return mask, rw, rh, shadow_px, lit_px, (rx, ry, rw, rh)


def components(mask: bytearray, w: int, h: int) -> tuple[int, int]:
    """4-connected component count + largest size over a 0/1 mask."""
    seen = bytearray(len(mask))
    comps = 0
    largest = 0
    for start in range(len(mask)):
        if not mask[start] or seen[start]:
            continue
        comps += 1
        size = 0
        q = deque((start,))
        seen[start] = 1
        while q:
            idx = q.popleft()
            size += 1
            x = idx % w
            y = idx // w
            if x > 0 and mask[idx - 1] and not seen[idx - 1]:
                seen[idx - 1] = 1
                q.append(idx - 1)
            if x < w - 1 and mask[idx + 1] and not seen[idx + 1]:
                seen[idx + 1] = 1
                q.append(idx + 1)
            if y > 0 and mask[idx - w] and not seen[idx - w]:
                seen[idx - w] = 1
                q.append(idx - w)
            if y < h - 1 and mask[idx + w] and not seen[idx + w]:
                seen[idx + w] = 1
                q.append(idx + w)
        if size > largest:
            largest = size
    return comps, largest


def enclosed_holes(mask: bytearray, w: int, h: int) -> bytearray:
    """Return a 0/1 mask of *enclosed* background pixels.

    A background pixel (``mask == 0``) is enclosed when it cannot reach the
    ROI border through other background pixels — i.e. it is a hole punched in
    the solid rather than part of the exterior field. Computed by flood-filling
    the exterior from the border; whatever background it does not reach is a
    hole. 4-connected, matching ``components``.
    """
    n = len(mask)
    exterior = bytearray(n)  # 1 = background reachable from the border
    q: deque[int] = deque()

    def _seed(idx: int) -> None:
        if not mask[idx] and not exterior[idx]:
            exterior[idx] = 1
            q.append(idx)

    for x in range(w):
        _seed(x)              # top row
        _seed((h - 1) * w + x)  # bottom row
    for y in range(h):
        _seed(y * w)            # left column
        _seed(y * w + w - 1)    # right column

    while q:
        idx = q.popleft()
        x = idx % w
        y = idx // w
        if x > 0:
            _seed(idx - 1)
        if x < w - 1:
            _seed(idx + 1)
        if y > 0:
            _seed(idx - w)
        if y < h - 1:
            _seed(idx + w)

    holes = bytearray(n)
    for i in range(n):
        if not mask[i] and not exterior[i]:
            holes[i] = 1
    return holes


def perimeter(mask: bytearray, w: int, h: int) -> int:
    """Boundary-edge count of the foreground: for each fg pixel, the number of
    its 4-neighbours that are background or outside the grid. Scales linearly
    with the silhouette boundary length, so ``perimeter**2 / area`` is a
    scale-invariant raggedness measure.
    """
    edges = 0
    for idx in range(len(mask)):
        if not mask[idx]:
            continue
        x = idx % w
        y = idx // w
        if x == 0 or not mask[idx - 1]:
            edges += 1
        if x == w - 1 or not mask[idx + 1]:
            edges += 1
        if y == 0 or not mask[idx - w]:
            edges += 1
        if y == h - 1 or not mask[idx + w]:
            edges += 1
    return edges


def add_common_args(ap: argparse.ArgumentParser) -> None:
    """The ROI + background classification flags shared by every metric."""
    ap.add_argument("image", help="PNG capture to measure.")
    ap.add_argument("--roi", type=parse_roi, default=None,
                    help="x,y,w,h region of interest (default: whole image).")
    ap.add_argument("--bg", type=parse_rgb, default=DEFAULT_BG,
                    help="background/clear colour r,g,b (default: 0,0,0).")
    ap.add_argument("--bg-tol", type=int, default=DEFAULT_BG_TOL,
                    help="per-channel tolerance for the background match.")


def emit(result: dict, failed: list[str]) -> int:
    """Stamp pass/reason, print the JSON object, return the exit code.

    Uniform contract for the structural-metric scripts (see render-verify.py
    ``_run_structural_metric``): 0 = within thresholds, 1 = a threshold was
    exceeded. I/O / format errors (exit 2) are handled by the caller.
    """
    result["pass"] = not failed
    if failed:
        result["reason"] = "; ".join(failed)
    print(json.dumps(result, indent=2))
    return 1 if failed else 0


def centroid(points: list[tuple[float, float, float]]) -> tuple[float, float, float]:
    """Geometric centroid of a set of 3D points."""
    return tuple(sum(p[i] for p in points) / len(points) for i in range(3))


def ray_box_distance(origin, direction, low, high, span: float) -> float:
    """Closest approach of ``origin + t * direction``, 0 <= t <= span, to a box.

    The distance from a point to a box is convex along a line, so a ternary
    search over t finds the minimum.
    """
    def distance(t):
        gaps = [max(low[i] - origin[i] - t * direction[i], 0.0,
                    origin[i] + t * direction[i] - high[i]) for i in range(3)]
        return math.sqrt(sum(g * g for g in gaps))
    near, far = 0.0, span
    for _ in range(64):
        third = (far - near) / 3.0
        if distance(near + third) < distance(far - third):
            far -= third
        else:
            near += third
    return distance((near + far) / 2.0)


def raster_polygon(mask: bytearray | list, w: int, h: int,
                   polygon: list[tuple[float, float]], label: int) -> None:
    """Fill a convex polygon into a row-major label mask at pixel centres.

    A pixel is inside when its centre ``(x + .5, y + .5)`` lies within the
    polygon; edges use the half-open scanline rule so two polygons sharing
    an edge never double-cover a pixel. The mask is a byte mask for labels
    below 256 or a list for wider ids. Shared by the projected-face oracles
    (``render-source-face-metric.py``, ``render-revox-face-metric.py``).
    """
    fill = bytes([label]) if isinstance(mask, bytearray) else [label]
    edges = list(zip(polygon, polygon[1:] + polygon[:1]))
    first = max(0, math.ceil(min(y for _, y in polygon) - .5))
    last = min(h, math.ceil(max(y for _, y in polygon) - .5))
    for y in range(first, last):
        intersections = []
        for (ax, ay), (bx, by) in edges:
            if min(ay, by) <= y + .5 < max(ay, by):
                intersections.append(ax + (y + .5 - ay) * (bx - ax) / (by - ay))
        if len(intersections) < 2:
            continue
        left = max(0, math.ceil(min(intersections) - .5))
        right = min(w, math.ceil(max(intersections) - .5))
        if right > left:
            mask[y * w + left:y * w + right] = fill * (right - left)


def raster_polygon_depth(labels: bytearray, depth: list[float], w: int, h: int,
                         polygon: list[tuple[float, float, float]], label: int) -> None:
    """Fill a convex planar polygon into a label mask with a per-pixel depth test.

    Each vertex is ``(x, y, d)``: framebuffer position plus the depth the
    engine sorts on (view-frame x+y+z). Depth is affine over the screen for an
    orthographic projection of a plane, so it is interpolated from three
    vertices and compared at each pixel centre; the nearer (smaller) depth
    owns the pixel. A polygon that projects to a line is skipped.
    """
    (x0, y0, d0), (x1, y1, d1), (x2, y2, d2) = polygon[0], polygon[1], polygon[-1]
    det = (x1 - x0) * (y2 - y0) - (x2 - x0) * (y1 - y0)
    if abs(det) < 1e-12:
        return
    slope_x = ((d1 - d0) * (y2 - y0) - (d2 - d0) * (y1 - y0)) / det
    slope_y = ((d2 - d0) * (x1 - x0) - (d1 - d0) * (x2 - x0)) / det
    flat = [(x, y) for x, y, _ in polygon]
    edges = list(zip(flat, flat[1:] + flat[:1]))
    first = max(0, math.ceil(min(y for _, y in flat) - .5))
    last = min(h, math.ceil(max(y for _, y in flat) - .5))
    for y in range(first, last):
        intersections = []
        for (ax, ay), (bx, by) in edges:
            if min(ay, by) <= y + .5 < max(ay, by):
                intersections.append(ax + (y + .5 - ay) * (bx - ax) / (by - ay))
        if len(intersections) < 2:
            continue
        left = max(0, math.ceil(min(intersections) - .5))
        right = min(w, math.ceil(max(intersections) - .5))
        row = y * w
        for x in range(left, right):
            d = d0 + (x + .5 - x0) * slope_x + (y + .5 - y0) * slope_y
            if d < depth[row + x]:
                depth[row + x] = d
                labels[row + x] = label
