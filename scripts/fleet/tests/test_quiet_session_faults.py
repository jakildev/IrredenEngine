"""A session parker whose reads fail, on a simulated clock and a simulated CPU counter.

The parker loop, the sampler and the finish are the real ones. Faults are
raised at the file calls, so a case holds for any way the parker reads.
"""

import contextlib
import errno
import functools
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
MISSING = "(missing)"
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
        self.reads = None
        # Other processes of the tree, with the CPU seconds each has used so far.
        self.children = {}
        self.enterContext(patch.object(q.time, "time", lambda: self.clock))
        self.enterContext(patch.object(q.time, "sleep", self.advance))
        self.enterContext(patch.object(q, "pid_alive", lambda pid, _="": pid not in self.dead))
        self.enterContext(patch.object(q, "process_start", return_value=1))
        self.enterContext(patch.object(q, "windows_native_pid", return_value=42))
        self.enterContext(patch.object(q, "tree_snapshot", self.snapshot))
        self.enterContext(patch.object(q, "cpu_times", lambda pids: {
            pid: total for pid, total in self.children.items() if pid in pids}))
        self.enterContext(patch.object(q, "write_parker", self.publish))
        self.real_open, self.real_iterdir = Path.open, Path.iterdir
        self.real_glob = Path.glob
        case = self
        self.enterContext(patch.object(
            Path, "open", lambda path, *args, **kwargs: case.opened(path, *args, **kwargs)))
        self.enterContext(patch.object(Path, "iterdir", lambda path: case.entries(path)))
        self.enterContext(patch.object(
            Path, "glob", lambda path, pattern: case.matches(path, pattern)))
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

    def snapshot(self, _, excluded, *rest):
        used = sum(
            cores * max(0.0, min(self.clock, end) - start) for start, end, cores in self.work
        )
        parents = {42: 1, **dict.fromkeys(self.children, 42)}
        seen = {pid: total for pid, total in self.children.items() if pid not in excluded}
        return {42: used, **seen}, parents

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

    def watch_poll(self, nth=None, act=None):
        """List the reads up to the end of the next whole poll; `act` answers read `nth`."""
        self.reads, self.nth, self.act = [], nth, act
        self.watched_until = len(self.rows) + 2

    def read(self, path, whole):
        """`whole()`, or what the watched poll's fault makes of it."""
        if self.reads is None or len(self.rows) >= self.watched_until:
            return whole()
        self.reads.append(path)
        if len(self.reads) - 1 != self.nth:
            return whole()
        self.fired.append(self.clock)
        return self.act(whole)

    def opened(self, path, *args, **kwargs):
        if not args and "mode" not in kwargs:
            return self.read(path, lambda: self.opened_file(path, **kwargs))
        return self.real_open(path, *args, **kwargs)

    def opened_file(self, path, *args, **kwargs):
        if path.name == LEASE and not args and self.damaged:
            self.fired.append(self.clock)
            self.rows_at_fault.append(len(self.rows))
            return io.StringIO(self.damaged.pop())
        if path.name in (LEASE, RECORD) and not args:
            self.fault(path.name)
        return self.real_open(path, *args, **kwargs)

    def entries(self, path):
        def whole():
            if path == self.q.RECORDS:
                self.fault(LISTING)
            return self.real_iterdir(path)

        return self.read(path, whole)

    def matches(self, path, pattern):
        return self.read(path, lambda: self.real_glob(path, pattern))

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

    # --- Every read of a poll ---

    def watched_hold(self, nth=None, act=None, work=()):
        """A hold with one poll watched, and a second hold after it; the reads of that poll."""
        self.work += work
        self.request()
        self.at(BARRIER, self.hold)
        self.at(FAULT, lambda: self.watch_poll(nth, act))
        self.at(RELEASE, self.end_hold)
        self.at(1040.0, lambda: self.request("later"))
        self.at(1050.0, lambda: self.hold("later"))
        self.at(1060.0, lambda: self.end_hold("later"))
        self.at(1100.0, self.drop)
        self.assertEqual(self.park(), 0)
        self.assertGreaterEqual(self.ended_at, 1100.0)
        self.assertEqual(len(self.reports), 2)
        self.assertEqual(self.reports[1], ["GUARDED"])
        return self.reads

    # Work in the watched poll's own sample, which makes it read what a busy sample does.
    SPIKE = ((FAULT + .2, FAULT + .9, 1),)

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

    def failed(self, _):
        raise OSError(errno.EIO, "injected")

    def guarded(self, report):
        self.assertEqual(report, ["GUARDED"])

    def breached(self, report):
        self.assertEqual(report[0], "BREACH")

    def names_the_gap(self, report):
        self.assertEqual(report[:2], ["BREACH", "pane uncovered"])
        self.assertRegex(report[2], r"^pane busy 0\.5")

    def test_any_read_of_a_poll_may_fail(self):
        self.each_read(self.failed, self.guarded)
        self.each_read(self.failed, self.breached, self.SPIKE)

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

    @staticmethod
    def damaged_file(whole, damage):
        """The file of `whole()` as one damaged read shows it: a text, or a (field, value)."""
        with whole() as file:
            row = json.load(file)
        if isinstance(damage, str):
            return io.StringIO(damage)
        field, value = damage
        row[field] = value
        if value == MISSING:
            del row[field]
        return io.StringIO(json.dumps(row))

    def each_damage(self, watched, values, check, texts=(), names=None):
        """`watched(nth, act)` once per damage of each file it reads; `check` after each."""
        with self.fresh("reads"):
            reads = watched(None, None)
        for nth, path in enumerate(reads):
            if path.suffix != ".json" or names and path.name not in names:
                continue
            with self.fresh((nth, path.name, "fields")):
                fields, there = [], []

                def note(whole, fields=fields, there=there):
                    with whole() as file:
                        text = file.read()
                    there.append(path)
                    fields.extend(json.loads(text))
                    return io.StringIO(text)

                watched(nth, note)
            if not there:
                continue
            self.assertTrue(fields)
            for damage in (*texts, *itertools.product(fields, values)):
                with self.fresh((nth, path.name, damage)):
                    watched(nth, functools.partial(self.damaged_file, damage=damage))
                    self.assertEqual(len(self.fired), 1)
                    check()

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

    @contextlib.contextmanager
    def damaged_at(self, target, nth, damage):
        """Read `nth` of `target` finds it damaged; yields the count of its reads."""
        reads = []

        def opened(path, *args, **kwargs):
            whole = functools.partial(self.real_open, path, *args, **kwargs)
            if path != target or args or "mode" in kwargs:
                return whole()
            reads.append(path)
            return self.damaged_file(whole, damage) if len(reads) - 1 == nth else whole()

        with patch.object(self, "opened", opened):
            yield reads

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

    # --- The stops of a hold ---

    def record_stop(self):
        """A stopped runtime recorded in a lease of its own; returns the stop, logs its signals."""
        self.run_cmd("lease-create", "other", "--pid", "42")
        stop = self.q.lease_path("other") / self.q.RUNTIME_HELD_FILE
        self.q.atomic_json(stop, {"lease": "l", "pid": 500, "start_time": 1, "tag": "other"})
        self.continued = []
        self.enterContext(patch.object(
            self.q.os, "kill", lambda pid, _: self.continued.append((self.clock, pid))))
        return stop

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
        stop = self.record_stop() if self.q.HOLDS_RUNTIMES else None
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
        self.each_damage(watched, (MISSING, None, -1, "released", "x"),
                         lambda: self.assertEqual(self.left, whole), ("{}",))
        self.each_damage(watched, (), unread, ("", "{", "[]"))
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
            own = self.lease / self.q.RUNTIME_HELD_FILE
            self.q.atomic_json(own, {**self.q.read_json(stop), "pid": 400, "tag": "pane"})
            stop.unlink()
            for tag, pid in (("pane", 400), ("other", 500)):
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
                "code": code, "signalled": [pid for _, pid in self.continued],
                "stopped": [own.exists(), stop.exists()], "phase": record.get("phase"),
                "fields": sorted(record),
            }
            return reads

        with self.fresh("control"):
            watched(None, None)
            whole = self.left
        self.assertEqual((whole["code"], whole["signalled"]), (0, [400, 500]))
        self.assertEqual(whole["stopped"], [False, True])
        self.each_damage(watched, (MISSING, None, -1, "released"),
                         lambda: self.assertEqual(self.left, whole), ("{}",))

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
