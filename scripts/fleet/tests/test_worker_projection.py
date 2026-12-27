"""Tests for project_worker / project_opus_reviewer / project_sonnet_reviewer
in fleet-state-scout.

The worker / reviewer hash-input projections MUST be stable across labels
their role's decision logic does NOT key on (merger-toggled labels like
fleet:merger-cooldown, smoke-gate labels like fleet:needs-linux-smoke,
authoring-host markers like fleet:authored-on-macos, recheck-cycle
fleet:changes-made on a still-flagged PR, etc.). Without this invariant,
every label flip on a PR that happens to also have a feedback label
re-triggers every role; the role iterations spin up, apply their actual
filters (lane ownership, branch lock, smoke filters), find nothing
actionable, and exit.

Mirrors test_merger_projection.py — the merger's projection is hardened
against this the same way.

project_worker is the single projector for every task class (fable / opus /
sonnet) plus needs_plan and feedback/design-resume PRs, so the worker
invariants below are tested against that one projector.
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
project_worker = _mod.project_worker
project_opus_reviewer = _mod.project_opus_reviewer
project_sonnet_reviewer = _mod.project_sonnet_reviewer
slice_worker = _mod.slice_worker
resolve_needs_plan_blocked_by = _mod.resolve_needs_plan_blocked_by
stable_hash = _mod.stable_hash
worker_feedback_labels = _mod.worker_feedback_labels
_review_skipped = _mod._review_skipped


def _state(prs, tasks=None, needs_plan=None):
    return {
        "repos": {
            "engine": {
                "prs": prs,
                "tasks": tasks or {"open": [], "in_progress": [], "done": []},
                "needs_plan": needs_plan or [],
            }
        }
    }


def _pr(num, *, labels=None, head="claude/feat", is_draft=False,
        base="master", mergeable="MERGEABLE", body=""):
    return {
        "number": num,
        "title": f"T-{num}: feat",
        "headRefName": head,
        "baseRefName": base,
        "labels": sorted(labels or []),
        "isDraft": is_draft,
        "mergeable": mergeable,
        "author": "bot",
        "body": body,
    }


def _task(tid, *, model, owner="free", blocked_by="(none)"):
    return {"id": tid, "model": model, "owner": owner, "blocked_by": blocked_by}


class WorkerStableAcrossIrrelevantLabels(unittest.TestCase):
    """Labels the worker's decision logic does NOT key on must not flip
    the projection hash on a PR that's already in the projection."""

    def _hash(self, prs):
        return stable_hash(project_worker(_state(prs)))

    def test_merger_cooldown_does_not_flip_hash(self):
        before = self._hash([_pr(101, labels=["fleet:needs-fix"])])
        after = self._hash([_pr(101, labels=[
            "fleet:needs-fix", "fleet:merger-cooldown",
        ])])
        self.assertEqual(before, after,
                         "merger-cooldown toggle must not re-fire the worker")

    def test_stale_semantic_conflict_does_not_flip_hash(self):
        # A fleet:semantic-conflict label on a MERGEABLE PR is the
        # fail-then-succeed race shape — stale, awaiting fleet-rebase's
        # cleanup sweep. It must not re-fire the worker; only a live
        # CONFLICTING PR is dispatch pressure (the SemanticConflictDispatch
        # tests). `_pr` defaults to mergeable=MERGEABLE.
        before = self._hash([_pr(101, labels=["fleet:needs-fix"])])
        after = self._hash([_pr(101, labels=[
            "fleet:needs-fix", "fleet:semantic-conflict",
        ])])
        self.assertEqual(before, after)

    def test_needs_linux_smoke_does_not_flip_hash(self):
        before = self._hash([_pr(101, labels=["fleet:needs-fix"])])
        after = self._hash([_pr(101, labels=[
            "fleet:needs-fix", "fleet:needs-linux-smoke",
        ])])
        self.assertEqual(before, after)

    def test_authored_on_macos_does_not_flip_hash(self):
        before = self._hash([_pr(101, labels=["fleet:needs-fix"])])
        after = self._hash([_pr(101, labels=[
            "fleet:needs-fix", "fleet:authored-on-macos",
        ])])
        self.assertEqual(before, after)

    def test_changes_made_on_still_flagged_pr_does_not_flip(self):
        # While the worker is amending a flagged PR, fleet:changes-made
        # is toggled on each push. The feedback label is still set, so
        # the PR stays in the projection — the toggle alone must not
        # re-fire the worker.
        before = self._hash([_pr(101, labels=["fleet:needs-fix"])])
        after = self._hash([_pr(101, labels=[
            "fleet:needs-fix", "fleet:changes-made",
        ])])
        self.assertEqual(before, after)


class WorkerActionableTransitionsFlipHash(unittest.TestCase):
    """Real changes the worker should react to must still re-fire. The
    unified lane keys on FEEDBACK_LABELS, DESIGN_RESUME_LABELS, every task
    class, and needs_plan issues."""

    def _hash(self, prs, tasks=None, needs_plan=None):
        return stable_hash(project_worker(_state(prs, tasks, needs_plan)))

    def test_needs_fix_appears_flips_hash(self):
        before = self._hash([_pr(101, labels=[])])
        after = self._hash([_pr(101, labels=["fleet:needs-fix"])])
        self.assertNotEqual(before, after)

    def test_needs_fix_clears_flips_hash(self):
        before = self._hash([_pr(101, labels=["fleet:needs-fix"])])
        after = self._hash([_pr(101, labels=[])])
        self.assertNotEqual(before, after)

    def test_human_needs_fix_appears_flips_hash(self):
        before = self._hash([_pr(101, labels=[])])
        after = self._hash([_pr(101, labels=["human:needs-fix"])])
        self.assertNotEqual(before, after)

    def test_needs_fix_to_has_nits_flips_hash(self):
        # Both are FEEDBACK_LABELS but the verdict is different — the
        # role should re-evaluate.
        before = self._hash([_pr(101, labels=["fleet:needs-fix"])])
        after = self._hash([_pr(101, labels=["fleet:has-nits"])])
        self.assertNotEqual(before, after)

    def test_design_unblocked_appears_flips_hash(self):
        before = self._hash([_pr(101, labels=[])])
        after = self._hash([_pr(101, labels=["fleet:design-unblocked"])])
        self.assertNotEqual(before, after)

    def test_needs_plan_issue_appears_flips_hash(self):
        before = self._hash([])
        after = self._hash([], needs_plan=[{"number": 222}])
        self.assertNotEqual(before, after)


class WorkerCoversEveryTaskClass(unittest.TestCase):
    """The unified lane is the union of the old per-class lanes — a task of
    any class (fable / opus / sonnet) appears in the projection, and a new
    task flips the hash regardless of its class."""

    def _hash(self, tasks):
        return stable_hash(project_worker(_state([], tasks=tasks)))

    def test_each_class_appears(self):
        empty = self._hash({"open": []})
        for cls in ("fable", "opus", "sonnet"):
            with_task = self._hash({"open": [_task(f"#{cls}", model=cls)]})
            self.assertNotEqual(empty, with_task,
                                f"a {cls}-class task must enter the worker projection")

    def test_class_retag_does_not_flip_hash(self):
        # The projection item keys on task identity (id + blocked_by), not
        # model class — the same as the pre-P2 projectors. A re-tag
        # (sonnet->opus) doesn't change which lane must act (one unified
        # lane) and the dispatcher re-resolves the class per dispatch from
        # the slice, so it must NOT re-fire the worker.
        opus = self._hash({"open": [_task("#10", model="opus")]})
        sonnet = self._hash({"open": [_task("#10", model="sonnet")]})
        self.assertEqual(opus, sonnet)


class ShadowMergedPrDoesNotFlipHash(unittest.TestCase):
    """`shadow_merged_pr` rides the worker slice but stays out of the
    projection item: a merge entering and later leaving the recent-merged
    window would otherwise re-fire the worker lane with nothing to act on."""

    def _project(self, tasks):
        return project_worker(_state([], tasks=tasks))

    def _shadowed(self):
        task = _task("#2298", model="opus")
        task["shadow_merged_pr"] = {
            "number": 2475,
            "headRefName": "claude/2298-occlusion-cull-feeder-domain",
            "baseRefName": "master",
            "mergedAt": "2026-08-22T22:23:03Z",
            "title": "engine/render: widen the occlusion cull feeder domain",
        }
        return task

    def test_projection_item_is_byte_identical(self):
        plain = self._project({"open": [_task("#2298", model="opus")]})
        shadowed = self._project({"open": [self._shadowed()]})
        self.assertEqual(json.dumps(plain, sort_keys=True),
                         json.dumps(shadowed, sort_keys=True))

    def test_shadow_merged_pr_does_not_flip_hash(self):
        plain = stable_hash(self._project({"open": [_task("#2298", model="opus")]}))
        shadowed = stable_hash(self._project({"open": [self._shadowed()]}))
        self.assertEqual(plain, shadowed)

    def test_shadowed_task_still_reaches_the_worker_slice(self):
        # Complement of the two arms above: a change dropping the field from
        # the slice too would pass them and deliver nothing.
        sliced = slice_worker(_state([], tasks={"open": [self._shadowed()]}))
        self.assertEqual(len(sliced["tasks_open"]), 1)
        self.assertEqual(sliced["tasks_open"][0]["shadow_merged_pr"]["number"],
                         2475)


class WorkerSkipLabelsDropPR(unittest.TestCase):
    """human:wip / fleet:gated exclude a PR from the projection entirely."""

    def _hash(self, prs):
        return stable_hash(project_worker(_state(prs)))

    def test_human_wip_drops_pr(self):
        empty = self._hash([])
        with_wip = self._hash([_pr(101, labels=["fleet:needs-fix", "human:wip"])])
        self.assertEqual(empty, with_wip)

    def test_fleet_gated_drops_pr(self):
        # A gated, human-only PR must never dispatch a worker, even when it
        # also carries a normally-actionable feedback label (a DEFER park can
        # keep fleet:needs-fix or fleet:semantic-conflict before the label
        # swap). fleet:gated wins unconditionally.
        empty = self._hash([])
        gated = self._hash([_pr(101, labels=["fleet:needs-fix", "fleet:gated"])])
        self.assertEqual(empty, gated)
        self.assertEqual(
            project_worker(_state([_pr(101, labels=["fleet:needs-fix", "fleet:gated"])])),
            [],
        )


class WorkerFeedbackLabelsSuppressedWhileDesignParked(unittest.TestCase):
    """A PR parked with fleet:design-blocked (or fleet:design-proposed) is
    not worker feedback work even when it still carries a fleet verdict
    tier — the reviewer path can stamp fleet:needs-fix and park in the same
    pass, and nothing else clears the tier. human:needs-fix / human:blocker
    outrank the park and keep dispatching."""

    def test_needs_fix_suppressed_while_design_blocked(self):
        self.assertEqual(
            worker_feedback_labels({"fleet:needs-fix", "fleet:design-blocked"}),
            frozenset(),
        )

    def test_needs_fix_suppressed_while_design_proposed(self):
        self.assertEqual(
            worker_feedback_labels({"fleet:needs-fix", "fleet:design-proposed"}),
            frozenset(),
        )

    def test_human_needs_fix_still_dispatches_while_design_blocked(self):
        self.assertEqual(
            worker_feedback_labels({"human:needs-fix", "fleet:design-blocked"}),
            frozenset({"human:needs-fix"}),
        )

    def test_needs_fix_alone_is_unaffected(self):
        self.assertEqual(
            worker_feedback_labels({"fleet:needs-fix"}),
            frozenset({"fleet:needs-fix"}),
        )


class NeedsHumanParkSkipsWorkerFeedback(unittest.TestCase):
    """A dispatch-breaker park suppresses fleet-owned feedback tiers.

    project_worker decides whether to wake a worker and slice_worker supplies
    its candidates. Both use worker_feedback_labels(), so these assertions
    keep a parked PR out of the immediate subsequent worker tick.
    """

    def _both(self, labels):
        state = _state([_pr(101, labels=labels)])
        projected = [item for item in project_worker(state)
                     if item["kind"] == "pr"]
        return projected, slice_worker(state)["feedback_prs"]

    def test_parked_fleet_tiers_are_absent_from_both_sites(self):
        for tier in ("fleet:needs-fix", "fleet:has-nits",
                     "fleet:design-unblocked"):
            with self.subTest(tier=tier):
                projected, sliced = self._both([tier, "fleet:needs-human"])
                self.assertEqual(projected, [])
                self.assertEqual(sliced, [])

    def test_park_does_not_suppress_human_needs_fix(self):
        projected, sliced = self._both([
            "human:needs-fix", "fleet:needs-human",
        ])
        self.assertEqual(len(projected), 1)
        self.assertEqual(projected[0]["labels"], ["human:needs-fix"])
        self.assertEqual(len(sliced), 1)


class WorkerFeedbackLabelsSuppressedWhileAwaitingInfra(unittest.TestCase):
    """A PR parked with fleet:awaiting-infra (an open blocker named in its
    own `Parked-until: #N` line) is not worker feedback work even when it
    still carries a fleet verdict tier — the reviewer path re-flags the
    unchanged head on every pass, and nothing else clears the tier until the
    blocker closes. human:needs-fix / human:blocker outrank the park and
    keep dispatching, mirroring the design-park carve-out above."""

    def test_needs_fix_suppressed_while_awaiting_infra(self):
        self.assertEqual(
            worker_feedback_labels({"fleet:needs-fix", "fleet:awaiting-infra"}),
            frozenset(),
        )

    def test_human_needs_fix_still_dispatches_while_awaiting_infra(self):
        self.assertEqual(
            worker_feedback_labels({"human:needs-fix", "fleet:awaiting-infra"}),
            frozenset({"human:needs-fix"}),
        )

    def test_review_skipped_true_for_awaiting_infra(self):
        self.assertTrue(_review_skipped({"fleet:awaiting-infra"}))


def _sc_pr(num, **kwargs):
    kwargs.setdefault("labels", ["fleet:semantic-conflict"])
    kwargs.setdefault("mergeable", "CONFLICTING")
    return _pr(num, **kwargs)


class SemanticConflictDispatch(unittest.TestCase):
    """A claimable fleet:semantic-conflict PR IS worker dispatch pressure:
    it enters project_worker (so its appearance/resolution flips the hash and
    wakes the lane) and slice_worker's semantic_conflict_prs[] (so the class
    election counts it as one opus item). Its only consumer, role-worker step
    1c, runs exclusively in opus+-class iterations — without a projection
    item, no opus iteration ever launches when the opus queue is dry or
    host-locked, and conflicted PRs starve behind sonnet no-ops. Only a live
    CONFLICTING PR counts: the stale-label shape (label on a MERGEABLE PR)
    stays structurally excluded via the cached mergeable field, preserving
    what a blanket label exclusion would guarantee."""

    def _items(self, prs):
        return [i for i in project_worker(_state(prs))
                if i["kind"] == "semantic_conflict"]

    def _slice(self, prs):
        return slice_worker(_state(prs))["semantic_conflict_prs"]

    def test_conflicting_pr_enters_projection_and_slice(self):
        prs = [_sc_pr(2417)]
        self.assertEqual(self._items(prs),
                         [{"kind": "semantic_conflict", "repo": "engine",
                           "pr": 2417}])
        slice_prs = self._slice(prs)
        self.assertEqual(len(slice_prs), 1)
        self.assertEqual(slice_prs[0]["number"], 2417)
        self.assertEqual(slice_prs[0]["repo"], "engine")

    def test_appearance_and_resolution_flip_hash(self):
        # Label lands (merger) -> wake; label cleared (worker resolved) ->
        # the item leaves. Both edges are real dispatch-relevant transitions.
        without = stable_hash(project_worker(_state([_pr(2417,
            mergeable="CONFLICTING")])))
        with_sc = stable_hash(project_worker(_state([_sc_pr(2417)])))
        self.assertNotEqual(without, with_sc)

    def test_stale_label_on_mergeable_pr_is_not_pressure(self):
        # The fail-then-succeed race leaves the label on a MERGEABLE PR.
        # No projection item, no slice entry — the dispatch side must stay
        # blind to it until fleet-rebase's cleanup sweep clears the label.
        prs = [_sc_pr(2417, mergeable="MERGEABLE")]
        self.assertEqual(self._items(prs), [])
        self.assertEqual(self._slice(prs), [])

    def test_unknown_mergeable_fails_closed(self):
        # GitHub still computing mergeability -> not (yet) claimable; the
        # next scout tick picks it up once CONFLICTING is confirmed.
        prs = [_sc_pr(2417, mergeable="UNKNOWN")]
        self.assertEqual(self._items(prs), [])
        self.assertEqual(self._slice(prs), [])

    def test_resolving_claim_covers_the_pr(self):
        # A worker mid-resolution holds fleet:resolving-<host>-<agent>; the
        # PR is covered, not claimable — no second opus dispatch for it.
        prs = [_sc_pr(2417, labels=["fleet:semantic-conflict",
                                    "fleet:resolving-mac-worker-1"])]
        self.assertEqual(self._items(prs), [])
        self.assertEqual(self._slice(prs), [])

    def test_step1c_exclusion_labels_drop_the_pr(self):
        # role-worker step 1c's own pickup filter: wip/human-held or not yet
        # rebaseable against master. Mirror it exactly so a dispatched opus
        # worker never wakes to a conflict it would refuse on sight.
        for label in ("fleet:wip", "human:wip", "human:needs-fix",
                      "human:blocker", "fleet:awaiting-base",
                      "fleet:fork-of-other-pr"):
            prs = [_sc_pr(2417, labels=["fleet:semantic-conflict", label])]
            self.assertEqual(self._items(prs), [], label)
            self.assertEqual(self._slice(prs), [], label)

    def test_design_park_suppresses_conflict_pressure(self):
        # A design park: the human/architect owns
        # the PR until fleet:design-unblocked re-arms it. Without this arm a
        # merger re-flag on a parked CONFLICTING PR elects a fresh opus
        # resolver every tick, which re-verifies the park and strips the
        # label again — no terminal state until the NEEDS-DESIGN is answered.
        for label in ("fleet:design-blocked", "fleet:design-proposed"):
            prs = [_sc_pr(2417, labels=["fleet:semantic-conflict", label])]
            self.assertEqual(self._items(prs), [], label)
            self.assertEqual(self._slice(prs), [], label)

    def test_gated_pr_stays_human_only(self):
        # fleet:gated wins unconditionally (loop-level exclusion shared with
        # the feedback path): the conflict sits in a file no agent can push.
        prs = [_sc_pr(2417, labels=["fleet:semantic-conflict", "fleet:gated"])]
        self.assertEqual(self._items(prs), [])
        self.assertEqual(self._slice(prs), [])

    def test_stacked_child_defers_to_conflicted_base(self):
        # Step 1c resolves the base first; the child is skipped until then,
        # and the base is the (single) item carrying the dispatch pressure.
        base = _sc_pr(2417, head="claude/base-feat")
        child = _sc_pr(2418, head="claude/child-feat", base="claude/base-feat")
        items = self._items([base, child])
        self.assertEqual([i["pr"] for i in items], [2417])
        self.assertEqual([p["number"] for p in self._slice([base, child])],
                         [2417])

    def _gated_child(self, base_labels=None, base_open=True):
        child = _sc_pr(2418, head="claude/child-feat", base="claude/base-feat",
                       labels=["fleet:semantic-conflict",
                               "fleet:awaiting-upstream-review"])
        prs = [child]
        if base_open:
            prs.insert(0, _pr(2417, head="claude/base-feat", labels=base_labels))
        return prs

    def test_upstream_review_gate_holds_while_upstream_unapproved(self):
        # The upstream's next amend would redo the resolution.
        prs = self._gated_child(base_labels=["fleet:needs-fix"])
        self.assertEqual(self._items(prs), [])
        self.assertEqual(self._slice(prs), [])

    def test_upstream_review_gate_is_stale_once_upstream_approved(self):
        # No reviewer admits a semantic-conflicted PR, so nothing lifts the
        # gate on a conflicted child; an approved upstream makes it stale.
        for label in ("fleet:approved", "human:approved"):
            prs = self._gated_child(base_labels=[label])
            self.assertEqual([i["pr"] for i in self._items(prs)], [2418], label)
            self.assertEqual([p["number"] for p in self._slice(prs)], [2418], label)

    def test_upstream_review_gate_is_stale_once_upstream_gone(self):
        # Upstream merged (no open PR owns the base branch).
        prs = self._gated_child(base_open=False)
        self.assertEqual([i["pr"] for i in self._items(prs)], [2418])

    def test_upstream_review_gate_on_master_based_pr_is_stale(self):
        prs = [_sc_pr(2418, labels=["fleet:semantic-conflict",
                                    "fleet:awaiting-upstream-review"])]
        self.assertEqual([i["pr"] for i in self._items(prs)], [2418])

    def test_stacked_child_with_clean_base_is_claimable(self):
        # A conflicted child whose base PR is NOT semantic-conflicted is
        # resolvable now — step 1c picks it up, so it counts.
        base = _pr(2417, head="claude/base-feat")
        child = _sc_pr(2418, head="claude/child-feat", base="claude/base-feat")
        self.assertEqual([i["pr"] for i in self._items([base, child])], [2418])

    def test_feedback_label_suppresses_conflict_pressure(self):
        # A conflicted PR that ALSO owes worker feedback/design-resume work
        # routes to the feedback lane ONLY — it must NOT also mint a
        # semantic_conflict item. The two lanes hold disjoint claim
        # namespaces (fleet:amending-* for the feedback fix vs
        # fleet:resolving-* for the rebase), so surfacing both lets a
        # (sonnet) nit-fix pane and an opus resolver pane force-push the same
        # head branch on one tick — a last-writer-wins race that silently
        # drops the conflict resolution or the feedback fix. Feedback comes
        # first (the PR's own stated priority); conflict pressure holds until
        # the feedback/design-resume label clears.
        for label in ("fleet:needs-fix", "fleet:has-nits",
                      "fleet:design-unblocked"):
            prs = [_sc_pr(2417, labels=["fleet:semantic-conflict", label])]
            # No semantic_conflict projection item or slice entry ...
            self.assertEqual(self._items(prs), [], label)
            self.assertEqual(self._slice(prs), [], label)
            # ... but the PR still surfaces in the feedback lane, so the fix
            # itself is not lost — only the parallel conflict dispatch is.
            kinds = sorted(i["kind"] for i in project_worker(_state(prs)))
            self.assertEqual(kinds, ["pr"], label)
            feedback = slice_worker(_state(prs))["feedback_prs"]
            self.assertEqual([p["number"] for p in feedback], [2417], label)


class ActiveClaimBarsConflictResolutionPickup(unittest.TestCase):
    """Live review or amend claims suppress conflict-resolution pickup.

    ReviewClaimBarsWorkerFeedbackPickup below closes the
    fleet:reviewing-* -> fleet:amending-* direction. The conflict-resolution
    lane needs its own bar: fleet:reviewing-* and fleet:resolving-* are
    DISJOINT claim namespaces, so _semantic_conflict_claimable's own
    fleet:resolving- test (and _acquire_label_on's lex-min tie-break, which
    filters to labels startswith its own prefix) is structurally blind to a
    live review claim.
    role-worker step 1c then rebases and force-pushes, and
    --force-with-lease protects the branch, not the reviewer's work.

    The reachable order is why fleet:semantic-conflict living in
    REVIEW_SKIP_LABELS does not cover this: the review starts on a MERGEABLE,
    unlabeled PR (nothing bars pickup), and only then does the merger's
    mechanical rebase fail and stamp the conflict. REVIEW_SKIP_LABELS bars
    STARTING a review; it says nothing about one already in flight.

    Every case asserts BOTH emit sites — project_worker (the trigger) and
    slice_worker's semantic_conflict_prs[] (the payload the class election
    and FLEET-CACHE.md consumers read).
    """

    def _items(self, prs):
        return [i for i in project_worker(_state(prs))
                if i["kind"] == "semantic_conflict"]

    def _slice(self, prs):
        return slice_worker(_state(prs))["semantic_conflict_prs"]

    def test_active_claim_suppresses_conflict_pressure_at_both_sites(self):
        # The held/free delta proves each claim prefix contributes the
        # suppression rather than relying on another exclusion.
        free = [_sc_pr(2417)]

        for claim_label in ("fleet:reviewing-mac-pool-9",
                            "fleet:amending-mac-pool-9"):
            with self.subTest(claim_label=claim_label):
                held = [_sc_pr(2417, labels=["fleet:semantic-conflict",
                                             claim_label])]
                self.assertEqual(self._items(held), [])
                self.assertEqual(self._slice(held), [])
        self.assertEqual(len(self._items(free)), 1)
        self.assertEqual(len(self._slice(free)), 1)

    def test_cross_host_review_claim_suppresses_too(self):
        # The reviewer may be on another machine; the predicate keys on the
        # prefix, not on whether this host could have minted the label.
        held = [_sc_pr(2417, labels=["fleet:semantic-conflict",
                                     "fleet:reviewing-linux-pool-2"])]
        self.assertEqual(self._items(held), [])
        self.assertEqual(self._slice(held), [])

    def test_projection_is_agent_blind_by_design(self):
        # Deliberate asymmetry with the claim-side gate, pinned so nobody
        # "fixes" it: check_no_foreign_review_claim carves out the SAME agent
        # (a pane that reviewed and then resolved itself is not a cross-lane
        # race), but a projection item is a fleet-wide dispatch signal with no
        # agent to compare against — the dispatcher picks the pane later. So
        # the projection suppresses on any fleet:reviewing-*, and the
        # legitimate same-agent case is served by the claim-side pass-through
        # (a pane already holding the PR in context claims directly; it does
        # not need dispatch pressure to be minted for it).
        held = [_sc_pr(2417, labels=["fleet:semantic-conflict",
                                     "fleet:reviewing-mac-pool-1"])]
        self.assertEqual(self._items(held), [])
        self.assertEqual(self._slice(held), [])

    def test_clearing_the_review_claim_re_enters_the_pr_at_both_sites(self):
        # Suppression that never lifts would strand a conflicted PR, so this
        # is the load-bearing assertion — not the suppression itself.
        # Production clears fleet:reviewing-* two ways: the reviewer's own
        # review-release / verdict swap, and `fleet-claim cleanup --gh`'s
        # orphan fast path for a dead reviewer (proved by
        # tests/test_fleet_claim_prlabel_orphan_sweep.sh, fixture PR 902).
        # Keep the two suites cited together; this one alone only shows the
        # projection reacts to a label clearing, never that anything in
        # production clears it.
        held = _sc_pr(2417, labels=["fleet:semantic-conflict",
                                    "fleet:reviewing-mac-pool-9"])
        cleared = _sc_pr(2417)

        self.assertEqual(self._items([held]), [])
        self.assertEqual(len(self._items([cleared])), 1)
        self.assertEqual(len(self._slice([cleared])), 1)
        self.assertNotEqual(stable_hash(project_worker(_state([held]))),
                            stable_hash(project_worker(_state([cleared]))))

    def test_review_claim_does_not_suppress_a_clean_conflicted_sibling(self):
        # Guards against over-suppression: the exclusion is per-PR, so a
        # second conflicted PR with no review claim still carries pressure.
        held = _sc_pr(2417, labels=["fleet:semantic-conflict",
                                    "fleet:reviewing-mac-pool-9"],
                      head="claude/held-feat")
        clean = _sc_pr(2418, head="claude/clean-feat")
        self.assertEqual([i["pr"] for i in self._items([held, clean])], [2418])
        self.assertEqual([p["number"] for p in self._slice([held, clean])],
                         [2418])


class SliceWorkerSkipLabelsDropPR(unittest.TestCase):
    """slice_worker is the dispatch slice a woken worker reads (distinct from
    project_worker, the hash-input that decides *whether* to wake). It must
    mirror project_worker's human:wip / fleet:gated exclusions so a woken
    worker never even surfaces a gated, human-only PR as a candidate."""

    def _feedback(self, prs):
        return slice_worker(_state(prs))["feedback_prs"]

    def test_human_wip_drops_pr(self):
        self.assertEqual(
            self._feedback([_pr(101, labels=["fleet:needs-fix", "human:wip"])]),
            [],
        )

    def test_fleet_gated_drops_pr(self):
        # Mirror of WorkerSkipLabelsDropPR.test_fleet_gated_drops_pr for the
        # slice: a gated PR carrying an otherwise-actionable feedback label
        # (fleet:gated alongside fleet:needs-fix) must not reach the woken
        # worker's candidate list. fleet:gated wins unconditionally.
        self.assertEqual(
            self._feedback([_pr(101, labels=["fleet:needs-fix", "fleet:gated"])]),
            [],
        )

    def test_plain_feedback_pr_still_surfaces(self):
        # A non-gated feedback PR must still reach the worker.
        result = self._feedback([_pr(101, labels=["fleet:needs-fix"])])
        self.assertEqual(len(result), 1)
        self.assertEqual(result[0]["number"], 101)


class SliceWorkerFeedbackPrHostPinLinkage(unittest.TestCase):
    """A feedback PR inherits its backing issue's `**Host:**` pin however the
    PR links the issue: a closing keyword, a `Refs #N` line (the acceptance
    downgrade of `Closes`), or a `claude/<N>-…` branch with no body mention.
    The dispatcher's host gate reads the slice's `needs_host` stamp."""

    def _needs_host(self, *, closes=(), refs=(), head="claude/feat"):
        pr = dict(_pr(3768, labels=["fleet:needs-fix"], head=head),
                  closes_issues=list(closes), closes_cross_repo=[],
                  refs_issues=list(refs))
        tasks = {"open": [], "done": [],
                 "in_progress": [{"issue": "#3757", "model": "opus",
                                  "needs_host": "mac"}]}
        [record] = slice_worker(_state([pr], tasks=tasks))["feedback_prs"]
        return record.get("needs_host")

    def test_closes_link_inherits_the_pin(self):
        self.assertEqual(self._needs_host(closes=[3757]), "mac")

    def test_refs_only_link_inherits_the_pin(self):
        self.assertEqual(self._needs_host(refs=[3757]), "mac")

    def test_branch_only_link_inherits_the_pin(self):
        self.assertEqual(self._needs_host(head="claude/3757-metal-recapture"),
                         "mac")

    def test_needs_plan_backing_issue_inherits_the_pin(self):
        pr = dict(_pr(4018, labels=["fleet:needs-fix"]),
                  closes_issues=[4010], closes_cross_repo=[], refs_issues=[])
        state = _state(
            [pr], needs_plan=[{"number": 4010, "body": "**Host:** windows"}]
        )
        resolve_needs_plan_blocked_by(state)
        [record] = slice_worker(state)["feedback_prs"]
        self.assertEqual(record.get("needs_host"), "windows")

    def test_unlinked_pr_stays_ungated(self):
        self.assertIsNone(self._needs_host(refs=[3758],
                                           head="claude/37570-other"))

    def test_explicit_linux_pr_pin_applies_to_generic_gl_feedback(self):
        pr = _pr(5347, labels=["fleet:needs-fix", "fleet:needs-gl-host"])
        pr["host_field_keys"] = _mod._host_field_keys("**Host:** linux\n")
        projected = project_worker(_state([pr]))
        [record] = slice_worker(_state([pr]))["feedback_prs"]
        self.assertEqual(len(projected), 1)
        self.assertEqual(record["needs_host"], "linux")

    def test_explicit_pr_pin_takes_precedence_over_backing_issue(self):
        pr = dict(_pr(5347, labels=["fleet:needs-fix", "fleet:needs-gl-host"]),
                  closes_issues=[3757], closes_cross_repo=[], refs_issues=[])
        pr["host_field_keys"] = _mod._host_field_keys("**Host:** linux\n")
        tasks = {"open": [], "done": [], "in_progress": [
            {"issue": "#3757", "model": "opus", "needs_host": "windows"}]}
        [record] = slice_worker(_state([pr], tasks=tasks))["feedback_prs"]
        self.assertEqual(record["needs_host"], "linux")

    def test_explicit_pr_pin_is_ignored_after_gl_label_clears(self):
        pr = _pr(5347, labels=["fleet:needs-fix"])
        pr["host_field_keys"] = ["linux"]
        [record] = slice_worker(_state([pr]))["feedback_prs"]
        self.assertNotIn("needs_host", record)

    def test_linux_prose_does_not_override_backing_issue_pin(self):
        pr = dict(_pr(5347, labels=["fleet:needs-fix", "fleet:needs-gl-host"]),
                  closes_issues=[3757], closes_cross_repo=[], refs_issues=[])
        tasks = {"open": [], "done": [], "in_progress": [
            {"issue": "#3757", "model": "opus", "needs_host": "windows"}]}
        [record] = slice_worker(_state([pr], tasks=tasks))["feedback_prs"]
        self.assertEqual(record["needs_host"], "windows")

    def test_active_amending_owner_suppresses_host_pinned_feedback(self):
        pr = _pr(5347, labels=["fleet:needs-fix", "fleet:needs-gl-host",
                               "fleet:claim-windows-pool-2"])
        pr["host_field_keys"] = ["linux"]
        self.assertEqual(project_worker(_state([pr])), [])
        self.assertEqual(slice_worker(_state([pr]))["feedback_prs"], [])


class SliceWorkerSkipsGatedNeedsPlan(unittest.TestCase):
    """slice_worker drops human-gated needs-plan issues so the dispatcher's
    class resolver doesn't count them as plannable and spin a no-op worker
    (the needs-plan/no-plan limbo behind an idle 'worker found no work' fleet).
    A merely fleet:blocked needs-plan issue is still plannable and stays."""

    def _np(self, needs_plan):
        return [i["number"] for i in
                slice_worker(_state([], needs_plan=needs_plan))["needs_plan"]]

    def test_human_no_plan_dropped(self):
        self.assertEqual(
            self._np([{"number": 222,
                       "labels": ["fleet:needs-plan", "human:no-plan"]}]),
            [],
        )

    def test_human_owned_and_wip_dropped(self):
        self.assertEqual(
            self._np([
                {"number": 301, "labels": ["fleet:needs-plan", "human:owned"]},
                {"number": 302, "labels": ["fleet:needs-plan", "human:wip"]},
            ]),
            [],
        )

    def test_needs_human_park_dropped_but_siblings_survive(self):
        # The planner's park for an issue no later planner can make progress
        # on. It KEEPS fleet:needs-plan (still true), so only this gate takes
        # it out of rotation — and the sibling proves the gate is per-issue,
        # not a whole-repo drop.
        self.assertEqual(
            self._np([
                {"number": 94, "labels": ["fleet:needs-plan",
                                          "fleet:needs-human"]},
                {"number": 222, "labels": ["fleet:needs-plan"]},
            ]),
            [222],
        )

    def test_plain_needs_plan_surfaces(self):
        # A genuinely plannable issue must still reach the worker.
        self.assertEqual(
            self._np([{"number": 222, "labels": ["fleet:needs-plan"]}]),
            [222],
        )

    def test_blocked_needs_plan_still_plannable(self):
        # fleet:blocked is NOT a human gate — planning is independent of the
        # blocker, so a blocked needs-plan issue stays in the slice.
        self.assertEqual(
            self._np([{"number": 222,
                       "labels": ["fleet:needs-plan", "fleet:blocked"]}]),
            [222],
        )

    def test_mixed_set_keeps_only_plannable(self):
        self.assertEqual(
            self._np([
                {"number": 401, "labels": ["fleet:needs-plan", "human:no-plan"]},
                {"number": 402, "labels": ["fleet:needs-plan"]},
                {"number": 403, "labels": ["fleet:needs-plan", "human:owned"]},
            ]),
            [402],
        )


class ProjectWorkerSkipsGatedNeedsPlan(unittest.TestCase):
    """project_worker is the hash-input that decides *whether* to wake the
    dispatcher (distinct from slice_worker, the slice a woken worker reads).
    It must mirror slice_worker's human-gate skip: a needs-plan issue
    carrying human:no-plan / owned / wip must NOT flip the projection hash,
    or the late-opt-out window (human:no-plan added onto a still-needs-plan
    issue, before ingest strips the stale label) edge-triggers a phantom
    worker dispatch that slice_worker then filters to a no-op. Filtering the
    issue out of the SLICE alone stops the woken worker from claiming it but
    not the wake itself, since the dispatcher diffs this projection, not the
    slice."""

    def _np(self, needs_plan):
        items = project_worker(_state([], needs_plan=needs_plan))
        return sorted(i["issue"] for i in items if i.get("kind") == "needs_plan")

    def test_human_no_plan_does_not_surface(self):
        self.assertEqual(
            self._np([{"number": 222,
                       "labels": ["fleet:needs-plan", "human:no-plan"]}]),
            [],
        )

    def test_human_owned_and_wip_do_not_surface(self):
        self.assertEqual(
            self._np([
                {"number": 301, "labels": ["fleet:needs-plan", "human:owned"]},
                {"number": 302, "labels": ["fleet:needs-plan", "human:wip"]},
            ]),
            [],
        )

    def test_needs_human_park_does_not_surface(self):
        # The wake half: filtering the SLICE alone would stop a woken worker
        # from *planning* a parked issue, but the dispatcher diffs THIS
        # projection to decide whether to wake at all — a park that still
        # flips the hash would re-fire the pane every tick.
        self.assertEqual(
            self._np([{"number": 94, "labels": ["fleet:needs-plan",
                                                "fleet:needs-human"]}]),
            [],
        )

    def test_plain_needs_plan_still_surfaces(self):
        self.assertEqual(
            self._np([{"number": 222, "labels": ["fleet:needs-plan"]}]),
            [222],
        )

    def test_blocked_needs_plan_still_surfaces(self):
        # fleet:blocked is NOT a human gate — planning is independent of the
        # blocker, so a blocked needs-plan issue still wakes the worker.
        self.assertEqual(
            self._np([{"number": 222,
                       "labels": ["fleet:needs-plan", "fleet:blocked"]}]),
            [222],
        )

    def test_gated_needs_plan_does_not_flip_hash(self):
        # The dispatch consequence: a gated needs-plan issue appearing must
        # leave the projection hash unchanged (no phantom wake), while a plain
        # one flips it (existing test_needs_plan_issue_appears_flips_hash).
        empty = stable_hash(project_worker(_state([])))
        gated = stable_hash(project_worker(_state([], needs_plan=[
            {"number": 222, "labels": ["fleet:needs-plan", "human:no-plan"]}])))
        self.assertEqual(empty, gated)

    def test_mixed_set_keeps_only_plannable(self):
        self.assertEqual(
            self._np([
                {"number": 401, "labels": ["fleet:needs-plan", "human:no-plan"]},
                {"number": 402, "labels": ["fleet:needs-plan"]},
                {"number": 403, "labels": ["fleet:needs-plan", "human:owned"]},
            ]),
            [402],
        )


class OpusReviewerStableAcrossIrrelevantLabels(unittest.TestCase):
    """Opus-reviewer keys on fleet:needs-opus-recheck (flag_labels).
    Other labels are either gating (REVIEW_SKIP_LABELS, removed from the
    projection entirely) or irrelevant — neither should re-flip the hash
    while the PR's flag_labels subset is unchanged."""

    def _hash(self, prs):
        return stable_hash(project_opus_reviewer(_state(prs)))

    def test_changes_made_does_not_flip_hash(self):
        before = self._hash([_pr(101, labels=["fleet:needs-opus-recheck"])])
        after = self._hash([_pr(101, labels=[
            "fleet:needs-opus-recheck", "fleet:changes-made",
        ])])
        self.assertEqual(before, after)

    def test_authored_on_macos_does_not_flip_hash(self):
        before = self._hash([_pr(101, labels=["fleet:needs-opus-recheck"])])
        after = self._hash([_pr(101, labels=[
            "fleet:needs-opus-recheck", "fleet:authored-on-macos",
        ])])
        self.assertEqual(before, after)


class OpusReviewerActionableTransitionsFlipHash(unittest.TestCase):

    def _hash(self, prs):
        return stable_hash(project_opus_reviewer(_state(prs)))

    def test_skip_label_added_flips_hash(self):
        # PR drops from the projection (REVIEW_SKIP_LABELS).
        before = self._hash([_pr(101, labels=["fleet:needs-opus-recheck"])])
        after = self._hash([_pr(101, labels=[
            "fleet:needs-opus-recheck", "fleet:merger-cooldown",
        ])])
        self.assertNotEqual(before, after)


class AmendingClaimBarsReviewerPickup(unittest.TestCase):
    """A worker amending a fleet:needs-fix PR holds a host-suffixed
    fleet:amending-<host>-<agent> claim for the whole fix. Reviewers must
    not review a diff mid-amend; the claim is a REVIEW_SKIP_PREFIXES match —
    fleet:needs-fix is not a skip label, and fleet:changes-made goes on before
    the release, so nothing else keeps a reviewer poll off mid-rewrite."""

    def _sonnet(self, prs):
        return project_sonnet_reviewer(_state(prs))

    def test_amending_drops_pr_from_sonnet_reviewer(self):
        # needs-fix cleared, amend claim held -> not reviewable.
        held = self._sonnet([_pr(101, labels=["fleet:amending-mac-sonnet-fleet-1"])])
        self.assertEqual(held, [])

    def test_release_then_changes_made_re_enters_sonnet_reviewer(self):
        # amend claim released, fleet:changes-made added -> recheck fires.
        before = stable_hash(self._sonnet([
            _pr(101, labels=["fleet:amending-mac-sonnet-fleet-1"])]))
        after = stable_hash(self._sonnet([
            _pr(101, labels=["fleet:changes-made"])]))
        self.assertNotEqual(before, after)
        self.assertEqual(len(self._sonnet([
            _pr(101, labels=["fleet:changes-made"])])), 1)


class AmendingClaimBarsWorkerFeedbackPickup(unittest.TestCase):
    """The verdict tier stays on for the whole amend, so the claim label is
    what keeps a second pane, or another host, from being offered the PR. It
    bars the human tiers too, unlike the reviewing and resolving claims."""

    def _both(self, labels):
        state = _state([_pr(101, labels=labels)])
        return ([i for i in project_worker(state) if i["kind"] == "pr"],
                slice_worker(state)["feedback_prs"])

    def test_claimed_pr_is_offered_at_neither_site_until_release(self):
        for tier in ("fleet:needs-fix", "fleet:has-nits", "fleet:design-unblocked",
                     "human:needs-fix", "human:blocker"):
            for claim in ("fleet:amending-mac-pool-2", "fleet:amending-linux-pool-2"):
                with self.subTest(tier=tier, claim=claim):
                    self.assertEqual(self._both([tier, claim]), ([], []))
            with self.subTest(tier=tier, claim=None):
                projected, sliced = self._both([tier])
                self.assertEqual([i["labels"] for i in projected], [[tier]])
                self.assertEqual(len(sliced), 1)


class ReviewClaimBarsWorkerFeedbackPickup(unittest.TestCase):
    """The mirror image of AmendingClaimBarsReviewerPickup: fleet:amending-*
    and fleet:reviewing-* are DISJOINT claim namespaces, so they provide no
    mutual exclusion between the two lanes. The reviewer side is guarded
    (REVIEW_SKIP_PREFIXES); the worker side must be guarded too, or whichever
    lane claims second wins the right to invalidate the other's work.
    --force-with-lease protects the branch, not the reviewer's work: the
    reviewer reads head X, the worker force-pushes Y, and the verdict lands
    on a diff nobody read.

    fleet:needs-opus-recheck is the second, independent term: has-nits
    stamped ALONGSIDE it is not a verdict (the sonnet reviewer sets none in
    that case), so the pending opus pass owns the PR.

    Every case asserts BOTH emit sites. A projection-only guard would leave
    slice_worker's feedback_prs[] unfiltered, and that payload drives the
    class election, the terminally-unclaimable quiet check, and fleet-up's
    bootstrap trigger — FLEET-CACHE.md points roles at the slice.
    """

    def _proj_prs(self, prs):
        return [i for i in project_worker(_state(prs)) if i["kind"] == "pr"]

    def _slice_prs(self, prs):
        return slice_worker(_state(prs))["feedback_prs"]

    def _both(self, prs):
        return self._proj_prs(prs), self._slice_prs(prs)

    # --- 1. live review claim suppresses the fleet verdict tiers ---------

    def test_reviewing_claim_drops_has_nits_pr_at_both_sites(self):
        # The two-run delta IS the assertion: comparing held against free
        # proves the review claim contributes real suppression, not just
        # that the held case happens to render empty.
        held_proj, held_slice = self._both([
            _pr(101, labels=["fleet:has-nits", "fleet:reviewing-mac-pool-9"])])
        free_proj, free_slice = self._both([
            _pr(101, labels=["fleet:has-nits"])])

        self.assertEqual(held_proj, [], "review claim must suppress the projection item")
        self.assertEqual(held_slice, [], "review claim must suppress the slice payload")
        self.assertEqual(len(free_proj), 1)
        self.assertEqual(len(free_slice), 1)

    def test_reviewing_claim_drops_needs_fix_pr_at_both_sites(self):
        held_proj, held_slice = self._both([
            _pr(101, labels=["fleet:needs-fix", "fleet:reviewing-mac-pool-5"])])
        self.assertEqual(held_proj, [])
        self.assertEqual(held_slice, [])

    def test_reviewing_claim_drops_design_unblocked_pr_at_both_sites(self):
        # design-unblocked is a fleet-owned tier too (DESIGN_RESUME_LABELS is
        # folded into _WORKER_SUPPRESSIBLE_LABELS), so a resume must not
        # force-push out from under a live review either.
        held_proj, held_slice = self._both([
            _pr(101, labels=["fleet:design-unblocked", "fleet:reviewing-mac-pool-5"])])
        self.assertEqual(held_proj, [])
        self.assertEqual(held_slice, [])

    def test_resolving_claim_drops_fleet_tiers_and_keeps_human_tier(self):
        # Mirror of the reviewing skip: a live conflict resolution
        # force-pushes the head too, so the fleet tiers wait for the
        # resolver's release the same way they wait for a reviewer; the human
        # tiers still outrank it (amending-claim refuses claim-side until the
        # resolver releases).
        for tier in ("fleet:has-nits", "fleet:needs-fix",
                     "fleet:design-unblocked"):
            with self.subTest(tier=tier):
                held_proj, held_slice = self._both([
                    _pr(101, labels=[tier, "fleet:resolving-mac-pool-3"])])
                self.assertEqual(held_proj, [])
                self.assertEqual(held_slice, [])
        proj, sliced = self._both([_pr(101, labels=[
            "human:needs-fix", "fleet:has-nits", "fleet:resolving-mac-pool-3",
        ])])
        self.assertEqual(len(proj), 1)
        self.assertEqual(proj[0]["labels"], ["human:needs-fix"])
        self.assertEqual(len(sliced), 1)

    # --- 2. needs-opus-recheck is not a verdict --------------------------

    def test_needs_opus_recheck_drops_has_nits_pr_at_both_sites(self):
        held_proj, held_slice = self._both([
            _pr(101, labels=["fleet:has-nits", "fleet:needs-opus-recheck"])])
        free_proj, free_slice = self._both([
            _pr(101, labels=["fleet:has-nits"])])

        self.assertEqual(held_proj, [])
        self.assertEqual(held_slice, [])
        self.assertEqual(len(free_proj), 1)
        self.assertEqual(len(free_slice), 1)

    def test_needs_opus_recheck_pr_still_reaches_the_opus_reviewer(self):
        # The suppression ROUTES the PR, it does not park it: the lane that
        # can actually finish the escalation still sees it. This is what
        # makes the skip safe without any TTL/liveness logic.
        flagged = project_opus_reviewer(_state([
            _pr(101, labels=["fleet:has-nits", "fleet:needs-opus-recheck"])]))
        self.assertEqual(len(flagged), 1)

    # --- 3. the human tiers are never suppressed ------------------------

    def test_human_needs_fix_still_emitted_under_review_claim(self):
        # Pins the deliberate carve-out: human feedback outranks an in-flight
        # fleet review (FLEET-FEEDBACK-HANDLING.md priority order). Widening
        # the drop to all of _WORKER_RELEVANT_LABELS is the easy wrong turn
        # and would park human feedback behind a reviewer's claim.
        proj, sliced = self._both([
            _pr(101, labels=["human:needs-fix", "fleet:reviewing-mac-pool-9"])])
        self.assertEqual(len(proj), 1)
        self.assertEqual(proj[0]["labels"], ["human:needs-fix"])
        self.assertEqual(len(sliced), 1)

    def test_human_blocker_still_emitted_under_needs_opus_recheck(self):
        proj, sliced = self._both([
            _pr(101, labels=["human:blocker", "fleet:needs-opus-recheck"])])
        self.assertEqual(len(proj), 1)
        self.assertEqual(proj[0]["labels"], ["human:blocker"])
        self.assertEqual(len(sliced), 1)

    def test_mixed_tiers_under_review_claim_emit_only_the_human_tier(self):
        # The emitted labels list is the dispatch's tier hint, so a PR
        # carrying both must advertise only the tier that is actionable now.
        proj, sliced = self._both([_pr(101, labels=[
            "human:needs-fix", "fleet:has-nits", "fleet:reviewing-mac-pool-9",
        ])])
        self.assertEqual(len(proj), 1)
        self.assertEqual(proj[0]["labels"], ["human:needs-fix"])
        self.assertEqual(len(sliced), 1)

    # --- 4. the skip is not a new churn source --------------------------

    def test_review_claim_does_not_flip_hash_for_a_human_only_pr(self):
        # The invariant this whole file exists for: a label the decision
        # logic does not key on (here: for a PR whose decision it cannot
        # change) must not re-fire the lane.
        before = project_worker(_state([_pr(101, labels=["human:needs-fix"])]))
        after = project_worker(_state([_pr(101, labels=[
            "human:needs-fix", "fleet:reviewing-mac-pool-9"])]))
        self.assertEqual(before, after)
        self.assertEqual(stable_hash(before), stable_hash(after))

    # --- 5. release-valve linkage ---------------------------------------

    def test_clearing_the_review_claim_re_enters_the_pr_at_both_sites(self):
        # Suppression that never lifts would strand a feedback PR, so this is
        # the load-bearing assertion — not the suppression itself. Production
        # clears the label two ways: the reviewer's own review-release /
        # verdict swap, and `fleet-claim cleanup --gh`'s orphan fast path for
        # a dead reviewer. That second half is proved by
        # tests/test_fleet_claim_prlabel_orphan_sweep.sh (fixture PR 902:
        # same-host label, no liveness marker -> swept). Keep the two suites
        # cited together; this one alone only shows the projection reacts to
        # a label clearing, never that anything in production clears it.
        held = _pr(101, labels=["fleet:has-nits", "fleet:reviewing-mac-pool-9"])
        cleared = _pr(101, labels=["fleet:has-nits"])

        self.assertEqual(self._proj_prs([held]), [])
        self.assertEqual(self._slice_prs([held]), [])
        self.assertEqual(len(self._proj_prs([cleared])), 1)
        self.assertEqual(len(self._slice_prs([cleared])), 1)
        self.assertNotEqual(stable_hash(project_worker(_state([held]))),
                            stable_hash(project_worker(_state([cleared]))))

    # --- the wrong turn: the conflict lane must NOT open ------------------

    def test_suppressed_feedback_tier_does_not_open_the_conflict_lane(self):
        # _semantic_conflict_claimable deliberately tests the RAW
        # _WORKER_RELEVANT_LABELS, not worker_feedback_labels(). Routing it
        # through the helper "for consistency" would let a suppression signal
        # hand the PR to the conflict lane instead — and the resolver
        # force-pushes too, so that is the identical hazard one lane over.
        #
        # The suppressor here is fleet:needs-opus-recheck, NOT a
        # fleet:reviewing-* label. The conflict lane has its own
        # reviewing-prefix exclusion, so a reviewing-labelled fixture would
        # return [] via that term whether or not the consolidation happened
        # — i.e. it would pass under the wrong turn, proving nothing.
        # needs-opus-recheck is the term worker_feedback_labels() still
        # strips that the conflict lane does not test, so it is the one
        # remaining input that discriminates the two implementations.
        prs = [_sc_pr(101, labels=[
            "fleet:semantic-conflict", "fleet:has-nits",
            "fleet:needs-opus-recheck",
        ])]
        self.assertEqual(
            [i for i in project_worker(_state(prs))
             if i["kind"] == "semantic_conflict"],
            [],
        )
        self.assertEqual(slice_worker(_state(prs))["semantic_conflict_prs"], [])

    def test_review_claim_also_bars_the_conflict_lane(self):
        # Both must hold: this test pins the exclusion itself, while
        # test_suppressed_feedback_tier_does_not_open_the_conflict_lane pins
        # that the term doing it must stay the independent
        # fleet:needs-opus-recheck one, not a consolidated helper call.
        prs = [_sc_pr(101, labels=[
            "fleet:semantic-conflict", "fleet:reviewing-mac-pool-9",
        ])]
        self.assertEqual(
            [i for i in project_worker(_state(prs))
             if i["kind"] == "semantic_conflict"],
            [],
        )
        self.assertEqual(slice_worker(_state(prs))["semantic_conflict_prs"], [])


class HumanDeferredDropsFromReviewers(unittest.TestCase):
    """fleet:human-deferred and fleet:needs-human PRs must not surface in
    reviewer projections.

    Without fleet:human-deferred in REVIEW_SKIP_LABELS, a no-verdict deferred
    PR re-enters the sonnet-reviewer pool, gets re-flagged fleet:needs-fix,
    and the worker re-escalates back to fleet:human-deferred indefinitely.
    """

    def _sonnet(self, prs):
        return project_sonnet_reviewer(_state(prs))

    def _opus(self, prs):
        return project_opus_reviewer(_state(prs))

    def test_human_deferred_drops_from_sonnet_reviewer(self):
        result = self._sonnet([_pr(101, labels=["fleet:human-deferred"])])
        self.assertEqual(result, [])

    def test_human_deferred_drops_from_opus_reviewer(self):
        result = self._opus([_pr(101, labels=[
            "fleet:needs-fix", "fleet:human-deferred",
        ])])
        self.assertEqual(result, [])

    def test_needs_human_drops_from_sonnet_reviewer(self):
        result = self._sonnet([_pr(101, labels=["fleet:needs-human"])])
        self.assertEqual(result, [])

    def test_needs_human_drops_from_opus_reviewer(self):
        result = self._opus([_pr(101, labels=[
            "fleet:needs-fix", "fleet:needs-human",
        ])])
        self.assertEqual(result, [])

    def test_gated_drops_from_sonnet_reviewer(self):
        result = self._sonnet([_pr(101, labels=["fleet:gated"])])
        self.assertEqual(result, [])

    def test_gated_drops_from_opus_reviewer(self):
        # Even with a reviewer-relevant flag label, a gated PR is human-only.
        result = self._opus([_pr(101, labels=[
            "fleet:has-nits", "fleet:gated",
        ])])
        self.assertEqual(result, [])

    def test_plain_pr_without_defer_still_reviewed(self):
        # PRs without a skip label still surface normally.
        result = self._sonnet([_pr(101, labels=["fleet:changes-made"])])
        self.assertEqual(len(result), 1)


class PlanReviewExcludedFromTasksOpen(unittest.TestCase):
    """fetch_task_queue must skip fleet:plan-review issues so they don't
    appear in tasks.open[] as pickable by autonomous workers.

    A plan-review task has its plan posted and awaits human/architect
    approval — it must not trigger an autonomous dispatch that immediately
    no-ops because the issue isn't claimable.
    """

    def _fetch(self, issues_list):
        payload = json.dumps(issues_list)
        # Patch the REST seam (conditional_get), not run_capture: fetch_task_queue
        # reaches issues through _rest_list -> conditional_get, and a mock miss
        # must not reach the live API or the shared ~/.fleet ETag cache the
        # scout uses.
        with patch.object(_mod, "conditional_get", return_value=(True, payload)):
            return _mod.fetch_task_queue("jakildev/IrredenEngine")

    def _issue(self, number, extra_labels=()):
        return {
            "number": number,
            "title": f"task #{number}",
            "labels": [
                {"name": "fleet:queued"},
                {"name": "fleet:sonnet"},
                {"name": "human:approved"},
            ] + [{"name": label} for label in extra_labels],
            "body": "**Model:** sonnet\n",
        }

    def test_plan_review_task_not_in_open(self):
        result = self._fetch([self._issue(42, extra_labels=["fleet:plan-review"])])
        self.assertEqual(result["open"], [],
                         "fleet:plan-review task must not enter tasks.open[]")
        self.assertEqual(result["in_progress"], [])

    def test_needs_human_task_still_excluded(self):
        # The existing fleet:needs-human skip must still work.
        result = self._fetch([self._issue(99, extra_labels=["fleet:needs-human"])])
        self.assertEqual(result["open"], [])

    def test_normal_task_still_enters_open(self):
        # An ordinary sonnet task with no skip labels still projects.
        result = self._fetch([self._issue(55)])
        self.assertEqual(len(result["open"]), 1)
        self.assertEqual(result["open"][0]["id"], "#55")


class NeedsGlHostAnnotation(unittest.TestCase):
    """fetch_task_queue stamps each task with needs_gl_host so the
    dispatcher's claimability filter (fleet_task_class.py) can skip GL-only
    tasks on a Metal-only host. The flag flows into the worker slice via
    dict(task) and into state.json tasks.open[]."""

    def _fetch(self, issues_list):
        payload = json.dumps(issues_list)
        # Patch the REST seam (conditional_get), not run_capture: fetch_task_queue
        # reaches issues through _rest_list -> conditional_get, and a mock miss
        # must not reach the live API or the shared ~/.fleet ETag cache the
        # scout uses.
        with patch.object(_mod, "conditional_get", return_value=(True, payload)):
            return _mod.fetch_task_queue("jakildev/IrredenEngine")

    def _issue(self, number, extra_labels=()):
        return {
            "number": number,
            "title": f"task #{number}",
            "labels": [
                {"name": "fleet:queued"},
                {"name": "fleet:opus"},
                {"name": "human:approved"},
            ] + [{"name": label} for label in extra_labels],
            "body": "**Model:** opus\n",
        }

    def test_needs_gl_host_true_when_labeled(self):
        result = self._fetch([self._issue(1937, extra_labels=["fleet:needs-gl-host"])])
        self.assertEqual(len(result["open"]), 1)
        self.assertTrue(result["open"][0]["needs_gl_host"])

    def test_needs_gl_host_false_when_absent(self):
        result = self._fetch([self._issue(1998)])
        self.assertEqual(len(result["open"]), 1)
        self.assertFalse(result["open"][0]["needs_gl_host"])

    def test_backend_symmetric_true_when_labeled(self):
        # The discriminator rides the same task record, so
        # `_host_incompatible` can narrow the needs_gl_host gate without a
        # second fetch.
        result = self._fetch([self._issue(
            2816, extra_labels=["fleet:needs-gl-host",
                                "fleet:backend-symmetric"])])
        self.assertEqual(len(result["open"]), 1)
        self.assertTrue(result["open"][0]["needs_gl_host"])
        self.assertTrue(result["open"][0]["backend_symmetric"])

    def test_backend_symmetric_false_when_absent(self):
        # The field must be present-and-False rather than missing: the
        # dispatch predicate reads it with .get(), but a task row that omits
        # it entirely would also silently omit it from state.json, where the
        # worker role's census filters read it.
        result = self._fetch([self._issue(1938,
                                          extra_labels=["fleet:needs-gl-host"])])
        self.assertEqual(len(result["open"]), 1)
        self.assertIn("backend_symmetric", result["open"][0])
        self.assertFalse(result["open"][0]["backend_symmetric"])

    def _issue_body(self, number, body):
        iss = self._issue(number)
        iss["body"] = body
        return iss

    def test_needs_gl_host_inferred_from_body_declaration(self):
        # A body that explicitly requires a Linux host but carries no label
        # is inferred, so a Metal pane skips it instead of churning.
        for phrase in (
            "This must run on a Linux host — references are per-backend.",
            "must be run on a Windows host to refresh windows-debug refs.",
            "Only runs on an OpenGL host.",
            "must run on a Linux/Windows host",
            # The "<GL|...>-host only" adjective form, distinct from
            # "must run on ..." verb phrasing.
            "It is GL-host only and cannot be authored/validated on a macOS host.",
            "This is GL host only.",
            "OpenGL-host-only GTEST harness.",
            "Windows-host only — needs the native MSYS2 toolchain.",
        ):
            with self.subTest(phrase=phrase):
                result = self._fetch([self._issue_body(1969, f"**Model:** sonnet\n{phrase}")])
                self.assertTrue(result["open"][0]["needs_gl_host"],
                                f"expected inferred gl-host for: {phrase}")

    def test_needs_gl_host_not_inferred_from_passing_mention(self):
        # Precision guard: a passing mention or a macOS requirement must NOT
        # self-gate (over-gating would strand a mac-runnable task).
        for phrase in (
            "Tested on a Linux host previously.",
            "The Linux build is faster than macOS.",
            "must run on a macOS host",        # mac task — not a GL gate
            "compare against the linux-debug references",
            "the host only accepts one connection",   # "host only" without a GL prefix
            "macOS-host only",                         # mac adjective form — not a GL gate
        ):
            with self.subTest(phrase=phrase):
                result = self._fetch([self._issue_body(2000, f"**Model:** opus\n{phrase}")])
                self.assertFalse(result["open"][0]["needs_gl_host"],
                                 f"unexpected gl-host inference for: {phrase}")


if __name__ == "__main__":
    unittest.main()
