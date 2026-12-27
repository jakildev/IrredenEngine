#!/usr/bin/env python3
"""Count the launches whose frame series carries a block of slower frames.

A frame after the first is slow when it is over 1.15 times the lower quartile of
its launch's frames; a launch has a block when five or more frames are slow. On
short frames a few stray slow ones pass that rule, and on long frames a real
block can span fewer than five, so read the slow seconds beside the count.

  slow_block_census.py save_files/perf/abc123-ci     # every report under a path
  slow_block_census.py --history origin/perf-baseline --since 2026-10-31
  slow_block_census.py --launches <path>             # one row per launch

--history reads every capture in a baseline branch's log, not only its tip.
Exits 2 when no report with a frame series was read.
"""

from __future__ import annotations

import argparse
import statistics
import subprocess
import sys
from collections import defaultdict
from collections.abc import Iterator
from dataclasses import dataclass
from pathlib import Path

SLOW_RATIO = 1.15
BLOCK_MIN_FRAMES = 5
SERIES_HEADER = "--- Frame times"
CAPTURE_MARK = "commit "


@dataclass(frozen=True)
class Launch:
    source: str
    cell: str
    frames: int
    slow_frames: int
    slow_ms: float
    slow_ratio: float
    excess_share: float
    last_slow_end_ms: float

    @property
    def has_block(self) -> bool:
        return self.slow_frames >= BLOCK_MIN_FRAMES


def frame_series(text: str) -> list[float]:
    _, header, rest = text.partition(SERIES_HEADER)
    values: list[float] = []
    if header:
        for line in rest.splitlines()[1:]:
            if line.startswith(("---", "===")):
                break
            values.extend(float(value) for value in line.split())
    return values


def lower_quartile(series: list[float]) -> float:
    return sorted(series)[len(series) // 4]


def measure(source: str, cell: str, series: list[float]) -> Launch:
    """`slow_ratio` is the median slow frame over the median of the launch's other
    frames; `excess_share` is the part of its frame time the slow frames add."""
    limit = SLOW_RATIO * lower_quartile(series)
    slow = [index for index, ms in enumerate(series) if index > 0 and ms > limit]
    slow_ms = sum(series[index] for index in slow)
    if not slow:
        return Launch(source, cell, len(series), 0, 0.0, 0.0, 0.0, 0.0)
    normal = statistics.median(ms for ms in series if ms <= limit)
    return Launch(source, cell, len(series), len(slow), slow_ms,
                  statistics.median(series[index] for index in slow) / normal,
                  (slow_ms - normal * len(slow)) / sum(series),
                  sum(series[:slow[-1] + 1]))


def path_reports(paths: list[Path]) -> Iterator[tuple[str, str, str]]:
    for path in paths:
        for report in [path] if path.is_file() else sorted(path.rglob("*.txt")):
            yield str(report.parent), report.stem, report.read_text(errors="replace")


def history_reports(ref: str, since: str | None) -> Iterator[tuple[str, str, str]]:
    log = subprocess.run(
        ["git", "log", f"--format={CAPTURE_MARK}%H", "--name-only", "--diff-filter=AM",
         *([f"--since={since}"] if since else []), ref, "--"],
        check=True, capture_output=True, text=True).stdout
    commit, names = "", []
    for line in log.splitlines():
        if line.startswith(CAPTURE_MARK):
            commit = line.removeprefix(CAPTURE_MARK)
        elif line.endswith(".txt"):
            names.append((commit, line))
    blobs = subprocess.run(
        ["git", "cat-file", "--batch"], check=True, capture_output=True,
        input="".join(f"{commit}:{path}\n" for commit, path in names).encode()).stdout
    offset = 0
    for commit, path in names:
        end = blobs.index(b"\n", offset)
        size = int(blobs[offset:end].rsplit(b" ", 1)[1])
        text = blobs[end + 1:end + 1 + size].decode("utf-8", "replace")
        offset = end + 1 + size + 1
        report = Path(path)
        yield f"{commit[:9]}/{report.parent.name}", report.stem, text


def render_cells(launches: list[Launch]) -> str:
    cells: dict[str, list[Launch]] = defaultdict(list)
    for launch in launches:
        cells[launch.cell].append(launch)
    lines = ["| Cell | Launches | With a block | Median slow frames | Median slow s "
             "| Median slow ratio | Median share of frame time added |",
             "|---|---:|---:|---:|---:|---:|---:|"]
    for cell, rows in sorted(cells.items()):
        blocks = [row for row in rows if row.has_block]
        shape = "— | — | — | —"
        if blocks:
            shape = (f"{statistics.median(row.slow_frames for row in blocks):g} | "
                     f"{statistics.median(row.slow_ms for row in blocks) / 1000:.1f} | "
                     f"{statistics.median(row.slow_ratio for row in blocks):.2f} | "
                     f"{statistics.median(row.excess_share for row in blocks):.1%}")
        lines.append(f"| `{cell}` | {len(rows)} | {len(blocks)} | {shape} |")
    return "\n".join(lines)


def render_launches(launches: list[Launch]) -> str:
    lines = ["| Source | Cell | Frames | Slow frames | Slow s | Slow ratio "
             "| Last slow frame ends at s | Block |", "|---|---|---:|---:|---:|---:|---:|---|"]
    for row in launches:
        lines.append(f"| {row.source} | `{row.cell}` | {row.frames} | {row.slow_frames} | "
                     f"{row.slow_ms / 1000:.1f} | {row.slow_ratio:.2f} | "
                     f"{row.last_slow_end_ms / 1000:.1f} | "
                     f"{'yes' if row.has_block else 'no'} |")
    return "\n".join(lines)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("paths", nargs="*", type=Path, help="report files or directories")
    parser.add_argument("--history", metavar="REF", help="baseline branch to read")
    parser.add_argument("--since", metavar="DATE", help="oldest --history commit to read")
    parser.add_argument("--launches", action="store_true", help="one row per launch")
    args = parser.parse_args()
    if bool(args.paths) == bool(args.history):
        parser.error("give report paths or --history, not both")
    if args.since and not args.history:
        parser.error("--since needs --history")
    if missing := [str(path) for path in args.paths if not path.exists()]:
        parser.error(f"no such path: {', '.join(missing)}")
    reports = (history_reports(args.history, args.since) if args.history
               else path_reports(args.paths))
    launches = [measure(source, cell, series) for source, cell, text in reports
                if (series := frame_series(text))]
    if not launches:
        print("slow_block_census: no report with a frame series", file=sys.stderr)
        return 2
    print(render_launches(launches) if args.launches else render_cells(launches))
    return 0


if __name__ == "__main__":
    sys.exit(main())
