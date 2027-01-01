"""Hermetic tests for fleet_merge_class.py: the auto-merge lane's path classes,
its lane-account and red-master predicates, its canonical label predicate (and
its drift guard against the merger ladder's park sets), the enablement parser,
the touched-path summary, and the historical 100-PR profile fixture."""

import json
import os
import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
if not (ROOT / "fleet_merge_class.py").is_file():
    print("SKIP: fleet_merge_class.py subject absent", file=sys.stderr)
    sys.exit(3)
sys.path.insert(0, str(ROOT))
import fleet_baseline_status  # noqa: E402
import fleet_gate_reader  # noqa: E402
import fleet_label_guard  # noqa: E402
import fleet_launch_admission as admission  # noqa: E402
import fleet_merge_class as mc  # noqa: E402

FIXTURE = Path(__file__).resolve().parent / "fixtures" / "merge_class_profile.json"

# The eight-row profile of the fixture's 100 PRs: the 100 most recently
# CREATED engine PRs that had merged by 2026-10-13T18:17Z (gh pr list's
# default order), created 2026-10-06..10-13 and merged on five days, the
# window the design issue describes. Its table read 8/3/2/1/12/8/1/65; the
# rebless, docs, docs-agents, claude and objective rows agree exactly, and
# the table's precedence for a test-tree CMake file and two tooling PRs
# that also touch engine/tools or a docs/agents JSON is not recorded, so
# those three rows are pinned to what this fixture and these rules read.
EXPECTED_PROFILE = {"rebless": 8, "docs": 3, "docs-agents": 2, "test": 2,
                    "fleet-tooling": 10, "claude": 8, "objective": 1, "code": 66}
REBLESS_PRS = [4373, 4346, 4326, 4302, 4268, 4236, 4212, 4203]

# Synthetic paths: shaped like the real trees, naming no tracked file.
REBLESS_SET = ["creations/demos/fixture_demo/test/references/macos-debug/zoom4_origin.png",
               "creations/demos/fixture_demo/test/references/manifest.json",
               "docs/pr-screenshots/fixture/after.png"]
DOCS_SET = ["docs/design/fixture-topic.md", "engine/fixture/README.md", "README.md"]
OBJECTIVE = "docs/design/objectives/fixture-objective.md"


def load_fixture():
    return json.loads(FIXTURE.read_text(encoding="utf-8"))


class MergeRefusal(unittest.TestCase):
    def test_github_answers_are_refusals(self):
        for error in (
            "GraphQL: Resource not accessible by integration (mergePullRequest)",
            "GraphQL: Pull request is not mergeable (mergePullRequest)",
            "GraphQL: Unable to determine if workflow can be created or updated due to timeout; "
            "workflows scope may be required. (mergePullRequest)",
            "GraphQL: This pull request is part of a stack and must be merged using the "
            "asynchronous merge REST API. (mergePullRequest)",
            "asynchronous merge unsettled after 300s",
        ):
            with self.subTest(error=error):
                self.assertTrue(mc.is_merge_refusal(error))

    def test_failures_without_a_github_answer_are_transient(self):
        for error in (
            "HTTP 403: API rate limit exceeded for installation",
            "HTTP 502: upstream unavailable",
            'Post "https://api.github.com/graphql": read tcp '
            '10.0.0.94:54971->172.182.252.137:443: read: operation timed out',
            'Put "https://api.github.com/repos/example/project/pulls/10/merge-async": '
            'context deadline exceeded',
            "error connecting to api.github.com",
            "GitHub could not update the pull request. Please try the merge again.",
        ):
            with self.subTest(error=error):
                self.assertFalse(mc.is_merge_refusal(error))


class WorkflowHolds(unittest.TestCase):
    WORKFLOW = ("GraphQL: refusing to allow a GitHub App to create or update workflow "
                "`.github/workflows/x.yml` without `workflows` permission (mergePullRequest)")
    POLICY = "X Pull request o/r#1 is not mergeable: the base branch policy prohibits the merge."
    TIMEOUT = ("GraphQL: Unable to determine if workflow can be created or updated due to "
               "timeout; workflows scope may be required. (mergePullRequest)")

    @staticmethod
    def failed(error, pr=1, head="a", ts="t1", repo="o/r"):
        return {"event": "merge-failed", "repo": repo, "pr": pr, "head": head, "ts": ts,
                "error": error}

    def holds(self, *events):
        return mc.workflow_holds(events, "o/r")

    def test_the_policy_text_belongs_to_the_hold_only_after_the_workflow_text(self):
        self.assertEqual(self.holds(self.failed(self.POLICY), self.failed(self.TIMEOUT)), {})
        self.assertEqual(self.holds(self.failed(self.WORKFLOW, head="b"),
                                    self.failed(self.POLICY)).keys(), {(1, "b")})
        hold = self.holds(self.failed(self.POLICY, ts="t0"), self.failed(self.WORKFLOW),
                          self.failed(self.POLICY, ts="t2"))[(1, "a")]
        self.assertEqual((hold.held, hold.since, hold.refusals, hold.owner),
                         (True, "t1", 2, False))

    def test_another_repository_is_not_read(self):
        self.assertEqual(self.holds(self.failed(self.WORKFLOW, repo="o/other")), {})

    def test_an_outcome_is_for_its_own_head(self):
        outcome = {"event": "workflow-hold", "repo": "o/r", "pr": 1, "outcome": "owner"}
        holds = self.holds(self.failed(self.WORKFLOW), {**outcome, "head": "b"})
        self.assertFalse(holds[(1, "a")].owner)
        holds = self.holds(self.failed(self.WORKFLOW), {**outcome, "head": "a"})
        self.assertTrue(holds[(1, "a")].owner)

    def test_a_release_counts_only_later_refusals_and_drops_the_outcome(self):
        events = [self.failed(self.WORKFLOW),
                  {"event": "workflow-hold", "repo": "o/r", "pr": 1, "head": "a",
                   "outcome": "owner"},
                  {"event": "workflow-hold-released", "repo": "o/r", "pr": 9}]
        self.assertFalse(self.holds(*events)[(1, "a")].held)
        for text in (self.WORKFLOW, self.POLICY):
            hold = self.holds(*events, self.failed(text, ts="t9"))[(1, "a")]
            self.assertEqual((hold.held, hold.since, hold.refusals, hold.owner),
                             (True, "t9", 1, False))

    def test_a_merge_ends_the_pull_requests_holds(self):
        merge = {"event": "merge", "repo": "o/r", "pr": 1, "head": "b"}
        self.assertEqual(self.holds(self.failed(self.WORKFLOW), merge), {})


class ProfileFixture(unittest.TestCase):
    def test_fixture_shape(self):
        fx = load_fixture()
        self.assertEqual(fx["repo"], "jakildev/IrredenEngine")
        self.assertEqual(len(fx["prs"]), 100)
        self.assertTrue(all(pr["files"] for pr in fx["prs"]))
        self.assertEqual(len({pr["number"] for pr in fx["prs"]}), 100)

    def test_profile_counts(self):
        counts = {}
        members = {}
        for pr in load_fixture()["prs"]:
            row = mc.profile_class(pr["files"])
            counts[row] = counts.get(row, 0) + 1
            members.setdefault(row, []).append(pr["number"])
        self.assertEqual(counts, EXPECTED_PROFILE)
        self.assertEqual(members["rebless"], REBLESS_PRS)

    def test_every_row_has_a_class_and_only_all_holds_the_rest(self):
        kinds = {}
        granted = {"rebless": 0, "docs": 0, "all": 0}
        for pr in load_fixture()["prs"]:
            verdict = mc.classify_paths(pr["files"])
            kinds[verdict.kind] = kinds.get(verdict.kind, 0) + 1
            for name in granted:
                granted[name] += mc.grant(verdict, {name})[0]
        self.assertEqual(kinds, {"auto:rebless": EXPECTED_PROFILE["rebless"], "auto:docs": 2,
                                 "auto:all": 89, "human": EXPECTED_PROFILE["objective"]})
        self.assertEqual(granted, {"rebless": 8, "docs": 2, "all": 99})


class ClassifyPaths(unittest.TestCase):
    RATCHET = ["scripts/lint_instruction_size_baseline.json"]

    def test_registered_ratchet_path_has_its_own_class(self):
        verdict = mc.classify_paths(self.RATCHET)
        self.assertEqual(verdict.kind, "auto:ratchet")
        self.assertEqual(verdict.classes, frozenset({"ratchet"}))

    def test_rebless_set(self):
        v = mc.classify_paths(REBLESS_SET)
        self.assertEqual(v.kind, "auto:rebless")
        self.assertEqual(v.classes, frozenset({"rebless"}))

    def test_docs_set(self):
        self.assertEqual(mc.classify_paths(DOCS_SET).kind, "auto:docs")

    def test_mixed_set(self):
        v = mc.classify_paths(REBLESS_SET + DOCS_SET)
        self.assertEqual(v.kind, "auto:mixed")
        self.assertEqual(v.classes, frozenset({"rebless", "docs"}))

    def test_empty_set_is_human(self):
        v = mc.classify_paths([])
        self.assertEqual(v.kind, "human")
        self.assertIn("no changed files", v.reason)

    def test_one_code_file_makes_a_rebless_set_the_all_class(self):
        v = mc.classify_paths(REBLESS_SET + ["engine/render/src/trixel.cpp"])
        self.assertEqual(v.kind, "auto:all")
        self.assertEqual(v.classes, frozenset({"all"}))
        self.assertIn("engine/render/src/trixel.cpp", v.reason)

    def test_docs_exclusions(self):
        self.assertFalse(mc.is_docs_path(OBJECTIVE))
        for path in (".claude/commands/role-fixture.md", ".claude/skills/fixture/SKILL.md",
                     "docs/agents/fixture-protocol.md", "docs/agents/skills/fixture.md",
                     "engine/fixture/CLAUDE.md", "CLAUDE.md",
                     "docs/design/diagram.png", "docs/design/notes.txt"):
            with self.subTest(path=path):
                self.assertFalse(mc.is_docs_path(path))
                self.assertEqual(mc.classify_paths(DOCS_SET + [path]).kind, "auto:all")

    def test_rebless_boundaries(self):
        for path in ("creations/demos/x/test/references/a/b.png", "docs/pr-screenshots/x/y.png",
                     "creations/editors/x/test/references/manifest.json",
                     "creations/x/test/references/macos-debug/a.png",
                     "tools/x/test/references/a.png", "test/references/a.png"):
            with self.subTest(path=path):
                self.assertTrue(mc.is_rebless_path(path))
        for path in ("creations/demos/x/test/gui_sessions/a.json", "creations/demos/x/src/a.cpp",
                     "creations/demos/x/main.cpp", "test/render/references/a.png",
                     "docs/pr-screenshots.md", "creations/x/test/references_tool.cpp",
                     "creations/x/test/fixture_root/test/references/a.png",
                     "test/catalog/fixtures/root/test/references/a.png",
                     "scripts/x/tests/fixture/test/references/a.png"):
            with self.subTest(path=path):
                self.assertFalse(mc.is_rebless_path(path))


class OwnerPaths(unittest.TestCase):
    """A set that touches an objective file is the owner's under every class
    list."""

    def assert_owners(self, path, *sets):
        verdict = mc.classify_paths(*sets)
        self.assertEqual(verdict.kind, "human")
        for enabled in ({"all"}, set(mc.KNOWN_CLASSES)):
            self.assertEqual(mc.grant(verdict, enabled),
                             (False, f"{path} is an objective file, which only the owner merges"))

    def test_one_objective_file_holds_the_whole_set(self):
        for paths in ([OBJECTIVE], ["engine/a.cpp", OBJECTIVE], REBLESS_SET + [OBJECTIVE],
                      DOCS_SET + [OBJECTIVE]):
            with self.subTest(paths=paths):
                self.assert_owners(OBJECTIVE, paths)
        for path in (f"{os.path.dirname(OBJECTIVE)}/README.md", "docs/design/objectives/a/b.png"):
            with self.subTest(path=path):
                self.assert_owners(path, ["engine/a.cpp", path])

    def test_either_side_of_a_rename_holds_it(self):
        self.assert_owners(OBJECTIVE, ["docs/design/fixture-topic.md"], [OBJECTIVE])
        self.assert_owners(OBJECTIVE, [OBJECTIVE], ["docs/design/fixture-topic.md"])

    def test_a_near_miss_and_another_rename_keep_their_class(self):
        for paths, renamed_from, kind in (
                (["docs/design/objectives-notes.md"], [], "auto:docs"),
                (["docs/design/objectives.md"], [], "auto:docs"),
                (["creations/x/docs/design/objectives/a.cpp"], [], "auto:all"),
                (DOCS_SET, ["engine/a.cpp"], "auto:docs"),
                (REBLESS_SET, ["docs/design/fixture-topic.md"], "auto:rebless")):
            with self.subTest(paths=paths):
                self.assertEqual(mc.classify_paths(paths, renamed_from).kind, kind)


class Grant(unittest.TestCase):
    def test_disabled_lane_grants_nothing(self):
        ok, reason = mc.grant(mc.classify_paths(REBLESS_SET), ())
        self.assertFalse(ok)
        self.assertIn("lane disabled", reason)

    def test_enabled_class_grants(self):
        ok, reason = mc.grant(mc.classify_paths(REBLESS_SET), {"rebless"})
        self.assertTrue(ok)
        self.assertEqual(reason, "auto:rebless")

    def test_ratchet_class_is_disabled_until_explicitly_enabled(self):
        verdict = mc.classify_paths(["scripts/lint_instruction_size_baseline.json"])
        self.assertFalse(mc.grant(verdict, {"rebless"})[0])
        self.assertTrue(mc.grant(verdict, {"ratchet"})[0])

    def test_docs_needs_its_own_class(self):
        ok, reason = mc.grant(mc.classify_paths(DOCS_SET), {"rebless"})
        self.assertFalse(ok)
        self.assertIn("class docs not enabled", reason)

    def test_mixed_needs_both(self):
        mixed = mc.classify_paths(REBLESS_SET + DOCS_SET)
        self.assertFalse(mc.grant(mixed, {"rebless"})[0])
        self.assertFalse(mc.grant(mixed, {"docs"})[0])
        self.assertTrue(mc.grant(mixed, {"rebless", "docs"})[0])

    def test_the_narrow_classes_never_grant_a_code_set(self):
        ok, reason = mc.grant(mc.classify_paths(["engine/a.cpp"]), {"rebless", "docs"})
        self.assertFalse(ok)
        self.assertEqual(reason, "engine/a.cpp is outside the rebless and docs classes; "
                                 "class all not enabled")

    def test_all_grants_every_non_empty_set_under_its_own_class(self):
        for paths, kind in ((["engine/a.cpp"], "auto:all"), (REBLESS_SET, "auto:rebless"),
                            (DOCS_SET, "auto:docs"), (REBLESS_SET + DOCS_SET, "auto:mixed"),
                            ([".claude/commands/role-fixture.md"], "auto:all")):
            with self.subTest(kind=kind):
                self.assertEqual(mc.grant(mc.classify_paths(paths), {"all"}), (True, kind))

    def test_an_empty_set_never_grants(self):
        ok, reason = mc.grant(mc.classify_paths([]), {"all", "rebless", "docs"})
        self.assertFalse(ok)
        self.assertIn("no changed files", reason)


SMOKE_DEBT = ["fleet:needs-macos-smoke", "fleet:needs-windows-smoke", "fleet:needs-linux-smoke"]
NON_BLOCKING = ["fleet:human-deferred", *SMOKE_DEBT, "fleet:verified-windows",
                "fleet:authored-on-macos", "fleet:author-claude", "fleet:author-codex",
                "fleet:runtime-claude", "fleet:needs-macos-host"]


class LabelPredicate(unittest.TestCase):
    def test_approved_alone_admits(self):
        self.assertIsNone(mc.label_block_reason(["fleet:approved"]))

    def test_non_blocking_labels_admit(self):
        self.assertIsNone(mc.label_block_reason(["fleet:approved", *NON_BLOCKING]))
        for label in NON_BLOCKING:
            with self.subTest(label=label):
                self.assertFalse(mc.covers(label))

    def test_owed_smoke_refuses_only_where_the_lane_waits_for_it(self):
        for label in SMOKE_DEBT:
            with self.subTest(label=label):
                self.assertIsNone(mc.label_block_reason(["fleet:approved", label]))
                self.assertEqual(
                    mc.label_block_reason(["fleet:approved", label], smoke_waits=True),
                    f"smoke still owed ({label}; FLEET_AUTOMERGE_SMOKE_DEBT=wait)")
        waiting = [label for label in NON_BLOCKING if label not in SMOKE_DEBT]
        self.assertIsNone(mc.label_block_reason(["fleet:approved", *waiting], smoke_waits=True))
        for label in ("fleet:needs-windows-smoke-extra", "fleet:needs--smoke", "needs-macos-smoke",
                      "fleet:needs-macos-host"):
            with self.subTest(label=label):
                self.assertFalse(mc.is_smoke_debt(label))

    def test_missing_approval_refuses(self):
        self.assertEqual(mc.label_block_reason(NON_BLOCKING), "missing fleet:approved")
        self.assertEqual(mc.label_block_reason([]), "missing fleet:approved")

    def test_every_exact_blocker_refuses(self):
        for label in sorted(mc.BLOCKING_EXACT):
            with self.subTest(label=label):
                self.assertEqual(mc.label_block_reason(["fleet:approved", label]),
                                 f"blocked by label {label}")

    def test_every_prefix_blocker_refuses(self):
        for prefix in mc.BLOCKING_PREFIXES:
            label = prefix + "mac-pool-3"
            with self.subTest(label=label):
                self.assertEqual(mc.label_block_reason(["fleet:approved", label]),
                                 f"blocked by label {label}")

    def test_a_merge_hold_bound_to_a_head_refuses_every_other_head(self):
        head, other = "a1" * 20, "b2" * 20
        bound = f"fleet:merge-hold-7.{head[:12]}"
        older = f"fleet:merge-hold-7.{'c' * 12}"
        for labels in ([bound], [bound, older], [bound, f"fleet:merge-hold-8.{head[:12]}"]):
            with self.subTest(labels=labels):
                self.assertIsNone(mc.label_block_reason(["fleet:approved", *labels], head=head))
        for labels, on in (([bound], other), ([bound], None), ([bound], ""), ([bound], head[:9]),
                           ([bound, "fleet:merge-hold-7"], head),
                           ([bound, f"fleet:merge-hold-8.{other[:12]}"], head),
                           (["fleet:merge-hold-7"], head), (["fleet:merge-hold"], head),
                           ([f"fleet:merge-hold-7.{head[:7]}"], head),
                           ([f"{bound}.0c1d2e"], head), ([bound, older], other),
                           ([f"fleet:merge-hold-.{head[:12]}"], head)):
            with self.subTest(labels=labels, on=on):
                self.assertIn("blocked by label fleet:merge-hold", mc.label_block_reason(
                    ["fleet:approved", *labels], head=on) or "")

    def test_human_hold_and_human_approved_refuse(self):
        for label in ("human:hold", "human:approved", "human:owned",
                      "human:baseline-raise-later", "human:baseline"):
            with self.subTest(label=label):
                self.assertIsNotNone(mc.label_block_reason(["fleet:approved", label]))
                self.assertTrue(mc.covers(label))

    def test_the_owners_baseline_permit_refuses_nothing_and_grants_nothing(self):
        permit = fleet_baseline_status.OWNER_LABEL
        self.assertIsNone(mc.label_block_reason(["fleet:approved", permit]))
        self.assertFalse(mc.covers(permit))
        self.assertEqual(mc.label_block_reason([permit]), "missing fleet:approved")
        self.assertEqual(mc.label_block_reason(["fleet:approved", permit, "human:hold"]),
                         "blocked by label human:hold")
        self.assertEqual(mc.BASELINE_RAISE_LABEL, permit)

    def test_the_label_guard_covers_every_human_label_the_lane_acts_on(self):
        """`human:hold` refuses a merge and the permit lets a raise through, so
        a dispatched session may write neither."""
        self.assertEqual(fleet_label_guard.OWNER_LABELS,
                         {"human:hold", mc.BASELINE_RAISE_LABEL})

    def test_checks_red_is_information_only(self):
        """The auto-merge lane reads the rollup itself; the label never gates it."""
        self.assertIsNone(mc.label_block_reason(["fleet:approved", "fleet:checks-red"]))
        self.assertFalse(mc.covers("fleet:checks-red"))

    def test_auto_merged_refuses_a_second_pass(self):
        self.assertIsNotNone(mc.label_block_reason(["fleet:approved", "fleet:auto-merged"]))

    def test_covers_is_falsifiable(self):
        self.assertFalse(mc.covers("fleet:no-such-label"))
        self.assertFalse(mc.covers("fleet:no-such-prefix-"))


class LaneAccounts(unittest.TestCase):
    AUTHORS = frozenset({"jakildev"})

    def test_a_lane_account_on_a_repository_branch_admits(self):
        for login in ("jakildev", "JakilDev"):
            with self.subTest(login=login):
                self.assertIsNone(mc.author_block_reason(login, False, self.AUTHORS))

    def test_every_other_shape_refuses(self):
        rows = (("stranger", False, "opened by stranger, not a lane account"),
                ("jakildev-impostor", False, "not a lane account"),
                ("jakildev", True, "head branch is in a fork"),
                ("jakildev", None, "head branch is in a fork"),
                ("", False, "PR author unreadable"),
                (None, False, "PR author unreadable"))
        for login, cross, fragment in rows:
            with self.subTest(login=login, cross=cross):
                self.assertIn(fragment, mc.author_block_reason(login, cross, self.AUTHORS))


class MasterRed(unittest.TestCase):
    def test_green_master_admits(self):
        self.assertIsNone(mc.master_red_block_reason([], [7]))
        self.assertIsNone(mc.master_red_block_reason([], []))

    def test_a_tracker_holds_all_but_its_fix(self):
        self.assertEqual(mc.master_red_block_reason([905, 900, 905], [7]),
                         "master is red (#900, #905): only a PR that closes it merges")
        self.assertIsNotNone(mc.master_red_block_reason([900], []))
        self.assertIsNone(mc.master_red_block_reason([900, 905], [7, 905]))


class MergedThrough(unittest.TestCase):
    """Which open incidents a PR may merge through, on its trial's word."""

    SUITES = mc.SUITE_WORKFLOW

    def gate(self, trackers, closes=(), **policy):
        fields = {"master_red_through": True, "trial_enabled": True, **policy}
        return mc.master_red_gate(
            trackers, closes, mc.Enablement(frozenset({"all"}), 0, (), **fields))

    def held(self, *numbers):
        return (), mc.master_red_block_reason(numbers, [])

    def test_suite_incidents_alone_let_a_pr_through(self):
        self.assertEqual(self.gate({905: self.SUITES, 900: self.SUITES}), ((900, 905), None))
        self.assertEqual(self.gate({}), ((), None))

    def test_any_other_incident_holds_every_pr_that_closes_no_incident(self):
        for other in ("engine-tests.yml", None):
            with self.subTest(other=other):
                trackers = {900: self.SUITES, 905: other}
                self.assertEqual(self.gate(trackers), self.held(905))
                self.assertEqual(self.gate(trackers, closes=[7]), self.held(905))
                self.assertEqual(self.gate(trackers, closes=[900]), ((), None))
                self.assertEqual(self.gate(trackers, closes=[905]), ((), None))
                self.assertEqual(self.gate(trackers, closes=[900, 905]), ((), None))
                self.assertEqual(self.gate({905: other}, closes=[905]), ((), None))

    def test_the_fix_of_one_of_two_other_incidents_passes(self):
        trackers = {905: "engine-tests.yml", 906: None}
        self.assertEqual(self.gate(trackers, closes=[906]), ((), None))

    def test_hold_passes_the_fix_of_any_open_incident(self):
        trackers = {900: self.SUITES, 905: "engine-tests.yml"}
        for closes in ([900], [905], [900, 905]):
            self.assertEqual(self.gate(trackers, closes, master_red_through=False), ((), None))
        self.assertEqual(self.gate(trackers, master_red_through=False), self.held(900, 905))

    def test_a_pr_that_closes_an_incident_is_judged_as_the_fix(self):
        self.assertEqual(self.gate({900: self.SUITES}, closes=[900]), ((), None))

    def test_hold_or_no_trial_lets_nothing_through(self):
        for off in ("master_red_through", "trial_enabled"):
            self.assertEqual(self.gate({900: self.SUITES}, **{off: False}), self.held(900))


class ClosingNumbers(unittest.TestCase):
    SLUG = "example-owner/Example"

    @staticmethod
    def ref(number, owner=None, name=None):
        ref = {"number": number}
        if owner is not None:
            ref["repository"] = {"name": name, "owner": {"login": owner}}
        return ref

    def test_same_repo_references_in_any_case(self):
        pr = {"closingIssuesReferences": [self.ref(7, "Example-Owner", "example"),
                                          self.ref(8, "example-owner", "Example")]}
        self.assertEqual(mc.closing_numbers(pr, self.SLUG), {7, 8})

    def test_another_repository_is_not_closed_here(self):
        pr = {"closingIssuesReferences": [self.ref(7, "example-owner", "Other")]}
        self.assertEqual(mc.closing_numbers(pr, self.SLUG), set())

    def test_a_reference_without_its_repository_counts_as_this_one(self):
        self.assertEqual(mc.closing_numbers({"closingIssuesReferences": [self.ref(9)]},
                                            self.SLUG), {9})

    def test_missing_or_malformed_references_close_nothing(self):
        for refs in (None, [], ["9"], [{"number": "9"}], [{}]):
            with self.subTest(refs=refs):
                self.assertEqual(
                    mc.closing_numbers({"closingIssuesReferences": refs}, self.SLUG), set())
        self.assertEqual(mc.closing_numbers({}, self.SLUG), set())


class DropSupersededCancelled(unittest.TestCase):
    GREEN = ("SUCCESS", "SKIPPED")

    @staticmethod
    def run_(conclusion, started, name="lint", workflow="Lint", status="COMPLETED"):
        return {"__typename": "CheckRun", "name": name, "workflowName": workflow,
                "status": status, "conclusion": conclusion, "startedAt": started}

    def kept(self, rollup):
        return [(r.get("conclusion"), r.get("startedAt"))
                for r in mc.drop_superseded_cancelled(rollup, self.GREEN)]

    def test_a_cancelled_run_a_later_green_run_replaced_is_dropped(self):
        for conclusion in self.GREEN:
            with self.subTest(conclusion=conclusion):
                rollup = [self.run_("CANCELLED", "2026-01-01T00:00:01Z"),
                          self.run_(conclusion, "2026-01-01T00:00:02Z")]
                self.assertEqual(self.kept(rollup), [(conclusion, "2026-01-01T00:00:02Z")])

    def test_listing_order_does_not_matter(self):
        rollup = [self.run_("SUCCESS", "2026-01-01T00:00:02Z"),
                  self.run_("CANCELLED", "2026-01-01T00:00:01Z")]
        self.assertEqual(self.kept(rollup), [("SUCCESS", "2026-01-01T00:00:02Z")])

    def test_a_cancelled_run_that_is_the_newest_stays(self):
        rollup = [self.run_("SUCCESS", "2026-01-01T00:00:01Z"),
                  self.run_("CANCELLED", "2026-01-01T00:00:02Z")]
        self.assertEqual(len(self.kept(rollup)), 2)
        same_second = [self.run_("SUCCESS", "2026-01-01T00:00:01Z"),
                       self.run_("CANCELLED", "2026-01-01T00:00:01Z")]
        self.assertEqual(len(self.kept(same_second)), 2)

    def test_only_a_green_successor_supersedes(self):
        for conclusion in ("FAILURE", "NEUTRAL", "CANCELLED", "TIMED_OUT", None):
            with self.subTest(conclusion=conclusion):
                rollup = [self.run_("CANCELLED", "2026-01-01T00:00:01Z"),
                          self.run_(conclusion, "2026-01-01T00:00:02Z")]
                self.assertEqual(len(self.kept(rollup)), 2)
        running = [self.run_("CANCELLED", "2026-01-01T00:00:01Z"),
                   self.run_("SUCCESS", "2026-01-01T00:00:02Z", status="IN_PROGRESS")]
        self.assertEqual(len(self.kept(running)), 2)

    def test_nothing_but_a_cancelled_run_is_ever_dropped(self):
        for conclusion in ("FAILURE", "TIMED_OUT", "STARTUP_FAILURE", "ACTION_REQUIRED",
                           "STALE", "NEUTRAL"):
            with self.subTest(conclusion=conclusion):
                rollup = [self.run_(conclusion, "2026-01-01T00:00:01Z"),
                          self.run_("SUCCESS", "2026-01-01T00:00:02Z")]
                self.assertEqual(len(self.kept(rollup)), 2)
        unfinished = [self.run_("CANCELLED", "2026-01-01T00:00:01Z", status="IN_PROGRESS"),
                      self.run_("SUCCESS", "2026-01-01T00:00:02Z")]
        self.assertEqual(len(self.kept(unfinished)), 2)

    def test_another_check_or_workflow_supersedes_nothing(self):
        cancelled = self.run_("CANCELLED", "2026-01-01T00:00:01Z")
        for other in (self.run_("SUCCESS", "2026-01-01T00:00:02Z", name="build"),
                      self.run_("SUCCESS", "2026-01-01T00:00:02Z", workflow="Other")):
            with self.subTest(other=(other["name"], other["workflowName"])):
                self.assertEqual(len(self.kept([cancelled, other])), 2)

    def test_a_run_with_no_start_time_is_never_ordered(self):
        green = self.run_("SUCCESS", "2026-01-01T00:00:02Z")
        for started in (None, "", "0001-01-01T00:00:00Z", 5):
            with self.subTest(started=started):
                self.assertEqual(len(self.kept([self.run_("CANCELLED", started), green])), 2)
        cancelled = self.run_("CANCELLED", "2026-01-01T00:00:01Z")
        for started in (None, "", "0001-01-01T00:00:00Z"):
            with self.subTest(green_started=started):
                self.assertEqual(len(self.kept([cancelled, self.run_("SUCCESS", started)])), 2)

    def test_other_entries_pass_through_in_order(self):
        status = {"__typename": "StatusContext", "context": "lint", "state": "SUCCESS"}
        untyped = {"name": "lint", "workflowName": "Lint", "status": "COMPLETED",
                   "conclusion": "CANCELLED", "startedAt": "2026-01-01T00:00:01Z"}
        rollup = ["junk", status, untyped, self.run_("SUCCESS", "2026-01-01T00:00:02Z")]
        self.assertEqual(mc.drop_superseded_cancelled(rollup, self.GREEN), rollup)

    def test_an_empty_or_missing_rollup_is_an_empty_list(self):
        self.assertEqual(mc.drop_superseded_cancelled(None, self.GREEN), [])
        self.assertEqual(mc.drop_superseded_cancelled([], self.GREEN), [])


class SummarizePaths(unittest.TestCase):
    def test_areas_order_by_file_count_and_cap(self):
        paths = (["engine/render/src/a.cpp", "engine/render/src/b.cpp", "engine/render/c.hpp",
                  "engine/world/a.cpp", "engine/world/b.cpp", "creations/demos/x/main.cpp",
                  "test/a.cpp", "cmake/x.cmake", "README.md", "engine/toplevel.txt"])
        summary = mc.summarize_paths(paths)
        self.assertEqual(summary["files"], 10)
        self.assertEqual(summary["areas"], ["engine/render", "engine/world", "(root)", "cmake"])
        self.assertEqual(len(summary["areas"]), mc.MAX_AREAS)
        self.assertEqual(summary["flags"], [])

    def test_area_boundaries(self):
        rows = (("README.md", "(root)"), ("engine/toplevel.txt", "engine"),
                ("engine/render/a.cpp", "engine/render"), ("scripts/fleet/x", "scripts/fleet"),
                ("scripts/x.py", "scripts"), ("docs/design/a.md", "docs/design"),
                ("test/render/a.cpp", "test"), (".github/workflows/a.yml", ".github"))
        for path, area in rows:
            with self.subTest(path=path):
                self.assertEqual(mc.path_area(path), area)

    def test_flags(self):
        rows = ((["engine/a/x.cpp"], []),
                (["scripts/fleet/fleet-x"], ["fleet-control"]),
                ([".github/workflows/a.yml"], ["fleet-control"]),
                (["docs/agents/FLEET.md"], ["fleet-control"]),
                (["docs/design/objectives/a.md"], ["fleet-control"]),
                (["engine/render/CLAUDE.md"], ["instructions"]),
                (["AGENTS.md"], ["instructions"]),
                ([".claude/commands/role-x.md", "CLAUDE.md"], ["fleet-control", "instructions"]),
                (["scripts/fleet_adjacent/x", "docs/agents.md"], []))
        for paths, flags in rows:
            with self.subTest(paths=paths):
                self.assertEqual(mc.summarize_paths(paths)["flags"], flags)


class RereviewState(unittest.TestCase):
    """One rule over both spellings: the rollup's upper and the runs API's lower."""

    NAME = mc.REREVIEW_WORKFLOW_PREFIX + " on push to approved PR"

    def test_every_state(self):
        rows = [
            ("queued", None, "pending"),
            ("in_progress", None, "pending"),
            ("completed", "success", "kept"),
            ("completed", "skipped", "skipped"),
            ("completed", "failure", "unsettled"),
            ("completed", "cancelled", "unsettled"),
            ("completed", None, "unsettled"),
        ]
        for status, conclusion, expected in rows:
            for spell in (str.lower, str.upper):
                with self.subTest(status=status, conclusion=conclusion, spell=spell.__name__):
                    self.assertEqual(mc.rereview_state(
                        self.NAME, spell(status), conclusion and spell(conclusion)), expected)

    def test_skipped_neither_holds_nor_vouches(self):
        rows = [("pending", True, False), ("unsettled", True, False),
                ("kept", False, True), ("skipped", False, False), (None, False, False)]
        for state, holds, vouches in rows:
            with self.subTest(state=state):
                self.assertEqual(mc.rereview_holds(state), holds)
                self.assertEqual(mc.rereview_vouches(state), vouches)

    def test_another_workflow_says_nothing(self):
        for name in ("Comment Refs", "", None):
            with self.subTest(name=name):
                self.assertIsNone(mc.rereview_state(name, "queued", None))


def rebase_skip_tokens():
    return fleet_gate_reader.REBASE_SKIP_LABEL_RE.pattern.split("|")


class ParkSetDrift(unittest.TestCase):
    """The lane's predicate stays a superset of both existing merger park sets."""

    def test_scout_projection_skip_labels_are_covered(self):
        labels = admission.MERGER_PROJECTION_SKIP_LABELS
        self.assertGreaterEqual(len(labels), 10)
        for label in labels:
            with self.subTest(label=label):
                self.assertTrue(mc.covers(label), f"{label} would not refuse an auto-merge")

    def test_scout_llm_skip_set_is_covered(self):
        for label in (*admission.MERGER_LLM_SKIP_LABELS, *admission.MERGER_LLM_SKIP_PREFIXES):
            with self.subTest(label=label):
                self.assertTrue(mc.covers(label))

    def test_rebase_skip_re_is_covered(self):
        tokens = rebase_skip_tokens()
        self.assertGreaterEqual(len(tokens), 10)
        for token in tokens:
            with self.subTest(token=token):
                self.assertTrue(mc.covers(token), f"{token} would not refuse an auto-merge")

    def test_drift_guard_detects_a_new_park_label(self):
        """Mutation control: a label the ladder could gain tomorrow is not
        covered, so the three tests above are not tautologies."""
        self.assertFalse(mc.covers("fleet:parked-for-a-reason-not-yet-invented"))


class Enablement(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.conf = Path(self.temp.name) / "fleet-up.conf"
        self.saved = os.environ.pop("FLEET_AUTOMERGE_CLASSES", None)

    def tearDown(self):
        if self.saved is not None:
            os.environ["FLEET_AUTOMERGE_CLASSES"] = self.saved
        self.temp.cleanup()

    def read(self, text):
        self.conf.write_text(text, encoding="utf-8")
        return mc.read_enablement(self.conf)

    def test_missing_conf_enables_nothing(self):
        en = mc.read_enablement(self.conf)
        self.assertFalse(en.enabled)
        self.assertEqual(en.hold_secs, 0)
        self.assertTrue(en.problems)

    def test_unset_knob_enables_nothing(self):
        en = self.read("FLEET_RUNTIMES=claude\n")
        self.assertFalse(en.enabled)
        self.assertEqual(en.problems, ())

    def test_first_wave(self):
        en = self.read("FLEET_AUTOMERGE_CLASSES=rebless\n")
        self.assertEqual(en.classes, frozenset({"rebless"}))
        self.assertEqual(en.hold_secs, 0)

    def test_quoted_two_classes_and_hold(self):
        en = self.read('export FLEET_AUTOMERGE_CLASSES="rebless, docs"  # both waves\n'
                       "FLEET_AUTOMERGE_HOLD_SECS=1800\n")
        self.assertEqual(en.classes, frozenset({"rebless", "docs"}))
        self.assertEqual(en.hold_secs, 1800)

    def test_unknown_class_enables_nothing(self):
        en = self.read("FLEET_AUTOMERGE_CLASSES=rebless,code\n")
        self.assertFalse(en.enabled)
        self.assertIn("unknown class 'code'", en.problems[0])

    def test_malformed_hold_enables_nothing(self):
        en = self.read("FLEET_AUTOMERGE_CLASSES=rebless\nFLEET_AUTOMERGE_HOLD_SECS=soon\n")
        self.assertFalse(en.enabled)
        self.assertTrue(any("HOLD_SECS" in p for p in en.problems))

    def test_malformed_value_enables_nothing(self):
        for text in ('FLEET_AUTOMERGE_CLASSES="rebless\n',
                     "FLEET_AUTOMERGE_CLASSES='rebless\n",
                     'FLEET_AUTOMERGE_CLASSES="rebless"junk\n',
                     "FLEET_AUTOMERGE_CLASSES='rebless'junk\n",
                     'FLEET_AUTOMERGE_CLASSES="rebless"#x\n',
                     'FLEET_AUTOMERGE_CLASSES="rebless""docs"\n',
                     'FLEET_AUTOMERGE_CLASSES="rebless" junk\n',
                     "FLEET_AUTOMERGE_CLASSES=rebless rebless\n",
                     'FLEET_AUTOMERGE_CLASSES=rebless\nFLEET_AUTOMERGE_HOLD_SECS="60\n',
                     'FLEET_AUTOMERGE_CLASSES=rebless\nFLEET_AUTOMERGE_HOLD_SECS="60"0\n'):
            with self.subTest(text=text):
                en = self.read(text)
                self.assertFalse(en.enabled)
                self.assertEqual(en.classes, frozenset())
                self.assertTrue(any("malformed" in p for p in en.problems))

    def test_malformed_value_parses_to_none(self):
        self.assertIsNone(mc.parse_conf_text('FLEET_AUTOMERGE_CLASSES="rebless\n')
                          ["FLEET_AUTOMERGE_CLASSES"])
        self.assertIsNone(mc.parse_conf_text('FLEET_AUTOMERGE_CLASSES="rebless"junk\n')
                          ["FLEET_AUTOMERGE_CLASSES"])
        self.assertEqual(mc.parse_conf_text('FLEET_AUTOMERGE_CLASSES=""\n')
                         ["FLEET_AUTOMERGE_CLASSES"], "")

    @unittest.skipUnless(shutil.which("bash"), "bash not on PATH")
    def test_accepted_values_match_what_bash_sources(self):
        # The parser's admitted values are the ones bash itself would assign;
        # a glued-on suffix is where the two diverge, so it must be refused.
        for line in ('FLEET_AUTOMERGE_CLASSES=rebless',
                     'FLEET_AUTOMERGE_CLASSES="rebless, docs"  # both waves',
                     "FLEET_AUTOMERGE_CLASSES='rebless'",
                     'export FLEET_AUTOMERGE_CLASSES=rebless,docs # c',
                     'FLEET_AUTOMERGE_CLASSES=rebless#x',
                     'FLEET_AUTOMERGE_CLASSES= # empty',
                     'FLEET_AUTOMERGE_CLASSES=',
                     'FLEET_AUTOMERGE_CLASSES="rebless"junk',
                     'FLEET_AUTOMERGE_CLASSES="rebless""docs"'):
            with self.subTest(line=line):
                self.conf.write_text(line + "\n", encoding="utf-8")
                sourced = subprocess.run(
                    [shutil.which("bash") or "bash", "-c",
                     'source "$1"; printf %s "$FLEET_AUTOMERGE_CLASSES"', "_", str(self.conf)],
                    capture_output=True, text=True, check=True).stdout
                parsed = mc.parse_conf_text(line)["FLEET_AUTOMERGE_CLASSES"]
                if parsed is not None:
                    self.assertEqual(parsed, sourced)
                else:
                    self.assertNotIn(sourced, ("rebless", "rebless, docs"))

    def test_comment_and_last_assignment(self):
        en = self.read("# FLEET_AUTOMERGE_CLASSES=docs\nFLEET_AUTOMERGE_CLASSES=docs\n"
                       "FLEET_AUTOMERGE_CLASSES=rebless\n")
        self.assertEqual(en.classes, frozenset({"rebless"}))

    def test_environment_never_enables(self):
        os.environ["FLEET_AUTOMERGE_CLASSES"] = "rebless"
        self.assertFalse(mc.read_enablement(self.conf).enabled)
        self.assertFalse(self.read("FLEET_RUNTIMES=claude\n").enabled)

    def test_smoke_debt_policy(self):
        for text, waits in (("", False), ("FLEET_AUTOMERGE_SMOKE_DEBT=merge\n", False),
                            ('FLEET_AUTOMERGE_SMOKE_DEBT=""\n', False),
                            ('FLEET_AUTOMERGE_SMOKE_DEBT="wait"  # until verified\n', True)):
            with self.subTest(text=text):
                en = self.read("FLEET_AUTOMERGE_CLASSES=all\n" + text)
                self.assertTrue(en.enabled)
                self.assertEqual(en.smoke_waits, waits)
        for text, problem in (("FLEET_AUTOMERGE_SMOKE_DEBT=block\n", "not merge or wait"),
                              ("FLEET_AUTOMERGE_SMOKE_DEBT=WAIT\n", "not merge or wait"),
                              ('FLEET_AUTOMERGE_SMOKE_DEBT="wait\n', "malformed")):
            with self.subTest(text=text):
                en = self.read("FLEET_AUTOMERGE_CLASSES=all\n" + text)
                self.assertFalse(en.enabled)
                self.assertFalse(en.smoke_waits)
                self.assertTrue(any(problem in p for p in en.problems))

    def test_trial_switch_defaults_on_and_accepts_only_on_or_off(self):
        self.assertTrue(self.read("FLEET_AUTOMERGE_CLASSES=all\n").trial_enabled)
        self.assertTrue(
            self.read("FLEET_AUTOMERGE_CLASSES=all\nFLEET_AUTOMERGE_TRIAL=on\n")
            .trial_enabled
        )
        self.assertFalse(
            self.read("FLEET_AUTOMERGE_CLASSES=all\nFLEET_AUTOMERGE_TRIAL=off\n")
            .trial_enabled
        )
        for value in ("yes", "ON", "", "maybe"):
            with self.subTest(value=value):
                en = self.read(
                    f"FLEET_AUTOMERGE_CLASSES=all\nFLEET_AUTOMERGE_TRIAL={value}\n"
                )
                self.assertFalse(en.enabled)
                self.assertTrue(any("AUTOMERGE_TRIAL" in problem for problem in en.problems))

    def test_master_red_policy_defaults_to_through(self):
        for text, through in (("", True), ("FLEET_AUTOMERGE_MASTER_RED=through\n", True),
                              ('FLEET_AUTOMERGE_MASTER_RED="hold"\n', False)):
            with self.subTest(text=text):
                en = self.read("FLEET_AUTOMERGE_CLASSES=all\n" + text)
                self.assertTrue(en.enabled)
                self.assertEqual(en.master_red_through, through)
        for value in ("on", "THROUGH", "", '"hold'):
            with self.subTest(value=value):
                en = self.read(f"FLEET_AUTOMERGE_CLASSES=all\nFLEET_AUTOMERGE_MASTER_RED={value}\n")
                self.assertFalse(en.enabled)
                self.assertFalse(en.master_red_through)
                self.assertTrue(any("MASTER_RED" in problem for problem in en.problems))

    def test_revert_minutes(self):
        key = "FLEET_MASTER_RED_REVERT_MINS"
        self.assertEqual(self.read("").revert_minutes, 60)
        self.assertIn(f"# {key}=60", (ROOT / "fleet-up.conf.sample").read_text(encoding="utf-8"))
        for value in ("0", "15", '"120"'):
            self.assertEqual(self.read(f"{key}={value}").revert_minutes, int(value.strip('"')))
        for value in ("", "-1", "1.5", "ten", '"10'):
            result = self.read(f"FLEET_AUTOMERGE_CLASSES=all\n{key}={value}")
            self.assertFalse(result.enabled)
            self.assertEqual(result.revert_minutes, 0)
            self.assertIn(key, result.problems[0])

    def test_the_sample_lists_both_policies(self):
        sample = (ROOT / "fleet-up.conf.sample").read_text(encoding="utf-8")
        self.assertIn('# FLEET_AUTOMERGE_MASTER_RED="through"', sample)
        self.assertIn("`hold`: only a PR that closes the incident merges", sample)

    def test_authors_default_to_empty_and_resolve_to_the_owner(self):
        en = self.read("FLEET_AUTOMERGE_CLASSES=all\n")
        self.assertEqual(en.classes, frozenset({"all"}))
        self.assertEqual(en.authors, frozenset())
        self.assertEqual(mc.lane_authors(en, "JakilDev/IrredenEngine"), frozenset({"jakildev"}))

    def test_authors_are_lower_cased_logins(self):
        en = self.read('FLEET_AUTOMERGE_CLASSES=all\n'
                       'FLEET_AUTOMERGE_AUTHORS="JakilDev, app/Fleet-Bot dependabot[bot]"\n')
        self.assertEqual(en.authors, frozenset({"jakildev", "app/fleet-bot", "dependabot[bot]"}))
        self.assertEqual(mc.lane_authors(en, "other/repo"), en.authors)

    def test_malformed_authors_enable_nothing(self):
        for text, problem in (("FLEET_AUTOMERGE_AUTHORS=owner/repository\n", "not an account"),
                              ("FLEET_AUTOMERGE_AUTHORS=-lead\n", "not an account"),
                              ("FLEET_AUTOMERGE_AUTHORS=a*\n", "not an account"),
                              ('FLEET_AUTOMERGE_AUTHORS="jakildev\n', "malformed"),
                              ("FLEET_AUTOMERGE_AUTHORS=jakildev other\n", "malformed")):
            with self.subTest(text=text):
                en = self.read("FLEET_AUTOMERGE_CLASSES=all\n" + text)
                self.assertFalse(en.enabled)
                self.assertEqual(en.authors, frozenset())
                self.assertTrue(any(problem in p for p in en.problems))

    def test_repos_default_to_engine(self):
        for text in ("FLEET_AUTOMERGE_CLASSES=rebless\n",
                     'FLEET_AUTOMERGE_CLASSES=rebless\nFLEET_AUTOMERGE_REPOS=""\n'):
            with self.subTest(text=text):
                self.assertEqual(self.read(text).repos, frozenset({"engine"}))

    def test_repos_opt_in(self):
        en = self.read('FLEET_AUTOMERGE_CLASSES=rebless\nFLEET_AUTOMERGE_REPOS="engine game"\n')
        self.assertEqual(en.repos, frozenset({"engine", "game"}))
        en = self.read("FLEET_AUTOMERGE_CLASSES=rebless\nFLEET_AUTOMERGE_REPOS=game\n")
        self.assertEqual(en.repos, frozenset({"game"}))

    def test_malformed_repos_enable_nothing(self):
        for text, problem in (("FLEET_AUTOMERGE_REPOS=engine,other\n", "unknown repo 'other'"),
                              ("FLEET_AUTOMERGE_REPOS=jakildev/IrredenEngine\n", "unknown repo"),
                              ('FLEET_AUTOMERGE_REPOS="engine game\n', "malformed"),
                              ("FLEET_AUTOMERGE_REPOS=engine game\n", "malformed")):
            with self.subTest(text=text):
                en = self.read("FLEET_AUTOMERGE_CLASSES=rebless\n" + text)
                self.assertFalse(en.enabled)
                self.assertEqual(en.repos, frozenset())
                self.assertTrue(any(problem in p for p in en.problems))


if __name__ == "__main__":
    unittest.main()
