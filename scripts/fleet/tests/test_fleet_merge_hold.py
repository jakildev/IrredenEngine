"""Tests for fleet-merge-hold: the merge-only hold, its record and its release.

GitHub is `lib_merge_hold_gh.py`, a stateful stand-in that fails closed. The
cases call it in process; one runs the installed command over a PATH `gh`.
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

TESTS = Path(__file__).resolve().parent
ROOT = TESTS.parent
SUBJECT = ROOT / "fleet-merge-hold"
if not SUBJECT.is_file():
    print("SKIP: fleet-merge-hold subject absent", file=sys.stderr)
    sys.exit(3)
sys.path[:0] = [str(ROOT), str(TESTS)]
import fleet_github  # noqa: E402
import fleet_merge_hold as hold  # noqa: E402
import lib_merge_hold_gh as gh  # noqa: E402

REPO = "jakildev/IrredenEngine"
PR = f"{REPO}#10"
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
                      mock.patch.object(fleet_github, "run", gh.run)):
            patch.start()
            self.addCleanup(patch.stop)
        self.edit(lambda state: None, gh.new_state(**{
            PR: gh.item(labels=["fleet:approved"], head=OLD),
            f"{REPO}#20": gh.item(), f"{REPO}#30": gh.item(pull=False)}))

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

    @staticmethod
    def delete_calls(label):
        name = label.replace(":", "%3A")
        return [f"api -X DELETE repos/{REPO}/issues/10/labels/{name}",
                f"api -X DELETE repos/{REPO}/labels/{name}"]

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

    def test_the_record_names_its_item_by_repository(self):
        self.run_ok("set", "10", *WHY, "--after-close", f"{REPO}#30")
        record = hold.parse_record(self.row()["comments"][0])
        self.assertEqual((record["repo"], record["number"]), (REPO, 30))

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
                self.assertEqual(gh.writes()[before:], [*self.delete_calls(label), COMMENT])
                self.assertEqual(self.row()["labels"], ["fleet:approved"])

    def test_an_owner_step_is_released_only_as_done(self):
        self.set_hold("owner")
        self.run_refused("release", "10", says="only the owner releases it")
        self.run_ok("release", "10", "--owner-done")
        self.assertFalse(self.held())

    def test_owner_done_does_not_release_another_kind(self):
        self.set_hold("merge")
        self.run_refused("release", "10", "--owner-done", says="does not wait for an owner step")

    def test_a_reapplied_label_does_not_inherit_its_met_condition(self):
        self.set_hold("merge")
        label, = self.held()
        self.edit(lambda state: (gh.label_off(state, PR, label), gh.label_on(state, PR, label)))
        self.meet("merge")
        self.run_refused("release", "10", says="taken off and put back")
        self.assertEqual(self.held(), [label])

    def test_a_label_another_pull_request_carries_stays_in_the_label_list(self):
        self.set_hold("merge")
        self.meet("merge")
        label, = self.held()
        other = f"{REPO}#11"
        self.edit(lambda state: (state["items"].update({other: gh.item()}),
                                 gh.label_on(state, other, label)))
        before = len(gh.writes())
        self.run_ok("release", "10")
        self.assertEqual(gh.writes()[before:], [self.delete_calls(label)[0], COMMENT])
        self.assertEqual(self.row(other)["labels"], [label])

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


class Interleaved(HoldCase):
    """Two sessions on one pull request. The second one runs whole before one
    GitHub call of the first, for every call the first makes."""

    MET = ("release", "10")
    CLOSE = ("set", "10", "--reason", "a second session's", *CONDITIONS["close"])

    def orders(self, first, *second, stale=False, broken=False):
        """`(first's status, second's, held kinds)` for each call of `first`.
        `second` is a list of commands, and its status is the last one's.
        `stale` freezes the event and comment lists where `second` starts;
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
                self.assertGreater(at, 2)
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
        theirs = self.forge("Frame time: 1 ms.")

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

    def test_a_push_during_the_release_keeps_the_hold(self):
        """A push before each GitHub call of a release, by the command and by
        reconcile. From the removal on it is a push to a PR that is not held."""
        label, = self.held()
        for release in (lambda: gh.tool(hold, "release", "10")[0],
                        lambda: hold.lift(REPO, 10, label)):
            at, kept = 0, []
            while True:
                self.edit(lambda state: (state["items"].pop(PR), state.update(next=100)))
                self.edit(lambda state: state["items"].update(
                    {PR: gh.item(labels=["fleet:approved"], head=OLD)}))
                self.set_hold("reading")
                evidence = self.edit(lambda state: gh.comment(state, PR, "Frame time: 4 ms."))
                self.run_ok("reading", "10", "--evidence", str(evidence), "--head", OLD)
                calls = []

                def run(args, *rest, calls=calls, at=at, **kwargs):
                    calls.append(args)
                    if len(calls) == at + 1:
                        self.edit(lambda state: state["items"][PR].update(head=NEW))
                    return gh.run(args, *rest, **kwargs)
                with mock.patch.object(fleet_github, "run", run):
                    try:
                        release()
                    except hold.Refused:
                        pass
                if len(calls) <= at:
                    break
                kept.append(bool(self.held()))
                at += 1
            removal = next(i for i, call in enumerate(calls) if "DELETE" in call)
            self.assertEqual(kept, [i < removal for i in range(len(calls))])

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
        self.assertTrue(self.held())

    def test_it_withdraws_only_its_own_hold(self):
        self.set_hold("merge")
        with mock.patch.dict(os.environ, {"FLEET_DISPATCH_ID": "two"}):
            self.run_refused("release", "10", "--withdraw", says="a hold it set itself")
        self.run_ok("release", "10", "--withdraw")
        self.assertFalse(self.held())

    def test_it_does_not_withdraw_a_bare_label(self):
        self.edit(lambda state: gh.label_on(state, PR, hold.LABEL))
        self.run_refused("release", "10", "--withdraw", says="a hold it set itself")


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


if __name__ == "__main__":
    unittest.main()
