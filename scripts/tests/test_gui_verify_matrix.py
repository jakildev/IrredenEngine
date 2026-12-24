"""Hermetic tests for gui-verify session matrices."""

from __future__ import annotations

import importlib.util
import json
import re
import sys
import tempfile
import unittest
from contextlib import redirect_stdout
from io import StringIO
from pathlib import Path
from types import SimpleNamespace
from unittest.mock import patch

SCRIPTS_DIR = Path(__file__).resolve().parents[1]
ROOT = SCRIPTS_DIR.parent
sys.path.insert(0, str(SCRIPTS_DIR))

_GUI_VERIFY_SPEC = importlib.util.spec_from_file_location(
    "gui_verify_matrix", SCRIPTS_DIR / "gui-verify.py"
)
if _GUI_VERIFY_SPEC is None or _GUI_VERIFY_SPEC.loader is None:
    raise RuntimeError("could not load gui-verify.py")
gui_verify = importlib.util.module_from_spec(_GUI_VERIFY_SPEC)
_GUI_VERIFY_SPEC.loader.exec_module(gui_verify)

MATRIX_PATH = ROOT / "creations/editors/voxel_editor/test/session_matrix.json"
SESSIONS_PATH = ROOT / "creations/editors/voxel_editor/sessions.hpp"


def _assertion(
    actual: str,
    *,
    shot: str = "0",
    kind: str = "visible",
    name: str = "probe",
) -> str:
    return (
        f"GUI-ASSERT shot={shot} label=matrix kind={kind} target=1 "
        f"name={name} result=PASS actual={actual}\n"
    )


def _output(actual: str, result: str = "CLEAN", **assertion_fields: str) -> str:
    return _assertion(actual, **assertion_fields) + f"ir-run: RESULT={result}\n"


class GuiVerifyMatrixTest(unittest.TestCase):
    def test_one_changed_assertion_line_fails_comparison(self) -> None:
        expected = gui_verify.assertion_record("probe", 0, _output("first"))
        with tempfile.TemporaryDirectory() as directory:
            record = Path(directory) / "probe.json"
            record.write_bytes(expected)
            args = SimpleNamespace(
                record=None,
                compare=Path(directory),
                timeout=5,
                target="IRVoxelEditor",
                warmup_frames=1,
            )

            with patch.object(
                gui_verify.verify_common,
                "run_capture",
                return_value=(0, _output("second")),
            ), redirect_stdout(StringIO()) as captured, self.assertRaises(SystemExit) as exit:
                gui_verify.run_matrix(args, [{"id": "probe", "args": []}])

            self.assertEqual(exit.exception.code, 1)
            self.assertIn("different: probe", captured.getvalue())

    def test_watchdog_result_differs_from_clean_run(self) -> None:
        expected = gui_verify.assertion_record("probe", 0, _output("same"))
        with tempfile.TemporaryDirectory() as directory:
            (Path(directory) / "probe.json").write_bytes(expected)
            args = SimpleNamespace(
                record=None,
                compare=Path(directory),
                timeout=5,
                target="IRVoxelEditor",
                warmup_frames=1,
            )

            with patch.object(
                gui_verify.verify_common,
                "run_capture",
                return_value=(0, _output("same", "ALIVE-TIMEOUT")),
            ), redirect_stdout(StringIO()) as captured, self.assertRaises(SystemExit) as exit:
                gui_verify.run_matrix(args, [{"id": "probe", "args": []}])

            self.assertEqual(exit.exception.code, 1)
            self.assertIn("different: probe", captured.getvalue())

    def test_environment_failures_stop_the_matrix(self) -> None:
        args = SimpleNamespace(
            record=Path("unused"),
            compare=None,
            timeout=5,
            target="IRVoxelEditor",
            warmup_frames=1,
        )
        for result in ("LOCK-FAILED", "HOST-CLOSED", None):
            output = _assertion("same")
            if result is not None:
                output += f"ir-run: RESULT={result}\n"
            with self.subTest(result=result), tempfile.TemporaryDirectory() as directory:
                args.record = Path(directory)
                with patch.object(
                    gui_verify.verify_common,
                    "run_capture",
                    return_value=(0, output),
                ), redirect_stdout(StringIO()) as captured, self.assertRaises(SystemExit) as exit:
                    gui_verify.run_matrix(args, [{"id": "probe", "args": []}])

                self.assertEqual(exit.exception.code, gui_verify.verify_common.EXIT_ENV_FAIL)
                self.assertIn("matrix probe: ENV-FAIL", captured.getvalue())

    def test_assertion_identity_fields_are_compared(self) -> None:
        expected = gui_verify.assertion_record("probe", 0, _output("same"))

        for field, changed in (
            ("name", "renamed"),
            ("kind", "enabled"),
            ("shot", "1"),
        ):
            with self.subTest(field=field):
                actual = gui_verify.assertion_record(
                    "probe", 0, _output("same", **{field: changed})
                )
                self.assertNotEqual(actual, expected)

    def test_matrix_covers_every_named_session(self) -> None:
        runs = gui_verify.load_matrix(MATRIX_PATH)
        covered = {
            row["args"][row["args"].index("--gui-session") + 1]
            for row in runs
            if "--gui-session" in row["args"]
        }
        names = set(
            re.findall(r'NamedId\{"([a-z0-9_]+)",\s*Id::', SESSIONS_PATH.read_text())
        )
        names.remove("none")

        self.assertEqual(covered, names)
        self.assertEqual(len(runs), 62)

    def test_ordered_pairs_share_preferences(self) -> None:
        runs = gui_verify.load_matrix(MATRIX_PATH)
        by_id = {row["id"]: row for row in runs}

        for run_id in ("workspace_restore", "actions_restart"):
            predecessor = by_id[run_id]["predecessor"]
            self.assertEqual(
                by_id[run_id]["preferences"], by_id[predecessor]["preferences"]
            )

    def test_record_contains_only_comparison_fields(self) -> None:
        record = json.loads(gui_verify.assertion_record("probe", 7, _output("value")))

        self.assertEqual(record["exit_code"], 7)
        self.assertEqual(record["run_result"], "CLEAN")
        self.assertEqual(
            record["assertions"],
            [
                {
                    "shot": "0",
                    "label": "matrix",
                    "kind": "visible",
                    "name": "probe",
                    "result": "PASS",
                    "actual": "value",
                }
            ],
        )


if __name__ == "__main__":
    unittest.main()
