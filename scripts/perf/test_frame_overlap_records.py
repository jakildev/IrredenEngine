#!/usr/bin/env python3
"""Tests for frame_overlap_records: the parser reads the report writer's rows
(fixture text matches test/profile/profile_report_test.cpp's expected lines),
absent fields stay None, and the summary splits steady frames by start mode,
core class and staging."""

import unittest

from frame_overlap_records import parse_cores, parse_records, reported_efficiency_cores, summarize

HEADER = (
    "--- Frame overlap records (per frame, in order; - = absent) ---\n"
    "frame frame_ms updates staged_bytes in_flight_at_start start cpu_est_ms gpu_est_ms "
    "lead_ms start_wait_ms start_wait_completed input_wait_ms input_waits start_core "
    "drawable_wait_ms cpu_sample_ms cpu_est_after_ms on_cpu_ms submit_join_ms "
    "serialize_join_ms cpu_bound left_in_flight present_core start_to_submit_ms "
    "input_to_present_ms\n"
)
WRITER_ROWS = (
    "0 16.0000 1 0 0 - - - - - - - - - - - - - - - - - - 4.0000 10.0000\n"
    "1 16.0000 0 16 0 joined - - - 3.5000 0 0.0000 0 5 0.2500 0.5000 0.5000 0.4000 "
    "0.0000 10.0000 0 0 6 4.0000 12.0000\n"
    "2 16.0000 1 2048 1 short 0.6000 11.0000 0.1140 9.0000 1 0.0200 1 2 - 1.2500 "
    "0.6650 1.0000 0.1250 0.0000 0 1 3 - -\n"
    "3 16.0000 1 4 1 long 2.0000 11.0000 1.1000 4.0000 0 0.0000 0 - - - - - - - - - - "
    "4.0000 12.0000\n"
)


def row(frame, start, core, on_cpu, staged, latency):
    return (
        f"{frame} 11.0000 1 {staged} 1 {start} 0.5000 11.0000 0.1000 9.0000 0 0.0000 0 "
        f"{core} 0.0100 {on_cpu:.4f} 0.5000 {on_cpu:.4f} 0.0000 0.0000 0 1 {core} "
        f"1.0000 {latency:.4f}\n"
    )


class ParseTest(unittest.TestCase):
    def test_reads_the_writers_rows_with_absent_fields_as_none(self):
        records = parse_records("=== PROFILE REPORT ===\n" + HEADER + WRITER_ROWS + "\n")
        self.assertEqual(len(records), 4)
        self.assertIsNone(records[0]["start"])
        self.assertIsNone(records[0]["drawable_wait_ms"])
        self.assertEqual(records[0]["input_to_present_ms"], 10.0)
        self.assertEqual(records[1]["start"], "joined")
        self.assertIsNone(records[1]["cpu_est_ms"])
        self.assertEqual(records[1]["start_core"], 5)
        self.assertEqual(records[1]["drawable_wait_ms"], 0.25)
        self.assertEqual(records[2]["staged_bytes"], 2048)
        self.assertEqual(records[2]["lead_ms"], 0.114)
        self.assertIsNone(records[2]["input_to_present_ms"])
        self.assertEqual(records[3]["start"], "long")
        self.assertIsNone(records[3]["start_core"])
        self.assertIsNone(records[3]["cpu_sample_ms"])
        self.assertEqual(records[3]["start_to_submit_ms"], 4.0)

    def test_a_report_without_the_section_has_no_records(self):
        self.assertEqual(parse_records("=== PROFILE REPORT ===\n=== END REPORT ===\n"), [])

    def test_a_row_with_the_wrong_field_count_is_an_error(self):
        with self.assertRaises(ValueError):
            parse_records(HEADER + "0 16.0000 1\n")

    def test_fewer_rows_than_timed_frames_is_an_error(self):
        with self.assertRaises(ValueError):
            parse_records("=== PROFILE REPORT (5 frames) ===\n" + HEADER + WRITER_ROWS + "\n")

    def test_rows_for_every_timed_frame_parse(self):
        text = "=== PROFILE REPORT (4 frames) ===\n" + HEADER + WRITER_ROWS + "\n"
        self.assertEqual(len(parse_records(text)), 4)

    def test_core_lists_take_ranges_and_singles(self):
        self.assertEqual(parse_cores("0-3"), frozenset({0, 1, 2, 3}))
        self.assertEqual(parse_cores("0,2, 5-6"), frozenset({0, 2, 5, 6}))

    def test_the_report_supplies_validated_efficiency_cores(self):
        text = "Steady efficiency-core starts: 2/5 (40.00%) cores=0-3\n"
        self.assertEqual(reported_efficiency_cores(text), frozenset({0, 1, 2, 3}))
        self.assertIsNone(
            reported_efficiency_cores("Steady efficiency-core starts: not measured\n")
        )


class SummarizeTest(unittest.TestCase):
    def test_splits_steady_frames_by_mode_core_class_and_staging(self):
        # Four warm-up frames precede twelve steady ones: six on a performance
        # core, three of them high-staging, and six on an efficiency core.
        rows = [row(i, "long", 1, 9.0, 0, 99.0) for i in range(4)]
        rows += [row(4 + i, "short", 6, 0.5, 100 if i < 3 else 5000, 15.0) for i in range(6)]
        rows += [row(10 + i, "long", 2, 1.5, 100 if i < 3 else 5000, 16.0) for i in range(6)]
        summary = summarize(parse_records(HEADER + "".join(rows)), frozenset({0, 1, 2, 3}))

        self.assertEqual(summary["steady_frames"], 12)
        self.assertEqual(summary["start_modes"], {"joined": 0, "unpaced": 0, "short": 6, "long": 6})
        self.assertAlmostEqual(summary["long_lead_share"], 0.5)
        self.assertAlmostEqual(summary["efficiency_start_share"], 0.5)
        self.assertAlmostEqual(summary["by_core_class"]["performance"]["on_cpu_ms"], 0.5)
        self.assertAlmostEqual(summary["by_core_class"]["efficiency"]["on_cpu_ms"], 1.5)
        self.assertAlmostEqual(summary["input_to_present_ms"], 15.5)
        self.assertEqual(summary["median_staged_bytes"], 5000)
        split = summary["by_core_class_and_staging"]
        self.assertEqual(split["performance/low"]["frames"], 3)
        self.assertEqual(split["performance/high"]["frames"], 3)
        self.assertAlmostEqual(split["efficiency/high"]["on_cpu_ms"], 1.5)


if __name__ == "__main__":
    unittest.main()
