"""Hermetic tests for the Linux arm of scripts/package-verify.py and its bundler.

``fixtures/linux_package`` holds the loader's reading of one real packaged
``IRShapeDebug`` (``ldd``) and the dynamic section of every ELF file in that
reading (``readelf -d``, load-edge and run-path lines only), with the bundle
directory spelled ``/bundle/IRShapeDebug``. The audit cases grade that record
and edited copies of it. The ownership cases feed the same load edges to
``cmake/linux_bundle_so.cmake`` in graph mode, so the staging rule and the
audit are held to one closure.

The loader cases compile a three-file closure, bundle it with the real script
and run the result, which is the only proof that the loader selects the staged
copies. They need Linux, gcc, objdump and patchelf, and skip elsewhere.
"""

from __future__ import annotations

import hashlib
import importlib.util
import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

SCRIPTS = Path(__file__).resolve().parents[1]
REPO_ROOT = SCRIPTS.parent
FIXTURES = Path(__file__).resolve().parent / "fixtures" / "linux_package"
BUNDLER = REPO_ROOT / "cmake" / "linux_bundle_so.cmake"
sys.path.insert(0, str(SCRIPTS))

_spec = importlib.util.spec_from_file_location("package_verify", SCRIPTS / "package-verify.py")
package_verify = importlib.util.module_from_spec(_spec)
assert _spec and _spec.loader
sys.modules["package_verify"] = package_verify
_spec.loader.exec_module(package_verify)

BUNDLE = "/bundle/IRShapeDebug"
EXE = f"{BUNDLE}/IRShapeDebug"
HOST_DIR = "/lib/x86_64-linux-gnu"
CODEC = "libx264.so.164"
AVCODEC = "libavcodec.so.60"
PROMOTION = '                    list(APPEND _owned "${_name}")\n'

CMAKE = shutil.which("cmake")
LOADER_TOOLS = ("gcc", "objdump", "patchelf", "cmake")
CAN_LOAD = sys.platform == "linux" and all(shutil.which(tool) for tool in LOADER_TOOLS)


def recorded_dynamic() -> dict[str, package_verify.ElfDynamic]:
    sections: dict[str, list[str]] = {}
    for line in (FIXTURES / "readelf.txt").read_text(encoding="utf-8").splitlines():
        if line.startswith("File: "):
            lines = sections.setdefault(line.removeprefix("File: "), [])
        else:
            lines.append(line)
    return {path: package_verify.parse_readelf_dynamic("\n".join(lines))
            for path, lines in sections.items()}


DYNAMIC = recorded_dynamic()
BY_NAME = {path.rsplit("/", 1)[-1]: dynamic for path, dynamic in DYNAMIC.items()}
LDD = (FIXTURES / "ldd.txt").read_text(encoding="utf-8")
STAGED = sorted(path.rsplit("/", 1)[-1] for path in DYNAMIC
                if path.startswith(f"{BUNDLE}/") and path != EXE)


def audit(ldd: str = LDD, staged: list[str] | None = None,
          allowed: set[str] | None = None) -> package_verify.LinuxClosure:
    return package_verify.grade_linux_closure(
        EXE, BUNDLE, STAGED if staged is None else staged, package_verify.parse_ldd(ldd),
        lambda path: BY_NAME[path.rsplit("/", 1)[-1]],
        package_verify.read_linux_allowlist() if allowed is None else allowed)


def select(ldd: str, name: str, selection: str) -> str:
    """``ldd`` with the loader's selection for ``name`` replaced."""
    lines = ldd.splitlines()
    hits = [index for index, line in enumerate(lines) if line.startswith(f"\t{name} => ")]
    assert len(hits) == 1, f"{name} is on {len(hits)} lines of the record"
    lines[hits[0]] = f"\t{name} => {selection}"
    return "\n".join(lines) + "\n"


def on_host(name: str) -> str:
    return f"{HOST_DIR}/{name} (0x00007f0000000000)"


class ParserTests(unittest.TestCase):
    def test_ldd_line_shapes(self) -> None:
        reading = package_verify.parse_ldd(
            "\tlinux-vdso.so.1 (0x00007ffd)\n"
            "\tliba.so.1 => /x/liba.so.1 (0x00007f01)\n"
            "\tlibb.so.2 => not found\n"
            "\t/lib64/ld-linux-x86-64.so.2 (0x00007f02)\n"
            "/x/app: /x/libc.so.6: version `GLIBC_2.99' not found (required by /x/app)\n")
        self.assertEqual(reading.selected, {
            "liba.so.1": "/x/liba.so.1", "libb.so.2": None,
            "ld-linux-x86-64.so.2": "/lib64/ld-linux-x86-64.so.2"})
        self.assertEqual(len(reading.errors), 1)
        self.assertIn("GLIBC_2.99", reading.errors[0])

    def test_readelf_tells_rpath_from_runpath(self) -> None:
        dynamic = package_verify.parse_readelf_dynamic(
            " 0x0000000000000001 (NEEDED)             Shared library: [libc.so.6]\n"
            " 0x000000000000000f (RPATH)              Library rpath: [/opt/x]\n"
            " 0x000000000000001d (RUNPATH)            Library runpath: [$ORIGIN]\n"
            " 0x000000000000000e (SONAME)             Library soname: [liba.so.1]\n")
        self.assertEqual(dynamic, package_verify.ElfDynamic(
            needed=["libc.so.6"], rpath="/opt/x", runpath="$ORIGIN"))


class RecordedClosureTests(unittest.TestCase):
    def test_the_recorded_package_passes(self) -> None:
        closure = audit()
        self.assertEqual(closure.failures, [])
        self.assertEqual(set(closure.roots), set(package_verify.FFMPEG_LINUX_ROOT_RES))
        self.assertIn(CODEC, closure.transitive)
        self.assertEqual(closure.in_bundle, STAGED)

    def test_a_library_outside_both_sets_fails_by_name(self) -> None:
        ldd = select(LDD, CODEC, on_host(CODEC))
        staged = [name for name in STAGED if name != CODEC]
        closure = audit(ldd, staged)
        self.assertEqual(closure.outside, [f"{CODEC} => {HOST_DIR}/{CODEC}"])
        self.assertIn("not platform runtime", closure.failures[0])

        # Listing the library as platform runtime is what clears the failure.
        listed = package_verify.read_linux_allowlist() | {CODEC}
        self.assertEqual(audit(ldd, staged, listed).failures, [])

    def test_an_unresolved_library_fails_by_name(self) -> None:
        closure = audit(select(LDD, CODEC, "not found"))
        self.assertEqual(closure.unresolved, [f"{CODEC} (needed by {AVCODEC})"])
        self.assertIn(CODEC, closure.failures[0])

    def test_a_missing_ffmpeg_library_fails_by_name(self) -> None:
        staged = [name for name in STAGED if name != AVCODEC]
        for selection in ("not found", on_host(AVCODEC)):
            with self.subTest(selection=selection):
                failures = audit(select(LDD, AVCODEC, selection), staged).failures
                self.assertIn(AVCODEC, failures[0])
                self.assertIn("FFmpeg roots not resolved from the bundle: ['avcodec']",
                              failures)

    def test_a_staged_copy_the_loader_ignores_fails(self) -> None:
        failures = audit(select(LDD, "libpulse.so.0", on_host("libpulse.so.0"))).failures
        self.assertTrue(any("not selected by the loader: ['libpulse.so.0']" in failure
                            for failure in failures), failures)

    def test_a_runpath_other_than_origin_fails(self) -> None:
        original = BY_NAME[CODEC]
        self.addCleanup(BY_NAME.__setitem__, CODEC, original)
        for runpath, rpath in ((None, None), ("$ORIGIN:/opt", None), ("$ORIGIN", "/opt")):
            BY_NAME[CODEC] = package_verify.ElfDynamic(original.needed, rpath, runpath)
            failures = audit().failures
            self.assertEqual(len(failures), 1, failures)
            self.assertIn(f"{CODEC}: RUNPATH={runpath} RPATH={rpath}", failures[0])


@unittest.skipUnless(CMAKE, "cmake is not installed")
class OwnershipTests(unittest.TestCase):
    """The bundler's ownership rule over the recorded load edges."""

    def ownership(self, script: Path = BUNDLER) -> package_verify.Walk:
        with tempfile.TemporaryDirectory() as tmp:
            graph = Path(tmp) / "graph.txt"
            graph.write_text("".join(" ".join([name, *dynamic.needed]) + "\n"
                                     for name, dynamic in sorted(BY_NAME.items())
                                     if name != "IRShapeDebug"))
            proc = subprocess.run(
                [CMAKE, f"-DGRAPH={graph}", f"-DALLOWLIST={package_verify.LINUX_ALLOWLIST}",
                 "-P", str(script)], capture_output=True, text=True)
        self.assertEqual(proc.returncode, 0, proc.stderr)
        return package_verify.parse_walk_output(proc.stdout)

    def audit_staging(self, owned: list[str]) -> package_verify.LinuxClosure:
        """The recorded reading, as it would be had the bundler staged ``owned``."""
        ldd = LDD
        for name in STAGED:
            if name not in owned:
                ldd = select(ldd, name, on_host(name))
        return audit(ldd, owned)

    def test_a_listed_library_is_bundled_with_what_it_needs(self) -> None:
        self.assertIn("libpulsecommon-16.1.so", BY_NAME["libpulse.so.0"].needed)
        walk = self.ownership()
        self.assertIn("libpulse.so.0", walk.promoted)
        self.assertEqual(walk.owned, STAGED)
        closure = self.audit_staging(walk.owned)
        self.assertEqual(closure.failures, [])
        self.assertLessEqual({"libpulse.so.0", "libpulsecommon-16.1.so"},
                             set(closure.in_bundle))

    def test_without_promotion_the_audit_rejects_the_staging(self) -> None:
        source = BUNDLER.read_text(encoding="utf-8")
        self.assertEqual(source.count(PROMOTION), 1)
        with tempfile.TemporaryDirectory() as tmp:
            mutant = Path(tmp) / BUNDLER.name
            mutant.write_text(source.replace(PROMOTION, ""), encoding="utf-8")
            owned = self.ownership(mutant).owned
        self.assertNotIn("libpulse.so.0", owned)
        failures = self.audit_staging(owned).failures
        self.assertTrue(any("libpulse.so.0 -> libpulsecommon-16.1.so" in failure
                            for failure in failures), failures)


class NoticeTests(unittest.TestCase):
    NOTICE = "licenses/libx264-164/copyright"
    ROW = f"{CODEC}\t/usr/lib/{CODEC}\tlibx264-164\t{NOTICE}\tx264\t2:0.164.3108-1\n"

    def setUp(self) -> None:
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.bundle = Path(tmp.name)
        self.texts = self.bundle / "licenses" / "common-licenses"
        self.texts.mkdir(parents=True)
        (self.texts / "GPL-2").write_text("the full text")
        (self.bundle / self.NOTICE).parent.mkdir()
        (self.bundle / self.NOTICE).write_text(
            "On Debian systems, the complete text of the GNU General Public License\n"
            "version 2 can be found in `/usr/share/common-licenses/GPL-2'.\n")
        (self.bundle / "LICENSE").write_text("MIT")
        self.write_manifest(self.ROW)

    def write_manifest(self, row: str) -> None:
        (self.bundle / "licenses" / "manifest.tsv").write_text("header\n" + row)

    def failures(self, *staged: str) -> list[str]:
        return package_verify.linux_notice_failures(self.bundle, list(staged))[2]

    def test_a_complete_bundle_passes(self) -> None:
        self.assertEqual(package_verify.linux_notice_failures(self.bundle, [CODEC]),
                         (1, 1, []))

    def test_every_library_needs_a_manifest_row_and_its_file(self) -> None:
        self.assertIn(AVCODEC, self.failures(CODEC, AVCODEC)[0])
        (self.bundle / self.NOTICE).unlink()
        self.assertIn(CODEC, self.failures(CODEC)[0])

    def test_every_library_needs_a_source_version(self) -> None:
        self.write_manifest(self.ROW.replace("2:0.164.3108-1", ""))
        self.assertIn(CODEC, self.failures(CODEC)[0])

    def test_a_referenced_license_text_must_be_in_the_bundle(self) -> None:
        (self.texts / "GPL-2").unlink()
        self.assertEqual(self.failures(CODEC), [
            "license texts the notices refer to are not in the bundle: ['GPL-2']"])

    def test_reference_spellings_found_in_ubuntu_notices(self) -> None:
        root = "/usr/share/common-licenses/"
        for text, names in (
                (f"`{root}LGPL-2.1'.", {"LGPL-2.1"}), (f"{root}GPL-3.", {"GPL-3"}),
                (f"\u2018{root}GPL-2\u2019.", {"GPL-2"}), (f"({root}GPL-3)", {"GPL-3"}),
                (f"`{root}{{MPL-1.1,GPL-2,LGPL-2.1}}'.", {"MPL-1.1", "GPL-2", "LGPL-2.1"}),
                (f"{root}GPL {root}Apache-2.0\".", {"GPL", "Apache-2.0"})):
            with self.subTest(text=text):
                self.assertEqual(package_verify.common_license_references(text), names)


@unittest.skipUnless(CAN_LOAD, f"needs Linux with {', '.join(LOADER_TOOLS)}")
class LoaderTests(unittest.TestCase):
    """app -> libparent.so.1 (allowlisted) -> libchild.so.1 (not)."""

    def setUp(self) -> None:
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name).resolve()
        self.host = self.root / "host"
        self.dest = self.root / "stage"
        self.docs = self.root / "doc"
        self.texts = self.root / "common-licenses"
        for directory in (self.host, self.dest, self.docs / "pkg", self.texts):
            directory.mkdir(parents=True)
        (self.texts / "GPL-3").write_text("the full text")
        (self.texts / "GPL").symlink_to("GPL-3")
        (self.docs / "pkg" / "copyright").write_text("see /usr/share/common-licenses/GPL.")
        self.dpkg = self.root / "dpkg-query"
        self.dpkg.write_text('#!/bin/sh\nif [ "$1" = -S ]; then echo "pkg:amd64: $2"\n'
                             "else printf 'src\\t1.0-1\\n'; fi\n")
        self.dpkg.chmod(0o755)
        self.allowlist = self.root / "allowlist.txt"
        self.allowlist.write_text(
            package_verify.LINUX_ALLOWLIST.read_text(encoding="utf-8") + "libparent.so.1\n")

        self.compile("child", "int child(void) { return 42; }")
        self.compile("parent", "int child(void); int parent(void) { return child(); }",
                     str(self.host / "libchild.so.1"))
        source = self.root / "app.c"
        source.write_text("int parent(void); int main(void) { return parent(); }")
        self.exe = self.dest / "app"
        self.run_checked("gcc", str(source), str(self.host / "libparent.so.1"),
                         f"-Wl,-rpath,{self.host}", "-o", str(self.exe))

    def run_checked(self, *cmd: str) -> None:
        proc = subprocess.run(cmd, capture_output=True, text=True)
        self.assertEqual(proc.returncode, 0, proc.stderr)

    def compile(self, name: str, body: str, *libraries: str) -> None:
        source = self.root / f"{name}.c"
        source.write_text(body)
        self.run_checked("gcc", "-shared", "-fPIC", str(source), *libraries,
                         f"-Wl,-soname,lib{name}.so.1,-rpath,{self.host}",
                         "-o", str(self.host / f"lib{name}.so.1"))

    def bundle(self) -> subprocess.CompletedProcess[str]:
        return subprocess.run(
            ["cmake", f"-DEXE={self.exe}", f"-DDEST={self.dest}",
             f"-DOBJDUMP={shutil.which('objdump')}", f"-DLICENSE_FILE={REPO_ROOT / 'LICENSE'}",
             f"-DALLOWLIST={self.allowlist}", f"-DDPKG_QUERY={self.dpkg}",
             f"-DDOC_ROOT={self.docs}", f"-DCOMMON_LICENSES={self.texts}",
             "-P", str(BUNDLER)], capture_output=True, text=True)

    def test_the_loader_selects_the_staged_parent_and_child(self) -> None:
        sources = sorted(self.host.iterdir())
        before = [hashlib.sha256(path.read_bytes()).digest() for path in sources]
        proc = self.bundle()
        self.assertEqual(proc.returncode, 0, proc.stderr)
        self.assertEqual(package_verify.parse_walk_output(proc.stdout).promoted,
                         ["libparent.so.1"])
        self.assertEqual(
            before, [hashlib.sha256(path.read_bytes()).digest() for path in sources])

        ldd = package_verify.parse_ldd(subprocess.run(
            ["ldd", str(self.exe)], capture_output=True, text=True, check=True).stdout)
        for name in ("libparent.so.1", "libchild.so.1"):
            self.assertEqual(ldd.selected[name], str(self.dest / name))
        shutil.rmtree(self.host)
        self.assertEqual(subprocess.run([str(self.exe)]).returncode, 42)

    def test_the_staged_notices_satisfy_the_audit(self) -> None:
        proc = self.bundle()
        self.assertEqual(proc.returncode, 0, proc.stderr)
        self.assertEqual(
            package_verify.linux_notice_failures(
                self.dest, ["libparent.so.1", "libchild.so.1"]), (1, 1, []))
        self.assertIn("\tsrc\t1.0-1\n", (self.dest / "licenses" / "manifest.tsv").read_text())
        self.assertFalse((self.dest / "licenses" / "common-licenses" / "GPL").is_symlink())

    def test_absent_license_texts_are_fatal(self) -> None:
        shutil.rmtree(self.texts)
        proc = self.bundle()
        self.assertNotEqual(proc.returncode, 0)
        self.assertIn("no license texts in", proc.stderr)

    def test_an_unresolved_dependency_is_fatal(self) -> None:
        (self.host / "libchild.so.1").unlink()
        proc = self.bundle()
        self.assertNotEqual(proc.returncode, 0)
        self.assertIn("unresolved dependencies: libchild.so.1", proc.stderr)

    def test_a_missing_notice_is_fatal(self) -> None:
        (self.docs / "pkg" / "copyright").unlink()
        proc = self.bundle()
        self.assertNotEqual(proc.returncode, 0)
        self.assertIn("pkg owns", proc.stderr)


if __name__ == "__main__":
    unittest.main()
