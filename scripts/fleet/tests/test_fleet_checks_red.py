"""Table tests for R12's decisions: the cases that differ only in who posted a
comment, or in an approved head's labels, base or check states.

`test_fleet_claim_reconcile_checks_red.sh` runs one case of each kind through a
whole reconcile pass. These call `decide` and `post_evidence` with in-memory
readers, so a full combination table costs no subprocess.
"""

import base64
import json
import os
import sys
import unittest
from pathlib import Path
from unittest import mock

ROOT = Path(__file__).parent.parent
sys.path.insert(0, str(ROOT))

import fleet_checks_red as subject  # noqa: E402
import fleet_gate_reader  # noqa: E402
from fleet_gate_reader import SUITES_ANNOTATION_TITLE, GateReader, Unreadable  # noqa: E402

H1 = "1" * 40
H2 = "2" * 40
BASE = "b" * 40
OWNER = "jakildev"
T_ENTRY = "2026-11-10T07:00:00Z"
T_LABELED = "2026-11-10T07:00:01Z"
T_APPROVED = "2026-11-10T08:00:00Z"
T_FAIL = "2026-11-10T12:06:46Z"
BOUND = 1794326806  # four hours after T_FAIL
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


def clock_at(now):
    return mock.patch.dict(os.environ, {"FLEET_CHECKS_RED_NOW": str(now)})


def decide(labels, rollup=None, head=H1, base="master", mergeable="MERGEABLE", comments=unread,
           events=unread, inherited=False, readings=None, never_started=False, gates=None,
           now=BOUND - 1, gaps=None):
    """`decide` for a head the scout's cache and the live read agree on. Under
    `inherited`, Engine Tests and Fleet Tests have a master-CI alert, and unless
    `readings` says otherwise run 701 fails only a suite master fails too. `now`
    is one second inside the unread bound."""
    if inherited and readings is None:
        readings = {"701": INHERITED}
    live = {"state": "OPEN", "headRefOid": head, "baseRefName": base, "mergeable": mergeable,
            "labels": [{"name": label} for label in labels],
            "statusCheckRollup": RED if rollup is None else rollup,
            "suiteReadings": readings or {}, "suiteGaps": gaps or {}}
    record = {"headRefOid": head, "baseRefName": base, "not_started": never_started}
    with clock_at(now):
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


class OwnerBaselineStep(unittest.TestCase):
    """An approved head whose red `baseline-edits` waits for the owner's label,
    under a merge hold that says so."""

    HOLD, RAISE = "fleet:merge-hold-7", "human:baseline-raise"
    STATUS = {"__typename": "StatusContext", "context": "baseline-edits", "state": "FAILURE",
              "startedAt": "2026-11-10T12:07:00Z", "targetUrl": ""}

    def read(self, labels, hold=None, answer="failure", labelled=False, rollup=()):
        """`(op, why)` for a head read by `live_read` itself. `hold` is the
        active hold's record, or an exception its read raises."""
        status = {"context": "baseline-edits", "state": answer,
                  "description": subject.fleet_baseline_status.description(
                      "master", labelled, "1" * 40, "2" * 40)}

        def gh_json(args):
            if args[0] == "pr":
                return {"state": "OPEN", "headRefOid": H1, "baseRefName": "master",
                        "mergeable": "MERGEABLE", "labels": [{"name": n} for n in labels],
                        "statusCheckRollup": [*rollup, {**self.STATUS, "state": answer.upper()}]}
            if args[1].endswith("/status"):
                return {"statuses": [status]}
            return {"sha": ("1" if "ratchet_registry" in args[1] else "2") * 40}

        def fetch(_repo, _number, names):
            if isinstance(hold, Exception):
                raise hold
            state = "active" if hold else "bare"
            return [subject.fleet_merge_hold.Hold(state, name, hold) for name in names
                    if name == self.HOLD], []

        with mock.patch.object(subject, "_gh_json", gh_json), \
                mock.patch.object(subject.fleet_merge_hold, "fetch_holds", fetch), \
                clock_at(BOUND - 1):
            op, why, _, _ = subject.decide(
                {"headRefOid": H1, "baseRefName": "master"},
                subject.live_read(subject.ENGINE_SLUG, 5101), lambda: SENT_BACK, list,
                lambda own: ("route", "", [[f[0], f[3]] for f in own]), set(), BY_NAME, {})
        return op, why

    @staticmethod
    def owner(what="apply human:baseline-raise"):
        return {"kind": "owner", "what": what, "reason": "the raise is right"}

    def test_the_step_keeps_the_approval_through_to_the_merge(self):
        held = [subject.APPROVED, self.HOLD]
        self.assertEqual(self.read(held, self.owner()), (None, ""))
        # The owner applies the label; the check has not answered for it yet.
        self.assertIsNone(self.read([*held, self.RAISE], self.owner())[0])
        released = [subject.APPROVED, self.RAISE]
        self.assertIsNone(self.read(released, answer="success", labelled=True)[0])

    def test_a_label_from_an_earlier_round_stays_while_the_step_waits(self):
        op, why = self.read([subject.APPROVED, self.HOLD, subject.LABEL], self.owner())
        self.assertIsNone(op)
        self.assertIn("waits for the owner's human:baseline-raise", why)

    def test_only_that_active_step_holds_the_route(self):
        held = [subject.APPROVED, self.HOLD]
        for name, args in {
                "no hold": ([subject.APPROVED],),
                "another owner step": (held, self.owner("apply human:baseline-raise-later")),
                "another kind": (held, {**self.owner(), "kind": "reading"}),
                "no record": (held, None),
                "red with the label on": ([*held, self.RAISE], self.owner(), "failure", True),
        }.items():
            with self.subTest(name):
                op, why = self.read(*args)
                self.assertEqual(op, "route")
                self.assertIn("failed baseline-edits", why)

    def test_another_failure_still_routes_without_naming_the_step(self):
        op, why = self.read([subject.APPROVED, self.HOLD], self.owner(), rollup=RED)
        self.assertEqual(op, "route")
        self.assertNotIn("baseline-edits", why)

    def test_an_unread_hold_writes_nothing(self):
        op, _ = self.read([subject.APPROVED, self.HOLD], subject.Unreadable("HTTP 502"))
        self.assertIsNone(op)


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
    """REST fixture for a failed head run and the master base it tested.

    `before` and `after` are master's runs on the commits around the base,
    nearest first: a conclusion, `skipped` for a green run whose suite job was
    skipped, or a `(status, conclusion)` pair. Every master run fails the suites
    in `master`; `suites_at` overrides that by run id. `others` are other
    branches' pull-request runs (`other_run`). A read whose path contains a
    `broken` text fails the way a 502 does, and one in `gone` as a 404 does."""

    def __init__(self, head, master, base_conclusion="failure", after=(),
                 newer_head_run=False, checkout=True, parent_conclusion=None,
                 before=(), suites_at=None, others=(), broken=(), gone=()):
        before = [parent_conclusion] if parent_conclusion is not None else list(before)
        self.before = [self.master_run(8999 - index, "cdef"[index] * 40,
                                       f"2026-11-10T08:{50 - index}:00Z", item)
                       for index, item in enumerate(before)]
        self.after = [self.master_run(9002 + index, str(index + 1) * 40,
                                      f"2026-11-10T10:0{index + 1}:00Z", item)
                      for index, item in enumerate(after)]
        self.base = ([] if base_conclusion is None else [self.master_run(
            9001, BASE, "2026-11-10T09:00:00Z", base_conclusion)])
        self.others = list(others)
        self.suites = {701: head, **{run["id"]: master for run in self.master_runs()},
                       **{run["id"]: run["suites"] for run in self.others}, **(suites_at or {})}
        self.newer_head_run = newer_head_run
        self.checkout = checkout
        self.broken, self.gone = broken, gone

    @staticmethod
    def master_run(run_id, sha, at, item):
        status, conclusion = item if isinstance(item, tuple) else ("completed", item)
        return {"id": run_id, "head_sha": sha, "status": status, "created_at": at,
                "job": conclusion,
                "conclusion": "success" if conclusion == "skipped" else conclusion}

    def master_runs(self):
        return [*reversed(self.after), *self.base, *self.before]

    def refuse(self, path):
        if any(text in path for text in self.broken):
            raise Unreadable("HTTP 502")

    def text(self, path):
        self.refuse(path)
        if any(text in path for text in self.gone):
            raise fleet_gate_reader.Gone("HTTP 410")
        job = int(path.split("/actions/jobs/")[1].split("/")[0])
        if job == 701:
            return f"Merge {'a' * 40} into {BASE}\n" if self.checkout else "checkout\n"
        other = next(run for run in self.others if run["id"] == job)
        return (f"[new ref] {'a' * 40} -> refs/remotes/pull/{other['id'] + 5000}/merge\n"
                f"Merge {'a' * 40} into {other['tested']}\n")

    def __call__(self, path):
        self.refuse(path)
        runs = [{"id": 701, "path": PATH, "status": "completed", "conclusion": "failure",
                 "head_branch": "feature", "created_at": "2026-11-10T11:30:00Z"}]
        if self.newer_head_run:
            runs.append({**runs[0], "id": 790, "conclusion": "success",
                         "created_at": "2026-11-10T11:45:00Z"})
        master = self.master_runs()
        if "head_sha=" in path:
            if "branch=master" not in path:
                return {"workflow_runs": runs}
            sha = path.split("head_sha=")[1].split("&", 1)[0]
            return {"workflow_runs": [run for run in master if run["head_sha"] == sha]}
        if "/actions/workflows/engine-tests.yml/runs" in path:
            if "event=pull_request" in path:
                start, end = path.split("created=")[1].split("&")[0].split("..")
                return {"workflow_runs": [run for run in self.others
                                          if start <= run["created_at"] <= end]}
            return {"workflow_runs": [run for run in master if "created=" in path
                                      or run["status"] == "completed"]}
        if "/jobs" in path:
            run_id = int(path.split("/runs/")[1].split("/")[0])
            row = next(run for run in [*runs, *master, *self.others] if run["id"] == run_id)
            return {"jobs": [{"id": run_id, "conclusion": row.get("job", row["conclusion"]),
                              "steps": [{"number": 1}] if row.get("started", True) else []}]}
        if "/annotations" in path:
            run_id = int(path.split("/check-runs/")[1].split("/")[0])
            if any(run["id"] == run_id and not run["started"] for run in self.others):
                return [{"annotation_level": "failure", "message": "spending limit"}]
            message = self.suites[run_id]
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
            return {"parents": [{"sha": "c" * 40}], "files": [{"filename": "scripts/x.py"}]}
        if path.startswith(f"repos/{subject.ENGINE_SLUG}/commits?sha={BASE}&"):
            return [self.commit(BASE, "2026-11-10T09:00:00Z"),
                    *(self.commit(run["head_sha"], run["created_at"]) for run in self.before)]
        if f"/compare/{BASE}...master" in path:
            commits = [self.commit(run["head_sha"], run["created_at"]) for run in self.after]
            return {"status": "ahead", "total_commits": len(commits), "commits": commits}
        raise AssertionError(f"unmodelled read: {path}")

    @staticmethod
    def commit(sha, at):
        return {"sha": sha, "commit": {"committer": {"date": at}}}


def other_run(run_id=801, suites="A@9", tested=BASE, branch="other", bases=("master",),
              conclusion="failure", status="completed", started=True,
              created_at="2026-11-10T09:30:00Z"):
    """Another pull request's run of the workflow, on the master commit `tested`."""
    return {"id": run_id, "suites": suites, "tested": tested, "head_branch": branch,
            "status": status, "conclusion": conclusion, "started": started,
            "created_at": created_at,
            "pull_requests": [{"number": run_id + 5000, "base": {"ref": base}} for base in bases]}


def live_pr(labels=()):
    return {"state": "OPEN", "headRefOid": H1, "baseRefName": "master",
            "mergeable": "MERGEABLE", "labels": [{"name": name} for name in labels],
            "statusCheckRollup": RED}


def attached(github):
    with mock.patch("fleet_gate_reader.gh_api", github), \
            mock.patch("fleet_gate_reader.gh_api_text", github.text, create=True):
        return subject.attach_suite_readings(GateReader(subject.ENGINE_SLUG), live_pr())


def read(github):
    return attached(github)["suiteReadings"]["701"]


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


def replay(github, comments=(), head=H1, **options):
    """`decide` for an approved head over what `github` answers."""
    live = attached(github)
    return decide([subject.APPROVED], head=head, comments=list(comments), events=SENT_BACK,
                  readings=live["suiteReadings"], gaps=live.get("suiteGaps", {}), **options)


def ungraded(head="A@1", master="A@1", **options):
    """A head whose base run was cancelled, between two green graded runs with
    a skipped one nearer on each side."""
    return FakeGitHub(head, master, **{
        "base_conclusion": "cancelled", "before": ["skipped", "success"],
        "after": ["skipped", "success"], **options})


class NoReadingAtTheBase(unittest.TestCase):
    """The base has no graded run, so the runs around it decide."""

    def test_a_failure_neither_neighbour_has_is_the_prs_own(self):
        op, why, evidence = replay(ungraded())
        self.assertEqual((op, evidence["route"]), ("route", "author"))
        self.assertIn("not red on master: A", why)
        body = subject.evidence_body(evidence)
        self.assertIn("`linux-build`: https://x.invalid/actions/runs/701/job/1", body)
        for run in (8998, 9003):
            self.assertIn(f"https://github.com/{subject.ENGINE_SLUG}/actions/runs/{run}", body)
        self.assertIn("Red only on this head: `A@1`", body)

    def assert_left_alone(self, github):
        op, why, evidence = replay(github)
        self.assertEqual((op, evidence), (None, None))
        return why

    def test_a_failure_master_can_account_for_is_not_the_authors(self):
        for name, github in (
                ("both neighbours fail it", ungraded(before=["failure"], after=["failure"])),
                ("only the later one", ungraded(after=["failure"])),
                ("only the earlier one", ungraded(before=["failure"])),
                ("another pull request failed it in between",
                 ungraded(others=[other_run()])),
                ("that run is unfinished", ungraded(others=[
                    other_run(status="in_progress", conclusion=None)])),
                ("a master run in between is unfinished",
                 ungraded(after=[("in_progress", None), "success"])),
                ("master's run on the base is in progress",
                 ungraded(base_conclusion=("in_progress", None))),
                ("master's run on the base is queued",
                 ungraded(base_conclusion=("queued", None)))):
            with self.subTest(name):
                self.assert_left_alone(github)

    def test_a_break_fixed_in_between_names_the_pull_requests_that_show_it(self):
        for name, other in (("on the base", other_run()),
                            ("on another commit in between", other_run(tested="1" * 40)),
                            ("without a suite list", other_run(suites=None)),
                            ("a closed pull request", other_run(bases=())),
                            ("no log to name its base", other_run(tested="gone"))):
            with self.subTest(name):
                gap = attached(ungraded(others=[other]))["suiteGaps"]["701"]
                self.assertEqual((gap["base"], gap["others"]), (BASE, ["#5801"]))

    def test_what_says_nothing_about_master_does_not_hold_the_head(self):
        for name, other in (
                ("its own stacked child", other_run(bases=["feature"])),
                ("another branch's stacked child", other_run(bases=["other-parent"],
                                                             tested="7" * 40)),
                ("its own earlier head", other_run(branch="feature")),
                ("its own unfinished run", other_run(branch="feature", status="queued",
                                                     conclusion=None)),
                ("the commit of the earlier neighbour", other_run(tested="d" * 40)),
                ("the commit of the later neighbour", other_run(tested="2" * 40)),
                ("another suite", other_run(suites="B@1")),
                ("a run that passed", other_run(conclusion="success")),
                ("a run GitHub never started", other_run(suites=None, started=False))):
            with self.subTest(name):
                self.assertEqual(replay(ungraded(others=[other]))[0], "route")

    def test_each_suite_is_placed_by_itself(self):
        github = ungraded("A@1 B@1 C@1", suites_at={9003: "A@2", 8998: "C@3"},
                          before=["skipped", "failure"], after=["skipped", "failure"])
        self.assertEqual(read(github), {
            **reading(["A@1"], ["B@1"], master_run=9003), "neighbours": [8998, 9003],
            "unplaced": ["C@1"]})
        body = subject.evidence_body(replay(github)[2])
        self.assertIn("Also red on master: `A@1`", body)
        self.assertIn("Red only on this head: `B@1`", body)
        self.assertIn("Could not be compared: `C@1`", body)
        github = ungraded("A@1 C@1", suites_at={9002: "A@2", 8999: "C@3"},
                          before=["failure"], after=["failure"])
        self.assert_left_alone(github)

    def test_a_run_without_a_suite_list_is_one_unnamed_suite(self):
        self.assertEqual(replay(ungraded(None))[0], "route")
        for name, github in (
                ("any failed run in between", ungraded(None, others=[other_run(suites="B@1")])),
                ("a red later run", ungraded(None, after=["failure"])),
                ("a red earlier run", ungraded(None, before=["failure"]))):
            with self.subTest(name):
                self.assert_left_alone(github)


class UnreadBound(unittest.TestCase):
    """An unread failure is handed on after four hours, once per head."""

    BROKEN_IN_BETWEEN = {"others": [other_run()]}

    def test_an_unread_head_goes_to_the_author_at_the_bound(self):
        github = ungraded(**self.BROKEN_IN_BETWEEN)
        self.assertIsNone(replay(github, now=BOUND - 1)[0])
        op, why, evidence = replay(github, now=BOUND)
        self.assertEqual((op, evidence["route"]), ("route", "author"))
        self.assertIn("not compared with master after 4 h", why)
        body = subject.evidence_body(evidence)
        for text in ("`linux-build`: https://x.invalid/actions/runs/701/job/1",
                     f"Tested on the base `{BASE[:9]}`",
                     "other pull requests tested between them failed it",
                     "Other pull requests that failed it: #5801",
                     "Run each failed suite on that base first"):
            self.assertIn(text, body)

    def test_every_answered_gap_is_bounded(self):
        for name, github in (
                ("no checkout line", FakeGitHub("A@1", "A@1", checkout=False)),
                ("an expired log", FakeGitHub("A@1", "A@1", gone=["/logs"])),
                ("no suite list", FakeGitHub(None, "A@1")),
                ("no later neighbour", ungraded(after=["skipped"])),
                ("no earlier neighbour", ungraded(before=[]))):
            with self.subTest(name):
                self.assertIsNone(replay(github, now=BOUND - 1)[0])
                self.assertEqual(replay(github, now=BOUND)[0], "route")

    def test_a_failed_request_is_never_bounded(self):
        for text in ("/logs", "head_sha=" + BASE, "/compare/", "/commits?sha=", "created=",
                     "/runs/9003/jobs", "/check-runs/801/", "event=pull_request"):
            with self.subTest(text):
                github = ungraded(others=[other_run()], broken=[text])
                op, why, _ = replay(github, now=BOUND * 2)
                self.assertIsNone(op)
                self.assertIn("a request to GitHub failed", why)
        self.assertEqual(replay(ungraded(), now=BOUND * 2)[0], "route")

    def test_a_failure_whose_start_is_unread_is_not_a_failure(self):
        other = other_run(suites=None, started=False)
        github = ungraded(others=[other], broken=["/check-runs/801/"])
        op, why, _ = replay(github, now=BOUND)
        self.assertIsNone(op)
        self.assertIn("a request to GitHub failed", why)

    def test_the_newest_unread_check_starts_the_bound(self):
        late = {**check("fleet-tests", "Fleet Tests", "FAILURE", 703),
                "completedAt": "2026-11-10T13:06:46Z"}
        gap = {"base": BASE, "why": "x", "others": []}
        for now, expected in ((BOUND, None), (BOUND + 3600, "route")):
            op, _, _ = decide([subject.APPROVED], [*RED, late], comments=[], events=SENT_BACK,
                              readings={"701": None, "703": None},
                              gaps={"701": gap, "703": gap}, now=now)
            self.assertEqual(op, expected)

    def entry(self, github, head=H1):
        """The ledger entry an unread handoff of `head` leaves."""
        _, _, evidence = replay(github, now=BOUND, head=head)
        return {"created_at": T_ENTRY, "body": subject.evidence_body(evidence),
                **FLEET_AUTHORS["the owner"]}

    def test_a_routed_unread_head_is_not_routed_again(self):
        entry = self.entry(ungraded(**self.BROKEN_IN_BETWEEN))
        for name, github in (("still unread", ungraded(**self.BROKEN_IN_BETWEEN)),
                             ("own by now", ungraded())):
            with self.subTest(name):
                op, why, _ = replay(github, [entry], now=BOUND)
                self.assertIsNone(op)
                self.assertIn("already routed once", why)

    def test_a_later_unread_head_goes_to_a_human(self):
        unread_entry = self.entry(ungraded(**self.BROKEN_IN_BETWEEN))
        own_entry = ledger_entry(FLEET_AUTHORS["the owner"])
        for name, entry in (("after unread", unread_entry), ("after own", own_entry)):
            with self.subTest(name):
                op, _, evidence = replay(ungraded(**self.BROKEN_IN_BETWEEN), [entry], head=H2,
                                         now=BOUND)
                self.assertEqual((op, evidence["route"]), ("route", "human"))
                self.assertIn(f"The earlier head `{H1[:9]}` failed",
                              subject.evidence_body(evidence))

    def test_an_unread_round_does_not_count_against_an_own_failure(self):
        entry = self.entry(ungraded(**self.BROKEN_IN_BETWEEN))
        op, _, evidence = replay(ungraded(), [entry], head=H2)
        self.assertEqual((op, evidence["route"]), ("route", "author"))

    def test_a_reworded_reason_posts_no_second_comment(self):
        _, _, evidence = replay(ungraded(**self.BROKEN_IN_BETWEEN), now=BOUND)
        _, _, reworded = replay(ungraded(after=[]), now=BOUND)
        self.assertNotEqual(evidence["gaps"], reworded["gaps"])
        self.assertEqual(subject.ledger_key(evidence), subject.ledger_key(reworded))

    def test_a_stack_child_and_a_head_tier_0_refreshes_are_never_handed_on(self):
        github = ungraded(**self.BROKEN_IN_BETWEEN)
        self.assertIsNone(replay(github, now=BOUND * 2, base="claude/parent")[0])
        self.assertIsNone(replay(github, now=BOUND * 2,
                                 gates=lambda _own: ("refresh", "stale", []))[0])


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

    def test_an_unread_route_is_confirmed_only_past_its_bound(self):
        github = ungraded(others=[other_run()])
        for name, then, later, code in (
                ("same", BOUND, github, 0),
                ("bound not passed at the write", BOUND - 1, github, 1),
                ("a request fails", BOUND, ungraded(broken=["/compare/"]), 1),
                ("own by now", BOUND, ungraded(), 1)):
            with self.subTest(name), \
                    mock.patch.object(subject, "clock", side_effect=[BOUND, then]):
                self.assertEqual(self.apply(subject.confirm, [subject.APPROVED], github, later)[0],
                                 code)


class BeforeReview(unittest.TestCase):
    def setUp(self):
        self.pr = dict(number=17, headRefOid=H1, baseRefName="master", labels=[],
                       mergeable="MERGEABLE", review_since=0)
        self.job = dict(name="whitespace", id=701, status="completed", conclusion="failure",
                        html_url="https://x.invalid/actions/runs/701/job/701", completed_at=T_FAIL)
        self.jobs = [self.job, dict(name="fleet-tests", status="in_progress", id=708)]
        self.events, self.comments, self.edges = [], [], []
        self.github = FakeGitHub("A@1", "B@1", base_conclusion="success")
        self.replacement = None
        self.live_head = H1
        self.labels = []
        self.post_error = self.interrupted = self.push = False
        if not (ROOT / "fleet_review_checks.py").exists():
            return
        import fleet_review_checks as checks
        self.checks = checks
        for patch in (
            mock.patch.object(subject, "master_watch_fresh", return_value=True),
            mock.patch.object(subject, "master_red_files", return_value=set()),
            mock.patch.object(subject, "read_comments", return_value=self.comments),
            mock.patch.object(subject, "read_events", return_value=self.events),
            mock.patch.object(subject.fleet_review_transaction, "live_pending", return_value=None),
            mock.patch.object(subject.fleet_master_ci, "post_public_comment", self.post),
            mock.patch.object(fleet_gate_reader, "gh_api", self.api),
            mock.patch.object(fleet_gate_reader, "gh_api_text",
                              lambda path: self.github.text(path)),
            mock.patch.object(checks, "gh_api", self.pull),
            mock.patch.object(checks, "live_jobs", lambda pr: self.jobs),
            mock.patch.object(checks.subprocess, "run", self.transition),
        ):
            patch.start()
            self.addCleanup(patch.stop)

    def pull(self, path):
        self.assertEqual(path, f"repos/{subject.ENGINE_SLUG}/pulls/17")
        return dict(state="open", draft=False, head={"sha": self.live_head},
                    base={"ref": "master"}, mergeable=True,
                    labels=[{"name": label} for label in self.labels])

    def api(self, path):
        result = self.github(path)
        if "head_sha=" in path and "branch=master" not in path:
            run = result["workflow_runs"][0]
            run["event"] = "pull_request"
            if self.replacement:
                result["workflow_runs"].append(dict(run, id=702, **self.replacement))
        return result

    def post(self, number, body, root):
        if self.post_error:
            raise subject.fleet_master_ci.MasterCiError("post failed")
        at = T_APPROVED if self.events else T_ENTRY
        self.comments.append(dict(body=body, created_at=at, **user(OWNER)))
        if self.push:
            self.live_head = H2

    def transition(self, command, **kwargs):
        if self.interrupted:
            raise OSError("interrupted")
        self.edges.append(command[2])
        self.events.append(label_event(subject.LABEL, T_LABELED))

    def evaluate(self, now=BOUND):
        if not hasattr(self, "checks"):
            op, _, evidence = decide([], [check("whitespace", "Whitespace", "FAILURE", 701),
                                          *RUNNING], events=self.events, comments=self.comments)
            return op != "route"
        with mock.patch.object(GateReader, "run_checkout",
                               return_value=dict(head=self.pr["headRefOid"], base=BASE, pull=17)):
            return self.checks.evaluate(self.pr, "sonnet-reviewer", self.jobs, ROOT, now)

    def test_own_short_red_routes_once_then_distinct_head_escalates_without_approval(self):
        self.interrupted = True
        self.assertFalse(self.evaluate())
        self.assertEqual(len(self.comments), 1)
        self.assertIn("whitespace", self.comments[0]["body"])
        self.assertIn(self.job["html_url"], self.comments[0]["body"])
        self.assertIn(H1, self.comments[0]["body"])
        self.assertEqual(self.edges, [])
        self.interrupted = False
        self.assertFalse(self.evaluate())
        self.assertEqual(len(self.comments), 1)
        self.assertEqual(self.edges, ["checks-red-needs-fix"])
        self.assertTrue(self.evaluate())  # owner returned this head to review
        self.pr["headRefOid"] = self.live_head = H2
        self.assertFalse(self.evaluate())
        self.assertEqual(self.edges, ["checks-red-needs-fix", "checks-red-needs-human"])

    def test_owned_failure_reaches_the_persistent_owner(self):
        self.labels = self.pr["labels"] = ["fleet:claim-mac-pool-9"]
        self.assertFalse(self.evaluate())
        self.assertEqual(self.edges, ["checks-red-needs-fix"])
        self.assertIn("whitespace", self.comments[0]["body"])
        self.assertEqual(self.pr["labels"], ["fleet:claim-mac-pool-9"])

    def test_rereview_and_automatic_retarget(self):
        self.labels = self.pr["labels"] = ["human:re-review"]
        self.events.append({"event": "automatic_base_change_succeeded", "created_at": T_FAIL})
        self.assertTrue(self.evaluate())
        self.assertEqual(self.comments, [])
        self.events.clear()
        self.assertFalse(self.evaluate())
        self.assertEqual(self.edges, ["checks-red-needs-fix"])

    def test_confirmation_failure_keeps_known_red_out_even_on_later_outage(self):
        with mock.patch.object(subject.fleet_review_transaction, "live_pending",
                               side_effect=subject.fleet_review_transaction.Stop(1, "offline")):
            self.assertFalse(self.evaluate())
        self.jobs = None
        self.assertFalse(self.evaluate())
        self.assertEqual((self.comments, self.edges), ([], []))

    def test_failed_evidence_and_changed_head_never_move_labels(self):
        self.post_error = True
        self.assertFalse(self.evaluate())
        self.assertEqual(self.comments, [])
        self.post_error = False
        self.live_head = H2
        self.assertFalse(self.evaluate())
        self.assertEqual(self.comments, [])
        self.live_head = H1
        self.labels = []
        self.push = True
        self.assertFalse(self.evaluate())
        self.assertEqual(len(self.comments), 1)
        self.assertEqual(self.edges, [])

    def test_inherited_is_ready_while_long_jobs_run(self):
        self.github = FakeGitHub("A@1", "A@2")
        self.assertTrue(self.evaluate())
        if hasattr(self, "checks"):
            self.jobs.extend(dict(name=name, id=i, status="completed", conclusion="success")
                             for i, name in enumerate(self.checks.REQUIRED - {"whitespace"}, 1))
        self.assertTrue(self.evaluate(now=1))
        self.assertEqual((self.comments, self.edges), ([], []))

    def test_inherited_stale_rerun_stack_and_unread_admit_without_blame_at_bound(self):
        for self.replacement in (dict(status="in_progress", conclusion=None),
                                 dict(status="completed", conclusion="cancelled")):
            self.assertTrue(self.evaluate())
        self.replacement = None
        self.github = FakeGitHub("A@1", "A@2")
        self.assertTrue(self.evaluate())
        self.github = FakeGitHub("A@1", "B@1", after=["success"])
        self.github.after[0]["created_at"] = T_FAIL
        self.assertTrue(self.evaluate())
        self.github = FakeGitHub("A@1", "B@1", broken=["/jobs"])
        self.assertTrue(self.evaluate())
        self.pr["baseRefName"] = "parent"
        self.github = FakeGitHub("A@1", "B@1", base_conclusion="success")
        self.assertTrue(self.evaluate())
        self.assertEqual((self.comments, self.edges), ([], []))


if __name__ == "__main__":
    unittest.main()
