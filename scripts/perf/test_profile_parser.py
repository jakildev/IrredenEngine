#!/usr/bin/env python3
"""Regression coverage for legacy and sampled GPU report columns."""

import tempfile
import unittest
from pathlib import Path

from compare_perf_runs import (
    FRAME_SPLIT_TERMS,
    GPU_STAGE_FORMAT_EXCLUSIVE,
    GPU_STAGE_FORMAT_WINDOW,
    VOXEL_CHUNK_SLOTS,
    CellReport,
    ChunkGate,
    SunFaceChunkGate,
    changed_workload_cells,
    parse_report,
    render_markdown,
)
from repeat_profile import yaw_pose_mismatch


class WorkloadParserTest(unittest.TestCase):
    def parse(self, text):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "profile.txt"
            path.write_text(text)
            return parse_report(path, "fixture")

    def test_workload_is_optional_and_preserves_the_whole_value(self):
        report = self.parse(
            "=== PROFILE REPORT ===\n"
            "Workload: lua_perf_grid grid_size=64 spacing=1 wave_amplitude=6\n"
        )
        self.assertEqual(
            report.workload,
            "lua_perf_grid grid_size=64 spacing=1 wave_amplitude=6",
        )
        self.assertIsNone(self.parse("=== PROFILE REPORT ===\n").workload)

    def test_changed_workload_requires_two_different_values(self):
        base = {"cell": CellReport("cell", workload="scene spacing=2")}
        changed = {"cell": CellReport("cell", workload="scene spacing=1")}
        legacy = {"cell": CellReport("cell")}

        self.assertEqual(
            changed_workload_cells(base, changed),
            {"cell": ("scene spacing=2", "scene spacing=1")},
        )
        self.assertEqual(changed_workload_cells(base, base), {})
        self.assertEqual(changed_workload_cells(legacy, changed), {})


class GpuReportParserTest(unittest.TestCase):
    def parse(self, rows):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "profile.txt"
            path.write_text("--- GPU stage timing ---\n" + rows + "\n=== END REPORT ===\n")
            return parse_report(path, "fixture").gpu_stages

    def test_sampled_columns_preserve_min_max_and_count(self):
        rows = self.parse(
            "Stage Avg(ms) Min(ms) Max(ms) Samples\n"
            "voxelSunFaces 1.250 0.500 3.750 299\n"
            "computeSunShadow 0.000 0.000 0.000 299"
        )
        self.assertEqual(len(rows), 2)
        self.assertEqual(rows[0].name, "voxelSunFaces")
        self.assertEqual((rows[0].avg_ms, rows[0].min_ms, rows[0].max_ms), (1.25, 0.5, 3.75))
        self.assertEqual(rows[0].samples, 299)
        self.assertEqual(rows[1].avg_ms, 0.0)

    def test_legacy_columns_do_not_invent_samples(self):
        rows = self.parse("Stage Avg(ms) Max(ms)\nvoxelStage1 1.250 3.750")
        self.assertEqual(len(rows), 1)
        self.assertEqual((rows[0].avg_ms, rows[0].max_ms), (1.25, 3.75))
        self.assertIsNone(rows[0].min_ms)
        self.assertIsNone(rows[0].samples)

    def test_cardinal_election_stays_separate_from_raster_and_per_axis_rows(self):
        rows = self.parse(
            "Stage Avg(ms) Min(ms) Max(ms) Samples\n"
            "voxelStage1 28.0 27.0 29.0 100\n"
            "voxelCardinalElect 24.0 23.0 25.0 80\n"
            "voxelStage2 25.0 24.0 26.0 100\n"
            "voxelPerAxisFinalize 3.0 2.0 4.0 20"
        )
        self.assertEqual([(row.name, row.avg_ms, row.samples) for row in rows], [
            ("voxelStage1", 28.0, 100),
            ("voxelCardinalElect", 24.0, 80),
            ("voxelStage2", 25.0, 100),
            ("voxelPerAxisFinalize", 3.0, 20),
        ])

    def test_mixed_cull_units_cannot_produce_a_delta(self):
        before = CellReport("fixture")
        after = CellReport("fixture")
        before.cull.samples = after.cull.samples = 1
        before.cull.ratio = 3.0
        after.cull.ratio = 1.0
        after.cull.avg_axis_entries = 30
        report = render_markdown(
            Path("before"), Path("after"), {"fixture": before},
            {"fixture": after}, 5, 5, False, False
        )
        self.assertIn("incompatible count units", report)
        self.assertNotIn("-200.0pp", report)

    def test_head_only_cells_include_frame_readings(self):
        added = CellReport("target=IRLuaPerfGridEval,grid=16")
        added.frame.avg = 12.5
        added.frame.p99 = 14.75
        report = render_markdown(
            Path("before"), Path("after"), {}, {added.cell_id: added},
            5, 5, False, False
        )
        self.assertIn("only in head:", report)
        self.assertIn("frame avg 12.500 ms, p99 14.750 ms", report)

    def test_axis_work_is_separate_from_unique_survivors(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "profile.txt"
            path.write_text(
                "--- Voxel cull stats ---\n"
                "Visible 5768.0 5768 12\nTotal 32768.0 32768 12\n"
                "AxisEntries 6144.0 6144 12\n"
            )
            cull = parse_report(path, "fixture").cull
            self.assertEqual(cull.avg_visible, 5768)
            self.assertEqual(cull.avg_axis_entries, 6144)
            self.assertEqual(cull.max_axis_entries, 6144)
            path.write_text("--- Voxel cull stats ---\nVisible 6144.0 6144 12\n")
            self.assertIsNone(parse_report(path, "legacy").cull.avg_axis_entries)

    def test_frame_gpu_is_separate_and_preserves_unavailability(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "profile.txt"
            path.write_text(
                "--- GPU stage timing ---\ncell 1.0 0.5 2.0 8\n"
                "--- GPU frame timing ---\n"
                "Coverage: supported=1 attempted=10 valid=8 invalid=2 commandBuffers=16\n"
                "envelope 8.000 6.000 10.000 8\ncommandBufferSpans 5.000 4.000 7.000 8\n"
            )
            report = parse_report(path, "native")
            self.assertEqual([m.name for m in report.gpu_stages], ["cell"])
            self.assertEqual(report.gpu_frame.metrics[0].avg_ms, 8.0)
            self.assertEqual(report.gpu_frame.metrics[1].avg_ms, 5.0)
            self.assertEqual((report.gpu_frame.valid, report.gpu_frame.invalid,
                              report.gpu_frame.command_buffers), (8, 2, 16))
            path.write_text("--- GPU frame timing ---\n"
                            "Coverage: supported=0 attempted=0 valid=0 invalid=0 "
                            "commandBuffers=0\n")
            unavailable = parse_report(path, "unsupported").gpu_frame
            self.assertIs(unavailable.supported, False)
            self.assertEqual(unavailable.metrics, [])
            path.write_text("--- GPU stage timing ---\n")
            self.assertIsNone(parse_report(path, "legacy").gpu_frame.supported)

    def test_update_ticks_are_read_and_absence_is_not_zero(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "profile.txt"
            path.write_text("Update ticks: avg=3.1/frame  max=7\n")
            report = parse_report(path, "fixture")
            self.assertEqual((report.update_ticks_avg, report.update_ticks_max), (3.1, 7))
            path.write_text("--- GPU stage timing ---\n")
            self.assertIsNone(parse_report(path, "legacy").update_ticks_avg)

    def test_other_sections_cannot_become_gpu_rows(self):
        rows = self.parse(
            "voxelStage1 1.250 0.500 3.750 299\n"
            "--- CPU phase timing ---\nClear 0.004 0.035 300"
        )
        self.assertEqual([row.name for row in rows], ["voxelStage1"])


WITNESSED_REPORT = (
    "=== PROFILE REPORT (8 frames) ===\n"
    "Frame time:   avg=30.00ms   p50=19.00ms   p95=102.00ms   p99=102.00ms   "
    "min=18.00ms   max=102.00ms\n"
    "Steady frame time (first 2 of 8 frames excluded):   avg=19.17ms   p50=19.00ms   "
    "p95=21.00ms   p99=21.00ms   min=18.00ms   max=21.00ms\n"
    "Update ticks: avg=1.2/frame  max=6\n"
    "Entity count: 262321 (42 archetypes)\n"
    "--- GPU stage timing ---\n"
    "voxelStage1 1.000 0.500 2.000 8\n"
    "--- Run witness ---\n"
    "Camera yaw: first=-135.000deg last=-135.000deg travel=0.000deg samples=8\n"
    "Camera zoom: first=4.000 last=4.000\n"
    "Camera zoom range: min=4.000 max=4.000\n"
    "Camera pivot: explicit focus on 8 of 8 frames\n"
    "Per-axis overflow: maxEntries=630842 maxDropped=7 cap=1048576 samples=8\n"
    "Voxel record upload bytes: first=12000000 laterMean=0.0 laterMax=0 frames=8\n"
    "Voxel mask upload bytes: first=125000 laterMean=4.5 laterMax=36 frames=8\n"
    "Per-axis store: maxDropped=11\n"
    "Chunk gate: admitted=800 tested=1600 total=2000 max_frame_admitted=120 "
    "max_frame_total=250 frames=8\n"
    "Chunk gate sun faces: admitted=960 frames=6\n"
    "\n"
    "--- Static residents ---\n"
    "Population: static=990000 settling=0 settled=990000\n"
    "Transitions: promoted=990000 thawed=3 resettled=2 restarted=1 held=4 held_by_global=5 "
    "refused=6\n"
    "Transition cost: promotion_ms_max=2.250 drain_ms_max=3.500\n"
    "Position upload: bytes=1280000 max_frame_bytes=160000 frames=8 of 8\n"
    "Position copies: total=80 max_frame=10\n"
    "Cull bounds: slots_rebuilt=4096 max_frame_slots=512 frames=7 of 8\n"
    "Cull bounds camera/full rebuild: slots=3072 frames=2 of 8\n"
    "Cull writes: notifications=12 frames=6 of 8\n"
    "\n"
    "--- Frame times (ms, in order) ---\n"
    "102.000 32.000 21.000 20.000 19.000\n"
    "19.000 18.000 18.000\n"
    "\n"
    "--- Update ticks (per frame, in order) ---\n"
    "8 8 2 1 1\n"
    "1 1 0\n"
    "\n"
    "=== END REPORT ===\n"
)

CULL_SECTION = (
    "--- Voxel cull stats ---\n"
    "Visible              5000.0           5000          8\n"
    "Feeder                120.0            120          8\n"
    "\n"
)


class RunWitnessParserTest(unittest.TestCase):
    def parse(self, text):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "profile.txt"
            path.write_text(text)
            return parse_report(path, "fixture")

    def test_witness_steady_line_and_series_are_read(self):
        report = self.parse(WITNESSED_REPORT)
        witness = report.witness
        self.assertEqual(
            (witness.yaw_first_deg, witness.yaw_last_deg, witness.yaw_travel_deg),
            (-135.0, -135.0, 0.0),
        )
        self.assertEqual(
            (witness.pose_samples, witness.zoom_first, witness.zoom_last), (8, 4.0, 4.0)
        )
        self.assertEqual((witness.zoom_min, witness.zoom_max), (4.0, 4.0))
        self.assertEqual(
            (witness.overflow_max_entries, witness.overflow_max_dropped,
             witness.overflow_cap, witness.overflow_samples),
            (630842, 7, 1048576, 8),
        )
        self.assertEqual(witness.store_max_dropped, 11)
        self.assertEqual((report.frame.p99, report.steady_frame.p99), (102.0, 21.0))
        self.assertEqual(witness.explicit_pivot_samples, 8)
        record, mask = witness.voxel_uploads["record"], witness.voxel_uploads["mask"]
        self.assertEqual(
            (record.first_frame_bytes, record.later_mean_bytes, record.later_max_bytes,
             record.frames),
            (12000000, 0.0, 0, 8),
        )
        self.assertEqual((mask.first_frame_bytes, mask.later_mean_bytes, mask.later_max_bytes),
                         (125000, 4.5, 36))
        self.assertEqual(report.warmup_frames, 2)
        self.assertEqual(len(report.frame_times_ms), 8)
        self.assertEqual(report.frame_update_ticks, [8, 8, 2, 1, 1, 1, 1, 0])
        self.assertEqual(report.steady_frame_times_ms(), [21.0, 20.0, 19.0, 19.0, 18.0, 18.0])
        # The series must not leak into the stage table above it.
        self.assertEqual([stage.name for stage in report.gpu_stages], ["voxelStage1"])

    def test_chunk_gate_lines_are_read(self):
        witness = self.parse(WITNESSED_REPORT).witness
        self.assertEqual(witness.chunk_gate, ChunkGate(
            admitted=800, tested=1600, total=2000, max_frame_admitted=120,
            max_frame_total=250, frames=8))
        self.assertEqual(witness.sun_face_chunk_gate, SunFaceChunkGate(admitted=960, frames=6))

    def test_a_report_without_the_chunk_gate_lines_reads_absent_never_zero(self):
        lines = [line for line in WITNESSED_REPORT.splitlines(keepends=True)
                 if not line.startswith("Chunk gate")]
        report = self.parse(CULL_SECTION + "".join(lines))
        self.assertIsNone(report.witness.chunk_gate)
        self.assertIsNone(report.witness.sun_face_chunk_gate)
        self.assertIsNone(report.slots_per_survivor())
        # The lines around the removed ones still parse.
        self.assertEqual(report.witness.store_max_dropped, 11)
        self.assertEqual(report.static_residents.settled, 990000)

    def test_slots_per_survivor_needs_the_cull_stats(self):
        # 800 chunks over 8 frames admit 25,600 slots a frame; 5,120 survive.
        self.assertEqual(self.parse(CULL_SECTION + WITNESSED_REPORT).slots_per_survivor(), 5.0)
        self.assertIsNone(self.parse(WITNESSED_REPORT).slots_per_survivor())
        idle = WITNESSED_REPORT.replace("total=250 frames=8", "total=250 frames=0")
        self.assertIsNone(self.parse(CULL_SECTION + idle).slots_per_survivor())

    def test_the_chunk_size_is_the_engines(self):
        header = (
            Path(__file__).resolve().parents[2]
            / "engine/render/include/irreden/render/ir_render_types.hpp"
        ).read_text()
        self.assertRegex(header, rf"\bkVoxelChunkSize = {VOXEL_CHUNK_SLOTS};")

    def test_static_resident_witnesses_are_read(self):
        residents = self.parse(WITNESSED_REPORT).static_residents
        self.assertEqual(
            (residents.static, residents.settling, residents.settled), (990000, 0, 990000)
        )
        self.assertEqual(
            (residents.promoted, residents.thawed, residents.resettled, residents.restarted,
             residents.held, residents.held_by_global, residents.refused),
            (990000, 3, 2, 1, 4, 5, 6),
        )
        self.assertEqual((residents.promotion_ms_max, residents.drain_ms_max), (2.25, 3.5))
        self.assertEqual(
            (residents.position_bytes, residents.position_max_frame_bytes,
             residents.position_upload_frames),
            (1280000, 160000, 8),
        )
        self.assertEqual((residents.position_copies, residents.position_max_frame_copies), (80, 10))
        self.assertEqual(
            (residents.cull_slots, residents.cull_max_frame_slots,
             residents.cull_rebuild_frames, residents.pool_frames),
            (4096, 512, 7, 8),
        )
        self.assertEqual(
            (residents.cull_whole_cache_slots, residents.cull_whole_cache_frames),
            (3072, 2),
        )
        self.assertEqual(
            (residents.cull_write_notifications, residents.cull_write_frames),
            (12, 6),
        )

    def test_a_report_without_the_static_section_reads_absent_never_zero(self):
        text = WITNESSED_REPORT.split("--- Static residents ---")[0] + "=== END REPORT ===\n"
        residents = self.parse(text).static_residents
        self.assertIsNone(residents.settling)
        self.assertIsNone(residents.position_bytes)
        self.assertIsNone(residents.position_copies)
        self.assertIsNone(residents.cull_max_frame_slots)
        self.assertIsNone(residents.cull_write_notifications)

    def test_a_report_without_position_copies_reads_absent_never_zero(self):
        text = WITNESSED_REPORT.replace("Position copies: total=80 max_frame=10\n", "")
        residents = self.parse(text).static_residents
        self.assertIsNone(residents.position_copies)
        self.assertIsNone(residents.position_max_frame_copies)

    def test_the_walked_column_is_read_and_optional(self):
        rows = (
            "--- Per-system timing (by pipeline, then total descending) ---\n"
            "Pipeline System Total(ms) Avg(ms) Min(ms) Max(ms) Calls Entities Walked\n"
            "UPDATE   FogRevealEval   12.00   0.040   0.010   0.200   300   300000000   1000\n"
            "RENDER   UpdateVoxelSetChildren   9.00   0.030   0.010   0.100   300   2000000\n"
        )
        fog, children = self.parse(rows).systems
        self.assertEqual((fog.entities, fog.walked), (300000000, 1000))
        self.assertEqual((children.entities, children.walked), (2000000, None))

    def test_a_report_without_the_sections_reads_absent_never_zero(self):
        report = self.parse(WITNESSED_REPORT.split("--- Run witness ---")[0].replace(
            WITNESSED_REPORT.splitlines()[2] + "\n", ""
        ))
        self.assertIsNone(report.steady_frame)
        self.assertIsNone(report.witness.yaw_first_deg)
        self.assertIsNone(report.witness.overflow_max_dropped)
        self.assertEqual(report.frame_times_ms, [])

    def test_a_pose_line_with_no_samples_reads_absent_never_zero_degrees(self):
        text = WITNESSED_REPORT.replace(
            "first=-135.000deg last=-135.000deg travel=0.000deg samples=8",
            "first=0.000deg last=0.000deg travel=0.000deg samples=0",
        )
        witness = self.parse(text).witness
        self.assertEqual(witness.pose_samples, 0)
        self.assertIsNone(witness.yaw_first_deg)
        self.assertIsNone(witness.yaw_travel_deg)

    def test_zoom_excursions_do_not_disappear_when_endpoints_match(self):
        text = WITNESSED_REPORT.replace("min=4.000 max=4.000", "min=1.000 max=32.000")
        witness = self.parse(text).witness
        self.assertEqual((witness.zoom_first, witness.zoom_last), (4.0, 4.0))
        self.assertEqual((witness.zoom_min, witness.zoom_max), (1.0, 32.0))

    def test_legacy_report_does_not_invent_all_frame_zoom_bounds(self):
        text = WITNESSED_REPORT.replace("Camera zoom range: min=4.000 max=4.000\n", "")
        witness = self.parse(text).witness
        self.assertEqual((witness.zoom_first, witness.zoom_last), (4.0, 4.0))
        self.assertEqual((witness.zoom_min, witness.zoom_max), (None, None))
        self.assertFalse(witness.zoom_range_present)

    def test_malformed_range_is_not_mistaken_for_legacy_absence(self):
        for bounds in ("min=nan max=4.000", "min=4..000 max=4.000", "min=4 max=inf",
                       "min=4", "max=4 min=4"):
            with self.subTest(bounds=bounds):
                text = WITNESSED_REPORT.replace("min=4.000 max=4.000", bounds)
                witness = self.parse(text).witness
                self.assertTrue(witness.zoom_range_present)
                self.assertEqual((witness.zoom_min, witness.zoom_max), (None, None))
                self.assertIn("all-frame", yaw_pose_mismatch(
                    "IRPerfGrid", ["--yaw", "-2.35619449"], witness))

    def test_a_series_shorter_than_the_steady_line_states_pools_nothing(self):
        report = self.parse(WITNESSED_REPORT.replace("19.000 18.000 18.000\n", "19.000\n"))
        self.assertEqual((report.recorded_frames, len(report.frame_times_ms)), (8, 6))
        self.assertEqual(report.steady_frame_times_ms(), [])

    def test_a_series_without_a_stated_warm_up_has_no_steady_frames(self):
        report = self.parse(WITNESSED_REPORT.replace(WITNESSED_REPORT.splitlines()[2] + "\n", ""))
        self.assertEqual(len(report.frame_times_ms), 8)
        self.assertEqual(report.steady_frame_times_ms(), [])

    def test_the_parsed_lines_are_the_lines_the_engine_writes(self):
        # A reworded report line would read as an absent witness in every run.
        writer = (
            Path(__file__).resolve().parents[2] / "engine/profile/src/profile_report.cpp"
        ).read_text()
        for written in (
            '"--- Run witness ---\\n"',
            '"Camera yaw: first=%.3fdeg last=%.3fdeg travel=%.3fdeg samples=%u\\n"',
            '"Camera zoom: first=%.3f last=%.3f\\n"',
            '"Camera zoom range: min=%.3f max=%.3f\\n"',
            '"Camera pivot: explicit focus on %u of %u frames\\n"',
            '"Per-axis overflow: maxEntries=%u maxDropped=%u cap=%u samples=%u\\n"',
            '"Voxel %s upload bytes: first=%llu laterMean=%.1f laterMax=%llu frames=%u\\n"',
            '"Chunk gate: admitted=%llu tested=%llu total=%llu max_frame_admitted=%llu "',
            '"max_frame_total=%llu frames=%u\\n"',
            '"Chunk gate sun faces: admitted=%llu frames=%u\\n"',
            '"--- Static residents ---\\n"',
            '"Population: static=%llu settling=%llu settled=%llu\\n"',
            '"Transitions: promoted=%llu thawed=%llu resettled=%llu restarted=%llu held=%llu "',
            '"held_by_global=%llu refused=%llu\\n"',
            '"Transition cost: promotion_ms_max=%.3f drain_ms_max=%.3f\\n"',
            '"Position upload: bytes=%llu max_frame_bytes=%llu frames=%u of %u\\n"',
            '"Position copies: total=%llu max_frame=%llu\\n"',
            '"Cull bounds: slots_rebuilt=%llu max_frame_slots=%llu frames=%u of %u\\n"',
            '"Cull bounds camera/full rebuild: slots=%llu frames=%u of %u\\n"',
            '"Cull writes: notifications=%llu frames=%u of %u\\n"',
            '"%-8s %-36s %10.2f %9.3f %9.3f %9.3f %7u %10llu %10llu\\n"',
            '"Steady frame time (first %zu of %zu frames excluded):   avg=%.2fms   p50=%.2fms   "',
            '"--- Frame times (ms, in order) ---\\n"',
            '"--- Update ticks (per frame, in order) ---\\n"',
            '"--- Render device counters ---\\n"',
            '"Supported: %u\\n"',
            '"%-36s %14llu %14.3f %14llu\\n"',
            '"GPU process allocation: peak=%llu bytes\\n"',
        ):
            self.assertIn(written, writer)

FRAME_SPLIT_SECTION = (
    "--- Frame decomposition ---\n"
    "Mean over the 8 recorded frames of the Frame time line; the rows add up to the frame "
    "mean.\n"
    "System rows are a pipeline's summed Total(ms) over those frames. GPU is the "
    "commandBufferSpans mean.\n"
    "Pacing is the offscreen pacer's sleep. Remainder is the frame mean minus the other "
    "rows (present() commits and waits outside any system); a negative remainder means the "
    "terms overlap.\n"
    "Term         ms/frame     Share\n"
    "INPUT           0.010      0.02%\n"
    "UPDATE         10.300     22.10%\n"
    "RENDER          6.250     13.41%\n"
    "GPU            18.210     39.07%\n"
    "Pacing          0.000      0.00%\n"
    "Remainder      11.840     25.40%\n"
    "Frame          46.610    100.00%\n"
    "\n"
)


class FrameSplitParserTest(unittest.TestCase):
    def parse(self, text):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "profile.txt"
            path.write_text(text)
            return parse_report(path, "fixture")

    def test_the_section_is_read(self):
        split = self.parse(WITNESSED_REPORT.replace(
            "--- GPU stage timing ---\n", FRAME_SPLIT_SECTION + "--- GPU stage timing ---\n"
        )).frame_split
        self.assertIsNotNone(split)
        self.assertEqual(split.ms["UPDATE"], 10.3)
        self.assertEqual(split.percent["GPU"], 39.07)
        self.assertEqual(split.ms["Frame"], 46.61)
        self.assertFalse(split.gpu_unavailable)
        self.assertFalse(split.remainder_includes_gpu)
        for term in FRAME_SPLIT_TERMS:
            self.assertIn(term, split.ms)

    def test_a_report_without_the_section_reads_absent_never_zeros(self):
        self.assertIsNone(self.parse(WITNESSED_REPORT).frame_split)

    def test_an_unavailable_gpu_row_is_not_a_zero_and_marks_the_remainder(self):
        section = FRAME_SPLIT_SECTION.replace(
            "GPU            18.210     39.07%\n", "GPU         unavailable\n"
        ).replace("25.40%\n", "25.40%  includes GPU time\n")
        split = self.parse(section + "=== END REPORT ===\n").frame_split
        self.assertTrue(split.gpu_unavailable)
        self.assertNotIn("GPU", split.ms)
        self.assertTrue(split.remainder_includes_gpu)

    def test_prose_lines_are_not_rows(self):
        split = self.parse(FRAME_SPLIT_SECTION + "=== END REPORT ===\n").frame_split
        self.assertEqual(sorted(split.ms), sorted((*FRAME_SPLIT_TERMS, "Frame")))

    def test_the_parsed_lines_are_the_lines_the_engine_writes(self):
        root = Path(__file__).resolve().parents[2]
        writer = (root / "engine/profile/src/profile_report.cpp").read_text()
        for written in (
            '"--- Frame decomposition ---\\n"',
            '"%-10s %10.3f %8.2f%%%s\\n"',
            '"%-10s %10s\\n"',
            '"  includes GPU time"',
            '"unavailable"',
        ):
            self.assertIn(written, writer)
        for label in ("Remainder", "Pacing", "Frame", "GPU"):
            self.assertIn(f'"{label}"', writer)
        for pipeline in ("INPUT", "UPDATE", "RENDER"):
            self.assertIn(f'"{pipeline}"', writer)


NEW_FORMAT_STAGES = (
    "--- GPU frame timing ---\n"
    "Metric Avg(ms) Min(ms) Max(ms) Samples\n"
    "commandBufferSpans 18.300 17.900 32.100 120\n"
    "\n"
    "--- GPU stage timing ---\n"
    "Format: exclusive+window\n"
    "Avg/Min/Max(ms) are exclusive time, while the stage's own encoders executed: the "
    "stage's cost.\n"
    "Window(ms) spans its first encoder's start to its last encoder's end and includes "
    "other stages' work; it is not a cost.\n"
    "Samples counts invocations with exclusive time; WindowOnly counts invocations with a "
    "window only.\n"
    "Each row is one sampled invocation per frame, not a frame total for a stage run on "
    "several canvases.\n"
    "Stage                                  Avg(ms)   Min(ms)   Max(ms) Samples Window(ms) "
    "WindowOnly\n"
    "computeLightVolume                       0.445     0.231     0.759     119      8.855"
    "          0\n"
    "voxelStage1                              5.103     5.000     5.300     117      5.104"
    "          2\n"
    "voxelPerAxisOverflow                         -         -         -       0     15.852"
    "        119 window-only\n"
    "Exclusive sum: 5.548 ms; commandBufferSpans: 18.300 ms (30.3%)\n"
    "\n"
    "=== END REPORT ===\n"
)

OLD_FORMAT_STAGES = (
    "--- GPU stage timing ---\n"
    "Stage                                  Avg(ms)   Min(ms)   Max(ms) Samples\n"
    "computeLightVolume                      17.060    16.900    17.300     299\n"
    "voxelStage1                              5.120     5.000     5.300     299\n"
    "\n"
    "=== END REPORT ===\n"
)


DEVICE_COUNTER_REPORT = (
    "--- Render device counters ---\n"
    "Supported: 1\n"
    "Counter                                       Total   Steady/frame      Max/frame\n"
    "bufferPartialWriteAllocations                    12          0.000              7\n"
    "bufferStagedPatches                            2250          7.500             16\n"
    "GPU process allocation: peak=734003200 bytes\n"
    "\n"
    "--- GPU stage timing ---\n"
    "voxelStage1 1.000 0.500 2.000 8\n"
    "=== END REPORT ===\n"
)


class ExclusiveStageFormatTest(unittest.TestCase):
    def parse(self, text, cell_id="fixture"):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "profile.txt"
            path.write_text(text)
            return parse_report(path, cell_id)

    def test_new_format_reads_exclusive_as_the_cost_and_keeps_the_window(self):
        report = self.parse(NEW_FORMAT_STAGES)
        self.assertEqual(report.gpu_stage_format, GPU_STAGE_FORMAT_EXCLUSIVE)
        light = report.gpu_by_name("computeLightVolume")
        self.assertEqual((light.avg_ms, light.min_ms, light.max_ms), (0.445, 0.231, 0.759))
        self.assertEqual((light.samples, light.window_ms, light.window_only), (119, 8.855, 0))
        raster = report.gpu_by_name("voxelStage1")
        self.assertEqual((raster.samples, raster.window_only), (117, 2))
        self.assertAlmostEqual(report.gpu_exclusive_sum_ms, 5.548)
        # The frame metric table above the stage table is not read as stages.
        self.assertEqual([m.name for m in report.gpu_frame.metrics], ["commandBufferSpans"])

    def test_a_window_only_row_is_marked_and_never_read_as_a_cost(self):
        report = self.parse(NEW_FORMAT_STAGES)
        self.assertIsNone(report.gpu_by_name("voxelPerAxisOverflow"))
        self.assertEqual([s.name for s in report.gpu_stages], ["computeLightVolume", "voxelStage1"])
        (window_only,) = report.gpu_window_only_stages
        self.assertEqual(window_only.name, "voxelPerAxisOverflow")
        self.assertEqual((window_only.samples, window_only.window_ms, window_only.window_only),
                         (0, 15.852, 119))

    def test_old_format_still_parses_and_is_identified_as_windows(self):
        report = self.parse(OLD_FORMAT_STAGES)
        self.assertEqual(report.gpu_stage_format, GPU_STAGE_FORMAT_WINDOW)
        light = report.gpu_by_name("computeLightVolume")
        self.assertEqual((light.avg_ms, light.samples), (17.06, 299))
        self.assertIsNone(light.window_ms)
        self.assertIsNone(report.gpu_exclusive_sum_ms)

    def test_a_report_with_no_stage_rows_has_no_format(self):
        self.assertIsNone(self.parse("=== END REPORT ===\n").gpu_stage_format)

    def test_comparing_across_formats_prints_deltas_without_marks(self):
        base = {"cell": self.parse(OLD_FORMAT_STAGES, "cell")}
        head = {"cell": self.parse(NEW_FORMAT_STAGES, "cell")}
        text = render_markdown(Path("base"), Path("head"), base, head, 5.0, 5.0, True, False)
        section = text.split("## GPU stage timing")[1]
        self.assertIn("carry no stage marks: `cell`", section)
        self.assertIn("17.06→0.45", section)
        self.assertIn("5.12→5.10", section)
        stage_row = next(line for line in section.splitlines() if line.startswith("| `cell`"))
        self.assertNotIn("⚠", stage_row)
        self.assertNotIn("↓", stage_row)

    def test_comparing_within_one_format_keeps_marks(self):
        base = {"cell": self.parse(OLD_FORMAT_STAGES, "cell")}
        faster = OLD_FORMAT_STAGES.replace("17.060", "8.000")
        head = {"cell": self.parse(faster, "cell")}
        text = render_markdown(Path("base"), Path("head"), base, head, 5.0, 5.0, True, False)
        section = text.split("## GPU stage timing")[1]
        self.assertNotIn("carry no stage marks", section)
        stage_row = next(line for line in section.splitlines() if line.startswith("| `cell`"))
        self.assertIn("17.06→8.00 ↓", stage_row)

    def test_the_parsed_stage_lines_are_the_lines_the_engine_writes(self):
        root = Path(__file__).resolve().parents[2]
        writer = (root / "engine/profile/src/profile_report.cpp").read_text()
        header = (root / "engine/profile/include/irreden/profile/profile_report.hpp").read_text()
        self.assertIn(f'kGpuStageReportFormat = "{GPU_STAGE_FORMAT_EXCLUSIVE}"', header)
        for written in (
            '"Format: %s\\n"',
            '"%-36s %9s %9s %9s %7u %10.3f %10u window-only\\n"',
            '"%-36s %9.3f %9.3f %9.3f %7u %10.3f %10u\\n"',
            '"Exclusive sum: %.3f ms; commandBufferSpans: %.3f ms (%.1f%%)\\n"',
            '"Exclusive sum: %.3f ms; commandBufferSpans: unavailable\\n"',
        ):
            self.assertIn(written, writer)


class DeviceCounterParserTest(unittest.TestCase):
    def parse(self, text):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "profile.txt"
            path.write_text(text)
            return parse_report(path, "fixture")

    def test_counter_rows_support_and_peak_are_read(self):
        report = self.parse(DEVICE_COUNTER_REPORT)
        self.assertTrue(report.device_counters_supported)
        self.assertEqual(sorted(report.device_counters),
                         ["bufferPartialWriteAllocations", "bufferStagedPatches"])
        staged = report.device_counters["bufferStagedPatches"]
        self.assertEqual((staged.total, staged.steady_per_frame, staged.max_per_frame),
                         (2250, 7.5, 16))
        self.assertEqual(report.gpu_process_peak_bytes, 734003200)
        self.assertEqual([stage.name for stage in report.gpu_stages], ["voxelStage1"])

    def test_an_unsupported_backend_reads_false_not_absent(self):
        report = self.parse(DEVICE_COUNTER_REPORT.replace("Supported: 1", "Supported: 0"))
        self.assertIs(report.device_counters_supported, False)

    def test_a_report_without_the_section_reads_absent_never_zero(self):
        report = self.parse("--- GPU stage timing ---\nvoxelStage1 1.000 0.500 2.000 8\n")
        self.assertIsNone(report.device_counters_supported)
        self.assertEqual(report.device_counters, {})
        self.assertIsNone(report.gpu_process_peak_bytes)


INPUT_LATENCY_SECTION = (
    "--- Input latency ---\n"
    "End event: gpu-complete\n"
    "input_to_present runs from the frame's last OS-event poll to the end event; "
    "cursor_to_present\n"
    "from RENDER's cursor sample; submit_to_present from the frame's last commit.\n"
    "frame_start_to_submit is the frame's CPU time, from its loop iteration's start to that "
    "commit.\n"
    "Steady frames: 6 (first 2 of 8 excluded) samples=5\n"
    "input_to_present_ms: mean=12.000 p99=14.000 max=14.000\n"
    "cursor_to_present_ms: mean=8.000 p99=10.000 max=10.000\n"
    "frame_start_to_submit_ms: mean=4.000 p99=4.000 max=4.000\n"
    "submit_to_present_ms: mean=2.000 p99=2.000 max=2.000\n"
    "Frames in flight at frame start: max=0\n"
    "Steady frame start cores: 0=2 4=3 of 5\n"
    "Steady efficiency-core starts: 2/5 (40.00%) cores=0-3\n"
    "End observed by the CPU after the end event: mean=0.050ms max=0.050ms; "
    "clock mapping error <= 0.0001ms\n"
    "\n"
)
PRESENTED_DRAWABLE_ROWS = (
    "presented_drawable_wait is the frame's drawable acquisition, inside "
    "frame_start_to_submit, over steady frames that acquired one;\n"
    "frame_cpu_work is frame_start_to_submit less the same frame's wait, over steady "
    "frames that acquired and ended:\n"
    "elapsed time, not on-CPU time, and not the overlap predictor's CPU sample.\n"
    "presented_drawable_wait_ms: mean=1.500 p99=3.000 max=3.500\n"
    "frame_cpu_work_ms: mean=2.500 p99=2.750 max=2.900\n"
    "Presented drawable wait samples: 6 cpu_work_samples=5\n"
)
PRESENTED_INPUT_LATENCY_SECTION = INPUT_LATENCY_SECTION.replace(
    "submit_to_present_ms: mean=2.000 p99=2.000 max=2.000\n",
    "submit_to_present_ms: mean=2.000 p99=2.000 max=2.000\n" + PRESENTED_DRAWABLE_ROWS,
)
INPUT_LATENCY_SERIES = (
    "--- Input to present (ms, in order; - = no end) ---\n"
    "100.000 100.000 10.000 12.000 - 14.000 10.000 14.000\n"
    "\n"
)


class InputLatencyParserTest(unittest.TestCase):
    def parse(self, text):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "profile.txt"
            path.write_text(text + "=== END REPORT ===\n")
            return parse_report(path, "fixture")

    def test_the_section_and_series_are_read(self):
        latency = self.parse(INPUT_LATENCY_SECTION + INPUT_LATENCY_SERIES).input_latency
        self.assertTrue(latency.measured)
        self.assertEqual(latency.end_event, "gpu-complete")
        self.assertEqual((latency.steady_frames, latency.samples), (6, 5))
        self.assertEqual(sorted(latency.metrics), sorted(
            ("input_to_present", "cursor_to_present", "frame_start_to_submit",
             "submit_to_present")))
        metric = latency.metrics["input_to_present"]
        self.assertEqual((metric.mean, metric.p99, metric.max_), (12.0, 14.0, 14.0))
        self.assertEqual(latency.max_frames_in_flight, 0)
        self.assertEqual(latency.start_core_histogram, {0: 2, 4: 3})
        self.assertAlmostEqual(latency.efficiency_start_share, 0.4)
        self.assertEqual(latency.efficiency_core_ids, "0-3")
        self.assertEqual(latency.observed_lag_mean_ms, 0.05)
        self.assertEqual(latency.clock_mapping_error_ms, 0.0001)
        self.assertEqual(latency.series, [100.0, 100.0, 10.0, 12.0, None, 14.0, 10.0, 14.0])

    def test_frame_overlap_records_after_the_series_stay_out_of_it(self):
        records = (
            "--- Frame overlap records (per frame, in order; - = absent) ---\n"
            "frame frame_ms updates staged_bytes in_flight_at_start start\n"
            "0 16.0000 1 0 0 joined\n"
            "\n"
        )
        section = INPUT_LATENCY_SECTION.replace(
            "Frames in flight at frame start: max=0\n",
            "Frames in flight at frame start: max=0\n"
            "Steady frame overlap starts: joined=6 unpaced=0 short=0 long=0 of 6\n",
        )
        latency = self.parse(section + INPUT_LATENCY_SERIES + records).input_latency
        self.assertEqual(latency.series, [100.0, 100.0, 10.0, 12.0, None, 14.0, 10.0, 14.0])
        self.assertEqual(latency.max_frames_in_flight, 0)
        self.assertEqual(latency.metrics["input_to_present"].mean, 12.0)

    def test_a_presented_run_reads_its_drawable_wait_and_cpu_work(self):
        latency = self.parse(PRESENTED_INPUT_LATENCY_SECTION).input_latency
        wait = latency.metrics["presented_drawable_wait"]
        self.assertEqual((wait.mean, wait.p99, wait.max_), (1.5, 3.0, 3.5))
        work = latency.metrics["frame_cpu_work"]
        self.assertEqual((work.mean, work.p99, work.max_), (2.5, 2.75, 2.9))
        self.assertEqual((latency.drawable_wait_samples, latency.cpu_work_samples), (6, 5))
        self.assertEqual(latency.metrics["frame_start_to_submit"].mean, 4.0)
        self.assertEqual(latency.max_frames_in_flight, 0)

    def test_a_run_without_drawable_rows_reads_absent_never_zero(self):
        latency = self.parse(INPUT_LATENCY_SECTION).input_latency
        self.assertNotIn("presented_drawable_wait", latency.metrics)
        self.assertNotIn("frame_cpu_work", latency.metrics)
        self.assertIsNone(latency.drawable_wait_samples)
        self.assertIsNone(latency.cpu_work_samples)

    def test_an_unmeasured_device_reads_not_measured_never_zero(self):
        latency = self.parse(
            "--- Input latency ---\nEnd event: not measured\n"
            "Frames in flight at frame start: not measured\n\n"
        ).input_latency
        self.assertFalse(latency.measured)
        self.assertIsNone(latency.max_frames_in_flight)
        self.assertIsNone(latency.samples)
        self.assertEqual(latency.metrics, {})

    def test_a_report_without_the_section_reads_absent(self):
        self.assertIsNone(self.parse(WITNESSED_REPORT).input_latency)

    def test_the_parsed_lines_are_the_lines_the_engine_writes(self):
        root = Path(__file__).resolve().parents[2]
        writer = (root / "engine/profile/src/profile_report.cpp").read_text()
        for written in (
            '"--- Input latency ---\\n"',
            '"End event: %s\\n"',
            '"gpu-complete"',
            '"presented"',
            '"not measured"',
            '"Steady frames: %zu (first %zu of %zu excluded) samples=%zu\\n"',
            '"%s: mean=%.3f p99=%.3f max=%.3f\\n"',
            '"Frames in flight at frame start: not measured\\n\\n"',
            '"Frames in flight at frame start: max=%u\\n"',
            '"Steady frame start cores:"',
            '"Steady efficiency-core starts: %zu/%zu (%.2f%%) cores="',
            '"End observed by the CPU after the end event: mean=%.3fms max=%.3fms; "',
            '"clock mapping error <= %.4fms\\n\\n"',
            '"--- Input to present (ms, in order; - = no end) ---\\n"',
            '"Presented drawable wait samples: %zu cpu_work_samples=%zu\\n"',
        ):
            self.assertIn(written, writer)
        for name in ("input_to_present", "cursor_to_present", "frame_start_to_submit",
                     "submit_to_present", "presented_drawable_wait", "frame_cpu_work"):
            self.assertIn(f'"{name}_ms"', writer)


if __name__ == "__main__":
    unittest.main()
