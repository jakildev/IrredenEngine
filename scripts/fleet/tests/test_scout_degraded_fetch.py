"""Tests for degraded-fetch handling in fleet-state-scout.

Covers: failed fetch → last-known-good preserved + degraded marker;
clean empty fetch → not degraded; no-previous-state first-run fallback;
a `200 []` over a populated label-filtered slice held for one tick and
written through only when the next tick repeats it;
a snapshot read before the current author screen republished by neither arm;
the degraded SKIP in the scout-spawned lanes leaving pending work intact;
the half-degraded ingest lane handing over only the healthy repo's issues;
periodic claim cleanup independent of queue projection changes;
and the failed-tick log line naming where the tick failed.
"""
import importlib.machinery
import importlib.util
import json
import tempfile
import threading
import unittest
from contextlib import ExitStack
from pathlib import Path
from unittest.mock import patch

_SCRIPT = Path(__file__).parent.parent / "fleet-state-scout"
_loader = importlib.machinery.SourceFileLoader("fleet_state_scout", str(_SCRIPT))
_spec = importlib.util.spec_from_loader("fleet_state_scout", _loader)
_mod = importlib.util.module_from_spec(_spec)
_loader.exec_module(_mod)

collect_state = _mod.collect_state
STATE_FILE = _mod.STATE_FILE

_SAMPLE_PR = {"number": 42, "title": "foo", "headRefName": "feat/foo",
              "baseRefName": "master", "author": "bot", "labels": [],
              "mergeable": "MERGEABLE", "isDraft": False, "reviews": [],
              "updatedAt": "2026-06-11T00:00:00Z"}

_SAMPLE_TASK_QUEUE = {
    "open": [{"id": "#99", "title": "t", "status": " ", "model": "sonnet",
              "owner": "free", "blocked_by": "(none)", "blocked": False,
              "area": None, "effort": None, "issue": "#99"}],
    "in_progress": [],
    "done": [],
}

_SAMPLE_BACKREF = {"number": 98, "title": "late child", "epics": [7],
                   "approved": False}


class TestScoutDegradedFetch(unittest.TestCase):

    def setUp(self):
        # collect_state also fetches engine plan_review, which these tests don't
        # otherwise stub. fetch_plan_review goes through conditional_get (REST +
        # ETag cache), so leaving it live would hit the real GitHub API and
        # write the shared ~/.fleet ETag cache on every run — the same
        # hermeticity hazard as fetch_task_queue.
        # Stub it to a clean empty result so the degraded assertions below key
        # only on the fetcher each test deliberately fails.
        patcher = patch.object(_mod, "fetch_plan_review", return_value=[])
        patcher.start()
        self.addCleanup(patcher.stop)
        # Same hazard for the label-blind open-issue back-ref scan.
        patcher = patch.object(_mod, "fetch_epic_backrefs",
                               return_value=[_SAMPLE_BACKREF])
        patcher.start()
        self.addCleanup(patcher.stop)
        patcher = patch.object(_mod, "fetch_untriaged", return_value=[])
        patcher.start()
        self.addCleanup(patcher.stop)

    def _write_prev_state(self, tmp_dir, prs=None, tasks=None):
        """Write a minimal previous state.json for fallback tests."""
        state = {
            "generated_at": "2026-06-11T19:00:00Z",
            "_screened": _mod.fleet_trust.STATE_SCREEN,
            "repos": {
                "engine": {
                    "path": str(Path.home() / "src" / "IrredenEngine"),
                    "prs": prs if prs is not None else [_SAMPLE_PR],
                    "needs_plan": [],
                    "human_approved": [],
                    "closed_fleet_queued": [],
                    "recent_merged_prs": [],
                    "tasks": tasks if tasks is not None else _SAMPLE_TASK_QUEUE,
                    "epics": [],
                    "epic_backrefs": [_SAMPLE_BACKREF],
                    "untriaged": [],
                }
            },
        }
        state_file = Path(tmp_dir) / "state.json"
        state_file.write_text(json.dumps(state))
        return state_file

    def test_failed_pr_fetch_preserves_last_known_good(self):
        """fetch_prs returns None → last-known-good prs[] preserved + degraded marked."""
        with tempfile.TemporaryDirectory() as tmp:
            prev_file = self._write_prev_state(tmp)
            with patch.object(_mod, "STATE_FILE", prev_file), \
                 patch.object(_mod, "fetch_prs", return_value=None), \
                 patch.object(_mod, "fetch_needs_plan", return_value=[]), \
                 patch.object(_mod, "fetch_human_approved", return_value=[]), \
                 patch.object(_mod, "fetch_closed_fleet_queued", return_value=[]), \
                 patch.object(_mod, "fetch_recent_merged_prs", return_value=[]), \
                 patch.object(_mod, "fetch_task_queue", return_value=_SAMPLE_TASK_QUEUE), \
                 patch.object(_mod, "fetch_epics", return_value=[]), \
                 patch.object(_mod, "GAME", Path(tmp) / "no-game"):
                state = collect_state()

        self.assertIn("degraded", state)
        self.assertIn("engine.prs", state["degraded"])
        # Data preserved from previous snapshot
        self.assertEqual(state["repos"]["engine"]["prs"], [_SAMPLE_PR])

    def test_failed_epic_backrefs_fetch_preserves_last_known_good(self):
        """fetch_epic_backrefs returns None → prior back-refs kept, degraded."""
        with tempfile.TemporaryDirectory() as tmp:
            prev_file = self._write_prev_state(tmp)
            with patch.object(_mod, "STATE_FILE", prev_file), \
                 patch.object(_mod, "fetch_prs", return_value=[_SAMPLE_PR]), \
                 patch.object(_mod, "fetch_needs_plan", return_value=[]), \
                 patch.object(_mod, "fetch_human_approved", return_value=[]), \
                 patch.object(_mod, "fetch_closed_fleet_queued", return_value=[]), \
                 patch.object(_mod, "fetch_recent_merged_prs", return_value=[]), \
                 patch.object(_mod, "fetch_task_queue", return_value=_SAMPLE_TASK_QUEUE), \
                 patch.object(_mod, "fetch_epics", return_value=[]), \
                 patch.object(_mod, "fetch_epic_backrefs", return_value=None), \
                 patch.object(_mod, "GAME", Path(tmp) / "no-game"):
                state = collect_state()

        self.assertEqual(state["degraded"], ["engine.epic_backrefs"])
        self.assertEqual(state["repos"]["engine"]["epic_backrefs"],
                         [_SAMPLE_BACKREF])

    def test_clean_empty_pr_fetch_not_degraded(self):
        """fetch_prs returns [] (genuine empty) → no degraded marker."""
        with tempfile.TemporaryDirectory() as tmp:
            prev_file = self._write_prev_state(tmp)
            with patch.object(_mod, "STATE_FILE", prev_file), \
                 patch.object(_mod, "fetch_prs", return_value=[]), \
                 patch.object(_mod, "fetch_needs_plan", return_value=[]), \
                 patch.object(_mod, "fetch_human_approved", return_value=[]), \
                 patch.object(_mod, "fetch_closed_fleet_queued", return_value=[]), \
                 patch.object(_mod, "fetch_recent_merged_prs", return_value=[]), \
                 patch.object(_mod, "fetch_task_queue", return_value=_SAMPLE_TASK_QUEUE), \
                 patch.object(_mod, "fetch_epics", return_value=[]), \
                 patch.object(_mod, "GAME", Path(tmp) / "no-game"):
                state = collect_state()

        self.assertNotIn("degraded", state)
        self.assertEqual(state["repos"]["engine"]["prs"], [])

    def test_failed_task_fetch_preserves_last_known_good(self):
        """fetch_task_queue returns None → last-known-good tasks preserved + degraded marked."""
        with tempfile.TemporaryDirectory() as tmp:
            prev_file = self._write_prev_state(tmp)
            with patch.object(_mod, "STATE_FILE", prev_file), \
                 patch.object(_mod, "fetch_prs", return_value=[]), \
                 patch.object(_mod, "fetch_needs_plan", return_value=[]), \
                 patch.object(_mod, "fetch_human_approved", return_value=[]), \
                 patch.object(_mod, "fetch_closed_fleet_queued", return_value=[]), \
                 patch.object(_mod, "fetch_recent_merged_prs", return_value=[]), \
                 patch.object(_mod, "fetch_task_queue", return_value=None), \
                 patch.object(_mod, "fetch_epics", return_value=[]), \
                 patch.object(_mod, "GAME", Path(tmp) / "no-game"):
                state = collect_state()

        self.assertIn("degraded", state)
        self.assertIn("engine.tasks", state["degraded"])
        self.assertEqual(
            state["repos"]["engine"]["tasks"]["open"],
            _SAMPLE_TASK_QUEUE["open"],
        )

    def test_no_previous_state_failed_fetch_uses_empty_fallback(self):
        """First run + failed fetch → empty fallback used + degraded marked."""
        missing = Path("/tmp/__fleet_state_missing_9999.json")
        with patch.object(_mod, "STATE_FILE", missing), \
             patch.object(_mod, "fetch_prs", return_value=None), \
             patch.object(_mod, "fetch_needs_plan", return_value=[]), \
             patch.object(_mod, "fetch_human_approved", return_value=[]), \
             patch.object(_mod, "fetch_closed_fleet_queued", return_value=[]), \
             patch.object(_mod, "fetch_recent_merged_prs", return_value=[]), \
             patch.object(_mod, "fetch_task_queue", return_value=_SAMPLE_TASK_QUEUE), \
             patch.object(_mod, "fetch_epics", return_value=[]), \
             patch.object(_mod, "GAME", missing.parent / "no-game"):
            state = collect_state()

        self.assertIn("degraded", state)
        self.assertIn("engine.prs", state["degraded"])
        # No previous data → empty fallback
        self.assertEqual(state["repos"]["engine"]["prs"], [])

    def test_multiple_failed_sections_all_listed(self):
        """Multiple failed sections all appear in degraded list."""
        with tempfile.TemporaryDirectory() as tmp:
            prev_file = self._write_prev_state(tmp)
            with patch.object(_mod, "STATE_FILE", prev_file), \
                 patch.object(_mod, "fetch_prs", return_value=None), \
                 patch.object(_mod, "fetch_needs_plan", return_value=None), \
                 patch.object(_mod, "fetch_human_approved", return_value=[]), \
                 patch.object(_mod, "fetch_closed_fleet_queued", return_value=[]), \
                 patch.object(_mod, "fetch_recent_merged_prs", return_value=[]), \
                 patch.object(_mod, "fetch_task_queue", return_value=_SAMPLE_TASK_QUEUE), \
                 patch.object(_mod, "fetch_epics", return_value=[]), \
                 patch.object(_mod, "GAME", Path(tmp) / "no-game"):
                state = collect_state()

        self.assertIn("engine.prs", state["degraded"])
        self.assertIn("engine.needs_plan", state["degraded"])

    def test_no_failures_no_degraded_key(self):
        """All fetches succeed → no 'degraded' key at all."""
        with tempfile.TemporaryDirectory() as tmp:
            prev_file = self._write_prev_state(tmp)
            with patch.object(_mod, "STATE_FILE", prev_file), \
                 patch.object(_mod, "fetch_prs", return_value=[_SAMPLE_PR]), \
                 patch.object(_mod, "fetch_needs_plan", return_value=[]), \
                 patch.object(_mod, "fetch_human_approved", return_value=[]), \
                 patch.object(_mod, "fetch_closed_fleet_queued", return_value=[]), \
                 patch.object(_mod, "fetch_recent_merged_prs", return_value=[]), \
                 patch.object(_mod, "fetch_task_queue", return_value=_SAMPLE_TASK_QUEUE), \
                 patch.object(_mod, "fetch_epics", return_value=[]), \
                 patch.object(_mod, "GAME", Path(tmp) / "no-game"):
                state = collect_state()

        self.assertNotIn("degraded", state)


_SAMPLE_EPIC = {"number": 7, "title": "umbrella", "labels": ["fleet:epic"],
                "checklist": [], "managed": True}
_SAMPLE_ISSUE = {"number": 8, "title": "issue", "labels": []}

# Every fetcher collect_state fans out, with the clean value each test
# starts from; a test overrides the one slice it drives.
_CLEAN_FETCHERS = {
    "fetch_prs": [_SAMPLE_PR],
    "fetch_needs_plan": [],
    "fetch_human_approved": [],
    "fetch_closed_fleet_queued": [],
    "fetch_recent_merged_prs": [],
    "fetch_task_queue": _SAMPLE_TASK_QUEUE,
    "fetch_epics": [],
    "fetch_epic_backrefs": [],
    "fetch_untriaged": [],
}


class _CollectHarness(unittest.TestCase):
    def setUp(self):
        for patcher in (patch.object(_mod, "fetch_plan_review", return_value=[]),
                        patch.object(_mod, "FETCH_SUBMIT_GAP_SECONDS", 0)):
            patcher.start()
            self.addCleanup(patcher.stop)

    def _prev_state(self, tmp, held_empty=None, **fields):
        repo = {
            "path": str(Path.home() / "src" / "IrredenEngine"),
            "prs": [_SAMPLE_PR],
            "needs_plan": [],
            "plan_review": [],
            "human_approved": [],
            "closed_fleet_queued": [],
            "recent_merged_prs": [],
            "tasks": _SAMPLE_TASK_QUEUE,
            "epics": [],
            "epic_backrefs": [],
            "untriaged": [],
        }
        repo.update(fields)
        state = {"generated_at": "2026-09-16T14:00:00Z", "repos": {"engine": repo},
                 "_screened": _mod.fleet_trust.STATE_SCREEN}
        if held_empty:
            state["held_empty"] = list(held_empty)
        state_file = Path(tmp) / "state.json"
        state_file.write_text(json.dumps(state))
        return state_file

    def _collect(self, prev_file, logs=None, **overrides):
        fetchers = dict(_CLEAN_FETCHERS)
        fetchers.update(overrides)
        with ExitStack() as es:
            es.enter_context(patch.object(_mod, "STATE_FILE", prev_file))
            es.enter_context(
                patch.object(_mod, "GAME", prev_file.parent / "no-game"))
            for name, value in fetchers.items():
                es.enter_context(patch.object(_mod, name, return_value=value))
            if logs is not None:
                es.enter_context(patch.object(
                    _mod, "log", lambda msg, *a, **kw: logs.append(str(msg))))
            return collect_state()


class TestPlannableSinceCarry(_CollectHarness):
    """A fresh needs_plan fetch takes each issue's wait stamp from the last
    snapshot; a failed one keeps the snapshot's records, stamps included."""

    STAMP = "2026-09-16T09:00:00Z"

    def _rows(self, fetched):
        with tempfile.TemporaryDirectory() as tmp:
            prev = self._prev_state(tmp, needs_plan=[
                dict(_SAMPLE_ISSUE, blocked=False, plannable_since=self.STAMP)])
            state = self._collect(prev, logs=[], fetch_needs_plan=fetched)
        return {row["number"]: row.get("plannable_since")
                for row in state["repos"]["engine"]["needs_plan"]}

    def test_fresh_fetch_carries_the_stamp_by_issue_number(self):
        self.assertEqual(self._rows([dict(_SAMPLE_ISSUE, body=""),
                                     dict(_SAMPLE_ISSUE, number=9, body="")]),
                         {8: self.STAMP, 9: None})

    def test_failed_fetch_keeps_the_stamp(self):
        self.assertEqual(self._rows(None), {8: self.STAMP})


class TestTransientEmptyHold(_CollectHarness):
    """A `200 []` over a populated slice is held for one tick.

    `_rest_list` returns None only on a poll failure, so a label-filtered list
    that answers `200 []` while the last snapshot held rows was written through
    as a clean empty — purging the umbrellas' detail caches and firing the
    epic-steward edge on a snapshot that had not changed. The only signal that
    separates that transient from a genuinely emptied label set is the
    non-empty → empty transition itself, so collect_state holds last-known-good
    for that tick and accepts the empty when the next tick repeats it.
    """

    def test_slice_is_empty_shapes(self):
        empty_tasks = {"open": [], "in_progress": [], "done": [], "plan_gated": []}
        self.assertTrue(_mod._slice_is_empty("epics", []))
        self.assertFalse(_mod._slice_is_empty("epics", [_SAMPLE_EPIC]))
        self.assertTrue(_mod._slice_is_empty("tasks", empty_tasks))
        # `done` is filled after the fetch, so it never makes the slice non-empty.
        self.assertTrue(_mod._slice_is_empty(
            "tasks", dict(empty_tasks, done=[{"id": "#1"}])))
        self.assertFalse(_mod._slice_is_empty(
            "tasks", dict(empty_tasks, plan_gated=[99])))

    def test_retained_ledger_cannot_replace_a_disappearing_pr(self):
        epic = dict(_SAMPLE_EPIC, pending_proposal=51, checklist=[{"number": 99, "checked": False}])
        pr = dict(_SAMPLE_PR, labels=["fleet:design-proposed"], headRefName="claude/99-work")
        for unavailable in (None, []):
            with self.subTest(unavailable=unavailable), tempfile.TemporaryDirectory() as tmp:
                prev = self._prev_state(tmp, epics=[epic], prs=[pr])
                state = self._collect(prev, fetch_epics=unavailable, fetch_prs=[])
                self.assertEqual(state["degraded"], ["engine.epics"])
                self.assertEqual(state["repos"]["engine"]["prs"], [])
                self.assertEqual(state["repos"]["engine"]["epics"][0]["pending_proposal"], 51)
                self.assertEqual(_mod.project_epic_steward(state), [])
                prev.write_text(json.dumps(state))
                cleared = dict(epic)
                del cleared["pending_proposal"]
                fresh = self._collect(prev, fetch_epics=[cleared], fetch_prs=[])
                self.assertEqual(_mod.project_epic_steward(fresh), [])
                pending = self._collect(prev, fetch_epics=[epic], fetch_prs=[])
                self.assertEqual(_mod.project_epic_steward(pending), [
                    {"kind": "design", "op": "distribute", "repo": "engine",
                     "epic": 7, "proposal": 51}])

    def test_empty_over_populated_epics_is_held_and_degraded(self):
        with tempfile.TemporaryDirectory() as tmp:
            prev = self._prev_state(tmp, epics=[_SAMPLE_EPIC])
            logs = []
            state = self._collect(prev, logs=logs, fetch_epics=[])

        self.assertEqual(state["repos"]["engine"]["epics"], [_SAMPLE_EPIC])
        self.assertEqual(state["degraded"], ["engine.epics"])
        self.assertEqual(state["held_empty"], ["engine.epics"])
        self.assertTrue(any(
            ln.startswith("degraded: preserving last-known-good for engine.epics")
            for ln in logs), logs)

    def test_repeated_empty_on_next_tick_is_written_through(self):
        """The genuinely-empty arm: the confirmation tick writes []."""
        with tempfile.TemporaryDirectory() as tmp:
            prev = self._prev_state(tmp, epics=[_SAMPLE_EPIC],
                                    held_empty=["engine.epics"])
            state = self._collect(prev, fetch_epics=[])

        self.assertEqual(state["repos"]["engine"]["epics"], [])
        self.assertNotIn("degraded", state)
        self.assertNotIn("held_empty", state)

    def test_recovered_list_on_next_tick_clears_the_hold(self):
        with tempfile.TemporaryDirectory() as tmp:
            prev = self._prev_state(tmp, epics=[_SAMPLE_EPIC],
                                    held_empty=["engine.epics"])
            fresh = [dict(_SAMPLE_EPIC, title="renamed")]
            state = self._collect(prev, fetch_epics=fresh)

        self.assertEqual(state["repos"]["engine"]["epics"], fresh)
        self.assertNotIn("degraded", state)
        self.assertNotIn("held_empty", state)

    def test_held_slice_is_byte_identical_to_the_previous_snapshot(self):
        """No lane edge fires on the held tick: the projected input is the
        prior slice verbatim, so every stable_hash(projector(state)) repeats."""
        epics = [_SAMPLE_EPIC, dict(_SAMPLE_EPIC, number=9, title="second")]
        with tempfile.TemporaryDirectory() as tmp:
            prev = self._prev_state(tmp, epics=epics)
            state = self._collect(prev, fetch_epics=[])

        self.assertEqual(_mod.stable_hash(state["repos"]["engine"]["epics"]),
                         _mod.stable_hash(epics))

    def test_every_label_list_field_takes_the_hold(self):
        for fetcher, field in (("fetch_needs_plan", "needs_plan"),
                               ("fetch_human_approved", "human_approved"),
                               ("fetch_epics", "epics"),
                               ("fetch_epic_backrefs", "epic_backrefs"),
                               ("fetch_untriaged", "untriaged")):
            with self.subTest(field=field), \
                 tempfile.TemporaryDirectory() as tmp:
                prev = self._prev_state(tmp, **{field: [_SAMPLE_ISSUE]})
                state = self._collect(prev, **{fetcher: []})
                self.assertEqual(state["repos"]["engine"][field], [_SAMPLE_ISSUE])
                self.assertEqual(state["degraded"], [f"engine.{field}"])

    def test_tasks_dict_empty_shape_is_held(self):
        """The tasks slice's empty shape is the four-bucket dict, not []."""
        empty_tasks = {"open": [], "in_progress": [], "done": [],
                       "plan_gated": []}
        with tempfile.TemporaryDirectory() as tmp:
            prev = self._prev_state(tmp)
            state = self._collect(prev, fetch_task_queue=empty_tasks)

        self.assertEqual(state["repos"]["engine"]["tasks"]["open"],
                         _SAMPLE_TASK_QUEUE["open"])
        self.assertEqual(state["degraded"], ["engine.tasks"])
        self.assertEqual(state["held_empty"], ["engine.tasks"])

    def test_tasks_with_only_plan_gated_rows_is_not_empty(self):
        """A queue whose every row is plan-gated still fetched rows."""
        gated_only = {"open": [], "in_progress": [], "done": [],
                      "plan_gated": [99]}
        with tempfile.TemporaryDirectory() as tmp:
            prev = self._prev_state(tmp)
            state = self._collect(prev, fetch_task_queue=gated_only)

        self.assertEqual(state["repos"]["engine"]["tasks"], gated_only)
        self.assertNotIn("degraded", state)

    def test_empty_over_empty_is_not_held(self):
        with tempfile.TemporaryDirectory() as tmp:
            prev = self._prev_state(tmp, epics=[])
            state = self._collect(prev, fetch_epics=[])

        self.assertEqual(state["repos"]["engine"]["epics"], [])
        self.assertNotIn("degraded", state)
        self.assertNotIn("held_empty", state)

    def test_first_run_empty_is_written_through(self):
        missing = Path("/tmp/__fleet_state_missing_3459.json")
        state = self._collect(missing, fetch_epics=[])

        self.assertEqual(state["repos"]["engine"]["epics"], [])
        self.assertNotIn("degraded", state)

    def test_errored_fetch_after_a_hold_keeps_the_errored_arm(self):
        """The errored arm is untouched: None still preserves + degrades, and it
        does not count as the confirming empty."""
        with tempfile.TemporaryDirectory() as tmp:
            prev = self._prev_state(tmp, epics=[_SAMPLE_EPIC],
                                    held_empty=["engine.epics"])
            state = self._collect(prev, fetch_epics=None)

        self.assertEqual(state["repos"]["engine"]["epics"], [_SAMPLE_EPIC])
        self.assertEqual(state["degraded"], ["engine.epics"])
        self.assertNotIn("held_empty", state)

    def test_prs_keep_the_single_tick_genuine_empty_contract(self):
        """The open-PR set is read through its own change-detector + GraphQL
        path and empties routinely; it is deliberately not held."""
        with tempfile.TemporaryDirectory() as tmp:
            prev = self._prev_state(tmp)
            state = self._collect(prev, fetch_prs=[])

        self.assertEqual(state["repos"]["engine"]["prs"], [])
        self.assertNotIn("degraded", state)


class TestSnapshotFromBeforeTheScreen(_CollectHarness):
    """A section carries no word on who wrote its text, so one read before the
    current author screen is never republished."""

    _TEXT = "OUTSIDE_TEXT"
    _ISSUE = {"number": 8, "title": _TEXT, "body": _TEXT, "labels": []}
    _EMPTY_TASKS = {"open": [], "in_progress": [], "done": [], "plan_gated": []}
    _FETCHER = {"prs": "fetch_prs", "tasks": "fetch_task_queue",
                "needs_plan": "fetch_needs_plan", "plan_review": "fetch_plan_review",
                "human_approved": "fetch_human_approved",
                "closed_fleet_queued": "fetch_closed_fleet_queued",
                "recent_merged_prs": "fetch_recent_merged_prs",
                "epics": "fetch_epics", "epic_backrefs": "fetch_epic_backrefs",
                "untriaged": "fetch_untriaged"}

    def _populated(self, field):
        if field == "tasks":
            return dict(self._EMPTY_TASKS, open=[{"id": "#8", "title": self._TEXT}])
        if field == "prs":
            return [dict(_SAMPLE_PR, reviews=[{"author": "x", "body": self._TEXT}])]
        return [self._ISSUE]

    def _empty(self, field):
        return self._EMPTY_TASKS if field == "tasks" else []

    def _restamp(self, prev, stamp):
        state = json.loads(prev.read_text())
        state.pop("_screened")
        if stamp is not None:
            state["_screened"] = stamp
        prev.write_text(json.dumps(state))

    def _tick(self, field, result, stamp=None):
        with tempfile.TemporaryDirectory() as tmp:
            prev = self._prev_state(tmp, **{field: self._populated(field)})
            self._restamp(prev, stamp)
            state = self._collect(prev, logs=[], **{self._FETCHER[field]: result})
            prev.write_text(json.dumps(state))
            following = self._collect(prev, logs=[], **{self._FETCHER[field]: result})
        return state, following

    def test_a_failed_fetch_publishes_an_empty_degraded_section(self):
        for field in self._FETCHER:
            for stamp in (None, _mod.fleet_trust.STATE_SCREEN - 1):
                with self.subTest(field=field, stamp=stamp):
                    state, _ = self._tick(field, None, stamp)
                    self.assertNotIn(self._TEXT, json.dumps(state))
                    self.assertEqual(state["repos"]["engine"][field], self._empty(field))
                    self.assertEqual(state["degraded"], [f"engine.{field}"])

    def test_an_unconfirmed_empty_is_degraded_for_one_tick(self):
        for field in _mod.HOLD_EMPTY_FIELDS:
            with self.subTest(field=field):
                state, following = self._tick(field, self._empty(field))
                self.assertNotIn(self._TEXT, json.dumps(state))
                self.assertEqual(state["degraded"], [f"engine.{field}"])
                self.assertEqual(state["held_empty"], [f"engine.{field}"])
                self.assertNotIn("degraded", following)

    def _unchanged_pr_tick(self, stamp, fresh):
        """One tick whose open-PR change-detector answers 304, over a snapshot
        of current-schema PR records stamped `stamp`. `fresh` is what the
        GraphQL list returns. Returns the state and the GraphQL call count."""
        prior = [dict(row, schema=_mod.PR_RECORD_SCHEMA) for row in self._populated("prs")]
        calls = []

        def graphql(repo, keep=None):
            calls.append(repo)
            return fresh

        with tempfile.TemporaryDirectory() as tmp, \
             patch.object(_mod, "conditional_get", return_value=(False, None)), \
             patch.object(_mod, "_fetch_prs_graphql", graphql), \
             patch.object(_mod, "_prs_refetch_pending", set()), \
             patch.object(_mod, "_mergeable_requery_ticks", {}), \
             patch.dict(_CLEAN_FETCHERS):
            del _CLEAN_FETCHERS["fetch_prs"]
            prev = self._prev_state(tmp, prs=prior)
            self._restamp(prev, stamp)
            state = self._collect(prev, logs=[])
        return state, len(calls)

    def test_an_unchanged_pr_list_is_fetched_again(self):
        fresh = [dict(_SAMPLE_PR, schema=_mod.PR_RECORD_SCHEMA)]
        for stamp in (None, _mod.fleet_trust.STATE_SCREEN - 1):
            with self.subTest(stamp=stamp):
                state, calls = self._unchanged_pr_tick(stamp, fresh)
                self.assertEqual(calls, 1)
                self.assertNotIn(self._TEXT, json.dumps(state))
                self.assertEqual([pr["number"] for pr in state["repos"]["engine"]["prs"]], [42])
                self.assertNotIn("degraded", state)

    def test_an_unchanged_pr_list_that_cannot_be_fetched_is_empty_and_degraded(self):
        state, calls = self._unchanged_pr_tick(None, None)
        self.assertEqual(calls, 1)
        self.assertEqual(state["repos"]["engine"]["prs"], [])
        self.assertEqual(state["degraded"], ["engine.prs"])

    def test_an_unchanged_pr_list_from_a_screened_snapshot_is_reused(self):
        state, calls = self._unchanged_pr_tick(_mod.fleet_trust.STATE_SCREEN, None)
        self.assertEqual(calls, 0)
        self.assertIn(self._TEXT, json.dumps(state))

    def test_every_snapshot_is_stamped(self):
        with tempfile.TemporaryDirectory() as tmp:
            state = self._collect(self._prev_state(tmp))
        self.assertTrue(_mod.fleet_trust.is_state_screened(state))


class _ScoutTickHarness:
    """One hermetic `tick_once()` driver shared by both edge-consumption suites.

    Not a TestCase — mixed into the two suites that use it so the harness
    exists once. `popen` and `logs` are optional because only the
    spawn-failure suite needs to make Popen raise and read back the emitted
    log lines.
    """

    def setUp(self):
        # The spawn-failure streak is a module global (the scout is a loop), so
        # it has to be reset or a streak leaks into the next test. getattr, not
        # a bare attribute: this mixin also drives the pre-existing degraded-skip
        # cases, and those must still pass against a scout tree that predates
        # this attribute so the positive control scores THIS change's tests
        # rather than an import-time break.
        streak = getattr(_mod, "_spawn_fail_streak", None)
        if streak is not None:
            streak.clear()
            self.addCleanup(streak.clear)

    def _tick(self, tmp, projection, degraded, spawns, popen=None, logs=None,
              served=False, game_dir=None, master_ci=None, repos=None,
              projectors=None):
        """Run one tick_once() against a hermetic state dir.

        `spawns` accumulates each subprocess.Popen argv so a caller can count
        real spawns per lane. `popen` overrides the recorder (used to raise).
        `logs`, when given, accumulates the tick's log lines. `served` drives
        the follower arm (`authoritative = not served`), and `game_dir` stands
        in for a present game clone. `master_ci` is None for every suite that
        does not test the master-CI lane, which is then replaced by a no-op so
        no tick reaches the real `gh`; the master-CI suite passes
        `(gh_run, workflows)` to mock `fleet_github.run` and the workflow
        listing instead. `degraded` is True for the engine alone, or the list
        of degraded fields. `repos` seeds the built state's repos and
        `projectors` replaces the two fixed-projection lanes, for a suite that
        runs a real projector over the tick's state. Returns nothing —
        assertions read those lists and the seen-hash files under tmp.
        """
        state = {"generated_at": "2026-08-08T00:00:00Z", "repos": repos or {}}
        if degraded:
            state["degraded"] = (
                ["engine.tasks"] if degraded is True else list(degraded))
        # write_atomic keeps its temp beside the target, so every directory it
        # writes into has to exist (production creates these at startup).
        for sub in ("seen-hashes", "triggers", "projections", "alerts"):
            (Path(tmp) / sub).mkdir(exist_ok=True)

        def _popen(argv, *a, **kw):
            spawns.append(argv)
            return None

        def _log(msg, *a, **kw):
            if logs is not None:
                logs.append(str(msg))

        # Both lanes are keyed on role name, so a two-entry PROJECTORS dict
        # exercises exactly the branches under test and nothing else.
        projectors = projectors or {
            "queue-manager": lambda _s: projection,
            "queue-manager-ingest": lambda _s: projection,
        }
        with ExitStack() as es:
            p = es.enter_context
            p(patch.object(_mod, "STATE_FILE", Path(tmp) / "state.json"))
            p(patch.object(_mod, "SEEN_DIR", Path(tmp) / "seen-hashes"))
            p(patch.object(_mod, "TRIGGERS_DIR", Path(tmp) / "triggers"))
            p(patch.object(_mod, "PROJECTIONS_DIR", Path(tmp) / "projections"))
            p(patch.object(_mod, "DEGRADED_OWED_DIR", Path(tmp) / "degraded-owed"))
            # Keep the alert file out of the real ~/.fleet/alerts.
            p(patch.object(_mod, "_alerts_dir", lambda: Path(tmp) / "alerts"))
            p(patch.object(_mod, "PROJECTORS", projectors))
            p(patch.object(_mod, "SLICERS", {}))
            p(patch.object(_mod, "GAME", game_dir or Path(tmp) / "no-game"))
            p(patch.object(_mod, "build_state", return_value=(state, served)))
            p(patch.object(_mod.subprocess, "Popen", popen or _popen))
            p(patch.object(_mod, "log", _log))
            if master_ci is None:
                # create=True: a scout tree that predates the lane has no such
                # attribute, and the older cases must still run against it.
                p(patch.object(_mod, "run_master_ci_lane", create=True))
            else:
                gh_run, workflows = master_ci
                p(patch.object(_mod.fleet_github, "run", gh_run))
                p(patch.object(_mod, "_master_ci_workflows", return_value=workflows))
            for fn in ("_refresh_gh_token", "sample_github_rate_limit",
                       "refresh_all_details", "_populate_done_tasks",
                       "resolve_blocked_by",
                       "resolve_human_approved_blockers",
                       "resolve_needs_plan_blocked_by", "resolve_epic_children",
                       "enrich_inflight_pr_tasks", "enrich_stackable_blocker_prs"):
                p(patch.object(_mod, fn))
            # Its own suite drives it; here it would reach the real gh.
            p(patch.object(_mod, "enrich_pending_reviews", create=True))
            _mod.tick_once()

    @staticmethod
    def _ingest_spawns(spawns):
        return [a for a in spawns if any("fleet-queue-ingest" in str(x) for x in a)]

    @staticmethod
    def _cleanup_spawns(spawns):
        return [a for a in spawns if any("cleanup" in str(x) for x in a)]

    def _seen(self, tmp, role):
        f = Path(tmp) / "seen-hashes" / role
        return f.read_text().strip() if f.exists() else None

    def _alert(self, tmp, lane):
        f = Path(tmp) / "alerts" / f"state-scout-spawn-{lane}"
        return f.read_text() if f.exists() else None


class TestDegradedSkipPreservesEdge(_ScoutTickHarness, unittest.TestCase):
    """The degraded skip must NOT consume the projection edge.

    `queue-manager` reconcile and `queue-manager-ingest` inline their own hash
    compare instead of routing through update_role_trigger. Recording the
    seen-hash before the degraded check would drop the work permanently: the
    next tick would compare equal and skip. Periodic cleanup has the same
    contract for its deadline marker.
    """

    def test_degraded_skip_spawns_nothing_and_leaves_hash_unwritten(self):
        with tempfile.TemporaryDirectory() as tmp:
            spawns = []
            self._tick(tmp, ["issue-1"], degraded=True, spawns=spawns)

            self.assertEqual(self._ingest_spawns(spawns), [])
            self.assertEqual(self._cleanup_spawns(spawns), [])
            # The edge must still be pending — an unwritten hash is what makes
            # the next clean tick re-fire.
            self.assertIsNone(self._seen(tmp, "queue-manager-ingest"))
            self.assertIsNone(self._seen(tmp, "queue-manager"))

    def test_edge_survives_degraded_tick_and_fires_on_recovery(self):
        """The regression: SAME projection, degraded then clean → still fires."""
        with tempfile.TemporaryDirectory() as tmp:
            spawns = []
            self._tick(tmp, ["issue-1"], degraded=True, spawns=spawns)
            self.assertEqual(self._ingest_spawns(spawns), [])

            self._tick(tmp, ["issue-1"], degraded=False, spawns=spawns)
            self.assertEqual(len(self._ingest_spawns(spawns)), 1)
            self.assertEqual(len(self._cleanup_spawns(spawns)), 1)
            self.assertIsNotNone(self._seen(tmp, "queue-manager-ingest"))

    def test_clean_change_spawns_and_writes_hash(self):
        """Control: the non-degraded path is unchanged."""
        with tempfile.TemporaryDirectory() as tmp:
            spawns = []
            self._tick(tmp, ["issue-1"], degraded=False, spawns=spawns)

            self.assertEqual(len(self._ingest_spawns(spawns)), 1)
            self.assertIsNotNone(self._seen(tmp, "queue-manager-ingest"))
            # Unchanged projection on the next tick must NOT re-fire.
            self._tick(tmp, ["issue-1"], degraded=False, spawns=spawns)
            self.assertEqual(len(self._ingest_spawns(spawns)), 1)

    def test_persistent_degradation_yields_exactly_one_spawn_on_recovery(self):
        """N degraded ticks spawn nothing; recovery spawns once, not N times."""
        with tempfile.TemporaryDirectory() as tmp:
            spawns = []
            for _ in range(3):
                self._tick(tmp, ["issue-1"], degraded=True, spawns=spawns)
            self.assertEqual(self._ingest_spawns(spawns), [])

            self._tick(tmp, ["issue-1"], degraded=False, spawns=spawns)
            self.assertEqual(len(self._ingest_spawns(spawns)), 1)


class TestHalfDegradedIngest(_ScoutTickHarness, unittest.TestCase):
    """One repo held, the other ingested, through the real projector and slicer.

    The lane hashes the projector's flat list and hands over the slicer's dict,
    so a fixed projection would hide a mix-up of the two shapes.
    """

    LANE = "queue-manager-ingest"
    KEYS = ("pending_issues", "unblock_issues", "retract_issues")
    AFTER = "role-after-ingest"

    @staticmethod
    def _repo(base):
        """A repo state with one candidate in each arm of the ingest set."""
        return {
            "human_approved": [{"number": base + 1, "title": "t",
                                "labels": ["human:approved"]}],
            "tasks": {
                "open": [{"issue": f"#{base + 2}", "blocked": True,
                          "blocked_by": "(none)"}],
                "in_progress": [],
                "plan_gated": [base + 3],
            },
        }

    def _run(self, tmp, degraded, spawns, envs):
        game = Path(tmp) / "game"
        (game / ".git").mkdir(parents=True, exist_ok=True)

        def _popen(argv, *a, env=None, **kw):
            spawns.append(argv)
            if self._ingest_spawns([argv]):
                envs.append(env)

        self._tick(
            tmp, None, degraded=degraded, spawns=spawns, popen=_popen,
            game_dir=game, repos={"engine": self._repo(100), "game": self._repo(200)},
            projectors={self.LANE: _mod.project_queue_manager_ingest,
                        self.AFTER: lambda _s: ["item"]})

    def test_only_the_healthy_repos_issues_are_handed_over(self):
        for field, healthy, base in (("game.plan_review", "engine", 100),
                                     ("engine.plan_review", "game", 200)):
            with self.subTest(degraded=field), tempfile.TemporaryDirectory() as tmp:
                spawns, envs = [], []
                self._run(tmp, [field], spawns, envs)

                self.assertEqual(len(envs), 1, "the healthy half is ingested")
                handed = json.loads(
                    Path(envs[0]["FLEET_INGEST_PROJECTION"]).read_text())
                self.assertEqual(
                    {key: [(row["repo"], row["number"]) for row in handed[key]]
                     for key in self.KEYS},
                    {key: [(healthy, base + n)]
                     for n, key in enumerate(self.KEYS, start=1)})
                self.assertTrue((Path(tmp) / "triggers" / self.AFTER).exists(),
                                "the roles after the lane still run")

    def test_held_repo_is_ingested_on_its_next_healthy_tick(self):
        with tempfile.TemporaryDirectory() as tmp:
            spawns, envs = [], []
            self._run(tmp, ["game.plan_review"], spawns, envs)
            self._run(tmp, [], spawns, envs)
            self.assertEqual(len(envs), 2, "owed, on an unchanged projection")
            self.assertIsNone(envs[1], "a healthy tick reads the full slice")
            self._run(tmp, [], spawns, envs)
            self.assertEqual(len(envs), 2, "settled")


class TestTickFailureLine(unittest.TestCase):
    """The daemon loop's only record of a failed tick is one log line."""

    def _failed_tick_line(self, tick):
        """Run the real main() loop for one tick of `tick`."""
        logs = []
        stop = threading.Event()

        def _tick():
            stop.set()
            tick()

        with tempfile.TemporaryDirectory() as tmp, ExitStack() as es:
            p = es.enter_context
            root = Path(tmp)
            for name in ("STATE_DIR", "SEEN_DIR", "TRIGGERS_DIR", "PROJECTIONS_DIR",
                         "PRS_DIR", "DIFFS_DIR", "ISSUES_DIR", "ETAG_DIR", "ENGINE"):
                p(patch.object(_mod, name, root))
            p(patch.object(_mod, "SHUTDOWN_FLAG", root / "no-shutdown"))
            p(patch.object(_mod, "TERMINATE", stop))
            p(patch.object(_mod, "POLL_CFG", None))
            p(patch.object(_mod, "LEADER_SERVER", None))
            p(patch.object(_mod.fleet_poll_topology, "read_poll_config"))
            p(patch.object(_mod.fleet_poll_topology, "start_leader_server",
                           return_value=None))
            for name in ("write_pid_file", "cleanup_pid_file", "check_source_reload"):
                p(patch.object(_mod, name))
            p(patch.object(_mod.signal, "signal"))
            p(patch.object(_mod.sys, "argv", ["fleet-state-scout"]))
            p(patch.object(_mod, "log", lambda msg: logs.append(str(msg))))
            p(patch.object(_mod, "tick_once", _tick))
            _mod.main()
        lines = [line for line in logs if line.startswith("tick failed:")]
        self.assertEqual(len(lines), 1, logs)
        return lines[0]

    def test_line_names_the_exception_type_and_the_raising_function(self):
        def innermost():
            raise AttributeError("no such\nattribute")

        def tick():
            innermost()

        line = self._failed_tick_line(tick)
        self.assertIn("AttributeError", line)
        self.assertIn("innermost", line)
        self.assertRegex(line, r"test_scout_degraded_fetch\.py:\d+")
        self.assertIn("no such attribute", line, "one line, message kept")
        self.assertNotIn("\n", line)


class TestPeriodicClaimCleanup(_ScoutTickHarness, unittest.TestCase):
    """Cleanup must not depend on a queue-manager projection edge."""

    def test_unchanged_projection_reaps_again_after_interval(self):
        with tempfile.TemporaryDirectory() as tmp:
            spawns = []
            self._tick(tmp, ["issue-1"], degraded=False, spawns=spawns)
            self.assertEqual(len(self._cleanup_spawns(spawns)), 1)

            self._tick(tmp, ["issue-1"], degraded=False, spawns=spawns)
            self.assertEqual(len(self._cleanup_spawns(spawns)), 1)

            marker = Path(tmp) / "seen-hashes" / _mod.CLAIM_CLEANUP_MARKER_NAME
            marker.write_text(
                f"{int(marker.read_text()) - _mod.CLAIM_CLEANUP_INTERVAL_SECONDS}\n"
            )
            self._tick(tmp, ["issue-1"], degraded=False, spawns=spawns)

            self.assertEqual(
                len(self._cleanup_spawns(spawns)), 2,
                "elapsed cleanup cadence must fire with an unchanged projection",
            )


def _raising_popen(attempts, exc=None):
    """A Popen that records the attempt, then fails the way a real host does.

    EAGAIN is the observed production shape (fork refused under many-pane
    load); FileNotFoundError during an install window is the other.
    """
    err = exc or OSError(35, "Resource temporarily unavailable")

    def _p(argv, *a, **kw):
        attempts.append(argv)
        raise err
    return _p


def _partial_popen(attempts, spawns, fail_when):
    """Succeed for some argvs and raise for others — the queue-manager lane
    fires several commands per firing, so partial failure is reachable."""
    def _p(argv, *a, **kw):
        attempts.append(argv)
        if any(fail_when in str(x) for x in argv):
            raise OSError(35, "Resource temporarily unavailable")
        spawns.append(argv)
        return None
    return _p


class TestSpawnFailurePreservesEdge(_ScoutTickHarness, unittest.TestCase):
    """A FAILED SPAWN must not consume the projection edge either.

    The seen-hash write sits below the `degraded` guard but above
    `subprocess.Popen`, and both lanes swallow a spawn failure with a bare
    log — so a tick whose spawn raised must not record the hash and drop the
    work permanently. Reachable in production two ways: EAGAIN when fork is
    refused under many-pane load, and FileNotFoundError during an
    install/upgrade window where _fleet_script_argv's target is briefly
    absent.
    """

    def test_failed_spawn_leaves_hash_unwritten_both_lanes(self):
        """Neither lane may stamp its seen-hash when the spawn raised."""
        with tempfile.TemporaryDirectory() as tmp:
            spawns, attempts = [], []
            self._tick(tmp, ["issue-1"], degraded=False, spawns=spawns,
                       popen=_raising_popen(attempts))

            # It genuinely tried — this is a failed spawn, not a skipped lane.
            self.assertTrue(attempts)
            # ...and nothing actually started.
            self.assertEqual(spawns, [])
            # The edge must still be pending for BOTH lanes.
            self.assertIsNone(self._seen(tmp, "queue-manager-ingest"))
            self.assertIsNone(self._seen(tmp, "queue-manager"))
            self.assertIsNone(
                self._seen(tmp, _mod.CLAIM_CLEANUP_MARKER_NAME))

    def test_edge_survives_failed_spawn_and_fires_once_on_recovery(self):
        """The regression: SAME projection, failing then healthy → still fires,
        exactly once per lane."""
        with tempfile.TemporaryDirectory() as tmp:
            spawns, attempts = [], []
            self._tick(tmp, ["issue-1"], degraded=False, spawns=spawns,
                       popen=_raising_popen(attempts))
            self.assertEqual(spawns, [])

            self._tick(tmp, ["issue-1"], degraded=False, spawns=spawns)
            self.assertEqual(len(self._ingest_spawns(spawns)), 1)
            self.assertEqual(len(self._cleanup_spawns(spawns)), 1)
            self.assertIsNotNone(self._seen(tmp, "queue-manager-ingest"))
            self.assertIsNotNone(self._seen(tmp, "queue-manager"))

            # And the recovered edge is properly consumed — no re-fire.
            self._tick(tmp, ["issue-1"], degraded=False, spawns=spawns)
            self.assertEqual(len(self._ingest_spawns(spawns)), 1)
            self.assertEqual(len(self._cleanup_spawns(spawns)), 1)

    def test_persistent_spawn_failure_then_recovery_spawns_once(self):
        """N failing ticks spawn nothing; recovery spawns once, not N times."""
        with tempfile.TemporaryDirectory() as tmp:
            spawns, attempts = [], []
            for _ in range(3):
                self._tick(tmp, ["issue-1"], degraded=False, spawns=spawns,
                           popen=_raising_popen(attempts))
            self.assertEqual(spawns, [])

            self._tick(tmp, ["issue-1"], degraded=False, spawns=spawns)
            self.assertEqual(len(self._ingest_spawns(spawns)), 1)

    def test_partial_sweep_failure_leaves_hash_unwritten_and_reruns_all(self):
        """queue-manager fires several commands; the stated rule is all-or-none.

        `cleanup --gh` spawning fine while `reconcile` fails must still leave the
        edge pending — the next tick re-runs the whole (idempotent) set.
        """
        with tempfile.TemporaryDirectory() as tmp:
            spawns, attempts = [], []
            self._tick(tmp, ["issue-1"], degraded=False, spawns=spawns,
                       popen=_partial_popen(attempts, spawns, "reconcile"))

            # The non-failing command did start...
            self.assertTrue(spawns)
            self.assertEqual(len(self._cleanup_spawns(spawns)), 1)
            # ...but the failing one means both progress markers stay pending.
            self.assertIsNone(self._seen(tmp, "queue-manager"))
            self.assertIsNone(
                self._seen(tmp, _mod.CLAIM_CLEANUP_MARKER_NAME))

            spawns.clear()
            self._tick(tmp, ["issue-1"], degraded=False, spawns=spawns)
            # Whole set re-runs, reconcile included.
            self.assertEqual(len(self._cleanup_spawns(spawns)), 1)
            self.assertIsNotNone(self._seen(tmp, "queue-manager"))
            self.assertIsNotNone(
                self._seen(tmp, _mod.CLAIM_CLEANUP_MARKER_NAME))

    def test_persistent_failure_escalates_then_quiets(self):
        """The escalate-then-quiet contract: N ticks emit ONE loud line and one
        alert file, not N identical warnings — and a healthy tick clears both."""
        lane = "queue-manager-ingest"
        n = _mod.SPAWN_FAIL_ESCALATE_N
        with tempfile.TemporaryDirectory() as tmp:
            spawns, attempts, logs = [], [], []
            for _ in range(n):
                self._tick(tmp, ["issue-1"], degraded=False, spawns=spawns,
                           popen=_raising_popen(attempts), logs=logs)

            escalations = [ln for ln in logs
                           if "ESCALATION" in ln and ln.startswith(lane)]
            self.assertEqual(len(escalations), 1, "exactly one loud line at N")
            alert = self._alert(tmp, lane)
            self.assertIsNotNone(alert, "alert file written at N")
            self.assertIn(f"consecutive_ticks={n}", alert)
            self.assertIn("lane=queue-manager-ingest", alert)

            # Past N: stderr goes quiet, but the alert keeps being refreshed —
            # a write-once alert would freeze count= at the escalation instant.
            logs.clear()
            for _ in range(3):
                self._tick(tmp, ["issue-1"], degraded=False, spawns=spawns,
                           popen=_raising_popen(attempts), logs=logs)
            self.assertEqual(
                [ln for ln in logs if ln.startswith(f"{lane}:")], [],
                "no further warns past the escalation")
            self.assertIn(f"consecutive_ticks={n + 3}", self._alert(tmp, lane))

            # A healthy pass clears both, so the next outage escalates afresh.
            self._tick(tmp, ["issue-1"], degraded=False, spawns=spawns)
            self.assertEqual(len(self._ingest_spawns(spawns)), 1)
            self.assertIsNone(self._alert(tmp, lane))

    def test_changed_failure_reason_restarts_the_streak(self):
        """A different failure mode is news again — it must not inherit the
        previous reason's streak and escalate early (or silently)."""
        lane = "queue-manager-ingest"
        n = _mod.SPAWN_FAIL_ESCALATE_N
        with tempfile.TemporaryDirectory() as tmp:
            spawns, attempts, logs = [], [], []
            for _ in range(n - 1):
                self._tick(tmp, ["issue-1"], degraded=False, spawns=spawns,
                           popen=_raising_popen(attempts), logs=logs)
            self.assertIsNone(self._alert(tmp, lane), "not escalated below N")

            # Switch OSError -> FileNotFoundError: the count restarts, so this
            # tick must NOT be the Nth.
            self._tick(tmp, ["issue-1"], degraded=False, spawns=spawns,
                       popen=_raising_popen(attempts, FileNotFoundError("gone")),
                       logs=logs)
            self.assertIsNone(self._alert(tmp, lane))
            self.assertEqual(
                [ln for ln in logs if "ESCALATION" in ln], [],
                "changed reason restarts the count rather than escalating")


if __name__ == "__main__":
    unittest.main()
