"""Hermetic controls for the shadow shade-only metric."""

import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

from PIL import Image

SCRIPT = Path(__file__).resolve().parents[1] / "render-shadow-shade-metric.py"
PARENT_PIXELS = [(20, 30, 40), (5, 5, 5), (5, 5, 5)]
OPPOSED_PIXELS = [(30, 20, 40), (5, 5, 5), (5, 5, 5)]
LIGHTER_PIXELS = [(30, 30, 40), (5, 5, 5), (5, 5, 5)]


class ShadowShadeMetricTest(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory()
        self.addCleanup(self.temporary.cleanup)
        self.root = Path(self.temporary.name)
        self.parent = self.root / "parent"
        self.head = self.root / "head"
        self.parent.mkdir()
        self.head.mkdir()

    def write_pair(self, parent_pixels, head_pixels, name="row.png"):
        parent = Image.new("RGB", (3, 1))
        parent.putdata(parent_pixels)
        parent.save(self.parent / name)
        head = Image.new("RGB", (3, 1))
        head.putdata(head_pixels)
        head.save(self.head / name)

    def run_cli(self, *options, paths=("row.png",)):
        return subprocess.run(
            [
                sys.executable,
                str(SCRIPT),
                *options,
                str(self.parent),
                str(self.head),
                *paths,
            ],
            capture_output=True,
            text=True,
        )

    def test_shade_only_pair_passes(self):
        self.write_pair(
            [(20, 30, 40), (90, 80, 70), (5, 5, 5)],
            [(30, 40, 50), (80, 70, 60), (5, 5, 5)],
        )
        result = self.run_cli()
        self.assertEqual(result.returncode, 0, result.stdout)
        self.assertIn("| 2 | 1 | 1 | 0 | 1 | PASS |", result.stdout)

    def test_opposed_channel_pixel_fails(self):
        self.write_pair(PARENT_PIXELS, OPPOSED_PIXELS)
        result = self.run_cli()
        self.assertEqual(result.returncode, 1, result.stdout)
        self.assertIn("| 1 | 0 | 0 | 1 | 1 | FAIL |", result.stdout)
        self.assertIn("Post passes", result.stderr)
        self.assertIn("docs/agents/VALIDATION-RENDER-FEATURES.md", result.stderr)
        self.assertIn("--twin", result.stderr)

    def test_twin_verdict_preserves_selected_row_counts(self):
        self.write_pair(PARENT_PIXELS, OPPOSED_PIXELS)
        for twin_pixels, verdict, status in (
            (LIGHTER_PIXELS, "PASS", 0),
            (OPPOSED_PIXELS, "FAIL", 1),
            (PARENT_PIXELS, "NOT MOVED", 0),
        ):
            with self.subTest(verdict=verdict):
                self.write_pair(PARENT_PIXELS, twin_pixels, "off.png")
                result = self.run_cli("--twin", "row.png=off.png")
                self.assertEqual(result.returncode, status, result.stdout)
                self.assertIn(
                    f"| `row.png` | 1 | 0 | 0 | 1 | 1 | twin `off.png` {verdict} |",
                    result.stdout,
                )
                self.assertNotIn("| `off.png` |", result.stdout)

    def test_keep_going_reports_later_rows(self):
        self.write_pair(PARENT_PIXELS, OPPOSED_PIXELS)
        self.write_pair(PARENT_PIXELS, LIGHTER_PIXELS, "second.png")
        paths = ("row.png", "second.png")
        result = self.run_cli(paths=paths)
        self.assertEqual(result.returncode, 1, result.stdout)
        self.assertNotIn("| `second.png` |", result.stdout)

        result = self.run_cli("--keep-going", paths=paths)
        self.assertEqual(result.returncode, 1, result.stdout)
        self.assertIn("| `row.png` | 1 | 0 | 0 | 1 | 1 | FAIL |", result.stdout)
        self.assertIn("| `second.png` | 1 | 1 | 0 | 0 | 1 | PASS |", result.stdout)

    def test_repeatable_mappings_with_shared_png_selection(self):
        self.write_pair(PARENT_PIXELS, OPPOSED_PIXELS)
        self.write_pair(PARENT_PIXELS, OPPOSED_PIXELS, "second.png")
        self.write_pair(PARENT_PIXELS, LIGHTER_PIXELS, "off.png")
        result = self.run_cli("--twin", "row.png=off.png", "--twin", "second.png=off.png", paths=())
        self.assertEqual(result.returncode, 0, result.stdout)
        self.assertEqual(result.stdout.count("twin `off.png` PASS"), 2)
        self.assertIn("| `off.png` | 1 | 1 | 0 | 0 | 1 | PASS |", result.stdout)

    def test_invalid_twin_mappings_are_input_errors(self):
        self.write_pair(PARENT_PIXELS, OPPOSED_PIXELS)
        for mapping in (
            "row.png",
            "row.png=",
            "row.png=../off.png",
            "row.png=row.png",
            "unselected.png=off.png",
        ):
            with self.subTest(mapping=mapping):
                result = self.run_cli("--twin", mapping)
                self.assertEqual(result.returncode, 2, result.stderr)
                self.assertIn("invalid --twin", result.stderr)

    def test_unreadable_and_mismatched_twins_are_input_errors(self):
        self.write_pair(PARENT_PIXELS, OPPOSED_PIXELS)
        result = self.run_cli("--keep-going", "--twin", "row.png=off.png")
        self.assertEqual(result.returncode, 2, result.stdout)
        self.assertIn("off.png: ERROR:", result.stdout)

        self.write_pair(PARENT_PIXELS, LIGHTER_PIXELS, "off.png")
        Image.new("RGB", (1, 1)).save(self.head / "off.png")
        result = self.run_cli("--twin", "row.png=off.png")
        self.assertEqual(result.returncode, 2, result.stdout)
        self.assertIn("off.png: ERROR: image sizes differ", result.stdout)

    def test_identical_pair_is_not_moved(self):
        pixels = [(20, 30, 40), (5, 5, 5), (90, 80, 70)]
        self.write_pair(pixels, pixels)
        result = self.run_cli()
        self.assertEqual(result.returncode, 0, result.stdout)
        self.assertIn("| 0 | 0 | 0 | 0 | 0 | NOT MOVED |", result.stdout)


if __name__ == "__main__":
    unittest.main()
