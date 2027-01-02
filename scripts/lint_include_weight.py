"""Ratchet external include weight and report transitive first-party header bytes.

The lint reads tracked files without a build. A new source inherits the largest
budget in the nearest directory subtree with recorded sources. Each distinct
table row counts once per source. Exact spellings take precedence over the
longest matching directory prefix. An external header with no row fails the
run, except that `--against` reports and passes one the base lacks a row for
too. To regenerate exact rows on macOS, run
`python3 scripts/lint_include_weight.py --measure-table --build-dir build`
with a configured compilation database. Each row measures one header
preprocessed alone, rounded up to decimal kilobytes. Overlapping headers
can count shared content twice, so these budgets do not predict compile time.
"""

import argparse
import json
import shlex
import subprocess
import sys
from collections import defaultdict
from pathlib import Path

import lint_include_layering as layering
import ratchet_against

TABLE = Path(__file__).with_name("lint_include_weight_table.json")
BASELINE = Path(__file__).with_name("lint_include_weight_baseline.json")
WINDOWS = {"io.h", "objbase.h", "process.h", "psapi.h", "shobjidl.h", "timeapi.h", "windows.h"}
GENERATED = {
    "lod_tier_codegen_fixtures.hpp",
    "lua_component_codegen_fixtures.hpp",
    "lua_creation_codegen.hpp",
    "lua_perf_grid_codegen.hpp",
    "lua_system_codegen_fixtures.hpp",
    "lua_system_coexistence_fixtures.hpp",
}
WEIGHT_ROOTS = ["creations/demos/lighting", "creations/demos", "engine/render/src/metal"]
# The codegen DSL lives outside the scanned tree. Embedded shaders use Metal headers.
EXEMPT = WINDOWS | GENERATED | {"system_dsl.hpp", "metal_stdlib"}


def read_map(text):
    data = json.loads(text)
    if not isinstance(data, dict) or any(
        not key or type(value) is not int or value < 0 for key, value in data.items()
    ):
        raise ValueError("expected a map of names to nonnegative integers")
    return data


def write_map(path, data):
    path.write_text(json.dumps(data, sort_keys=True, indent=2) + "\n")


def graph(texts):
    paths = {
        p for p in texts if p.startswith(layering.SCOPES) and not p.startswith(layering.EXCLUDED)
    }
    roots = layering._roots(paths) + WEIGHT_ROOTS
    edges = defaultdict(set)
    external = defaultdict(set)
    for source in sorted(paths):
        for quote, name in layering.includes(texts[source]):
            targets = layering._resolve(source, quote, name, paths, roots)
            if targets:
                edges[source].update(targets)
            elif name not in EXEMPT:
                external[source].add(name)
    return paths, edges, external


def table_key(name, table):
    if name in table:
        return name
    return max(
        (key for key in table if key.endswith("/") and name.startswith(key)), key=len, default=name
    )


def measure(build, names):
    commands = json.loads((build / "compile_commands.json").read_text())
    flags = []
    cpp = next(entry for entry in commands if entry["file"].endswith(".cpp"))
    driver = cpp.get("arguments") or shlex.split(cpp["command"])
    for entry in commands:
        args = entry.get("arguments") or shlex.split(entry["command"])
        for i, arg in enumerate(args):
            if arg in ("-isystem", "-I"):
                flags.append("-I" + args[i + 1])
            elif arg.startswith("-I"):
                flags.append(arg)
    compiler = [
        driver[0],
        "-std=c++23",
        "-E",
        "-P",
        "-x",
        "c++",
        "-",
        "-DGLM_ENABLE_EXPERIMENTAL",
        "-DSPDLOG_FMT_EXTERNAL",
        "-DGLFW_INCLUDE_NONE",
        *dict.fromkeys(flags),
    ]
    weights = {}
    for name in sorted(names):
        result = subprocess.run(
            compiler, input=f"#include <{name}>\n".encode(), stdout=subprocess.PIPE, check=True
        )
        weights[name] = (len(result.stdout) + 999) // 1000
    write_map(TABLE, weights)


def scan(texts, table):
    paths, edges, external = graph(texts)
    names = set().union(*external.values())
    keys = {name: table_key(name, table) for name in names}
    missing = set(keys.values()) - table.keys()
    rows = {path: {keys[name] for name in values} for path, values in external.items()}
    sizes = {p: len(texts[p].encode()) for p in paths if Path(p).suffix in layering.HEADER_SUFFIXES}
    weights = {}
    for source in paths - sizes.keys():
        seen = set()
        pending = [source]
        reached = set()
        while pending:
            path = pending.pop()
            if path in seen:
                continue
            seen.add(path)
            reached.update(rows.get(path, ()))
            pending.extend(edges.get(path, ()))
        weights[source] = (sum(sizes.get(p, 0) for p in seen), reached)
    print(f"sources: {len(weights)}; headers: {len(sizes)}; external spellings: {len(names)}")
    return weights, missing


def directory_budgets(baseline):
    largest = {}
    for source, value in baseline.items():
        for parent in Path(source).parents:
            largest[parent] = max(largest.get(parent, (0, "")), (value, source))
    return largest


def inherited_budget(source, largest):
    return next((largest[p] for p in Path(source).parents if p in largest), (0, None))


def budgets(weights, table, baseline):
    largest = directory_budgets(baseline)
    result = {}
    for source, (_, rows) in weights.items():
        limit = baseline.get(source)
        if limit is None:
            limit, _ = inherited_budget(source, largest)
        result[source] = sum(table.get(row, 0) for row in rows), limit
    return result


def tighten(head, baseline):
    updated = {p: min(count, limit) for p, (count, limit) in head.items() if p in baseline}
    largest = directory_budgets(baseline)
    # A deleted source can still supply the only budget for a sibling without a row.
    for source, (count, limit) in head.items():
        if source not in baseline and count:
            _, donor = inherited_budget(source, largest)
            if donor:
                updated[donor] = max(updated.get(donor, 0), min(count, limit))
    return updated


def main(argv):
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--against", metavar="REF")
    mode.add_argument("--update-baseline", action="store_true")
    mode.add_argument("--measure-table", action="store_true")
    parser.add_argument("--build-dir", type=Path)
    args = parser.parse_args(argv)
    if args.measure_table != bool(args.build_dir):
        parser.error("--measure-table and --build-dir must be used together")
    texts = layering.working_texts()
    if args.measure_table:
        _, _, external = graph(texts)
        measure(args.build_dir, set().union(*external.values()))
        return 0
    table = read_map(TABLE.read_text())
    weights, missing = scan(texts, table)
    if not weights:
        raise ValueError("no first-party sources")
    if missing and not args.against:
        print("missing weight: " + ", ".join(sorted(missing)))
        return 1
    bootstrap = args.update_baseline and not BASELINE.exists()
    baseline = {} if bootstrap else read_map(BASELINE.read_text())
    head = budgets(weights, table, baseline)
    if args.update_baseline:
        updated = (
            {p: count for p, (count, _) in head.items()} if bootstrap else tighten(head, baseline)
        )
        write_map(BASELINE, updated)
        return 0
    base = {}
    before = {}
    if args.against:
        ref = args.against
        base_text = ratchet_against.ref_text(layering.REPO, ref, "scripts/" + BASELINE.name)
        table_text = ratchet_against.ref_text(layering.REPO, ref, "scripts/" + TABLE.name)
        base_table = read_map(table_text) if table_text else table
        before, base_missing = scan(layering.ref_texts(ref), base_table)
        if missing & base_missing:
            print("inherited missing weight: " + ", ".join(sorted(missing & base_missing)))
        if missing - base_missing:
            print("missing weight: " + ", ".join(sorted(missing - base_missing)))
            return 1
        base = budgets(before, base_table, read_map(base_text) if base_text else baseline)
    print("First-party header bytes (largest first):")
    for path in sorted(weights, key=lambda p: (-weights[p][0], p)):
        size = weights[path][0]
        print(f"{size:9} {path}")
        if path in before and size > before[path][0]:
            print(f"::notice file={path}::first-party headers +{size - before[path][0]} bytes")
    raised, inherited = ratchet_against.split(head, base)
    for source in raised + inherited:
        value, limit = head[source]
        limit = ratchet_against.effective_budget(limit, base.get(source))
        added = weights[source][1] - before.get(source, (0, set()))[1]
        print(f"{source}: {value} kB > {limit} kB; includes: {', '.join(sorted(added))}")
    print(f"{len(raised)} sources raised; {len(inherited)} inherited")
    return int(bool(raised))


if __name__ == "__main__":
    try:
        sys.exit(main(sys.argv[1:]))
    except (OSError, ValueError, ratchet_against.RefError, subprocess.CalledProcessError) as exc:
        sys.exit(f"include-weight: {exc}")
