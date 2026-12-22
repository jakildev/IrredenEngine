"""lint_tick_singletons.py: wrapper discovery, tick-scope classification, the
shrink-only baseline and the `--against` split. Hermetic: every case builds a
throwaway git repository under a temp dir and points the lint's REPO and
BASELINE at it; nothing reads the real engine tree. The last class reads the
committed baseline and the rule file's register, which it only compares."""
import importlib.util
import io
import json
import re
import subprocess
import sys
import tempfile
import unittest
from contextlib import redirect_stderr, redirect_stdout
from pathlib import Path
from unittest.mock import patch

SUBJECT = Path(__file__).resolve().parents[1] / "lint_tick_singletons.py"
if not SUBJECT.is_file():
    print("SKIP: lint_tick_singletons.py subject absent", file=sys.stderr)
    sys.exit(3)

sys.path.insert(0, str(SUBJECT.parents[1]))
_spec = importlib.util.spec_from_file_location("lint_tick_singletons", SUBJECT)
lint = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(lint)

REPO_ROOT = SUBJECT.parents[2]
RULE = REPO_ROOT / ".claude/rules/cpp-ecs-smells.md"

LAYOUT = "engine/prefabs/fixture/fx_layout.hpp"
SYSTEM = "engine/prefabs/fixture/systems/system_fx_widget.hpp"
OTHER_SYSTEM = "engine/prefabs/fixture/systems/system_fx_other.hpp"

LAYOUT_SRC = """\
#pragma once
namespace IRPrefab::Layout {
// inline int &commented() { return IREntity::singleton<int>(); }
inline C_LayoutState &getLayout() {
    return IREntity::singleton<IRComponents::C_LayoutState>();
}
inline const LayoutNode &getNode(int idx) {
    return getLayout().nodes_[idx];
}
inline const LayoutNode &deepNode(int idx) {
    return getNode(idx);
}
inline int twoStatements() {
    auto &ls = getLayout();
    return ls.revision_;
}
inline SystemId registersALambda() {
    return createSystem("Fx", []() { auto *b = IREntity::singletonOrNull<C_Batch>(); });
}
inline int &returnThenStatement() {
    return IREntity::singleton<C_Guard>().value_;
    static int unreachable = 0;
}
} // namespace IRPrefab::Layout

namespace IRPrefab::Other {
inline int &state() {
    return plainState_;
}
inline int &state(int slot) {
    return IREntity::singletonOrNull<C_Slot>()->slots_[slot];
}
} // namespace IRPrefab::Other
"""


def system_src(tick="", begin="", end="", name="FX_WIDGET", prologue=""):
    return f"""\
#pragma once
{prologue}
namespace IRSystem {{
template <> struct System<{name}> {{
    void beginTick() {{
{begin}
    }}

    void tick(const IRComponents::C_Widget &widget) {{
{tick}
    }}

    void endTick() {{
{end}
    }}

    static SystemId create() {{
        IRPrefab::Layout::getLayout();
        return registerSystem<{name}, IRComponents::C_Widget>("FxWidget");
    }}
}};
}} // namespace IRSystem
"""


def git(root, *args):
    subprocess.run(["git", "-C", str(root), *args], check=True, capture_output=True)


class Fixture(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.root = Path(self.tmp.name)
        self.baseline = self.root / "scripts/fleet/lint_tick_singletons_baseline.json"
        self.baseline.parent.mkdir(parents=True)
        git(self.root, "init", "-q")
        git(self.root, "config", "user.email", "fixture@example.invalid")
        git(self.root, "config", "user.name", "fixture")
        git(self.root, "config", "commit.gpgsign", "false")
        for target, value in (("REPO", self.root), ("BASELINE", self.baseline)):
            p = patch.object(lint, target, value)
            p.start()
            self.addCleanup(p.stop)
        self.addCleanup(self.tmp.cleanup)
        self.write(LAYOUT, LAYOUT_SRC)

    def write(self, rel, text):
        path = self.root / rel
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(text)
        git(self.root, "add", rel)

    def set_baseline(self, data):
        self.baseline.write_text(json.dumps(data))
        git(self.root, "add", self.baseline.relative_to(self.root).as_posix())

    def commit(self):
        git(self.root, "commit", "-q", "--allow-empty", "-m", "fixture")
        return subprocess.run(["git", "-C", str(self.root), "rev-parse", "HEAD"],
                              capture_output=True, text=True, check=True).stdout.strip()

    def run_lint(self, *argv):
        out, err = io.StringIO(), io.StringIO()
        with redirect_stdout(out), redirect_stderr(err):
            rc = lint.main(list(argv))
        return rc, out.getvalue(), err.getvalue()


class Fires(Fixture):
    def test_tick_calling_direct_wrapper_fails_and_names_both(self):
        self.write(SYSTEM, system_src(tick="        auto &ls = IRPrefab::Layout::getLayout();"))
        rc, out, _ = self.run_lint()
        self.assertEqual(rc, 1, out)
        self.assertIn(f"{SYSTEM}:", out)
        self.assertIn("System<FX_WIDGET>::tick calls IRPrefab::Layout::getLayout", out)

    def test_two_level_wrapper_fails_and_names_the_hidden_singleton(self):
        self.write(SYSTEM, system_src(tick="        auto &n = IRPrefab::Layout::getNode(0);"))
        rc, out, _ = self.run_lint()
        self.assertEqual(rc, 1, out)
        self.assertIn("System<FX_WIDGET>::tick calls IRPrefab::Layout::getNode "
                      "(via IRPrefab::Layout::getLayout)", out)

    def test_end_tick_is_a_violation_scope(self):
        self.write(SYSTEM, system_src(end="        IRPrefab::Layout::getLayout();"))
        rc, out, _ = self.run_lint()
        self.assertEqual(rc, 1, out)
        self.assertIn("System<FX_WIDGET>::endTick calls IRPrefab::Layout::getLayout", out)

    def test_find_singleton_wrapper_is_a_direct_wrapper(self):
        self.write("engine/prefabs/fixture/fx_queue.hpp", """\
#pragma once
namespace IRPrefab::Queue {
inline C_Queue *queueOrNull() {
    return IREntity::findSingleton<IRComponents::C_Queue>();
}
} // namespace IRPrefab::Queue
""")
        self.write(SYSTEM, system_src(tick="        IRPrefab::Queue::queueOrNull();"))
        rc, out, _ = self.run_lint()
        self.assertEqual(rc, 1, out)
        self.assertIn("System<FX_WIDGET>::tick calls IRPrefab::Queue::queueOrNull", out)

    def test_each_call_is_a_site(self):
        self.write(SYSTEM, system_src(
            tick="        getLayout(); getLayout();",
            prologue="using namespace IRPrefab::Layout;"))
        self.set_baseline({SYSTEM: {"count": 1, "sites": {}}})
        rc, out, _ = self.run_lint()
        self.assertEqual(rc, 1, out)
        self.assertIn(f"{SYSTEM}: 2 wrapper call(s) in tick/endTick, budget 1", out)

    def test_namespace_alias_resolves(self):
        self.write(SYSTEM, system_src(tick="        L::getLayout();",
                                      prologue="namespace L = IRPrefab::Layout;"))
        self.assertEqual(self.run_lint()[0], 1)

    def test_stale_baseline_entry_is_a_notice(self):
        self.write(SYSTEM, system_src(begin="        IRPrefab::Layout::getLayout();"))
        self.set_baseline({SYSTEM: {"count": 1, "sites": {}}})
        rc, out, err = self.run_lint()
        self.assertEqual(rc, 0, out)
        self.assertIn(f"{SYSTEM}: stale baseline entry, budget 1 but 0 call(s) found", out)
        self.assertIn("master tightening will remove", out)


class Exclusions(Fixture):
    def assert_clean(self):
        rc, out, err = self.run_lint()
        self.assertEqual(rc, 0, out + err)
        self.assertIn("1 system header(s)", out)
        return out

    def test_begin_tick_and_create_are_not_scanned(self):
        self.write(SYSTEM, system_src(begin="        IRPrefab::Layout::getLayout();"))
        self.assert_clean()

    def test_comments_strings_and_preprocessor_are_masked(self):
        self.write(SYSTEM, system_src(tick=(
            "        // IRPrefab::Layout::getLayout();\n"
            "        /* IRPrefab::Layout::getNode(0); */\n"
            "        const char *s = \"IRPrefab::Layout::getLayout()\";\n"
            "        char c = 'x'; int n = 1'000;\n"
            "        auto r = u8R\"fx(IRPrefab::Layout::getLayout() )\" )fx\";\n"
            "        auto q = R\"(getNode(1))\";\n"
            "#define FX IRPrefab::Layout::getLayout()")))
        out = self.assert_clean()
        self.assertIn("2 direct wrapper(s)", out)

    def test_multi_statement_and_deeper_helpers_are_not_wrappers(self):
        self.write(SYSTEM, system_src(tick=(
            "        IRPrefab::Layout::twoStatements();\n"
            "        IRPrefab::Layout::returnThenStatement();\n"
            "        IRPrefab::Layout::registersALambda();\n"
            "        IRPrefab::Layout::deepNode(0);")))
        out = self.assert_clean()
        self.assertIn("1 forwarding wrapper(s)", out)

    def test_same_short_name_elsewhere_does_not_collide(self):
        self.write(SYSTEM, system_src(tick=(
            "        IRPrefab::Other::state();\n"
            "        getLayout();")))
        self.assert_clean()

    def test_member_calls_are_not_free_calls(self):
        self.write(SYSTEM, system_src(
            tick="        widget.getLayout();\n        other->getNode(1);",
            prologue="using namespace IRPrefab::Layout;"))
        self.assert_clean()

    def test_overloads_match_by_arity(self):
        self.write(SYSTEM, system_src(tick="        IRPrefab::Other::state(3);"))
        rc, out, _ = self.run_lint()
        self.assertEqual(rc, 1, out)
        self.assertIn("calls IRPrefab::Other::state", out)

    def test_empty_population_is_an_error_not_a_pass(self):
        rc, _, err = self.run_lint()
        self.assertEqual(rc, 2)
        self.assertIn("empty population", err)


class UpdateBaseline(Fixture):
    def test_lowers_drops_and_is_idempotent(self):
        self.write(SYSTEM, system_src(tick="        IRPrefab::Layout::getLayout();"))
        self.write(OTHER_SYSTEM, system_src(name="FX_OTHER"))
        self.set_baseline({SYSTEM: {"count": 3, "sites": {}},
                           OTHER_SYSTEM: {"count": 2, "sites": {}}})
        self.assertEqual(self.run_lint("--update-baseline")[0], 0)
        first = self.baseline.read_text()
        self.assertEqual(json.loads(first), {SYSTEM: {
            "count": 1,
            "sites": {"System<FX_WIDGET>::tick -> IRPrefab::Layout::getLayout": 1}}})
        self.assertEqual(self.run_lint("--update-baseline")[0], 0)
        self.assertEqual(self.baseline.read_text(), first)
        self.assertEqual(self.run_lint()[0], 0)

    def test_refuses_to_raise_or_add(self):
        self.write(SYSTEM, system_src(tick="        getLayout(); getLayout();",
                                      prologue="using namespace IRPrefab::Layout;"))
        self.write(OTHER_SYSTEM, system_src(name="FX_OTHER",
                                            tick="        IRPrefab::Layout::getNode(1);"))
        self.set_baseline({SYSTEM: {"count": 1, "sites": {}}})
        rc, _, err = self.run_lint("--update-baseline")
        self.assertEqual(rc, 1)
        self.assertIn(f"{SYSTEM}: 1 -> 2", err)
        self.assertIn(f"{OTHER_SYSTEM}: 0 -> 1", err)
        self.assertEqual(json.loads(self.baseline.read_text()),
                         {SYSTEM: {"count": 1, "sites": {}}})


class Against(Fixture):
    def base_with_inherited_offender(self):
        self.write(SYSTEM, system_src(tick="        IRPrefab::Layout::getLayout();"))
        return self.commit()

    def test_inherited_offender_passes(self):
        base = self.base_with_inherited_offender()
        self.write(OTHER_SYSTEM, system_src(name="FX_OTHER"))
        rc, out, _ = self.run_lint("--against", base)
        self.assertEqual(rc, 0, out)
        self.assertIn("inherited:", out)
        self.assertIn(f"{SYSTEM}: 1 wrapper call(s) in tick/endTick, budget 0", out)
        self.assertEqual(self.run_lint()[0], 1)

    def test_added_call_above_the_refs_excess_fails(self):
        base = self.base_with_inherited_offender()
        self.write(SYSTEM, system_src(tick="        IRPrefab::Layout::getLayout();\n"
                                           "        IRPrefab::Layout::getNode(2);"))
        rc, out, _ = self.run_lint("--against", base)
        self.assertEqual(rc, 1, out)
        self.assertTrue(out.index("introduced:") < out.index(SYSTEM) < out.index("inherited:"))

    def test_uses_split(self):
        base = self.base_with_inherited_offender()
        with patch.object(lint.ratchet_against, "split", return_value=([], [])) as split:
            self.run_lint("--against", base)
        head, ref = split.call_args.args
        self.assertEqual(head, {SYSTEM: (1, 0)})
        self.assertEqual(ref, {SYSTEM: (1, 0)})

    def test_a_stale_entry_is_introduced_unless_the_ref_had_it(self):
        self.write(SYSTEM, system_src(tick="        IRPrefab::Layout::getLayout();"))
        self.set_baseline({SYSTEM: {"count": 1, "sites": {}}})
        base = self.commit()
        self.write(SYSTEM, system_src())
        rc, out, _ = self.run_lint("--against", base)
        self.assertEqual(rc, 0, out)
        self.assertIn("stale baseline entry", out)
        stale_base = self.commit()
        rc, out, _ = self.run_lint("--against", stale_base)
        self.assertEqual(rc, 0, out)
        self.assertIn("inherited:", out)

    def test_unreadable_ref_exits_2(self):
        self.base_with_inherited_offender()
        self.assertEqual(self.run_lint("--against", "no-such-ref")[0], 2)


class RegisterAgreesWithBaseline(unittest.TestCase):
    """The rule's Live deviations register lists the committed baseline."""

    def test_register_matches(self):
        baseline = json.loads(lint.BASELINE.read_text())
        text = RULE.read_text()
        section = text.split("## Live deviations", 1)[1]
        listed = {m.group(1): int(m.group(2)) for m in
                  re.finditer(r"^- `([^`]+system_[^`]+\.hpp)`: (\d+)", section, re.M)}
        self.assertEqual(listed, {rel: e["count"] for rel, e in baseline.items()})
        self.assertIn("scripts/fleet/lint_tick_singletons.py", text)


if __name__ == "__main__":
    unittest.main()
