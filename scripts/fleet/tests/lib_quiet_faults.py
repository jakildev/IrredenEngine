"""A quiet window's reads under faults, on a simulated clock and a simulated CPU counter.

The parker loop, the sampler, the barrier and the finish are the real ones.
Faults are raised at the file calls, so a case holds for any way the helper reads.
A process is read as on Linux, from a simulated /proc/<pid>/stat, on every host.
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
STAT = "stat"
MISSING = "(missing)"
START, BARRIER, FAULT, RELEASE = 1000.0, 1010.0, 1015.0, 1030.0


@functools.cache
def helper():
    """The helper, its parser, and where each of its paths lies under a lock root.

    One load serves every case: building the parser costs as much as a case does.
    """
    root = Path(tempfile.gettempdir()) / "no-such-lock-root"
    spec = importlib.util.spec_from_file_location("quiet_window", HELPER)
    module = importlib.util.module_from_spec(spec)
    with patch.dict(os.environ, IR_LOCK_ROOT=str(root)):
        spec.loader.exec_module(module)
    places = {name: value.relative_to(root) for name, value in vars(module).items()
              if isinstance(value, Path)}
    return module, module.parser(), places


class QuietFaults(unittest.TestCase):
    """One simulated host per case: its clock, CPU counter, file faults and other processes."""

    def setUp(self):
        self.root = Path(self.enterContext(tempfile.TemporaryDirectory()))
        self.enterContext(patch.dict(os.environ, IR_LOCK_ROOT=str(self.root)))
        for name in ("IR_QUIET_NOW", "IR_QUIET_OWNER", "FLEET_QUIET_LEASE_ID"):
            os.environ.pop(name, None)
        self.q, self.parser, places = helper()
        q = self.q
        for name, place in places.items():
            setattr(q, name, self.root / place)
        self.clock = START
        self.actions = []
        self.work = []
        self.dead = set()
        # A process' start stamp and state where they are not 1 and "S".
        self.stamps, self.states = {}, {}
        # (pid, until): that process' stat cannot be read before then. `unread` has the
        # number of rows written before each read that failed for it.
        self.unreadable, self.unread = (0, 0.0), []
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
        self.enterContext(patch.object(q.platform, "system", return_value="Linux"))
        self.enterContext(patch.object(q, "windows_process_start", self.windows_start))
        self.enterContext(patch.object(
            q, "windows_native_alive", lambda pid, strict=False: pid not in self.dead))
        self.enterContext(patch.object(q, "windows_native_pid", lambda pid, _="": pid))
        self.enterContext(patch.object(q, "tree_snapshot", self.snapshot))
        self.enterContext(patch.object(q, "cpu_times", lambda pids: {
            pid: total for pid, total in self.children.items() if pid in pids}))
        self.enterContext(patch.object(q, "write_parker", self.publish))
        self.real_open, self.real_iterdir = Path.open, Path.iterdir
        self.real_glob, self.real_text = Path.glob, Path.read_text
        case = self
        self.enterContext(patch.object(
            Path, "open", lambda path, *args, **kwargs: case.opened(path, *args, **kwargs)))
        self.enterContext(patch.object(Path, "iterdir", lambda path: case.entries(path)))
        self.enterContext(patch.object(
            Path, "read_text", lambda path, *args, **kwargs: case.text(path, *args, **kwargs)))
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

    def text(self, path, *args, **kwargs):
        if path.name != STAT:
            return self.real_text(path, *args, **kwargs)
        return self.read(path, lambda: self.stat(int(path.parent.name)))

    def stat(self, pid):
        """The line Linux gives for `pid`, up to its start stamp."""
        if pid in self.dead:
            raise FileNotFoundError(errno.ENOENT, "no such process")
        if pid == self.unreadable[0] and self.clock < self.unreadable[1]:
            self.unread.append(len(self.rows))
            raise OSError(errno.EIO, "injected")
        state, stamp = self.states.get(pid, "S"), self.stamps.get(pid, 1)
        return f"{pid} (a (process)) {state} " + "0 " * 18 + f"{stamp} 0\n"

    def windows_start(self, pid):
        try:
            line = self.text(Path("/proc") / str(pid) / STAT)
            return int(line.split(") ")[-1].split()[19])
        except (OSError, ValueError, IndexError):
            return None

    # --- The parts beside the parker ---

    def run_cmd(self, *words):
        args = self.parser.parse_args(words)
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

    def stall(self, seconds, *work):
        """The failing read takes `seconds`; each (from, to, cores) of `work` runs inside it."""
        self.work += [(self.clock + begun, self.clock + ended, cores)
                      for begun, ended, cores in work]
        self.advance(seconds)

    # --- One read of many ---

    def watched_hold(self, nth=None, act=None, work=()):
        """A hold with one poll watched, and a second hold after it; the reads of that poll."""
        self.work += work
        self.request()
        self.at(BARRIER, self.hold)
        self.at(FAULT, lambda: self.watch_poll(nth, act))
        self.at(RELEASE, self.end_hold)
        self.at(RELEASE + 4, lambda: self.request("later"))
        self.at(RELEASE + 7, lambda: self.hold("later"))
        self.at(RELEASE + 11, lambda: self.end_hold("later"))
        self.at(RELEASE + 15, self.drop)
        self.assertEqual(self.park(), 0)
        self.assertGreaterEqual(self.ended_at, RELEASE + 15)
        self.assertEqual(len(self.reports), 2)
        self.assertEqual(self.reports[1], ["GUARDED"])
        return self.reads

    def failed(self, _):
        raise OSError(errno.EIO, "injected")

    def guarded(self, report):
        self.assertEqual(report, ["GUARDED"])

    def breached(self, report):
        self.assertEqual(report[0], "BREACH")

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

    def each_stat_fault(self, watched, check):
        """`watched(nth, act)` once per fault of each process it reads; `check` after each."""
        with self.fresh("reads"):
            reads = watched(None, None)
        nths = [nth for nth, path in enumerate(reads) if path.name == STAT]
        self.assertTrue(nths)

        def shown(change):
            return lambda whole: change(whole())

        faults = {
            "failed": self.failed,
            "empty": shown(lambda line: ""),
            "cut short": shown(lambda line: line[:20]),
            "another's": shown(lambda line: line.replace(" 1 ", " 7 ")),
            "ended": shown(lambda line: line.replace(") S", ") Z")),
        }
        for nth, name in itertools.product(nths, faults):
            with self.fresh((nth, str(reads[nth]), name)):
                watched(nth, faults[name])
                self.assertEqual(len(self.fired), 1)
                check()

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

    def record_stop(self):
        """A stopped runtime recorded in a lease of its own; returns the stop, logs its signals."""
        self.run_cmd("lease-create", "other", "--pid", "42")
        stop = self.q.lease_path("other") / self.q.RUNTIME_HELD_FILE
        self.q.atomic_json(stop, {"lease": "l", "pid": 500, "start_time": 1, "tag": "other"})
        self.continued = []
        self.enterContext(patch.object(
            self.q.os, "kill", lambda pid, _: self.continued.append((self.clock, pid))))
        return stop
