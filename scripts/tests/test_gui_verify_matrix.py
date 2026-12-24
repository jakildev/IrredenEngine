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


def _assertion(actual: str) -> str:
    return (
        "GUI-ASSERT shot=0 label=matrix kind=visible target=1 "
        f"name=probe result=PASS actual={actual}\n"
    )


class GuiVerifyMatrixTest(unittest.TestCase):
    def test_one_changed_assertion_line_fails_comparison(self) -> None:
        expected = gui_verify.assertion_record("probe", 0, _assertion("first"))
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
                return_value=(0, _assertion("second")),
            ), redirect_stdout(StringIO()) as captured, self.assertRaises(SystemExit) as exit:
                gui_verify.run_matrix(args, [{"id": "probe", "args": []}])

            self.assertEqual(exit.exception.code, 1)
            self.assertIn("different: probe", captured.getvalue())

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
        record = json.loads(gui_verify.assertion_record("probe", 7, _assertion("value")))

        self.assertEqual(record["exit_code"], 7)
        self.assertEqual(
            record["assertions"],
            [{"label": "matrix", "result": "PASS", "actual": "value"}],
        )


if __name__ == "__main__":
    unittest.main()
