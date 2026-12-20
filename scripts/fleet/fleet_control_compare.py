#!/usr/bin/env python3
"""Compare the two runs of a fleet-positive-control.

A positive control runs one suite on two stages: the pre-fix ref and the
working tree. `fleet-positive-control` builds the stages, runs the suite and
reads each tally; this module answers the two questions a tally cannot.

    scan     which paths does the ref run's output name that exist at the ref
             but were left off its stage?
    compare  which failing cases fail only at the ref?

Case identity
-------------
bash: the text after `FAIL:`, with repeated names counted. python: the test id,
so every failing subtest of one method is one case and the count never exceeds
`Ran N`. Stage roots and temp names are masked, because they differ between the
two runs of an otherwise identical failure. A case that fails on both stages is
not coverage even when the two failures differ in their reason.

A class or module fixture that raises, and a module the loader could not
import, are not cases: the tests behind them never ran.

A total that differs between the runs means one of them ran fewer cases. When
it is the working tree, a case that failed at the ref may be one the tree never
ran, such as a suite's `setup || bad "fixture"`, which reports only on failure.
The tally does not say which, so that many cases come off the ref-only count.
"""
import argparse
import os
import posixpath
import re
import sys
import tempfile
from collections import Counter
from pathlib import Path

_STAGE = "\x00stage"
_TOKEN_RE = re.compile(r"""[^\s'"`:;,|<>()\[\]{}=*?#$&!]+""")
_BASH_FAIL_RE = re.compile(r"^\s*FAIL: (.+?)\s*$")
_UNITTEST_SEPARATOR = "=" * 70
_UNITTEST_HEADER_RE = re.compile(r"^(?:FAIL|ERROR|UNEXPECTED SUCCESS): (\S+) \(([^()]*)\)")
_FIXTURES = ("setUpClass", "setUpModule", "tearDownClass", "tearDownModule")
_FAILED_IMPORT = "unittest.loader._FailedTest"
# mktemp's and tempfile's random names, for a suite that pins its own temp root.
_RANDOM_NAME_RES = (
    (re.compile(r"/tmp\.[A-Za-z0-9]{10}"), "/<tmp>"),
    (re.compile(r"/tmp[a-z0-9_]{8}(?![A-Za-z0-9_])"), "/<tmp>"),
)


class CompareError(Exception):
    """The two runs cannot be compared, so there is no verdict to report."""


def read_output(path):
    return Path(path).read_text(encoding="utf-8", errors="replace")


def read_nul_list(path):
    raw = Path(path).read_bytes().decode("utf-8", errors="surrogateescape")
    return [entry for entry in raw.split("\0") if entry]


def read_roots(path):
    """Every spelling of a stage root, longest first so `/private/var/x` is
    replaced before the `/var/x` inside it."""
    lines = Path(path).read_text(encoding="utf-8").splitlines()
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


def mask(name, roots):
    for root in roots:
        name = name.replace(root, "<stage>")
    temp_roots = {tempfile.gettempdir(), os.path.realpath(tempfile.gettempdir())}
    for root in sorted(temp_roots, key=len, reverse=True):
        name = re.sub(re.escape(root) + r"/+[^/\s]+", "/<tmp>", name)
    for pattern, replacement in _RANDOM_NAME_RES:
        name = pattern.sub(replacement, name)
    return name


def bash_failures(text, roots):
    matches = (_BASH_FAIL_RE.match(line) for line in text.splitlines())
    return Counter(mask(match.group(1), roots) for match in matches if match)


def unittest_failures(text, reported):
    """(failing cases, fixtures that raised, modules that failed to import).

    `reported` is how many failures the trailer counts. unittest prints its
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

    cases, fixtures, modules = set(), set(), set()
    for name, qualifier in headers:
        if name in _FIXTURES:
            fixtures.add((name, qualifier))
        elif qualifier.startswith(_FAILED_IMPORT):
            modules.add(name)
        else:
            cases.add(qualifier if qualifier.endswith(f".{name}") else f"{qualifier}.{name}")
    return Counter(cases), fixtures, modules


def not_run(total, other_total, fixtures, modules):
    """Cases one run is missing: the other ran more, or a fixture or import failed."""
    return max(max(0, other_total - total) + len(modules), len(fixtures))


def compare(kind, old_text, new_text, old_roots, new_roots, old_tally, new_tally):
    """Sort the ref run's cases into kinds. Each tally is (total, failed, skipped)."""
    old_total, old_failed, skipped = old_tally
    new_total, new_failed, _ = new_tally
    fixtures = modules = new_fixtures = new_modules = frozenset()
    if kind == "python":
        old_cases, fixtures, modules = unittest_failures(old_text, old_failed)
        new_cases, new_fixtures, new_modules = unittest_failures(new_text, new_failed)
        only = old_cases - new_cases
        only_count = sum(only.values())
        both = old_cases & new_cases
    else:
        old_cases = bash_failures(old_text, old_roots)
        new_cases = bash_failures(new_text, new_roots)
        if new_failed:
            for where, cases, failed in (
                ("at the ref", old_cases, old_failed),
                ("on the working tree", new_cases, new_failed),
            ):
                named = sum(cases.values())
                if named != failed:
                    raise CompareError(
                        f"the tally counts {failed} failure(s) {where} but {named} "
                        "`FAIL: <name>` line(s) were printed"
                    )
            only = old_cases - new_cases
            only_count = sum(only.values())
            both = old_cases & new_cases
        else:
            # Nothing to match against, so the tally is the authority and the
            # names are shown only when they account for it.
            only = old_cases if sum(old_cases.values()) == old_failed else Counter()
            only_count, both = old_failed, Counter()

    both_count = sum(both.values())
    could_not_run = not_run(old_total, new_total, fixtures, modules)
    tree_not_run = not_run(new_total, old_total, new_fixtures, new_modules)
    if tree_not_run:
        only_count, only = max(0, only_count - tree_not_run), Counter()
    passed = max(
        0, old_total - only_count - both_count - tree_not_run - len(modules) - skipped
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
        comp.add_argument(f"--{side}-tally", required=True, type=_tally, metavar="T,F,S")
    args = parser.parse_args(argv)

    if args.command == "scan":
        for path in unstaged_paths(
            read_output(args.output),
            read_roots(args.roots),
            read_nul_list(args.unstaged),
            args.stage,
            args.suite_dir,
        ):
            print(path)
        return 0

    try:
        result = compare(
            args.kind,
            read_output(args.old_output),
            read_output(args.new_output),
            read_roots(args.old_roots),
            read_roots(args.new_roots),
            args.old_tally,
            args.new_tally,
        )
    except CompareError as error:
        print(error, file=sys.stderr)
        return 2
    kinds = ("only", "both", "could_not_run", "tree_not_run", "skipped", "passed")
    print(*(result[kind] for kind in kinds))
    for kind in ("only", "both"):
        for name in result[f"{kind}_names"]:
            print(f"{kind} {name}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
