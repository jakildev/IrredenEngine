#!/usr/bin/env python3
"""Choose the fleet suites a pull request's diff reaches.

    fleet_test_selection.py select --merge REV
    fleet_test_selection.py select --changes FILE
    fleet_test_selection.py arm    --root CLONE --state FILE
    fleet_test_selection.py reads  --root CLONE --state FILE --suite NAME

`select` prints `ALL: <reason>`, or one suite filename per line. It reads the
diff of a merge commit against its first parent, or `git diff --name-status
--no-renames` output from a file (`-` for stdin). `--no-renames` matters: a
rename then reads as one added and one deleted file.

For a file the detector in `fleet-tests.yml` covers, the chosen set holds

  - every suite whose source names the file, the relation check F1 of
    `fleet_test_subjects.py` derives. A helper beside the suites stands for
    every suite that names the helper;
  - every suite `tests/suite_reads.txt` declares as a reader of the file or of
    a tree holding it. F1 cannot see a file the tool under test opens, nor a
    directory scan;
  - the two suites that check the coverage registry, always.

The answer is ALL when that set could be too small: a file under a tree the
suites reach in ways no list describes (`RUN_EVERYTHING_TREES`), a covered file
added or deleted, one git reads by itself, one with no reader on record, or one
matched only by a tree nobody is declared to scan.

`arm` and `reads` hold the declared reads to what the suites do. `arm` sets the
access time of every covered file in a scratch clone back a day; `reads`, run
after a suite, names each file whose access time moved although `select` would
not have picked that suite for it, then sets the times back. A read through a
git object (`git show`, `git archive`) leaves no access time, so a suite that
only reads that way is declared by hand. Access times are changed in the clone
given as --root and nowhere else.

Exit status: 0 answered, or no undeclared read; 4 undeclared reads, one per
line on stdout; 2 a required input is missing or the filesystem does not record
reads. Any other status is a crash. Only 0 and 4 are answers.
"""
from __future__ import annotations

import argparse
import json
import os
import re
import shutil
import subprocess
import sys
from pathlib import Path

import fleet_test_subjects as subjects
from fleet_test_subjects import SetupError

READS_FILE = "scripts/fleet/tests/suite_reads.txt"
RUN_EVERYTHING_TREES = ("scripts/fleet/", ".claude/", ".codex/", ".github/workflows/")
# Git opens these on its own, so no access time says which suite read one.
GIT_READ_FILES = frozenset({".gitignore", ".gitattributes"})
REGISTRY_SUITES = frozenset(
    {"test_fleet_tests_workflow_paths.sh", "test_fleet_test_subjects.py"}
)
_DAY_NS = 86400 * 10**9
EXIT_UNDECLARED = 4


def is_suite(name):
    return name.startswith("test_") and name.endswith((".sh", ".py"))


def in_run_everything_tree(path):
    return path.startswith(RUN_EVERYTHING_TREES)


def is_tree(entry):
    return not subjects._PATH_RUN_RE.fullmatch(entry)


def read_declared(root, suites):
    """[(path or glob, suite)] from `suite_reads.txt`, each suite discovered."""
    rows = []
    for number, line in enumerate(subjects.read_required(root, READS_FILE).splitlines(), 1):
        line = line.split("#", 1)[0].strip()
        if not line:
            continue
        fields = line.split()
        if len(fields) != 2:
            raise SetupError(f"{READS_FILE}:{number}: expected `<path> <suite>`, got {line!r}")
        if fields[1] not in suites:
            raise SetupError(f"{READS_FILE}:{number}: {fields[1]} is not a fleet suite")
        if fields[0] in subjects._CATCH_ALL_ENTRIES:
            raise SetupError(f"{READS_FILE}:{number}: {fields[0]} would vouch for every file")
        rows.append((fields[0], fields[1]))
    return rows


def expand_helpers(names, sources):
    """`names` with each helper replaced by the suites that name it, directly or
    through another helper."""
    suites, pending, seen = set(), list(names), set()
    while pending:
        name = pending.pop()
        if name in seen:
            continue
        seen.add(name)
        if is_suite(name):
            suites.add(name)
            continue
        mention = re.compile(rf"\b{re.escape(Path(name).stem)}\b")
        pending.extend(other for other, text in sources.items() if mention.search(text))
    return suites


class Selection:
    """Which suites each covered file of the tree at `root` reaches."""

    def __init__(self, root):
        self.root = Path(root)
        self.tracked = subjects.tracked_paths(self.root)
        workflow = subjects.read_required(self.root, subjects._FLEET_TESTS_WORKFLOW)
        self.detector = subjects.filter_paths(workflow)
        if not self.detector:
            raise SetupError("fleet-tests.yml declares no `covered` list")
        sources = {
            path.name: path.read_text(encoding="utf-8", errors="replace")
            for path in subjects.suite_sources(self.root)
        }
        self.detector_files = {e for e in self.detector if not is_tree(e)}
        self.detector_trees = [e for e in self.detector if is_tree(e)]
        self.suites = {name for name in sources if is_suite(name)}
        self.declared = read_declared(self.root, self.suites)
        self.named = {
            path: expand_helpers(names, sources)
            for path, names in subjects.discover_literal_subjects(self.root, self.tracked).items()
        }

    def covering_entries(self, path):
        entries = [e for e in self.detector_trees if subjects.filter_entry_matches(e, path)]
        return entries + [path] if path in self.detector_files else entries

    def suites_for(self, path):
        """(suites, None) for one covered, modified file, or (None, why every
        suite has to run)."""
        if in_run_everything_tree(path):
            return None, f"{path} is under a tree every suite may reach"
        if os.path.basename(path) in GIT_READ_FILES:
            return None, f"{path} is read by git itself, so its readers are not recorded"
        rows = [r for r in self.declared if subjects.filter_entry_matches(r[0], path)]
        named = self.named.get(path, set())
        if all(is_tree(entry) for entry in self.covering_entries(path)):
            if not any(is_tree(entry) for entry, _ in rows):
                return None, f"{path} is covered only by a tree with no declared readers"
        elif not named and not rows:
            return None, f"{path} has no reader on record"
        return named | {suite for _, suite in rows} | REGISTRY_SUITES, None

    def select(self, changes):
        """(sorted suites, None) or (None, reason) for [(status, path)]."""
        for _, path in changes:
            if in_run_everything_tree(path):
                return self.suites_for(path)
        covered = [(status, path) for status, path in changes if self.covering_entries(path)]
        if not covered:
            return None, "no changed file is covered by the detector"
        chosen = set()
        for status, path in covered:
            if status != "M":
                return None, f"{path} is not a plain modification (status {status})"
            suites, reason = self.suites_for(path)
            if reason:
                return None, reason
            chosen |= suites
        return sorted(chosen), None

    def readers_by_file(self):
        """{covered file outside the run-everything trees: suites `select` picks
        for it}, leaving out the files that already make it answer ALL."""
        readers = {}
        for path in sorted(self.tracked):
            if in_run_everything_tree(path) or not self.covering_entries(path):
                continue
            if (self.root / path).is_symlink() or not (self.root / path).is_file():
                continue
            suites, reason = self.suites_for(path)
            if reason is None:
                readers[path] = sorted(suites)
        return readers


# ----------------------------------------------------------------------
# Changed files
# ----------------------------------------------------------------------
def git(root, *args):
    try:
        return subprocess.run(
            ["git", "-C", str(root), *args], check=True, capture_output=True, text=True
        ).stdout
    except (OSError, subprocess.CalledProcessError) as exc:
        detail = (getattr(exc, "stderr", None) or str(exc)).strip()
        raise SetupError(f"git {' '.join(args)}: {detail}") from exc


def merge_changes(root, rev):
    """[(status, path)] between a merge commit and its first parent."""
    parents = git(root, "rev-list", "--parents", "-n", "1", rev).split()[1:]
    if len(parents) != 2:
        raise SetupError(f"{rev} has {len(parents)} parent(s); a merge commit has two")
    fields = git(root, "diff", "--name-status", "--no-renames", "-z", parents[0], rev).split("\0")
    return list(zip(fields[0:-1:2], fields[1:-1:2]))


def listed_changes(text):
    """[(status, path)] from `git diff --name-status --no-renames` output."""
    changes = []
    for line in text.splitlines():
        if not line.strip():
            continue
        status, tab, path = line.partition("\t")
        if not tab or "\t" in path:
            raise SetupError(f"not `git diff --name-status --no-renames` output: {line!r}")
        changes.append((status, path))
    return changes


# ----------------------------------------------------------------------
# Recorded reads
# ----------------------------------------------------------------------
def set_back(path):
    """Put `path`'s access time a day before its modification time, where the
    next read moves it on a `relatime` mount as well. Returns that time."""
    mtime = os.stat(path).st_mtime_ns
    os.utime(path, ns=(mtime - _DAY_NS, mtime))
    return os.stat(path).st_atime_ns


def moved(root, armed):
    """Files read since `set_back`. A deleted file reads as unread."""
    found = []
    for path, atime in armed.items():
        try:
            if os.stat(root / path).st_atime_ns != atime:
                found.append(path)
        except FileNotFoundError:
            continue
    return found


def drop_bytecode(root, paths):
    """Remove cached bytecode beside `paths`: importing from it opens no source."""
    for directory in {os.path.dirname(p) for p in paths if p.endswith(".py")}:
        shutil.rmtree(root / directory / "__pycache__", ignore_errors=True)


def arm(root, state_path):
    root = Path(root)
    readers = Selection(root).readers_by_file()
    if not readers:
        raise SetupError("no covered file to watch")
    git(root, "config", "core.trustctime", "false")
    git(root, "config", "core.checkStat", "minimal")
    # Git re-reads a file whose modification time is not older than the index.
    for path in readers:
        stat = os.stat(root / path)
        os.utime(root / path, ns=(stat.st_atime_ns, stat.st_mtime_ns - _DAY_NS))
    git(root, "status", "--porcelain")
    armed = {path: set_back(root / path) for path in readers}

    git(root, "status", "--porcelain")
    disturbed = moved(root, armed)
    if disturbed:
        raise SetupError(f"`git status` alone moved the access time of {disturbed[0]}")
    probe = next(iter(armed))
    (root / probe).read_bytes()
    if moved(root, armed) != [probe]:
        raise SetupError(
            f"reading {probe} did not move its access time; this filesystem does not record reads"
        )
    armed[probe] = set_back(root / probe)
    Path(state_path).write_text(json.dumps({"armed": armed, "readers": readers}), encoding="utf-8")


def undeclared_reads(root, state_path, suite):
    root = Path(root)
    try:
        state = json.loads(Path(state_path).read_text(encoding="utf-8"))
    except (OSError, ValueError) as exc:
        raise SetupError(f"cannot read {state_path}: {exc}") from exc
    armed = state["armed"]
    read = moved(root, armed)
    for path in read:
        armed[path] = set_back(root / path)
    drop_bytecode(root, armed)
    if read:
        Path(state_path).write_text(json.dumps(state), encoding="utf-8")
    return sorted(path for path in read if suite not in state["readers"][path])


def build_parser():
    parser = argparse.ArgumentParser(
        description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter
    )
    commands = parser.add_subparsers(dest="command", required=True)
    select = commands.add_parser("select", help="print ALL or the suites a diff reaches")
    select.add_argument("--root", default=str(subjects._REPO_ROOT))
    source = select.add_mutually_exclusive_group(required=True)
    source.add_argument("--merge", metavar="REV")
    source.add_argument("--changes", metavar="FILE")
    for name, text in (("arm", "set covered files' access times back"),
                       ("reads", "print one suite's undeclared reads")):
        command = commands.add_parser(name, help=text)
        command.add_argument("--root", required=True)
        command.add_argument("--state", required=True)
        if name == "reads":
            command.add_argument("--suite", required=True)
    return parser


def main(argv):
    args = build_parser().parse_args(argv)
    try:
        if args.command == "arm":
            arm(args.root, args.state)
            return 0
        if args.command == "reads":
            found = undeclared_reads(args.root, args.state, args.suite)
            for path in found:
                print(path)
            return EXIT_UNDECLARED if found else 0
        if args.merge:
            changes = merge_changes(args.root, args.merge)
        elif args.changes == "-":
            changes = listed_changes(sys.stdin.read())
        else:
            changes = listed_changes(Path(args.changes).read_text(encoding="utf-8"))
        suites, reason = Selection(args.root).select(changes)
        if reason:
            # A changed path may hold a newline, and CI prints this line.
            print("ALL: " + "".join(c if c.isprintable() else "?" for c in reason))
        else:
            print("\n".join(suites))
        return 0
    except (OSError, SetupError) as exc:
        print(f"fleet_test_selection: {exc}", file=sys.stderr)
        return 2


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
