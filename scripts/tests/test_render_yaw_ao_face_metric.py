"""Positive-fire controls for the yaw AO face-palette metric."""

import importlib.machinery
import importlib.util
import sys
import unittest
from pathlib import Path

SCRIPTS = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(SCRIPTS))

SCRIPT = SCRIPTS / "render-yaw-ao-face-metric.py"
loader = importlib.machinery.SourceFileLoader("yaw_ao_face_metric", str(SCRIPT))
spec = importlib.util.spec_from_loader("yaw_ao_face_metric", loader)
metric = importlib.util.module_from_spec(spec)
loader.exec_module(metric)


def pixels(*colours):
    return bytes(channel for colour in colours for channel in colour)


class YawAOFaceMetricTest(unittest.TestCase):
    def test_flat_matching_face_palette_passes(self):
        flat = pixels(*([(88, 72, 40)] * 8), *([(80, 65, 36)] * 8))
        result = metric.transition_palette(flat, flat, flat)
        self.assertEqual(result["novel_px"], 0)
        self.assertEqual(result["palette_size"], 2)

    def test_per_trixel_gradient_fails(self):
        flat = pixels(*([(88, 72, 40)] * 16))
        gradient = pixels(*([(88, 72, 40)] * 8), *([(83, 68, 38)] * 8))
        result = metric.transition_palette(flat, gradient, flat)
        self.assertEqual(result["novel_px"], 8)
        self.assertEqual(result["novel_pct"], 50.0)

    def test_changed_face_level_fails(self):
        neighbours = pixels(*([(88, 72, 40)] * 16))
        changed = pixels(*([(80, 65, 36)] * 16))
        result = metric.transition_palette(neighbours, changed, neighbours)
        self.assertEqual(result["novel_pct"], 100.0)

    def test_small_channel_rounding_is_tolerated(self):
        previous = pixels(*([(88, 72, 40)] * 4))
        current = pixels(*([(87, 71, 39)] * 4))
        following = pixels(*([(89, 73, 41)] * 4))
        self.assertEqual(metric.transition_palette(previous, current, following)["novel_px"], 0)


if __name__ == "__main__":
    unittest.main()
