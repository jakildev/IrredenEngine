#!/usr/bin/env python3
"""Verify that changed shadow pixels only become lighter or darker."""

import argparse
import sys
from pathlib import Path

from PIL import Image, ImageChops, ImageFilter, ImageOps


def changed_mask(parent: Image.Image, head: Image.Image) -> Image.Image:
    difference = ImageChops.difference(parent, head)
    red, green, blue = difference.split()
    mask = ImageChops.lighter(ImageChops.lighter(red, green), blue)
    return mask.point(lambda value: 255 if value else 0)


def nonzero_mask(image: Image.Image) -> Image.Image:
    red, green, blue = image.split()
    mask = ImageChops.lighter(ImageChops.lighter(red, green), blue)
    return mask.point(lambda value: 255 if value else 0)


def pixel_count(mask: Image.Image) -> int:
    return mask.histogram()[255]


def erode_once(mask: Image.Image) -> Image.Image:
    width, height = mask.size
    padded = ImageOps.expand(mask, border=1, fill=0)
    eroded = padded.filter(ImageFilter.MinFilter(3))
    return eroded.crop((1, 1, width + 1, height + 1))


def change_depth(mask: Image.Image) -> int:
    depth = 0
    while mask.getbbox() is not None:
        mask = erode_once(mask)
        depth += 1
    return depth


def analyze(parent_path: Path, head_path: Path) -> tuple[int, int, int, int, int]:
    with Image.open(parent_path) as image:
        parent = image.convert("RGB")
    with Image.open(head_path) as image:
        head = image.convert("RGB")
    if parent.size != head.size:
        raise ValueError(f"image sizes differ: {parent.size} != {head.size}")

    changed = changed_mask(parent, head)
    changed_count = pixel_count(changed)
    if changed_count == 0:
        return 0, 0, 0, 0, 0

    lighter_mask = nonzero_mask(ImageChops.subtract(head, parent))
    darker_mask = nonzero_mask(ImageChops.subtract(parent, head))
    opposed_mask = ImageChops.darker(lighter_mask, darker_mask)
    opposed_count = pixel_count(opposed_mask)
    lighter_count = pixel_count(lighter_mask) - opposed_count
    darker_count = pixel_count(darker_mask) - opposed_count
    return (
        changed_count,
        lighter_count,
        darker_count,
        opposed_count,
        change_depth(changed),
    )


def verdict(changed: int, opposed: int) -> str:
    if opposed:
        return "FAIL"
    return "PASS" if changed else "NOT MOVED"


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("parent_root", type=Path)
    parser.add_argument("head_root", type=Path)
    parser.add_argument(
        "paths",
        nargs="*",
        type=Path,
        help="PNG paths relative to both roots; defaults to their shared PNGs",
    )
    parser.add_argument(
        "--twin",
        action="append",
        default=[],
        metavar="ROW.png=TWIN.png",
        help="grade a selected row on its same-pose effect-off twin; repeatable",
    )
    parser.add_argument(
        "--keep-going",
        action="store_true",
        help="report all directional failures before exiting with status 1",
    )
    args = parser.parse_args()

    paths = args.paths
    if not paths:
        parent_paths = {
            path.relative_to(args.parent_root)
            for path in args.parent_root.rglob("*.png")
        }
        head_paths = {
            path.relative_to(args.head_root)
            for path in args.head_root.rglob("*.png")
        }
        paths = sorted(parent_paths & head_paths)
        if not paths:
            parser.error("the parent and head roots have no shared PNG paths")

    selected_paths = set(paths)
    twins = {}
    for mapping in args.twin:
        row_name, _, twin_name = mapping.partition("=")
        row, twin = Path(row_name), Path(twin_name)
        if any(
            path.anchor or ".." in path.parts or path.suffix.lower() != ".png"
            for path in (row, twin)
        ):
            parser.error(f"invalid --twin {mapping!r}: expected relative ROW.png=TWIN.png")
        if row not in selected_paths or row == twin or row in twins:
            parser.error(
                f"invalid --twin {mapping!r}: expected a unique selected row and a distinct twin"
            )
        twins[row] = twin

    print("| Row | Changed px | Lighter | Darker | Opposed | Depth | Result |")
    print("|---|---:|---:|---:|---:|---:|---|")
    failed = False
    for relative_path in paths:
        twin = twins.get(relative_path)
        pair_path = relative_path
        try:
            changed, lighter, darker, opposed, depth = analyze(
                args.parent_root / relative_path,
                args.head_root / relative_path,
            )
            result = verdict(changed, opposed)
            if twin is not None:
                pair_path = twin
                twin_changed, _, _, twin_opposed, _ = analyze(
                    args.parent_root / twin,
                    args.head_root / twin,
                )
                result = verdict(twin_changed, twin_opposed)
        except (OSError, ValueError) as error:
            print(f"{pair_path}: ERROR: {error}")
            return 2

        display_result = result if twin is None else f"twin `{twin}` {result}"
        print(
            f"| `{relative_path}` | {changed} | {lighter} | {darker} | "
            f"{opposed} | {depth} | {display_result} |"
        )
        if result == "FAIL":
            if twin is None:
                print(
                    f"{relative_path}: for post-pass rows, see the 'Post passes' bullet in "
                    "docs/agents/VALIDATION-RENDER-FEATURES.md and use --twin ROW.png=TWIN.png.",
                    file=sys.stderr,
                )
            if not args.keep_going:
                return 1
            failed = True
    return int(failed)


if __name__ == "__main__":
    raise SystemExit(main())
