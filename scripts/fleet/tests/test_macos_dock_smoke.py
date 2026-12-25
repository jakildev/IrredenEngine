#!/usr/bin/env python3
"""LaunchServices event parsing for scripts/macos_dock_smoke.py, from fixture logs."""

import sys
import unittest
from pathlib import Path

TESTS_DIR = Path(__file__).resolve().parent
sys.path.insert(0, str(TESTS_DIR.parents[1]))

import macos_dock_smoke as smoke  # noqa: E402

EXECUTABLE = "/Users/<account>/IrredenEngine/build/creations/demos/shape_debug/IRShapeDebug"


CLEAN_RUN = (
    f"ir-run: {EXECUTABLE} --window-mode hidden --exit-after-frames 200 (timeout: 120s)\n"
    "ir-run: RESULT=CLEAN exe=IRShapeDebug exit=0\n"
)


def fixture_log(fixture: str) -> str:
    return (TESTS_DIR / "fixtures" / fixture).read_text()


def events_from(fixture: str) -> list:
    return smoke.launch_events(fixture_log(fixture), EXECUTABLE)


class ForegroundFixture(unittest.TestCase):
    def setUp(self):
        self.events = events_from("macos_dock_foreground.log")

    def test_foreground_announcement_is_reported_by_event(self):
        self.assertEqual(smoke.foreground_events(self.events), ["kLSNotifyApplicationTypeChanged"])

    def test_type_history_shows_the_promotion_and_demotion(self):
        self.assertEqual(
            smoke.type_history(self.events), ["BackgroundOnly", "Foreground", "UIElement"]
        )


class AccessoryFixture(unittest.TestCase):
    def setUp(self):
        self.events = events_from("macos_dock_accessory.log")

    def test_no_foreground_despite_other_applications_announcing_it(self):
        self.assertEqual(smoke.foreground_events(self.events), [])

    def test_type_history_holds_only_the_launched_process(self):
        self.assertEqual(smoke.type_history(self.events), ["BackgroundOnly", "UIElement"])


class Grade(unittest.TestCase):
    def grade(self, log: str, run_output: str = CLEAN_RUN) -> int:
        status, _verdict = smoke.grade("IRShapeDebug", run_output, log)
        return status

    def test_foreground_fails(self):
        self.assertEqual(self.grade(fixture_log("macos_dock_foreground.log")), 1)

    def test_accessory_only_passes(self):
        self.assertEqual(self.grade(fixture_log("macos_dock_accessory.log")), 0)

    def test_foreground_fails_even_when_the_run_does_not_exit_cleanly(self):
        log = fixture_log("macos_dock_foreground.log")
        unclean = CLEAN_RUN.replace("RESULT=CLEAN", "RESULT=CRASH")
        self.assertEqual(self.grade(log, unclean), 1)

    def test_unclean_run_is_ungraded(self):
        log = fixture_log("macos_dock_accessory.log")
        unclean = CLEAN_RUN.replace("RESULT=CLEAN", "RESULT=ALIVE-TIMEOUT")
        self.assertEqual(self.grade(log, unclean), 2)

    def test_stream_cut_before_exit_is_ungraded(self):
        log = fixture_log("macos_dock_accessory.log")
        cut = log.split("Notification: kLSNotifyApplicationDeath")[0]
        self.assertEqual(self.grade(cut), 2)

    def test_stream_without_the_process_is_ungraded(self):
        self.assertEqual(self.grade(""), 2)


class LaunchLine(unittest.TestCase):
    def test_path_comes_from_the_launch_line(self):
        output = (
            "ir-run: running debug tree /Users/<account>/IrredenEngine/build\n"
            f"ir-run: {EXECUTABLE} --window-mode hidden --exit-after-frames 200 (timeout: 120s)\n"
        )
        self.assertEqual(smoke.launched_executable(output, "IRShapeDebug"), EXECUTABLE)

    def test_no_launch_line(self):
        self.assertIsNone(smoke.launched_executable("ir-run: nothing", "IRShapeDebug"))


if __name__ == "__main__":
    unittest.main()
