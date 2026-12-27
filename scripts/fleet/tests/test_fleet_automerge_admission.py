"""Which pull requests fleet-automerge considers: the conf that turns the lane
on, its class list, the accounts it serves, owed smoke and a red master.

Runs on test_fleet_automerge's fixture.
"""

import os
import re
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from test_fleet_automerge import (  # noqa: E402
    ASYNC_PUT,
    CANDIDATE_READ,
    CODE_FILE,
    DOCS_FILE,
    GREEN,
    HEAD_A,
    HEAD_B,
    OBJECTIVE_FILE,
    PERMIT,
    REPO_SLUGS,
    REREVIEW_GREEN,
    SLUG,
    TRACKER_READ,
    AutomergeCase,
    eligible_pr,
    graded,
)


class Enablement(AutomergeCase):
    def test_disabled_lane_is_a_noop_logged_once(self):
        self.write_conf("FLEET_RUNTIMES=claude\n")
        first = self.run_tool("--auto", "--repo", SLUG)
        second = self.run_tool("--auto", "--repo", SLUG)
        self.assertEqual((first.returncode, second.returncode), (0, 0))
        self.assertIn("lane disabled", first.stderr)
        self.assertNotIn("lane disabled", second.stderr)
        self.assert_no_writes()
        self.assertEqual(self.gh_calls(CANDIDATE_READ), [])
        self.assertFalse(self.ledger.exists())

    def test_disabled_log_rearms_after_enablement(self):
        self.write_conf("FLEET_RUNTIMES=claude\n")
        self.run_tool("--auto", "--repo", SLUG)
        self.write_conf("FLEET_AUTOMERGE_CLASSES=rebless\n")
        self.run_tool("--auto", "--repo", SLUG)
        self.assertEqual(len(self.events("merge")), 1)
        self.write_conf("FLEET_RUNTIMES=claude\n")
        again = self.run_tool("--auto", "--repo", SLUG)
        self.assertIn("lane disabled", again.stderr)

    def test_environment_cannot_enable(self):
        self.write_conf("FLEET_RUNTIMES=claude\n")
        result = self.run_tool("--auto", "--repo", SLUG,
                               env_extra={"FLEET_AUTOMERGE_CLASSES": "rebless",
                                          "FLEET_AUTOMERGE_HOLD_SECS": "0"})
        self.assertIn("lane disabled", result.stderr)
        self.assert_no_writes()

    def test_cli_cannot_enable(self):
        self.write_conf("FLEET_RUNTIMES=claude\n")
        for argv in (["--auto", "--classes", "rebless"], ["--auto", "--enable", "rebless"],
                     ["--auto", "--dry-run"], ["--auto", "rebless"]):
            with self.subTest(argv=argv):
                result = self.run_tool(*argv, "--repo", SLUG)
                self.assertEqual(result.returncode, 2, result.stderr)
        self.assert_no_writes()

    def test_repo_outside_the_opt_in_is_a_noop_logged_once(self):
        first = self.run_tool("--auto", "--repo", "game")
        second = self.run_tool("--auto", "--repo", "game")
        self.assertEqual((first.returncode, second.returncode), (0, 0))
        self.assertIn("is not in FLEET_AUTOMERGE_REPOS (engine)", first.stderr)
        self.assertNotIn("FLEET_AUTOMERGE_REPOS", second.stderr)
        self.assert_no_writes()
        self.assertEqual(self.gh_calls("pr list"), [])
        dry = self.run_tool("--dry-run", "--repo", "game")
        self.assertIn("repos=engine", dry.stdout)
        self.assertIn("auto:rebless: repo not in FLEET_AUTOMERGE_REPOS", dry.stdout)
        self.assertIn("1 candidate(s), 0 would merge, 0 writes", dry.stdout)
        self.assert_no_writes()

    def test_repo_opt_in_merges_there(self):
        self.set_state({"10": eligible_pr(10, HEAD_A)}, repo=REPO_SLUGS["game"])
        self.write_conf('FLEET_AUTOMERGE_CLASSES=rebless\nFLEET_AUTOMERGE_REPOS="engine game"\n')
        result = self.run_tool("--auto", "--repo", "game")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual([(e["repo"], e["pr"]) for e in self.events("merge")],
                         [(REPO_SLUGS["game"], 10)])
        self.assertEqual(len(self.gh_calls("pr merge")), 1)

    def test_environment_cannot_add_a_repo(self):
        result = self.run_tool("--auto", "--repo", "game",
                               env_extra={"FLEET_AUTOMERGE_REPOS": "engine game"})
        self.assertIn("is not in FLEET_AUTOMERGE_REPOS", result.stderr)
        self.assert_no_writes()

    def test_malformed_conf_enables_nothing(self):
        self.write_conf("FLEET_AUTOMERGE_CLASSES=rebless,code\n")
        result = self.run_tool("--auto", "--repo", SLUG)
        self.assertIn("lane disabled", result.stderr)
        self.assertIn("unknown class", result.stderr)
        self.assert_no_writes()

    def test_kill_switch_logged_once_and_rearmed(self):
        (self.home / ".fleet" / "automerge.off").write_text("")
        result = self.run_tool("--auto", "--repo", SLUG)
        self.assertIn("kill switch", result.stderr)
        self.assertNotIn("kill switch", self.run_tool("--auto", "--repo", SLUG).stderr)
        self.assert_no_writes()
        (self.home / ".fleet" / "automerge.off").unlink()
        self.run_tool("--auto", "--repo", SLUG)
        self.assertEqual(len(self.events("merge")), 1)
        (self.home / ".fleet" / "automerge.off").write_text("")
        self.assertIn("kill switch", self.run_tool("--auto", "--repo", SLUG).stderr)
        dry = self.run_tool("--dry-run", "--repo", SLUG)
        self.assertIn("kill-switch=present", dry.stdout)
        self.assertIn("0 would merge", dry.stdout)

    def test_lock_held_elsewhere_stands_down(self):
        lock = self.state_dir / "automerge.lock.d"
        lock.mkdir()
        (lock / "pid").write_text(f"{os.getpid()}\n")
        result = self.run_tool("--auto", "--repo", SLUG)
        self.assertIn("holds the lock", result.stderr)
        self.assert_no_writes()

    def test_stale_lock_is_broken(self):
        lock = self.state_dir / "automerge.lock.d"
        lock.mkdir()
        (lock / "pid").write_text("999999\n")
        self.run_tool("--auto", "--repo", SLUG)
        self.assertEqual(len(self.events("merge")), 1)


class AllClass(AutomergeCase):
    """`all` admits any path, the fleet's own control files included."""

    def setUp(self):
        super().setUp()
        self.write_conf("FLEET_AUTOMERGE_CLASSES=all\n")

    def test_code_merges_and_the_ledger_says_what_it_touched(self):
        self.set_state({"10": eligible_pr(10, HEAD_A, files=[
            CODE_FILE, "engine/fixture/src/other.cpp", "engine/fixture/CLAUDE.md",
            "scripts/fleet/fleet-fixture", ".github/workflows/fixture.yml"])})
        result = self.run_tool("--auto", "--repo", SLUG)
        self.assertIn("merged=1", result.stderr)
        merge = self.events("merge")[0]
        self.assertEqual(merge["class"], "all")
        self.assertEqual(merge["files"], 5)
        self.assertEqual(merge["areas"], ["engine/fixture", ".github", "scripts/fleet"])
        self.assertEqual(merge["flags"], ["fleet-control", "instructions"])
        self.assertTrue(self.state()["pulls"]["10"]["comments"][0].startswith(
            "Auto-merged (class=all): approved by jakildev"))

    def test_narrower_sets_keep_their_own_class(self):
        self.run_tool("--auto", "--repo", SLUG)
        self.assertEqual(self.events("merge")[0]["class"], "rebless")

    def test_a_set_past_the_file_listing_still_refuses(self):
        self.set_state({"10": eligible_pr(10, HEAD_A, files=[CODE_FILE], changedFiles=3001)})
        self.assert_refused("changed-file count 3001 != listed 1")


class ObjectiveFiles(AutomergeCase):
    """An objective file keeps its pull request for the owner under any class
    list; the same pull request without it merges."""

    REASON = f"{OBJECTIVE_FILE} is an objective file, which only the owner merges"

    def setUp(self):
        super().setUp()
        self.write_conf("FLEET_AUTOMERGE_CLASSES=all\n")

    def assert_owners(self, **over):
        self.gh_log.write_text("")
        self.set_state({"10": eligible_pr(10, HEAD_A, **over)})
        result = self.assert_refused(self.REASON)
        self.assertNotIn("class=", result.stderr)
        self.assertEqual(self.gh_calls(ASYNC_PUT), [])
        dry = self.run_in_process("--dry-run", "--repo", SLUG)
        self.assertRegex(dry.stdout, r"PR #10  human .*reason=" + re.escape(self.REASON))

    def merge_event(self, **over):
        self.set_state({"10": eligible_pr(10, HEAD_A, **over)})
        result = self.run_in_process("--auto", "--repo", SLUG)
        self.assertIn("merged=1", result.stderr)
        return self.events("merge")[-1]

    def test_the_owners_baseline_permit_does_not_admit_an_objective_file(self):
        self.assert_owners(files=[CODE_FILE, OBJECTIVE_FILE],
                           labels=["fleet:approved", PERMIT], baseline_status=graded(True))

    def test_one_objective_file_holds_the_pull_request(self):
        for files in ([CODE_FILE, OBJECTIVE_FILE], [OBJECTIVE_FILE], [DOCS_FILE, OBJECTIVE_FILE]):
            with self.subTest(files=files):
                self.assert_owners(files=files)

    def test_no_class_list_admits_it(self):
        self.write_conf('FLEET_AUTOMERGE_CLASSES="rebless docs ratchet all"\n')
        self.assert_owners(files=[CODE_FILE, OBJECTIVE_FILE])

    def test_a_rename_out_of_the_directory_is_held(self):
        self.assert_owners(files=[DOCS_FILE], renamed={DOCS_FILE: OBJECTIVE_FILE})

    def test_the_same_pull_request_without_it_merges(self):
        self.assertEqual(self.merge_event(files=[CODE_FILE])["class"], "all")

    def test_another_rename_keeps_its_class_and_file_count(self):
        event = self.merge_event(files=[DOCS_FILE, "README.md"], renamed={DOCS_FILE: CODE_FILE})
        self.assertEqual((event["class"], event["files"], event["areas"]),
                         ("docs", 2, ["(root)", "docs/design"]))


class LaneAccounts(AutomergeCase):
    """The repository is public: only a lane account's PR, from a branch of the
    repository itself, vouched for by a lane account's review, merges."""

    def mutate(self, **over):
        self.set_state({"10": eligible_pr(10, HEAD_A, **over)})

    def test_another_account_is_left_to_the_human(self):
        for login in ("stranger", "app/dependabot"):
            with self.subTest(login=login):
                self.gh_log.write_text("")
                self.mutate(author={"login": login})
                self.assert_refused(f"opened by {login}, not a lane account")

    def test_a_fork_head_is_left_to_the_human(self):
        self.mutate(cross=True)
        self.assert_refused("head branch is in a fork")

    def test_unreadable_author_refuses(self):
        for author, fragment in ((None, "unreadable field(s) author"),
                                 ({}, "PR author unreadable"),
                                 ({"login": ""}, "PR author unreadable")):
            with self.subTest(author=author):
                self.gh_log.write_text("")
                self.mutate(author=author)
                self.assert_refused(fragment)

    def test_the_default_account_is_the_repository_owner_in_any_case(self):
        self.mutate(author={"login": "JakilDev"})
        self.run_tool("--auto", "--repo", SLUG)
        self.assertEqual(len(self.events("merge")), 1)

    def test_configured_accounts_replace_the_owner(self):
        self.write_conf('FLEET_AUTOMERGE_CLASSES=rebless\nFLEET_AUTOMERGE_AUTHORS="app/fleet-bot"\n')
        self.assert_refused("opened by jakildev, not a lane account")
        self.gh_log.write_text("")
        review = {"author": {"login": "app/fleet-bot"}, "body": "approve",
                  "commit": {"oid": HEAD_A}, "state": "COMMENTED",
                  "submittedAt": "2026-10-20T11:00:00Z"}
        self.mutate(author={"login": "app/fleet-bot"}, reviews=[review])
        dry = self.run_tool("--dry-run", "--repo", SLUG)
        self.assertIn("authors=app/fleet-bot", dry.stdout)
        self.run_tool("--auto", "--repo", SLUG)
        self.assertEqual(self.events("merge")[0]["provenance"]["review_author"], "app/fleet-bot")

    def test_malformed_accounts_enable_nothing(self):
        self.write_conf("FLEET_AUTOMERGE_CLASSES=rebless\nFLEET_AUTOMERGE_AUTHORS=jakildev/x\n")
        result = self.run_tool("--auto", "--repo", SLUG)
        self.assertIn("lane disabled", result.stderr)
        self.assertIn("not an account login", result.stderr)
        self.assert_no_writes()

    def test_environment_cannot_add_an_account(self):
        self.mutate(author={"login": "stranger"})
        result = self.run_tool("--auto", "--repo", SLUG,
                               env_extra={"FLEET_AUTOMERGE_AUTHORS": "stranger"})
        self.assertIn("not a lane account", result.stderr)
        self.assert_no_writes()

    def test_a_strangers_review_is_not_provenance(self):
        self.mutate(reviews=[{"author": {"login": "stranger"}, "body": "LGTM, approve",
                              "commit": {"oid": HEAD_A}, "state": "APPROVED",
                              "submittedAt": "2026-10-20T11:30:00Z"}])
        self.assert_refused("no review on the current head by a lane account")

    def test_a_dismissed_review_is_not_provenance(self):
        dismissed = {"author": {"login": "jakildev"}, "body": "approve",
                     "commit": {"oid": HEAD_A}, "state": "DISMISSED",
                     "submittedAt": "2026-10-20T11:30:00Z"}
        for rollup in (GREEN, GREEN + [REREVIEW_GREEN]):
            with self.subTest(checks=len(rollup)):
                self.gh_log.write_text("")
                self.mutate(reviews=[dismissed], rollup=rollup)
                self.assert_refused("no review on the current head by a lane account")


class SmokeDebt(AutomergeCase):
    """Smoke debt rides onto the merged PR unless the conf says the lane waits."""

    WAIT = "FLEET_AUTOMERGE_CLASSES=rebless\nFLEET_AUTOMERGE_SMOKE_DEBT=wait\n"

    def test_owed_smoke_waits_where_configured(self):
        self.write_conf(self.WAIT)
        for label in ("fleet:needs-windows-smoke", "fleet:needs-macos-smoke"):
            with self.subTest(label=label):
                self.gh_log.write_text("")
                self.set_state({"10": eligible_pr(10, HEAD_A, labels=["fleet:approved", label])})
                self.assert_refused(f"smoke still owed ({label}; FLEET_AUTOMERGE_SMOKE_DEBT=wait)")
        dry = self.run_tool("--dry-run", "--repo", SLUG)
        self.assertIn("smoke-debt=wait", dry.stdout)

    def test_a_verified_host_does_not_wait(self):
        self.write_conf(self.WAIT)
        self.set_state({"10": eligible_pr(10, HEAD_A, labels=[
            "fleet:approved", "fleet:verified-windows", "fleet:authored-on-macos"])})
        self.run_tool("--auto", "--repo", SLUG)
        self.assertEqual(len(self.events("merge")), 1)

    def test_an_unknown_policy_enables_nothing(self):
        self.write_conf("FLEET_AUTOMERGE_CLASSES=rebless\nFLEET_AUTOMERGE_SMOKE_DEBT=block\n")
        result = self.run_tool("--auto", "--repo", SLUG)
        self.assertIn("lane disabled", result.stderr)
        self.assertIn("not merge or wait", result.stderr)
        self.assert_no_writes()

    def test_environment_cannot_set_the_policy(self):
        self.run_tool("--auto", "--repo", SLUG,
                      env_extra={"FLEET_AUTOMERGE_SMOKE_DEBT": "wait"})
        self.assertEqual(len(self.events("merge")), 1)


class MasterRed(AutomergeCase):
    """An open red-master tracker holds the lane for every PR but its fix."""

    def test_moot_revert_cannot_merge_even_if_close_failed(self):
        revert = eligible_pr(10, HEAD_A, branch="fleet/revert-12-900-abcdef123456",
                             title='Revert "change"', closes=[900])
        self.set_state({"10": revert})
        self.assert_refused("revert incident #900 is no longer open")
        self.set_state({"10": revert}, master_red=[900])
        self.run_tool("--auto", "--repo", SLUG)
        self.assertEqual([e["pr"] for e in self.events("merge")], [10])

    def test_open_tracker_holds_an_unrelated_pr(self):
        self.set_state({"10": eligible_pr(10, HEAD_A)}, master_red=[905, 900])
        self.assert_refused("master is red (#900, #905): only a PR that closes it merges")

    def test_the_fix_merges_through_the_hold(self):
        self.set_state({"10": eligible_pr(10, HEAD_A),
                        "11": eligible_pr(11, HEAD_B, closes=[905])}, master_red=[900, 905])
        result = self.run_tool("--auto", "--repo", SLUG)
        self.assertIn("PR #10: refused: master is red", result.stderr)
        self.assertEqual([e["pr"] for e in self.events("merge")], [11])

    def test_unreadable_tracker_list_refuses(self):
        self.set_state({"10": eligible_pr(10, HEAD_A)}, trackers_fail=True)
        result = self.run_tool("--auto", "--repo", SLUG)
        self.assertIn("PR #10: refused: unreadable", result.stderr)
        self.assert_no_writes()

    def test_the_list_is_read_once_and_only_for_a_pr_that_reaches_it(self):
        self.set_state({"10": eligible_pr(10, HEAD_A, draft=True),
                        "11": eligible_pr(11, HEAD_B, draft=True)})
        self.run_tool("--auto", "--repo", SLUG)
        self.assertEqual(self.gh_calls(TRACKER_READ), [])
        self.gh_log.write_text("")
        self.set_state({"10": eligible_pr(10, HEAD_A), "11": eligible_pr(11, HEAD_B)},
                       master_red=[900])
        self.run_tool("--auto", "--repo", SLUG)
        self.assertEqual(len(self.gh_calls(TRACKER_READ)), 1)


if __name__ == "__main__":
    unittest.main()
