import contextlib
import io
import json
import tempfile
import unittest
from pathlib import Path
from types import SimpleNamespace
from unittest.mock import patch

from chunk_gate_controls import (
    COMMON,
    SUN_RECORD_CAPACITY_MAX,
    SUN_RECORD_CAPACITY_MIN,
    cases,
    load_reports,
    main,
    verify_reports,
)


def report(name, admitted=None, total=100, visible=7.0, bytes_=60):
    scattered = "-scattered-" in name
    return SimpleNamespace(
        entity_count=1_000_000,
        workload=f"perf_grid spawn_order={'scattered' if scattered else 'grid'}",
        cull=SimpleNamespace(
            avg_visible=visible,
            avg_feeder=2.0,
            samples=60 if "-profiling-on-" in name else 0,
        ),
        witness=SimpleNamespace(
            chunk_gate=SimpleNamespace(
                admitted=(100 if scattered else 80) if admitted is None else admitted,
                total=total,
                frames=60,
            ),
            yaw_first_deg=45.0,
            zoom_first=16.0 if "-zoom16-" in name else 4.0,
            overflow_max_dropped=0,
        ),
        static_residents=SimpleNamespace(
            position_bytes=120 if scattered and name.endswith("moving") else bytes_,
            position_upload_frames=60,
        ),
    )


def valid_reports(profiling="both"):
    return {name: report(name) for name in cases(["release"], profiling)}


class ChunkGateControlsTest(unittest.TestCase):
    def test_cases_cover_build_order_zoom_motion_and_selected_profiling(self):
        selected = cases(["release"])
        self.assertEqual(len(selected), 12)
        self.assertEqual(
            selected["release-profiling-on-scattered-zoom16-frozen"][:2],
            ["--config-preset", "configs/perf/million-scattered.lua"],
        )
        self.assertEqual(
            selected["release-profiling-off-grid-zoom4-frozen"][-1], "--wave-freeze"
        )
        self.assertNotIn("--wave-freeze", selected["release-profiling-on-grid-zoom16-moving"])
        self.assertEqual(COMMON[-2:], ["--yaw", "0.785398163"])
        self.assertEqual(len(cases(["release"], "on")), 6)

    def dry_run(self, *options):
        argv = [
            "controls", "--output", "unused", "--tree", "build-release",
            "--profiling", "on", "--dry-run", *options,
        ]
        with patch("sys.argv", argv), \
                patch("chunk_gate_controls.cmake_build_type", return_value="Release"), \
                contextlib.redirect_stdout(io.StringIO()) as stdout:
            self.assertEqual(main(), 0)
        return json.loads(stdout.getvalue())

    def test_dry_run_names_the_configured_tree_and_selected_profile(self):
        printed = self.dry_run()
        self.assertEqual(len(printed), 6)
        self.assertTrue(all(name.startswith("release-profiling-on-") for name in printed))

    def test_sun_record_capacity_reaches_every_case_and_is_absent_by_default(self):
        default = self.dry_run()
        self.assertEqual(
            default,
            {
                name: [*COMMON, "--auto-profile", "60", *flags]
                for name, flags in cases(["release"], "on").items()
            },
        )
        frozen = self.dry_run("--sun-record-capacity", "8")
        self.assertEqual(frozen.keys(), default.keys())
        pool = ["--sun-record-capacity", "8", "--sun-record-ceiling", "8"]
        for name, argv in frozen.items():
            with self.subTest(name=name):
                start = argv.index(pool[0])
                self.assertEqual(argv[start:start + len(pool)], pool)
                self.assertEqual(argv[:start] + argv[start + len(pool):], default[name])

    def test_sun_record_capacity_rejects_sizes_the_demo_would_ignore(self):
        for size in ("0", "-8", "4", "12", "33554432", "eight"):
            with self.subTest(size=size), \
                    contextlib.redirect_stderr(io.StringIO()) as stderr, \
                    self.assertRaises(SystemExit):
                self.dry_run(f"--sun-record-capacity={size}")
            self.assertIn("--sun-record-capacity", stderr.getvalue())
        for size in (8, 16_777_216):
            self.assertIn(
                str(size),
                self.dry_run("--sun-record-capacity", str(size))[
                    "release-profiling-on-grid-zoom4-frozen"
                ],
            )

    def test_sun_record_capacity_bounds_are_the_engines(self):
        layout = (
            Path(__file__).resolve().parents[2]
            / "engine/prefabs/irreden/render/sun_face_query_layout.hpp"
        ).read_text()
        self.assertIn(f"kSourceFaceHierarchyLeafSize = {SUN_RECORD_CAPACITY_MIN}u;", layout)
        self.assertIn(f"kSourceFaceCapacityDispatchLimit = {SUN_RECORD_CAPACITY_MAX}u;", layout)

    def test_verifier_accepts_full_and_profiling_on_matrices(self):
        verify_reports(valid_reports())
        verify_reports(valid_reports("on"))

    def test_load_reports_selects_latest_round_numerically(self):
        with tempfile.TemporaryDirectory() as directory:
            output = Path(directory)
            for round_number in (9, 10):
                report_path = output / "case" / f"round-{round_number}" / "run-1.txt"
                report_path.parent.mkdir(parents=True)
                report_path.write_text("report")
            with patch(
                "chunk_gate_controls.parse_report",
                side_effect=lambda path, _: path.parent.name,
            ):
                self.assertEqual(load_reports(output, {"case": []})["case"], "round-10")

    def test_verifier_rejects_each_case_witness_failure(self):
        faults = (
            ("entity_count", 999_999),
            ("workload", "wrong order"),
            ("gate", None),
            ("yaw_first_deg", 44.0),
            ("zoom_first", 4.0),
            ("overflow_max_dropped", None),
            ("overflow_max_dropped", 1),
        )
        name = "release-profiling-on-grid-zoom16-frozen"
        for field, value in faults:
            with self.subTest(field=field, value=value):
                reports = valid_reports()
                target = reports[name]
                if field == "gate":
                    target.witness.chunk_gate = value
                elif hasattr(target.witness, field):
                    setattr(target.witness, field, value)
                else:
                    setattr(target, field, value)
                with self.assertRaises(ValueError):
                    verify_reports(reports)

    def test_verifier_rejects_each_matrix_relationship_failure(self):
        faults = (
            ("release-profiling-on-grid-zoom4-frozen", "samples", 0),
            ("release-profiling-on-scattered-zoom4-frozen", "visible", 8.0),
            ("release-profiling-on-scattered-zoom4-frozen", "admitted", 94),
            ("release-profiling-on-grid-zoom16-frozen", "admitted", 100),
            ("release-profiling-on-scattered-zoom16-moving", "bytes", 60),
        )
        for name, field, value in faults:
            with self.subTest(field=field):
                reports = valid_reports()
                target = reports[name]
                if field == "samples":
                    target.cull.samples = value
                elif field == "visible":
                    target.cull.avg_visible = value
                elif field == "admitted":
                    target.witness.chunk_gate.admitted = value
                else:
                    target.static_residents.position_bytes = value
                with self.assertRaises(ValueError):
                    verify_reports(reports)

        reports = valid_reports("off")
        off_scattered = reports["release-profiling-off-scattered-zoom4-frozen"]
        off_scattered.witness.chunk_gate.admitted = 94
        with self.assertRaises(ValueError):
            verify_reports(reports)

        reports = valid_reports("on")
        grid = reports["release-profiling-on-grid-zoom16-frozen"]
        scattered = reports["release-profiling-on-scattered-zoom16-frozen"]
        grid.witness.chunk_gate.admitted = 97
        scattered.witness.chunk_gate.admitted = 96
        with self.assertRaises(ValueError):
            verify_reports(reports)


if __name__ == "__main__":
    unittest.main()
