"""One read that finds a file damaged or gone changes no barrier, sweep, refusal or finish.

The subject is engine/tools/lib/quiet_window.py; `lib_quiet_faults` is its simulated host.
"""

import functools
import itertools
import os
import unittest
from unittest.mock import patch

from lib_quiet_faults import (
    BARRIER,
    LEASE,
    MISSING,
    RECORD,
    RELEASE,
    START,
    QuietFaults,
)


class WindowEndFaults(QuietFaults):
    # --- The stops of a hold ---

    @unittest.skipIf(os.name == "nt", "no hold stops a runtime on native Windows")
    def test_a_damaged_read_continues_no_runtime_inside_the_hold(self):
        def watched(nth, act):
            stop = self.record_stop()
            row = self.q.read_json(stop)
            stop.unlink()
            self.at(BARRIER + 1, lambda: self.q.atomic_json(stop, row))
            with patch.object(self, "request", functools.partial(
                    self.request, hold_runtimes="on")):
                return self.watched_hold(nth, act)

        def check():
            self.guarded(self.reports[0])
            self.assertEqual([pid for _, pid in self.continued], [500])
            self.assertGreaterEqual(self.continued[0][0], RELEASE)

        self.each_damage(watched, (MISSING, -1, "released"), check, names={RECORD})

    @unittest.skipIf(os.name == "nt", "no hold stops a runtime on native Windows")
    def test_a_damaged_stop_is_not_a_lost_runtime(self):
        """By the sweep and by a finish: a stop goes only once its runtime was continued."""
        window = {"phase": "held", "path": str(self.root / "window")}
        settles = {
            "sweep": lambda stop: self.q.settle_stop(stop),
            "finish": lambda stop: self.q.release_runtimes(window) == ([], True),
        }
        for name, settle in settles.items():
            for damage in ("", "{", *itertools.product(
                    ("lease", "pid", "start_time", "tag"), (MISSING, None, -1))):
                for nth in (0, 1):
                    with self.fresh((name, damage, nth)):
                        stop = self.record_stop()
                        with self.damaged_at(stop, nth, damage) as reads:
                            settled = settle(stop)
                        self.assertGreater(len(reads), nth)
                        self.assertEqual(settled, not stop.exists())
                        self.assertEqual(bool(self.continued), settled)

    # --- Every read of a window's end ---

    def ended_window(self, command, nth, act):
        """End a hold that stopped a runtime, saw work and let a launch pass; what that left.

        The reads of `command` are the watched ones. A row covers the lease, so the hold's
        events are the whole report.
        """
        if self.q.HOLDS_RUNTIMES:
            stop = self.record_stop()
        else:
            stop = None
            self.run_cmd("lease-create", "other", "--pid", "42")
        self.hold()
        record = self.q.RECORDS / "hold" / RECORD
        row = {**self.q.read_json(record), "hold_runtimes": "on"}
        self.q.atomic_json(record, row)
        self.q.write_ledger("hold", row)
        for tag in ("pane", "other"):
            meta = self.q.read_json(self.q.lease_path(tag) / LEASE)
            self.q.atomic_json(self.q.parker_dir(self.q.lease_path(tag), meta) / "900.json", dict(
                pid=900, start_time=1, state="parked", held_since=START, covered_through=9999.0))
        self.q.write_event(record.parent, "busy", "pane", "0.500")
        self.q.write_event(record.parent, "lease-dropped", "pane", uncertain_at=START)
        self.q.record_exemption("pane", "0.400")
        report = self.root / "report"
        self.reads, self.nth, self.act, self.watched_until = [], nth, act, len(self.rows) + 1
        code = self.run_cmd(*command, "--report", str(report))
        reads, self.reads = self.reads, None
        after = self.q.read_json(record)
        if after:
            after.pop("released_at", None)
        self.left = {
            "code": code, "report": report.read_text().splitlines(), "record": after,
            "stopped": bool(stop) and stop.exists(),
            "continued": [pid for _, pid in getattr(self, "continued", [])],
            "ledger": sorted(self.q.read_json(self.q.LEDGER / "hold.json") or {}),
        }
        return reads

    def each_damaged_end(self, *command):
        """`command` once per damage of each file it reads; returns what an undamaged one leaves.

        A file that parses leaves the same. One that does not is a failed read, which the
        command may report instead; a runtime it left stopped is then still a holding window's.
        """
        with self.fresh("control"):
            self.ended_window(command, None, None)
            whole = self.left

        def unread():
            if self.left != whole:
                self.assertNotEqual(self.left["report"], ["GUARDED"])
                if self.left["stopped"]:
                    self.assertEqual((self.left["record"] or {}).get("phase"), "held")

        watched = functools.partial(self.ended_window, command)
        self.each_damage(watched, (MISSING, None, -1, "released"),
                         lambda: self.assertEqual(self.left, whole), ("{}",))
        self.each_damage(watched, (), unread, ("", "{", "[]"))
        self.each_stat_fault(watched, lambda: self.assertEqual(self.left, whole))
        self.each_absence(watched, lambda: self.assertEqual(self.left, whole))
        return whole

    def test_a_damaged_read_changes_no_finish(self):
        """Its report, its record and its stops are those of a finish that read all well."""
        whole = self.each_damaged_end("finish", "hold", "0")
        self.assertEqual(whole["report"], [
            "BREACH", "pane busy 0.500", "pane lease-dropped", "pane exempt 0.400"])
        self.assertEqual(whole["record"]["phase"], "released")
        self.assertFalse(whole["stopped"])

    def test_a_damaged_read_changes_no_refusal(self):
        whole = self.each_damaged_end("refuse", "hold")
        self.assertEqual((whole["report"], whole["record"]), (["REFUSED"], None))
        self.assertFalse(whole["stopped"])

    @unittest.skipIf(os.name == "nt", "no hold stops a runtime on native Windows")
    def test_a_damaged_read_changes_no_barrier(self):
        """It continues the requester's own runtime, and stops the other lease's alone."""
        def watched(nth, act):
            stop = self.record_stop()
            self.simulate_runtimes()
            own = self.lease / self.q.RUNTIME_HELD_FILE
            self.q.atomic_json(own, {**self.q.read_json(stop), "pid": 400, "tag": "pane"})
            stop.unlink()
            for tag, pid in (("pane", 400), ("other", 500)):
                self.parents[pid] = 42
                lease = self.q.lease_path(tag)
                meta = self.q.read_json(lease / LEASE)
                self.q.atomic_json(lease / self.q.RUNTIME_FILE, dict(
                    lease=meta["id"], pid=pid, start_time=1))
                self.q.atomic_json(self.q.parker_dir(lease, meta) / "900.json", dict(
                    pid=900, start_time=1, state="parked", covered_through=9999.0))
            self.request(phase="waiting", owner="pane", drain_seconds=60, hold_runtimes="on")
            self.reads, self.nth, self.act = [], nth, act
            self.watched_until = len(self.rows) + 1
            code = self.run_cmd("barrier", "hold")
            reads, self.reads = self.reads, None
            record = self.q.read_json(self.q.RECORDS / "hold" / RECORD) or {}
            self.left = {
                "code": code, "signalled": [pid for pid, _ in self.signals],
                "stopped": [own.exists(), stop.exists()], "phase": record.get("phase"),
                "fields": sorted(record),
            }
            return reads

        with self.fresh("control"):
            watched(None, None)
            whole = self.left
        self.assertEqual((whole["code"], whole["signalled"]), (0, [400, 500]))
        self.assertEqual(whole["stopped"], [False, True])
        self.each_stat_fault(watched, lambda: self.assertEqual(self.left, whole))
        self.each_absence(watched, lambda: self.assertEqual(self.left, whole))
        self.each_failed_listing(watched, lambda: self.assertEqual(self.left, whole))
        self.each_damage(watched, (MISSING, None, -1, "released"),
                         lambda: self.assertEqual(self.left, whole), ("{}",))


if __name__ == "__main__":
    unittest.main()
