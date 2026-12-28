"""Build-tree discovery and CMake report fixtures, plus a native loader graph."""

from __future__ import annotations

import io
import subprocess
import sys
import tempfile
import unittest
from contextlib import redirect_stdout
from pathlib import Path
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from check_macos_dylibs import scan  # noqa: E402


class BuildTree(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.build = Path(temp.name).resolve()
        self.root = self.build / "creations"
        self.root.mkdir()

    def fixture(self, name, kind="Mach-O 64-bit executable arm64"):
        path = self.root / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(kind)
        path.chmod(0o755)
        return path

    def run_scan(self, expected):
        output = io.StringIO()
        with redirect_stdout(output):
            result = scan(self.build)
        self.assertEqual(result, expected, output.getvalue())
        return output.getvalue()

    def reports(self, reports, expected):
        def tool(argv, **kwargs):
            if argv[0] == "file":
                return subprocess.CompletedProcess(argv, 0, Path(argv[-1]).read_text(), "")
            self.assertIn("-DREPORT_ONLY=ON", argv)
            self.assertTrue(argv[-1].endswith("macos_bundle_dylibs.cmake"))
            path = Path(argv[1].removeprefix("-DEXE="))
            status, output = reports[path]
            return subprocess.CompletedProcess(argv, status, output, "")

        with patch("subprocess.run", side_effect=tool):
            return self.run_scan(expected)

    def test_discovery(self):
        demo = self.fixture("demos/a/IRDemo")
        editor = self.fixture("editors/b/Debug/IREditor")
        launcher = self.fixture("launcher/IRLauncher")
        self.fixture("demos/a/assets/tool")
        self.fixture("CMakeFiles/compiler")
        self.fixture("demos/a/libfoo.dylib", "Mach-O 64-bit dynamically linked shared library")
        self.fixture("launcher/helper", "POSIX shell script executable")
        output = self.reports({p: (0, "-- R /opt/lib.dylib") for p in (demo, editor, launcher)}, 0)
        self.assertIn("checked=3 failed=0", output)

    def test_mixed_tree(self):
        demo = self.fixture("demos/a/IRDemo")
        editor = self.fixture("editors/b/IRDemo")
        output = self.reports(
            {
                demo: (1, "-- U @rpath/libdirect.dylib"),
                editor: (
                    1,
                    "-- R /lib/root.dylib\n-- U @loader_path/libleaf.dylib",
                ),
                self.fixture("launcher/IRLauncher"): (0, ""),
                self.fixture("demos/c/IRConflict"): (1, "-- C libx.dylib|/a;/b"),
                self.fixture("demos/d/IRTool"): (1, "otool failed"),
            },
            1,
        )
        self.assertIn("checked=5 failed=4", output)
        for path, reason in (
            (str(demo), "@rpath/libdirect.dylib"),
            (str(editor), "@loader_path/libleaf.dylib"),
            ("IRConflict", "libx.dylib"),
            ("IRTool", "otool failed"),
        ):
            self.assertTrue(
                any(path in line and reason in line for line in output.splitlines()), output
            )

    def test_empty(self):
        self.assertIn("checked=0", self.run_scan(1))

    def test_missing_tool(self):
        self.fixture("launcher/IRLauncher")
        with patch("subprocess.run", side_effect=FileNotFoundError("missing file tool")):
            self.assertIn("missing file tool", self.run_scan(1))

    @unittest.skipUnless(sys.platform == "darwin", "requires Mach-O tools")
    def test_native_transitive_and_direct(self):
        def compile_c(name, source, *args):
            subprocess.run(
                ["cc", "-x", "c", "-", "-o", name, *args],
                cwd=self.root,
                input=source,
                text=True,
                check=True,
            )

        compile_c(
            "libleaf.dylib",
            "int leaf(void){return 0;}",
            "-dynamiclib",
            "-install_name",
            "@loader_path/libleaf.dylib",
        )
        compile_c(
            "libroot.dylib",
            "int leaf(void); int root(void){return leaf();}",
            "-dynamiclib",
            "-install_name",
            "@rpath/libroot.dylib",
            "-L.",
            "-lleaf",
        )
        compile_c(
            "IRDemo",
            "int root(void); int main(void){return root();}",
            "-Wl,-rpath,@executable_path",
            "-L.",
            "-lroot",
        )
        self.assertIn("checked=1 failed=0", self.run_scan(0))
        (self.root / "libleaf.dylib").unlink()
        self.assertIn("@loader_path/libleaf.dylib", self.run_scan(1))
        (self.root / "libroot.dylib").unlink()
        self.assertIn("@rpath/libroot.dylib", self.run_scan(1))


if __name__ == "__main__":
    unittest.main()
