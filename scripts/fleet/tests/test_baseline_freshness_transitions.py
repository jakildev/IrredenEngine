"""The `baseline-edits` answer across events that leave the PR head unchanged.

A bare repository is the source of truth: a stack parent is really pushed, a
rule file is really committed to master, and the grader and every consumer
read the result. The subjects run from a checkout of that repository's
master, which holds a copy of this tree's `scripts/`, so one mutated copy of
the shared comparison reaches all of them.

Consumers: the ready list (`fleet-decisions`), the merge lane
(`fleet-automerge --dry-run`), reconcile R12 (`fleet_checks_red.decide` over
its live readers) and the reviewer's three-way reading
(`fleet_baseline_status.read`).

The merge lane lists only PRs based on master, so its reading of a stack
child is observed after the child is retargeted.
"""

import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

HERE = Path(__file__).resolve().parent
SCRIPTS = HERE.parents[1]
GH_STUB = HERE / "lib_git_gh_stub.py"

sys.path.insert(0, str(HERE))
import lib_git_gh_stub as gh_stub  # noqa: E402

DEBT_BASELINE = "scripts/lint_instruction_size_baseline.json"
UNREGISTERED_BASELINE = "data/new_baseline.json"
REGISTRY = "scripts/ratchet_registry.py"
REGISTRY_ANCHOR = "RATCHETS = (\n"
CHECKER = "scripts/check_ratchet_baseline_edits.py"
COMPARISON = "scripts/fleet/fleet_baseline_status.py"
COMPARED_KEYS = ("base", "label", "registry", "check")
COMPARED_KEYS_LINE = 'for key in ("base", "label", "registry", "check"):'

APPROVED = "fleet:approved"
CHECKS_RED = "fleet:checks-red"
GREEN = "baseline-edits is current and green"
RED = "baseline-edits is current and red"

# argv: the scripts/fleet directory, the checkout root, then PR numbers.
# Prints {number: {"r12": [op, why, held reason], "reviewer": [state, reason]}}.
# R12 is composed as fleet-claim's reconcile pass composes it, with no
# workflow red on master.
LIVE_READERS = """
import json, sys
sys.path.insert(0, sys.argv[1])
import fleet_baseline_status as status
import fleet_checks_red as checks_red
import fleet_gate_reader
from pathlib import Path

repo, found = checks_red.ENGINE_SLUG, {}
for number in sys.argv[3:]:
    live = checks_red.live_read(repo, number)
    gates = fleet_gate_reader.GateReader(repo)
    checks_red.attach_suite_readings(gates, live)
    record = {key: live[key] for key in ("number", "headRefOid", "baseRefName")}
    op, why, sig, _evidence = checks_red.decide(
        record, live, lambda: checks_red.read_events(repo, number),
        lambda: checks_red.read_comments(repo, number),
        lambda own: checks_red.gate_reading(gates, live, [record], own),
        set(), {"Gate": "gate.yml"}, {})
    head = live["headRefOid"]
    answer = status.latest_status(
        fleet_gate_reader.gh_api(f"repos/{repo}/commits/{head}/status"))
    base = live["baseRefName"]
    if base != "master":
        base = fleet_gate_reader.gh_api(f"repos/{repo}/git/ref/heads/{base}")["object"]["sha"]
    registry, check = status.rule_oids(Path(sys.argv[2]))
    reading = status.read(
        answer, base=base, labelled=status.OWNER_LABEL in checks_red.label_names(live),
        registry_oid=registry, check_oid=check)
    found[number] = {"r12": [op, why, sig["baseline_held"]],
                     "reviewer": [reading.state, reading.reason]}
print(json.dumps(found))
"""


def changed(key):
    return f"baseline-edits {key} input changed"


def without_comparison(source, key):
    """The shared comparison with `key` no longer compared."""
    if source.count(COMPARED_KEYS_LINE) != 1 or key not in COMPARED_KEYS:
        raise AssertionError(f"the mutation dropping {key!r} no longer applies to {COMPARISON}")
    kept = tuple(name for name in COMPARED_KEYS if name != key)
    return source.replace(COMPARED_KEYS_LINE, f"for key in {kept!r}:")


class Fixture:
    """The origin, a work clone that pushes to it, and the checkout of its
    master that the subjects run from."""

    def __init__(self, root, dropped_key=None):
        self.origin, self.work, self.checkout = root / "origin.git", root / "work", root / "master"
        self.state_file, self.misses = root / "state.json", root / "misses"
        home, fleet_home, bin_dir = root / "home", root / "fleet-home", root / "bin"
        for path in (home / ".fleet", fleet_home / "state", bin_dir):
            path.mkdir(parents=True)
        (home / ".fleet" / "fleet-up.conf").write_text(
            "FLEET_AUTOMERGE_CLASSES=all\n", encoding="utf-8")
        shutil.copy(GH_STUB, bin_dir / "gh")
        (bin_dir / "gh").chmod(0o755)
        (bin_dir / "gh.bat").write_text('@echo off\npython3 "%~dp0gh" %*\n', encoding="utf-8")
        self.env = {
            key: value for key, value in os.environ.items()
            if not key.startswith(("FLEET_", "GIT_", "GH_", "BASH_FUNC_"))
            and key != "GITHUB_TOKEN"}
        self.env.update({
            "HOME": str(home), "FLEET_HOME": str(fleet_home),
            "FLEET_STATE_DIR": str(fleet_home / "state"),
            "FLEET_ENGINE_ROOT": str(self.checkout),
            "FLEET_AUTOMERGE_NOW": "2026-11-10T20:00:00Z",
            "PATH": f"{bin_dir}{os.pathsep}{os.environ['PATH']}",
            "PYTHONDONTWRITEBYTECODE": "1",
            "GH_STUB_ORIGIN": str(self.origin), "GH_STUB_STATE": str(self.state_file),
            "GH_STUB_MISSES": str(self.misses),
            "GH_CONFIG_DIR": str(root / "gh-config"), "GH_TOKEN": "hermetic-test-invalid",
            "GH_HOST": "invalid.invalid",
            "GIT_CONFIG_GLOBAL": os.devnull, "GIT_CONFIG_NOSYSTEM": "1",
            "GIT_AUTHOR_NAME": "t", "GIT_AUTHOR_EMAIL": "t@example.invalid",
            "GIT_COMMITTER_NAME": "t", "GIT_COMMITTER_EMAIL": "t@example.invalid",
        })
        self.save({"clock": 0, "pulls": {}, "statuses": {}})
        self.run("git", "init", "-q", "--bare", "-b", "master", str(self.origin))
        self.run("git", "init", "-q", "-b", "master", str(self.work))
        self.git("remote", "add", "origin", str(self.origin))
        shutil.copytree(SCRIPTS, self.work / "scripts", ignore=shutil.ignore_patterns(
            "tests", "perf", "__pycache__", "*.png"))
        files = {
            gh_stub.WORKFLOW: "name: Gate\non:\n  pull_request:\n",
            DEBT_BASELINE: '{"docs/a.md": 3}\n',
            UNREGISTERED_BASELINE: '{"a": 3}\n',
        }
        if dropped_key:
            source = (self.work / COMPARISON).read_text(encoding="utf-8")
            files[COMPARISON] = without_comparison(source, dropped_key)
        self.commit("base", files)
        self.git("push", "-q", "origin", "master")
        self.run("git", "clone", "-q", str(self.origin), str(self.checkout))

    # --- git ---

    def run(self, *argv, cwd=None):
        proc = subprocess.run(argv, cwd=cwd, env=self.env, capture_output=True, text=True,
                              encoding="utf-8", check=False)
        if proc.returncode:
            raise AssertionError(f"{argv[:4]} exited {proc.returncode}\n"
                                 f"{proc.stdout[-2000:]}\n{proc.stderr[-2000:]}")
        return proc.stdout

    def git(self, *args):
        return self.run("git", "-C", str(self.work), *args).strip()

    def commit(self, message, files):
        for path, text in files.items():
            target = self.work / path
            target.parent.mkdir(parents=True, exist_ok=True)
            target.write_text(text, encoding="utf-8", newline="\n")
        self.git("add", "-f", ".")
        self.git("commit", "-q", "-m", message)

    def branch(self, name, start):
        self.git("checkout", "-q", "-B", name, start)

    def push(self, branch):
        """Push `branch` and, as GitHub does, the head ref of its open PR."""
        refs = [f"{branch}:refs/heads/{branch}"]
        refs += [f"{branch}:refs/pull/{number}/head"
                 for number, pull in self.load()["pulls"].items() if pull["branch"] == branch]
        self.git("push", "-q", "--force", "origin", *refs)

    def origin_ref(self, ref):
        return self.run("git", "-C", str(self.origin), "rev-parse", ref).strip()

    def head(self, number):
        return self.origin_ref(f"refs/pull/{number}/head")

    def commit_to_master(self, message, path, edit):
        self.git("checkout", "-q", "master")
        self.commit(message, {path: edit((self.work / path).read_text(encoding="utf-8"))})
        self.git("push", "-q", "origin", "master")

    # --- pull requests ---

    def load(self):
        return json.loads(self.state_file.read_text(encoding="utf-8"))

    def save(self, state):
        self.state_file.write_text(json.dumps(state), encoding="utf-8")

    def record_event(self, number, name, **fields):
        state = self.load()
        state["clock"] += 1
        state["pulls"][str(number)]["events"].append(
            {"event": name, "created_at": gh_stub.stamp(state["clock"]), **fields})
        self.save(state)

    def open_pull(self, number, branch, base, *labels):
        state = self.load()
        state["pulls"][str(number)] = {
            "branch": branch, "base": base, "labels": list(labels), "events": []}
        self.save(state)
        for label in labels:
            self.record_event(number, "labeled", label={"name": label})
        self.push(branch)

    def retarget(self, number, base):
        state = self.load()
        state["pulls"][str(number)]["base"] = base
        self.save(state)
        self.record_event(number, "base_ref_changed")

    # --- the grader and the consumers ---

    def subject(self, *argv):
        out = self.run(*argv, cwd=self.checkout)
        if self.misses.exists():
            raise AssertionError(f"unmodeled gh calls:\n{self.misses.read_text(encoding='utf-8')}")
        return out

    def script(self, name):
        return str(self.checkout / "scripts" / "fleet" / name)

    def grade(self):
        """{number: posted state} from one grader run on current master."""
        self.run("git", "-C", str(self.checkout), "pull", "-q", "--ff-only")
        out = self.subject(sys.executable, self.script("fleet-ratchet-grade"))
        return {int(number): state for number, state in re.findall(
            r"^baseline-edits PR #(\d+) [0-9a-f]{9}: (\w+)", out, re.MULTILINE)}

    def ready_list(self):
        """{number: (section, [hold reasons])} from the merge queue."""
        out = self.subject(shutil.which("bash") or "bash", self.script("fleet-decisions"),
                           "--repo", "engine")
        section, holds, found = None, None, {}
        for line in out.splitlines():
            if line.startswith("## "):
                queue = re.match(r"## Merge queue: (\S+) \(", line)
                section = queue.group(1) if queue else None
            elif section and (row := re.match(r"  engine PR #(\d+) ", line)):
                holds = []
                found[int(row.group(1))] = (section, holds)
            elif section and line.startswith("      hold: "):
                holds.append(line[len("      hold: "):])
        return found

    def merge_lane(self):
        """{number: reason} for every PR the lane lists."""
        out = self.subject(sys.executable, self.script("fleet-automerge"), "--dry-run",
                           "--repo", gh_stub.SLUG)
        return {int(number): reason for number, reason in re.findall(
            r"^  PR #(\d+) .*?  reason=(.*?)(?:  class=\S+)?$", out, re.MULTILINE)}

    def live_readers(self, *numbers):
        """{number: R12's and the reviewer's readings} against current master."""
        self.run("git", "-C", str(self.checkout), "fetch", "-q", "origin")
        out = self.subject(sys.executable, "-c", LIVE_READERS, self.script(""),
                           str(self.checkout), *map(str, numbers))
        return {int(number): row for number, row in json.loads(out).items()}


class TransitionCase(unittest.TestCase):
    PARENT, CHILD = 20, 21
    CLEAN_PARENT, CLEAN_CHILD = 22, 23
    EDITS, CLEAN, LABELED = 30, 31, 32

    def fixture(self, dropped_key=None):
        temp = tempfile.TemporaryDirectory(ignore_cleanup_errors=True)
        self.addCleanup(temp.cleanup)
        return Fixture(Path(temp.name).resolve(), dropped_key)

    # --- fixtures, each graded once ---

    def stacked_child(self, fx):
        """A child green on its parent because the parent's hand edit of a
        debt baseline is not in the child's own diff."""
        fx.branch("parent", "master")
        fx.commit("hand edit", {DEBT_BASELINE: '{"docs/a.md": 2}\n', "engine/p.cpp": "p\n"})
        fx.open_pull(self.PARENT, "parent", "master", APPROVED)
        fx.branch("child", "parent")
        fx.commit("child", {"engine/c.cpp": "c\n"})
        fx.open_pull(self.CHILD, "child", "parent", APPROVED)
        self.assertEqual(fx.grade(), {self.PARENT: "failure", self.CHILD: "success"})

    def two_green_children(self, fx):
        """Children green on their parents: `CHILD` carries its parent's hand
        edit, `CLEAN_CHILD` carries none."""
        fx.branch("parent", "master")
        fx.commit("hand edit", {DEBT_BASELINE: '{"docs/a.md": 2}\n'})
        fx.open_pull(self.PARENT, "parent", "master")
        fx.branch("child", "parent")
        fx.commit("child", {"engine/c.cpp": "c\n"})
        fx.open_pull(self.CHILD, "child", "parent", APPROVED)
        fx.branch("clean-parent", "master")
        fx.commit("clean parent", {"engine/p.cpp": "p\n"})
        fx.open_pull(self.CLEAN_PARENT, "clean-parent", "master")
        fx.branch("clean-child", "clean-parent")
        fx.commit("clean child", {"engine/d.cpp": "d\n"})
        fx.open_pull(self.CLEAN_CHILD, "clean-child", "clean-parent", APPROVED)
        self.assertEqual(fx.grade(), dict.fromkeys(
            (self.PARENT, self.CHILD, self.CLEAN_PARENT, self.CLEAN_CHILD), "success"))

    def three_green_pulls(self, fx):
        """`EDITS` edits a file no rule covers yet, `CLEAN` edits none, and
        `LABELED` is a clean head R12 would take `fleet:checks-red` off."""
        for number, branch, label, files in (
            (self.EDITS, "edits", APPROVED,
             {UNREGISTERED_BASELINE: '{"a": 9}\n', "engine/e.cpp": "e\n"}),
            (self.CLEAN, "clean", APPROVED, {"engine/k.cpp": "k\n"}),
            (self.LABELED, "labeled", CHECKS_RED, {"engine/r.cpp": "r\n"}),
        ):
            fx.branch(branch, "master")
            fx.commit(branch, files)
            fx.open_pull(number, branch, "master", label)
        self.assertEqual(
            fx.grade(), dict.fromkeys((self.EDITS, self.CLEAN, self.LABELED), "success"))

    # --- rule changes on master ---

    def register_baseline(self, fx):
        entry = f'    Ratchet("{UNREGISTERED_BASELINE}", "integer-map"),\n'

        def edit(text):
            self.assertEqual(text.count(REGISTRY_ANCHOR), 1)
            return text.replace(REGISTRY_ANCHOR, REGISTRY_ANCHOR + entry)
        fx.commit_to_master("register a baseline", REGISTRY, edit)

    def edit_checker(self, fx):
        fx.commit_to_master("edit the checker", CHECKER, lambda text: text + "\n# reworded\n")

    # --- assertions ---

    def assert_heads(self, fx, heads):
        self.assertEqual({number: fx.head(number) for number in heads}, heads)

    def assert_ready(self, listed, number):
        self.assertEqual(listed[number], ("ready", []))

    def assert_listed_red(self, listed, number):
        section, holds = listed[number]
        self.assertEqual(section, "held")
        self.assertIn(RED, holds)

    def assert_held_on(self, key, numbers, listed, lane, live):
        """Every consumer holds `numbers` for the one input that changed."""
        for number in numbers:
            with self.subTest(pull=number, key=key):
                self.assertEqual(listed[number], ("held", [changed(key)]))
                self.assertEqual(lane[number], changed(key))
                self.assertEqual(live[number]["r12"], [None, "", changed(key)])
                self.assertEqual(live[number]["reviewer"], ["held", changed(key)])

    def assert_accepted(self, number, listed, lane, live):
        self.assert_ready(listed, number)
        self.assertRegex(lane[number], r"^would merge: ")
        self.assertEqual(live[number]["r12"], [None, "", ""])
        self.assertEqual(live[number]["reviewer"], ["green", GREEN])

    def assert_red(self, number, listed, lane, live):
        self.assert_listed_red(listed, number)
        self.assertRegex(lane[number], r"^status \S+ is FAILURE$")
        op, why, held = live[number]["r12"]
        self.assertEqual((op, held), ("route", ""))
        self.assertRegex(why, r"^head [0-9a-f]{9} failed baseline-edits$")
        self.assertEqual(live[number]["reviewer"], ["red", RED])

    def assert_label_removed(self, live):
        op, why, held = live[self.LABELED]["r12"]
        self.assertEqual((op, held), ("remove", ""))
        self.assertRegex(why, r"has no failed check of its own$")

    def evidence(self, key, compared, reading):
        """A line run_all.sh echoes for a passing suite. The leading newline
        ends unittest's progress dots, which share the captured stream."""
        print(f"\nEVIDENCE: {key} {'compared' if compared else 'not compared'}: {reading}",
              flush=True)


class ConsumersFollowTheAnswer(TransitionCase):
    def test_stack_parent_moves_under_a_fixed_child(self):
        fx = self.fixture()
        self.stacked_child(fx)
        heads = {self.CHILD: fx.head(self.CHILD)}
        self.assert_ready(fx.ready_list(), self.CHILD)

        old_tip = fx.origin_ref("parent")
        fx.branch("parent", "parent")
        fx.commit("more parent work", {"engine/p2.cpp": "p2\n"})
        fx.push("parent")
        self.assertEqual(fx.git("merge-base", old_tip, "parent"), old_tip)
        self.assert_child_held_until_regraded(fx, "success")
        self.assert_ready(fx.ready_list(), self.CHILD)

        old_tip = fx.origin_ref("parent")
        fx.branch("parent", "master")
        fx.commit("parent without the hand edit", {"engine/p.cpp": "p\n"})
        fx.push("parent")
        self.assertNotEqual(fx.git("merge-base", old_tip, "parent"), old_tip)
        self.assert_child_held_until_regraded(fx, "failure")
        self.assert_listed_red(fx.ready_list(), self.CHILD)
        self.assertNotIn(self.CHILD, fx.merge_lane())
        self.assertEqual(fx.live_readers(self.CHILD)[self.CHILD]["reviewer"], ["red", RED])
        self.assert_heads(fx, heads)

    def assert_child_held_until_regraded(self, fx, regraded):
        self.assertEqual(fx.ready_list()[self.CHILD], ("held", [changed("base")]))
        self.assertNotIn(self.CHILD, fx.merge_lane())
        self.assertEqual(fx.live_readers(self.CHILD)[self.CHILD]["reviewer"],
                         ["held", changed("base")])
        self.assertEqual(fx.grade()[self.CHILD], regraded)

    def test_children_retargeted_while_their_green_answers_stand(self):
        fx = self.fixture()
        self.two_green_children(fx)
        children = (self.CHILD, self.CLEAN_CHILD)
        heads = {number: fx.head(number) for number in children}
        lane = fx.merge_lane()
        for number in children:
            self.assertNotIn(number, lane)
            fx.retarget(number, "master")

        lane = fx.merge_lane()
        self.assert_held_on("base", children, fx.ready_list(), lane, fx.live_readers(*children))
        self.evidence("base", True, f"lane on the child that must turn red: {lane[self.CHILD]}")

        self.assertEqual(fx.grade(), {self.CHILD: "failure", self.CLEAN_CHILD: "success"})
        listed, lane, live = fx.ready_list(), fx.merge_lane(), fx.live_readers(*children)
        self.assert_red(self.CHILD, listed, lane, live)
        self.assert_accepted(self.CLEAN_CHILD, listed, lane, live)
        self.assert_heads(fx, heads)

    def test_rules_change_on_master_under_fixed_heads(self):
        fx = self.fixture()
        self.three_green_pulls(fx)
        heads = {number: fx.head(number) for number in (self.EDITS, self.CLEAN, self.LABELED)}
        listed, lane, live = fx.ready_list(), fx.merge_lane(), fx.live_readers(*heads)
        for number in (self.EDITS, self.CLEAN):
            self.assert_accepted(number, listed, lane, live)

        self.register_baseline(fx)
        self.assert_rule_change_held_then_regraded(
            fx, "registry", heads, held=(self.EDITS, self.CLEAN))
        self.edit_checker(fx)
        self.assert_rule_change_held_then_regraded(fx, "check", heads, held=(self.CLEAN,))
        self.assert_heads(fx, heads)

    def assert_rule_change_held_then_regraded(self, fx, key, numbers, held):
        """`held` are the approved PRs whose last answer was green."""
        live = fx.live_readers(*numbers)
        self.assert_held_on(key, held, fx.ready_list(), fx.merge_lane(), live)
        self.assertEqual(live[self.EDITS]["reviewer"], ["held", changed(key)])
        self.assertEqual(live[self.LABELED]["r12"], [None, changed(key), changed(key)])
        self.evidence(key, True, f"R12 keeps {CHECKS_RED}: {changed(key)}")

        self.assertEqual(fx.grade(), {
            self.EDITS: "failure", self.CLEAN: "success", self.LABELED: "success"})
        listed, lane, live = fx.ready_list(), fx.merge_lane(), fx.live_readers(*numbers)
        self.assert_red(self.EDITS, listed, lane, live)
        self.assert_accepted(self.CLEAN, listed, lane, live)
        self.assert_label_removed(live)


class EachComparisonIsLoadBearing(TransitionCase):
    """With one key no longer compared, the matching event passes unnoticed:
    no consumer holds and the grader leaves the old answer in place."""

    def test_base(self):
        fx = self.fixture("base")
        self.two_green_children(fx)
        fx.retarget(self.CHILD, "master")
        lane = fx.merge_lane()
        self.assert_accepted(self.CHILD, fx.ready_list(), lane, fx.live_readers(self.CHILD))
        self.assertEqual(fx.grade(), {})
        self.evidence("base", False, f"lane on the child that must turn red: {lane[self.CHILD]}")

    def test_registry(self):
        self.assert_rule_change_unnoticed("registry", self.register_baseline)

    def test_check(self):
        self.assert_rule_change_unnoticed("check", self.edit_checker)

    def assert_rule_change_unnoticed(self, key, event):
        fx = self.fixture(key)
        self.three_green_pulls(fx)
        event(fx)
        live = fx.live_readers(self.EDITS, self.LABELED)
        self.assert_accepted(self.EDITS, fx.ready_list(), fx.merge_lane(), live)
        self.assert_label_removed(live)
        self.assertEqual(fx.grade(), {})
        self.evidence(key, False, f"R12 removes {CHECKS_RED}: {live[self.LABELED]['r12'][1]}")

    def test_a_mutation_that_no_longer_applies_is_an_error(self):
        with self.assertRaisesRegex(AssertionError, "no longer applies"):
            without_comparison("for key in inputs:\n", "base")


class StubFailsClosed(TransitionCase):
    def test_an_unmodeled_call_fails_the_case(self):
        fx = self.fixture()
        listing = ["pr", "list", "--repo", gh_stub.SLUG, "--state", "open"]
        for argv in (["api", f"repos/{gh_stub.SLUG}/branches"],
                     ["api", f"repos/{gh_stub.SLUG}/pulls?base=master", "--jq", ".[].title"],
                     [*listing, "--web"], [*listing, "--json", "id"], ["pr", "checks", "20"]):
            with self.subTest(argv=argv):
                fx.misses.unlink(missing_ok=True)
                proc = subprocess.run([sys.executable, str(GH_STUB), *argv], env=fx.env,
                                      capture_output=True, check=False)
                self.assertEqual(proc.returncode, gh_stub.EXIT_UNMODELED)
                with self.assertRaisesRegex(AssertionError, "unmodeled gh calls"):
                    fx.subject(sys.executable, "-c", "")


if __name__ == "__main__":
    unittest.main()
