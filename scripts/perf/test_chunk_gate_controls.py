import unittest
from types import SimpleNamespace

from chunk_gate_controls import COMMON, cases, verify_reports


def report(order, admitted, total, visible=7.0, bytes_=1):
    return SimpleNamespace(
        entity_count=1_000_000,
        workload=f"perf_grid spawn_order={order}",
        cull=SimpleNamespace(avg_visible=visible, avg_feeder=2.0),
        witness=SimpleNamespace(
            chunk_gate=SimpleNamespace(admitted=admitted, total=total, frames=60)
        ),
        static_residents=SimpleNamespace(position_bytes=bytes_),
    )


def valid_reports():
    reports = {}
    for name in cases():
        order = "scattered" if "-scattered-" in name else "grid"
        reports[name] = report(
            order,
            100 if order == "scattered" else 80,
            100,
            bytes_=2 if order == "scattered" and name.endswith("moving") else 1,
        )
    return reports


class ChunkGateControlsTest(unittest.TestCase):
    def test_cases_cover_all_orders_zooms_motion_and_profiling(self):
        selected = cases()
        self.assertEqual(len(selected), 12)
        self.assertEqual(
            selected["profiling-on-scattered-zoom16-frozen"][:2],
            ["--config-preset", "configs/perf/million-scattered.lua"],
        )
        self.assertEqual(selected["profiling-off-grid-zoom4-frozen"][-1], "--wave-freeze")
        self.assertNotIn("--wave-freeze", selected["profiling-on-grid-zoom16-moving"])
        self.assertEqual(COMMON[-2:], ["--yaw", "0.785398163"])

    def test_verifier_accepts_the_control_matrix(self):
        verify_reports(valid_reports())

    def test_verifier_rejects_each_required_difference(self):
        faults = (
            ("profiling-on-grid-zoom4-frozen", "workload", "wrong order"),
            ("profiling-on-scattered-zoom4-frozen", "admitted", 94),
            ("profiling-on-grid-zoom16-frozen", "admitted", 100),
            ("profiling-on-scattered-zoom16-frozen", "visible", 8.0),
            ("profiling-on-scattered-zoom16-moving", "bytes", 1),
        )
        for name, field, value in faults:
            with self.subTest(field=field):
                reports = valid_reports()
                target = reports[name]
                if field == "workload":
                    target.workload = value
                elif field == "admitted":
                    target.witness.chunk_gate.admitted = value
                elif field == "visible":
                    target.cull.avg_visible = value
                else:
                    target.static_residents.position_bytes = value
                with self.assertRaises(ValueError):
                    verify_reports(reports)


if __name__ == "__main__":
    unittest.main()
