"""Tests for fleet-merge-hold: the merge-only hold, its record and its release.

GitHub is `lib_merge_hold_gh.py`, a stateful stand-in that fails closed. The
cases call it in process; `Command` and `BehindTheGuard` run the installed command
over a PATH `gh`, the second with the fleet's shim and label guard in front of it.
"""

import json
import os
import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock
from urllib.parse import unquote

TESTS = Path(__file__).resolve().parent
ROOT = TESTS.parent
SUBJECT = ROOT / "fleet-merge-hold"
if not SUBJECT.is_file():
    print("SKIP: fleet-merge-hold subject absent", file=sys.stderr)
    sys.exit(3)
sys.path[:0] = [str(ROOT), str(TESTS)]
import fleet_github  # noqa: E402
import fleet_label_guard  # noqa: E402
import fleet_merge_class  # noqa: E402
import fleet_merge_hold as hold  # noqa: E402
import lib_merge_hold_gh as gh  # noqa: E402

REPO = "jakildev/IrredenEngine"
PR = f"{REPO}#10"
PERMIT = "human:baseline-raise"
OLD, NEW = "a" * 40, "b" * 40
WHY = ("--reason", "the baseline moves first")
COMMENT = f"pr comment 10 --repo {REPO} --body-file -"
CONDITIONS = {
    "merge": ("--after-merge", "#20"),
    "close": ("--after-close", "#30"),
    "reading": ("--reading", "a frame time on Windows"),
    "owner": ("--owner-step", "apply human:baseline-raise"),
}


class HoldCase(unittest.TestCase):
    dispatch = {}

    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.dir = Path(temp.name)
        env = {key: value for key, value in os.environ.items() if not key.startswith("FLEET_")}
        env.update(gh.environment(self.dir), HOME=str(self.dir), GH_TOKEN="hermetic-test-invalid",
                   GH_CONFIG_DIR=str(self.dir), GH_HOST="invalid.invalid",
                   FLEET_MERGE_HOLD_POLL_SECS="0", **self.dispatch)
        for patch in (mock.patch.dict(os.environ, env, clear=True),
                      mock.patch.object(fleet_github, "run", gh.run),
                      mock.patch.object(fleet_github, "_run_unguarded", gh.run)):
            patch.start()
            self.addCleanup(patch.stop)
        self.edit(lambda state: None, gh.new_state(**{
            PR: gh.item(labels=["fleet:approved"], head=OLD),
            f"{REPO}#20": gh.item(), f"{REPO}#30": gh.item(pull=False)}))
        self.addCleanup(self.assert_every_call_was_modeled)

    def assert_every_call_was_modeled(self):
        """A call whose failure the tool ignores would pass unseen otherwise."""
        log = Path(os.environ["HOLD_GH_LOG"]).read_text(encoding="utf-8")
        self.assertNotIn("UNMODELED", log)

    def edit(self, change, state=None):
        state = state or gh.load()
        result = change(state)
        gh.save(state)
        return result

    def row(self, key=PR):
        return gh.load()["items"][key]

    def held(self):
        """The hold labels on the pull request."""
        return [name for name in self.row()["labels"] if hold.is_hold(name)]

    def refused(self, head=None, met=()):
        """Why the merge lane's two hold gates refuse `head`, by default the
        current one. `met` are the hold labels the lane leaves out."""
        row = self.row()
        head = head or row["head"]
        labels = [name for name in row["labels"] if name not in met]
        with mock.patch.object(fleet_github, "run", gh.run):
            return (fleet_merge_class.label_block_reason(labels, head=head)
                    or hold.block_reason(REPO, 10, labels, head))

    def lane_refused(self):
        """`refused` as the lane asks it: without the holds the owner's label met."""
        return self.refused(met=hold.met_labels(REPO, 10, self.row()["labels"]))

    @staticmethod
    def delete_call(label):
        return f"api -X DELETE repos/{REPO}/issues/10/labels/{label.replace(':', '%3A')}"

    def forge(self, body, login="stranger"):
        """A comment as it would arrive from `login`; its hold label's name."""
        number = self.edit(lambda state: gh.comment(state, PR, body, login=login))
        return f"{hold.LABEL}-{number}"

    def put_on(self, label):
        self.edit(lambda state: gh.label_on(state, PR, label))

    def run_ok(self, *args):
        status, out, err = gh.tool(hold, *args)
        self.assertEqual((status, err), (0, ""))
        return out

    def run_refused(self, *args, says="", code=1, writes=()):
        before = len(gh.writes())
        status, out, err = gh.tool(hold, *args)
        self.assertEqual((status, out), (code, ""), err)
        self.assertIn(says, err)
        self.assertEqual(gh.writes()[before:], list(writes))
        return err

    def set_hold(self, kind="merge"):
        self.run_ok("set", "10", *WHY, *CONDITIONS[kind])

    def meet(self, kind):
        def change(state):
            if kind == "merge":
                state["items"][f"{REPO}#20"].update(state="closed", merged_at=gh.STAMP)
            elif kind == "close":
                state["items"][f"{REPO}#30"]["state"] = "closed"
        self.edit(change)
        if kind == "reading":
            evidence = self.edit(lambda state: gh.comment(state, PR, "Frame time: 4 ms."))
            self.run_ok("reading", "10", "--evidence", str(evidence), "--head", OLD)


class Set(HoldCase):
    def test_each_kind_posts_one_record_and_adds_the_label_that_names_it(self):
        for kind, condition in CONDITIONS.items():
            with self.subTest(kind=kind):
                self.setUp()
                self.assertIn("held:", self.run_ok("set", "10", *WHY, *condition))
                posted, = self.row()["comments"]
                self.assertEqual(self.held(), [f"{hold.LABEL}-{posted['id']}"])
                self.assertEqual(hold.parse_record(posted)["kind"], kind)
                self.assertIn(WHY[1], posted["body"])
                self.assertEqual([w.split()[0] for w in gh.writes()], ["pr", "api"])

    def test_owner_decisions_are_refused_before_any_github_call(self):
        requests = (
            "the owner’s review of the current PR head",
            "the owner's review of the current PR head",
            "OWNER approval", "review by the owner", "human sign-off", "owner to approve",
            "merge by the owner", "decide when to merge PR #10",
            "frame time and then owner’s review",
            "Owner merge decision after Linux Fleet Tests completes",
            "Decide whether to merge this policy change",
            "“Human”  —  final\tLOOK", "the owner looks at the change",
            "signed off by a human", "approval from the owner", "owner merges this PR",
            "review of this PR by the owner", "owner takes a look", "human signs off",
            "the owner authorizes merging this pull request", "decision on whether to merge",
            "owner’s PR review", "whether to merge this head", "approval by the repo owner",
            "approval from the project owner", "owner has signed off", "owner can merge this",
            "owner should review the diff", "a human reviewer approves",
            "decide if this merges", "human:approve this head",
        ) + tuple(
            template.format(actor=actor)
            for actor in ("the owner", "a human")
            for template in (
                "{actor} has approved this head", "{actor} has reviewed the change",
                "{actor} needs to approve this", "{actor} decides if this merges",
                "{actor}'s explicit approval", "{actor}'s manual review of this head",
                "review of the current PR head by {actor}", "approval of this PR head by {actor}",
            )
        )
        for held in (False, True):
            if held:
                self.setUp()
                self.set_hold("reading")
                self.edit(lambda state: state["fail"].append(""))
            log = Path(os.environ["HOLD_GH_LOG"])
            before, calls = gh.load(), log.read_bytes()
            reason = "pending" if not held else "pending — reviewer (Codex, test, medium)"
            for what in requests:
                for flag, message in (
                        ("--reading", "An approval is the merge decision"),
                        ("--owner-step", "The merge is not an owner step"),
                        ("--after-merge", "is not a pull request or issue number"),
                        ("--after-close", "is not a pull request or issue number")):
                    with self.subTest(held=held, flag=flag, what=what):
                        self.run_refused("set", "10", "--reason", reason, flag, what, says=message)
                        self.assertEqual(log.read_bytes(), calls)
                        self.assertEqual(gh.load(), before)

    def test_evidence_is_admitted_even_when_the_reason_mentions_owner_review(self):
        for what in (
                "the owner’s GPU timing record", "merge check log", "the owner's merge check log",
                "a run log of the lane merging owner-authored pull requests",
                "the human:re-review label event log",
                "no skill wrapper on a default branch loads either deleted flow file",
                "30 guarded interleaved parent/head pairs at million 0 degrees, uninjected: "
                "mean head minus parent at most 0.160 ms on steady frame mean, 0.118 ms on "
                "input-to-present mean and 0.361 ms on its p99, with zero limited steady samples "
                "on head (one extension to 60 pairs allowed)"):
            with self.subTest(what=what):
                self.setUp()
                self.run_ok("set", "10", "--reason", "owner review found missing data",
                            "--reading", what)
                posted, = self.row()["comments"]
                self.assertEqual(hold.parse_record(posted)["what"], what)
                self.assertEqual(self.held(), [f"{hold.LABEL}-{posted['id']}"])

    def test_the_record_names_its_item_by_repository(self):
        self.run_ok("set", "10", *WHY, "--after-close", f"{REPO}#30")
        record = hold.parse_record(self.row()["comments"][0])
        self.assertEqual((record["repo"], record["number"]), (REPO, 30))

    def test_the_one_owner_step_is_the_baseline_label_and_never_the_merge(self):
        for what in ("Decide whether to merge this policy change",
                     "the owner authorizes merging this pull request",
                     "Owner merge decision after Linux Fleet Tests completes",
                     "Decide whether to merge this policy change (human:baseline-raise)",
                     "apply human:baseline-raise, then decide the merge",
                     "apply human:baseline-raise-later", "apply human:hold",
                     "human:baseline-raise"):
            with self.subTest(what=what):
                self.run_refused("set", "10", *WHY, "--owner-step", what,
                                 says="The merge is not an owner step")
        self.assertEqual(self.row()["comments"], [])
        self.run_ok("set", "10", *WHY, "--owner-step", "  apply   human:baseline-raise ")
        record = hold.parse_record(self.row()["comments"][0])
        self.assertEqual((record["kind"], record["what"]), ("owner", hold.OWNER_STEP))

    def test_an_older_record_that_says_more_around_the_label_is_still_read(self):
        body = hold.record_body({"v": 1, "kind": "owner", "reason": "x",
                                 "what": "apply human:baseline-raise for the budget"}, REPO)
        self.put_on(self.forge(body, login=gh.FLEET))
        (found, state, _), = hold.assess(REPO, 10)
        self.assertEqual((found.record["what"], state),
                         ("apply human:baseline-raise for the budget", hold.WAITING))
        self.assertTrue(hold.names_baseline_step(found.record["what"]))

    def test_a_blank_missing_or_second_condition_writes_nothing(self):
        for args, code in (
                ((*WHY,), 2),
                (("--after-merge", "#20"), 2),
                ((*WHY, *CONDITIONS["merge"], *CONDITIONS["close"]), 2),
                ((*WHY, *CONDITIONS["owner"], *CONDITIONS["reading"]), 2),
                ((*WHY, "--owner-step", " "), 1),
                ((*WHY, "--reading", ""), 1),
                ((*WHY, "--after-merge", ""), 1),
                ((*WHY, "--after-close", "soon"), 1),
                (("--reason", "  ", *CONDITIONS["merge"]), 1),
                ((*WHY, *CONDITIONS["merge"], "--after-merge", "#21"), 2),
                ((*WHY, *CONDITIONS["merge"], "--after-merge=#20"), 2),
                ((*WHY, "--after-close=#30", *CONDITIONS["close"]), 2),
                ((*WHY, *CONDITIONS["reading"], "--reading", "another"), 2),
                ((*WHY, *CONDITIONS["owner"], "--owner-step", "another"), 2),
                ((*WHY, *WHY, *CONDITIONS["merge"]), 2)):
            with self.subTest(args=args):
                self.run_refused("set", "10", *args, code=code)
        self.assertEqual(gh.writes(), [])

    def test_a_condition_nothing_can_meet_or_already_met_writes_nothing(self):
        self.edit(lambda state: state["items"].update({
            f"{REPO}#21": gh.item(state="closed"),
            f"{REPO}#22": gh.item(state="closed", merged_at=gh.STAMP),
            f"{REPO}#31": gh.item(pull=False, state="closed"),
            f"{REPO}#32": gh.item(pull=False, moved="someone/else")}))
        for flag, ref, says in (
                ("--after-merge", "#30", "is an issue"), ("--after-close", "#20", "is a pull"),
                ("--after-merge", "#21", "closed without merging"),
                ("--after-merge", "#22", "merged"), ("--after-close", "#31", "closed"),
                ("--after-close", "#32", "could not be read"),
                ("--after-merge", "#404", "could not be read"),
                ("--after-merge", "#10", "wait for itself")):
            with self.subTest(flag=flag, ref=ref):
                self.run_refused("set", "10", *WHY, flag, ref, says=says)
        self.assertEqual(gh.writes(), [])

    def test_a_pull_request_that_is_not_open_is_refused(self):
        self.edit(lambda state: state["items"][PR].update(state="closed"))
        self.run_refused("set", "10", *WHY, *CONDITIONS["owner"], says="is not open")

    def test_the_same_hold_twice_is_one_and_a_different_one_is_refused(self):
        self.set_hold("merge")
        self.assertIn("already held", self.run_ok("set", "10", *WHY, *CONDITIONS["merge"]))
        self.run_refused("set", "10", *WHY, *CONDITIONS["owner"], says="already held")
        self.assertEqual(len(gh.writes()), 2)

    def test_a_label_with_no_valid_record_is_refused_until_it_is_withdrawn(self):
        for label in (hold.LABEL, f"{hold.LABEL}-999", f"{hold.LABEL}-soon"):
            with self.subTest(label=label):
                self.setUp()
                self.put_on(label)
                self.run_refused("set", "10", *WHY, *CONDITIONS["merge"], says="which is bare")
                self.assertIn("has no record", self.run_ok("show", "10"))
                self.run_ok("release", "10", "--withdraw")
                self.set_hold("merge")

    def test_a_failed_comment_holds_nothing_and_says_so(self):
        self.edit(lambda state: state["fail"].append("pr comment"))
        self.run_refused("set", "10", *WHY, *CONDITIONS["merge"], says="was not posted",
                         writes=[COMMENT])
        self.assertEqual(self.held(), [])

    def test_a_label_write_that_fails_or_loses_its_answer_can_be_run_again(self):
        for how, held in (("fail", 0), ("lost", 1)):
            with self.subTest(how=how):
                self.setUp()
                self.edit(lambda state, how=how: state.update({how: ["api -X POST"]}))
                status, _, err = gh.tool(hold, "set", "10", *WHY, *CONDITIONS["close"])
                self.assertEqual((status, len(self.held())), (1, held))
                self.assertIn("may not be held", err)
                self.edit(lambda state, how=how: state.update({how: []}))
                self.set_hold("close")
                self.assertEqual(len(self.held()), 1)
                self.meet("close")
                self.run_ok("release", "10")
                self.assertEqual(self.held(), [])

    def test_a_label_that_does_not_show_is_not_reported_as_held(self):
        with mock.patch.object(hold, "labels_of", lambda _pull: set()):
            status, out, err = gh.tool(hold, "set", "10", *WHY, *CONDITIONS["close"])
        self.assertEqual((status, out), (1, ""))
        self.assertIn("is not confirmed", err)

    def test_a_private_prerequisite_is_refused_on_a_public_pull_request(self):
        for flag, value in (("--after-merge", "game#7"),
                            ("--reading", "the run in jakildev/irreden#7")):
            with self.subTest(flag=flag):
                self.run_refused("set", "10", *WHY, flag, value, says="private")
        self.assertEqual(gh.writes(), [])


class Release(HoldCase):
    def test_a_met_condition_lifts_the_hold_and_nothing_else(self):
        for kind in ("merge", "close", "reading"):
            with self.subTest(kind=kind):
                self.setUp()
                self.set_hold(kind)
                self.run_refused("release", "10", says="stays held")
                self.meet(kind)
                label, = self.held()
                before = len(gh.writes())
                self.run_ok("release", "10")
                made, left = gh.writes()[before:], self.held()
                if kind == "reading":
                    self.assertEqual(made.pop(0), f"api -X POST repos/{REPO}/issues/10/labels "
                                     f"-f labels[]={left.pop()}")
                self.assertEqual(made, [self.delete_call(label), COMMENT])
                self.assertEqual((left, self.refused()), ([], None))

    def test_an_owner_step_is_released_only_as_done(self):
        self.set_hold("owner")
        self.run_refused("release", "10", says=f"the owner has not added {PERMIT}")
        self.run_ok("release", "10", "--owner-done")
        self.assertFalse(self.held())

    def test_owner_done_does_not_release_another_kind(self):
        self.set_hold("merge")
        self.run_refused("release", "10", "--owner-done", says="does not wait for an owner step")

    def test_a_release_leaves_the_labels_of_every_other_item(self):
        """The second pull request carries the released label by hand."""
        other = f"{REPO}#11"
        for kind in ("merge", "close", "reading"):
            with self.subTest(kind=kind):
                self.setUp()
                self.set_hold(kind)
                self.meet(kind)
                label, = self.held()
                self.edit(lambda state, label=label: state["items"].update(
                    {other: gh.item(labels=["fleet:approved", label])}))
                before = len(gh.writes())
                self.run_ok("release", "10")
                self.assertEqual(gh.writes()[before:][-2:], [self.delete_call(label), COMMENT])
                self.assertFalse([w for w in gh.writes() if f" repos/{REPO}/labels" in w])
                carried = self.row(other)["labels"]
                self.assertEqual(carried, ["fleet:approved", label])
                self.assertEqual(fleet_merge_class.label_block_reason(carried, head=OLD),
                                 f"blocked by label {label}")

    def test_two_holds_are_released_apart(self):
        self.set_hold("merge")
        body = hold.record_body({"v": 1, "kind": "owner", "what": "x", "reason": "x"}, REPO)
        owner = self.forge(body, login=gh.FLEET)
        self.put_on(owner)
        self.meet("merge")
        self.assertIn("still held: only the owner releases it", self.run_ok("release", "10"))
        self.assertEqual(self.held(), [owner])
        self.run_ok("release", "10", "--owner-done")
        self.assertEqual(self.held(), [])

    def test_a_release_comment_follows_the_removal(self):
        for fail, held in (("pr comment", 0), ("/labels/", 1)):
            with self.subTest(fail=fail):
                self.setUp()
                self.set_hold("merge")
                self.meet("merge")
                before = len(self.row()["comments"])
                self.edit(lambda state, fail=fail: state["fail"].append(fail))
                status, out, err = gh.tool(hold, "release", "10")
                self.assertEqual((status, len(self.held())), (held, held))
                self.assertIn("removed, but the comment was not posted" if not held
                              else "removing", out + err)
                self.assertEqual(len(self.row()["comments"]), before)

    def test_a_person_names_which_of_two_holds_is_released(self):
        def two(kind):
            self.setUp()
            labels = []
            for what in ("first", "second"):
                record = {"v": 1, "kind": kind, "what": what, "reason": "x"}
                labels.append(self.forge(hold.record_body(record, REPO), login=gh.FLEET))
                self.put_on(labels[-1])
            return labels
        for how, kind in (("--owner-done", "owner"), ("--withdraw", "reading")):
            for spell in (lambda n: n, lambda n: n.rpartition("-")[2],
                          lambda n: f"https://github.com/x#issuecomment-{n.rpartition('-')[2]}"):
                with self.subTest(how=how, spell=spell("fleet:merge-hold-7")):
                    first, second = two(kind)
                    err = self.run_refused("release", "10", how, says="name one with --hold")
                    self.assertIn(f"{hold.record_id(second)} waits for", err)
                    self.run_refused("release", "10", how, "--hold", "1", says="does not carry")
                    self.run_ok("release", "10", how, "--hold", spell(second))
                    self.assertEqual(self.held(), [first])
                    self.run_ok("release", "10", how)
                    self.assertEqual(self.held(), [])

    def test_an_unreadable_condition_stays_held(self):
        self.set_hold("merge")
        self.meet("merge")
        self.edit(lambda state: state["fail"].append("issues/20"))
        self.run_refused("release", "10", says="HTTP 502")
        self.assertTrue(self.held())


class PutBack(HoldCase):
    """A label that was taken off and put back by hand means what its record
    says, as one that stayed on does."""

    def put_back(self, label):
        self.edit(lambda state: gh.put_back(state, PR, label))

    def test_it_waits_and_lifts_as_one_that_stayed_on(self):
        for kind in ("merge", "close", "reading"):
            seen = []
            for again in (False, True):
                with self.subTest(kind=kind, again=again):
                    self.setUp()
                    self.set_hold(kind)
                    label, = self.held()
                    if again:
                        self.put_back(label)
                    self.assertIn(f"blocked by label {label}", self.refused())
                    waits = self.run_refused("release", "10", says="stays held")
                    self.meet(kind)
                    (_, *found), = hold.assess(REPO, 10)
                    before = len(gh.writes())
                    self.assertIn("lifted", hold.lift(REPO, 10, label))
                    self.assertIsNone(self.refused())
                    seen.append((waits, found, gh.writes()[before:]))
            self.assertEqual(seen[0], seen[1])
            self.assertEqual(seen[1][1][0], hold.MET)

    def test_after_its_release_it_asks_for_the_same_condition_again(self):
        for kind in ("merge", "close"):
            with self.subTest(kind=kind):
                self.setUp()
                self.set_hold(kind)
                label, = self.held()
                self.meet(kind)
                self.run_ok("release", "10")
                self.put_on(label)
                self.assertIn(f"blocked by label {label}", self.refused())
                self.run_ok("release", "10")
                self.assertEqual(self.held(), [])
        self.edit(lambda state: state["items"][f"{REPO}#30"].update(state="open"))
        self.put_on(label)
        (_, state, why), = hold.assess(REPO, 10)
        self.assertEqual((state, why), (hold.WAITING, "#30 is open"))
        self.run_refused("release", "10", says="stays held")
        self.meet("close")
        self.run_ok("release", "10")
        self.assertEqual(self.held(), [])

    def test_an_owner_step_waits_for_the_owner_again(self):
        self.set_hold("owner")
        label, = self.held()
        self.run_ok("release", "10", "--owner-done")
        self.put_on(label)
        (_, state, _), = hold.assess(REPO, 10)
        self.assertEqual(state, hold.WAITING)
        self.run_refused("release", "10", says=f"the owner has not added {PERMIT}")
        with self.assertRaises(hold.Refused):
            hold.lift(REPO, 10, label)
        self.run_ok("release", "10", "--owner-done")
        self.assertEqual(self.held(), [])


    def test_a_head_bound_label_lets_its_head_pass_with_the_proof_there(self):
        self.set_hold("reading")
        self.meet("reading")
        self.run_ok("release", "10")
        bound, = self.held()
        self.put_back(bound)
        self.assertIsNone(self.refused())
        self.assertIn(f"blocked by label {bound}", self.refused(NEW))
        comments = self.row()["comments"]
        for missing, says in ((1, "names evidence"), (2, "no reading is posted")):
            with self.subTest(says=says):
                self.edit(lambda state, missing=missing: state["items"][PR].update(
                    comments=comments[:missing] + comments[missing + 1:]))
                self.assertIn(says, self.refused())
        self.edit(lambda state: state["items"][PR].update(comments=comments, head=NEW))
        self.assertIn(f"blocked by label {bound}", self.refused())
        self.run_refused("release", "10", says="older head")

    def test_an_unbound_label_beside_the_bound_one_is_released_for_that_head(self):
        self.set_hold("reading")
        unbound, = self.held()
        self.meet("reading")
        self.run_ok("release", "10")
        self.put_on(unbound)
        self.assertIn(f"blocked by label {unbound}", self.refused())
        self.run_ok("release", "10")
        self.assertEqual(len(self.held()), 1)
        self.assertIsNone(self.refused())
        self.assertIn("blocked by label", self.refused(NEW))


class OwnerLabel(HoldCase):
    """The owner's label on the pull request is the whole owner step."""

    def test_the_label_meets_the_step_and_reconcile_lifts_it(self):
        self.set_hold("owner")
        label, = self.held()
        (_, state, why), = hold.assess(REPO, 10)
        self.assertEqual((state, why), (hold.WAITING, f"the owner has not added {PERMIT}"))
        row = self.row()
        self.assertEqual(hold.block_reason(REPO, 10, row["labels"], row["head"]),
                         f"blocked by label {label}: the owner has not added {PERMIT}")
        self.assertIn(f"blocked by label {label}", self.refused())
        self.put_on(PERMIT)
        (_, state, why), = hold.assess(REPO, 10)
        self.assertEqual((state, why), (hold.MET, f"the owner added {PERMIT}"))
        row = self.row()
        self.assertIsNone(hold.block_reason(REPO, 10, row["labels"], row["head"]))
        self.assertEqual(self.held(), [label])
        self.assertIsNone(self.lane_refused())
        self.assertIn("lifted", hold.lift(REPO, 10, label))
        self.assertEqual(self.held(), [])
        self.assertIsNone(self.refused())

    def test_the_label_lets_a_merge_through_the_hold_it_meets_and_no_other(self):
        """The record is the proof. Whatever else carries a hold label's name
        stays among the labels the lane judges."""
        self.set_hold("owner")
        label, = self.held()
        self.put_on(PERMIT)

        def record(**fields):
            return hold.record_body({"v": 1, "reason": "x", **fields}, REPO)
        others = (
            ("another owner step",
             self.forge(record(kind="owner", what="decide the merge"), login=gh.FLEET)),
            ("a stranger's record of the same step",
             self.forge(record(kind="owner", what=hold.OWNER_STEP))),
            ("an item that has not merged",
             self.forge(record(kind="merge", repo=REPO, number=20, what="x"),
                        login=gh.FLEET)),
            ("a number that is no record", f"{hold.LABEL}-999999"),
            ("the bare label", hold.LABEL))
        for case, other in others:
            with self.subTest(case=case):
                self.put_on(other)
                self.assertEqual(hold.met_labels(REPO, 10, self.row()["labels"]), {label})
                self.assertIn(f"blocked by label {other}", self.lane_refused())
                self.edit(lambda state, other=other: gh.label_off(state, PR, other))
        self.assertIsNone(self.lane_refused())

    def test_nothing_is_read_for_a_hold_while_the_owners_label_is_off(self):
        self.set_hold("owner")
        with mock.patch.object(hold, "comments_of") as read:
            self.assertEqual(hold.met_labels(REPO, 10, self.row()["labels"]), frozenset())
            self.assertEqual(hold.met_labels(REPO, 10, ["fleet:approved", PERMIT]),
                             frozenset())
        read.assert_not_called()

    def test_an_older_record_that_says_more_around_the_label_is_met_by_it(self):
        body = hold.record_body({
            "v": 1, "kind": "owner", "reason": "x",
            "what": f"review the raised rows, then add {PERMIT}"}, REPO)
        label = self.forge(body, login=gh.FLEET)
        self.put_on(label)
        (_, state, _), = hold.assess(REPO, 10)
        self.assertEqual(state, hold.WAITING)
        self.assertIn(f"blocked by label {label}", self.refused())
        self.put_on(PERMIT)
        (_, state, _), = hold.assess(REPO, 10)
        self.assertEqual(state, hold.MET)
        self.assertIsNone(self.lane_refused())
        self.assertIn("lifted", hold.lift(REPO, 10, label))
        self.assertEqual(self.held(), [])

    def test_the_label_taken_off_before_the_removal_keeps_the_hold(self):
        self.set_hold("owner")
        label, = self.held()
        self.put_on(PERMIT)
        (held, _, why), = hold.assess(REPO, 10)
        self.edit(lambda state: gh.label_off(state, PR, PERMIT))
        with self.assertRaises(hold.Unmet):
            hold.remove_met(REPO, 10, held, why)
        self.assertEqual(self.held(), [label])

    def test_a_step_that_names_no_label_is_met_by_nothing_on_the_pull_request(self):
        body = hold.record_body({"v": 1, "kind": "owner", "what": "decide the merge",
                                 "reason": "x"}, REPO)
        label = self.forge(body, login=gh.FLEET)
        self.put_on(label)
        self.put_on(PERMIT)
        (_, state, why), = hold.assess(REPO, 10)
        self.assertEqual((state, why), (hold.WAITING, "only the owner releases it"))
        with self.assertRaises(hold.Refused):
            hold.lift(REPO, 10, label)
        self.run_ok("release", "10", "--owner-done")
        self.assertEqual(self.held(), [])

    def test_no_comment_meets_the_step(self):
        self.set_hold("owner")
        label, = self.held()
        self.edit(lambda state: gh.comment(state, PR, f"The owner added {PERMIT}."))
        (_, state, _), = hold.assess(REPO, 10)
        self.assertEqual(state, hold.WAITING)
        with self.assertRaises(hold.Refused):
            hold.lift(REPO, 10, label)
        self.assertEqual(self.held(), [label])


class Interleaved(HoldCase):
    """Two sessions on one pull request. The second one runs whole before one
    GitHub call of the first, for every call the first makes."""

    MET = ("release", "10")
    CLOSE = ("set", "10", "--reason", "a second session's", *CONDITIONS["close"])

    def orders(self, first, *second, stale=False, broken=False):
        """`(first's status, second's, held kinds)` for each call of `first`.
        `second` is a list of commands, and its status is the last one's.
        `stale` freezes the comment list where `second` starts;
        `broken` fails every call `first` makes after `second` ran."""
        at, outcomes = 0, []
        while True:
            self.setUp()
            self.set_hold("merge")
            self.meet("merge")
            calls, other = [], []

            def run(args, *rest, calls=calls, other=other, at=at, **kwargs):
                calls.append(args)
                if len(calls) == at + 1 and not other:
                    other.append(None)
                    if stale:
                        self.edit(lambda state: gh.lag(state, PR))
                    with mock.patch.object(fleet_github, "run", gh.run):
                        for command in second:
                            other[0] = gh.tool(hold, *command)[0]
                elif other and broken:
                    return subprocess.CompletedProcess(args, 1, "", "gh: (HTTP 502)")
                return gh.run(args, *rest, **kwargs)

            with mock.patch.object(fleet_github, "run", run):
                status = gh.tool(hold, *first)[0]
            if not other:
                self.assertGreater(at, 1)
                return outcomes
            rows = {f"{hold.LABEL}-{row['id']}": hold.parse_record(row)
                    for row in self.row()["comments"]}
            outcomes.append((status, other[0], sorted(rows[n]["kind"] for n in self.held())))
            at += 1

    def test_a_release_never_takes_off_a_hold_set_meanwhile(self):
        for stale in (False, True):
            for broken in (False, True):
                with self.subTest(stale=stale, broken=broken):
                    outcomes = self.orders(self.MET, self.MET, self.CLOSE, stale=stale,
                                           broken=broken)
                    self.assertTrue(all(second == 0 for _, second, _ in outcomes), outcomes)
                    for _, second, kinds in outcomes:
                        self.assertEqual("close" in kinds, second == 0, outcomes)

    def test_a_set_that_reports_a_hold_has_one(self):
        for stale in (False, True):
            with self.subTest(stale=stale):
                outcomes = self.orders(self.CLOSE, self.MET, stale=stale)
                self.assertTrue(any(first == 0 for first, _, _ in outcomes))
                for first, _, kinds in outcomes:
                    self.assertEqual("close" in kinds, first == 0, outcomes)

    def test_two_sets_at_once_leave_a_hold_for_each_that_reports_one(self):
        for stale in (False, True):
            with self.subTest(stale=stale), \
                    mock.patch.object(self, "set_hold"), mock.patch.object(self, "meet"):
                outcomes = self.orders(("set", "10", *WHY, *CONDITIONS["owner"]), self.CLOSE,
                                       stale=stale)
                # The second set ran after the first one's last look, before its record.
                self.assertEqual(outcomes[1], (1, 0, ["close"]))
                for first, second, kinds in outcomes:
                    want = ["close"] * (second == 0) + ["owner"] * (first == 0)
                    self.assertEqual(kinds, want, outcomes)
                    self.assertTrue(kinds)


class Reopened(HoldCase):
    """A condition that stops being met while a release is at work."""

    def both(self, *kinds):
        """Hold the pull request for each of `kinds`, all met; their labels."""
        self.setUp()
        labels = []
        for kind in kinds:
            record = {"v": 1, "kind": kind, "reason": "x", "repo": REPO,
                      "number": 20 if kind == "merge" else 30, "what": "x"}
            labels.append(self.forge(hold.record_body(record, REPO), login=gh.FLEET))
            self.put_on(labels[-1])
        for kind in kinds:
            self.meet(kind)
        return labels

    def reopen(self):
        self.edit(lambda state: state["items"][f"{REPO}#30"].update(state="open"))

    def releases(self, kinds, fail=False):
        """Release by the command and by reconcile, once per GitHub call either
        makes, with the issue opened again before that call, or unreadable from
        there on. Yields `(the close hold's label, call number, calls, output,
        names for a subtest)`."""
        def command(_label):
            return "".join(map(str, gh.tool(hold, "release", "10")))

        def reconcile(label):
            try:
                return hold.lift(REPO, 10, label)
            except (hold.Refused, hold.Unreadable) as exc:
                return str(exc)
        for release in (command, reconcile):
            at = 0
            while True:
                label = self.both(*kinds)[kinds.index("close")]
                calls = []

                def run(args, *rest, calls=calls, at=at, **kwargs):
                    calls.append(" ".join(args))
                    if len(calls) == at + 1:
                        if fail:
                            self.edit(lambda state: state["fail"].append("issues/30"))
                        else:
                            self.reopen()
                    return gh.run(args, *rest, **kwargs)
                with mock.patch.object(fleet_github, "run", run):
                    said = release(label)
                if len(calls) <= at:
                    self.assertGreater(at, 4)
                    break
                yield label, at, calls, said, {"release": release.__name__, "kinds": kinds,
                                               "before": calls[at]}
                at += 1

    PAIRS = (("close",), ("merge", "close"), ("close", "merge"), ("reading", "close"),
             ("close", "reading"))

    def test_an_issue_opened_again_before_the_removal_keeps_its_hold(self):
        """Only the removal itself can come too late: GitHub puts no condition
        on it."""
        for kinds in self.PAIRS:
            for label, at, calls, _said, names in self.releases(kinds):
                delete = self.delete_call(label)
                with self.subTest(**names):
                    if delete in calls[:at + 1]:
                        self.assertNotIn(label, self.held())
                        continue
                    self.assertNotIn(delete, calls)
                    self.assertIn(label, self.held())
                    self.assertIn("blocked by label", self.refused())

    def test_an_issue_that_cannot_be_read_again_keeps_its_hold(self):
        for label, at, calls, said, names in self.releases(("merge", "close"), fail=True):
            with self.subTest(**names):
                if self.delete_call(label) not in calls[:at + 1]:
                    self.assertIn(label, self.held())
                    self.assertIn("HTTP 502", said)

    def test_the_command_names_what_it_released_and_what_stays(self):
        merge, close = self.both("merge", "close")
        real = gh.run

        def run(args, *rest, **kwargs):
            if " ".join(args) == self.delete_call(merge):
                self.reopen()
            return real(args, *rest, **kwargs)
        with mock.patch.object(fleet_github, "run", run):
            said = self.run_ok("release", "10")
        self.assertIn("#20 merged: removed; still held: #30 is open", said)
        self.assertEqual(self.held(), [close])
        self.run_refused("release", "10", says="stays held: #30 is open")

    def test_two_labels_of_one_record_are_each_checked(self):
        label, = self.both("close")
        twin = label.replace("hold-", "hold-0")
        self.put_on(twin)
        first, second = sorted((label, twin))

        def run(args, *rest, **kwargs):
            done = gh.run(args, *rest, **kwargs)
            if " ".join(args) == self.delete_call(first):
                self.reopen()
            return done
        with mock.patch.object(fleet_github, "run", run):
            status, _out, err = gh.tool(hold, "release", "10")
        self.assertEqual((status, self.held()), (1, [second]), err)


class Trust(HoldCase):
    def test_an_outside_record_does_not_explain_a_label(self):
        self.meet("merge")
        body = hold.record_body({"v": 1, "kind": "merge", "repo": REPO, "number": 20,
                                 "reason": "x"}, REPO)
        for login, lifted in (("stranger", False), (gh.FLEET, True)):
            self.edit(lambda state: state["items"][PR].update(labels=[]))
            self.put_on(self.forge(body, login=login))
            if lifted:
                self.run_ok("release", "10")
            else:
                self.run_refused("release", "10", says="has no record")

    def test_a_forged_receipt_or_evidence_does_not_count(self):
        self.set_hold("reading")
        bound_to = hold.record_id(self.held()[0])
        mine = self.edit(lambda state: gh.comment(state, PR, "Frame time: 4 ms."))
        theirs = hold.record_id(self.forge("Frame time: 1 ms."))

        def receipt(evidence, head=OLD, bound=bound_to):
            return hold.receipt_body({"v": 1, "hold": bound, "head": head,
                                      "evidence": evidence}, "a frame time")
        self.forge(receipt(mine))
        self.run_refused("release", "10", says="no reading is posted")
        for bad, says in ((receipt(theirs), "names evidence"), (receipt(mine, bound=1), ""),
                          (receipt(mine, head=NEW), "")):
            self.forge(bad, login=gh.FLEET)
            self.run_refused("release", "10", says=says or "stays held")
        self.forge(receipt(mine), login=gh.FLEET)
        self.run_ok("release", "10")

    def test_a_record_of_another_shape_is_none(self):
        """Its condition is met, and the hold is reported and stays."""
        self.meet("merge")
        item = {"v": 1, "kind": "merge", "repo": REPO, "number": 20, "reason": "x"}
        words = {"v": 1, "kind": "reading", "what": "a frame time", "reason": "x"}
        for good, malformed in ((item, gh.MALFORMED_ITEM), (words, gh.MALFORMED_WORDS)):
            body = hold.record_body(good, REPO)
            marker = json.dumps(good, sort_keys=True)
            self.assertIn(marker, body)
            for field, values in malformed.items():
                for value in values:
                    with self.subTest(kind=good["kind"], field=field, value=value):
                        self.edit(lambda state: state["items"][PR].update(labels=[]))
                        bad = json.dumps({**good, field: value}, sort_keys=True)
                        label = self.forge(body.replace(marker, bad), login=gh.FLEET)
                        self.put_on(label)
                        self.run_refused("release", "10", says="has no record")
                        with self.assertRaisesRegex(hold.Refused, "has no record"):
                            hold.lift(REPO, 10, label)
                        self.assertEqual(self.held(), [label])

    def test_a_quoted_record_is_not_one(self):
        body = hold.record_body({"v": 1, "kind": "owner", "what": "x", "reason": "x"}, REPO)
        self.put_on(self.forge("> " + body, login=gh.FLEET))
        self.assertIn("no record", self.run_ok("show", "10"))

    def test_a_reason_cannot_end_the_marker(self):
        self.run_ok("set", "10", "--reason", 'a --> b "quoted"', *CONDITIONS["merge"])
        self.assertEqual(hold.parse_record(self.row()["comments"][0])["reason"],
                         'a --> b "quoted"')


class Reading(HoldCase):
    def setUp(self):
        super().setUp()
        self.set_hold("reading")
        self.evidence = str(self.edit(lambda state: gh.comment(state, PR, "Frame time: 4 ms.")))

    def test_a_receipt_needs_the_current_head_and_a_fleet_comment(self):
        outside = str(self.edit(
            lambda state: gh.comment(state, PR, "Frame time: 1 ms.", login="stranger")))
        for evidence, head, says in (
                (self.evidence, NEW, "the head is"), (self.evidence, OLD[:6], "the head is"),
                (outside, OLD, "is not a fleet comment"), ("999", OLD, "is not a fleet comment"),
                ("later", OLD, "--evidence takes")):
            with self.subTest(evidence=evidence, head=head):
                self.run_refused("reading", "10", "--evidence", evidence, "--head", head,
                                 says=says)

    def push(self, head):
        self.edit(lambda state: state["items"][PR].update(head=head))

    def post_reading(self, head):
        self.run_ok("reading", "10", "--evidence", self.evidence, "--head", head)

    def interleave(self, release, meanwhile, broken=False):
        """Run `release` once per GitHub call it makes, with `meanwhile` run
        whole before that call; yields after each. `broken` fails every later
        call of the release."""
        at = 0
        while True:
            self.setUp()
            self.post_reading(OLD)
            calls = []

            def run(args, *rest, calls=calls, at=at, **kwargs):
                calls.append(args)
                if len(calls) == at + 1:
                    with mock.patch.object(fleet_github, "run", gh.run):
                        meanwhile()
                elif len(calls) > at and broken:
                    return subprocess.CompletedProcess(args, 1, "", "gh: (HTTP 502)")
                return gh.run(args, *rest, **kwargs)
            label, = self.held()
            with mock.patch.object(fleet_github, "run", run):
                try:
                    release(label)
                except (hold.Refused, hold.Unreadable):
                    pass
            if len(calls) <= at:
                self.assertGreater(at, 5)
                return
            yield calls[at]
            at += 1

    RELEASES = {"command": lambda _label: gh.tool(hold, "release", "10"),
                "reconcile": lambda label: hold.lift(REPO, 10, label)}

    def test_a_push_at_any_point_of_a_release_leaves_the_new_head_held(self):
        for name, release in self.RELEASES.items():
            for before in self.interleave(release, lambda: self.push(NEW)):
                with self.subTest(release=name, before=before):
                    self.assertIn("blocked by label", self.refused() or "")
                    self.run_refused("release", "10", says="older head")
                    self.post_reading(NEW)
                    self.run_ok("release", "10")
                    self.assertIsNone(self.refused())
                    self.assertIn("blocked by label", self.refused("c" * 40))
                    self.assert_no_release_removed_a_bound_label()

    def assert_no_release_removed_a_bound_label(self):
        self.assertEqual([call for call in gh.writes() if "-X DELETE" in call
                          and hold.hold_name(unquote(call.rpartition("/")[2]))[1]], [])

    def test_a_release_run_again_or_twice_at_once_leaves_a_new_head_held(self):
        """The first release stops at each of its calls, or a second one for the
        same head runs whole before it."""
        again = self.RELEASES["command"]
        for name, release in self.RELEASES.items():
            for broken, meanwhile in ((True, lambda: None), (False, lambda: again(None)),
                                      (True, lambda: again(None))):
                for before in self.interleave(release, meanwhile, broken):
                    with self.subTest(release=name, broken=broken, before=before):
                        again(None)
                        self.assertIsNone(self.refused())
                        self.assert_no_release_removed_a_bound_label()
                        self.push(NEW)
                        self.assertIn("blocked by label", self.refused() or "")
                        self.run_refused("release", "10", says="older head")

    def test_each_head_that_was_read_keeps_its_label(self):
        waiting, = self.held()
        for head in (OLD, NEW):
            self.push(head)
            self.post_reading(head)
            self.run_ok("release", "10")
        both = [f"{waiting}.{head[:12]}" for head in (OLD, NEW)]
        self.assertEqual(self.held(), both)
        self.assertIsNone(self.refused(OLD))
        self.assertIsNone(self.refused(NEW))
        self.assertIn("blocked by label", self.refused("c" * 40))
        self.put_on(waiting)
        for head in (OLD, NEW):
            self.assertIn(f"blocked by label {waiting}", self.refused(head))
        self.run_ok("release", "10", "--withdraw")
        self.assertEqual(self.held(), [])

    def test_two_releases_at_once_never_let_an_unread_head_pass(self):
        """The second release is for a newer head, or for the old one again
        after the branch was put back."""
        def newer():
            self.push(NEW)
            self.post_reading(NEW)
            gh.tool(hold, "release", "10")

        def back():
            newer()
            self.push(OLD)
            gh.tool(hold, "release", "10")
        for meanwhile in (newer, back):
            for broken in (False, True):
                for before in self.interleave(self.RELEASES["command"], meanwhile, broken):
                    with self.subTest(meanwhile=meanwhile.__name__, broken=broken, before=before):
                        self.assertTrue(self.held())
                        self.assertIn("blocked by label", self.refused("c" * 40))
                        if self.refused():
                            self.run_ok("release", "10")
                        self.assertIsNone(self.refused())

    def test_a_label_that_does_not_go_on_leaves_the_hold(self):
        for how in ("fail", "lost"):
            with self.subTest(how=how):
                self.setUp()
                self.post_reading(OLD)
                label, = self.held()
                self.edit(lambda state, how=how: state.update({how: ["api -X POST"]}))
                self.assertEqual(gh.tool(hold, "release", "10")[0], 1)
                self.assertIn(label, self.held())
                self.assertIn(f"blocked by label {label}", self.refused())
                self.edit(lambda state, how=how: state.update({how: []}))
                self.run_ok("release", "10")
                self.assertIsNone(self.refused())
                self.assertEqual(len(self.held()), 1)

    def test_a_released_reading_makes_way_for_another_hold(self):
        self.post_reading(OLD)
        self.run_ok("release", "10")
        passed, = self.held()
        self.run_refused("release", "10", says="is not held")
        self.set_hold("reading")
        newer = next(name for name in self.held() if name != passed)
        self.assertIn(f"blocked by label {newer}", self.refused())
        self.push(NEW)
        self.run_refused("reading", "10", "--evidence", self.evidence, "--head", NEW,
                         says="name one with --hold")
        for label in (passed, newer):
            self.run_ok("reading", "10", "--evidence", self.evidence, "--head", NEW,
                        "--hold", str(hold.record_id(label)))
        self.run_ok("release", "10")
        self.assertIsNone(self.refused())
        self.run_refused("release", "10", "--withdraw", says="name one with --hold")
        for record in sorted(set(map(hold.record_id, self.held()))):
            self.run_ok("release", "10", "--withdraw", "--hold", str(record))
        self.assertEqual(self.held(), [])

    def test_a_label_bound_to_a_head_needs_the_record_of_a_reading(self):
        self.run_ok("release", "10", "--withdraw")
        self.set_hold("owner")
        owner, = self.held()
        forged = f"{owner}.{OLD[:12]}"
        self.put_on(forged)
        self.assertIn(f"blocked by label {owner}", self.refused())
        self.assertIn(f"{forged} has no record", self.run_ok("show", "10"))
        self.run_refused("release", "10", says="stays held")

    def bind_by_hand(self, record=None):
        """Leave one label on, bound to the current head as a release would
        write it, for the record with this id. No release ran."""
        record = record or hold.record_id(self.held()[0])
        bound = f"{hold.LABEL}-{record}.{OLD[:12]}"

        def change(state):
            for name in self.held():
                gh.label_off(state, PR, name)
            gh.label_on(state, PR, bound)
        self.edit(change)
        return bound

    def assert_held_by(self, bound, says):
        self.assertIsNone(fleet_merge_class.label_block_reason(self.row()["labels"], head=OLD))
        self.assertIn(f"blocked by label {bound}: ", self.refused())
        self.assertIn(says, self.refused())
        self.assertIn(says, self.run_ok("show", "10"))
        self.run_refused("release", "10", says=says)

    def test_a_bound_label_alone_lets_nothing_pass(self):
        self.assert_held_by(self.bind_by_hand(record=999), "has no record")
        for kind in ("owner", "merge"):
            with self.subTest(kind=kind):
                HoldCase.setUp(self)
                self.set_hold(kind)
                self.assert_held_by(self.bind_by_hand(), "has no record")

    def test_a_bound_label_passes_only_with_a_valid_receipt_for_that_head(self):
        bound = self.bind_by_hand()
        self.assert_held_by(bound, "no reading is posted")

        def receipt(head, evidence):
            return hold.receipt_body({"v": 1, "hold": hold.record_id(bound), "head": head,
                                      "evidence": evidence}, "a frame time")
        for login, head, evidence, says in (
                ("stranger", OLD, int(self.evidence), "no reading is posted"),
                (gh.FLEET, OLD[:12] + "f" * 28, int(self.evidence), "for an older head"),
                (gh.FLEET, OLD, 999, "names evidence")):
            with self.subTest(says=says):
                self.forge(receipt(head, evidence), login=login)
                self.assert_held_by(bound, says)
        self.post_reading(OLD)
        self.assertIsNone(self.refused())

    def test_a_receipt_of_another_shape_is_none(self):
        bound = self.bind_by_hand()
        good = {"v": 1, "hold": hold.record_id(bound), "head": OLD,
                "evidence": int(self.evidence)}
        for field, values in gh.MALFORMED_RECEIPT.items():
            for value in values:
                with self.subTest(field=field, value=value):
                    self.forge(hold.receipt_body({**good, field: value}, "a frame time"),
                               login=gh.FLEET)
                    self.assert_held_by(bound, "no reading is posted")
        self.forge(hold.receipt_body(good, "a frame time"), login=gh.FLEET)
        self.assertIsNone(self.refused())

    def test_evidence_that_is_deleted_holds_the_head_again(self):
        self.post_reading(OLD)
        self.run_ok("release", "10")
        self.assertIsNone(self.refused())
        self.edit(lambda state: state["items"][PR].update(comments=[
            row for row in state["items"][PR]["comments"] if str(row["id"]) != self.evidence]))
        self.assert_held_by(self.held()[0], "names evidence")

    def test_a_bound_label_waits_for_records_that_are_not_readable_yet(self):
        bound = self.bind_by_hand()
        self.edit(lambda state: gh.lag(state, PR))
        self.post_reading(OLD)
        self.assert_held_by(bound, "no reading is posted")
        self.edit(lambda state: state["items"][PR].pop("stale"))
        self.assertIsNone(self.refused())
        self.edit(lambda state: state.update(fail=["issues/10/comments"]))
        with self.assertRaises(hold.Unreadable):
            self.refused()

    def test_a_push_after_the_reading_makes_it_stale(self):
        self.run_ok("reading", "10", "--evidence",
                    f"https://github.com/{REPO}/pull/10#issuecomment-{self.evidence}",
                    "--head", OLD[:12])
        self.edit(lambda state: state["items"][PR].update(head=NEW))
        self.run_refused("release", "10", says="older head")
        self.run_ok("reading", "10", "--evidence", self.evidence, "--head", NEW)
        self.run_ok("release", "10")


class Dispatched(HoldCase):
    dispatch = {"FLEET_DISPATCH_ID": "one"}

    def test_it_sets_every_kind_and_never_finishes_the_owners_step(self):
        self.set_hold("owner")
        for how in ("--owner-done", "--withdraw"):
            self.run_refused("release", "10", how, says="owner step")
        self.run_refused("release", "10", says=f"the owner has not added {PERMIT}")
        self.assertTrue(self.held())

    def test_it_lifts_an_owner_step_the_owners_label_has_met(self):
        self.set_hold("owner")
        self.put_on(PERMIT)
        self.run_ok("release", "10")
        self.assertFalse(self.held())

    def test_it_withdraws_only_its_own_hold(self):
        self.set_hold("merge")
        with mock.patch.dict(os.environ, {"FLEET_DISPATCH_ID": "two"}):
            self.run_refused("release", "10", "--withdraw", says="a hold it set itself")
        self.run_ok("release", "10", "--withdraw")
        self.assertFalse(self.held())

    def test_it_does_not_withdraw_a_bare_label(self):
        self.edit(lambda state: gh.label_on(state, PR, hold.LABEL))
        self.run_refused("release", "10", "--withdraw", says="a hold it set itself")


    def test_the_label_write_covers_one_holds_own_label_and_nothing_else(self):
        good = {"repo": REPO, "number": 10, "label": f"{hold.LABEL}-5"}
        for field, values in {
                "repo": ("", "o", "o/r/x", "o/..", "o/r?x=1"),
                "number": (0, -1, True, "10", 10.0),
                "label": (hold.LABEL, f"{hold.LABEL}-", f"{hold.LABEL}-junk", f"{hold.LABEL}-5.ab",
                          f"{hold.LABEL}-5,human:hold", "human:hold", "fleet:wip", "")}.items():
            for value in values:
                for on in (True, False):
                    with self.subTest(field=field, value=value, on=on), \
                            self.assertRaises(fleet_label_guard.LabelRefused):
                        fleet_github.write_hold_label(**{**good, field: value}, on=on)
        self.assertEqual(gh.writes(), [])
        for label in (good["label"], f"{good['label']}.{OLD[:12]}"):
            for on in (True, False):
                done = fleet_github.write_hold_label(REPO, 10, label, on)
                self.assertEqual(done.returncode, 0, done.stderr)

    def test_the_guard_knows_the_hold_labels_by_the_same_names(self):
        self.assertEqual(fleet_label_guard.HOLD_LABEL, hold.LABEL)
        for tail in ("", "-", "-5", "-x", "-5.", f"-5.{OLD[:12]}", f"-5.{OLD[:11]}",
                     f"-5.{OLD[:13]}", f"-5.{'A' * 12}", "-5-6", " -5"):
            with self.subTest(tail=tail):
                name = hold.LABEL + tail
                self.assertEqual(bool(fleet_label_guard.RECORD_LABEL.fullmatch(name)),
                                 bool(hold.hold_name(name)))


class Command(HoldCase):
    def test_the_installed_command_sets_and_lifts_over_a_path_gh(self):
        bin_dir = self.dir / "bin"
        bin_dir.mkdir()
        shutil.copy(TESTS / "lib_merge_hold_gh.py", bin_dir / "gh")
        (bin_dir / "gh").chmod(0o755)
        (bin_dir / "gh.bat").write_text('@echo off\npython3 "%~dp0gh" %*\n', encoding="utf-8")
        env = {**os.environ, "PATH": f"{bin_dir}{os.pathsep}{os.environ['PATH']}"}

        def command(*argv, **kwargs):
            return subprocess.run([sys.executable, *map(str, argv)], env=env, text=True,
                                  capture_output=True, timeout=120, check=False, **kwargs)
        done = command(SUBJECT, "set", "10", *WHY, *CONDITIONS["merge"])
        self.assertEqual(done.returncode, 0, done.stderr)
        label, = self.held()
        self.meet("merge")
        for named, says in ((f"{hold.LABEL}-1", "any more"), (label, "R17 lifted")):
            finding = {"apply": {"type": hold.LIFT, "repo": REPO, "pr": 10, "label": named}}
            done = command(ROOT / "fleet_merge_hold.py", "apply", input=json.dumps(finding))
            self.assertEqual(done.returncode, 0, done.stderr)
            self.assertIn(says, done.stdout)
        self.assertFalse(self.held())


class BehindTheGuard(HoldCase):
    """The installed command where a dispatched session runs it: the token shim
    first on PATH, the label guard behind it and the stand-in as the real gh."""
    TOKENS = {"GH_TOKEN": "inherited-one", "GITHUB_TOKEN": "inherited-two"}

    def setUp(self):
        super().setUp()
        cli = self.dir / "cli"
        cli.mkdir()
        shutil.copy(TESTS / "lib_merge_hold_gh.py", cli / "gh")
        (cli / "gh").chmod(0o755)
        (cli / "gh.bat").write_text('@echo off\npython3 "%~dp0gh" %*\n', encoding="utf-8")
        path = [str(cli), os.environ["PATH"]]
        self.pin = cli / "gh.bat"
        if os.name != "nt":
            # Native Python finds no extensionless shim, and fleet-up pins gh.exe there.
            self.pin = self.dir / "bin" / "gh"
            self.pin.parent.mkdir()
            self.pin.symlink_to(ROOT / "gh")
            path.insert(0, str(self.pin.parent))
        self.seen_log = self.dir / "seen.log"
        self.events = self.dir / "events"
        self.env = {**os.environ, **self.TOKENS, "FLEET_GH_IDENTITY": "user",
                    "HOLD_GH_SEEN": str(self.seen_log), "PATH": os.pathsep.join(path)}

    def account(self, on):
        """The accounting environment fleet-up gives a pane, or none of it."""
        if on:
            self.env.update(
                FLEET_GH_ACCOUNTING="1", FLEET_GH_REAL=str(self.pin),
                FLEET_GH_LAUNCHER=str(ROOT / "gh-accounting-bin" / "gh"),
                FLEET_GH_PYTHON=sys.executable, FLEET_GH_EVENT_ROOT=str(self.events))

    def start(self, argv, dispatch=None, **kwargs):
        env = {**self.env, **({"FLEET_DISPATCH_ID": dispatch} if dispatch else {})}
        return subprocess.run([str(arg) for arg in argv], env=env, text=True, capture_output=True,
                              timeout=120, check=False, **kwargs)

    def command(self, *args, dispatch="one"):
        done = self.start([sys.executable, SUBJECT, *args], dispatch)
        self.assertEqual((done.returncode, done.stderr), (0, ""), done.stdout)
        return done.stdout

    def command_refused(self, *args, says, dispatch="one"):
        before = self.row(), gh.writes()
        done = self.start([sys.executable, SUBJECT, *args], dispatch)
        self.assertEqual(done.returncode, 1, done.stdout)
        self.assertIn(says, done.stderr)
        self.assertEqual((self.row(), gh.writes()), before)

    def label_writes(self):
        """Every label write that reached the stand-in, as `(method, label)`."""
        found = []
        for call in gh.writes():
            words = call.split()
            if words[0] == "api":
                last = unquote(words[-1])
                found.append((words[2], last.partition("=")[2] or last.rpartition("/")[2]))
        return found

    def direct_writes_are_refused(self, label):
        """The tool's own two calls, made as a session would make them."""
        labels = f"repos/{REPO}/issues/10/labels"
        before = self.row(), gh.writes()
        bash = shutil.which("bash") or "bash"
        for launcher in ([bash, ROOT / "gh"], [sys.executable, ROOT / "fleet_github.py", "launch"]):
            for call in (["-X", "DELETE", f"{labels}/{label.replace(':', '%3A')}"],
                         ["-X", "POST", labels, "-f", f"labels[]={label}"]):
                done = self.start([*launcher, "api", *call], "one")
                self.assertEqual(done.returncode, 1, done.stderr)
                self.assertIn("fleet-merge-hold release", done.stderr)
        self.assertEqual((self.row(), gh.writes()), before)

    def rest_write_events(self):
        events = [json.loads(path.read_text(encoding="utf-8"))
                  for path in self.events.rglob("[!.]*.json")]
        return [e for e in events if (e["route"], e["access"]) == ("rest", "write")]

    def test_a_dispatched_session_uses_the_tool_and_no_direct_write(self):
        for accounting in (False, True):
            with self.subTest(accounting=accounting):
                self.setUp()
                self.account(accounting)
                self.command("set", "10", *WHY, *CONDITIONS["merge"])
                first, = self.held()
                self.assertEqual(self.row()["comments"][0]["id"], hold.record_id(first))
                self.direct_writes_are_refused(first)
                self.command_refused("release", "10", "--withdraw", dispatch="two",
                                     says="a hold it set itself")
                self.command("release", "10", "--withdraw")
                self.assertEqual(self.held(), [])

                self.command("set", "10", *WHY, *CONDITIONS["reading"])
                second, = self.held()
                evidence = self.edit(lambda state: gh.comment(state, PR, "Frame time: 4 ms."))
                self.command("reading", "10", "--evidence", evidence, "--head", OLD)
                self.command("release", "10")
                bound = f"{second}.{OLD[:12]}"
                self.assertEqual(self.held(), [bound])

                self.assertEqual(self.label_writes(), [
                    ("POST", first), ("DELETE", first),
                    ("POST", second), ("POST", bound), ("DELETE", second)])
                seen = [json.loads(line)
                        for line in self.seen_log.read_text(encoding="utf-8").splitlines()]
                labels = [call for call in seen if call["argv"][0] == "api"]
                self.assertEqual(len(labels), 5)
                for call in labels:
                    self.assertEqual((call["dispatch"], call["tokens"]), ("one", {}))
                self.assertEqual(len(self.rest_write_events()), 5 if accounting else 0)

    def test_an_owner_step_and_reconcile_need_no_dispatch(self):
        for accounting in (False, True):
            with self.subTest(accounting=accounting):
                self.setUp()
                self.account(accounting)
                self.command("set", "10", *WHY, *CONDITIONS["owner"])
                for how in ("--owner-done", "--withdraw"):
                    self.command_refused("release", "10", how, says="owner step")
                self.command("release", "10", "--owner-done", dispatch=None)
                self.assertEqual(self.held(), [])

                self.command("set", "10", *WHY, *CONDITIONS["close"])
                label, = self.held()
                self.meet("close")
                finding = {"apply": {"type": hold.LIFT, "repo": REPO, "pr": 10, "label": label}}
                done = self.start([sys.executable, ROOT / "fleet_merge_hold.py", "apply"],
                                  input=json.dumps(finding))
                self.assertIn("R17 lifted", done.stdout, done.stderr)
                self.assertEqual(self.held(), [])

    @unittest.skipIf(os.name == "nt", "the minter is a shell script native Python cannot start")
    def test_an_installation_token_is_refreshed_as_the_shim_does(self):
        minter = self.dir / "bin" / "fleet-gh-token"
        for minted, given in (("ghs_new", "ghs_new"), ("", "ghs_old")):
            with self.subTest(minted=minted):
                minter.write_text(f"#!/bin/sh\necho {minted}\n", encoding="utf-8")
                minter.chmod(0o755)
                self.env.update(FLEET_GH_IDENTITY="", GH_TOKEN="ghs_old")
                self.command("set", "10", *WHY, *CONDITIONS["merge"])
                self.command("release", "10", "--withdraw")
                seen = self.seen_log.read_text(encoding="utf-8").splitlines()
                self.assertEqual(json.loads(seen[-2])["argv"][2], "DELETE")
                self.assertEqual(json.loads(seen[-2])["tokens"]["GH_TOKEN"], given)


if __name__ == "__main__":
    unittest.main()
