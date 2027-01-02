"""A session parker whose reads fail, for every read it makes, and a hold right after another.

The subject is engine/tools/lib/quiet_window.py; `lib_quiet_faults` is its simulated host.
"""

import contextlib
import functools
import io
import itertools
import os
import re
import unittest
from pathlib import Path
from unittest.mock import patch

from lib_quiet_faults import (
    BARRIER,
    FAULT,
    LEASE,
    LISTING,
    RECORD,
    RELEASE,
    START,
    QuietFaults,
)


class SessionFaults(QuietFaults):
    # --- Inside a hold ---

    def test_control(self):
        self.one_hold()
        self.assertEqual(self.reports, [["GUARDED"]])

    def test_one_failed_read_is_bridged(self):
        for kind in (LEASE, LISTING, RECORD):
            with self.fresh(kind):
                self.one_hold(kind)
                self.assertEqual(self.reports, [["GUARDED"]])
                # The last good poll, the miss, its sampled retry, and the poll after.
                at = self.rows_at_fault[0]
                rows = self.rows[at - 1:at + 3]
                states = [row["state"] for row in rows]
                self.assertEqual(states, ["parked", "busy", "busy", "parked"])
                self.assertEqual(len({row["covered_through"] for row in rows[:3]}), 1)
                self.assertGreater(rows[3]["covered_through"], rows[2]["covered_through"])
                self.assertGreater(rows[3]["quiet_since"], rows[0]["covered_through"])

    def test_two_failed_reads_uncover_the_hold_and_not_the_next(self):
        for kind in (LEASE, LISTING, RECORD):
            with self.fresh(kind):
                self.at(1040.0, lambda: self.request("later"))
                self.at(1050.0, lambda: self.hold("later"))
                self.at(1060.0, lambda: self.end_hold("later"))
                self.one_hold(kind, count=2)
                self.assertEqual(self.reports, [["BREACH", "pane uncovered"], ["GUARDED"]])
                first, second = self.rows_at_fault
                self.assertEqual({row["state"] for row in self.rows[first:second + 1]}, {"busy"})
                covered = {row["covered_through"] for row in self.rows[first - 1:second + 1]}
                self.assertEqual(len(covered), 1)

    def test_failures_with_a_good_poll_between_are_each_bridged(self):
        self.at(FAULT + 5, lambda: self.arm(LEASE, 1))
        self.request()
        self.at(BARRIER, self.hold)
        self.at(FAULT, lambda: self.arm(LEASE, 1))
        self.at(RELEASE, self.end_hold)
        self.at(1100.0, self.drop)
        self.park()
        self.assertEqual(len(self.fired), 2)
        self.assertEqual(self.reports, [["GUARDED"]])

    def work_in_retry(self):
        start = self.clock
        self.work.append((start + .1, start + .9, .5))

    def test_work_in_the_retry_interval_is_named(self):
        for kind in (LEASE, LISTING, RECORD):
            with self.fresh(kind):
                self.on_fault = self.work_in_retry
                self.one_hold(kind)
                self.assertEqual(self.reports[0][:2], ["BREACH", "pane uncovered"])
                self.assertRegex(self.reports[0][2], r"^pane busy 0\.4")
                self.assertEqual(self.rows[self.rows_at_fault[0] + 2]["state"], "parked")

    def test_work_in_the_retry_interval_can_be_exempt(self):
        meta = self.q.read_json(self.lease / LEASE)
        self.q.atomic_json(self.lease / f"launch-{meta['id']}", {"at": START})
        shift = 600.0
        self.on_fault = self.work_in_retry
        self.at(START + .5, self.request)
        self.at(BARRIER + shift - 15, self.hold)
        self.at(START + shift + 2, lambda: self.arm(LEASE, 1))
        self.at(RELEASE + shift, self.end_hold)
        self.at(1100.0 + shift, self.drop)
        self.park()
        self.assertEqual(len(self.fired), 1)
        self.assertEqual(self.reports[0][0], "GUARDED")
        self.assertRegex(self.reports[0][1], r"^pane exempt 0\.4")

    def test_a_read_that_hung_is_not_bridged(self):
        self.on_fault = lambda: self.advance(5)
        self.one_hold(LEASE)
        self.assertEqual(self.reports, [["BREACH", "pane uncovered"]])

    def test_a_short_stall_is_bridged(self):
        for kind in (LEASE, LISTING, RECORD):
            with self.fresh(kind):
                self.on_fault = lambda: self.stall(.5)
                self.one_hold(kind)
                self.assertEqual(self.reports, [["GUARDED"]])

    def test_work_inside_the_failed_read_is_named(self):
        for kind in (LEASE, LISTING, RECORD):
            with self.fresh(kind):
                self.on_fault = lambda: self.stall(.5, (0, .5, 1))
                self.one_hold(kind)
                self.assertEqual(self.reports[0][:2], ["BREACH", "pane uncovered"])
                self.assertRegex(self.reports[0][2], r"^pane busy 0\.5")
                self.assertEqual(self.rows[self.rows_at_fault[0] + 2]["state"], "parked")

    def test_work_before_the_poll_after_the_retry_is_named(self):
        """The good poll's own reads can be slow as well."""
        sweep = self.q.release_ended_holds

        def slow():
            sweep()
            if self.fired and self.clock > self.fired[0] + .9 and not self.slowed:
                self.slowed = True
                self.stall(.5, (0, .5, 1))

        self.slowed = False
        with patch.object(self.q, "release_ended_holds", slow):
            self.one_hold(LEASE)
        self.assertTrue(self.slowed)
        self.assertEqual(self.reports[0][:2], ["BREACH", "pane uncovered"])
        self.assertRegex(self.reports[0][2], r"^pane busy 0\.5")

    def test_a_damaged_lease_is_not_a_replaced_one(self):
        changes = [{"id": None}, {"id": ""}, {"id": 7}, {"created_at": 1.0}]
        changes += [{"id": damaged} for damaged in self.damaged_ids()]
        changes += [{"id": "f" * 32, **damage} for damage in (
            {"tag": "other"}, {"holder_pid": None}, {"holder_pid": "42"}, {"holder_pid": 0},
            {"owner_token": None}, {"created_at": None})]
        for change in changes:
            with self.fresh(change):
                self.request()
                self.at(BARRIER, self.hold)
                self.at(FAULT, lambda change=change: self.damage(1, **change))
                self.at(RELEASE, self.end_hold)
                self.at(1100.0, self.drop)
                self.assertEqual(self.park(), 0)
                self.assertEqual(len(self.fired), 1)
                self.assertGreaterEqual(self.ended_at, 1100.0)
                self.assertEqual(self.reports, [["GUARDED"]])

    def test_a_window_that_began_in_the_miss_is_not_covered(self):
        def replace_window():
            self.run_cmd("refuse", "hold")
            self.hold("successor")

        self.on_fault = lambda: self.at(self.clock + .5, replace_window)
        self.request()
        self.at(BARRIER, self.hold)
        self.at(FAULT, lambda: self.arm(LEASE, 1))
        self.at(RELEASE, lambda: self.end_hold("successor"))
        self.at(1100.0, self.drop)
        self.park()
        self.assertEqual(self.reports, [["BREACH", "pane uncovered"]])

    def test_a_tree_that_joins_or_leaves_the_sample_is_not_charged_for_its_past(self):
        """A measured command's tree is left out while its park's row names it."""
        for joins in (False, True):
            with self.fresh(joins):
                self.children = {77: 50.0}
                meta = self.q.read_json(self.lease / LEASE)
                row = self.q.parker_dir(self.lease, meta) / "900.json"

                def name_it(row=row):
                    self.q.atomic_json(row, dict(
                        pid=900, start_time=1, state="parked", measurement_root=77))

                if joins:
                    name_it()
                self.at(FAULT, row.unlink if joins else name_it)
                self.one_hold()
                self.assertEqual(self.reports, [["GUARDED"]])

    # --- A launcher that cannot be read ---

    def export_lease(self):
        """The id and the tag of its lease, as a dispatch exports them."""
        os.environ["FLEET_QUIET_LEASE_ID"] = self.q.read_json(self.lease / LEASE)["id"]
        os.environ["IR_QUIET_OWNER"] = "pane"

    def unread_launcher(self, seconds):
        self.unreadable = (42, self.clock + seconds)

    def test_a_launcher_unread_for_one_poll_is_bridged(self):
        self.at(FAULT, lambda: self.unread_launcher(1))
        self.one_hold()
        self.assertTrue(self.unread)
        self.assertEqual(self.reports, [["GUARDED"]])
        at = self.unread[0]
        self.assertEqual([row["state"] for row in self.rows[at - 1:at + 3]],
                         ["parked", "busy", "busy", "parked"])

    def test_a_launcher_unread_for_longer_uncovers_that_hold_only(self):
        self.at(FAULT, lambda: self.unread_launcher(4))
        self.at(1040.0, lambda: self.request("later"))
        self.at(1050.0, lambda: self.hold("later"))
        self.at(1060.0, lambda: self.end_hold("later"))
        self.one_hold()
        self.assertTrue(self.unread)
        self.assertEqual(self.reports, [["BREACH", "pane uncovered"], ["GUARDED"]])

    def test_work_while_the_launcher_is_unread_is_named(self):
        def begin():
            self.unread_launcher(1)
            self.work.append((self.clock + 1.1, self.clock + 1.9, .5))

        self.at(FAULT, begin)
        self.one_hold()
        self.assertTrue(self.unread)
        self.assertEqual(self.reports[0][:2], ["BREACH", "pane uncovered"])
        self.assertRegex(self.reports[0][2], r"^pane busy 0\.[34]")

    def test_one_fault_of_a_process_read_changes_no_hold(self):
        def watched(nth, act):
            meta = self.q.read_json(self.lease / LEASE)
            self.q.atomic_json(self.q.parker_dir(self.lease, meta) / "900.json", dict(
                pid=900, start_time=1, state="parked"))
            return self.watched_hold(nth, act)

        self.each_stat_fault(watched, lambda: self.guarded(self.reports[0]))

    def test_it_starts_once_its_launcher_can_be_read(self):
        for pid, seconds in itertools.product((42, os.getpid()), (.5, 3)):
            with self.fresh((pid, seconds)):
                self.unreadable = (pid, START + seconds)
                self.at(1100.0, self.drop)
                self.assertEqual(self.park(), 0)
                self.assertTrue(self.unread)
                self.assertTrue(self.rows)
                self.assertEqual(self.rows[0]["start_time"], 1)
                self.assertGreaterEqual(self.ended_at, 1100.0)

    def test_a_row_without_a_stamp_gets_one_later(self):
        stamps = iter((1, 0))
        self.at(1100.0, self.drop)
        with patch.object(self.q, "own_start", lambda: next(stamps, 1)):
            self.request()
            self.assertEqual(self.park(), 0)
        self.assertEqual(self.rows[0]["start_time"], 0)
        self.assertEqual(self.rows[-1]["start_time"], 1)

    def test_an_unread_launcher_hides_no_end(self):
        """Its own end, its pid taken by another process, or the end of the lease."""
        ends = {
            "exited": lambda: self.dead.add(42),
            "not collected": lambda: self.states.update({42: "Z"}),
            "recycled": lambda: self.stamps.update({42: 2}),
            "lease deleted": self.drop,
            "lease replaced": self.create_lease,
        }
        for mode, bound, exported, end in itertools.product(
                ("--session", "--follow-call"), (False, True), (False, True), ends):
            with self.fresh((mode, bound, exported, end)):
                if exported:
                    self.export_lease()
                # An exit shows without the stat; these two show once it can be read.
                readable = 1020.0 if end in ("not collected", "recycled") else 1200.0
                hide = functools.partial(setattr, self, "unreadable", (42, readable))
                if bound:
                    self.at(1010.0, hide)
                else:
                    hide()
                self.at(1020.0, ends[end])
                # A parker that missed the end stops here, and fails the case.
                self.at(1300.0, self.drop)
                self.assertEqual(self.park(mode), 0)
                self.assertTrue(self.unread)
                self.assertEqual(bool(self.rows), bound)
                self.assertGreaterEqual(self.ended_at, 1020.0)
                self.assertLess(self.ended_at, 1023.0)

    def test_a_row_stays_while_its_writer_cannot_be_read(self):
        meta = self.q.read_json(self.lease / LEASE)
        row = self.q.parker_dir(self.lease, meta) / "900.json"
        ends = {"unread": lambda: setattr(self, "unreadable", (900, 2000.0)),
                "exited": lambda: self.dead.add(900),
                "not collected": lambda: self.states.update({900: "Z"}),
                "recycled": lambda: self.stamps.update({900: 2})}
        for name, end in ends.items():
            with self.subTest(name):
                self.q.atomic_json(row, dict(
                    pid=900, start_time=1, state="parked", note="900-a.running"))
                self.dead, self.states, self.stamps = set(), {}, {}
                self.unreadable = (0, 0.0)
                end()
                self.q.drop_rows(self.lease, meta)
                self.assertEqual(row.exists(), name == "unread")

    # --- Every read of a poll ---

    def each_read(self, act, check, work=()):
        """The watched hold once per read of the poll, `act` at that read; `check` its report."""
        with self.fresh("reads"):
            count = len(self.watched_hold(work=work))
            self.assertGreater(count, 2)
        for nth in range(count):
            with self.fresh(nth):
                self.watched_hold(nth, act, work)
                self.assertEqual(len(self.fired), 1)
                check(self.reports[0])

    def names_the_gap(self, report):
        self.assertEqual(report[:2], ["BREACH", "pane uncovered"])
        self.assertRegex(report[2], r"^pane busy 0\.5")

    def test_any_read_of_a_poll_may_fail(self):
        self.each_read(self.failed, self.guarded)
        self.each_read(self.failed, self.breached, self.SPIKE)

    def test_a_file_that_one_read_finds_gone_changes_no_hold(self):
        self.each_absence(self.watched_hold, lambda: self.guarded(self.reports[0]))

    def test_work_inside_any_slow_read_is_named(self):
        """Whether the read then fails or not, and whether or not the parker learns of it."""
        for outcome in (self.failed, lambda whole: whole()):
            def slow(whole, work=(), outcome=outcome):
                self.stall(.5, *work)
                return outcome(whole)

            self.each_read(slow, self.guarded)
            self.each_read(functools.partial(slow, work=((0, .5, 1),)), self.names_the_gap)

    def test_a_slow_read_across_the_launch_is_exempt_only_up_to_a_sample(self):
        for seconds, verdict in ((.8, "GUARDED"), (3, "BREACH")):
            with self.fresh(seconds):
                def slow(whole, seconds=seconds):
                    self.stall(seconds, (0, seconds, 1))
                    return whole()

                meta = self.q.read_json(self.lease / LEASE)
                self.q.atomic_json(self.lease / f"launch-{meta['id']}", {"at": START})
                self.request(max_seconds=5000)
                self.at(1580.0, self.hold)
                self.at(START + 600.5 - seconds, lambda act=slow: self.watch_poll(0, act))
                self.at(1630.0, self.end_hold)
                self.at(1700.0, self.drop)
                self.assertEqual(self.park(), 0)
                self.assertEqual(len(self.fired), 1)
                self.assertGreater(self.clock, START + 600)
                self.assertEqual(self.reports[0][0], verdict)

    def test_a_poll_reads_no_lease_but_its_own(self):
        self.run_cmd("lease-create", "other", "--pid", "42")
        reads = self.watched_hold()
        self.assertEqual([path for path in reads if path.name == LEASE], [self.lease / LEASE])

    def test_it_samples_nothing_while_the_switch_is_off(self):
        self.request()
        self.at(BARRIER, lambda: self.run_cmd("disable"))
        self.at(1100.0, self.drop)
        self.assertEqual(self.park(), 0)
        self.assertEqual(self.rows[-1]["state"], "busy")
        self.assertNotIn("held_since", self.rows[-1])
        self.assertLess(self.rows[-1]["covered_through"], BARRIER + 2)

    # --- Start and end ---

    def test_a_failed_first_read_is_tried_again(self):
        for count in (1, 2, 3):
            with self.fresh(count):
                self.arm(LEASE, count)
                self.at(1100.0, self.drop)
                self.assertEqual(self.park(), 0)
                self.assertEqual(len(self.fired), count)
                self.assertGreaterEqual(self.ended_at, 1100.0)

    def test_a_damaged_first_read_is_tried_again(self):
        """With and without the id its dispatch exports, which a damaged one differs from.

        An id of the wrong form is refused however often it is read.
        """
        last = len(self.damaged_ids()) - 1
        cases = [(exported, *case) for exported in (False, True)
                 for case in ((2, None), *((2, nth) for nth in range(last)), (1, last))]
        for exported, count, nth in cases:
            with self.fresh((exported, count, nth)):
                if exported:
                    self.export_lease()
                self.damage(count, id=None if nth is None else self.damaged_ids()[nth])
                self.at(1100.0, self.drop)
                self.assertEqual(self.park(), 0)
                self.assertEqual(len(self.fired), count)
                self.assertGreaterEqual(self.ended_at, 1100.0)

    def test_a_file_that_one_read_finds_gone_does_not_end_the_start(self):
        def watched(nth, act):
            self.at(1100.0, self.drop)
            self.reads, self.nth, self.act, self.watched_until = [], nth, act, 1
            self.assertEqual(self.park(), 0)
            return self.reads

        self.each_absence(watched, lambda: self.assertGreaterEqual(self.ended_at, 1100.0))

    def test_a_failed_read_while_it_binds_is_tried_again(self):
        mkdir = Path.mkdir
        begins = [("failed", lambda: self.arm(LEASE, 1)),
                  ("no id", lambda: self.damage(1, id=None))]
        begins += [(f"damaged id {nth}",
                    lambda nth=nth: self.damage(1, id=self.damaged_ids()[nth]))
                   for nth in range(len(self.damaged_ids()))]
        for name, begin in begins:
            with self.fresh(name):
                def bind(path, *args, begin=begin, **kwargs):
                    if path.name == "parkers" and not self.fired:
                        begin()
                    return mkdir(path, *args, **kwargs)

                self.at(1100.0, self.drop)
                with patch.object(Path, "mkdir", bind):
                    self.assertEqual(self.park(), 0)
                self.assertEqual(len(self.fired), 1)
                self.assertGreaterEqual(self.ended_at, 1100.0)

    def test_it_does_not_start_on_another_dispatchs_lease(self):
        os.environ["FLEET_QUIET_LEASE_ID"] = self.q.read_json(self.lease / LEASE)["id"]
        for owner, bound in (("pane", False), ("outer", True)):
            with self.subTest(owner=owner):
                os.environ["IR_QUIET_OWNER"] = owner
                self.rows.clear()
                self.arm(LEASE, 1)
                self.on_fault = self.create_lease
                self.actions.clear()
                self.at(self.clock + 50, self.drop)
                self.assertEqual(self.park(), 0)
                self.assertEqual(bool(self.rows), bound)
                self.create_lease()

    def test_it_ends_with_its_lease_or_launcher(self):
        cases = itertools.product(
            ("deleted", "replaced", "launcher ended"), (False, True))
        for end, faulty in cases:
            with self.fresh((end, faulty)):
                if faulty:
                    self.at(1010.0, lambda: self.arm(LISTING, 1000))
                self.at(1020.0, {
                    "deleted": self.drop,
                    "replaced": self.create_lease,
                    "launcher ended": lambda: self.dead.add(42),
                }[end])
                self.assertEqual(self.park(), 0)
                self.assertGreaterEqual(self.ended_at, 1020.0)
                self.assertLess(self.ended_at, 1023.0)

    def test_the_launchers_end_is_seen_while_the_lease_cannot_be_read(self):
        for bound in (False, True):
            with self.fresh(bound):
                if bound:
                    self.at(1010.0, lambda: self.arm(LEASE, 1000))
                else:
                    self.arm(LEASE, 1000)
                self.at(1020.0, lambda: self.dead.add(42))
                self.assertEqual(self.park(), 0)
                self.assertEqual(bool(self.rows), bound)
                self.assertGreaterEqual(self.ended_at, 1020.0)
                self.assertLess(self.ended_at, 1023.0)


class Handover(QuietFaults):
    """A window that waits behind a held one, and begins its drain right after that one's release.

    The parker samples whole seconds, so the sample of RELEASE is still being taken at DRAIN.
    The first window's benchmark is a tree of its own, which its park's row names.
    """

    DRAIN = RELEASE + .65
    REAPED = RELEASE + .05
    DRAIN_SECONDS = 10
    OTHER = 900

    def setUp(self):
        super().setUp()
        # (stamp, seconds): the first read of the counters from `stamp` on returns that late.
        self.slow_read = None
        meta = self.q.read_json(self.lease / LEASE)
        self.other = self.q.parker_dir(self.lease, meta) / f"{self.OTHER}.json"

    def snapshot(self, *args):
        counters = super().snapshot(*args)
        if self.slow_read and self.clock >= self.slow_read[0]:
            (_, seconds), self.slow_read = self.slow_read, None
            self.advance(seconds)
        return counters

    def write_other(self, **values):
        """The row of a parker beside the session's, as it would publish it."""
        self.q.atomic_json(self.other, {
            "pid": self.OTHER, "start_time": 1, "state": "parked", "quiet_since": START, **values})

    def reap(self, seconds):
        """The benchmark ends, and its parent's total takes the CPU seconds it used."""
        self.children.clear()
        self.other.unlink()
        self.work.append((self.clock, self.clock + .01, seconds / .01))

    def drain_next(self, held_work):
        args = self.parser.parse_args(["barrier", "next"])
        said = io.StringIO()
        with contextlib.redirect_stderr(said):
            self.code = args.func(args)
        self.said, self.answered_at = said.getvalue(), self.clock
        record = self.q.read_json(self.q.RECORDS / "next" / RECORD)
        self.phase = record["phase"]
        if self.code:
            self.run_cmd("refuse", "next")
            return
        self.began = record["barrier_at"]
        self.work += [(self.began + begun, self.began + ended, 2) for begun, ended in held_work]
        self.at(self.began + 10, lambda: self.end_hold("next"))

    def hand_over(self, held_work=(), reaped=0.0, *, drain=DRAIN, reaped_at=REAPED,
                  serialized=False):
        """Both windows; the report of the second, None where it was refused.

        With `serialized` the first hold stops runtimes, so the second waits for its end.
        """
        self.code = None
        self.request()
        first = {"hold_runtimes": "on"} if serialized else {}
        self.at(BARRIER, lambda: self.request(
            phase="held", held_at=self.clock, barrier_at=self.clock, **first))
        self.children = {77: 8.0}
        self.at(BARRIER, lambda: self.write_other(
            measurement_root=77, covered_through=self.clock))
        self.at(min(BARRIER + 10, drain), lambda: self.request(
            "next", phase="waiting", drain_seconds=max(RELEASE - drain, 0) + self.DRAIN_SECONDS))
        if serialized:
            for second in range(int(BARRIER) + 1, int(RELEASE) + 1):
                self.at(second, lambda: self.write_other(
                    measurement_root=77, covered_through=self.clock))
        self.at(RELEASE, self.end_hold)
        self.at(reaped_at, lambda: self.reap(reaped))
        return self.reports_of_both(drain, held_work)

    def slip_in(self, held_work=(), reaped=0.0, *, over, runtimes="on"):
        """As `hand_over`, for a first hold that begins after the second window's sweep.

        That sweep found all quiet, and its check inside the lock comes late: in
        the first hold, or with that hold `over` and its CPU collected. With
        `runtimes` off the two holds may overlap, and that check lets the second begin.
        """
        self.code = None
        for name in ("hold", "next"):
            self.request(name, phase="waiting", drain_seconds=20, hold_runtimes=runtimes)
        enter_hold, sampled = self.q.enter_hold, RELEASE + 3
        checks = []

        def late_check(name, *rest):
            if not checks:
                self.assertLess(self.clock, sampled - .1)
                self.q.time.sleep(sampled - .05 - self.clock)
                self.assertTrue(enter_hold("hold", self.q.lease_rows()))
                self.at(sampled - .03, self.end_hold)
                self.at(sampled + .02, lambda: self.work.append(
                    (self.clock, self.clock + .01, reaped / .01)))
                if over:
                    self.q.time.sleep(.09)
            checks.append(enter_hold(name, *rest))
            return checks[-1]

        with patch.object(self.q, "enter_hold", late_check):
            report = self.reports_of_both(self.DRAIN, held_work)
        self.assertEqual(checks, [False, True] if runtimes == "on" else [True])
        return report

    def reports_of_both(self, drain, held_work):
        self.at(drain, lambda: self.beside(lambda: self.drain_next(held_work)))
        self.at(1100.0, self.drop)
        self.assertEqual(self.park(), 0)
        self.assertEqual(self.reports[0], ["GUARDED"])
        self.assertIsNotNone(self.code)
        self.assertEqual(len(self.reports), 1 if self.code else 2)
        return None if self.code else self.reports[1]

    def busy_samples(self):
        return [row["covered_through"] for row in self.rows
                if row["state"] == "busy" and BARRIER < row["covered_through"] < BARRIER + 40]

    def test_a_quiet_handover_is_guarded(self):
        self.assertEqual(self.hand_over(), ["GUARDED"])

    def test_work_before_the_drain_is_waited_out(self):
        """Its own work, or the CPU of the first window's benchmark, counted once it is reaped."""
        cases = {
            "work": ([(RELEASE + .05, RELEASE + .45, 1)], 0.0),
            "reaped": ([], 8.0),
        }
        for name, (work, reaped) in cases.items():
            with self.fresh(name):
                self.work += work
                self.assertEqual(self.hand_over(reaped=reaped), ["GUARDED"])
                busy = self.busy_samples()[0]
                self.assertGreater(busy, self.DRAIN)
                # The lease settles anew after that sample.
                self.assertGreaterEqual(self.began, busy + 4)
                self.assertLess(self.began, busy + 6)

    # Each way the collected CPU of the first window's benchmark can be in no row yet, though
    # every row reaches the start of the drain. With the instant before which no hold may begin.
    UNCOUNTED = {
        "read before the drain, stamped after it": (
            RELEASE + 2, (RELEASE + 1, .09),
            {"reaped_at": RELEASE + 1.01, "drain": RELEASE + 1.075}),
        "a drain that began under the first hold": (
            RELEASE + 1, None,
            {"reaped_at": RELEASE + .02, "drain": RELEASE - 1.35, "serialized": True}),
        "a parker already noted when the first hold began": (
            RELEASE + 2, (RELEASE + 1, .09),
            {"reaped_at": RELEASE + 1.01, "drain": BARRIER - 1.35, "serialized": True}),
    }

    def each_uncounted(self, check):
        """`check(counted, reaped, hand_over)` for each, with CPU to collect and with none."""
        for name, reaped in itertools.product(self.UNCOUNTED, (0.0, 8.0)):
            counted, slow_read, schedule = self.UNCOUNTED[name]
            with self.fresh((name, reaped)), patch.object(self.q, "HOLDS_RUNTIMES", True):
                self.slow_read = slow_read
                check(counted, reaped, functools.partial(
                    self.hand_over, reaped=reaped, **schedule))
        for over, reaped in itertools.product((False, True), (0.0, 8.0)):
            with self.fresh(("slipped in", over, reaped)), \
                    patch.object(self.q, "HOLDS_RUNTIMES", True):
                check(RELEASE + 4, reaped, functools.partial(
                    self.slip_in, reaped=reaped, over=over))

    def test_cpu_that_no_row_has_counted_is_waited_out(self):
        def check(counted, reaped, hand_over):
            self.assertEqual(hand_over(), ["GUARDED"])
            self.assertGreaterEqual(self.began, counted)
            if reaped:
                busy = self.busy_samples()[0]
                self.assertGreaterEqual(busy, counted)
                self.assertGreaterEqual(self.began, busy + 4)
                self.assertLess(self.began, busy + 6)

        self.each_uncounted(check)

    def test_work_inside_a_hold_after_such_a_wait_is_named(self):
        def check(_, reaped, hand_over):
            report = hand_over([(.05, .6)])
            self.assertEqual(report[:2], ["BREACH", "pane uncovered"])
            self.assertRegex(report[2], r"^pane busy ")
            self.assertGreater(float(report[2].split("-")[-1]), self.began)

        self.each_uncounted(check)

    def test_a_hold_that_may_overlap_does_not_restart_the_evidence(self):
        for over in (False, True):
            with self.fresh(over), patch.object(self.q, "HOLDS_RUNTIMES", True):
                self.assertEqual(self.slip_in(over=over, runtimes="off"), ["GUARDED"])

    def test_no_hold_begins_where_the_last_hold_cannot_be_read_or_written(self):
        def unread(path, *args, **kwargs):
            if path == self.q.LAST_HOLD:
                raise OSError("injected")
            return self.opened(path, *args, **kwargs)

        def unwritten(path, row):
            if path == self.q.LAST_HOLD:
                raise OSError("injected")
            self.q.replace_json(path, row)

        for place, name, fault in ((Path, "open", unread), (self.q, "atomic_json", unwritten)):
            with self.fresh(name):
                self.request("next", phase="waiting", drain_seconds=self.DRAIN_SECONDS)
                self.at(self.DRAIN, lambda: self.beside(lambda: self.drain_next(())))
                self.at(1100.0, self.drop)
                with patch.object(place, name, fault):
                    self.assertEqual(self.park(), 0)
                self.assertEqual(self.code, 75)
                self.assertRegex(self.said, r"QUIET-REFUSED .*(last-hold\.json|injected)")
                self.assertEqual(self.reports, [])

    @contextlib.contextmanager
    def unread_own(self, fails):
        """The second window's record is unread in each look for other holds where `fails(locked)`.

        Gives the times of those looks.
        """
        own = self.q.RECORDS / "next" / RECORD
        look, enter_hold = self.q.holding_window, self.q.enter_hold
        locked = failing = False
        failed = []

        def opened(path, *args, **kwargs):
            if failing and path == own:
                raise OSError("injected")
            return self.opened(path, *args, **kwargs)

        def looked(*args):
            nonlocal failing
            failing = fails(locked)
            if failing:
                failed.append(self.clock)
            try:
                return look(*args)
            finally:
                failing = False

        def entered(*args):
            nonlocal locked
            locked = True
            try:
                return enter_hold(*args)
            finally:
                locked = False

        with patch.object(Path, "open", opened), \
                patch.object(self.q, "holding_window", looked), \
                patch.object(self.q, "enter_hold", entered):
            yield failed

    def test_an_unread_record_of_its_own_before_the_sweep_is_read_again(self):
        for first in (self.DRAIN, self.DRAIN + 1):
            with self.fresh(first):
                with self.unread_own(
                        lambda locked, first=first: not (locked or failed)
                        and self.clock >= first) as failed:
                    self.assertEqual(self.hand_over(reaped=8.0), ["GUARDED"])
                self.assertEqual(len(failed), 1)
                self.assertGreaterEqual(self.began, self.busy_samples()[0] + 4)

    def test_an_unread_record_of_its_own_refuses_at_the_deadline_or_inside_the_lock(self):
        deadline = self.DRAIN + self.DRAIN_SECONDS
        for inside in (False, True):
            with self.fresh(inside):
                with self.unread_own(
                        lambda locked, inside=inside: locked == inside
                        and self.clock < deadline) as failed:
                    self.assertIsNone(self.hand_over())
                self.assertEqual((self.code, self.phase), (75, "draining"))
                self.assertRegex(self.said, r"QUIET-REFUSED window record next could not be read")
                if inside:
                    self.assertEqual(failed, [self.answered_at])
                    self.assertLess(self.answered_at, deadline)
                else:
                    self.assertGreater(len(failed), 1)
                    self.assertGreaterEqual(self.answered_at, deadline)

    def test_a_first_hold_that_never_ends_is_the_cause_named(self):
        with patch.object(self.q, "HOLDS_RUNTIMES", True):
            self.at(BARRIER, lambda: self.request(
                "first", phase="held", held_at=self.clock, barrier_at=self.clock,
                hold_runtimes="on"))
            self.at(BARRIER, lambda: self.request(
                "next", phase="waiting", drain_seconds=self.DRAIN_SECONDS))
            self.at(BARRIER + 5, lambda: self.beside(lambda: self.drain_next(())))
            self.at(1100.0, self.drop)
            self.request("first")
            self.assertEqual(self.park(), 0)
        self.assertEqual((self.code, self.phase), (75, "draining"))
        self.assertEqual(len(self.said.splitlines()), 1)
        self.assertRegex(self.said, r"QUIET-REFUSED window pid=42 .* still holds")

    def test_work_inside_the_hold_is_named(self):
        """Whether or not the hold begins inside the sample that has the work."""
        cases = {"straddling": ((.05, .3), 0.0), "later": ((3, 4), 0.0),
                 "after a wait": ((.05, .3), 8.0)}
        for name, (held, reaped) in cases.items():
            with self.fresh(name):
                report = self.hand_over([held], reaped)
                self.assertEqual(report[:2], ["BREACH", "pane uncovered"])
                found = [re.fullmatch(r"pane busy (\S+) (\d+\.\d+)-(\d+\.\d+)", line)
                         for line in report[2:]]
                self.assertTrue(found and all(found))
                if name != "later":
                    begun, ended = map(float, found[0].groups()[1:])
                    self.assertLess(begun, self.began)
                    self.assertGreater(ended, self.began)

    # --- A row that does not show the time up to the drain ---

    BEFORE, SHOWN = RELEASE + .2, 1034.3

    def unshown(self):
        """Each way a row can fail to vouch for the time before the drain."""
        cases = {"stale": {"covered_through": self.BEFORE}, "absent": {}}
        for value in ("soon", None, [], float("nan"), float("inf"), 10 ** 400):
            cases[f"covered_through {str(value)[:9]}"] = {"covered_through": value}
        cases["session"] = {"covered_through": "soon", "session": True}
        cases["session quiet_since"] = {
            "covered_through": self.BEFORE, "quiet_since": "soon", "session": True}
        return cases

    def check_refused(self, pid):
        self.assertEqual((self.code, self.phase), (75, "draining"))
        self.assertGreaterEqual(self.answered_at, self.DRAIN + self.DRAIN_SECONDS)
        self.assertRegex(self.said, rf"QUIET-REFUSED pane .*pid={pid}\b")

    def test_a_hold_waits_for_each_row_to_show_the_time_before_the_drain(self):
        for name, row in self.unshown().items():
            with self.fresh(name):
                self.at(RELEASE + .3, lambda row=row: self.write_other(**row))
                self.at(self.SHOWN, lambda: self.write_other(covered_through=self.clock))
                self.assertEqual(self.hand_over(), ["GUARDED"])
                self.assertGreaterEqual(self.began, self.SHOWN)
                # A sweep with an unusable stamp notes no row, so the session shows one sample more.
                self.assertLess(self.began, self.SHOWN + 1.2)

    def test_a_row_that_never_shows_it_refuses_the_hold(self):
        for name, row in self.unshown().items():
            with self.fresh(name):
                self.at(RELEASE + .3, lambda row=row: self.write_other(**row))
                self.assertIsNone(self.hand_over())
                self.check_refused(self.OTHER)

    def test_a_fresh_row_does_not_vouch_for_one_still_unpublished(self):
        """The session's own sample is the late one; the other row is ahead of it."""
        self.at(RELEASE + .3, lambda: self.write_other(covered_through=self.DRAIN + 50))
        self.work.append((RELEASE + .05, RELEASE + .45, 1))
        self.assertEqual(self.hand_over(), ["GUARDED"])
        self.assertGreater(self.began, self.busy_samples()[0])

    def test_a_row_that_is_not_written_shows_nothing(self):
        """The session parker samples on, and its writes fail until `until`."""
        for until in (self.SHOWN, 1200.0):
            with self.fresh(until):
                def publish(path, row, until=until):
                    if not RELEASE + .1 < self.clock < until:
                        self.publish(path, row)

                with patch.object(self.q, "write_parker", publish):
                    report = self.hand_over()
                if until == self.SHOWN:
                    self.assertEqual(report, ["GUARDED"])
                    self.assertGreaterEqual(self.began, until)
                else:
                    self.check_refused(os.getpid())


if __name__ == "__main__":
    unittest.main()
