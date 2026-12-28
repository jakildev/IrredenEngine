"""A session parker whose reads fail, on a simulated clock and a simulated CPU counter.

The parker loop, the sampler and the finish are the real ones. Faults are
raised at the file calls, so a case holds for any way the parker reads.
"""

import contextlib
import errno
import importlib.util
import io
import itertools
import json
import os
import sys
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

HELPER = Path(__file__).resolve().parents[3] / "engine/tools/lib/quiet_window.py"
if not HELPER.exists():
    print(f"SKIP: missing {HELPER}", file=sys.stderr)
    sys.exit(3)

LEASE, LISTING, RECORD = "lease.json", "records", "record.json"
START, BARRIER, FAULT, RELEASE = 1000.0, 1010.0, 1015.0, 1030.0


class SessionFaults(unittest.TestCase):
    def setUp(self):
        self.root = Path(self.enterContext(tempfile.TemporaryDirectory()))
        self.enterContext(patch.dict(os.environ, IR_LOCK_ROOT=str(self.root)))
        for name in ("IR_QUIET_NOW", "IR_QUIET_OWNER", "FLEET_QUIET_LEASE_ID"):
            os.environ.pop(name, None)
        spec = importlib.util.spec_from_file_location("quiet_window", HELPER)
        self.q = q = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(q)
        self.clock = START
        self.actions = []
        self.work = []
        self.dead = set()
        self.armed = {}
        self.damaged = []
        self.fired = []
        self.rows_at_fault = []
        self.on_fault = lambda: None
        self.rows = []
        self.release = None
        self.reports = []
        self.enterContext(patch.object(q.time, "time", lambda: self.clock))
        self.enterContext(patch.object(q.time, "sleep", self.advance))
        self.enterContext(patch.object(q, "pid_alive", lambda pid, _="": pid not in self.dead))
        self.enterContext(patch.object(q, "process_start", return_value=1))
        self.enterContext(patch.object(q, "windows_native_pid", return_value=42))
        self.enterContext(patch.object(q, "tree_snapshot", self.snapshot))
        self.enterContext(patch.object(q, "write_parker", self.publish))
        self.real_open, self.real_iterdir = Path.open, Path.iterdir
        case = self
        self.enterContext(patch.object(
            Path, "open", lambda path, *args, **kwargs: case.opened(path, *args, **kwargs)))
        self.enterContext(patch.object(Path, "iterdir", lambda path: case.entries(path)))
        q.LEASES.mkdir(parents=True)
        q.RECORDS.mkdir(parents=True)
        self.lease = q.lease_path("pane")
        self.create_lease()

    # --- The simulated host ---

    def advance(self, seconds):
        end = self.clock + max(seconds, 0.001)
        while self.actions and self.actions[0][0] <= end:
            at, action = self.actions.pop(0)
            self.clock = max(self.clock, at)
            action()
        self.clock = max(self.clock, end)

    def at(self, stamp, action):
        self.actions.append((stamp, action))
        self.actions.sort(key=lambda entry: entry[0])

    def snapshot(self, *_):
        used = sum(
            cores * max(0.0, min(self.clock, end) - start) for start, end, cores in self.work
        )
        return {42: used}, {42: 1}

    def fault(self, kind):
        if not self.armed.get(kind):
            return
        self.armed[kind] -= 1
        self.fired.append(self.clock)
        self.rows_at_fault.append(len(self.rows))
        self.on_fault()
        raise OSError(errno.EIO, "injected")

    def damage(self, count, **changes):
        """The next `count` reads of the lease find it changed; None removes a field."""
        whole = self.q.read_json(self.lease / LEASE)
        text = json.dumps({key: value for key, value in {**whole, **changes}.items()
                           if value is not None})
        self.damaged = [text] * count

    def damaged_ids(self):
        """Ids one damaged read can show in place of the lease's; the last has the right form."""
        whole = self.q.read_json(self.lease / LEASE)["id"]
        return [whole[:-1], whole + "0", "A" + whole[1:], "g" + whole[1:], whole + "\n",
                whole[:-1] + ("1" if whole.endswith("0") else "0")]

    def opened(self, path, *args, **kwargs):
        if path.name == LEASE and not args and self.damaged:
            self.fired.append(self.clock)
            self.rows_at_fault.append(len(self.rows))
            return io.StringIO(self.damaged.pop())
        if path.name in (LEASE, RECORD) and not args:
            self.fault(path.name)
        return self.real_open(path, *args, **kwargs)

    def entries(self, path):
        if path == self.q.RECORDS:
            self.fault(LISTING)
        return self.real_iterdir(path)

    # --- The parts beside the parker ---

    def run_cmd(self, *words):
        args = self.q.parser().parse_args(words)
        with contextlib.redirect_stderr(io.StringIO()):
            return args.func(args)

    def create_lease(self):
        self.run_cmd("lease-create", "pane", "--pid", "42")

    def request(self, name="hold", **values):
        row = dict(pid=42, phase="draining", requested_at=self.clock, draining_at=self.clock,
                   linger_seconds=0, max_seconds=2000, settle_cpu=.3, settle_sample_seconds=1,
                   settle_quiet_seconds=4, snapshot=["pane"], hold_runtimes="off")
        self.q.atomic_json(self.q.RECORDS / name / RECORD, {**row, **values})

    def hold(self, name="hold"):
        self.request(name, phase="held", held_at=self.clock, barrier_at=self.clock)

    def end_hold(self, name="hold"):
        self.release = (self.clock, name)

    def finish(self):
        """The finish at the release, once the parker's last row for it is on disk."""
        (released_at, name), self.release = self.release, None
        resumed, self.clock = self.clock, released_at
        actions, self.actions = self.actions, []
        report = self.root / f"report-{len(self.reports)}"
        self.run_cmd("finish", name, "0", "--report", str(report))
        self.reports.append(report.read_text().splitlines())
        self.actions, self.clock = actions, max(self.clock, resumed)

    def publish(self, path, row):
        with contextlib.suppress(FileNotFoundError):
            self.q.replace_json(path, row)
        self.rows.append(dict(row))
        if self.release and (row["covered_through"] >= self.release[0]
                             or self.clock > self.release[0] + 3):
            self.finish()

    def park(self):
        """The session parker's whole life; ends with the lease unless a case ends it sooner."""
        code = self.run_cmd("park", "pane", "--session", "--launcher-pid", "42")
        self.ended_at = self.clock
        if self.release:
            self.finish()
        return code

    def drop(self):
        self.run_cmd("lease-drop", "pane")

    def arm(self, kind, count):
        self.armed[kind] = count

    def one_hold(self, kind=None, count=1, until=1100.0):
        """A hold with `count` failures of `kind` inside it, then the lease's end at `until`."""
        self.request()
        self.at(BARRIER, self.hold)
        if kind:
            self.at(FAULT, lambda: self.arm(kind, count))
        self.at(RELEASE, self.end_hold)
        self.at(until, self.drop)
        self.assertEqual(self.park(), 0)
        self.assertGreaterEqual(self.ended_at, until)
        self.assertEqual(len(self.fired), count if kind else 0)

    @contextlib.contextmanager
    def fresh(self, case):
        """A subtest on a host of its own."""
        with self.subTest(case=case):
            self.doCleanups()
            self.setUp()
            yield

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

    def stall(self, seconds, *work):
        """The failing read takes `seconds`; each (from, to, cores) of `work` runs inside it."""
        self.work += [(self.clock + begun, self.clock + ended, cores)
                      for begun, ended, cores in work]
        self.advance(seconds)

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
                    os.environ["FLEET_QUIET_LEASE_ID"] = self.q.read_json(self.lease / LEASE)["id"]
                    os.environ["IR_QUIET_OWNER"] = "pane"
                self.damage(count, id=None if nth is None else self.damaged_ids()[nth])
                self.at(1100.0, self.drop)
                self.assertEqual(self.park(), 0)
                self.assertEqual(len(self.fired), count)
                self.assertGreaterEqual(self.ended_at, 1100.0)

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


if __name__ == "__main__":
    unittest.main()
