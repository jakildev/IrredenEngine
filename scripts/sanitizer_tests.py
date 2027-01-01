#!/usr/bin/env python3
"""Run the unit tests of the sanitizer build, leaving out its known failures.

Build first: `fleet-build --sanitize --target IrredenEngineTest`.

The gating pass runs every registered test except the ones named in
cmake/sanitizer_test_baseline.txt. It fails when a test fails, when the number
of tests run is not registered minus listed, or when a canary case did not run:
a skipped canary means the sanitizers are not in the build. The listed tests run
in a second pass that never fails the run and names each entry that passes.
"""

from __future__ import annotations

import argparse
import json
import os
import platform
import re
import subprocess
import sys
import tempfile
import xml.etree.ElementTree as ET
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
BASELINE = ROOT / "cmake" / "sanitizer_test_baseline.txt"
PRESETS = {"Linux": "linux-sanitize-tests", "Darwin": "macos-sanitize-tests"}
CANARIES = (
    "SanitizerCanaryDeathTest.AddressSanitizerReportsHeapOverread",
    "SanitizerCanaryDeathTest.UndefinedBehaviorSanitizerReportsSignedOverflow",
)


class RunError(RuntimeError):
    pass


def read_baseline(path: Path) -> list[str]:
    lines = (line.strip() for line in path.read_text(encoding="utf-8").splitlines())
    return [line for line in lines if line and not line.startswith("#")]


def exact_names(names: list[str]) -> str:
    """A CTest regular expression that matches these whole names only."""
    quoted = (re.sub(r"([][.*+?^$()|\\-])", r"\\\1", name) for name in names)
    return f"^({'|'.join(quoted)})$"


def registered_tests(ctest: list[str], run) -> set[str]:
    listing = run([*ctest, "--show-only=json-v1"], stdout=subprocess.PIPE, text=True, cwd=ROOT)
    if listing.returncode:
        raise RunError("ctest could not list the tests; build IrredenEngineTest first")
    return {test["name"] for test in json.loads(listing.stdout)["tests"]}


def run_pass(ctest: list[str], selection: list[str], jobs: int, run) -> tuple[int, dict[str, str]]:
    """(exit code, {test name: JUnit status}) of one ctest run."""
    with tempfile.TemporaryDirectory() as temp:
        report = Path(temp) / "junit.xml"
        command = [*ctest, *selection, "--parallel", str(jobs), "--output-junit", str(report)]
        code = run(command, cwd=ROOT).returncode
        if not report.is_file():
            raise RunError("ctest wrote no report")
        cases = ET.parse(report).getroot().iter("testcase")
        return code, {case.get("name"): case.get("status") for case in cases}


def main(argv=None, run=subprocess.run, system=None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--jobs", type=int, default=os.cpu_count() or 1)
    parser.add_argument("--baseline", type=Path, default=BASELINE)
    args = parser.parse_args(argv)
    preset = PRESETS.get(system or platform.system())
    if preset is None:
        print("sanitizer-tests: no sanitizer build on this host", file=sys.stderr)
        return 2
    ctest = ["ctest", "--preset", preset]
    try:
        registered = registered_tests(ctest, run)
        listed = [name for name in read_baseline(args.baseline) if name in registered]
        selection = ["--exclude-regex", exact_names(listed)] if listed else []
        code, results = run_pass(ctest, selection, args.jobs, run)
        known = {}
        if listed:
            known = run_pass(ctest, ["--tests-regex", exact_names(listed)], args.jobs, run)[1]
    except RunError as error:
        print(f"sanitizer-tests: {error}", file=sys.stderr)
        return 2

    for name in listed:
        if known.get(name) == "run":
            print(f"sanitizer-tests: notice: {name} passed; remove it from "
                  f"{args.baseline.name} if the cause in its comment is fixed")
    failed = sorted(name for name, status in results.items() if status == "fail")
    passed = sum(status == "run" for status in results.values())
    errors = [f"failed: {name}" for name in failed]
    if code and not failed:
        errors.append(f"ctest exited {code}")
    if len(results) != len(registered) - len(listed):
        errors.append(f"ran {len(results)} of {len(registered) - len(listed)} expected tests")
    errors += [
        f"canary did not pass: {name}"
        for name in CANARIES
        if results.get(name) != "run" and name not in failed
    ]
    for error in errors:
        print(f"sanitizer-tests: {error}", file=sys.stderr)
    print(
        f"SANITIZER RESULT: registered={len(registered)} listed={len(listed)} passed={passed} "
        f"skipped={len(results) - passed - len(failed)} failed={len(failed)}"
    )
    return 1 if errors else 0


if __name__ == "__main__":
    sys.exit(main())
