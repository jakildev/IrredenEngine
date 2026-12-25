"""Hermetic checks for timed decision-round eligibility and persistence."""

import contextlib
import importlib.util
import io
import json
import os
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path
from unittest import mock

SUBJECT = Path(__file__).parent.parent / "fleet-decisions"
MODULE = Path(__file__).parent.parent / "fleet_decision_round.py"
rounds = None
if MODULE.is_file():
    SPEC = importlib.util.spec_from_file_location("fleet_decision_round", MODULE)
    rounds = importlib.util.module_from_spec(SPEC)
    SPEC.loader.exec_module(rounds)

NOW = "2026-12-24T12:00:00-08:00"


def isolate_codex(test, root):
    """Drop the caller's Codex settings and fail on any start of a `codex` CLI."""
    stub_dir = Path(root) / "codex-bin"
    stub_dir.mkdir()
    calls = stub_dir / "calls"
    stub = stub_dir / "codex"
    stub.write_text(f"#!/bin/sh\necho \"$*\" >> '{calls}'\nexit 99\n", encoding="utf-8")
    stub.chmod(0o755)
    env = {name: value for name, value in os.environ.items()
           if name not in ("FLEET_RUNTIMES", "FLEET_DISPATCH_ID")
           and not name.startswith("FLEET_CODEX_MODEL_")}
    env["PATH"] = f"{stub_dir}{os.pathsep}{env.get('PATH', '')}"
    patcher = mock.patch.dict(os.environ, env, clear=True)
    patcher.start()
    test.addCleanup(patcher.stop)
    return calls


def labels(*values):
    return [{"name": value} for value in values]


def issue(number, *item_labels, created="2026-12-24T18:00:00Z", **extra):
    row = {"number": number, "title": f"issue {number}", "labels": labels(*item_labels),
           "body": "", "createdAt": created, "author": {"login": "jakildev"}}
    row.update(extra)
    return row


def pr(number, *item_labels, **extra):
    row = {"number": number, "title": f"pr {number}", "labels": labels(*item_labels),
           "body": "", "createdAt": "2026-12-24T18:00:00Z",
           "headRefName": f"codex/{number}-x", "baseRefName": "master",
           "isCrossRepository": False, "author": {"login": "jakildev"}}
    row.update(extra)
    return row


def event(label, when="2026-12-24T18:00:00Z"):
    return {"event": "labeled", "label": {"name": label}, "created_at": when}


class WrapperRoutingTest(unittest.TestCase):
    def test_round_check_routes_before_the_report_path(self):
        with tempfile.TemporaryDirectory() as temp:
            isolate_codex(self, temp)
            home = Path(temp) / "fleet"
            home.mkdir()
            (home / "fleet-up.conf").write_text("FLEET_DECISION_ROUNDS=0\n",
                                                 encoding="utf-8")
            env = dict(os.environ, FLEET_HOME=str(home))
            result = subprocess.run([SUBJECT, "--round-check"], env=env, text=True,
                                    capture_output=True, check=False)
        self.assertEqual(result.returncode, 3)
        self.assertTrue(result.stdout.startswith("skip: decision rounds are disabled"))


@unittest.skipIf(rounds is None, "decision-round module unavailable at the pre-fix control")
class DecisionRoundTest(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.codex_calls = isolate_codex(self, self.temp.name)
        self.home = Path(self.temp.name) / "fleet"
        (self.home / "state").mkdir(parents=True)
        (self.home / "state" / "host-profile").write_text("full\n", encoding="utf-8")
        (self.home / "fleet-up.conf").write_text(
            "FLEET_DECISION_ROUNDS=1\nFLEET_DESIGN_ANSWERER=0\n", encoding="utf-8")
        self.state = self.home / "state" / "state.json"
        self.state.write_text(json.dumps({
            "generated_at": "2026-12-24T19:59:00Z", "repos": {"engine": {}},
        }), encoding="utf-8")
        self.issues = Path(self.temp.name) / "issues.json"
        self.prs = Path(self.temp.name) / "prs.json"
        self.events = Path(self.temp.name) / "events.json"
        self.survey = Path(self.temp.name) / "survey.json"
        self.write_fixture([], [], {}, {})

    def tearDown(self):
        started = self.codex_calls.exists()
        self.temp.cleanup()
        self.assertFalse(started, "a case started the codex CLI")

    def write_fixture(self, issues, prs, events, survey_repo):
        self.issues.write_text(json.dumps(issues), encoding="utf-8")
        self.prs.write_text(json.dumps(prs), encoding="utf-8")
        self.events.write_text(json.dumps({str(key): value for key, value in events.items()}),
                               encoding="utf-8")
        base = {"queue": {"ghost": []}, "parks": [], "approval_gap": [],
                "dependents": {}}
        base.update(survey_repo)
        self.survey.write_text(json.dumps({"repos": {"engine": base}}), encoding="utf-8")

    def invoke(self, *extra, use_survey=True):
        argv = ["--round-check", "--fleet-home", str(self.home), "--now", NOW,
                "--state", str(self.state), "--issues", f"engine={self.issues}",
                "--prs", f"engine={self.prs}", "--events", f"engine={self.events}"]
        if use_survey:
            argv += ["--survey", str(self.survey)]
        argv += list(extra)
        output = io.StringIO()
        with contextlib.redirect_stdout(output), contextlib.redirect_stderr(output):
            try:
                status = rounds.main(argv)
            except SystemExit as exc:
                status = exc.code
        return status, output.getvalue().strip()

    def test_four_waiting_decisions_open_and_json_is_one_line(self):
        rows = [issue(number, "fleet:needs-human") for number in range(1, 5)]
        events = {number: [event("fleet:needs-human")] for number in range(1, 5)}
        self.write_fixture(rows, [], events, {})
        status, output = self.invoke("--json")
        payload = json.loads(output)
        self.assertEqual(status, 0)
        self.assertEqual(payload["verdict"], "open")
        self.assertEqual(payload["count"], 4)
        self.assertNotIn("\n", output)

    def test_three_recent_decisions_skip(self):
        rows = [issue(number, "fleet:needs-human") for number in range(1, 4)]
        events = {number: [event("fleet:needs-human")] for number in range(1, 4)}
        self.write_fixture(rows, [], events, {})
        status, output = self.invoke()
        self.assertEqual(status, 3)
        self.assertTrue(output.startswith("skip: 3 recent owner decisions"))

    def test_one_old_decision_opens(self):
        self.write_fixture([issue(1, "fleet:needs-human")], [], {
            1: [event("fleet:needs-human", "2026-12-24T13:59:59Z")],
        }, {})
        status, output = self.invoke()
        self.assertEqual(status, 0)
        self.assertIn("over 6h", output)

    def test_one_decision_gating_five_opens(self):
        dependents = [{"kind": "issue", "number": value} for value in range(10, 15)]
        self.write_fixture([issue(1, "fleet:needs-human")], [], {
            1: [event("fleet:needs-human")],
        }, {"dependents": {"issue:1": dependents}})
        status, output = self.invoke()
        self.assertEqual(status, 0)
        self.assertIn("gates 5", output)

    def test_pr_closing_issue_inherits_five_real_survey_dependents(self):
        rows = [issue(10)] + [issue(number, body="**Blocked by:** #10")
                              for number in range(11, 16)]
        pull = pr(20, "fleet:needs-human", body="Closes #10")
        self.write_fixture(rows, [pull], {20: [event("fleet:needs-human")]}, {})
        status, output = self.invoke(use_survey=False)
        self.assertEqual(status, 0)
        self.assertIn("gates 5", output)

    def test_early_checks_skip_without_reading_the_listings(self):
        cases = [
            ("profile", "satellite\n", None, "host profile"),
            ("profile", "", None, "host profile is absent"),
            ("conf", None, "FLEET_DECISION_ROUNDS=0\n", "disabled"),
            ("time", None, None, "quiet hours"),
        ]
        self.issues.unlink()
        for kind, profile, conf, expected in cases:
            if profile is not None:
                (self.home / "state" / "host-profile").write_text(profile, encoding="utf-8")
            else:
                (self.home / "state" / "host-profile").write_text("full\n", encoding="utf-8")
            if conf is not None:
                (self.home / "fleet-up.conf").write_text(conf, encoding="utf-8")
            else:
                (self.home / "fleet-up.conf").write_text("FLEET_DECISION_ROUNDS=1\n",
                                                           encoding="utf-8")
            old_now = NOW
            if kind == "time":
                argv_now = "2026-12-24T22:00:00-08:00"
            else:
                argv_now = old_now
            argv = ["--round-check", "--fleet-home", str(self.home), "--now", argv_now,
                    "--state", str(self.state), "--issues", f"engine={self.issues}",
                    "--prs", f"engine={self.prs}"]
            out = io.StringIO()
            with contextlib.redirect_stdout(out):
                status = rounds.main(argv)
            self.assertEqual(status, 3)
            self.assertIn(expected, out.getvalue())

    def test_setting_unset_and_profile_file_absent_skip_before_listings(self):
        self.issues.unlink()
        (self.home / "fleet-up.conf").write_text("FLEET_DESIGN_ANSWERER=0\n",
                                                   encoding="utf-8")
        status, output = self.invoke()
        self.assertEqual(status, 3)
        self.assertIn("disabled", output)
        (self.home / "fleet-up.conf").write_text("FLEET_DECISION_ROUNDS=1\n",
                                                   encoding="utf-8")
        (self.home / "state" / "host-profile").unlink()
        status, output = self.invoke()
        self.assertEqual(status, 3)
        self.assertIn("host profile is absent", output)

    def test_interval_names_next_open_time(self):
        rounds.write_atomic(self.home / "state" / "decision-round.json", {
            "opened_at": "2026-12-24T18:00:00Z", "carried_items": [],
        })
        status, output = self.invoke()
        self.assertEqual(status, 3)
        self.assertIn("2026-12-24T21:00:00Z", output)

    def test_quiet_hour_boundaries(self):
        args = {"FLEET_DECISION_ROUNDS": "1"}
        state = {}
        profile = self.home / "state" / "host-profile"
        self.assertIsNotNone(rounds._early_verdict(
            args, profile, state, rounds.parse_time("2026-12-24T07:59:00-08:00")))
        self.assertIsNone(rounds._early_verdict(
            args, profile, state, rounds.parse_time("2026-12-24T08:00:00-08:00")))
        self.assertIsNone(rounds._early_verdict(
            args, profile, state, rounds.parse_time("2026-12-24T21:59:00-08:00")))
        self.assertIsNotNone(rounds._early_verdict(
            args, profile, state, rounds.parse_time("2026-12-24T22:00:00-08:00")))

    def test_stale_cache_and_incomplete_repo_fixture_fail_closed(self):
        self.state.write_text(json.dumps({
            "generated_at": "2026-12-24T00:00:00Z", "repos": {"engine": {}},
        }), encoding="utf-8")
        status, output = self.invoke()
        self.assertEqual((status, output.split(":", 1)[0]), (2, "could not read"))
        self.state.write_text(json.dumps({
            "generated_at": "2026-12-24T19:59:00Z", "repos": {"engine": {}, "game": {}},
        }), encoding="utf-8")
        argv = ["--round-check", "--fleet-home", str(self.home), "--now", NOW,
                "--state", str(self.state), "--issues", f"engine={self.issues}",
                "--prs", f"engine={self.prs}", "--issues", f"game={self.issues}"]
        out = io.StringIO()
        with contextlib.redirect_stdout(out):
            status = rounds.main(argv)
        self.assertEqual(status, 2)
        self.assertIn("missing PR listing for game", out.getvalue())

    def test_one_repository_fetch_failure_fails_even_if_other_meets_threshold(self):
        self.state.write_text(json.dumps({
            "generated_at": "2026-12-24T19:59:00Z",
            "repos": {"engine": {}, "game": {}},
        }), encoding="utf-8")
        engine_issues = [issue(number, "fleet:needs-human") for number in range(1, 5)]

        def read_listing(args):
            slug = args[args.index("--repo") + 1]
            if slug == rounds.REPO_SLUGS["game"]:
                raise rounds.ReadFailure("game listing failed")
            return engine_issues if args[0:2] == ["issue", "list"] else []

        argv = ["--round-check", "--fleet-home", str(self.home), "--now", NOW,
                "--state", str(self.state), "--survey", str(self.survey)]
        out = io.StringIO()
        with mock.patch.object(rounds, "_run_json", side_effect=read_listing), \
                mock.patch.object(rounds, "_trusted_listing", side_effect=lambda rows, _: rows), \
                contextlib.redirect_stdout(out):
            status = rounds.main(argv)
        self.assertEqual(status, 2)
        self.assertIn("game listing failed", out.getvalue())

    def test_counting_deduplicates_labels_and_names_exclusions(self):
        rows = [issue(1, "fleet:needs-human", "fleet:triage-recommend"),
                issue(2, "fleet:needs-human")]
        rows += [issue(3, "fleet:coding-improvement")]
        rows += [issue(number) for number in range(4, 9)]
        prs = [pr(number, "fleet:approved") for number in range(100, 119)]
        prs += [pr(200, "fleet:gated"), pr(201, "fleet:state-drift"),
                pr(202, "fleet:needs-perf-capture"), pr(203, "fleet:master-red"),
                pr(204, "fleet:needs-human"), pr(205, isCrossRepository=True)]
        events = {1: [event("fleet:needs-human"), event("fleet:triage-recommend")]}
        self.write_fixture(rows, prs, events, {
            "queue": {"ghost": [{"id": "#2"}]},
            "parks": [{"pr": 204, "verdict": "lifted: blocker closed"}],
            "untriaged": [4],
        })
        status, output = self.invoke("--json")
        payload = json.loads(output)
        self.assertEqual(status, 3)
        self.assertEqual(payload["count"], 1)
        self.assertEqual(payload["excluded"]["approved pull requests"], 19)
        for name in ("approved pull requests", "gated self-config", "state drift",
                     "ghosts", "lapsed parks", "owed captures", "red-master incidents",
                     "outside pull requests", "backlog cues"):
            self.assertIn(name, payload["reason"])

    def test_approved_umbrella_child_is_not_an_approval_gap_decision(self):
        rows = [issue(10, body="**Part of epic:** #20"),
                issue(20, "fleet:epic", "human:approved")]
        self.write_fixture(rows, [], {}, {
            "approval_gap": [{"issue": 10, "title": "child", "epic": 20}],
        })
        status, output = self.invoke("--json")
        self.assertEqual(status, 3)
        self.assertEqual(json.loads(output)["count"], 0)

    def test_early_skip_keeps_previous_counts_in_the_check_snapshot(self):
        path = self.home / "state" / "decision-round-check.json"
        rounds.write_atomic(path, {"count": 9, "largest_gate": 7, "items": [{"old": True}]})
        (self.home / "fleet-up.conf").write_text("FLEET_DECISION_ROUNDS=0\n",
                                                 encoding="utf-8")
        status, _ = self.invoke()
        snapshot = rounds.read_json(path, {})
        self.assertEqual(status, 3)
        self.assertEqual((snapshot["count"], snapshot["largest_gate"], snapshot["items"]),
                         (9, 7, [{"old": True}]))

    def test_design_block_counts_only_when_answerer_is_off(self):
        self.write_fixture([], [pr(1, "fleet:design-blocked")], {
            1: [event("fleet:design-blocked")],
        }, {})
        status, output = self.invoke("--json")
        self.assertEqual(json.loads(output)["count"], 1)
        self.assertEqual(status, 3)
        (self.home / "fleet-up.conf").write_text(
            "FLEET_DECISION_ROUNDS=1\nFLEET_DESIGN_ANSWERER=1\n", encoding="utf-8")
        status, output = self.invoke("--json")
        self.assertEqual(json.loads(output)["count"], 0)

    def test_answered_item_waits_for_a_new_label_event(self):
        self.write_fixture([issue(1, "fleet:needs-human")], [], {
            1: [event("fleet:needs-human")],
        }, {})
        ledger = self.home / "decisions" / "ledger.jsonl"
        ledger.parent.mkdir(parents=True)
        ledger.write_text(json.dumps({
            "outcome": "answered", "item": {"repo": "engine", "kind": "issue",
                                               "number": 1,
                                               "label_event_at": "2026-12-24T18:00:00Z"},
        }) + "\n", encoding="utf-8")
        _, output = self.invoke("--json")
        self.assertEqual(json.loads(output)["count"], 0)
        self.write_fixture([issue(1, "fleet:needs-human")], [], {
            1: [event("fleet:needs-human", "2026-12-24T19:00:00Z")],
        }, {})
        _, output = self.invoke("--json")
        self.assertEqual(json.loads(output)["count"], 1)

    def test_feedback_proposals_use_status_age_and_answered_state(self):
        feedback = self.home / "feedback"
        feedback.mkdir()
        rows = [
            {"id": "waiting", "source_pass": "weekly", "outcome": "propose",
             "status": "proposed", "proposed_at": "2026-12-24T13:00:00Z"},
            {"id": "applied", "source_pass": "weekly", "outcome": "propose",
             "status": "applied", "proposed_at": "2026-12-24T13:00:00Z"},
            {"id": "closed", "source_pass": "weekly", "outcome": "propose",
             "status": "closed", "proposed_at": "2026-12-24T13:00:00Z"},
            {"id": "dropped", "source_pass": "weekly", "outcome": "propose",
             "status": "dropped", "proposed_at": "2026-12-24T13:00:00Z"},
        ]
        (feedback / ".fix-log.jsonl").write_text(
            "".join(json.dumps(row) + "\n" for row in rows), encoding="utf-8")
        status, output = self.invoke("--json")
        payload = json.loads(output)
        self.assertEqual(status, 0)
        self.assertEqual(payload["count"], 1)
        self.assertEqual(payload["items"][0]["waiting_since"], "2026-12-24T13:00:00Z")
        ledger = self.home / "decisions" / "ledger.jsonl"
        ledger.parent.mkdir()
        ledger.write_text(json.dumps({
            "outcome": "answered",
            "item": {"repo": "host", "kind": "proposal", "proposal_id": "waiting",
                     "label_event_at": "2026-12-24T13:00:00Z"},
        }) + "\n", encoding="utf-8")
        status, output = self.invoke("--json")
        self.assertEqual(status, 3)
        self.assertEqual(json.loads(output)["count"], 0)

    def test_check_does_not_touch_digest_or_seen_markers(self):
        markers = [self.home / "digest" / "automerge-cursor",
                   self.home / "digest" / "last-hash",
                   self.home / "triage" / ".decisions-seen",
                   self.home / "reconcile" / ".decisions-seen",
                   self.home / "feedback" / ".weekly-filed-seen"]
        before = {}
        for path in markers:
            path.parent.mkdir(parents=True, exist_ok=True)
            payload = b"0\n" if path.name == "automerge-cursor" else b"{}\n"
            path.write_bytes(payload)
            before[path] = path.read_bytes()
        stub_dir = Path(self.temp.name) / "bin"
        stub_dir.mkdir()
        gh = stub_dir / "gh"
        gh.write_text("""#!/usr/bin/env python3
import json
import sys

args = sys.argv[1:]
if args[:2] in (["pr", "list"], ["issue", "list"]):
    print(json.dumps([]))
    raise SystemExit(0)
print(f"gh stub: unexpected invocation: {' '.join(args)}", file=sys.stderr)
raise SystemExit(64)
""", encoding="utf-8")
        gh.chmod(0o755)
        triage_log = self.home / "triage" / "log.jsonl"
        triage_log.write_text(json.dumps({
            "repo": "jakildev/IrredenEngine", "issue": 99,
            "labels": ["fleet:agent-approved", "fleet:sonnet"],
            "ts": "2026-12-24T18:00:00Z", "mode": "stamp", "class": "rebless",
        }) + "\n", encoding="utf-8")
        closed_log = self.home / "reconcile" / "closed-delivered.jsonl"
        closed_log.write_text(json.dumps({
            "repo": "jakildev/IrredenEngine", "issue": 98, "title": "delivered",
            "pr": 97, "ts": "2026-12-24T18:00:00Z", "reason": "shipped",
            "residuals": [], "commented": True,
        }) + "\n", encoding="utf-8")
        env = dict(os.environ, FLEET_HOME=str(self.home),
                   PATH=f"{stub_dir}{os.pathsep}{os.environ.get('PATH', '')}")
        (self.home / "fleet-up.conf").write_text("FLEET_DECISION_ROUNDS=1\n",
                                                   encoding="utf-8")
        result = subprocess.run([shutil.which("bash") or "bash", SUBJECT, "--round-check",
                                 "--now", NOW], env=env, text=True,
                                capture_output=True, check=False)
        self.assertEqual(result.returncode, 3)
        self.assertIn("recent owner decisions wait", result.stdout)
        self.assertEqual({path: path.read_bytes() for path in markers}, before)
        result = subprocess.run([shutil.which("bash") or "bash", SUBJECT,
                                 "--repo", "engine"], env=env, text=True,
                                capture_output=True, check=False)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("## Agent-approved since last digest", result.stdout)
        self.assertIn("## Auto-closed as delivered since last digest", result.stdout)
        self.assertNotEqual({path: path.read_bytes() for path in markers}, before,
                            "the report-path mutation must consume seen markers")

    def record(self, item, outcome="answered"):
        path = Path(self.temp.name) / "record.json"
        path.write_text(json.dumps({
            "asked_at": "2026-12-24T20:00:00Z", "item": item, "options": ["yes", "no"],
            "recommendation": "yes", "outcome": outcome, "answer": "yes",
            "seconds_to_answer": 5, "write": "commented", "model": "gpt-new-sol",
        }), encoding="utf-8")
        args = rounds.parser().parse_args([
            "--round-record", "--fleet-home", str(self.home), "--now", NOW,
            "--record-file", str(path),
        ])
        with contextlib.redirect_stdout(io.StringIO()), \
                contextlib.redirect_stderr(io.StringIO()):
            return rounds.record_round(args)

    def test_bad_stored_times_do_not_change_the_check(self):
        self.write_fixture([issue(1, "fleet:needs-human")], [], {
            1: [event("fleet:needs-human")],
        }, {})
        item = {"repo": "engine", "kind": "issue", "number": 1}
        control = self.invoke()
        self.assertEqual(control[0], 3, control[1])
        state_path = self.home / "state" / "decision-round.json"
        ledger_path = self.home / "decisions" / "ledger.jsonl"
        fix_log = self.home / "feedback" / ".fix-log.jsonl"
        cases = {
            "opened_at": (state_path, {"opened_at": "garbage"}),
            "carried waiting_since": (state_path, {"carried_items": [
                {**item, "waiting_since": "garbage"}]}),
            "carried without waiting_since": (state_path, {"carried_items": [item]}),
            "ledger label_event_at": (ledger_path, {
                "outcome": "answered", "item": {**item, "label_event_at": "yesterday"}}),
            "proposal proposed_at": (fix_log, {
                "id": "p", "source_pass": "weekly", "outcome": "propose",
                "status": "proposed", "proposed_at": "yesterday"}),
        }
        for name, (path, value) in cases.items():
            with self.subTest(name):
                path.parent.mkdir(parents=True, exist_ok=True)
                path.write_text(json.dumps(value) + "\n", encoding="utf-8")
                try:
                    self.assertEqual(self.invoke(), control)
                finally:
                    path.unlink()

    def test_bad_ledger_time_keeps_an_earlier_answer(self):
        self.write_fixture([issue(1, "fleet:needs-human")], [], {
            1: [event("fleet:needs-human")],
        }, {})
        item = {"repo": "engine", "kind": "issue", "number": 1}
        ledger = self.home / "decisions" / "ledger.jsonl"
        ledger.parent.mkdir(parents=True)
        ledger.write_text("".join(json.dumps(
            {"outcome": "answered", "item": {**item, "label_event_at": when}}) + "\n"
            for when in ("2026-12-24T18:00:00Z", "yesterday")), encoding="utf-8")
        status, output = self.invoke("--json")
        self.assertEqual(status, 3, output)
        self.assertEqual(json.loads(output)["count"], 0)

    def test_record_checks_the_item_before_writing(self):
        good = {"repo": "engine", "kind": "issue", "number": 1,
                "label_event_at": "2026-12-24T18:00:00Z"}
        refused = {
            "empty": {},
            "not an object": "engine:issue:1",
            "no identity": {key: value for key, value in good.items() if key != "number"},
            "no label_event_at": {key: value for key, value in good.items()
                                  if key != "label_event_at"},
            "bad label_event_at": {**good, "label_event_at": "yesterday"},
        }
        ledger = self.home / "decisions" / "ledger.jsonl"
        for name, item in refused.items():
            with self.subTest(name):
                self.assertEqual(self.record(item), 2)
                self.assertFalse(ledger.exists())
        self.assertEqual(self.record(good), 0)
        self.assertEqual(len(ledger.read_text().splitlines()), 1)
        self.assertEqual(self.record({"repo": "host", "kind": "codex-model",
                                      "identity": "opus:gpt-new-sol"}), 0)
        self.assertEqual(len(ledger.read_text().splitlines()), 2)

    def test_unanswered_item_keeps_its_waiting_time(self):
        item = {"repo": "engine", "kind": "issue", "number": 1,
                "waiting_since": "2026-09-30T00:00:00Z",
                "label_event_at": "2026-09-30T00:00:00Z"}
        rounds.write_atomic(self.home / "state" / "decision-round.json",
                            {"opened_at": "2026-12-24T10:00:00Z", "carried_items": [item]})
        self.assertEqual(self.record(item, "unanswered"), 0)
        self.write_fixture([issue(1, "fleet:needs-human")], [], {
            1: [event("fleet:needs-human")],
        }, {})
        _, output = self.invoke("--json")
        self.assertEqual(json.loads(output)["items"][0]["waiting_since"],
                         "2026-09-30T00:00:00Z")

    def test_counted_at_keeps_the_last_full_count(self):
        self.invoke()
        path = self.home / "state" / "decision-round-check.json"
        self.assertEqual(rounds.read_json(path, {})["counted_at"], "2026-12-24T20:00:00Z")
        (self.home / "fleet-up.conf").write_text("FLEET_DECISION_ROUNDS=0\n",
                                                 encoding="utf-8")
        self.invoke("--now", "2026-12-24T14:00:00-08:00")
        snapshot = rounds.read_json(path, {})
        self.assertEqual((snapshot["checked_at"], snapshot["counted_at"]),
                         ("2026-12-24T22:00:00Z", "2026-12-24T20:00:00Z"))

    def test_round_state_missing_or_damaged_means_no_previous_round(self):
        state_path = self.home / "state" / "decision-round.json"
        self.assertEqual(rounds.read_json(state_path, {}), {})
        state_path.write_text("{", encoding="utf-8")
        self.assertEqual(rounds.read_json(state_path, {}), {})
        state = {"opened_at": "2026-12-24T20:00:00Z", "carried_items": []}
        rounds.write_atomic(state_path, state)
        self.assertEqual(rounds.read_json(state_path, {}), state)

    def test_open_and_record_persist_one_ledger_line_per_item(self):
        items = [{"repo": "engine", "kind": "issue", "number": number,
                  "label_event_at": "2026-12-24T18:00:00Z"} for number in (1, 2)]
        rounds.write_atomic(self.home / "state" / "decision-round-check.json",
                            {"verdict": "open", "items": items})
        bash = shutil.which("bash") or "bash"
        opened = subprocess.run([
            bash, SUBJECT, "--round-open", "--fleet-home", str(self.home), "--now", NOW,
        ], text=True, capture_output=True, check=False)
        self.assertEqual(opened.returncode, 0, opened.stderr)
        checked = subprocess.run([
            bash, SUBJECT, "--round-check", "--fleet-home", str(self.home), "--now", NOW,
            "--state", str(self.state), "--issues", f"engine={self.issues}",
            "--prs", f"engine={self.prs}", "--events", f"engine={self.events}",
            "--survey", str(self.survey),
        ], text=True, capture_output=True, check=False)
        self.assertEqual(checked.returncode, 3, checked.stderr)
        self.assertIn("next round may open", checked.stdout)
        self.assertEqual(len(rounds.read_json(
            self.home / "state" / "decision-round.json", {})["carried_items"]), 2)
        for number, outcome in ((1, "answered"), (2, "skipped")):
            record = {"asked_at": "2026-12-24T20:00:00Z", "item": items[number - 1],
                      "options": ["yes", "no"], "recommendation": "yes",
                      "outcome": outcome, "answer": "yes" if number == 1 else "",
                      "seconds_to_answer": 5, "write": "commented"}
            path = Path(self.temp.name) / f"record-{number}.json"
            path.write_text(json.dumps(record), encoding="utf-8")
            args = rounds.parser().parse_args([
                "--round-record", "--fleet-home", str(self.home), "--record-file", str(path)])
            self.assertEqual(rounds.record_round(args), 0)
        lines = (self.home / "decisions" / "ledger.jsonl").read_text().splitlines()
        self.assertEqual([json.loads(line)["outcome"] for line in lines],
                         ["answered", "skipped"])
        self.assertEqual(rounds.read_json(
            self.home / "state" / "decision-round.json", {})["carried_items"], [])

    def test_codex_model_identities_do_not_merge_and_one_answer_leaves_the_other(self):
        findings = [{
            "class": cls, "model": f"gpt-old-{cls}", "source": "CODEX_MODELS",
            "best_model": f"gpt-new-{cls}", "reason": "outranked",
            "identity": f"{cls}:gpt-new-{cls}", "first_seen": "2026-12-24T10:00:00Z",
            "host": "mac", "version": "codex-cli 1",
        } for cls in ("opus", "sonnet")]
        listings = {"engine": {"issues": [], "prs": []}}
        survey = {"repos": {"engine": {"dependents": {}}}}
        with mock.patch.object(rounds.fleet_codex_models, "check",
                               return_value={"findings": findings, "cue": None}):
            items, _ = rounds.collect_items(
                listings, survey, {}, self.home, lambda _repo, _number: [])
        self.assertEqual({rounds.item_key(item) for item in items}, {
            "host:codex-model:opus:gpt-new-opus",
            "host:codex-model:sonnet:gpt-new-sonnet",
        })

        ledger = self.home / "decisions" / "ledger.jsonl"
        ledger.parent.mkdir(parents=True)
        ledger.write_text(json.dumps({
            "outcome": "answered", "model": "gpt-new-opus",
            "item": {**items[0], "label_event_at": "2026-12-24T10:00:00Z"},
        }) + "\n", encoding="utf-8")
        with mock.patch.object(rounds.fleet_codex_models, "check",
                               return_value={"findings": findings, "cue": None}):
            remaining, _ = rounds.collect_items(
                listings, survey, {}, self.home, lambda _repo, _number: [])
        self.assertEqual([item["class"] for item in remaining], ["sonnet"])

    def test_old_codex_model_finding_opens_a_round_by_itself(self):
        finding = {
            "class": "opus", "model": "gpt-old-sol", "source": "CODEX_MODELS",
            "best_model": "gpt-new-sol", "reason": "outranked",
            "identity": "opus:gpt-new-sol", "first_seen": "2026-12-24T10:00:00Z",
            "host": "mac", "version": "codex-cli 1",
        }
        with mock.patch.object(rounds.fleet_codex_models, "check",
                               return_value={"findings": [finding], "cue": None}):
            status, output = self.invoke("--json")
        self.assertEqual(status, 0, output)
        snapshot = json.loads(output)
        self.assertEqual((snapshot["verdict"], snapshot["count"]), ("open", 1))
        self.assertEqual(snapshot["items"][0]["identity"], "opus:gpt-new-sol")

    def test_codex_model_record_requires_identity_and_one_valid_answer_field(self):
        base = {
            "asked_at": "2026-12-24T20:00:00Z",
            "item": {"repo": "host", "kind": "codex-model",
                     "identity": "opus:gpt-new-sol"},
            "options": ["change", "keep"], "recommendation": "change",
            "outcome": "answered", "answer": "change", "seconds_to_answer": 5,
            "write": "PR",
        }
        invalid = [
            {**base},
            {**base, "model": "gpt-new-sol", "keep_until": "2026-12-30"},
            {**base, "keep_until": "2026-12-24"},
            {**base, "item": {"repo": "host", "kind": "codex-model"},
             "model": "gpt-new-sol"},
        ]
        ledger = self.home / "decisions" / "ledger.jsonl"
        for index, record in enumerate(invalid):
            path = Path(self.temp.name) / f"invalid-{index}.json"
            path.write_text(json.dumps(record), encoding="utf-8")
            args = rounds.parser().parse_args([
                "--round-record", "--fleet-home", str(self.home), "--now", NOW,
                "--record-file", str(path),
            ])
            self.assertEqual(rounds.record_round(args), 2)
            self.assertFalse(ledger.exists())

        evening = "2026-12-24T18:00:00-08:00"  # already 2026-12-25 in UTC
        path = Path(self.temp.name) / "lapsed-in-utc.json"
        path.write_text(json.dumps({**base, "keep_until": "2026-12-25"}), encoding="utf-8")
        args = rounds.parser().parse_args([
            "--round-record", "--fleet-home", str(self.home), "--now", evening,
            "--record-file", str(path),
        ])
        output = io.StringIO()
        with contextlib.redirect_stderr(output):
            self.assertEqual(rounds.record_round(args), 2)
        self.assertFalse(ledger.exists())
        self.assertIn("exactly one of model or keep_until", output.getvalue())
        self.assertIn("after 2026-12-25 (today, UTC)", output.getvalue())

        valid = {**base, "model": "gpt-new-sol"}
        path = Path(self.temp.name) / "valid.json"
        path.write_text(json.dumps(valid), encoding="utf-8")
        args = rounds.parser().parse_args([
            "--round-record", "--fleet-home", str(self.home), "--now", NOW,
            "--record-file", str(path),
        ])
        self.assertEqual(rounds.record_round(args), 0)
        self.assertEqual(json.loads(ledger.read_text())["model"], "gpt-new-sol")

        valid_keep = {**base, "keep_until": "2026-12-30"}
        path = Path(self.temp.name) / "valid-keep.json"
        path.write_text(json.dumps(valid_keep), encoding="utf-8")
        args = rounds.parser().parse_args([
            "--round-record", "--fleet-home", str(self.home), "--now", NOW,
            "--record-file", str(path),
        ])
        self.assertEqual(rounds.record_round(args), 0)
        records = [json.loads(line) for line in ledger.read_text().splitlines()]
        self.assertEqual(records[-1]["keep_until"], "2026-12-30")


if __name__ == "__main__":
    unittest.main()
