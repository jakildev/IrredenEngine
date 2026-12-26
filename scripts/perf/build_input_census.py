#!/usr/bin/env python3
"""List every repository file the perf gate's build reads, and check its roots.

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
from typing import Dict, Iterable, List, Set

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


def target_closure(build: Path) -> Set[str]:
    """Generated directories of the gate targets and everything they depend on."""
    edges: Dict[str, Set[str]] = {}
    for target, dependency in _TARGET_EDGE_RE.findall(
            (build / "CMakeFiles/Makefile2").read_text()):
        edges.setdefault(target, set()).add(dependency)
    known = set(edges).union(*edges.values()) if edges else set()
    pending = [name for name in known
               if name.rsplit("/", 1)[-1] in {f"{t}.dir" for t in GATE_TARGETS}]
    if len(pending) != len(GATE_TARGETS):
        raise ValueError(f"expected one generated directory per gate target, got {pending}")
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


def take_census(root: Path, build: Path) -> Dict[str, List[str]]:
    targets = target_closure(build)
    objects = compiled_objects(build, targets)
    sources = {
        "cmake": configure_inputs(build),
        "source": objects.values(),
        "include": included_files(build, objects),
        "recipe": recipe_paths(root, build, targets),
    }
    return {kind: sorted(repository_paths(root, build, paths))
            for kind, paths in sources.items()}


def uncovered_paths(census: Dict[str, List[str]]) -> List[str]:
    return sorted({path for paths in census.values() for path in paths
                   if not is_build_input(path)})


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--output", type=Path)
    args = parser.parse_args()
    root = Path.cwd().resolve()
    census = take_census(root, root / "build")
    uncovered = uncovered_paths(census)
    if args.output:
        args.output.parent.mkdir(parents=True, exist_ok=True)
        args.output.write_text(json.dumps({"uncovered": uncovered, **census}, indent=2) + "\n")
    counts = ", ".join(f"{kind} {len(paths)}" for kind, paths in census.items())
    print(f"perf-gate: build input census: {counts}; {len(uncovered)} outside ci_scope.py's list.")
    empty = [kind for kind, paths in census.items() if not paths]
    if empty:
        print(f"perf-gate: the census read no {', '.join(empty)} path.", file=sys.stderr)
    for path in uncovered:
        print(f"perf-gate: the build reads {path}, which ci_scope.py does not list.",
              file=sys.stderr)
    return 1 if uncovered or empty else 0


if __name__ == "__main__":
    sys.exit(main())
