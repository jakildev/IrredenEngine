#!/usr/bin/env python3
"""Compare the two runs of a fleet-positive-control.

A positive control runs one suite on two stages: the pre-fix ref and the
working tree. `fleet-positive-control` builds the stages, runs the suite and
reads each tally; this module answers the two questions a tally cannot.

    scan     which paths does the ref run's output name that exist at the ref
             but were left off its stage?
    compare  which failing cases fail only at the ref?
    import-abort
             did the ref run die importing a python suite?

Case identity
-------------
bash: the text after `FAIL:`, with repeated names counted. python: the test id,
so every failing subtest of one method is one case and the count never exceeds
`Ran N`. A case that fails on both stages is not coverage even when the two
failures differ in their reason.

Two things in a bash name are masked, because they differ between the runs of an
otherwise identical failure and are known exactly: the stage roots, and the
characters `mktemp` generated, in the absolute path of what it made. The rest of
that path stays, with the call's place among those that used the same template
there, so that two temp files keep two names. The same characters under another
directory or in a relative path stay too, and no text is masked for looking
temporary.

A bash name can still vary for a reason nothing here knows, so a failure only the
working tree has may be one the ref has under another name. The two runs are then
not comparable, and only a working tree whose every failure the ref shares gives
a count of ref-only cases.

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
_LAST_X_RUN_RE = re.compile(r"(.*?)(X+)([^X]*)")
_DEFAULT_PREFIX = "tmp."  # what `mktemp` without a template starts a name with
_DEFAULT_TEMPLATE = _DEFAULT_PREFIX + "X" * 10
_DRIVE_RE = re.compile(r"[A-Za-z]:/")
_ABSOLUTE_RE = re.compile(r"/|[A-Za-z]:[/\\]")
# Where a path can start in a case name: at a word, after opening punctuation or an
# option's `=`. Anywhere else, the text ahead of it can be part of the path.
_PATH_START = r"""(?<!\S)(?<!\\\s)(["'`(\[{<]*(?:-[\w-]*=["'`]?)?)"""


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


def import_abort(text, roots, suite):
    """The exception line of a python suite that died at module import on a
    missing module or name, stage roots masked; "" for any other run."""
    if re.search(r"^Ran \d+ tests? in ", text, re.MULTILINE):
        return ""
    _, found, last = text.rpartition("Traceback (most recent call last):\n")
    if not found:
        return ""
    lines = last.splitlines()
    # The outermost frame is the suite's own module body, and unittest was not
    # entered: the exception happened while the suite was being imported.
    frame = re.match(r'\s*File "(?:[^"]*[/\\])?([^"/\\]+)", line \d+, in <module>$',
                     lines[0] if lines else "")
    if not frame or frame.group(1) != suite or re.search(r"unittest[/\\]\w+\.py", last):
        return ""
    raised = next((line for line in lines if line and not line[0].isspace()), "")
    if not re.match(r"(?:ImportError|ModuleNotFoundError|AttributeError|NameError):", raised):
        return ""
    for root in roots:
        raised = raised.replace(root, "<stage>")
    return raised


def fixed_parts(made, args):
    """The text before and after the characters that `mktemp <args>` generated in
    `made`, or None when no argument accounts for the name."""
    suffixes = {"", *args, *(arg.partition("=")[2] for arg in args)}
    found = []
    for template in (*(arg.rpartition("/")[2] for arg in args), _DEFAULT_TEMPLATE):
        match = _LAST_X_RUN_RE.fullmatch(template)
        if not match:
            continue
        head, generated, tail = match.groups()
        rest = made[len(head) + len(generated) :]
        if made.startswith(head) and rest.startswith(tail) and rest[len(tail) :] in suffixes:
            found.append((head, rest))
    # BSD's `-t <prefix>` appends the generated characters to its argument.
    for prefix in (*args, _DEFAULT_PREFIX):
        if prefix and made.startswith(prefix):
            found.append((prefix, ""))
    return max(found, key=lambda parts: len("".join(parts)), default=None)


def spellings(given, places):
    """Every absolute spelling of the path `mktemp` gave out as `given`, where
    `places` are the spellings of the directory it is in. A relative `given` is not
    one: a case name does not say which directory it was printed from."""
    made = given.rpartition("/")[2]
    found = {f"{place.rstrip('/')}/{made}" for place in places if place}
    if _ABSOLUTE_RE.match(given):
        found.add(given)
    for path in list(found):
        if _DRIVE_RE.match(path):
            found |= {path.replace("/", "\\"), f"/{path[0].lower()}{path[2:]}"}
    return found


class Volatile:
    """The text known to differ between one run and another of the same suite:
    the stage roots, and each path in a `mktemp` record. A record line holds the
    path as given out, three spellings of its directory (empty when unknown) and
    the arguments that made it, tab-separated."""

    def __init__(self, stage_roots, record):
        self.stage_roots = stage_roots
        # (pattern, replacement) pairs, a directory ahead of what was made in it.
        self.made = []
        calls = []
        for line in record.splitlines():
            if line.count("\t") < 4:  # text such as the first lines of `mktemp --help`
                continue
            given, logical, physical, native, *args = line.split("\t")
            made = given.rpartition("/")[2]
            fixed = fixed_parts(made, args)
            if fixed:
                calls.append((given, made, (logical, physical, native), fixed))
        totals = Counter((places, fixed) for _, _, places, fixed in calls)
        seen = Counter()
        for given, made, places, fixed in calls:
            seen[places, fixed] += 1
            total = totals[places, fixed]
            place = f" {seen[places, fixed]} of {total}" if total > 1 else ""
            label = f"{fixed[0]}<tmp{place}>{fixed[1]}"
            masked = {self.mask(path) for path in spellings(given, places)}
            self.made += [
                (
                    re.compile(rf"{_PATH_START}{re.escape(path)}(?![A-Za-z0-9])"),
                    path.removesuffix(made) + label,
                )
                for path in masked
            ]

    def mask(self, name):
        for root in self.stage_roots:
            name = name.replace(root, "<stage>")
        for pattern, replacement in self.made:
            name = pattern.sub(lambda match, text=replacement: match.group(1) + text, name)
        return name


def bash_failures(text, volatile):
    matches = (_BASH_FAIL_RE.match(line) for line in text.splitlines())
    return Counter(volatile.mask(match.group(1)) for match in matches if match)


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
    tree_only = new.cases - old.cases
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
        if only and tree_only:
            raise CompareError(
                "each run has a failure the other lacks, and they may be one failure "
                "under two names:\n"
                + "\n".join(
                    f"  only {where}: {name}"
                    for where, cases in (("at the ref", only), ("on the working tree", tree_only))
                    for name in sorted(cases.elements())
                )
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

    abort = commands.add_parser(
        "import-abort", help="print the exception of a suite that died at import")
    abort.add_argument("--output", required=True)
    abort.add_argument("--roots", required=True)
    abort.add_argument("--suite", required=True, help="the suite's file name")

    comp = commands.add_parser("compare", help="print the count of each kind, then case names")
    comp.add_argument("--kind", required=True, choices=("bash", "python"))
    for side in ("old", "new"):
        comp.add_argument(f"--{side}-output", required=True)
        comp.add_argument(f"--{side}-roots", required=True)
        comp.add_argument(f"--{side}-made", required=True, help="record of mktemp calls")
        comp.add_argument(f"--{side}-tally", required=True, type=_tally, metavar="T,F,S")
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

    if args.command == "import-abort":
        raised = import_abort(
            read_output(args.output), read_masked(args.roots), args.suite)
        if raised:
            print(raised)
        return 0

    try:
        result = compare(
            args.kind,
            read_output(args.old_output),
            read_output(args.new_output),
            Volatile(read_masked(args.old_roots), read_output(args.old_made)),
            Volatile(read_masked(args.new_roots), read_output(args.new_made)),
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
