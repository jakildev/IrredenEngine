"""A lease created while a hold begins is stopped and covered by that hold, or its finish names it.

The subject is engine/tools/lib/quiet_window.py; `lib_quiet_faults` is its simulated host.
The two commands run in two threads that hand over at chosen lines, with the real lock
between them.
"""

import os
import signal
import sys
import threading
import unittest
from unittest.mock import patch

from lib_quiet_faults import LEASE, RECORD, QuietFaults

if os.name == "nt":
    print("SKIP: no hold stops a runtime on native Windows", file=sys.stderr)
    sys.exit(3)

import fcntl  # noqa: E402  (not on native Windows)

HOLD_STEPS = {"drain_window", "enter_hold", "unswept_lease", "stop_runtimes"}
LEASE_STEPS = {"cmd_lease_create", "cmd_lease_runtime", "discard_lease", "event"}

# How long one command waits for the other in real time; only a fault of the suite gets there.
WAIT_SECONDS = 20


class LeaseRace(QuietFaults):
    def setUp(self):
        super().setUp()
        self.signals = []
        self.enterContext(patch.object(
            self.q.os, "kill", lambda pid, number: self.signals.append((pid, number))))
        self.real_flock = fcntl.flock
        self.enterContext(patch.object(fcntl, "flock", self.flock))
        self.creator, self.error, self.done = None, None, False
        # Set: the creator may run past its pause; it has stopped, for now or for good.
        self.resumed, self.stopped = threading.Event(), threading.Event()

    # --- Two commands, one step at a time ---

    def traced(self, functions, at_step, reached, command):
        """Run `command`, with `reached()` before it first gets to line `at_step` of `functions`.

        Returns how many of their lines it ran. A line counts once, however often it ran.
        """
        steps = set()

        def line(frame, kind, _):
            if kind == "line" and frame.f_lineno not in steps:
                steps.add(frame.f_lineno)
                if len(steps) - 1 == at_step:
                    reached()
            return line

        def call(frame, *_):
            code = frame.f_code
            known = code.co_name in functions and code.co_filename == self.q.__file__
            return line if known else None

        sys.settrace(call)
        try:
            command()
        finally:
            sys.settrace(None)
        return len(steps)

    def flock(self, handle, operation):
        """The real lock; a command that has to wait for it lets the other one run."""
        try:
            return self.real_flock(handle, operation | fcntl.LOCK_NB)
        except BlockingIOError:
            if threading.current_thread() is self.creator:
                self.stopped.set()
            else:
                self.resumed.set()
        return self.real_flock(handle, operation)

    def advance(self, seconds):
        """A barrier that waits to sweep again lets the creator run."""
        if self.creator and threading.current_thread() is not self.creator:
            self.resume()
        super().advance(seconds)

    def pause(self):
        self.stopped.set()
        self.resumed.wait(WAIT_SECONDS)

    def resume(self):
        """Let the creator run until it ends or waits for the lock, unless it already runs."""
        if self.resumed.is_set():
            return
        self.stopped.clear()
        self.resumed.set()
        if not self.done:
            self.assertTrue(self.stopped.wait(WAIT_SECONDS))

    def start_creator(self, at_step):
        def body():
            try:
                self.create_steps = self.traced(LEASE_STEPS, at_step, self.pause, self.create_late)
            except BaseException as error:
                self.error = error
            finally:
                self.done = True
                self.stopped.set()

        self.creator = threading.Thread(target=body, daemon=True)
        self.creator.start()
        self.assertTrue(self.stopped.wait(WAIT_SECONDS))

    # --- The case ---

    def register(self, tag, pid):
        """A lease with its runtime and then a parked row, as a session makes them."""
        args = self.parser.parse_args(["lease-create", tag, "--pid", "42"])
        args.func(args)
        args = self.parser.parse_args(["lease-runtime", tag, "--pid", str(pid)])
        args.func(args)
        lease = self.q.lease_path(tag)
        self.q.atomic_json(self.q.parker_dir(lease, self.q.read_json(lease / LEASE)) / "900.json", {
            "pid": 900, "start_time": 1, "state": "parked", "held_since": self.clock,
            "covered_through": 9999.0})

    def create_late(self):
        self.register("late", 501)

    def race(self, hold_step, lease_step):
        """A creation paused before `lease_step` goes on before `hold_step` of a barrier.

        It replaces a lease of the same tag. Paused after that one is gone, it is a creation
        with none before it.
        """
        self.register("pane", 400)
        self.register("other", 500)
        self.register("late", 502)
        self.request(phase="waiting", drain_seconds=60, hold_runtimes="on")
        self.start_creator(lease_step)
        codes = []
        self.hold_steps = self.traced(
            HOLD_STEPS, hold_step, self.resume,
            lambda: codes.append(self.run_cmd("barrier", "hold")))
        self.resumed.set()
        self.creator.join(WAIT_SECONDS)
        self.assertFalse(self.creator.is_alive())
        if self.error:
            raise self.error
        self.assertEqual(codes, [0])
        record = self.q.read_json(self.q.RECORDS / "hold" / RECORD)
        report = self.root / "report"
        self.run_cmd("finish", "hold", "0", "--report", str(report))
        return record, report.read_text().splitlines()

    def check_race(self, record, report):
        stopped = {pid for pid, number in self.signals if number == signal.SIGSTOP}
        if report == ["GUARDED"]:
            self.assertEqual(sorted(record["snapshot"]), ["late", "other", "pane"])
            self.assertLessEqual({400, 500, 501}, stopped)
        else:
            self.assertEqual(report[0], "BREACH")
            self.assertIn("late lease-created", report)
        continued = {pid for pid, number in self.signals if number == signal.SIGCONT}
        self.assertLessEqual(stopped, continued)
        self.assertEqual(self.q.recorded_stops(), [])

    def test_a_lease_created_as_a_hold_begins_is_covered_or_named(self):
        with self.fresh("steps"):
            self.race(None, None)
            hold_steps, lease_steps = self.hold_steps, self.create_steps
        self.assertGreater(min(hold_steps, lease_steps), 30)
        outcomes = set()
        for lease_step in range(lease_steps):
            for hold_step in range(hold_steps):
                with self.fresh((lease_step, hold_step)):
                    record, report = self.race(hold_step, lease_step)
                    self.check_race(record, report)
                    outcomes.add(report[0])
        self.assertEqual(outcomes, {"GUARDED", "BREACH"})

    # --- What the check of the leases counts ---

    def begins(self, change):
        """Whether a hold begins where `change` ran after the sweep that found all parked."""
        self.register("pane", 400)
        self.register("other", 500)
        self.request(drain_seconds=60, hold_runtimes="on")
        swept = self.q.lease_rows()
        change()
        return self.q.enter_hold("hold", swept)

    def test_a_hold_begins_over_the_swept_leases_alone(self):
        def create_ended():
            self.run_cmd("lease-create", "late", "--pid", "43")
            self.dead.add(43)

        cases = {
            "no change": (lambda: None, True),
            "a new lease": (lambda: self.register("late", 501), False),
            "a new lease of a swept tag": (lambda: self.register("other", 501), False),
            "a new lease whose holder has ended": (create_ended, True),
            "a swept lease that is gone": (lambda: self.run_cmd("lease-drop", "other"), True),
        }
        for name, (change, expected) in cases.items():
            with self.fresh(name):
                self.assertEqual(self.begins(change), expected)
                phase = self.q.read_json(self.q.RECORDS / "hold" / RECORD)["phase"]
                self.assertEqual(phase, "held" if expected else "draining")
                self.assertEqual(bool(self.signals), expected)


if __name__ == "__main__":
    unittest.main()
