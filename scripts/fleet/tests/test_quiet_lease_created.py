"""A lease created inside a hold is named by its finish, whatever its creation could not do.

The subject is engine/tools/lib/quiet_window.py; `lib_quiet_faults` is its simulated host.
"""

import errno
import functools
import os
import unittest
from unittest.mock import patch

from lib_quiet_faults import LEASE, LISTING, MISSING, RECORD, QuietFaults

# All a creation runs to publish its lease and tell the windows of it.
CREATE_STEPS = {
    "cmd_lease_create", "atomic_json", "replace_json", "event", "scan_records", "listed", "once",
    "agreed", "read_agreed", "read_present", "write_event",
}


class LeaseCreated(QuietFaults):
    # The leases register runtimes, which no hold stops on native Windows.
    HOLD_RUNTIMES = "off" if os.name == "nt" else "on"

    def setUp(self):
        super().setUp()
        self.enterContext(patch.object(self.q.os, "kill", lambda pid, number: None))

    class Killed(BaseException):
        """The creation's process ended."""

    def held(self):
        """A hold over two parked leases."""
        self.register("pane", 400)
        self.register("other", 500)
        self.request(phase="waiting", drain_seconds=60, hold_runtimes=self.HOLD_RUNTIMES)
        self.assertEqual(self.run_cmd("barrier", "hold"), 0)

    def finished(self):
        report = self.root / "report"
        self.run_cmd("finish", "hold", "0", "--report", str(report))
        return report.read_text().splitlines()

    def fail_creation(self, at_step, error):
        """Create a lease, with `error` at line `at_step`; its line count, and if it is there."""
        def reached():
            raise error

        steps = 0
        try:
            steps = self.traced(
                CREATE_STEPS, at_step, reached, lambda: self.run_cmd("lease-create", "late",
                                                                     "--pid", "42"))
        except (OSError, self.Killed) as raised:
            self.assertIs(raised, error)
        return steps, (self.q.lease_path("late") / LEASE).exists()

    def test_a_lease_whose_creation_failed_inside_a_hold_is_named(self):
        """At each line of it in turn: the lease was not published, or the finish names it."""
        with self.fresh("steps"):
            self.held()
            steps, _ = self.fail_creation(None, None)
        self.assertGreater(steps, 50)
        seen = set()
        for step in range(steps):
            for error in (OSError(errno.EIO, "injected"), self.Killed()):
                for dropped in (False, True):
                    with self.fresh((step, type(error).__name__, dropped)):
                        self.held()
                        _, published = self.fail_creation(step, error)
                        if dropped:
                            self.arm(LISTING, 1)
                            self.drop_late()
                        report = self.finished()
                        seen.add((published, report[0]))
                        if published:
                            self.assertEqual(report[0], "BREACH")
                            self.assertIn("late lease-created", report)
        self.assertLessEqual({(True, "BREACH"), (False, "GUARDED")}, seen)

    def drop_late(self):
        self.run_cmd("lease-drop", "late")

    def test_a_window_that_could_not_be_listed_still_names_the_lease(self):
        with self.fresh("one failed listing"):
            self.held()
            self.arm(LISTING, 1)
            self.register("late", 501)
            self.assertEqual(len(self.fired), 1)
            self.assertEqual(self.finished(), ["BREACH", "late lease-created"])
        with self.fresh("a readable listing"):
            self.held()
            self.register("late", 501)
            self.assertEqual(self.finished(), ["BREACH", "late lease-created"])

    def test_one_bad_read_of_a_finish_hides_no_lease(self):
        """And it names none where none was created."""
        def watched(created, nth, act):
            self.held()
            if created:
                self.arm(LISTING, 1)
                self.register("late", 501)
                self.fired.clear()
            self.reads, self.nth, self.act = [], nth, act
            self.watched_until = len(self.rows) + 1
            self.report = self.finished()
            reads, self.reads = self.reads, None
            return reads

        for created in (True, False):
            whole = ["BREACH", "late lease-created"] if created else ["GUARDED"]
            command = functools.partial(watched, created)
            check = functools.partial(self.check_report, whole)
            self.each_absence(command, check)
            self.each_damage(command, (MISSING, None, -1, "released"), check,
                             names={RECORD, self.q.LAST_LEASE.name})

    def check_report(self, whole):
        self.assertEqual(self.report, whole)

    def last_lease_unread(self, failures):
        """The next `failures` reads of what the last creation wrote fail."""
        left = [failures]

        def opened(path, *args, **kwargs):
            if path == self.q.LAST_LEASE and not args and left[0]:
                left[0] -= 1
                raise OSError(errno.EIO, "injected")
            return self.real_open(path, *args, **kwargs)

        return patch.object(self, "opened", opened)

    def test_a_finish_that_cannot_read_the_last_lease_is_no_quiet_one(self):
        self.held()
        with self.last_lease_unread(10 ** 6):
            self.assertEqual(self.finished(), ["BREACH", "- leases-unread"])

    def test_a_creation_that_cannot_write_its_event_still_succeeds(self):
        """Its caller would otherwise run with a lease that it does not know it has."""
        self.held()
        with patch.object(self.q, "write_event", side_effect=OSError(errno.EIO, "injected")):
            self.assertEqual(self.run_cmd("lease-create", "late", "--pid", "42"), 0)
        self.assertEqual(self.finished(), ["BREACH", "late lease-created"])

    def test_a_hold_does_not_begin_where_the_last_lease_is_unread(self):
        self.held()
        self.run_cmd("finish", "hold", "0")
        for failures, code in ((1, 0), (10 ** 6, 75)):
            with self.subTest(failures=failures), self.last_lease_unread(failures):
                self.request(f"next-{failures}", phase="waiting", drain_seconds=5)
                self.assertEqual(self.run_cmd("barrier", f"next-{failures}"), code)
                self.run_cmd("refuse", f"next-{failures}")


if __name__ == "__main__":
    unittest.main()
