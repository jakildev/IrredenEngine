#!/usr/bin/env python3
"""lua_cpp_parity.py — Lua-vs-C++ parity dashboard from a --target both matrix run.

Reads a single perf_grid_matrix output directory produced with --target both
(containing cells for both IRPerfGrid and IRLuaPerfGrid) and prints a markdown
table comparing frame timing per (zoom, sub_mode, sub_base) dimension set.

  ratio = lua_avg_ms / cpp_avg_ms
  delta = lua_avg_ms - cpp_avg_ms

Cells where ratio > 1 + gap_pct/100 are flagged with ⚠.

Usage:
    scripts/perf/lua_cpp_parity.py <run_dir>
        [--gap-pct N]   # overhead threshold for flagging (default 20)
        [--cpp  NAME]   # C++ target name (default IRPerfGrid)
        [--lua  NAME]   # Lua target name (default IRLuaPerfGrid)
        [--eval NAME]   # optional EVAL target for a three-way table

Stdlib only — must run on any Python 3.9+ without extra deps.
"""

from __future__ import annotations

import argparse
import sys
from pathlib import Path
from typing import Dict, List, Optional, Tuple

_PARENT = Path(__file__).resolve().parent
sys.path.insert(0, str(_PARENT))
from compare_perf_runs import CellReport, load_run  # noqa: E402


def _dim_key(cell_id: str) -> str:
    """Strip 'target=...' segment and return the remaining dimension string."""
    return ",".join(p for p in cell_id.split(",") if not p.startswith("target="))


def _group_by_target(
    cells: Dict[str, CellReport],
    cpp_name: str,
    lua_name: str,
) -> Tuple[Dict[str, CellReport], Dict[str, CellReport]]:
    cpp: Dict[str, CellReport] = {}
    lua: Dict[str, CellReport] = {}
    for cell_id, report in cells.items():
        segments = cell_id.split(",")
        if f"target={cpp_name}" in segments:
            cpp[_dim_key(cell_id)] = report
        elif f"target={lua_name}" in segments:
            lua[_dim_key(cell_id)] = report
    return cpp, lua


def _cells_for_target(
    cells: Dict[str, CellReport], target: str
) -> Dict[str, CellReport]:
    return {
        _dim_key(cell_id): report
        for cell_id, report in cells.items()
        if f"target={target}" in cell_id.split(",")
    }


def _workload_settings(workload: Optional[str]) -> Optional[Dict[str, str]]:
    """Return the settings stated by a workload, or None for legacy reports."""
    if workload is None:
        return None
    settings: Dict[str, str] = {}
    for token in workload.split():
        key, separator, value = token.partition("=")
        if separator and key:
            settings[key] = value
    return settings


def _shared_workload_mismatches(
    cpp_workload: Optional[str], lua_workload: Optional[str]
) -> Dict[str, Tuple[str, str]]:
    """Return unequal settings stated by both reports.

    Missing workload lines identify legacy captures, which remain comparable.
    """
    cpp_settings = _workload_settings(cpp_workload)
    lua_settings = _workload_settings(lua_workload)
    if cpp_settings is None or lua_settings is None:
        return {}
    return {
        key: (cpp_settings[key], lua_settings[key])
        for key in sorted(set(cpp_settings) & set(lua_settings))
        if cpp_settings[key] != lua_settings[key]
    }


def render_markdown(
    run_dir: Path,
    cpp: Dict[str, CellReport],
    lua: Dict[str, CellReport],
    cpp_name: str,
    lua_name: str,
    gap_pct: float,
) -> str:
    matched = sorted(set(cpp) & set(lua))
    cpp_only = sorted(set(cpp) - set(lua))
    lua_only = sorted(set(lua) - set(cpp))

    threshold = 1.0 + gap_pct / 100.0
    flagged: List[str] = []
    not_compared = {
        key: _shared_workload_mismatches(cpp[key].workload, lua[key].workload)
        for key in matched
    }
    not_compared = {key: mismatches for key, mismatches in not_compared.items() if mismatches}
    compared = [key for key in matched if key not in not_compared]

    lines: List[str] = []
    lines.append(f"# Lua-vs-C++ parity: {run_dir.name}")
    lines.append("")
    lines.append(f"location: `{run_dir}`")
    lines.append(f"cpp target: `{cpp_name}`   lua target: `{lua_name}`")
    lines.append(f"flag threshold: >{gap_pct:.0f}% overhead (ratio > {threshold:.2f}x)")
    lines.append(
        f"matched cells: {len(matched)}"
        f"   compared: {len(compared)}"
        f"   not compared: {len(not_compared)}"
        f"   cpp-only: {len(cpp_only)}"
        f"   lua-only: {len(lua_only)}"
    )
    lines.append("")
    lines.append(
        "| dims | cpp avg (ms) | lua avg (ms) | ratio | delta (ms) | p99 cpp | p99 lua |"
    )
    lines.append(
        "|------|------------|------------|-------|------------|---------|---------|"
    )

    for key in compared:
        cpp_cell = cpp[key]
        lua_cell = lua[key]
        cpp_avg = cpp_cell.frame.avg
        lua_avg = lua_cell.frame.avg
        delta = lua_avg - cpp_avg
        if cpp_avg > 0.0:
            ratio = lua_avg / cpp_avg
            is_flagged = ratio > threshold
            ratio_str = f"{ratio:.3f}x{' ⚠' if is_flagged else ''}"
            if is_flagged:
                flagged.append(key)
        else:
            ratio_str = "n/a"
        lines.append(
            f"| `{key}` "
            f"| {cpp_avg:.3f} "
            f"| {lua_avg:.3f} "
            f"| {ratio_str} "
            f"| {delta:+.3f} "
            f"| {cpp_cell.frame.p99:.3f} "
            f"| {lua_cell.frame.p99:.3f} |"
        )

    lines.append("")

    if not_compared:
        lines.append("## not compared")
        lines.append("")
        for key, mismatches in not_compared.items():
            cpp_cell = cpp[key]
            lua_cell = lua[key]
            settings = ", ".join(
                f"{name}: cpp={cpp_value}, lua={lua_value}"
                for name, (cpp_value, lua_value) in mismatches.items()
            )
            lines.append(f"- `{key}` — conflicting shared settings: {settings}")
            lines.append(f"  - cpp workload: `{cpp_cell.workload}`")
            lines.append(f"  - lua workload: `{lua_cell.workload}`")
        lines.append("")

    if flagged:
        lines.append(
            f"**{len(flagged)} cell(s) flagged** — Lua overhead exceeds"
            f" {gap_pct:.0f}% threshold: {', '.join(f'`{k}`' for k in flagged)}"
        )
    elif not compared:
        lines.append("No cells compared — no parity verdict.")
    else:
        lines.append(
            f"All {len(compared)} compared cell(s) within"
            f" {gap_pct:.0f}% parity threshold."
        )
    lines.append("")

    if cpp_only or lua_only:
        lines.append("## unmatched cells")
        lines.append("")
        if cpp_only:
            lines.append(f"cpp-only: {', '.join(f'`{k}`' for k in cpp_only)}")
        if lua_only:
            lines.append(f"lua-only: {', '.join(f'`{k}`' for k in lua_only)}")
        lines.append("")

    return "\n".join(lines).rstrip() + "\n"


def render_three_way_markdown(
    run_dir: Path,
    cpp: Dict[str, CellReport],
    lua: Dict[str, CellReport],
    eval_cells: Dict[str, CellReport],
    cpp_name: str,
    lua_name: str,
    eval_name: str,
) -> str:
    matched = sorted(set(cpp) & set(lua) & set(eval_cells))
    not_compared = {}
    for key in matched:
        mismatches = _shared_workload_mismatches(
            cpp[key].workload, lua[key].workload
        )
        mismatches.update({
            f"eval {name}": values
            for name, values in _shared_workload_mismatches(
                cpp[key].workload, eval_cells[key].workload
            ).items()
        })
        if mismatches:
            not_compared[key] = mismatches
    compared = [key for key in matched if key not in not_compared]
    lines = [
        f"# Lua C++/CODEGEN/EVAL parity: {run_dir.name}",
        "",
        f"location: `{run_dir}`",
        (f"cpp target: `{cpp_name}`   codegen target: `{lua_name}`   "
         f"eval target: `{eval_name}`"),
        (f"matched cells: {len(matched)}   compared: {len(compared)}   "
         f"not compared: {len(not_compared)}"),
        "",
        "| dims | cpp avg (ms) | codegen avg (ms) | eval avg (ms) | codegen/cpp | eval/cpp |",
        "|------|-------------:|-----------------:|--------------:|------------:|---------:|",
    ]
    for key in compared:
        cpp_avg = cpp[key].frame.avg
        lua_avg = lua[key].frame.avg
        eval_avg = eval_cells[key].frame.avg
        codegen_ratio = lua_avg / cpp_avg if cpp_avg > 0 else float("nan")
        eval_ratio = eval_avg / cpp_avg if cpp_avg > 0 else float("nan")
        lines.append(
            f"| `{key}` | {cpp_avg:.3f} | {lua_avg:.3f} | {eval_avg:.3f} "
            f"| {codegen_ratio:.3f}x | {eval_ratio:.3f}x |"
        )
    if not matched:
        lines.extend(["", "No three-way cells matched."])
    if not_compared:
        lines.extend(["", "## not compared", ""])
        for key, mismatches in not_compared.items():
            settings = ", ".join(
                f"{name}: cpp={values[0]}, peer={values[1]}"
                for name, values in mismatches.items()
            )
            lines.append(f"- `{key}` — conflicting shared settings: {settings}")
    return "\n".join(lines).rstrip() + "\n"


def main() -> int:
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("run_dir", help="perf_grid_matrix output directory (--target both run)")
    p.add_argument(
        "--gap-pct",
        type=float,
        default=20.0,
        metavar="N",
        help="flag cells where Lua overhead exceeds N%% (default 20)",
    )
    p.add_argument(
        "--cpp",
        default="IRPerfGrid",
        metavar="NAME",
        help="C++ target name (default IRPerfGrid)",
    )
    p.add_argument(
        "--lua",
        default="IRLuaPerfGrid",
        metavar="NAME",
        help="Lua target name (default IRLuaPerfGrid)",
    )
    p.add_argument(
        "--eval",
        metavar="NAME",
        help="EVAL target name; emits a C++/CODEGEN/EVAL table",
    )
    args = p.parse_args()

    run_dir = Path(args.run_dir).resolve()
    if not run_dir.is_dir():
        print(f"lua_cpp_parity: {run_dir} is not a directory", file=sys.stderr)
        return 2

    cells = load_run(run_dir)
    if not cells:
        print("lua_cpp_parity: no cells found (missing manifest.json?)", file=sys.stderr)
        return 1

    cpp, lua = _group_by_target(cells, args.cpp, args.lua)
    if not cpp:
        print(
            f"lua_cpp_parity: no cells with target={args.cpp} found —"
            f" run perf_grid_matrix.sh with --target both first",
            file=sys.stderr,
        )
        return 1
    if not lua:
        print(
            f"lua_cpp_parity: no cells with target={args.lua} found —"
            f" run perf_grid_matrix.sh with --target both first",
            file=sys.stderr,
        )
        return 1

    if args.eval:
        eval_cells = _cells_for_target(cells, args.eval)
        if not eval_cells:
            print(
                f"lua_cpp_parity: no cells with target={args.eval} found",
                file=sys.stderr,
            )
            return 1
        print(render_three_way_markdown(
            run_dir, cpp, lua, eval_cells, args.cpp, args.lua, args.eval
        ), end="")
    else:
        print(
            render_markdown(run_dir, cpp, lua, args.cpp, args.lua, args.gap_pct),
            end="",
        )
    return 0


if __name__ == "__main__":
    sys.exit(main())
