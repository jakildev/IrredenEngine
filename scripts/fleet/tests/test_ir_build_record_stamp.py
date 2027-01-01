"""The time ir_build_record dates an output with is one every host's make reads as old.

The cases run the host's own make, and the last one real cmake and a C compiler,
because the reading is make's: on native Windows it takes a time before 1970 in
local time for the newest there is.
"""

import os
import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
MODULE = ROOT / "engine/tools/py/ir_build_record.py"
if not MODULE.is_file():
    print("SKIP: missing ir_build_record.py", file=sys.stderr)
    sys.exit(3)
sys.path.insert(0, str(MODULE.parent))
import ir_build_record as record  # noqa: E402

WINDOWS = os.name == "nt"
MAKE = shutil.which("mingw32-make" if WINDOWS else "make")
GENERATOR = "MinGW Makefiles" if WINDOWS else "Unix Makefiles"
CMAKE = shutil.which("cmake")
COMPILER = shutil.which("gcc" if WINDOWS else "cc")

# 1980-01-01T00:00:00Z. FAT stores no local time before that day.
_FIRST_FAT_DAY_S = 315_532_800
# Local time is at most this far behind UTC.
_FURTHEST_WEST_S = 12 * 3600
_YEAR_2000_S = 946_684_800
# Before the stamp, and before 1970 in local time west of UTC.
_UNREADABLE_NS = record._SECOND_NS


def _readable_everywhere(mtime_ns: int) -> bool:
    return mtime_ns // record._SECOND_NS - _FURTHEST_WEST_S >= _FIRST_FAT_DAY_S


def _run(argv: list[str], cwd: Path) -> subprocess.CompletedProcess[str]:
    env = {name: value for name, value in os.environ.items()
           if name not in ("MAKEFLAGS", "GNUMAKEFLAGS", "MAKELEVEL")}
    return subprocess.run(argv, cwd=cwd, env=env, capture_output=True, text=True, check=False)


class Stamp(unittest.TestCase):
    def test_it_is_past_1980_in_every_time_zone_and_older_than_any_source(self):
        self.assertTrue(_readable_everywhere(record._OLDEST_NS), record._OLDEST_NS)
        self.assertLess(record._OLDEST_NS // record._SECOND_NS, _YEAR_2000_S)


@unittest.skipUnless(MAKE, "no make on PATH")
class MakeReadsTheStamp(unittest.TestCase):
    def test_an_output_made_old_is_remade(self):
        with tempfile.TemporaryDirectory() as scratch:
            probe = Path(scratch).resolve()
            (probe / "Makefile").write_text("out: in\n\t@echo remade\n", encoding="utf-8",
                                            newline="\n")
            (probe / "in").write_text("in\n", encoding="utf-8")
            (probe / "out").write_text("out\n", encoding="utf-8")
            record._make_old(probe, [probe / "out"], set())
            ran = _run([MAKE], probe)
            self.assertIn("remade", ran.stdout, ran.stdout + ran.stderr)


@unittest.skipUnless(MAKE and CMAKE and COMPILER, "needs cmake, make and a C compiler on PATH")
class BeginMakesOldWhatMakeCannotRead(unittest.TestCase):
    def build(self, build: Path) -> None:
        ran = _run([CMAKE, "--build", str(build)], build)
        self.assertEqual(ran.returncode, 0, ran.stdout + ran.stderr)

    def test_an_output_dated_before_the_stamp_is_dated_with_it_and_relinked(self):
        with tempfile.TemporaryDirectory() as scratch:
            source = Path(scratch).resolve() / "source"
            build = Path(scratch).resolve() / "build"
            source.mkdir()
            (source / "CMakeLists.txt").write_text(
                "cmake_minimum_required(VERSION 3.20)\nproject(probe C)\n"
                "add_executable(probe probe.c)\n", encoding="utf-8")
            (source / "probe.c").write_text("int main(void) { return 0; }\n", encoding="utf-8")
            ran = _run([CMAKE, "-S", str(source), "-B", str(build), "-G", GENERATOR], source)
            self.assertEqual(ran.returncode, 0, ran.stdout + ran.stderr)
            # The first build settles the tree, so the second `begin` has no
            # other reason to make the executable old.
            record.begin(build)
            self.build(build)
            exe = build / ("probe.exe" if WINDOWS else "probe")
            self.assertTrue(exe.is_file(), sorted(path.name for path in build.iterdir()))
            os.utime(exe, ns=(_UNREADABLE_NS, _UNREADABLE_NS))

            started_ns = record.begin(build)
            self.assertTrue(_readable_everywhere(os.stat(exe).st_mtime_ns),
                            os.stat(exe).st_mtime_ns)
            self.build(build)
            self.assertGreaterEqual(os.stat(exe).st_mtime_ns // record._SECOND_NS,
                                    started_ns // record._SECOND_NS)


if __name__ == "__main__":
    unittest.main()
