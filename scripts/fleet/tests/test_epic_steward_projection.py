"""Tests for project_epic_steward() / slice_epic_steward() /
resolve_epic_children() in fleet-state-scout.

The steward's hash-input projection must be strictly edge-triggered:
every item disappears as a direct consequence of the steward's own
write (tick a box, heal a checklist, append a child, flip a design
label, close the umbrella). The quiescence invariant is the same one
project_merger documents — a transient field in the items would
self-trigger the role forever.
"""
import importlib.machinery
import importlib.util
import json
import unittest
from datetime import datetime, timezone
from pathlib import Path
from unittest.mock import patch

_SCRIPT = Path(__file__).parent.parent / "fleet-state-scout"
_loader = importlib.machinery.SourceFileLoader("fleet_state_scout", str(_SCRIPT))
_spec = importlib.util.spec_from_loader("fleet_state_scout", _loader)
_mod = importlib.util.module_from_spec(_spec)
_loader.exec_module(_mod)
project_epic_steward = _mod.project_epic_steward
slice_epic_steward = _mod.slice_epic_steward
resolve_epic_children = _mod.resolve_epic_children
project_sonnet_reviewer = _mod.project_sonnet_reviewer
project_opus_reviewer = _mod.project_opus_reviewer
project_merger = _mod.project_merger
enrich_stackable_blocker_prs = _mod.enrich_stackable_blocker_prs
_epic_is_managed = _mod._epic_is_managed
fetch_epics = _mod.fetch_epics
stable_hash = _mod.stable_hash


def _entry(num, *, checked=False, closed=False):
    return {"number": num, "checked": checked, "closed": closed}


def _epic(num, *, checklist=None, labels=None, managed=False,
          filing=False, updated_at="2026-06-10T00:00:00Z"):
    return {
        "number": num,
        "title": f"epic {num}",
        "labels": sorted(labels or ["fleet:epic"]),
        "updatedAt": updated_at,
        "checklist": checklist if checklist is not None else [],
        "managed": managed,
        "filing": filing,
    }


def _pr(num, *, labels=None, head="claude/1-feat", mergeable="MERGEABLE",
        base="master", draft=False):
    return {
        "number": num,
        "title": f"pr {num}",
        "headRefName": head,
        "baseRefName": base,
        "labels": sorted(labels or []),
        "mergeable": mergeable,
        "isDraft": draft,
        "author": "bot",
    }


def _task(num, *, summary="task", in_progress=False, blocked_by="(none)"):
    return {
        "status": "~" if in_progress else " ",
        "title": f"#{num}",
        "summary": summary,
        "id": f"#{num}",
        "model": "opus",
        "owner": "free",
        "area": None,
        "blocked_by": blocked_by,
        "blocked": False,
        "issue": f"#{num}",
    }


def _backref(num, *epics, title="task", approved=True):
    return {"number": num, "title": title, "epics": list(epics),
            "approved": approved}


def _state(*, epics=None, prs=None, tasks_open=None, tasks_in_progress=None,
           human_approved=None, needs_plan=None, closed_fleet_queued=None,
           epic_backrefs=None, merged_refs=None, repo="engine", path=""):
    return {"repos": {repo: {
        "path": path,
        "epics": epics or [],
        "epic_backrefs": epic_backrefs or [],
        "merged_refs": merged_refs or [],
        "prs": prs or [],
        "tasks": {"open": tasks_open or [],
                  "in_progress": tasks_in_progress or [],
                  "done": []},
        "human_approved": human_approved or [],
        "needs_plan": needs_plan or [],
        "closed_fleet_queued": closed_fleet_queued or [],
    }}}


def _hash(state):
    return stable_hash(project_epic_steward(state))


class Quiescence(unittest.TestCase):
    """Same durable state twice -> same hash; transient fields never leak
    into the items."""

    def _busy_state(self):
        return _state(
            epics=[_epic(10, checklist=[
                _entry(11, checked=True, closed=True),
                _entry(12, closed=True),
                _entry(13),
            ])],
            prs=[_pr(101, labels=["fleet:design-blocked"], head="claude/13-x")],
            epic_backrefs=[_backref(14, 10)],
        )

    def test_same_state_same_hash(self):
        self.assertEqual(_hash(self._busy_state()), _hash(self._busy_state()))

    def test_umbrella_updated_at_does_not_flip_hash(self):
        before = _state(epics=[_epic(10, checklist=[_entry(11)])])
        after = _state(epics=[_epic(10, checklist=[_entry(11)],
                                    updated_at="2026-06-11T12:34:56Z")])
        self.assertEqual(_hash(before), _hash(after))

    def test_unrelated_pr_label_churn_does_not_flip_hash(self):
        # Reviewer/merger label traffic on a non-design PR is invisible.
        before = _state(epics=[_epic(10, checklist=[_entry(11)])],
                        prs=[_pr(101, labels=["fleet:approved"])])
        after = _state(epics=[_epic(10, checklist=[_entry(11)])],
                       prs=[_pr(101, labels=["fleet:approved",
                                             "fleet:merger-cooldown"])])
        self.assertEqual(_hash(before), _hash(after))

    def test_no_epics_projects_empty(self):
        self.assertEqual(project_epic_steward(_state()), [])


class NormalizeOp(unittest.TestCase):
    def test_managed_checklist_less_epic_emits_normalize(self):
        items = project_epic_steward(
            _state(epics=[_epic(10, managed=True)]))
        self.assertEqual(items, [{"kind": "normalize", "repo": "engine",
                                  "epic": 10}])

    def test_healing_the_checklist_consumes_normalize(self):
        before = _state(epics=[_epic(10, managed=True)])
        after = _state(epics=[_epic(10, managed=True,
                                    checklist=[_entry(11)])])
        self.assertNotEqual(_hash(before), _hash(after))
        self.assertEqual(project_epic_steward(after), [])

    def test_legacy_epic_without_children_heading_emits_nothing(self):
        # Legacy pre-protocol epics carry no `## Children` heading; they must
        # not hold the projection non-empty forever.
        self.assertEqual(
            project_epic_steward(_state(epics=[_epic(10)])), [])


class RollupOp(unittest.TestCase):
    def test_closed_unchecked_child_emits_rollup(self):
        items = project_epic_steward(_state(epics=[
            _epic(10, checklist=[_entry(11, closed=True), _entry(12)]),
        ]))
        self.assertEqual(items, [{"kind": "rollup", "repo": "engine",
                                  "epic": 10, "child": 11}])

    def test_checking_the_box_consumes_rollup(self):
        before = _state(epics=[_epic(10, checklist=[
            _entry(11, closed=True), _entry(12)])])
        after = _state(epics=[_epic(10, checklist=[
            _entry(11, checked=True, closed=True), _entry(12)])])
        self.assertNotEqual(_hash(before), _hash(after))
        self.assertEqual(project_epic_steward(after), [])

    def test_open_unchecked_child_emits_nothing(self):
        self.assertEqual(project_epic_steward(
            _state(epics=[_epic(10, checklist=[_entry(11)])])), [])


class PartialOp(unittest.TestCase):
    """An open child a merged PR names with `Refs` wakes the steward until the
    child's own checklist row carries that PR's marker."""

    _MERGED = [{"issue": 11, "pr": 30, "mergedAt": "2026-12-01T00:00:00Z"}]
    _ITEM = {"kind": "partial", "repo": "engine", "epic": 10, "child": 11, "pr": 30}

    def _leader(self, row, merged_refs=None, labels=None, closed=False):
        """Leader state from a real umbrella body through the shipped fetch."""
        raw = [{"number": 10, "title": "epic", "updated_at": "2026-12-01T00:00:00Z",
                "labels": [{"name": name} for name in labels or ["fleet:epic"]],
                "body": f"## Children\n\n{row}\n- [ ] #12 sibling\n"}]
        with patch.object(_mod, "_rest_list", return_value=raw), \
             patch.object(_mod, "run_capture", return_value="[]"):
            epics = fetch_epics("jakildev/IrredenEngine")
        for entry in epics[0]["checklist"]:
            entry["closed"] = closed and entry["number"] == 11
        return _state(epics=epics,
                      merged_refs=self._MERGED if merged_refs is None else merged_refs)

    def _items(self, *args, **kwargs):
        """The projection, equal on the leader and on a follower that holds
        nothing but the serialized state."""
        state = self._leader(*args, **kwargs)
        items = project_epic_steward(state)
        self.assertEqual(project_epic_steward(json.loads(json.dumps(state))), items)
        return items

    def test_unmarked_child_emits_partial(self):
        self.assertEqual(self._items("- [ ] #11 first"), [self._ITEM])

    def test_canonical_marker_clears_it(self):
        self.assertEqual(self._items("- [ ] #11 first <!-- fleet-partial-pr:30 -->"), [])

    def test_unrelated_ref_on_the_row_still_emits(self):
        self.assertEqual(self._items("- [ ] #11 first, see #30"), [self._ITEM])

    def test_each_pr_needs_its_own_marker(self):
        merged = [*self._MERGED, {"issue": 11, "pr": 31,
                                  "mergedAt": "2026-12-02T00:00:00Z"}]
        one = "- [ ] #11 first <!-- fleet-partial-pr:30 -->"
        self.assertEqual(self._items(one, merged), [dict(self._ITEM, pr=31)])
        state = self._leader(one + " <!-- fleet-partial-pr:31 -->", merged)
        carried = json.loads(json.dumps(state))["repos"]["engine"]["epics"][0]
        self.assertEqual(carried["checklist"][0]["partial_prs"], [30, 31])
        self.assertEqual(project_epic_steward(state), [])

    def test_parked_umbrella_still_emits(self):
        for label in ("fleet:needs-human", "fleet:steward-proposal"):
            with self.subTest(label):
                self.assertEqual(
                    self._items("- [ ] #11 first", labels=["fleet:epic", label]),
                    [self._ITEM])

    def test_closed_child_emits_only_rollup(self):
        self.assertEqual(self._items("- [ ] #11 first", closed=True),
                         [{"kind": "rollup", "repo": "engine", "epic": 10, "child": 11}])

    def test_ticked_child_and_non_child_rows_emit_nothing(self):
        self.assertEqual(self._items("- [x] #11 first"), [])
        self.assertEqual(
            self._items("- [ ] #11 first", [dict(self._MERGED[0], issue=99)]), [])


class AdoptOp(unittest.TestCase):
    def test_filing_epic_withholds_adopt_and_closeout(self):
        state = _state(
            epics=[_epic(10, filing=True)],
            epic_backrefs=[_backref(11, 10), _backref(12, 10)],
        )
        self.assertEqual(project_epic_steward(state), [])
        self.assertEqual(slice_epic_steward(state)["adoptable"], [])

    def test_unmanaged_epic_past_filing_window_still_emits_adopt(self):
        items = project_epic_steward(_state(
            epics=[_epic(10)],
            epic_backrefs=[_backref(11, 10)],
        ))
        self.assertEqual(items, [{"kind": "adopt", "repo": "engine",
                                  "epic": 10, "issue": 11}])

    def test_declared_child_missing_from_checklist_emits_adopt(self):
        items = project_epic_steward(_state(
            epics=[_epic(10, checklist=[_entry(11)])],
            epic_backrefs=[_backref(14, 10)],
        ))
        self.assertEqual(items, [{"kind": "adopt", "repo": "engine",
                                  "epic": 10, "issue": 14}])

    def test_appending_to_checklist_consumes_adopt(self):
        before = _state(epics=[_epic(10, checklist=[_entry(11)])],
                        epic_backrefs=[_backref(14, 10)])
        after = _state(epics=[_epic(10, checklist=[_entry(11), _entry(14)])],
                       epic_backrefs=[_backref(14, 10)])
        self.assertNotEqual(_hash(before), _hash(after))
        self.assertEqual(project_epic_steward(after), [])


class UnapprovedBackref(unittest.TestCase):
    """An unapproved back-ref is held by the protocol (flow c adopts after
    approval), so it must not raise an `adopt` trigger: a held trigger
    re-arms a no-op steward every rearm window."""

    _ALL_CLOSED = [_entry(11, checked=True, closed=True)]

    def _unapproved_state(self, checklist=None):
        return _state(
            epics=[_epic(10, checklist=checklist or [_entry(11)])],
            epic_backrefs=[_backref(14, 10, approved=False)])

    def test_unapproved_back_ref_emits_no_adopt_and_projection_is_empty(self):
        self.assertEqual(project_epic_steward(self._unapproved_state()), [])

    def test_human_approved_back_ref_emits_adopt(self):
        # Fetch-level approval -> record bit -> adopt item.
        with patch.object(_mod, "_rest_list", return_value=[
                {"number": 14, "title": "t", "body": "**Part of epic:** #10\n",
                 "labels": [{"name": "human:approved"}]}]), \
                patch.object(_mod, "_note_page_cap"):
            backrefs = _mod.fetch_epic_backrefs("jakildev/IrredenEngine")
        items = project_epic_steward(_state(
            epics=[_epic(10, checklist=[_entry(11)])], epic_backrefs=backrefs))
        self.assertEqual(items, [{"kind": "adopt", "repo": "engine",
                                  "epic": 10, "issue": 14}])

    def test_agent_approved_back_ref_emits_adopt(self):
        with patch.object(_mod, "_rest_list", return_value=[
                {"number": 14, "title": "t", "body": "**Part of epic:** #10\n",
                 "labels": [{"name": "fleet:agent-approved"}]}]), \
                patch.object(_mod, "_note_page_cap"):
            backrefs = _mod.fetch_epic_backrefs("jakildev/IrredenEngine")
        items = project_epic_steward(_state(
            epics=[_epic(10, checklist=[_entry(11)])], epic_backrefs=backrefs))
        self.assertEqual(items, [{"kind": "adopt", "repo": "engine",
                                  "epic": 10, "issue": 14}])

    def test_approval_changes_the_hash(self):
        # The re-fire edge: the verdict label arriving flips the hash.
        before = self._unapproved_state()
        after = _state(epics=[_epic(10, checklist=[_entry(11)])],
                       epic_backrefs=[_backref(14, 10, approved=True)])
        self.assertNotEqual(_hash(before), _hash(after))

    def test_unapproved_back_ref_still_withholds_closeout(self):
        # Every checklist child closed, one declared member unadopted and
        # unapproved: the epic is not done, so no closeout and no adopt.
        self.assertEqual(
            project_epic_steward(self._unapproved_state(self._ALL_CLOSED)),
            [])

    def test_slice_lists_unapproved_candidate_with_its_bit(self):
        out = slice_epic_steward(self._unapproved_state())
        self.assertEqual(out["adoptable"],
                         [{"issue": 14, "epic": 10, "title": "task",
                           "approved": False, "repo": "engine"}])
        self.assertEqual(out["triggers"], [])


class EpicFetch(unittest.TestCase):
    def test_filing_window_marks_only_recent_unmanaged_empty_epics(self):
        raw_epics = [
            {"number": 10, "title": "recent", "labels": [],
             "updated_at": "2026-10-18T12:00:00Z",
             "created_at": "2026-10-18T11:55:00Z", "body": ""},
            {"number": 11, "title": "old", "labels": [],
             "updated_at": "2026-10-18T12:00:00Z",
             "created_at": "2026-10-18T11:40:00Z", "body": ""},
            {"number": 12, "title": "managed", "labels": [],
             "updated_at": "2026-10-18T12:00:00Z",
             "created_at": "2026-10-18T11:55:00Z",
             "body": "## Children\n- [ ] #13"},
        ]
        with patch.object(_mod, "_rest_list", return_value=raw_epics), \
             patch.object(_mod, "run_capture", return_value="[]"):
            epics = fetch_epics(
                "jakildev/IrredenEngine",
                now=datetime(2026, 10, 18, 12, 0, tzinfo=timezone.utc),
            )
        self.assertEqual([epic["filing"] for epic in epics], [True, False, False])
        self.assertTrue(all("created_at" not in epic for epic in epics))

    def test_ref_to_unknown_umbrella_emits_nothing(self):
        # Closed or non-epic umbrella: no checklist to adopt into.
        self.assertEqual(project_epic_steward(_state(
            epics=[_epic(10, checklist=[_entry(11)])],
            epic_backrefs=[_backref(14, 99)],
        )), [])

    def test_two_umbrella_line_adopts_into_each_open_epic(self):
        items = project_epic_steward(_state(
            epics=[_epic(10, checklist=[_entry(11)]),
                   _epic(20, checklist=[_entry(21)])],
            epic_backrefs=[_backref(14, 10, 20, 99)],
        ))
        self.assertEqual(items, [
            {"kind": "adopt", "repo": "engine", "epic": 10, "issue": 14},
            {"kind": "adopt", "repo": "engine", "epic": 20, "issue": 14},
        ])

    def test_labels_play_no_part_in_adoption(self):
        # A labeled task and a human_approved issue with no body back-ref are
        # not candidates; only the back-ref scan is.
        self.assertEqual(project_epic_steward(_state(
            epics=[_epic(10, checklist=[_entry(11)])],
            tasks_open=[_task(14)],
            human_approved=[{"number": 15, "title": "t",
                             "labels": ["human:approved"]}],
        )), [])


class BackrefScan(unittest.TestCase):
    """fetch_epic_backrefs reads every open issue regardless of labels and
    reduces each body to its declared umbrellas."""

    def _fetch(self, raw):
        with patch.object(_mod, "_rest_list", return_value=raw) as rest, \
                patch.object(_mod, "_note_page_cap"):
            out = _mod.fetch_epic_backrefs("jakildev/IrredenEngine")
        params = rest.call_args[0][2]
        self.assertEqual(params, {"state": "open"}, "no label filter")
        return out

    def test_unlabeled_canonical_back_ref_is_scanned(self):
        out = self._fetch([
            {"number": 14, "title": "late child", "labels": [],
             "body": "**Model:** opus\n**Part of epic:** #10\n"},
            {"number": 15, "title": "unrelated", "labels": [],
             "body": "No membership line; mentions #10 in prose.\n"},
        ])
        self.assertEqual(out, [{"number": 14, "title": "late child",
                                "epics": [10], "approved": False}])

    def test_variant_spelling_and_pr_bodies(self):
        out = self._fetch([
            {"number": 16, "title": "legacy", "labels": [],
             "body": "- Parent epic: #10, #20\n"},
            {"number": 17, "title": "a PR", "pull_request": {},
             "body": "**Part of epic:** #10\n"},
        ])
        self.assertEqual(out, [{"number": 16, "title": "legacy",
                                "epics": [10, 20], "approved": False}])

    def test_bodies_never_reach_the_record(self):
        out = self._fetch([{"number": 14, "title": "t", "labels": ["x"],
                            "body": "**Part of epic:** #10\n"}])
        self.assertEqual(set(out[0]),
                         {"number", "title", "epics", "approved"})

    def test_hard_failure_is_none(self):
        with patch.object(_mod, "_rest_list", return_value=None):
            self.assertIsNone(_mod.fetch_epic_backrefs("jakildev/IrredenEngine"))

    def test_full_final_page_reports_a_capped_window(self):
        raw = [{"number": n, "title": "t", "body": ""}
               for n in range(_mod.EPIC_BACKREFS_PER_PAGE
                              * _mod.EPIC_BACKREFS_MAX_PAGES)]
        with patch.object(_mod, "_rest_list", return_value=raw), \
                patch.object(_mod, "_note_page_cap") as note:
            _mod.fetch_epic_backrefs("jakildev/IrredenEngine")
        self.assertFalse(note.call_args[0][4], "complete must be False")
        with patch.object(_mod, "_rest_list", return_value=raw[:-1]), \
                patch.object(_mod, "_note_page_cap") as note:
            _mod.fetch_epic_backrefs("jakildev/IrredenEngine")
        self.assertTrue(note.call_args[0][4])


class LedgerDistribution(unittest.TestCase):
    repo = "jakildev/IrredenEngine"
    link = f"https://github.com/{repo}/issues/10#issuecomment-51"
    item = {"kind": "design", "op": "distribute", "repo": "engine",
            "epic": 10, "proposal": 51}

    def setUp(self):
        cache = patch.object(_mod, "_proposal_cache", {}, create=True)
        cache.start()
        self.addCleanup(cache.stop)
        reader = patch.object(_mod, "run_capture")
        self.read = reader.start()
        self.addCleanup(reader.stop)

    def _ledger(self, value):
        return {"id": 30, "user": {"login": "jakildev"},
                "body": f"## Steward ledger\n\nproposal-pending: {value}\n\n### Decisions"}

    def _poll(self, revision, *, labelled=False, prs=None, body=""):
        labels = ["fleet:epic"] + (["fleet:steward-proposal"] if labelled else [])
        raw = {"number": 10, "updated_at": revision, "body": body,
               "labels": [{"name": name} for name in labels]}
        with patch.object(_mod, "_rest_list", return_value=[raw]):
            state = _state(epics=fetch_epics(self.repo), prs=prs)
        encoded = json.dumps(state)
        self.assertNotIn("Steward ledger", encoded)
        follower = json.loads(encoded)
        result = slice_epic_steward(follower)
        self.assertEqual(result["triggers"], project_epic_steward(state))
        self.assertEqual(project_epic_steward(follower), result["triggers"])
        return result

    def test_answer_without_pr_fires_once_per_package(self):
        self.read.return_value = json.dumps([self._ledger(self.link)])
        self.assertEqual(self._poll("a", labelled=True)["triggers"], [])
        answered = self._poll("b")
        self.assertEqual(answered["triggers"], [self.item])
        self.assertEqual(answered["design_prs"], [])
        self.assertEqual(self._poll("b"), answered)
        self.assertEqual(self.read.call_count, 2)
        self.read.return_value = json.dumps([self._ledger(f"none — distributed {self.link}")])
        self.assertEqual(self._poll("c")["triggers"], [])
        self.assertEqual(self._poll("c")["triggers"], [])
        self.assertEqual(self.read.call_count, 3)
        self.read.return_value = json.dumps([self._ledger(f"[next]({self.link}2)")])
        later = self._poll("d")["triggers"]
        self.assertEqual(later, [dict(self.item, proposal=512)])
        self.assertNotEqual(stable_hash(later), stable_hash(answered["triggers"]))

    def test_newest_fleet_ledger_across_pages_and_failed_revision_retry(self):
        app = dict(self._ledger(self.link), id=31, user={"type": "Bot"},
                   performed_via_github_app={"owner": {"login": "jakildev"}})
        foreign = dict(self._ledger("none"), id=32, user={"login": "other"},
                       author_association="COLLABORATOR")
        pages = json.dumps([self._ledger("none")]) + "\n" + json.dumps([app, foreign])
        self.read.side_effect = [pages, None, pages]
        self.assertEqual(self._poll("a")["triggers"], [self.item])
        self.read.assert_called_once_with(
            ["gh", "api", f"repos/{self.repo}/issues/10/comments?per_page=100", "--paginate"])
        self.assertEqual(self._poll("b")["triggers"], [])
        self.assertEqual(self._poll("b")["triggers"], [self.item])

    def test_rejects_foreign_ledger_wrong_target_and_history(self):
        for revision, row in enumerate([
            dict(self._ledger(self.link), user={"login": "other"}, author_association="MEMBER"),
            self._ledger(self.link.replace("/10#", "/11#")),
            self._ledger(self.link.replace(self.repo, "other/repo")),
            self._ledger(f"see {self.link}"),
            self._ledger(f"\n### Events\nproposal-pending: {self.link}"),
        ]):
            self.read.return_value = json.dumps([row])
            self.assertEqual(self._poll(str(revision))["triggers"], [])

    def test_parked_prs_supply_all_distribution_items(self):
        self.read.return_value = json.dumps([self._ledger(self.link)])
        prs = [_pr(n, labels=["fleet:design-proposed"]) for n in (20, 21)]
        result = self._poll("a", prs=prs, body="## Children\n- [ ] #1 child")
        self.assertEqual([item["pr"] for item in result["triggers"]], [20, 21])
        self.assertEqual([pr["number"] for pr in result["design_prs"]], [20, 21])


class DesignOp(unittest.TestCase):
    def test_novel_proposal_write_order_never_emits_distribute(self):
        pre = _state(
            epics=[_epic(10, checklist=[_entry(13)])],
            prs=[_pr(101, labels=["fleet:design-blocked"],
                    head="claude/13-canvas")])
        after_label = _state(
            epics=[_epic(10, checklist=[_entry(13)],
                         labels=["fleet:epic", "fleet:steward-proposal"])],
            prs=[_pr(101, labels=["fleet:design-blocked"],
                    head="claude/13-canvas")])
        after_propose = _state(
            epics=[_epic(10, checklist=[_entry(13)],
                         labels=["fleet:epic", "fleet:steward-proposal"])],
            prs=[_pr(101, labels=["fleet:design-proposed"],
                    head="claude/13-canvas")])
        old_order = _state(
            epics=[_epic(10, checklist=[_entry(13)])],
            prs=[_pr(101, labels=["fleet:design-proposed"],
                    head="claude/13-canvas")])

        new_ops = [project_epic_steward(state) for state in
                   (pre, after_label, after_propose)]
        old_ops = [project_epic_steward(state) for state in
                   (pre, old_order, after_propose)]
        self.assertEqual(
            [[item["op"] for item in items] for items in new_ops],
            [["triage"], ["triage"], []])
        self.assertEqual(
            [[item["op"] for item in items] for items in old_ops],
            [["triage"], ["distribute"], []])

    def test_design_blocked_child_pr_emits_triage(self):
        items = project_epic_steward(_state(
            epics=[_epic(10, checklist=[_entry(13)])],
            prs=[_pr(101, labels=["fleet:design-blocked", "fleet:wip"],
                     head="claude/13-canvas")],
        ))
        self.assertEqual(items, [{"kind": "design", "op": "triage",
                                  "repo": "engine", "epic": 10, "pr": 101}])

    def test_budget_excludes_only_overflow_and_pending_reviews(self):
        pr = dict(_pr(101, labels=["fleet:design-blocked"]), review_rounds=3)
        state = _state(epics=[_epic(10, checklist=[_entry(1)])], prs=[pr])
        self.assertEqual(project_epic_steward(state)[0]["op"], "triage")
        pr["pending_fleet_review"] = {"phase": "prepared"}
        self.assertEqual(project_epic_steward(state), [])
        del pr["pending_fleet_review"]
        pr["review_rounds"] = 4
        self.assertEqual(project_epic_steward(state), [])
        self.assertEqual(slice_epic_steward(state)["design_prs"], [])

    def test_non_epic_design_block_is_architects_lane(self):
        self.assertEqual(project_epic_steward(_state(
            epics=[_epic(10, checklist=[_entry(13)])],
            prs=[_pr(101, labels=["fleet:design-blocked"],
                     head="claude/77-unrelated")],
        )), [])

    def test_design_propose_with_pending_proposal_emits_nothing(self):
        # Steward parked the PR and stamped the umbrella: no trigger until
        # the responder removes fleet:steward-proposal.
        self.assertEqual(project_epic_steward(_state(
            epics=[_epic(10, checklist=[_entry(13)],
                         labels=["fleet:epic", "fleet:steward-proposal"])],
            prs=[_pr(101, labels=["fleet:design-proposed"],
                     head="claude/13-canvas")],
        )), [])

    def test_proposal_answered_emits_distribute(self):
        # Removing fleet:steward-proposal from the umbrella is the re-fire
        # edge: the parked PR surfaces as a distribute item.
        items = project_epic_steward(_state(
            epics=[_epic(10, checklist=[_entry(13)])],
            prs=[_pr(101, labels=["fleet:design-proposed"],
                     head="claude/13-canvas")],
        ))
        self.assertEqual(items, [{"kind": "design", "op": "distribute",
                                  "repo": "engine", "epic": 10, "pr": 101}])

    def test_design_unblock_consumes_the_item(self):
        before = _state(
            epics=[_epic(10, checklist=[_entry(13)])],
            prs=[_pr(101, labels=["fleet:design-proposed"],
                     head="claude/13-canvas")])
        after = _state(
            epics=[_epic(10, checklist=[_entry(13)])],
            prs=[_pr(101, labels=["fleet:design-unblocked"],
                     head="claude/13-canvas")])
        self.assertNotEqual(_hash(before), _hash(after))
        self.assertEqual(project_epic_steward(after), [])

    def test_game_branch_form_matches(self):
        # Game checklists must match both claude/<N>- and claude/game-<N>-.
        items = project_epic_steward(_state(
            repo="game",
            epics=[_epic(10, checklist=[_entry(13)])],
            prs=[_pr(101, labels=["fleet:design-blocked"],
                     head="claude/game-13-canvas")],
        ))
        self.assertEqual(items, [{"kind": "design", "op": "triage",
                                  "repo": "game", "epic": 10, "pr": 101}])


class CloseoutOp(unittest.TestCase):
    def test_all_children_closed_emits_closeout(self):
        items = project_epic_steward(_state(epics=[
            _epic(10, checklist=[_entry(11, checked=True, closed=True),
                                 _entry(12, checked=True, closed=True)]),
        ]))
        self.assertEqual(items, [{"kind": "closeout", "repo": "engine",
                                  "epic": 10}])

    def test_closing_the_umbrella_consumes_closeout(self):
        # A closed umbrella leaves the open fleet:epic fetch entirely.
        before = _state(epics=[
            _epic(10, checklist=[_entry(11, checked=True, closed=True)])])
        after = _state(epics=[])
        self.assertNotEqual(_hash(before), _hash(after))
        self.assertEqual(project_epic_steward(after), [])

    def test_empty_checklist_never_emits_closeout(self):
        self.assertEqual(project_epic_steward(
            _state(epics=[_epic(10, managed=True)])),
            [{"kind": "normalize", "repo": "engine", "epic": 10}])

    def test_open_unadopted_back_ref_suppresses_closeout(self):
        # Every checklist child closed plus one open issue declaring the
        # umbrella outside the checklist: the epic is not done.
        all_closed = [_entry(11, checked=True, closed=True),
                      _entry(12, checked=True, closed=True)]
        items = project_epic_steward(_state(
            epics=[_epic(10, checklist=all_closed)],
            epic_backrefs=[_backref(14, 10)]))
        self.assertEqual(items, [{"kind": "adopt", "repo": "engine",
                                  "epic": 10, "issue": 14}])
        # Control: the same fixture without the back-ref closes out.
        self.assertEqual(project_epic_steward(_state(
            epics=[_epic(10, checklist=all_closed)])),
            [{"kind": "closeout", "repo": "engine", "epic": 10}])

    def test_adopt_into_another_epic_does_not_suppress_closeout(self):
        items = project_epic_steward(_state(
            epics=[_epic(10, checklist=[_entry(11, checked=True, closed=True)]),
                   _epic(20, checklist=[_entry(21)])],
            epic_backrefs=[_backref(14, 20)]))
        self.assertEqual(sorted(i["kind"] for i in items), ["adopt", "closeout"])

    def test_closed_but_unchecked_emits_rollup_and_closeout(self):
        # Both pending: the steward ticks (rollup) then closes (closeout).
        kinds = sorted(i["kind"] for i in project_epic_steward(_state(epics=[
            _epic(10, checklist=[_entry(11, closed=True)])])))
        self.assertEqual(kinds, ["closeout", "rollup"])


class ParkedUmbrella(unittest.TestCase):
    """An umbrella parked on the human (fleet:needs-human or
    fleet:steward-proposal) projects no closeout item; the label's removal is
    the re-fire edge. A rollup still projects: it is a child-state edge the
    steward has not seen."""

    _ALL_CLOSED = [_entry(11, checked=True, closed=True),
                   _entry(12, checked=True, closed=True)]
    _ROLLUP_OWED = [_entry(11, closed=True), _entry(12)]

    def test_needs_human_umbrella_emits_no_closeout(self):
        self.assertEqual(project_epic_steward(_state(epics=[
            _epic(10, checklist=self._ALL_CLOSED,
                  labels=["fleet:epic", "fleet:needs-human"])])), [])

    def test_steward_proposal_umbrella_emits_no_closeout(self):
        self.assertEqual(project_epic_steward(_state(epics=[
            _epic(10, checklist=self._ALL_CLOSED,
                  labels=["fleet:epic", "fleet:steward-proposal"])])), [])

    def test_parked_umbrella_still_emits_rollup(self):
        for label in ("fleet:needs-human", "fleet:steward-proposal"):
            with self.subTest(label=label):
                self.assertEqual(project_epic_steward(_state(epics=[
                    _epic(10, checklist=self._ROLLUP_OWED,
                          labels=["fleet:epic", label])])),
                    [{"kind": "rollup", "repo": "engine",
                      "epic": 10, "child": 11}])

    def test_parked_umbrella_rollup_with_all_children_closed_omits_closeout(self):
        for label in ("fleet:needs-human", "fleet:steward-proposal"):
            with self.subTest(label=label):
                self.assertEqual(project_epic_steward(_state(epics=[
                    _epic(10, checklist=[_entry(11, closed=True),
                                         _entry(12, closed=True)],
                          labels=["fleet:epic", label])])),
                    [{"kind": "rollup", "repo": "engine",
                      "epic": 10, "child": 11},
                     {"kind": "rollup", "repo": "engine",
                      "epic": 10, "child": 12}])

    def test_both_park_labels_emit_nothing(self):
        # Both park labels at once, all children closed.
        self.assertEqual(project_epic_steward(_state(epics=[
            _epic(74, checklist=self._ALL_CLOSED,
                  labels=["fleet:epic", "fleet:needs-human",
                          "fleet:steward-proposal"])])), [])

    def test_removing_the_park_label_restores_closeout(self):
        # Positive fire: the label edge flips the hash and the item is back.
        parked = _state(epics=[_epic(10, checklist=self._ALL_CLOSED,
                                     labels=["fleet:epic", "fleet:needs-human"])])
        released = _state(epics=[_epic(10, checklist=self._ALL_CLOSED)])
        self.assertNotEqual(_hash(parked), _hash(released))
        self.assertEqual(project_epic_steward(released),
                         [{"kind": "closeout", "repo": "engine", "epic": 10}])

    def test_park_label_edge_does_not_move_the_rollup_hash(self):
        parked = _state(epics=[_epic(10, checklist=self._ROLLUP_OWED,
                                     labels=["fleet:epic", "fleet:steward-proposal"])])
        released = _state(epics=[_epic(10, checklist=self._ROLLUP_OWED)])
        self.assertEqual(_hash(parked), _hash(released))

    def test_parking_an_umbrella_is_itself_an_edge(self):
        # Adding the label consumes the item (hash changes once, then quiesces).
        live = _state(epics=[_epic(10, checklist=self._ALL_CLOSED)])
        parked = _state(epics=[_epic(10, checklist=self._ALL_CLOSED,
                                     labels=["fleet:epic", "fleet:needs-human"])])
        self.assertNotEqual(_hash(live), _hash(parked))
        self.assertEqual(_hash(parked), _hash(parked))

    def test_parked_umbrella_keeps_adopt_and_design_rules(self):
        # adopt: a declared child missing from the checklist is still emitted.
        items = project_epic_steward(_state(
            epics=[_epic(10, checklist=self._ALL_CLOSED,
                         labels=["fleet:epic", "fleet:needs-human"])],
            epic_backrefs=[_backref(13, 10)]))
        self.assertEqual(items, [{"kind": "adopt", "repo": "engine",
                                  "epic": 10, "issue": 13}])
        # design: a design-blocked child PR is still triaged.
        items = project_epic_steward(_state(
            epics=[_epic(10, checklist=self._ALL_CLOSED,
                         labels=["fleet:epic", "fleet:needs-human"])],
            prs=[_pr(101, labels=["fleet:design-blocked"],
                     head="claude/11-x")]))
        self.assertEqual(items, [{"kind": "design", "op": "triage",
                                  "repo": "engine", "epic": 10, "pr": 101}])

    def test_parked_umbrella_stays_in_the_slice(self):
        out = slice_epic_steward(_state(epics=[
            _epic(10, checklist=self._ALL_CLOSED,
                  labels=["fleet:epic", "fleet:needs-human"])]))
        self.assertEqual([e["number"] for e in out["epics"]], [10])
        self.assertEqual(out["triggers"], [])

    def test_other_labels_do_not_park(self):
        # fleet:gated / human:approved on the umbrella are not park labels
        # for the steward's flows.
        items = project_epic_steward(_state(epics=[
            _epic(10, checklist=self._ALL_CLOSED,
                  labels=["fleet:epic", "human:approved", "fleet:gated"])]))
        self.assertEqual(items, [{"kind": "closeout", "repo": "engine",
                                  "epic": 10}])


class ResolveEpicChildren(unittest.TestCase):
    """Closed-state annotation uses the already-fetched open/closed sets;
    the live gh fallback is reserved for unchecked children invisible to
    every list fetch."""

    def setUp(self):
        self._orig = _mod._resolve_ref_satisfied
        self.fallback_calls = []

    def tearDown(self):
        _mod._resolve_ref_satisfied = self._orig

    def _stub_fallback(self, result):
        def stub(repo_slug, ref, cache):
            self.fallback_calls.append((repo_slug, ref))
            return result
        _mod._resolve_ref_satisfied = stub

    def test_visible_open_child_is_open_without_fallback(self):
        self._stub_fallback(True)
        state = _state(epics=[_epic(10, checklist=[_entry(11)])],
                       tasks_open=[_task(11)])
        resolve_epic_children(state)
        entry = state["repos"]["engine"]["epics"][0]["checklist"][0]
        self.assertFalse(entry["closed"])
        self.assertEqual(self.fallback_calls, [])

    def test_closed_fleet_queued_child_is_closed_without_fallback(self):
        self._stub_fallback(False)
        state = _state(epics=[_epic(10, checklist=[_entry(11)])],
                       closed_fleet_queued=[{"number": 11, "title": "t",
                                             "labels": []}])
        resolve_epic_children(state)
        entry = state["repos"]["engine"]["epics"][0]["checklist"][0]
        self.assertTrue(entry["closed"])
        self.assertEqual(self.fallback_calls, [])

    def test_checked_invisible_child_trusted_closed_without_fallback(self):
        # A ticked child aged out of the closed_fleet_queued window must not
        # cost a gh call every tick.
        self._stub_fallback(False)
        state = _state(epics=[_epic(10, checklist=[_entry(11, checked=True)])])
        resolve_epic_children(state)
        entry = state["repos"]["engine"]["epics"][0]["checklist"][0]
        self.assertTrue(entry["closed"])
        self.assertEqual(self.fallback_calls, [])

    def test_unchecked_invisible_child_uses_fallback(self):
        self._stub_fallback(True)
        state = _state(epics=[_epic(10, checklist=[_entry(11)])])
        resolve_epic_children(state)
        entry = state["repos"]["engine"]["epics"][0]["checklist"][0]
        self.assertTrue(entry["closed"])
        self.assertEqual(self.fallback_calls,
                         [("jakildev/IrredenEngine", "11")])

    def test_managed_is_the_children_heading(self):
        self.assertTrue(_epic_is_managed("intro\n\n## Children\n"))
        self.assertTrue(_epic_is_managed("## Children (adopted mid-epic)\n- [ ] #11\n"))
        self.assertFalse(_epic_is_managed("intro\n\n## Scope\n"))
        self.assertFalse(_epic_is_managed(""))


class DesignProposedSkipSets(unittest.TestCase):
    """fleet:design-proposed parks a PR off the review/merger surfaces until
    the proposal resolves. A frozen design-proposed diff IS a valid stack
    base, though — the stacking surface is not skipped; see
    test_design_proposed_blocker_is_stackable."""

    def test_absent_from_sonnet_reviewer_projection(self):
        state = _state(prs=[_pr(101, labels=["fleet:design-proposed"])])
        self.assertEqual(project_sonnet_reviewer(state), [])

    def test_absent_from_opus_reviewer_projection(self):
        state = _state(prs=[_pr(101, labels=["fleet:design-proposed",
                                             "fleet:has-nits"])])
        self.assertEqual(project_opus_reviewer(state), [])

    def test_absent_from_merger_projection(self):
        state = _state(prs=[_pr(101, labels=["fleet:design-proposed",
                                             "fleet:approved"])])
        self.assertEqual(project_merger(state), [])

    def test_design_proposed_blocker_is_stackable(self):
        # Frozen-design labels are not in NOT_STACKABLE_BASE_LABELS, so a
        # design-proposed blocker PR with a parked, stable diff IS offered as
        # a stack base. This case writes no PR cache, so it covers the
        # cache-miss (blocker_files=None) branch of unsafe_base_reason; the
        # cache-hit branch is covered by test_frozen_design_base_offered.
        state = _state(
            prs=[_pr(101, labels=["fleet:design-proposed"],
                     head="claude/11-base")],
            tasks_open=[_task(12, blocked_by="#11")],
        )
        enrich_stackable_blocker_prs(state)
        task = state["repos"]["engine"]["tasks"]["open"][0]
        self.assertIn("stackable_blocker_pr", task)
        self.assertEqual(task["stackable_blocker_pr"]["number"], 101)


class Slice(unittest.TestCase):
    def _state(self):
        return _state(
            epics=[_epic(10, checklist=[_entry(11, closed=True), _entry(13)])],
            prs=[_pr(101, labels=["fleet:design-blocked"],
                     head="claude/13-canvas")],
            epic_backrefs=[_backref(14, 10, title="late child")],
        )

    def test_slice_shape_and_repo_tags(self):
        out = slice_epic_steward(self._state())
        self.assertEqual([e["number"] for e in out["epics"]], [10])
        self.assertEqual(out["epics"][0]["repo"], "engine")
        self.assertEqual(out["epics"][0]["checklist"][0]["closed"], True)

        self.assertEqual(len(out["design_prs"]), 1)
        pr = out["design_prs"][0]
        self.assertEqual((pr["repo"], pr["epic"], pr["child"], pr["op"]),
                         ("engine", 10, 13, "triage"))

        self.assertEqual(out["adoptable"],
                         [{"issue": 14, "epic": 10, "title": "late child",
                           "approved": True, "repo": "engine"}])

    def test_triggers_mirror_projector(self):
        state = self._state()
        self.assertEqual(slice_epic_steward(state)["triggers"],
                         project_epic_steward(state))

    def test_pending_proposal_pr_visible_with_null_op(self):
        # In the slice but not the hash: the steward can report it standing
        # by without being woken for it.
        state = _state(
            epics=[_epic(10, checklist=[_entry(13)],
                         labels=["fleet:epic", "fleet:steward-proposal"])],
            prs=[_pr(101, labels=["fleet:design-proposed"],
                     head="claude/13-canvas")],
        )
        out = slice_epic_steward(state)
        self.assertEqual(out["design_prs"][0]["op"], None)
        self.assertEqual(out["triggers"], [])


if __name__ == "__main__":
    unittest.main()
