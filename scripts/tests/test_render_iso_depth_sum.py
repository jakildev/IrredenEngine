"""Keep the iso depth sum `x + y + z` in `pos3DtoDistance`, in both dialects.

The helper is written once per dialect, in `ir_iso_common`. A shader that spells
the sum out again can drift from the depth every other pass writes.
"""

import re
import tempfile
import unittest
from pathlib import Path

SHADERS = Path(__file__).resolve().parents[2] / "engine/render/src/shaders"
HELPER = "pos3DtoDistance"
HELPER_FILES = {"ir_iso_common.glsl", "ir_iso_common.metal"}

COMMENT = re.compile(r"/\*.*?\*/|//[^\n]*", re.S)
# A name, member path or indexed element, optionally ending in one flat call.
OPERAND = r"([A-Za-z_][\w.\[\]]*(?:\([^()]*\))?)"
DEPTH_SUM = re.compile(
    r"(?<![\w.\]])" + OPERAND + r"\s*\.\s*x\s*\+\s*\1\s*\.\s*y\s*\+\s*\1\s*\.\s*z\b"
)


def blank_comments(source):
    """Drop comment text but keep every newline, so line numbers stay true."""
    return COMMENT.sub(lambda match: re.sub(r"[^\n]", " ", match.group()), source)


def inline_depth_sums(shader_root):
    """Return `(files scanned, [problem line per inline sum])`."""
    root = Path(shader_root)
    paths = sorted(
        path
        for path in root.rglob("*")
        if path.suffix in {".glsl", ".metal"} and path.name not in HELPER_FILES
    )
    problems = []
    for path in paths:
        source = blank_comments(path.read_text(encoding="utf-8"))
        for match in DEPTH_SUM.finditer(source):
            line = source.count("\n", 0, match.start()) + 1
            problems.append(
                f"{path.relative_to(root).as_posix()}:{line}: "
                f"inline iso depth sum; call {HELPER}({match.group(1)})"
            )
    return len(paths), problems


class IsoDepthSumTest(unittest.TestCase):
    def scan(self, name, source):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(source, encoding="utf-8")
            return inline_depth_sums(directory)

    def test_tree_has_no_inline_depth_sum(self):
        scanned, problems = inline_depth_sums(SHADERS)
        self.assertGreater(scanned, 0, f"no shader found under {SHADERS}")
        self.assertEqual([], problems, "\n" + "\n".join(problems))

    def test_planted_sum_names_file_and_line_in_both_dialects(self):
        for name in ("c_planted.glsl", "metal/c_planted.metal"):
            with self.subTest(name=name):
                _, problems = self.scan(name, "// header\n\nint d = p.x + p.y + p.z;\n")
                self.assertEqual([f"{name}:3: inline iso depth sum; call {HELPER}(p)"], problems)

    def test_other_spellings_of_the_sum_are_caught(self):
        for source, operand in (
            ("float d = half.x + half.y +\n    half.z;", "half"),
            ("float d = in.pos.x + in.pos.y + in.pos.z;", "in.pos"),
            ("float d = v[i].x + v[i].y + v[i].z;", "v[i]"),
            ("int d = p.x /* a */ + p.y + p.z;", "p"),
        ):
            with self.subTest(source=source):
                _, problems = self.scan("c_planted.glsl", source)
                self.assertEqual(1, len(problems), problems)
                self.assertIn(f"call {HELPER}({operand})", problems[0])

    def test_text_that_is_not_an_inline_sum_passes(self):
        for source in (
            "// d = p.x + p.y + p.z\n",
            "/* d =\n p.x + p.y + p.z */\n",
            "float d = p.x + q.y + p.z;",
            "ivec2 iso = ivec2(-p.x + p.y, -p.x - p.y + 2 * p.z);",
            "float d = pos3DtoDistance(p);",
        ):
            with self.subTest(source=source):
                self.assertEqual((1, []), self.scan("c_clean.glsl", source))

    def test_only_the_helper_files_are_skipped(self):
        source = "int d = p.x + p.y + p.z;"
        for name in sorted(HELPER_FILES):
            with self.subTest(name=name):
                self.assertEqual((0, []), self.scan(name, source))
        self.assertEqual(1, len(self.scan("ir_other_common.glsl", source)[1]))


if __name__ == "__main__":
    unittest.main()
