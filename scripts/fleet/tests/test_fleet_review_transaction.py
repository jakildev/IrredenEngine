"""Tests for fleet_review_transaction.py against a stateful fake GitHub.

Every arm asserts what the PR carries afterwards: reviews, labels, and the
writes made. The edge itself is applied by a stand-in for fleet-transition
that edits the fake's labels from the same state-machine file.
"""
import argparse
import contextlib
import copy
import functools
import io
import itertools
import json
import os
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
sys.path.insert(0, str(HERE.parent))
if not (HERE.parent / "fleet_review_transaction.py").exists():
    print("SKIP: fleet_review_transaction.py missing", file=sys.stderr)
    sys.exit(3)

import fake_review_github as fake  # noqa: E402
import fleet_launch_admission  # noqa: E402
import fleet_review_replay as replay  # noqa: E402
import fleet_review_transaction as tx  # noqa: E402
from test_fleet_github import make_gh  # noqa: E402

HEAD, NEXT_HEAD = "a" * 40, "b" * 40
CLAIM = "fleet:reviewing-mac-pool-1"
EDGE = "verdict-needs-fix"
TEXT = ("## Review\n\n**Verdict:** needs-fix\n\nBroken.\n\n"
        "<!-- fleet-review dispatch=d1 agent=pool-1 -->\nReviewed by Claude")

APPROVE_TEXT = TEXT.replace("needs-fix", "approve")
BEFORE = ["fleet:changes-made", "fleet:needs-opus-recheck"]
EDGE_LABELS = functools.cache(tx.edge_labels)
with open(tx.state_machine_path(), encoding="utf-8") as _handle:
    ADD_FIRST = {t["name"] for t in json.load(_handle)["transitions"] if t.get("add_first")}


class Died(BaseException):
    """The pane's process ending at this point."""


class TransactionCase(unittest.TestCase):
    def setUp(self):
        self.state = fake.new_state(
            head=HEAD, labels=[*BEFORE, CLAIM])
        for name in BEFORE:
            self.state["events"].append({"id": len(self.state["events"]) + 1, "event": "labeled",
                                         "label": {"name": name}})
        self.transitions = []
        self.die_at = None
        self.beside = lambda: None
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.body = Path(tmp.name) / "body.md"
        self.body.write_text(TEXT, encoding="utf-8")
        for target, name, value in ((tx.fleet_github, "run", self.gh),
                                    (tx.subprocess, "run", self.transition),
                                    (tx, "edge_labels", EDGE_LABELS)):
            patcher = mock.patch.object(target, name, value)
            patcher.start()
            self.addCleanup(patcher.stop)

    def gh(self, args, env=None, input=None, **_kw):
        self.assertEqual(env["FLEET_GH_IDENTITY"], "user", "read outside the user identity")
        self.assertNotIn("GH_TOKEN", env)
        code, out, err = fake.call(self.state, list(args), input)
        self._maybe_die("gh", args)
        return subprocess.CompletedProcess(args, code, out, err)

    def transition(self, argv, **_kw):
        self.transitions.append(argv[2])
        self._maybe_die("before-edge", argv)
        add, remove = tx.edge_labels(argv[2])
        # As over REST: one call adds every label, one call removes each.
        steps = [[(name, False)] for name in sorted(remove & set(self.state["labels"]))]
        steps.insert(0 if argv[2] in ADD_FIRST else len(steps), [(name, True) for name in add])
        for step in steps:
            for name, on in step:
                fake.set_label(self.state, name, on)
            self._maybe_die("half-edge", argv)
        self._maybe_die("after-edge", argv)
        self.beside()
        return subprocess.CompletedProcess(argv, 0, "", "")

    def _maybe_die(self, point, args):
        if self.die_at and self.die_at(point, args):
            self.die_at = None
            raise Died

    def submit(self, **over):
        args = argparse.Namespace(**{**dict(
            repo=fake.REPO, pr=7, head=HEAD, edge=EDGE, body_file=str(self.body), dispatch="d1",
            agent="pool-1", host="mac", transition_bin="fleet-transition", dry_run=False), **over})
        return self._run(tx.submit, args)

    def recover(self, dry_run=False):
        return self._run(tx.recover, argparse.Namespace(
            repo=fake.REPO, pr=7, dry_run=dry_run, agent="pool-1", host="mac",
            transition_bin="fleet-transition"))

    def _run(self, function, args):
        self.said = io.StringIO()
        with contextlib.redirect_stderr(self.said):
            try:
                return function(args, sleep=lambda _s: None)
            except tx.Stop as stop:
                print(stop, file=self.said)
                return stop.code

    def pending(self):
        return [r for r in self.state["reviews"] if r["state"] == "PENDING"]

    def published(self):
        return [r for r in self.state["reviews"] if r["state"] != "PENDING"]

    def edge_events(self):
        return [(e["event"], e["label"]["name"]) for e in self.state["events"]
                if e["id"] > 100 and e["label"]["name"] != CLAIM]

    def assertLanded(self, transitions=1):
        self.assertEqual(self.pending(), [])
        self.assertEqual([r["state"] for r in self.published()], ["COMMENTED"])
        self.assertEqual(replay.journal_text(self.published()[0]["body"]), TEXT)
        self.assertEqual(len(self.transitions), transitions)
        self.assertIn("fleet:needs-fix", self.state["labels"])
        self.assertEqual(sorted(self.edge_events()),
                         [("labeled", "fleet:needs-fix"), ("unlabeled", "fleet:changes-made"),
                          ("unlabeled", "fleet:needs-opus-recheck")])

    def assertRetracted(self):
        """The new head carries neither the review nor any trace of its edge."""
        self.assertEqual(self.state["head"], NEXT_HEAD)
        self.assertEqual(self.state["reviews"], [])
        self.assertEqual(sorted(self.state["labels"]), sorted([*BEFORE, CLAIM]))

    def interrupt(self, point):
        """Run submit until `point` and end the process there."""
        self.die_at = point
        with self.assertRaises(Died):
            self.submit()
        self.assertEqual(self.published(), [], "nothing public before the edge is proved")


def writes(method, suffix=""):
    """Matches the gh write `method .../reviews<suffix>` once it has happened."""
    return lambda point, args: (point == "gh" and args[:3] == ["api", "-X", method]
                                and (args[3].endswith(suffix) if suffix
                                     else not args[3].endswith("/events")))


class Budget(TransactionCase):
    ANSWER = "## Still blocks\nThe missing guard.\n## Does not block\nStyle."

    def seed(self, count):
        self.state["reviews"] = [
            dict(id=i, user={"login": "jakildev"}, author_association="OWNER",
                 commit_id=str(i) * 40, state="COMMENTED", body=TEXT,
                 submitted_at="2026-01-01T00:00:00Z") for i in range(1, count + 1)]
        self.state["comments"] = []

    def rule(self, choice="bound", text=ANSWER):
        answer = self.body.with_name("answer")
        answer.write_text(text, encoding="utf-8")
        return self._run(tx.rule, argparse.Namespace(
            repo=fake.REPO, pr=7, choice=choice, body_file=str(answer),
            transition_bin="fleet-transition", dry_run=False))

    def test_distinct_published_heads_only(self):
        self.seed(1)
        first = self.published()[0]
        for changes in ({}, {"state": "PENDING"}, {"state": "DISMISSED"},
                        {"body": APPROVE_TEXT}, {"user": {"login": "outside"}},
                        {"submitted_at": ""}, {"body": "smoke failed"}):
            row = dict(first, commit_id=NEXT_HEAD) if changes else first
            self.assertEqual(replay.round_count([first, {**row, **changes}]), 1)
        fake.set_label(self.state, "fleet:needs-fix")
        fake.set_label(self.state, "fleet:needs-fix", False)
        self.assertEqual(self.submit(), 0)
        self.assertEqual(self.transitions, [EDGE])

    def test_replay_event_suppresses_a_second_park(self):
        self.seed(4)
        self.assertEqual(len(replay.blocking_reviews(self.published())), 4)
        event = {"event": "labeled", "label": {"name": "fleet:design-blocked"},
                 "created_at": "2026-01-02"}
        self.assertFalse(replay.replay_pending({
            "fleet_review_at": "2026-01-01",
            "verdict_event_at": replay.newest_verdict_event([event])
        }))

    def test_third_round_requires_notice_before_writes(self):
        self.seed(2)
        for prefix in ("", "Intro\nThird round", "Third rounding"):
            self.body.write_text(prefix + "\n" + TEXT, encoding="utf-8")
            self.assertEqual(self.submit(), 2)
            for phrase in ("Third round", "last round", "every remaining", "ruling"):
                self.assertIn(phrase, self.said.getvalue())
            self.assertEqual((self.transitions, self.state["log"]), ([], []))
        self.body.write_text("### **Third round** — final\n" + TEXT, encoding="utf-8")
        self.assertEqual(self.submit(), 0)
        self.assertEqual(self.transitions, [EDGE])

    def test_owner_answer_reopens_one_round(self):
        self.seed(3)
        self.assertEqual(self.submit(), 0)
        self.assertEqual(self.transitions, ["verdict-over-budget"])
        self.assertEqual(self.rule(), 0)
        for i, edge in enumerate([EDGE, "verdict-over-budget-owner", EDGE], 1):
            self.state["head"] = str(i + 4) * 40
            self.assertEqual(self.submit(head=self.state["head"]), 0)
            self.assertEqual(self.transitions[-1], edge)
            if i == 2:
                self.assertIn("fleet:needs-human", self.state["labels"])
                self.assertEqual(self.rule(), 2)
                fake.set_label(self.state, "fleet:needs-human", False)
                self.assertEqual(self.rule("split"), 0)
        self.assertEqual(len(self.state["comments"]), 2)

    def over_budget(self, owner):
        """Seed a PR whose next needs-fix takes the owner's route or the
        answerer's, and return its published count."""
        self.setUp()
        self.seed(3)
        self.edge = "verdict-over-budget-owner" if owner else "verdict-over-budget"
        if owner:
            self.seed(4)
            fake.set_label(self.state, "fleet:design-blocked")
            self.assertEqual(self.rule("replace"), 0)
            self.state["reviews"].append(dict(self.published()[-1], id=5, commit_id=NEXT_HEAD))
        return len(self.published())

    def sweep(self, run, finish, check):
        initial = copy.deepcopy(self.state)
        points = []
        self.die_at = lambda point, args: points.append(point)
        self.assertEqual(run(), 0)
        self.assertIn("after-edge", points)
        for index in range(len(points)):
            with self.subTest(point=points[index], index=index):
                self.state = copy.deepcopy(initial)
                self.transitions.clear()
                calls = iter(range(len(points)))
                self.die_at = lambda *_: next(calls) == index
                with self.assertRaises(Died):
                    run()
                finish()
                check()

    def test_interrupted_routes(self):
        for owner in (False, True):
            for via_replay in (False, True):
                count = self.over_budget(owner)

                def finish():
                    if via_replay and self.recover() != tx.NO_JOURNAL:
                        return
                    self.assertEqual(self.submit(), 0)

                def check():
                    self.assertEqual(len(self.published()), count + 1)
                    self.assertFalse(self.pending())
                    self.assertEqual(self.edge_events().count(("labeled", "fleet:design-blocked")),
                                     1 + int(owner))
                    self.assertNotIn("fleet:needs-fix", self.state["labels"])
                    self.assertIn("fleet:wip", self.state["labels"])
                    self.assertEqual("fleet:needs-human" in self.state["labels"], owner)

                self.sweep(self.submit, finish, check)

    # One edit by a person: the label, and whether it goes on or comes off.
    EDITS = [(label, on) for label in (
        "human:re-review", "fleet:changes-made", "fleet:approved", "fleet:needs-fix",
        "fleet:design-blocked", "fleet:design-unblocked", "fleet:wip", "fleet:needs-gl-host",
        "fleet:needs-human") for on in (True, False)]
    PUSHED = "9" * 40

    def starts(self):
        """(name, published count) of each start, with the state set to it."""
        for owner, extra in itertools.product(
                (False, True), ((), ("fleet:approved", "human:re-review"), ("fleet:wip",),
                                ("fleet:needs-fix", "human:re-review"))):
            count = self.over_budget(owner)
            for label in extra:
                fake.set_label(self.state, label)
            yield f"{self.edge} {extra}", count

    def act(self, *acts):
        for act in acts:
            if act == "push":
                self.state["head"] = self.PUSHED
            elif act:
                fake.set_label(self.state, *act, "evin-other")

    def check_serial(self, start, count, acts):
        """The run ends as if the submission had finished at one moment among
        the people's acts, or had never started. Returns which."""
        self.assertEqual(self.pending(), [])
        add, remove = tx.edge_labels(self.edge)

        def labels(landed_at):
            live = set(start["labels"])
            for index, act in enumerate([*acts, None]):
                if index == landed_at:
                    live = live - remove | add
                if act and act != "push":
                    live = live | {act[0]} if act[1] else live - {act[0]}
            return sorted(live)

        ends = sorted(self.state["labels"])
        if len(self.published()) == count:
            self.assertEqual(ends, labels(None))
            return "withdrawn"
        self.assertEqual(len(self.published()), count + 1)
        self.assertEqual(self.published()[-1]["commit_id"], HEAD)
        self.assertIn(ends, [labels(at) for at in range(len(acts) + 1)])
        return "published"

    def points_of(self, run):
        """Every point `run` passes, leaving the state as it was."""
        start, points = copy.deepcopy(self.state), []
        self.die_at = lambda point, args: points.append(point)
        self.assertEqual(run(), 0)
        self.die_at, self.state = None, start
        return points

    def at(self, index, acts, dies):
        """Let `acts` happen once the run has passed `index` points."""
        calls = itertools.count()

        def reached(*_):
            if next(calls) != index:
                return False
            self.act(*acts)
            return dies

        self.die_at = reached

    def finish(self, via_replay):
        if via_replay:
            code = self.recover()
            if code != tx.NO_JOURNAL:
                self.assertEqual(code, 0, self.said.getvalue())
                return
        standing = bool(self.pending())
        code = self.submit()
        finished = self.state["head"] == HEAD or standing and self.landed()
        self.assertEqual(code, 0 if finished else 6, self.said.getvalue())

    def landed(self):
        return any(replay.has_journal(r["body"]) for r in self.published())

    def test_an_edit_and_a_push_at_any_point_leave_a_whole_submission_or_none(self):
        """After each call of a routed submit that ends there or runs on, a
        person edits a label, pushes, or both. One retry or replay follows."""
        for name, count in self.starts():
            start, points = copy.deepcopy(self.state), self.points_of(self.submit)
            self.assertIn("half-edge", points)
            outcomes = set()
            for edit, push, dies, via_replay, index in itertools.product(
                    (None, *self.EDITS), ((), ("push",)), (True, False), (True, False),
                    range(len(points))):
                with self.subTest(name, edit=edit, push=push, dies=dies, via_replay=via_replay,
                                  index=index, point=points[index]):
                    self.state = copy.deepcopy(start)
                    acts = (edit, *push)
                    self.at(index, acts, dies)
                    with contextlib.suppress(Died):
                        self.submit()
                    self.die_at = None
                    self.assertEqual(tx.live_pending(fake.REPO, 7) is not None,
                                     bool(self.pending()))
                    if dies or self.pending():
                        self.finish(via_replay)
                    outcomes.add(self.check_serial(start, count, acts))
            self.assertEqual(outcomes, {"published", "withdrawn"})

    def test_a_recovery_met_by_more_edits_or_its_own_end_is_finished_by_the_next(self):
        for name, count in self.starts():
            start = copy.deepcopy(self.state)
            for stop, first, dies in itertools.product(
                    (writes("POST"), lambda p, _a: p == "before-edge",
                     lambda p, _a: p == "half-edge", lambda p, _a: p == "after-edge",
                     writes("PUT")),
                    ((), ("push",), (("fleet:needs-human", True),), (("fleet:approved", False),),
                     (("human:re-review", True), "push")),
                    (True, False)):
                self.state = copy.deepcopy(start)
                self.die_at = stop
                with self.assertRaises(Died):
                    self.submit()
                self.act(*first)
                stopped, points = copy.deepcopy(self.state), self.points_of(self.recover)
                for index, more in itertools.product(range(len(points)), (
                        (), ("push",), (("fleet:design-blocked", False),),
                        (("fleet:needs-human", True),), (("fleet:approved", True),))):
                    with self.subTest(name, first=first, more=more, dies=dies, index=index):
                        self.state = copy.deepcopy(stopped)
                        self.at(index, more, dies)
                        with contextlib.suppress(Died):
                            self.assertEqual(self.recover(), 0, self.said.getvalue())
                        self.die_at = None
                        if self.pending():
                            self.assertEqual(self.recover(), 0, self.said.getvalue())
                        self.check_serial(start, count, (*first, *more))

    def test_a_park_cut_off_between_removals_leaves_the_new_head_to_no_other_lane(self):
        """Whatever the edge still had to remove, the pushed head is parked with
        its findings: not reviewed again, and not sent to its author."""
        for owner, trigger, via_replay in itertools.product(
                (False, True), ("human:re-review", "fleet:changes-made"), (True, False)):
            count = self.over_budget(owner)
            fake.set_label(self.state, "fleet:changes-made", False)
            for label in ("fleet:needs-fix", trigger):
                fake.set_label(self.state, label)
            start, points = copy.deepcopy(self.state), self.points_of(self.submit)
            stops = [at for at, point in enumerate(points) if point == "half-edge"]
            _add, remove = tx.edge_labels(self.edge)
            self.assertEqual(len(stops), 1 + len(remove & set(start["labels"])))
            for index in stops:
                with self.subTest(owner=owner, trigger=trigger, via_replay=via_replay,
                                  index=index):
                    self.state = copy.deepcopy(start)
                    self.at(index, ("push",), True)
                    with self.assertRaises(Died):
                        self.submit()
                    self.finish(via_replay)
                    self.assertEqual(self.check_serial(start, count, ("push",)), "published")
                    labels = set(self.state["labels"]) - {CLAIM}
                    self.assertIn("fleet:design-blocked", labels)
                    self.assertNotIn("fleet:needs-fix", labels)
                    self.assertIsNotNone(fleet_launch_admission.review_refusal(
                        labels, fleet_launch_admission.SONNET_LANE))

    def test_an_interrupted_route_of_a_review_without_a_journal_is_parked_or_untouched(self):
        self.seed(4)
        self.state["head"] = "4" * 40
        fake.set_label(self.state, "fleet:needs-fix")
        before = sorted(self.state["labels"])

        def finish():
            blocked = "fleet:design-blocked" in self.state["labels"]
            self.assertTrue(blocked or sorted(self.state["labels"]) == before)
            self.assertEqual(self.recover(), 0)

        def check():
            self.assertEqual(len(self.published()), 4)
            self.assertEqual(set(self.state["labels"]),
                             {"fleet:design-blocked", "fleet:wip", CLAIM})

        self.sweep(self.recover, finish, check)

    def test_a_new_heads_review_waits_for_the_stale_park_then_lands(self):
        for owner in (False, True):
            count = self.over_budget(owner)
            self.die_at = lambda point, _a: point == "after-edge"
            with self.assertRaises(Died):
                self.submit()
            self.act("push")
            parked = copy.deepcopy(self.state)
            self.assertEqual(self.recover(dry_run=True), 0)
            self.assertEqual(self.state, parked)
            self.body.write_text(TEXT.replace("d1", "d2"), encoding="utf-8")
            self.assertEqual(self.submit(head=self.PUSHED, dispatch="d2"), 7)
            self.assertIn("verdict-replay finishes it", self.said.getvalue())
            self.assertEqual(self.recover(), 0)
            self.assertEqual(self.submit(head=self.PUSHED, dispatch="d2"), 0)
            self.assertEqual([r["commit_id"] for r in self.published()[count:]],
                             [HEAD, self.PUSHED])

    def test_a_dispatch_that_rewrites_its_review_finishes_its_park_first(self):
        for stop in (writes("POST"), lambda point, _a: point == "after-edge", writes("PUT")):
            for text in (TEXT.replace("Broken", "Still broken"), APPROVE_TEXT):
                count = self.over_budget(False)
                self.die_at = stop
                with self.assertRaises(Died):
                    self.submit()
                self.body.write_text(text, encoding="utf-8")
                self.assertEqual(self.submit(edge=replay.verdict_edge(text)[0]), 0)
                self.assertEqual(self.pending(), [])
                self.assertEqual([replay.journal_text(r["body"])
                                  for r in self.published()[count:]], [TEXT, text])
                self.assertIn("fleet:design-blocked", self.state["labels"])

    def test_a_draft_whose_labels_never_matched_its_cursor_is_withdrawn(self):
        for label, via_replay in itertools.product(
                ("human:re-review", "fleet:wip", "fleet:needs-opus-recheck"), (True, False)):
            with self.subTest(label=label, via_replay=via_replay):
                count = self.over_budget(False)
                on = label not in self.state["labels"]
                stale = sorted(set(BEFORE) & set(self.state["labels"]))
                fake.set_label(self.state, label, on)
                real = tx.snapshot
                with mock.patch.object(tx, "snapshot", lambda *a: (real(*a)[0], stale)):
                    self.die_at = writes("POST")
                    with self.assertRaises(Died):
                        self.submit()
                labels = sorted(self.state["labels"])
                self.assertEqual(self.recover() if via_replay else self.submit(), 0)
                self.assertEqual((len(self.published()), self.pending()), (count, []))
                self.assertEqual((sorted(self.state["labels"]), self.transitions), (labels, []))

    def test_labels_read_behind_their_events_do_not_reach_the_draft(self):
        self.over_budget(False)
        stale = list(self.state["labels"])
        fake.set_label(self.state, "human:re-review")
        real, answers = tx.PullRequest.head_and_labels, [stale, stale]
        with mock.patch.object(tx.PullRequest, "head_and_labels", lambda pull: (
                (HEAD, answers.pop()) if answers else real(pull))):
            self.assertEqual(self.submit(), 0)
        journal = replay.parse_journal(self.published()[-1]["body"])
        self.assertIn("human:re-review", journal["labels"])

    def test_events_read_behind_a_park_never_withdraw_it(self):
        for push, labels_too in itertools.product(((), ("push",)), (False, True)):
            with self.subTest(push=push, labels_too=labels_too):
                count = self.over_budget(False)
                start = copy.deepcopy(self.state)
                self.die_at = lambda point, _a: point == "after-edge"
                with self.assertRaises(Died):
                    self.submit()
                self.act(*push)
                pull, real = tx.PullRequest, tx.PullRequest.head_and_labels
                behind = [1] * (1 if labels_too else tx.SETTLE_READS)
                events = pull.events
                with mock.patch.object(pull, "events", lambda p: (
                        start["events"] if behind and behind.pop() else events(p))), \
                        mock.patch.object(pull, "head_and_labels", lambda p: (
                            real(p)[0], start["labels"] if behind and labels_too
                            else real(p)[1])):
                    code = self.recover()
                if not labels_too:
                    self.assertEqual((code, len(self.pending())), (1, 1))
                    code = self.recover()
                self.assertEqual(code, 0)
                self.assertEqual(self.check_serial(start, count, push), "published")

    def test_a_repeat_review_of_a_ruled_head_spends_no_round(self):
        self.seed(4)
        fake.set_label(self.state, "fleet:design-blocked")
        self.assertEqual(self.rule(), 0)
        for head, edge in (("4", EDGE), ("2", EDGE), ("5", EDGE), ("5", EDGE), ("4", EDGE),
                           ("6", "verdict-over-budget-owner")):
            self.state["head"] = head * 40
            text = TEXT.replace("d1", f"d{len(self.state['reviews'])}")
            self.body.write_text(text, encoding="utf-8")
            self.assertEqual(self.submit(
                head=self.state["head"], dispatch=replay.provenance(text)["dispatch"]), 0)
            self.assertEqual(self.transitions[-1], edge, head)

    def test_every_short_history_counts_new_heads_only(self):
        """Each history is heads 1 to 3 blocked, then any five of: a review of
        one of six heads, or a ruling once the budget is spent."""
        pull = tx.PullRequest(fake.REPO, 7)
        self.seed(3)
        seeded = self.published()
        seen_edges = set()
        for history in itertools.product("234567R", repeat=5):
            reviews, known, ruled, answers = list(seeded), set("123"), None, {}
            for step in history:
                if step == "R":
                    if len(known) > replay.LAST_ROUND:
                        answers[reviews[-1]["id"]], ruled = "ruling", set(known)
                    continue
                new = (known | {step}) - (ruled or set())
                expected = (EDGE if len(known | {step}) <= 3 or ruled and len(new) <= 1
                            else "verdict-over-budget" if ruled is None
                            else "verdict-over-budget-owner")
                with mock.patch.object(tx, "rulings", lambda _pull: answers):
                    edge = tx.budget_edge(pull, reviews, step * 40)
                self.assertEqual(edge, expected, (history, step))
                seen_edges.add(edge)
                known.add(step)
                reviews.append(dict(seeded[0], id=len(reviews) + 1, commit_id=step * 40))
        self.assertEqual(seen_edges, {EDGE, *replay.ROUTES})

    def test_interrupted_ruling(self):
        self.seed(4)
        fake.set_label(self.state, "fleet:design-blocked")

        def check():
            self.assertEqual(len(self.state["comments"]), 1)
            self.assertIn("choice=bound", self.state["comments"][0]["body"])
            self.assertEqual(self.edge_events().count(("labeled", "fleet:design-unblocked")), 1)

        self.sweep(self.rule, self.rule, check)

    def test_interrupted_ruling_finished_in_other_words(self):
        self.seed(4)
        fake.set_label(self.state, "fleet:design-blocked")
        other = self.ANSWER.replace("guard", "check")
        results = []

        def finish():
            blocked = "fleet:design-blocked" in self.state["labels"]
            results.append(self.rule("split", other))
            self.assertEqual(results[-1], 0 if blocked else 2)

        def check():
            newest = tx.rulings(tx.PullRequest(fake.REPO, 7))[4]
            self.assertIn("choice=bound" if results[-1] else "choice=split", newest)
            self.assertNotIn("fleet:design-blocked", self.state["labels"])
            self.assertEqual(self.edge_events().count(("labeled", "fleet:design-unblocked")), 1)

        self.sweep(self.rule, finish, check)
        self.assertEqual(set(results), {0, 2})

    def test_second_design_block_gets_its_own_answer_but_no_extra_round(self):
        self.seed(4)
        fake.set_label(self.state, "fleet:design-blocked")
        self.assertEqual(self.rule(), 0)
        fake.set_label(self.state, "fleet:design-unblocked", False)
        fake.set_label(self.state, "fleet:design-blocked")
        self.assertEqual(self.rule("replace"), 0)
        self.assertEqual(len(self.state["comments"]), 2)
        self.assertNotIn("fleet:design-blocked", self.state["labels"])
        for i, edge in ((5, EDGE), (6, "verdict-over-budget-owner")):
            self.state["head"] = str(i) * 40
            self.assertEqual(self.submit(head=self.state["head"]), 0)
            self.assertEqual(self.transitions[-1], edge)

    def test_ruling_guards(self):
        self.seed(3)
        fake.set_label(self.state, "fleet:design-blocked")
        self.assertEqual(self.rule(), 2)
        self.seed(4)
        for text in ("", "## Still blocks\nA", "## Still blocks\n## Does not block\nB"):
            self.assertEqual(self.rule(text=text), 2)
        self.state["reviews"].append(dict(self.published()[0], state="PENDING"))
        self.assertEqual(self.rule(), 2)
        self.state["reviews"].pop()
        self.state["viewer"] = "outside"
        self.assertEqual(self.rule(), 2)
        self.state["viewer"] = "jakildev"
        fake.set_label(self.state, "fleet:design-blocked", False)
        self.assertEqual(self.rule(), 2)
        self.assertEqual((self.state["log"], self.transitions), ([], []))

    def test_failed_reads_and_lost_ruling(self):
        self.seed(4)
        fake.set_label(self.state, "fleet:design-blocked")
        for run in (self.submit, self.rule):
            for endpoint in ("reviews", "comments"):
                self.state["faults"] = [{"match": "GET " + endpoint, "mode": "fail"}]
                self.assertEqual(run(), 1)
                self.assertFalse(self.state["log"])
        self.state["faults"] = [{"match": "POST comments", "mode": "fail"}]
        self.assertEqual(self.rule(), 1)
        self.assertFalse(self.transitions)
        self.state["faults"] = [{"match": "POST comments", "mode": "lost"}]
        self.assertEqual(self.rule(), 0)
        self.state["comments"][0]["user"]["login"] = "outside"
        self.assertEqual(self.submit(), 0)
        self.assertEqual(self.transitions[-1], "verdict-over-budget")

    def test_a_head_that_moves_under_the_edge_keeps_the_findings(self):
        self.seed(3)
        pull = tx.PullRequest(fake.REPO, 7)
        self.assertEqual(tx.budget_edge(pull, self.published(), HEAD, TEXT),
                         "verdict-over-budget")
        self.assertEqual(tx.rulings(pull), {})
        self.beside = lambda: self.state.update(head=NEXT_HEAD)
        self.assertEqual(self.submit(), 0)
        self.assertEqual([r["commit_id"] for r in self.published()[3:]], [HEAD])
        self.assertIn("fleet:design-blocked", self.state["labels"])


class Submit(TransactionCase):
    def test_one_review_one_edge_published_last(self):
        self.assertEqual(self.submit(), 0)
        self.assertLanded()
        self.assertEqual(self.state["log"], ["POST reviews", "PUT reviews", "POST reviews"])
        journal = replay.parse_journal(self.published()[0]["body"])
        self.assertEqual((journal["phase"], journal["cursor"]), ("edge-proven", {"id": 2, "n": 2}))
        self.assertEqual(len(journal["suffix"]), 3)

    def test_the_edge_is_applied_only_under_a_standing_pending_review(self):
        self.die_at = lambda point, _a: point == "before-edge"
        with self.assertRaises(Died):
            self.submit()
        self.assertEqual(replay.parse_journal(self.pending()[0]["body"])["phase"], "prepared")

    def test_without_the_claim_no_edge_lands(self):
        fake.set_label(self.state, CLAIM, False)
        self.assertEqual(self.submit(), 1)
        self.assertEqual((self.transitions, self.published()), ([], []))

    def test_a_failed_create_leaves_neither_review_nor_edge(self):
        self.state["faults"] = [{"match": "POST reviews", "mode": "fail"}]
        self.assertEqual(self.submit(), 1)
        self.assertEqual((self.state["reviews"], self.transitions), ([], []))

    def test_a_lost_answer_is_reconciled_to_one_review_and_one_edge(self):
        for lost in ("POST reviews", "PUT reviews", "EVENTS"):
            with self.subTest(lost):
                self.setUp()
                if lost == "EVENTS":
                    self.state["faults"] = [{"match": "POST reviews", "mode": "ok"},
                                            {"match": "POST reviews", "mode": "lost"}]
                else:
                    self.state["faults"] = [{"match": lost, "mode": "lost"}]
                self.assertEqual(self.submit(), 0)
                self.assertLanded()

    def test_a_failed_later_write_resumes_without_a_second_edge(self):
        for fault in ([{"match": "PUT reviews", "mode": "fail"}],
                      [{"match": "POST reviews", "mode": "ok"},
                       {"match": "POST reviews", "mode": "fail"}]):
            with self.subTest(fault[-1]["match"]):
                self.setUp()
                self.state["faults"] = fault
                self.assertEqual(self.submit(), 1)
                self.assertEqual(self.published(), [])
                self.assertEqual(self.submit(), 0)
                self.assertLanded()

    def test_a_second_submit_after_success_writes_nothing(self):
        self.submit()
        self.state["log"] = []
        self.assertEqual(self.submit(), 0)
        self.assertEqual(self.state["log"], [])
        self.assertLanded()

    def test_another_verdict_beside_the_edge_withdraws_the_review(self):
        self.beside = lambda: fake.set_label(self.state, "fleet:approved")
        self.assertEqual(self.submit(), 0)
        self.assertEqual(self.state["reviews"], [])
        self.assertIn("fleet:approved", self.state["labels"])

    def test_a_moved_head_publishes_nothing(self):
        self.state["head"] = NEXT_HEAD
        self.assertEqual(self.submit(), 6)
        self.assertEqual((self.state["reviews"], self.transitions), ([], []))

    def test_a_head_that_moves_after_the_edge_stays_unpublished(self):
        self.state["faults"] = [{"match": "PUT reviews", "mode": "ok",
                                 "then": [["head", NEXT_HEAD]]}]
        self.assertEqual(self.submit(), 6)
        self.assertRetracted()

    def test_dry_run_writes_nothing(self):
        self.assertEqual(self.submit(dry_run=True), 0)
        self.assertEqual((self.state["log"], self.transitions), ([], []))

    def test_the_body_must_be_this_dispatchs_review_of_this_edge(self):
        for text in (TEXT.replace("needs-fix", "approve"), TEXT.replace("d1", "d2"),
                     TEXT.replace("Reviewed by", "by"),
                     replay.render_journal({"v": 1}, TEXT)):
            self.body.write_text(text, encoding="utf-8")
            self.assertEqual(self.submit(), 2)
        self.assertEqual(self.state["log"], [])


class HeadMovesUnderAnApproval(TransactionCase):
    def setUp(self):
        super().setUp()
        self.body.write_text(APPROVE_TEXT, encoding="utf-8")

    def approve(self, **over):
        return self.submit(edge="verdict-approve", **over)

    def move(self):
        self.state["head"] = NEXT_HEAD

    def test_before_the_edge_none_is_applied(self):
        # The push lands between the last two head reads before the transition.
        self.state["faults"] = [{"match": "GET pull", "mode": "ok"},
                                {"match": "GET pull", "mode": "ok"},
                                {"match": "GET pull", "mode": "ok",
                                 "then": [["head", NEXT_HEAD]]}]
        self.assertEqual(self.approve(), 6)
        self.assertEqual(self.transitions, [])
        self.assertRetracted()

    def test_while_the_edge_lands_it_is_taken_back(self):
        self.beside = self.move
        self.assertEqual(self.approve(), 6)
        self.assertEqual(self.transitions, ["verdict-approve"])
        self.assertRetracted()

    def test_after_the_proof_the_edge_is_taken_back(self):
        self.state["faults"] = [{"match": "PUT reviews", "mode": "ok",
                                 "then": [["head", NEXT_HEAD]]}]
        self.assertEqual(self.approve(), 6)
        self.assertRetracted()

    def test_a_rereview_beside_the_move_keeps_its_own_labels(self):
        def rereview():
            self.move()
            fake.set_label(self.state, "fleet:approved", False)
            fake.set_label(self.state, "human:re-review")
        self.beside = rereview
        self.assertEqual(self.approve(), 6)
        self.assertEqual(sorted(self.state["labels"]), [CLAIM, "human:re-review"])
        self.assertEqual(self.state["reviews"], [])

    def test_another_verdict_beside_the_move_stands_without_the_approval(self):
        def needs_fix():
            self.move()
            fake.set_label(self.state, "fleet:needs-fix")
        self.beside = needs_fix
        self.assertEqual(self.approve(), 6)
        self.assertEqual(sorted(self.state["labels"]), ["fleet:needs-fix", CLAIM])

    def test_a_read_still_behind_the_edge_does_not_end_the_retraction(self):
        self.beside = self.move
        real = tx.retract

        def lagging(stale, read):
            answers = [stale]
            return lambda: answers.pop() if answers else read()

        def retract(pull, *rest):
            pull.events = lagging(self.state["events"][:2], pull.events)
            pull.head_and_labels = lagging((NEXT_HEAD, [*BEFORE, CLAIM]), pull.head_and_labels)
            return real(pull, *rest)

        with mock.patch.object(tx, "retract", retract):
            self.assertEqual(self.approve(), 6)
        self.assertRetracted()

    def test_a_failed_retraction_keeps_the_draft_and_the_same_command_finishes_it(self):
        self.beside = self.move
        self.state["faults"] = [{"match": "EDIT labels", "mode": "fail"}] * tx.SETTLE_READS
        self.assertEqual(self.approve(), 1)
        self.assertEqual(len(self.pending()), 1)
        self.assertEqual(self.approve(dry_run=True), 6)
        self.assertEqual(len(self.pending()), 1)
        self.assertEqual(self.approve(), 6)
        self.assertRetracted()

    def test_a_review_of_the_new_head_finishes_a_failed_retraction_first(self):
        self.beside = self.move
        self.state["faults"] = [{"match": "EDIT labels", "mode": "fail"}] * tx.SETTLE_READS
        self.assertEqual(self.approve(), 1)
        self.beside = lambda: None
        self.assertEqual(self.approve(head=NEXT_HEAD), 0)
        journal = replay.parse_journal(self.published()[0]["body"])
        self.assertEqual((journal["head"], journal["labels"]), (NEXT_HEAD, BEFORE))
        self.assertEqual(sorted(self.state["labels"]), ["fleet:approved", CLAIM])

    def test_an_edge_whose_events_no_longer_line_up_still_loses_its_approval(self):
        def lose_the_cursor():
            self.move()
            del self.state["events"][0]
        self.beside = lose_the_cursor
        self.assertEqual(self.approve(), 6)
        self.assertNotIn("fleet:approved", self.state["labels"])


class OpenPendingEnvironment(unittest.TestCase):
    def test_scout_lists_pending_reviews_as_user(self):
        with tempfile.TemporaryDirectory() as tmp, mock.patch.dict(os.environ, {
            "PATH": tmp,
            "FLEET_GH_IDENTITY": "app",
            "GH_TOKEN": "synthetic-app-token",
            "GITHUB_TOKEN": "synthetic-alternate-token",
        }):
            for key in tx.fleet_github.ACCOUNTING_ENV:
                os.environ.pop(key, None)
            make_gh(tmp, """\
import json, os, sys
from pathlib import Path

if sys.argv[1:4] != ["api", "graphql", "--paginate"]:
    sys.exit("unexpected gh command")
snapshot = [os.environ.get(key) for key in
            ("FLEET_GH_IDENTITY", "GH_TOKEN", "GITHUB_TOKEN")]
Path(__file__).with_name("child-environment.json").write_text(
    json.dumps(snapshot), encoding="utf-8")
print('{"data":{"repository":{"pullRequests":{"nodes":[]}}}}')
""")
            self.assertEqual(tx.open_pending(fake.REPO), {})
            snapshot = Path(tmp) / "child-environment.json"
            self.assertEqual(json.loads(snapshot.read_text(encoding="utf-8")), ["user", None, None])


class StandingPendingReviews(TransactionCase):
    def stand(self, login="jakildev", commit=HEAD, **over):
        journal = {"v": 1, "dispatch": "d0", "agent": "pool-9", "host": "linux", "head": commit,
                   "edge": EDGE, "cursor": {"id": 0, "n": 0}, "labels": [], "phase": "prepared",
                   "suffix": [], **over}
        self.state["reviews"].append(
            {"id": 50, "user": {"login": login}, "state": "PENDING", "commit_id": commit,
             "body": replay.render_journal(journal, TEXT)})

    def test_another_dispatchs_journal_of_this_head_is_left_to_its_replay(self):
        self.stand()
        self.assertEqual(self.submit(), 7)
        self.assertEqual([r["id"] for r in self.pending()], [50])
        self.assertEqual(self.transitions, [])

    def test_a_draft_without_a_journal_is_never_touched(self):
        self.stand()
        self.state["reviews"][0]["body"] = "my own notes"
        self.assertEqual(self.submit(), 7)
        self.assertEqual(self.recover(), 3)
        self.assertEqual(self.state["reviews"][0]["body"], "my own notes")

    def test_another_dispatchs_journal_of_an_older_head_is_never_deleted(self):
        for over in ({}, {"agent": "pool-1", "host": "mac"}, {"phase": "edge-proven"}):
            with self.subTest(over):
                self.setUp()
                self.stand(commit=NEXT_HEAD, **over)
                before = json.dumps(self.state["reviews"])
                for dry_run in (True, False):
                    self.assertEqual(self.submit(dry_run=dry_run), 7)
                self.assertIn("must submit or discard it", self.said.getvalue())
                self.assertEqual(json.dumps(self.state["reviews"]), before)
                self.assertEqual((self.state["log"], self.transitions), ([], []))

    def test_a_dispatch_replaces_its_own_draft_of_an_older_head(self):
        self.stand(commit=NEXT_HEAD, dispatch="d1", agent="pool-1")
        self.assertEqual(self.submit(), 0)
        self.assertLanded()

    def test_recovery_adopts_no_stale_foreign_or_ambiguous_journal(self):
        self.stand(commit=NEXT_HEAD)
        self.assertEqual(self.recover(), 3)
        self.state["viewer"] = "someone-else"
        self.state["reviews"] = []
        self.stand(login="someone-else")
        self.assertEqual(tx.live_pending(fake.REPO, 7), None)
        self.state["viewer"] = "jakildev"
        self.state["reviews"] = []
        self.stand()
        self.stand()
        self.assertEqual(self.recover(), 3)
        self.assertEqual((len(self.pending()), self.state["log"]), (2, []))


class Recover(TransactionCase):
    def recover_writes_no_label(self, expect=0):
        labels, transitions = list(self.state["labels"]), list(self.transitions)
        events = len(self.state["events"])
        self.assertEqual(self.recover(), expect)
        self.assertEqual((self.state["labels"], self.transitions, len(self.state["events"])),
                         (labels, transitions, events))

    def test_interrupted_after_the_proof_is_published_once(self):
        self.interrupt(writes("PUT"))
        self.recover_writes_no_label()
        self.assertLanded()

    def test_interrupted_between_the_edge_and_its_record_is_proved_and_published(self):
        self.interrupt(lambda point, _a: point == "after-edge")
        self.assertEqual(replay.parse_journal(self.pending()[0]["body"])["phase"], "prepared")
        self.recover_writes_no_label()
        self.assertLanded()

    def test_interrupted_before_the_edge_is_withdrawn(self):
        self.interrupt(writes("POST"))
        self.recover_writes_no_label()
        self.assertEqual(self.state["reviews"], [])

    def test_a_half_applied_edge_is_withdrawn_and_labels_kept(self):
        self.interrupt(writes("POST"))
        fake.set_label(self.state, "fleet:changes-made", False)
        self.recover_writes_no_label()
        self.assertEqual(self.state["reviews"], [])

    def test_a_published_review_is_terminal(self):
        self.die_at = writes("POST", "/events")
        with self.assertRaises(Died):
            self.submit()
        self.assertEqual(len(self.published()), 1)
        self.state["log"] = []
        self.recover_writes_no_label()
        self.assertEqual(self.state["log"], [])

    def test_a_newer_verdict_withdraws_a_proved_review(self):
        self.interrupt(writes("PUT"))
        fake.set_label(self.state, "fleet:needs-fix", False)
        fake.set_label(self.state, "fleet:approved")
        self.recover_writes_no_label()
        self.assertEqual(self.state["reviews"], [])

    def test_events_that_restore_the_same_labels_still_withdraw(self):
        self.interrupt(writes("PUT"))
        before = set(self.state["labels"])
        fake.set_label(self.state, "fleet:needs-fix", False)
        fake.set_label(self.state, "fleet:needs-fix")
        self.assertEqual(set(self.state["labels"]), before)
        self.recover_writes_no_label()
        self.assertEqual(self.state["reviews"], [])

    def test_a_verdict_after_the_last_check_survives_every_later_cycle(self):
        self.interrupt(writes("PUT"))
        self.state["faults"] = [{"match": "GET events", "mode": "ok",
                                 "then": [["unlabel", "fleet:needs-fix"],
                                          ["label", "fleet:approved"]]}]
        self.assertEqual(self.recover(), 0)
        self.assertEqual(len(self.published()), 1)
        self.state["log"] = []
        self.recover_writes_no_label()
        self.assertEqual(self.state["log"], [])
        self.assertIn("fleet:approved", self.state["labels"])
        record = {"reviews": self.published(), "headRefOid": HEAD}
        self.assertEqual(replay.fleet_review_at(record["reviews"], HEAD), "")

    def test_a_cursor_that_no_longer_matches_withdraws(self):
        self.interrupt(writes("PUT"))
        del self.state["events"][0]
        self.recover_writes_no_label()
        self.assertEqual(self.state["reviews"], [])

    def test_an_unreadable_event_list_changes_nothing(self):
        self.interrupt(writes("PUT"))
        self.state["faults"] = [{"match": "GET events", "mode": "fail"}]
        self.recover_writes_no_label(expect=1)
        self.assertEqual(len(self.pending()), 1)

    def test_a_head_that_moves_under_the_replay_publishes_nothing(self):
        self.interrupt(lambda point, _a: point == "after-edge")
        self.state["faults"] = [{"match": "GET events", "mode": "ok",
                                 "then": [["head", NEXT_HEAD]]}]
        self.recover_writes_no_label(expect=6)
        self.assertEqual((len(self.pending()), self.published()), (1, []))

    def test_a_failed_withdrawal_is_reported(self):
        self.interrupt(writes("POST"))
        self.state["faults"] = [{"match": "DELETE reviews", "mode": "fail"}]
        self.recover_writes_no_label(expect=1)
        self.assertEqual(len(self.pending()), 1)

    def test_dry_run_and_no_journal(self):
        self.assertEqual(self.recover(), 3)
        self.interrupt(writes("PUT"))
        self.state["log"] = []
        self.assertEqual(self.recover(dry_run=True), 0)
        self.assertEqual(self.state["log"], [])


class Signals(TransactionCase):
    def test_the_pending_summary_is_bounded_and_reaches_both_readers(self):
        self.interrupt(writes("PUT"))
        expected = {"dispatch": "d1", "agent": "pool-1", "host": "mac", "head": HEAD,
                    "edge": EDGE, "phase": "edge-proven"}
        self.assertEqual(tx.live_pending(fake.REPO, 7), expected)
        self.assertEqual(tx.open_pending(fake.REPO), {7: expected})
        self.assertLess(len(json.dumps(expected)), 300)
        self.state["head"] = NEXT_HEAD
        self.assertEqual((tx.live_pending(fake.REPO, 7), tx.open_pending(fake.REPO)), (None, {}))
        row = self.pending()[0]
        for edge in replay.ROUTES:
            journal = {**replay.parse_journal(row["body"]), "edge": edge}
            row["body"] = replay.render_journal(journal, TEXT)
            parked = {**expected, "edge": edge}
            self.assertEqual(tx.live_pending(fake.REPO, 7), parked)
            self.assertEqual(tx.open_pending(fake.REPO), {7: parked})
            row["commit_id"] = NEXT_HEAD
            self.assertIsNone(tx.live_pending(fake.REPO, 7))
            row["commit_id"] = HEAD

    def test_another_viewer_sees_nothing(self):
        self.interrupt(writes("PUT"))
        self.state["viewer"] = "evin-app[bot]"
        self.assertEqual(tx.open_pending(fake.REPO), {})

    def test_state_line(self):
        args = argparse.Namespace(repo=fake.REPO, pr=7, dispatch="d1")
        self.assertEqual(tx.state_line(args), "none")
        self.interrupt(writes("PUT"))
        self.assertEqual(tx.state_line(args), "pending")
        self.recover()
        self.assertEqual(tx.state_line(args), f"landed {EDGE}")
        args.dispatch = "d2"
        self.assertEqual(tx.state_line(args), "none")

    def test_a_failed_listing_raises(self):
        self.state["faults"] = [{"match": "GET graphql", "mode": "fail"}]
        with self.assertRaises(tx.Stop):
            tx.open_pending(fake.REPO)


if __name__ == "__main__":
    os.environ.pop("FLEET_REVIEW_ACTORS", None)
    unittest.main()
