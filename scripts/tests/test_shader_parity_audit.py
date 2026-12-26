"""Pin shader_parity_audit: pairing rules, allowlist rules, and the live tree."""

import json
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

SCRIPTS = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(SCRIPTS))

import shader_parity_audit as audit  # noqa: E402


class Tree:
    """A throwaway shader tree with an optional allowlist. `glsl` and `metal`
    are stems (empty files) or a `{stem: text}` mapping. `generated` is the
    generated-program manifest's content: a list of rows, or raw text."""

    def __init__(self, glsl=(), metal=(), entries=None, twins=None, generated=None):
        self._tmp = tempfile.TemporaryDirectory()
        self.root = Path(self._tmp.name) / "shaders"
        (self.root / "metal").mkdir(parents=True)
        glsl = glsl if isinstance(glsl, dict) else dict.fromkeys(glsl, "")
        metal = metal if isinstance(metal, dict) else dict.fromkeys(metal, "")
        for name, text in glsl.items():
            (self.root / f"{name}.glsl").write_text(text)
        for name, text in metal.items():
            (self.root / "metal" / f"{name}.metal").write_text(text)
        self.allowlist = Path(self._tmp.name) / "allow.json"
        self.allowlist.write_text(json.dumps({"entries": entries or [], "twins": twins or []}))
        if generated is not None:
            (self.root / audit.GENERATED_MANIFEST).write_text(
                generated if isinstance(generated, str) else json.dumps({"programs": generated})
            )

    def run(self, base_twins=None):
        return audit.audit(self.root, self.allowlist, base_twins)[0]

    def close(self):
        self._tmp.cleanup()


def entry(stem, side, kind="by-design", reason="bundled elsewhere", **extra):
    return {"stem": stem, "side": side, "kind": kind, "reason": reason, **extra}


def program(name, *glsl_stems):
    return {"name": name, "stages": [{"glsl": f"{s}.glsl", "args": []} for s in glsl_stems]}


class AuditCase(unittest.TestCase):
    def check(self, tree, expected_substrings):
        self.addCleanup(tree.close)
        failures = tree.run()
        self.assertEqual(len(failures), len(expected_substrings), failures)
        for fragment in expected_substrings:
            self.assertTrue(any(fragment in f for f in failures), (fragment, failures))


class PairingTest(AuditCase):
    def test_paired_tree_passes(self):
        self.check(Tree(glsl=["c_a", "ir_b"], metal=["c_a", "ir_b"], twins=[twin("ir_b")]), [])

    def test_unpaired_glsl_names_the_expected_metal_file(self):
        self.check(Tree(glsl=["c_probe"]), ["c_probe.glsl -> metal/c_probe.metal"])

    def test_unpaired_metal_names_the_expected_glsl_file(self):
        self.check(Tree(metal=["ir_orphan"]), ["metal/ir_orphan.metal -> ir_orphan.glsl"])

    def test_raster_pair_maps_to_one_bare_metal_file(self):
        self.check(Tree(glsl=["v_blit", "f_blit"], metal=["blit"]), [])

    def test_lone_fragment_stage_is_a_valid_raster_pair(self):
        self.check(Tree(glsl=["f_stats"], metal=["stats"]), [])

    def test_raster_without_bare_metal_fails(self):
        self.check(Tree(glsl=["v_blit", "f_blit"]), ["v_blit.glsl", "f_blit.glsl"])

    def test_bare_metal_without_any_raster_stage_fails(self):
        self.check(Tree(metal=["blit"]), ["metal/blit.metal"])

    def test_c_prefix_is_kept_on_the_metal_side(self):
        self.check(Tree(glsl=["c_a"], metal=["a"]), ["c_a.glsl", "metal/a.metal"])

    def test_unrecognised_prefix_fails(self):
        self.check(Tree(glsl=["x_thing"]), ["unrecognised shader name x_thing.glsl"])


class AllowlistTest(AuditCase):
    def test_allowlisted_glsl_passes(self):
        self.check(Tree(glsl=["ir_x"], entries=[entry("ir_x", "glsl")]), [])

    def test_allowlisted_metal_passes(self):
        self.check(Tree(metal=["ir_x"], entries=[entry("ir_x", "metal")]), [])

    def test_entry_for_the_wrong_side_does_not_excuse(self):
        self.check(
            Tree(glsl=["ir_x"], entries=[entry("ir_x", "metal")]),
            ["missing Metal counterpart: ir_x.glsl", "stale allowlist entry metal:ir_x"],
        )

    def test_deferral_with_follow_up_passes(self):
        self.check(
            Tree(glsl=["c_new"], entries=[entry("c_new", "glsl", "deferred", follow_up="#123")]),
            [],
        )

    def test_deferral_without_follow_up_fails(self):
        self.check(
            Tree(glsl=["c_new"], entries=[entry("c_new", "glsl", "deferred")]),
            ["a deferral needs follow_up"],
        )

    def test_deferral_with_prose_follow_up_fails(self):
        self.check(
            Tree(glsl=["c_new"], entries=[entry("c_new", "glsl", "deferred", follow_up="later")]),
            ["a deferral needs follow_up"],
        )

    def test_entry_for_a_paired_file_is_stale(self):
        self.check(
            Tree(glsl=["c_a"], metal=["c_a"], entries=[entry("c_a", "glsl")]),
            ["stale allowlist entry glsl:c_a"],
        )

    def test_entry_without_a_reason_fails(self):
        self.check(
            Tree(glsl=["c_a"], entries=[entry("c_a", "glsl", reason=" ")]),
            ["reason is empty"],
        )

    def test_unknown_kind_fails(self):
        self.check(
            Tree(glsl=["c_a"], entries=[entry("c_a", "glsl", kind="whenever")]),
            ["kind must be one of"],
        )

    def test_duplicate_entry_fails(self):
        self.check(
            Tree(glsl=["c_a"], entries=[entry("c_a", "glsl"), entry("c_a", "glsl")]),
            ["duplicate entry"],
        )

    def test_allowlist_without_twins_array_is_read_as_empty(self):
        tree = Tree(glsl=["c_a"], metal=["c_a"])
        self.addCleanup(tree.close)
        tree.allowlist.write_text(json.dumps({"entries": []}))
        self.assertEqual(tree.run(), [])

    def test_malformed_allowlist_fails(self):
        tree = Tree(glsl=["c_a"], metal=["c_a"])
        self.addCleanup(tree.close)
        tree.allowlist.write_text("[]")
        self.assertTrue(any("top level must be" in f for f in tree.run()))


PRELUDE_ENTRY = entry("ir_glsl_dialect", "metal")
PRELUDE = '#include "ir_glsl_dialect.metal"\n'
SHARED = "float scale(float x) {\n    return x * 2.0;\n}\n"


def twin(stem, kind="by-design", reason="differs on purpose", **extra):
    return {"stem": stem, "kind": kind, "reason": reason, **extra}


def shared_tree(includer=PRELUDE + '#include "../ir_s.glsl"\n', glsl=None, metal=None,
                twins=None):
    """`ir_s.glsl` shared by `metal/c_a.metal`, with the prelude allowlisted."""
    return Tree(glsl={"c_a": "", "ir_s": SHARED, **(glsl or {})},
                metal={"c_a": includer, "ir_glsl_dialect": "", **(metal or {})},
                entries=[PRELUDE_ENTRY], twins=twins)


class SharedIncludeTest(AuditCase):
    def test_shared_include_is_paired_by_its_metal_includer(self):
        tree = shared_tree()
        self.check(tree, [])
        self.assertEqual(audit.audit(tree.root, tree.allowlist)[1]["shared"], 1)

    def test_unincluded_include_without_twin_is_still_missing(self):
        self.check(Tree(glsl={"ir_s": SHARED}), ["missing Metal counterpart: ir_s.glsl"])

    def test_retwinned_shared_include_fails(self):
        self.check(shared_tree(metal={"ir_s": ""}, twins=[twin("ir_s")]),
                   ["re-twinned shared include: metal/ir_s.metal"])

    def test_shared_include_including_a_twin_fails(self):
        self.check(
            shared_tree(glsl={"ir_s": '#include "ir_t.glsl"\n' + SHARED, "ir_t": ""},
                        metal={"ir_t": ""}, twins=[twin("ir_t")]),
            ["includes ir_t.glsl, which is twinned as metal/ir_t.metal"])

    def test_shared_include_reaches_its_own_includes(self):
        tree = shared_tree(glsl={"ir_s": '#include "ir_t.glsl"\n' + SHARED, "ir_t": SHARED})
        self.check(tree, [])
        self.assertEqual(audit.audit(tree.root, tree.allowlist)[1]["shared"], 2)

    def test_metal_include_of_a_missing_glsl_file_fails(self):
        self.check(shared_tree(includer=PRELUDE + '#include "../ir_gone.glsl"\n'),
                   ["includes ../ir_gone.glsl, which does not exist",
                    "missing Metal counterpart: ir_s.glsl"])

    def test_includer_without_prelude_fails(self):
        self.check(shared_tree(includer='#include "../ir_s.glsl"\n'),
                   ['c_a.metal:1: includes ../ir_s.glsl without #include "ir_glsl_dialect.metal"'])

    def test_prelude_after_the_shared_include_fails(self):
        self.check(shared_tree(includer='#include "../ir_s.glsl"\n' + PRELUDE),
                   ["c_a.metal:1: includes ../ir_s.glsl without"])

    def test_prelude_reached_only_through_another_include_fails(self):
        self.check(
            shared_tree(includer='#include "ir_k.metal"\n#include "../ir_s.glsl"\n',
                        glsl={"ir_k": ""}, metal={"ir_k": PRELUDE}, twins=[twin("ir_k")]),
            ["c_a.metal:2: includes ../ir_s.glsl without"])

    def test_prelude_inside_a_conditional_fails(self):
        self.check(
            shared_tree(includer="#if IR_FEATURE\n" + PRELUDE
                        + '#include "../ir_s.glsl"\n#endif\n'),
            ["c_a.metal:2: the prelude include is inside a preprocessor conditional"])

    def test_prelude_inside_an_include_guard_passes(self):
        self.check(
            shared_tree(includer="#ifndef IR_A\n#define IR_A\n" + PRELUDE
                        + '#include "../ir_s.glsl"\n#endif\n'),
            [])

    def test_prelude_inside_a_non_guard_ifndef_define_fails(self):
        self.check(
            shared_tree(includer="#ifndef IR_FEATURE\n#define IR_FEATURE 1\n" + PRELUDE
                        + '#endif\n#include "../ir_s.glsl"\n'),
            ["c_a.metal:3: the prelude include is inside a preprocessor conditional"])

    def test_prelude_inside_a_guard_shaped_block_not_wrapping_the_file_fails(self):
        self.check(
            shared_tree(includer="#ifndef IR_A\n#define IR_A\n" + PRELUDE
                        + '#endif\n#if 1\n#include "../ir_s.glsl"\n#endif\n'),
            ["c_a.metal:3: the prelude include is inside a preprocessor conditional"])

    def test_prelude_inside_a_conditional_nested_in_an_include_guard_fails(self):
        self.check(
            shared_tree(includer="#ifndef IR_A\n#define IR_A\n#ifdef IR_FEATURE\n" + PRELUDE
                        + '#endif\n#include "../ir_s.glsl"\n#endif\n'),
            ["c_a.metal:4: the prelude include is inside a preprocessor conditional"])

    def test_glsl_type_name_in_a_metal_file_fails(self):
        self.check(Tree(glsl=["c_a"], metal={"c_a": "float3 f(vec3 x);\n"}),
                   ["metal/c_a.metal: uses the GLSL type name vec3"])

    def test_glsl_type_name_in_a_metal_comment_or_the_prelude_passes(self):
        self.check(Tree(glsl=["c_a"],
                        metal={"c_a": "// mirrors the GLSL `uvec4 ids`\n/* mat3 */\n",
                               "ir_glsl_dialect": "typedef metal::float3 vec3;\n"},
                        entries=[PRELUDE_ENTRY]),
                   [])


EXPECTED_QUALIFIERS = (
    "device", "constant", "thread", "threadgroup", "threadgroup_imageblock",
    "ray_data", "object_data", "kernel", "vertex", "fragment",
)
EXPECTED_CPP14 = (
    "alignas", "alignof", "and", "and_eq", "auto", "bitand", "bitor", "catch", "char",
    "char16_t", "char32_t", "compl", "constexpr", "const_cast", "decltype", "delete",
    "dynamic_cast", "explicit", "export", "friend", "mutable", "new", "noexcept", "not",
    "not_eq", "nullptr", "operator", "or", "or_eq", "private", "protected", "register",
    "reinterpret_cast", "signed", "static_assert", "static_cast", "thread_local", "throw",
    "try", "typeid", "typename", "virtual", "wchar_t", "xor", "xor_eq",
)


def missing_reserved(constant):
    return sorted(set(EXPECTED_QUALIFIERS + EXPECTED_CPP14) - set(constant))


class ReservedWordTest(AuditCase):
    def test_reserved_words_in_a_shared_include_fail(self):
        for word in ("threadgroup", "vertex", "and"):
            with self.subTest(word=word):
                self.check(
                    shared_tree(glsl={"ir_s": f"float {word} = 1.0;\n" + SHARED}),
                    [f"shared include ir_s.glsl: uses {word}, which Metal reserves"])

    def test_reserved_word_in_a_comment_passes(self):
        self.check(shared_tree(glsl={"ir_s": "// one value per threadgroup\n" + SHARED}), [])

    def test_reserved_word_in_a_twinned_include_is_not_checked(self):
        self.check(Tree(glsl={"ir_t": "float device;\n"}, metal=["ir_t"], twins=[twin("ir_t")]),
                   [])

    def test_constant_holds_both_lists_in_full(self):
        self.assertEqual(len(EXPECTED_QUALIFIERS), 10)
        self.assertEqual(len(EXPECTED_CPP14), 45)
        self.assertEqual(missing_reserved(audit.MSL_ONLY_RESERVED), [])

    def test_constant_missing_a_word_fails(self):
        for word in ("threadgroup", "xor_eq"):
            with self.subTest(word=word):
                self.assertEqual(missing_reserved(audit.MSL_ONLY_RESERVED - {word}), [word])


class TwinEntryTest(AuditCase):
    def test_twin_without_entry_fails(self):
        self.check(Tree(glsl=["ir_t"], metal=["ir_t"]), ["twin without an entry: ir_t"])

    def test_twin_with_entry_passes(self):
        self.check(Tree(glsl=["ir_t"], metal=["ir_t"],
                        twins=[twin("ir_t", "deferred", follow_up="#1")]), [])

    def test_stale_twin_entry_fails(self):
        self.check(Tree(glsl=["c_a"], metal=["c_a"], twins=[twin("ir_gone")]),
                   ["stale twins entry ir_gone"])

    def test_deferred_twin_without_follow_up_fails(self):
        self.check(Tree(glsl=["ir_t"], metal=["ir_t"], twins=[twin("ir_t", "deferred")]),
                   ["twins entry 0 (ir_t): a deferral needs follow_up"])

    def test_non_include_pairs_need_no_twin_entry(self):
        self.check(Tree(glsl=["c_a", "f_b"], metal=["c_a", "b"]), [])

    def test_compute_twin_with_entry_passes(self):
        tree = Tree(glsl=["c_a"], metal=["c_a"], twins=[twin("c_a")])
        self.addCleanup(tree.close)
        failures, counts = audit.audit(tree.root, tree.allowlist)
        self.assertEqual(failures, [])
        self.assertEqual(counts["compute_twin_entries"], 1)

    def test_compute_twin_entry_without_pair_fails(self):
        self.check(Tree(glsl=["c_a"], twins=[twin("c_a")]),
                   ["missing Metal counterpart: c_a.glsl", "stale twins entry c_a"])

    def test_compute_twin_entry_with_manifest_row_fails(self):
        self.check(
            Tree(glsl=["c_a"], metal=["c_a"], twins=[twin("c_a")],
                 generated=[program("c_a", "c_a")]),
            ["generated program c_a: metal/c_a.metal still exists",
             "conflicting twins entry c_a"],
        )


RESOURCE_GLSL = ("layout(std430, binding = 3) buffer Counts { uint counts[]; };\n"
                 "uint total(int i) {\n    return counts[i];\n}\n")


class AgainstBaseTest(AuditCase):
    def added(self, glsl_text, blocker, base=()):
        tree = Tree(glsl={"ir_t": glsl_text, "c_decl": RESOURCE_GLSL
                          + "struct Probe { float a; };\n"},
                    metal=["ir_t", "c_decl"],
                    twins=[twin("ir_t", "deferred", follow_up="#1", blocker=blocker)])
        self.addCleanup(tree.close)
        failures, counts = audit.audit(tree.root, tree.allowlist, set(base))
        return failures, counts["added"]

    def test_twin_held_by_the_base_needs_no_blocker(self):
        self.assertEqual(self.added(SHARED, None, base=["ir_t"]), ([], []))

    def test_added_twin_without_blocker_fails(self):
        failures, added = self.added(SHARED, None)
        self.assertEqual(added, [])
        self.assertEqual(len(failures), 1)
        self.assertIn("twin ir_t is new against the base", failures[0])

    def test_added_twin_with_unconfirmed_blocker_fails(self):
        for blocker in ("resource:counts", "resource:scale", "construct:out", "construct:inout",
                        "construct:global-const", "construct:struct-constructor", "because"):
            with self.subTest(blocker=blocker):
                failures, added = self.added(SHARED, blocker)
                self.assertEqual((len(failures), added), (1, []), failures)

    def test_added_twin_with_confirmed_blocker_prints_twin_added(self):
        cases = {
            "resource:counts": "uint first() {\n    return counts[0];\n}\n",
            "construct:out": "void split(float x, out float lo) {\n    lo = x;\n}\n",
            "construct:inout": "void bump(inout float x) {\n    x += 1.0;\n}\n",
            "construct:global-const": "const float kScale = 2.0;\n" + SHARED,
            "construct:struct-constructor": "Probe make() {\n    return Probe(1.0);\n}\n",
        }
        for blocker, text in cases.items():
            with self.subTest(blocker=blocker):
                self.assertEqual(self.added(text, blocker),
                                 ([], [f"twin added: ir_t ({blocker})"]))

    def test_inout_does_not_confirm_out(self):
        failures, _ = self.added("void bump(inout float x) {\n    x += 1.0;\n}\n",
                                 "construct:out")
        self.assertEqual(len(failures), 1)

    def test_local_const_does_not_confirm_global_const(self):
        failures, _ = self.added("float f() {\n    const float k = 2.0;\n    return k;\n}\n",
                                 "construct:global-const")
        self.assertEqual(len(failures), 1)


class GeneratedProgramTest(AuditCase):
    def test_generated_program_without_a_metal_file_is_paired(self):
        tree = Tree(glsl=["c_a", "c_b"], metal=["c_b"], generated=[program("c_a", "c_a")])
        self.addCleanup(tree.close)
        failures, counts = audit.audit(tree.root, tree.allowlist)
        self.assertEqual(failures, [])
        self.assertEqual(counts["generated"], 1)

    def test_tree_without_a_manifest_generates_nothing(self):
        tree = Tree(glsl=["c_a"], metal=["c_a"])
        self.addCleanup(tree.close)
        self.assertEqual(audit.audit(tree.root, tree.allowlist)[1]["generated"], 0)

    def test_generated_program_whose_metal_file_exists_fails(self):
        self.check(
            Tree(glsl=["c_a"], metal=["c_a"], generated=[program("c_a", "c_a")]),
            ["generated program c_a: metal/c_a.metal still exists"],
        )

    def test_generated_program_naming_a_missing_glsl_file_fails(self):
        self.check(
            Tree(generated=[program("c_gone", "c_gone")]),
            ["generated program c_gone: names c_gone.glsl, which does not exist"],
        )

    def test_failing_row_does_not_pair_its_glsl(self):
        tree = Tree(glsl=["c_a"], metal=["c_a"], generated=[program("c_a", "c_a")])
        self.addCleanup(tree.close)
        self.assertEqual(audit.audit(tree.root, tree.allowlist)[1]["generated"], 0)

    def test_twinless_compute_file_in_neither_list_still_fails(self):
        self.check(
            Tree(glsl=["c_a", "c_probe"], generated=[program("c_a", "c_a")]),
            ["missing Metal counterpart: c_probe.glsl"],
        )

    def test_raster_bundle_pairs_each_named_stage(self):
        self.check(
            Tree(glsl=["v_blit", "f_blit"], generated=[program("blit", "v_blit", "f_blit")]), []
        )

    def test_raster_stage_the_row_omits_is_still_missing(self):
        self.check(
            Tree(glsl=["v_blit", "f_blit"], generated=[program("blit", "v_blit")]),
            ["missing Metal counterpart: f_blit.glsl"],
        )

    def test_stage_of_another_program_fails(self):
        self.check(
            Tree(glsl=["c_a", "c_b"], metal=["c_b"], generated=[program("c_a", "c_b")]),
            ["c_b.glsl is not a stage of metal/c_a.metal", "missing Metal counterpart: c_a.glsl"],
        )

    def test_geometry_stage_cannot_be_generated(self):
        self.check(
            Tree(glsl=["g_fan"], generated=[program("fan", "g_fan")]),
            ["g_fan.glsl is not a stage of metal/fan.metal",
             "missing Metal counterpart: g_fan.glsl"],
        )

    def test_allowlist_entry_for_a_generated_stage_is_stale(self):
        self.check(
            Tree(glsl=["c_a"], generated=[program("c_a", "c_a")], entries=[entry("c_a", "glsl")]),
            ["stale allowlist entry glsl:c_a"],
        )

    def test_malformed_manifest_fails(self):
        cases = {
            "{": "unreadable",
            "[]": "top level must be",
            json.dumps({"programs": [{"stages": []}]}): "missing name",
            json.dumps({"programs": [{"name": "c_a", "stages": []}]}): "non-empty list",
            json.dumps({"programs": [{"name": "c_a", "stages": [{"glsl": "c_a"}]}]}):
                "a .glsl file name",
            json.dumps({"programs": [{"name": "c_a", "stages": [{"glsl": "c_a.glsl"}]}]}):
                "a list of strings",
            json.dumps({"programs": [program("c_b", "c_b"), program("c_b", "c_b")]}):
                "duplicate program",
        }
        for text, fragment in cases.items():
            with self.subTest(text=text):
                tree = Tree(glsl=["c_b"], metal=["c_x"], generated=text)
                self.addCleanup(tree.close)
                failures = tree.run()
                self.assertTrue(any(fragment in f for f in failures), (fragment, failures))


class CommandLineTest(unittest.TestCase):
    def test_exit_codes(self):
        clean = Tree(glsl=["c_a"], metal=["c_a"])
        broken = Tree(glsl=["c_probe"])
        self.addCleanup(clean.close)
        self.addCleanup(broken.close)

        def run(tree):
            return audit.main(
                ["--shader-root", str(tree.root), "--allowlist", str(tree.allowlist)]
            )

        self.assertEqual(run(clean), 0)
        self.assertEqual(run(broken), 1)
        self.assertEqual(
            audit.main(["--shader-root", "/nonexistent", "--allowlist", "/nonexistent"]), 2
        )

    def test_against_reads_the_twins_of_the_refs_tree(self):
        tree = Tree(glsl=["c_a", "ir_t"], metal=["c_a", "ir_t"], twins=[twin("ir_t")])
        self.addCleanup(tree.close)

        def git(*args):
            subprocess.run(["git", "-C", str(tree.root), *args], check=True,
                           capture_output=True)

        git("init", "-q")
        git("-c", "user.name=t", "-c", "user.email=t@t", "commit", "-q", "--allow-empty",
            "-m", "empty")
        git("add", ".")
        git("-c", "user.name=t", "-c", "user.email=t@t", "commit", "-q", "-m", "base")

        def run(ref):
            return audit.main(["--shader-root", str(tree.root), "--allowlist",
                               str(tree.allowlist), "--against", ref])

        self.assertEqual(run("HEAD"), 0)
        self.assertEqual(run("HEAD~1"), 1)
        self.assertEqual(run("no-such-ref"), 2)


class CheckedInTreeTest(unittest.TestCase):
    """The audit reads the checked-in tree. Its findings are graded by the
    Shader Parity workflow, not here."""

    POPULATIONS = ("glsl", "metal", "shared", "twins", "generated")

    def assert_reads_the_tree(self, root, allowlist):
        _, counts = audit.audit(root, allowlist)
        for name in self.POPULATIONS:
            self.assertGreater(counts[name], 0, name)
        # The audit reports an allowlist it cannot read as a finding, and names
        # the file only then: a finding about a row names the row.
        problems = audit.load_allowlist(allowlist)[2]
        self.assertEqual([p for p in problems if str(allowlist) in p], [])

    def test_audit_reads_the_checked_in_tree(self):
        self.assert_reads_the_tree(audit.DEFAULT_ROOT, audit.DEFAULT_ALLOWLIST)

    def test_an_empty_or_unreadable_tree_is_caught(self):
        tree = Tree()
        self.addCleanup(tree.close)
        with self.assertRaises(AssertionError):
            self.assert_reads_the_tree(tree.root, audit.DEFAULT_ALLOWLIST)
        with self.assertRaises(FileNotFoundError):
            self.assert_reads_the_tree(tree.root / "absent", audit.DEFAULT_ALLOWLIST)
        with self.assertRaises(AssertionError):
            self.assert_reads_the_tree(audit.DEFAULT_ROOT, tree.root / "absent.json")
        for text in ("{", "[]", '{"entries": {}}'):
            with self.subTest(allowlist=text):
                tree.allowlist.write_text(text)
                with self.assertRaises(AssertionError):
                    self.assert_reads_the_tree(audit.DEFAULT_ROOT, tree.allowlist)

    def test_allowlist_findings_are_not_graded_here(self):
        tree = Tree()
        self.addCleanup(tree.close)
        for text in ('{"entries": [], "twins": []}', '{"entries": [{}], "twins": [{}]}'):
            with self.subTest(allowlist=text):
                tree.allowlist.write_text(text)
                self.assertNotEqual(audit.audit(audit.DEFAULT_ROOT, tree.allowlist)[0], [])
                self.assert_reads_the_tree(audit.DEFAULT_ROOT, tree.allowlist)


if __name__ == "__main__":
    unittest.main()
