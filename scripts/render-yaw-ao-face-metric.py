#!/usr/bin/env python3
"""Check face-AO palette agreement at yaw route transitions.

The ShapeDebug voxel balls use an ochre material whose shadowed faces are a
stable render oracle: face-canonical AO produces a small palette shared by the
frames on both sides of a transition, while per-trixel AO introduces colours
that occur only on the transition frame.  The semantic colour mask makes the
probe independent of Retina scale and of the ball's screen-space motion.

Capture recipe::

    fleet-run IRShapeDebug --spin-yaw 30 --zoom 16 --auto-screenshot 720
    python3 scripts/render-yaw-ao-face-metric.py \
        build/creations/demos/shape_debug/save_files/screenshots
"""

import argparse
from collections import Counter
from pathlib import Path

import render_metric_util as util

DEFAULT_YAWS = (0.0, 270.0, 315.0)


def parse_yaws(value: str) -> tuple[float, ...]:
    try:
        yaws = tuple(float(part) for part in value.split(","))
    except ValueError as error:
        raise argparse.ArgumentTypeError("yaws must be comma-separated degrees") from error
    if not yaws or any(yaw < 0.0 or yaw >= 360.0 for yaw in yaws):
        raise argparse.ArgumentTypeError("each yaw must satisfy 0 <= yaw < 360")
    return yaws


def yaw_index(yaw: float, shots: int) -> int:
    exact = yaw * shots / 360.0
    index = round(exact)
    if shots < 3 or abs(exact - index) > 1.0e-9:
        raise ValueError(f"yaw {yaw:g} does not land on a frame in a {shots}-shot sweep")
    return index % shots


def is_shadowed_ochre(rgb: tuple[int, int, int]) -> bool:
    red, green, blue = rgb
    return 45 < red < 180 and red * 10 > green * 11 and green * 10 > blue * 14 and blue > 20


def palette(pixels: bytes) -> Counter[tuple[int, int, int]]:
    colours = (tuple(pixels[offset:offset + 3]) for offset in range(0, len(pixels), 3))
    return Counter(colour for colour in colours if is_shadowed_ochre(colour))


def nearest_distance(colour: tuple[int, int, int], references) -> int:
    return min(max(abs(a - b) for a, b in zip(colour, other)) for other in references)


def transition_palette(previous: bytes, current: bytes, following: bytes,
                       tolerance: int = 2) -> dict:
    previous_palette = palette(previous)
    current_palette = palette(current)
    following_palette = palette(following)
    references = set(previous_palette) | set(following_palette)
    if not current_palette:
        raise ValueError("transition frame has no shadowed ochre pixels")
    if not references:
        raise ValueError("neighbour frames have no shadowed ochre pixels")
    novel = Counter({
        colour: count for colour, count in current_palette.items()
        if nearest_distance(colour, references) > tolerance
    })
    total = sum(current_palette.values())
    return {
        "selected_px": total,
        "palette_size": len(current_palette),
        "novel_px": sum(novel.values()),
        "novel_pct": 100.0 * sum(novel.values()) / total,
        "palette": [[list(colour), count] for colour, count in current_palette.most_common(16)],
        "novel_palette": [[list(colour), count] for colour, count in novel.most_common(16)],
    }


def load_rgb(path: Path) -> tuple[int, int, bytes]:
    width, height, bpp, pixels = util.read_png(str(path))
    if bpp not in (3, 4):
        raise ValueError(f"{path}: unsupported {bpp} bytes per pixel")
    if bpp == 3:
        return width, height, bytes(pixels)
    rgb = bytearray(width * height * 3)
    rgb[0::3] = pixels[0::4]
    rgb[1::3] = pixels[1::4]
    rgb[2::3] = pixels[2::4]
    return width, height, bytes(rgb)


def measure(directory: Path, shots: int, yaws: tuple[float, ...],
            max_novel_pct: float, tolerance: int) -> dict:
    paths = util.newest_captures(directory, shots)
    cache = {}
    expected_size = None
    rows = []
    for yaw in yaws:
        index = yaw_index(yaw, shots)
        frame_indices = ((index - 1) % shots, index, (index + 1) % shots)
        for frame_index in frame_indices:
            if frame_index not in cache:
                width, height, pixels = load_rgb(paths[frame_index])
                if expected_size is None:
                    expected_size = (width, height)
                elif expected_size != (width, height):
                    raise ValueError("sweep frames have different sizes")
                cache[frame_index] = pixels
        row = transition_palette(*(cache[i] for i in frame_indices), tolerance)
        row.update({
            "yaw": yaw,
            "frame": index,
            "images": [paths[i].name for i in frame_indices],
            "pass": row["novel_pct"] <= max_novel_pct,
        })
        row["novel_pct"] = round(row["novel_pct"], 6)
        rows.append(row)
    return {
        "directory": str(directory),
        "shots": shots,
        "size": list(expected_size),
        "channel_tolerance": tolerance,
        "max_novel_pct": max_novel_pct,
        "rows": rows,
        "pass": all(row["pass"] for row in rows),
    }


def main() -> int:
    parser = argparse.ArgumentParser(
        description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("directory", type=Path, help="screenshot directory of one sweep")
    parser.add_argument("--shots", type=int, default=720)
    parser.add_argument("--yaws", type=parse_yaws, default=DEFAULT_YAWS)
    parser.add_argument("--max-novel-pct", type=float, default=1.0)
    parser.add_argument("--channel-tolerance", type=int, default=2)
    args = parser.parse_args()
    return util.run_sweep_metric(lambda: measure(
        args.directory, args.shots, args.yaws,
        args.max_novel_pct, args.channel_tolerance))


if __name__ == "__main__":
    raise SystemExit(main())
