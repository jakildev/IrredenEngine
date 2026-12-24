#!/usr/bin/env python3
"""Run the build and matrix commands shared by the hosted perf gate."""

from __future__ import annotations

import argparse
import json
import os
import shutil
import subprocess
from pathlib import Path

TARGET_BINARIES = {
    "IRPerfGrid": Path("build/creations/demos/perf_grid/IRPerfGrid"),
    "IRLuaPerfGrid": Path("build/creations/demos/lua_perf_grid/IRLuaPerfGrid"),
}
GATE_TARGET_BINARIES = {
    **TARGET_BINARIES,
    "IRLuaPerfGridEval": Path("build/creations/demos/lua_perf_grid/IRLuaPerfGridEval"),
}
BUILD_COMMAND = [
    "cmake", "--build", "build", "--target", *TARGET_BINARIES,
    "ir_ref_bench", "--parallel", "4",
]
GATE_BUILD_COMMAND = [
    "cmake", "--build", "build", "--target", *GATE_TARGET_BINARIES,
    "ir_ref_bench", "--parallel", "4",
]
MATRIX_COMMAND = [
    "ir-perf-grid", "--quick", "--frames", "60", "--timeout", "300",
    "--target", "both",
]
EVAL_MATRIX_COMMAND = [
    "ir-perf-grid", "--eval-comparison", "--frames", "60",
    "--eval-grid-64-frames", "14", "--timeout", "300",
]


def matrix_commands(label: str, include_eval: bool = True) -> list[list[str]]:
    commands = [[*MATRIX_COMMAND, "--label", label]]
    if include_eval:
        commands.append([*EVAL_MATRIX_COMMAND, "--label", f"{label}-eval"])
    return commands


def merge_eval_run(root: Path, label: str) -> Path:
    def newest_run(run_label: str) -> Path:
        matches = [
            path
            for path in (root / "save_files/perf").glob(f"*-{run_label}")
            if path.is_dir()
        ]
        if not matches:
            raise FileNotFoundError(f"no perf run found for label {run_label}")
        return max(matches, key=lambda path: path.stat().st_mtime_ns)

    primary = newest_run(label)
    supplemental = newest_run(f"{label}-eval")
    primary_manifest = json.loads((primary / "manifest.json").read_text())
    supplemental_manifest = json.loads((supplemental / "manifest.json").read_text())
    existing = {cell["id"] for cell in primary_manifest["cells"]}
    added = supplemental_manifest["cells"]
    duplicates = existing & {cell["id"] for cell in added}
    if duplicates:
        raise ValueError(f"supplemental matrix duplicates cells: {sorted(duplicates)}")
    for cell in added:
        for suffix in (".txt", ".log"):
            source = supplemental / f"{cell['id']}{suffix}"
            if source.exists():
                shutil.copy2(source, primary / source.name)
    primary_manifest["cells"].extend(added)
    primary_manifest["frames"] = {
        "primary": primary_manifest["frames"],
        "supplemental": supplemental_manifest["frames"],
    }
    primary_manifest["finished_at"] = supplemental_manifest["finished_at"]
    primary_manifest["supplemental_matrix"] = "eval_comparison"
    (primary / "manifest.json").write_text(
        json.dumps(primary_manifest, indent=2) + "\n"
    )
    shutil.rmtree(supplemental)
    return primary


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("phase", choices=("build", "matrix"))
    parser.add_argument("--label", default="ci")
    args = parser.parse_args()
    root = Path.cwd()
    if args.phase == "build":
        command = BUILD_COMMAND if os.environ.get("DIAGNOSTIC_BASE") else GATE_BUILD_COMMAND
        subprocess.run(command, cwd=root, check=True)
    else:
        commands = matrix_commands(
            args.label, include_eval=not bool(os.environ.get("DIAGNOSTIC_BASE"))
        )
        for command in commands:
            subprocess.run(command, cwd=root, check=True)
        if not os.environ.get("DIAGNOSTIC_BASE"):
            merge_eval_run(root, args.label)


if __name__ == "__main__":
    main()
