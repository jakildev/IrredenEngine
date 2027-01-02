"""A hold may stop only the registered runtime and its live command tree."""

import io
import os
import signal
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from types import SimpleNamespace
from unittest.mock import patch

from lib_quiet_faults import QuietFaults
from test_quiet_window_windows import HELPER_PATH, load_helper

if not HELPER_PATH.is_file():
    print("SKIP: quiet_window.py absent", file=sys.stderr)
    sys.exit(3)


@unittest.skipUnless(hasattr(signal, "SIGSTOP"), "host cannot stop runtimes")
class RuntimeRows(unittest.TestCase):
    def setUp(self):
        root = self.enterContext(tempfile.TemporaryDirectory())
        self.enterContext(patch.dict(os.environ))
        self.quiet = load_helper(Path(root))
        self.quiet.cmd_lease_create(SimpleNamespace(tag="pane", pid=os.getpid(), owner_token=""))
        self.lease = self.quiet.lease_path("pane")

    def register(self, pid):
        self.quiet.cmd_lease_runtime(SimpleNamespace(tag="pane", pid=pid))
        path = self.lease / self.quiet.RUNTIME_FILE
        self.assertEqual(self.quiet.read_json(path)["pid"], pid)
        return path

    def assert_ignored(self):
        signals = []
        kill = os.kill

        def record(pid, sig):
            if sig == 0:
                return kill(pid, sig)
            signals.append((pid, sig))

        with self.quiet.hold_lock(), patch.object(os, "kill", record):
            self.quiet.stop_runtimes({"owner": "benchmark"}, [self.lease])
        self.assertEqual(signals, [])
        self.assertFalse((self.lease / self.quiet.RUNTIME_HELD_FILE).exists())

    def test_command_boundaries(self):
        q = self.quiet
        root, child, grandchild = 101, 102, 103
        parents = {root: 1, child: root, grandchild: child}
        self.enterContext(patch.object(q, "process_parents", lambda: parents))
        self.enterContext(patch.object(q, "process_ended", lambda pid: False))
        self.enterContext(patch.object(q, "pid_alive", lambda pid, token="": True))
        self.enterContext(patch.object(q, "process_start", lambda pid, token="": pid))
        stopped = set()
        signals = []

        def send(pid, sig):
            signals.append((pid, sig))
            if sig == signal.SIGSTOP:
                stopped.add(pid)
            else:
                stopped.discard(pid)

        self.enterContext(patch.object(os, "kill", send))
        self.enterContext(patch.object(q, "process_state", lambda pid: (
            parents[pid], "T" if pid in stopped else "S")))
        self.register(root)
        record = {"pid": 99, "owner": "benchmark", "stop_deadline": float("inf")}
        with q.hold_lock():
            stopped.add(child)
            with self.assertRaisesRegex(q.IncompletePoll, "already stopped"):
                q.stop_runtimes(record, [self.lease])
            q.let_runtime_go(self.lease)
            self.assertEqual(stopped, {child})
            self.assertEqual(signals, [(root, signal.SIGSTOP), (root, signal.SIGCONT)])
            stopped.clear()
            for park in ({"pid": child}, {"pid": grandchild, "call_root": child},
                         {"pid": grandchild, "measurement_root": child}):
                with patch.object(q, "live_parkers", return_value=[park]):
                    q.stop_runtimes(record, [self.lease])
                    self.assertEqual(stopped, {root})
                    q.let_runtime_go(self.lease)
            q.stop_runtimes({**record, "owner": "pane"}, [self.lease])
            self.assertFalse(stopped)
            q.stop_runtimes(record, [self.lease])
            self.assertEqual(stopped, set(parents))
            signals.clear()
            with patch.object(q, "process_start", lambda pid: pid + (pid == child)):
                q.let_runtime_go(self.lease)
            self.assertNotIn((child, signal.SIGCONT), signals)
            self.assertEqual(stopped, {child})
            self.assertFalse(q.recorded_stops())

    def test_reused_pid(self):
        path = self.register(os.getpid())
        row = self.quiet.read_json(path)
        row["start_time"] += 1
        self.quiet.replace_json(path, row)
        self.assert_ignored()

    def test_reaped_runtime(self):
        with subprocess.Popen([sys.executable, "-c", "input()"], stdin=subprocess.PIPE) as child:
            self.register(child.pid)
            child.communicate(b"\n")
            self.assertEqual(child.returncode, 0)
        self.assert_ignored()


@unittest.skipUnless(hasattr(signal, "SIGSTOP"), "host cannot stop runtimes")
class RuntimeDrain(QuietFaults):
    def setUp(self):
        super().setUp()
        self.simulate_runtimes()
        self.register("pane", 400)
        self.parents[401] = 400
        self.request(drain_seconds=2, hold_runtimes="on", owner="benchmark")

    def test_exit_before_start_read(self):
        start = self.q.process_start

        def exiting(pid, token=""):
            if pid == 401:
                self.dead.add(pid)
                return None
            return start(pid, token)

        with patch.object(self.q, "process_start", exiting):
            self.assertEqual(self.run_cmd("barrier", "hold"), 0)
        self.assertEqual(self.signals, [(400, signal.SIGSTOP)])

    def test_exit_during_stop_confirmation(self):
        send = self.q.os.kill

        def exiting(pid, number):
            send(pid, number)
            if pid == 401:
                self.states[pid] = "Z"

        with patch.object(self.q.os, "kill", exiting):
            self.assertEqual(self.run_cmd("barrier", "hold"), 0)
        self.assertEqual(self.q.recorded_stops(), [self.lease / self.q.RUNTIME_HELD_FILE])
        self.assertEqual(self.run_cmd("finish", "hold", "0"), 0)

    def test_exit_after_confirmed_stop(self):
        stop = self.q.stop_process

        def exiting(row, *args):
            stop(row, *args)
            if row["pid"] == 401:
                self.states[401] = "Z"

        with patch.object(self.q, "stop_process", exiting):
            self.assertEqual(self.run_cmd("barrier", "hold"), 0)
        self.assertEqual(self.run_cmd("finish", "hold", "0"), 0)

    def test_unread_parker_retries_only_after_release(self):
        with patch.object(self.q, "excluded_roots", side_effect=[
            self.q.IncompletePoll("unread parker"), set(), set(),
        ]):
            self.assertEqual(self.run_cmd("barrier", "hold"), 0)
        self.assertEqual(self.signals, [
            (400, signal.SIGSTOP), (400, signal.SIGCONT),
            (400, signal.SIGSTOP), (401, signal.SIGSTOP),
        ])

    def test_failed_continue_keeps_stop_without_retry(self):
        with (
            patch.object(self.q, "excluded_roots", side_effect=self.q.IncompletePoll("unread")),
            patch.object(self.q, "continue_runtime", return_value=self.q.UNDELIVERED),
        ):
            self.assertEqual(self.run_cmd("barrier", "hold"), 75)
        self.assertEqual(self.signals, [(400, signal.SIGSTOP)])
        self.assertEqual(self.q.recorded_stops(), [self.lease / self.q.RUNTIME_HELD_FILE])

    def hold_tree(self, ender=None, victims=()):
        """A hold over 400, its commands 401 and 403, and 401's own command 402.

        `ender`, once continued, ends each of `victims` before anything else runs.
        """
        self.parents.update({402: 401, 403: 400})
        self.assertEqual(self.run_cmd("barrier", "hold"), 0)
        self.assertEqual(len(self.q.recorded_stops()), 4)
        send = self.q.os.kill

        def ending(pid, number):
            send(pid, number)
            if (pid, number) == (ender, signal.SIGCONT):
                self.states.update(dict.fromkeys(victims, "Z"))

        self.enterContext(patch.object(self.q.os, "kill", ending))

    def finish_report(self):
        report = self.root / "report"
        status = self.run_cmd("finish", "hold", "0", "--report", str(report))
        return status, report.read_text().splitlines()

    def test_command_ended_by_a_continued_process_is_not_lost(self):
        def drop():
            with self.q.hold_lock():
                self.assertTrue(self.q.let_runtime_go(self.lease))

        def sweep():
            self.run_cmd("disable", "test")
            self.q.release_ended_holds()

        for ender, victims in ((400, (401, 402, 403)), (401, (402,)), (401, (403,)),
                               (403, (401, 402)), (402, (401,)), (403, (400,))):
            for release in ("finish", drop, sweep):
                with self.fresh((ender, victims, release)):
                    self.hold_tree(ender, victims)
                    if release == "finish":
                        self.assertEqual(self.finish_report(), (0, ["GUARDED"]))
                    else:
                        release()
                        events, complete = self.q.window_events(self.q.RECORDS / "hold")
                        self.assertTrue(complete)
                        self.assertNotIn("pane runtime-gone", events)
                    self.assertIn((ender, signal.SIGCONT), self.signals)
                    self.assertEqual(self.q.recorded_stops(), [])
                    self.assertNotIn("T", self.states.values())

    def test_process_that_ended_inside_the_hold_is_lost(self):
        for pid in (400, 402):
            with self.fresh(pid):
                self.hold_tree(401, (403,))
                self.states[pid] = "Z"
                self.assertEqual(self.finish_report(), (76, ["BREACH", "pane runtime-gone"]))
                self.assertEqual(self.q.recorded_stops(), [])

    def lock(self, resource, name):
        path = self.root / resource / "lock" / name
        path.parent.mkdir(parents=True)
        path.write_text("401\n")
        return path

    def test_lock_taken_during_walk(self):
        send = self.q.os.kill

        def acquiring(pid, number):
            if pid == 401 and number == signal.SIGSTOP and len(self.signals) == 1:
                lock = self.lock("perf", "pid")
                self.at(self.clock + .3, lock.unlink)
            send(pid, number)

        with patch.object(self.q.os, "kill", acquiring):
            self.assertEqual(self.run_cmd("barrier", "hold"), 0)
        for pid in (400, 401):
            self.assertEqual([sig for target, sig in self.signals if target == pid],
                             [signal.SIGSTOP, signal.SIGCONT, signal.SIGSTOP])

    def test_lock_timeout_names_lease_resource_and_holder(self):
        self.lock("gpu", "owner")
        with patch.object(sys, "stderr", io.StringIO()) as diagnostics:
            self.assertEqual(self.q.cmd_barrier(SimpleNamespace(record="hold")), 75)
        self.assertIn("pane gpu lock held by pid=401", diagnostics.getvalue())
        self.assertFalse(self.signals)


if __name__ == "__main__":
    unittest.main()
