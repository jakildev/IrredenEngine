"""A hold may stop only the registered runtime and its live command tree."""

import os
import signal
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from types import SimpleNamespace
from unittest.mock import patch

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


if __name__ == "__main__":
    unittest.main()
