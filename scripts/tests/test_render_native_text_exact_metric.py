#!/usr/bin/env python3
"""Positive and mutation controls for the native BDF capture oracle."""

import importlib.util
import sys
import unittest
from pathlib import Path
from unittest.mock import patch

SCRIPTS = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(SCRIPTS))
spec = importlib.util.spec_from_file_location(
    "native_metric", SCRIPTS / "render-native-text-exact-metric.py")
metric = importlib.util.module_from_spec(spec)
spec.loader.exec_module(metric)


class NativeTextExactMetricTest(unittest.TestCase):
    def image(self, scale=1, shift=0, text_scale=1, extra_size=0):
        width, height = 1280 * scale, 720 * scale
        data = bytearray(width * height * 3)
        fixture = metric.fixture(width, height, text_scale, extra_size)

        def paint(points, color):
            for x, y in points:
                index = (y * width + x + shift) * 3
                data[index:index + 3] = bytes(color)

        for block in fixture["blocks"].values():
            paint(block["ink"], metric.WHITE)
        x, y, w, h = fixture["cover"]
        paint(((i, j) for j in range(y, y + h) for i in range(x, x + w)), (40, 60, 80))
        paint(fixture["later"], metric.GREEN)
        return width, height, 3, data

    def test_exact_at_both_content_scales(self):
        for scale in (1, 2):
            result = metric.score(*self.image(scale))
            self.assertTrue(result["pass"], result)
            self.assertGreater(result["12"]["expected_lit"], 0)
            self.assertGreater(result["24"]["expected_lit"], 0)
            self.assertGreater(result["cover"]["later_text_expected"], 0)

    def test_selection_table_matches_the_engine_rule(self):
        self.assertEqual(metric.select_strike(12), (12, 1))
        self.assertEqual(metric.select_strike(24), (24, 1))
        self.assertEqual(metric.select_strike(36), (36, 1))
        self.assertEqual(metric.select_strike(32), (32, 1))
        self.assertEqual(metric.select_strike(22), (11, 2))
        self.assertEqual(metric.select_strike(72), (36, 2))
        with self.assertRaises(ValueError):
            metric.select_strike(10)

    def test_exact_at_each_text_scale(self):
        for text_scale in (1, 2, 3):
            result = metric.score(*self.image(2, text_scale=text_scale), text_scale=text_scale)
            self.assertTrue(result["pass"], (text_scale, result))

    def test_scaled_ink_is_the_strike_replicated(self):
        unit, _ = metric.run_at(metric.SAMPLE, 20, 1)
        doubled, _ = metric.run_at(metric.SAMPLE, 20, 2)
        self.assertEqual(len(doubled), 4 * len(unit))
        self.assertTrue(all((2 * x, 2 * y) in doubled for x, y in unit))

    def test_native_32_rejects_doubled_16(self):
        for size, scale in ((32, 1), (16, 2)):
            frame = self.image(text_scale=scale, extra_size=size)
            result = metric.score(*frame, scale, size)
            self.assertTrue(result["pass"], result)
            self.assertGreater(result[str(size)]["expected_lit"], 0)

        with patch.dict(metric.STRIKES):
            del metric.STRIKES[32]
            self.assertEqual(metric.select_strike(32), (16, 2))
            doubled = self.image(text_scale=2, extra_size=16)
        result = metric.score(*doubled, 2, 16)
        self.assertFalse(result["pass"])
        self.assertGreater(result["16"]["missing"], 0)
        self.assertGreater(result["16"]["unexpected"], 0)

    def test_wrong_text_scale_fails(self):
        result = metric.score(*self.image(2, text_scale=2), text_scale=3)
        self.assertFalse(result["pass"])

    def test_cover_grows_round_the_hidden_run_at_scale_three(self):
        at_one = metric.fixture(2560, 1440, 1)["cover"]
        at_three = metric.fixture(2560, 1440, 3)["cover"]
        self.assertEqual(at_one[2:], (400, 60))
        self.assertGreater(at_three[2], at_one[2])
        self.assertGreater(at_three[3], at_one[3])

    def test_one_pixel_shift_fails(self):
        result = metric.score(*self.image(shift=1))
        self.assertFalse(result["pass"])
        self.assertGreater(result["12"]["missing"], 0)
        self.assertGreater(result["24"]["unexpected"], 0)

    def test_missing_cover_fails(self):
        width, height, bpp, data = self.image()
        x, y, _, _ = metric.fixture(width, height)["cover"]
        offset = ((y + 2) * width + x + 2) * bpp
        data[offset:offset + 3] = bytes(metric.WHITE)
        result = metric.score(width, height, bpp, data)
        self.assertEqual(result["cover"]["ink_inside_cover"], 1)
        self.assertFalse(result["pass"])

    def test_later_text_hidden_fails(self):
        width, height, bpp, data = self.image()
        for x, y in metric.fixture(width, height)["later"]:
            offset = (y * width + x) * bpp
            data[offset:offset + 3] = bytes((40, 60, 80))
        result = metric.score(width, height, bpp, data)
        self.assertGreater(result["cover"]["later_text_missing"], 0)
        self.assertFalse(result["pass"])

    def test_extra_ink_fails(self):
        width, height, bpp, data = self.image()
        x, y, _, _ = metric.fixture(width, height)["blocks"]["12"]["rect"]
        offset = (y * width + x) * bpp
        data[offset:offset + 3] = bytes((1, 0, 0))
        self.assertFalse(metric.score(width, height, bpp, data)["pass"])


if __name__ == "__main__":
    unittest.main()
