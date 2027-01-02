#!/usr/bin/env python3
"""Write or check the launcher's Windows icon, and count an executable's icon groups.

``creations/launcher/irreden.ico`` is the engine logo padded to a square and
reduced to one PNG frame per size in ``SIZES``. The shortcut, the starter and
``IRLauncher.exe`` all take the logo from that one tracked file, so it is
written here and never edited by hand.

The reduction is integer-only: each output pixel is the alpha-weighted mean of
the source box it covers, with every division rounded half up. The same source
therefore gives the same pixels on every host. The encoded bytes still differ
between zlib builds, which is why ``--check`` compares decoded pixels.

Usage:
  launcher-icon.py                 write the icon from the logo
  launcher-icon.py --check         compare the icon's frames with a fresh conversion
  launcher-icon.py --groups EXE    print how many icon groups a PE file holds

Exit codes:
  0 — written, or the icon matches the logo, or the count was printed
  1 — ``--check`` found a missing, extra or differing frame
  2 — usage error, or an input that is not the format its mode reads
"""

from __future__ import annotations

import argparse
import operator
import struct
import sys
import tempfile
from array import array
from itertools import accumulate
from pathlib import Path

from render_metric_util import read_png, write_png

REPO = Path(__file__).resolve().parents[1]
SOURCE = REPO / "engine/data/images/irreden_engine_logo_v6_alpha.png"
ICON = REPO / "creations/launcher/irreden.ico"
SIZES = (16, 24, 32, 48, 64, 256)
PNG_SIGNATURE = b"\x89PNG\r\n\x1a\n"
RT_GROUP_ICON = 14
PE_RESOURCE_DIRECTORY = 2


def _rounded(numerator: int, denominator: int) -> int:
    return (2 * numerator + denominator) // (2 * denominator)


class _Logo:
    """The source image as summed-area tables of alpha and premultiplied color.

    Table row ``y`` holds the sums over source rows ``[0, y)`` and its entry
    ``x`` the sums over columns ``[0, x)``, so a box sum is four lookups.
    """

    def __init__(self, path: Path) -> None:
        self.width, self.height, bpp, pixels = read_png(str(path))
        if max(self.width, self.height) < max(SIZES):
            raise ValueError(f"{path}: smaller than the {max(SIZES)} px frame it has to fill")
        stride = self.width * bpp
        zero = array("Q", bytes(8 * (self.width + 1)))
        self.tables = [[zero] for _ in range(4)]
        for y in range(self.height):
            row = pixels[y * stride:(y + 1) * stride]
            alpha = row[3::4] if bpp == 4 else bytes([255]) * self.width
            channels = [map(operator.mul, row[c::bpp], alpha) for c in range(3)]
            for table, values in zip(self.tables, [*channels, alpha]):
                prefix = accumulate(values, initial=0)
                table.append(array("Q", map(operator.add, table[-1], prefix)))

    def _box(self, table: list, x0: int, x1: int, y0: int, y1: int) -> int:
        return table[y1][x1] - table[y0][x1] - table[y1][x0] + table[y0][x0]

    def frame(self, size: int) -> bytes:
        """RGBA pixels of the logo centered in a transparent square, at ``size``."""
        side = max(self.width, self.height)
        left = (side - self.width) // 2
        top = (side - self.height) // 2
        edges = [i * side // size for i in range(size + 1)]
        columns = [min(max(e - left, 0), self.width) for e in edges]
        rows = [min(max(e - top, 0), self.height) for e in edges]
        out = bytearray()
        for j in range(size):
            for i in range(size):
                box = (columns[i], columns[i + 1], rows[j], rows[j + 1])
                area = (edges[i + 1] - edges[i]) * (edges[j + 1] - edges[j])
                alpha = self._box(self.tables[3], *box)
                for table in self.tables[:3]:
                    out.append(_rounded(self._box(table, *box), alpha) if alpha else 0)
                out.append(_rounded(alpha, area))
        return bytes(out)


def _encode_png(size: int, pixels: bytes, scratch: Path) -> bytes:
    path = scratch / f"{size}.png"
    write_png(str(path), size, size, pixels, 4)
    return path.read_bytes()


def write_icon(source: Path, icon: Path) -> None:
    logo = _Logo(source)
    with tempfile.TemporaryDirectory() as scratch:
        frames = [_encode_png(size, logo.frame(size), Path(scratch)) for size in SIZES]
    offset = 6 + 16 * len(SIZES)
    directory = struct.pack("<HHH", 0, 1, len(SIZES))
    for size, frame in zip(SIZES, frames):
        # A directory byte cannot hold 256, which the format spells as 0.
        side = size % 256
        directory += struct.pack("<BBBBHHII", side, side, 0, 0, 1, 32, len(frame), offset)
        offset += len(frame)
    icon.write_bytes(directory + b"".join(frames))


def read_icon(icon: Path) -> dict[int, bytes]:
    """Decode every frame of ``icon``: its side in pixels to its RGBA pixels."""
    data = icon.read_bytes()
    if len(data) < 6:
        raise ValueError(f"{icon}: too short to be an icon")
    reserved, kind, count = struct.unpack_from("<HHH", data)
    if reserved != 0 or kind != 1:
        raise ValueError(f"{icon}: not an icon file")
    frames = {}
    with tempfile.TemporaryDirectory() as scratch:
        for index in range(count):
            width, height, length, offset = struct.unpack_from("<BB6xII", data, 6 + 16 * index)
            body = data[offset:offset + length]
            if body[:8] != PNG_SIGNATURE:
                raise ValueError(f"{icon}: frame {index} is not a PNG")
            path = Path(scratch) / f"{index}.png"
            path.write_bytes(body)
            png_width, png_height, bpp, pixels = read_png(str(path))
            if png_width != png_height or bpp != 4:
                raise ValueError(f"{icon}: frame {index} is not a square RGBA image")
            if (width or 256, height or 256) != (png_width, png_height):
                raise ValueError(f"{icon}: frame {index} is not the size its directory entry gives")
            frames[png_width] = pixels
    return frames


def check_icon(source: Path, icon: Path) -> int:
    frames = read_icon(icon)
    print(f"frames: {' '.join(str(size) for size in sorted(frames))}")
    logo = _Logo(source)
    faults = [f"no {size} px frame" for size in SIZES if size not in frames]
    faults += [f"unexpected {size} px frame" for size in sorted(frames) if size not in SIZES]
    faults += [
        f"the {size} px frame differs from the logo"
        for size in SIZES
        if size in frames and frames[size] != logo.frame(size)
    ]
    for fault in faults:
        print(f"{icon}: {fault}", file=sys.stderr)
    if faults:
        print(f"Run {Path(__file__).name} to rewrite it from {source}.", file=sys.stderr)
        return 1
    print(f"{icon}: every frame matches {source}")
    return 0


def count_icon_groups(executable: Path) -> int:
    """How many RT_GROUP_ICON resources a PE file holds. Zero when it has no resources."""
    data = executable.read_bytes()
    if data[:2] != b"MZ":
        raise ValueError(f"{executable}: not a PE file")
    pe = struct.unpack_from("<I", data, 0x3C)[0]
    if data[pe:pe + 4] != b"PE\0\0":
        raise ValueError(f"{executable}: not a PE file")
    section_count, optional_size = struct.unpack_from("<H12xH", data, pe + 6)
    optional = pe + 24
    magic = struct.unpack_from("<H", data, optional)[0]
    directories = optional + (112 if magic == 0x20B else 96)
    resources, resources_size = struct.unpack_from(
        "<II", data, directories + 8 * PE_RESOURCE_DIRECTORY
    )
    if resources_size == 0:
        return 0
    for index in range(section_count):
        section = optional + optional_size + 40 * index
        size, address, raw_size, raw = struct.unpack_from("<IIII", data, section + 8)
        if address <= resources < address + max(size, raw_size):
            root = raw + resources - address
            break
    else:
        raise ValueError(f"{executable}: its resource directory is in no section")
    named, numbered = struct.unpack_from("<HH", data, root + 12)
    for index in range(named + numbered):
        kind, entry = struct.unpack_from("<II", data, root + 16 + 8 * index)
        if kind == RT_GROUP_ICON and entry & 0x80000000:
            groups = root + (entry & 0x7FFFFFFF)
            return sum(struct.unpack_from("<HH", data, groups + 12))
    return 0


def _main(argv: list[str]) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--check", action="store_true", help="compare the icon with the logo")
    mode.add_argument("--groups", metavar="EXE", type=Path, help="count a PE file's icon groups")
    parser.add_argument("--source", type=Path, default=SOURCE, help="the logo PNG")
    parser.add_argument("--icon", type=Path, default=ICON, help="the icon file")
    args = parser.parse_args(argv)
    try:
        if args.groups is not None:
            print(count_icon_groups(args.groups))
            return 0
        if args.check:
            return check_icon(args.source, args.icon)
        write_icon(args.source, args.icon)
    except (OSError, ValueError, struct.error) as error:
        print(f"launcher-icon: {error}", file=sys.stderr)
        return 2
    print(f"wrote {args.icon}: {' '.join(str(size) for size in SIZES)} px")
    return 0


if __name__ == "__main__":
    sys.exit(_main(sys.argv[1:]))
