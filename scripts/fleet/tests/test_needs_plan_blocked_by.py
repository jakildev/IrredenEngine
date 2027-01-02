"""Tests for resolve_needs_plan_blocked_by() in fleet-state-scout.

Pins the behavior: a fleet:needs-plan issue whose body declares a
standalone `**Blocked by:**` line to an open issue must not keep
projecting as plannable, firing a planner dispatch every tick that finds
nothing to do on arrival.

Mirrors test_queue_manager_projection.py's IngestHonorsBlockedBy, which
covers the analogous resolve_human_approved_blockers() — in-memory only,
with no live gh.

The subject also takes a live `_resolve_ref_satisfied` fallback for refs
neither in-memory source covers, so these cases stub that seam rather than
reaching the network; the stub models "no ref resolves live". Coverage of
the fallback itself — including that the in-memory hits never reach it —
lives in test_scout_needs_plan_live_fallback.py.
"""
import importlib.machinery
import importlib.util
import unittest
from pathlib import Path
from unittest.mock import patch

_SCRIPT = Path(__file__).parent.parent / "fleet-state-scout"
_loader = importlib.machinery.SourceFileLoader("fleet_state_scout", str(_SCRIPT))
_spec = importlib.util.spec_from_loader("fleet_state_scout", _loader)
_mod = importlib.util.module_from_spec(_spec)
_loader.exec_module(_mod)

resolve_needs_plan_blocked_by = _mod.resolve_needs_plan_blocked_by
project_worker = _mod.project_worker
slice_worker = _mod.slice_worker


def _state(*, needs_plan=None, closed=None, merged=None):
    return {
        "repos": {
            "engine": {
                "needs_plan": needs_plan or [],
                "prs": [],
                "tasks": {"open": [], "in_progress": [], "done": []},
                "closed_fleet_queued": closed or [],
                "recent_merged_prs": merged or [],
            },
        },
    }


class _ResolverCase(unittest.TestCase):

    def setUp(self):
        # Close the network seam. Replacing the helper outright means there
        # is no path left to `gh`, so a fixture this suite does not model
        # cannot silently fall through to live GitHub state.
        self._orig_resolve = _mod._resolve_ref_satisfied
        _mod._resolve_ref_satisfied = lambda repo_slug, ref, cache: False

    def tearDown(self):
        _mod._resolve_ref_satisfied = self._orig_resolve

    def _resolved(self, *, needs_plan, closed=None, merged=None):
        st = _state(needs_plan=needs_plan, closed=closed, merged=merged)
        resolve_needs_plan_blocked_by(st)
        return st


class ResolveNeedsPlanBlockedBy(_ResolverCase):

    def test_open_blocker_marks_issue_blocked(self):
        st = self._resolved(needs_plan=[
            {"number": 2258, "labels": ["fleet:needs-plan"],
             "body": "**Blocked by:** #2280"},
        ])
        issue = st["repos"]["engine"]["needs_plan"][0]
        self.assertTrue(issue["blocked"], "open predecessor must mark issue blocked")
        self.assertNotIn("body", issue, "body must be stripped after resolution")

    def test_closed_blocker_clears_blocked(self):
        st = self._resolved(
            needs_plan=[
                {"number": 2258, "labels": ["fleet:needs-plan"],
                 "body": "**Blocked by:** #2280"},
            ],
            closed=[{"number": 2280, "title": "head"}],
        )
        self.assertFalse(st["repos"]["engine"]["needs_plan"][0]["blocked"],
                         "predecessor in closed_fleet_queued must clear blocked")

    def test_merged_head_pr_does_not_clear_open_issue(self):
        st = self._resolved(
            needs_plan=[
                {"number": 2258, "labels": ["fleet:needs-plan"],
                 "body": "**Blocked by:** #2280"},
            ],
            merged=[{"number": 999, "headRefName": "claude/2280-attribution",
                     "baseRefName": "master"}],
        )
        self.assertTrue(st["repos"]["engine"]["needs_plan"][0]["blocked"],
                        "a merged delivery does not close its tracker issue")

    def test_bare_ref_naming_merged_pr_clears_blocked(self):
        st = self._resolved(
            needs_plan=[{"number": 2258, "labels": ["fleet:needs-plan"],
                         "body": "**Blocked by:** #2280"}],
            merged=[{"number": 2280, "headRefName": "feature/no-number",
                     "baseRefName": "master"}],
        )
        self.assertFalse(st["repos"]["engine"]["needs_plan"][0]["blocked"])

    def test_no_blocker_field_is_not_blocked(self):
        st = self._resolved(needs_plan=[
            {"number": 2092, "labels": ["fleet:needs-plan"],
             "body": "**Model:** opus\nno blocker line here"},
        ])
        self.assertFalse(st["repos"]["engine"]["needs_plan"][0]["blocked"])

    def test_none_sentinel_is_not_blocked(self):
        st = self._resolved(needs_plan=[
            {"number": 2092, "labels": ["fleet:needs-plan"],
             "body": "**Blocked by:** (none)"},
        ])
        self.assertFalse(st["repos"]["engine"]["needs_plan"][0]["blocked"])

    def test_missing_body_is_not_blocked(self):
        # No body key at all (defensive — fetch_needs_plan always sets one
        # with with_body=True, but the resolver must not crash without it).
        st = self._resolved(needs_plan=[
            {"number": 2092, "labels": ["fleet:needs-plan"]},
        ])
        self.assertFalse(st["repos"]["engine"]["needs_plan"][0]["blocked"])

    def test_prose_only_blocker_holds_issue(self):
        # A `Blocked on …` header naming a PR but no resolvable #N (the
        # `_BLOCKED_ON_RE` fallback) parses to a non-empty raw value with no
        # extractable ref — matches resolve_human_approved_blockers' analogous
        # "prose blocker with no #N" case, which also holds the issue back.
        st = self._resolved(needs_plan=[
            {"number": 2258, "labels": ["fleet:needs-plan"],
             "body": "## Blocked on the lighting redesign PR\n\n**Model:** opus"},
        ])
        self.assertTrue(st["repos"]["engine"]["needs_plan"][0]["blocked"])

    def test_cross_repo_blocker_does_not_block(self):
        st = self._resolved(needs_plan=[
            {"number": 2258, "labels": ["fleet:needs-plan"],
             "body": "**Blocked by:** jakildev/irreden#125"},
        ])
        self.assertFalse(st["repos"]["engine"]["needs_plan"][0]["blocked"],
                         "cross-repo blocker is unresolvable from this window")


class ResolveNeedsPlanModel(_ResolverCase):
    """The body's `**Model:**` class is stamped as `model` BEFORE the body is
    popped — `_plan_class`'s fallback for the usual needs-plan issue, which
    carries no `fleet:<class>` label (ingest bounces it before stamping one)."""

    def test_model_stamped_before_body_popped(self):
        st = self._resolved(needs_plan=[
            {"number": 3661, "labels": ["fleet:needs-plan", "fleet:epic"],
             "body": "**Model:** fable\n**Blocked by:** (none)"},
        ])
        issue = st["repos"]["engine"]["needs_plan"][0]
        self.assertEqual(issue["model"], "fable")
        self.assertNotIn("body", issue)

    def test_absent_model_field_stamps_none(self):
        st = self._resolved(needs_plan=[
            {"number": 2092, "labels": ["fleet:needs-plan"],
             "body": "**Blocked by:** (none)"},
        ])
        self.assertIsNone(st["repos"]["engine"]["needs_plan"][0]["model"])

    def test_carried_bodyless_record_keeps_its_model(self):
        # A degraded tick carries last-known-good records, already bodyless;
        # re-resolving them must not erase the class stamped on the live tick.
        st = self._resolved(needs_plan=[
            {"number": 3663, "labels": ["fleet:needs-plan"], "model": "fable"},
        ])
        self.assertEqual(st["repos"]["engine"]["needs_plan"][0]["model"], "fable")

    def test_model_survives_into_slice_worker(self):
        st = self._resolved(needs_plan=[
            {"number": 3661, "labels": ["fleet:needs-plan"],
             "body": "**Model:** fable"},
        ])
        out = slice_worker(st)
        self.assertEqual([i.get("model") for i in out["needs_plan"]], ["fable"])


class PlannableSince(_ResolverCase):
    """The wait clock: stamped on the tick that first sees an issue plannable,
    carried while it stays so, dropped while it is blocked or human-gated."""

    FIRST, SECOND, THIRD = (f"2026-12-24T0{hour}:00:00Z" for hour in (6, 7, 8))
    OPEN_PREDECESSOR = "**Blocked by:** #2280"

    def _tick(self, at, issues, prev=None):
        """One authoritative tick at `at`: carry from `prev`, then resolve."""
        _mod._carry_plannable_since(issues, prev)
        state = dict(_state(needs_plan=issues), generated_at=at)
        resolve_needs_plan_blocked_by(state)
        return state

    @staticmethod
    def _issue(number=2258, *, body="", labels=()):
        return {"number": number, "labels": ["fleet:needs-plan", *labels], "body": body}

    def _stamp(self, state):
        return state["repos"]["engine"]["needs_plan"][0].get("plannable_since")

    def test_stamp_is_the_first_plannable_tick_and_is_carried(self):
        first = self._tick(self.FIRST, [self._issue()])
        self.assertEqual(self._stamp(first), self.FIRST)
        second = self._tick(self.SECOND, [self._issue()],
                            first["repos"]["engine"]["needs_plan"])
        self.assertEqual(self._stamp(second), self.FIRST)
        self.assertEqual(slice_worker(second)["needs_plan"][0]["plannable_since"], self.FIRST)

    def test_blocked_or_gated_issue_has_no_stamp_and_no_slice_row(self):
        old = [dict(self._issue(), plannable_since=self.FIRST)]
        for issue in (self._issue(body=self.OPEN_PREDECESSOR),
                      *(self._issue(labels=[gate]) for gate in sorted(_mod._HUMAN_GATE_LABELS))):
            with self.subTest(issue=issue):
                state = self._tick(self.SECOND, [issue], old)
                self.assertIsNone(self._stamp(state))
                self.assertEqual(slice_worker(state)["needs_plan"], [])

    def test_the_wait_starts_again_on_re_entry(self):
        gated = self._tick(self.SECOND, [self._issue(labels=["fleet:needs-human"])],
                           [dict(self._issue(), plannable_since=self.FIRST)])
        back = self._tick(self.THIRD, [self._issue()], gated["repos"]["engine"]["needs_plan"])
        self.assertEqual(self._stamp(back), self.THIRD)

    def test_a_bodyless_carried_record_keeps_its_blocked_state_and_stamp(self):
        state = self._tick(self.FIRST, [self._issue(1, body=self.OPEN_PREDECESSOR),
                                        self._issue(2)])
        state["generated_at"] = self.SECOND
        resolve_needs_plan_blocked_by(state)
        blocked, plannable = state["repos"]["engine"]["needs_plan"]
        self.assertTrue(blocked["blocked"])
        self.assertNotIn("plannable_since", blocked)
        self.assertEqual(plannable["plannable_since"], self.FIRST)
        self.assertEqual([row["number"] for row in slice_worker(state)["needs_plan"]], [2])

    def test_the_stamp_stays_out_of_the_wake_projection(self):
        first, second = (self._tick(at, [self._issue()]) for at in (self.FIRST, self.SECOND))
        self.assertNotEqual(self._stamp(first), self._stamp(second))
        self.assertEqual(project_worker(first), project_worker(second))


class PlanningCoverage(_ResolverCase):
    def setUp(self):
        super().setUp()
        self.issue = {"number": 41, "labels": ["fleet:needs-plan"], "body": "",
                      "plannable_since": PlannableSince.FIRST}
        self.state = _state(needs_plan=[self.issue])
        self.state["generated_at"] = PlannableSince.SECOND
        self.engine = self.state["repos"]["engine"]

    @staticmethod
    def _pr(**fields):
        return {"number": 72, "labels": [], "headRefName": "claude/41-partial", **fields}

    def _check(self, expected):
        resolve_needs_plan_blocked_by(self.state)
        self.assertEqual([row["issue"] for row in project_worker(self.state)
                          if row["kind"] == "needs_plan"], expected)
        self.assertEqual([row["number"] for row in slice_worker(self.state)["needs_plan"]],
                         expected)
        if not expected:
            self.assertNotIn("plannable_since", self.issue)

    def test_local_closer_withholds_until_pr_disappears(self):
        self.engine["prs"] = [self._pr(closes_issues=[41])]
        with patch.object(_mod, "log") as log:
            self._check([])
            self.assertEqual(_mod._planning_closers(self.state), {("engine", 41): "engine#72"})
            self.assertFalse(_mod._worker_plannable(self.issue))
            fresh = {"number": 41, "labels": ["fleet:needs-plan"], "body": ""}
            _mod._carry_plannable_since([fresh], [self.issue])
            self.issue = fresh
            self.engine["needs_plan"] = [fresh]
            self._check([])
            log.assert_called_once_with(
                "withholding plan for engine#41: open PR engine#72 closes it")
        self.engine["prs"] = []
        self.state["generated_at"] = PlannableSince.THIRD
        self._check([41])
        self.assertEqual(self.issue["plannable_since"], PlannableSince.THIRD)

    def test_cross_repo_closer_withholds_even_with_a_parked_local_pr(self):
        self.engine["prs"] = [self._pr(closes_issues=[41], labels=["fleet:design-blocked"])]
        self.state["repos"]["game"] = {"prs": [
            self._pr(closes_cross_repo=[{"repo": "engine", "number": 41}])]}
        self._check([])

    def test_uncovered_issue_keeps_its_wait(self):
        for prs in ([], [self._pr()], [self._pr(refs_issues=[41])],
                    [self._pr(closes_issues=[42])],
                    [self._pr(closes_issues=[41], labels=["fleet:design-blocked"])]):
            with self.subTest(prs=prs):
                self.engine["prs"] = prs
                self._check([41])
                self.assertEqual(self.issue["plannable_since"], PlannableSince.FIRST)

    def test_same_number_in_another_repo_is_independent(self):
        self.state["repos"]["game"] = {"prs": [self._pr(closes_issues=[41])]}
        self._check([41])


class ProjectAndSliceWorkerHonorNeedsPlanBlocked(unittest.TestCase):
    """The dispatch consequence: a needs-plan issue already annotated
    `blocked: True` by resolve_needs_plan_blocked_by must not surface in
    either the wake projection or the dispatch slice."""

    def test_blocked_dropped_from_project_worker(self):
        items = project_worker(_state(needs_plan=[
            {"number": 2258, "labels": ["fleet:needs-plan"], "blocked": True},
        ]))
        self.assertEqual(
            [i for i in items if i.get("kind") == "needs_plan"], [])

    def test_unblocked_still_surfaces_in_project_worker(self):
        items = project_worker(_state(needs_plan=[
            {"number": 2092, "labels": ["fleet:needs-plan"], "blocked": False},
        ]))
        self.assertEqual(
            [i["issue"] for i in items if i.get("kind") == "needs_plan"], [2092])

    def test_blocked_dropped_from_slice_worker(self):
        out = slice_worker(_state(needs_plan=[
            {"number": 2258, "labels": ["fleet:needs-plan"], "blocked": True},
        ]))
        self.assertEqual(out["needs_plan"], [])

    def test_unblocked_still_surfaces_in_slice_worker(self):
        out = slice_worker(_state(needs_plan=[
            {"number": 2092, "labels": ["fleet:needs-plan"], "blocked": False},
        ]))
        self.assertEqual([i["number"] for i in out["needs_plan"]], [2092])


if __name__ == "__main__":
    unittest.main()
