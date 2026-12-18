"""Hermetic tests for fleet_restack_carry.py: the strict restack proof over
real git sandboxes, and the provenance-check writer against a fail-closed
GitHub stub. No network: every API call the stub does not model raises."""
import contextlib
import copy
import importlib
import io
import os
import re
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

_HERE = Path(__file__).resolve().parent
_ROOT = _HERE.parents[2]
sys.path.insert(0, str(_HERE.parent))
try:
    carry = importlib.import_module("fleet_restack_carry")
except ImportError:
    carry = None

REPO = "acme/widgets"
APP = 15368
BEFORE = "b" * 40
AFTER = "a" * 40
CONTEXTS = ("comment-refs", "instruction-size", "no-plan-files", "closes-lint", "whitespace")
MARKER = "restack-carry"
PARENT_REF = "claude/1-parent"


def setUpModule():
    tmp = tempfile.mkdtemp(prefix="restack-carry-home.")
    os.environ.update({"HOME": tmp, "GIT_CONFIG_GLOBAL": os.devnull, "GIT_CONFIG_NOSYSTEM": "1",
                       "GIT_AUTHOR_NAME": "t", "GIT_AUTHOR_EMAIL": "t@example.invalid",
                       "GIT_COMMITTER_NAME": "t", "GIT_COMMITTER_EMAIL": "t@example.invalid"})


class Subject(unittest.TestCase):
    def setUp(self):
        if carry is None:
            self.fail("scripts/fleet/fleet_restack_carry.py is missing")


class Sandbox:
    """A throwaway repository; every commit gets a distinct fixed date."""

    def __init__(self, root):
        self.root = root
        self.tick = 0
        self.git("init", "-q", "-b", "master")

    def git(self, *args):
        self.tick += 1
        env = {**os.environ, "GIT_AUTHOR_DATE": f"2001-01-01T00:00:{self.tick:02d}Z",
               "GIT_COMMITTER_DATE": f"2001-01-01T00:00:{self.tick:02d}Z"}
        run = subprocess.run(["git", *args], cwd=self.root, env=env,
                             capture_output=True, text=True)
        if run.returncode != 0:
            raise AssertionError(f"git {' '.join(args)}: {run.stderr}")
        return run.stdout.strip()

    def commit(self, files, message):
        for name, text in files.items():
            Path(self.root, name).write_text(text)
        self.git("add", "-A")
        self.git("commit", "-q", "-m", message)
        return self.git("rev-parse", "HEAD")

    def at(self, ref):
        self.git("checkout", "-q", "--detach", ref)

    def pick(self, *shas):
        for sha in shas:
            self.git("cherry-pick", "--allow-empty", sha)
        return self.git("rev-parse", "HEAD")


LINES = "".join(f"line {i}\n" for i in range(1, 11))


def build_merged_parent(box, child_commits=1):
    """A parent PR squash-merges into master; the child is replayed onto the
    squash. Returns the child's ranges and the parent's head."""
    m0 = box.commit({"f.txt": LINES}, "base")
    p1 = box.commit({"a.txt": "parent\n"}, "parent change")
    child = [box.commit({f"c{i}.txt": f"child {i}\n"}, f"child {i}") for i in range(child_commits)]
    box.at(m0)
    m1 = box.commit({"a.txt": "parent\n"}, "parent change (squash)")
    after = box.pick(*child)
    return {"m0": m0, "p1": p1, "child": child, "before": child[-1], "base": m1, "after": after}


def build_lagging_parent(box, child_commits=1):
    """The child forks the parent at p1; the parent then takes two more
    commits the child is never rebased onto, squash-merges, and the child is
    replayed onto the squash. `tip` is the parent's head at merge."""
    m0 = box.commit({"f.txt": LINES}, "base")
    p1 = box.commit({"a.txt": "parent\n"}, "parent change")
    child = [box.commit({f"c{i}.txt": f"child {i}\n"}, f"child {i}") for i in range(child_commits)]
    box.at(p1)
    box.commit({"a.txt": "parent, reviewed\n"}, "parent review fix")
    tip = box.commit({"b.txt": "parent follow-up\n"}, "parent follow-up")
    box.at(m0)
    m1 = box.commit({"a.txt": "parent, reviewed\n", "b.txt": "parent follow-up\n"},
                    "parent change (squash)")
    after = box.pick(*child)
    return {"m0": m0, "p1": p1, "child": child, "before": child[-1], "tip": tip,
            "base": m1, "after": after}


def build_cascade(box):
    """The open parent is force-pushed onto a moved master; the two-commit
    child is replayed onto the parent's new head."""
    m0 = box.commit({"f.txt": LINES}, "base")
    p1 = box.commit({"a.txt": "parent\n"}, "parent change")
    c1 = box.commit({"c1.txt": "one\n"}, "child one")
    c2 = box.commit({"c2.txt": "two\n"}, "child two")
    box.at(m0)
    box.commit({"x.txt": "unrelated\n"}, "unrelated master change")
    p1n = box.pick(p1)
    after = box.pick(c1, c2)
    return {"p1": p1, "p1n": p1n, "before": c2, "base": p1n, "after": after}


def merged_parent_graphql(parent_head, merge_commit, ref=PARENT_REF, new_base="master",
                          stale=()):
    """The merged parent PR `ref` resolves to; `stale` adds earlier merged PRs
    that reused the head name, as `(head, merge commit)` pairs."""
    def answer(query, variables):
        if "headRefName: $base" in query:
            return {"data": {"repository": {
                "pullRequest": {"timelineItems": {"nodes": [
                    {"__typename": "AutomaticBaseChangeSucceededEvent",
                     "oldBase": ref, "newBase": new_base}]}},
                "pullRequests": {"nodes": []}}}}
        if variables.get("head") == ref:
            nodes = [{"headRefOid": head, "mergeCommit": merge and {"oid": merge}}
                     for head, merge in (*stale, (parent_head, merge_commit))]
            return {"data": {"repository": {"pullRequests": {"nodes": nodes}}}}
        raise AssertionError(f"unmodelled graphql {variables}")
    return answer


def cascade_graphql(before, after):
    def answer(query, variables):
        if "headRefName: $base" in query:
            return {"data": {"repository": {
                "pullRequest": {"timelineItems": {"nodes": []}},
                "pullRequests": {"nodes": [{"timelineItems": {"nodes": [
                    {"beforeCommit": {"oid": "9" * 40}, "afterCommit": {"oid": "8" * 40}},
                    {"beforeCommit": {"oid": before}, "afterCommit": {"oid": after}}]}}]}}}}
        raise AssertionError(f"unmodelled graphql {variables}")
    return answer


class FakeGitHub:
    """Serves check runs by name; any other call raises."""

    def __init__(self, runs=None, graphql=None, fail_write_at=None):
        self.runs = copy.deepcopy(runs or {})
        self.answer = graphql
        self.fail_write_at = fail_write_at
        self.reads = []
        self.writes = []
        self.graphql_calls = 0
        self.next_id = 1000

    def graphql(self, query, variables):
        self.graphql_calls += 1
        if self.answer is None:
            raise AssertionError("graphql not modelled for this case")
        return self.answer(query, variables)

    def rest(self, method, path, body=None):
        prefix = f"repos/{REPO}/commits/"
        if method == "GET" and path.startswith(prefix) and "/check-runs?check_name=" in path:
            sha, _, query = path[len(prefix):].partition("/check-runs?")
            params = dict(p.split("=", 1) for p in query.split("&"))
            if params != {"check_name": params["check_name"], "filter": "all", "per_page": "100"}:
                raise AssertionError(f"unmodelled check-runs query {query}")
            self.reads.append((sha, params["check_name"]))
            return {"check_runs": [r for r in self.runs.get(sha, [])
                                   if r["name"] == params["check_name"]]}
        if method in ("POST", "PATCH"):
            self.writes.append((method, path, body))
            if self.fail_write_at == len(self.writes):
                raise carry.ApiError("HTTP 502")
            if method == "POST":
                self.next_id += 1
                self.runs.setdefault(body["head_sha"], []).append(
                    {**body, "id": self.next_id, "app": {"id": APP}})
            else:
                run_id = int(path.rsplit("/", 1)[1])
                for runs in self.runs.values():
                    for run in runs:
                        if run["id"] == run_id:
                            run.update(body)
            return {}
        raise AssertionError(f"unmodelled REST {method} {path}")


def ok_run(name, run_id, conclusion="success", app=APP, status="completed", external_id="x"):
    return {"name": name, "id": run_id, "app": {"id": app}, "status": status,
            "conclusion": conclusion if status == "completed" else None,
            "external_id": external_id, "html_url": f"https://example.invalid/run/{run_id}"}


def old_head_runs(conclusion="success"):
    return {BEFORE: [ok_run(name, 100 + i, conclusion=conclusion)
                     for i, name in enumerate((*CONTEXTS, "fleet-tests"))]}


PROOF = {"before": BEFORE, "after": AFTER, "old_base": "c" * 40, "new_base": "d" * 40,
         "commits": 1, "anchor": "merged parent's head"}


def env_for(case, base_ref="master", **extra):
    return {"REPO": REPO, "HEAD_REPO": REPO, "PR_NUMBER": "7", "BEFORE": case["before"],
            "AFTER": case["after"], "BASE_SHA": case["base"], "BASE_REF": base_ref, **extra}


class RangeDiffParse(Subject):
    def test_real_equal_row_shapes(self):
        text = ("1:  213e782 = 1:  81070b8 math: detach edt\n"
                "2:  565bedd = 2:  050b592 math: next slice\n")
        self.assertEqual(carry.parse_range_diff(text, 2)[0], True)

    def test_every_unequal_marker_rejects(self):
        for row in ("1:  213e782 ! 1:  81070b8 s", "1:  213e782 < -:  ------- s",
                    "-:  ------- > 1:  81070b8 s"):
            with self.subTest(row=row):
                self.assertFalse(carry.parse_range_diff(row + "\n", 1)[0])

    def test_empty_count_drift_and_reordered_pairs_reject(self):
        self.assertFalse(carry.parse_range_diff("", 1)[0])
        self.assertFalse(carry.parse_range_diff("1:  aaaaaaa = 1:  bbbbbbb s\n", 2)[0])
        self.assertFalse(carry.parse_range_diff(
            "1:  aaaaaaa = 2:  bbbbbbb s\n2:  ccccccc = 1:  ddddddd t\n", 2)[0])
        self.assertFalse(carry.parse_range_diff(
            "1:  aaaaaaa = 1:  bbbbbbb s\n    ## inner diff line\n", 1)[0])


class StrictProof(Subject):
    def setUp(self):
        super().setUp()
        self.tmp = tempfile.TemporaryDirectory()
        self.box = Sandbox(self.tmp.name)
        self.sleeps = []

    def tearDown(self):
        self.tmp.cleanup()

    def prove(self, env, api):
        return carry.prove(api, self.tmp.name, env, sleep=self.sleeps.append)

    def test_one_commit_retarget_onto_merged_parent_is_equal(self):
        case = build_merged_parent(self.box)
        api = FakeGitHub(graphql=merged_parent_graphql(case["p1"], case["base"]))
        proof, reason = self.prove(env_for(case), api)
        self.assertIsNotNone(proof, reason)
        self.assertEqual((proof["old_base"], proof["commits"], proof["anchor"]),
                         (case["p1"], 1, "merged parent's head"))

    def test_multi_commit_cascade_under_open_parent_is_equal(self):
        case = build_cascade(self.box)
        api = FakeGitHub(graphql=cascade_graphql(case["p1"], case["p1n"]))
        proof, reason = self.prove(env_for(case, base_ref=PARENT_REF), api)
        self.assertIsNotNone(proof, reason)
        self.assertEqual((proof["old_base"], proof["commits"]), (case["p1"], 2))
        self.assertEqual(proof["anchor"], "parent force-pushed to the base")

    def test_rebase_onto_newer_base_anchors_on_ancestry_without_graphql(self):
        m0 = self.box.commit({"f.txt": LINES}, "base")
        c1 = self.box.commit({"c.txt": "child\n"}, "child")
        self.box.at(m0)
        mx = self.box.commit({"x.txt": "unrelated\n"}, "unrelated")
        after = self.box.pick(c1)
        api = FakeGitHub()
        proof, reason = self.prove(env_for({"before": c1, "after": after, "base": mx}), api)
        self.assertIsNotNone(proof, reason)
        self.assertEqual(proof["anchor"], "ancestor of the current base")
        self.assertEqual(api.graphql_calls, 0)

    def test_changed_patch_carries_nothing_and_range_diff_still_exits_zero(self):
        case = build_merged_parent(self.box)
        self.box.at(case["base"])
        changed = self.box.commit({"c0.txt": "child 0, edited\n"}, "child 0")
        case["after"] = changed
        api = FakeGitHub(graphql=merged_parent_graphql(case["p1"], case["base"]))
        proof, reason = self.prove(env_for(case), api)
        self.assertIsNone(proof)
        self.assertIn("not `=`", reason)
        raw = subprocess.run(["git", "range-diff", "--no-color", f"{case['p1']}..{case['before']}",
                              f"{case['base']}..{changed}"], cwd=self.tmp.name,
                             capture_output=True, text=True)
        self.assertEqual(raw.returncode, 0, "range-diff's exit status is no equality reading")

    def test_conflict_resolution_edit_carries_nothing(self):
        m0 = self.box.commit({"f.txt": LINES}, "base")
        child = self.box.commit({"f.txt": LINES.replace("line 5\n", "child 5\n")}, "child")
        self.box.at(m0)
        moved = self.box.commit({"f.txt": LINES.replace("line 5\n", "master 5\n")}, "master edit")
        resolved = self.box.commit({"f.txt": LINES.replace("line 5\n", "both 5\n")}, "child")
        proof, reason = self.prove(env_for({"before": child, "after": resolved, "base": moved}),
                                   FakeGitHub())
        self.assertIsNone(proof)
        self.assertIn("not `=`", reason)

    def test_dropped_child_commit_matches_no_anchor(self):
        case = build_merged_parent(self.box, child_commits=2)
        self.box.at(case["base"])
        after = self.box.pick(case["child"][1])
        dropped = case["child"][0]
        equal_without_anchor = subprocess.run(
            ["git", "range-diff", "--no-color", f"{dropped}..{case['before']}",
             f"{case['base']}..{after}"], cwd=self.tmp.name, capture_output=True, text=True)
        self.assertTrue(carry.parse_range_diff(equal_without_anchor.stdout, 1)[0],
                        "control: the structural BEFORE~N range alone reads equal")
        api = FakeGitHub(graphql=merged_parent_graphql(case["p1"], case["base"]))
        proof, reason = self.prove(env_for({**case, "after": after}), api)
        self.assertIsNone(proof)
        self.assertIn("matches no recorded previous base", reason)
        self.assertEqual(len(self.sleeps), carry.ANCHOR_ATTEMPTS - 1)

    def test_added_commit_count_drift_carries_nothing(self):
        case = build_merged_parent(self.box)
        self.box.at(case["after"])
        after = self.box.commit({"extra.txt": "extra\n"}, "extra")
        api = FakeGitHub(graphql=merged_parent_graphql(case["p1"], case["base"]))
        proof, reason = self.prove(env_for({**case, "after": after}), api)
        self.assertIsNone(proof, reason)

    def test_fast_forward_push_carries_nothing(self):
        m0 = self.box.commit({"f.txt": LINES}, "base")
        c1 = self.box.commit({"c.txt": "child\n"}, "child")
        c2 = self.box.commit({"d.txt": "more\n"}, "follow-up")
        proof, reason = self.prove(env_for({"before": c1, "after": c2, "base": m0}), FakeGitHub())
        self.assertIsNone(proof)
        self.assertIn("fast-forward", reason)

    def test_default_branch_clone_fetches_pr_commits_as_data(self):
        case = build_merged_parent(self.box)
        self.box.git("branch", "-f", "default", case["m0"])
        self.box.git("config", "uploadpack.allowAnySHA1InWant", "true")
        with tempfile.TemporaryDirectory() as work:
            subprocess.run(["git", "clone", "-q", "--no-tags", "--single-branch",
                            "--branch", "default", f"file://{self.tmp.name}", work],
                           check=True, capture_output=True)
            for sha in (case["before"], case["after"], case["base"]):
                self.assertFalse(carry.git_ok(work, "cat-file", "-e", f"{sha}^{{commit}}"),
                                 "control: the PR commits are absent from the checkout")
            api = FakeGitHub(graphql=merged_parent_graphql(case["p1"], case["base"]))
            proof, reason = carry.prove(api, work, env_for(case), sleep=self.sleeps.append)
            self.assertIsNotNone(proof, reason)
            self.assertEqual(carry.git(work, "rev-parse", "HEAD").stdout.strip(), case["m0"])
            self.assertEqual(carry.git(work, "status", "--porcelain").stdout, "")
            self.assertFalse(Path(work, "c0.txt").exists(),
                             "a PR file reached the working tree the helper runs from")

    def test_unavailable_before_carries_nothing(self):
        case = build_merged_parent(self.box)
        proof, reason = self.prove(env_for({**case, "before": "e" * 40}), FakeGitHub())
        self.assertIsNone(proof)
        self.assertIn("unavailable", reason)

    def test_anchor_recorded_late_is_found_on_retry(self):
        case = build_merged_parent(self.box)
        ready = merged_parent_graphql(case["p1"], case["base"])
        calls = []

        def late(query, variables):
            calls.append(variables)
            if len(calls) == 1:
                return {"data": {"repository": {"pullRequest": {"timelineItems": {"nodes": []}},
                                                "pullRequests": {"nodes": []}}}}
            return ready(query, variables)

        proof, reason = self.prove(env_for(case), FakeGitHub(graphql=late))
        self.assertIsNotNone(proof, reason)
        self.assertEqual(self.sleeps, [carry.ANCHOR_RETRY_SECONDS])

    def test_base_change_to_another_ref_is_no_anchor(self):
        case = build_merged_parent(self.box)
        api = FakeGitHub(graphql=merged_parent_graphql(case["p1"], case["base"],
                                                       new_base="release"))
        proof, _ = self.prove(env_for(case), api)
        self.assertIsNone(proof)

    def assert_lagging_control(self, root, case):
        """The old base is neither the recorded tip nor below the new base, so
        only the lagging-parent rule can anchor it."""
        self.assertNotEqual(case["p1"], case["tip"])
        self.assertFalse(carry.git_ok(root, "merge-base", "--is-ancestor",
                                      case["p1"], case["base"]))

    def test_child_that_lagged_its_merged_parent_is_equal(self):
        for commits in (1, 2):
            with self.subTest(commits=commits):
                box = Sandbox(tempfile.mkdtemp(dir=self.tmp.name))
                case = build_lagging_parent(box, child_commits=commits)
                self.assert_lagging_control(box.root, case)
                api = FakeGitHub(graphql=merged_parent_graphql(case["tip"], case["base"]))
                proof, reason = carry.prove(api, box.root, env_for(case),
                                            sleep=self.sleeps.append)
                self.assertIsNotNone(proof, reason)
                self.assertEqual((proof["old_base"], proof["commits"]), (case["p1"], commits))
                self.assertEqual(proof["anchor"],
                                 "merged parent's head (child lagged the parent)")

    def test_child_that_lagged_a_force_pushed_parent_is_equal(self):
        case = build_lagging_parent(self.box)
        self.assert_lagging_control(self.tmp.name, case)
        api = FakeGitHub(graphql=cascade_graphql(case["tip"], case["base"]))
        proof, reason = self.prove(env_for(case, base_ref=PARENT_REF), api)
        self.assertIsNotNone(proof, reason)
        self.assertEqual(proof["anchor"],
                         "parent force-pushed to the base (child lagged the parent)")

    def test_dropped_child_commit_on_a_lagging_parent_matches_no_anchor(self):
        case = build_lagging_parent(self.box, child_commits=2)
        self.box.at(case["base"])
        after = self.box.pick(case["child"][1])
        dropped = case["child"][0]
        equal_without_anchor = subprocess.run(
            ["git", "range-diff", "--no-color", f"{dropped}..{case['before']}",
             f"{case['base']}..{after}"], cwd=self.tmp.name, capture_output=True, text=True)
        self.assertTrue(carry.parse_range_diff(equal_without_anchor.stdout, 1)[0],
                        "control: the structural BEFORE~N range alone reads equal")
        api = FakeGitHub(graphql=merged_parent_graphql(case["tip"], case["base"]))
        proof, reason = self.prove(env_for({**case, "after": after}), api)
        self.assertIsNone(proof)
        self.assertIn("matches no recorded previous base", reason)

    def test_tip_holding_a_child_commit_matches_no_anchor(self):
        m0 = self.box.commit({"f.txt": LINES}, "base")
        self.box.commit({"a.txt": "parent\n"}, "parent change")
        c1 = self.box.commit({"c1.txt": "one\n"}, "child one")
        c2 = self.box.commit({"c2.txt": "two\n"}, "child two")
        tip = self.box.commit({"b.txt": "parent follow-up\n"}, "parent took the child")
        self.box.at(m0)
        base = self.box.commit({"a.txt": "parent\n"}, "parent change (squash)")
        after = self.box.pick(c2)
        self.assertTrue(carry.git_ok(self.tmp.name, "merge-base", "--is-ancestor", c1, tip),
                        "control: bare ancestry of the old base would accept this tip")
        api = FakeGitHub(graphql=merged_parent_graphql(tip, base))
        proof, reason = self.prove(env_for({"before": c2, "after": after, "base": base}), api)
        self.assertIsNone(proof, "the tip's history holds c2, which the child range claims")
        self.assertIn("matches no recorded previous base", reason)

    def test_merged_pr_that_did_not_produce_the_base_is_no_anchor(self):
        case = build_lagging_parent(self.box)
        for label, answer in (
                ("reused head name", merged_parent_graphql(case["m0"], case["base"],
                                                           stale=((case["tip"], "e" * 40),))),
                ("other merge commit", merged_parent_graphql(case["tip"], "e" * 40)),
                ("no merge commit", merged_parent_graphql(case["tip"], None)),
                ("option-shaped tip", merged_parent_graphql("--upload-pack=touch x",
                                                            case["base"]))):
            with self.subTest(label):
                proof, reason = self.prove(env_for(case), FakeGitHub(graphql=answer))
                self.assertIsNone(proof)
                self.assertIn("matches no recorded previous base", reason)

    def test_tip_unrelated_to_before_matches_no_anchor(self):
        case = build_lagging_parent(self.box)
        self.box.git("checkout", "-q", "--orphan", "unrelated")
        orphan = self.box.commit({"o.txt": "unrelated\n"}, "unrelated root")
        api = FakeGitHub(graphql=merged_parent_graphql(orphan, case["base"]))
        proof, reason = self.prove(env_for(case), api)
        self.assertIsNone(proof)
        self.assertIn("matches no recorded previous base", reason)

    def lagging_clone(self, work):
        """A default-branch clone that lacks every PR commit, the tip included."""
        case = build_lagging_parent(self.box)
        self.box.git("branch", "-f", "default", case["m0"])
        self.box.git("config", "uploadpack.allowAnySHA1InWant", "true")
        subprocess.run(["git", "clone", "-q", "--no-tags", "--single-branch",
                        "--branch", "default", f"file://{self.tmp.name}", work],
                       check=True, capture_output=True)
        self.assertFalse(carry.git_ok(work, "cat-file", "-e", f"{case['tip']}^{{commit}}"),
                         "control: the parent's tip is absent from the checkout")
        return case

    def test_lagging_tip_is_fetched_into_a_default_branch_clone(self):
        with tempfile.TemporaryDirectory() as work:
            case = self.lagging_clone(work)
            api = FakeGitHub(graphql=merged_parent_graphql(case["tip"], case["base"]))
            proof, reason = carry.prove(api, work, env_for(case), sleep=self.sleeps.append)
            self.assertIsNotNone(proof, reason)
            self.assertTrue(proof["anchor"].startswith("merged parent's head"))
            self.assertEqual(carry.git(work, "status", "--porcelain").stdout, "")

    def test_unfetchable_tip_carries_nothing(self):
        with tempfile.TemporaryDirectory() as work:
            case = self.lagging_clone(work)
            for sha in (case["before"], case["after"], case["base"]):
                carry.git(work, "fetch", "-q", "origin", sha)
            carry.git(work, "remote", "set-url", "origin", f"file://{self.tmp.name}/absent")
            api = FakeGitHub(graphql=merged_parent_graphql(case["tip"], case["base"]))
            proof, reason = carry.prove(api, work, env_for(case), sleep=self.sleeps.append)
            self.assertIsNone(proof)
            self.assertIn(f"anchor {case['tip'][:9]} (merged parent's head) unavailable", reason)
            self.assertEqual(self.sleeps, [], "a missing tip is no late GraphQL record")


class Publish(Subject):
    def publish(self, api, proof=PROOF):
        return carry.publish(api, REPO, proof)

    def test_proof_writes_one_marker_and_no_other_check(self):
        api = FakeGitHub(runs=old_head_runs())
        carried, reason = self.publish(api)
        self.assertTrue(carried, reason)
        self.assertEqual(len(api.writes), 1)
        method, path, body = api.writes[0]
        self.assertEqual((method, path), ("POST", f"repos/{REPO}/check-runs"))
        self.assertEqual((body["name"], body["head_sha"], body["status"], body["conclusion"]),
                         (MARKER, AFTER, "completed", "success"))
        self.assertEqual(body["external_id"], f"restack-carry:{BEFORE}")
        self.assertIn(f"source-head: {BEFORE}", body["output"]["summary"])
        self.assertEqual([r["name"] for r in api.runs[AFTER]], [MARKER])
        for name in CONTEXTS:
            self.assertNotIn(name, [w[2]["name"] for w in api.writes])

    def test_reads_no_check_result_of_either_head(self):
        api = FakeGitHub(runs=old_head_runs())
        self.assertTrue(self.publish(api)[0])
        self.assertEqual(api.reads, [(AFTER, MARKER)])

    def test_old_head_failures_do_not_withhold_the_marker(self):
        api = FakeGitHub(runs=old_head_runs(conclusion="failure"))
        self.assertTrue(self.publish(api)[0])
        self.assertEqual([w[2]["name"] for w in api.writes], [MARKER])

    def test_failed_write_leaves_no_marker(self):
        api = FakeGitHub(fail_write_at=1)
        carried, reason = self.publish(api)
        self.assertFalse(carried)
        self.assertIn("HTTP 502", reason)
        self.assertNotIn(AFTER, api.runs)

    def test_retry_updates_rather_than_duplicates(self):
        api = FakeGitHub()
        self.assertTrue(self.publish(api)[0])
        self.assertTrue(self.publish(api)[0])
        self.assertEqual([w[0] for w in api.writes], ["POST", "PATCH"])
        self.assertEqual(len(api.runs[AFTER]), 1)


class EndToEnd(Subject):
    def setUp(self):
        super().setUp()
        self.tmp = tempfile.TemporaryDirectory()
        self.box = Sandbox(self.tmp.name)

    def tearDown(self):
        self.tmp.cleanup()

    def test_identical_restack_carries_onto_the_new_head(self):
        case = build_merged_parent(self.box)
        api = FakeGitHub(graphql=merged_parent_graphql(case["p1"], case["base"]))
        carried, reason = carry.run("carry", env_for(case), api, self.tmp.name,
                                    sleep=lambda s: None)
        self.assertTrue(carried, reason)
        self.assertEqual([(w[2]["name"], w[2]["head_sha"], w[2]["external_id"])
                          for w in api.writes],
                         [(MARKER, case["after"], f"restack-carry:{case['before']}")])

    def test_changed_restack_writes_nothing(self):
        case = build_merged_parent(self.box)
        self.box.at(case["base"])
        case["after"] = self.box.commit({"c0.txt": "edited\n"}, "child 0")
        api = FakeGitHub(graphql=merged_parent_graphql(case["p1"], case["base"]))
        carried, _ = carry.run("carry", env_for(case), api, self.tmp.name, sleep=lambda s: None)
        self.assertFalse(carried)
        self.assertEqual(api.writes, [])

    def test_fork_head_makes_no_call(self):
        case = {"before": BEFORE, "after": AFTER, "base": "d" * 40}
        api = FakeGitHub(runs={})
        carried, reason = carry.run("carry", env_for(case, HEAD_REPO="someone/widgets"), api,
                                    self.tmp.name)
        self.assertFalse(carried)
        self.assertIn("fork", reason)
        self.assertEqual((api.writes, api.graphql_calls), ([], 0))

    def test_malformed_environment_exits_2(self):
        saved = {k: os.environ.pop(k, None) for k in carry.REQUIRED_ENV}
        try:
            os.environ.update({"REPO": REPO, "PR_NUMBER": "7", "BEFORE": "not-a-sha",
                               "AFTER": AFTER, "BASE_SHA": BEFORE, "BASE_REF": "master"})
            with contextlib.redirect_stderr(io.StringIO()):
                self.assertEqual(carry.main(["x", "carry"]), 2)
                self.assertEqual(carry.main(["x", "publish"]), 2)
        finally:
            for k, v in saved.items():
                os.environ.pop(k, None)
                if v is not None:
                    os.environ[k] = v


class WorkflowGate(Subject):
    def setUp(self):
        super().setUp()
        text = (_ROOT / ".github/workflows/restack-carry.yml").read_text()
        self.text = "\n".join(line for line in text.splitlines()
                              if not line.lstrip().startswith("#"))

    def test_write_scope_is_job_level_and_gated(self):
        top, _, job = self.text.partition("\njobs:\n")
        self.assertIn("types: [synchronize]", top)
        self.assertNotIn("checks: write", top)
        self.assertIn("checks: write", job)
        self.assertIn("contains(github.event.pull_request.labels.*.name, 'fleet:approved')", job)
        self.assertIn("github.event.pull_request.head.repo.full_name == github.repository", job)
        self.assertIn("python3 scripts/fleet/fleet_restack_carry.py carry", job)

    def test_write_token_runs_only_default_branch_bytes(self):
        top, _, job = self.text.partition("\njobs:\n")
        on_block = top.partition("\non:\n")[2].partition("\n\n")[0]
        triggers = re.findall(r"^  ([A-Za-z_]+):", on_block, re.M)
        self.assertEqual(triggers, ["pull_request_target"],
                         "a pull_request trigger takes the definition from the pushed head")
        steps = re.split(r"\n      - ", job)[1:]
        checkouts = [s for s in steps if "uses: actions/checkout@" in s]
        self.assertEqual(len(checkouts), 1)
        self.assertIn("ref: ${{ github.event.repository.default_branch }}", checkouts[0])
        self.assertIn("persist-credentials: false", checkouts[0])
        self.assertEqual(re.findall(r"^\s*ref:.*$", job, re.M),
                         ["          ref: ${{ github.event.repository.default_branch }}"])
        runs = re.findall(r"^\s*run:(.*)$", job, re.M)
        self.assertEqual([r.strip() for r in runs],
                         ["python3 scripts/fleet/fleet_restack_carry.py carry"],
                         "a run step is the only way pull-request bytes could execute")

    def test_shared_auto_rereview_pair_gains_no_write_scope(self):
        shared = (_ROOT / ".github/workflows/auto-rereview.yml").read_text()
        self.assertNotIn("checks: write", shared)
        self.assertNotIn("fleet_restack_carry", shared)


if __name__ == "__main__":
    unittest.main()
