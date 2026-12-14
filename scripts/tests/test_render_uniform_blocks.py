"""Keep each GLSL uniform block declared in one file, and linked stages matched.

A block two stages declare by name must be member-identical or the program fails
to link on strict drivers, so declare it once in an include both stages use.
"""

import collections
import re
import tempfile
import unittest
from pathlib import Path

SHADERS = Path(__file__).resolve().parents[2] / "engine/render/src/shaders"

COMMENT = re.compile(r"/\*.*?\*/|//[^\n]*", re.S)
UNIFORM_BLOCK = re.compile(r"\buniform\s+([A-Za-z_]\w*)\s*\{")

# Block name -> number of files that declare it. The tree must match exactly:
# when a count drops, lower it here (or drop the name at 1). Never add a name or
# raise a count; move the block into a shared include instead.
BASELINE = {
    "FogObserverData": 3,
    "FrameData": 2,
    "FrameDataGpuParticles": 2,
    "FrameDataIsoTriangles": 7,
    "FrameDataSun": 5,
    "FrameDataVoxelToTrixel": 13,
    "GlobalConstants": 2,
    "LightVolumeParams": 4,
}


def block_declarations(shader_root):
    """Return `(file count, {block name: files declaring it})`."""
    paths = sorted(Path(shader_root).rglob("*.glsl"))
    declarations = collections.defaultdict(list)
    for path in paths:
        source = COMMENT.sub(" ", path.read_text(encoding="utf-8"))
        for name in set(UNIFORM_BLOCK.findall(source)):
            declarations[name].append(path.relative_to(shader_root).as_posix())
    return len(paths), dict(declarations)


def baseline_problems(declarations, baseline):
    problems = []
    for name in sorted(set(declarations) | set(baseline)):
        files = declarations.get(name, [])
        observed = len(files)
        expected = baseline.get(name)
        where = ", ".join(files) or "no file"
        if expected is None:
            if observed > 1:
                problems.append(
                    f"{name}: declared in {observed} files ({where}); "
                    "declare it once in a shared include"
                )
        elif observed > expected:
            problems.append(f"{name}: raised from {expected} to {observed} files ({where})")
        elif observed < expected:
            problems.append(
                f"{name}: stale baseline count {expected}, declared in {observed} ({where}); "
                "lower the entry, or remove it at 1 or 0"
            )
    return problems


def gather_block_tokens(source):
    source = COMMENT.sub("", source)
    blocks = re.findall(
        r"layout\s*\([^)]*\)\s*uniform\s+FrameDataIsoTriangles\s*\{[^}]*\}\s*;",
        source,
    )
    if len(blocks) != 1:
        raise ValueError("expected exactly one gather uniform block")
    return re.findall(r"\w+|[^\s]", blocks[0])


class UniformBlockUniquenessTest(unittest.TestCase):
    def check_fixture(self, files, baseline):
        with tempfile.TemporaryDirectory() as directory:
            for name, source in files.items():
                (Path(directory) / name).write_text(source, encoding="utf-8")
            return baseline_problems(block_declarations(directory)[1], baseline)

    def test_production_tree_matches_baseline(self):
        file_count, declarations = block_declarations(SHADERS)
        self.assertGreater(file_count, 0)
        self.assertGreater(len(declarations), 0)
        print(
            f"Uniform blocks checked: files={file_count} names={len(declarations)} "
            f"baselined={len(BASELINE)}"
        )
        self.assertEqual(baseline_problems(declarations, BASELINE), [])

    def test_second_declaration_fails_and_names_both_files(self):
        block = "layout(std140, binding = 2) uniform Shared { vec4 value; };\n"
        problems = self.check_fixture({"v_a.glsl": block, "f_a.glsl": block}, {})
        self.assertEqual(len(problems), 1)
        self.assertIn("Shared: declared in 2 files (f_a.glsl, v_a.glsl)", problems[0])

    def test_single_declaration_and_comments_pass(self):
        files = {
            "ir_a.glsl": "layout(std140) uniform Shared\n{ vec4 value; };\n",
            "v_a.glsl": '#include "ir_a.glsl"\n// uniform Shared { }\n/* uniform Shared { } */\n',
        }
        self.assertEqual(self.check_fixture(files, {}), [])

    def test_baselined_block_passes(self):
        block = "uniform Shared { vec4 value; };\n"
        files = {"v_a.glsl": block, "f_a.glsl": block}
        self.assertEqual(self.check_fixture(files, {"Shared": 2}), [])

    def test_raised_count_fails(self):
        block = "uniform Shared { vec4 value; };\n"
        files = {"v_a.glsl": block, "f_a.glsl": block, "c_a.glsl": block}
        problems = self.check_fixture(files, {"Shared": 2})
        self.assertEqual(len(problems), 1)
        self.assertIn("raised from 2 to 3", problems[0])

    def test_stale_entry_fails(self):
        block = "uniform Shared { vec4 value; };\n"
        for files in ({"v_a.glsl": block}, {"v_a.glsl": "void main() {}\n"}):
            with self.subTest(files=files):
                problems = self.check_fixture(files, {"Shared": 2})
                self.assertEqual(len(problems), 1)
                self.assertIn("stale baseline count 2", problems[0])


class GatherUniformBlockTest(unittest.TestCase):
    """Both stages declare the gather block; a file count cannot see member drift."""

    def test_linked_stages_match(self):
        vertex = (SHADERS / "v_trixel_to_framebuffer.glsl").read_text()
        fragment = (SHADERS / "ir_trixel_to_framebuffer_body.glsl").read_text()
        self.assertEqual(gather_block_tokens(vertex), gather_block_tokens(fragment))

    def test_mismatch_controls(self):
        vertex = (SHADERS / "v_trixel_to_framebuffer.glsl").read_text()
        expected = gather_block_tokens(vertex)
        variants = {
            "member_name": vertex.replace("casterViewToWorld", "_detachedDepthAxisPad"),
            "member_type": vertex.replace("vec4 casterViewToWorld", "vec3 casterViewToWorld"),
            "binding": vertex.replace("binding = 3", "binding = 4"),
            "missing_member": vertex.replace("    int trixelSampleLayout;", ""),
        }
        for name, source in variants.items():
            with self.subTest(variant=name):
                self.assertNotEqual(source, vertex)
                self.assertNotEqual(gather_block_tokens(source), expected)
        with self.assertRaises(ValueError):
            gather_block_tokens(vertex.replace("FrameDataIsoTriangles", "WrongBlock"))


if __name__ == "__main__":
    unittest.main()
