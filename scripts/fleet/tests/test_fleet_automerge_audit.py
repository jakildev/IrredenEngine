"""What fleet-automerge does after a merge: an audit cut short completes on the
next run without a second merge, and a revert is recorded as one rollback.

Runs on test_fleet_automerge's fixture.
"""

import json
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from test_fleet_automerge import HEAD_A, SLUG, AutomergeCase, eligible_pr  # noqa: E402


class AuditRecovery(AutomergeCase):
    def test_partial_audit_completes_on_the_next_run_without_a_second_merge(self):
        self.set_state({"10": eligible_pr(10, HEAD_A)}, comment_fail=True)
        first = self.run_tool("--auto", "--repo", SLUG)
        self.assertIn("audit step comment failed", first.stderr)
        self.assertEqual([e["event"] for e in self.events()],
                         ["merge", "branch-settled", "audit-error"])
        self.assertEqual(self.events("audit-error")[0]["step"], "comment")
        self.assertIn("fleet:auto-merged", self.state()["pulls"]["10"]["labels"])

        state = self.state()
        state["comment_fail"] = False
        self.state_file.write_text(json.dumps(state), encoding="utf-8")
        self.gh_log.write_text("")
        second = self.run_tool("--auto", "--repo", SLUG)
        self.assertIn("completing the audit left behind", second.stderr)
        self.assertEqual(self.gh_calls("pr merge"), [])
        self.assertEqual(len(self.state()["pulls"]["10"]["comments"]), 1)
        self.assertEqual([e["event"] for e in self.events()],
                         ["merge", "branch-settled", "audit-error", "audit-complete"])

        self.gh_log.write_text("")
        third = self.run_tool("--auto", "--repo", SLUG)
        self.assertNotIn("completing the audit", third.stderr)
        self.assertEqual(self.gh_calls("pr comment"), [])
        self.assertEqual(len(self.events()), 4)

    def recover_beside(self, key):
        """Audit comments posted when recovery finds one already in `key`."""
        self.set_state({"10": eligible_pr(10, HEAD_A)}, comment_fail=True)
        self.run_tool("--auto", "--repo", SLUG)
        state = self.state()
        state["comment_fail"] = False
        state["pulls"]["10"][key] = ["Auto-merged (class=rebless): approved by someone"]
        self.state_file.write_text(json.dumps(state), encoding="utf-8")
        self.gh_log.write_text("")
        self.run_tool("--auto", "--repo", SLUG)
        self.assertEqual(len(self.events("audit-complete")), 1)
        return len(self.gh_calls("pr comment"))

    def test_recovery_does_not_repost_its_own_audit_comment(self):
        self.assertEqual(self.recover_beside("comments"), 0)

    def test_an_outside_audit_comment_does_not_stand_in(self):
        self.assertEqual(self.recover_beside("outside_comments"), 1)

    def fail_every_step(self, failing):
        state = self.state()
        state["label_fail"] = state["comment_fail"] = failing
        self.state_file.write_text(json.dumps(state), encoding="utf-8")
        nit_fail = self.dir / "nit-fail"
        if failing:
            nit_fail.write_text("")
        elif nit_fail.exists():
            nit_fail.unlink()

    def test_one_pass_failing_every_step_is_one_attempt(self):
        self.fail_every_step(True)
        self.run_tool("--auto", "--repo", SLUG)
        errors = self.events("audit-error")
        self.assertEqual([e["step"] for e in errors], ["label", "comment", "nit-close"])

        self.fail_every_step(False)
        second = self.run_tool("--auto", "--repo", SLUG)
        self.assertIn("completing the audit left behind", second.stderr)
        self.assertNotIn("a human finishes it", second.stderr)
        self.assertEqual(len(self.events("audit-complete")), 1)
        self.assertIn("fleet:auto-merged", self.state()["pulls"]["10"]["labels"])
        self.assertEqual(len(self.state()["pulls"]["10"]["comments"]), 1)
        self.assertEqual({e["attempt"] for e in errors}, {1})

    def test_three_failed_passes_exhaust_the_budget(self):
        self.fail_every_step(True)
        for _ in range(3):
            self.run_tool("--auto", "--repo", SLUG)
        self.assertEqual(len(self.events("audit-error")), 9)
        self.assertEqual(sorted({e["attempt"] for e in self.events("audit-error")}), [1, 2, 3])
        self.fail_every_step(False)
        self.gh_log.write_text("")
        result = self.run_tool("--auto", "--repo", SLUG)
        self.assertIn("after 3 failed pass(es); a human finishes it", result.stderr)
        self.assertEqual(self.gh_calls("pr comment"), [])
        self.assertEqual(self.events("audit-complete"), [])

    def test_recovered_comment_states_the_merge_hold(self):
        self.set_state({"10": eligible_pr(10, HEAD_A)}, comment_fail=True)
        self.run_tool("--auto", "--repo", SLUG)
        self.assertEqual(self.events("merge")[0]["hold_secs"], 0)
        self.write_conf("FLEET_AUTOMERGE_CLASSES=rebless\nFLEET_AUTOMERGE_HOLD_SECS=1800\n")
        state = self.state()
        state["comment_fail"] = False
        self.state_file.write_text(json.dumps(state), encoding="utf-8")
        self.run_tool("--auto", "--repo", SLUG)
        comments = self.state()["pulls"]["10"]["comments"]
        self.assertEqual(len(comments), 1)
        self.assertIn("hold 0s elapsed", comments[0])
        self.assertNotIn("1800", comments[0])

    def test_audit_retries_are_bounded(self):
        self.set_state({"10": eligible_pr(10, HEAD_A)}, comment_fail=True)
        for _ in range(4):
            self.run_tool("--auto", "--repo", SLUG)
        self.assertEqual(len(self.events("audit-error")), 3)
        self.gh_log.write_text("")
        result = self.run_tool("--auto", "--repo", SLUG)
        self.assertIn("a human finishes it", result.stderr)
        self.assertEqual(self.gh_calls("pr comment"), [])
        self.assertEqual(len(self.gh_calls("pr merge")), 0)


class Rollbacks(AutomergeCase):
    def merged_ledger(self):
        self.run_tool("--auto", "--repo", SLUG)
        self.assertEqual(len(self.events("merge")), 1)

    def test_no_revert_records_nothing(self):
        self.merged_ledger()
        result = self.run_tool("--reconcile", "--repo", SLUG)
        self.assertIn("rollbacks recorded=0", result.stderr)
        self.assertEqual(self.events("rollback"), [])

    def test_exact_revert_records_one_rollback_once(self):
        self.merged_ledger()
        state = self.state()
        state["reverts"] = [{"number": 20, "title": 'Revert "test(macos): re-bless 10"',
                             "body": f"Reverts {SLUG}#10\n", "mergeCommit": {"oid": "r" * 40}}]
        self.state_file.write_text(json.dumps(state), encoding="utf-8")
        self.run_tool("--reconcile", "--repo", SLUG)
        self.run_tool("--reconcile", "--repo", SLUG)
        rollbacks = self.events("rollback")
        self.assertEqual(len(rollbacks), 1)
        self.assertEqual((rollbacks[0]["pr"], rollbacks[0]["revert_pr"]), (10, 20))
        self.assertEqual(rollbacks[0]["merge_sha"], "m" * 39 + "0")
        self.assertEqual(rollbacks[0]["revert_merge_sha"], "r" * 40)

    def test_two_reverts_of_one_pr_record_one_rollback(self):
        self.merged_ledger()
        state = self.state()
        state["reverts"] = [
            {"number": 20, "title": 'Revert "test(macos): re-bless 10"',
             "body": f"Reverts {SLUG}#10\n", "mergeCommit": {"oid": "r" * 40}},
            {"number": 21, "title": 'Revert "test(macos): re-bless 10"',
             "body": f"Reverts {SLUG}#10\n", "mergeCommit": {"oid": "s" * 40}},
        ]
        self.state_file.write_text(json.dumps(state), encoding="utf-8")
        result = self.run_tool("--reconcile", "--repo", SLUG)
        self.assertIn("rollbacks recorded=1", result.stderr)
        self.run_tool("--reconcile", "--repo", SLUG)
        rollbacks = self.events("rollback")
        self.assertEqual(len(rollbacks), 1)
        self.assertEqual((rollbacks[0]["pr"], rollbacks[0]["revert_pr"]), (10, 20))

    def test_lookalikes_do_not_count(self):
        self.merged_ledger()
        state = self.state()
        state["reverts"] = [
            {"number": 21, "title": 'Revert "something else"', "body": "no backlink here",
             "mergeCommit": {"oid": "1" * 40}},
            {"number": 22, "title": "fix: undo the re-bless", "body": f"Reverts {SLUG}#10",
             "mergeCommit": {"oid": "2" * 40}},
            {"number": 23, "title": 'Revert "x"', "body": f"Reverts {SLUG}#100",
             "mergeCommit": {"oid": "3" * 40}},
        ]
        self.state_file.write_text(json.dumps(state), encoding="utf-8")
        self.run_tool("--reconcile", "--repo", SLUG)
        self.assertEqual(self.events("rollback"), [])

    def unrelated_reverts(self, count, start=1000):
        return [{"number": start + i, "title": f'Revert "unrelated {i}"',
                 "body": f"Reverts {SLUG}#{start + i + 5000}\n",
                 "mergeCommit": {"oid": "u" * 40}} for i in range(count)]

    def test_backlink_past_the_first_hundred_reverts_is_found(self):
        self.merged_ledger()
        state = self.state()
        state["reverts"] = self.unrelated_reverts(100) + [
            {"number": 20, "title": 'Revert "test(macos): re-bless 10"',
             "body": f"Reverts {SLUG}#10\n", "mergeCommit": {"oid": "r" * 40}}]
        self.state_file.write_text(json.dumps(state), encoding="utf-8")
        result = self.run_tool("--reconcile", "--repo", SLUG)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("rollbacks recorded=1", result.stderr)
        self.assertEqual([(e["pr"], e["revert_pr"]) for e in self.events("rollback")], [(10, 20)])

    def test_scan_is_bounded_by_the_oldest_pending_merge(self):
        self.merged_ledger()
        state = self.state()
        state["reverts"] = [
            {"number": 20, "title": 'Revert "test(macos): re-bless 10"',
             "body": f"Reverts {SLUG}#10\n", "mergeCommit": {"oid": "r" * 40},
             "mergedAt": "2026-10-20T13:00:00Z"},
            {"number": 5, "title": 'Revert "test(macos): re-bless 10"',
             "body": f"Reverts {SLUG}#10\n", "mergeCommit": {"oid": "o" * 40},
             "mergedAt": "2026-10-01T00:00:00Z"}]
        self.state_file.write_text(json.dumps(state), encoding="utf-8")
        self.run_tool("--reconcile", "--repo", SLUG)
        self.assertEqual(self.state()["searches"], ["Revert in:title merged:>=2026-10-19"])
        self.assertEqual([e["revert_pr"] for e in self.events("rollback")], [20])

    def test_search_ceiling_fails_closed(self):
        self.merged_ledger()
        state = self.state()
        state["reverts"] = self.unrelated_reverts(1000) + [
            {"number": 20, "title": 'Revert "test(macos): re-bless 10"',
             "body": f"Reverts {SLUG}#10\n", "mergeCommit": {"oid": "r" * 40}}]
        self.state_file.write_text(json.dumps(state), encoding="utf-8")
        result = self.run_tool("--reconcile", "--repo", SLUG)
        self.assertEqual(result.returncode, 1)
        self.assertIn("reconcile incomplete: 1000 merged reverts match", result.stderr)
        self.assertEqual(self.events("rollback"), [])
        incomplete = self.events("rollback-scan-incomplete")
        self.assertEqual([(e["read"], e["recorded"]) for e in incomplete], [(1000, 0)])

    def test_reconcile_without_merges_queries_nothing(self):
        result = self.run_tool("--reconcile", "--repo", SLUG)
        self.assertEqual(result.returncode, 0)
        self.assertEqual(self.gh_calls("pr list"), [])


if __name__ == "__main__":
    unittest.main()
