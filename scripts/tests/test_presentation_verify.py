#!/usr/bin/env python3
"""Hermetic coverage for the presentation help-probe sweep."""

import importlib.machinery
import importlib.util
import json
import sys
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

SCRIPTS = Path(__file__).resolve().parent.parent
loader = importlib.machinery.SourceFileLoader(
    "presentation_verify", str(SCRIPTS / "presentation-verify.py")
)
spec = importlib.util.spec_from_loader(loader.name, loader)
subject = importlib.util.module_from_spec(spec)
sys.modules[loader.name] = subject
loader.exec_module(subject)


class PresentationVerifyTest(unittest.TestCase):
    def test_all_runs_supported_tiers_and_skips_fixtures(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            for name, tier, target in (("one", "showcase", "IROne"),
                                       ("two", "fixture", "IRTwo"),
                                       ("three", "tool", "IRThree")):
                path = root / "creations/demos" / name
                path.mkdir(parents=True)
                (path / "creation.json").write_text(
                    json.dumps({"tier": tier, "targets": [{"name": target}]})
                )
            calls = []
            result = type("R", (), {"returncode": 0, "stdout": "", "stderr": ""})
            with patch.object(subject.subprocess, "run",
                              side_effect=lambda argv, **kwargs: calls.append(argv) or result()):
                self.assertEqual(subject.main(["--root", str(root), "--all"]), 0)
            self.assertEqual([call[-3] for call in calls], ["IROne", "IRThree"])

    def test_failure_is_reported(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            path = root / "creations/demos/one"
            path.mkdir(parents=True)
            (path / "creation.json").write_text(
                json.dumps({"tier": "example", "targets": [{"name": "IROne"}]})
            )
            result = type("R", (), {"returncode": 1, "stdout": "bad\n", "stderr": ""})
            with patch.object(subject.subprocess, "run", return_value=result()):
                self.assertEqual(subject.main(["--root", str(root), "--target", "IROne"]), 1)

    def test_manifests_under_a_test_directory_are_not_swept(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            for name, target in (("creations/launcher", "IRLauncher"),
                                 ("creations/launcher/test/root/alpha", "IRStub")):
                path = root / name
                path.mkdir(parents=True)
                (path / "creation.json").write_text(
                    json.dumps({"tier": "tool", "targets": [{"name": target}]})
                )
            rows = subject.selected(root, target=None, creation=None, all_targets=True)
            self.assertEqual([name for name, _ in rows], ["IRLauncher"])


if __name__ == "__main__":
    unittest.main()
