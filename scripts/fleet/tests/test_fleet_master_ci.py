"""Hermetic cases for the GitHub-backed red-master incident tracker."""

import importlib.util
import json
import random
import subprocess
import sys
import tempfile
import threading
import types
import unittest
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[2]
SUBJECT = ROOT / "fleet" / "fleet_master_ci.py"
sys.path.insert(0, str(SUBJECT.parent))
import fleet_gate_reader  # noqa: E402

SPEC = importlib.util.spec_from_file_location("fleet_master_ci_subject", SUBJECT)
if SUBJECT.exists():
    tracker = importlib.util.module_from_spec(SPEC)
    SPEC.loader.exec_module(tracker)
else:
    tracker = types.SimpleNamespace(
        fleet_github=types.SimpleNamespace(run=None),
        SUITES_ANNOTATION_TITLE="fleet-tests failed suites",
    )

RUN = {
    "databaseId": 700,
    "headSha": "a" * 40,
    "createdAt": "2026-11-18T05:00:00Z",
    "url": "https://example.invalid/runs/700",
}
DETAILS = {
    "failed_jobs": ["fleet-tests", "gate"],
    "failed_suites": ["test_one.py@123", "test_two.sh@456"],
    "has_skipped_job": False,
}


# The scout's App: a comment names the App's owner, an issue does not.
FLEET_APP = {"user": {"login": "fleet-mac[bot]", "type": "Bot"},
             "performed_via_github_app": {"owner": {"login": "jakildev"}}}
OPENED_BY_APP = {"user": FLEET_APP["user"], "performed_via_github_app": None}


def _done(stdout="", returncode=0, stderr=""):
    return subprocess.CompletedProcess([], returncode, stdout=stdout, stderr=stderr)


class FakeGitHub:
    def __init__(self, issues=None, comments=None):
        self.issues = list(issues or [])
        self.comments = {int(key): list(value) for key, value in (comments or {}).items()}
        self.calls = []
        self.sent = []
        self.edits = []
        self.fail_lookup = False
        self.compare_status = None
        self.history = ""
        self.before_write = None
        self.list_barrier = None

    def __call__(self, args, **_kwargs):
        if self.before_write and (args[:2] == ["issue", "comment"] or "PATCH" in args):
            other_writer, self.before_write = self.before_write, None
            other_writer()
        self.calls.append(list(args))
        if args[:3] == ["api", "--paginate", "--slurp"]:
            endpoint = args[3]
            if "issues?state=all" in endpoint:
                if self.fail_lookup:
                    return _done(returncode=1, stderr="lookup failed")
                issues = list(self.issues)
                if self.list_barrier is not None:
                    try:
                        self.list_barrier.wait(timeout=0.2)
                    except threading.BrokenBarrierError:
                        pass
                return _done(json.dumps([issues]))
            if "/comments?" in endpoint:
                number = int(endpoint.split("/issues/")[1].split("/")[0])
                return _done(json.dumps([self.comments.get(number, [])]))
            if "/actions/runs/" in endpoint:
                jobs = [
                    {"id": 1, "name": "fleet-tests", "conclusion": "failure"},
                    {"id": 2, "name": "gate", "conclusion": "failure"},
                ]
                return _done(json.dumps([{"jobs": jobs}]))
            if "/check-runs/" in endpoint:
                annotations = []
                if "/1/" in endpoint:
                    annotations = [{
                        "title": tracker.SUITES_ANNOTATION_TITLE,
                        "message": "test_one.py@123 test_two.sh@456",
                    }]
                return _done(json.dumps([annotations]))
        if args[:1] == ["api"] and "/compare/" in args[1]:
            base, head = args[1].rsplit("/", 1)[1].split("...", 1)
            status = self.compare_status or ("identical" if base == head else "ahead")
            if self.history:
                order = self.history.index(head[0]) - self.history.index(base[0])
                status = "ahead" if order > 0 else "behind" if order else "identical"
            return _done(json.dumps({"status": status}))
        if args[:2] == ["issue", "create"]:
            body = Path(args[args.index("--body-file") + 1]).read_text(encoding="utf-8")
            self.sent.append(("create", body, list(args)))
            self.issues.append(issue(
                body=body,
                title=args[args.index("--title") + 1],
            ))
            return _done("https://github.com/jakildev/IrredenEngine/issues/900\n")
        if args[:2] == ["issue", "comment"]:
            number = int(args[2])
            body = Path(args[args.index("--body-file") + 1]).read_text(encoding="utf-8")
            self.sent.append(("comment", body, list(args)))
            self.comments.setdefault(number, []).append(
                {"id": 5000 + len(self.sent), "body": body, **FLEET_APP})
            return _done("https://example.invalid/comment\n")
        if args[:3] == ["api", "--method", "PATCH"]:
            path = args[3].removeprefix("repos/jakildev/IrredenEngine/")
            posts = {f"issues/{row['number']}": row for row in self.issues}
            posts.update((f"issues/comments/{row['id']}", row)
                         for rows in self.comments.values() for row in rows if "id" in row)
            field = args[args.index("-F") + 1]
            assert field.startswith("body=@"), field
            posts[path]["body"] = Path(field[len("body=@"):]).read_text(encoding="utf-8")
            self.edits.append(path)
            return _done("{}")
        raise AssertionError(f"unexpected call: {args}")


def issue(number=900, state="open", body=None, title="master red: fleet-tests.yml"):
    return {
        "number": number,
        "state": state,
        "body": body or tracker._workflow_marker("fleet-tests.yml"),
        "title": title,
        **OPENED_BY_APP,
    }


class TrackerCase(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.root = Path(self.tmp.name)

    def call(self, fake, run=RUN, conclusion="red"):
        with patch.object(tracker.fleet_github, "run", fake):
            return tracker.upsert_tracker(
                "fleet-tests.yml", run, DETAILS, conclusion, ROOT.parent,
                state_dir=self.root
            )

    def call_host(self, fake, reading, alerts=None):
        alerts = alerts or self.root / "alerts"
        with patch.object(tracker.fleet_github, "run", fake):
            return tracker.apply_host_reading(
                "fleet-tests.yml",
                reading,
                ROOT.parent,
                alerts,
                state_dir=self.root,
            )

    def test_first_red_creates_one_approved_no_plan_tracker_with_evidence(self):
        fake = FakeGitHub()
        self.assertEqual(self.call(fake), 900)
        self.assertEqual([kind for kind, _body, _args in fake.sent], ["create"])
        _kind, body, args = fake.sent[0]
        self.assertIn(tracker._workflow_marker("fleet-tests.yml"), body)
        self.assertIn(tracker._run_marker(RUN, "red"), body)
        self.assertIn(RUN["url"], body)
        self.assertIn(RUN["headSha"], body)
        self.assertIn("`fleet-tests`", body)
        self.assertIn("`test_one.py@123`", body)
        self.assertEqual(
            [args[index + 1] for index, value in enumerate(args) if value == "--label"],
            ["fleet:master-red", "fleet:agent-approved", "fleet:no-plan"],
        )

    def test_second_red_comments_once_and_the_same_run_is_idempotent(self):
        first_marker = tracker._run_marker(RUN, "red")
        fake = FakeGitHub([issue(body=tracker._workflow_marker("fleet-tests.yml")
                                      + "\n" + first_marker)])
        second = dict(RUN, databaseId=701, headSha="b" * 40)
        self.assertEqual(self.call(fake, second), 900)
        self.assertEqual([kind for kind, _body, _args in fake.sent], ["comment"])
        self.assertEqual(self.call(fake, second), 900)
        self.assertEqual([kind for kind, _body, _args in fake.sent], ["comment"])

    def test_a_run_recorded_on_a_closed_tracker_does_not_open_another(self):
        body = tracker._workflow_marker("fleet-tests.yml") + "\n" + tracker._run_marker(RUN, "red")
        fake = FakeGitHub([issue(state="closed", body=body)])
        self.assertIsNone(self.call(fake))
        self.assertEqual(fake.sent, [])

    def test_green_comments_once_after_red_and_never_closes(self):
        body = tracker._workflow_marker("fleet-tests.yml") + "\n" + tracker._run_marker(RUN, "red")
        fake = FakeGitHub([issue(body=body)])
        green = dict(RUN, databaseId=702, headSha="c" * 40)
        self.assertEqual(self.call(fake, green, "green"), 900)
        self.assertEqual([kind for kind, _body, _args in fake.sent], ["comment"])
        self.assertIn(tracker._run_marker(green, "green"), fake.sent[0][1])
        later = dict(RUN, databaseId=703, headSha="d" * 40)
        self.assertEqual(self.call(fake, later, "green"), 900)
        self.assertEqual(len(fake.sent), 1)
        self.assertFalse(any("--state" in args for args in fake.calls))

    def test_tracker_lookup_miss_fails_closed(self):
        fake = FakeGitHub()
        fake.fail_lookup = True
        with self.assertRaises(tracker.MasterCiError):
            self.call(fake)
        self.assertEqual(fake.sent, [])

    def test_failed_job_and_suite_annotation_details_are_read(self):
        fake = FakeGitHub()
        with patch.object(tracker.fleet_github, "run", fake):
            self.assertEqual(tracker.failed_run_details(700), DETAILS)

    def test_the_ratchet_job_is_named_by_its_red_ratchets(self):
        def step(name, conclusion="failure"):
            return {"name": name, "conclusion": conclusion}

        clean = [step("Set up job", "success"), step("Checkout", "success")]
        for name, steps, expected in (
            ("ratchet-tree", [*clean, step("one-ratchet"), step("green-one", "success"),
                              step("two-ratchets")], ["one-ratchet", "two-ratchets"]),
            ("ratchet-tree", [*clean, step("one-ratchet"), step("Post Checkout")],
             ["one-ratchet"]),
            ("ratchet-tree", [step("Set up job", "success"), step("Checkout"),
                              step("one-ratchet", "skipped")], ["ratchet-tree"]),
            ("ratchet-tree", None, ["ratchet-tree"]),
            ("fleet-tests", [*clean, step("one-ratchet")], ["fleet-tests"]),
        ):
            job = {"id": 5, "name": name, "conclusion": "failure", "steps": steps}
            notes = [{"title": tracker.SUITES_ANNOTATION_TITLE, "message": "test_one.py@1"}]
            with self.subTest(name=name, steps=steps), patch.object(
                    tracker, "_rest_list", side_effect=[[job], notes]):
                self.assertEqual(tracker.failed_run_details(700), {
                    "failed_jobs": expected, "failed_suites": ["test_one.py@1"],
                    "has_skipped_job": False})

    def test_host_red_is_idempotent_and_uses_the_shared_alert(self):
        fake = FakeGitHub()
        reading = {
            "commit": "a" * 40,
            "verdict": "red",
            "failed_suites": ["test_one.py"],
            "suites": ["test_one.py"],
            "attempted_at": "2026-12-24T12:00:00Z",
        }
        first = self.call_host(fake, reading)
        second = self.call_host(fake, reading)
        self.assertEqual(first.issue, 900)
        self.assertTrue(first.applied)
        self.assertFalse(second.applied)
        self.assertEqual([kind for kind, _body, _args in fake.sent], ["create"])
        body = fake.sent[0][1]
        self.assertIn(tracker._host_marker(reading["commit"], "red"), body)
        alert = tracker.parse_alert(
            tracker.alert_path(self.root / "alerts", "fleet-tests.yml").read_text()
        )
        self.assertEqual(alert["issue"], 900)
        self.assertEqual(alert["sha"], reading["commit"])

    def test_a_named_reading_adds_only_the_suites_its_commit_has_not_named(self):
        tier = {"commit": "a" * 40, "verdict": "red", "failed_suites": ["test_one.py"],
                "suites": ["test_one.py"]}
        named = {"commit": "a" * 40, "verdict": "red", "failed_suites": ["test_slow.py"],
                 "suites": ["test_slow.py"], "named_only": True}
        fake = FakeGitHub()
        self.call_host(fake, tier)
        self.assertTrue(self.call_host(fake, named).applied)
        self.assertFalse(self.call_host(fake, named).applied)
        self.assertFalse(self.call_host(fake, dict(tier, named_only=True)).applied)
        self.assertEqual([kind for kind, _body, _args in fake.sent], ["create", "comment"])
        self.assertIn("Failed suites: `test_slow.py`", fake.sent[1][1])

        green = {"commit": "b" * 40, "verdict": "green", "failed_suites": [],
                 "suites": ["test_one.py"]}
        self.assertTrue(self.call_host(fake, green).stale)
        self.assertTrue(tracker.alert_path(self.root / "alerts", "fleet-tests.yml").exists())

    def test_a_named_reading_opens_an_incident_on_a_commit_read_green(self):
        commit = "a" * 40
        closed = issue(state="closed", body="\n".join([
            tracker._workflow_marker("fleet-tests.yml"), tracker._host_marker(commit, "green")]))
        fake = FakeGitHub([closed])
        named = {"commit": commit, "verdict": "red", "failed_suites": ["test_slow.py"],
                 "suites": ["test_slow.py"], "named_only": True}
        self.assertTrue(self.call_host(fake, named).applied)
        self.assertEqual([kind for kind, _body, _args in fake.sent], ["create"])

    def test_a_named_reading_is_held_against_the_open_incident_alone(self):
        tier = {"commit": "a" * 40, "verdict": "red", "failed_suites": ["test_slow.py"],
                "suites": ["test_slow.py"]}
        named = dict(tier, named_only=True)
        fake = FakeGitHub()
        self.call_host(fake, named)
        fake.issues = [dict(fake.issues[0], state="closed"), issue(number=901)]
        self.assertFalse(self.call_host(fake, tier).applied)
        self.assertEqual(self.call_host(fake, named).issue, 901)
        self.assertFalse(self.call_host(fake, named).applied)
        self.assertEqual([args[1:3] for _kind, _body, args in fake.sent],
                         [["create", "--repo"], ["comment", "901"]])

        fake.issues[1]["state"] = "closed"
        self.assertTrue(self.call_host(fake, named).applied)
        self.assertEqual(fake.sent[-1][0], "create")

    def test_host_and_hosted_source_orders_share_one_incident(self):
        reading = {
            "commit": RUN["headSha"],
            "verdict": "red",
            "failed_suites": ["test_one.py"],
            "suites": ["test_one.py"],
        }
        for order in ("host-first", "hosted-first"):
            with self.subTest(order=order):
                fake = FakeGitHub()
                if order == "host-first":
                    self.call_host(fake, reading)
                    self.call(fake)
                else:
                    self.call(fake)
                    self.call_host(fake, reading)
                self.assertEqual(
                    [kind for kind, _body, _args in fake.sent].count("create"), 1
                )
                self.assertEqual(len(fake.issues), 1)

    def test_hosted_evidence_behind_the_newest_host_reading_is_ignored(self):
        fake = FakeGitHub()
        reading = {
            "commit": "b" * 40,
            "verdict": "red",
            "failed_suites": ["test_one.py"],
            "suites": ["test_one.py"],
        }
        self.call_host(fake, reading)
        fake.compare_status = "behind"
        older = dict(RUN, headSha="a" * 40)
        self.assertEqual(self.call(fake, older), 900)
        self.assertEqual([kind for kind, _body, _args in fake.sent], ["create"])

    def test_hosted_red_at_the_same_commit_is_not_ignored(self):
        fake = FakeGitHub()
        reading = {
            "commit": RUN["headSha"],
            "verdict": "red",
            "failed_suites": ["test_one.py"],
            "suites": ["test_one.py"],
        }
        self.call_host(fake, reading)
        with patch.object(tracker.fleet_github, "run", fake):
            update = tracker.upsert_tracker_result(
                "fleet-tests.yml",
                RUN,
                DETAILS,
                "red",
                ROOT.parent,
                state_dir=self.root,
            )
        self.assertFalse(update.stale)
        self.assertEqual([kind for kind, _body, _args in fake.sent], ["create", "comment"])

    def test_hosted_green_at_same_commit_cannot_clear_host_red(self):
        fake = FakeGitHub()
        reading = {
            "commit": RUN["headSha"],
            "verdict": "red",
            "failed_suites": ["test_one.py"],
            "suites": ["test_one.py"],
        }
        self.call_host(fake, reading)
        with patch.object(tracker.fleet_github, "run", fake):
            update = tracker.upsert_tracker_result(
                "fleet-tests.yml",
                RUN,
                DETAILS,
                "green",
                ROOT.parent,
                state_dir=self.root,
            )
        self.assertTrue(update.stale)
        self.assertFalse(update.applied)
        self.assertEqual([kind for kind, _body, _args in fake.sent], ["create"])

    def test_newer_hosted_green_advances_a_host_red_incident(self):
        fake = FakeGitHub()
        red = {
            "commit": "a" * 40,
            "verdict": "red",
            "failed_suites": ["test_one.py"],
            "suites": ["test_one.py"],
        }
        self.call_host(fake, red)
        green = dict(RUN, databaseId=701, headSha="b" * 40)
        with patch.object(tracker.fleet_github, "run", fake):
            update = tracker.upsert_tracker_result(
                "fleet-tests.yml",
                green,
                DETAILS,
                "green",
                ROOT.parent,
                state_dir=self.root,
            )
        self.assertTrue(update.applied)
        self.assertEqual([kind for kind, _body, _args in fake.sent], ["create", "comment"])

    def host_reading(self, commit, *failed):
        return {"commit": commit, "verdict": "red", "failed_suites": list(failed),
                "suites": ["test_one.py", "test_two.sh"]}

    def test_hosted_red_on_the_same_suites_adds_no_comment(self):
        fake = FakeGitHub()
        self.call(fake)
        again = dict(RUN, databaseId=701, headSha="b" * 40)
        other_identity = dict(DETAILS, failed_suites=["test_two.sh@9", "test_one.py@8"])
        with patch.dict(DETAILS, other_identity):
            self.assertEqual(self.call(fake, again), 900)
        self.assertEqual([kind for kind, _body, _args in fake.sent], ["create"])
        with patch.dict(DETAILS, failed_suites=["test_one.py@8"]):
            self.assertEqual(self.call(fake, dict(again, databaseId=702)), 900)
        self.assertEqual([kind for kind, _body, _args in fake.sent], ["create", "comment"])

    def test_host_red_on_the_same_suites_adds_no_comment_and_names_the_incident(self):
        fake = FakeGitHub()
        self.call(fake)
        repeat = self.call_host(fake, self.host_reading("b" * 40, "test_two.sh", "test_one.py"))
        self.assertEqual((repeat.issue, repeat.applied, repeat.stale), (900, False, False))
        self.assertEqual([kind for kind, _body, _args in fake.sent], ["create"])
        alert = tracker.parse_alert(
            tracker.alert_path(self.root / "alerts", "fleet-tests.yml").read_text())
        self.assertEqual(alert["sha"], "b" * 40)
        other = self.call_host(fake, self.host_reading("c" * 40, "test_one.py"))
        self.assertEqual((other.issue, other.applied), (900, True))
        self.assertEqual([kind for kind, _body, _args in fake.sent], ["create", "comment"])

    def test_red_after_a_recorded_green_is_commented_again(self):
        fake = FakeGitHub()
        fake.history = "abc"
        self.call(fake)
        self.call(fake, dict(RUN, databaseId=701, headSha="b" * 40), "green")
        self.call(fake, dict(RUN, databaseId=702, headSha="c" * 40))
        self.assertEqual([kind for kind, _body, _args in fake.sent],
                         ["create", "comment", "comment"])

    def upsert(self, fake, run, conclusion):
        with patch.object(tracker.fleet_github, "run", fake):
            return tracker.upsert_tracker_result(
                "fleet-tests.yml", run, DETAILS, conclusion, ROOT.parent, state_dir=self.root)

    def test_a_late_green_cannot_clear_a_repeated_red_on_a_later_commit(self):
        """The red on C repeats A's suites, then a green on B arrives."""
        hosted_red = dict(RUN, databaseId=702, headSha="c" * 40)
        hosted_green = dict(RUN, databaseId=701, headSha="b" * 40)
        host_green = {"commit": "b" * 40, "verdict": "green", "failed_suites": [],
                      "suites": ["test_one.py", "test_two.sh"]}
        suites = ("test_one.py", "test_two.sh")
        for red_source in ("host", "hosted"):
            for green_source in ("host", "hosted"):
                if (red_source, green_source) == ("hosted", "hosted"):
                    continue  # The scout reads only the newest hosted run.
                with self.subTest(red=red_source, green=green_source):
                    fake = FakeGitHub()
                    fake.history = "abc"
                    self.call_host(fake, self.host_reading("a" * 40, *suites))
                    if red_source == "host":
                        self.call_host(fake, self.host_reading("c" * 40, *suites))
                    else:
                        self.assertFalse(self.upsert(fake, hosted_red, "red").stale)
                    self.assertEqual(fake.edits, ["issues/900"])
                    if green_source == "host":
                        late = self.call_host(fake, host_green)
                    else:
                        late = self.upsert(fake, hosted_green, "green")
                    self.assertTrue(late.stale)
                    self.assertEqual([kind for kind, _body, _args in fake.sent], ["create"])

    def test_a_hosted_green_cannot_clear_a_host_red_not_yet_delivered(self):
        """The lane stores its red on B, then a hosted green on B arrives first."""
        fake = FakeGitHub()
        fake.history = "abc"
        self.call_host(fake, self.host_reading("a" * 40, "test_one.py"))
        undelivered = self.host_reading("b" * 40, "test_one.py")
        reading = tracker.fleet_master_reading
        commits = reading.reading_paths(self.root / ".fleet", tracker.ENGINE_REPO)[2]
        reading._write_atomic(commits / f"{'b' * 40}.json", undelivered)
        with patch.dict(tracker.os.environ, HOME=str(self.root)):
            early = self.upsert(fake, dict(RUN, databaseId=701, headSha="b" * 40), "green")
            self.assertEqual((early.issue, early.applied, early.stale), (900, False, True))
            self.assertEqual([kind for kind, _body, _args in fake.sent], ["create"])
            self.assertEqual(self.call_host(fake, undelivered).issue, 900)
            later = self.upsert(fake, dict(RUN, databaseId=702, headSha="c" * 40), "green")
        self.assertTrue(later.applied)
        self.assertEqual([kind for kind, _body, _args in fake.sent], ["create", "comment"])

    def other_host(self, fake, reading):
        """The same incident, written from a host with its own state directory."""
        root = self.root / "other"
        with patch.object(tracker.fleet_github, "run", fake):
            return tracker.apply_host_reading(
                "fleet-tests.yml", reading, ROOT.parent, root / "alerts", state_dir=root)

    def test_two_hosts_repeating_at_once_keep_both_reds(self):
        """The scout has read the incident for its repeat on B when the merge
        host delivers its own on the newer C. A green on B then clears nothing."""
        suites = ("test_one.py", "test_two.sh")
        for other_has_a_post in (False, True):
            with self.subTest(other_has_a_post=other_has_a_post):
                fake = FakeGitHub()
                fake.history = "abcd"
                self.call(fake)
                if other_has_a_post:
                    self.other_host(fake, self.host_reading("a" * 40, *suites))
                delivered = []
                fake.before_write = lambda: delivered.append(
                    self.other_host(fake, self.host_reading("c" * 40, *suites)))
                self.assertFalse(
                    self.upsert(fake, dict(RUN, databaseId=701, headSha="b" * 40), "red").stale)
                self.assertEqual([row.issue for row in delivered], [900])
                rows = tracker._event_rows(fake.issues[0], fake.comments[900])
                self.assertLessEqual({("run", "b" * 40), ("host", "c" * 40)},
                                     {(row["source"], row["commit"]) for row in rows})
                late = self.upsert(fake, dict(RUN, databaseId=702, headSha="b" * 40), "green")
                self.assertEqual((late.applied, late.stale), (False, True))
                self.assertEqual([kind for kind, _body, _args in fake.sent],
                                 ["create", "comment"])
                after = self.upsert(fake, dict(RUN, databaseId=703, headSha="d" * 40), "green")
                self.assertTrue(after.applied)

    def test_a_late_host_green_is_held_to_every_hosts_repeats(self):
        """The last repeat in the thread is on B; another host's is on C."""
        suites = ("test_one.py", "test_two.sh")
        fake = FakeGitHub()
        fake.history = "abcd"
        self.call(fake)
        self.call_host(fake, self.host_reading("c" * 40, *suites))
        self.other_host(fake, self.host_reading("b" * 40, *suites))
        green = {"verdict": "green", "failed_suites": [], "suites": list(suites)}
        self.assertTrue(self.other_host(fake, dict(green, commit="b" * 40)).stale)
        self.assertFalse(self.other_host(fake, dict(green, commit="d" * 40)).stale)

    def test_a_repeat_that_a_green_overtakes_is_told_as_news(self):
        fake = FakeGitHub()
        fake.history = "abc"
        self.call(fake)
        fake.before_write = lambda: self.upsert(
            fake, dict(RUN, databaseId=701, headSha="b" * 40), "green")
        late = self.other_host(
            fake, self.host_reading("c" * 40, "test_one.py", "test_two.sh"))
        self.assertTrue(late.applied)
        self.assertTrue(tracker.describe_latest_event(
            fake.issues[0], fake.comments[900]).startswith("red host "))

    def deliver(self, fake, source, commit, named_only=False):
        if source == "host":
            return self.call_host(fake, dict(
                self.host_reading(commit * 40, "test_one.py", "test_two.sh"),
                named_only=named_only))
        return self.upsert(fake, dict(RUN, databaseId=704, headSha=commit * 40), "red")

    def green_from_another_host(self, fake, source, commit):
        if source == "host":
            return self.other_host(fake, {
                "commit": commit * 40, "verdict": "green", "failed_suites": [],
                "suites": ["test_one.py", "test_two.sh"]})
        with patch.object(tracker.fleet_github, "run", fake):
            return tracker.upsert_tracker_result(
                "fleet-tests.yml", dict(RUN, databaseId=701, headSha=commit * 40), DETAILS,
                "green", ROOT.parent, state_dir=self.root / "other")

    def test_an_interrupted_repeat_is_told_on_the_retry(self):
        """A green on C is told at every step of the delivery of a repeat on D,
        and the delivery fails at every step, with the call made or not. After
        the retry the incident says that master is red on D."""
        kinds = [("host", False), ("host", True), ("run", False)]
        for (source, named_only) in kinds:
            for green in ("host", "run"):
                for told_at in range(6):
                    for fails_at in range(told_at, 8):
                        for call_made in (False, True):
                            with self.subTest(source=source, named_only=named_only, green=green,
                                              told_at=told_at, fails_at=fails_at,
                                              call_made=call_made):
                                self.interrupt(source, named_only, green, told_at, fails_at,
                                               call_made)

    def interrupt(self, source, named_only, green, told_at, fails_at, call_made):
        fake = FakeGitHub()
        fake.history = "abcde"
        self.call(fake)
        step = 0

        def stepped(args, **kwargs):
            nonlocal step
            here, step = step, step + 1
            if here == told_at:
                self.green_from_another_host(fake, green, "c")
            if here == fails_at:
                if call_made:
                    fake(args, **kwargs)
                return _done(returncode=1, stderr="refused")
            return fake(args, **kwargs)

        try:
            self.deliver(stepped, source, "d", named_only)
        except tracker.MasterCiError:
            pass
        if step <= told_at:
            self.green_from_another_host(fake, green, "c")
        for _attempt in range(2):
            self.assertEqual(self.deliver(fake, source, "d", named_only).issue, 900)
        latest = tracker.describe_latest_event(fake.issues[0], fake.comments.get(900, []))
        self.assertTrue(latest.startswith("red "), latest)
        rows = tracker._event_rows(fake.issues[0], fake.comments.get(900, []))
        told = [row for row in tracker._news(rows) if row["commit"] == "d" * 40]
        self.assertLessEqual(len(told), 1)
        self.assertTrue(self.green_from_another_host(fake, green, "e").applied)
        settled = self.deliver(fake, source, "d", named_only)
        self.assertEqual((settled.applied, settled.stale), (False, True))

    def test_a_repeat_beside_another_hosts_red_stays_open(self):
        """X fails on A. Another host tells Y on B at every step of the delivery
        of a repeat of X on C, which can fail at every step, with the call made
        or not. C is told, and a green on D that read only Y clears nothing."""
        for source, named_only in (("host", False), ("host", True), ("run", False)):
            for told_at in range(7):
                for fails_at, call_made in ((None, True), *(
                        (step, made) for step in range(told_at, 8) for made in (False, True))):
                    with self.subTest(source=source, named_only=named_only, told_at=told_at,
                                      fails_at=fails_at, call_made=call_made):
                        self.beside(source, named_only, told_at, fails_at, call_made)

    def beside(self, source, named_only, told_at, fails_at, call_made):
        x, y = "test_x.py", "test_y.py"
        fake = FakeGitHub()
        fake.history = "abcde"
        fake.comments[900] = []
        step = 0
        self.call_host(fake, self.suite_reading("a", "red", x))

        def stepped(args, **kwargs):
            nonlocal step
            here, step = step, step + 1
            if here == told_at:
                self.other_host(fake, self.suite_reading("b", "red", y))
            if here == fails_at and not call_made:
                return _done(returncode=1, stderr="refused")
            result = fake(args, **kwargs)
            return _done(returncode=1, stderr="refused") if here == fails_at else result

        def red_on_c(github):
            if source == "host":
                return self.call_host(github, dict(
                    self.suite_reading("c", "red", x), named_only=named_only))
            with patch.dict(DETAILS, failed_suites=[f"{x}@1"]):
                return self.upsert(github, dict(RUN, databaseId=704, headSha="c" * 40), "red")

        if fails_at is None:
            red_on_c(stepped)
        else:
            try:
                red_on_c(stepped)
            except tracker.MasterCiError:
                pass
            red_on_c(fake)
        if step <= told_at:
            self.other_host(fake, self.suite_reading("b", "red", y))
        else:
            self.assertIn(("c" * 40, [x]), [
                (row["commit"], sorted(tracker.suite_names(row["failed_suites"])))
                for row in tracker._news(self.rows(fake))])
        writes = len(fake.sent) + len(fake.edits)
        self.assertTrue(self.call_host(fake, self.suite_reading("d", "green", y)).stale)
        self.assertEqual(len(fake.sent) + len(fake.edits), writes)
        self.assertTrue(self.latest(fake).startswith("red "))
        self.assertTrue(self.call_host(fake, self.suite_reading("e", "green", x, y)).applied)

    def test_a_red_beside_another_hosts_green_on_its_commit_is_recorded(self):
        """A host reads X green on D, another reads Y red there. Y already
        stands, so its marker alone keeps a late green on C from clearing it."""
        x, y = "test_x.py", "test_y.py"
        fake = FakeGitHub()
        fake.history = "abcde"
        fake.comments[900] = []
        self.call_host(fake, self.suite_reading("a", "red", x))
        self.other_host(fake, self.suite_reading("d", "green", x))
        self.call_host(fake, self.suite_reading("b", "red", y))
        for _pass in range(2):
            self.assertFalse(self.call_host(fake, self.suite_reading("d", "red", y)).stale)
        self.assertEqual([(row["commit"][0], row["failed_suites"]) for row in self.rows(fake)
                          if row["repeat"]], [("d", [y])])
        self.assertTrue(self.other_host(fake, self.suite_reading("c", "green", x, y)).stale)
        self.assertTrue(self.other_host(fake, self.suite_reading("e", "green", x, y)).applied)

    def test_every_host_write_is_confirmed_after_the_last_read(self):
        """Each kind of write follows `confirm` with no call to GitHub between
        them, and a `confirm` that raises leaves the incident and the alert alone."""
        x, y = "test_x.py", "test_y.py"
        red, green = (lambda commit, *suites, verdict=verdict: self.suite_reading(
            commit, verdict, *suites) for verdict in ("red", "green"))
        cases = {
            "create": ((), red("b", x), ["issue create"]),
            "comment": ((red("a", x),), red("b", y), ["issue comment"]),
            "repeat in the own post": ((red("a", x),), red("b", x), ["api --method"]),
            "repeat in a new post": ((("other", red("a", x)),), red("b", x), ["issue comment"]),
            "green": ((red("a", x),), green("b", x), ["issue comment"]),
            "repeated green": ((red("a", x), green("b", x)), green("c", x), ["api --method"]),
        }

        def setup(earlier):
            fake = FakeGitHub()
            fake.history = "abc"
            for reading in earlier:
                if isinstance(reading, tuple):
                    self.other_host(fake, reading[1])
                else:
                    self.call_host(fake, reading)
            return fake

        def deliver(fake, reading, confirm, alerts):
            seen = []

            def called(args, **kwargs):
                seen.append(" ".join(args[:2]))
                return fake(args, **kwargs)

            def confirmed():
                seen.append("confirm")
                confirm()

            with patch.object(tracker.fleet_github, "run", called):
                try:
                    tracker.apply_host_reading(
                        "fleet-tests.yml", reading, ROOT.parent, alerts,
                        state_dir=self.root, confirm=confirmed)
                except LookupError:
                    seen.append("stopped")
            return seen

        kinds = ("issue create", "issue comment", "api --method")
        for name, (earlier, reading, writes) in cases.items():
            with self.subTest(name):
                seen = deliver(setup(earlier), reading, lambda: None, self.root / "alerts")
                at = [i for i, call in enumerate(seen) if call in kinds]
                self.assertEqual([seen[i] for i in at], writes)
                self.assertEqual([seen[i - 1] for i in at], ["confirm"] * len(at))
                fake = setup(earlier)
                before = json.dumps([fake.issues, fake.comments])
                alerts = self.root / name
                seen = deliver(fake, reading, lambda: (_ for _ in ()).throw(LookupError), alerts)
                self.assertEqual(seen[-2:], ["confirm", "stopped"])
                self.assertEqual(json.dumps([fake.issues, fake.comments]), before)
                self.assertFalse(alerts.exists() and list(alerts.iterdir()))

    def test_a_repeat_told_again_is_told_once(self):
        """The hosted run on C repeats X, then a host tells Y on C. The scout
        gives the run again on every pass."""
        x, y = "test_x.py", "test_y.py"
        fake = FakeGitHub()
        fake.history = "abcd"
        fake.comments[900] = []
        self.call_host(fake, self.suite_reading("a", "red", x))
        run = dict(RUN, databaseId=704, headSha="c" * 40)
        host_red = self.suite_reading("c", "red", y)
        with patch.dict(DETAILS, failed_suites=[f"{x}@1"]):
            self.assertFalse(self.upsert(fake, run, "red").applied)
            self.assertTrue(self.call_host(fake, host_red).applied)
            self.assertTrue(self.upsert(fake, run, "red").applied)
            for _pass in range(3):
                self.assertFalse(self.upsert(fake, run, "red").applied)
                self.assertFalse(self.call_host(fake, host_red).applied)
        self.assertEqual([kind for kind, _body, _args in fake.sent],
                         ["create", "comment", "comment"])

    def test_a_host_green_is_held_to_every_open_red(self):
        """X is told on A and Y on B. The newest red does not name X. Once a
        green has answered X, a later green need not read it again."""
        x, y = "test_x.py", "test_y.py"
        fake = FakeGitHub()
        fake.history = "abcdef"
        self.call_host(fake, self.suite_reading("a", "red", x))
        self.call_host(fake, self.suite_reading("b", "red", y))
        for only in (x, y):
            self.assertTrue(self.call_host(fake, self.suite_reading("c", "green", only)).stale)
        self.assertTrue(self.call_host(fake, self.suite_reading("d", "green", x, y)).applied)
        self.assertTrue(self.call_host(fake, self.suite_reading("e", "red", y)).applied)
        self.assertTrue(self.call_host(fake, self.suite_reading("f", "green", y)).applied)

    def test_a_red_that_names_no_suite_waits_for_a_hosted_green(self):
        fake = FakeGitHub()
        fake.history = "abcd"
        with patch.dict(DETAILS, failed_suites=[]):
            self.call(fake)
        self.assertTrue(self.call_host(fake, self.host_reading("b" * 40, "test_one.py")).applied)
        self.assertTrue(self.green_from_another_host(fake, "host", "c").stale)
        self.assertTrue(self.green_from_another_host(fake, "run", "d").applied)

    def test_a_red_never_outlives_a_green_accepted_on_a_later_commit(self):
        """A green on C is told and one on E is accepted, each at every step of
        the delivery of a red on D, which fails at every later step. E adds no
        comment while C stands. The retry of D may not make master red again."""
        played = 0
        for source, named_only in [("host", False), ("host", True), ("run", False)]:
            for first, second in (("host", "run"), ("run", "host"), ("run", "run"),
                                  ("host", "host")):
                for told_at in range(6):
                    for passed_at in range(told_at, 9):
                        for fails_at in range(told_at, 9):
                            played += 1
                            with self.subTest(source=source, named_only=named_only,
                                              greens=(first, second), told_at=told_at,
                                              passed_at=passed_at, fails_at=fails_at):
                                self.overtake(source, named_only, first, second, told_at,
                                              passed_at, fails_at)
        self.assertGreater(played, 1000)

    def overtake(self, source, named_only, first, second, told_at, passed_at, fails_at):
        fake = FakeGitHub()
        fake.history = "abcde"
        self.call(fake)
        alert = tracker.alert_path(self.root / "alerts", "fleet-tests.yml")
        alert.unlink(missing_ok=True)
        step = 0

        def green_on_c():
            self.green_from_another_host(fake, first, "c")

        def green_on_e():
            self.assertFalse(self.green_from_another_host(fake, second, "e").stale)

        def stepped(args, **kwargs):
            nonlocal step
            here, step = step, step + 1
            if here == told_at:
                green_on_c()
            if here == passed_at:
                green_on_e()
            result = fake(args, **kwargs)
            return _done(returncode=1, stderr="refused") if here == fails_at else result

        delivered = True
        try:
            self.deliver(stepped, source, "d", named_only)
        except tracker.MasterCiError:
            delivered = False
        if step <= told_at:
            green_on_c()
        if step <= passed_at:
            green_on_e()
        retried = self.deliver(fake, source, "d", named_only)
        self.assertEqual((retried.applied, retried.stale), (False, True))
        rows = tracker._event_rows(fake.issues[0], fake.comments[900])
        if not [row for row in tracker._news(rows) if row["commit"] == "d" * 40]:
            self.assertTrue(self.latest(fake).startswith("green "))
        if not delivered and source == "host":
            self.assertFalse(alert.exists())
        # The graded run, or the reading, is given again on every pass while its
        # commit is the newest. That tells the green when D was told beside it.
        green_on_e()
        self.assertTrue(self.latest(fake).startswith("green "))
        writes = len(fake.sent) + len(fake.edits)
        green_on_e()
        self.assertEqual(len(fake.sent) + len(fake.edits), writes)

    def latest(self, fake):
        return tracker.describe_latest_event(fake.issues[0], fake.comments[900])

    def test_a_red_first_delivered_after_a_later_green_is_not_told(self):
        for source in ("host", "run"):
            for green in ("host", "run"):
                with self.subTest(source=source, green=green):
                    fake = FakeGitHub()
                    fake.history = "abcde"
                    self.call(fake)
                    self.green_from_another_host(fake, green, "c")
                    self.green_from_another_host(fake, green, "e")
                    late = self.deliver(fake, source, "d")
                    self.assertEqual((late.issue, late.applied, late.stale), (900, False, True))
                    self.assertTrue(self.latest(fake).startswith("green "))
                    self.assertEqual([kind for kind, _body, _args in fake.sent],
                                     ["create", "comment"])

    def test_a_host_green_answers_only_the_suites_it_was_held_to(self):
        """The greens cover the incident's suites. A red on another suite of an
        earlier commit is still news after them."""
        for later_green in (False, True):
            with self.subTest(later_green=later_green):
                fake = FakeGitHub()
                fake.history = "abcde"
                self.call(fake)
                self.green_from_another_host(fake, "host", "d")
                if later_green:
                    self.green_from_another_host(fake, "host", "e")
                named = {"commit": "c" * 40, "verdict": "red", "failed_suites": ["test_slow.py"],
                         "suites": ["test_slow.py"], "named_only": True}
                self.assertTrue(self.call_host(fake, named).applied)

    def test_a_green_recorded_while_a_red_is_told_is_told_after_it(self):
        """B stands as green. The red on D is told inside the write that records
        the green on a later or an earlier commit."""
        for green in ("host", "run"):
            for commit, latest in (("e", "green "), ("c", "red ")):
                with self.subTest(green=green, commit=commit):
                    fake = FakeGitHub()
                    fake.history = "abcde"
                    self.call(fake)
                    self.green_from_another_host(fake, green, "b")
                    fake.before_write = lambda fake=fake: self.deliver(fake, "host", "d")
                    update = self.green_from_another_host(fake, green, commit)
                    self.assertEqual(update.stale, commit == "c")
                    self.assertTrue(self.latest(fake).startswith(latest))

    def test_a_late_green_is_held_to_the_newest_red_in_any_order(self):
        """The red on D is recorded before one on the older B."""
        both = ("test_one.py", "test_two.sh")
        slow = {"commit": "b" * 40, "verdict": "red", "failed_suites": ["test_slow.py"],
                "suites": ["test_slow.py"], "named_only": True}
        repeat = dict(self.host_reading("b" * 40, *both), named_only=True)
        for name, newest, older in (("repeat", both, repeat), ("news", both[:1], slow)):
            with self.subTest(name):
                fake = FakeGitHub()
                fake.history = "abcde"
                self.call(fake)
                self.call_host(fake, self.host_reading("d" * 40, *newest))
                self.call_host(fake, older)
                late = self.upsert(fake, dict(RUN, databaseId=703, headSha="c" * 40), "green")
                self.assertEqual((late.applied, late.stale), (False, True))
                rows = tracker._event_rows(fake.issues[0], fake.comments.get(900, []))
                self.assertEqual({row["commit"][0] for row in rows}, {"a", "b", "d"})

    def suite_reading(self, commit, verdict, *suites):
        return {"commit": commit * 40, "verdict": verdict, "suites": list(suites),
                "failed_suites": list(suites) if verdict == "red" else []}

    def test_a_green_for_one_suite_hides_no_green_for_another(self):
        """X is red on A and passes on B and D. Y is red on E and passes on F and
        G. One host records D and G on one post. X red on C arrives last."""
        g = "0"
        x, y = "test_x.py", "test_y.py"
        fake = FakeGitHub()
        fake.history = "abcdef0"
        fake.comments[900] = []
        self.call_host(fake, self.suite_reading("a", "red", x))
        self.other_host(fake, self.suite_reading("b", "green", x))
        self.call_host(fake, self.suite_reading("d", "green", x))
        self.other_host(fake, self.suite_reading("e", "red", y))
        self.other_host(fake, self.suite_reading("f", "green", y))
        self.call_host(fake, self.suite_reading(g, "green", y))
        alert = tracker.alert_path(self.root / "alerts", "fleet-tests.yml")
        self.assertFalse(alert.exists())
        self.assertEqual([row["commit"][0] for row in self.rows(fake)
                          if row["repeat"] and row["post"] == 900], ["d", g])
        writes = len(fake.sent) + len(fake.edits)
        for commit, suites in (("c", [x]), ("c", [x, y]), ("e", [y])):
            with self.subTest(commit=commit, suites=suites):
                late = self.call_host(fake, dict(
                    self.suite_reading(commit, "red", *suites), named_only=True))
                self.assertEqual((late.applied, late.stale), (False, True))
                self.assertFalse(alert.exists())
                self.assertEqual(len(fake.sent) + len(fake.edits), writes)
        self.assertTrue(self.call_host(fake, self.suite_reading("e", "red", x)).applied)

    def test_a_late_green_repeat_hides_no_later_one_for_its_suite(self):
        """One host records X on 7 and Y on 9, then X and Z on 5. The green on 7
        still answers X red on 6."""
        x, y, z = "test_x.py", "test_y.py", "test_z.py"
        fake = FakeGitHub()
        fake.history = "0123456789"
        fake.comments[900] = []
        for host, commit, verdict, *suites in (
            (self.call_host, "0", "red", x), (self.other_host, "1", "green", x),
            (self.call_host, "7", "green", x), (self.other_host, "2", "red", y),
            (self.other_host, "8", "green", y), (self.call_host, "9", "green", y),
            (self.other_host, "3", "red", x, z), (self.other_host, "4", "green", x, z),
            (self.call_host, "5", "green", x, z),
        ):
            self.assertFalse(host(fake, self.suite_reading(commit, verdict, *suites)).stale)
        self.assertEqual([row["commit"][0] for row in self.rows(fake)
                          if row["repeat"] and row["post"] == 900], ["5", "7", "9"])
        self.assertTrue(self.call_host(fake, self.suite_reading("6", "red", x)).stale)
        self.assertTrue(self.latest(fake).startswith("green "))

    def test_a_host_green_answers_no_suite_its_tier_skipped(self):
        x, y = "test_x.py", "test_y.py"
        fake = FakeGitHub()
        fake.history = "abc"
        self.call_host(fake, self.suite_reading("a", "red", x, y))
        skipped = dict(self.suite_reading("b", "green", x, y), passed_suites=[x])
        self.assertTrue(self.call_host(fake, skipped).stale)
        self.assertTrue(self.call_host(
            fake, dict(skipped, commit="c" * 40, passed_suites=[x, y])).applied)

    def test_a_host_green_told_beside_a_red_answers_only_its_own_suites(self):
        """Y is told red on B while the green on C is sent for X."""
        x, y = "test_x.py", "test_y.py"
        fake = FakeGitHub()
        fake.history = "abc"
        self.call_host(fake, self.suite_reading("a", "red", x))
        fake.before_write = lambda: self.other_host(fake, self.suite_reading("b", "red", y))
        self.call_host(fake, self.suite_reading("c", "green", x))
        again = self.other_host(fake, self.suite_reading("b", "red", y))
        self.assertTrue(again.applied)
        self.assertTrue(self.latest(fake).startswith("red "))

    def test_readings_in_any_order_settle_exactly_the_answered_reds(self):
        """Readings of three suites on ten commits arrive from two hosts and the
        hosted runs, most reds late, and a delivery can fail at any GitHub call
        and be given again. A red is settled when, and only when, every suite it
        failed has an accepted green on a later commit, or a host one on its own. A
        host red counts with the ones hosts told on its commit. A green is accepted
        only when that settles every red before it. A comment credits its host with
        exactly the suites that host read as failed."""
        settled = told = combined = 0
        for seed in range(400):
            with self.subTest(seed=seed):
                counts = self.play(random.Random(seed))
                settled, told = settled + counts[0], told + counts[1]
                combined += counts[2]
        self.assertGreater(settled, 200)
        self.assertGreater(told, 200)
        self.assertGreater(combined, 20)

    def play(self, rng):
        commits, suites = "0123456789", ("test_x.py", "test_y.py", "test_z.py")
        fails = {commit: set() for commit in commits}
        fails["0"].add(suites[0])
        for name in suites:
            for commit in rng.sample(commits[1:], 2):
                fails[commit].add(name)
        fake = FakeGitHub()
        fake.history = commits
        fake.comments[900] = []
        self.call_host(fake, self.suite_reading("0", "red", suites[0]))
        readings = [("run", commit, set(suites)) for commit in rng.sample(commits[1:], 1)]
        readings += [(host, commit, set(rng.sample(suites, rng.choice((1, 1, 2)))))
                     for host in ("one", "two") for commit in commits[1:]]
        readings.sort(key=lambda row: int(row[1]) + rng.random() * (
            12 if fails[row[1]] & row[2] else 2))
        greens, reds, counts = [], [("0", {suites[0]})], [0, 0, 0]

        def is_settled(commit, names):
            return all(any(name in passed and (later > commit or (later == commit and by != "run"))
                           for by, later, passed in greens) for name in names)

        for run_id, (source, commit, read) in enumerate(readings, 1000):
            failed = sorted(fails[commit] & read)
            if rng.random() < 0.3:
                self.give(fake, source, commit, read, failed, run_id, rng.randrange(8))
            hosts = [row["commit"][0] for row in self.rows(fake) if row["source"] == "host"]
            red = set(failed).union(*(
                row["failed_suites"] for row in self.rows(fake)
                if source != "run" and row["source"] == "host"
                and row["conclusion"] == "red" and row["commit"][0] == commit))
            update = self.give(fake, source, commit, read, failed, run_id)
            if failed and not (source == "run" and commit < max(hosts)):
                answered = is_settled(commit, red)
                reds.append((commit, red))
                self.assertEqual(update.stale, answered, (source, commit, red, greens))
                self.assertFalse(update.applied and answered)
                self.assertTrue(answered or self.latest(fake).startswith("red "))
                counts[0 if answered else 1] += 1
            elif not failed and not update.stale:
                greens.append((source, commit, set(suites) if source == "run" else {
                    name for row in self.rows(fake)
                    if row["source"] == "host" and row["conclusion"] == "green"
                    and row["commit"] == commit * 40 for name in row["failed_suites"]}))
                self.assertEqual([row for row in reds if not is_settled(*row)], [])
        writers = {tracker.writer_id(self.root): "one",
                   tracker.writer_id(self.root / "other"): "two"}
        read_by = {(source, commit): fails[commit] & read for source, commit, read in readings}
        read_by["one", "0"] = {suites[0]}
        for row in self.rows(fake):
            if row["source"] == "host" and row["conclusion"] == "red" and not row["repeat"]:
                own = read_by[writers[row["writer"]], row["commit"][0]]
                self.assertEqual(set(row["own_suites"]), own)
                counts[2] += own != set(row["failed_suites"])
        return counts

    def rows(self, fake):
        return tracker._event_rows(fake.issues[0], fake.comments[900])

    def give(self, fake, source, commit, read, failed, run_id, fails_at=None):
        """One delivery. With `fails_at`, that GitHub call is refused."""
        step = -1

        def stepped(args, **kwargs):
            nonlocal step
            step += 1
            return _done(returncode=1, stderr="refused") if step == fails_at \
                else fake(args, **kwargs)
        try:
            if source == "run":
                with patch.object(tracker.fleet_github, "run", stepped):
                    return tracker.upsert_tracker_result(
                        "fleet-tests.yml", dict(RUN, databaseId=run_id, headSha=commit * 40),
                        dict(DETAILS, failed_suites=failed), "red" if failed else "green",
                        ROOT.parent, state_dir=self.root)
            reading = dict(self.suite_reading(commit, "red" if failed else "green", *read),
                           failed_suites=failed)
            return (self.call_host if source == "one" else self.other_host)(stepped, reading)
        except tracker.MasterCiError:
            return None

    def test_a_replayed_red_leaves_the_alert_of_a_later_green_cleared(self):
        fake = FakeGitHub()
        fake.history = "abcd"
        self.call(fake)
        self.deliver(fake, "host", "b")
        alert = tracker.alert_path(self.root / "alerts", "fleet-tests.yml")
        self.assertTrue(alert.exists())
        green = {"commit": "c" * 40, "verdict": "green", "failed_suites": [],
                 "suites": ["test_one.py", "test_two.sh"]}
        self.assertTrue(self.call_host(fake, green).applied)
        self.assertEqual(self.deliver(fake, "host", "b").issue, 900)
        self.assertFalse(alert.exists())

    def test_each_state_directory_writes_under_its_own_id(self):
        first = tracker.writer_id(self.root)
        self.assertEqual(tracker.writer_id(self.root), first)
        self.assertNotEqual(tracker.writer_id(self.root / "other"), first)

    def test_two_processes_that_start_together_get_one_writer_id(self):
        write, others = tracker._write_alert, []

        def raced(path, text):
            if not others:
                others.append(pool.submit(tracker.writer_id, self.root))
                threading.Event().wait(0.2)
            write(path, text)
        with ThreadPoolExecutor(max_workers=1) as pool, \
                patch.object(tracker, "_write_alert", raced):
            first = tracker.writer_id(self.root)
            self.assertEqual(others[0].result(timeout=30), first)
        self.assertEqual(tracker.writer_id(self.root), first)

    def test_a_green_after_the_repeated_red_is_recorded(self):
        fake = FakeGitHub()
        fake.history = "abcd"
        self.call_host(fake, self.host_reading("a" * 40, "test_one.py"))
        self.call_host(fake, self.host_reading("c" * 40, "test_one.py"))
        green = dict(RUN, databaseId=703, headSha="d" * 40)
        self.assertTrue(self.upsert(fake, green, "green").applied)

    def test_a_repeat_is_recorded_once_on_the_newest_evidence(self):
        fake = FakeGitHub()
        self.call(fake)
        self.call_host(fake, self.host_reading("b" * 40, "test_one.py"))
        self.call_host(fake, self.host_reading("c" * 40, "test_one.py"))
        self.call_host(fake, self.host_reading("c" * 40, "test_one.py"))
        self.assertEqual(fake.edits, ["issues/comments/5002"])
        (comment,) = fake.comments[900]
        self.assertTrue(comment["body"].startswith(tracker._host_marker("b" * 40, "red")))
        self.assertEqual([(row["source"], row["commit"]) for row in
                          tracker._event_rows(fake.issues[0], fake.comments[900])],
                         [("run", "a" * 40), ("host", "b" * 40), ("host", "c" * 40)])

    def test_a_named_reading_repeating_hosted_suites_is_recorded_once(self):
        fake = FakeGitHub()
        self.call(fake)
        named = dict(self.host_reading("b" * 40, "test_one.py", "test_two.sh"), named_only=True)
        for _tick in range(2):
            self.assertEqual(self.call_host(fake, named).issue, 900)
        self.assertEqual(fake.edits, ["issues/900"])

    def test_a_failure_outside_the_tier_is_not_repeated_on_every_merge(self):
        fake = FakeGitHub()
        fake.history = "abc"
        for index, commit in enumerate("abc"):
            tier = {"commit": commit * 40, "verdict": "red", "failed_suites": ["test_one.py"],
                    "suites": ["test_one.py", "test_other.py"]}
            self.call_host(fake, tier)
            self.call(fake, dict(RUN, databaseId=700 + index, headSha=commit * 40))
        self.assertEqual([kind for kind, _body, _args in fake.sent], ["create", "comment"])
        self.assertEqual(fake.edits, ["issues/comments/5002"] * 4)
        wider = {"commit": "d" * 40, "verdict": "red",
                 "failed_suites": ["test_one.py", "test_other.py"],
                 "suites": ["test_one.py", "test_other.py"]}
        self.assertTrue(self.call_host(fake, wider).applied)

    def test_a_repeated_run_keeps_its_commit_and_opens_nothing_once_closed(self):
        fake = FakeGitHub()
        self.call(fake)
        again = dict(RUN, databaseId=701, headSha="b" * 40)
        self.call(fake, again)
        self.call(fake, again)
        self.assertEqual(fake.edits, ["issues/900"])
        self.assertEqual([(row["id"], row["commit"]) for row in
                          tracker._event_rows(fake.issues[0], [])],
                         [(700, "a" * 40), (701, "b" * 40)])
        fake.issues[0]["state"] = "closed"
        self.assertIsNone(self.call(fake, again))
        self.assertEqual([kind for kind, _body, _args in fake.sent], ["create"])

    def test_two_empty_read_contenders_create_exactly_one_incident(self):
        fake = FakeGitHub()
        fake.list_barrier = threading.Barrier(2)
        reading = {
            "commit": RUN["headSha"],
            "verdict": "red",
            "failed_suites": ["test_one.py"],
            "suites": ["test_one.py"],
        }

        def hosted_contender():
            return tracker.upsert_tracker(
                "fleet-tests.yml",
                RUN,
                DETAILS,
                "red",
                ROOT.parent,
                state_dir=self.root,
            )

        def host_contender():
            return tracker.apply_host_reading(
                "fleet-tests.yml",
                reading,
                ROOT.parent,
                self.root / "alerts",
                state_dir=self.root,
            ).issue

        with patch.object(tracker.fleet_github, "run", fake), ThreadPoolExecutor(
            max_workers=2
        ) as executor:
            futures = [
                executor.submit(hosted_contender),
                executor.submit(host_contender),
            ]
            results = [future.result() for future in futures]
        self.assertEqual(results, [900, 900])
        self.assertEqual(
            [kind for kind, _body, _args in fake.sent].count("create"), 1
        )

    def test_green_host_reading_needs_failed_suite_coverage(self):
        red = {
            "commit": "a" * 40,
            "verdict": "red",
            "failed_suites": ["test_one.py", "test_two.sh"],
            "suites": ["test_one.py", "test_two.sh"],
        }
        fake = FakeGitHub()
        self.call_host(fake, red)
        alert = tracker.alert_path(self.root / "alerts", "fleet-tests.yml")
        incomplete = {
            "commit": "b" * 40,
            "verdict": "green",
            "failed_suites": [],
            "suites": ["test_one.py"],
        }
        self.assertFalse(self.call_host(fake, incomplete).applied)
        self.assertTrue(alert.exists())
        complete = dict(incomplete, commit="c" * 40, suites=["test_one.py", "test_two.sh"])
        self.assertTrue(self.call_host(fake, complete).applied)
        self.assertFalse(alert.exists())
        self.assertEqual([kind for kind, _body, _args in fake.sent], ["create", "comment"])

    def test_host_green_normalizes_hosted_suite_identities(self):
        fake = FakeGitHub()
        body = (
            tracker._workflow_marker("fleet-tests.yml")
            + "\n"
            + tracker._evidence("fleet-tests.yml", RUN, DETAILS, "red")
        )
        fake.issues.append(issue(body=body))
        alert = tracker.alert_path(self.root / "alerts", "fleet-tests.yml")
        tracker._write_alert(alert, tracker.render_alert("fleet-tests.yml", RUN, 900))
        green = {
            "commit": "b" * 40,
            "verdict": "green",
            "failed_suites": [],
            "suites": ["test_one.py", "test_two.sh"],
        }
        update = self.call_host(fake, green)
        self.assertTrue(update.applied)
        self.assertFalse(update.stale)
        self.assertFalse(alert.exists())

    def test_host_green_cannot_cover_red_evidence_without_named_suites(self):
        details = dict(DETAILS, failed_suites=[])
        body = (
            tracker._workflow_marker("fleet-tests.yml")
            + "\n"
            + tracker._evidence("fleet-tests.yml", RUN, details, "red")
        )
        fake = FakeGitHub([issue(body=body)])
        alert = tracker.alert_path(self.root / "alerts", "fleet-tests.yml")
        tracker._write_alert(alert, tracker.render_alert("fleet-tests.yml", RUN, 900))
        green = {
            "commit": "b" * 40,
            "verdict": "green",
            "failed_suites": [],
            "suites": ["test_one.py"],
        }
        update = self.call_host(fake, green)
        self.assertTrue(update.stale)
        self.assertTrue(alert.exists())
        self.assertEqual(fake.sent, [])

    def test_green_without_an_open_tracker_clears_the_standing_alert(self):
        fake = FakeGitHub()
        alert = tracker.alert_path(self.root / "alerts", "fleet-tests.yml")
        tracker._write_alert(alert, tracker.render_alert("fleet-tests.yml", RUN, 900))
        green = {
            "commit": "b" * 40,
            "verdict": "green",
            "failed_suites": [],
            "suites": ["test_one.py"],
        }
        update = self.call_host(fake, green)
        self.assertFalse(update.applied)
        self.assertFalse(update.stale)
        self.assertFalse(alert.exists())

    def test_incident_lock_is_process_lifetime_exclusive(self):
        lock_path = tracker._TrackerLock("fleet-tests.yml", self.root, 0).path
        lock_path.parent.mkdir(parents=True)
        lock_path.touch()
        with tracker._TrackerLock("fleet-tests.yml", self.root, 0):
            with self.assertRaises(tracker.MasterCiError):
                with tracker._TrackerLock("fleet-tests.yml", self.root, 0):
                    pass
        self.assertEqual(self.call(FakeGitHub()), 900)

    def test_retry_after_create_reuses_the_incident(self):
        fake = FakeGitHub()
        self.assertEqual(self.call(fake), 900)
        self.assertEqual(self.call(fake), 900)
        self.assertEqual(
            [kind for kind, _body, _args in fake.sent].count("create"), 1
        )

    def test_inherited_evidence_lists_shared_and_head_only_suites(self):
        reader = fleet_gate_reader.GateReader(tracker.ENGINE_REPO)

        def gh_api(path):
            if "/jobs" in path:
                return {"jobs": [{"id": int(path.split("/runs/")[1].split("/")[0])}]}
            job = int(path.split("/check-runs/")[1].split("/")[0])
            return [{"title": tracker.SUITES_ANNOTATION_TITLE, "message": messages[job]}]

        for head, master, expected in (
                ("test_one.py@1 test_two.sh@2", "test_one.py@9",
                 ["  - Also red on master: `test_one.py@1`",
                  "  - Red only on this head: `test_two.sh@2`"]),
                ("test_one.py@1", "test_one.py@1",
                 ["  - Also red on master: `test_one.py@1`", "  - Red only on this head: none"])):
            messages = {1: head, 2: master}
            reader.suites.clear()
            with self.subTest(head=head), patch.object(fleet_gate_reader, "gh_api", gh_api):
                split = reader.suite_split({"id": 1}, {"id": 2})
                self.assertEqual(tracker.suite_split_lines(*split), expected)


class MarkerAuthors(unittest.TestCase):
    """The lane reads its state only from what the fleet wrote."""

    MARKER = "<!-- fleet-master-ci run=77 conclusion=green -->"
    OWNER = {"user": {"login": "jakildev", "type": "User"}, "author_association": "OWNER"}

    @staticmethod
    def person(association):
        return {"user": {"login": "someone-else", "type": "User"},
                "author_association": association}

    def others(self):
        return [self.person("NONE"), self.person("MEMBER"), self.person("COLLABORATOR"),
                {}, {"user": None}]

    def test_a_run_marker_counts_only_from_the_fleet(self):
        def events(author):
            rows = tracker._event_rows({"body": ""}, [{"body": self.MARKER, **author}])
            return [(row["id"], row["conclusion"]) for row in rows]

        for author in (self.OWNER, FLEET_APP):
            with self.subTest(author=author):
                self.assertEqual(events(author), [(77, "green")])
        actions = {"user": {"login": "github-actions[bot]", "type": "Bot"},
                   "performed_via_github_app": {"owner": {"login": "github"}}}
        for author in [*self.others(), actions]:
            with self.subTest(author=author):
                self.assertEqual(events(author), [])

    def test_only_an_issue_the_fleet_opened_is_a_tracker(self):
        def found(author):
            row = {"number": 5, "state": "open",
                   "body": tracker._workflow_marker("fleet-tests.yml"), **author}
            with patch.object(tracker, "_rest_list", return_value=[row]):
                return [item["number"] for item in tracker._trackers("fleet-tests.yml")]

        for author in (self.OWNER, OPENED_BY_APP):
            with self.subTest(author=author):
                self.assertEqual(found(author), [5])
        for author in self.others():
            with self.subTest(author=author):
                self.assertEqual(found(author), [])


if __name__ == "__main__":
    unittest.main()
