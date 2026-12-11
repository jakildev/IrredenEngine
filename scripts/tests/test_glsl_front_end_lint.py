"""Hermetic tests for glsl_front_end_lint.py. A stub `glslangValidator` on PATH
stands in for the real front end: it rejects any source naming
`planted_undeclared`, and records the file it was given and that file's text
so the tests can check the stage extension and the flattened source.
"""
import importlib.util
import io
import json
import os
import stat
import sys
import tempfile
import unittest
from contextlib import redirect_stderr, redirect_stdout
from pathlib import Path
from unittest.mock import patch

_SCRIPTS = Path(__file__).resolve().parent.parent
_spec = importlib.util.spec_from_file_location("glsl_front_end_lint",
                                               _SCRIPTS / "glsl_front_end_lint.py")
lint = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(lint)

STUB = """#!{python}
import json, os, sys
if sys.argv[1:] == ["--version"]:
    print("Glslang Version: 11:99.0.0-stub")
    sys.exit(0)
path = sys.argv[1]
with open(path) as handle:
    source = handle.read()
with open(os.environ["STUB_LOG"], "a") as log:
    log.write(json.dumps({{"argv": sys.argv[1:], "source": source}}) + "\\n")
if "planted_undeclared" in source:
    print(os.path.basename(path))
    print(f"ERROR: {{path}}:4: 'planted_undeclared' : undeclared identifier")
    print("ERROR: 1 compilation errors.  No code generated.")
    sys.exit(2)
sys.exit(0)
"""

GOOD = "#version 460 core\nlayout(local_size_x = 1) in;\nvoid main() {}\n"
PLANTED = ("#version 460 core\nlayout(local_size_x = 1) in;\n"
           "void main() {\n  float x = planted_undeclared;\n}\n")


class LintTest(unittest.TestCase):
    def setUp(self):
        self._temporary = tempfile.TemporaryDirectory()
        root = Path(self._temporary.name)
        self.bin = root / "bin"
        self.bin.mkdir()
        stub = self.bin / "glslangValidator"
        stub.write_text(STUB.format(python=sys.executable))
        stub.chmod(stub.stat().st_mode | stat.S_IXUSR)
        self.log = root / "stub.log"
        self.shaders = root / "shaders"
        self.shaders.mkdir()
        self._env = patch.dict(os.environ, {
            "PATH": f"{self.bin}{os.pathsep}{os.environ.get('PATH', '')}",
            "STUB_LOG": str(self.log)})
        self._env.start()

    def tearDown(self):
        self._env.stop()
        self._temporary.cleanup()

    def write(self, name, text):
        (self.shaders / name).write_text(text)

    def run_lint(self, *extra):
        out, err = io.StringIO(), io.StringIO()
        with redirect_stdout(out), redirect_stderr(err):
            code = lint.main(["--shader-dir", str(self.shaders), *extra])
        return code, out.getvalue(), err.getvalue()

    def calls(self):
        return [json.loads(line) for line in self.log.read_text().splitlines()]

    def test_all_accepted_exits_zero_and_prints_the_count(self):
        self.write("c_kernel.glsl", GOOD)
        self.write("v_quad.glsl", "#version 460 core\nvoid main() {}\n")
        self.write("f_quad.glsl", "#version 460 core\nvoid main() {}\n")
        code, out, _ = self.run_lint()
        self.assertEqual(code, 0, out)
        self.assertIn("GLSL front end: 3/3", out)
        self.assertIn("Glslang Version: 11:99.0.0-stub", out)

    def test_planted_program_exits_one_and_is_named_with_its_message(self):
        self.write("c_kernel.glsl", GOOD)
        self.write("c_planted.glsl", PLANTED)
        code, out, _ = self.run_lint()
        self.assertEqual(code, 1, out)
        self.assertIn("FAIL c_planted.glsl", out)
        self.assertIn("  ERROR: c_planted.comp:4: 'planted_undeclared' : undeclared identifier",
                      out)
        self.assertIn("GLSL front end: 1/2; rejected: c_planted.glsl", out)
        self.assertNotIn("FAIL c_kernel.glsl", out)
        self.assertNotIn("  c_planted.comp\n", out)
        self.assertNotIn(tempfile.gettempdir(), out)

    def test_every_program_is_checked_after_a_rejection(self):
        self.write("c_a_planted.glsl", PLANTED)
        self.write("c_b_kernel.glsl", GOOD)
        self.run_lint()
        self.assertEqual(len(self.calls()), 2)

    def test_empty_directory_exits_two(self):
        code, _, err = self.run_lint()
        self.assertEqual(code, 2)
        self.assertIn("no top-level programs", err)

    def test_missing_front_end_exits_two(self):
        self.write("c_kernel.glsl", GOOD)
        code, _, err = self.run_lint("--front-end", "no-such-front-end")
        self.assertEqual(code, 2)
        self.assertIn("no-such-front-end not found", err)

    def test_stage_comes_from_the_prefix(self):
        for name in ("c_k.glsl", "v_k.glsl", "f_k.glsl", "g_k.glsl"):
            self.write(name, "#version 460 core\nvoid main() {}\n")
        self.run_lint()
        files = {Path(call["argv"][0]).name for call in self.calls()}
        self.assertEqual(files, {"c_k.comp", "v_k.vert", "f_k.frag", "g_k.geom"})
        for call in self.calls():
            self.assertEqual(len(call["argv"]), 1)

    def test_includes_and_fragments_are_not_programs(self):
        self.write("c_kernel.glsl", GOOD)
        self.write("ir_common.glsl", "float shared_value() { return 1.0; }\n")
        self.write("c_kernel_body.glsl", "void body() {}\n")
        code, out, _ = self.run_lint()
        self.assertEqual(code, 0, out)
        self.assertIn("GLSL front end: 1/1", out)

    def test_front_end_reads_the_flattened_source(self):
        self.write("ir_common.glsl", "float shared_value() { return 1.0; }\n")
        self.write("c_kernel.glsl", '#version 460 core\n#include "ir_common.glsl"\n'
                                    "layout(local_size_x = 1) in;\nvoid main() {}\n")
        self.run_lint()
        source = self.calls()[0]["source"]
        self.assertTrue(source.startswith("#version 460 core\n"), source)
        self.assertIn("float shared_value()", source)
        self.assertNotIn("#include", source)

    def test_planted_fault_in_an_include_names_the_program(self):
        self.write("ir_common.glsl", "float shared_value() { return planted_undeclared; }\n")
        self.write("c_kernel.glsl", '#version 460 core\n#include "ir_common.glsl"\n'
                                    "layout(local_size_x = 1) in;\nvoid main() {}\n")
        code, out, _ = self.run_lint()
        self.assertEqual(code, 1)
        self.assertIn("FAIL c_kernel.glsl", out)


if __name__ == "__main__":
    unittest.main()
