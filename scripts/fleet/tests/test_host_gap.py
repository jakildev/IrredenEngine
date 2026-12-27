"""Injected tick clocks, durable watcher, and a disposable Git transport."""

import io
import os
import subprocess
import sys
import tempfile
import unittest
from contextlib import redirect_stdout
from pathlib import Path
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))


class HostGap(unittest.TestCase):
    def setUp(self):
        import fleet_host_gap as gap

        self.g = gap
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.state = Path(tmp.name)
        self.env = patch.dict(
            os.environ,
            {
                "FLEET_STATE_DIR": tmp.name,
                "FLEET_TEST_HOST": "linux",
                "FLEET_ENGINE_ROOT": tmp.name,
                "FLEET_WATCH_HOST": "",
            },
        )
        self.env.start()
        self.addCleanup(self.env.stop)
        self.log = io.StringIO()
        self.tick(0, 0)

    def tick(self, wall, awake):
        with redirect_stdout(self.log):
            return self.g.tick(self.state, wall, awake, "boot")

    def test_sleep_and_health(self):
        self.tick(3600, 0)
        self.assertIn("open", self.g.health(self.state, 3600, None)[0])
        self.tick(3900, 300)
        self.tick(5100, 1500)
        self.assertEqual(len(self.log.getvalue().splitlines()), 1)
        self.assertIn("1970-01-01T00:00:00Z to 1970-01-01T01:00:00Z", self.log.getvalue())
        self.assertIn("last", self.g.health(self.state, 5100, None)[0])
        self.assertIn("fleet_host_gap.health", (ROOT / "fleet-health").read_text())

    def test_dark_wakes_and_late_tick(self):
        self.tick(1200, 1200)
        self.assertFalse(self.log.getvalue())
        for i in range(1, 11):
            self.tick(1200 + 500 * i, 1200 + 8 * i)
        self.tick(6500, 1580)
        self.assertEqual(len(self.log.getvalue().splitlines()), 1)
        self.assertIn("4920s asleep", self.log.getvalue())

    def test_sparse_ticks_and_clock_noise(self):
        self.g.write_atomic(self.state / "host-sent.json", {"wall": 0, "status": "running"})
        for i in range(1, 301):
            rec = self.tick(i + (-1) ** i * 0.00001, i)
        self.assertNotIn("open", rec)
        self.assertTrue(self.g.due(self.state, rec, 300, 300))
        self.assertFalse(self.g.due(self.state, rec, 1500, 900))
        rec = self.tick(1500, 900)
        self.assertFalse(self.g.due(self.state, rec, 1500, 900))
        self.assertIn("open", self.tick(1799, 1199))
        self.assertNotIn("open", self.tick(1800, 1200))

    def test_age_before_and_after_recorder_and_reboot(self):
        with patch.object(self.g, "boot_id", return_value="boot"):
            self.assertEqual(self.g.age(self.state, 30, 36060, 60), 30)
            self.tick(36060, 60)
            self.assertEqual(self.g.age(self.state, 30, 36060, 60), 30)
            self.assertEqual(self.g.age(self.state, 36055, 36060, 60), 0)
            self.assertEqual(self.g.age(self.state, 30, 38060, 2060), 2030)
        with patch.object(self.g, "boot_id", return_value="next"):
            self.assertEqual(self.g.age(self.state, 30, 36060, 60), 36030)

    def test_watch_latch_and_recovery(self):
        with patch.object(self.g, "notify") as notice:
            for t in range(0, 4801, 60):
                self.g.observe(self.state, "mac", "stamp running", t)
                self.assertEqual(notice.call_count, int(t >= 900))
            for t in range(4860, 7201, 60):
                self.g.observe(self.state, "mac", "stamp stopped", t)
            for t in range(7260, 10801, 60):
                self.g.observe(self.state, "mac", f"{t // 300} running", t)
            for t in (15000, 15100, 19000, 19100):
                self.g.observe(self.state, "mac", "new running", t)
            self.assertEqual(notice.call_count, 1)

    def test_notice_uses_app_only(self):
        import fleet_github
        with patch.dict(os.environ, FLEET_WATCH_ISSUE="123", FLEET_GH_IDENTITY="user"), \
                patch.object(subprocess, "run") as desktop, \
                patch.object(fleet_github, "run") as comment:
            self.g.notify("stamp running")
            comment.assert_not_called()
            with patch.dict(os.environ, FLEET_GH_IDENTITY="app", GH_TOKEN="ghs_test"):
                self.g.notify("stamp running")
            self.assertEqual(desktop.call_count, 2)
            comment.assert_called_once()
            self.assertIn("123", comment.call_args.args[0])

    def test_two_hosts_and_immediate_restart(self):
        remote = self.state / "remote.git"
        for args in (
            ["init", "--bare", str(remote)],
            ["init"],
            ["remote", "add", "origin", str(remote)],
        ):
            subprocess.run(["git", *args], cwd=self.state, check=True, capture_output=True)
        (self.state / "host-profile").write_text("full")
        with (
            patch.dict(os.environ, FLEET_TEST_HOST="mac"),
            patch.object(self.g.time, "time", return_value=10),
        ):
            self.g.publish(self.state, "stopped")
            self.assertTrue(self.g.read_beat("mac").endswith(" stopped"))
            self.g.publish(self.state, "running")
        (self.state / "host-sent.json").unlink()
        self.assertIsNone(self.g.watching())
        for host in ("linux", "unknown"):
            with patch.dict(os.environ, FLEET_WATCH_HOST=host):
                self.assertIsNone(self.g.watching())
        with (
            patch.dict(os.environ, FLEET_WATCH_HOST="mac"),
            patch.object(self.g, "notify") as notice,
        ):
            for t in range(0, 1201, 300):
                self.tick(t, t)
                with patch.object(self.g.time, "time", return_value=t):
                    self.g.publish(self.state, "running")
                self.g.observe(self.state, self.g.watching(), self.g.read_beat("mac"), t)
            self.assertTrue(self.g.read_beat("linux").endswith(" running"))
            self.assertIn("1190s", self.g.health(self.state, 1200, "mac")[-1])
            notice.assert_called_once()


if __name__ == "__main__":
    unittest.main()
