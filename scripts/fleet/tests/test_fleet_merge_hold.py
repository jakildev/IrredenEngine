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
DELETE = f"api -X DELETE repos/{REPO}/issues/10/labels/fleet%3Amerge-hold"
NEWER = {"kind": "close", "repo": REPO, "number": 30, "reason": "a second session's"}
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
        return hold.LABEL in self.row()["labels"]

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
    def test_each_kind_adds_the_label_and_one_bound_record(self):
        for kind, condition in CONDITIONS.items():
            with self.subTest(kind=kind):
                self.setUp()
                self.assertIn("held:", self.run_ok("set", "10", *WHY, *condition))
                row = self.row()
                self.assertIn(hold.LABEL, row["labels"])
                record, = (hold.parse_record(c) for c in row["comments"])
                self.assertEqual(record["kind"], kind)
                self.assertEqual(record["event"], row["events"][-1]["id"])
                self.assertIn(WHY[1], row["comments"][0]["body"])
                self.assertEqual(len(gh.writes()), 2)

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

    def test_a_bare_label_takes_a_record_only_on_request(self):
        self.edit(lambda state: gh.label_on(state, PR, hold.LABEL))
        self.run_refused("set", "10", *WHY, *CONDITIONS["merge"], says="--adopt")
        self.run_ok("set", "10", *WHY, *CONDITIONS["merge"], "--adopt")
        self.assertEqual([w.split()[0] for w in gh.writes()], ["pr"])
        self.assertIn("waits for #20 to merge", self.run_ok("show", "10"))

    def test_a_failed_comment_leaves_the_merge_blocked_and_says_so(self):
        self.edit(lambda state: state["fail"].append("pr comment"))
        status, _, err = gh.tool(hold, "set", "10", *WHY, *CONDITIONS["merge"])
        self.assertEqual(status, 1)
        self.assertIn("blocks the merge without a complete record", err)
        self.assertTrue(self.held())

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
                before = len(gh.writes())
                self.run_ok("release", "10")
                self.assertEqual(gh.writes()[before:], [COMMENT, DELETE])
                self.assertEqual(self.row()["labels"], ["fleet:approved"])
                self.assertIsNone(hold.unreleased(REPO, 10))

    def test_an_owner_step_is_released_only_as_done(self):
        self.set_hold("owner")
        self.run_refused("release", "10", says="only the owner releases it")
        self.run_ok("release", "10", "--owner-done")
        self.assertFalse(self.held())

    def test_owner_done_does_not_release_another_kind(self):
        self.set_hold("merge")
        self.run_refused("release", "10", "--owner-done", says="does not wait for an owner step")

    def test_a_reapplied_label_does_not_inherit_the_old_record(self):
        self.set_hold("merge")
        self.edit(lambda state: (gh.label_off(state, PR, hold.LABEL),
                                 gh.label_on(state, PR, hold.LABEL)))
        self.meet("merge")
        self.run_refused("release", "10", says="has no record")
        self.assertTrue(self.held())

    def replace_on_delete(self, **extra):
        self.set_hold("merge")
        self.meet("merge")
        self.edit(lambda state: state.update(on_delete={"label": hold.LABEL, **extra}))

    def test_a_hold_set_between_the_read_and_the_removal_is_put_back(self):
        self.replace_on_delete()
        self.assertIn("put back", self.run_ok("release", "10"))
        self.assertTrue(self.held())
        self.run_refused("release", "10", says="has no record")

    def test_a_replaced_hold_comes_back_with_its_record(self):
        self.replace_on_delete(record=NEWER)
        self.assertIn("waits for #30 to close", self.run_ok("release", "10"))
        self.assertIn("waits for #30 to close (waiting", self.run_ok("show", "10"))
        self.meet("close")
        self.run_ok("release", "10")
        self.assertIsNone(hold.unreleased(REPO, 10))

    def test_a_failed_check_after_the_removal_leaves_the_newer_hold_known(self):
        for fail in ("/events", "/comments", "pulls/10", "api -X POST"):
            with self.subTest(fail=fail):
                self.setUp()
                self.replace_on_delete(record=NEWER, fail=[fail])
                self.assertIn("could not be ruled out", self.run_ok("release", "10"))
                self.assertFalse(self.held())
                self.edit(lambda state: state.update(fail=[]))
                self.assertEqual(hold.unreleased(REPO, 10).record["number"], 30)
                self.run_refused("set", "10", *WHY, *CONDITIONS["owner"],
                                 says="without a release")
                self.assertIn("put back", hold.restore(REPO, 10))
                self.assertTrue(self.held())
                self.assertIsNone(hold.restore(REPO, 10))

    def test_a_record_shows_a_newer_hold_the_event_list_does_not_have_yet(self):
        self.replace_on_delete(record=NEWER, fail=["pulls/10"])
        self.run_ok("release", "10")

        def lag(state):
            row = state["items"][PR]
            row["events"] = row["events"][:1]
        self.edit(lag)
        self.assertEqual(hold.unreleased(REPO, 10).record["number"], 30)

    def test_a_removal_without_the_tool_is_no_release(self):
        self.set_hold("owner")
        self.edit(lambda state: gh.label_off(state, PR, hold.LABEL))
        body = hold.release_body(self.row()["events"][0]["id"], "done")
        self.edit(lambda state: gh.comment(state, PR, body, login="stranger"))
        self.assertIsNotNone(hold.unreleased(REPO, 10))
        self.assertIn("the owner: apply human:baseline-raise", hold.restore(REPO, 10))
        self.run_ok("release", "10", "--owner-done")
        self.assertIsNone(hold.unreleased(REPO, 10))

    def test_a_release_that_cannot_be_recorded_keeps_the_label(self):
        self.set_hold("merge")
        self.meet("merge")
        self.edit(lambda state: state["fail"].append("pr comment"))
        self.run_refused("release", "10", says="was not posted", writes=[COMMENT])
        self.assertTrue(self.held())

    def test_a_pull_request_never_held_has_no_comment_read(self):
        self.edit(lambda state: state["fail"].append("/comments"))
        self.assertIsNone(hold.unreleased(REPO, 10))

    def test_an_unreadable_condition_stays_held(self):
        self.set_hold("merge")
        self.meet("merge")
        self.edit(lambda state: state["fail"].append("issues/20"))
        self.run_refused("release", "10", says="HTTP 502")
        self.assertTrue(self.held())


class Trust(HoldCase):
    def forge(self, body, login="stranger"):
        return self.edit(lambda state: gh.comment(state, PR, body, login=login))

    def test_an_outside_record_does_not_explain_a_bare_label(self):
        event = self.edit(lambda state: gh.label_on(state, PR, hold.LABEL))
        self.meet("merge")
        body = hold.record_body({"v": 1, "event": event, "kind": "merge", "repo": REPO,
                                 "number": 20, "reason": "x"}, REPO)
        self.forge(body)
        self.run_refused("release", "10", says="has no record")
        self.forge(body, login=gh.FLEET)
        self.run_ok("release", "10")

    def test_a_forged_receipt_or_evidence_does_not_count(self):
        self.set_hold("reading")
        event = self.row()["events"][-1]["id"]
        mine = self.edit(lambda state: gh.comment(state, PR, "Frame time: 4 ms."))
        theirs = self.forge("Frame time: 1 ms.")

        def receipt(evidence, head=OLD, bound=event):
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
        event = self.edit(lambda state: gh.label_on(state, PR, hold.LABEL))
        body = hold.record_body({"v": 1, "event": event, "kind": "owner", "what": "x",
                                 "reason": "x"}, REPO)
        self.forge("> " + body, login=gh.FLEET)
        self.assertIn("no record", self.run_ok("show", "10"))

    def test_records_that_disagree_stay_held(self):
        self.set_hold("merge")
        event = self.row()["events"][-1]["id"]
        self.meet("merge")
        self.forge(hold.record_body({"v": 1, "event": event, "kind": "owner", "what": "x",
                                     "reason": "x"}, REPO), login=gh.FLEET)
        self.run_refused("release", "10", says="two records disagree")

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
        event = self.row()["events"][-1]["id"]
        self.meet("merge")
        for bound, says in ((event - 1, "a newer hold was set"), (event, "R17 lifted")):
            finding = {"apply": {"type": hold.LIFT, "repo": REPO, "pr": 10, "event": bound}}
            done = command(ROOT / "fleet_merge_hold.py", "apply", input=json.dumps(finding))
            self.assertEqual(done.returncode, 0, done.stderr)
            self.assertIn(says, done.stdout)
        self.assertFalse(self.held())


if __name__ == "__main__":
    unittest.main()
