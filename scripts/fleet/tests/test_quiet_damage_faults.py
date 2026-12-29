"""A session parker whose poll reads one file damaged, for each file, field and read of it.

The subject is engine/tools/lib/quiet_window.py; `lib_quiet_faults` is its simulated host.
"""

import itertools
import unittest

from lib_quiet_faults import BARRIER, LEASE, MISSING, QuietFaults


class DamageFaults(QuietFaults):
    def test_any_file_of_a_poll_may_read_damaged(self):
        """Each file in turn cut short, not an object, or with one value of the wrong type."""
        self.each_damage(
            lambda nth, act: self.watched_hold(nth, act, self.SPIKE), (None, "x", [], -1),
            lambda: self.breached(self.reports[0]), ("", "{", "[]"))

    def test_a_damaged_read_alone_does_not_uncover_the_hold(self):
        """A record that lacks a field, or shows a window that has ended, retires no window."""
        self.each_damage(
            self.watched_hold, (MISSING, -1, "released"),
            lambda: self.guarded(self.reports[0]), ("", "{", "[]"))

    def test_a_damaged_row_leaves_the_measured_command_left_out(self):
        """The measured command works all through the hold, and only its park's row names it."""
        def watched(nth, act):
            self.children = {77: 0.0}
            meta = self.q.read_json(self.lease / LEASE)
            self.q.atomic_json(self.q.parker_dir(self.lease, meta) / "900.json", dict(
                pid=900, start_time=1, state="parked", measurement_root=77))
            for step in range(100):
                self.at(BARRIER + step * .25, lambda: self.children.update(
                    {77: self.children[77] + .25}))
            return self.watched_hold(nth, act)

        self.each_damage(watched, (MISSING, None, -1),
                         lambda: self.guarded(self.reports[0]), ("", "{"), {"900.json"})

    def test_a_damaged_row_of_a_live_parker_is_not_removed(self):
        meta = self.q.read_json(self.lease / LEASE)
        row = self.q.parker_dir(self.lease, meta) / "900.json"
        for damage in ("", *itertools.product(("pid", "start_time"), (MISSING, 0, -1))):
            for nth in (0, 1):
                with self.subTest(damage=damage, nth=nth):
                    self.q.atomic_json(row, dict(pid=900, start_time=1, state="parked"))
                    self.dead = {0, -1}
                    with self.damaged_at(row, nth, damage) as reads:
                        self.q.drop_rows(self.lease, meta)
                    self.assertGreater(len(reads), nth)
                    self.assertTrue(row.exists())


if __name__ == "__main__":
    unittest.main()
