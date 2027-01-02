"""Tests for check_thread_safety.py: its failure reports, and planted lock errors.

The planted cases need Apple Clang. The ones that plant into the real recorder
also need a built tree with FFmpeg. Both skip elsewhere.
"""

import contextlib
import io
import json
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

SCRIPTS = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(SCRIPTS))

import check_thread_safety as subject  # noqa: E402

HEADER_DIR = subject.REPO / "engine/common/include"
DATABASE = subject.REPO / "build/compile_commands.json"
MIDI_OUT = "engine/audio/src/midi_out.cpp"
APPLE = "Apple clang version 99.0.0 (test)\n"

QUEUE = """\
#include <irreden/ir_thread_safety.hpp>
#include <condition_variable>
#include <mutex>
struct Queue {{
    std::mutex mutex;
    std::condition_variable cv;
    int count IR_GUARDED_BY(mutex) = 0;
    void body() {{
        auto ready = [this]() IR_REQUIRES(mutex) {{ return count > 0; }};
        {body}
    }}
}};
"""


class CheckoutCase(unittest.TestCase):
    """A scratch checkout that holds only the three guard-site sources."""

    def setUp(self):
        scratch = tempfile.TemporaryDirectory()
        self.addCleanup(scratch.cleanup)
        self.root = Path(scratch.name).resolve()
        self.database = self.root / "compile_commands.json"
        for source in subject.GUARD_SITES:
            self.write(source, "int unused;\n")
        self.write_database()

    def write(self, source, text):
        path = self.root / source
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(text, encoding="utf-8")

    def edit_entry(self, source, **changes):
        rows = json.loads(self.database.read_text(encoding="utf-8"))
        (row,) = [row for row in rows if row["file"] == str(self.root / source)]
        for key, change in changes.items():
            row[key] = change(row.get(key))
        self.database.write_text(json.dumps(rows), encoding="utf-8")

    def write_database(self, sources=subject.GUARD_SITES, ffmpeg=1):
        rows = [
            {
                "directory": str(self.root),
                "file": str(self.root / source),
                "command": f"/usr/bin/c++ -std=gnu++23 -DIR_VIDEO_HAS_FFMPEG={ffmpeg} "
                f"-I{HEADER_DIR} -MD -MF deps.d -o out.o -c {self.root / source}",
            }
            for source in sources
        ]
        self.database.write_text(json.dumps(rows), encoding="utf-8")

    def check(self):
        return subject.check(self.root, self.database)

    def assert_incomplete(self, pattern):
        with self.assertRaisesRegex(subject.Incomplete, pattern):
            self.check()


class DatabaseFailures(CheckoutCase):
    def test_missing_database(self):
        self.database.unlink()
        self.assert_incomplete("no compile database")

    def test_truncated_database(self):
        self.database.write_text('[{"directory": ', encoding="utf-8")
        self.assert_incomplete("cannot read the compile database")

    def test_database_of_the_wrong_shape(self):
        self.database.write_text("{}", encoding="utf-8")
        self.assert_incomplete("not a list")

    def test_entry_without_a_command(self):
        row = {"directory": str(self.root), "file": subject.RECORDER}
        self.database.write_text(json.dumps([row]), encoding="utf-8")
        self.assert_incomplete("entry 0: KeyError")

    def test_command_for_another_source(self):
        midi_in = "engine/audio/src/midi_in.cpp"
        self.write(midi_in, "")
        for compiled in (
            f"-c {self.root / midi_in}",
            f"-include {self.root / MIDI_OUT} -c {self.root / midi_in}",
            f"-c {self.root / MIDI_OUT} {self.root / midi_in}",
            f"-c -o {self.root / MIDI_OUT}",
            "@flags.rsp",
        ):
            with self.subTest(compiled=compiled):
                self.write_database()
                self.edit_entry(MIDI_OUT, command=lambda _, args=compiled: f"c++ {args}")
                self.assert_incomplete(r"entry 0: .*the command for \S*midi_out\.cpp compiles")

    def test_source_relative_to_the_working_directory(self):
        self.edit_entry(MIDI_OUT, command=lambda _: f"c++ -c {MIDI_OUT}")
        self.assertEqual(len(subject.load_entries(self.root, self.database)), 3)
        self.edit_entry(MIDI_OUT, directory=lambda _: str(self.root / "engine"))
        self.assert_incomplete("the command for")

    def test_argument_vector_that_is_not_a_list_of_strings(self):
        for arguments in (f"c++ -c {self.root / MIDI_OUT}", [], None, ["c++", 1]):
            with self.subTest(arguments=arguments):
                self.edit_entry(MIDI_OUT, arguments=lambda _, value=arguments: value)
                self.assert_incomplete("entry 0: ValueError")
        self.write_database()
        self.edit_entry(MIDI_OUT, command=lambda _: None)
        self.assert_incomplete("entry 0: ValueError")

    def test_entries_of_other_modules_are_ignored(self):
        self.write_database((*subject.GUARD_SITES, "engine/math/src/other.cpp"))
        entries = subject.load_entries(self.root, self.database)
        self.assertEqual({entry.source for entry in entries}, set(subject.GUARD_SITES))


class ToolchainFailures(CheckoutCase):
    def test_other_hosts(self):
        with patch.object(subject.sys, "platform", "linux"):
            self.assert_incomplete("unsupported toolchain: this check needs Apple Clang")

    def test_other_compiler(self):
        done = subprocess.CompletedProcess([], 0, "Homebrew clang version 22.1.1\n", "")
        with (
            patch.object(subject.sys, "platform", "darwin"),
            patch.object(subject.subprocess, "run", return_value=done),
        ):
            self.assert_incomplete("not Apple Clang")

    def test_absent_compiler(self):
        with (
            patch.object(subject.sys, "platform", "darwin"),
            patch.object(subject, "COMPILER", str(self.root / "absent")),
        ):
            self.assert_incomplete("no working Apple Clang")


class FakeCompiler(CheckoutCase):
    """The whole check over a compiler whose answers each test chooses."""

    def setUp(self):
        super().setUp()
        self.commands = []
        self.answers = {}
        self.probe = ":{}:9: warning: w [-Wthread-safety-analysis]"
        for patcher in (
            patch.object(subject.sys, "platform", "darwin"),
            patch.object(subject.subprocess, "run", side_effect=self.compile),
        ):
            patcher.start()
            self.addCleanup(patcher.stop)

    def compile(self, command, **_):
        if "--version" in command:
            return subprocess.CompletedProcess(command, 0, APPLE, "")
        self.commands.append(command)
        source = next(argument for argument in command if argument.endswith(".cpp"))
        if source.endswith("probe.cpp"):
            lines = [subject.PROBE_LINE]
            if "-DIR_VIDEO_HAS_FFMPEG=1" in command:
                lines.append(subject.FFMPEG_PROBE_LINE)
            text = "".join(f"{source}{self.probe.format(line)}\n" for line in lines)
            return subprocess.CompletedProcess(command, 0, "", text)
        name = str(Path(source).relative_to(self.root))
        status, stderr = self.answers.get(name, (0, ""))
        return subprocess.CompletedProcess(command, status, "", stderr)

    def test_clean_run_is_complete(self):
        report = self.check()
        self.assertEqual(report.problems, [])
        self.assertEqual(report.findings, [])
        self.assertEqual(report.files, sorted(subject.GUARD_SITES))

    def test_commands_write_nothing_and_keep_the_recorded_flags(self):
        self.check()
        for command in self.commands:
            for flag in ("-c", "-o", "-MD", "-MF", "deps.d", "out.o"):
                self.assertNotIn(flag, command)
            for flag in ("-std=gnu++23", "-DIR_VIDEO_HAS_FFMPEG=1", "-fsyntax-only"):
                self.assertIn(flag, command)

    def test_each_distinct_set_of_flags_is_probed_once(self):
        def probes():
            self.commands.clear()
            self.check()
            return len(self.commands) - len(subject.GUARD_SITES)

        self.assertEqual(probes(), 1)
        self.edit_entry(MIDI_OUT, command=lambda command: f"{command} -DOTHER")
        self.assertEqual(probes(), 2)

    def test_missing_guard_site(self):
        self.write_database(subject.GUARD_SITES[1:])
        self.assertEqual(
            self.check().problems, ["no compile entry for engine/audio/src/midi_out.cpp"]
        )

    def test_source_newer_than_the_database(self):
        self.write("engine/audio/src/added.cpp", "")
        self.write("engine/video/src/opengl/video_backend.cpp", "")
        self.assertEqual(self.check().problems, ["no compile entry for engine/audio/src/added.cpp"])

    def test_stub_build(self):
        self.write_database(ffmpeg=0)
        report = self.check()
        self.assertFalse(report.ffmpeg)
        self.assertEqual(len(report.problems), 1)
        self.assertIn("without FFmpeg", report.problems[0])

    def test_compile_error(self):
        self.answers[subject.RECORDER] = (1, "a.hpp:3:1: fatal error: 'x.h' file not found\n")
        (problem,) = self.check().problems
        self.assertIn("failed to compile (exit 1): a.hpp:3:1: fatal error", problem)

    def test_compiler_crash(self):
        self.answers[subject.RECORDER] = (-11, "")
        self.assertIn("(exit -11)", self.check().problems[0])

    def test_guard_the_analyzer_ignores(self):
        text = "a.hpp:3:1: warning: no capability [-Wthread-safety-attributes]\n"
        self.answers[subject.RECORDER] = (0, text)
        report = self.check()
        self.assertEqual(report.findings, [])
        self.assertIn("a guard has no effect", report.problems[0])

    def test_toolchain_that_misses_the_planted_write(self):
        self.probe = ":1:1: warning: w [-Wunused-variable]"
        self.assert_incomplete("unsupported analysis")

    def test_a_header_finding_counts_once_and_other_warnings_do_not(self):
        header = self.root / "engine/video/include/shared.hpp"
        text = (
            f"{header}:7:3: warning: reading x [-Wthread-safety-analysis]\n"
            f"{header}:8:3: warning: unused [-Wunused-variable]\n"
        )
        for source in subject.GUARD_SITES:
            self.answers[source] = (0, text)
        (finding,) = self.check().findings
        self.assertEqual((finding.path, finding.line), ("engine/video/include/shared.hpp", 7))

    def test_exit_codes(self):
        finding = "a.hpp:7:3: warning: reading x [-Wthread-safety-analysis]\n"
        for status, answer, expected in ((0, finding, 0), (1, finding, 2)):
            self.answers[subject.RECORDER] = (status, answer)
            out, err = io.StringIO(), io.StringIO()
            with (
                self.subTest(status=status),
                patch.object(subject, "REPO", self.root),
                contextlib.redirect_stdout(out),
                contextlib.redirect_stderr(err),
            ):
                self.assertEqual(subject.main(["--build-dir", str(self.root)]), expected)
                self.assertIn("1 unique finding(s)", out.getvalue())
                self.assertEqual("incomplete:" in err.getvalue(), expected == 2)


def apple_clang():
    try:
        return bool(subject.apple_clang_version())
    except subject.Incomplete:
        return False


@unittest.skipUnless(apple_clang(), "needs Apple Clang")
class PlantedInScratch(CheckoutCase):
    """The shipped annotations on a small queue, through the real compiler."""

    def assert_findings(self, count, body):
        self.write(subject.RECORDER, QUEUE.format(body=body))
        report = self.check()
        self.assertEqual(report.problems, [])
        self.assertEqual(len(report.findings), count, report.findings)

    def test_write_around_an_ordinary_lock(self):
        self.assert_findings(1, "count = 1; std::lock_guard<std::mutex> lock(mutex);")
        self.assert_findings(0, "std::lock_guard<std::mutex> lock(mutex); count = 1;")

    def test_write_around_a_unique_lock(self):
        self.assert_findings(1, "count = 1; IRThreadSafety::UniqueLock lock(mutex);")
        self.assert_findings(0, "IRThreadSafety::UniqueLock lock(mutex); count = 1;")

    def test_wait_predicate(self):
        self.assert_findings(1, "ready();")
        self.assert_findings(
            0, "IRThreadSafety::UniqueLock lock(mutex); ready(); cv.wait(lock, ready); count = 1;"
        )

    def test_predicate_without_its_requirement(self):
        wait = "cv.wait(lock, [this]() { return count > 0; });"
        self.assert_findings(1, f"IRThreadSafety::UniqueLock lock(mutex); {wait}")

    def test_unlock_and_relock(self):
        relock = "IRThreadSafety::UniqueLock lock(mutex); lock.unlock(); {} lock.lock(); {}"
        self.assert_findings(1, relock.format("count = 1;", ""))
        self.assert_findings(0, relock.format("", "count = 1;"))

    def test_flags_that_undo_the_ffmpeg_definition(self):
        for flags in (
            "-UIR_VIDEO_HAS_FFMPEG -DIR_VIDEO_HAS_FFMPEG=0",
            "-U IR_VIDEO_HAS_FFMPEG",
            "-Wp,-UIR_VIDEO_HAS_FFMPEG",
        ):
            with self.subTest(flags=flags):
                self.write_database()
                self.edit_entry(subject.RECORDER, command=lambda c, more=flags: f"{c} {more}")
                out, err = io.StringIO(), io.StringIO()
                with (
                    patch.object(subject, "REPO", self.root),
                    contextlib.redirect_stdout(out),
                    contextlib.redirect_stderr(err),
                ):
                    self.assertEqual(subject.main(["--build-dir", str(self.root)]), 2)
                self.assertIn("FFmpeg queue: NOT analyzed", out.getvalue())
                self.assertIn("without FFmpeg", err.getvalue())

    def test_flags_that_skip_the_analysis_of_one_source(self):
        for flags in ("-E", "-Xclang -Wno-thread-safety-analysis"):
            with self.subTest(flags=flags):
                self.write_database()
                self.edit_entry(MIDI_OUT, command=lambda c, more=flags: f"{c} {more}")
                self.assert_incomplete(f"unsupported analysis: .* with the flags of {MIDI_OUT}")

    def test_compile_error(self):
        self.write(subject.RECORDER, "#include <absent.hpp>\n")
        self.assertIn("'absent.hpp' file not found", self.check().problems[0])


@unittest.skipUnless(apple_clang() and DATABASE.exists(), "needs Apple Clang and a built tree")
class PlantedInTheRecorder(unittest.TestCase):
    """A stray write in the real encoder queue, through the documented check.

    The edited recorder is overlaid on the real one, so the checkout is untouched.
    Each plant shares a line with the lock, which leaves every other site in place.
    """

    LOCK = "IRThreadSafety::UniqueLock lock(state->queueMutex);"
    WRITE = "state->stopRequested = true;"

    def new_sites(self, baseline, planted):
        recorder = subject.REPO / subject.RECORDER
        text = recorder.read_text(encoding="utf-8")
        self.assertEqual(text.count(self.LOCK), 2)
        with tempfile.TemporaryDirectory() as scratch:
            edited = Path(scratch) / "recorder.cpp"
            edited.write_text(text.replace(self.LOCK, planted), encoding="utf-8")
            overlay = Path(scratch) / "overlay.json"
            file = {"type": "file", "name": str(recorder), "external-contents": str(edited)}
            overlay.write_text(
                json.dumps({"version": 0, "use-external-names": False, "roots": [file]}),
                encoding="utf-8",
            )
            report = subject.check(subject.REPO, DATABASE, ("-ivfsoverlay", str(overlay)))
        self.assertEqual(report.problems, [])
        self.assertLessEqual(set(baseline.findings), set(report.findings))
        return set(report.findings) - set(baseline.findings)

    def test_write_before_and_after_the_lock(self):
        baseline = subject.check(subject.REPO, DATABASE)
        if not baseline.ffmpeg:
            self.skipTest("this tree builds the recorder without FFmpeg")
        self.assertEqual(baseline.problems, [])

        unlocked = self.new_sites(baseline, f"{self.WRITE} {self.LOCK}")
        self.assertEqual({finding.path for finding in unlocked}, {subject.RECORDER})
        self.assertEqual(len(unlocked), 2)
        for finding in unlocked:
            self.assertIn("writing variable 'stopRequested'", finding.message)
        self.assertEqual(self.new_sites(baseline, f"{self.LOCK} {self.WRITE}"), set())


if __name__ == "__main__":
    unittest.main()
