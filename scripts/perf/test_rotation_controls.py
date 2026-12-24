"""Validate fixed-scene rotation, density and motion matrix arguments."""

import math
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from types import SimpleNamespace

from repeat_profile import frame_yaw
from rotation_controls import cases, parity_areas, projected_lattice_area, summarize_parity


class ZoomControlsTest(unittest.TestCase):
    def test_zoom_matrix_holds_scene_and_pivot_fixed(self):
        selected = cases("zoom")
        self.assertEqual(len(selected), 8)
        combinations = set()
        for arguments in selected.values():
            def value(flag):
                return arguments[arguments.index(flag) + 1]
            self.assertEqual(value("--grid-size"), "32")
            self.assertEqual(value("--base-subdivisions"), "1")
            self.assertEqual(value("--wave-amplitude"), "0")
            self.assertIn("--pivot-origin", arguments)
            self.assertIn("--no-overlay", arguments)
            combinations.add((value("--yaw"), value("--zoom"), value("--subdivision-mode")))
        self.assertEqual(combinations, {
            (yaw, zoom, mode)
            for yaw in ("0", "0.785398163")
            for zoom in ("1", "4")
            for mode in ("none", "full")
        })


class MotionControlsTest(unittest.TestCase):
    def test_single_frame_cannot_claim_a_moving_camera(self):
        command = [sys.executable, str(Path(__file__).with_name("rotation_controls.py")),
                   "--suite", "motion", "--frames", "1", "--output", "unused", "--dry-run"]
        result = subprocess.run(command, capture_output=True, text=True)
        self.assertEqual(result.returncode, 2)
        self.assertIn("at least two frames", result.stderr)

    def test_full_turn_and_density_pairs_at_each_frame_count(self):
        for frames in (180, 300):
            selected = cases("motion", frames)
            self.assertEqual(len(selected), 18)
            for wave in (0, 5):
                for zoom, base in ((1, 1), (1, 4), (4, 4)):
                    prefix = f"motion-wave{wave}-zoom{zoom}-base{base}"
                    sweep = selected[prefix + "-sweep"]
                    self.assertAlmostEqual(frame_yaw(sweep, frames + 1), math.tau)
                    self.assertEqual(frame_yaw(sweep, 1), 0)
                    for pose in ("cardinal", "diagonal", "sweep"):
                        args = selected[prefix + "-" + pose]
                        def value(flag):
                            return args[args.index(flag) + 1]
                        self.assertEqual(value("--grid-size"), "64")
                        self.assertEqual(value("--wave-amplitude"), str(wave))
                        self.assertEqual(value("--zoom"), str(zoom))
                        self.assertEqual(value("--base-subdivisions"), str(base))
                        self.assertIn("--pivot-origin", args)
                        self.assertNotIn("--capture-frame", args)


class ParityControlsTest(unittest.TestCase):
    def test_parity_matrix_matches_projected_extent(self):
        selected = cases("parity")
        expected = {}
        for wave in (0, 5):
            for pose, edge, yaw in (
                ("cardinal", 64, "0"),
                ("diagonal", 64, "0.785398163"),
                ("diagonal", 71, "0.785398163"),
            ):
                expected[f"parity-wave{wave}-{pose}-grid{edge}"] = [
                    "--config-preset", "configs/perf/million.lua",
                    "--grid-size", str(edge), "--zoom", "1",
                    "--subdivision-mode", "full", "--base-subdivisions", "4",
                    "--wave-amplitude", str(wave), "--pivot-origin", "--no-overlay",
                    "--yaw", yaw,
                ]
        self.assertEqual(selected, expected)
        areas = parity_areas(selected)
        self.assertAlmostEqual(projected_lattice_area(64, 0), 6 * 64 ** 2)
        self.assertAlmostEqual(
            projected_lattice_area(64, math.pi / 4), (2 + 2 * math.sqrt(2)) * 64 ** 2
        )
        mismatches = {
            edge: abs(projected_lattice_area(edge, math.pi / 4) / projected_lattice_area(64, 0) - 1)
            for edge in range(64, 81)
        }
        self.assertEqual(min(mismatches, key=mismatches.get), 71)
        for wave in (0, 5):
            for pose in ("cardinal-grid64", "diagonal-grid64", "diagonal-grid71"):
                name = f"parity-wave{wave}-{pose}"
                arguments = selected[name]
                self.assertIn("--pivot-origin", arguments)
                self.assertIn("--no-overlay", arguments)
                self.assertGreater(areas[name], 0)
                edge = int(arguments[arguments.index("--grid-size") + 1])
                zoom = float(arguments[arguments.index("--zoom") + 1])
                yaw = float(arguments[arguments.index("--yaw") + 1])
                cosine, sine = math.cos(yaw), math.sin(yaw)
                projected = []
                for x in (0, edge):
                    for y in (0, edge):
                        for z in (0, edge):
                            view_x = cosine * x + sine * y
                            view_y = -sine * x + cosine * y
                            projected.append((-view_x + view_y, -view_x - view_y + 2 * z))
                width = max(point[0] for point in projected) - min(point[0] for point in projected)
                height = max(point[1] for point in projected) - min(point[1] for point in projected)
                self.assertLess(width, 1280 / (2 * zoom))
                self.assertLess(height, 720 / zoom)
            self.assertLess(
                abs(areas[f"parity-wave{wave}-diagonal-grid71"]
                    / areas[f"parity-wave{wave}-cardinal-grid64"] - 1),
                0.02,
            )

    def test_parity_summary_reports_raw_and_area_normalised_ratios(self):
        selected = cases("parity")
        areas = parity_areas(selected)
        with tempfile.TemporaryDirectory() as temporary:
            output = Path(temporary)
            (output / "summary.md").write_text("base summary\n")
            for name in selected:
                path = output / name / "round-1"
                path.mkdir(parents=True)
                (path / "run-1.txt").write_text(name)
            import rotation_controls
            original = rotation_controls.parse_report
            try:
                def report(path, name):
                    cardinal = "cardinal" in name
                    return SimpleNamespace(
                        frame=SimpleNamespace(avg=8.3 if cardinal else 8.8),
                        gpu_frame=SimpleNamespace(metrics=[SimpleNamespace(
                            name="envelope", avg_ms=5.6 if cardinal else 7.8
                        )]),
                        input_latency=SimpleNamespace(metrics={
                            "presented_drawable_wait": SimpleNamespace(
                                mean=4.15 if cardinal else 0.57
                            )
                        }),
                    )
                rotation_controls.parse_report = report
                summarize_parity(output, areas)
            finally:
                rotation_controls.parse_report = original
            summary = (output / "summary.md").read_text()
        self.assertIn("Projected area", summary)
        self.assertIn("Raw 45°/0°", summary)
        self.assertIn("Area-normalised 45°/0°", summary)
        self.assertIn("1.060x", summary)
        self.assertIn("1.317x", summary)
        self.assertIn("1.071x", summary)
        self.assertIn("5.600", summary)
        self.assertIn("7.800", summary)
        self.assertIn("1.393x", summary)
        self.assertIn("1.731x", summary)
        self.assertIn("4.150", summary)
        self.assertIn("0.570", summary)
        self.assertIn("19777.238", summary)
        self.assertIn("24340.101", summary)

    def test_parity_summary_marks_missing_gpu_and_drawable_wait_metrics(self):
        selected = cases("parity")
        areas = parity_areas(selected)
        with tempfile.TemporaryDirectory() as temporary:
            output = Path(temporary)
            (output / "summary.md").write_text("base summary\n")
            for name in selected:
                path = output / name / "round-1"
                path.mkdir(parents=True)
                (path / "run-1.txt").write_text(name)
            import rotation_controls
            original = rotation_controls.parse_report
            try:
                rotation_controls.parse_report = lambda path, name: SimpleNamespace(
                    frame=SimpleNamespace(avg=8.3 if "cardinal" in name else 8.8),
                    gpu_frame=SimpleNamespace(metrics=[]),
                    input_latency=SimpleNamespace(metrics={}),
                )
                summarize_parity(output, areas)
            finally:
                rotation_controls.parse_report = original
            summary = (output / "summary.md").read_text()
        cardinal_row = "| 0 | cardinal-grid64 | 24576.000 | 8.300 | — | — | — | — | — | — |"
        diagonal_row = (
            "| 0 | diagonal-grid64 | 19777.238 | 8.800 | 1.060x | 1.317x | "
            "— | — | — | — |"
        )
        self.assertIn(cardinal_row, summary)
        self.assertIn(diagonal_row, summary)


if __name__ == "__main__":
    unittest.main()
