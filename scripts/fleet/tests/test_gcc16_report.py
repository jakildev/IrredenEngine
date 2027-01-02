"""gcc16_report.py and gcc-16.yml: what GCC 16 does is reported and never red.

Hermetic: planted logs in a temporary directory, and the committed workflow
file's text."""
import contextlib
import io
import json
import re
import sys
import tempfile
import unittest
from pathlib import Path

REPO = Path(__file__).resolve().parents[3]
SUBJECT = REPO / "scripts/gcc16_report.py"
WORKFLOW = REPO / ".github/workflows/gcc-16.yml"
if not SUBJECT.is_file():
    print("SKIP: gcc16_report.py subject absent", file=sys.stderr)
    sys.exit(3)

sys.path.insert(0, str(REPO / "scripts"))
import gcc16_report as subject  # noqa: E402

ROOT = "/work/checkout"
IMAGE = "Status: Downloaded newer image for gcc:16\ng++ (GCC) 16.2.0\nCopyright (C) 2026\n"
BUILD_FAILED = f"""[ 10%] Building CXX object engine/CMakeFiles/a.dir/a.cpp.o
In file included from {ROOT}/engine/a.cpp:3:
{ROOT}/engine/a.hpp:12:5: error: 'uint8_t' does not name a type
   12 |     uint8_t m_kind;
make[2]: *** [engine/a.cpp.o] Error 1
{ROOT}/engine/b.cpp:9:1: error: a later error
"""
LINK_FAILED = """/usr/bin/ld: a.o: in function `f':
a.cpp:(.text+0x5): undefined reference to `g()'
"""
WARNINGS = f"""{ROOT}/engine/a.hpp:12:5: warning: unused parameter 'x' [-Wunused-parameter]
{ROOT}/engine/a.hpp:12:5: warning: unused parameter 'x' [-Wunused-parameter]
{ROOT}/engine/render/../a.hpp:12:5: warning: unused parameter 'x' [-Wunused-parameter]
{ROOT}/test/b.cpp:4:2: warning: unused parameter 'y' [-Wunused-parameter]
creations/demos/c.cpp:7:1: warning: no return statement [-Wreturn-type]
{ROOT}/tools/d.cpp:1:1: warning: #warning planted
{ROOT}/build/_deps/glm-src/glm.hpp:3:3: warning: vendored [-Wshadow]
/usr/include/string.h:3:3: warning: system [-Wshadow]
"""
TESTS_PASSED = "100% tests passed, 0 tests failed out of 40\n"
TESTS_FAILED = f""" 5/40 Test  #5: Gpu.Draws ......***Skipped   0.01 sec
 6/40 Test  #6: Gpu.Clears ......***Skipped   0.01 sec
 7/40 Test  #7: Math.Rounds ......***Failed    0.02 sec
Running main() from gtest_main.cc
[ RUN      ] Math.Rounds
{ROOT}/test/math/a_test.cpp:31: Failure
Value of: rounded
 8/40 Test  #8: Math.Crashes ......***Exception: SegFault  0.02 sec
95% tests passed, 2 tests failed out of 40
"""
LOGS = {"image": IMAGE, "dependencies": "Setting up cmake\n",
        "configure": "-- Build files have been written to: build\n",
        "build": "[100%] Built target IrredenEngineTest\n", "tests": TESTS_PASSED}
GREEN = dict.fromkeys(LOGS, "success")


def report(outcomes=(), **logs):
    """(exit code, parsed JSON, stdout, summary) of one run of the script."""
    with tempfile.TemporaryDirectory() as temp:
        directory = Path(temp)
        for step, text in {**LOGS, **logs}.items():
            if text is not None:
                (directory / f"{step}.log").write_text(text, encoding="utf-8")
        argv = ["--logs", temp, "--out", str(directory / "out.json"), "--root", ROOT,
                "--commit", "abc123", "--summary", str(directory / "summary.md")]
        for step, outcome in {**GREEN, **dict(outcomes)}.items():
            argv += ["--step", f"{step}={outcome}"]
        stdout = io.StringIO()
        with contextlib.redirect_stdout(stdout):
            code = subject.main(argv)
        return (code, json.loads((directory / "out.json").read_text(encoding="utf-8")),
                stdout.getvalue(), (directory / "summary.md").read_text(encoding="utf-8"))


def after(step):
    """Outcomes of a run that `step` stopped."""
    steps = list(LOGS)
    at = steps.index(step)
    return {step: "failure", **dict.fromkeys(steps[at + 1:], "skipped")}


class Report(unittest.TestCase):
    def check(self, line, outcomes=(), **logs):
        code, data, stdout, summary = report(outcomes, **logs)
        self.assertEqual(code, 0)
        self.assertEqual([row for row in stdout.splitlines() if row.startswith("GCC16 RESULT:")],
                         [f"GCC16 RESULT: {line}"])
        self.assertIn(line, summary)
        self.assertEqual("::warning" in stdout, "=fail" in line)
        return data, stdout, summary

    def test_a_green_run(self):
        data, _, summary = self.check(
            "toolchain=pass configure=pass build=pass tests=pass warnings=0")
        self.assertEqual((data["compiler"], data["commit"]), ("g++ (GCC) 16.2.0", "abc123"))
        self.assertEqual((data["tests_passed"], data["tests_failed"], data["tests_total"]),
                         (40, 0, 40))
        self.assertIsNone(data["first_failure"])
        self.assertNotIn("First failure", summary)

    def test_a_failed_build(self):
        data, stdout, summary = self.check(
            "toolchain=pass configure=pass build=fail tests=not-run warnings=0",
            after("build"), build=BUILD_FAILED, tests=None)
        self.assertEqual(data["first_failure"]["stage"], "build")
        first = f"{ROOT}/engine/a.hpp:12:5: error: 'uint8_t' does not name a type"
        self.assertTrue(data["first_failure"]["text"].startswith(first))
        self.assertIn(first, summary)
        annotation = next(row for row in stdout.splitlines() if row.startswith("::warning"))
        self.assertIn(f"%0A{first}%0A", annotation)

    def test_a_failed_link(self):
        data, *_ = self.check("toolchain=pass configure=pass build=fail tests=not-run warnings=0",
                              after("build"), build=LINK_FAILED, tests=None)
        self.assertIn("undefined reference to `g()'", data["first_failure"]["text"])

    def test_failed_tests(self):
        data, *_ = self.check("toolchain=pass configure=pass build=pass tests=fail warnings=0",
                              after("tests"), tests=TESTS_FAILED)
        self.assertEqual({key: value for key, value in data.items() if key.startswith("tests_")},
                         {"tests_passed": 36, "tests_failed": 2, "tests_skipped": 2,
                          "tests_total": 40})
        self.assertTrue(data["first_failure"]["text"].startswith(
            " 7/40 Test  #7: Math.Rounds ***Failed    0.02 sec\n"
            f"{ROOT}/test/math/a_test.cpp:31: Failure\nValue of: rounded\n"))

    def test_a_crashed_test_keeps_its_own_output(self):
        crash = (" 1/2 Test #1: A.B ......***Exception: SegFault  0.02 sec\n[ RUN      ] A.B\n"
                 " 2/2 Test #2: A.C ......***Failed  0.02 sec\nc.cpp:3: Failure\n"
                 "0% tests passed, 2 tests failed out of 2\n")
        data, *_ = self.check("toolchain=pass configure=pass build=pass tests=fail warnings=0",
                              after("tests"), tests=crash)
        self.assertTrue(data["first_failure"]["text"].startswith(
            " 1/2 Test #1: A.B ***Exception: SegFault  0.02 sec\n[ RUN      ] A.B\n"))

    def test_a_test_step_that_ran_nothing(self):
        self.check("toolchain=pass configure=pass build=pass tests=fail warnings=0",
                   tests="No tests were found!!!\n")

    def test_a_toolchain_that_did_not_arrive(self):
        for step, log in (("image", "Error response from daemon: toomanyrequests\n"),
                          ("dependencies", "E: Unable to locate package libx\n")):
            with self.subTest(step=step):
                absent = dict.fromkeys(list(LOGS)[list(LOGS).index(step) + 1:])
                data, *_ = self.check(
                    "toolchain=fail configure=not-run build=not-run tests=not-run warnings=0",
                    after(step), **{**absent, step: log})
                self.assertEqual(data["first_failure"]["text"], log.strip())

    def test_an_image_with_another_compiler(self):
        self.check("toolchain=fail configure=pass build=pass tests=pass warnings=0",
                   image="g++ (GCC) 15.2.0\n")

    def test_a_failed_configure(self):
        data, *_ = self.check(
            "toolchain=pass configure=fail build=not-run tests=not-run warnings=0",
            after("configure"), build=None, tests=None,
            configure="-- ok\nCMake Error at CMakeLists.txt:3 (find_package):\n  missing\n")
        self.assertEqual(data["first_failure"]["text"],
                         "CMake Error at CMakeLists.txt:3 (find_package):\n  missing")

    def test_a_failure_with_no_known_shape_or_no_log(self):
        for log, text in (("one\nkilled\n", "killed"), (None, "no log")):
            with self.subTest(log=log):
                data, *_ = self.check(
                    "toolchain=pass configure=pass build=fail tests=not-run warnings=0",
                    after("build"), build=log, tests=None)
                self.assertEqual(data["first_failure"]["text"], text)

    def test_a_cancelled_step_is_not_a_failure(self):
        self.check("toolchain=pass configure=pass build=not-run tests=not-run warnings=0",
                   {"build": "cancelled", "tests": "skipped"}, tests=None)

    def test_distinct_first_party_warnings(self):
        data, _, summary = self.check(
            "toolchain=pass configure=pass build=pass tests=pass warnings=4", build=WARNINGS)
        self.assertEqual(data["warnings_by_flag"],
                         {"-Wunused-parameter": 2, "-Wreturn-type": 1, "no flag": 1})
        self.assertIn("| `-Wunused-parameter` | 2 |", summary)

    def test_an_unknown_step_is_refused(self):
        with contextlib.redirect_stderr(io.StringIO()), self.assertRaises(SystemExit):
            subject.main(["--logs", ".", "--out", "x", "--step", "links=success"])


def workflow_errors(text):
    """How the workflow could turn red for something GCC 16 did."""
    steps = re.split(r"^      - (?=name: )", text.partition("\n    steps:\n")[2], flags=re.M)[1:]
    names = [step.partition("\n")[0].removeprefix("name: ") for step in steps]
    if names[:1] != ["Checkout"] or names.count("Report") != 1:
        return ["the steps do not run from Checkout to one Report"]
    at = names.index("Report")
    errors = [f"{name}: lacks continue-on-error: true"
              for index, (name, step) in enumerate(zip(names, steps))
              if index not in (0, at) and "\n        continue-on-error: true\n" not in step]
    if "\n        if: always()\n" not in steps[at]:
        errors.append("Report: does not always run")
    ids = re.findall(r"^        id: (\S+)$", "".join(steps[:at]), re.M)
    passed = re.findall(r'--step "(\w+)=\$\{\{ steps\.\1\.outcome \}\}"', steps[at])
    logs = re.findall(r'tee "\$LOGS/(\w+)\.log"', "".join(steps[:at]))
    if not tuple(ids) == tuple(passed) == tuple(logs) == subject.STEPS:
        errors.append("the step ids, logs and reported outcomes differ from the script's steps")
    if not re.search(r"^    shell: bash$", text, re.M):
        errors.append("without `shell: bash` a pipe into tee hides the command's failure")
    if "actions/cache" in text:
        errors.append("the job uses the Actions cache")
    return errors


class Workflow(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.text = WORKFLOW.read_text(encoding="utf-8")

    def test_no_step_before_the_report_can_fail_the_job(self):
        self.assertEqual(workflow_errors(self.text), [])

    def test_each_step_without_the_mark_is_named(self):
        mark = "        continue-on-error: true\n"
        names = ("Start the GCC 16 container", "Install system dependencies", "Configure",
                 "Build tests", "Run tests", "Upload the result")
        self.assertEqual(self.text.count(mark), len(names))
        for name in names:
            with self.subTest(name=name):
                head, at, rest = self.text.partition(f"      - name: {name}\n")
                self.assertEqual(workflow_errors(head + at + rest.replace(mark, "", 1)),
                                 [f"{name}: lacks continue-on-error: true"])

    def test_a_report_that_may_be_skipped_fails(self):
        head, at, rest = self.text.partition("      - name: Report\n")
        self.assertEqual(workflow_errors(head + at + rest.replace("        if: always()\n", "", 1)),
                         ["Report: does not always run"])

    def test_an_unreported_step_and_a_hidden_exit_code_fail(self):
        for old, new, finding in (
                ('--step "build=${{ steps.build.outcome }}"', "", "reported outcomes differ"),
                ("    shell: bash\n", "    shell: sh\n", "hides the command's failure")):
            with self.subTest(old=old):
                self.assertIn(old, self.text)
                errors = workflow_errors(self.text.replace(old, new))
                self.assertEqual(len(errors), 1)
                self.assertIn(finding, errors[0])


if __name__ == "__main__":
    unittest.main()
