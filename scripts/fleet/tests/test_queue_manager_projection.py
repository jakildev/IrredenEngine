"""Tests for project_queue_manager() in fleet-state-scout.

Pins that the projection hash flips when a PR merges, so the scout's
trigger machinery (update_role_trigger) fires queue-manager via the
normal event-driven path.

The test imports the function via importlib because the script has
no .py extension, mirroring test_enrich_stackable_blocker_prs.py.
"""
import importlib.machinery
import importlib.util
import unittest
from pathlib import Path

_SCRIPT = Path(__file__).parent.parent / "fleet-state-scout"

_loader = importlib.machinery.SourceFileLoader("fleet_state_scout", str(_SCRIPT))
_spec = importlib.util.spec_from_loader("fleet_state_scout", _loader)
_mod = importlib.util.module_from_spec(_spec)
_loader.exec_module(_mod)
project_queue_manager = _mod.project_queue_manager
slice_queue_manager = _mod.slice_queue_manager
project_queue_manager_ingest = _mod.project_queue_manager_ingest
slice_queue_manager_ingest = _mod.slice_queue_manager_ingest
resolve_human_approved_blockers = _mod.resolve_human_approved_blockers
_ingest_unblock_candidates = _mod._ingest_unblock_candidates
_ingest_retract_candidates = _mod._ingest_retract_candidates
stable_hash = _mod.stable_hash


def _state(*, engine_merged=None, engine_done=None, engine_human_approved=None,
           engine_closed=None, engine_tasks_open=None,
           engine_tasks_in_progress=None, engine_tasks_plan_gated=None):
    """Build a minimal scout-state dict with the fields the projection reads."""
    return {
        "repos": {
            "engine": {
                "needs_plan": [],
                "human_approved": engine_human_approved or [],
                "tasks": {"open": engine_tasks_open or [],
                          "in_progress": engine_tasks_in_progress or [],
                          "done": engine_done or [],
                          "plan_gated": engine_tasks_plan_gated or []},
                "closed_fleet_queued": engine_closed or [],
                "recent_merged_prs": engine_merged or [],
            },
        },
    }


def _hash(state):
    return stable_hash(project_queue_manager(state))


class ProjectionFiresOnMerge(unittest.TestCase):
    def test_empty_baseline_is_stable(self):
        h1 = _hash(_state())
        h2 = _hash(_state())
        self.assertEqual(h1, h2)

    def test_new_merged_pr_changes_hash(self):
        before = _state(engine_merged=[
            {"number": 540, "title": "T-123", "baseRefName": "master",
             "mergedAt": "2026-05-08T20:00:00Z"},
        ])
        after = _state(engine_merged=[
            {"number": 540, "title": "T-123", "baseRefName": "master",
             "mergedAt": "2026-05-08T20:00:00Z"},
            # Newly-merged PR appears at the top of the list.
            {"number": 548, "title": "T-125", "baseRefName": "master",
             "mergedAt": "2026-05-08T22:01:00Z"},
        ])
        self.assertNotEqual(_hash(before), _hash(after),
                            "adding a fresh merged PR must flip the projection hash")

    def test_same_merged_set_does_not_flip(self):
        # Quiescent state: scout polls every 30s; if no new merges happen
        # the projection must produce the same hash so the trigger doesn't
        # fire spuriously every poll.
        merged = [{"number": 540, "title": "T-123", "baseRefName": "master",
                   "mergedAt": "2026-05-08T20:00:00Z"}]
        self.assertEqual(_hash(_state(engine_merged=merged)),
                         _hash(_state(engine_merged=merged)))

    def test_merged_to_non_master_is_distinguishable(self):
        # A PR can show mergedAt set while
        # baseRefName points at a stale feature branch, not master. The
        # projection captures baseRefName so a downstream renderer can
        # distinguish reachable-from-master vs orphan merges.
        master_merge = [{"number": 543, "title": "T-124", "baseRefName": "master",
                         "mergedAt": "2026-05-08T22:01:00Z"}]
        feature_merge = [{"number": 543, "title": "T-124",
                          "baseRefName": "claude/T-123-...",
                          "mergedAt": "2026-05-08T22:01:00Z"}]
        self.assertNotEqual(_hash(_state(engine_merged=master_merge)),
                            _hash(_state(engine_merged=feature_merge)))

    def test_human_approved_addition_also_flips(self):
        # Pre-existing signal still works — a new human:approved issue
        # flips the hash so queue-manager runs ingestion.
        before = _hash(_state())
        after = _hash(_state(engine_human_approved=[
            {"number": 9000, "title": "Feature X", "labels": ["human:approved"]},
        ]))
        self.assertNotEqual(before, after)


class SlicerExposesMergedPRs(unittest.TestCase):
    def test_slice_includes_recent_merged_prs(self):
        merged = [{"number": 540, "title": "T-123", "baseRefName": "master",
                   "mergedAt": "2026-05-08T20:00:00Z"}]
        out = slice_queue_manager(_state(engine_merged=merged))
        self.assertIn("recent_merged_prs", out)
        self.assertEqual(len(out["recent_merged_prs"]), 1)
        self.assertEqual(out["recent_merged_prs"][0]["number"], 540)
        self.assertEqual(out["recent_merged_prs"][0]["repo"], "engine")


class IngestProjectionFiresOnNewApprovedIssue(unittest.TestCase):
    """The queue-manager-ingest projection drives auto-spawning of
    fleet-queue-ingest. Hash flips ONLY when the human-approved-not-
    yet-queued set changes."""

    def test_empty_state_is_stable(self):
        h1 = stable_hash(project_queue_manager_ingest(_state()))
        h2 = stable_hash(project_queue_manager_ingest(_state()))
        self.assertEqual(h1, h2)

    def test_new_human_approved_issue_flips_hash(self):
        before = stable_hash(project_queue_manager_ingest(_state()))
        after = stable_hash(project_queue_manager_ingest(_state(
            engine_human_approved=[
                {"number": 9001, "title": "Feature X",
                 "labels": ["human:approved"]},
            ],
        )))
        self.assertNotEqual(before, after,
                            "new human:approved issue must flip ingest hash")

    def test_same_set_does_not_flip(self):
        approved = [{"number": 9001, "title": "Feature X",
                     "labels": ["human:approved"]}]
        h1 = stable_hash(project_queue_manager_ingest(_state(
            engine_human_approved=approved)))
        h2 = stable_hash(project_queue_manager_ingest(_state(
            engine_human_approved=approved)))
        self.assertEqual(h1, h2,
                         "stable set must not flip hash (no spurious spawns)")

    def test_set_shrink_also_flips_hash(self):
        # Post-ingestion: issue gets fleet:queued and drops out of
        # human_approved (fetch_human_approved excludes fleet:queued).
        # Hash flips again, fleet-queue-ingest re-fires, finds empty set,
        # exits in <1s. One wasted spawn per ingestion cycle, acceptable.
        with_issue = stable_hash(project_queue_manager_ingest(_state(
            engine_human_approved=[
                {"number": 9001, "title": "Feature X",
                 "labels": ["human:approved"]},
            ],
        )))
        empty = stable_hash(project_queue_manager_ingest(_state()))
        self.assertNotEqual(with_issue, empty)

    def test_slice_emits_pending_issues_list(self):
        approved = [{"number": 9001, "title": "Feature X",
                     "labels": ["human:approved"]}]
        out = slice_queue_manager_ingest(_state(engine_human_approved=approved))
        self.assertIn("pending_issues", out)
        self.assertEqual(len(out["pending_issues"]), 1)
        self.assertEqual(out["pending_issues"][0]["number"], 9001)
        self.assertEqual(out["pending_issues"][0]["repo"], "engine")

    def test_scope_shipped_excluded_from_pending(self):
        # fleet:scope-shipped marks issues whose scope already landed under a
        # different T-NNN; the projector and slicer must exclude them so the
        # queue-manager never tries to re-ingest them.
        shipped = [{"number": 9002, "title": "Feature Y",
                    "labels": ["human:approved", "fleet:scope-shipped"]}]
        h = stable_hash(project_queue_manager_ingest(_state(engine_human_approved=shipped)))
        self.assertEqual(h, stable_hash(project_queue_manager_ingest(_state())),
                         "scope-shipped issue must not contribute to the ingest hash")
        out = slice_queue_manager_ingest(_state(engine_human_approved=shipped))
        self.assertEqual(out["pending_issues"], [],
                         "scope-shipped issue must be absent from pending_issues slice")

    def test_scope_shipped_mix_keeps_non_shipped(self):
        # When some issues are scope-shipped and some are genuinely pending,
        # only the pending ones should appear in the slice.
        issues = [
            {"number": 9003, "title": "Pending", "labels": ["human:approved"]},
            {"number": 9004, "title": "Shipped",
             "labels": ["human:approved", "fleet:scope-shipped"]},
        ]
        out = slice_queue_manager_ingest(_state(engine_human_approved=issues))
        nums = [i["number"] for i in out["pending_issues"]]
        self.assertIn(9003, nums)
        self.assertNotIn(9004, nums)

    def test_needs_human_excluded_from_pending(self):
        # fleet:needs-human parks an approved issue (fleet can't do it
        # autonomously) while KEEPING human:approved. The ingest must not
        # re-stamp fleet:queued — otherwise the worker would re-claim a task
        # it can never complete. So the issue must be absent from the ingest
        # set even though human:approved is still on it.
        parked = [{"number": 1312, "title": "self-config edit",
                   "labels": ["human:approved", "fleet:needs-human"]}]
        h = stable_hash(project_queue_manager_ingest(_state(engine_human_approved=parked)))
        self.assertEqual(h, stable_hash(project_queue_manager_ingest(_state())),
                         "needs-human issue must not contribute to the ingest hash")
        out = slice_queue_manager_ingest(_state(engine_human_approved=parked))
        self.assertEqual(out["pending_issues"], [],
                         "needs-human issue must be absent from pending_issues slice")

    def test_gated_excluded_from_pending(self):
        # fleet:gated parks an approved issue whose fix surface is gated
        # self-config no worker class can push. Like fleet:needs-human it KEEPS
        # human:approved, so without the skip the issue holds the projection hash
        # non-zero forever and costs fleet-queue-ingest one live `gh issue view`
        # every tick for as long as it stays parked. fleet-queue-ingest's own
        # per-issue loop already refuses to stamp fleet:queued, so this is the
        # projection-side half of that parity.
        parked = [{"number": 2762, "title": "gated self-config edit",
                   "labels": ["human:approved", "fleet:gated"]}]
        h = stable_hash(project_queue_manager_ingest(_state(engine_human_approved=parked)))
        self.assertEqual(h, stable_hash(project_queue_manager_ingest(_state())),
                         "gated issue must not contribute to the ingest hash")
        out = slice_queue_manager_ingest(_state(engine_human_approved=parked))
        self.assertEqual(out["pending_issues"], [],
                         "gated issue must be absent from pending_issues slice")

    def test_gated_positive_control_present_without_label(self):
        # Positive control for test_gated_excluded_from_pending: the same issue
        # with fleet:gated removed MUST reach pending_issues, proving the
        # exclusion is the label's doing and not an inert fixture.
        live = [{"number": 2762, "title": "gated self-config edit",
                 "labels": ["human:approved"]}]
        out = slice_queue_manager_ingest(_state(engine_human_approved=live))
        self.assertEqual([i["number"] for i in out["pending_issues"]], [2762],
                         "issue must reach pending_issues once fleet:gated is gone")

    def test_human_owned_excluded_from_pending(self):
        # human:owned is the human's hand de-queue and it KEEPS human:approved,
        # so without the skip the issue holds the projection hash non-zero for
        # as long as it stays parked and costs one live `gh issue view` every
        # ingest tick. Worse, the human REMOVING the label — the only re-entry
        # trigger there is — is then not a membership change either, so no hash
        # flip and no ingest fire: the issue strands approved-but-unqueued.
        parked = [{"number": 3130, "title": "human took this one",
                   "labels": ["human:approved", "human:owned"]}]
        h = stable_hash(project_queue_manager_ingest(_state(engine_human_approved=parked)))
        self.assertEqual(h, stable_hash(project_queue_manager_ingest(_state())),
                         "human:owned issue must not contribute to the ingest hash")
        out = slice_queue_manager_ingest(_state(engine_human_approved=parked))
        self.assertEqual(out["pending_issues"], [],
                         "human:owned issue must be absent from pending_issues slice")

    def test_human_owned_positive_control_present_without_label(self):
        # Positive control: the same issue without human:owned reaches
        # pending_issues, so the exclusion is the label's doing and removing it
        # is a real membership change that fires ingest.
        live = [{"number": 3130, "title": "human took this one",
                 "labels": ["human:approved"]}]
        out = slice_queue_manager_ingest(_state(engine_human_approved=live))
        self.assertEqual([i["number"] for i in out["pending_issues"]], [3130],
                         "issue must reach pending_issues once human:owned is gone")

    def test_revise_plan_overrides_skip_into_pending(self):
        # human:revise-plan is the human-added "change the posted plan" gate. It
        # lands on an issue mid-review (fleet:plan-review, a skip label), so it
        # must OVERRIDE the skip — re-entering the
        # ingest set so adding it flips the hash (fires ingest) and surfaces it
        # in pending_issues for fleet-queue-ingest to reset to fleet:needs-plan.
        revise = [{"number": 2043, "title": "revise me",
                   "labels": ["human:approved", "fleet:plan-review",
                              "human:revise-plan"]}]
        h = stable_hash(project_queue_manager_ingest(_state(engine_human_approved=revise)))
        self.assertNotEqual(h, stable_hash(project_queue_manager_ingest(_state())),
                            "human:revise-plan must re-enter the ingest set so ingest fires")
        out = slice_queue_manager_ingest(_state(engine_human_approved=revise))
        nums = [i["number"] for i in out["pending_issues"]]
        self.assertIn(2043, nums,
                      "human:revise-plan issue must appear in pending_issues for reconcile")

    def test_plan_review_without_revise_still_excluded(self):
        # Guard the override is narrow: a plain mid-review plan (no revise-plan)
        # stays out of the ingest set exactly as before.
        review = [{"number": 2044, "title": "in review",
                   "labels": ["human:approved", "fleet:plan-review"]}]
        out = slice_queue_manager_ingest(_state(engine_human_approved=review))
        self.assertEqual(out["pending_issues"], [],
                         "plan-review issue without revise-plan must stay excluded")


class IngestHonorsBlockedBy(unittest.TestCase):
    """resolve_human_approved_blockers() flags issues whose `**Blocked by:**`
    predecessors are still open. That flag is informational only: the ingest
    projector and slicer do not exclude blocked issues — they are queued up
    front, with a fleet:blocked marker. These tests cover both the flag
    computation (still used for state.json visibility) and the
    include-blocked projection behavior."""

    def _resolved(self, *, human_approved, closed=None, merged=None):
        st = _state(engine_human_approved=human_approved,
                    engine_closed=closed, engine_merged=merged)
        resolve_human_approved_blockers(st)
        return st

    def test_open_blocker_marks_issue_blocked(self):
        st = self._resolved(human_approved=[
            {"number": 801, "title": "child", "labels": ["human:approved"],
             "body": "**Model:** opus\n**Blocked by:** #800"},
        ])
        issue = st["repos"]["engine"]["human_approved"][0]
        self.assertTrue(issue["blocked"], "open predecessor must mark child blocked")
        self.assertNotIn("body", issue, "body must be stripped after resolution")

    def test_closed_blocker_clears_blocked(self):
        st = self._resolved(
            human_approved=[
                {"number": 801, "title": "child", "labels": ["human:approved"],
                 "body": "**Model:** opus\n**Blocked by:** #800"},
            ],
            closed=[{"number": 800, "title": "head"}],
        )
        self.assertFalse(st["repos"]["engine"]["human_approved"][0]["blocked"],
                         "predecessor in closed_fleet_queued must clear blocked")

    def test_merged_head_pr_does_not_clear_open_issue(self):
        st = self._resolved(
            human_approved=[
                {"number": 811, "title": "child", "labels": ["human:approved"],
                 "body": "**Blocked by:** #810"},
            ],
            merged=[{"number": 950, "title": "T", "headRefName": "claude/810-head",
                     "baseRefName": "master", "mergedAt": "2026-06-01T00:00:00Z"}],
        )
        self.assertTrue(st["repos"]["engine"]["human_approved"][0]["blocked"],
                        "a merged delivery does not close its tracker issue")

    def test_bare_ref_naming_merged_pr_clears_blocked(self):
        st = self._resolved(
            human_approved=[
                {"number": 811, "title": "child", "labels": ["human:approved"],
                 "body": "**Blocked by:** #810"},
            ],
            merged=[{"number": 810, "title": "T", "headRefName": "feature/no-number",
                     "baseRefName": "master", "mergedAt": "2026-06-01T00:00:00Z"}],
        )
        self.assertFalse(st["repos"]["engine"]["human_approved"][0]["blocked"])

    def test_no_blocker_is_not_blocked(self):
        st = self._resolved(human_approved=[
            {"number": 801, "title": "head", "labels": ["human:approved"],
             "body": "**Model:** opus\n**Blocked by:** (none)"},
        ])
        self.assertFalse(st["repos"]["engine"]["human_approved"][0]["blocked"])

    def test_prose_only_blocker_holds_child(self):
        # A blocker named only in prose with no resolvable #N (e.g. a redesign)
        # must hold the child back — matches resolve_blocked_by.
        st = self._resolved(human_approved=[
            {"number": 801, "title": "child", "labels": ["human:approved"],
             "body": "## Blocked on the lighting redesign PR\n\n**Model:** opus"},
        ])
        self.assertTrue(st["repos"]["engine"]["human_approved"][0]["blocked"])

    def test_cross_repo_blocker_does_not_block(self):
        # A blocker in a *different* repo is unresolvable from this repo's
        # window — the scout must defer (treat as non-blocking) rather than
        # block forever.
        st = self._resolved(human_approved=[
            {"number": 820, "title": "child", "labels": ["human:approved"],
             "body": "**Model:** opus\n**Blocked by:** jakildev/irreden#125"},
        ])
        self.assertFalse(st["repos"]["engine"]["human_approved"][0]["blocked"],
                         "cross-repo blocker must defer to ingest, not block")

    def test_same_repo_qualified_blocker_still_blocks(self):
        # `IrredenEngine#N` on an engine child names the issue's *own* repo —
        # the qualifier must resolve via the in-memory same-repo path, so an
        # open predecessor still blocks.
        st = self._resolved(human_approved=[
            {"number": 821, "title": "child", "labels": ["human:approved"],
             "body": "**Blocked by:** IrredenEngine#800"},
        ])
        self.assertTrue(st["repos"]["engine"]["human_approved"][0]["blocked"])

    def test_same_repo_qualified_blocker_clears_when_closed(self):
        st = self._resolved(
            human_approved=[
                {"number": 822, "title": "child", "labels": ["human:approved"],
                 "body": "**Blocked by:** IrredenEngine#800"},
            ],
            closed=[{"number": 800, "title": "head"}],
        )
        self.assertFalse(st["repos"]["engine"]["human_approved"][0]["blocked"])

    def test_blocked_child_included_in_projection_and_slice(self):
        # Blocked children are ingestion targets — they get queued up front
        # (fleet:queued + model + fleet:blocked), so both head AND child
        # contribute to the hash and appear in pending_issues.
        st = self._resolved(human_approved=[
            {"number": 810, "title": "head", "labels": ["human:approved"],
             "body": "**Blocked by:** (none)"},
            {"number": 811, "title": "child", "labels": ["human:approved"],
             "body": "**Blocked by:** #810"},
        ])
        proj_nums = [i["issue"] for i in project_queue_manager_ingest(st)]
        self.assertIn(810, proj_nums, "workable head must contribute to the hash")
        self.assertIn(811, proj_nums,
                      "blocked child is now an ingest target (#1527)")
        slice_nums = [i["number"] for i in slice_queue_manager_ingest(st)["pending_issues"]]
        self.assertIn(810, slice_nums)
        self.assertIn(811, slice_nums)

    def test_skip_label_still_excluded_when_blocked(self):
        # _INGEST_SKIP_LABELS still wins over the include-blocked change: a
        # blocked epic/needs-plan/needs-info issue stays out of the set.
        st = self._resolved(human_approved=[
            {"number": 812, "title": "epic", "labels": ["human:approved", "fleet:epic"],
             "body": "**Blocked by:** #810"},
        ])
        self.assertEqual(project_queue_manager_ingest(st), [],
                         "skip-labeled issue stays out even when blocked")
        self.assertEqual(slice_queue_manager_ingest(st)["pending_issues"], [])


class IngestUnblockRemovePath(unittest.TestCase):
    """A queued task carrying fleet:blocked whose last blocker has closed
    becomes an unblock-candidate sourced from tasks.open AND
    tasks.in_progress (it has already left human_approved by carrying
    fleet:queued). The candidate flips the ingest hash so fleet-queue-ingest
    re-fires and strips the marker, then disappears the next tick once the
    label is gone.

    tasks.in_progress coverage matters: a task claimed (e.g. via
    --stackable-on) while still blocked routes to tasks.in_progress, not
    tasks.open, so a tasks.open-only source would structurally exclude it and
    its stale fleet:blocked would never clear."""

    def _task(self, *, num, blocked, blocked_by):
        return {"id": f"#{num}", "issue": f"#{num}", "title": f"#{num}",
                "summary": "t", "status": " ", "owner": "free", "model": "opus",
                "area": None, "blocked": blocked, "blocked_by": blocked_by}

    def _st(self, tasks_open):
        return _state(engine_tasks_open=tasks_open)

    def test_unblocked_marked_task_is_candidate(self):
        st = self._st([self._task(num=811, blocked=True, blocked_by="(none)")])
        self.assertEqual(_ingest_unblock_candidates(st["repos"]["engine"]), [811])

    def test_still_blocked_marked_task_is_not_candidate(self):
        st = self._st([self._task(num=811, blocked=True, blocked_by="#810")])
        self.assertEqual(_ingest_unblock_candidates(st["repos"]["engine"]), [])

    def test_unmarked_task_is_not_candidate(self):
        # No fleet:blocked label (blocked=False) → never an unblock candidate,
        # even when blocked_by resolves to (none).
        st = self._st([self._task(num=811, blocked=False, blocked_by="(none)")])
        self.assertEqual(_ingest_unblock_candidates(st["repos"]["engine"]), [])

    def test_in_progress_unblocked_marked_task_is_candidate(self):
        # A claimed (owner != free) task carrying fleet:blocked lives in
        # tasks.in_progress, not tasks.open — must still surface once its
        # last blocker closes.
        task = self._task(num=259, blocked=True, blocked_by="(none)")
        task["owner"] = "pool-1"
        st = _state(engine_tasks_in_progress=[task])
        self.assertEqual(_ingest_unblock_candidates(st["repos"]["engine"]), [259])

    def test_in_progress_still_blocked_task_is_not_candidate(self):
        task = self._task(num=259, blocked=True, blocked_by="#257")
        task["owner"] = "pool-1"
        st = _state(engine_tasks_in_progress=[task])
        self.assertEqual(_ingest_unblock_candidates(st["repos"]["engine"]), [])

    def test_candidate_in_projection_and_slice(self):
        st = self._st([self._task(num=811, blocked=True, blocked_by="(none)")])
        self.assertIn({"repo": "engine", "issue": 811, "op": "unblock"},
                      project_queue_manager_ingest(st))
        self.assertEqual(slice_queue_manager_ingest(st)["unblock_issues"],
                         [{"number": 811, "repo": "engine"}])

    def test_unblock_transition_flips_hash(self):
        still_blocked = self._st([self._task(num=811, blocked=True, blocked_by="#810")])
        now_unblocked = self._st([self._task(num=811, blocked=True, blocked_by="(none)")])
        self.assertNotEqual(
            stable_hash(project_queue_manager_ingest(still_blocked)),
            stable_hash(project_queue_manager_ingest(now_unblocked)),
            "blocker closing must flip the ingest hash so fleet:blocked is removed")

    def test_marker_cleared_settles_hash(self):
        unblocked = self._st([self._task(num=811, blocked=True, blocked_by="(none)")])
        cleared = self._st([self._task(num=811, blocked=False, blocked_by="(none)")])
        self.assertNotEqual(
            stable_hash(project_queue_manager_ingest(unblocked)),
            stable_hash(project_queue_manager_ingest(cleared)),
            "clearing the marker flips the hash once more, then the set quiesces")


class IngestRetractPath(unittest.TestCase):
    """A planning queue-block (fleet:needs-plan / fleet:plan-review) landing
    on an issue that ALREADY carries fleet:queued holds ingest but not worker
    pickup. The candidate flips the ingest hash so fleet-queue-ingest
    re-fires and strips fleet:queued, then disappears the next tick (the
    issue no longer matches the fleet:queued query).

    The candidate list is `tasks.plan_gated`, which fetch_task_queue fills
    from the RAW issue list — NOT from tasks.open. That distinction is the
    whole reachability argument: fetch_task_queue `continue`s on
    fleet:plan-review before a task row exists, and a claimed issue routes to
    tasks.in_progress, so a tasks.open-derived source would miss both arms.
    `test_scout_plan_gated_capture` in test_scout_task_queue_plan_gated.py
    pins the capture itself."""

    def test_gated_issue_is_candidate(self):
        st = _state(engine_tasks_plan_gated=[2734])
        self.assertEqual(_ingest_retract_candidates(st["repos"]["engine"]), [2734])

    def test_no_gated_issues_is_empty(self):
        st = _state(engine_tasks_open=[
            {"id": "#811", "issue": "#811", "owner": "free", "blocked": False,
             "blocked_by": "(none)"}])
        self.assertEqual(_ingest_retract_candidates(st["repos"]["engine"]), [])

    def test_candidate_in_projection_and_slice(self):
        st = _state(engine_tasks_plan_gated=[2734])
        self.assertIn({"repo": "engine", "issue": 2734, "op": "retract"},
                      project_queue_manager_ingest(st))
        self.assertEqual(slice_queue_manager_ingest(st)["retract_issues"],
                         [{"number": 2734, "repo": "engine"}])

    def test_gate_landing_flips_hash(self):
        before = _state(engine_tasks_plan_gated=[])
        after = _state(engine_tasks_plan_gated=[2734])
        self.assertNotEqual(
            stable_hash(project_queue_manager_ingest(before)),
            stable_hash(project_queue_manager_ingest(after)),
            "a gate landing on a queued issue must flip the ingest hash — "
            "without the edge, ingest never fires and fleet:queued stands")

    def test_retract_settles_hash(self):
        gated = _state(engine_tasks_plan_gated=[2734])
        retracted = _state(engine_tasks_plan_gated=[])
        self.assertNotEqual(
            stable_hash(project_queue_manager_ingest(gated)),
            stable_hash(project_queue_manager_ingest(retracted)),
            "removing fleet:queued drops the issue from the fleet:queued query, "
            "flipping the hash once more; the set then quiesces")

    def test_retract_and_unblock_ops_are_distinct(self):
        # Same issue number in both candidate lists must yield two distinct
        # projector items — an op collision would silently merge the edges.
        st = _state(
            engine_tasks_open=[{"id": "#811", "issue": "#811", "owner": "free",
                                "blocked": True, "blocked_by": "(none)"}],
            engine_tasks_plan_gated=[811])
        items = project_queue_manager_ingest(st)
        self.assertIn({"repo": "engine", "issue": 811, "op": "unblock"}, items)
        self.assertIn({"repo": "engine", "issue": 811, "op": "retract"}, items)


def _open_pr(num, labels, checks, head="a" * 40, not_started=None, **fields):
    pr = {"number": num, "title": f"pr {num}", "headRefName": f"claude/{num}-x",
          "headRefOid": head, "baseRefName": "master", "labels": sorted(labels),
          "mergeable": "MERGEABLE", "isDraft": False, "author": "bot",
          "updatedAt": "2026-06-10T00:00:00Z", "checks": checks, "reviews": [],
          "closes_issues": [], "refs_issues": [], "stack_position": None,
          "fleet_review_at": "", "verdict_event_at": "", "schema": 9}
    if not_started:
        pr["not_started"] = not_started
    pr.update(fields)
    return pr


def _pr_state(prs):
    state = _state()
    state["repos"]["engine"]["prs"] = prs
    state["repos"]["engine"]["epics"] = []
    return state


class ApprovedRedEdge(unittest.TestCase):
    """Reconcile R12 runs on a queue-manager edge, so an approved head turning
    red, and the end of it, must flip the projection hash."""

    def test_approved_red_head_is_an_item(self):
        items = project_queue_manager(_pr_state([_open_pr(7, ["fleet:approved"], "red")]))
        self.assertIn({"kind": "approved_red", "repo": "engine", "pr": 7, "head": "a" * 40,
                       "waiting": "", "recheck": 0}, items)

    def test_each_end_of_the_red_flips_the_hash(self):
        red = _hash(_pr_state([_open_pr(7, ["fleet:approved"], "red")]))
        for label, state in (
                ("green", _pr_state([_open_pr(7, ["fleet:approved"], "green")])),
                ("re-run running", _pr_state([_open_pr(7, ["fleet:approved"], "unread")])),
                ("new head", _pr_state([_open_pr(7, ["fleet:approved"], "red", head="b" * 40)])),
                ("approval gone", _pr_state([_open_pr(7, ["human:re-review"], "red")])),
                ("never started", _pr_state([_open_pr(7, ["fleet:approved"], "red",
                                                      not_started="spending limit")]))):
            with self.subTest(label=label):
                self.assertNotEqual(red, _hash(state))

    def test_a_waiting_head_becoming_decidable_flips_the_hash(self):
        decidable = _hash(_pr_state([_open_pr(7, ["fleet:approved"], "red")]))
        for label, pr in (
                ("another check running",
                 _open_pr(7, ["fleet:approved"], "red", checks_running=True)),
                ("a claim held",
                 _open_pr(7, ["fleet:approved", "fleet:amending-mac-pool-1"], "red")),
                ("stacked on an open parent",
                 _open_pr(7, ["fleet:approved"], "red", baseRefName="claude/parent")),
                ("mergeability unknown",
                 _open_pr(7, ["fleet:approved"], "red", mergeable="UNKNOWN"))):
            with self.subTest(label=label):
                self.assertNotEqual(_hash(_pr_state([pr])), decidable)

    def test_only_a_decidable_head_is_rechecked_on_a_period(self):
        def at(stamp, **fields):
            state = _pr_state([_open_pr(7, ["fleet:approved"], "red", **fields)])
            state["generated_at"] = stamp
            return _hash(state)
        first, same, later = ("2026-12-19T14:00:00Z", "2026-12-19T14:09:30Z",
                              "2026-12-19T14:10:00Z")
        self.assertEqual(at(first), at(same))
        self.assertNotEqual(at(first), at(later))
        self.assertEqual(at(first, checks_running=True), at(later, checks_running=True))

    def test_the_period_alone_is_no_edge(self):
        def at(stamp):
            state = _pr_state([_open_pr(7, ["fleet:needs-fix"], "red")])
            state["generated_at"] = stamp
            return _hash(state)
        self.assertEqual(at("2026-12-19T14:00:00Z"), at("2026-12-19T15:00:00Z"))

    def test_unapproved_or_green_is_no_item(self):
        state = _pr_state([_open_pr(7, ["fleet:needs-fix"], "red"),
                           _open_pr(8, ["fleet:approved"], "green")])
        self.assertEqual([i for i in project_queue_manager(state)
                          if i["kind"] == "approved_red"], [])


class MasterRedEdge(unittest.TestCase):
    """A master-CI alert raised or cleared moves which approved-red failures
    are the PR's own, so R12 must run; with no approved red head it cannot
    change anything and must not wake reconcile."""

    def _state(self, prs, master_ci_red, repo="engine"):
        state = _pr_state([])
        state["repos"][repo] = dict(state["repos"]["engine"], prs=prs, epics=[])
        state["master_ci_red"] = master_ci_red
        return state

    def test_an_alert_change_flips_the_hash_while_an_approved_head_is_red(self):
        prs = [_open_pr(7, ["fleet:approved"], "red")]
        self.assertNotEqual(_hash(self._state(prs, [])),
                            _hash(self._state(prs, ["engine-tests.yml"])))

    def test_an_alert_change_alone_is_no_edge(self):
        prs = [_open_pr(7, ["fleet:approved"], "green"),
               _open_pr(8, ["human:re-review"], "red", head="b" * 40)]
        self.assertEqual(_hash(self._state(prs, [])),
                         _hash(self._state(prs, ["engine-tests.yml"])))

    def test_a_game_approved_red_head_is_no_item(self):
        """R12 covers the engine repo only: its master is the one the alerts
        describe."""
        state = self._state([_open_pr(7, ["fleet:approved"], "red")],
                            ["engine-tests.yml"], repo="game")
        self.assertEqual([i for i in project_queue_manager(state)
                          if i["kind"] in ("approved_red", "master_red")], [])


class TriggerHashesIgnoreChecksRed(unittest.TestCase):
    """fleet:checks-red names no owner: no role's trigger hash reads it. The
    verdict label R12 adds beside it is what wakes a lane."""

    def _states(self, checks):
        prs = [_open_pr(1, ["fleet:approved"], checks),
               _open_pr(2, ["fleet:approved", "fleet:has-nits"], "green", head="c" * 40),
               _open_pr(3, ["fleet:needs-fix"], "red", head="d" * 40),
               _open_pr(4, ["human:re-review"], "green", head="e" * 40)]
        labeled = [dict(p) for p in prs]
        labeled[0]["labels"] = sorted(labeled[0]["labels"] + ["fleet:checks-red"])
        return _pr_state(prs), _pr_state(labeled)

    def test_every_projector_hash_is_label_blind(self):
        for checks in ("red", "green"):
            without, with_label = self._states(checks)
            for role, projector in _mod.PROJECTORS.items():
                with self.subTest(role=role, checks=checks):
                    self.assertEqual(stable_hash(projector(without)),
                                     stable_hash(projector(with_label)))

    def test_control_a_verdict_label_moves_some_hash(self):
        """The fixture reaches the lanes: a label they do read changes a hash."""
        without, _ = self._states("green")
        moved = _pr_state([dict(p) for p in without["repos"]["engine"]["prs"]])
        moved["repos"]["engine"]["prs"][0]["labels"] = ["human:re-review"]
        self.assertTrue(any(stable_hash(fn(without)) != stable_hash(fn(moved))
                            for fn in _mod.PROJECTORS.values()))


if __name__ == "__main__":
    unittest.main()
