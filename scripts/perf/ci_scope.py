#!/usr/bin/env python3
"""Decide whether the hosted perf gate measures and grades this head.

A pull request is graded when its diff holds a file the measured binaries are
built from (`is_build_input`) or a file that takes, grades or publishes the
measurement (`CAPTURE_INPUTS`). Every other pull request changed only files the
gate's controls read, so its engine is its base's and there is nothing to
measure. A diff that cannot be read is graded, and so is every push and
dispatch. Markdown is never an input.

Prints the rule that applied and writes `graded=true|false` to GITHUB_OUTPUT.
"""

from __future__ import annotations

import os
from pathlib import PurePosixPath
from typing import Optional, Sequence, Tuple

from compare_perf_runs import MEASUREMENT_INPUTS, merge_first_parent, pull_request_paths

# Repo-relative; a trailing slash covers a directory. build_input_census.py
# checks these against what one configure and build really read.
BUILD_ROOTS: Tuple[str, ...] = (
    "engine/", "creations/", "cmake/", "CMakeLists.txt", "CMakePresets.json",
)

# The Python files the workflow runs outside "Gate controls". What they import
# belongs in CAPTURE_INPUTS too; test_ci_scope.py derives that closure.
PYTHON_ENTRYPOINTS: Tuple[str, ...] = (
    "scripts/perf/build_input_census.py", "scripts/perf/check_regression.py",
    "scripts/perf/ci_gate.py", "scripts/perf/ci_pair.py", "scripts/perf/ci_scope.py",
)

# The workflow and the shell the gate runs. A shell script's helpers cannot be
# derived, so a helper one of these starts to source or run is added by hand.
SHELL_INPUTS: Tuple[str, ...] = (
    ".github/workflows/perf-gate.yml",
    "scripts/perf/ci_compare_step.sh", "scripts/perf/ci_label_step.sh",
    "scripts/perf/perf_grid_matrix.sh", "scripts/fleet/fleet-common.sh",
    "engine/tools/bin/ir-perf-grid", "engine/tools/bin/ir-acquire",
    "engine/tools/bin/ir-host-probe", "engine/tools/lib/concurrency_helpers.sh",
)

CAPTURE_INPUTS = frozenset({
    *MEASUREMENT_INPUTS, *PYTHON_ENTRYPOINTS, *SHELL_INPUTS,
    "scripts/perf/compare_perf_runs.py", "scripts/perf/slow_block_census.py",
    "scripts/perf/tree_digest.py",
})


def is_build_input(path: str) -> bool:
    """A file under a build root, or a CMake file anywhere: the configure step
    reads the whole tree's, including directories no measured target uses."""
    name = PurePosixPath(path).name
    return (name == "CMakeLists.txt" or name.endswith(".cmake")
            or any(path.startswith(root) if root.endswith("/") else path == root
                   for root in BUILD_ROOTS))


def decide(event: str, changed: Optional[Sequence[str]]) -> Tuple[bool, str]:
    """(graded, the rule that applied)."""
    if event != "pull_request":
        return True, f"a {event or 'non-pull-request'} run is always graded"
    if changed is None:
        return True, "the pull request's diff is empty or cannot be read"
    for path in changed:
        if path.endswith(".md"):
            continue
        if path in CAPTURE_INPUTS:
            return True, f"`{path}` takes, grades or publishes the measurement"
        if is_build_input(path):
            return True, f"`{path}` is an input of the measured build"
    return False, (f"none of the {len(changed)} changed file(s) is an input of the measured "
                   "build or of the measurement; only the gate controls run")


def main() -> None:
    event = os.environ.get("GITHUB_EVENT_NAME", "")
    graded, rule = decide(event, pull_request_paths(merge_first_parent()))
    print(f"perf-gate: {'graded' if graded else 'not graded'} — {rule}.")
    output = os.environ.get("GITHUB_OUTPUT")
    if output:
        with open(output, "a", encoding="utf-8") as stream:
            stream.write(f"graded={'true' if graded else 'false'}\n")


if __name__ == "__main__":
    main()
