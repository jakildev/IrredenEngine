#!/usr/bin/env python3
"""Positive and mutation controls for the native BDF capture oracle."""

import importlib.util
import sys
import unittest
from pathlib import Path

SCRIPTS = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(SCRIPTS))
spec = importlib.util.spec_from_file_location(
    "native_metric", SCRIPTS / "render-native-text-exact-metric.py")
metric = importlib.util.module_from_spec(spec)
spec.loader.exec_module(metric)


class NativeTextExactMetricTest(unittest.TestCase):
    def image(self, scale=1, shift=0):
        width, height = 1280 * scale, 720 * scale
        data = bytearray(width * height * 3)
        fixture = metric.fixture(width, height)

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
