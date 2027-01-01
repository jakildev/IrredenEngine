#!/usr/bin/env python3
"""time_trace_share.py — where compile time goes by package, from clang's time trace.

Builds one commit the way `scripts/perf/build_time.py --ranking` does (a scratch
worktree, the same preset, `-ftime-trace`, the same target) and reads every
unit's trace before the tree is removed. It adds two readings the ranking does
not keep: compile time split by the package that owns it, and the owned-layer
prototype's source files compiled in turn with their sol2 twin.

Usage:
    time_trace_share.py --ref <commit> --output <file.json> [--rounds <n>]
    time_trace_share.py --build-dir <traced build dir> --output <file.json>

How time is split. A unit's total is its `ExecuteCompiler` event. Three kinds
of event own time: a `Source` event (one included file), an `InstantiateClass`
or `InstantiateFunction` event and a `CodeGen Function` or `OptFunction` event
whose name starts in a known package's namespace. Each owns its duration less
the owning events nested inside it, so no second is counted twice. A file
belongs to the package whose directory holds it. Time no such event owns is
"unit body and backend": the source file's own text, instantiations of
first-party templates outside any header, and code generation.

The split understates a library in two ways. A standard-library header or
template that a library pulls in is counted as the toolchain's. Clang drops
events shorter than 500 microseconds, so their time stays with the parent.

Both modes are unguarded diagnostics: other work on the host moves the
seconds. The compile-in-turn readings alternate the units so that both sides
meet the same load.
"""

import argparse
import collections
import json
import os
import re
import shlex
import subprocess
import sys
import tempfile
from pathlib import Path
from typing import Dict, List, Optional

TREE_ROOT = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(TREE_ROOT / "scripts" / "perf"))
import build_time  # noqa: E402

TOOLCHAIN = "toolchain"
FIRST_PARTY = "first-party headers"
UNIT_BODY = "unit body and backend"

NAMESPACES = {"sol": "sol2", "glm": "glm", "spdlog": "spdlog", "fmt": "fmt",
              "testing": "googletest", "std": TOOLCHAIN}
OWNING_NAMES = ("InstantiateClass", "InstantiateFunction", "CodeGen Function", "OptFunction")

PROTOTYPE_DIR = "test/script/sol2_exit_prototype"
COMPARED_UNITS = ("sol2_twin.cpp", "hierarchy_bindings.cpp", "owned_lua.cpp", "sol2_bridge.cpp")


def package_of_file(path: str, tree: Path) -> str:
    resolved = os.path.normpath(path)
    try:
        relative = Path(resolved).relative_to(tree).as_posix()
    except ValueError:
        return TOOLCHAIN
    fetched = re.match(r"build/_deps/([^/]+?)(?:-src|-build)/", relative)
    if fetched:
        return fetched.group(1)
    vendored = re.search(r"(?:^|/)third_party/([^/]+)/", relative)
    return vendored.group(1) if vendored else FIRST_PARTY


def package_of_name(detail: str) -> Optional[str]:
    mangled = re.match(r"_ZNK?(?:St|(\d+))", detail)
    if mangled:
        if mangled.group(1) is None:
            return TOOLCHAIN
        start = mangled.end()
        return NAMESPACES.get(detail[start:start + int(mangled.group(1))])
    return NAMESPACES.get(detail.split("::", 1)[0]) if "::" in detail else None


def unit_shares(trace: dict, tree: Path) -> Dict[str, float]:
    """Seconds of one unit by package; the values sum to the unit's total."""
    total = 0.0
    owners: List[list] = []  # [start, end, package]
    open_sources: List[tuple] = []
    for event in trace["traceEvents"]:
        name = event.get("name")
        if name == "ExecuteCompiler":
            total = event["dur"] / 1e6
        elif name == "Source" and event["ph"] == "b":
            open_sources.append((event["args"]["detail"], event["ts"]))
        elif name == "Source" and event["ph"] == "e":
            detail, started = open_sources.pop()
            owners.append([started, event["ts"], package_of_file(detail, tree)])
        elif name in OWNING_NAMES and event.get("ph") == "X":
            package = package_of_name(event.get("args", {}).get("detail", ""))
            if package:
                owners.append([event["ts"], event["ts"] + event["dur"], package])
    owners.sort(key=lambda owner: (owner[0], -owner[1]))
    shares: Dict[str, float] = collections.defaultdict(float)
    enclosing: List[list] = []
    for start, end, package in owners:
        while enclosing and enclosing[-1][1] <= start:
            enclosing.pop()
        seconds = (end - start) / 1e6
        shares[package] += seconds
        if enclosing:
            shares[enclosing[-1][2]] -= seconds
        enclosing.append([start, end, package])
    shares[UNIT_BODY] = total - sum(shares.values())
    return dict(shares)


def traced_units(build_dir: Path, tree: Path) -> Dict[str, Dict[str, float]]:
    units = {}
    for path in build_dir.rglob("*.json"):
        if not path.with_suffix(".o").is_file() and not path.with_suffix(".obj").is_file():
            continue
        trace = json.loads(path.read_text())
        if not isinstance(trace, dict) or "traceEvents" not in trace:
            continue
        unit = re.sub(r"CMakeFiles/[^/]+\.dir/", "",
                      build_time.portable(str(path.with_suffix("")), tree))
        units[re.sub(r"^build/(?!_deps/)", "", unit)] = unit_shares(trace, tree)
    if not units:
        raise build_time.Failure("the build wrote no time trace; this needs clang")
    return units


def summed(units: Dict[str, Dict[str, float]], keep) -> dict:
    chosen = {unit: shares for unit, shares in units.items() if keep(unit, shares)}
    packages: Dict[str, float] = collections.defaultdict(float)
    for shares in chosen.values():
        for package, seconds in shares.items():
            packages[package] += seconds
    ordered = sorted(packages.items(), key=lambda item: -item[1])
    return {"units": len(chosen),
            "seconds": round(sum(packages.values()), 1),
            "packages": {package: round(seconds, 1) for package, seconds in ordered}}


def share_tables(build_dir: Path, tree: Path) -> dict:
    units = traced_units(build_dir, tree)
    return {
        "whole_build": summed(units, lambda unit, shares: True),
        "script_module": summed(units, lambda unit, shares: unit.startswith("engine/script/src/")),
        "units_reading_sol2": summed(units, lambda unit, shares: "sol2" in shares),
        "units_not_reading_sol2": summed(units, lambda unit, shares: "sol2" not in shares),
    }


def compile_in_turn(build_dir: Path, tree: Path, rounds: int) -> dict:
    """Each compared unit compiled alone, `rounds` times, one unit after another."""
    commands = json.loads((build_dir / "compile_commands.json").read_text())
    seconds: Dict[str, List[float]] = {name: [] for name in COMPARED_UNITS}
    packages: Dict[str, Dict[str, float]] = {}
    with tempfile.TemporaryDirectory(prefix="ir-sol2-exit-") as scratch:
        for _ in range(rounds):
            for name in COMPARED_UNITS:
                source = str(tree / PROTOTYPE_DIR / name)
                entry = next(row for row in commands if row["file"] == source)
                argv = shlex.split(entry["command"])
                if "-ftime-trace" not in argv:
                    argv.append("-ftime-trace")
                output = Path(scratch) / (name + ".o")
                argv[argv.index("-o") + 1] = str(output)
                subprocess.run(argv, cwd=entry["directory"], check=True)
                shares = unit_shares(json.loads(output.with_suffix(".json").read_text()), tree)
                seconds[name].append(round(sum(shares.values()), 2))
                packages[name] = {package: round(value, 2) for package, value
                                  in sorted(shares.items(), key=lambda item: -item[1])}
    return {"rounds": rounds, "seconds": seconds, "packages_last_round": packages}


def print_report(document: dict) -> None:
    for title, table in document["shares"].items():
        print(f"\n{title}: {table['units']} units, {table['seconds']} s")
        for package, seconds in table["packages"].items():
            print(f"  {package:28} {seconds:9.1f} s  {100 * seconds / table['seconds']:5.1f}%")
    turn = document.get("compiled_in_turn")
    if turn:
        print(f"\ncompiled in turn, {turn['rounds']} rounds, seconds per round")
        for name, values in turn["seconds"].items():
            print(f"  {name:28} " + " ".join(f"{value:.2f}" for value in values))


def main(argv: Optional[List[str]] = None) -> int:
    parser = argparse.ArgumentParser(
        description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--ref", help="the commit to build in a scratch worktree")
    parser.add_argument("--build-dir", type=Path, help="an existing build made with -ftime-trace")
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--rounds", type=int, default=5, help="compile-in-turn rounds")
    parser.add_argument("--prepare-jobs", type=int, default=6, help="-j of the scratch build")
    options = parser.parse_args(argv)
    if bool(options.ref) == bool(options.build_dir):
        parser.error("give exactly one of --ref and --build-dir")
    try:
        if options.build_dir:
            build_dir = options.build_dir.resolve()
            document = {"build_dir": str(build_dir),
                        "shares": share_tables(build_dir, build_dir.parent),
                        "compiled_in_turn": compile_in_turn(
                            build_dir, build_dir.parent, options.rounds)}
        else:
            os.environ["IRREDEN_DEBUG_INFO"] = "LINES"
            build = build_time.parse_options([
                "--ranking", "--label", "time-trace-share", "--output", str(options.output.parent),
                "--ref", options.ref, "--prepare-jobs", str(options.prepare_jobs),
                "--cmake-arg=-DCMAKE_CXX_FLAGS=-ftime-trace"])
            commit = build_time.capture(["git", "-C", str(TREE_ROOT), "rev-parse", "--verify",
                                         f"{options.ref}^{{commit}}"])
            with build_time.ScratchTree(build, commit) as tree:
                tree.prepare("noop")
                document = {"host": build_time.host_slug(), "jobs": build.prepare_jobs,
                            **tree.facts(),
                            "shares": share_tables(tree.build_dir, tree.source),
                            "compiled_in_turn": compile_in_turn(
                                tree.build_dir, tree.source, options.rounds)}
            document["finished_utc"] = build_time.utc_now()
    except build_time.Failure as failure:
        print(f"time-trace-share: {failure}", file=sys.stderr)
        return failure.code
    options.output.parent.mkdir(parents=True, exist_ok=True)
    options.output.write_text(json.dumps(document, indent=2) + "\n")
    print_report(document)
    print(f"\nwrote {options.output}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
