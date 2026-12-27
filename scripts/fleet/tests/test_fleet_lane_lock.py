"""Hermetic cases for the lock on the merge lane's reading clone."""

import os
import shutil
import subprocess
import sys
import tempfile
import time
import unittest
from pathlib import Path
from unittest.mock import patch

FLEET = Path(__file__).resolve().parents[1]
if not (FLEET / "fleet_lane_lock.py").is_file():
    print("SKIP: fleet_lane_lock subject absent", file=sys.stderr)
    sys.exit(3)
sys.path.insert(0, str(FLEET))
import fleet_lane_lock  # noqa: E402
from fleet_lane_lock import LaneLock  # noqa: E402

HOLDER = """
import sys
from pathlib import Path
sys.path.insert(0, sys.argv[1])
from fleet_lane_lock import LaneLock
with LaneLock(Path(sys.argv[2])) as lock:
    print(lock.held, flush=True)
    sys.stdin.read()
"""


def nothing():
    """The step an `OldLock` runs when a case does not stop it there."""


class OldLock:
    """The lock of an image without the kernel lock. `judged` runs after it finds
    the directory's holder dead, `made` between its mkdir and its pid write."""

    def __init__(self, path, judged=nothing, made=nothing):
        self.path = path.with_name(path.name + ".d")
        self.judged, self.made = judged, made
        self.held = False

    def __enter__(self):
        try:
            self.path.mkdir()
        except FileExistsError:
            holder = ""
            try:
                holder = (self.path / "pid").read_text().strip()
            except OSError:
                pass
            if holder and self.alive(holder):
                return self
            self.judged()
            shutil.rmtree(self.path, ignore_errors=True)
            try:
                self.path.mkdir()
            except FileExistsError:
                return self
        self.made()
        (self.path / "pid").write_text(f"{os.getpid()}\n")
        self.held = True
        return self

    def __exit__(self, *exc):
        if self.held:
            shutil.rmtree(self.path, ignore_errors=True)

    @staticmethod
    def alive(pid):
        try:
            os.kill(int(pid), 0)
        except (OSError, ValueError):
            return False
        return True


class LaneLockCase(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.path = Path(temp.name) / "state" / "automerge.lock"

    def start_holder(self):
        holder = subprocess.Popen(
            [sys.executable, "-c", HOLDER, str(FLEET), str(self.path)],
            stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True)
        self.addCleanup(holder.communicate)
        self.addCleanup(holder.kill)
        self.assertEqual(holder.stdout.readline().strip(), "True")
        return holder

    def test_a_contender_between_the_open_and_the_lock_leaves_one_holder(self):
        take = fleet_lane_lock._try_lock
        contender = LaneLock(self.path)

        def raced(handle):
            with patch.object(fleet_lane_lock, "_try_lock", take):
                contender.__enter__()
            return take(handle)

        with patch.object(fleet_lane_lock, "_try_lock", raced):
            with LaneLock(self.path) as first:
                self.assertEqual((first.held, contender.held), (False, True))
        with LaneLock(self.path) as later:
            self.assertFalse(later.held)
        contender.__exit__()
        with LaneLock(self.path) as later:
            self.assertTrue(later.held)

    def test_a_refused_caller_does_not_release_the_holder(self):
        with LaneLock(self.path) as holder:
            for _attempt in range(2):
                with LaneLock(self.path) as refused:
                    self.assertFalse(refused.held)
            self.assertTrue(holder.held)

    def test_another_process_holds_it_until_it_dies(self):
        holder = self.start_holder()
        with LaneLock(self.path) as lock:
            self.assertFalse(lock.held)
        holder.kill()
        holder.wait(timeout=30)
        with LaneLock(self.path) as lock:
            self.assertTrue(lock.held)

    def test_a_process_the_holder_starts_does_not_keep_the_lock(self):
        with LaneLock(self.path):
            child = subprocess.Popen([sys.executable, "-c", "import sys; sys.stdin.read()"],
                                     stdin=subprocess.PIPE)
        self.addCleanup(child.communicate)
        with LaneLock(self.path) as lock:
            self.assertTrue(lock.held)


class DirectoryHolder(unittest.TestCase):
    """A lane process from an image without the kernel lock holds `<path>.d`."""

    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.path = Path(temp.name) / "state" / "automerge.lock"
        self.folder = self.path.with_name("automerge.lock.d")
        self.folder.mkdir(parents=True)

    def held(self):
        with LaneLock(self.path) as lock:
            return lock.held

    @unittest.skipIf(os.name == "nt", "the pid is not probed on Windows")
    def test_a_live_directory_holder_keeps_the_lane_until_it_exits(self):
        holder = subprocess.Popen([sys.executable, "-c", "import sys; sys.stdin.read()"],
                                  stdin=subprocess.PIPE)
        self.addCleanup(holder.communicate)
        (self.folder / "pid").write_text(f"{holder.pid}\n")
        for _attempt in range(2):
            self.assertFalse(self.held())
        self.assertTrue((self.folder / "pid").is_file())
        holder.kill()
        holder.wait(timeout=30)
        self.assertTrue(self.held())
        self.assertFalse(self.folder.exists())

    @unittest.skipIf(os.name == "nt", "the directory's age decides on Windows")
    def test_a_directory_with_no_pid_yet_is_held_only_while_it_is_new(self):
        self.assertFalse(self.held())
        old = time.time() - fleet_lane_lock.DIRECTORY_SETTLE_SECONDS - 5
        os.utime(self.folder, (old, old))
        self.assertTrue(self.held())


@unittest.skipIf(os.name == "nt", "the directory name is not occupied on Windows")
class OldImage(unittest.TestCase):
    """A process of the old image reaches its lock before, during and after."""

    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.path = Path(temp.name) / "automerge.lock"
        self.folder = self.path.with_name("automerge.lock.d")

    def leave_dead_directory(self):
        gone = subprocess.Popen([sys.executable, "-c", ""])
        gone.wait(timeout=30)
        self.folder.mkdir()
        (self.folder / "pid").write_text(f"{gone.pid}\n")

    def test_the_old_lock_is_refused_while_the_new_one_is_held(self):
        with LaneLock(self.path) as new:
            for _attempt in range(2):
                with OldLock(self.path) as old:
                    self.assertEqual((new.held, old.held), (True, False))
        with OldLock(self.path) as old:
            self.assertTrue(old.held)
            with LaneLock(self.path) as new:
                self.assertFalse(new.held)
        with LaneLock(self.path) as new:
            self.assertTrue(new.held)

    def test_an_old_process_that_judged_a_dead_directory_cannot_clear_the_new_holder(self):
        self.leave_dead_directory()
        new = LaneLock(self.path)
        with OldLock(self.path, judged=new.__enter__) as old:
            self.assertEqual((new.held, old.held), (True, False))
        with OldLock(self.path) as old:
            self.assertFalse(old.held)
        new.__exit__()

    def test_a_new_process_stands_down_between_the_old_mkdir_and_its_pid(self):
        new = LaneLock(self.path)
        with OldLock(self.path, made=new.__enter__) as old:
            self.assertEqual((new.held, old.held), (False, True))

    def test_a_dead_directory_replaced_by_a_live_one_is_put_back(self):
        self.leave_dead_directory()
        old, judge = OldLock(self.path), fleet_lane_lock._directory_held

        def raced(folder):
            verdict = judge(folder)
            if not old.held:
                old.__enter__()
            return verdict
        with patch.object(fleet_lane_lock, "_directory_held", raced), \
                LaneLock(self.path) as new:
            self.assertEqual((new.held, old.held), (False, True))
        with LaneLock(self.path) as new:
            self.assertFalse(new.held)
        old.__exit__()
        with LaneLock(self.path) as new:
            self.assertTrue(new.held)

    def test_a_killed_new_holder_leaves_a_link_the_next_one_clears(self):
        holder = subprocess.Popen(
            [sys.executable, "-c", HOLDER, str(FLEET), str(self.path)],
            stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True)
        self.addCleanup(holder.communicate)
        self.assertEqual(holder.stdout.readline().strip(), "True")
        holder.kill()
        holder.wait(timeout=30)
        self.assertTrue(self.folder.is_symlink())
        with LaneLock(self.path) as new:
            self.assertTrue(new.held)
        self.assertFalse(self.folder.is_symlink())


if __name__ == "__main__":
    unittest.main()
