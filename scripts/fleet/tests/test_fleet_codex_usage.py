import os
import sys
import tempfile
import time
import unittest
from pathlib import Path
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import fleet_codex_usage as usage

# Covers the stub interpreter's start on a loaded host as well as the reply.
REQUEST_TIMEOUT_SECONDS = 3
# Well under the stubs' 30 s sleep, so an unbounded wait fails the check.
REQUEST_RETURN_LIMIT_SECONDS = 10


class CodexUsageTest(unittest.TestCase):
    def response(self, used=6, ordinary=True, reached=None):
        return {"ordinaryUsageAllowed": ordinary, "rateLimits": {
            "primary": {"usedPercent": used, "windowDurationMins": 10080,
                        "resetsAt": 2000000000}, "secondary": None,
            "rateLimitReachedType": reached, "accountId": "must-not-persist",
            "credits": {"balance": "must-not-persist"}}}

    def test_normalizes_only_usage_contract(self):
        self.assertEqual(usage.normalize(self.response(), now=100), {
            "windows": {"primary": {"used_percent": 6, "window_minutes": 10080,
                                    "resets_at": 2000000000}},
            "limit_reached": False, "observed_at": 100, "last_probe_at": 100})

    def test_ordinary_false_and_threshold_close(self):
        self.assertTrue(usage.normalize(self.response(2, False), now=1)["limit_reached"])
        self.assertTrue(usage.normalize(self.response(95), now=1)["limit_reached"])

    def test_malformed_probe_preserves_valid_bytes(self):
        with tempfile.TemporaryDirectory() as temp:
            state = Path(temp)
            before = b'{"known":"valid"}\n'
            (state / "codex-rate-limits.json").write_bytes(before)
            result = usage.probe(state, now=1000, force=True,
                                 transport=lambda _timeout: {"ordinaryUsageAllowed": True})
            self.assertEqual(result, {"known": "valid"})
            self.assertEqual((state / "codex-rate-limits.json").read_bytes(), before)

    def test_probe_reopens_latch_and_alerts_at_six(self):
        with tempfile.TemporaryDirectory() as temp:
            state, alerts = Path(temp) / "state", Path(temp) / "alerts"
            state.mkdir()
            with patch.dict(os.environ, {"FLEET_ALERTS_DIR": str(alerts)}):
                (state / "codex-usage-wall.json").write_text("{}")
                for index in range(6):
                    usage.probe(state, now=1000 + index * 300, force=True,
                                transport=lambda _timeout: self.response(96))
                self.assertTrue((alerts / "codex-usage-gate").is_file())
                usage.probe(state, now=3000, force=True,
                            transport=lambda _timeout: self.response(1))
                self.assertFalse((alerts / "codex-usage-gate").exists())
                self.assertFalse((state / "codex-usage-wall.json").exists())

    def test_closed_combines_latch_snapshot_and_injected_clock_cooldown(self):
        cases = (
            ("clear", False, False, None, False),
            ("latch", True, False, None, True),
            ("snapshot", False, True, None, True),
            ("active cooldown", False, False, 101, True),
            ("expired cooldown", False, False, 100, False),
        )
        for name, latch, reached, until, expected in cases:
            with self.subTest(name=name), tempfile.TemporaryDirectory() as temp:
                state = Path(temp)
                (state / "codex-rate-limits.json").write_text(
                    '{"limit_reached":' + str(reached).lower() + "}")
                if latch:
                    (state / "codex-usage-wall.json").write_text("{}")
                if until is not None:
                    cooldown = state / "runtime-cooldown/codex.json"
                    cooldown.parent.mkdir()
                    cooldown.write_text('{"until":' + str(until) + "}")
                self.assertEqual(usage.closed(state, now=100), expected)

    @unittest.skipIf(os.name == "nt", "Windows cannot start the extensionless codex stub")
    def test_request_reads_batched_replies_from_path_stub(self):
        with tempfile.TemporaryDirectory() as temp:
            stub = Path(temp) / "codex"
            stub.write_text("""#!/usr/bin/env python3
import json
import os
import sys
import time

for _ in range(3):
    sys.stdin.readline()
responses = [
    {"id": 1, "result": {"serverInfo": {}}},
    {"id": 2, "result": {"rateLimits": {"primary": {"usedPercent": 1,
        "windowDurationMins": 60, "resetsAt": 2}}}},
]
os.write(sys.stdout.fileno(), ("\\n".join(json.dumps(response) for response in responses)
    + "\\n").encode())
time.sleep(30)
""")
            stub.chmod(0o755)
            with patch.dict(os.environ, {"PATH": temp + os.pathsep + os.environ["PATH"]},
                            clear=False):
                result = usage._request(REQUEST_TIMEOUT_SECONDS)
            self.assertEqual(result["rateLimits"]["primary"]["usedPercent"], 1)

    @unittest.skipIf(os.name == "nt", "Windows cannot start the extensionless codex stub")
    def test_request_timeout_reaps_path_stub(self):
        with tempfile.TemporaryDirectory() as temp:
            pid_file = Path(temp) / "pid"
            stub = Path(temp) / "codex"
            stub.write_text("""#!/usr/bin/env python3
import os
import sys
import time

for _ in range(3):
    sys.stdin.readline()
with open(os.environ["CODEX_USAGE_PID_FILE"], "w") as handle:
    handle.write(str(os.getpid()))
time.sleep(30)
""")
            stub.chmod(0o755)
            with patch.dict(os.environ, {"PATH": temp + os.pathsep + os.environ["PATH"],
                                         "CODEX_USAGE_PID_FILE": str(pid_file)}, clear=False):
                started = time.monotonic()
                with self.assertRaises(TimeoutError):
                    usage._request(REQUEST_TIMEOUT_SECONDS)
                elapsed = time.monotonic() - started
            self.assertLess(elapsed, REQUEST_RETURN_LIMIT_SECONDS)
            deadline = time.monotonic() + 1
            while not pid_file.exists() and time.monotonic() < deadline:
                time.sleep(0.01)
            self.assertTrue(pid_file.exists())
            with self.assertRaises(ProcessLookupError):
                os.kill(int(pid_file.read_text()), 0)


if __name__ == "__main__":
    unittest.main()
