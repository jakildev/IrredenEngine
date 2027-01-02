#!/usr/bin/env python3
"""Windows coverage for the quiet-window process model.

The owner-token, MSYS process-map, park runtime-root, CPU-time, parker-row,
reaped-child, overlapping-hold, ended-park, killed-park, launcher-pin, lease-binding,
quiet-time, proven-lineage, hold-lock and record-scan cases run on every host; the
ended-process cases read a Linux stat line and run everywhere but native
Windows, and their macOS twins read libproc there; the classes gated on native
Windows drive real MSYS processes.
"""

import argparse
import contextlib
import functools
import importlib.util
import io
import itertools
import json
import os
import platform
import signal
import subprocess
import sys
import tempfile
import threading
import time
import unittest
from pathlib import Path
from unittest import mock

REPO_ROOT = Path(__file__).resolve().parents[3]
HELPER_PATH = REPO_ROOT / "engine" / "tools" / "lib" / "quiet_window.py"


def load_helper(lock_root: Path):
    os.environ["IR_LOCK_ROOT"] = str(lock_root)
    spec = importlib.util.spec_from_file_location("quiet_window", HELPER_PATH)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


class OwnerTokenTest(unittest.TestCase):
    def test_owner_token_selects_native_pid(self):
        with tempfile.TemporaryDirectory() as temp:
            helper = load_helper(Path(temp))
            self.assertEqual(helper.windows_native_pid(17, "42 msys-root"), 42)
            self.assertEqual(helper.windows_native_pid(17), 17)

    def test_liveness_uses_owner_token_on_windows(self):
        with tempfile.TemporaryDirectory() as temp:
            helper = load_helper(Path(temp))
            probed = []
            helper.windows_native_alive = lambda pid: probed.append(pid) or True
            with mock.patch.object(helper.os, "name", "nt"):
                self.assertTrue(helper.pid_alive(17, "42 msys-root"))
            self.assertEqual(probed, [42])


# The issue's probe, as Win32 creator links: the parker python (700) was
# started by a live shell (600) whose creator (550) is an exited exec stub,
# so the walk dies before the measurement root shell (100).
ROOT, MATRIX, OUTSIDER, HOLDER = 100, 900, 950, 50
WIN32_PARENTS = {
    700: 600,
    600: 500,
    500: 550,
    ROOT: HOLDER,
    MATRIX: 560,
    OUTSIDER: HOLDER,
    HOLDER: 1,
}
# The same runtime's `ps`: MSYS pid, MSYS ppid, PGID, WINPID. The exec'd
# shell (MSYS 21, Windows 500) and the matrix (MSYS 30, Windows 900) both
# hang under the root shell (MSYS 20, Windows 100).
MSYS_PS = """\
      PID    PPID    PGID     WINPID   TTY         UID    STIME COMMAND
       20       1      20        100  ?         197609 15:22:37 /usr/bin/bash
       21      20      20        500  ?         197609 15:22:37 /usr/bin/bash
       22      21      20        700  ?         197609 15:22:37 /mingw64/bin/python3
I      30      20      20        900  pty1      197609 15:22:37 /usr/bin/bash
"""
RUNTIME = Path("C:/Program Files/Git/")


def patch_windows(helper, ps_text=MSYS_PS):
    calls = []

    def fake_run(argv, **kwargs):
        calls.append(argv)
        return subprocess.CompletedProcess(argv, 0, stdout=ps_text, stderr="")

    stack = [
        mock.patch.object(helper.platform, "system", return_value="Windows"),
        mock.patch.object(helper, "win32_parents", return_value=dict(WIN32_PARENTS)),
        mock.patch.object(helper.subprocess, "run", side_effect=fake_run),
    ]
    return stack, calls


class MsysProcessMapTest(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.helper = load_helper(Path(temp.name))
        patches, self.ps_calls = patch_windows(self.helper)
        for patch in patches:
            patch.start()
            self.addCleanup(patch.stop)

    def resolve(self, root):
        stderr = io.StringIO()
        with mock.patch.object(self.helper.os, "getppid", return_value=600), \
                mock.patch.object(self.helper.sys, "stderr", stderr):
            resolved = self.helper.resolve_measurement_root(root, (RUNTIME,))
        return resolved, stderr.getvalue()

    def test_root_reached_only_through_msys_parentage_is_accepted(self):
        resolved, warning = self.resolve(ROOT)
        self.assertEqual(resolved, ROOT)
        self.assertEqual(warning, "")

    def test_sibling_root_is_rejected_with_the_existing_message(self):
        resolved, warning = self.resolve(OUTSIDER)
        self.assertEqual(resolved, 0)
        self.assertIn(f"ignoring non-ancestor IR_QUIET_MEASURE_ROOT={OUTSIDER}", warning)

    def test_win32_links_alone_do_not_reach_the_root(self):
        with mock.patch.object(self.helper.os, "getppid", return_value=600), \
                mock.patch.object(self.helper.sys, "stderr", io.StringIO()):
            self.assertEqual(self.helper.resolve_measurement_root(ROOT, ()), 0)

    def test_measurement_subtree_is_excluded_from_the_sampled_members(self):
        with mock.patch.object(self.helper, "cpu_time", return_value=1.0):
            whole, _ = self.helper.tree_snapshot(HOLDER, set(), (RUNTIME,))
            members, _ = self.helper.tree_snapshot(HOLDER, {ROOT}, (RUNTIME,))
        self.assertIn(MATRIX, whole)
        self.assertIn(700, whole)
        self.assertEqual(set(members), {HOLDER, OUTSIDER})

    def test_runtime_root_with_a_space_is_one_argv_element(self):
        self.helper.process_parents((RUNTIME,))
        self.assertEqual(self.ps_calls, [[str(RUNTIME / "usr" / "bin" / "ps.exe")]])

    def test_status_letter_rows_parse_like_plain_rows(self):
        plain = MSYS_PS.replace("I      30", "       30")
        self.assertEqual(self.helper.parse_msys_ps(MSYS_PS), self.helper.parse_msys_ps(plain))
        self.assertEqual(self.helper.parse_msys_ps(MSYS_PS)[30], (20, MATRIX))

    def test_unreadable_runtime_table_fails_closed(self):
        for outcome in (
            FileNotFoundError("ps.exe"),
            subprocess.TimeoutExpired("ps.exe", 5),
            subprocess.CalledProcessError(1, "ps.exe"),
        ):
            with self.subTest(outcome=type(outcome).__name__), \
                    mock.patch.object(self.helper.subprocess, "run", side_effect=outcome):
                with self.assertRaises((OSError, subprocess.SubprocessError)):
                    self.helper.process_parents((RUNTIME,))
                self.assertEqual(self.resolve(ROOT)[0], 0)


SECOND_RUNTIME = Path("C:/msys64/")
PARKER_START = 133_000_000_000_000_000
MSYS_PS_HEADER = MSYS_PS.splitlines(keepends=True)[0]


def ps_exe(runtime_root):
    return str(runtime_root / "usr" / "bin" / "ps.exe")


class NativeWindowsOs:
    """The helper's `os` as a parker sees it under the 600 shell; the rest is the real module."""

    name = "nt"

    @staticmethod
    def getppid():
        return 600

    def __getattr__(self, attr):
        return getattr(os, attr)


class ParkRuntimeRootsTest(unittest.TestCase):
    """cmd_park takes one runtime root from the lease owner token and one from --runtime-root."""

    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.helper = load_helper(Path(temp.name))
        self.helper.atomic_json(
            self.helper.lease_path("pane") / "lease.json",
            {"tag": "pane", "holder_pid": 5, "owner_token": f"{HOLDER} {RUNTIME}"},
        )
        for patch in (
            mock.patch.object(self.helper, "os", NativeWindowsOs()),
            mock.patch.object(self.helper.platform, "system", return_value="Windows"),
            mock.patch.object(self.helper, "win32_parents", return_value=dict(WIN32_PARENTS)),
            mock.patch.object(self.helper, "windows_native_alive", return_value=True),
            mock.patch.object(self.helper, "windows_process_start", return_value=PARKER_START),
            # Else the process that runs the suite keeps the parker's handler.
            mock.patch.object(self.helper, "signal"),
        ):
            patch.start()
            self.addCleanup(patch.stop)

    def park(self, run):
        """One held sample then off; returns every parker state written and stderr."""
        args = argparse.Namespace(
            tag="pane",
            measurement_root=20,
            measurement_root_token=f"{ROOT} {RUNTIME}",
            runtime_root=str(SECOND_RUNTIME),
            launcher_token="run-a",
            deadline=0.0,
        )
        held = {
            "state": "held",
            "records": [{"state": "held", "settle_sample_seconds": 0.0, "settle_cpu": 0.5}],
        }
        written = []
        real_replace_json = self.helper.replace_json

        def record(path, value):
            if "parkers" in path.parts and path.suffix == ".json":
                written.append(dict(value))
            real_replace_json(path, value)

        stderr = io.StringIO()
        with mock.patch.object(self.helper.subprocess, "run", side_effect=run), \
                mock.patch.object(self.helper, "status_payload",
                                  side_effect=[held, {"state": "off"}, {"state": "off"}]), \
                mock.patch.object(self.helper, "replace_json", side_effect=record), \
                mock.patch.object(self.helper.sys, "stderr", stderr):
            self.assertEqual(self.helper.cmd_park(args), 0)
        return written, stderr.getvalue()

    def test_msys_only_ancestor_is_retained_from_either_runtime_root(self):
        for live in (RUNTIME, SECOND_RUNTIME):
            with self.subTest(table=str(live)):
                calls = []

                def run(argv, **kwargs):
                    calls.append(argv[0])
                    text = MSYS_PS if argv[0] == ps_exe(live) else MSYS_PS_HEADER
                    return subprocess.CompletedProcess(argv, 0, stdout=text, stderr="")

                sampled = mock.Mock(return_value=(0.0, 1.0, 2.0))
                with mock.patch.object(self.helper, "sample_cores", sampled):
                    written, warning = self.park(run)
                self.assertEqual(warning, "")
                self.assertEqual(written[0]["measurement_root"], ROOT)
                self.assertEqual(written[0]["launcher_token"], "run-a")
                self.assertEqual(written[0]["start_time"], PARKER_START)
                self.assertEqual(sorted(calls), sorted([ps_exe(RUNTIME), ps_exe(SECOND_RUNTIME)]))
                holder, excluded, _, runtime_roots = sampled.call_args.args
                self.assertEqual(holder, HOLDER)
                self.assertIn(ROOT, excluded)
                self.assertEqual(set(runtime_roots), {RUNTIME, SECOND_RUNTIME})

    def park_with_replace(self, fail_first):
        """park() with the first `fail_first` replaces of its row refused, as for an open target."""
        calls = []

        def replace(source, target):
            if target.suffix != ".json":
                os.replace(source, target)
                return
            calls.append(target)
            if len(calls) <= fail_first:
                raise PermissionError(5, "Access is denied", str(target))
            os.replace(source, target)

        def run(argv, **kwargs):
            return subprocess.CompletedProcess(argv, 0, stdout=MSYS_PS, stderr="")

        sampled = mock.Mock(return_value=(0.0, 1.0, 2.0))
        with mock.patch.object(self.helper.os, "replace", replace, create=True), \
                mock.patch.object(self.helper.time, "sleep"), \
                mock.patch.object(self.helper, "sample_cores", sampled):
            written, warning = self.park(run)
        return written, warning, calls, sampled

    def test_contended_parker_write_is_retried_into_place(self):
        written, warning, calls, sampled = self.park_with_replace(fail_first=2)
        self.assertEqual(warning, "")
        self.assertEqual(len(calls), 2 + len(written))
        self.assertEqual([row["state"] for row in written], ["busy", "parked", "busy"])
        sampled.assert_called_once()

    def test_parker_write_that_never_lands_is_logged_and_parking_continues(self):
        written, warning, calls, sampled = self.park_with_replace(fail_first=10**6)
        self.assertEqual(len(calls), len(written) * self.helper.REPLACE_ATTEMPTS)
        self.assertEqual(warning.count("parker row write failed, parker continues"), len(written))
        self.assertEqual([row["state"] for row in written], ["busy", "parked", "busy"])
        sampled.assert_called_once()
        self.assertEqual([entry.name for entry in
                          (self.helper.lease_path("pane") / "parkers").iterdir()],
                         [self.helper.ROWS_LOCK])

    def test_unreadable_runtime_table_drops_the_root_and_samples_busy(self):
        for outcome in (
            FileNotFoundError("ps.exe"),
            subprocess.TimeoutExpired("ps.exe", 5),
            subprocess.CalledProcessError(1, "ps.exe"),
        ):
            with self.subTest(outcome=type(outcome).__name__), \
                    mock.patch.object(self.helper, "cpu_time", return_value=0.0):
                written, warning = self.park(mock.Mock(side_effect=outcome))
                self.assertIn(f"ignoring non-ancestor IR_QUIET_MEASURE_ROOT={ROOT}", warning)
                self.assertEqual(written[0]["measurement_root"], 0)
                self.assertEqual(written[1]["state"], "busy")


class FakeKernel32:
    def __init__(self, openable, readable=None, starts=None):
        self.openable = openable
        self.readable = openable if readable is None else readable
        self.starts = starts or {}
        self.closed = []

    def OpenProcess(self, access, inherit, pid):
        return 1000 + pid if pid in self.openable else 0

    def GetProcessTimes(self, handle, *times):
        if handle - 1000 not in self.readable:
            return 0
        times[0]._obj.value = self.starts.get(handle - 1000, 0)
        times[2]._obj.value = 30_000_000
        times[3]._obj.value = 20_000_000
        return 1

    def CloseHandle(self, handle):
        self.closed.append(handle)
        return 1


class WindowsCpuTimeTest(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.helper = load_helper(Path(temp.name))
        patch = mock.patch.object(self.helper.platform, "system", return_value="Windows")
        patch.start()
        self.addCleanup(patch.stop)

    def test_cpu_time_reads_user_and_kernel_time(self):
        fake = FakeKernel32({HOLDER})
        with mock.patch.object(self.helper, "kernel32", return_value=fake):
            self.assertAlmostEqual(self.helper.cpu_time(HOLDER), 5.0)
        self.assertEqual(fake.closed, [1000 + HOLDER])

    def snapshot(self, fake):
        with mock.patch.object(self.helper, "kernel32", return_value=fake), \
                mock.patch.object(
                    self.helper, "process_parents", return_value={OUTSIDER: HOLDER}
                ):
            return self.helper.tree_snapshot(HOLDER, set())[0]

    def test_member_that_cannot_be_opened_or_read_is_skipped(self):
        unopenable = FakeKernel32({HOLDER})
        unreadable = FakeKernel32({HOLDER, OUTSIDER}, readable={HOLDER})
        for name, fake in (("open", unopenable), ("read", unreadable)):
            with self.subTest(failure=name):
                self.assertEqual(set(self.snapshot(fake)), {HOLDER})
        self.assertIn(1000 + OUTSIDER, unreadable.closed)

    def test_missing_holder_still_raises(self):
        with self.assertRaises(ProcessLookupError):
            self.snapshot(FakeKernel32({OUTSIDER}))


class ParkerRowsTest(unittest.TestCase):
    """Parker rows on a Windows host, every pid alive unless a case says otherwise."""

    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.helper = load_helper(Path(temp.name))
        self.parkers = self.helper.lease_path("pane") / "parkers"
        self.alive = mock.Mock(return_value=True)
        for patch in (
            mock.patch.object(self.helper, "os", NativeWindowsOs()),
            mock.patch.object(self.helper, "windows_native_alive", self.alive),
        ):
            patch.start()
            self.addCleanup(patch.stop)

    def write(self, pid, **fields):
        row = {"pid": pid, "owner_token": str(pid), "state": "parked",
               "note": f"{pid}-a.running", **fields}
        self.helper.atomic_json(self.parkers / f"{pid}.json", row)

    def drop(self, token):
        args = argparse.Namespace(tag="pane", launcher_token=token)
        self.assertEqual(self.helper.cmd_park_drop(args), 0)
        return sorted(int(entry.stem) for entry in self.parkers.glob("*.json"))

    def test_park_drop_removes_only_the_launchers_row(self):
        self.write(11, launcher_token="run-a")
        self.write(12, launcher_token="run-b")
        self.assertEqual(self.drop("run-a"), [12])

    def test_park_drop_sweeps_dead_writers_whatever_their_token(self):
        self.write(11, launcher_token="run-a")
        self.write(12, launcher_token="run-b")
        self.alive.side_effect = lambda pid, strict=False: pid != 12
        self.assertEqual(self.drop("run-c"), [11])

    def test_empty_token_drops_no_live_row(self):
        self.write(11, launcher_token="")
        self.write(12)
        self.assertEqual(self.drop(""), [11, 12])

    def test_park_drop_without_a_lease_is_a_no_op(self):
        self.assertEqual(self.drop("run-a"), [])

    def test_recycled_pid_is_not_a_live_parker(self):
        self.write(11, start_time=PARKER_START)
        self.write(12, start_time=PARKER_START)
        self.write(13)
        fake = FakeKernel32({11, 12, 13}, starts={11: PARKER_START, 12: PARKER_START + 1})
        with mock.patch.object(self.helper, "kernel32", return_value=fake):
            live = self.helper.live_parkers(self.helper.lease_path("pane"), {})
        self.assertEqual(sorted(row["pid"] for row in live), [11, 13])

    def test_recycled_pid_row_is_swept_by_park_drop(self):
        self.write(11, start_time=PARKER_START)
        self.write(12, start_time=PARKER_START)
        fake = FakeKernel32({11, 12}, starts={11: PARKER_START, 12: PARKER_START + 1})
        with mock.patch.object(self.helper, "kernel32", return_value=fake):
            self.assertEqual(self.drop("run-a"), [11])

    def test_a_writer_that_cannot_be_read_keeps_its_row(self):
        self.write(11, start_time=PARKER_START)
        with mock.patch.object(self.helper, "windows_process_start", return_value=None):
            self.assertEqual(self.drop("run-a"), [11])
        self.alive.side_effect = OSError(5, "Access is denied")
        self.assertEqual(self.drop("run-a"), [11])

    def test_a_launcher_that_cannot_be_read_has_not_ended(self):
        launcher = (11, "11", PARKER_START)
        with mock.patch.object(
                self.helper, "windows_process_start", return_value=PARKER_START) as start:
            self.assertIs(self.helper.launcher_ended(launcher), False)
            self.alive.side_effect = OSError(5, "Access is denied")
            self.assertIsNone(self.helper.launcher_ended(launcher))
            with self.assertRaises(self.helper.IncompletePoll):
                self.helper.pin_launcher(11, "11")
            self.alive.side_effect = None
            start.return_value = None
            self.assertIsNone(self.helper.launcher_ended(launcher))
            self.alive.return_value = False
            self.assertIs(self.helper.launcher_ended(launcher), True)
            self.assertIsNone(self.helper.pin_launcher(11, "11"))


class ReapedChildTest(unittest.TestCase):
    def sample(self, system, child_total=None):
        """A child leaves the process table; `child_total` is what its own CPU still reads."""
        total = {"side_effect": ProcessLookupError} if child_total is None else {
            "return_value": child_total}
        with tempfile.TemporaryDirectory() as temp:
            helper = load_helper(Path(temp))
            snapshots = iter(
                [({HOLDER: 1.0, 60: 4.0}, {60: HOLDER}), ({HOLDER: 3.0}, {})]
            )
            with mock.patch.object(helper.platform, "system", return_value=system), \
                    mock.patch.object(helper, "tree_snapshot",
                                      side_effect=lambda *args: next(snapshots)), \
                    mock.patch.object(helper, "cpu_time", **total), \
                    mock.patch.object(helper.time, "sleep"), \
                    mock.patch.object(helper.time, "time", side_effect=[0.0, 1.0]):
                return helper.sample_cores(HOLDER, set(), 1.0)[0]

    def test_reaped_child_is_subtracted_where_parents_absorb_it(self):
        for system in ("Linux", "Darwin"):
            with self.subTest(system=system):
                self.assertEqual(self.sample(system), 0.0)

    def test_child_its_parent_has_not_reaped_is_charged_what_it_gained(self):
        self.assertEqual(self.sample("Darwin", child_total=4.5), 2.5)

    def test_reaped_child_is_not_subtracted_on_windows(self):
        self.assertEqual(self.sample("Windows"), 2.0)


@unittest.skipIf(os.name == "nt", "native Windows reads no /proc")
class EndedProcessTest(unittest.TestCase):
    """A Linux process its parent has not collected keeps its /proc entry and its stamp."""

    PID = 4242
    START = 22

    def read(self, state, call):
        """`call` on a Linux host where PID reads `state` and every other process sleeps."""
        # Field N of the stat line reads N, so the start stamp, field 22, reads 22.
        fields = " ".join(str(number) for number in range(4, 53))

        def stat(path, **_):
            read = state if path.parent.name == str(self.PID) else "S"
            return f"{path.parent.name} (codex (exec)) {read} {fields}\n"

        with tempfile.TemporaryDirectory() as temp:
            helper = load_helper(Path(temp))
            with mock.patch.object(helper.platform, "system", return_value="Linux"), \
                    mock.patch.object(helper.Path, "read_text", autospec=True, side_effect=stat), \
                    mock.patch.object(helper, "pid_alive", return_value=True):
                return call(helper)

    def test_a_stopped_process_keeps_its_stamp(self):
        for state in ("T", "S", "R"):
            with self.subTest(state=state):
                self.assertEqual(
                    self.read(state, lambda helper: helper.process_start(self.PID)), self.START)

    def test_an_ended_process_has_no_stamp(self):
        for state in ("Z", "X"):
            with self.subTest(state=state):
                self.assertIsNone(self.read(state, lambda helper: helper.process_start(self.PID)))

    def test_a_killed_runtime_its_parent_has_not_collected_is_not_alive(self):
        row = {"pid": self.PID, "start_time": self.START}
        self.assertTrue(self.read("T", lambda helper: helper.runtime_alive(row)))
        self.assertFalse(self.read("Z", lambda helper: helper.runtime_alive(row)))

    def test_an_ended_process_is_known_to_have_ended(self):
        self.assertTrue(self.read("Z", lambda helper: helper.process_ended(self.PID)))
        self.assertTrue(self.read("X", lambda helper: helper.process_ended(self.PID)))
        for state in ("T", "S", "R"):
            self.assertFalse(self.read(state, lambda helper: helper.process_ended(self.PID)))

    def test_a_process_that_cannot_be_read_is_not_known_to_have_ended(self):
        with tempfile.TemporaryDirectory() as temp:
            helper = load_helper(Path(temp))
            with mock.patch.object(helper.platform, "system", return_value="Linux"), \
                    mock.patch.object(helper.Path, "read_text", side_effect=PermissionError), \
                    mock.patch.object(helper, "pid_alive", return_value=True):
                self.assertIsNone(helper.process_start(self.PID))
                self.assertFalse(helper.process_ended(self.PID))

    def test_a_launcher_that_has_ended_is_not_pinned_by_its_pid_alone(self):
        self.assertEqual(
            self.read("S", lambda helper: helper.pin_launcher(self.PID, "")),
            (self.PID, "", self.START))
        self.assertIsNone(self.read("Z", lambda helper: helper.pin_launcher(self.PID, "")))


@unittest.skipUnless(platform.system() == "Darwin", "reads libproc")
class DarwinEndedProcessTest(unittest.TestCase):
    """What macOS itself says of a process with no readable start stamp."""

    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.helper = load_helper(Path(temp.name))

    def test_a_running_process_has_not_ended(self):
        self.assertFalse(self.helper.process_ended(os.getpid()))

    def test_a_killed_child_has_ended_before_and_after_it_is_collected(self):
        child = subprocess.Popen(["sleep", "60"])
        self.addCleanup(child.wait)
        child.kill()
        deadline = time.monotonic() + 10
        while self.helper.process_start(child.pid) is not None and time.monotonic() < deadline:
            time.sleep(0.05)
        self.assertIsNone(self.helper.process_start(child.pid))
        self.assertTrue(self.helper.process_ended(child.pid))
        self.assertEqual(self.helper.process_parents().get(child.pid), os.getpid())
        child.wait()
        self.assertNotIn(child.pid, self.helper.process_parents())
        self.assertTrue(self.helper.process_ended(child.pid))

    def test_a_process_of_another_user_is_not_known_to_have_ended(self):
        if os.geteuid() == 0:
            self.skipTest("root reads every process")
        self.assertIsNone(self.helper.process_start(1))
        self.assertFalse(self.helper.process_ended(1))


class OverlappingHoldTest(unittest.TestCase):
    """Two benchmarks with a CPU slot each reach the barrier, the first still held.

    The second is kept out only where one of the two holds stops runtimes: it
    would stop the runtime the first benchmark's session writes to.
    """

    WINDOW = ("--drain", "1", "--linger", "0", "--maximum", "120", "--settle-cpu", ".03",
              "--settle-sample", "1", "--settle-quiet", "4")

    def barriers(self, *switches, host_stops):
        """Each barrier's exit code in turn, and what the last one wrote to stderr."""
        with tempfile.TemporaryDirectory() as temp:
            helper = load_helper(Path(temp))
            if host_stops and not helper.HOLDS_RUNTIMES:
                self.skipTest("this host stops no runtime")

            def run(*args):
                out, err = io.StringIO(), io.StringIO()
                with mock.patch.object(sys, "argv", [str(HELPER_PATH), *args]), \
                        contextlib.redirect_stdout(out), contextlib.redirect_stderr(err):
                    status = helper.main()
                return status, out.getvalue().strip(), err.getvalue()

            codes, said = [], ""
            with mock.patch.object(helper, "HOLDS_RUNTIMES", host_stops):
                for switch in switches:
                    _, record, _ = run("record-create", "--pid", str(os.getpid()),
                                       "--hold-runtimes", switch, *self.WINDOW)
                    status, _, said = run("barrier", record)
                    codes.append(status)
            return codes, said

    def test_a_hold_that_stops_runtimes_keeps_a_second_out(self):
        codes, said = self.barriers("on", "on", host_stops=True)
        self.assertEqual(codes, [0, 75])
        self.assertIn("still holds", said)

    def test_a_host_that_stops_no_runtime_lets_both_hold(self):
        codes, said = self.barriers("on", "on", host_stops=False)
        self.assertEqual(codes, [0, 0])
        self.assertNotIn("still holds", said)

    def test_a_switch_that_is_off_lets_both_hold(self):
        codes, said = self.barriers("off", "off", host_stops=True)
        self.assertEqual(codes, [0, 0])
        self.assertNotIn("still holds", said)

    def test_one_hold_that_stops_runtimes_is_enough_to_keep_the_other_out(self):
        self.assertEqual(self.barriers("on", "off", host_stops=True)[0], [0, 75])
        self.assertEqual(self.barriers("off", "on", host_stops=True)[0], [0, 75])


class EndedParkTest(unittest.TestCase):
    """A park that ends inside a sample hands its CPU to an ancestor; that is not work."""

    PARK = 60

    def sample(self, *, row_left, before_parents, after_parents, after, system="Darwin"):
        with tempfile.TemporaryDirectory() as temp:
            helper = load_helper(Path(temp))
            row = Path(temp) / "60.json"
            if row_left:
                row.write_text("{}")
            parks = {self.PARK: (row,)}
            snapshots = iter([({HOLDER: 1.0}, before_parents), (after, after_parents)])
            with mock.patch.object(helper.platform, "system", return_value=system), \
                    mock.patch.object(helper, "tree_snapshot",
                                      side_effect=lambda *args: next(snapshots)), \
                    mock.patch.object(helper, "pid_alive", return_value=True), \
                    mock.patch.object(helper, "cpu_time", return_value=2.0), \
                    mock.patch.object(helper.time, "sleep"), \
                    mock.patch.object(helper.time, "time", side_effect=[0.0, 1.0]):
                cores = helper.sample_cores(HOLDER, {self.PARK}, 1.0, parks=parks)[0]
            return cores, parks

    def sample_during_reap(self, missing, *, alive=False):
        """The process disappears on its CPU read, after the holder was sampled."""
        with tempfile.TemporaryDirectory() as temp:
            helper = load_helper(Path(temp))
            parks = {self.PARK: (Path(temp) / "60.json",)}
            parents = {self.PARK: HOLDER}
            if missing != self.PARK:
                parents[missing] = self.PARK
            totals = {HOLDER: 1.0, self.PARK: 0.0, missing: 2.0}

            attempts = 0

            def read(pid):
                nonlocal attempts
                if pid == missing:
                    attempts += 1
                    self.assertEqual(attempts, 1, "retried an unreadable pid")
                    if not alive:
                        totals[parents.pop(pid)] += totals.pop(pid)
                    raise ProcessLookupError(pid)
                return totals[pid]

            def finish(_):
                parents.clear()
                totals[HOLDER] = 3.5

            with mock.patch.object(helper.platform, "system", return_value="Darwin"), \
                    mock.patch.object(helper, "process_parents",
                                      side_effect=lambda _: parents.copy()), \
                    mock.patch.object(helper, "pid_alive", side_effect=totals.__contains__), \
                    mock.patch.object(helper, "cpu_time", side_effect=read), \
                    mock.patch.object(helper.time, "sleep", side_effect=finish), \
                    mock.patch.object(helper.time, "time", side_effect=[0.0, 1.0]):
                return helper.sample_cores(HOLDER, {self.PARK}, 1.0, parks=parks)[0]

    def test_park_reaped_before_its_cpu_read(self):
        self.assertEqual(self.sample_during_reap(self.PARK), 0.5)

    def test_inner_process_reaped_before_its_cpu_read(self):
        self.assertEqual(self.sample_during_reap(61), 0.5)

    def test_live_unreadable_park_gets_no_credit(self):
        self.assertEqual(self.sample_during_reap(self.PARK, alive=True), 2.5)

    def test_a_park_that_ended_by_itself_is_not_work(self):
        cores, parks = self.sample(row_left=False, before_parents={self.PARK: HOLDER},
                                   after_parents={}, after={HOLDER: 3.0})
        self.assertEqual((cores, parks), (0.0, {}))

    def test_work_beside_a_park_that_ended_still_counts(self):
        cores, _ = self.sample(row_left=False, before_parents={self.PARK: HOLDER},
                               after_parents={}, after={HOLDER: 4.5})
        self.assertEqual(cores, 1.5)

    def test_a_killed_park_takes_nothing_off(self):
        cores, _ = self.sample(row_left=True, before_parents={self.PARK: HOLDER},
                               after_parents={}, after={HOLDER: 2.5})
        self.assertEqual(cores, 1.5)

    def test_the_credit_is_capped_by_what_the_ancestor_gained(self):
        cores, _ = self.sample(row_left=False, before_parents={self.PARK: 50, 50: HOLDER},
                               after_parents={}, after={HOLDER: 1.5, 70: 1.0})
        self.assertEqual(cores, 1.0)

    def test_a_park_whose_caller_still_exits_stays_tracked(self):
        parents = {self.PARK: HOLDER}
        cores, parks = self.sample(row_left=False, before_parents=parents,
                                   after_parents=parents, after={HOLDER: 1.5})
        self.assertEqual((cores, list(parks)), (0.5, [self.PARK]))

    def test_windows_folds_nothing_so_nothing_is_taken_off(self):
        cores, parks = self.sample(row_left=False, before_parents={self.PARK: HOLDER},
                                   after_parents={}, after={HOLDER: 3.0}, system="Windows")
        self.assertEqual((cores, parks), (2.0, {}))


class KilledParkTest(unittest.TestCase):
    """A killed park is never credited, whichever process sweeps its row inside the sample.

    The holder gains 2.0 CPU-seconds over one second, as much as the park had
    used, so a sample reads 0.0 where the park is credited and 2.0 where not.
    An "older" parker, sampler or sweep is one from a checkout without notes.
    """

    CALL_ROOT, PARKER, SAMPLER, OTHER = 60, 61, 62, 63
    START = 7

    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.helper = load_helper(Path(temp.name))
        self.path = self.helper.lease_path("pane")
        self.meta = {"id": "a" * 32, "tag": "pane", "holder_pid": HOLDER,
                     "owner_token": "", "created_at": 0.0}
        self.helper.atomic_json(self.path / "lease.json", self.meta)
        self.rows = self.helper.bind_parker(self.path, self.meta)
        # Each running process with its start stamp, None where that cannot be read.
        self.running = {}
        self.notes, self.told, self.own = {}, {}, {}
        for name, stand_in in (
            ("observed_alive", lambda pid, token, source: pid in self.running),
            ("process_start", lambda pid, token="": self.running.get(pid)),
            ("process_ended", lambda pid: pid not in self.running),
        ):
            patch = mock.patch.object(self.helper, name, side_effect=stand_in)
            patch.start()
            self.addCleanup(patch.stop)

    def row(self, pid):
        return self.rows / f"{pid}.json"

    def park(self, pid, *, token="run-a", older=False, noted=True, **fields):
        """A new parker with the pid `pid` starts, and writes its note and its first row."""
        helper = self.helper
        self.running[pid] = self.START
        with mock.patch.object(helper.os, "getpid", return_value=pid):
            self.notes[pid] = helper.note_path(self.rows)
        self.own[pid] = helper.OwnRow(self.row(pid), self.notes[pid])
        self.told[pid] = {}
        if not older:
            refused = contextlib.nullcontext() if noted else mock.patch.object(
                helper, "replace_json", side_effect=OSError(28, "No space left on device"))
            with refused:
                self.told[pid] = helper.write_note(self.notes[pid], token)
        self.write(pid, launcher_token=token, **fields)

    def write(self, pid, **fields):
        self.own[pid].write({
            "pid": pid, "state": "parked", "start_time": self.START, "launcher_token": "run-a",
            "call_root": self.CALL_ROOT if pid == self.PARKER else 0, **self.told[pid], **fields})

    def kill(self, pid=PARKER):
        self.running.pop(pid)

    def end(self, pid=PARKER):
        self.own[pid].drop()
        self.kill(pid)

    def sweep(self):
        self.helper.drop_rows(self.path, self.meta)

    def older_sweep(self):
        for entry in self.rows.glob("*.json"):
            if self.helper.read_json(entry)["pid"] not in self.running:
                entry.unlink()

    def park_drop(self, token="run-a"):
        self.helper.cmd_park_drop(argparse.Namespace(tag="pane", launcher_token=token))

    def left(self, pattern="*"):
        return sorted(entry.name for entry in self.rows.glob(pattern)
                      if entry.name != self.helper.ROWS_LOCK)

    def sample(self, *meanwhile, older=False):
        """The cores a sample reads when `meanwhile` happens between its two snapshots."""
        helper, parks, events = self.helper, {}, list(meanwhile)

        def sleep(_):
            """A wait of the park's end or of a cleanup comes through here as well."""
            while events:
                events.pop(0)()

        self.park(self.SAMPLER, token="", older=older)
        excluded = helper.excluded_roots(self.path, self.meta, self.SAMPLER, 0, parks)
        self.assertEqual(list(parks), [self.CALL_ROOT])
        if older:
            parks[self.CALL_ROOT] = (self.row(self.PARKER),)
        snapshots = iter([
            ({HOLDER: 1.0}, {self.CALL_ROOT: HOLDER, self.PARKER: self.CALL_ROOT}),
            ({HOLDER: 3.0}, {}),
        ])
        with mock.patch.object(helper.platform, "system", return_value="Darwin"), \
                mock.patch.object(helper, "tree_snapshot",
                                  side_effect=lambda *args: next(snapshots)), \
                mock.patch.object(helper, "pid_alive", return_value=True), \
                mock.patch.object(helper, "cpu_time", return_value=1.0), \
                mock.patch.object(helper.time, "sleep", side_effect=sleep), \
                mock.patch.object(helper.time, "time", side_effect=[0.0, 1.0]):
            cores = helper.sample_cores(HOLDER, excluded, 1.0, parks=parks)[0]
        self.end(self.SAMPLER)
        return cores

    def test_a_park_is_credited_by_how_it_ended_in_every_order_of_events(self):
        """Every order of a late start stamp, the end of the park and the sweeps of others.

        With an older park or sampler, or a park that could not write its note,
        the row is all that tells a kill, so an older sweep that follows one
        hides it, as it does with no new code at all. The row of a new park is
        safe from it once a new sweep came first.
        """
        def stamp():
            self.write(self.PARKER)

        def other_launcher():
            self.park_drop("run-b")

        ends = {"killed": (2.0, self.kill, None),
                "ended by itself": (0.0, self.end, None),
                "ended by its launcher": (0.0, self.kill, self.park_drop)}
        runs = 0
        parks = {"new": {}, "no note": {"noted": False}, "older": {"older": True}}
        for (how, (cores, end, drop)), (kind, park), older_sampler in itertools.product(
                ends.items(), parks.items(), (False, True)):
            events = [event for event in (stamp, end, drop, self.sweep, other_launcher,
                                          self.older_sweep) if event]
            for order in itertools.permutations(events):
                at = order.index(end)
                if order.index(stamp) > at or (drop and order.index(drop) < at):
                    continue
                runs += 1
                sweeps = [event for event in order[at:] if event in (
                    self.sweep, other_launcher, self.older_sweep)]
                kept = kind == "no note" and not older_sampler and sweeps[:1] != [self.older_sweep]
                hidden = (park or older_sampler) and not kept and self.older_sweep in sweeps
                with self.subTest(how, park=kind, older_sampler=older_sampler,
                                  order=[event.__name__ for event in order]):
                    self.park(self.PARKER, start_time=0, **park)
                    self.assertEqual(self.sample(*order, older=older_sampler),
                                     0.0 if hidden else cores)
                for entry in self.rows.iterdir():
                    entry.unlink()
        self.assertEqual(runs, 1440)

    def test_a_park_that_its_launcher_stops_is_credited_after_an_older_cleanup_too(self):
        """The signal makes the park remove its files, so no cleanup has to know of its note.

        A park whose launcher is gone when the signal comes was orphaned: nothing
        of it reached the tree.
        """
        def older_drop():
            self.row(self.PARKER).unlink(missing_ok=True)

        def stop():
            with self.assertRaises(SystemExit) as ended:
                handler(signal.SIGTERM, None)
            self.assertEqual(ended.exception.code, 143)
            self.kill()

        for parent, cores in ((70, 0.0), (1, 2.0)):
            with self.subTest(parent_at_the_signal=parent), \
                    mock.patch.object(self.helper.signal, "signal") as installed, \
                    mock.patch.object(self.helper.os, "getppid", side_effect=[70, parent]), \
                    mock.patch.object(self.helper.os, "_exit", side_effect=sys.exit):
                self.park(self.PARKER)
                self.helper.end_on_launcher_signal(self.own[self.PARKER])
                (number, handler), _ = installed.call_args
                self.assertEqual(number, signal.SIGTERM)
                self.assertEqual(self.sample(stop, older_drop), cores)

    @unittest.skipIf(os.name == "nt", "a native Windows kill runs no handler")
    def test_a_running_parker_takes_its_files_with_it_when_its_launcher_stops_it(self):
        # A lease whose holder is gone is dropped by the parker's first poll.
        self.helper.atomic_json(self.path / "lease.json",
                                {**self.meta, "holder_pid": os.getpid()})
        parker = subprocess.Popen(
            [sys.executable, str(HELPER_PATH), "park", "pane", "--follow-call",
             "--launcher-pid", str(os.getpid()), "--launcher-token", "run-a"],
            env={**os.environ, "IR_LOCK_ROOT": str(self.helper.ROOT.parent),
                 "FLEET_QUIET_LEASE_ID": ""})
        try:
            bound = time.monotonic() + 60
            while not self.left("*.json") and parker.poll() is None and time.monotonic() < bound:
                time.sleep(0.01)
            self.assertEqual((len(self.left("*.json")), len(self.left("*.running"))), (1, 1))
            parker.terminate()
            self.assertEqual(parker.wait(60), 143)
        finally:
            parker.kill()
            parker.wait()
        self.assertEqual(self.left(), [])

    def test_a_park_killed_and_swept_between_two_samples_takes_nothing_off(self):
        self.park(self.PARKER)
        helper, parks, trail = self.helper, {}, self.helper.Trail()
        parents = {self.CALL_ROOT: HOLDER, self.PARKER: self.CALL_ROOT}
        snapshots = iter([({HOLDER: 1.0}, parents)] * 2 + [({HOLDER: 3.0}, {})] * 2)
        with mock.patch.object(helper.platform, "system", return_value="Darwin"), \
                mock.patch.object(helper, "tree_snapshot",
                                  side_effect=lambda *args: next(snapshots)), \
                mock.patch.object(helper, "pid_alive", return_value=True), \
                mock.patch.object(helper, "cpu_time", return_value=1.0), \
                mock.patch.object(helper.time, "sleep"):
            for meanwhile in ((self.kill, self.sweep), ()):
                excluded = helper.excluded_roots(self.path, self.meta, 1, 0, parks, strict=True)
                helper.sample_cores(HOLDER, excluded, 1.0, parks=parks, trail=trail)
                for step in meanwhile:
                    step()
        self.assertEqual(trail.gap_cpu, 2.0)

    def test_a_sweep_leaves_the_note_of_a_killed_park_and_no_row(self):
        self.park(self.PARKER)
        self.kill()
        self.sweep()
        self.assertEqual(self.left(), [self.notes[self.PARKER].name])
        self.assertEqual(self.helper.live_parkers(self.path, self.meta, admission=True), [])

    def test_a_launcher_takes_the_row_and_the_note_of_its_own_park_only(self):
        self.park(self.PARKER)
        self.park(self.OTHER, token="run-b")
        self.kill()
        self.park_drop()
        self.assertEqual(self.left(), sorted((self.row(self.OTHER).name,
                                              self.notes[self.OTHER].name)))

    def test_a_dead_row_stays_while_an_older_parker_runs(self):
        self.park(self.PARKER)
        self.park(self.OTHER, older=True, token="run-b")
        self.kill()
        self.sweep()
        self.assertEqual(self.left("*.json"), ["61.json", "63.json"])
        self.running[self.OTHER] = None
        self.sweep()
        self.assertEqual(self.left("*.json"), ["61.json", "63.json"])
        self.kill(self.OTHER)
        self.sweep()
        self.assertEqual(self.left("*.json"), ["63.json"])

    def test_an_older_parker_that_starts_during_a_sweep_keeps_the_row(self):
        """It tracks the park, and the park is killed, after the sweep listed the rows."""
        self.park(self.PARKER)
        alive = self.helper.parker_alive

        def started_first(row, *, source=None):
            if row["pid"] == self.PARKER and self.PARKER in self.running:
                self.park(self.OTHER, older=True, token="run-b")
                self.kill()
            return alive(row, source=source)

        with mock.patch.object(self.helper, "parker_alive", side_effect=started_first):
            self.sweep()
        self.assertEqual(self.left("*.json"), ["61.json", "63.json"])

    def test_the_note_of_an_earlier_process_with_the_same_pid_denies_nothing(self):
        self.park(self.PARKER)
        self.kill()
        self.sweep()
        self.park(self.PARKER)
        self.assertEqual(self.sample(self.end), 0.0)

    def test_a_later_process_with_the_same_pid_does_not_clear_a_kill(self):
        """It parks and ends by itself inside the sample in which the first one was killed."""
        self.park(self.PARKER)
        again = functools.partial(self.park, self.PARKER)
        self.assertEqual(self.sample(self.kill, self.sweep, again, self.end), 2.0)

    def test_the_row_of_a_park_without_a_note_goes_and_the_kill_is_still_known(self):
        """The row becomes the note, by a sweep or by a later parker with the same pid."""
        def again():
            self.park(self.PARKER, noted=later_noted)

        for swept, later_noted, refused in itertools.product((True, False), repeat=3):
            meanwhile = (self.kill, *([self.sweep] if swept else []), again, self.end)
            with self.subTest(swept=swept, later_noted=later_noted, refused=refused):
                self.park(self.PARKER, noted=False)
                name = self.told[self.PARKER]["note"]
                with mock.patch.object(
                        self.helper.os, "replace", side_effect=self.refuse_note(refused)):
                    self.assertEqual(self.sample(*meanwhile), 2.0)
                # A later parker that could not write its row left this one's.
                self.sweep()
                self.assertEqual(self.left("*.running"), [name])
                self.assertEqual(self.left("*.json"), [])
                self.rows.joinpath(name).unlink()

    def test_a_later_parker_takes_no_row_over_that_it_cannot_read(self):
        """That row may be all that says that one was killed, so the next write asks again."""
        read = self.helper.read_present
        for error, writes_again in itertools.product(
                (OSError(16, "busy"), ValueError("half read")), (False, True)):
            refusals = [error]

            def refuse_once(path):
                if refusals and path == self.row(self.PARKER):
                    raise refusals.pop()
                return read(path)

            def again():
                with mock.patch.object(self.helper, "read_present", side_effect=refuse_once):
                    self.park(self.PARKER)
                self.assertEqual((refusals, self.own[self.PARKER].published), ([], False))
                if writes_again:
                    self.write(self.PARKER)
                    self.assertTrue(self.own[self.PARKER].published)

            with self.subTest(error=error, writes_again=writes_again):
                self.park(self.PARKER, noted=False)
                name = self.told[self.PARKER]["note"]
                self.assertEqual(self.sample(self.kill, again, self.end), 2.0)
                self.sweep()
                self.assertEqual(self.left(), [name])
                self.rows.joinpath(name).unlink()

    def test_a_later_parker_whose_row_is_refused_leaves_the_row_of_a_killed_one(self):
        """An older sampler tells the kill by that row alone, until a later row takes its place."""
        replace = self.helper.replace_json
        for (noted, refused), ends_first in itertools.product(
                ((True, "row"), (False, "row"), (False, "note")), (False, True)):
            with self.subTest(noted=noted, refused=refused, ends_first=ends_first):
                self.park(self.PARKER, noted=noted)
                note = self.notes[self.PARKER]
                target = self.row(self.PARKER) if refused == "row" else note
                refusals = []

                def refuse(path, value):
                    if path == target:
                        refusals.append(path)
                        raise OSError(16, "busy")
                    replace(path, value)

                def again():
                    with contextlib.redirect_stderr(io.StringIO()), \
                            mock.patch.object(self.helper, "replace_json", side_effect=refuse):
                        self.park(self.PARKER)

                last = [self.end] if ends_first else []
                self.assertEqual(self.sample(self.kill, again, *last, older=True), 2.0)
                self.assertEqual(refusals, [target])
                if not ends_first:
                    self.write(self.PARKER)
                    self.assertTrue(self.own[self.PARKER].published)
                    self.end()
                self.sweep()
                self.assertEqual(self.left(), [note.name])
                note.unlink()

    def test_a_parker_stopped_right_after_its_first_write_takes_its_row_with_it(self):
        """The signal can come before the write has returned."""
        write = self.helper.write_parker

        def stopped(path, state):
            write(path, state)
            raise SystemExit(143)

        with mock.patch.object(self.helper, "write_parker", side_effect=stopped), \
                self.assertRaises(SystemExit):
            self.park(self.PARKER)
        self.assertEqual(self.left("*.json"), ["61.json"])
        self.end()
        self.assertEqual(self.left(), [])

    def test_the_row_of_a_later_parker_says_nothing_of_an_earlier_one(self):
        """The first could not write its note, so its row stood in for it at the same path.

        An older sweep may have removed that row before the pid was reused.
        Only the first park or its launcher can vouch for a normal end.
        """
        def launcher_end():
            self.kill()
            self.park_drop()

        def swept_by_older_helper():
            self.kill()
            self.older_sweep()

        ends = {"killed": (2.0, self.kill), "ended by itself": (0.0, self.end),
                "killed and swept by older helper": (2.0, swept_by_older_helper),
                "ended by its launcher": (0.0, launcher_end)}
        later = {"new": {}, "no note": {"noted": False}, "older": {"older": True}}
        after = {"runs": (), "killed": (self.kill,), "killed and swept": (self.kill, self.sweep)}
        for (how, (cores, end)), (kind, park), (then, steps) in itertools.product(
                ends.items(), later.items(), after.items()):
            again = functools.partial(
                self.park, self.PARKER, token="run-b", call_root=64, start_time=8, **park)
            with self.subTest(how, later=kind, then=then):
                self.park(self.PARKER, noted=False)
                # An older sweep can leave no evidence at all when both rows are gone.
                both_gone = then == "killed and swept" and kind != "older"
                hidden = end == swept_by_older_helper and both_gone
                self.assertEqual(self.sample(end, again, *steps), 0.0 if hidden else cores)
            self.running.clear()
            for entry in self.rows.iterdir():
                entry.unlink()

    def test_a_refused_exit_record_is_retried_before_pid_reuse(self):
        replace = os.replace

        def refuse_once(source, target):
            if Path(target).suffix == ".ended" and refusals:
                raise refusals.pop()
            replace(source, target)

        def launcher_end():
            self.kill()
            self.sweep()
            self.park_drop()

        again = functools.partial(self.park, self.PARKER, older=True, call_root=64, start_time=8)
        for end in (self.end, launcher_end):
            with self.subTest(end=end.__name__):
                refusals = [OSError(16, "busy")]
                self.park(self.PARKER, noted=False)

                def finish_then_reuse():
                    with mock.patch.object(os, "replace", side_effect=refuse_once):
                        end()
                    again()

                self.assertEqual(self.sample(finish_then_reuse), 0.0)
                self.assertEqual(refusals, [])
                self.end()

    def test_a_row_that_cannot_be_read_at_the_end_of_a_sample_denies_the_credit(self):
        read = self.helper.read_present

        def refused(path):
            if path == self.row(self.PARKER) and self.PARKER not in self.running:
                raise OSError(13, "Permission denied")
            return read(path)

        self.park(self.PARKER, noted=False)
        with mock.patch.object(self.helper, "read_present", side_effect=refused):
            self.assertEqual(self.sample(self.kill), 2.0)

    def test_a_row_that_becomes_the_note_between_two_looks_is_still_a_kill(self):
        looks = []

        def then_swept(look, path):
            seen = look(path)
            if self.PARKER not in self.running and not looks:
                looks.append(path)
                self.sweep()
            return seen

        self.park(self.PARKER, noted=False)
        with mock.patch.object(self.helper, "absent", side_effect=functools.partial(
                then_swept, self.helper.absent)), \
                mock.patch.object(self.helper, "read_agreed", side_effect=functools.partial(
                    then_swept, self.helper.read_agreed)):
            self.assertEqual(self.sample(self.kill), 2.0)
        self.assertEqual(looks, [self.row(self.PARKER)])

    def refuse_note(self, refused):
        """`os.replace`, of which the first that makes a note of a row may be refused."""
        replace, refusals = os.replace, [refused]

        def replaced(source, target):
            moving_row = Path(source).suffix == ".json" and Path(target).suffix == ".running"
            if moving_row and refusals and refusals.pop():
                refusals.append(False)
                raise OSError(28, "No space left on device")
            replace(source, target)

        return replaced

    def test_a_row_that_cannot_become_the_note_stays_for_the_next_pass(self):
        self.park(self.PARKER, noted=False)
        self.kill()
        with mock.patch.object(self.helper.os, "replace", side_effect=self.refuse_note(True)):
            self.sweep()
            self.assertEqual(self.left(), ["61.json"])
        self.sweep()
        self.assertEqual(self.left(), [self.told[self.PARKER]["note"]])

    def test_a_writer_that_cannot_be_read_keeps_its_row_and_does_not_stop_the_pass(self):
        self.park(self.PARKER)
        self.park(self.OTHER)
        self.kill(self.OTHER)
        self.running[self.PARKER] = None
        self.sweep()
        self.assertEqual(self.left("*.json"), ["61.json"])

    def test_a_later_parker_with_the_same_pid_keeps_its_row_whenever_it_starts(self):
        """It publishes its first row before each read and removal of another's cleanup in turn.

        Its first write may have been refused before. A step inside the lock
        makes it wait, so the cleanup goes on without it.
        """
        helper, unlink, read = self.helper, Path.unlink, self.helper.read_present
        for cleanup, refused in itertools.product((self.sweep, self.park_drop), (False, True)):
            for at in itertools.count(1):
                self.park(self.PARKER)
                self.kill()
                steps, later = [], []
                own = helper.OwnRow(
                    self.row(self.PARKER), self.rows / "61-later.running")
                state = {"pid": self.PARKER, "start_time": self.START + 1,
                         "launcher_token": "run-c", "note": "61-later.running"}
                if refused:
                    with contextlib.redirect_stderr(io.StringIO()), mock.patch.object(
                            helper, "replace_json", side_effect=OSError(16, "busy")):
                        own.write(state)

                def start():
                    self.running[self.PARKER] = self.START + 1
                    own.write(state)

                def step(path):
                    if path.parent != self.rows or threading.current_thread() in later:
                        return
                    steps.append(path.name)
                    if len(steps) == at:
                        later.append(threading.Thread(target=start))
                        later[0].start()
                        later[0].join(0.1)

                def unlinked(path, missing_ok=False):
                    step(path)
                    unlink(path, missing_ok=missing_ok)

                def read_first(path):
                    step(path)
                    return read(path)

                with mock.patch.object(Path, "unlink", autospec=True, side_effect=unlinked), \
                        mock.patch.object(helper, "read_present", side_effect=read_first):
                    cleanup()
                if not later:
                    break
                later[0].join()
                with self.subTest(cleanup.__name__, refused=refused, at=at, before=steps[at - 1]):
                    self.assertEqual(helper.read_json(self.row(self.PARKER))["launcher_token"],
                                     "run-c")
                self.running.clear()
                for entry in self.rows.iterdir():
                    entry.unlink()
            self.assertGreater(at, 4, "the cleanup took no step of its own")

    def test_a_refusal_that_passes_does_not_turn_an_end_into_a_kill(self):
        """Each read and removal of the park's end, and of its launcher's cleanup, fails twice."""
        helper, unlink, read = self.helper, Path.unlink, self.helper.read_present

        def launcher_end():
            self.kill()
            self.park_drop()

        cases = [(self.end, "unlink", ".json"), (self.end, "unlink", ".running")]
        cases += itertools.product([launcher_end], ("unlink", "read"), (".json", ".running"))
        for (end, call, suffix), error in itertools.product(cases, (16, 13)):
            refusals = [error] * 2

            def refuse(name, path):
                if refusals and (name, path.suffix) == (call, suffix) and \
                        path.name.startswith("61"):
                    raise OSError(refusals.pop(), "refused", str(path))

            def unlinked(path, missing_ok=False):
                refuse("unlink", path)
                unlink(path, missing_ok=missing_ok)

            def read_refused(path):
                refuse("read", path)
                return read(path)

            def ended():
                with mock.patch.object(Path, "unlink", autospec=True, side_effect=unlinked), \
                        mock.patch.object(helper, "read_present", side_effect=read_refused), \
                        mock.patch.object(helper, "REPLACE_BACKOFF_SECONDS", 0.0):
                    end()

            with self.subTest(end.__name__, call=call, suffix=suffix, error=error):
                self.park(self.PARKER)
                self.assertEqual(self.sample(ended), 0.0)
                self.assertEqual(refusals, [])
                self.assertEqual(self.left(), [])

    def test_a_row_that_stays_refused_does_not_keep_the_note_of_an_ended_park(self):
        unlink = Path.unlink

        def refuse_row(path, missing_ok=False):
            if path == self.row(self.PARKER):
                raise PermissionError(13, "Permission denied")
            unlink(path, missing_ok=missing_ok)

        self.park(self.PARKER)
        with mock.patch.object(Path, "unlink", autospec=True, side_effect=refuse_row), \
                mock.patch.object(self.helper, "REPLACE_BACKOFF_SECONDS", 0.0):
            self.assertEqual(self.sample(self.end), 0.0)
        self.assertEqual(self.left(), ["61.json"])

    def test_a_row_that_cannot_be_removed_stays_for_the_next_pass(self):
        self.park(self.PARKER)
        self.park(self.OTHER)
        self.running.clear()
        unlink = Path.unlink

        def refuse_one(path, missing_ok=False):
            if path == self.row(self.PARKER):
                raise PermissionError(13, "Permission denied")
            unlink(path, missing_ok=missing_ok)

        with mock.patch.object(Path, "unlink", autospec=True, side_effect=refuse_one):
            self.sweep()
        self.assertEqual(self.left("*.json"), ["61.json"])
        self.sweep()
        self.assertEqual(self.left("*.json"), [])

    def run_parker(self):
        """`cmd_park` through one held window; what the row directory held at each step."""
        seen, unlink, write = [], Path.unlink, self.helper.write_parker

        def note_state(step):
            seen.append((step, len(self.left("*.json")), len(self.left("*.running"))))

        def written(path, state):
            done = write(path, state)
            note_state("write")
            return done

        def unlinked(path, missing_ok=False):
            unlink(path, missing_ok=missing_ok)
            if path.parent == self.rows and not path.name.startswith("."):
                note_state("unlink")

        args = argparse.Namespace(
            tag="pane", measurement_root=0, measurement_root_token="", runtime_root="",
            launcher_token="", deadline=0.0)
        held = {"state": "held", "records": [
            {"state": "held", "settle_sample_seconds": 0.0, "settle_cpu": 0.5}]}
        off = {"state": "off"}
        with mock.patch.object(self.helper, "sample_cores", return_value=(0.0, 1.0, 2.0)), \
                mock.patch.object(self.helper, "status_payload", side_effect=[held, off, off]), \
                mock.patch.object(self.helper, "write_parker", side_effect=written), \
                mock.patch.object(Path, "unlink", autospec=True, side_effect=unlinked):
            self.assertEqual(self.helper.cmd_park(args), 0)
        return seen

    def test_the_note_stands_from_before_the_first_row_until_after_the_last(self):
        """A kill at any step then leaves the note wherever it leaves the row."""
        self.assertEqual(self.run_parker(), [
            ("write", 1, 1), ("write", 1, 1), ("write", 1, 1), ("unlink", 0, 1), ("unlink", 0, 0)])

    def test_a_parker_holds_the_rows_lock_until_one_of_its_writes_succeeds(self):
        """Until then the file may be a dead parker's, which a cleanup is about to remove."""
        helper, replace, lock = self.helper, self.helper.replace_json, self.helper.file_lock
        for refusals in range(3):
            held, under_lock = [], []

            @contextlib.contextmanager
            def locked(path):
                with lock(path):
                    held.append(path.name)
                    yield
                    held.pop()

            def written(path, value):
                if path.suffix == ".json":
                    under_lock.append(held == [helper.ROWS_LOCK])
                    if len(under_lock) <= refusals:
                        raise OSError(16, "busy")
                replace(path, value)

            with self.subTest(refusals=refusals), contextlib.redirect_stderr(io.StringIO()), \
                    mock.patch.object(helper, "file_lock", side_effect=locked), \
                    mock.patch.object(helper, "replace_json", side_effect=written):
                self.run_parker()
                self.assertEqual(under_lock, [at <= refusals for at in range(3)])

    def test_a_parker_that_cannot_write_its_note_parks_with_its_row_alone(self):
        replace = self.helper.replace_json

        def refuse_notes(path, value):
            if path.suffix == ".running":
                raise OSError(28, "No space left on device")
            replace(path, value)

        with mock.patch.object(self.helper, "replace_json", side_effect=refuse_notes):
            self.assertEqual({step[1:] for step in self.run_parker()}, {(1, 0), (0, 0)})


class LauncherPinTest(unittest.TestCase):
    """A follow parker's launcher is pinned to its start stamp, never to its pid alone."""

    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.helper = load_helper(Path(temp.name))
        if self.helper.process_start(os.getpid()) is None:
            self.skipTest("no readable process start stamp on this host")

    def test_live_launcher_is_pinned_and_alive(self):
        launcher = self.helper.pin_launcher(os.getpid(), "")
        self.assertIsNotNone(launcher)
        self.assertIs(self.helper.launcher_ended(launcher), False)

    def test_pid_started_after_the_parker_is_not_its_launcher(self):
        child = subprocess.Popen([sys.executable, "-c", "import time; time.sleep(30)"])
        self.addCleanup(child.wait)
        self.addCleanup(child.kill)
        self.assertIsNone(self.helper.pin_launcher(child.pid, ""))

    def test_recycled_pid_reads_dead(self):
        pid, token, stamp = self.helper.pin_launcher(os.getpid(), "")
        self.assertIs(self.helper.launcher_ended((pid, token, stamp + 1)), True)

    def test_exited_launcher_reads_dead(self):
        child = subprocess.Popen([sys.executable, "-c", "pass"])
        child.wait()
        self.assertIs(self.helper.launcher_ended((child.pid, "", None)), True)


class ParkerLeaseBindingTest(unittest.TestCase):
    """A parker belongs to one lease instance: it ends with it and writes to no other.

    The clock is frozen, so a replacement lease differs from the original by its
    identity alone. The launcher is this process, which outlives every case.
    """

    # A row write's entry, its temp-file creation and its final rename.
    BOUNDARIES = ("write_parker", "replace_json", "replace_retrying_sharing_violation")

    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.helper = load_helper(Path(temp.name))
        if self.helper.process_start(os.getpid()) is None:
            self.skipTest("no readable process start stamp on this host")
        patch = mock.patch.dict(os.environ, {"IR_QUIET_NOW": "100"})
        patch.start()
        self.addCleanup(patch.stop)
        self.path = self.helper.lease_path("pane")
        self.create()

    def create(self):
        args = argparse.Namespace(tag="pane", pid=os.getpid(), owner_token="")
        self.helper.cmd_lease_create(args)

    def drop(self):
        self.helper.cmd_lease_drop(argparse.Namespace(tag="pane"))

    def replace_lease(self):
        self.drop()
        self.create()

    def park(self):
        """cmd_park's exit code; PARK_DEADLINE when the parker outlived its lease."""
        return self.helper.cmd_park(
            argparse.Namespace(
                tag="pane",
                measurement_root=0,
                measurement_root_token="",
                runtime_root="",
                launcher_token="run-a",
                follow_call=True,
                launcher_pid=os.getpid(),
                launcher_owner_token=str(os.getpid()) if os.name == "nt" else "",
                deadline=time.time() + 3,
            )
        )

    def park_interrupted(self, boundary, action, after=None):
        """Park with `action` run once, when the first row write enters `boundary`.

        `after` runs as that call leaves the boundary, before the parker resumes.
        """
        real = getattr(self.helper, boundary)
        target = 1 if boundary == "replace_retrying_sharing_violation" else 0
        fired = []

        def interrupt(*args):
            if fired or "parkers" not in args[target].parts:
                return real(*args)
            fired.append(True)
            action()
            try:
                return real(*args)
            finally:
                if after:
                    after()

        with mock.patch.object(self.helper, boundary, side_effect=interrupt):
            code = self.park()
        self.assertTrue(fired, "the row write never reached the boundary")
        return code

    def test_drop_during_a_row_write_recreates_nothing(self):
        for boundary in self.BOUNDARIES:
            with self.subTest(boundary=boundary):
                self.create()
                self.assertEqual(self.park_interrupted(boundary, self.drop), 0)
                self.assertFalse(self.path.exists())

    def test_replacement_during_a_row_write_is_never_written(self):
        for boundary in self.BOUNDARIES:
            with self.subTest(boundary=boundary):
                self.create()
                self.assertEqual(self.park_interrupted(boundary, self.replace_lease), 0)
                self.assertEqual([entry.name for entry in self.path.iterdir()], ["lease.json"])

    def replace_lease_and_bind(self):
        """Replace the lease and let the replacement's own parker create its row directory."""
        self.replace_lease()
        meta = self.helper.read_json(self.path / "lease.json")
        self.assertIsNotNone(self.helper.bind_parker(self.path, meta))

    def observed_parkers(self, seen):
        """A probe that records the parkers a concurrent barrier would read."""
        return lambda: seen.append([row["parkers"] for row in self.helper.lease_rows()])

    def test_no_old_row_shows_in_a_replacement_with_a_bound_parker(self):
        for boundary in self.BOUNDARIES:
            with self.subTest(boundary=boundary):
                self.create()
                seen, files = [], []

                def probe():
                    self.observed_parkers(seen)()
                    files.extend(self.path.rglob("*.json"))

                self.assertEqual(
                    self.park_interrupted(boundary, self.replace_lease_and_bind, probe), 0
                )
                self.assertEqual(seen, [[[]]])
                self.assertEqual(files, [self.path / "lease.json"])

    def test_no_old_row_shows_when_the_drop_cannot_remove_an_open_temp_file(self):
        """Windows refuses to move or delete a lease around a temp file its writer holds open."""
        real_replace = os.replace

        def replace(source, destination):
            if Path(source).is_dir():
                raise PermissionError(5, "Access is denied", str(source))
            real_replace(source, destination)

        def rmtree(path, ignore_errors=False):
            for entry in [item for item in Path(path).rglob("*") if item.is_file()]:
                if ".json." not in entry.name:
                    entry.unlink()

        seen = []
        with mock.patch.object(self.helper.os, "replace", side_effect=replace), \
                mock.patch.object(self.helper.shutil, "rmtree", side_effect=rmtree), \
                mock.patch.object(self.helper.time, "sleep"):
            code = self.park_interrupted(
                "replace_retrying_sharing_violation",
                self.replace_lease_and_bind,
                self.observed_parkers(seen),
            )
        self.assertEqual(code, 0)
        self.assertEqual(seen, [[[]]])

    def test_replacement_while_idle_ends_the_old_parker(self):
        seen = []

        def replace_once(_):
            if not seen:
                seen.extend((self.path / "parkers").rglob("*.json"))
                self.replace_lease()

        with mock.patch.object(self.helper.time, "sleep", side_effect=replace_once):
            self.assertEqual(self.park(), 0)
        self.assertEqual(len(seen), 1)
        self.assertEqual([entry.name for entry in self.path.iterdir()], ["lease.json"])

    def test_replacement_before_the_parker_binds_is_refused(self):
        def replaced(*_):
            self.replace_lease()
            return 0

        with mock.patch.object(self.helper, "resolve_measurement_root", side_effect=replaced), \
                mock.patch.object(self.helper, "write_parker") as written:
            self.assertEqual(self.park(), 0)
        written.assert_not_called()
        self.assertEqual(list(self.path.rglob("*.json")), [self.path / "lease.json"])

    def test_create_over_a_live_lease_replaces_it(self):
        self.assertEqual(self.park_interrupted("replace_json", self.create), 0)
        self.assertEqual([entry.name for entry in self.path.iterdir()], ["lease.json"])

    def test_drop_deletes_in_place_when_the_rename_is_refused(self):
        with mock.patch.object(self.helper.os, "replace", side_effect=PermissionError), \
                mock.patch.object(self.helper.time, "sleep"):
            self.drop()
        self.assertFalse(self.path.exists())


class AtomicJsonSharingViolationTest(unittest.TestCase):
    """atomic_json rides out a reader holding the destination open."""

    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.dir = Path(temp.name)
        self.helper = load_helper(self.dir)
        self.target = self.dir / "parkers" / "44792.json"
        self.helper.atomic_json(self.target, {"state": "old"})

    def leftover_temp_files(self):
        return [entry for entry in self.target.parent.iterdir() if entry.name.startswith(".")]

    def test_replace_retries_through_transient_permission_errors(self):
        real_replace = os.replace
        outcomes = [PermissionError(5, "Access is denied"), PermissionError(5, "Access is denied")]

        def flaky(source, destination):
            if outcomes:
                raise outcomes.pop(0)
            real_replace(source, destination)

        with mock.patch.object(self.helper.os, "replace", side_effect=flaky) as replace, \
                mock.patch.object(self.helper.time, "sleep") as sleep:
            self.helper.atomic_json(self.target, {"state": "new"})
        self.assertEqual(replace.call_count, 3)
        self.assertEqual(sleep.call_count, 2)
        self.assertEqual(self.helper.read_json(self.target), {"state": "new"})
        self.assertEqual(self.leftover_temp_files(), [])

    def test_persistent_permission_error_raises_and_cleans_the_temp_file(self):
        with mock.patch.object(
            self.helper.os, "replace", side_effect=PermissionError(5, "Access is denied")
        ) as replace, mock.patch.object(self.helper.time, "sleep"):
            with self.assertRaises(PermissionError):
                self.helper.atomic_json(self.target, {"state": "new"})
        self.assertEqual(replace.call_count, self.helper.REPLACE_ATTEMPTS)
        self.assertEqual(self.helper.read_json(self.target), {"state": "old"})
        self.assertEqual(self.leftover_temp_files(), [])

    @unittest.skipUnless(os.name == "nt", "requires native Windows file sharing")
    def test_replace_succeeds_after_a_real_reader_releases_the_file(self):
        reader = open(self.target, encoding="utf-8")
        timer = threading.Timer(0.1, reader.close)
        timer.start()
        try:
            self.helper.atomic_json(self.target, {"state": "new"})
        finally:
            timer.join()
            reader.close()
        self.assertEqual(self.helper.read_json(self.target), {"state": "new"})


@unittest.skipUnless(os.name == "nt", "requires native Windows Python")
class WindowsOwnerTokenTest(unittest.TestCase):
    def test_process_start_identifies_one_process(self):
        with tempfile.TemporaryDirectory() as temp:
            helper = load_helper(Path(temp))
            own = helper.windows_process_start(os.getpid())
            self.assertTrue(own)
            self.assertEqual(helper.windows_process_start(os.getpid()), own)
            process = subprocess.Popen([sys.executable, "-c", "import time; time.sleep(30)"])
            try:
                child = helper.windows_process_start(process.pid)
            finally:
                process.kill()
                process.wait(timeout=30)
            self.assertTrue(child)
            self.assertNotEqual(child, own)

    def test_msys_owner_token_drives_liveness_and_tree_root(self):
        msys_bash = Path(sys.executable).parents[2] / "usr" / "bin" / "bash.exe"
        if not msys_bash.is_file():
            self.skipTest("no MSYS2 bash beside the interpreter")
        # The builtin read: a non-login shell's PATH can name another runtime's
        # cat, which cannot see this runtime's /proc.
        command = "read -r w < /proc/$$/winpid; echo $$ $w; sleep 30; true"
        process = subprocess.Popen(
            [str(msys_bash), "-c", command], stdout=subprocess.PIPE, text=True
        )
        try:
            msys_pid, winpid = map(int, process.stdout.readline().split())
            with tempfile.TemporaryDirectory() as temp:
                helper = load_helper(Path(temp))
                token = f"{winpid} msys-root"
                self.assertEqual(helper.windows_native_pid(msys_pid, token), winpid)
                self.assertTrue(helper.pid_alive(msys_pid, token))
                snapshot, _ = helper.tree_snapshot(
                    helper.windows_native_pid(msys_pid, token), set()
                )
                self.assertIn(winpid, snapshot)
        finally:
            process.kill()
            process.wait(timeout=30)
            process.stdout.close()
        self.assertFalse(helper.pid_alive(msys_pid, token))

    def test_exec_chain_links_backgrounded_python_to_the_top_shell(self):
        msys_root = Path(sys.executable).parents[2]
        msys_bash = msys_root / "usr" / "bin" / "bash.exe"
        if not msys_bash.is_file():
            self.skipTest("no MSYS2 bash beside the interpreter")
        with tempfile.TemporaryDirectory() as temp:
            script = Path(temp) / "chain.sh"
            script.write_text(
                "#!/usr/bin/env bash\n"
                '"$1" -c "import os, time; print(os.getpid(), flush=True); time.sleep(30)" &\n'
                "wait\n",
                newline="\n",
            )
            command = (
                'read -r w < /proc/$$/winpid; echo "$w"; '
                f'echo x | "{script.as_posix()}" "{Path(sys.executable).as_posix()}"'
            )
            process = subprocess.Popen(
                [str(msys_bash), "-c", command], stdout=subprocess.PIPE, text=True
            )
            try:
                top = int(process.stdout.readline())
                leaf = int(process.stdout.readline())
                helper = load_helper(Path(temp))
                parents = helper.process_parents((msys_root,))
                children = {}
                for child, parent in parents.items():
                    children.setdefault(parent, []).append(child)
                self.assertIn(leaf, helper.descendants(top, children))
                cursor, chain = leaf, set()
                while cursor > 0 and cursor not in chain:
                    chain.add(cursor)
                    cursor = parents.get(cursor, 0)
                self.assertIn(top, chain)
                win32_only = helper.win32_parents()
                cursor, chain = leaf, set()
                while cursor > 0 and cursor not in chain:
                    chain.add(cursor)
                    cursor = win32_only.get(cursor, 0)
                self.assertNotIn(top, chain, "Win32 links alone reach the top shell")
            finally:
                subprocess.run(["taskkill", "/F", "/T", "/PID", str(process.pid)],
                               capture_output=True)
                process.kill()
                process.wait(timeout=30)
                process.stdout.close()


class QuietTimeTest(unittest.TestCase):
    """What a lease with a session row and no call park reads as, by the open record."""

    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.helper = load_helper(Path(temp.name))
        self.path = self.helper.lease_path("pane")
        self.token = str(os.getpid()) if os.name == "nt" else ""
        self.meta = {
            "id": "one", "tag": "pane", "holder_pid": os.getpid(), "owner_token": self.token,
        }
        self.helper.atomic_json(self.path / "lease.json", self.meta)

    def write_row(self, name, quiet, ended_ago=0.0, state="parked", session=True):
        ended = time.time() - ended_ago
        self.helper.atomic_json(
            self.helper.parker_dir(self.path, self.meta) / f"{name}.json",
            {
                "pid": os.getpid(), "owner_token": self.token, "state": state,
                "session": session, "quiet_since": ended - quiet, "covered_through": ended,
            },
        )

    def open_record(self, *extra):
        args = self.helper.parser().parse_args([
            "record-create", "--pid", str(os.getpid()), "--owner-token", self.token,
            "--linger", "0", "--maximum", "60", "--drain", "5",
            "--settle-cpu", ".25", "--settle-sample", "1", *extra,
        ])
        with mock.patch.object(self.helper.sys, "stdout", io.StringIO()):
            self.assertEqual(args.func(args), 0)

    def status(self):
        payload = self.helper.status_payload(None)
        (lease,) = payload["leases"]
        self.assertEqual(payload["busy"] + payload["parked"], 1)
        self.assertEqual(payload[lease["state"]], 1)
        return lease["state"]

    def test_a_record_without_a_quiet_time_needs_a_held_call(self):
        self.write_row("session", quiet=1000)
        self.open_record()
        self.assertEqual(self.status(), "busy")
        self.assertEqual([row["state"] for row in self.helper.record_rows()], ["waiting"])

    def test_the_status_reads_leases_by_the_open_records_quiet_time(self):
        self.write_row("session", quiet=100)
        self.assertEqual(self.status(), "busy")
        self.open_record("--settle-quiet", "90")
        self.assertEqual(self.status(), "parked")

    def test_a_run_shorter_than_the_quiet_time_reads_busy(self):
        self.write_row("session", quiet=100)
        self.open_record("--settle-quiet", "110")
        self.assertEqual(self.status(), "busy")

    def test_a_parker_that_stopped_sampling_gains_no_quiet_time(self):
        self.write_row("session", quiet=10, ended_ago=1000)
        self.assertEqual(self.helper.lease_rows(120)[0]["state"], "busy")

    def test_a_busy_row_outweighs_a_quiet_session(self):
        self.write_row("session", quiet=1000)
        self.write_row("call", quiet=0, state="busy", session=False)
        self.assertEqual(self.helper.lease_rows(120)[0]["state"], "busy")

    def test_a_held_call_needs_no_quiet_time(self):
        self.write_row("call", quiet=1, session=False)
        self.assertEqual(self.helper.lease_rows(120)[0]["state"], "parked")


class ProvenLineageTest(unittest.TestCase):
    """A line of parents is known only when every link up to a root was read."""

    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.helper = load_helper(Path(temp.name))

    def test_a_chain_that_reaches_pid_one_is_proven(self):
        self.assertEqual(self.helper.proven_lineage(40, {40: 30, 30: 20, 20: 1}), {40, 30, 20})

    def test_a_chain_that_ends_at_a_process_without_a_parent_is_proven(self):
        self.assertEqual(self.helper.proven_lineage(40, {40: 2, 2: 0}), {40, 2})

    def test_a_missing_link_proves_nothing(self):
        self.assertIsNone(self.helper.proven_lineage(40, {40: 30, 20: 1}))

    def test_a_process_with_no_row_proves_nothing(self):
        self.assertIsNone(self.helper.proven_lineage(40, {30: 1}))
        self.assertIsNone(self.helper.proven_lineage(40, {}))

    def test_a_loop_in_the_table_proves_nothing(self):
        self.assertIsNone(self.helper.proven_lineage(40, {40: 30, 30: 40}))

    def test_no_process_is_asked_about(self):
        for pid in (0, 1, -1):
            self.assertIsNone(self.helper.proven_lineage(pid, {1: 0}))

    def test_an_unreadable_table_leaves_the_requesters_line_unknown(self):
        with mock.patch.object(self.helper, "process_parents", side_effect=OSError("unread")):
            self.assertIsNone(self.helper.requester_lineage({"pid": os.getpid()}))


class HoldLockTest(unittest.TestCase):
    """The hold lock keeps every other helper out, and outlasts no holder."""

    TAKER = """
import importlib.util, sys, time
spec = importlib.util.spec_from_file_location("quiet_window", sys.argv[1])
helper = importlib.util.module_from_spec(spec)
spec.loader.exec_module(helper)
print("asking", flush=True)
with helper.hold_lock():
    print("taken", flush=True)
    time.sleep(float(sys.argv[2]))
"""

    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.helper = load_helper(Path(temp.name))

    def taker(self, hold):
        """A process that says it asks for the lock, says it has it, and keeps it `hold` s."""
        child = subprocess.Popen(
            [sys.executable, "-c", self.TAKER, str(HELPER_PATH), str(hold)],
            stdout=subprocess.PIPE,
            text=True,
        )
        # Ends a child that never says its line, and with it the read of that line.
        bound = threading.Timer(60, child.kill)
        bound.start()

        def end():
            bound.cancel()
            child.kill()
            child.wait()
            child.stdout.close()

        self.addCleanup(end)
        self.assertEqual(child.stdout.readline().strip(), "asking")
        return child

    def test_a_killed_holder_leaves_the_lock_to_the_process_that_waits_for_it(self):
        holder = self.taker(hold=60)
        self.assertEqual(holder.stdout.readline().strip(), "taken")
        waiter = self.taker(hold=0)
        with self.assertRaises(subprocess.TimeoutExpired):
            waiter.wait(1)
        self.assertIsNone(holder.poll())
        holder.kill()
        holder.wait()
        self.assertEqual(waiter.wait(10), 0)
        self.assertEqual(waiter.stdout.readline().strip(), "taken")
        self.assertTrue(self.helper.HOLD_LOCK.exists())

    def test_a_body_that_raises_leaves_the_lock_free(self):
        with self.assertRaises(ZeroDivisionError), self.helper.hold_lock():
            raise ZeroDivisionError
        self.assertEqual(self.taker(hold=0).wait(10), 0)

    def test_a_lock_that_fails_for_another_reason_than_a_holder_is_not_waited_for(self):
        module, name = (
            (self.helper.msvcrt, "locking") if os.name == "nt" else (self.helper.fcntl, "flock")
        )
        entered = []
        with mock.patch.object(module, name, side_effect=OSError(5, "Input/output error")):
            with self.assertRaises(OSError), self.helper.hold_lock():
                entered.append(True)
        self.assertEqual(entered, [])


class RecordScanTest(unittest.TestCase):
    """A record that is there and cannot be read, or removed, is not one that is gone."""

    WINDOW = ("--linger", "0", "--maximum", "120", "--drain", "5", "--settle-cpu", ".25",
              "--settle-sample", "1")

    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.helper = load_helper(Path(temp.name))
        self.token = str(os.getpid()) if os.name == "nt" else ""

    def open_record(self):
        args = self.helper.parser().parse_args(
            ["record-create", "--pid", str(os.getpid()), "--owner-token", self.token, *self.WINDOW]
        )
        printed = io.StringIO()
        with mock.patch.object(self.helper.sys, "stdout", printed):
            self.assertEqual(args.func(args), 0)
        return self.helper.RECORDS / printed.getvalue().strip()

    def failing(self, name, target):
        """`Path.<name>` raising EIO for `target` only.

        MSYS2's native Python lists a directory with one separator and joins
        with the other, and its paths compare by that spelling.
        """
        real = getattr(Path, name)

        def call(path, *args, **kwargs):
            if path.parts == target.parts:
                raise OSError(5, "Input/output error")
            return real(path, *args, **kwargs)

        return mock.patch.object(Path, name, call)

    def scanned(self):
        """`scan_records`, with the unread records by name."""
        rows, unread = self.helper.scan_records()
        return rows, [path.name for path in unread]

    def test_a_record_that_cannot_be_read_is_reported_and_is_no_row(self):
        record = self.open_record()
        with self.failing("open", record / "record.json"):
            self.assertEqual(self.scanned(), ([], [record.name]))
        rows, unread = self.helper.scan_records()
        self.assertEqual(([row["state"] for row in rows], unread), (["waiting"], []))

    def test_a_record_that_does_not_parse_is_reported(self):
        record = self.open_record()
        (record / "record.json").write_text("{", encoding="utf-8")
        self.assertEqual(self.scanned(), ([], [record.name]))

    def test_a_directory_with_no_record_is_neither(self):
        (self.helper.RECORDS / "being-made").mkdir(parents=True)
        self.assertEqual(self.helper.scan_records(), ([], []))

    def test_records_that_cannot_be_listed_are_reported(self):
        self.open_record()
        with mock.patch.object(Path, "iterdir", side_effect=OSError(5, "Input/output error")):
            self.assertEqual(self.helper.scan_records(), ([], [self.helper.RECORDS]))

    def test_an_ended_owners_record_stays_a_row_until_it_is_removed(self):
        record = self.open_record()
        self.helper.update_record(record.name, phase="held", held_at=self.helper.now())
        with mock.patch.object(self.helper, "pid_alive", return_value=False):
            with self.failing("unlink", record / "record.json"):
                rows, unread = self.helper.scan_records()
                self.assertEqual(([row["phase"] for row in rows], unread), (["held"], []))
                self.assertTrue((record / "record.json").exists())
            self.assertEqual(self.helper.scan_records(), ([], []))
        self.assertFalse(record.exists())

    def test_an_unread_record_keeps_a_window_out_only_where_runtimes_are_stopped(self):
        record = self.open_record()
        other = self.open_record()
        own = self.helper.read_json(other / "record.json")
        with self.failing("open", record / "record.json"):
            with mock.patch.object(self.helper, "HOLDS_RUNTIMES", True):
                self.assertEqual(
                    self.helper.holding_window(other.name, own),
                    f"window record {record.name} could not be read",
                )
            with mock.patch.object(self.helper, "HOLDS_RUNTIMES", False):
                self.assertIsNone(self.helper.holding_window(other.name, own))

    def finish(self, record, report):
        argv = ["finish", record.name, "0", "--report", str(report)]
        args = self.helper.parser().parse_args(argv)
        with mock.patch.object(self.helper.sys, "stderr", io.StringIO()):
            return args.func(args), report.read_text(encoding="utf-8").split("\n")[:2]

    def test_a_finish_that_cannot_read_its_record_reports_a_breach_and_leaves_it(self):
        record = self.open_record()
        self.helper.update_record(record.name, phase="held", held_at=self.helper.now())
        report = record.parent.parent / "report"
        with self.failing("open", record / "record.json"):
            self.assertEqual(self.finish(record, report), (76, ["BREACH", "- record-unread"]))
        self.assertEqual(self.helper.read_json(record / "record.json")["phase"], "held")

    def test_a_finish_with_no_record_reports_its_owner_gone(self):
        record = self.open_record()
        report = record.parent.parent / "report"
        self.assertTrue(self.helper.retire_record(record))
        self.assertEqual(self.finish(record, report), (76, ["BREACH", "- owner-gone"]))

    def refuse(self, record):
        args = self.helper.parser().parse_args(["refuse", record.name])
        return args.func(args)

    def test_a_refusal_that_cannot_read_its_record_leaves_it(self):
        record = self.open_record()
        self.hold(record)
        with self.failing("open", record / "record.json"):
            self.assertEqual(self.refuse(record), 0)
        self.assertEqual(self.phase(record), "held")
        self.assertEqual(self.refuse(record), 0)
        self.assertFalse(record.exists())

    def test_a_refusal_whose_read_inside_the_lock_fails_leaves_the_record(self):
        record = self.open_record()
        self.hold(record)
        own, reads = self.helper.own_record, []

        def second_read_fails(path):
            reads.append(path)
            return own(path) if len(reads) == 1 else (None, self.helper.RECORD_UNREAD_CAUSE)

        with mock.patch.object(self.helper, "own_record", second_read_fails):
            self.assertEqual(self.refuse(record), 0)
        self.assertEqual(self.phase(record), "held")

    def test_a_stop_that_cannot_be_examined_is_kept_with_its_lease_removed(self):
        lease = self.helper.lease_path("pane")
        lease.mkdir(parents=True)
        stop = lease / self.helper.RUNTIME_HELD_FILE
        self.helper.atomic_json(stop, {"pid": 1, "tag": "pane"})

        def failing(real):
            def call(path, *args, **kwargs):
                if isinstance(path, (str, os.PathLike)) and os.fspath(path) == str(stop):
                    raise OSError(5, "Input/output error")
                return real(path, *args, **kwargs)

            return call

        with mock.patch.object(os, "stat", failing(os.stat)):
            with mock.patch.object(os, "lstat", failing(os.lstat)):
                self.assertTrue(self.helper.keep_stop(lease))
        kept = [self.helper.read_json(entry)["pid"] for entry in self.helper.STOPS.iterdir()]
        self.assertEqual(kept, [1])
        self.assertTrue(self.helper.absent(stop))
        self.assertTrue(self.helper.keep_stop(lease))

    def test_an_update_tells_a_record_it_cannot_read_from_one_that_is_gone(self):
        record = self.open_record()
        with self.failing("open", record / "record.json"):
            with self.assertRaises(OSError) as raised:
                self.helper.update_record(record.name, phase="held")
        self.assertNotIsInstance(raised.exception, FileNotFoundError)
        (record / "record.json").write_text("{", encoding="utf-8")
        with self.assertRaises(ValueError):
            self.helper.update_record(record.name, phase="held")
        self.assertTrue(self.helper.retire_record(record))
        with self.assertRaises(FileNotFoundError):
            self.helper.update_record(record.name, phase="held")

    def test_a_finish_that_cannot_reread_its_record_at_the_release_is_no_guarded_one(self):
        record = self.open_record()
        self.hold(record)
        report = record.parent.parent / "report"
        close = self.helper.close_hold
        with contextlib.ExitStack() as faults:

            def close_then_fail(*args):
                result = close(*args)
                faults.enter_context(self.failing("open", record / "record.json"))
                return result

            with mock.patch.object(self.helper, "close_hold", close_then_fail):
                self.assertEqual(
                    self.finish(record, report), (76, ["BREACH", "- release-unwritten"])
                )
        self.assertEqual(self.phase(record), "held")
        self.assertEqual(self.finish(record, report), (0, ["GUARDED", ""]))
        self.assertEqual(self.phase(record), "released")

    def test_a_switch_that_cannot_be_read_ends_the_hold_a_breach(self):
        record = self.open_record()
        self.hold(record)
        report = record.parent.parent / "report"
        self.assertIs(self.helper.switch_off(), False)
        with self.failing("open", self.helper.DISABLED):
            self.assertIsNone(self.helper.switch_off())
            self.assertEqual(self.finish(record, report), (76, ["BREACH", "- switch-unread"]))
        self.assertEqual(self.phase(record), "released")
        self.helper.atomic_json(self.helper.DISABLED, {"reason": "test"})
        self.assertIs(self.helper.switch_off(), True)

    def enable(self):
        args = self.helper.parser().parse_args(["enable"])
        with mock.patch.object(self.helper.sys, "stderr", io.StringIO()):
            return args.func(args)

    def disable(self):
        self.helper.atomic_json(self.helper.DISABLED, {"at": self.helper.now(), "reason": "test"})

    def test_a_switch_turned_off_and_on_inside_a_hold_ends_it_a_breach(self):
        record = self.open_record()
        self.hold(record)
        waiting = self.open_record()
        report = record.parent.parent / "report"
        self.disable()
        self.assertEqual(self.enable(), 0)
        self.assertIs(self.helper.switch_off(), False)
        self.assertEqual(self.helper.window_events(record), (["- disabled"], True))
        self.assertEqual(self.helper.window_events(waiting), ([], True))
        self.assertEqual(self.finish(record, report), (76, ["BREACH", "- disabled"]))
        self.assertEqual(self.phase(record), "released")

    def test_an_enable_with_no_switch_tells_no_window(self):
        record = self.open_record()
        self.hold(record)
        report = record.parent.parent / "report"
        self.assertEqual(self.enable(), 0)
        self.assertEqual(self.helper.window_events(record), ([], True))
        self.assertEqual(self.finish(record, report), (0, ["GUARDED", ""]))

    def test_a_switch_stays_off_where_a_holding_window_cannot_be_told(self):
        record = self.open_record()
        self.hold(record)
        report = record.parent.parent / "report"
        self.disable()
        with mock.patch.object(self.helper, "write_event", side_effect=OSError(28, "No space")):
            self.assertEqual(self.enable(), 1)
        self.assertIs(self.helper.switch_off(), True)
        self.assertEqual(self.enable(), 0)
        self.assertEqual(self.finish(record, report), (76, ["BREACH", "- disabled"]))

    def test_a_switch_stays_off_where_the_records_cannot_be_listed(self):
        record = self.open_record()
        self.hold(record)
        self.disable()
        with mock.patch.object(Path, "iterdir", side_effect=OSError(5, "Input/output error")):
            self.assertEqual(self.enable(), 1)
        self.assertIs(self.helper.switch_off(), True)

    def test_an_enable_tells_a_window_whose_record_cannot_be_read(self):
        record = self.open_record()
        self.hold(record)
        self.disable()
        with self.failing("open", record / "record.json"):
            self.assertEqual(self.enable(), 0)
        self.assertEqual(self.helper.window_events(record), (["- disabled"], True))

    def test_a_sweep_under_the_switch_tells_the_window_before_it_lets_a_runtime_go(self):
        record = self.open_record()
        self.hold(record)
        report = record.parent.parent / "report"
        stop = self.helper.STOPS / "kept.json"
        stop.parent.mkdir(parents=True)
        self.helper.atomic_json(stop, {"lease": "gone", "pid": 0, "start_time": "", "tag": "pane"})
        told = []

        def settle(path, _was_running):
            told.append(self.helper.window_events(record)[0])
            path.unlink()
            return True

        with mock.patch.object(self.helper, "settle_stop", settle), mock.patch.object(
            self.helper, "stops_runtimes", return_value=True
        ):
            self.helper.release_ended_holds()
            self.assertEqual(told, [])
            self.disable()
            self.helper.release_ended_holds()
            self.helper.release_ended_holds()
        self.assertEqual(told, [["- disabled"]])
        self.assertEqual(self.helper.window_events(record), (["- disabled"], True))
        self.helper.DISABLED.unlink()
        self.assertEqual(self.finish(record, report), (76, ["BREACH", "- disabled"]))

    def test_a_finish_reads_the_switch_before_its_events_as_well_as_after(self):
        record = self.open_record()
        self.hold(record)
        report = record.parent.parent / "report"
        self.disable()
        events = self.helper.window_events

        def enabled_first(path):
            self.helper.DISABLED.unlink(missing_ok=True)
            return events(path)

        with mock.patch.object(self.helper, "window_events", enabled_first):
            self.assertEqual(self.finish(record, report), (76, ["BREACH", "- disabled"]))

    def switch_entries(self):
        return [
            self.helper.read_json(path) for path in sorted(self.helper.LEDGER.glob("switch-*.json"))
        ]

    def switch_clock(self):
        """A hold from +0 s whose switch goes off at +1 s, at +2 s; the clock, and `now` patched."""
        clock = [100.0]
        patched = mock.patch.object(self.helper, "now", lambda: clock[0])
        patched.start()
        self.addCleanup(patched.stop)
        self.hold(self.open_record())
        clock[0] = 101.0
        self.disable()
        clock[0] = 102.0
        return clock

    def spent(self, stamp):
        return self.helper.spent_seconds(self.helper.closed_spans(1000.0, stamp))

    def open_time_after_a_wait_in(self, name):
        """What the hold has spent 8 s after its switch went, the enable begun at +2 s having
        waited 10 s inside `name`: every call of that helper, or the switch's removal."""
        clock = self.switch_clock()
        removed = []
        unlink = Path.unlink

        def removal(path, *args, **kwargs):
            if path != self.helper.DISABLED:
                return unlink(path, *args, **kwargs)
            if name == "unlink":
                clock[0] += 10
            unlink(path, *args, **kwargs)
            removed.append(clock[0])

        def late(*args):
            clock[0] += 10
            return delayed(*args)

        with contextlib.ExitStack() as stack:
            stack.enter_context(mock.patch.object(Path, "unlink", removal))
            if name != "unlink":
                delayed = getattr(self.helper, name)
                stack.enter_context(mock.patch.object(self.helper, name, late))
            self.assertEqual(self.enable(), 0)
        self.assertGreaterEqual(removed[0], 112.0)
        self.assertEqual(
            self.switch_entries(), [{"disabled_at": 101.0, "enabled_at": removed[0]}]
        )
        return self.spent(removed[0] + 8)

    def test_an_enable_that_waits_for_the_hold_lock_charges_none_of_the_wait(self):
        self.assertEqual(self.open_time_after_a_wait_in("hold_lock"), 9.0)

    def test_an_enable_that_is_slow_to_tell_its_windows_charges_none_of_that(self):
        self.assertEqual(self.open_time_after_a_wait_in("note_switch"), 9.0)

    def test_an_enable_whose_ledger_writes_are_slow_charges_none_of_them(self):
        self.assertEqual(self.open_time_after_a_wait_in("atomic_json"), 9.0)

    def test_an_enable_whose_removal_of_the_switch_is_slow_charges_none_of_it(self):
        self.assertEqual(self.open_time_after_a_wait_in("unlink"), 9.0)

    def test_an_enable_cut_short_before_the_removal_is_made_good_by_the_next(self):
        clock = self.switch_clock()
        with self.failing("unlink", self.helper.DISABLED):
            self.assertEqual(self.enable(), 1)
        self.assertIs(self.helper.switch_off(), True)
        self.assertEqual(self.switch_entries(), [{"disabled_at": 101.0, "enabled_at": 102.0}])
        clock[0] = 105.0
        self.assertEqual(self.spent(105.0), 1.0)
        clock[0] = 110.0
        self.assertEqual(self.enable(), 0)
        self.assertEqual(
            sorted(entry["enabled_at"] for entry in self.switch_entries()), [102.0, 110.0]
        )
        self.assertEqual(self.spent(118.0), 9.0)

    def test_an_enable_cut_short_after_the_removal_keeps_the_open_time_written_before_it(self):
        self.switch_clock()
        write, written = self.helper.atomic_json, []

        def once(path, value):
            if path.name.startswith("switch-"):
                written.append(value)
                if len(written) > 1:
                    raise OSError(28, "No space left on device")
            return write(path, value)

        with mock.patch.object(self.helper, "atomic_json", once):
            self.assertEqual(self.enable(), 0)
        self.assertIs(self.helper.switch_off(), False)
        self.assertEqual(len(written), 2)
        self.assertEqual(self.switch_entries(), [{"disabled_at": 101.0, "enabled_at": 102.0}])
        self.assertEqual(self.spent(110.0), 9.0)

    def test_an_enable_that_leaves_the_switch_off_writes_no_open_time(self):
        self.hold(self.open_record())
        self.disable()
        with mock.patch.object(self.helper, "write_event", side_effect=OSError(28, "No space")):
            self.assertEqual(self.enable(), 1)
        self.assertEqual(self.switch_entries(), [])
        self.assertEqual(self.enable(), 0)
        self.assertEqual(len(self.switch_entries()), 1)

    def between_the_removal_and_the_final_entry(self, command, patience):
        """Run `command` once an enable has removed the switch and not yet written its final entry.

        The enable's first entry is 10 s slow, so the switch goes at +12 s. Returns whether
        the command was still waiting `patience` seconds on, what it returned, and what it
        printed.
        """
        clock = self.switch_clock()
        self.helper.atomic_json(
            self.helper.lease_path("pane") / "lease.json",
            {"id": "one", "tag": "pane", "holder_pid": os.getpid(), "owner_token": self.token},
        )
        write, written = self.helper.atomic_json, []
        removed, written_out = threading.Event(), threading.Event()

        def paced(path, value):
            if path.name.startswith("switch-"):
                written.append(value)
                if len(written) == 1:
                    clock[0] += 10
                else:
                    removed.set()
                    written_out.wait(30)
            return write(path, value)

        returned = {}
        args = self.helper.parser().parse_args(command)
        enabling = threading.Thread(
            target=lambda: returned.update(enable=self.helper.cmd_enable(None))
        )
        reading = threading.Thread(target=lambda: returned.update(read=args.func(args)))
        printed = io.StringIO()
        with (
            mock.patch.object(self.helper, "atomic_json", paced),
            mock.patch.object(self.helper.sys, "stdout", printed),
            mock.patch.object(self.helper.sys, "stderr", io.StringIO()),
        ):
            enabling.start()
            self.assertTrue(removed.wait(30))
            self.assertIs(self.helper.switch_off(), False)
            self.assertEqual(self.switch_entries(), [{"disabled_at": 101.0, "enabled_at": 102.0}])
            reading.start()
            reading.join(patience)
            waited = reading.is_alive()
            written_out.set()
            reading.join(30)
            enabling.join(30)
        self.assertEqual(self.switch_entries(), [{"disabled_at": 101.0, "enabled_at": 112.0}])
        self.assertEqual(returned["enable"], 0)
        return waited, returned["read"], printed.getvalue()

    def test_a_request_between_the_removal_and_the_final_entry_is_held_to_the_final_one(self):
        waited, returned, printed = self.between_the_removal_and_the_final_entry(
            ["record-create", "--pid", str(os.getpid()), "--owner-token", self.token,
             "--owner", "pane", "--budget", "5", "--budget-period", "1000", *self.WINDOW],
            patience=0.5,
        )
        self.assertEqual((waited, returned), (True, 0))
        admitted = self.helper.read_json(
            self.helper.RECORDS / printed.strip() / "record.json"
        )
        self.assertEqual(admitted["budget_ends_at"], 116.0)

    STATUS = ["status", "--json", "--budget", "5", "--budget-period", "1000"]

    def status_budget(self):
        args, printed = self.helper.parser().parse_args(self.STATUS), io.StringIO()
        with mock.patch.object(self.helper.sys, "stdout", printed):
            args.func(args)
        payload = json.loads(printed.getvalue())
        return payload["budget_spent_seconds"], payload["budget_left_seconds"]

    def test_a_status_between_the_removal_and_the_final_entry_does_not_wait_for_it(self):
        waited, _, printed = self.between_the_removal_and_the_final_entry(self.STATUS, patience=30)
        self.assertFalse(waited)
        payload = json.loads(printed)
        self.assertEqual(
            (payload["budget_spent_seconds"], payload["budget_left_seconds"]), (11.0, 0.0)
        )
        self.assertEqual(self.status_budget(), (1.0, 4.0))

    def test_a_status_reads_its_budget_where_the_lock_cannot_be_opened(self):
        self.switch_clock()
        self.assertEqual(self.enable(), 0)
        unwritable = PermissionError(13, "Permission denied")
        with mock.patch.object(self.helper, "hold_lock", side_effect=unwritable):
            self.assertEqual(self.status_budget(), (1.0, 4.0))

    def status(self, *options):
        """What `status` returns, and the line it prints."""
        args, printed = self.helper.parser().parse_args(["status", *options]), io.StringIO()
        with mock.patch.object(self.helper.sys, "stdout", printed):
            return args.func(args), printed.getvalue()

    def lease(self, tag, holder):
        path = self.helper.lease_path(tag)
        meta = {"id": tag, "tag": tag, "holder_pid": holder, "owner_token": self.token,
                "created_at": self.helper.now()}
        self.helper.atomic_json(path / "lease.json", meta)
        return path

    def test_a_status_names_a_window_that_holds_where_the_lock_cannot_be_opened(self):
        # The sweep undoes a stop beside a hold that stops nothing.
        if not self.helper.HOLDS_RUNTIMES:
            self.skipTest("this host stops no runtime")
        self.switch_clock()
        self.assertEqual(self.enable(), 0)
        stop = self.lease("pane", os.getpid()) / self.helper.RUNTIME_HELD_FILE
        self.helper.atomic_json(stop, {"lease": "pane", "pid": 1, "start_time": 1, "tag": "pane"})
        writable = self.status(*self.STATUS[2:])
        self.assertEqual(writable[0], 0)
        self.assertRegex(writable[1], r"^held .* budget_spent=1s budget_left=4s\n$")
        with self.failing("open", self.helper.HOLD_LOCK):
            self.assertEqual(self.status(*self.STATUS[2:]), writable)
        self.assertTrue(stop.exists())

    def test_a_sweep_that_cannot_open_the_lock_leaves_its_cleanup_to_one_that_can(self):
        ended = self.lease("ended", 0)
        stop = self.helper.STOPS / "kept.json"
        self.helper.atomic_json(
            stop, {"lease": "gone", "pid": os.getpid(), "start_time": 1, "tag": "gone"}
        )
        for switch in ("on", "off"):
            with self.subTest(switch=switch), self.failing("open", self.helper.HOLD_LOCK):
                state = {"on": "off", "off": "disabled"}[switch]
                self.assertTrue(self.status()[1].startswith(state))
                self.assertEqual((ended.exists(), stop.exists()), (True, True))
            self.disable()
        self.status()
        self.assertEqual((ended.exists(), stop.exists()), (False, False))

    def test_a_status_needs_no_write_access_to_the_lock_root(self):
        if os.name == "nt" or os.geteuid() == 0:
            self.skipTest("the modes bind no such reader")
        self.switch_clock()
        self.assertEqual(self.enable(), 0)
        self.lease("ended", 0)
        stop = self.lease("pane", os.getpid()) / self.helper.RUNTIME_HELD_FILE
        self.helper.atomic_json(stop, {"lease": "pane", "pid": 1, "start_time": 1, "tag": "pane"})
        self.helper.HOLD_LOCK.touch()
        root = self.helper.ROOT
        paths = [root, *root.rglob("*")]
        modes = {path: path.stat().st_mode for path in paths}

        def restore():
            for path in paths:
                path.chmod(modes[path])

        self.addCleanup(restore)
        for path in reversed(paths):
            path.chmod(modes[path] & ~0o222)
        code, line = self.status(*self.STATUS[2:])
        self.assertEqual(code, 0)
        self.assertRegex(line, r"^held .* budget_spent=1s budget_left=4s\n$")
        self.assertEqual(sorted(root.rglob("*")), sorted(paths[1:]))

    def test_a_read_outside_the_lock_that_meets_an_enable_sees_the_switch_or_its_entry(self):
        clock = self.switch_clock()
        clock[0] = 112.0
        entries, reads = self.helper.ledger_entries, []

        def enabled_after_the_read():
            found = entries()
            reads.append(found)
            if len(reads) == 1:
                self.assertEqual(self.enable(), 0)
            return found

        with mock.patch.object(self.helper, "ledger_entries", enabled_after_the_read):
            self.assertEqual(self.spent(112.0), 1.0)
        self.assertIs(self.helper.switch_off(), False)

    def test_a_budget_is_read_inside_the_lock_an_enable_holds(self):
        held = []

        @contextlib.contextmanager
        def lock():
            held.append(True)
            yield
            held.pop()

        spans = self.helper.closed_spans
        seen = []

        def read(period, stamp):
            seen.append(bool(held))
            return spans(period, stamp)

        record = self.open_record()
        self.hold(record)
        row = {"budget_period_seconds": 1000, "budget_seconds": 5}
        with (
            mock.patch.object(self.helper, "hold_lock", lock),
            mock.patch.object(self.helper, "closed_spans", read),
            mock.patch.object(self.helper.sys, "stderr", io.StringIO()),
        ):
            self.helper.budget_spans(1000.0)
            self.assertEqual(self.helper.refuse_ended_budget(row), 75)
        self.assertEqual(seen, [True, True])

    def clock_at(self, start):
        clock = [start]
        patched = mock.patch.object(self.helper, "now", lambda: clock[0])
        patched.start()
        self.addCleanup(patched.stop)
        return clock

    def before(self, name, action, when=lambda *_: True):
        """`name` of the helper, with `action` run once before its first call that `when` passes."""
        real, ran = getattr(self.helper, name), []

        def call(*args, **kwargs):
            if not ran and when(*args, **kwargs):
                ran.append(True)
                action()
            return real(*args, **kwargs)

        return mock.patch.object(self.helper, name, call)

    def barrier(self, record, meanwhile=None, as_it_stops=lambda: None):
        """The barrier's exit code for `record`, the stops it made, and what it said.

        With `meanwhile`, another holder has the hold lock when the barrier asks for it;
        `meanwhile` runs then, and the holder lets go after it. `as_it_stops` runs
        inside each stop.
        """
        args = self.helper.parser().parse_args(["barrier", record.name])
        lock = self.helper.hold_lock
        taken, asked, let_go = threading.Event(), threading.Event(), threading.Event()

        def holder():
            with lock():
                taken.set()
                let_go.wait(30)

        @contextlib.contextmanager
        def asking():
            asked.set()
            with lock():
                yield

        returned, stops, said = [], [], io.StringIO()

        def stop(row, leases):
            as_it_stops()
            stops.append(row)

        running = threading.Thread(target=lambda: returned.append(args.func(args)))
        with (
            mock.patch.object(self.helper, "hold_lock", asking),
            mock.patch.object(self.helper, "stop_runtimes", stop),
            mock.patch.object(self.helper.sys, "stderr", said),
        ):
            if meanwhile is None:
                running.start()
            else:
                holding = threading.Thread(target=holder)
                holding.start()
                self.assertTrue(taken.wait(30))
                running.start()
                self.assertTrue(asked.wait(30))
                meanwhile()
                let_go.set()
                holding.join(30)
            running.join(30)
        return returned, [stop["phase"] for stop in stops], said.getvalue()

    def test_first_failed_record_open_refuses_even_if_the_next_read_works(self):
        record = self.open_record()
        original = Path.open
        failed = []

        def read(path, *args, **kwargs):
            if path == record / "record.json" and not failed:
                failed.append(path)
                raise OSError(5, "injected")
            return original(path, *args, **kwargs)

        with mock.patch.object(Path, "open", read):
            codes, stops, said = self.barrier(record)
        self.assertEqual((codes, stops), ([75], []))
        self.assertIn("QUIET-REFUSED", said)
        self.assertIn(record.name, said)
        self.assertNotIn("Traceback", said)
        self.assertEqual(self.phase(record), "waiting")

    def test_barrier_refuses_missing_or_malformed_records_and_obeys_the_switch(self):
        record = self.open_record()
        path = record / "record.json"
        for data in (None, "{", "{}"):
            with self.subTest(data=data):
                if data is None:
                    path.unlink()
                else:
                    path.write_text(data, encoding="utf-8")
                codes, stops, said = self.barrier(record)
                self.assertEqual((codes, stops), ([75], []))
                self.assertIn(record.name, said)
                self.assertNotIn("Traceback", said)
        self.disable()
        self.assertEqual(self.barrier(record), ([77], [], ""))

    def test_incomplete_polls_are_discarded_until_a_complete_snapshot_or_deadline(self):
        helper = self.helper
        clock = self.clock_at(100.0)
        lease = self.lease("pane", os.getpid())
        directory = lease / "parkers" / "pane"
        writer = {"pid": os.getpid(), "owner_token": self.token}
        busy = directory / "busy.json"
        for fault, target in (
            ("iterdir", helper.LEASES), ("open", lease / "lease.json"),
            ("iterdir", directory), ("open", busy), ("identity", busy),
        ):
            for persistent in (False, True):
                with self.subTest(fault=fault, path=target.name, persistent=persistent):
                    record = self.open_record()
                    helper.atomic_json(directory / "parked.json", dict(
                        writer, state="parked", covered_through=clock[0]))
                    helper.atomic_json(busy, dict(writer, state="busy", start_time=42))
                    polls = []
                    failure = (
                        mock.patch.object(helper, "process_start", return_value=None)
                        if fault == "identity" else self.failing(fault, target)
                    )

                    def advance(_):
                        polls.append(self.phase(record))
                        clock[0] += 1
                        if not persistent and len(polls) == 1:
                            failure.stop()
                            busy.unlink()

                    with mock.patch.object(helper.time, "sleep", advance):
                        failure.start()
                        try:
                            codes, stops, said = self.barrier(record)
                        finally:
                            failure.stop()
                    final = helper.read_json(record / "record.json")
                    self.assertTrue(helper.retire_record(record))
                    if persistent:
                        self.assertEqual(polls, ["draining"] * 5)
                        self.assertEqual((codes, stops), ([75], []))
                        self.assertIn("QUIET-REFUSED", said)
                        self.assertIn(str(target), said)
                    else:
                        self.assertEqual(polls, ["draining"])
                        self.assertEqual((codes, stops), ([0], ["held"]))
                        self.assertEqual(final["snapshot"], ["pane"])

    def test_a_failed_lease_directory_stat_cannot_hide_a_busy_lease(self):
        helper = self.helper
        lease = self.lease("pane", os.getpid())
        record = self.open_record()
        clock = self.clock_at(100.0)
        exists = Path.exists
        with (
            mock.patch.object(Path, "exists", lambda path: path != helper.LEASES and exists(path)),
            self.failing("stat", helper.LEASES),
            mock.patch.object(helper.time, "sleep", lambda _: clock.__setitem__(0, 106.0)),
        ):
            codes, stops, said = self.barrier(record)
        self.assertEqual((codes, stops), ([75], []))
        self.assertIn(lease.name, said)

    def request_with_zero_budget(self, owner):
        args = self.helper.parser().parse_args([
            "record-create", "--pid", str(os.getpid()), "--owner", owner,
            "--budget", "0", "--budget-period", "60", *self.WINDOW,
        ])
        with (
            contextlib.redirect_stdout(io.StringIO()) as output,
            contextlib.redirect_stderr(io.StringIO()) as said,
        ):
            return args.func(args), said.getvalue(), output.getvalue()

    def test_budget_requires_a_readable_requester_lease(self):
        lease = self.lease("pane", os.getpid())
        self.assertEqual(self.request_with_zero_budget("pane")[0], 75)
        with self.failing("open", lease / "lease.json"):
            code, said, _ = self.request_with_zero_budget("pane")
            self.assertEqual(code, 75)
            self.assertIn(str(lease / "lease.json"), said)
            self.assertEqual(self.helper.listed(self.helper.RECORDS), [])
            self.assertEqual(self.request_with_zero_budget("absent")[0], 0)

    def test_budget_distinguishes_a_dead_holder_from_an_unknown_one(self):
        helper = self.helper
        lease = self.lease("pane", os.getpid())
        probe = "windows_native_alive" if os.name == "nt" else "pid_alive"
        with mock.patch.object(helper, probe, side_effect=OSError(5, "injected")):
            code, said, _ = self.request_with_zero_budget("pane")
            self.assertEqual(code, 75)
            self.assertIn(str(lease / "lease.json"), said)
            self.assertEqual(helper.listed(helper.RECORDS), [])
            self.disable()
            self.assertEqual(self.request_with_zero_budget("pane"), (0, "", "disabled\n"))
        helper.DISABLED.unlink()
        with mock.patch.object(helper, probe, return_value=False):
            self.assertEqual(self.request_with_zero_budget("pane")[0], 0)

    def test_findings_survive_an_unreadable_hold_but_do_not_follow_a_waiter(self):
        helper = self.helper
        clock = self.clock_at(time.time())
        report = helper.ROOT / "report"
        for kind in ("busy", "lease-dropped"):
            with self.subTest(kind=kind):
                held, waiting = self.open_record(), self.open_record()
                self.hold(held)
                with (
                    self.failing("open", held / "record.json"),
                    self.failing("open", waiting / "record.json"),
                ):
                    helper.event(kind, "pane", "sample")
                outcome = self.finish(held, report)
                clock[0] += 1
                self.hold(waiting)
                self.assertEqual(self.finish(waiting, report), (0, ["GUARDED", ""]))
                self.assertEqual(outcome, (76, ["BREACH", f"pane {kind} sample"]))

    def test_a_barrier_that_gets_the_lock_inside_its_deadline_holds(self):
        clock = self.clock_at(100.0)
        record = self.open_record()
        returned, stops, _ = self.barrier(record, lambda: clock.__setitem__(0, 104.0))
        self.assertEqual((returned, stops), ([0], ["held"]))
        self.assertEqual(self.helper.read_json(record / "record.json")["held_at"], 104.0)

    def test_a_barrier_that_gets_the_lock_after_its_drain_limit_begins_no_hold(self):
        clock = self.clock_at(100.0)
        record = self.open_record()
        returned, stops, _ = self.barrier(record, lambda: clock.__setitem__(0, 106.0))
        self.assertEqual((returned, stops, self.phase(record)), ([75], [], "draining"))

    def test_a_barrier_that_gets_the_lock_after_its_budget_ended_begins_no_hold(self):
        clock = self.clock_at(100.0)
        record = self.open_record()
        self.helper.update_record(
            record.name, budget_ends_at=103.0, budget_seconds=5.0, budget_period_seconds=1000.0
        )
        returned, stops, said = self.barrier(record, lambda: clock.__setitem__(0, 104.0))
        self.assertEqual((returned, stops, self.phase(record)), ([75], [], "draining"))
        self.assertIn("QUIET-BUDGET", said)

    def test_a_barrier_that_gets_the_lock_after_the_switch_went_off_stops_no_runtime(self):
        self.clock_at(100.0)
        record = self.open_record()
        returned, stops, _ = self.barrier(record, self.disable)
        self.assertEqual((returned, stops, self.phase(record)), ([77], [], "draining"))

    def test_a_barrier_whose_switch_read_runs_past_its_drain_limit_begins_no_hold(self):
        clock = self.clock_at(100.0)
        record = self.open_record()
        with self.before("switch_off", lambda: clock.__setitem__(0, 106.0)):
            returned, stops, _ = self.barrier(record)
        self.assertEqual((returned, stops, self.phase(record)), ([75], [], "draining"))

    def test_a_barrier_whose_switch_read_runs_past_its_budget_begins_no_hold(self):
        clock = self.clock_at(100.0)
        record = self.open_record()
        self.helper.update_record(
            record.name, budget_ends_at=103.0, budget_seconds=5.0, budget_period_seconds=1000.0
        )
        with self.before("switch_off", lambda: clock.__setitem__(0, 104.0)):
            returned, stops, said = self.barrier(record)
        self.assertEqual((returned, stops, self.phase(record)), ([75], [], "draining"))
        self.assertIn("QUIET-BUDGET", said)

    def test_a_switch_that_goes_off_as_the_record_is_marked_held_stops_no_runtime(self):
        self.clock_at(100.0)
        record = self.open_record()
        marking = lambda *_, **values: values.get("phase") == "held"  # noqa: E731
        with self.before("update_record", self.disable, marking):
            returned, stops, _ = self.barrier(record)
        self.assertEqual((returned, stops, self.phase(record)), ([77], [], "held"))
        self.assertEqual(self.refuse(record), 0)
        self.assertFalse(record.exists())

    def test_a_switch_that_goes_off_as_the_runtimes_stop_has_them_continued(self):
        self.clock_at(100.0)
        record = self.open_record()
        release, released = self.helper.release_runtimes, []

        def releasing(row):
            released.append(row["phase"])
            return release(row)

        with mock.patch.object(self.helper, "release_runtimes", releasing):
            returned, stops, _ = self.barrier(record, as_it_stops=self.disable)
        self.assertEqual((returned, stops, released), ([77], ["held"], ["held"]))

    def test_a_switch_seen_off_as_the_runtimes_stop_ends_disabled_past_the_deadline_too(self):
        clock = self.clock_at(100.0)
        record = self.open_record()

        def off_and_late():
            self.disable()
            clock[0] = 106.0

        returned, stops, _ = self.barrier(record, as_it_stops=off_and_late)
        self.assertEqual((returned, stops, self.phase(record)), ([77], ["held"], "held"))

    def test_a_switch_seen_off_as_the_runtimes_stop_is_not_asked_again_once_it_is_on(self):
        self.clock_at(100.0)
        record = self.open_record()
        with mock.patch.object(self.helper.time, "sleep", lambda _: self.enable()):
            returned, stops, _ = self.barrier(record, as_it_stops=self.disable)
        self.assertEqual((returned, stops), ([77], ["held"]))
        self.assertIs(self.helper.switch_off(), True)

    def test_a_barrier_that_gets_the_lock_past_its_deadline_with_the_switch_off_ends_disabled(
        self,
    ):
        clock = self.clock_at(100.0)
        record = self.open_record()

        def off_and_late():
            self.disable()
            clock[0] = 106.0

        returned, stops, _ = self.barrier(record, off_and_late)
        self.assertEqual((returned, stops, self.phase(record)), ([77], [], "draining"))

    def test_a_barrier_refused_beside_another_window_ends_disabled_once_the_switch_is_off(self):
        # Two holds that stop nothing overlap, so neither refuses the other.
        if not self.helper.HOLDS_RUNTIMES:
            self.skipTest("this host stops no runtime")
        for switch, expected in (("on", 75), ("off", 77)):
            with self.subTest(switch=switch):
                clock = self.clock_at(100.0)
                self.hold(self.open_record())
                record = self.open_record()

                def late(off=switch == "off", clock=clock):
                    if off:
                        self.disable()
                    clock[0] = 106.0

                returned, stops, said = self.barrier(record, late)
                self.assertEqual((returned, stops), ([expected], []))
                self.assertEqual("still holds" in said, expected == 75)
                self.assertEqual("QUIET-" in said, expected == 75)

    def off_during(self, name, **budget):
        """The barrier past its deadline whose switch goes off inside the last call of `name`.

        Its try at the hold is refused by a mock: where no runtime is stopped, the
        other window would not refuse it.
        """
        clock = self.clock_at(100.0)
        self.hold(self.open_record())
        record = self.open_record()
        self.helper.update_record(record.name, **budget)
        past = lambda *_, **kw: clock[0] >= 106.0  # noqa: E731
        with (
            self.before(name, self.disable, past),
            mock.patch.object(self.helper, "enter_hold", return_value=False),
            mock.patch.object(self.helper.time, "sleep", lambda _: clock.__setitem__(0, 106.0)),
        ):
            return self.barrier(record)

    def test_a_switch_that_goes_off_as_the_causes_are_found_refuses_nothing(self):
        for name in ("lease_rows", "holding_window", "requester_stops"):
            with self.subTest(name=name):
                self.assertEqual(self.off_during(name), ([77], [], ""))
                self.assertEqual(self.enable(), 0)

    def test_a_switch_that_goes_off_as_a_spent_budget_is_read_refuses_nothing(self):
        budget = {"budget_ends_at": 103.0, "budget_seconds": 5.0, "budget_period_seconds": 1000.0}
        self.assertEqual(self.off_during("budget_spans", **budget), ([77], [], ""))

    def test_a_barrier_whose_budget_ended_before_it_ends_disabled_under_the_switch(self):
        clock = self.clock_at(100.0)
        record = self.open_record()
        self.helper.update_record(
            record.name, budget_ends_at=103.0, budget_seconds=5.0, budget_period_seconds=1000.0
        )
        clock[0] = 104.0
        returned, _, said = self.barrier(record)
        self.assertEqual(returned, [75])
        self.assertIn("QUIET-BUDGET", said)
        self.disable()
        self.assertEqual(self.barrier(record), ([77], [], ""))

    def test_a_request_whose_switch_goes_off_as_its_budget_is_read_is_not_refused(self):
        clock = self.clock_at(100.0)
        self.hold(self.open_record())
        self.lease("pane", os.getpid())
        clock[0] = 110.0
        command = ["record-create", "--pid", str(os.getpid()), "--owner-token", self.token,
                   "--owner", "pane", "--budget", "5", "--budget-period", "1000", *self.WINDOW]
        args = self.helper.parser().parse_args(command)

        def request():
            printed, said = io.StringIO(), io.StringIO()
            with mock.patch.object(self.helper.sys, "stdout", printed), mock.patch.object(
                self.helper.sys, "stderr", said
            ):
                return args.func(args), printed.getvalue(), "QUIET-BUDGET" in said.getvalue()

        self.assertEqual(request(), (75, "", True))
        with self.before("budget_spans", self.disable):
            self.assertEqual(request(), (0, "disabled\n", False))

    def test_a_barrier_begins_no_hold_while_the_switch_cannot_be_read(self):
        clock = self.clock_at(100.0)
        record = self.open_record()
        self.helper.DISABLED.write_text("{", encoding="utf-8")
        with mock.patch.object(
            self.helper.time, "sleep", lambda seconds: clock.__setitem__(0, clock[0] + seconds)
        ):
            returned, stops, said = self.barrier(record)
        self.assertEqual((returned, stops, self.phase(record)), ([75], [], "draining"))
        self.assertIn("QUIET-REFUSED the quiet switch could not be read", said)

    def hold(self, record):
        stamp = self.helper.now()
        self.helper.update_record(
            record.name, phase="held", barrier_at=stamp, held_at=stamp, snapshot=[]
        )

    def phase(self, record):
        return self.helper.read_json(record / "record.json")["phase"]

    def test_a_finish_whose_read_inside_the_lock_fails_leaves_the_record_held(self):
        record = self.open_record()
        self.hold(record)
        report = record.parent.parent / "report"
        own, reads = self.helper.own_record, []

        def second_read_fails(path):
            reads.append(path)
            return own(path) if len(reads) == 1 else (None, self.helper.RECORD_UNREAD_CAUSE)

        with mock.patch.object(self.helper, "own_record", second_read_fails):
            self.assertEqual(self.finish(record, report), (76, ["BREACH", "- record-unread"]))
        self.assertEqual(self.phase(record), "held")
        self.assertEqual(self.finish(record, report), (0, ["GUARDED", ""]))
        self.assertEqual(self.phase(record), "released")

    def test_an_event_that_cannot_be_read_ends_the_hold_a_breach(self):
        record = self.open_record()
        self.hold(record)
        self.helper.write_event(record, "noted", "pane", "once")
        (entry,) = (record / "events").iterdir()
        self.assertEqual(self.helper.window_events(record), (["pane noted once"], True))
        with self.failing("open", entry):
            self.assertEqual(self.helper.window_events(record), ([], False))
            report = record.parent.parent / "report"
            self.assertEqual(self.finish(record, report), (76, ["BREACH", "- events-unread"]))
        self.assertEqual(self.phase(record), "released")

    def test_an_exempt_sample_is_reported_and_one_that_cannot_be_read_is_a_breach(self):
        record = self.open_record()
        self.hold(record)
        entry = record / "exemptions" / "one.json"
        self.helper.atomic_json(entry, {"tag": "pane", "detail": "0.900 1-2"})
        report = record.parent.parent / "report"
        with self.failing("open", entry):
            self.assertEqual(self.finish(record, report), (76, ["BREACH", "- events-unread"]))
        self.assertEqual(self.finish(record, report), (0, ["GUARDED", "pane exempt 0.900 1-2"]))

    def test_leases_that_cannot_be_listed_end_the_hold_a_breach(self):
        record = self.open_record()
        self.hold(record)
        report = record.parent.parent / "report"
        self.helper.LEASES.mkdir(parents=True, exist_ok=True)
        with self.failing("iterdir", self.helper.LEASES):
            self.assertEqual(self.finish(record, report), (76, ["BREACH", "- leases-unread"]))
        self.assertEqual(self.finish(record, report), (0, ["GUARDED", ""]))

    def test_leases_that_list_on_the_next_look_leave_the_hold_quiet(self):
        record = self.open_record()
        self.hold(record)
        report = record.parent.parent / "report"
        looks = [OSError(5, "Input/output error"), []]
        with mock.patch.object(self.helper, "lease_rows", side_effect=looks) as sweep:
            self.assertEqual(self.finish(record, report), (0, ["GUARDED", ""]))
        self.assertEqual(sweep.call_count, 2)

    def test_a_record_that_cannot_be_marked_released_ends_the_hold_a_breach(self):
        record = self.open_record()
        self.hold(record)
        report = record.parent.parent / "report"
        with mock.patch.object(self.helper, "update_record", side_effect=OSError(28, "full")):
            self.assertEqual(self.finish(record, report), (76, ["BREACH", "- release-unwritten"]))
        self.assertEqual(self.phase(record), "held")

    def test_a_report_that_cannot_be_written_ends_the_finish_a_breach(self):
        record = self.open_record()
        self.hold(record)
        report = record.parent.parent / "report"
        argv = ["finish", record.name, "0", "--report", str(report)]
        args = self.helper.parser().parse_args(argv)
        printed = io.StringIO()
        with mock.patch.object(self.helper.sys, "stderr", printed):
            with mock.patch.object(self.helper, "write_report", side_effect=OSError(28, "full")):
                self.assertEqual(args.func(args), 76)
        self.assertIn("QUIET-BREACH - report-unwritten", printed.getvalue())
        self.assertEqual(self.phase(record), "released")

    def test_a_stop_that_cannot_be_removed_does_not_keep_the_next_one(self):
        record = self.open_record()
        self.hold(record)
        stops = []
        for tag in ("first", "second"):
            stop = self.helper.LEASES / tag / self.helper.RUNTIME_HELD_FILE
            self.helper.atomic_json(stop, {"pid": 1, "start_time": 1, "tag": tag})
            stops.append(stop)
        held = {**self.helper.read_json(record / "record.json"), "path": str(record)}
        with mock.patch.object(self.helper, "HOLDS_RUNTIMES", True), mock.patch.object(
            self.helper, "continue_runtime", return_value=self.helper.GONE
        ), self.failing("unlink", stops[0]):
            self.assertEqual(self.helper.release_runtimes(held), (["first", "second"], False))
        self.assertEqual([stop.exists() for stop in stops], [True, False])

    def test_absent_is_true_only_for_a_path_known_to_be_gone(self):
        record = self.open_record()
        self.assertFalse(self.helper.absent(record / "record.json"))
        self.assertTrue(self.helper.absent(record / "none.json"))
        unread = OSError(5, "Input/output error")
        with mock.patch.object(self.helper.os, "lstat", side_effect=unread):
            self.assertFalse(self.helper.absent(record / "none.json"))


if __name__ == "__main__":
    if os.name != "nt":
        print("quiet_window_windows: skipped (requires native Windows Python)")
    unittest.main()
