#!/usr/bin/env python3
"""Keep each creation's IRArgs declaration count from growing."""

import argparse
import json
import os
import re
import subprocess
import sys
from collections import Counter
from pathlib import Path

import ratchet_against

REPO = Path(__file__).resolve().parents[1]
BASELINE = Path(__file__).with_name("lint_creation_args_baseline.json").resolve()
SOURCE_SUFFIXES = {".cpp", ".hpp"}
FLAG_DECLARATION = re.compile(
    r'\.(?:flag|integer|number|string|optionalInt|numbers|enumValue)\(\s*"(--[^"]*)"'
)


def tree_files():
    result = subprocess.run(
        ["git", "-C", str(REPO), "ls-files", "-z", "--cached", "--others",
         "--exclude-standard", "--", "creations"],
        capture_output=True,
        check=True,
    )
    return [path.decode() for path in result.stdout.split(b"\0") if path]


def creation_root(rel):
    parts = Path(rel).parts
    depth = 2 if len(parts) >= 2 and parts[1] == "launcher" else 3
    return "/".join(parts[:depth])


def source_paths(paths):
    return sorted(
        rel
        for rel in paths
        if Path(rel).suffix in SOURCE_SUFFIXES and len(Path(rel).parts) >= 2
    )


def measure(sources):
    # Keep empty roots so a creation that dropped its last argument still exists.
    names = {}
    for rel, data in sources:
        declarations = FLAG_DECLARATION.findall(data.decode(errors="replace"))
        names.setdefault(creation_root(rel), []).extend(declarations)
    return names


def scan_tree():
    def sources():
        for rel in source_paths(tree_files()):
            path = REPO / rel
            if path.is_file() and not path.is_symlink():
                yield rel, path.read_bytes()

    return measure(sources())


def scan_ref(ref):
    files = ratchet_against.ref_files(REPO, ref)
    paths = source_paths(files)
    blobs = ratchet_against.read_blobs(REPO, (files[rel] for rel in paths))
    names = measure((rel, blobs[files[rel]]) for rel in paths)
    text = ratchet_against.ref_text(REPO, ref, BASELINE.relative_to(REPO).as_posix())
    return names, json.loads(text).get("flags", {}) if text is not None else {}


def head_contains(ref):
    result = subprocess.run(
        ["git", "-C", str(REPO), "merge-base", "--is-ancestor", ref, "HEAD"],
        capture_output=True,
        check=False,
    )
    return result.returncode == 0


def print_loose_grading_note(ref):
    """Say when this run cannot grade as the hosted pull-request run does, which
    compares the merged tree with its base parent."""
    if ref is None:
        reason = "no --against"
    elif not head_contains(ref):
        reason = f"HEAD does not contain {ref}"
    else:
        return
    print(f"note: the hosted pull-request run may grade this tree differently ({reason}); "
          "to match it, run `python3 scripts/lint_creation_args.py --against origin/master` "
          "on a branch that contains origin/master")


def write_baseline(totals, prior):
    if BASELINE.is_file():
        raised = False
        for root, count in totals.items():
            before = prior.get(root, 0)
            if count > before:
                print(f"refused to raise flags baseline: {root}: {before} -> {count}",
                      file=sys.stderr)
                raised = True
        if raised:
            return 1
    BASELINE.write_text(json.dumps({"flags": totals}, indent=2) + "\n")
    print(f"baseline updated: {len(totals)} creation(s) with argument declarations")
    return 0


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--against", metavar="REF")
    mode.add_argument("--update-baseline", action="store_true")
    args = parser.parse_args(argv)
    names = scan_tree()
    totals = {root: len(items) for root, items in sorted(names.items()) if items}
    baseline = json.loads(BASELINE.read_text())["flags"] if BASELINE.is_file() else {}
    if args.update_baseline:
        return write_baseline(totals, baseline)

    for root in sorted(baseline.keys() - names.keys()):
        print(f"notice: baseline flags entry {root} is stale; master tightening will remove it")
    for root, count in totals.items():
        print(f"flags: {root}: {count} argument declaration(s)")

    budgets = baseline
    if args.against:
        try:
            before, recorded = scan_ref(args.against)
        except ratchet_against.RefError as error:
            print(f"cannot measure {args.against}: {error}", file=sys.stderr)
            return 2
        for root in sorted(baseline.keys() & recorded.keys()):
            if baseline[root] > recorded[root]:
                print(f"::notice file={BASELINE.relative_to(REPO)}::baseline raised: "
                      f"creation {root}: {recorded[root]} -> {baseline[root]}")
        budgets = {root: len(items) for root, items in before.items()}
        if os.environ.get("RATCHET_ALLOW_BASELINE_RAISE") == "1":
            budgets.update(baseline)
    print_loose_grading_note(args.against)

    failed = False
    for root, count in totals.items():
        budget = budgets.get(root, 0)
        if count <= budget:
            continue
        failed = True
        detail = f"budget {budget} (+{count - budget})"
        if args.against:
            added = Counter(names[root]) - Counter(before.get(root, []))
            detail = (f"budget {budget} at {args.against} (+{count - budget}); "
                      f"new: {', '.join(sorted(added.elements())) or 'none named'}")
        print(f"::error file={root}::creation {root}: {count} argument declaration(s), {detail}")
    if failed:
        print("creation argument ratchet failed", file=sys.stderr)
        return 1
    comparison = f" against {args.against}" if args.against else ""
    print(f"ok{comparison}: {sum(totals.values())} argument declaration(s) across "
          f"{len(names)} creation(s)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
