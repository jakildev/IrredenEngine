#!/usr/bin/env python3
"""Ratchet tracked creation C++ source toward a 1,000-line file cap and a flat
per-creation count of IRArgs argument declarations."""

import argparse
import io
import json
import os
import re
import subprocess
import sys
from pathlib import Path

import ratchet_against

REPO = Path(__file__).resolve().parents[1]
BASELINE = Path(__file__).resolve().with_name("lint_creation_size_baseline.json")
FILE_CAP = 1_000
WARN_BAND = 10
# Lines a directory may hold above its recorded total while its entry file is
# split: a move adds includes and declarations. File budgets get no allowance.
SEAM_HEADROOM = {
    "creations/editors/voxel_editor": 600,
    "creations/demos/shape_debug": 400,
    "creations/demos/fog_demo": 300,
    "creations/demos/canvas_stress": 250,
}
SOURCE_SUFFIXES = {".cpp", ".hpp"}
FLAG_DECLARATION = re.compile(
    r'\.(?:flag|integer|number|string|optionalInt|numbers|enumValue)\(\s*"(--[^"]*)"'
)


def singular(kind):
    return "file" if kind == "files" else "directory"


def tracked_files(repo=None):
    repo = REPO if repo is None else repo
    result = subprocess.run(
        ["git", "-C", str(repo), "ls-files", "-z", "--", "creations"],
        capture_output=True,
        check=True,
    )
    return [path.decode() for path in result.stdout.split(b"\0") if path]


def creation_root(rel):
    parts = Path(rel).parts
    depth = 2 if len(parts) >= 2 and parts[1] == "launcher" else 3
    return "/".join(parts[:depth])


def count_lines(data):
    return sum(1 for _ in io.StringIO(data.decode(errors="replace")))


def source_paths(paths):
    return sorted(
        rel
        for rel in paths
        if Path(rel).suffix in SOURCE_SUFFIXES and len(Path(rel).parts) >= 2
    )


def flag_names(data):
    return FLAG_DECLARATION.findall(data.decode(errors="replace"))


def measure(sources):
    """Fold (rel, bytes) pairs into per-file lines and per-creation totals."""
    files = {}
    directories = {}
    flags = {}
    for rel, data in sources:
        lines = count_lines(data)
        files[rel] = lines
        root = creation_root(rel)
        directories[root] = directories.get(root, 0) + lines
        flags.setdefault(root, []).extend(flag_names(data))
    return {
        "files": files,
        "directories": directories,
        "flags": {root: len(names) for root, names in flags.items() if names},
        "flag_names": {root: sorted(names) for root, names in flags.items() if names},
    }


def counts_from_blobs(files, blobs):
    return measure((rel, blobs[oid]) for rel, oid in files.items())


def scan_tree(repo=None):
    repo = REPO if repo is None else repo
    sources = []
    for rel in source_paths(tracked_files(repo)):
        path = repo / rel
        if not path.is_file() or path.is_symlink():
            continue
        sources.append((rel, path.read_bytes()))
    return measure(sources)


def load_baseline(path=None):
    path = BASELINE if path is None else path
    if not path.is_file():
        return {"files": {}, "directories": {}, "flags": {}}
    data = json.loads(path.read_text())
    return {kind: data.get(kind, {}) for kind in ("files", "directories", "flags")}


def baseline_has_flags(path=None):
    path = BASELINE if path is None else path
    return path.is_file() and "flags" in json.loads(path.read_text())


def budgets(counts, baseline):
    file_budgets = {
        rel: baseline["files"].get(rel, FILE_CAP) for rel in counts["files"]
    }
    active_roots = {creation_root(rel) for rel in baseline["files"]}
    directory_budgets = {
        root: baseline["directories"][root] + SEAM_HEADROOM.get(root, 0)
        for root in active_roots
        if root in counts["directories"] and root in baseline["directories"]
    }
    return {"files": file_budgets, "directories": directory_budgets}


def baseline_errors(baseline, counts=None):
    errors = []
    for rel in baseline["files"]:
        root = creation_root(rel)
        if root not in baseline["directories"]:
            errors.append(f"baseline file {rel} has no directory total for {root}")
    return errors


def flag_overruns(counts, baseline):
    """Creations whose argument declarations exceed the baselined count."""
    budgets_by_root = baseline.get("flags", {})
    return [
        (root, count, budgets_by_root.get(root, 0))
        for root, count in sorted(counts.get("flags", {}).items())
        if count > budgets_by_root.get(root, 0)
    ]


def print_flag_totals(counts):
    for root, count in sorted(counts.get("flags", {}).items()):
        print(f"flags: {root}: {count} argument declaration(s)")


def scan_ref(repo, ref):
    all_files = ratchet_against.ref_files(repo, ref)
    selected_paths = set(source_paths(all_files))
    selected = {
        rel: oid
        for rel, oid in all_files.items()
        if rel in selected_paths
    }
    blobs = ratchet_against.read_blobs(repo, selected.values())
    counts = counts_from_blobs(selected, blobs)
    text = ratchet_against.ref_text(
        repo, ref, BASELINE.relative_to(REPO).as_posix()
    )
    baseline = (
        {"files": {}, "directories": {}, "flags": {}}
        if text is None
        else json.loads(text)
    )
    return counts, budgets(counts, baseline), baseline


def write_baseline(counts, prior, path=None, at_wall=False):
    path = BASELINE if path is None else path
    baseline_exists = path.is_file()
    measured_oversized = {
        rel: lines for rel, lines in counts["files"].items() if lines > FILE_CAP
    }
    oversized = dict(measured_oversized)
    raised = []
    flag_totals = dict(sorted(counts.get("flags", {}).items()))
    if baseline_has_flags(path):
        for root, count in flag_totals.items():
            prior_count = prior.get("flags", {}).get(root, 0)
            if count > prior_count:
                raised.append(("flags", root, prior_count, count))
    for rel, lines in measured_oversized.items():
        prior_budget = prior["files"].get(rel, FILE_CAP)
        if baseline_exists and lines > prior_budget:
            if at_wall and rel in prior["files"] and lines <= prior_budget + WARN_BAND:
                oversized[rel] = prior_budget
            else:
                raised.append(("file", rel, prior_budget, lines))
    roots = sorted({creation_root(rel) for rel in oversized})
    directory_totals = {root: counts["directories"][root] for root in roots}
    for root, lines in directory_totals.items():
        if root in SEAM_HEADROOM and root in prior["directories"]:
            directory_totals[root] = prior["directories"][root]
        elif root in prior["directories"] and lines > prior["directories"][root]:
            if at_wall and lines <= prior["directories"][root] + WARN_BAND:
                directory_totals[root] = prior["directories"][root]
            else:
                raised.append(("directory", root, prior["directories"][root], lines))
    if raised:
        for kind, name, before, after in raised:
            print(
                f"refused to raise {kind} baseline: {name}: {before} -> {after}",
                file=sys.stderr,
            )
        return 1
    path.write_text(
        json.dumps(
            {
                "files": dict(sorted(oversized.items())),
                "directories": directory_totals,
                "flags": flag_totals,
            },
            indent=2,
        )
        + "\n"
    )
    print(
        f"baseline updated: {len(oversized)} oversized file(s), "
        f"{len(directory_totals)} guarded creation directorie(s), "
        f"{len(flag_totals)} creation(s) with argument declarations"
    )
    return 0


def is_warnable(kind, name, baseline):
    return kind == "directories" or name in baseline["files"]


def report_flat(counts, current_budgets, baseline):
    blocking = []
    for kind in ("files", "directories"):
        for name, budget in current_budgets[kind].items():
            actual = counts[kind][name]
            if actual > budget:
                excess = actual - budget
                annotation = (
                    "warning"
                    if is_warnable(kind, name, baseline) and excess <= WARN_BAND
                    else "error"
                )
                print(
                    f"::{annotation} file={name}::{singular(kind)} {name}: "
                    f"{actual} lines, budget {budget} (+{excess})"
                )
                if annotation == "error":
                    blocking.append((kind, name))
    for root, count, budget in flag_overruns(counts, baseline):
        print(
            f"::error file={root}::creation {root}: {count} argument "
            f"declaration(s), budget {budget} (+{count - budget})"
        )
        blocking.append(("flags", root))
    if blocking:
        print(
            "creation size ratchet failed; trim the source or hand-edit the "
            "baseline for reviewer-visible approval",
            file=sys.stderr,
        )
        return 1
    print(
        f"ok: {len(counts['files'])} creation source file(s), "
        f"{len(current_budgets['directories'])} guarded creation directorie(s)"
    )
    return 0


def report_against(ref, counts, current_budgets, baseline, repo=None):
    repo = REPO if repo is None else repo
    try:
        base_counts, base_budgets, base_baseline = scan_ref(repo, ref)
    except ratchet_against.RefError as error:
        print(f"cannot measure {ref}: {error}", file=sys.stderr)
        return 2

    raised = False
    for kind in ("files", "directories"):
        for name, value in sorted(baseline[kind].items()):
            prior = base_baseline.get(kind, {}).get(name)
            if prior is not None and value > prior:
                raised = True
                print(f"::notice file={BASELINE.relative_to(REPO)}::baseline raised: "
                      f"{singular(kind)} {name}: {prior} -> {value}")
    for name, value in sorted(baseline.get("flags", {}).items()):
        prior = base_baseline.get("flags", {}).get(name)
        if prior is not None and value > prior:
            raised = True
            print(f"::notice file={BASELINE.relative_to(REPO)}::baseline raised: "
                  f"creation {name}: {prior} -> {value}")

    introduced = []
    inherited = []
    graded_budgets = {}
    for kind in ("files", "directories"):
        head = {
            name: (counts[kind][name], budget)
            for name, budget in current_budgets[kind].items()
        }
        base = {
            name: (base_counts[kind][name], budget)
            for name, budget in base_budgets[kind].items()
            if name in base_counts[kind]
        }
        floors = dict.fromkeys(head, FILE_CAP if kind == "files" else 0)
        if kind == "directories":
            # The base's measured total would take the headroom back.
            floors.update(
                (name, base[name][1])
                for name in SEAM_HEADROOM
                if name in head and name in base
            )
        graded_budgets[kind] = {
            name: ratchet_against.effective_budget(budget, base.get(name), floors[name])
            for name, (_, budget) in head.items()
        }
        new, old = ratchet_against.split(head, base, floors)
        introduced.extend((kind, name) for name in new)
        inherited.extend((kind, name) for name in old)

    blocking = []
    for kind, name in introduced:
        actual = counts[kind][name]
        budget = graded_budgets[kind][name]
        excess = actual - budget
        annotation = (
            "warning"
            if is_warnable(kind, name, baseline) and excess <= WARN_BAND
            else "error"
        )
        print(
            f"::{annotation} file={name}::{singular(kind)} {name}: {actual} lines, "
            f"budget {budget} (+{excess})"
        )
        if annotation == "error":
            blocking.append((kind, name))
    flag_blocking = []
    base_flags = base_counts.get("flags", {})
    base_names = base_counts.get("flag_names", {})
    allow_raise = os.environ.get("RATCHET_ALLOW_BASELINE_RAISE") == "1"
    for root, count in sorted(counts.get("flags", {}).items()):
        before = base_flags.get(root, 0)
        budget = baseline.get("flags", {}).get(root, before) if allow_raise else before
        if count > budget:
            added = list(counts.get("flag_names", {}).get(root, []))
            for old in base_names.get(root, []):
                if old in added:
                    added.remove(old)
            print(
                f"::error file={root}::creation {root}: {count} argument "
                f"declaration(s), budget {budget} at {ref} (+{count - budget}); "
                f"new: {', '.join(added) or 'none named'}"
            )
            flag_blocking.append(root)
    for heading, entries in (("introduced", introduced), ("inherited", inherited)):
        if entries:
            print(f"{heading}:")
            for kind, name in entries:
                print(
                    f"{singular(kind)} {name}: {counts[kind][name]} lines, "
                    f"budget {graded_budgets[kind][name]}"
                )
    if not introduced and not inherited and not flag_blocking:
        suffix = "; baseline raise(s) printed above" if raised else ""
        print(f"ok against {ref}: no creation source exceeds its budget{suffix}")
    return 1 if blocking or flag_blocking else 0


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--against", metavar="REF")
    parser.add_argument("--update-baseline", action="store_true")
    parser.add_argument("--at-wall", action="store_true")
    args = parser.parse_args(argv)
    if args.against and args.update_baseline:
        parser.error("--against does not combine with --update-baseline")
    if args.at_wall and not args.update_baseline:
        parser.error("--at-wall requires --update-baseline")
    counts = scan_tree()
    baseline = load_baseline()
    if args.update_baseline:
        return write_baseline(counts, baseline, at_wall=args.at_wall)
    errors = baseline_errors(baseline, counts)
    if errors:
        for error in errors:
            print(error, file=sys.stderr)
        return 1
    stale_flags = sorted(set(baseline.get("flags", {})) - set(counts["directories"]))
    for root in stale_flags:
        print(f"notice: baseline flags entry {root} is stale; master tightening will remove it")
    print_flag_totals(counts)
    current_budgets = budgets(counts, baseline)
    if args.against:
        return report_against(args.against, counts, current_budgets, baseline)
    return report_flat(counts, current_budgets, baseline)


if __name__ == "__main__":
    sys.exit(main())
