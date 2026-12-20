"""Pure policy seams for the dormant master-side ratchet tightener."""

import importlib.machinery
import importlib.util
import unittest
from pathlib import Path

SUBJECT = Path(__file__).resolve().parents[1] / "fleet-ratchet-tighten"
LOADER = importlib.machinery.SourceFileLoader("fleet_ratchet_tighten", str(SUBJECT))
SPEC = importlib.util.spec_from_loader(LOADER.name, LOADER)
MODULE = importlib.util.module_from_spec(SPEC)
LOADER.exec_module(MODULE)


class RatchetTightenTest(unittest.TestCase):
    def test_empty_or_failed_rollup_is_not_healthy(self):
        self.assertFalse(MODULE.healthy({"mergeable": "MERGEABLE", "statusCheckRollup": []}))
        self.assertFalse(
            MODULE.healthy(
                {
                    "mergeable": "MERGEABLE",
                    "statusCheckRollup": [{"__typename": "CheckRun", "conclusion": "FAILURE"}],
                }
            )
        )

    def test_green_rollup_is_healthy(self):
        self.assertTrue(
            MODULE.healthy(
                {
                    "mergeable": "MERGEABLE",
                    "statusCheckRollup": [{"__typename": "CheckRun", "conclusion": "SUCCESS"}],
                }
            )
        )


if __name__ == "__main__":
    unittest.main()
