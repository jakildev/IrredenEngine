#!/usr/bin/env python3
"""Compare the two runs of a fleet-positive-control.

A positive control runs one suite on two stages: the pre-fix ref and the
working tree. `fleet-positive-control` builds the stages, runs the suite and
reads each tally; this module answers the questions a tally cannot.

    scan        which paths does the ref run's output name that exist at the
                ref but were left off its stage?
    compare     which failing cases fail only at the ref?
    unrepeated  which of the working tree's failing cases did a repeat of that
                run not name again?

Case identity
-------------
bash: the text after `FAIL:`, with repeated names counted. python: the test id,
so every failing subtest of one method is one case and the count never exceeds
`Ran N`. Stage roots and the names `mktemp` gave out are masked, because they
differ between the two runs of an otherwise identical failure. Both are known
exactly. No other text is masked for looking temporary: a path that merely
resembles a temp path would lose its identity. A name that still varies is one
that a repeat of the same run does not print again. A case that fails on both
stages is not coverage even when the two failures differ in their reason.

A setUpClass or setUpModule that raises, and a module the loader could not
import, are not cases: they hide the tests behind them. `Ran N` leaves out the
tests behind a fixture, and counts a failed import as one. A tearDownClass or
tearDownModule that raises is not a case either, and hides nothing.

Either run can miss cases the other ran. When it is the working tree, a case
that failed at the ref may be one the tree never ran, such as a suite's
`setup || bad "fixture"`, which reports only on failure. The tally does not say
which, so that many cases come off the ref-only count.

The kinds are a partition: each case is in one, so they add up to every case
either run is known to hold. A fixture that raises on both runs hides a number
of tests neither tally gives, and counts as one case that could not run.
"""
import argparse
import os
import posixpath
import re
import sys
from collections import Counter
from pathlib import Path
from typing import NamedTuple

_STAGE = "\x00stage"
_TOKEN_RE = re.compile(r"""[^\s'"`:;,|<>()\[\]{}=*?#$&!]+""")
_BASH_FAIL_RE = re.compile(r"^\s*FAIL: (.+?)\s*$")
_UNITTEST_SEPARATOR = "=" * 70
_UNITTEST_HEADER_RE = re.compile(r"^(?:FAIL|ERROR|UNEXPECTED SUCCESS): (\S+) \(([^()]*)\)")
_SETUPS = ("setUpClass", "setUpModule")
_TEARDOWNS = ("tearDownClass", "tearDownModule")
_FAILED_IMPORT = "unittest.loader._FailedTest"


class CompareError(Exception):
    """The two runs cannot be compared, so there is no verdict to report."""


def read_output(path):
    return Path(path).read_text(encoding="utf-8", errors="replace")


def read_nul_list(path):
    raw = Path(path).read_bytes().decode("utf-8", errors="surrogateescape")
    return [entry for entry in raw.split("\0") if entry]


def read_masked(path):
    """The lines of `path`, longest first so `/private/var/x` is replaced
    before the `/var/x` inside it."""
    lines = read_output(path).splitlines()
    return sorted({line for line in lines if line}, key=len, reverse=True)


def unstaged_paths(text, roots, unstaged, stage, suite_dir):
    """Repo-relative paths `text` names that are in `unstaged` or, for a
    directory, hold only unstaged files. In order of first mention."""
    files = set(unstaged)
    dirs = {str(parent) for path in files for parent in Path(path).parents}
    dirs.discard(".")
    if os.sep == "\\":
        dirs = {path.replace("\\", "/") for path in dirs}
        text = text.replace("\\\\", "/").replace("\\", "/")
    for root in roots:
        text = text.replace(root, _STAGE)

    hits = []
    for token in _TOKEN_RE.findall(text):
        token = token.rstrip(".")
        under_stage = _STAGE in token
        if under_stage:
            candidates = [token.rsplit(_STAGE, 1)[1].lstrip("/")]
        elif token.startswith("/"):
            continue
        else:
            candidates = [token, posixpath.join(suite_dir, token)]
        for candidate in candidates:
            path = posixpath.normpath(candidate)
            # A bare word such as `docs` is prose far more often than a path.
            is_dir_name = under_stage or "/" in token
            named = path in files or (
                is_dir_name and path in dirs and not os.path.isdir(os.path.join(stage, path))
            )
            if named and path not in hits:
                hits.append(path)
    return hits


class Volatile(NamedTuple):
    """The text known to differ between one run and another of the same suite."""

    stage_roots: list
    made_names: list  # the last path component of each name `mktemp` gave out


def mask(name, volatile):
    for root in volatile.stage_roots:
        name = name.replace(root, "<stage>")
    for made in volatile.made_names:
        name = re.sub(rf"(?<![A-Za-z0-9]){re.escape(made)}(?![A-Za-z0-9])", "<tmp>", name)
    return name


def bash_failures(text, volatile):
    matches = (_BASH_FAIL_RE.match(line) for line in text.splitlines())
    return Counter(mask(match.group(1), volatile) for match in matches if match)


class Failures(NamedTuple):
    """What one run reported as failing."""

    cases: Counter
    setups: frozenset = frozenset()  # class or module whose setup raised
    modules: frozenset = frozenset()  # modules that failed to import
    teardowns: frozenset = frozenset()  # class or module whose teardown raised

    @property
    def hiders(self):
        return self.setups | self.modules


def unittest_failures(text, reported):
    """`reported` is how many failures the trailer counts. unittest prints its
    failure blocks last, so the final `reported` headers are the suite's own
    and any earlier one belongs to a nested run the suite echoed.
    """
    lines = text.splitlines()
    headers = []
    previous = ""
    for line in lines:
        match = _UNITTEST_HEADER_RE.match(line)
        # Unexpected successes are listed under one shared separator.
        if match and (previous == _UNITTEST_SEPARATOR or line.startswith("UNEXPECTED")):
            headers.append(match.groups())
        previous = line
    headers = headers[-reported:] if reported else []
    if len(headers) < reported:
        raise CompareError(f"{reported} failure(s) reported but only {len(headers)} named")

    cases, setups, modules, teardowns = set(), set(), set(), set()
    for name, qualifier in headers:
        if name in _SETUPS:
            setups.add(qualifier)
        elif name in _TEARDOWNS:
            teardowns.add(qualifier)
        elif qualifier.startswith(_FAILED_IMPORT):
            modules.add(name)
        else:
            cases.add(qualifier if qualifier.endswith(f".{name}") else f"{qualifier}.{name}")
    return Failures(Counter(cases), frozenset(setups), frozenset(modules), frozenset(teardowns))


def hidden_at_least(hiders, seen_elsewhere):
    """The fewest cases `hiders` can hide: one each, or every case behind it
    that the other run saw fail."""
    return sum(
        max(1, sum(case.startswith(f"{hider}.") for case in seen_elsewhere)) for hider in hiders
    )


def compare(kind, old_text, new_text, old_volatile, new_volatile, old_tally, new_tally):
    """Sort the suite's cases into kinds. Each tally is (total, failed, skipped)."""
    old_total, old_failed, skipped = old_tally
    new_total, new_failed, _ = new_tally
    if kind == "python":
        old = unittest_failures(old_text, old_failed)
        new = unittest_failures(new_text, new_failed)
    else:
        old = Failures(bash_failures(old_text, old_volatile))
        new = Failures(bash_failures(new_text, new_volatile))
    only = old.cases - new.cases
    only_count = sum(only.values())
    both = old.cases & new.cases
    if kind == "bash" and new_failed:
        for where, cases, failed in (
            ("at the ref", old.cases, old_failed),
            ("on the working tree", new.cases, new_failed),
        ):
            named = sum(cases.values())
            if named != failed:
                raise CompareError(
                    f"the tally counts {failed} failure(s) {where} but {named} "
                    "`FAIL: <name>` line(s) were printed"
                )
    elif kind == "bash":
        # Nothing to match against, so the tally is the authority and the
        # names are shown only when they account for it.
        if only_count != old_failed:
            only = Counter()
        only_count, both = old_failed, Counter()

    both_count = sum(both.values())
    hidden_from_both = len(old.hiders & new.hiders)
    ran_old = old_total - len(old.modules)
    # Cases the working tree accounts for: those it ran, and those neither run could.
    known_new = new_total - len(new.modules) + hidden_from_both
    suite_total = max(
        ran_old + hidden_at_least(old.hiders, new.cases - old.cases),
        known_new + hidden_at_least(new.hiders - old.hiders, only),
    )
    could_not_run = suite_total - ran_old
    tree_not_run = suite_total - known_new
    if tree_not_run:
        only_count, only = max(0, only_count - tree_not_run), Counter()
    passed = max(0, ran_old - only_count - both_count - tree_not_run - skipped)

    teardowns = old.teardowns - new.teardowns
    if teardowns and not (only_count or could_not_run or tree_not_run):
        raise CompareError(
            f"the teardown of {', '.join(sorted(teardowns))} raised only at the ref, "
            "and no case failed with it"
        )
    return {
        "only": only_count,
        "both": both_count,
        "could_not_run": could_not_run,
        "tree_not_run": tree_not_run,
        "skipped": skipped,
        "passed": passed,
        "only_names": sorted(only.elements()),
        "both_names": sorted(both.elements()),
        "tree_names": sorted((new.cases - old.cases).elements()),
    }


def _tally(text):
    total, failed, skipped = (int(part) for part in text.split(","))
    return total, failed, skipped


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    commands = parser.add_subparsers(dest="command", required=True)

    scan = commands.add_parser("scan", help="print each unstaged path the output names")
    scan.add_argument("--output", required=True)
    scan.add_argument("--roots", required=True)
    scan.add_argument("--unstaged", required=True, help="NUL-separated paths left off the stage")
    scan.add_argument("--stage", required=True)
    scan.add_argument("--suite-dir", required=True)

    comp = commands.add_parser("compare", help="print the count of each kind, then case names")
    comp.add_argument("--kind", required=True, choices=("bash", "python"))
    for side in ("old", "new"):
        comp.add_argument(f"--{side}-output", required=True)
        comp.add_argument(f"--{side}-roots", required=True)
        comp.add_argument(f"--{side}-made", required=True, help="names mktemp gave out")
        comp.add_argument(f"--{side}-tally", required=True, type=_tally, metavar="T,F,S")

    again = commands.add_parser("unrepeated", help="print each name a repeated run did not fail")
    again.add_argument("--names", required=True, help="masked bash case names, one per line")
    again.add_argument("--output", required=True)
    again.add_argument("--roots", required=True)
    again.add_argument("--made", required=True, help="names mktemp gave out")
    args = parser.parse_args(argv)

    if args.command == "scan":
        for path in unstaged_paths(
            read_output(args.output),
            read_masked(args.roots),
            read_nul_list(args.unstaged),
            args.stage,
            args.suite_dir,
        ):
            print(path)
        return 0

    if args.command == "unrepeated":
        volatile = Volatile(read_masked(args.roots), read_masked(args.made))
        repeated = bash_failures(read_output(args.output), volatile)
        for name in (Counter(read_output(args.names).splitlines()) - repeated).elements():
            print(name)
        return 0

    try:
        result = compare(
            args.kind,
            read_output(args.old_output),
            read_output(args.new_output),
            Volatile(read_masked(args.old_roots), read_masked(args.old_made)),
            Volatile(read_masked(args.new_roots), read_masked(args.new_made)),
            args.old_tally,
            args.new_tally,
        )
    except CompareError as error:
        print(error, file=sys.stderr)
        return 2
    kinds = ("only", "both", "could_not_run", "tree_not_run", "skipped", "passed")
    print(*(result[kind] for kind in kinds))
    for kind in ("only", "both", "tree"):
        for name in result[f"{kind}_names"]:
            print(f"{kind} {name}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
