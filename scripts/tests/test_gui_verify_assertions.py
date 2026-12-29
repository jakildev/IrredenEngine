"""Regression tests for GUI assertion coverage gates."""

from __future__ import annotations

import importlib.util
import io
import sys
import unittest
from contextlib import redirect_stdout
from pathlib import Path
from unittest.mock import patch

SCRIPTS_DIR = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(SCRIPTS_DIR))

import verify_common  # noqa: E402

_GUI_VERIFY_SPEC = importlib.util.spec_from_file_location(
    "gui_verify", SCRIPTS_DIR / "gui-verify.py"
)
if _GUI_VERIFY_SPEC is None or _GUI_VERIFY_SPEC.loader is None:
    raise RuntimeError("could not load gui-verify.py")
gui_verify = importlib.util.module_from_spec(_GUI_VERIFY_SPEC)
_GUI_VERIFY_SPEC.loader.exec_module(gui_verify)


def _assert_line(shot: int) -> str:
    return (
        f"GUI-ASSERT shot={shot} label=shot-{shot} kind=visible target=1 "
        f"name=probe-{shot} result=PASS actual=true\n"
    )


def _coverage_line(shot: int, assertion_count: int) -> str:
    return (
        f"GUI-ASSERT-COVERAGE shot={shot} label=shot-{shot} "
        f"assertions={assertion_count}\n"
    )


class ReportGuiAssertsTest(unittest.TestCase):
    def test_reports_announced_shot_with_no_assertions(self) -> None:
        output = (
            "GuiTest 1/3: first (zoom=4, cam=(0,0), yaw=0, inputs=0)\n"
            + _coverage_line(0, 1)
            + _assert_line(0)
            + "GuiTest 2/3: second (zoom=4, cam=(0,0), yaw=0, inputs=0)\n"
            + _coverage_line(1, 1)
            + _assert_line(1)
        )

        with redirect_stdout(io.StringIO()) as captured:
            assertions, hung, failures, missing = verify_common.report_gui_asserts(
                output, "[gui-verify] "
            )

        self.assertEqual(len(assertions), 2)
        self.assertFalse(hung)
        self.assertEqual(failures, [])
        self.assertEqual(missing, [2])
        self.assertIn("shots with zero GUI-ASSERT lines: 2", captured.getvalue())

    def test_complete_table_has_no_coverage_gap(self) -> None:
        output = "".join(
            f"GuiTest {shot + 1}/15: shot-{shot}\n"
            f"{_coverage_line(shot, 2)}{_assert_line(shot)}{_assert_line(shot)}"
            for shot in range(15)
        )

        with redirect_stdout(io.StringIO()) as captured:
            assertions, _, failures, missing = verify_common.report_gui_asserts(output)

        self.assertEqual(len(assertions), 30)
        self.assertEqual(failures, [])
        self.assertEqual(missing, [])
        self.assertIn("30/30 assertions passed", captured.getvalue())

    def test_assertion_free_editor_shots_are_covered(self) -> None:
        assertion_counts = {
            shot: 2 if shot < 7 else 1
            for shot in range(4, 15)
        }
        output = "".join(
            f"GuiTest {shot + 1}/17: editor-{shot}\n"
            + "".join(_assert_line(shot)
                      for _ in range(assertion_counts.get(shot, 0)))
            + _coverage_line(shot, assertion_counts.get(shot, 0))
            for shot in range(17)
        )

        assertions = verify_common.parse_gui_asserts(output)

        self.assertEqual(len(assertions), 14)
        self.assertEqual(
            verify_common.missing_gui_assert_shots(output, assertions), []
        )

    def test_truncated_table_reports_zero_based_missing_shot(self) -> None:
        output = "GuiTest 1/2: first\n" + _assert_line(0)

        assertions = verify_common.parse_gui_asserts(output)

        self.assertEqual(
            verify_common.missing_gui_assert_shots(output, assertions), [1]
        )


class GuiVerifyEmptyPolicyTest(unittest.TestCase):
    def run_main(self, *args: str, output: str = "") -> tuple[str, int | None]:
        argv = ["gui-verify.py", "IRShapeDebug", "--no-build", *args]
        with patch.object(sys, "argv", argv), \
                patch.object(verify_common, "display_preflight", return_value=None), \
                patch.object(verify_common, "run_capture", return_value=(0, output)), \
                redirect_stdout(io.StringIO()) as captured:
            try:
                gui_verify.main()
            except SystemExit as exc:
                return captured.getvalue(), exc.code
        return captured.getvalue(), None

    def test_zero_assertions_fail_by_default(self) -> None:
        output, exit_code = self.run_main()

        self.assertEqual(exit_code, 1)
        self.assertIn("no GUI-ASSERT lines found", output)
        self.assertIn("use --allow-no-assertions", output)

    def test_zero_assertions_can_be_explicitly_allowed(self) -> None:
        output, exit_code = self.run_main("--allow-no-assertions")

        self.assertIsNone(exit_code)
        self.assertIn("allowed by --allow-no-assertions", output)

    def test_opt_out_does_not_hide_an_announced_shot_gap(self) -> None:
        output, exit_code = self.run_main(
            "--allow-no-assertions",
            output="GuiTest 1/2: exits-before-assert\n",
        )

        self.assertEqual(exit_code, 1)
        self.assertIn("shots with zero GUI-ASSERT lines: 0, 1", output)


def _layout_shot(shot: int, total: int, findings: int) -> str:
    lines = [
        f"GuiTest {shot + 1}/{total}: shot-{shot}\n",
        _coverage_line(shot, 1),
        _assert_line(shot),
    ]
    lines += [
        f"[info] GUI-LAYOUT overlap {10 + i} {20 + i} 4 6 8 2 shot={shot} label=shot-{shot}\n"
        for i in range(findings)
    ]
    lines.append(f"[info] GUI-LAYOUT-SUMMARY {findings} shot={shot} label=shot-{shot}\n")
    return "".join(lines)


class GuiVerifyLayoutPolicyTest(unittest.TestCase):
    def run_main(self, *args: str, output: str) -> tuple[str, int | None]:
        argv = ["gui-verify.py", "IRVoxelEditor", "--no-build", *args]
        with patch.object(sys, "argv", argv), \
                patch.object(verify_common, "display_preflight", return_value=None), \
                patch.object(verify_common, "run_capture", return_value=(0, output)), \
                redirect_stdout(io.StringIO()) as captured:
            try:
                gui_verify.main()
            except SystemExit as exc:
                return captured.getvalue(), exc.code
        return captured.getvalue(), None

    def test_parses_findings_and_summaries(self) -> None:
        findings, summaries = verify_common.parse_gui_layout(
            _layout_shot(0, 2, 2) + _layout_shot(1, 2, 0))

        self.assertEqual(len(findings), 2)
        self.assertEqual(findings[0]["kind"], "overlap")
        self.assertEqual((findings[0]["a"], findings[0]["b"]), ("10", "20"))
        self.assertEqual(summaries, {0: 2, 1: 0})

    def test_a_nonzero_summary_fails_the_run(self) -> None:
        output, exit_code = self.run_main(
            "--", "--gui-layout-check", output=_layout_shot(0, 1, 2))

        self.assertEqual(exit_code, 1)
        self.assertIn("GUI-LAYOUT shot=0 label=shot-0 overlap 10 20", output)
        self.assertIn("use --allow-layout-findings", output)

    def test_allow_layout_findings_reports_without_failing(self) -> None:
        output, exit_code = self.run_main(
            "--allow-layout-findings", "--", "--gui-layout-check",
            output=_layout_shot(0, 1, 2))

        self.assertIsNone(exit_code)
        self.assertIn("2 layout finding(s) over 1 shot(s)", output)

    def test_clean_summaries_pass(self) -> None:
        output, exit_code = self.run_main(
            "--", "--gui-layout-check",
            output="".join(_layout_shot(shot, 3, 0) for shot in range(3)))

        self.assertIsNone(exit_code)
        self.assertIn("0 layout finding(s) over 3 shot(s)", output)

    def test_requested_check_with_no_summary_lines_fails(self) -> None:
        output, exit_code = self.run_main(
            "--", "--gui-layout-check",
            output=_coverage_line(0, 1) + _assert_line(0))

        self.assertEqual(exit_code, 1)
        self.assertIn("no GUI-LAYOUT-SUMMARY line was logged", output)

    def test_a_shot_missing_its_summary_fails(self) -> None:
        shots = [_layout_shot(shot, 3, 0) for shot in range(3)]
        shots[1] = shots[1].replace("GUI-LAYOUT-SUMMARY 0 shot=1", "")

        output, exit_code = self.run_main(
            "--", "--gui-layout-check", output="".join(shots))

        self.assertEqual(exit_code, 1)
        self.assertIn("shots with no GUI-LAYOUT-SUMMARY line: 1", output)

    def test_hand_off_child_shots_are_outside_the_audit(self) -> None:
        child = "".join(
            f"GuiTest {shot + 1}/3: child-{shot}\n" + _coverage_line(shot, 1) + _assert_line(shot)
            for shot in range(3))
        suspended = "IREngine.handOff: suspending for IRChild\n" + child
        audited = _layout_shot(0, 1, 0)
        resumed = suspended + "IREngine.handOff: resumed (ok)\n" + audited
        output, exit_code = self.run_main("--", "--gui-layout-check", output=resumed)

        self.assertIsNone(exit_code, output)
        self.assertIn("0 layout finding(s) over 1 shot(s)", output)

        _, exit_code = self.run_main("--", "--gui-layout-check", output=suspended + audited)
        self.assertEqual(exit_code, 1, "a hand-off that never resumes leaves no audited shot")

    def test_without_the_flag_layout_lines_are_ignored(self) -> None:
        output, exit_code = self.run_main(output=_layout_shot(0, 1, 2))

        self.assertIsNone(exit_code)
        self.assertNotIn("layout finding", output)


_CLIENT_LOG = "[2026-12-27 12:00:00.000] [ClientLog] [info] "
# A probe run that exited cleanly after perf.hud_inside_canvas.
_PROBE_PREFIX = "".join(
    f"{_CLIENT_LOG}GUI-ASSERT shot=0 label=help_probe kind=PREDICATE target=0 "
    f"name={name} result=PASS actual=ok\n"
    f"{_CLIENT_LOG}GUI-ASSERT-COVERAGE shot=0 label=help_probe assertions=1\n"
    for name in (
        "strip.starts_hidden",
        "help.starts_hidden",
        "strip.idle_is_title",
        "help.f1_opens_panel",
        "help.about_matches_manifest",
        "help.every_command_has_row",
        "help.code_lists_sources",
        "help.no_unnamed_bindings",
        "help.panel_inside_canvas",
        "help.backtick_closes_panel",
        "strip.hover_shows_help",
        "perf.f3_toggles_hud",
        "perf.hud_inside_canvas",
    )
)
_PROBE_COMPLETE = f"{_CLIENT_LOG}HELP-PROBE-COMPLETE\n"


class GuiVerifyHelpProbeTest(unittest.TestCase):
    def run_main(self, *args: str, output: str) -> tuple[str, int | None]:
        argv = ["gui-verify.py", "IRRandomVoxels", "--no-build", *args]
        with patch.object(sys, "argv", argv), \
                patch.object(verify_common, "display_preflight", return_value=None), \
                patch.object(verify_common, "run_capture", return_value=(0, output)), \
                redirect_stdout(io.StringIO()) as captured:
            try:
                gui_verify.main()
            except SystemExit as exc:
                return captured.getvalue(), exc.code
        return captured.getvalue(), None

    def test_a_probe_that_ends_early_fails(self) -> None:
        output, exit_code = self.run_main("--", "--help-probe", output=_PROBE_PREFIX)

        self.assertEqual(exit_code, 1)
        self.assertIn("13/13 assertions passed", output)
        self.assertIn("help probe ended before its last step", output)

    def test_a_completed_probe_without_settings_rows_passes(self) -> None:
        output, exit_code = self.run_main(
            "--", "--help-probe", output=_PROBE_PREFIX + _PROBE_COMPLETE)

        self.assertIsNone(exit_code, output)

    def test_the_marker_outside_its_own_client_record_is_not_completion(self) -> None:
        script_print = _PROBE_COMPLETE.replace("ClientLog", "ScriptLog")
        for name, output in {
            "assertion text": _PROBE_PREFIX.replace(
                "actual=ok", "actual=HELP-PROBE-COMPLETE", 1),
            "assertion text on its own line": _PROBE_PREFIX.replace(
                "actual=ok", "actual=ok\nHELP-PROBE-COMPLETE", 1),
            "script print": _PROBE_PREFIX + script_print,
        }.items():
            with self.subTest(name):
                printed, exit_code = self.run_main("--", "--help-probe", output=output)

                self.assertEqual(exit_code, 1)
                self.assertIn("help probe ended before its last step", printed)

    def test_completion_does_not_hide_a_failed_assertion(self) -> None:
        failed = _PROBE_PREFIX.replace("result=PASS", "result=FAIL", 1)

        _, exit_code = self.run_main("--", "--help-probe", output=failed + _PROBE_COMPLETE)

        self.assertEqual(exit_code, 1)

    def test_allowing_no_assertions_does_not_allow_an_early_end(self) -> None:
        output, exit_code = self.run_main(
            "--allow-no-assertions", "--", "--help-probe", output="")

        self.assertEqual(exit_code, 1)
        self.assertIn("help probe ended before its last step", output)


if __name__ == "__main__":
    unittest.main()
