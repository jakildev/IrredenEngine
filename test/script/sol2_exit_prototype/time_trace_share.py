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
    time_trace_share.py --build-dir <build dir> --turn-only --output <dir>/manifest.json

How time is split. A unit's total is its `ExecuteCompiler` event. Three kinds
of event own time: a `Source` event (one included file), an `InstantiateClass`
or `InstantiateFunction` event and a `CodeGen Function` or `OptFunction` event
whose name starts in a known package's namespace. Each owns its duration less
the owning events nested inside it, so no second is counted twice. A file
belongs to the package whose directory holds it. "In its files" is the part of
a package's seconds spent while one of its own files was the innermost file
being read; the rest is its templates instantiated from other code. Time no
owning event covers is "unit body and backend": the source
file's own text, instantiations of first-party templates outside any header,
and code generation.

The split understates a library in two ways. A standard-library header or
template that a library pulls in is counted as the toolchain's. Clang drops
events shorter than 500 microseconds, so their time stays with the parent.

The first two modes are unguarded diagnostics: other work on the host moves the
seconds. The compile-in-turn readings alternate the units so that both sides
meet the same load.

`--turn-only` compiles the units in turn and reads no other trace, so it is
short enough for one quiet-guarded hold. It holds nothing itself: each round
says `unknown`, and `scripts/perf/capture_evidence.py` counts it only when the
hold around it wrote `GUARDED` to `quiet.report` in the same directory. The
build's source tree has to match its commit, which the record names.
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


def unit_shares(trace: dict, tree: Path) -> Dict[str, List[float]]:
    """{package: [seconds, seconds of those inside its own files]} for one unit.

    The first values sum to the unit's total."""
    total = 0.0
    owners: List[list] = []  # [start, end, package, is a file]
    open_sources: List[tuple] = []
    for event in trace["traceEvents"]:
        name = event.get("name")
        if name == "ExecuteCompiler":
            total = event["dur"] / 1e6
        elif name == "Source" and event["ph"] == "b":
            open_sources.append((event["args"]["detail"], event["ts"]))
        elif name == "Source" and event["ph"] == "e":
            detail, started = open_sources.pop()
            owners.append([started, event["ts"], package_of_file(detail, tree), True])
        elif name in OWNING_NAMES and event.get("ph") == "X":
            package = package_of_name(event.get("args", {}).get("detail", ""))
            if package:
                owners.append([event["ts"], event["ts"] + event["dur"], package, False])
    owners.sort(key=lambda owner: (owner[0], -owner[1]))
    shares: Dict[str, List[float]] = collections.defaultdict(lambda: [0.0, 0.0])
    enclosing: List[list] = []  # each owner, then its own seconds so far
    def settle(owner: list) -> None:
        package, own = owner[2], owner[4]
        file_package = next((outer[2] for outer in reversed(enclosing + [owner]) if outer[3]), None)
        shares[package][0] += own
        shares[package][1] += own * (file_package == package)
    for start, end, package, is_file in owners:
        while enclosing and enclosing[-1][1] <= start:
            settle(enclosing.pop())
        seconds = (end - start) / 1e6
        if enclosing:
            enclosing[-1][4] -= seconds
        enclosing.append([start, end, package, is_file, seconds])
    while enclosing:
        settle(enclosing.pop())
    shares[UNIT_BODY] = [total - sum(pair[0] for pair in shares.values()), 0.0]
    return dict(shares)


def traced_units(build_dir: Path, tree: Path) -> Dict[str, Dict[str, List[float]]]:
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


def rounded(shares: Dict[str, List[float]], digits: int) -> dict:
    ordered = sorted(shares.items(), key=lambda item: -item[1][0])
    return {package: {"seconds": round(pair[0], digits), "in_its_files": round(pair[1], digits)}
            for package, pair in ordered}


def summed(units: Dict[str, Dict[str, List[float]]], keep, list_units: bool = False) -> dict:
    chosen = {unit: shares for unit, shares in units.items() if keep(unit, shares)}
    packages: Dict[str, List[float]] = collections.defaultdict(lambda: [0.0, 0.0])
    for shares in chosen.values():
        for package, pair in shares.items():
            packages[package][0] += pair[0]
            packages[package][1] += pair[1]
    table = {"units": len(chosen),
             "seconds": round(sum(pair[0] for pair in packages.values()), 1),
             "packages": rounded(packages, 1)}
    if list_units:
        table["unit_seconds"] = {
            unit: {"seconds": round(sum(pair[0] for pair in shares.values()), 1),
                   "sol2": round(shares.get("sol2", [0.0])[0], 1)}
            for unit, shares in sorted(chosen.items())}
    return table


def share_tables(build_dir: Path, tree: Path) -> dict:
    units = traced_units(build_dir, tree)
    return {
        "whole_build": summed(units, lambda unit, shares: True),
        "script_module": summed(
            units, lambda unit, shares: unit.startswith("engine/script/src/"), list_units=True),
        "units_reading_sol2": summed(units, lambda unit, shares: "sol2" in shares),
        "units_not_reading_sol2": summed(units, lambda unit, shares: "sol2" not in shares),
    }


def compile_in_turn(build_dir: Path, tree: Path, rounds: int) -> dict:
    """Each compared unit compiled alone, `rounds` times, one unit after another."""
    commands = json.loads((build_dir / "compile_commands.json").read_text())
    seconds: Dict[str, List[float]] = {name: [] for name in COMPARED_UNITS}
    packages: Dict[str, Dict[str, float]] = {}
    spans = []
    with tempfile.TemporaryDirectory(prefix="ir-sol2-exit-") as scratch:
        for _ in range(rounds):
            launched = build_time.utc_now()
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
                seconds[name].append(round(sum(pair[0] for pair in shares.values()), 2))
                packages[name] = rounded(shares, 2)
            spans.append({"launched_utc": launched, "finished_utc": build_time.utc_now()})
    return {"rounds": rounds, "seconds": seconds, "packages_last_round": packages,
            "round_times": spans}


def turn_record(build_dir: Path, tree: Path, rounds: int) -> dict:
    """The compile-in-turn rounds as a manifest `capture_evidence.py` grades."""
    git = ["git", "-C", str(tree)]
    if build_time.capture([*git, "status", "--porcelain", "--untracked-files=no"]):
        raise build_time.Failure(f"{tree} has uncommitted changes, so no commit names it")
    commands = json.loads((build_dir / "compile_commands.json").read_text())
    source = str(tree / PROTOTYPE_DIR / COMPARED_UNITS[0])
    command = next(row["command"] for row in commands if row["file"] == source)
    compiler = shlex.split(command)[0]
    turn = compile_in_turn(build_dir, tree, rounds)
    return {
        "tool": Path(__file__).name,
        "host": build_time.host_slug(),
        "commit": build_time.capture([*git, "rev-parse", "HEAD"]),
        "compiler": build_time.capture([compiler, "--version"]).splitlines()[0],
        "command": command.replace(str(tree), "<tree>"),
        "runs": [{"round": index + 1, **span, "quiet": "unknown",
                  "seconds": {name: values[index] for name, values in turn["seconds"].items()}}
                 for index, span in enumerate(turn["round_times"])],
    }


def print_turn(seconds: Dict[str, List[float]]) -> None:
    rounds = len(next(iter(seconds.values())))
    print(f"\ncompiled in turn, {rounds} rounds, seconds per round")
    for name, values in seconds.items():
        print(f"  {name:28} " + " ".join(f"{value:.2f}" for value in values))


def print_report(document: dict) -> None:
    for title, table in document["shares"].items():
        print(f"\n{title}: {table['units']} units, {table['seconds']} s")
        for package, row in table["packages"].items():
            percent = 100 * row["seconds"] / table["seconds"]
            print(f"  {package:24} {row['seconds']:8.1f} s {percent:5.1f}%"
                  f"   in its files {row['in_its_files']:7.1f} s")
    print_turn(document["compiled_in_turn"]["seconds"])


def main(argv: Optional[List[str]] = None) -> int:
    parser = argparse.ArgumentParser(
        description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--ref", help="the commit to build in a scratch worktree")
    parser.add_argument("--build-dir", type=Path, help="an existing build made with -ftime-trace")
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--rounds", type=int, default=5, help="compile-in-turn rounds")
    parser.add_argument("--turn-only", action="store_true",
                        help="with --build-dir: only the compile-in-turn rounds, as a manifest")
    parser.add_argument("--prepare-jobs", type=int, default=6, help="-j of the scratch build")
    options = parser.parse_args(argv)
    if bool(options.ref) == bool(options.build_dir):
        parser.error("give exactly one of --ref and --build-dir")
    if options.turn_only and (not options.build_dir or options.output.name != "manifest.json"):
        parser.error("--turn-only needs --build-dir and an --output named manifest.json")
    if options.rounds < 1:
        parser.error("--rounds must be at least 1")
    try:
        if options.turn_only:
            build_dir = options.build_dir.resolve()
            document = turn_record(build_dir, build_dir.parent, options.rounds)
        elif options.build_dir:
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
    if options.turn_only:
        print_turn({name: [run["seconds"][name] for run in document["runs"]]
                    for name in COMPARED_UNITS})
    else:
        print_report(document)
    print(f"\nwrote {options.output}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
