"""Tests for fleet-claude-stream's latch_usage_observation.

Covers:
  - allowed_warning event (has utilization) => file written with correct value
  - allowed event (no utilization) after warning => existing file NOT overwritten
  - junk "?" rateLimitType => no file written (no _.json created)
  - valid type with no utilization from the start => no file written
  - rejected event (the wall — carries resetsAt but NO utilization) => latched
    at 100% with status in its own <type>.rejected.json, which a later
    warning for the same window leaves standing; the wrap's
    FLEET_QUOTA_FLAG touched
  - the wall's result text is the independent second flag signal, and on
    its own latches a conservative wall.rejected.json (no resetsAt, five_hour
    unless the wording says weekly, suffixed with a family the wording names)
    that the event's record supersedes; newer "reached your usage limit"
    wordings match; an ordinary error result is neither
  - a family is read only from the words qualifying the limit, and a family
    wall is its own wall.<family>.rejected.json beside the account one
  - the API's per-minute "exceeded your … rate limit" 429s are not the wall
  - a rejected event with no rateLimitType still latches, as untyped with no
    resetsAt, and leaves the result-text fallback free to scope
"""
import importlib.machinery
import importlib.util
import io
import json
import os
import pathlib
import tempfile
import unittest
from contextlib import redirect_stdout

_SCRIPT = pathlib.Path(__file__).parent.parent / "fleet-claude-stream"
_loader = importlib.machinery.SourceFileLoader("fleet_claude_stream", str(_SCRIPT))
_spec = importlib.util.spec_from_loader("fleet_claude_stream", _loader)


class LatchUsageObservation(unittest.TestCase):
    def setUp(self):
        self._tmpdir = tempfile.TemporaryDirectory()
        self._usage_dir = pathlib.Path(self._tmpdir.name) / "usage"
        self._usage_dir.mkdir()
        self._mod = importlib.util.module_from_spec(_spec)
        _loader.exec_module(self._mod)
        self._mod.USAGE_DIR = self._usage_dir

    def tearDown(self):
        self._tmpdir.cleanup()

    def _read(self, name):
        p = self._usage_dir / f"{name}.json"
        if not p.exists():
            return None
        return json.loads(p.read_text())

    def test_warning_event_writes_utilization(self):
        self._mod.latch_usage_observation(
            "five_hour",
            {"utilization": 0.85, "resetsAt": "2026-05-28T00:00:00Z"},
        )
        data = self._read("five_hour")
        self.assertIsNotNone(data)
        self.assertEqual(data["utilization"], 0.85)
        self.assertEqual(data["rateLimitType"], "five_hour")

    def test_allowed_event_preserves_warning_value(self):
        # First: latch a warning observation.
        self._mod.latch_usage_observation(
            "five_hour",
            {"utilization": 0.90, "resetsAt": "2026-05-28T00:00:00Z"},
        )
        # Then: an "allowed" event arrives with no utilization field.
        self._mod.latch_usage_observation(
            "five_hour",
            {"resetsAt": "2026-05-28T00:00:00Z"},
        )
        data = self._read("five_hour")
        self.assertIsNotNone(data, "file must still exist")
        self.assertEqual(
            data["utilization"],
            0.90,
            "allowed event must NOT overwrite warning utilization with null",
        )

    def test_junk_question_mark_type_skipped(self):
        self._mod.latch_usage_observation(
            "?",
            {"resetsAt": "2026-05-28T00:00:00Z"},
        )
        # Neither _.json nor any other file should be created.
        files = list(self._usage_dir.iterdir())
        self.assertEqual(files, [], "junk '?' type must not create any file")

    def test_no_utilization_on_first_event_writes_nothing(self):
        self._mod.latch_usage_observation(
            "five_hour",
            {"resetsAt": "2026-05-28T00:00:00Z"},
        )
        self.assertIsNone(self._read("five_hour"), "no file when first event has no utilization")

    # The shape the CLI emitted at the wall on 2026-05-12 (queue-ingest.log):
    # no utilization field at all. Before the rejected arm this was dropped by
    # the guard above — the gate stayed open on the last warning, and every
    # pane relaunched into the wall each tick.
    REJECTED = {
        "status": "rejected",
        "resetsAt": 1778629200,
        "rateLimitType": "five_hour",
        "overageStatus": "rejected",
        "isUsingOverage": False,
    }

    def test_rejected_event_latches_at_full_utilization(self):
        self._mod.latch_usage_observation("five_hour", dict(self.REJECTED))
        data = self._read("five_hour.rejected")
        self.assertIsNotNone(data, "a rejected event must latch even without utilization")
        self.assertEqual(data["utilization"], 1.0)
        self.assertEqual(data["status"], "rejected")
        self.assertEqual(data["resetsAt"], 1778629200, "resetsAt is what holds the gate closed")
        self.assertEqual(data["rateLimitType"], "five_hour", "the gate keys the threshold on this")
        self.assertIsNone(self._read("five_hour"), "the per-type file is the warnings' alone")

    def test_rejected_event_stands_beside_an_earlier_warning(self):
        self._mod.latch_usage_observation(
            "five_hour",
            {"status": "allowed_warning", "utilization": 0.80, "resetsAt": 1778629200},
        )
        self._mod.latch_usage_observation("five_hour", dict(self.REJECTED))
        self.assertEqual(self._read("five_hour.rejected")["utilization"], 1.0)
        self.assertEqual(self._read("five_hour")["utilization"], 0.80)

    def test_later_warning_does_not_overwrite_the_rejection(self):
        # Another pane, still mid-turn when the wall landed, reports the same
        # window below threshold; the rejection record must not move.
        self._mod.latch_usage_observation(
            "seven_day", {**self.REJECTED, "rateLimitType": "seven_day"}
        )
        self._mod.latch_usage_observation(
            "seven_day",
            {"status": "allowed_warning", "utilization": 0.85, "resetsAt": 1778629200},
        )
        rejected = self._read("seven_day.rejected")
        self.assertEqual(rejected["status"], "rejected")
        self.assertEqual(rejected["utilization"], 1.0)
        self.assertEqual(self._read("seven_day")["utilization"], 0.85)

    def test_allowed_event_preserves_rejected_observation(self):
        self._mod.latch_usage_observation("five_hour", dict(self.REJECTED))
        self._mod.latch_usage_observation(
            "five_hour", {"status": "allowed", "resetsAt": 1778629200}
        )
        self.assertEqual(self._read("five_hour.rejected")["status"], "rejected")

    def test_warning_event_carries_its_status(self):
        self._mod.latch_usage_observation(
            "seven_day",
            {"status": "allowed_warning", "utilization": 0.85, "resetsAt": 1778961600},
        )
        self.assertEqual(self._read("seven_day")["status"], "allowed_warning")


class QuotaFlag(unittest.TestCase):
    """The wrap-exported FLEET_QUOTA_FLAG: the stream's exit classification
    signal, touched on a rejected rate_limit_event and on the wall's result
    text, and on nothing else."""

    def setUp(self):
        self._tmpdir = tempfile.TemporaryDirectory()
        self._flag = pathlib.Path(self._tmpdir.name) / "pane-3.quota-seen"
        self._mod = importlib.util.module_from_spec(_spec)
        _loader.exec_module(self._mod)
        self._mod.USAGE_DIR = pathlib.Path(self._tmpdir.name) / "usage"
        self._saved = os.environ.get("FLEET_QUOTA_FLAG")
        os.environ["FLEET_QUOTA_FLAG"] = str(self._flag)

    def tearDown(self):
        if self._saved is None:
            os.environ.pop("FLEET_QUOTA_FLAG", None)
        else:
            os.environ["FLEET_QUOTA_FLAG"] = self._saved
        self._tmpdir.cleanup()

    def _feed(self, *events):
        import sys
        stdin = sys.stdin
        sys.stdin = io.StringIO("".join(json.dumps(e) + "\n" for e in events))
        try:
            with redirect_stdout(io.StringIO()) as out:
                self._mod.main()
        finally:
            sys.stdin = stdin
        return out.getvalue()

    def test_rejected_event_touches_the_flag_and_names_it(self):
        out = self._feed(
            {"type": "rate_limit_event", "rate_limit_info": dict(LatchUsageObservation.REJECTED)}
        )
        self.assertTrue(self._flag.exists(), "rejected event must touch FLEET_QUOTA_FLAG")
        self.assertIn("REJECTED", out)
        self.assertTrue(
            (self._mod.USAGE_DIR / "five_hour.rejected.json").exists(),
            "and latch the rejection record",
        )

    def test_warning_event_leaves_the_flag_alone(self):
        self._feed(
            {
                "type": "rate_limit_event",
                "rate_limit_info": {
                    "status": "allowed_warning",
                    "utilization": 0.9,
                    "rateLimitType": "five_hour",
                },
            }
        )
        self.assertFalse(self._flag.exists(), "a warning is not the wall")

    def _read(self, name):
        p = self._mod.USAGE_DIR / f"{name}.json"
        if not p.exists():
            return None
        return json.loads(p.read_text())

    def test_wall_result_text_touches_the_flag(self):
        # The result event captured alongside the rejected event on 2026-05-12.
        self._feed(
            {
                "type": "result",
                "subtype": "success",
                "is_error": True,
                "api_error_status": 429,
                "result": "You've hit your limit · resets 4:40pm (America/Los_Angeles)",
            }
        )
        self.assertTrue(self._flag.exists(), "the wall's result text is the second signal")

    def test_wall_result_text_alone_latches_a_gate_record(self):
        # No rate_limit_event preceded the result: the flag alone would let
        # cleanup release the idle claim and re-arm the role with the gate
        # still open, so the wording latches its own conservative record.
        self._feed(
            {
                "type": "result",
                "subtype": "success",
                "is_error": True,
                "api_error_status": 429,
                "result": "You've hit your limit · resets 4:40pm (America/Los_Angeles)",
            }
        )
        data = self._read("wall.rejected")
        self.assertIsNotNone(data, "a result-only wall must latch wall.rejected.json")
        self.assertEqual(data["status"], "rejected")
        self.assertEqual(data["utilization"], 1.0)
        self.assertEqual(data["rateLimitType"], "five_hour")
        self.assertIsNone(data["resetsAt"], "no reset boundary is parseable from the text")
        self.assertIsInstance(data["observed_at"], int)
        self.assertFalse(
            (self._mod.USAGE_DIR / "five_hour.rejected.json").exists(),
            "the event-path record is not forged",
        )

    def test_event_and_result_together_write_only_the_event_record(self):
        self._feed(
            {"type": "rate_limit_event", "rate_limit_info": dict(LatchUsageObservation.REJECTED)},
            {
                "type": "result",
                "subtype": "success",
                "is_error": True,
                "result": "You've hit your limit · resets 4:40pm",
            },
        )
        self.assertIsNotNone(self._read("five_hour.rejected"))
        self.assertIsNone(
            self._read("wall.rejected"),
            "the event's record carries the real resetsAt; no fallback beside it",
        )

    def test_weekly_and_session_wordings_match(self):
        for text, rl_type in (
            ("You've hit your weekly limit · resets 8am", "seven_day"),
            ("You've hit your session limit · resets 3:30am", "five_hour"),
        ):
            self._flag.unlink(missing_ok=True)
            (self._mod.USAGE_DIR / "wall.rejected.json").unlink(missing_ok=True)
            self._feed(
                {"type": "result", "subtype": "success", "is_error": True, "result": text}
            )
            self.assertTrue(self._flag.exists(), text)
            self.assertEqual(self._read("wall.rejected")["rateLimitType"], rl_type, text)

    def test_newer_wordings_match(self):
        for text in ("You've reached your usage limit · resets Nov 4",
                     "Usage limit reached for this week",
                     "You've hit your Fable weekly limit · resets 8am"):
            self._flag.unlink(missing_ok=True)
            self._feed(
                {"type": "result", "subtype": "success", "is_error": True, "result": text}
            )
            self.assertTrue(self._flag.exists(), text)

    def test_wording_that_names_a_family_scopes_the_record(self):
        for text, family, rl_type in (
            ("You've hit your Fable weekly limit · resets 8am", "fable", "seven_day_fable"),
            ("You've hit your Opus limit · resets 3:30am", "opus", "five_hour_opus"),
        ):
            self._feed(
                {"type": "result", "subtype": "success", "is_error": True, "result": text}
            )
            data = self._read(f"wall.{family}.rejected")
            self.assertIsNotNone(data, text)
            self.assertEqual(data["rateLimitType"], rl_type, text)
        self.assertIsNone(self._read("wall.rejected"),
                          "a family wall never writes the account-wide record")

    def test_family_named_outside_the_limit_phrase_is_not_read(self):
        for text, rl_type in (
            ("You've hit your weekly limit · resets 8am, or switch to Sonnet", "seven_day"),
            ("You've hit your limit · try Opus with /model", "five_hour"),
        ):
            (self._mod.USAGE_DIR / "wall.rejected.json").unlink(missing_ok=True)
            self._feed(
                {"type": "result", "subtype": "success", "is_error": True, "result": text}
            )
            self.assertEqual(self._read("wall.rejected")["rateLimitType"], rl_type, text)

    def test_family_wall_does_not_overwrite_an_account_wall(self):
        self._feed(
            {"type": "result", "subtype": "success", "is_error": True,
             "result": "You've hit your limit · resets 4:40pm"},
            {"type": "result", "subtype": "success", "is_error": True,
             "result": "You've hit your Fable weekly limit · resets 8am"},
        )
        self.assertEqual(self._read("wall.rejected")["rateLimitType"], "five_hour")
        self.assertEqual(self._read("wall.fable.rejected")["rateLimitType"], "seven_day_fable")

    def test_untyped_rejection_still_latches_the_wall(self):
        self._feed(
            {"type": "rate_limit_event",
             "rate_limit_info": {"status": "rejected", "resetsAt": 1778629200}}
        )
        self.assertTrue(self._flag.exists())
        data = self._read("untyped.rejected")
        self.assertIsNotNone(data, "a rejection with no rateLimitType is still the wall")
        self.assertEqual(data["rateLimitType"], "untyped")
        self.assertEqual(data["utilization"], 1.0)
        self.assertIsNone(data["resetsAt"],
                          "an account-wide hold on an unknown wall ages out, not at its reset")

    def test_untyped_rejection_leaves_the_text_fallback_free_to_scope(self):
        self._feed(
            {"type": "rate_limit_event",
             "rate_limit_info": {"status": "rejected", "resetsAt": 1778629200}},
            {"type": "result", "subtype": "success", "is_error": True,
             "result": "You've hit your Fable weekly limit · resets 8am"},
        )
        self.assertEqual(self._read("wall.fable.rejected")["rateLimitType"], "seven_day_fable")

    def test_other_error_results_do_not(self):
        self._feed(
            {
                "type": "result",
                "subtype": "error_during_execution",
                "is_error": True,
                "api_error_status": 429,
                "result": (
                    "API Error: Server is temporarily limiting requests (not your usage limit)"
                ),
            }
        )
        self.assertFalse(self._flag.exists(), "a 429 throttle result is not the wall")
        for text in ("Number of request tokens has exceeded your per-minute rate limit",
                     "Number of concurrent connections has exceeded your rate limit."):
            self._feed({"type": "result", "subtype": "error_during_execution",
                        "is_error": True, "api_error_status": 429, "result": text})
            self.assertFalse(self._flag.exists(), f"an API per-minute 429 is not the wall: {text}")
        self.assertFalse(
            (self._mod.USAGE_DIR / "wall.rejected.json").exists(),
            "and latches no gate record",
        )

    def test_no_flag_env_is_harmless(self):
        os.environ.pop("FLEET_QUOTA_FLAG", None)
        self._feed(
            {"type": "rate_limit_event", "rate_limit_info": dict(LatchUsageObservation.REJECTED)}
        )
        self.assertFalse(self._flag.exists())


class AuthFlag(unittest.TestCase):
    AUTH_FAILURE = (
        "Failed to authenticate: this login reached its time limit and cannot be renewed. "
        "Run `claude auth login` to sign in again, or use `claude setup-token` and set "
        "CLAUDE_CODE_OAUTH_TOKEN for unattended jobs"
    )

    def setUp(self):
        self._tmpdir = tempfile.TemporaryDirectory()
        self._flag = pathlib.Path(self._tmpdir.name) / "pane-3.auth-seen"
        self._mod = importlib.util.module_from_spec(_spec)
        _loader.exec_module(self._mod)
        self._saved = os.environ.get("FLEET_AUTH_FLAG")
        os.environ["FLEET_AUTH_FLAG"] = str(self._flag)

    def tearDown(self):
        if self._saved is None:
            os.environ.pop("FLEET_AUTH_FLAG", None)
        else:
            os.environ["FLEET_AUTH_FLAG"] = self._saved
        self._tmpdir.cleanup()

    def _feed(self, *events):
        import sys
        stdin = sys.stdin
        sys.stdin = io.StringIO("".join(json.dumps(e) + "\n" for e in events))
        try:
            with redirect_stdout(io.StringIO()):
                self._mod.main()
        finally:
            sys.stdin = stdin

    def test_synthetic_assistant_failure_touches_auth_flag(self):
        self._feed({"type": "assistant", "message": {"model": "<synthetic>", "content": [
            {"type": "text", "text": self.AUTH_FAILURE}
        ]}})
        self.assertTrue(self._flag.exists())

    def test_error_result_touches_auth_flag(self):
        self._feed({"type": "result", "subtype": "error_during_execution",
                    "is_error": True, "result": self.AUTH_FAILURE})
        self.assertTrue(self._flag.exists())

    def test_ordinary_assistant_quote_does_not_touch_auth_flag(self):
        self._feed({"type": "assistant", "message": {"content": [
            {"type": "text", "text": f"The diagnostic said: {self.AUTH_FAILURE}"}
        ]}})
        self.assertFalse(self._flag.exists())

    def test_real_model_bare_failure_does_not_touch_auth_flag(self):
        self._feed({"type": "assistant", "message": {"model": "claude-opus", "content": [
            {"type": "text", "text": self.AUTH_FAILURE}
        ]}})
        self.assertFalse(self._flag.exists())


if __name__ == "__main__":
    unittest.main()
