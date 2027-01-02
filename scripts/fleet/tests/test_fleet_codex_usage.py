import io
import json
import os
import subprocess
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

    def stub(self, folder, body):
        """A stand-in app-server, started through this interpreter on every host."""
        path = Path(folder) / "app_server_stub.py"
        path.write_text(body)
        return [sys.executable, str(path)]

    def test_request_reads_batched_replies_from_a_child_process(self):
        with tempfile.TemporaryDirectory() as temp:
            argv = self.stub(temp, """import json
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
            result = usage._request(REQUEST_TIMEOUT_SECONDS, argv=argv)
            self.assertEqual(result["rateLimits"]["primary"]["usedPercent"], 1)

    def test_request_timeout_reaps_the_child_process(self):
        with tempfile.TemporaryDirectory() as temp:
            marker = Path(temp) / "requests-read"
            argv = self.stub(temp, """import os
import sys
import time

for _ in range(3):
    sys.stdin.readline()
with open(os.environ["CODEX_USAGE_MARKER"], "w") as handle:
    handle.write("read")
time.sleep(30)
""")
            started = []
            launch = subprocess.Popen

            def recording(*args, **kwargs):
                started.append(launch(*args, **kwargs))
                return started[-1]

            with patch.object(usage.subprocess, "Popen", side_effect=recording), \
                    patch.dict(os.environ, {"CODEX_USAGE_MARKER": str(marker)}, clear=False):
                began = time.monotonic()
                with self.assertRaises(TimeoutError):
                    usage._request(REQUEST_TIMEOUT_SECONDS, argv=argv)
                elapsed = time.monotonic() - began
            self.assertLess(elapsed, REQUEST_RETURN_LIMIT_SECONDS)
            self.assertTrue(marker.exists())
            self.assertEqual(len(started), 1)
            self.assertIsNotNone(started[0].returncode)
            # Windows has no signal 0: os.kill there ends the process it names.
            if os.name != "nt":
                with self.assertRaises(ProcessLookupError):
                    os.kill(started[0].pid, 0)

    def request_with_replies(self, *replies, timeout=REQUEST_RETURN_LIMIT_SECONDS):
        """(what _request returns or raises, the fake child, Popen's call) for a
        child whose whole output is <replies>."""
        child = FakeAppServer(replies)
        with patch.object(usage, "codex_argv0", return_value="resolved-codex"), \
                patch.object(usage.subprocess, "Popen", return_value=child) as popen, \
                patch.dict(os.environ, {"CODEX_API_KEY": "k", "OPENAI_API_KEY": "k"}):
            try:
                outcome = usage._request(timeout)
            except (ValueError, TimeoutError) as exc:
                outcome = exc
        return outcome, child, popen.call_args

    def test_request_starts_the_resolved_cli_without_billing_keys(self):
        outcome, child, call = self.request_with_replies(
            {"id": 1, "result": {}}, {"id": 2, "result": {"rateLimits": {}}})
        self.assertEqual(outcome, {"rateLimits": {}})
        self.assertEqual(call.args[0], ["resolved-codex", "app-server", "--stdio"])
        self.assertEqual(call.kwargs["stderr"], subprocess.DEVNULL)
        self.assertNotIn("CODEX_API_KEY", call.kwargs["env"])
        self.assertNotIn("OPENAI_API_KEY", call.kwargs["env"])
        self.assertEqual([json.loads(line).get("method") for line in child.stdin.sent.splitlines()],
                         ["initialize", "initialized", "account/rateLimits/read"])
        self.assertTrue(child.terminated)

    def test_request_reports_a_refused_probe_and_a_stream_that_ends(self):
        outcome, child, _call = self.request_with_replies(
            {"id": 2, "error": {"message": "not signed in"}})
        self.assertIsInstance(outcome, ValueError)
        self.assertIn("not signed in", str(outcome))
        self.assertTrue(child.terminated)
        began = time.monotonic()
        outcome, child, _call = self.request_with_replies({"id": 1, "result": {}}, timeout=60)
        self.assertIsInstance(outcome, TimeoutError)
        self.assertLess(time.monotonic() - began, REQUEST_RETURN_LIMIT_SECONDS)
        self.assertTrue(child.terminated)


class SentRequests(io.BytesIO):
    def close(self):
        self.sent = self.getvalue()
        super().close()


class FakeAppServer:
    """The parts of a Popen object _request touches; it never starts a process."""

    def __init__(self, replies):
        self.stdin = SentRequests()
        self.stdout = io.BytesIO(b"".join(json.dumps(reply).encode() + b"\n"
                                          for reply in replies))
        self.terminated = False

    def terminate(self):
        self.terminated = True

    def wait(self, timeout=None):
        return 0

    def kill(self):
        raise AssertionError("a child that stopped when asked must not be killed")

if __name__ == "__main__":
    unittest.main()
