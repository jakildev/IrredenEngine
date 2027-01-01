"""Tests for project_merger() in fleet-state-scout.

The merger's hash-input projection MUST be stable across the merger's
own self-toggled labels (fleet:merger-cooldown, fleet:awaiting-base,
fleet:needs-base-update, etc.). Without this invariant, the merger
self-triggers on every iteration: it toggles its cooldown label, scout
sees the projection hash flip, scout fires the merger again, repeat.

This harness locks in the behavior:
  - Same durable state -> same hash, regardless of cooldown labels.
  - The one action-relevant transition (a conflict arising on an
    approved PR, such a PR appearing, or a conflicting native-stack root
    becoming visible) DOES change the hash.
  - A stack-root conflict row is stable across merger-set labels and leaves
    when the PR resolves, merges, or is parked.
  - Merge-ready churn does not: an approved MERGEABLE PR appearing, or
    leaving the list when the human merges it, is not merger work and
    must never arm the lane.
  - Where the auto-merge lane takes every approved PR of a repo, a PR it
    can merge is merger work: its appearance and its merge both flip the
    hash, and the lane's own account and label rules decide the row.
  - An open master-red incident is a row with no PR at all: the chain names
    its culprit.
  - Skip-labels (wip, blocker, etc.) drop a PR from the projection
    entirely so the merger isn't woken to find nothing to do.
  - A pending cross-host smoke label never hides a conflict: the human
    merges without waiting for smoke, so an approved conflicting PR is
    merger work whatever smoke it still owes.
  - The slice's `merger_candidates` names every PR tier-0 could hand to
    the LLM pass as a `merge:<repo>:<N>` target, and `merger_held` every PR
    that only a claim or an interrupted review keeps out of that table.
"""
import importlib.machinery
import importlib.util
import itertools
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))
from fleet_decline import CLAIMS  # noqa: E402

_SCRIPT = Path(__file__).parent.parent / "fleet-state-scout"
_loader = importlib.machinery.SourceFileLoader("fleet_state_scout", str(_SCRIPT))
_spec = importlib.util.spec_from_loader("fleet_state_scout", _loader)
_mod = importlib.util.module_from_spec(_spec)
_loader.exec_module(_mod)
project_merger = _mod.project_merger
project_worker = _mod.project_worker
slice_merger = _mod.slice_merger
stable_hash = _mod.stable_hash
_merger_action_signal = _mod._merger_action_signal


def _signal(pr):
    return _merger_action_signal(set(pr["labels"]), pr.get("mergeable"),
                                 pr.get("baseRefName", "master"),
                                 pr.get("checks"))


def _state(prs):
    return {"repos": {"engine": {"prs": prs}}}


def _state_eng_game(engine_prs, game_prs):
    return {"repos": {"engine": {"prs": engine_prs},
                      "game": {"prs": game_prs}}}


def _pr(num, *, labels=None, mergeable="MERGEABLE", base="master",
        head="claude/feat", author="bot", checks=None, stack_position=None):
    pr = {
        "number": num,
        "title": f"T-{num}: feat",
        "headRefName": head,
        "baseRefName": base,
        "labels": sorted(labels or []),
        "mergeable": mergeable,
        "author": author,
        "stack_position": stack_position,
    }
    if checks is not None:
        pr["checks"] = checks
    return pr


def _hash(state):
    return stable_hash(project_merger(state))


class StableAcrossSelfToggledLabels(unittest.TestCase):
    """The core invariant: merger-toggled labels must NOT change the hash.
    Every pair below is a live projection row (a needs-resolve PR) on both
    sides, so the equality is about the label, not an empty projection."""

    def test_cooldown_label_does_not_flip_hash(self):
        before = _state([_pr(101, labels=["fleet:approved"], mergeable="CONFLICTING")])
        after = _state([_pr(101, labels=[
            "fleet:approved", "fleet:merger-cooldown",
        ], mergeable="CONFLICTING")])
        self.assertEqual(_hash(before), _hash(after),
                         "cooldown toggle must not re-trigger merger")
        self.assertEqual(len(project_merger(after)), 1)

    def test_awaiting_base_label_does_not_flip_hash(self):
        before = _state([_pr(101, labels=["fleet:approved"], base="claude/parent")])
        after = _state([_pr(101, labels=[
            "fleet:approved", "fleet:awaiting-base",
        ], base="claude/parent")])
        self.assertEqual(_hash(before), _hash(after))

    def test_stacked_rebase_label_does_not_flip_hash(self):
        before = _state([_pr(101, labels=["fleet:approved"], mergeable="CONFLICTING")])
        after = _state([_pr(101, labels=[
            "fleet:approved", "fleet:stacked-rebase",
            "fleet:changes-made",
        ], mergeable="CONFLICTING")])
        self.assertEqual(_hash(before), _hash(after))
        self.assertEqual(len(project_merger(after)), 1)

    def test_semantic_conflict_label_does_not_flip_hash(self):
        before = _state([_pr(101, labels=["fleet:approved"],
                             mergeable="CONFLICTING")])
        after = _state([_pr(101, labels=[
            "fleet:approved", "fleet:semantic-conflict",
        ], mergeable="CONFLICTING")])
        self.assertEqual(_hash(before), _hash(after))


class ActionableTransitionsFlipHash(unittest.TestCase):
    """The one real merger transition — a conflict on an approved PR — must
    still trigger the merger (the positive fire)."""

    def test_approval_appears_on_conflicting_pr_flips_hash(self):
        before = _state([_pr(101, labels=[], mergeable="CONFLICTING")])
        after = _state([_pr(101, labels=["fleet:approved"], mergeable="CONFLICTING")])
        self.assertNotEqual(_hash(before), _hash(after))

    def test_mergeable_to_conflicting_flips_hash(self):
        before = _state([_pr(101, labels=["fleet:approved"], mergeable="MERGEABLE")])
        after = _state([_pr(101, labels=["fleet:approved"], mergeable="CONFLICTING")])
        self.assertNotEqual(_hash(before), _hash(after))

    def test_new_needs_resolve_pr_flips_hash(self):
        before = _state([])
        after = _state([_pr(101, labels=["fleet:approved"], mergeable="CONFLICTING")])
        self.assertNotEqual(_hash(before), _hash(after))
        self.assertEqual(project_merger(after)[0]["signal"], "needs-resolve")


class StackRootConflictWake(unittest.TestCase):
    ROW = [{"repo": "engine", "pr": 102, "signal": "stack-root-conflict"}]

    def _position_root(self, **overrides):
        values = {"labels": [], "mergeable": "CONFLICTING",
                  "stack_position": 2}
        values.update(overrides)
        return _pr(102, **values)

    def test_parent_merge_retargets_leaf_child_and_flips_hash(self):
        before = _state([
            _pr(101, labels=["fleet:approved"], head="claude/parent"),
            _pr(102, labels=[], base="claude/parent", stack_position=2),
        ])
        after = _state([self._position_root()])
        self.assertEqual(project_merger(before), [])
        self.assertEqual(project_merger(after), self.ROW)
        self.assertNotEqual(_hash(before), _hash(after))

    def test_open_child_marks_position_one_root(self):
        root = self._position_root(stack_position=1, head="claude/root")
        child = _pr(103, base="claude/root", stack_position=2)
        self.assertEqual(project_merger(_state([root, child])), self.ROW)
        self.assertEqual(project_merger(_state([root])), [])

    def test_merger_set_labels_leave_row_and_hash_unchanged(self):
        before = _state([self._position_root()])
        for label in ("fleet:merger-cooldown", "fleet:changes-made",
                      "fleet:semantic-conflict"):
            with self.subTest(label=label):
                after = _state([self._position_root(labels=[label])])
                self.assertEqual(project_merger(after), self.ROW)
                self.assertEqual(_hash(before), _hash(after))

    def test_row_leaves_when_resolved_merged_or_parked(self):
        active = _state([self._position_root()])
        self.assertEqual(project_merger(active), self.ROW)
        self.assertEqual(project_merger(_state([
            self._position_root(mergeable="MERGEABLE")
        ])), [])
        self.assertEqual(project_merger(_state([])), [])
        labels = list(_mod._MERGER_PROJECTION_SKIP_LABELS)
        labels.extend(prefix + "x" for prefix in _mod._MERGER_LLM_SKIP_PREFIXES)
        for label in labels:
            with self.subTest(label=label):
                parked = _state([self._position_root(labels=[label])])
                self.assertEqual(project_merger(parked), [])

    def test_non_stack_conflict_stays_absent(self):
        pr = _pr(102, labels=[], mergeable="CONFLICTING")
        self.assertEqual(project_merger(_state([pr])), [])

    def test_child_still_based_on_parent_stays_absent(self):
        parent = _pr(101, head="claude/parent")
        child = self._position_root(base="claude/parent", stack_position=3)
        self.assertEqual(project_merger(_state([parent, child])), [])

    def test_mergeable_retargeted_child_stays_absent(self):
        self.assertEqual(project_merger(_state([
            self._position_root(mergeable="MERGEABLE")
        ])), [])

    def test_approved_conflict_has_only_needs_resolve_row(self):
        pr = self._position_root(labels=["fleet:approved"])
        self.assertEqual(project_merger(_state([pr])), [
            {"repo": "engine", "pr": 102, "signal": "needs-resolve"},
        ])


class StackedChildConflictWake(unittest.TestCase):
    """A conflicting child under an approved open upstream is merger work:
    the upstream's diff is frozen, so the LLM pass can rebase the child onto
    it. Under an unapproved upstream the child stays parked on the reviewer
    hold and nothing in the stack wakes the lane."""
    ROW = [{"repo": "engine", "pr": 102, "signal": "stacked-child-conflict"}]

    def _parent(self, **overrides):
        values = {"labels": [], "head": "claude/parent"}
        values.update(overrides)
        return _pr(101, **values)

    def _child(self, **overrides):
        values = {"labels": ["fleet:awaiting-upstream-review"],
                  "mergeable": "CONFLICTING", "base": "claude/parent",
                  "head": "claude/child", "stack_position": 2}
        values.update(overrides)
        return _pr(102, **values)

    def test_upstream_approval_wakes_the_lane(self):
        before = _state([self._parent(), self._child()])
        after = _state([self._parent(labels=["fleet:approved"]), self._child()])
        self.assertEqual(project_merger(before), [])
        self.assertEqual(project_merger(after), self.ROW)
        self.assertNotEqual(_hash(before), _hash(after))

    def test_human_approved_upstream_counts(self):
        state = _state([self._parent(labels=["human:approved"]), self._child()])
        self.assertEqual(project_merger(state), self.ROW)

    def test_merger_set_labels_leave_row_and_hash_unchanged(self):
        parent = self._parent(labels=["fleet:approved"])
        before = _state([parent, self._child()])
        for label in ("fleet:merger-cooldown", "fleet:changes-made",
                      "fleet:semantic-conflict"):
            with self.subTest(label=label):
                child = self._child(labels=["fleet:awaiting-upstream-review", label])
                after = _state([parent, child])
                self.assertEqual(project_merger(after), self.ROW)
                self.assertEqual(_hash(before), _hash(after))

    def test_row_leaves_when_mergeable_or_parked(self):
        parent = self._parent(labels=["fleet:approved"])
        mergeable = _state([parent, self._child(mergeable="MERGEABLE")])
        self.assertEqual(project_merger(mergeable), [])
        labels = list(_mod._MERGER_PROJECTION_SKIP_LABELS)
        labels.extend(prefix + "x" for prefix in _mod._MERGER_LLM_SKIP_PREFIXES)
        for label in labels:
            with self.subTest(label=label):
                parked = _state([parent, self._child(labels=[label])])
                self.assertEqual(project_merger(parked), [])

    def test_approved_child_is_needs_resolve(self):
        state = _state([self._parent(labels=["fleet:approved"]),
                        self._child(labels=["fleet:approved"])])
        self.assertEqual(project_merger(state), [
            {"repo": "engine", "pr": 102, "signal": "needs-resolve"},
        ])

    def test_merged_upstream_hands_over_to_the_root_rule(self):
        # The upstream left the open list and GitHub retargeted the child to
        # master: the stack-root rule owns it from here.
        self.assertEqual(project_merger(_state([self._child(base="master")])), [
            {"repo": "engine", "pr": 102, "signal": "stack-root-conflict"},
        ])

    def test_child_is_an_llm_candidate(self):
        state = _state([self._parent(labels=["fleet:approved"]), self._child()])
        candidates = slice_merger(state)["merger_candidates"]
        self.assertEqual([(c["number"], c["signal"]) for c in candidates],
                         [(102, "llm")])


class MergeReadyChurnDoesNotArm(unittest.TestCase):
    """An approved MERGEABLE PR is on the human's merge click, not merger
    work: its appearance and its departure leave the hash alone, so a
    human merge never launches a merger iteration that finds nothing."""

    def test_merge_ready_pr_appearing_does_not_flip_hash(self):
        before = _state([])
        after = _state([_pr(101, labels=["fleet:approved"])])
        self.assertEqual(_hash(before), _hash(after))
        self.assertEqual(project_merger(after), [])

    def test_merge_ready_pr_merging_does_not_flip_hash(self):
        # The human merges the merge-ready PR while the other stays needs-resolve: the
        # projection is the same one-row set before and after.
        before = _state([_pr(101, labels=["fleet:approved"]),
                         _pr(102, labels=["fleet:approved"], mergeable="CONFLICTING")])
        after = _state([_pr(102, labels=["fleet:approved"], mergeable="CONFLICTING")])
        self.assertEqual(_hash(before), _hash(after))

    def test_approval_appearing_on_mergeable_pr_does_not_flip_hash(self):
        before = _state([_pr(101, labels=[])])
        after = _state([_pr(101, labels=["fleet:approved"])])
        self.assertEqual(_hash(before), _hash(after))

    def test_merge_ready_stays_in_the_slice(self):
        # The role still reads it (its cooldown sweep, step 1); only the
        # trigger hash excludes it.
        out = slice_merger(_state([_pr(101, labels=["fleet:approved"])]))
        self.assertEqual([pr["number"] for pr in out["prs"]], [101])
        self.assertEqual(out["merger_candidates"], [])


class MasterRedIncidentWake(unittest.TestCase):
    """An open incident wakes tier-0 with no PR to act on: the culprit search
    runs in the merger's background chain and nowhere else."""

    ROW = {"repo": "engine", "issue": 900, "signal": "master-red"}

    def state(self, incidents=(), **sections):
        state = _state([])
        state["master_red_incidents"] = list(incidents)
        state["repos"]["engine"]["tasks"] = {
            name: [{"issue": f"#{number}", "master_red": red} for number, red in rows]
            for name, rows in sections.items()}
        return state

    def test_either_record_of_the_incident_is_the_same_row(self):
        for state in (self.state([900]), self.state(open=[(900, True)]),
                      self.state(in_progress=[(900, True)]),
                      self.state([900], open=[(900, True)])):
            self.assertEqual(project_merger(state), [self.ROW])

    def test_revert_outlives_closed_incident_until_settled(self):
        with tempfile.TemporaryDirectory() as root, mock.patch.dict(
                _mod.os.environ, {"FLEET_STATE_DIR": root}):
            record = Path(root) / "master-red-reverts" / "abc.json"
            record.parent.mkdir()
            record.touch()
            state = self.state()
            state["master_red_reverts"] = _mod.pending_reverts()
            self.assertEqual(project_merger(state), [
                {"repo": "engine", "signal": "master-red-revert", "revert": "abc"}])
            record.rename(record.with_suffix(".closed"))
            state["master_red_reverts"] = _mod.pending_reverts()
            self.assertEqual(project_merger(state), [])

    def test_any_other_task_is_not_a_row(self):
        self.assertEqual(project_merger(self.state(open=[(901, False)])), [])

    def test_it_stands_beside_the_pr_rows(self):
        state = self.state([900])
        state["repos"]["engine"]["prs"] = [
            _pr(101, labels=["fleet:approved"], mergeable="CONFLICTING")]
        self.assertEqual({row["signal"] for row in project_merger(state)},
                         {"master-red", "needs-resolve"})


LANE = {"engine": {"authors": ["owner"], "smoke_waits": False}}


def _lane_state(prs, lane=None, game_prs=()):
    state = _state_eng_game(prs, list(game_prs))
    state["automerge_lane"] = LANE if lane is None else lane
    return state


def _ready(num, **over):
    fork = over.pop("isCrossRepository", False)
    fields = {"labels": ["fleet:approved"], "author": "owner", "checks": "green"}
    fields.update(over)
    pr = _pr(num, **fields)
    if fork is not None:
        pr["isCrossRepository"] = fork
    return pr


def _signals(state):
    return {(row["repo"], row["pr"]): row["signal"] for row in project_merger(state)}


class AutoMergeLaneWake(unittest.TestCase):
    """A PR the auto-merge lane takes is tier-0 work; the lane merges one a
    run, so the merge that removes a row must wake the next."""

    def test_a_pr_the_lane_takes_is_a_row(self):
        self.assertEqual(project_merger(_lane_state([_ready(1)])),
                         [{"repo": "engine", "pr": 1, "signal": "auto-merge"}])

    def test_appearing_and_merging_both_flip_the_hash(self):
        none, one, two = (_lane_state(prs) for prs in
                          ([], [_ready(1)], [_ready(1), _ready(2)]))
        self.assertNotEqual(_hash(none), _hash(one))
        self.assertNotEqual(_hash(one), _hash(two))

    def test_without_the_lane_the_same_pr_arms_nothing(self):
        for state in (_state([_ready(1)]), _lane_state([_ready(1)], lane={}),
                      _lane_state([_ready(1)], lane={"game": LANE["engine"]})):
            self.assertEqual(project_merger(state), [])

    def test_only_the_served_repo_wakes(self):
        state = _lane_state([_ready(1)], game_prs=[_ready(2)])
        self.assertEqual(_signals(state), {("engine", 1): "auto-merge"})

    def test_another_account_or_an_unread_author_is_not_a_row(self):
        for author in ("stranger", "", None):
            with self.subTest(author=author):
                self.assertEqual(project_merger(_lane_state([_ready(1, author=author)])), [])
        self.assertEqual(_signals(_lane_state([_ready(1, author="OWNER")])),
                         {("engine", 1): "auto-merge"})

    def test_a_lane_account_fork_or_an_unread_fork_field_is_not_a_row(self):
        for fork in (True, None):
            with self.subTest(isCrossRepository=fork):
                pr = _ready(1, isCrossRepository=fork)
                self.assertEqual(project_merger(_lane_state([pr])), [])
                self.assertFalse(_mod._automerge_takes(LANE["engine"], pr, set(pr["labels"])))

    def test_the_pr_list_requests_the_fork_field(self):
        self.assertIn("isCrossRepository", _mod._PR_LIST_FIELDS.split(","))

    def test_a_label_the_lane_refuses_is_not_a_row(self):
        for label in ("human:hold", "fleet:has-nits", "fleet:auto-merged", "fleet:changes-made",
                      "fleet:merger-cooldown", "fleet:claim-pool-1", "fleet:needs-opus-recheck"):
            with self.subTest(label=label):
                pr = _ready(1, labels=["fleet:approved", label])
                self.assertEqual(project_merger(_lane_state([pr])), [])
        self.assertEqual(project_merger(_lane_state([_ready(1, labels=[])])), [])

    def test_a_merge_hold_withdraws_the_row_until_it_is_released(self):
        free, held = (_lane_state([_ready(1, labels=["fleet:approved", *extra])])
                      for extra in ((), ("fleet:merge-hold-7",)))
        self.assertEqual(project_merger(held), [])
        self.assertEqual(_signals(free), {("engine", 1): "auto-merge"})
        self.assertNotEqual(_hash(held), _hash(free))

    def test_a_merge_hold_bound_to_a_head_withdraws_the_row_of_any_other(self):
        pr = _ready(1, labels=["fleet:approved", f"fleet:merge-hold-7.{'a' * 12}"])
        for head, rows in (("a" * 40, {("engine", 1): "auto-merge"}), ("b" * 40, {})):
            with self.subTest(head=head):
                self.assertEqual(_signals(_lane_state([{**pr, "headRefOid": head}])), rows)
        self.assertEqual(_signals(_lane_state([pr])), {})

    def test_a_merge_hold_leaves_conflict_and_rebase_work_alone(self):
        for over in ({"mergeable": "CONFLICTING"},
                     {"mergeable": "CONFLICTING", "labels": []},
                     {"mergeable": "CONFLICTING", "base": "claude/parent"}):
            with self.subTest(over=over):
                labels = over.pop("labels", ["fleet:approved"])
                free, held = (_lane_state([_ready(1, labels=[*labels, *extra], **over)])
                              for extra in ((), ("fleet:merge-hold-7",)))
                self.assertEqual(project_merger(held), project_merger(free))
                candidates = [[(row["repo"], row["number"]) for row in
                               slice_merger(state)["merger_candidates"]] for state in (held, free)]
                self.assertEqual(candidates[0], candidates[1])
                self.assertTrue(candidates[0])

    def test_a_merge_hold_leaves_review_and_amend_work_alone(self):
        for label in ("fleet:needs-fix", "fleet:has-nits", "human:needs-fix"):
            with self.subTest(label=label):
                free, held = (_state([_pr(1, labels=[label, *extra])])
                              for extra in ((), ("fleet:merge-hold-7",)))
                self.assertTrue(project_worker(free))
                self.assertEqual(project_worker(held), project_worker(free))
        for project, labels in ((_mod.project_sonnet_reviewer, []),
                                (_mod.project_sonnet_reviewer, ["human:re-review"]),
                                (_mod.project_opus_reviewer, ["fleet:needs-opus-recheck"])):
            with self.subTest(project=project.__name__, labels=labels):
                free, held = (_state([_pr(1, labels=[*labels, *extra])])
                              for extra in ((), ("fleet:merge-hold-7",)))
                self.assertTrue(project(free))
                self.assertEqual(project(held), project(free))

    def test_smoke_debt_follows_the_lanes_policy(self):
        pr = _ready(1, labels=["fleet:approved", "fleet:needs-windows-smoke"])
        self.assertEqual(_signals(_lane_state([pr])), {("engine", 1): "auto-merge"})
        waits = {"engine": {"authors": ["owner"], "smoke_waits": True}}
        self.assertEqual(project_merger(_lane_state([pr], lane=waits)), [])

    def test_only_a_green_mergeable_master_head_wakes(self):
        for over in ({"checks": None}, {"mergeable": "UNKNOWN"}, {"base": "claude/parent"}):
            with self.subTest(over=over):
                signals = _signals(_lane_state([_ready(1, **over)]))
                self.assertNotIn("auto-merge", signals.values())
        draft = _ready(1)
        draft["isDraft"] = True
        self.assertEqual(project_merger(_lane_state([draft])), [])

    def test_other_tier_zero_work_keeps_its_own_signal(self):
        state = _lane_state([_ready(1, checks="unread"), _ready(2, checks="red"),
                             _ready(3, mergeable="CONFLICTING")])
        self.assertEqual(_signals(state), {("engine", 1): "stranded-workflow-repair",
                                           ("engine", 2): "stale-check-refresh",
                                           ("engine", 3): "needs-resolve"})

    def parent(self, *labels, child_base="claude/parent", **over):
        """An approved head with unread checks, and an unapproved open child."""
        pr = _ready(1, **{"checks": "unread", "labels": ["fleet:approved", *labels], **over})
        pr["headRefName"] = "claude/parent"
        return [pr, _pr(2, base=child_base)]

    def test_a_parent_with_unread_checks_is_a_row_of_its_own(self):
        alone = _lane_state(self.parent()[:1])
        self.assertEqual(_signals(alone), {("engine", 1): "stranded-workflow-repair"})
        self.assertEqual(_signals(_lane_state(self.parent(child_base="master"))),
                         {("engine", 1): "stranded-workflow-repair"})
        self.assertEqual(project_merger(_lane_state(self.parent())),
                         [{"repo": "engine", "pr": 1, "signal": "unread-parent"}])

    def test_a_parent_the_lane_does_not_take_is_not_a_row(self):
        for case, prs, lane in (
                ("the lane is off", self.parent(), {}),
                ("a hold label", self.parent("human:hold"), None),
                ("a fork", self.parent(isCrossRepository=True), None),
                ("another account", self.parent(author="stranger"), None),
                ("red checks", self.parent(checks="red"), None)):
            with self.subTest(case=case):
                self.assertEqual(project_merger(_lane_state(prs, lane=lane)), [])
        prs = self.parent()
        prs[0]["not_started"] = "a spending limit"
        self.assertEqual(project_merger(_lane_state(prs)), [])

    def test_a_parent_of_another_repository_is_not_a_row(self):
        """The lane takes its PRs, and re-runs nothing there."""
        lane = {"engine": LANE["engine"], "game": LANE["engine"]}
        state = _lane_state(self.parent(), lane=lane, game_prs=self.parent())
        self.assertEqual(_signals(state), {("engine", 1): "unread-parent"})
        green = _lane_state([], lane=lane, game_prs=self.parent(checks="green"))
        self.assertEqual(_signals(green), {("game", 1): "auto-merge"})

    def test_an_unchanged_parent_row_is_re_armed_after_the_period(self):
        rows = project_merger(_lane_state(self.parent()))
        with tempfile.TemporaryDirectory() as root:
            seen, triggers = Path(root) / "seen", Path(root) / "triggers"
            seen.mkdir()
            triggers.mkdir()
            with mock.patch.object(_mod, "SEEN_DIR", seen), \
                    mock.patch.object(_mod, "TRIGGERS_DIR", triggers), \
                    mock.patch.object(_mod, "ROLE_TRIGGER_REARM_SECONDS", 1800):
                self.assertTrue(_mod.update_role_trigger("merger", rows))
                (triggers / "merger").unlink()
                self.assertFalse(_mod.update_role_trigger("merger", rows))
                for age, armed in ((1700, False), (1900, True)):
                    then = _mod.time.time() - age
                    _mod.os.utime(seen / "merger", (then, then))
                    self.assertEqual(_mod.update_role_trigger("merger", rows), armed, age)
                self.assertTrue((triggers / "merger").exists())

    def test_the_row_predicate_needs_a_lane(self):
        pr = _ready(1)
        labels = set(pr["labels"])
        self.assertTrue(_mod._automerge_takes(LANE["engine"], pr, labels))
        for lane in (None, {}):
            self.assertFalse(_mod._automerge_takes(lane, pr, labels))

    def test_checks_turning_green_hands_the_row_to_the_lane(self):
        running, green = (_lane_state([_ready(1, checks=c)]) for c in ("unread", "green"))
        self.assertNotEqual(_hash(running), _hash(green))


class AutoMergeLaneReading(unittest.TestCase):
    """The lane's enablement as the projection reads it from the host conf."""

    def read(self, conf, kill=False):
        with tempfile.TemporaryDirectory() as tmp:
            conf_path, kill_path = Path(tmp) / "fleet-up.conf", Path(tmp) / "automerge.off"
            if conf is not None:
                conf_path.write_text(conf, encoding="utf-8")
            if kill:
                kill_path.touch()
            with mock.patch.object(_mod, "AUTOMERGE_CONF", conf_path), \
                    mock.patch.object(_mod, "AUTOMERGE_KILL_SWITCH", kill_path):
                return _mod._automerge_lane()

    def test_all_class_serves_the_enabled_repos_for_the_owner(self):
        self.assertEqual(self.read("FLEET_AUTOMERGE_CLASSES=all\n"),
                         {"engine": {"authors": ["jakildev"], "smoke_waits": False}})
        both = self.read('FLEET_AUTOMERGE_CLASSES="all"\nFLEET_AUTOMERGE_REPOS="engine game"\n'
                         'FLEET_AUTOMERGE_AUTHORS="app/fleet-app Lead"\n'
                         "FLEET_AUTOMERGE_SMOKE_DEBT=wait\n")
        self.assertEqual(both, {repo: {"authors": ["app/fleet-app", "lead"], "smoke_waits": True}
                                for repo in ("engine", "game")})

    def test_nothing_is_served_when_the_lane_cannot_take_every_pr(self):
        for conf in (None, "", "FLEET_AUTOMERGE_CLASSES=rebless\n",
                     'FLEET_AUTOMERGE_CLASSES="rebless docs"\n',
                     "FLEET_AUTOMERGE_CLASSES=all\nFLEET_AUTOMERGE_HOLD_SECS=soon\n",
                     "FLEET_AUTOMERGE_CLASSES=everything\n"):
            with self.subTest(conf=conf):
                self.assertEqual(self.read(conf), {})

    def test_the_kill_switch_stops_the_wake(self):
        self.assertEqual(self.read("FLEET_AUTOMERGE_CLASSES=all\n", kill=True), {})


class SkipLabelsRemovedFromProjection(unittest.TestCase):
    """Skip labels exclude a PR entirely so the merger isn't woken
    to find nothing to do. Each PR is CONFLICTING — a row the projection
    would carry without the label — so the label is what drops it."""

    def _dropped(self, label):
        empty = _state([])
        flagged = _state([_pr(101, labels=["fleet:approved", label],
                              mergeable="CONFLICTING")])
        self.assertEqual(_hash(empty), _hash(flagged),
                         f"{label} PRs should be invisible to merger")
        self.assertEqual(project_merger(flagged), [])

    def test_wip_dropped(self):
        self._dropped("fleet:wip")


class SmokePendingConflictIsMergerWork(unittest.TestCase):
    """An approved PR that owes a cross-host smoke and goes CONFLICTING is
    still merger work. The smoke skip used to hide it from the trigger and
    the slice, so it sat until a host of that tier smoked a head that could
    not merge. A smoke-pending PR that is merely MERGEABLE stays off
    merge-ready: the smoke-runner, not the merger, clears that label."""

    SMOKE = ("fleet:needs-linux-smoke", "fleet:needs-macos-smoke",
             "fleet:needs-windows-smoke")

    def test_conflict_projects_and_flips_the_hash(self):
        for label in self.SMOKE:
            with self.subTest(label=label):
                flagged = _state([_pr(101, labels=["fleet:approved", label],
                                      mergeable="CONFLICTING")])
                self.assertEqual(project_merger(flagged),
                                 [{"repo": "engine", "pr": 101,
                                   "signal": "needs-resolve"}])
                self.assertNotEqual(_hash(_state([])), _hash(flagged))

    def test_conflict_is_a_merge_candidate(self):
        # tier-0 hands a target to the LLM pass only from this table; a PR
        # missing from it is dropped as "left the candidate set".
        for label in self.SMOKE:
            with self.subTest(label=label):
                out = slice_merger(_state([_pr(101, labels=["fleet:approved", label],
                                               mergeable="CONFLICTING")]))
                self.assertEqual([c["number"] for c in out["merger_candidates"]],
                                 [101])

    def test_unapproved_conflict_is_an_llm_candidate(self):
        out = slice_merger(_state([_pr(101, labels=["fleet:needs-windows-smoke"],
                                       mergeable="CONFLICTING")]))
        self.assertEqual([c["number"] for c in out["merger_candidates"]], [101])

    def test_mergeable_smoke_pending_is_not_merge_ready(self):
        for label in self.SMOKE:
            with self.subTest(label=label):
                self.assertIsNone(_signal(_pr(101, labels=["fleet:approved", label])))


class HumanOwesFixLabelsDropped(unittest.TestCase):
    """An approved PR that also carries a human-owes-a-fix label must drop
    out of the projection so the merger isn't woken every scout tick to
    find nothing to do. These labels mirror role-merger.md step 3's skip
    list, keeping the projection consistent with the merge gate."""

    def _dropped(self, *extra_labels, mergeable="CONFLICTING"):
        empty = _state([])
        flagged = _state([_pr(101, labels=[
            "fleet:approved", *extra_labels,
        ], mergeable=mergeable)])
        self.assertEqual(_hash(empty), _hash(flagged))
        self.assertEqual(project_merger(flagged), [])

    def test_human_needs_fix_dropped(self):
        self._dropped("human:needs-fix")

    def test_human_needs_fix_conflicting_dropped(self):
        # Even CONFLICTING: the human owes a fix, so the merger must not
        # try to resolve — the author will force-push when addressing it,
        # invalidating any rebase the merger does now.
        self._dropped("human:needs-fix", mergeable="CONFLICTING")

    def test_human_blocker_dropped(self):
        self._dropped("human:blocker")

    def test_fleet_needs_fix_dropped(self):
        self._dropped("fleet:needs-fix")

    def test_human_re_review_dropped(self):
        self._dropped("human:re-review")

    def test_fleet_gated_dropped(self):
        # A gated, human-only PR must never wake or be acted on by the merger.
        self._dropped("fleet:gated")

    def test_fleet_gated_conflicting_dropped(self):
        # Even CONFLICTING: the conflict is in a gated file the merger can't
        # push, so it must skip rather than re-flag semantic-conflict.
        self._dropped("fleet:gated", mergeable="CONFLICTING")

    def test_repo_agnostic_game_human_needs_fix_dropped(self):
        # The projection loops both repos; the skip must hold for game too.
        empty = _state_eng_game(engine_prs=[], game_prs=[])
        flagged = _state_eng_game(
            engine_prs=[],
            game_prs=[_pr(144, labels=[
                "fleet:approved", "human:needs-fix",
            ], mergeable="CONFLICTING")],
        )
        self.assertEqual(_hash(empty), _hash(flagged))
        self.assertEqual(project_merger(flagged), [])


class SignalSemantics(unittest.TestCase):
    """Verify the action signal categorization matches the role doc."""

    def test_approved_mergeable_master_is_merge_ready(self):
        pr = _pr(101, labels=["fleet:approved"])
        self.assertEqual(_signal(pr), "merge-ready")
        # …and merge-ready is not a projection row.
        self.assertEqual(project_merger(_state([pr])), [])

    def test_failing_checks_withhold_merge_ready(self):
        # The cache-only row conservatively wakes tier-0. It does not claim
        # that the red is stale and never enters the LLM candidate slice.
        pr = _pr(101, labels=["fleet:approved"], checks="red")
        self.assertEqual(_signal(pr), "checks-red")
        self.assertEqual(project_merger(_state([pr])), [{
            "repo": "engine", "pr": 101, "signal": "stale-check-refresh",
        }])
        self.assertEqual(slice_merger(_state([pr]))["merger_candidates"], [])

    def test_refresh_wake_exclusions(self):
        cases = {
            "green": _pr(101, labels=["fleet:approved"], checks="green"),
            "unread": _pr(101, labels=["fleet:approved"], checks="unread"),
            "claim": _pr(101, labels=[
                "fleet:approved", "fleet:reviewing-mac-pool-1",
            ], checks="red"),
            "stacked": _pr(101, labels=["fleet:approved"], base="parent", checks="red"),
            "unapproved": _pr(101, checks="red"),
        }
        cases["not-started"] = _pr(101, labels=["fleet:approved"], checks="red")
        cases["not-started"]["not_started"] = True
        cases["open-child"] = [
            _pr(101, labels=["fleet:approved"], head="parent", checks="red"),
            _pr(102, base="parent", head="child"),
        ]
        for name, value in cases.items():
            with self.subTest(name=name):
                prs = value if isinstance(value, list) else [value]
                self.assertNotIn(
                    "stale-check-refresh",
                    {row["signal"] for row in project_merger(_state(prs))},
                )

    def test_merger_set_labels_do_not_move_refresh_hash(self):
        base = _pr(101, labels=["fleet:approved"], checks="red")
        toggled = _pr(101, labels=[
            "fleet:approved",
            "fleet:merger-cooldown",
            "fleet:changes-made",
            "fleet:semantic-conflict",
        ], checks="red")
        self.assertEqual(_hash(_state([base])), _hash(_state([toggled])))

    def test_a_running_check_is_unread_not_red(self):
        pr = _pr(101, labels=["fleet:approved"], checks="unread")
        self.assertEqual(_signal(pr), "checks-unread")
        self.assertEqual(project_merger(_state([pr])), [{
            "repo": "engine", "pr": 101, "signal": "stranded-workflow-repair",
        }])
        self.assertEqual(slice_merger(_state([pr]))["merger_candidates"], [])

    def test_stranded_workflow_wake_exclusions(self):
        cases = {
            "green": [_pr(101, labels=["fleet:approved"], checks="green")],
            "stacked": [_pr(101, labels=["fleet:approved"], base="parent",
                            checks="unread")],
            "unapproved": [_pr(101, checks="unread")],
            "claim": [_pr(101, labels=["fleet:approved", "fleet:claim-host"],
                          checks="unread")],
            "open-child": [
                _pr(101, labels=["fleet:approved"], head="parent", checks="unread"),
                _pr(102, base="parent", head="child"),
            ],
        }
        for name, prs in cases.items():
            with self.subTest(name=name):
                self.assertNotIn(
                    "stranded-workflow-repair",
                    {row["signal"] for row in project_merger(_state(prs))},
                )

    def test_green_checks_are_merge_ready(self):
        self.assertEqual(_signal(_pr(101, labels=["fleet:approved"], checks="green")),
                         "merge-ready")

    def test_a_record_without_checks_reads_merge_ready(self):
        # A schema-4 record has no key; the schema bump refetches it.
        self.assertEqual(_signal(_pr(101, labels=["fleet:approved"])), "merge-ready")

    def test_check_state_flip_selects_distinct_tier_zero_work(self):
        conflict = _pr(102, labels=["fleet:approved"], mergeable="CONFLICTING")
        hashes = {_hash(_state([_pr(101, labels=["fleet:approved"], checks=checks), conflict]))
                  for checks in ("red", "unread", "green")}
        self.assertEqual(len(hashes), 3)

    def test_approved_needs_fix_not_merge_ready(self):
        # fleet:approved + human:needs-fix must yield no signal (not
        # merge-ready) so it drops out of the merger.
        items = project_merger(_state([_pr(101, labels=[
            "fleet:approved", "human:needs-fix",
        ])]))
        self.assertEqual(items, [])

    def test_approved_conflicting_is_needs_resolve(self):
        items = project_merger(_state([_pr(101, labels=["fleet:approved"],
                                            mergeable="CONFLICTING")]))
        self.assertEqual(items[0]["signal"], "needs-resolve")

    def test_approved_stacked_projects_nothing(self):
        # An approved MERGEABLE PR whose base is a feature branch is a
        # native-stack child — GitHub owns its base management and the
        # human merges it from the stack UI, so the merger has no action.
        child = _pr(101, labels=["fleet:approved"], base="claude/parent")
        parent = _pr(100, labels=[], head="claude/parent")
        items = project_merger(_state([child, parent]))
        self.assertEqual(items, [])

    def test_unapproved_is_dropped(self):
        items = project_merger(_state([_pr(101, labels=[])]))
        self.assertEqual(items, [])

    def test_human_deferred_conflicting_is_needs_resolve(self):
        # fleet:human-deferred marks a deferred *review concern* tracked in a
        # follow-up issue, NOT a conflict handoff. A conflicting deferred PR
        # is flagged like any approved PR; the opus-worker resolves it and
        # drops the label (new commits invalidate the deferral).
        items = project_merger(_state([_pr(101, labels=[
            "fleet:approved", "fleet:human-deferred",
        ], mergeable="CONFLICTING")]))
        self.assertEqual(items[0]["signal"], "needs-resolve")

    def test_human_deferred_mergeable_is_merge_ready(self):
        # A MERGEABLE deferred PR is just an approved PR awaiting the
        # human's merge/re-flag decision — treated like any approved PR.
        pr = _pr(101, labels=["fleet:approved", "fleet:human-deferred"],
                 mergeable="MERGEABLE")
        self.assertEqual(_signal(pr), "merge-ready")
        self.assertEqual(project_merger(_state([pr])), [])

    def test_gated_is_the_inverse_of_human_deferred(self):
        # Where a CONFLICTING human-deferred PR projects needs-resolve
        # (merger acts), the same PR labeled fleet:gated projects NOTHING —
        # the merger can't push the gated conflict, so it must stay
        # hands-off.
        deferred = project_merger(_state([_pr(101, labels=[
            "fleet:approved", "fleet:human-deferred",
        ], mergeable="CONFLICTING")]))
        gated = project_merger(_state([_pr(101, labels=[
            "fleet:approved", "fleet:gated",
        ], mergeable="CONFLICTING")]))
        self.assertEqual(deferred[0]["signal"], "needs-resolve")
        self.assertEqual(gated, [])


class FailThenSucceedStackedRebase(unittest.TestCase):
    """After a stacked-rebase retry succeeds, the failed first pass's
    fleet:semantic-conflict label may still be present if the success path
    hasn't cleaned it up yet.

    Invariants:
    1. A stale fleet:semantic-conflict on an otherwise-MERGEABLE PR must still
       project as merge-ready, not needs-resolve — the merger must NOT loop
       back into conflict-resolution mode for an already-clean PR.
    2. Removing the stale label (once the success path cleans it up) must NOT
       retrigger the merger — fleet:semantic-conflict is intentionally excluded
       from the projection hash.
    3. The stale label must NOT surface in the opus-worker projection, which
       would trigger a false step-1c resolution pass on an already-clean PR.
    """

    def test_stale_semantic_conflict_on_mergeable_projects_merge_ready(self):
        # fail-then-succeed: PR has fleet:stacked-rebase (set by the successful
        # second pass) but also stale fleet:semantic-conflict (set by the failed
        # first pass, not yet cleared). The merger must still classify it as
        # merge-ready — NOT as needs-resolve — so it is not a projection row.
        pr = _pr(101, labels=[
            "fleet:approved", "fleet:semantic-conflict",
            "fleet:stacked-rebase", "fleet:merger-cooldown",
        ], mergeable="MERGEABLE", base="master")
        self.assertEqual(_signal(pr), "merge-ready",
                         "stale fleet:semantic-conflict must not push a MERGEABLE "
                         "PR from merge-ready to needs-resolve")
        self.assertEqual(project_merger(_state([pr])), [])

    def test_removing_stale_semantic_conflict_does_not_flip_hash(self):
        # Once the merger's success path removes the stale label, the merger
        # must NOT re-dispatch — removing fleet:semantic-conflict from an
        # otherwise-stable PR must not change the projection hash.
        with_stale = _state([_pr(101, labels=[
            "fleet:approved", "fleet:stacked-rebase", "fleet:semantic-conflict",
        ])])
        without_stale = _state([_pr(101, labels=[
            "fleet:approved", "fleet:stacked-rebase",
        ])])
        self.assertEqual(
            _hash(with_stale), _hash(without_stale),
            "removing stale fleet:semantic-conflict must not retrigger the merger",
        )

    def test_stale_semantic_conflict_not_flagged_to_worker(self):
        # A stale fleet:semantic-conflict on a clean MERGEABLE PR must not
        # surface in the worker projection — worker step 1c looks
        # for fleet:semantic-conflict PRs to resolve, but this one has no
        # real conflict. The label is NOT in _WORKER_RELEVANT_LABELS so
        # this is a structural guarantee, not just current behavior.
        pr = _pr(101, labels=[
            "fleet:approved", "fleet:semantic-conflict", "fleet:stacked-rebase",
        ], mergeable="MERGEABLE", base="master")
        state = _state([pr])
        items = project_worker(state)
        pr_items = [i for i in items if i.get("kind") == "pr"]
        self.assertEqual(pr_items, [],
                         "stale fleet:semantic-conflict must not appear in "
                         "worker projection (would trigger false step-1c "
                         "resolution pass on an already-clean PR)")


class MergerCoversBothRepos(unittest.TestCase):
    """The merger handles engine AND game PRs. A CONFLICTING approved game
    PR must be visible to the merger."""

    def test_game_conflict_in_projection(self):
        items = project_merger(_state_eng_game(
            engine_prs=[],
            game_prs=[_pr(99, labels=["fleet:approved"], mergeable="CONFLICTING")],
        ))
        self.assertEqual(len(items), 1)
        self.assertEqual(items[0]["repo"], "game")
        self.assertEqual(items[0]["signal"], "needs-resolve")

    def test_game_conflict_in_slice_tagged_repo(self):
        out = slice_merger(_state_eng_game(
            engine_prs=[_pr(101, labels=["fleet:approved"], mergeable="CONFLICTING")],
            game_prs=[_pr(99, labels=["fleet:approved"], mergeable="CONFLICTING")],
        ))
        repos = sorted(pr["repo"] for pr in out["prs"])
        self.assertEqual(repos, ["engine", "game"])

    def test_slice_excludes_clean_unapproved_game_pr(self):
        # Same filter as engine: a MERGEABLE, unapproved game PR is not the
        # merger's business and must not bloat the slice.
        out = slice_merger(_state_eng_game(
            engine_prs=[],
            game_prs=[_pr(99, labels=[], mergeable="MERGEABLE")],
        ))
        self.assertEqual(out["prs"], [])
        self.assertEqual(out["merger_candidates"], [])


class OrphanWakeProjection(unittest.TestCase):
    def test_orphan_shape_adds_wake_row_and_changes_hash(self):
        pr = _pr(101, labels=["fleet:approved"], base="claude/merged-parent")
        state = _state([pr])
        self.assertEqual(project_merger(state), [
            {"repo": "engine", "pr": 101, "signal": "orphan-check"},
        ])
        self.assertNotEqual(_hash(_state([])), _hash(state))

    def test_open_parent_suppresses_wake_row(self):
        child = _pr(101, labels=["fleet:approved"], base="claude/parent")
        parent = _pr(100, labels=[], head="claude/parent")
        self.assertEqual(project_merger(_state([child, parent])), [])

    def test_skip_labels_suppress_wake_row(self):
        for label in ("fleet:needs-human", "fleet:wip", "human:needs-fix"):
            with self.subTest(label=label):
                pr = _pr(101, labels=["fleet:approved", label],
                         base="claude/merged-parent")
                self.assertEqual(project_merger(_state([pr])), [])

    def test_merger_toggled_labels_do_not_move_orphan_hash(self):
        base = _pr(101, labels=["fleet:approved"], base="claude/merged-parent")
        toggled = _pr(101, labels=[
            "fleet:approved", "fleet:merger-cooldown", "fleet:changes-made",
        ], base="claude/merged-parent")
        self.assertEqual(_hash(_state([base])), _hash(_state([toggled])))


class MergerCandidates(unittest.TestCase):
    """`merger_candidates` is the record table a `merge:<repo>:<N>` target
    resolves against: every PR tier-0 could hand to the LLM pass, tagged
    with why, and nothing another lane owns."""

    def _candidates(self, *prs, game=()):
        out = slice_merger(_state_eng_game(engine_prs=list(prs), game_prs=list(game)))
        return {(c["repo"], c["number"]): c["signal"] for c in out["merger_candidates"]}

    def test_needs_resolve_row_is_a_candidate(self):
        self.assertEqual(
            self._candidates(_pr(101, labels=["fleet:approved"], mergeable="CONFLICTING")),
            {("engine", 101): "needs-resolve"})

    def test_unapproved_conflict_is_an_llm_candidate(self):
        # role-merger.md step 3 admits it, so tier-0 can name it.
        self.assertEqual(self._candidates(_pr(101, labels=[], mergeable="CONFLICTING")),
                         {("engine", 101): "llm"})

    def test_unknown_row_is_an_llm_candidate(self):
        # The slice is one tick old: tier-0 may confirm it CONFLICTING and
        # name it before the scout sees the settled value.
        self.assertEqual(self._candidates(_pr(101, labels=[], mergeable="UNKNOWN")),
                         {("engine", 101): "llm"})

    def test_approved_stacked_child_is_a_candidate(self):
        self.assertEqual(
            self._candidates(_pr(101, labels=["fleet:approved"], base="claude/parent")),
            {("engine", 101): "stacked"})

    def test_merge_ready_and_unapproved_clean_are_not_candidates(self):
        self.assertEqual(self._candidates(_pr(101, labels=["fleet:approved"]),
                                          _pr(102, labels=[])), {})

    def test_other_lanes_prs_are_not_candidates(self):
        # Worker-owned (semantic conflict, amending), human-owned, parked.
        for labels in (["fleet:approved", "fleet:semantic-conflict"],
                       ["fleet:approved", "fleet:amending-mac-pool-2"],
                       ["fleet:approved", "human:needs-fix"],
                       ["fleet:approved", "fleet:gated"],
                       ["fleet:approved", "fleet:wip"]):
            with self.subTest(labels=labels):
                self.assertEqual(
                    self._candidates(_pr(101, labels=labels, mergeable="CONFLICTING")), {})

    def test_candidates_carry_repo_and_the_routing_labels(self):
        out = slice_merger(_state_eng_game(
            engine_prs=[],
            game_prs=[_pr(99, labels=["fleet:approved", "fleet:author-codex"],
                          mergeable="CONFLICTING")]))
        (record,) = out["merger_candidates"]
        self.assertEqual((record["repo"], record["number"]), ("game", 99))
        self.assertIn("fleet:author-codex", record["labels"])
        # An unrecognised state the slice would otherwise drop still rides
        # `prs` when it is a candidate.
        self.assertEqual([pr["number"] for pr in out["prs"]], [99])


class MergerHeld(unittest.TestCase):
    """`merger_held` is what tier-0 waits for: a PR is there exactly while
    ending its claims and its interrupted review would make it a candidate."""

    BASES = ("master", "claude/parent")
    MERGEABLE = ("CONFLICTING", "UNKNOWN", "MERGEABLE")
    LABELS = ([], ["fleet:approved"], ["fleet:changes-made"], ["fleet:needs-fix"],
              ["fleet:semantic-conflict"], ["fleet:approved", "fleet:gated"])

    @staticmethod
    def _slice(labels, pinned=False, **fields):
        pr = _pr(101, labels=labels, **fields)
        if pinned:
            pr["pending_fleet_review"] = {"head": "a" * 40}
        out = slice_merger(_state([pr]))
        return ([c["number"] for c in out["merger_candidates"]], out["merger_held"])

    def test_a_barred_pr_is_held_exactly_when_the_free_one_is_a_candidate(self):
        seen = set()
        claims = [[]] + [[f"{prefix}mac-pool-2"] for prefix in CLAIMS]
        for base, mergeable, labels, claim, pinned in itertools.product(
                self.BASES, self.MERGEABLE, self.LABELS, claims, (False, True)):
            fields = {"base": base, "mergeable": mergeable}
            free, _ = self._slice(labels, **fields)
            candidates, held = self._slice(labels + claim, pinned, **fields)
            with self.subTest(labels=labels + claim, pinned=pinned, **fields):
                if free and not candidates:
                    self.assertEqual(held, [{"repo": "engine", "number": 101}])
                else:
                    self.assertEqual(held, [])
                self.assertFalse(pinned and candidates)
                seen.add((bool(candidates), bool(held)))
        self.assertEqual(seen, {(True, False), (False, True), (False, False)})

    def test_a_claim_moves_the_pr_from_one_table_to_the_other(self):
        fields = {"mergeable": "UNKNOWN"}
        self.assertEqual(self._slice([], **fields), ([101], []))
        self.assertEqual(self._slice(["fleet:amending-mac-pool-2"], **fields),
                         ([], [{"repo": "engine", "number": 101}]))


class ReduceChecks(unittest.TestCase):
    """statusCheckRollup, as `gh pr list --json statusCheckRollup` returns it,
    reduced to the reading the merger signal takes."""

    @staticmethod
    def _run(status, conclusion=""):
        return {"__typename": "CheckRun", "name": "c", "status": status,
                "conclusion": conclusion}

    @staticmethod
    def _status(state):
        return {"__typename": "StatusContext", "context": "c", "state": state}

    def test_a_running_check_beside_green_ones_is_unread(self):
        # The live shape GitHub reports UNSTABLE for while nothing has failed.
        rollup = [self._run("IN_PROGRESS"),
                  self._run("COMPLETED", "SKIPPED"),
                  self._run("COMPLETED", "SUCCESS")]
        self.assertEqual(_mod._reduce_checks(rollup), "unread")

    def test_a_failure_is_red_even_beside_a_running_check(self):
        rollup = [self._run("IN_PROGRESS"), self._run("COMPLETED", "FAILURE")]
        self.assertEqual(_mod._reduce_checks(rollup), "red")

    def test_failed_conclusions_are_red(self):
        for conclusion in ("FAILURE", "TIMED_OUT", "STARTUP_FAILURE"):
            with self.subTest(conclusion=conclusion):
                self.assertEqual(
                    _mod._reduce_checks([self._run("COMPLETED", conclusion)]), "red")

    def test_unconcluded_runs_are_unread(self):
        for status, conclusion in (("QUEUED", ""), ("WAITING", ""), ("PENDING", ""),
                                   ("COMPLETED", "CANCELLED"), ("COMPLETED", "STALE"),
                                   ("COMPLETED", "ACTION_REQUIRED")):
            with self.subTest(status=status, conclusion=conclusion):
                self.assertEqual(
                    _mod._reduce_checks([self._run(status, conclusion)]), "unread")

    def test_passing_conclusions_are_green(self):
        rollup = [self._run("COMPLETED", c) for c in ("SUCCESS", "NEUTRAL", "SKIPPED")]
        self.assertEqual(_mod._reduce_checks(rollup), "green")

    @staticmethod
    def _timed(conclusion, started):
        return {"__typename": "CheckRun", "name": "c", "workflowName": "w",
                "status": "COMPLETED", "conclusion": conclusion, "startedAt": started}

    def test_a_cancelled_run_a_later_green_run_replaced_is_no_reading(self):
        for conclusion in ("SUCCESS", "NEUTRAL", "SKIPPED"):
            with self.subTest(conclusion=conclusion):
                rollup = [self._timed("CANCELLED", "2026-01-01T00:00:01Z"),
                          self._timed(conclusion, "2026-01-01T00:00:02Z")]
                self.assertEqual(_mod._reduce_checks(rollup), "green")

    def test_a_cancelled_run_that_is_the_newest_is_unread(self):
        rollup = [self._timed("SUCCESS", "2026-01-01T00:00:01Z"),
                  self._timed("CANCELLED", "2026-01-01T00:00:02Z")]
        self.assertEqual(_mod._reduce_checks(rollup), "unread")

    def test_a_failure_stays_red_whatever_ran_after_it(self):
        rollup = [self._timed("FAILURE", "2026-01-01T00:00:01Z"),
                  self._timed("SUCCESS", "2026-01-01T00:00:02Z")]
        self.assertEqual(_mod._reduce_checks(rollup), "red")

    def test_status_contexts(self):
        for state, reading in (("FAILURE", "red"), ("ERROR", "red"),
                               ("PENDING", "unread"), ("EXPECTED", "unread"),
                               ("SUCCESS", "green")):
            with self.subTest(state=state):
                self.assertEqual(_mod._reduce_checks([self._status(state)]), reading)

    def test_no_checks_is_green(self):
        self.assertEqual(_mod._reduce_checks([]), "green")
        self.assertEqual(_mod._reduce_checks(None), "green")


if __name__ == "__main__":
    unittest.main()
