"""The fault cases of the quiet-window helper as it runs on native Windows, on any host.

The subject is engine/tools/lib/quiet_window.py. Its own Windows process readers run;
`lib_quiet_faults` simulates only the kernel calls below them.
"""

import itertools
import unittest
from unittest.mock import patch

import test_quiet_session_faults
import test_quiet_window_end_faults
from lib_quiet_faults import LEASE, RECORD, STAT, QuietFaults, SimulatedKernel32

CALLS = ("OpenProcess", "GetExitCodeProcess", STAT)


class OnWindows:
    WINDOWS = True
    # The pid of the launcher's own runtime, which names no Windows process, and its token.
    LAUNCHER = ("--launcher-pid", "17", "--launcher-owner-token", "42 C:/msys64")


class WindowsSessionFaults(OnWindows, test_quiet_session_faults.SessionFaults):
    # File damage, which no process reader sees.
    test_any_file_of_a_poll_may_read_damaged = None
    test_a_damaged_read_alone_does_not_uncover_the_hold = None
    test_a_damaged_row_leaves_the_measured_command_left_out = None

    def test_a_launcher_unread_at_start_is_not_followed_to_its_pids_next_owner(self):
        for mode, call, count in itertools.product(
                ("--session", "--follow-call"), CALLS, range(7)):
            with self.fresh((mode, call, count)):
                failed = []

                def read(path, whole, call=call, count=count, failed=failed):
                    if path.parts[-2:] == ("42", call) and len(failed) < count:
                        failed.append(self.clock)
                        self.failed(whole)
                    return whole()

                self.at(1020.0, lambda: self.stamps.update({42: 2}))
                self.at(1100.0, self.drop)
                with patch.object(self, "read", read):
                    self.assertEqual(self.park(mode), 0)
                self.assertEqual(len(failed), count)
                self.assertTrue(self.rows)
                self.assertGreaterEqual(self.ended_at, 1020.0)
                self.assertLess(self.ended_at, 1023.0)


class WindowsEndFaults(OnWindows, test_quiet_window_end_faults.WindowEndFaults):
    # No hold stops a runtime here.
    test_a_damaged_read_continues_no_runtime_inside_the_hold = None
    test_a_damaged_stop_is_not_a_lost_runtime = None
    # File damage, which no process reader sees.
    test_a_damaged_read_changes_no_finish = None
    test_a_damaged_read_changes_no_refusal = None
    test_a_damaged_read_changes_no_barrier = None

    def barrier(self, nth, act):
        """The barrier of a request that `pane` makes while `other` is parked."""
        self.run_cmd("lease-create", "other", "--pid", "42")
        for tag in ("pane", "other"):
            lease = self.q.lease_path(tag)
            meta = self.q.read_json(lease / LEASE)
            self.q.atomic_json(self.q.parker_dir(lease, meta) / "900.json", dict(
                pid=900, start_time=1, state="parked", covered_through=9999.0))
        self.request(phase="waiting", owner="pane", drain_seconds=60)
        self.reads, self.nth, self.act = [], nth, act
        self.watched_until = len(self.rows) + 1
        code = self.run_cmd("barrier", "hold")
        reads, self.reads = self.reads, None
        record = self.q.read_json(self.q.RECORDS / "hold" / RECORD) or {}
        self.left = {"code": code, "phase": record.get("phase"),
                     "leases": sorted(path.name for path in self.q.LEASES.iterdir())}
        return reads

    def test_one_failed_process_read_changes_no_finish_or_barrier(self):
        ends = {
            "finish": lambda *args: self.ended_window(("finish", "hold", "0"), *args),
            "barrier": self.barrier,
        }
        codes = {"finish": 76, "barrier": 0}
        for name, watched in ends.items():
            with self.fresh((name, "control")):
                watched(None, None)
                whole = self.left
            self.assertEqual(whole["code"], codes[name])
            self.each_stat_fault(
                watched, lambda whole=whole: self.assertEqual(self.left, whole))


class WindowsLiveness(OnWindows, QuietFaults):
    def test_only_a_pid_that_names_no_process_reads_as_ended(self):
        alive = self.q.windows_native_alive
        self.assertTrue(alive(42))
        for call in ("OpenProcess", "GetExitCodeProcess"):
            with self.subTest(call), patch.object(
                    SimulatedKernel32, "call", lambda fake, name, pid, answer, call=call:
                    0 if name == call else answer()):
                self.last_error = SimulatedKernel32.ACCESS_DENIED
                self.assertTrue(alive(42))
                with self.assertRaises(OSError):
                    alive(42, strict=True)
        self.states[42] = "Z"
        self.assertFalse(alive(42))
        self.dead.add(42)
        self.assertFalse(alive(42))


if __name__ == "__main__":
    unittest.main()
