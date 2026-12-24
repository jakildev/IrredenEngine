"""Tests for resolve_blocked_by() in fleet-state-scout.

Covers:
  (a) one closed ref → (none)
  (a) one still-open ref → unchanged bare #NNN
  (a) two refs, one closed → bare #NNN for the remaining one
  (a) both closed → (none)
  (a) a merged claude/<N>-* delivery does not satisfy an open issue blocker;
      a bare ref naming the merged PR itself remains satisfied
  (a) free-text blocked_by not touched
  (a) (none) field not touched
  (b) integration with enrich_stackable_blocker_prs: multi-blocker reduces to
      single-blocker after resolution → stackable_blocker_pr written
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

resolve_blocked_by = _mod.resolve_blocked_by
enrich_stackable_blocker_prs = _mod.enrich_stackable_blocker_prs


# ---------------------------------------------------------------------------
# Helpers
# ---------------------------------------------------------------------------

def _state(engine_tasks=None, engine_tasks_in_progress=None, engine_prs=None,
           closed=None, merged_prs=None):
    return {
        "repos": {
            "engine": {
                "tasks": {"open": engine_tasks or [],
                          "in_progress": engine_tasks_in_progress or []},
                "prs": engine_prs or [],
                "closed_fleet_queued": closed or [],
                "recent_merged_prs": merged_prs or [],
            }
        }
    }


def _task(id_, blocked_by):
    return {"id": id_, "blocked_by": blocked_by, "area": None}


def _pr(number, head_ref, author="bot"):
    return {"number": number, "headRefName": head_ref, "author": author, "labels": []}


def _closed_issue(number):
    return {"number": number, "title": "done", "labels": []}


def _merged_pr(head_ref, number=0):
    return {"number": number, "headRefName": head_ref, "baseRefName": "master"}


def _reference_state_stub(state_map):
    """Return a conditional-REST stub for issue and pull state probes."""
    def fake_get(repo_slug, path, **_kwargs):
        surface, ref = path.split("/", 1)
        state = state_map.get(ref, "OPEN")
        if surface == "pulls":
            body = {"merged_at": "2026-01-01T00:00:00Z" if state == "MERGED" else None}
        elif surface == "issues":
            body = {"state": "closed" if state in ("CLOSED", "MERGED") else "open"}
        else:
            raise AssertionError(f"unmodeled REST path: {repo_slug} {path}")
        return True, json.dumps(body)

    return fake_get


# ---------------------------------------------------------------------------
# Part (a) — resolve_blocked_by
# ---------------------------------------------------------------------------

class TestResolveBlockedBy(unittest.TestCase):

    def test_closed_ref_resolves_to_none(self):
        tasks = [_task("#200", "#100")]
        state = _state(engine_tasks=tasks, closed=[_closed_issue(100)])
        resolve_blocked_by(state)
        self.assertEqual(tasks[0]["blocked_by"], "(none)")
        self.assertFalse(tasks[0]["has_open_blocker"])

    def test_in_progress_closed_ref_resolves_to_none(self):
        """A claimed task (routed to tasks.in_progress by fetch_task_queue,
        not tasks.open) must get the same blocked_by reduction — otherwise
        its raw, unresolved value never reaches `(none)` and a stale
        fleet:blocked label on an in-flight issue can never clear via
        _ingest_unblock_candidates."""
        in_progress_tasks = [_task("#259", "#257")]
        state = _state(engine_tasks_in_progress=in_progress_tasks,
                       closed=[_closed_issue(257)])
        resolve_blocked_by(state)
        self.assertEqual(in_progress_tasks[0]["blocked_by"], "(none)")

    def test_open_ref_unchanged(self):
        tasks = [_task("#200", "#101")]
        with patch.object(_mod, "conditional_get", _reference_state_stub({"101": "OPEN"})):
            state = _state(engine_tasks=tasks)
            resolve_blocked_by(state)
        self.assertEqual(tasks[0]["blocked_by"], "#101")
        self.assertTrue(tasks[0]["has_open_blocker"])

    def test_two_refs_one_closed_one_open(self):
        tasks = [_task("#200", "#100 (done), #101 (still open)")]
        state = _state(engine_tasks=tasks, closed=[_closed_issue(100)])
        with patch.object(_mod, "conditional_get", _reference_state_stub({"101": "OPEN"})):
            resolve_blocked_by(state)
        self.assertEqual(tasks[0]["blocked_by"], "#101")

    def test_prose_ref_stashes_declared_only_view(self):
        """Normalization throws the prose away, so the declared-only
        view is captured alongside it for stackable eligibility. `blocked_by`
        itself still carries both refs: the parenthetical PR gates the claim,
        it just isn't a second *declared* blocker."""
        tasks = [_task("#2780", "#2770 (PR #2772 — lands the shape this generalizes)")]
        state = _state(engine_tasks=tasks)
        with patch.object(_mod, "conditional_get",
                          _reference_state_stub({"2770": "OPEN", "2772": "OPEN"})):
            resolve_blocked_by(state)
        self.assertEqual(tasks[0]["blocked_by"], "#2770, #2772")
        self.assertEqual(tasks[0]["blocked_by_declared"], "#2770")

    def test_no_declared_field_when_prose_adds_nothing(self):
        """The field is absent for the overwhelming majority of tasks — it
        appears only where the prose actually inflated the count."""
        tasks = [_task("#200", "#101")]
        state = _state(engine_tasks=tasks)
        with patch.object(_mod, "conditional_get", _reference_state_stub({"101": "OPEN"})):
            resolve_blocked_by(state)
        self.assertNotIn("blocked_by_declared", tasks[0])

    def test_both_refs_closed_resolves_to_none(self):
        tasks = [_task("#200", "#100, #102")]
        state = _state(engine_tasks=tasks, closed=[_closed_issue(100), _closed_issue(102)])
        resolve_blocked_by(state)
        self.assertEqual(tasks[0]["blocked_by"], "(none)")

    def test_merged_delivery_does_not_satisfy_open_issue(self):
        tasks = [_task("#200", "#101")]
        state = _state(
            engine_tasks=tasks,
            merged_prs=[_merged_pr("claude/101-rotation-fix")],
        )
        with patch.object(_mod, "conditional_get", _reference_state_stub({"101": "OPEN"})):
            resolve_blocked_by(state)
        self.assertEqual(tasks[0]["blocked_by"], "#101")
        self.assertTrue(tasks[0]["has_open_blocker"])

    def test_bare_ref_naming_merged_pr_is_satisfied(self):
        tasks = [_task("#200", "#101")]
        state = _state(engine_tasks=tasks,
                       merged_prs=[_merged_pr("feature/no-issue-name", number=101)])
        resolve_blocked_by(state)
        self.assertEqual(tasks[0]["blocked_by"], "(none)")
        self.assertFalse(tasks[0]["has_open_blocker"])

    def test_merged_pr_prefix_discrimination(self):
        """claude/1011-* does NOT satisfy blocker 101 (requires trailing dash)."""
        tasks = [_task("#200", "#101")]
        state = _state(
            engine_tasks=tasks,
            merged_prs=[_merged_pr("claude/1011-unrelated")],
        )
        with patch.object(_mod, "conditional_get", _reference_state_stub({"101": "OPEN"})):
            resolve_blocked_by(state)
        self.assertEqual(tasks[0]["blocked_by"], "#101")

    def test_free_text_blocked_by_not_touched(self):
        tasks = [_task("#200", "pending design review")]
        state = _state(engine_tasks=tasks)
        resolve_blocked_by(state)
        self.assertEqual(tasks[0]["blocked_by"], "pending design review")

    def test_none_string_not_touched(self):
        tasks = [_task("#200", "(none)")]
        state = _state(engine_tasks=tasks)
        resolve_blocked_by(state)
        self.assertEqual(tasks[0]["blocked_by"], "(none)")

    def test_none_value_not_touched(self):
        tasks = [_task("#200", None)]
        state = _state(engine_tasks=tasks)
        resolve_blocked_by(state)
        self.assertIsNone(tasks[0]["blocked_by"])

    def test_two_unresolved_refs_stay_multi(self):
        tasks = [_task("#200", "#101, #102")]
        with patch.object(
                _mod, "conditional_get",
                _reference_state_stub({"101": "OPEN", "102": "OPEN"})):
            state = _state(engine_tasks=tasks)
            resolve_blocked_by(state)
        self.assertEqual(tasks[0]["blocked_by"], "#101, #102")

    def test_conditional_rest_fallback_closed(self):
        """Ref outside closed_fleet_queued resolves from the REST issue body."""
        tasks = [_task("#200", "#999")]
        with patch.object(_mod, "conditional_get", _reference_state_stub({"999": "CLOSED"})):
            state = _state(engine_tasks=tasks)
            resolve_blocked_by(state)
        self.assertEqual(tasks[0]["blocked_by"], "(none)")

    def test_pr_url_blocks_until_the_pull_request_merges(self):
        url = "https://github.com/jakildev/IrredenEngine/pull/3159"

        open_tasks = [_task("#3165", url)]
        with patch.object(_mod, "conditional_get", _reference_state_stub({"3159": "OPEN"})):
            resolve_blocked_by(_state(engine_tasks=open_tasks))
        self.assertEqual(open_tasks[0]["blocked_by"], "#3159")

        merged_tasks = [_task("#3165", url)]
        with patch.object(_mod, "conditional_get", _reference_state_stub({"3159": "MERGED"})):
            resolve_blocked_by(_state(engine_tasks=merged_tasks))
        self.assertEqual(merged_tasks[0]["blocked_by"], "(none)")

        abandoned_tasks = [_task("#3165", url)]
        with patch.object(_mod, "conditional_get", _reference_state_stub({"3159": "CLOSED"})):
            resolve_blocked_by(_state(engine_tasks=abandoned_tasks))
        self.assertEqual(abandoned_tasks[0]["blocked_by"], "#3159")

    def test_pr_url_incomplete_rest_object_fails_closed(self):
        tasks = [_task(
            "#3165", "https://github.com/jakildev/IrredenEngine/pull/3159")]
        with patch.object(
                _mod, "conditional_get",
                return_value=(False, '{"state": "closed"}')):
            resolve_blocked_by(_state(engine_tasks=tasks))
        self.assertEqual(tasks[0]["blocked_by"], "#3159")


# ---------------------------------------------------------------------------
# Part (b) — integration: resolve then enrich gives stackable_blocker_pr
# ---------------------------------------------------------------------------

class TestResolveAndEnrichIntegration(unittest.TestCase):

    def test_multi_blocker_reduces_to_stackable(self):
        tasks = [_task("#300", "#100, #101")]
        open_prs = [_pr(536, "claude/101-work-branch")]
        state = _state(
            engine_tasks=tasks,
            engine_prs=open_prs,
            closed=[_closed_issue(100)],
        )
        with patch.object(_mod, "conditional_get", _reference_state_stub({"101": "OPEN"})):
            resolve_blocked_by(state)
        enrich_stackable_blocker_prs(state)
        task = state["repos"]["engine"]["tasks"]["open"][0]
        self.assertEqual(task["blocked_by"], "#101")
        self.assertIn("stackable_blocker_pr", task)
        self.assertEqual(task["stackable_blocker_pr"]["number"], 536)

    def test_all_resolved_no_stackable_written(self):
        tasks = [_task("#300", "#100, #102")]
        state = _state(
            engine_tasks=tasks,
            closed=[_closed_issue(100), _closed_issue(102)],
        )
        resolve_blocked_by(state)
        enrich_stackable_blocker_prs(state)
        task = state["repos"]["engine"]["tasks"]["open"][0]
        self.assertEqual(task["blocked_by"], "(none)")
        self.assertNotIn("stackable_blocker_pr", task)

    def test_two_unresolved_no_stackable(self):
        tasks = [_task("#300", "#101, #102")]
        open_prs = [
            _pr(536, "claude/101-work"),
            _pr(537, "claude/102-other"),
        ]
        with patch.object(
                _mod, "conditional_get",
                _reference_state_stub({"101": "OPEN", "102": "OPEN"})):
            state = _state(engine_tasks=tasks, engine_prs=open_prs)
            resolve_blocked_by(state)
        enrich_stackable_blocker_prs(state)
        self.assertNotIn("stackable_blocker_pr", state["repos"]["engine"]["tasks"]["open"][0])

    def test_declared_view_emptying_out_still_offers_the_gate_ref(self):
        """The declared-only narrowing may only ADD an offer.

        The declared blocker closes while the decorative ref is
        still open, so the declared view empties to "(none)" while the claim
        gate still blocks on the decorative ref. Reading "(none)" in preference would leave
        the task un-claimable AND un-stackable; enrich must fall back to
        `blocked_by` and offer the decorative ref's PR."""
        tasks = [_task("#300", "#100 (context: see #102)")]
        open_prs = [_pr(536, "claude/102-decorative-work")]
        state = _state(
            engine_tasks=tasks,
            engine_prs=open_prs,
            closed=[_closed_issue(100)],
        )
        with patch.object(_mod, "conditional_get", _reference_state_stub({"102": "OPEN"})):
            resolve_blocked_by(state)
        enrich_stackable_blocker_prs(state)
        task = state["repos"]["engine"]["tasks"]["open"][0]
        self.assertEqual(task["blocked_by"], "#102")
        # The diagnostic field still records that nothing *declared* remains.
        self.assertEqual(task["blocked_by_declared"], "(none)")
        self.assertIn("stackable_blocker_pr", task)
        self.assertEqual(task["stackable_blocker_pr"]["number"], 536)


# ---------------------------------------------------------------------------
# Part (c) — cross-repo blocker refs
# ---------------------------------------------------------------------------

class TestCrossRepoBlocker(unittest.TestCase):
    """A blocker in a *different* repo can't be resolved from this repo's
    scout window, so resolve_blocked_by() defers it (treats it as
    non-blocking). fleet-claim's check_blockers, routed to the referenced
    repo, is the authoritative pickup gate."""

    def test_cross_repo_owner_qualified_ref_deferred(self):
        # Even though the cross-repo ref reads OPEN, the scout never queries it
        # (no gh routed here) and must not block on it.
        tasks = [_task("#200", "jakildev/irreden#125")]
        with patch.object(_mod, "conditional_get", _reference_state_stub({"125": "OPEN"})):
            state = _state(engine_tasks=tasks)
            resolve_blocked_by(state)
        self.assertEqual(tasks[0]["blocked_by"], "(none)")

    def test_cross_repo_bare_repo_qualifier_deferred(self):
        # `irreden#N` (no owner prefix) routes to game too.
        tasks = [_task("#200", "irreden#125")]
        with patch.object(_mod, "conditional_get", _reference_state_stub({"125": "OPEN"})):
            state = _state(engine_tasks=tasks)
            resolve_blocked_by(state)
        self.assertEqual(tasks[0]["blocked_by"], "(none)")

    def test_cross_repo_plus_open_same_repo_keeps_same_repo(self):
        tasks = [_task("#200", "#101, jakildev/irreden#125")]
        with patch.object(_mod, "conditional_get",
                          _reference_state_stub({"101": "OPEN", "125": "OPEN"})):
            state = _state(engine_tasks=tasks)
            resolve_blocked_by(state)
        self.assertEqual(tasks[0]["blocked_by"], "#101")

    def test_same_repo_qualifier_resolves_in_repo(self):
        # `IrredenEngine#N` on an engine task is a self-ref → in-memory resolve.
        tasks = [_task("#200", "IrredenEngine#100")]
        state = _state(engine_tasks=tasks, closed=[_closed_issue(100)])
        resolve_blocked_by(state)
        self.assertEqual(tasks[0]["blocked_by"], "(none)")

    def test_same_repo_qualifier_open_stays_blocked(self):
        tasks = [_task("#200", "IrredenEngine#101")]
        with patch.object(_mod, "conditional_get", _reference_state_stub({"101": "OPEN"})):
            state = _state(engine_tasks=tasks)
            resolve_blocked_by(state)
        self.assertEqual(tasks[0]["blocked_by"], "#101")


# A blocker, then prose that names the issue's own number among the files the
# blocker's PR touches.
_SELF_MENTIONING_VALUE = (
    "#3686 (PR #4204 edits the same files: component_entity_canvas.hpp for "
    "#4195, fog_of_war.hpp for #4197; land after it)"
)


class TestOwnNumberIsNotABlocker(unittest.TestCase):
    """An issue is never its own dependency, in every lane that resolves
    blockers: queued tasks, human:approved issues, and needs-plan issues."""

    def test_open_blocker_is_reported_without_the_own_number(self):
        tasks = [_task("#4197", _SELF_MENTIONING_VALUE)]
        state = _state(engine_tasks=tasks, closed=[_closed_issue(4195)],
                       merged_prs=[_merged_pr("claude/4204-x", number=4204)])
        with patch.object(_mod, "conditional_get", _reference_state_stub({"3686": "OPEN"})):
            resolve_blocked_by(state)
        self.assertEqual(tasks[0]["blocked_by"], "#3686")
        self.assertTrue(tasks[0]["has_open_blocker"])

    def test_closed_blocker_leaves_the_task_unblocked(self):
        tasks = [_task("#4197", _SELF_MENTIONING_VALUE)]
        state = _state(engine_tasks=tasks,
                       closed=[_closed_issue(3686), _closed_issue(4195)],
                       merged_prs=[_merged_pr("claude/4204-x", number=4204)])
        resolve_blocked_by(state)
        self.assertEqual(tasks[0]["blocked_by"], "(none)")
        self.assertFalse(tasks[0]["has_open_blocker"])

    def test_the_task_issue_field_names_the_own_number(self):
        task = {"id": "#4197", "issue": "#4197", "area": None,
                "blocked_by": "#4197 (this very issue)"}
        state = _state(engine_tasks=[task])
        resolve_blocked_by(state)
        self.assertEqual(task["blocked_by"], "(none)")
        self.assertFalse(task["has_open_blocker"])

    def test_a_value_naming_only_the_own_number_is_unblocked(self):
        tasks = [_task("#4197", "#4197 (see the note)")]
        state = _state(engine_tasks=tasks)
        resolve_blocked_by(state)
        self.assertEqual(tasks[0]["blocked_by"], "(none)")
        self.assertFalse(tasks[0]["has_open_blocker"])

    def test_prose_with_no_ref_still_leaves_the_value_unchanged(self):
        tasks = [_task("#4197", "the auth redesign")]
        state = _state(engine_tasks=tasks)
        resolve_blocked_by(state)
        self.assertEqual(tasks[0]["blocked_by"], "the auth redesign")

    def test_the_declared_view_omits_the_own_number(self):
        tasks = [_task("#4197", "#3686, #4195, #4197")]
        state = _state(engine_tasks=tasks, closed=[_closed_issue(4195)])
        with patch.object(_mod, "conditional_get", _reference_state_stub({"3686": "OPEN"})):
            resolve_blocked_by(state)
        self.assertEqual(tasks[0]["blocked_by"], "#3686")
        self.assertNotIn("blocked_by_declared", tasks[0])

    def test_human_approved_and_needs_plan_lanes_do_not_block_on_themselves(self):
        body = f"**Blocked by:** {_SELF_MENTIONING_VALUE}\n"
        state = _state(closed=[_closed_issue(3686), _closed_issue(4195)],
                       merged_prs=[_merged_pr("claude/4204-x", number=4204)])
        state["repos"]["engine"]["human_approved"] = [{"number": 4197, "body": body}]
        state["repos"]["engine"]["needs_plan"] = [{"number": 4197, "body": body}]
        _mod.resolve_human_approved_blockers(state)
        _mod.resolve_needs_plan_blocked_by(state)
        self.assertFalse(state["repos"]["engine"]["human_approved"][0]["blocked"])
        self.assertFalse(state["repos"]["engine"]["needs_plan"][0]["blocked"])

    def test_a_self_only_value_does_not_hold_either_lane(self):
        body = "**Blocked by:** #4197 (see the note)\n"
        state = _state()
        state["repos"]["engine"]["human_approved"] = [{"number": 4197, "body": body}]
        state["repos"]["engine"]["needs_plan"] = [{"number": 4197, "body": body}]
        _mod.resolve_human_approved_blockers(state)
        _mod.resolve_needs_plan_blocked_by(state)
        self.assertFalse(state["repos"]["engine"]["human_approved"][0]["blocked"])
        self.assertFalse(state["repos"]["engine"]["needs_plan"][0]["blocked"])


if __name__ == "__main__":
    unittest.main()
