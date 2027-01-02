#!/usr/bin/env python3
"""Report what one GCC 16 run of gcc-16.yml did, and exit 0 whatever it was.

Reads each step's outcome and its log. Prints one line:

    GCC16 RESULT: toolchain=<v> configure=<v> build=<v> tests=<v> warnings=<n>

where <v> is `pass`, `fail` or `not-run`, and writes the same facts with the
details to a JSON file and, when asked, a job summary. Any `fail` also prints a
`::warning` annotation. A non-zero exit means this script is broken, never that
GCC 16 failed.
"""

from __future__ import annotations

import argparse
import json
import os
import re
import sys
from collections import Counter
from pathlib import Path

# Each reported field, and the workflow steps it covers. A step `<id>` writes
# its output to `<id>.log`.
STAGES = {
    "toolchain": ("image", "dependencies"),
    "configure": ("configure",),
    "build": ("build",),
    "tests": ("tests",),
}
STEPS = tuple(step for steps in STAGES.values() for step in steps)
FIRST_PARTY = ("engine/", "creations/", "test/", "tools/")
EXCERPT_LINES = 6

VERSION = re.compile(r"^g\+\+ \(GCC\) 16\..*$", re.M)
WARNING = re.compile(
    r"^(?P<path>[^\s:][^:\n]*):(?P<line>\d+):(?P<column>\d+): warning: "
    r".*?(?:\[(?P<flag>-W[^\]\s]+)\])?$",
    re.M,
)
TEST_SKIPPED = re.compile(r"^.*\*\*\*Skipped\b", re.M)
TEST_TOTALS = re.compile(r"^\d+% tests passed, (\d+) tests? failed out of (\d+)", re.M)
DIAGNOSTIC = {
    "toolchain": re.compile(r"^(?:E: |Error|docker: ).*$", re.M),
    "configure": re.compile(r"^CMake Error.*$", re.M),
    "build": re.compile(
        r"^.*(?:\berror: |undefined reference to |multiple definition of ).*$", re.M),
    "tests": re.compile(r"^.*\*\*\*(?:Failed|Exception|Timeout|Not Run).*$", re.M),
}


def read_log(logs: Path, step: str) -> str:
    path = logs / f"{step}.log"
    return path.read_text(encoding="utf-8", errors="replace") if path.is_file() else ""


def verdict(outcomes: list[str]) -> str:
    """A cancelled step finished nothing, so it reads `not-run`, not `fail`."""
    if "failure" in outcomes:
        return "fail"
    return "pass" if all(outcome == "success" for outcome in outcomes) else "not-run"


def failed_test(lines: list[str]) -> list[str]:
    """A failed test's ctest line without its dots, then its first failed
    assertion, or its whole output when googletest printed none."""
    head = re.sub(r" \.{3,}", " ", lines[0])
    for index, line in enumerate(lines[1:], start=1):
        if "***" in line:
            break
        if line.endswith(": Failure"):
            return [head, *lines[index:]]
    return [head, *lines[1:]]


def first_diagnostic(stage: str, text: str) -> str:
    """The first line that names the failure and the few after it, or the log's
    last line when no line has a known shape."""
    match = DIAGNOSTIC[stage].search(text)
    if match:
        lines = text[match.start():].splitlines()
        if stage == "tests":
            lines = failed_test(lines)
        return "\n".join(lines[:EXCERPT_LINES]).rstrip()
    lines = text.rstrip().splitlines()
    return lines[-1] if lines else "no log"


def first_party_warnings(text: str, root: Path) -> Counter[str]:
    """Distinct warning positions per flag. A header's warning repeats in every
    file that includes it and counts once."""
    seen = set()
    for match in WARNING.finditer(text):
        path = os.path.relpath(os.path.join(root, match["path"]), root).replace(os.sep, "/")
        if path.startswith(FIRST_PARTY):
            seen.add((path, match["line"], match["column"], match["flag"] or "no flag"))
    return Counter(flag for *_, flag in seen)


def build_report(outcomes: dict[str, str], logs: Path, root: Path, commit: str) -> dict:
    text = {step: read_log(logs, step) for step in STEPS}
    stages = {stage: verdict([outcomes.get(step, "") for step in steps])
              for stage, steps in STAGES.items()}
    failure = None

    version = VERSION.search(text["image"])
    if stages["toolchain"] == "pass" and not version:
        stages["toolchain"] = "fail"
        failure = {"stage": "toolchain", "text": "the container printed no GCC 16 version line"}

    totals = TEST_TOTALS.search(text["tests"])
    failed, total = map(int, totals.groups()) if totals else (0, 0)
    skipped = len(TEST_SKIPPED.findall(text["tests"]))  # ctest counts these as passed
    if stages["tests"] == "pass" and not total:
        stages["tests"] = "fail"
        failure = failure or {"stage": "tests", "text": "ctest reported no test"}

    if failure is None:
        for stage, value in stages.items():
            if value == "fail":
                log = "\n".join(text[step] for step in STAGES[stage])
                failure = {"stage": stage, "text": first_diagnostic(stage, log)}
                break

    flags = first_party_warnings(text["build"], root)
    return {
        "commit": commit,
        "compiler": version.group(0).strip() if version else None,
        **stages,
        "tests_passed": total - failed - skipped,
        "tests_failed": failed,
        "tests_skipped": skipped,
        "tests_total": total,
        "warnings": sum(flags.values()),
        "warnings_by_flag": dict(sorted(flags.items(), key=lambda item: (-item[1], item[0]))),
        "first_failure": failure,
    }


def result_line(report: dict) -> str:
    stages = " ".join(f"{stage}={report[stage]}" for stage in STAGES)
    return f"GCC16 RESULT: {stages} warnings={report['warnings']}"


def annotation(report: dict) -> str:
    """One workflow command, its text escaped so a diagnostic cannot end it."""
    message = f"{result_line(report)}\n{report['first_failure']['text']}"
    for raw, escaped in (("%", "%25"), ("\r", "%0D"), ("\n", "%0A")):
        message = message.replace(raw, escaped)
    return f"::warning title=GCC 16::{message}"


def summary(report: dict) -> str:
    lines = [
        "## GCC 16 build (information, not a gate)",
        "",
        f"`{result_line(report)}`",
        "",
        "| Fact | Reading |",
        "|---|---|",
        f"| Compiler | {report['compiler'] or 'unknown'} |",
        f"| Commit | {report['commit']} |",
        f"| Tests | {report['tests_passed']} passed, {report['tests_failed']} failed, "
        f"{report['tests_skipped']} skipped, {report['tests_total']} total |",
        f"| First-party warnings | {report['warnings']} |",
    ]
    lines += [f"| `{flag}` | {count} |" for flag, count in report["warnings_by_flag"].items()]
    if report["first_failure"]:
        lines += ["", f"First failure, in {report['first_failure']['stage']}:", "", "~~~~text",
                  report["first_failure"]["text"], "~~~~"]
    return "\n".join(lines) + "\n"


def parse_step(value: str) -> tuple[str, str]:
    step, separator, outcome = value.partition("=")
    if not separator or step not in STEPS:
        raise argparse.ArgumentTypeError(f"expected <step>=<outcome> with a step of {STEPS}")
    return step, outcome


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(
        description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--logs", type=Path, required=True, help="directory of <step>.log files")
    parser.add_argument("--out", type=Path, required=True, help="JSON file to write")
    parser.add_argument("--step", type=parse_step, action="append", default=[],
                        metavar="ID=OUTCOME", help="one step's GitHub outcome; repeatable")
    parser.add_argument("--root", type=Path, default=Path.cwd(),
                        help="checkout the log paths belong to")
    parser.add_argument("--commit", default="unknown")
    parser.add_argument("--summary", type=Path, help="file to append the job summary to")
    args = parser.parse_args(argv)

    report = build_report(dict(args.step), args.logs, args.root, args.commit)
    args.out.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    if args.summary:
        with args.summary.open("a", encoding="utf-8") as stream:
            stream.write(summary(report))
    print(result_line(report))
    if report["first_failure"]:
        print(annotation(report))
    return 0


if __name__ == "__main__":
    sys.exit(main())
