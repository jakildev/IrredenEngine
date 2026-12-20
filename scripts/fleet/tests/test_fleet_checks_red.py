"""Table tests for R12's decisions: the cases that differ only in who posted a
comment, or in an approved head's labels, base or check states.

`test_fleet_claim_reconcile_checks_red.sh` runs one case of each kind through a
whole reconcile pass. These call `decide` and `post_evidence` with in-memory
readers, so a full combination table costs no subprocess.
"""

import json
import sys
import unittest
from pathlib import Path
from unittest import mock

ROOT = Path(__file__).parent.parent
sys.path.insert(0, str(ROOT))

import fleet_checks_red as subject  # noqa: E402

H1 = "1" * 40
H2 = "2" * 40
OWNER = "jakildev"
T_ENTRY = "2026-11-10T07:00:00Z"
T_LABELED = "2026-11-10T07:00:01Z"
T_APPROVED = "2026-11-10T08:00:00Z"
T_FAIL = "2026-11-10T12:06:46Z"
BUILD_RUN = ["linux-build", "https://x.invalid/actions/runs/701/job/1"]
NEVER_HANDED_OFF = "was never handed off"


def user(login):
    return {"user": {"login": login, "type": "User"}, "performed_via_github_app": None}


def app(login, owner):
    return {"user": {"login": login, "type": "Bot"},
            "performed_via_github_app": {"owner": {"login": owner}} if owner else None}


FLEET_AUTHORS = {
    "the owner": user(OWNER),
    "one host's App": app("fleet-mac[bot]", OWNER),
    "another host's App": app("fleet-desktop[bot]", OWNER),
}
OTHER_AUTHORS = {
    "another account": user("stranger"),
    "the Actions App": app("github-actions[bot]", "github"),
    "another account's App": app("other[bot]", "stranger"),
    "an App with no owner listed": app("other[bot]", ""),
    "another account posting through the owner's App": {
        **user("stranger"), "performed_via_github_app": {"owner": {"login": OWNER}}},
}


def check(name, workflow, conclusion, run_id, status="COMPLETED"):
    return {"__typename": "CheckRun", "name": name, "workflowName": workflow,
            "status": status, "conclusion": conclusion,
            "completedAt": T_FAIL if status == "COMPLETED" else None,
            "detailsUrl": f"https://x.invalid/actions/runs/{run_id}/job/1"}


RED = [check("linux-build", "Engine Tests", "FAILURE", 701)]
RUNNING = [check("linux-build", "Engine Tests", None, 701, "IN_PROGRESS")]


def ledger_entry(author, head=H1, route="author"):
    evidence = {"route": route, "head": head, "prior": None, "runs": [BUILD_RUN]}
    return {"created_at": T_ENTRY, "body": subject.evidence_body(evidence), **author}


def label_event(name, at):
    return {"event": "labeled", "created_at": at, "label": {"name": name}}


SENT_BACK = [label_event(subject.LABEL, T_LABELED), label_event(subject.APPROVED, T_APPROVED)]


def unread():
    raise AssertionError("the decision read more than it needs")


def decide(labels, rollup=None, head=H1, base="master", mergeable="MERGEABLE", comments=unread,
           events=unread, inherited=False):
    """`decide` for a head the scout's cache and the live read agree on, with
    every failure in a workflow that is red on master when `inherited`."""
    live = {"state": "OPEN", "headRefOid": head, "baseRefName": base, "mergeable": mergeable,
            "labels": [{"name": label} for label in labels],
            "statusCheckRollup": RED if rollup is None else rollup}
    record = {"headRefOid": head, "baseRefName": base}
    op, why, _sig, evidence = subject.decide(
        record, live,
        events if callable(events) else lambda: events,
        comments if callable(comments) else lambda: comments,
        lambda own: ("route", "", [[name, url] for name, _workflow, _at, url in own]),
        {"engine-tests.yml"} if inherited else set(), {"Engine Tests": "engine-tests.yml"},
        {"engine-tests.yml": 900} if inherited else {})
    return op, why, evidence


class Provenance(unittest.TestCase):
    """A marker counts only in a comment the fleet posted."""

    def test_a_labeled_head_is_routed_only_by_the_fleets_entry(self):
        labels = [subject.APPROVED, subject.LABEL]
        for authors, expected, reason in ((FLEET_AUTHORS, None, "already routed once"),
                                          (OTHER_AUTHORS, "remove", NEVER_HANDED_OFF)):
            for name, author in authors.items():
                with self.subTest(author=name):
                    op, why, _ = decide(labels, comments=[ledger_entry(author)])
                    self.assertEqual(op, expected)
                    self.assertIn(reason, why)

    def test_only_the_fleets_earlier_round_sends_a_later_head_to_a_human(self):
        for authors, route in ((FLEET_AUTHORS, "human"), (OTHER_AUTHORS, "author")):
            for name, author in authors.items():
                with self.subTest(author=name):
                    op, _, evidence = decide([subject.APPROVED], head=H2, events=SENT_BACK,
                                             comments=[ledger_entry(author)])
                    self.assertEqual((op, evidence["route"]), ("route", route))

    def test_a_copied_evidence_comment_does_not_replace_the_fleets(self):
        evidence = {"route": "author", "head": H1, "prior": None, "runs": [BUILD_RUN]}
        for authors, posts in ((FLEET_AUTHORS, 0), (OTHER_AUTHORS, 1)):
            for name, author in authors.items():
                copy = ledger_entry(author)
                with self.subTest(author=name), \
                        mock.patch.object(subject, "read_comments", return_value=[copy]), \
                        mock.patch.object(subject.fleet_master_ci, "post_public_comment") as post:
                    self.assertEqual(subject.post_evidence(
                        subject.ENGINE_SLUG, 5101, json.dumps(evidence)), 0)
                    self.assertEqual([call.args[1] for call in post.call_args_list],
                                     [copy["body"]] * posts)

    def test_a_copied_inherited_report_does_not_suppress_the_fleets(self):
        marker = subject.inherited_marker({"head": H1, "inherited": [["", "", 900, ""]]})
        for authors, expected in ((FLEET_AUTHORS, None), (OTHER_AUTHORS, "comment")):
            for name, author in authors.items():
                with self.subTest(author=name):
                    op, _, _ = decide([], inherited=True, comments=[{"body": marker, **author}])
                    self.assertEqual(op, expected)

    def test_a_quoted_marker_is_not_an_entry(self):
        entry = ledger_entry(FLEET_AUTHORS["the owner"])
        entry["body"] = "> " + entry["body"]
        op, _, evidence = decide([subject.APPROVED], comments=[entry], events=SENT_BACK)
        self.assertEqual((op, evidence["route"]), ("route", "author"))


class RoutedHead(unittest.TestCase):
    """The label of a head that was already handed off."""

    def test_the_label_stays_in_every_lane_while_the_head_is_red(self):
        for lane in (subject.AUTHOR_LABEL, subject.HUMAN_LABEL, "human:re-review"):
            with self.subTest(lane=lane):
                op, why, _ = decide([lane, subject.LABEL],
                                    comments=[ledger_entry(FLEET_AUTHORS["the owner"])])
                self.assertEqual((op, why), (None, ""))

    def test_neither_route_is_repeated_after_a_new_approval(self):
        for route in ("author", "human"):
            with self.subTest(route=route):
                entry = ledger_entry(FLEET_AUTHORS["the owner"], route=route)
                op, why, _ = decide([subject.APPROVED, subject.LABEL], comments=[entry])
                self.assertIsNone(op)
                self.assertIn("already routed once", why)

    def test_the_label_comes_off_a_head_that_is_running_or_was_never_routed(self):
        op, why, _ = decide([subject.AUTHOR_LABEL, subject.LABEL], RUNNING)
        self.assertEqual(op, "remove")
        self.assertIn("has no failed check of its own", why)
        op, why, _ = decide(["human:re-review", subject.LABEL], comments=[])
        self.assertEqual(op, "remove")
        self.assertIn(NEVER_HANDED_OFF, why)


class Waiting(unittest.TestCase):
    """An approved red head that is not decided yet."""

    def assert_waits(self, labels, reason, **live):
        op, why, _ = decide(labels, comments=[], **live)
        self.assertIsNone(op)
        self.assertIn(reason, why)

    def test_control_the_bare_approved_head_is_routed(self):
        op, _, evidence = decide([subject.APPROVED], comments=[], events=SENT_BACK)
        self.assertEqual((op, evidence["route"]), ("route", "author"))

    def test_a_claim_waits(self):
        for claim in ("amending", "reviewing", "claim", "resolving"):
            with self.subTest(claim=claim):
                self.assert_waits([subject.APPROVED, f"fleet:{claim}-mac-pool-1"],
                                  "a claim label is held")

    def test_another_owner_label_waits(self):
        for label in ("human:needs-fix", "fleet:semantic-conflict", *sorted(subject.OWNED_LABELS)):
            with self.subTest(label=label):
                self.assert_waits([subject.APPROVED, label], "already gives it an owner")

    def test_an_unmergeable_head_waits(self):
        for mergeable in ("UNKNOWN", "CONFLICTING"):
            with self.subTest(mergeable=mergeable):
                self.assert_waits([subject.APPROVED], "not mergeable", mergeable=mergeable)

    def test_an_interrupted_review_is_not_a_candidate(self):
        record = {"number": 1, "labels": ["fleet:approved"], "checks": "red", "headRefOid": H1,
                  "baseRefName": "master"}
        self.assertIsNotNone(subject.cached_candidate(record))
        record["pending_fleet_review"] = {"head": H1}
        self.assertIsNone(subject.cached_candidate(record))

    def test_a_head_with_only_a_running_check_is_left_alone(self):
        unread_checks = {"labels": [subject.APPROVED], "checks": "unread"}
        self.assertIsNone(subject.cached_candidate(unread_checks))
        self.assertEqual(decide([subject.APPROVED], RUNNING), (None, "", None))

    def test_a_stack_child_keeps_whatever_labels_it_has(self):
        for labels in ([subject.APPROVED], [subject.APPROVED, subject.LABEL],
                       [subject.AUTHOR_LABEL, subject.LABEL]):
            with self.subTest(labels=labels):
                self.assert_waits(labels, "stacked on claude/parent", base="claude/parent")

    def test_only_failures_after_a_retarget_are_routed(self):
        for at, expected in (("2026-11-10T12:30:00Z", None), ("2026-11-10T11:00:00Z", "route")):
            with self.subTest(retargeted=at):
                op, _, _ = decide([subject.APPROVED], comments=[],
                                  events=[*SENT_BACK, {"event": "base_ref_changed",
                                                       "created_at": at}])
                self.assertEqual(op, expected)


if __name__ == "__main__":
    unittest.main()
