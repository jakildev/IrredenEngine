"""Power warning under simulated pmset output."""

import io
import sys
import unittest
from contextlib import redirect_stderr
from pathlib import Path
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))


class Power(unittest.TestCase):
    def warning(self, source, config="", battery=True, available=True):
        import fleet_host_gap as gap

        self.assertIn('fleet_host_gap.py" warn', (ROOT / "fleet-up").read_text())
        output = io.StringIO()

        def pmset(args, **kwargs):
            self.assertIn(args, (["pmset", "-g", "batt"], ["pmset", "-g"]))
            if args[-1] == "batt":
                return source + ("\n -InternalBattery-0" if battery else "")
            return config

        with (
            patch.object(gap.shutil, "which", return_value=available),
            patch.object(gap.subprocess, "check_output", pmset),
            redirect_stderr(output),
        ):
            gap.warn()
        return output.getvalue()

    def test_battery(self):
        self.assertEqual(self.warning("Battery Power", "SleepDisabled 1").count("sudo pmset"), 1)

    def test_lid_sleep(self):
        self.assertIn("external display", self.warning("AC Power"))

    def test_safe(self):
        self.assertEqual(self.warning("AC Power", " SleepDisabled    1"), "")
        self.assertEqual(self.warning("AC Power", battery=False), "")
        self.assertEqual(self.warning("", available=False), "")


if __name__ == "__main__":
    unittest.main()
