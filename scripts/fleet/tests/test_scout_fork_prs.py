"""The scout emits no record for a pull request whose head is in a fork.

`repos.<repo>.prs[]` is what every lane is dispatched from, so a record is
the difference between a pull request the fleet reviews, builds, amends and
merges and one it leaves to a human. A fork's head is pushed by an account
with no write access to the repository.

Hermetic: `run_capture` and `conditional_get` are patched on the module and
the `gh` stand-in fails closed on any argv it does not model.
Import the script via importlib because it has no .py extension.
"""
import importlib.machinery
import importlib.util
import json
import unittest
from pathlib import Path
from unittest.mock import patch

_SCRIPT = Path(__file__).parent.parent / "fleet-state-scout"
_loader = importlib.machinery.SourceFileLoader("fleet_state_scout", str(_SCRIPT))
_spec = importlib.util.spec_from_loader("fleet_state_scout", _loader)
_mod = importlib.util.module_from_spec(_spec)
_loader.exec_module(_mod)

_REPO = "example/repo"
_OWN = 11
_FORK = 12
_UNREAD = 13
# The lowest record schema whose lists cannot carry a fork's record. A live
# value below it lets the reuse path serve one.
_FIRST_SCHEMA_WITHOUT_FORKS = 13


def _raw(number, cross_repository, login="owner-account"):
    """One `gh pr list` row; `cross_repository=None` omits the field."""
    row = {
        "number": number,
        "title": f"pr {number}",
        "headRefName": f"topic-{number}",
        "headRefOid": f"{number:040d}",
        "baseRefName": "master",
        "author": {"login": login},
        "labels": [{"name": "fleet:approved"}],
        "mergeable": "MERGEABLE",
        "isDraft": False,
        "reviews": [],
        "updatedAt": "2026-01-01T00:00:00Z",
        "body": "",
        "statusCheckRollup": [],
    }
    if cross_repository is not None:
        row["isCrossRepository"] = cross_repository
    return row


def _fake_gh(rows):
    def fake(argv, cwd=None):
        if argv[:3] != ["gh", "pr", "list"]:
            raise AssertionError(f"unmodelled command: {argv!r}")
        fields = argv[argv.index("--json") + 1].split(",")
        if "isCrossRepository" not in fields:
            raise AssertionError(f"the list no longer asks for isCrossRepository: {argv!r}")
        return json.dumps(rows)
    return fake


class _Logged(unittest.TestCase):
    def setUp(self):
        _mod._fork_prs_logged.clear()
        self.lines = []
        patcher = patch.object(_mod, "log", self.lines.append)
        patcher.start()
        self.addCleanup(patcher.stop)

    def fork_lines(self):
        return [line for line in self.lines if "in a fork" in line]


class DropForkPrs(_Logged):
    def test_only_an_explicit_true_drops_a_row(self):
        rows = [_raw(_OWN, False), _raw(_FORK, True), _raw(_UNREAD, None)]
        kept = _mod._drop_fork_prs(_REPO, rows)
        self.assertEqual([pr["number"] for pr in kept], [_OWN, _UNREAD])

    def test_a_list_with_no_fork_is_returned_as_is(self):
        rows = [_raw(_OWN, False), _raw(_UNREAD, None)]
        self.assertIs(_mod._drop_fork_prs(_REPO, rows), rows)
        self.assertEqual(self.fork_lines(), [])

    def test_the_log_names_the_pr_and_its_account_once(self):
        rows = [_raw(_OWN, False), _raw(_FORK, True, login="outside-account")]
        for _ in range(3):
            _mod._drop_fork_prs(_REPO, rows)
        lines = self.fork_lines()
        self.assertEqual(len(lines), 1, lines)
        self.assertIn(f"#{_FORK}", lines[0])
        self.assertIn("outside-account", lines[0])

    def test_a_fork_pr_that_left_and_returned_is_named_again(self):
        fork = [_raw(_FORK, True)]
        _mod._drop_fork_prs(_REPO, fork)
        _mod._drop_fork_prs(_REPO, [_raw(_OWN, False)])
        _mod._drop_fork_prs(_REPO, fork)
        self.assertEqual(len(self.fork_lines()), 2)

    def test_one_repo_closing_its_fork_pr_keeps_the_other_repo_quiet(self):
        fork = [_raw(_FORK, True)]
        _mod._drop_fork_prs(_REPO, fork)
        _mod._drop_fork_prs("example/other", fork)
        _mod._drop_fork_prs(_REPO, [])
        _mod._drop_fork_prs("example/other", fork)
        self.assertEqual(len(self.fork_lines()), 2)

    def test_an_unreadable_author_still_drops_and_logs(self):
        row = _raw(_FORK, True)
        row["author"] = None
        self.assertEqual(_mod._drop_fork_prs(_REPO, [row]), [])
        self.assertIn("unreadable account", self.fork_lines()[0])


class FetchEmitsNoForkRecord(_Logged):
    def fetch(self, rows):
        with patch.object(_mod, "run_capture", side_effect=_fake_gh(rows)):
            return _mod._fetch_prs_graphql(_REPO)

    def test_a_fork_pr_gets_no_record(self):
        prs = self.fetch([_raw(_FORK, True), _raw(_OWN, False)])
        self.assertEqual([pr["number"] for pr in prs], [_OWN])
        self.assertEqual(prs[0]["schema"], _mod.PR_RECORD_SCHEMA)

    def test_nothing_is_derived_for_a_fork_pr(self):
        seen = []

        def verdict(repo, pr):
            seen.append(pr["number"])

        with patch.object(_mod, "_verdict_event_at", verdict):
            self.fetch([_raw(_FORK, True), _raw(_OWN, False)])
        self.assertEqual(seen, [_OWN])

    def test_a_list_of_only_fork_prs_is_empty_not_a_failed_fetch(self):
        self.assertEqual(self.fetch([_raw(_FORK, True)]), [])

    def test_a_row_without_the_field_keeps_its_record(self):
        prs = self.fetch([_raw(_UNREAD, None)])
        self.assertEqual([pr["number"] for pr in prs], [_UNREAD])


class ReuseNeverServesAnOlderPopulation(_Logged):
    """The 304 path reuses the on-disk list, and one written at a lower
    schema can carry a fork's record."""

    def setUp(self):
        super().setUp()
        _mod._mergeable_requery_ticks.clear()
        _mod._prs_refetch_pending.clear()

    def test_a_list_at_the_previous_schema_is_refetched(self):
        older = {"number": _FORK, "mergeable": "MERGEABLE", "isCrossRepository": True,
                 "closes_issues": [], "host_field_keys": [],
                 "schema": _mod.PR_RECORD_SCHEMA - 1}
        calls = []

        def graphql(repo, keep=None):
            calls.append(repo)
            return []

        with patch.object(_mod, "conditional_get", lambda *_a, **_k: (False, None)), \
             patch.object(_mod, "_fetch_prs_graphql", graphql):
            out = _mod.fetch_prs(_REPO, prev=[older])
        self.assertEqual(calls, [_REPO])
        self.assertEqual(out, [])

    def test_no_reusable_schema_can_carry_a_fork(self):
        self.assertGreaterEqual(_mod.PR_RECORD_SCHEMA, _FIRST_SCHEMA_WITHOUT_FORKS)


if __name__ == "__main__":
    unittest.main()
