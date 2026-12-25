"""Table tests for R12's decisions: the cases that differ only in who posted a
comment, or in an approved head's labels, base or check states.

`test_fleet_claim_reconcile_checks_red.sh` runs one case of each kind through a
whole reconcile pass. These call `decide` and `post_evidence` with in-memory
readers, so a full combination table costs no subprocess.
"""

import base64
import json
import sys
import unittest
from pathlib import Path
from unittest import mock

ROOT = Path(__file__).parent.parent
sys.path.insert(0, str(ROOT))

import fleet_checks_red as subject  # noqa: E402
from fleet_gate_reader import SUITES_ANNOTATION_TITLE, GateReader, Unreadable  # noqa: E402

H1 = "1" * 40
H2 = "2" * 40
BASE = "b" * 40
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


BY_NAME = {"Engine Tests": "engine-tests.yml", "Fleet Tests": "fleet-tests.yml"}
ALERTS = {"engine-tests.yml": 900, "fleet-tests.yml": 901}


def reading(shared=(), head_only=(), master_red=True, base=BASE, master_run=9001):
    return {"master_red": master_red, "shared": list(shared), "head_only": list(head_only),
            "base": base, "master_run": master_run}


INHERITED = reading(["test_a.sh@1"])


def ledger_entry(author, head=H1, route="author", compared=True):
    evidence = {"route": route, "head": head, "prior": None, "runs": [BUILD_RUN],
                "comparisons": ({"701": {"base": BASE, "master_run": 9001}}
                                if compared else {})}
    body = subject.evidence_body(evidence)
    if not compared:
        marker = json.loads(subject._ROUTE_RE.match(body).group(1))
        marker.pop("comparisons", None)
        body = subject._ROUTE_RE.sub(
            "<!-- fleet-checks-red %s -->" % json.dumps(marker, sort_keys=True), body
        )
    return {"created_at": T_ENTRY, "body": body, **author}


def empty_comparison_entry(author, head=H1):
    evidence = {
        "route": "author", "head": head, "prior": None,
        "runs": [["baseline-edits", "https://x.invalid/baseline"]],
        "comparisons": {},
    }
    return {"created_at": T_ENTRY, "body": subject.evidence_body(evidence), **author}


def label_event(name, at):
    return {"event": "labeled", "created_at": at, "label": {"name": name}}


SENT_BACK = [label_event(subject.LABEL, T_LABELED), label_event(subject.APPROVED, T_APPROVED)]


def unread():
    raise AssertionError("the decision read more than it needs")


def decide(labels, rollup=None, head=H1, base="master", mergeable="MERGEABLE", comments=unread,
           events=unread, inherited=False, readings=None, never_started=False, gates=None):
    """`decide` for a head the scout's cache and the live read agree on. Under
    `inherited`, Engine Tests and Fleet Tests have a master-CI alert, and unless
    `readings` says otherwise run 701 fails only a suite master fails too."""
    if inherited and readings is None:
        readings = {"701": INHERITED}
    live = {"state": "OPEN", "headRefOid": head, "baseRefName": base, "mergeable": mergeable,
            "labels": [{"name": label} for label in labels],
            "statusCheckRollup": RED if rollup is None else rollup,
            "suiteReadings": readings or {}}
    record = {"headRefOid": head, "baseRefName": base, "not_started": never_started}
    op, why, _sig, evidence = subject.decide(
        record, live,
        events if callable(events) else lambda: events,
        comments if callable(comments) else lambda: comments,
        gates or (lambda own: ("route", "", [
            [name, url] for name, _workflow, _at, url in own
        ])),
        set(ALERTS) if inherited else set(), BY_NAME, ALERTS if inherited else {})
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

    def test_a_legacy_entry_does_not_send_a_later_head_to_a_human(self):
        op, _, evidence = decide(
            [subject.APPROVED], head=H2, events=SENT_BACK,
            comments=[ledger_entry(FLEET_AUTHORS["the owner"], compared=False)],
        )
        self.assertEqual((op, evidence["route"]), ("route", "author"))

    def test_a_new_entry_without_suite_comparisons_still_counts(self):
        entry = empty_comparison_entry(FLEET_AUTHORS["the owner"])
        op, _, evidence = decide(
            [subject.APPROVED], head=H2, events=SENT_BACK, comments=[entry]
        )
        self.assertEqual((op, evidence["route"]), ("route", "human"))

    def test_a_copied_evidence_comment_does_not_replace_the_fleets(self):
        evidence = {"route": "author", "head": H1, "prior": None, "runs": [BUILD_RUN],
                    "comparisons": {"701": {"base": BASE, "master_run": 9001}}}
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
        marker = subject.inherited_marker({
            "head": H1, "inherited": [["", "", 900, "", "701"]],
            "suites": {"701": {"shared": INHERITED["shared"], "head_only": []}}})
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


class SuiteComparison(unittest.TestCase):
    """A red workflow is inherited only suite by suite."""

    def test_a_suite_only_the_head_fails_is_the_prs_own(self):
        op, why, evidence = decide(
            [subject.APPROVED], comments=[], events=SENT_BACK, inherited=True,
            readings={"701": reading(["test_a.sh@1"], ["test_b.sh@2"])})
        self.assertEqual(op, "route")
        self.assertIn("not red on master: test_b.sh", why)
        body = subject.evidence_body(evidence)
        self.assertIn("Red only on this head: `test_b.sh@2`", body)
        self.assertIn("Also red on master: `test_a.sh@1`", body)
        self.assertEqual(subject.routed_heads([{**FLEET_AUTHORS["the owner"], "body": body}]),
                         [{**subject.ledger_key(evidence), "at": ""}])

    def test_failed_trial_merge_status_is_the_prs_own(self):
        live = {
            "headRefOid": H1,
            "state": "OPEN",
            "mergeable": "MERGEABLE",
            "baseRefName": "master",
            "labels": [{"name": subject.APPROVED}],
            "statusCheckRollup": [{
                "__typename": "StatusContext",
                "context": "trial-merge",
                "state": "FAILURE",
                "createdAt": T_FAIL,
                "targetUrl": "",
            }],
        }
        sig = subject.signature(live, frozenset(), BY_NAME)
        self.assertEqual(sig["own"][0][0], "trial-merge")
        self.assertEqual(sig["inherited"], [])

    def test_equal_sets_stay_inherited(self):
        self.assertEqual(decide([], inherited=True, comments=[])[0], "comment")
        op, why, _ = decide([subject.AUTHOR_LABEL, subject.LABEL], inherited=True)
        self.assertEqual(op, "remove")
        self.assertIn("has no failed check of its own", why)

    def test_an_unread_comparison_moves_nothing(self):
        for name, readings in (("unread", {"701": None}), ("no reading", {}),
                               ("no master run", {"701": reading(master_red=None)})):
            for labels in ([], [subject.APPROVED], [subject.AUTHOR_LABEL, subject.LABEL]):
                with self.subTest(reading=name, labels=labels):
                    op, why, _ = decide(labels, inherited=True, readings=readings)
                    self.assertIsNone(op)
                    self.assertIn("behind linux-build could not be read", why)

    def test_without_an_alert_a_workflow_master_never_ran_is_the_prs_own(self):
        op, _, _ = decide([subject.APPROVED], comments=[], events=SENT_BACK,
                          readings={"701": reading(master_red=None)})
        self.assertEqual(op, "route")

    def test_one_unread_check_withholds_the_inherited_report(self):
        rollup = [*RED, check("fleet-tests", "Fleet Tests", "FAILURE", 703)]
        both = {"701": INHERITED, "703": None}
        self.assertIsNone(decide([], rollup, inherited=True, readings=both)[0])
        both["703"] = INHERITED
        self.assertEqual(decide([], rollup, inherited=True, readings=both, comments=[])[0],
                         "comment")

    def test_an_own_failure_is_routed_beside_an_unread_one(self):
        rollup = [*RED, check("fleet-tests", "Fleet Tests", "FAILURE", 703)]
        op, _, evidence = decide([subject.APPROVED], rollup, comments=[], events=SENT_BACK,
                                 inherited=True, readings={"701": reading(master_red=False),
                                                           "703": None})
        self.assertEqual((op, evidence["runs"]), ("route", [BUILD_RUN]))

    def test_an_inherited_red_with_no_tracker_is_not_reported(self):
        op, why, _ = decide([subject.APPROVED], readings={"701": INHERITED})
        self.assertIsNone(op)
        self.assertIn("no tracker yet", why)

    def test_a_never_started_head_is_still_settled(self):
        op, why, _ = decide([subject.AUTHOR_LABEL, subject.LABEL], inherited=True,
                            readings={"701": None}, never_started=True)
        self.assertEqual(op, "remove")
        self.assertIn("never started", why)


class IncidentReplays(unittest.TestCase):
    def test_0728_prior_route_with_no_base_reading_writes_nothing(self):
        actual = read(FakeGitHub(
            "test_a.sh@1 test_b.sh@1", "test_a.sh@1 test_b.sh@1",
            base_conclusion="cancelled", after=[("in_progress", None)],
            parent_conclusion="success",
        ))
        self.assertIsNone(actual)
        op, _, _ = decide(
            [subject.APPROVED], readings={"701": actual}, events=SENT_BACK,
            comments=[ledger_entry(FLEET_AUTHORS["the owner"])],
        )
        self.assertIsNone(op)

    def test_0657_first_red_head_with_no_base_reading_writes_nothing(self):
        actual = read(FakeGitHub(
            "test_a.sh@1 test_b.sh@1", "test_a.sh@1 test_b.sh@1",
            base_conclusion="cancelled", after=[("in_progress", None)],
            parent_conclusion="success",
        ))
        self.assertIsNone(actual)
        op, _, _ = decide(
            [subject.APPROVED], readings={"701": actual}, events=SENT_BACK, comments=[]
        )
        self.assertIsNone(op)

    def test_1053_inherited_base_reading_does_not_depend_on_open_children(self):
        actual = read(FakeGitHub(
            "test_a.sh@head test_b.sh@head",
            "test_a.sh@master test_b.sh@master",
            after=["success"],
        ))
        self.assertEqual(actual["master_red"], True)
        self.assertEqual(actual["head_only"], [])
        marker = subject.inherited_marker({
            "head": H1,
            "inherited": [["linux-build", "engine-tests.yml", 900, T_FAIL, "701"]],
            "suites": {"701": {"shared": actual["shared"], "head_only": []}},
        })
        comments = [{"body": marker, **FLEET_AUTHORS["the owner"]}]
        for child_count in (0, 7):
            open_prs = [
                {"number": number + 2, "headRefName": f"child-{number}",
                 "baseRefName": "feature"}
                for number in range(child_count)
            ]

            def gates(_own):
                return subject.gate_reading(
                    GateReader(subject.ENGINE_SLUG), live_pr(), open_prs, _own
                )

            with self.subTest(child_count=child_count):
                op, _, _ = decide(
                    [subject.APPROVED], inherited=True, readings={"701": actual},
                    comments=comments, gates=gates
                )
                self.assertIsNone(op)


PATH = ".github/workflows/engine-tests.yml"


class FakeGitHub:
    """REST fixture for a failed head run and the master base it tested."""

    def __init__(self, head, master, base_conclusion="failure", after=(),
                 newer_head_run=False, checkout=True, parent_conclusion=None):
        self.suites = {701: head, 9001: master, 9002: master}
        self.suites.update({9002 + index: master for index, _ in enumerate(after)})
        if parent_conclusion is not None:
            self.suites[8999] = master
        self.base_conclusion = base_conclusion
        self.after = after
        self.newer_head_run = newer_head_run
        self.checkout = checkout
        self.parent_conclusion = parent_conclusion

    def after_run(self, index):
        item = self.after[index]
        status, conclusion = item if isinstance(item, tuple) else ("completed", item)
        return {
            "id": 9002 + index, "head_sha": str(index + 1) * 40,
            "status": status, "conclusion": conclusion,
            "created_at": f"2026-11-10T10:0{index + 1}:00Z",
        }

    def text(self, path):
        if path.endswith("/actions/jobs/701/logs"):
            return f"Merge {'a' * 40} into {BASE}\n" if self.checkout else "checkout\n"
        raise AssertionError(f"unmodelled text read: {path}")

    def __call__(self, path):
        runs = [{"id": 701, "path": PATH, "status": "completed", "conclusion": "failure",
                 "created_at": "2026-11-10T11:30:00Z"}]
        if self.newer_head_run:
            runs.append({**runs[0], "id": 790, "conclusion": "success",
                         "created_at": "2026-11-10T11:45:00Z"})
        if "head_sha=" in path:
            if "branch=master" in path:
                sha = path.split("head_sha=")[1].split("&", 1)[0]
                for run in [self.after_run(index) for index in range(len(self.after))]:
                    if run["head_sha"] == sha:
                        return {"workflow_runs": [run]}
                if sha == "p" * 40 and self.parent_conclusion is not None:
                    return {"workflow_runs": [{
                        "id": 8999, "head_sha": sha, "status": "completed",
                        "conclusion": self.parent_conclusion,
                        "created_at": "2026-11-10T08:00:00Z",
                    }]}
                if self.base_conclusion is None:
                    return {"workflow_runs": []}
                return {"workflow_runs": [{
                    "id": 9001, "head_sha": BASE, "status": "completed",
                    "conclusion": self.base_conclusion,
                    "created_at": "2026-11-10T09:00:00Z",
                }]}
            return {"workflow_runs": runs}
        if "/actions/workflows/engine-tests.yml/runs" in path:
            listing = [
                self.after_run(index) for index in range(len(self.after))
                if self.after_run(index)["status"] == "completed"
            ]
            if self.base_conclusion is not None:
                listing.append({
                    "id": 9001, "head_sha": BASE, "status": "completed",
                    "conclusion": self.base_conclusion,
                    "created_at": "2026-11-10T09:00:00Z",
                })
            if self.parent_conclusion is not None:
                listing.append({
                    "id": 8999, "head_sha": "p" * 40, "status": "completed",
                    "conclusion": self.parent_conclusion,
                    "created_at": "2026-11-10T08:00:00Z",
                })
            return {"workflow_runs": listing}
        if "/jobs" in path:
            run_id = int(path.split("/runs/")[1].split("/")[0])
            conclusion = "failure" if run_id == 701 else (
                self.base_conclusion
                if run_id == 9001
                else self.parent_conclusion
                if run_id == 8999
                else self.after_run(run_id - 9002)["conclusion"]
            )
            return {"jobs": [{"id": run_id, "conclusion": conclusion,
                              "steps": [{"number": 1}]}]}
        if "/annotations" in path:
            message = self.suites[int(path.split("/check-runs/")[1].split("/")[0])]
            if isinstance(message, Exception):
                raise message
            return [] if message is None else [{"title": SUITES_ANNOTATION_TITLE,
                                                "message": message}]
        if path == "repos/" + subject.ENGINE_SLUG:
            return {"default_branch": "master"}
        if "/contents/" + PATH in path:
            workflow = "on:\n  push:\n  pull_request:\n"
            return {"content": base64.b64encode(workflow.encode()).decode()}
        if path.startswith(f"repos/{subject.ENGINE_SLUG}/commits/{BASE}?"):
            return {"parents": [{"sha": "p" * 40}], "files": [{"filename": "scripts/x.py"}]}
        if "/compare/" in path:
            commits = [{"sha": self.after_run(index)["head_sha"]}
                       for index in range(len(self.after))]
            return {"status": "ahead", "total_commits": len(commits), "commits": commits}
        raise AssertionError(f"unmodelled read: {path}")


def live_pr(labels=()):
    return {"state": "OPEN", "headRefOid": H1, "baseRefName": "master",
            "mergeable": "MERGEABLE", "labels": [{"name": name} for name in labels],
            "statusCheckRollup": RED}


def read(github):
    with mock.patch("fleet_gate_reader.gh_api", github), \
            mock.patch("fleet_gate_reader.gh_api_text", github.text, create=True):
        live = subject.attach_suite_readings(GateReader(subject.ENGINE_SLUG), live_pr())
    return live["suiteReadings"]["701"]


class SuiteReadings(unittest.TestCase):
    """The comparison as read from the two runs' annotations."""

    def test_suites_are_split_by_name(self):
        for name, head, master, expected in (
                ("head-only suite", "B@1 A@1", "A@1", reading(["A@1"], ["B@1"])),
                ("equal sets", "A@1", "A@1", reading(["A@1"])),
                ("head subset", "A@1", "A@1 C@1", reading(["A@1"])),
                ("same suite, another identity", "A@head", "A@master", reading(["A@head"])),
                ("no identity", "A", "A@?", reading(["A@?"])),
                ("disjoint", "B@1", "A@1", reading([], ["B@1"]))):
            with self.subTest(name):
                self.assertEqual(read(FakeGitHub(head, master)), expected)

    def test_a_missing_or_malformed_list_on_either_side_is_unread(self):
        for name, bad in (("no annotation", None), ("empty", "  "), ("no suite name", "@123"),
                          ("not a suite list", "A@1 --><b>"),
                          ("failed fetch", Unreadable("HTTP 502"))):
            for side, pair in (("head", (bad, "A@1")), ("master", ("A@1", bad))):
                with self.subTest(name, side=side):
                    self.assertIsNone(read(FakeGitHub(*pair)))

    def test_a_compile_job_is_unread_only_while_master_is_red(self):
        self.assertIsNone(read(FakeGitHub(None, None)))
        self.assertEqual(read(FakeGitHub(None, None, base_conclusion="success")),
                         reading(master_red=False))

    def test_a_cancelled_base_uses_only_the_first_graded_run_after_it_when_red(self):
        self.assertEqual(
            read(FakeGitHub("A@1", "A@1", base_conclusion="cancelled", after=["failure"])),
            reading(["A@1"], master_run=9002),
        )
        self.assertEqual(
            read(FakeGitHub("A@1", "A@1", base_conclusion="cancelled",
                            after=["cancelled", "failure"])),
            reading(["A@1"], master_run=9003),
        )
        self.assertIsNone(
            read(FakeGitHub("A@1", "A@1", base_conclusion="cancelled", after=["success"]))
        )

    def test_a_red_base_is_inherited_even_when_a_newer_master_run_is_green(self):
        self.assertEqual(
            read(FakeGitHub("A@head", "A@master", after=["success"])),
            reading(["A@head"]),
        )

    def test_a_green_base_is_own_even_when_a_newer_master_run_is_red(self):
        self.assertEqual(
            read(FakeGitHub(None, None, base_conclusion="success", after=["failure"])),
            reading(master_red=False),
        )

    def test_an_unreadable_checkout_line_is_unread(self):
        self.assertIsNone(read(FakeGitHub("A@1", "A@1", checkout=False)))

    def test_a_replaced_run_is_not_compared(self):
        self.assertEqual(read(FakeGitHub("A@1", "A@1", newer_head_run=True)),
                         {"master_red": False, "shared": [], "head_only": []})


class Confirmation(unittest.TestCase):
    """The apply arm's re-read includes the suite split that authorized it."""

    def apply(self, verb, labels, read_for_sig, read_at_write, pending=mock.DEFAULT):
        context = (set(ALERTS), BY_NAME, ALERTS)
        with mock.patch.object(subject, "master_context", return_value=context), \
                mock.patch.object(subject, "read_comments", return_value=[]), \
                mock.patch.object(subject, "live_read",
                                  side_effect=lambda *_: live_pr(labels)), \
                mock.patch.object(subject.fleet_review_transaction, "live_pending",
                                  return_value=None, side_effect=[pending]), \
                mock.patch.object(subject.fleet_master_ci, "post_public_comment") as post:
            with mock.patch("fleet_gate_reader.gh_api", read_for_sig), \
                    mock.patch("fleet_gate_reader.gh_api_text", read_for_sig.text, create=True):
                sig = subject.signature(subject.attach_suite_readings(
                    GateReader(subject.ENGINE_SLUG), live_pr(labels)), *context)
            with mock.patch("fleet_gate_reader.gh_api", read_at_write), \
                    mock.patch("fleet_gate_reader.gh_api_text", read_at_write.text, create=True):
                code = verb(subject.ENGINE_SLUG, 5101, json.dumps(sig))
        return code, [call.args[1] for call in post.call_args_list]

    def test_a_route_is_confirmed_only_while_the_split_holds(self):
        own = FakeGitHub("A@1 B@1", "A@1")
        for name, later, code in (("same", own, 0),
                                  ("master fails B too", FakeGitHub("A@1 B@1", "A@1 B@1"), 1),
                                  ("another suite", FakeGitHub("A@1 B@1 C@1", "A@1"), 1),
                                  ("unread", FakeGitHub("A@1 B@1", None), 1)):
            with self.subTest(name):
                self.assertEqual(self.apply(subject.confirm, [subject.APPROVED], own, later)[0],
                                 code)

    def test_a_route_is_refused_over_an_interrupted_or_unread_review(self):
        own = FakeGitHub("A@1 B@1", "A@1")
        stop = subject.fleet_review_transaction.Stop(1, "HTTP 502")
        for name, pending in (("interrupted", {"head": H1}), ("unread", stop)):
            with self.subTest(name):
                self.assertEqual(self.apply(subject.confirm, [subject.APPROVED], own, own,
                                            pending)[0], 1)

    def test_the_inherited_report_lists_the_suites(self):
        inherited = FakeGitHub("A@1", "A@2 C@1")
        code, posted = self.apply(subject.comment, [], inherited, inherited)
        self.assertEqual((code, len(posted)), (0, 1))
        self.assertIn("`engine-tests.yml`: `linux-build` — tracked by #900\n"
                      "  - Also red on master: `A@1`\n"
                      "  - Red only on this head: none\n", posted[0])
        changed = self.apply(subject.comment, [], inherited, FakeGitHub("A@1 B@1", "A@1"))
        self.assertEqual(changed, (1, []))

    def test_the_inherited_marker_changes_with_the_split(self):
        markers = {subject.inherited_marker({
            "head": H1, "inherited": [["", "", 900, "", "701"]],
            "suites": {"701": {"shared": shared, "head_only": []}}})
            for shared in (["A@1"], ["A@1", "B@1"])}
        self.assertEqual(len(markers), 2)

    def test_a_retry_with_another_split_posts_new_evidence(self):
        evidence = {"route": "author", "head": H1, "prior": None, "runs": [BUILD_RUN],
                    "suites": {"701": {"shared": ["A@1"], "head_only": ["B@1"]}},
                    "comparisons": {"701": {"base": BASE, "master_run": 9001}}}
        other = {**evidence, "suites": {"701": {"shared": [], "head_only": ["B@1"]}}}
        for name, previous, posts in (("same", evidence, 0), ("other", other, 1)):
            row = {"created_at": T_ENTRY, "body": subject.evidence_body(previous),
                   **FLEET_AUTHORS["the owner"]}
            with self.subTest(name), \
                    mock.patch.object(subject, "read_comments", return_value=[row]), \
                    mock.patch.object(subject.fleet_master_ci, "post_public_comment") as post:
                self.assertEqual(subject.post_evidence(
                    subject.ENGINE_SLUG, 5101, json.dumps(evidence)), 0)
                self.assertEqual(post.call_count, posts)


if __name__ == "__main__":
    unittest.main()
