#!/usr/bin/env python3
"""Check that every face of the voxel ball keeps its shade across a yaw step.

At a non-cardinal yaw a voxel face reaches the screen through one of two lanes:
the per-axis store or the overflow list. A camera quadrant step (45, 135, 225
and 315 degrees) moves faces from one to the other, so a term the two lanes
compute differently shows as whole faces changing shade in one step.

The fixture is the ShapeDebug voxel ball, whose cells are known, so each face is
projected and depth-sorted here and no owner-coded capture is needed. A face's
colour is the most common colour of the pixels it owns; faces under
``--min-face-px`` pixels are not scored. Each frame's projected silhouette must
match the captured one, so a capture of another scene is an error.

Capture recipe (2560x1440 framebuffer; the crop files are read)::

    fleet-run IRShapeDebug --spin-shape sphere --spin-shape-voxel --pivot-origin \\
        --spin-yaw 30 --auto-screenshot 360 --zoom 8 --debug-overlay ao
    python3 scripts/render-yaw-face-level-metric.py --overlay ao \\
        build/creations/demos/shape_debug/save_files/screenshots

``--overlay ao`` reads the AO overlay: a store-lane face is green to red, an
overflow-lane face is grey, and green is the AO level in both. It also requires
overflow faces at each contact level in ``CONTACT_LEVELS``. ``--overlay none``
reads the same sweep without ``--debug-overlay`` and compares lit colours; faces
crossed by a moving shadow edge change there too, so ``every_step_changes`` is
reported and not gated.
"""

import argparse
import itertools
import math
from collections import Counter, defaultdict
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path

import render_metric_util as util
from render_fixture_geometry import iso, view

CROP = "center"
SHOTS = 360
CROSSINGS = (45, 135, 225, 315)
# ShapeDebug's sphere case: radius 4 on an 11^3 grid, baked at a 0.5 threshold.
BALL_REACH = 4.5
BALL_HALF_EXTENT = 5
# Framebuffer pixels per iso unit at zoom 8.
ISO_SCALE = (32, 16)
# One contact and two contacts, as 8-bit AO levels.
CONTACT_LEVELS = (231, 206)
MIN_SILHOUETTE_IOU = 0.97
NORMALS = tuple(tuple(sign if i == axis else 0 for i in range(3))
                for axis in range(3) for sign in (-1, 1))


def ball_cells() -> set[tuple[int, int, int]]:
    span = range(-BALL_HALF_EXTENT, BALL_HALF_EXTENT + 1)
    return {cell for cell in itertools.product(span, repeat=3)
            if math.hypot(*cell) <= BALL_REACH}


def exposed_faces(cells) -> list[tuple[tuple, tuple]]:
    return [(cell, normal) for cell in sorted(cells) for normal in NORMALS
            if tuple(c + n for c, n in zip(cell, normal)) not in cells]


def face_corners(cell, normal):
    axis = next(i for i, n in enumerate(normal) if n)
    u, v = (i for i in range(3) if i != axis)
    for du, dv in ((-.5, -.5), (.5, -.5), (.5, .5), (-.5, .5)):
        point = [c + n / 2 for c, n in zip(cell, normal)]
        point[u] += du
        point[v] += dv
        yield tuple(point)


def owner_labels(faces, yaw: float, width: int, height: int) -> list[int]:
    """Row-major face index + 1 per pixel, 0 for background."""
    labels = [0] * (width * height)
    depth = [math.inf] * (width * height)
    for index, (cell, normal) in enumerate(faces):
        if sum(view(normal, yaw)) >= -1e-9:
            continue
        polygon = []
        for corner in face_corners(cell, normal):
            seen = view(corner, yaw)
            x, y = iso(seen)
            polygon.append((width / 2 + x * ISO_SCALE[0],
                            height / 2 + y * ISO_SCALE[1], sum(seen)))
        util.raster_polygon_depth(labels, depth, width, height, polygon, index + 1)
    return labels


def face_colours(labels, pixels: bytes, bpp: int, min_face_px: int) -> dict[int, tuple]:
    """The most common colour of each face; raises when the silhouettes disagree."""
    owned = defaultdict(Counter)
    both = either = 0
    for index, label in enumerate(labels):
        colour = pixels[index * bpp:index * bpp + 3]
        drawn = any(colour)
        if label:
            owned[label][colour] += 1
        both += bool(label) and drawn
        either += bool(label) or drawn
    if not either or both / either < MIN_SILHOUETTE_IOU:
        raise ValueError(
            f"captured silhouette does not match the ball ({both} of {either} px agree)")
    return {label: tuple(colours.most_common(1)[0][0])
            for label, colours in owned.items() if colours.total() >= min_face_px}


def measure_frame(path: Path, yaw_degrees: float, min_face_px: int) -> dict[int, tuple]:
    width, height, bpp, pixels = util.read_png(str(path))
    if bpp not in (3, 4):
        raise ValueError(f"{path}: unsupported {bpp} bytes per pixel")
    labels = owner_labels(exposed_faces(ball_cells()), math.radians(yaw_degrees), width, height)
    try:
        return face_colours(labels, bytes(pixels), bpp, min_face_px)
    except ValueError as error:
        raise ValueError(f"{path.name}: {error}") from error


def ao_lane(colour) -> tuple[str, int]:
    red, green, blue = colour
    return ("overflow" if red == green == blue else "store", green)


def changed_faces(before: dict, after: dict, overlay: str, tolerance: int) -> tuple[int, int]:
    """(faces scored in both frames, how many of them changed)."""
    shared = before.keys() & after.keys()
    if not shared:
        raise ValueError("no face is scored on both sides of a step")
    channels = slice(1, 2) if overlay == "ao" else slice(0, 3)
    changed = sum(
        max(abs(a - b) for a, b in zip(before[f][channels], after[f][channels])) > tolerance
        for f in shared)
    return len(shared), changed


def summarize(frames: list[dict], overlay: str, tolerance: int) -> dict:
    """Grade one sweep, one frame per degree."""
    rows = []
    for yaw in CROSSINGS:
        pair = frames[yaw - 1], frames[yaw + 1]
        if overlay == "ao" and not all(
                any(ao_lane(c)[0] == "overflow" for c in frame.values()) for frame in pair):
            raise ValueError(f"no overflow-lane face beside yaw {yaw}")
        scored, changed = changed_faces(*pair, overlay, tolerance)
        rows.append({"from": yaw - 1, "to": yaw + 1, "faces": scored, "changed": changed})
    result = {
        "overlay": overlay,
        "tolerance": tolerance,
        "crossings": rows,
        "every_step_changes": sum(
            changed_faces(frames[i], frames[(i + 1) % len(frames)], overlay, tolerance)[1]
            for i in range(len(frames))),
        "pass": all(row["changed"] == 0 for row in rows),
    }
    if overlay == "ao":
        levels = Counter(ao_lane(c) for frame in frames for c in frame.values())
        for lane in ("store", "overflow"):
            result[f"{lane}_levels"] = {
                str(level): count for (name, level), count in sorted(levels.items())
                if name == lane}
        result["pass"] &= all(levels["overflow", level] for level in CONTACT_LEVELS)
    return result


def measure(directory: Path, overlay: str, tolerance: int, min_face_px: int) -> dict:
    paths = util.newest_captures(directory, SHOTS, crop=CROP)
    with ProcessPoolExecutor() as pool:
        frames = list(pool.map(measure_frame, paths, range(SHOTS),
                               itertools.repeat(min_face_px), chunksize=6))
    return {"directory": str(directory)} | summarize(frames, overlay, tolerance)


def main() -> int:
    parser = argparse.ArgumentParser(
        description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("directory", type=Path, help="screenshot directory of one sweep")
    parser.add_argument("--overlay", choices=("ao", "none"), required=True)
    parser.add_argument("--channel-tolerance", type=int, default=1)
    parser.add_argument("--min-face-px", type=int, default=100)
    args = parser.parse_args()
    return util.run_sweep_metric(lambda: measure(
        args.directory, args.overlay, args.channel_tolerance, args.min_face_px))


if __name__ == "__main__":
    raise SystemExit(main())
