#!/usr/bin/env python3
"""Tests for explicit decline markers and the default temporary lifetime."""

import hashlib
import json
import os
import random
import sys
import tempfile
import time
import unittest
from pathlib import Path
from unittest.mock import patch

SCRIPT_DIR = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(SCRIPT_DIR))

import fleet_decline  # noqa: E402
import fleet_runtime  # noqa: E402
import fleet_task_class  # noqa: E402
import fleet_trust  # noqa: E402


class DeclineMetadataTests(unittest.TestCase):
    def setUp(self):
        self.tempdir = tempfile.TemporaryDirectory()
        self.state_dir = Path(self.tempdir.name)
        (self.state_dir / "declined").mkdir()
        self.previous_state_dir = os.environ.get("FLEET_STATE_DIR")
        os.environ["FLEET_STATE_DIR"] = str(self.state_dir)
        self.record = {
            "number": 42,
            "repo": "engine",
            "updatedAt": "2026-11-18T00:00:00Z",
        }

    def tearDown(self):
        if self.previous_state_dir is None:
            os.environ.pop("FLEET_STATE_DIR", None)
        else:
            os.environ["FLEET_STATE_DIR"] = self.previous_state_dir
        self.tempdir.cleanup()

    def write_decline(self, detail, age_seconds, runtime=None):
        path = self.state_dir / "declined" / "task-engine-42"
        text = f"{self.record['updatedAt']}\n{detail}\nworker\n"
        if runtime:
            text += f"runtime={runtime}\n"
        path.write_text(text, encoding="utf-8")
        modified = time.time() - age_seconds
        os.utime(path, (modified, modified))

    def metadata(self, record=None):
        return fleet_decline.metadata("task", record or self.record, "worker")

    def test_unmarked_default_expires_after_thirty_minutes(self):
        self.write_decline("declined this iteration: unfamiliar condition", 10 * 60)
        recent = self.metadata()
        self.assertIsNotNone(recent)
        self.assertTrue(recent["transient"])
        self.assertEqual(recent["class"], "temporary")

        self.write_decline("declined this iteration: unfamiliar condition", 31 * 60)
        self.assertIsNone(self.metadata())

    def test_markers_hold_for_seven_days_and_release_when_item_changes(self):
        cases = (
            ("[objection] acceptance contract is contradictory", "objection", None),
            ("[delivered-by #77] already shipped", "delivered", 77),
        )
        for detail, marker, delivered_pr in cases:
            with self.subTest(marker=marker, age="31 minutes"):
                self.write_decline(f"declined this iteration: {detail}", 31 * 60)
                metadata = self.metadata()
                self.assertFalse(metadata["transient"])
                self.assertEqual(metadata["marker"], marker)
                self.assertEqual(metadata["delivered_pr"], delivered_pr)
            with self.subTest(marker=marker, age="6 days"):
                self.write_decline(f"declined this iteration: {detail}", 6 * 24 * 3600)
                self.assertIsNotNone(self.metadata())
            with self.subTest(marker=marker, state="item changed"):
                changed = dict(self.record, updatedAt="2026-11-18T00:00:01Z")
                self.assertIsNone(self.metadata(changed))

    def test_device_handoff_survives_a_closed_gate_until_target_change_or_expiry(self):
        for reason in ("NO-DISPLAY", "No Metal device", "Failed to create Metal device."):
            self.assertTrue(fleet_decline.codex_device_decline(reason))
        for reason in ("[objection] NO-DISPLAY", "Metal shader compilation failed", "awake=0"):
            self.assertFalse(fleet_decline.codex_device_decline(reason))
        self.write_decline("NO-DISPLAY", 31 * 60, runtime="codex\ndevice=unavailable")
        self.assertEqual(self.metadata()["class"], "sandbox")
        self.assertIsNone(self.metadata(dict(self.record, updatedAt="2026-11-19T00:00:00Z")))
        self.write_decline("NO-DISPLAY", 8 * 86400, runtime="codex\ndevice=unavailable")
        self.assertIsNone(self.metadata())

    def test_device_decline_allows_same_provider_review_only_when_available(self):
        role = "sonnet-reviewer"
        row = dict(self.record, labels=["fleet:author-claude"], review_class="sonnet")
        env = {"FLEET_RUNTIMES": "claude,codex", "FLEET_CROSS_PROVIDER_REVIEW": "1"}
        path = self.state_dir / "declined" / "review-engine-42"
        path.write_text(f"{row['updatedAt']}\nNO-DISPLAY\n{role}\nruntime=codex\ndevice=unavailable\n")
        self.assertFalse(fleet_task_class._declined("review", row, role, env=env))
        args = ({"candidate_prs": [row]}, "review:engine:42", role, "sonnet", "sonnet", "high", env)
        assignment, reason = fleet_runtime.route_explained(
            *args, claude_gate="closed", review_claude_gate="open")
        self.assertEqual((assignment[0], reason), ("claude", "codex-device-unavailable"))
        with self.assertRaises(fleet_runtime.DeclinedRuntimeWithheld):
            fleet_runtime.route_explained(*args, review_claude_gate="closed")
        row["labels"].append("fleet:runtime-codex")
        self.assertTrue(fleet_task_class._declined("review", row, role, env=env))

    def test_incident_reasons_are_temporary(self):
        reasons = (
            "blocked: Codex quiet-window hook stalled every post-review operation",
            "IRShapeDebug against-control verifier stalled past its 60-second per-run bound",
            "macOS preflight passed, but exact base nine-yaw sweep produced no terminal outpu",
        )
        for reason in reasons:
            with self.subTest(reason=reason):
                self.write_decline(f"declined this iteration: {reason}", 10 * 60)
                self.assertTrue(self.metadata()["transient"])
                self.write_decline(f"declined this iteration: {reason}", 31 * 60)
                self.assertIsNone(self.metadata())

    def test_marked_sandbox_text_is_not_runtime_scoped(self):
        self.write_decline(
            "declined this iteration: [objection] sandbox policy contradicts the item",
            31 * 60,
            runtime="codex",
        )
        metadata = self.metadata()
        self.assertEqual(metadata["class"], "objection")
        self.assertEqual(metadata["reason"], "sandbox policy contradicts the item")


class IssueObjectionTests(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        state = Path(temp.name)
        env = patch.dict(os.environ, FLEET_STATE_DIR=temp.name)
        env.start()
        self.addCleanup(env.stop)
        self.cache = state / "issues/engine/42.json"
        self.cache.parent.mkdir(parents=True)
        self.memory = state / "declined/plan-engine-42"
        self.memory.parent.mkdir()
        # A fixed wire fixture also exercises readers predating the digest writer.
        snapshot = ["Title", "Body", ["fleet:queued"], [["a", "Plan"]]]
        digest = hashlib.sha256(json.dumps(snapshot).encode()).hexdigest()
        self.memory.write_text("2027-01-01T06:44:25Z\n[objection] blocked\nworker\n"
                               f"issue_digest={digest}\n", encoding="utf-8")
        self.row = dict(number=42, updatedAt="2027-01-01T06:45:08Z")

    def thread(self):
        issue = dict(self.row, title="Title", body="Body", labels=["fleet:queued"],
                     comments=[dict(id="a", body="Plan")])
        fleet_trust.mark_screened(issue)
        return issue

    def held(self, issue=None):
        if issue is not None:
            self.cache.write_text(json.dumps(issue), encoding="utf-8")
        return fleet_decline.metadata("plan", self.row, "worker") is not None

    def apply_event(self, issue, event):
        comments = issue["comments"]
        claim = "fleet:planning-mac-pool-3"
        if event == "claim":
            if claim not in issue["labels"]:
                issue["labels"].append(claim)
        elif event == "release":
            if claim in issue["labels"]:
                issue["labels"].remove(claim)
        elif event == "outside":
            comments.append(dict(withheld=True, body=fleet_trust.WITHHELD))
        elif event == "decline":
            comments.append(dict(id=f"d{len(comments)}",
                                 body="declined: worker/opus @mac-pool-3 [objection] blocked"))
        elif event == "answer":
            comments.append(dict(id="b", body="declined: this is a human reply"))
        elif event == "edit":
            comments[0]["body"] = "Revised plan"
        elif event == "delete":
            comments.pop(0)
        elif event == "routing":
            issue["labels"].append("human:approved")
        else:
            issue[event] += " edited"

    churn = ("claim", "release", "decline", "outside")
    changes = ("answer", "edit", "delete", "title", "body", "routing")

    def test_claim_and_release_leave_objection_in_force(self):
        issue = self.thread()
        for event in ("claim", "release"):
            self.apply_event(issue, event)
            self.assertTrue(self.held(issue), event)

    def test_other_hosts_and_outside_comments_leave_objection_in_force(self):
        for sequence in [("decline",), ("outside",), self.churn]:
            issue = self.thread()
            for event in sequence:
                self.apply_event(issue, event)
                self.assertTrue(self.held(issue), sequence)
        for marker in ("", "[wait-run 12] ", "[delivered-by #77] "):
            issue = self.thread()
            body = f"declined: worker/opus @linux-pool-2 {marker}busy"
            issue["comments"].append(dict(id="c", body=body))
            self.assertTrue(self.held(issue), marker)

    def test_answers_release_even_when_followed_by_fleet_activity(self):
        for change in self.changes:
            issue = self.thread()
            self.apply_event(issue, change)
            self.assertFalse(self.held(issue), change)
            for event in self.churn:
                self.apply_event(issue, event)
            self.assertFalse(self.held(issue), change)

    def test_random_schedules(self):
        rng = random.Random(7087)
        for case in range(400):
            issue = self.thread()
            events = rng.choices(self.churn, k=16)
            if case % 2:
                events.insert(rng.randrange(17), rng.choice(self.changes))
            for event in events:
                self.apply_event(issue, event)
            self.assertEqual(self.held(issue), case % 2 == 0, (case, events))

    def test_unavailable_thread_holds_until_refresh_or_expiry(self):
        self.assertTrue(self.held())
        self.cache.write_text("{", encoding="utf-8")
        self.assertTrue(self.held())
        issue = self.thread()
        issue["title"] = "Changed"
        self.assertTrue(self.held(dict(issue, _screened=None)))
        self.assertTrue(self.held(dict(issue, updatedAt="2027-01-01T06:45:07Z")))
        self.assertFalse(self.held(issue))
        expired = time.time() - 8 * 86400
        os.utime(self.memory, (expired, expired))
        self.assertFalse(self.held(self.thread()))

    def test_partial_digest_and_pr_objections_use_timestamp(self):
        record = self.memory.read_text(encoding="utf-8")
        self.memory.write_text(record[:-5], encoding="utf-8")
        self.assertFalse(self.held())
        self.memory.with_name("feedback-engine-42").write_text(record, encoding="utf-8")
        self.assertIsNone(fleet_decline.metadata("feedback", self.row, "worker"))


if __name__ == "__main__":
    unittest.main()
