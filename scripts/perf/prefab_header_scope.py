#!/usr/bin/env python3
"""Decide whether to compile prefab headers, or check the finished build's inputs."""

from __future__ import annotations

import argparse
import os
from typing import Sequence

from build_input_census import check_inputs
from compare_perf_runs import merge_first_parent, pull_request_paths

JOB_INPUTS = {
    "CMakeLists.txt", "CMakePresets.json", ".github/workflows/engine-tests.yml",
    "scripts/perf/prefab_header_scope.py", "scripts/perf/build_input_census.py",
    "scripts/perf/compare_perf_runs.py", "scripts/perf/ci_gate.py",
    "scripts/perf/ci_scope.py", "scripts/perf/slow_block_census.py",
}


def is_input(path: str) -> bool:
    return not path.endswith(".md") and (
        path.startswith(("engine/", "cmake/")) or path in JOB_INPUTS
    )


def decide(event: str, paths: Sequence[str] | None) -> tuple[bool, str]:
    if event != "pull_request":
        return True, "only pull requests can skip"
    if not paths:
        return True, "the pull request diff is empty or unreadable"
    for path in paths:
        if is_input(path):
            return True, f"{path!r} is a prefab job input"
    return False, f"no prefab job inputs changed ({len(paths)} paths checked)"


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--census", action="store_true")
    if parser.parse_args().census:
        return check_inputs(("prefab-header-compile",), is_input,
                            "prefab-header-compile", "prefab_header_scope.py")

    event = os.environ.get("GITHUB_EVENT_NAME", "")
    paths = None
    if event == "pull_request":
        try:
            paths = pull_request_paths(merge_first_parent())
        except (OSError, UnicodeError):
            pass
    compile_headers, rule = decide(event, paths)
    print(f"prefab-header-compile: {'compile' if compile_headers else 'skip'} — {rule}.")
    if output := os.environ.get("GITHUB_OUTPUT"):
        with open(output, "a", encoding="utf-8") as stream:
            stream.write(f"skip={'false' if compile_headers else 'true'}\n")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
