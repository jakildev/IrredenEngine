"""Hermetic wrapper tests for metal-shader-compile.py."""

import importlib.machinery
import importlib.util
import io
import subprocess
import sys
import unittest
from contextlib import redirect_stderr, redirect_stdout
from pathlib import Path
from unittest.mock import patch

SCRIPTS = Path(__file__).resolve().parent.parent


def load_subject():
    loader = importlib.machinery.SourceFileLoader(
        "metal_shader_compile", str(SCRIPTS / "metal-shader-compile.py")
    )
    spec = importlib.util.spec_from_loader(loader.name, loader)
    module = importlib.util.module_from_spec(spec)
    sys.modules[loader.name] = module
    loader.exec_module(module)
    return module


SUBJECT = load_subject()


class MetalShaderCompileWrapperTest(unittest.TestCase):
    def run_case(self, stdout: str, stderr: str, returncode: int, argv=None):
        completed = subprocess.CompletedProcess([], returncode, stdout, stderr)
        captured_out = io.StringIO()
        captured_err = io.StringIO()
        with patch.object(SUBJECT.subprocess, "run", return_value=completed) as run:
            with redirect_stdout(captured_out), redirect_stderr(captured_err):
                actual = SUBJECT.main(argv or [])
        return actual, captured_out.getvalue(), captured_err.getvalue(), run

    def test_all_programs_pass(self):
        output = "OK c_a.metal\nOK f_b.metal\nMetal shader compile: 2/2\n"
        actual, stdout, stderr, _ = self.run_case(output, "", 0)
        self.assertEqual(actual, 0)
        self.assertEqual(stdout, output)
        self.assertEqual(stderr, "")

    def test_compile_failure_is_preserved(self):
        output = "OK c_a.metal\nFAIL f_b.metal: missing include\nMetal shader compile: 1/2\n"
        actual, stdout, _, _ = self.run_case(output, "", 1)
        self.assertEqual(actual, 1)
        self.assertEqual(stdout, output)

    def test_zero_program_failure_is_preserved(self):
        message = "Metal shader compile: no top-level programs found in empty\n"
        actual, _, stderr, _ = self.run_case("", message, 1)
        self.assertEqual(actual, 1)
        self.assertEqual(stderr, message)

    def test_no_device_failure_is_preserved(self):
        message = "Metal shader compile: no Metal device\n"
        actual, _, stderr, _ = self.run_case("", message, 1)
        self.assertEqual(actual, 1)
        self.assertEqual(stderr, message)

    def test_shader_directory_is_forwarded(self):
        _, _, _, run = self.run_case("", "", 0, ["--shader-dir", "/tmp/shaders"])
        self.assertEqual(
            run.call_args.args[0],
            [
                "fleet-run",
                "--timeout",
                "300",
                "IRMetalShaderCompile",
                "--shader-dir",
                "/tmp/shaders",
            ],
        )

    def test_run_validator_returns_launcher_status(self):
        completed = subprocess.CompletedProcess([], 7, "", "")
        with patch.object(SUBJECT.subprocess, "run", return_value=completed):
            self.assertEqual(SUBJECT.run_validator(None), 7)


if __name__ == "__main__":
    unittest.main()
