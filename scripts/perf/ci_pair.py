#!/usr/bin/env python3
"""Measure head/base/head in a disposable CI checkout without writing a baseline.

The workflow supplies the first head matrix. Each subsequent ref is rebuilt
before measurement; raw reports, binary/shader fingerprints and comparisons
remain in save_files/perf, the summary files in save_files/perf/paired. The base
and the second head are the comparable pair: they are adjacent in time and both
start with a warm shader cache, while the first head matrix pays the cold one.

With no argument this is the manual dispatch's diagnostic: the four cells that
refs older than the EVAL target can build, compared here, overriding nothing.

--confirm is the pull-request path's second reading of a red stored comparison:
the gate's own eight cells. --reproduce is its third, when that pair is over the
threshold too: the same measurement with the first pair's second head run as
PAIR_HEAD_DIR, left in save_files/perf/paired-again. Both measure only;
ci_compare_step.sh grades the pairs and owns the verdict. Any failure to measure
is a non-zero exit.
"""

import argparse
import hashlib
import json
import os
import shutil
import subprocess
from dataclasses import dataclass, replace
from pathlib import Path

from ci_gate import (
    BUILD_COMMAND,
    GATE_BUILD_COMMAND,
    GATE_TARGET_BINARIES,
    TARGET_BINARIES,
    matrix_commands,
    merge_eval_run,
    settle_binaries,
)
from compare_perf_runs import load_run, pct_delta, render_markdown, unmeasured_cell_ids
from slow_block_census import frame_series, lower_quartile
from tree_digest import directory_digest

# The workflow keeps its restored compiler cache here, untracked.
CACHE_DIRECTORY = ".ccache"

SETTLE_CELL = "target=IRPerfGrid,zoom=1,sub_mode=full,sub_base=1"


@dataclass(frozen=True)
class Measurement:
    binaries: dict[str, Path]
    build_command: list[str]
    include_eval: bool
    output: str = "paired"
    labels: tuple[str, str] = ("pair-base", "pair-head-return")


DIAGNOSTIC = Measurement(TARGET_BINARIES, BUILD_COMMAND, include_eval=False)
CONFIRMATION = Measurement(GATE_TARGET_BINARIES, GATE_BUILD_COMMAND, include_eval=True)
REPRODUCTION = replace(CONFIRMATION, output="paired-again",
                       labels=("pair-again-base", "pair-again-head-return"))


def checked(command, root, *, capture=False):
    return subprocess.run(command, cwd=root, check=True, text=True,
                          stdout=subprocess.PIPE if capture else None,
                          timeout=1800).stdout


def resolve_commit(root, ref):
    return checked(["git", "rev-parse", "--verify", "--end-of-options",
                    ref + "^{commit}"], root, capture=True).strip()


def record_run(root, run_dir, sha, target_binaries):
    manifest = json.loads((run_dir / "manifest.json").read_text())
    if manifest.get("git_dirty") is not False or not sha.startswith(manifest["git_sha"]):
        raise ValueError("matrix must identify the clean measured commit")
    reports = load_run(run_dir)
    cells = manifest.get("cells", [])
    if not cells or len(reports) != len(cells) or any(
        cell.get("status") != "ok" or cell.get("exit_status") != 0 for cell in cells
    ) or unmeasured_cell_ids(reports):
        raise ValueError("matrix contains failed or missing measurements")
    binaries = {
        target: hashlib.sha256((root / path).read_bytes()).hexdigest()
        for target, path in target_binaries.items()
    }
    shaders = {
        target: directory_digest((root / path).parent / "shaders")
        for target, path in target_binaries.items()
    }
    return {"sha": sha, "directory": run_dir.relative_to(root).as_posix(),
            "binary_sha256": binaries, "shader_sha256": shaders}


def compare(output, base_dir, head_dir, name):
    base, head = load_run(base_dir), load_run(head_dir)
    if base.keys() != head.keys():
        raise ValueError("paired matrices must measure identical cells")
    report = render_markdown(base_dir, head_dir, base, head, 10, 5, False, False)
    report += "\n## Steady frame means (raw, same runner)\n\n"
    report += "| Cell | Base ms | Head ms | Change |\n|---|---:|---:|---:|\n"
    for cell in base:
        before, after = base[cell].steady_frame, head[cell].steady_frame
        if before is None or after is None or before.avg <= 0:
            raise ValueError("paired measurement requires steady frame reports")
        report += (f"| `{cell}` | {before.avg:.2f} | {after.avg:.2f} | "
                   f"{pct_delta(before.avg, after.avg):+.1f}% |\n")
    (output / name).write_text(report)


def write_repeat_spread(output, first_dir, second_dir):
    """How far two measurements of one head program sit apart, on the graded
    frame average."""
    first, second = load_run(first_dir), load_run(second_dir)
    report = "| Cell | Earlier head ms | Later head ms | Spread |\n|---|---:|---:|---:|\n"
    for cell in first:
        before, after = first[cell].frame.avg, second[cell].frame.avg
        report += (f"| `{cell}` | {before:.2f} | {after:.2f} | "
                   f"{pct_delta(before, after):+.1f}% |\n")
    (output / "head-repeat-spread.md").write_text(report)


def require_same_program(side, earlier, later):
    for digests in ("binary_sha256", "shader_sha256"):
        if earlier[digests] != later[digests]:
            raise ValueError(f"the two {side} builds differ in {digests}")


def clear_binaries_and_assets(root, target_binaries):
    for binary_path in target_binaries.values():
        binary = root / binary_path
        binary.unlink(missing_ok=True)
        for name in ("shaders", "data", "scripts", "configs"):
            directory = binary.parent / name
            if directory.exists():
                shutil.rmtree(directory)


def build(root, command):
    """Build, printing this build's own compiler-cache statistics."""
    cached = bool(os.environ.get("CCACHE_DIR"))
    if cached:
        checked(["ccache", "--zero-stats"], root)
    try:
        checked(command, root)
    finally:
        if cached:
            checked(["ccache", "--show-stats"], root)


def settle_frame_ms(run_dir):
    """IRPerfGrid's frame time in the settle scene, as `run_dir` measured it."""
    return lower_quartile(frame_series((run_dir / f"{SETTLE_CELL}.txt").read_text()))


def run_matrix(root, label, include_eval):
    for command in matrix_commands(label, include_eval=include_eval):
        checked(command, root)
    if include_eval:
        return merge_eval_run(root, label)
    matches = list((root / "save_files/perf").glob(f"*-{label}"))
    if len(matches) != 1:
        raise ValueError("paired matrix must produce exactly one run")
    return matches[0]


def run_pair(root, base_ref, first_head_dir, measurement=DIAGNOSTIC):
    """Measure base, then head again. The pair's run directories are records 1
    and 2 of <measurement.output>/provenance.json; record 0 is `first_head_dir`."""
    if os.environ.get("GITHUB_ACTIONS") != "true" or os.environ.get(
        "RUNNER_ENVIRONMENT"
    ) != "github-hosted":
        raise ValueError("ref switching requires a disposable GitHub-hosted checkout")
    if checked(["git", "status", "--porcelain", "--", ".",
                f":(exclude){CACHE_DIRECTORY}"], root, capture=True).strip():
        raise ValueError("paired measurement requires a clean checkout")
    head_sha, base_sha = resolve_commit(root, "HEAD"), resolve_commit(root, base_ref)
    if head_sha == base_sha:
        raise ValueError("the base must differ from head")
    output = root / "save_files/perf" / measurement.output
    output.mkdir(parents=True, exist_ok=False)
    binaries = measurement.binaries
    records = [record_run(root, first_head_dir, head_sha, binaries)]
    frame_ms = settle_frame_ms(first_head_dir)
    run_dirs = []
    try:
        for sha, label in zip((base_sha, head_sha), measurement.labels):
            checked(["git", "switch", "--detach", sha], root)
            checked(["cmake", "--preset", "linux-debug"], root)
            # Historical refs can use POST_BUILD asset copies, so force a
            # relink. copy_directory retains files deleted by the measured ref.
            clear_binaries_and_assets(root, binaries)
            build(root, measurement.build_command)
            settle_binaries(root, binaries, frame_ms)
            run_dirs.append(run_matrix(root, label, measurement.include_eval))
            records.append(record_run(root, run_dirs[-1], sha, binaries))
    finally:
        checked(["git", "switch", "--detach", head_sha], root)
        (output / "provenance.json").write_text(json.dumps(records, indent=2) + "\n")
    if measurement is DIAGNOSTIC:
        compare(output, run_dirs[0], first_head_dir, "base-to-first-head.md")
        compare(output, run_dirs[0], run_dirs[1], "base-to-return-head.md")
        compare(output, first_head_dir, run_dirs[1], "head-repeat-spread.md")
        return
    first_cells = load_run(first_head_dir).keys()
    if any(load_run(run_dir).keys() != first_cells for run_dir in run_dirs):
        raise ValueError("paired matrices must measure identical cells")
    require_same_program("head", records[0], records[2])
    if measurement is REPRODUCTION:
        first_pair = root / "save_files/perf" / CONFIRMATION.output / "provenance.json"
        _, first_base, first_return = json.loads(first_pair.read_text())
        require_same_program("base", first_base, records[1])
        require_same_program("head", first_return, records[2])
    write_repeat_spread(output, first_head_dir, run_dirs[1])


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--confirm", dest="measurement", action="store_const",
                      const=CONFIRMATION, default=DIAGNOSTIC)
    mode.add_argument("--reproduce", dest="measurement", action="store_const",
                      const=REPRODUCTION)
    run_pair(Path.cwd().resolve(), os.environ["PAIR_BASE_REF"],
             Path(os.environ["PAIR_HEAD_DIR"]).resolve(),
             parser.parse_args().measurement)
