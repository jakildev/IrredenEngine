"""Positive-fire controls for the per-face lane-change metric."""

import importlib.machinery
import importlib.util
import sys
import tempfile
import unittest
from pathlib import Path

SCRIPTS = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(SCRIPTS))

SCRIPT = SCRIPTS / "render-yaw-face-level-metric.py"
loader = importlib.machinery.SourceFileLoader("yaw_face_level_metric", str(SCRIPT))
spec = importlib.util.spec_from_loader("yaw_face_level_metric", loader)
metric = importlib.util.module_from_spec(spec)
loader.exec_module(metric)

SIZE = 720


def store(level):
    return (255 - level, level, 0)


def overflow(level):
    return (level, level, level)


# Face 1 is always in the store; the others change lane at 45 degrees.
def lane_sweep(overflow_level=lambda level: level):
    before = {1: store(255), 2: store(206), 3: store(231), 4: store(255)}
    after = {1: store(255), 2: overflow(overflow_level(206)),
             3: overflow(overflow_level(231)), 4: overflow(255)}
    return [{**(before if yaw % 90 < 45 else after), 5: overflow(255)}
            for yaw in range(metric.SHOTS)]


class YawFaceLevelMetricTest(unittest.TestCase):
    def test_faces_that_keep_their_level_pass(self):
        result = metric.summarize(lane_sweep(), "ao", 1)
        self.assertTrue(result["pass"])
        self.assertEqual([row["faces"] for row in result["crossings"]], [5] * 4)
        self.assertEqual(result["every_step_changes"], 0)
        self.assertGreater(result["overflow_levels"]["206"], 0)
        self.assertGreater(result["overflow_levels"]["231"], 0)

    def test_planted_lane_step_fails(self):
        result = metric.summarize(lane_sweep(lambda level: 255), "ao", 1)
        self.assertFalse(result["pass"])
        self.assertEqual([row["changed"] for row in result["crossings"]], [2] * 4)

    def test_a_step_at_one_crossing_fails(self):
        frames = lane_sweep()
        frames[226] = {**frames[226], 1: store(231)}
        result = metric.summarize(frames, "ao", 1)
        self.assertFalse(result["pass"])
        self.assertEqual([row["changed"] for row in result["crossings"]], [0, 0, 1, 0])

    def test_a_missing_contact_level_fails(self):
        frames = [{face: colour for face, colour in frame.items() if face != 3}
                  for frame in lane_sweep()]
        result = metric.summarize(frames, "ao", 1)
        self.assertEqual([row["changed"] for row in result["crossings"]], [0] * 4)
        self.assertFalse(result["pass"])

    def test_a_pair_without_overflow_faces_is_an_error(self):
        frames = lane_sweep()
        frames[44] = {1: store(255), 2: store(206)}
        with self.assertRaisesRegex(ValueError, "no overflow-lane face beside yaw 45"):
            metric.summarize(frames, "ao", 1)

    def test_a_pair_without_shared_faces_is_an_error(self):
        frames = lane_sweep()
        frames[46] = {9: overflow(255)}
        with self.assertRaisesRegex(ValueError, "no face is scored"):
            metric.summarize(frames, "ao", 1)

    def test_lit_colours_grade_every_channel(self):
        flat = [{1: (88, 72, 40)} for _ in range(metric.SHOTS)]
        self.assertTrue(metric.summarize(flat, "none", 1)["pass"])
        flat[136] = {1: (88, 72, 42)}
        result = metric.summarize(flat, "none", 1)
        self.assertEqual([row["changed"] for row in result["crossings"]], [0, 1, 0, 0])
        self.assertFalse(result["pass"])
        flat[136] = {1: (87, 71, 39)}
        self.assertTrue(metric.summarize(flat, "none", 1)["pass"])

    def test_faces_are_read_from_a_capture(self):
        labels = metric.owner_labels(
            metric.exposed_faces(metric.ball_cells()), 0.5, SIZE, SIZE)
        colours = {label: overflow(100 + label % 150) for label in set(labels) if label}
        rgba = b"".join(
            bytes((*colours[label], 255)) if label else b"\0\0\0\xff" for label in labels)
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / "screenshot_000001_spin__crop_center.png"
            metric.util.write_png(str(path), SIZE, SIZE, rgba, 4)
            self.assertEqual(
                metric.util.newest_captures(Path(folder), 1, crop="center"), [path])
            with self.assertRaises(ValueError):
                metric.util.newest_captures(Path(folder), 1)
            scored = metric.measure_frame(path, 28.64788975654116, 100)
            self.assertGreater(len(scored), 100)
            self.assertEqual(scored, {label: colours[label] for label in scored})
            blank = Path(folder) / "blank.png"
            metric.util.write_png(str(blank), SIZE, SIZE, b"\xff" * len(rgba), 4)
            with self.assertRaisesRegex(ValueError, "silhouette does not match"):
                metric.measure_frame(blank, 28.64788975654116, 100)


if __name__ == "__main__":
    unittest.main()
