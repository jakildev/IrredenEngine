"""Hermetic cases for the lock on the merge lane's reading clone."""

import os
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


if __name__ == "__main__":
    unittest.main()
