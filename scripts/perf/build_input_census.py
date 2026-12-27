#!/usr/bin/env python3
"""List every repository file a target's build reads, and check its roots.

The gate skips a pull request that changes no build input, so `ci_scope.py`'s
list of those inputs must cover what the build really reads. This census reads
it from the finished build tree of a Unix Makefiles generator:

    cmake     files the configure step loaded (CMakeFiles/Makefile.cmake)
    source    files compiled for a gate target or its dependencies
              (compile_commands.json, where the object exists)
    include   compiler dependency output of those objects (*.o.d)
    recipe    paths the build.make of the same targets names: staged assets,
              codegen inputs and their prerequisites

Files under the build tree and outside the repository are not repository inputs.

Usage: build_input_census.py [--output <json>]
Exit codes:
    0  every path is a build input to ci_scope.py
    1  a path is not, or a source listed nothing (the reading is incomplete)
"""

from __future__ import annotations

import argparse
import json
import os
import re
import sys
from pathlib import Path
from typing import Callable, Dict, Iterable, List, Sequence, Set

from ci_gate import GATE_TARGET_BINARIES
from ci_scope import is_build_input

GATE_TARGETS = (*GATE_TARGET_BINARIES, "ir_ref_bench")
_CMAKE_INPUT_RE = re.compile(r'^  "([^"]+)"$', re.MULTILINE)
_TARGET_EDGE_RE = re.compile(r"^(\S+\.dir)/all: (\S+\.dir)/all$", re.MULTILINE)


def configure_inputs(build: Path) -> List[Path]:
    text = (build / "CMakeFiles/Makefile.cmake").read_text()
    listed = text.split("set(CMAKE_MAKEFILE_DEPENDS", 1)[1].split("\n  )", 1)[0]
    return [build / path for path in _CMAKE_INPUT_RE.findall(listed)]


def compiled_objects(build: Path, targets: Set[str]) -> Dict[Path, Path]:
    """Object to source, for the objects of `targets` this build produced."""
    commands = json.loads((build / "compile_commands.json").read_text())
    objects = {build / entry["output"]: Path(entry["directory"]) / entry["file"]
               for entry in commands
               if entry["output"].partition(".dir/")[0] + ".dir" in targets}
    return {output: source for output, source in objects.items() if output.is_file()}


def included_files(build: Path, objects: Iterable[Path]) -> List[Path]:
    paths = []
    for output in objects:
        depfile = output.with_name(output.name + ".d")
        if not depfile.is_file():
            raise FileNotFoundError(f"no compiler dependency output for {output}")
        listed = depfile.read_text().replace("\\\n", " ").split(":", 1)[1]
        paths += [build / name.replace("\\ ", " ")
                  for name in re.split(r"(?<!\\)\s+", listed) if name]
    return paths


def target_closure(build: Path, names: Sequence[str]) -> Set[str]:
    """Generated directories of the selected targets and everything they depend on."""
    edges: Dict[str, Set[str]] = {}
    for target, dependency in _TARGET_EDGE_RE.findall(
            (build / "CMakeFiles/Makefile2").read_text()):
        edges.setdefault(target, set()).add(dependency)
    known = set(edges).union(*edges.values()) if edges else set()
    pending = [name for name in known
               if name.rsplit("/", 1)[-1] in {f"{t}.dir" for t in names}]
    if len(pending) != len(names):
        raise ValueError(f"expected one generated directory per target, got {pending}")
    closure: Set[str] = set()
    while pending:
        name = pending.pop()
        if name not in closure:
            closure.add(name)
            pending += edges.get(name, ())
    return closure


def recipe_paths(root: Path, build: Path, targets: Iterable[str]) -> List[Path]:
    path_re = re.compile(re.escape(str(root)) + r"/[^\s\"':;,]+")
    return [Path(path) for target in targets if (build / target / "build.make").is_file()
            for path in path_re.findall((build / target / "build.make").read_text())]


def repository_paths(root: Path, build: Path, paths: Iterable[Path]) -> Set[str]:
    """Repo-relative names; a directory keeps a trailing slash."""
    names = set()
    for path in set(paths):
        normal = Path(os.path.normpath(path))
        if normal != root and normal.is_relative_to(root) and not normal.is_relative_to(build):
            name = normal.relative_to(root).as_posix()
            names.add(name + "/" if normal.is_dir() else name)
    return names


def take_census(root: Path, build: Path,
                names: Sequence[str] = GATE_TARGETS) -> Dict[str, List[str]]:
    targets = target_closure(build, names)
    objects = compiled_objects(build, targets)
    sources = {
        "cmake": configure_inputs(build),
        "source": objects.values(),
        "include": included_files(build, objects),
        "recipe": recipe_paths(root, build, targets),
    }
    return {kind: sorted(repository_paths(root, build, paths))
            for kind, paths in sources.items()}


def uncovered_paths(census: Dict[str, List[str]],
                    accepts: Callable[[str], bool] = is_build_input) -> List[str]:
    return sorted({path for paths in census.values() for path in paths
                   if not accepts(path)})


def check_inputs(names: Sequence[str], accepts: Callable[[str], bool], job: str,
                 rule: str, output: Path | None = None) -> int:
    root = Path.cwd().resolve()
    census = take_census(root, root / "build", names)
    uncovered = uncovered_paths(census, accepts)
    if output:
        output.parent.mkdir(parents=True, exist_ok=True)
        output.write_text(json.dumps({"uncovered": uncovered, **census}, indent=2) + "\n")
    counts = ", ".join(f"{kind} {len(paths)}" for kind, paths in census.items())
    print(f"{job}: build input census: {counts}; {len(uncovered)} outside {rule}'s list.")
    empty = [kind for kind, paths in census.items() if not paths]
    if empty:
        print(f"{job}: the census read no {', '.join(empty)} path.", file=sys.stderr)
    for path in uncovered:
        print(f"{job}: the build reads {path}, which {rule} does not list.",
              file=sys.stderr)
    return 1 if uncovered or empty else 0


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--output", type=Path)
    args = parser.parse_args()
    return check_inputs(GATE_TARGETS, is_build_input, "perf-gate", "ci_scope.py", args.output)


if __name__ == "__main__":
    sys.exit(main())
