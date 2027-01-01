"""sanitizer_tests.py: what fails the sanitizer run, and what it only reports.

Hermetic: a stub stands in for ctest. It applies the selection it is given to a
planted test table and writes the report ctest would write.
"""

import contextlib
import io
import json
import re
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from xml.sax.saxutils import quoteattr

REPO = Path(__file__).resolve().parents[3]
SUBJECT = REPO / "scripts/sanitizer_tests.py"
if not SUBJECT.is_file():
    print("SKIP: sanitizer_tests.py subject absent", file=sys.stderr)
    sys.exit(3)

sys.path.insert(0, str(REPO / "scripts"))
import sanitizer_tests as subject  # noqa: E402

PASSING = {**dict.fromkeys(subject.CANARIES, "run"), "Math.Rounds": "run", "Gpu.Draws": "notrun"}


class Ctest:
    def __init__(self, tests, dropped=(), listing_code=0, report=True):
        self.tests, self.dropped = tests, dropped
        self.listing_code, self.report = listing_code, report
        self.passes = []

    def __call__(self, command, **_):
        if "--show-only=json-v1" in command:
            listing = json.dumps({"tests": [{"name": name} for name in self.tests]})
            return subprocess.CompletedProcess(command, self.listing_code, stdout=listing)
        chosen = {name: status for name, status in self.tests.items() if name not in self.dropped}
        for flag, wanted in (("--exclude-regex", False), ("--tests-regex", True)):
            if flag in command:
                pattern = command[command.index(flag) + 1]
                chosen = {name: status for name, status in chosen.items()
                          if bool(re.search(pattern, name)) == wanted}
        self.passes.append((command, chosen))
        if self.report:
            rows = "".join(f"<testcase name={quoteattr(name)} status={quoteattr(status)}/>"
                           for name, status in chosen.items())
            report = Path(command[command.index("--output-junit") + 1])
            report.write_text(f"<testsuite>{rows}</testsuite>", encoding="utf-8")
        return subprocess.CompletedProcess(command, 8 if "fail" in chosen.values() else 0)


def outcome(ctest, baseline="", system="Linux"):
    """(exit code, stdout and stderr) of one run."""
    with tempfile.TemporaryDirectory() as temp:
        path = Path(temp) / "baseline.txt"
        path.write_text(baseline, encoding="utf-8")
        text = io.StringIO()
        with contextlib.redirect_stdout(text), contextlib.redirect_stderr(text):
            code = subject.main(["--baseline", str(path), "--jobs", "2"], run=ctest, system=system)
        return code, text.getvalue()


class SanitizerRun(unittest.TestCase):
    def test_a_clean_run_passes_and_counts(self):
        code, text = outcome(Ctest(PASSING))
        self.assertEqual(code, 0, text)
        self.assertIn("registered=4 listed=0 passed=3 skipped=1 failed=0", text)

    def test_a_failed_case_is_named(self):
        code, text = outcome(Ctest({**PASSING, "Ecs.Moves": "fail"}))
        self.assertEqual(code, 1)
        self.assertIn("failed: Ecs.Moves", text)

    def test_a_listed_failure_leaves_the_gating_pass_and_runs_apart(self):
        ctest = Ctest({**PASSING, "Ecs.Moves": "fail"})
        code, text = outcome(ctest, "# heap-use-after-free\nEcs.Moves\n")
        self.assertEqual(code, 0, text)
        self.assertIn("registered=5 listed=1 passed=3 skipped=1 failed=0", text)
        self.assertEqual([set(chosen) for _, chosen in ctest.passes], [set(PASSING), {"Ecs.Moves"}])
        self.assertNotIn("notice", text)

    def test_a_listed_case_that_passes_is_a_notice(self):
        code, text = outcome(Ctest(PASSING), "Math.Rounds\n")
        self.assertEqual(code, 0, text)
        self.assertIn("notice: Math.Rounds passes", text)

    def test_a_listed_name_matches_only_itself(self):
        tests = {**PASSING, "Grid/Cell.Maps/0": "fail", "Grid/Cell.Maps/01": "run",
                 "Grid/CellxMaps/0": "run"}
        ctest = Ctest(tests)
        code, text = outcome(ctest, "Grid/Cell.Maps/0\n")
        self.assertEqual(code, 0, text)
        self.assertEqual(set(ctest.passes[1][1]), {"Grid/Cell.Maps/0"})

    def test_a_case_this_platform_lacks_is_ignored(self):
        code, text = outcome(Ctest(PASSING), "MetalOnly.Case\n")
        self.assertEqual(code, 0, text)
        self.assertIn("listed=0", text)

    def test_a_skipped_canary_fails(self):
        for canary in subject.CANARIES:
            with self.subTest(canary=canary):
                code, text = outcome(Ctest({**PASSING, canary: "notrun"}))
                self.assertEqual(code, 1)
                self.assertIn(f"canary did not pass: {canary}", text)

    def test_a_listed_canary_fails(self):
        code, text = outcome(Ctest(PASSING), f"{subject.CANARIES[0]}\n")
        self.assertEqual(code, 1)
        self.assertIn(f"canary did not pass: {subject.CANARIES[0]}", text)

    def test_a_case_missing_from_the_report_fails(self):
        code, text = outcome(Ctest(PASSING, dropped=("Math.Rounds",)))
        self.assertEqual(code, 1)
        self.assertIn("ran 3 of 4 expected tests", text)

    def test_an_unusable_ctest_is_not_a_pass(self):
        self.assertEqual(outcome(Ctest(PASSING, listing_code=1))[0], 2)
        self.assertEqual(outcome(Ctest(PASSING, report=False))[0], 2)

    def test_each_host_uses_its_preset(self):
        for system, preset in (
            ("Linux", "linux-sanitize-tests"),
            ("Darwin", "macos-sanitize-tests"),
        ):
            ctest = Ctest(PASSING)
            outcome(ctest, system=system)
            self.assertIn(preset, ctest.passes[0][0])
        self.assertEqual(outcome(Ctest(PASSING), system="Windows")[0], 2)

    def test_the_committed_presets_exist(self):
        presets = json.loads((REPO / "CMakePresets.json").read_text(encoding="utf-8"))
        for kind in ("buildPresets", "testPresets"):
            self.assertLessEqual(set(subject.PRESETS.values()),
                                 {preset["name"] for preset in presets[kind]})


if __name__ == "__main__":
    unittest.main()
