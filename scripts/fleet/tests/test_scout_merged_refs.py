"""Tests for the scout's `merged_refs` section: the merged PRs that name an
open issue with `Refs` and so leave it open.

Every arm drives the shipped collect_state over a REST stub that serves only
the closed-PR list and the open-issue scan. Any other endpoint raises, and so
does a page the pre-existing paging rules would not have read, so a request
the section added for itself cannot pass unseen.

Hermetic per scripts/fleet/CLAUDE.md: no live GitHub, no live ~/.fleet.
"""
import importlib.machinery
import importlib.util
import json
import tempfile
import unittest
from contextlib import ExitStack
from pathlib import Path
from unittest.mock import patch

_SCRIPT = Path(__file__).parent.parent / "fleet-state-scout"
_loader = importlib.machinery.SourceFileLoader("fleet_state_scout", str(_SCRIPT))
_spec = importlib.util.spec_from_loader("fleet_state_scout", _loader)
_mod = importlib.util.module_from_spec(_spec)
_loader.exec_module(_mod)

_ENGINE = "jakildev/IrredenEngine"
_GAME = "jakildev/irreden"
_EMPTY_TASKS = {"open": [], "in_progress": [], "done": [], "plan_gated": []}
# The fetchers the section does not read, held at a clean empty.
_OTHER_FETCHERS = {
    "fetch_prs": [], "fetch_needs_plan": [], "fetch_plan_review": [],
    "fetch_human_approved": [], "fetch_closed_fleet_queued": [],
    "fetch_task_queue": _EMPTY_TASKS, "fetch_epics": [],
}


def _stamp(n):
    return f"2026-12-{1 + n // 1440:02d}T{n // 60 % 24:02d}:{n % 60:02d}:00Z"


def _pull(number, body, merged=0, base="master"):
    """One row of `GET /pulls?state=closed`; `merged=None` closed unmerged."""
    stamp = _stamp(merged or 0)
    return {"number": number, "title": f"pr {number}", "body": body,
            "head": {"ref": f"claude/{number}-x"}, "base": {"ref": base},
            "merged_at": None if merged is None else stamp,
            "updated_at": stamp}


def _issue(number, *labels, pr=False):
    row = {"number": number, "title": f"issue {number}", "body": "",
           "labels": [{"name": name} for name in labels]}
    if pr:
        row["pull_request"] = {}
    return row


class _Rest:
    """The two lists the section is built from, per repository. `None` as a
    list is a failed read."""

    def __init__(self, pulls, issues):
        self.lists = {"pulls": pulls, "issues": issues}
        self.calls = []

    def __call__(self, repo, path, params, per_page=100, max_pages=1):
        self.calls.append((repo, path, params.get("page"), per_page, max_pages))
        shape = {k: v for k, v in params.items() if k != "page"}
        if path == "pulls" and shape == {
                "state": "closed", "sort": "updated", "direction": "desc"}:
            rows = self.lists["pulls"].get(repo, [])
            if rows is None:
                return None
            ordered = sorted(rows, key=lambda r: r["updated_at"], reverse=True)
            start = (int(params["page"]) - 1) * per_page
            return ordered[start:start + per_page]
        if path == "issues" and shape == {"state": "open"}:
            rows = self.lists["issues"].get(repo, [])
            return None if rows is None else rows[:per_page * max_pages]
        raise AssertionError(f"unexpected request: {repo} {path} {params!r}")


class _Case(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.tmp = Path(tmp.name)
        self.alerts = self.tmp / "alerts"
        self.logs = []
        for streaks in ("_recent_merged_incomplete_streak",
                        "_epic_backrefs_truncated_streak",
                        "_merged_refs_truncated_streak"):
            # getattr so a scout without the section fails on the assertions.
            getattr(_mod, streaks, {}).clear()

    def tick(self, pulls=(), issues=(), game=None, prev=None, per_page=None, **fetchers):
        """One collect_state over the given lists; the state lands on disk, so
        the next tick carries it forward."""
        def per_repo(engine, other):
            return {_ENGINE: None if engine is None else list(engine),
                    _GAME: None if other is None else list(other)}
        game_pulls, game_issues = game or ((), ())
        self.rest = _Rest(per_repo(pulls, game_pulls), per_repo(issues, game_issues))
        state_file = self.tmp / "state.json"
        if prev is not None:
            state_file.write_text(json.dumps({"repos": {"engine": {"merged_refs": prev}}}))
        clone = self.tmp / "game"
        if game is not None:
            (clone / ".git").mkdir(parents=True, exist_ok=True)
        with ExitStack() as es:
            for name, value in (("STATE_FILE", state_file), ("GAME", clone),
                                ("_rest_list", self.rest),
                                ("FETCH_SUBMIT_GAP_SECONDS", 0),
                                ("_alerts_dir", lambda: self.alerts),
                                ("clone_freshness", lambda _root: {}),
                                ("log", lambda msg, *a, **kw: self.logs.append(str(msg)))):
                es.enter_context(patch.object(_mod, name, value))
            if per_page:
                es.enter_context(patch.object(_mod, "EPIC_BACKREFS_PER_PAGE", per_page))
                es.enter_context(patch.object(_mod, "EPIC_BACKREFS_MAX_PAGES", 1))
            for name, value in {**_OTHER_FETCHERS, **fetchers}.items():
                es.enter_context(patch.object(_mod, name, return_value=value))
            state = _mod.collect_state()
        state_file.write_text(json.dumps(state))
        return state

    def rows(self, state, repo="engine"):
        return state["repos"][repo].get("merged_refs")

    def pairs(self, state, repo="engine"):
        return [(row["issue"], row["pr"]) for row in self.rows(state, repo) or []]


class Admission(_Case):
    def test_merged_refs_pr_gives_one_row_with_number_and_merge_time(self):
        state = self.tick([_pull(900, "Summary\n\nRefs #50\n", merged=5)], [_issue(50)])
        self.assertEqual(self.rows(state),
                         [{"issue": 50, "pr": 900, "mergedAt": _stamp(5)}])

    def test_non_master_base_is_named(self):
        state = self.tick([_pull(900, "Refs #50", base="claude/49-parent")], [_issue(50)])
        self.assertEqual(self.rows(state)[0]["baseRefName"], "claude/49-parent")

    def test_rows_that_must_not_appear(self):
        for name, pull in (
                ("closes", _pull(900, "Closes #50")),
                ("closes and refs", _pull(900, "Refs #50\nCloses #50")),
                ("closed unmerged", _pull(900, "Refs #50", merged=None)),
                ("other repository", _pull(900, f"Refs {_GAME}#50")),
                ("inside code", _pull(900, "`Refs #50`"))):
            with self.subTest(name):
                self.assertEqual(self.pairs(self.tick([pull], [_issue(50)], prev=[])), [])

    def test_open_refs_pr_gives_no_row(self):
        state = self.tick([], [_issue(50), _issue(900, pr=True)], prev=[],
                          fetch_prs=[{"number": 900, "refs_issues": [50]}])
        self.assertEqual(self.rows(state), [])

    def test_epic_umbrella_and_pull_request_targets_get_no_row(self):
        state = self.tick([_pull(900, "Refs #50\nRefs #51\nRefs #52")],
                          [_issue(50, "fleet:epic"), _issue(51, pr=True), _issue(52)])
        self.assertEqual(self.pairs(state), [(52, 900)])

    def test_each_repository_keeps_its_own_namespace(self):
        state = self.tick(
            [_pull(900, f"Refs {_GAME}#50")], [_issue(50)],
            game=([_pull(70, f"Refs #50\nRefs {_ENGINE}#51")], [_issue(50), _issue(51)]))
        self.assertEqual(self.pairs(state), [])
        self.assertEqual(self.pairs(state, "game"), [(50, 70)])


class Lifetime(_Case):
    _CARRIED = [{"issue": 50, "pr": 900, "mergedAt": _stamp(5)}]

    def test_row_survives_its_pr_leaving_the_pages(self):
        self.tick([_pull(900, "Refs #50", merged=5)], [_issue(50)])
        self.assertEqual(self.rows(self.tick([_pull(901, "x")], [_issue(50)])), self._CARRIED)

    def test_complete_scan_removes_closed_and_epic_rows(self):
        self.assertEqual(self.pairs(self.tick([], [_issue(51)], prev=self._CARRIED)), [])
        self.assertEqual(
            self.pairs(self.tick([], [_issue(50, "fleet:epic")], prev=self._CARRIED)), [])

    def test_failed_open_scan_keeps_rows_and_admits_nothing(self):
        state = self.tick([_pull(901, "Refs #51")], None, prev=self._CARRIED)
        self.assertEqual(self.rows(state), self._CARRIED)

    def test_failed_pr_read_keeps_the_section_unchanged(self):
        state = self.tick(None, [_issue(51)], prev=self._CARRIED)
        self.assertEqual(self.rows(state), self._CARRIED)

    def test_held_empty_open_scan_proves_no_closure(self):
        (self.tmp / "state.json").write_text(json.dumps({"repos": {"engine": {
            "merged_refs": self._CARRIED,
            "epic_backrefs": [{"number": 50, "title": "t", "epics": [7],
                               "approved": False}]}}}))
        state = self.tick([], [])
        self.assertIn("engine.epic_backrefs", state["held_empty"])
        self.assertEqual(self.rows(state), self._CARRIED)

    def test_body_edited_to_closes_drops_the_carried_row(self):
        state = self.tick([_pull(900, "Closes #50", merged=5)], [_issue(50)],
                          prev=self._CARRIED)
        self.assertEqual(self.pairs(state), [])

    def test_repeated_sightings_never_duplicate_a_pair(self):
        pulls, issues = [_pull(900, "Refs #50\nAlso refs #50", merged=5)], [_issue(50)]
        self.tick(pulls, issues)
        self.assertEqual(self.rows(self.tick(pulls, issues)), self._CARRIED)

    def test_corrupt_state_file_rebuilds_from_the_pages(self):
        (self.tmp / "state.json").write_text("{not json")
        state = self.tick([_pull(900, "Refs #50", merged=5)], [_issue(50)])
        self.assertEqual(self.rows(state), self._CARRIED)


class IncompleteWindow(_Case):
    """Two visible rows over a two-row page cap is a capped scan; over a
    three-row cap the identical fixture is complete."""

    _PULLS = [_pull(900, "Refs #50", merged=5)]
    _ISSUES = [_issue(60), _issue(61)]

    def test_new_pair_beyond_a_capped_scan_is_admitted(self):
        state = self.tick(self._PULLS, self._ISSUES, prev=[], per_page=2)
        self.assertEqual(self.pairs(state), [(50, 900)])

    def test_identical_fixture_marked_complete_prunes_it(self):
        state = self.tick(self._PULLS, self._ISSUES, prev=[], per_page=3)
        self.assertEqual(self.pairs(state), [])

    def test_capped_scan_keeps_an_unlisted_carried_row_until_a_complete_one(self):
        self.tick(self._PULLS, [_issue(50)])
        self.assertEqual(self.pairs(self.tick([], self._ISSUES, per_page=2)), [(50, 900)])
        self.assertEqual(self.pairs(self.tick([], self._ISSUES, per_page=3)), [])

    def test_capped_scan_still_excludes_what_it_saw_or_knows_closed(self):
        pulls = [_pull(900, "Refs #50\nRefs #60\nRefs #61\nRefs #70")]
        state = self.tick(pulls, [_issue(60, "fleet:epic"), _issue(61, pr=True)],
                          prev=[], per_page=2, fetch_closed_fleet_queued=[{"number": 70}])
        self.assertEqual(self.pairs(state), [(50, 900)])


class AggregateCap(_Case):
    _CAP = 64

    def _over_cap(self):
        # 70 pairs, two per PR, and every merge time shared by two PRs.
        pulls = [_pull(900 + i, f"Refs #{50 + 2 * i}\nRefs #{51 + 2 * i}", merged=i // 2)
                 for i in range(35)]
        return pulls, [_issue(n) for n in range(50, 120)]

    def test_newest_rows_win_in_a_deterministic_order(self):
        pulls, issues = self._over_cap()
        rows = self.rows(self.tick(pulls, issues))
        expected = sorted(
            ((_stamp(i // 2), 900 + i, 50 + 2 * i + k) for i in range(35) for k in (0, 1)),
            reverse=True)[:self._CAP]
        self.assertEqual([(r["mergedAt"], r["pr"], r["issue"]) for r in rows], expected)
        self.assertEqual(self.rows(self.tick(list(reversed(pulls)), issues)), rows)

    def test_alert_records_the_truncation_and_clears(self):
        pulls, issues = self._over_cap()
        self.tick(pulls, issues)
        alert = self.alerts / "state-scout-merged-refs-jakildev-IrredenEngine"
        self.assertIn(f"cap={self._CAP}\n", alert.read_text())
        self.assertIn(f"more than {self._CAP} rows", "\n".join(self.logs))
        self.tick(pulls[-5:], issues[-10:])
        self.assertFalse(alert.exists())

    def test_evicted_pair_raises_no_signal(self):
        import fleet_task_class
        pulls, issues = self._over_cap()
        state = self.tick(pulls, issues)
        state["repos"]["engine"]["epics"] = [{
            "number": 10, "labels": ["fleet:epic"], "checklist": [
                {"number": n, "checked": False, "closed": False, "partial_prs": []}
                for n in (50, 119)]}]
        self.assertEqual([item["child"] for item in _mod.project_epic_steward(state)], [119])
        self.assertEqual(fleet_task_class.merged_refs_brief(state, "task:engine:50"), "")
        self.assertIn("PR #934", fleet_task_class.merged_refs_brief(state, "task:engine:119"))


class RequestBudget(_Case):
    def test_only_the_two_existing_reads_plus_the_triage_scan(self):
        self.tick([_pull(900, "Refs #50")], [_issue(50)])
        self.assertEqual(sorted(call[:3] for call in self.rest.calls),
                         [(_ENGINE, "issues", None),
                          (_ENGINE, "issues", None),
                          (_ENGINE, "pulls", "1")])
        self.assertIn((_ENGINE, "issues", None, 100, 10), self.rest.calls)

    def test_paging_stops_where_the_thirty_merge_window_does(self):
        # Page one settles that window; the Refs merge behind it is not chased.
        pulls = [_pull(900, "Refs #50", merged=0)] + [
            _pull(1000 + i, "x", merged=10 + i) for i in range(150)]
        state = self.tick(pulls, [_issue(50)])
        self.assertEqual([c[2] for c in self.rest.calls if c[1] == "pulls"], ["1"])
        self.assertEqual(self.pairs(state), [])

    def test_stub_rejects_any_other_request(self):
        with self.assertRaises(AssertionError):
            _Rest({}, {})(_ENGINE, "search/issues", {"q": "Refs"})


if __name__ == "__main__":
    unittest.main()
