"""Exercise the real foreground and supervised build paths in a private checkout."""

import os
import shutil
import subprocess
import sys
import unittest
from pathlib import Path

from test_fleet_jobs import JobsCase, wait_for

ROOT = Path(__file__).resolve().parents[3]
if not (ROOT / "engine/tools/bin/ir-build").is_file():
    print("SKIP: missing ir-build", file=sys.stderr)
    sys.exit(3)

CMAKE = r"""#!/usr/bin/env bash
set -eu
barrier() {
    touch "$FLAGS/$1"
    for ((i=0; i<400; i++)); do
        if [[ -e "$FLAGS/go-$1" ]]; then return; fi
        sleep .05
    done
    exit 98
}
case "$*" in
    "--preset "*)
        mkdir -p "$IRREDEN_BUILD_DIR"
        if [[ "$NAME" == first ]]; then barrier configure; fi
        touch "$IRREDEN_BUILD_DIR/CMakeCache.txt" ;;
    "--build $IRREDEN_BUILD_DIR --target cmake_check_build_system")
        touch "$FLAGS/check"
        if [[ "$NAME" == first ]]; then echo "Build files have been written to: fixture"; fi ;;
    "--build $IRREDEN_BUILD_DIR -j1 --target $NAME")
        touch "$FLAGS/$NAME"
        case "$NAME" in
            first)
                if [[ ! -e "$FLAGS/check" ]]; then
                    cp "$FLAGS/short.a" "$IRREDEN_BUILD_DIR/libfixture.a"
                    exit 2
                fi
                barrier retry ;;
            fail) exit 7 ;;
            child) barrier alive; exit 7 ;;
        esac ;;
    *) echo "unexpected cmake args: $*" >&2; exit 99 ;;
esac
"""


@unittest.skipIf(os.name == "nt", "POSIX cmake stand-in and launcher signals")
class BuildTree(JobsCase):
    def setUp(self):
        super().setUp()
        (self.repo / "CMakePresets.json").touch()
        self.tree = self.root / "tree"
        self.tree.mkdir()
        self.alias = self.root / "alias"
        self.alias.symlink_to(self.tree)
        self.shim = self.repo / "scripts/fleet/fleet-build"
        shutil.copy2(ROOT / "scripts/fleet/fleet-build", self.shim)
        tools = ROOT / "engine/tools"
        local = self.repo / "engine/tools"
        shutil.copytree(tools / "lib", local / "lib", ignore=shutil.ignore_patterns("__pycache__"))
        (local / "py").mkdir()
        for path in ("bin/ir-build", "bin/ir-acquire", "concurrency.toml", "py/ir_build_record.py"):
            shutil.copy2(tools / path, local / path)
        cmake = self.root / "cmake"
        cmake.write_text(CMAKE)
        cmake.chmod(0o755)
        self.extra_env.update(PATH=f"{self.root}:{os.environ['PATH']}", FLAGS=str(self.root),
                              IR_LOCK_ROOT=str(self.root / "locks"), IR_CPU_BUDGET="8",
                              FLEET_ENGINE_ROOT=str(self.main))
        subprocess.run(["cc", "-x", "c", "-c", "-", "-o", "a.o"], cwd=self.root,
                       input=b"int a(void) { return 1; }", check=True)
        subprocess.run(["ar", "qc", "short.a", "a.o"], cwd=self.root, check=True)
        self.archive = self.tree / "libfixture.a"
        self.metadata = self.tree / "CMakeFiles/fixture.dir/cmake_clean_target.cmake"
        self.metadata.parent.mkdir(parents=True)
        self.metadata.write_text('file(REMOVE_RECURSE\n  "libfixture.a"\n)\n')
        self.processes = []

    def tearDown(self):
        for flag in ("configure", "retry", "alive"):
            (self.root / f"go-{flag}").touch()
        for proc in self.processes:
            if proc.poll() is None:
                proc.kill()
            proc.wait(timeout=5)
        super().tearDown()

    def launch(self, name, tree=None, detach=False):
        env = self.env(self.pane_a)
        env.update(NAME=name, IRREDEN_BUILD_DIR=str(tree or self.tree))
        if tree == self.alias:
            env["IR_LOCK_ROOT"] = str(self.root / "other-locks")
        args = [self.shim, *(["--detach"] if detach else []), "-j1", "--target", name]
        if detach:
            result = subprocess.run(args, cwd=self.repo, env=env, capture_output=True,
                                    text=True, timeout=15)
            self.assertEqual(result.returncode, 0, result.stderr)
            return result.stdout.split()[1]
        proc = subprocess.Popen(args, cwd=self.repo, env=env)
        self.processes.append(proc)
        return proc

    def entered(self, name):
        self.assertTrue(wait_for((self.root / name).exists), name)

    def test_exclusion_through_configure_and_retry(self):
        first = self.launch("first", detach=True)
        self.entered("configure")
        second = self.launch("second", detach=True)
        alias = self.launch("alias-writer", self.alias)
        other = self.launch("other", self.root / "other-tree")
        self.assertEqual(other.wait(timeout=10), 0)
        self.entered("other")
        for phase in ("configure", "retry"):
            self.entered(phase)
            for name in ("second", "alias-writer"):
                self.assertFalse(wait_for((self.root / name).exists, .3), (phase, name))
            self.assertFalse(self.archive.exists())
            (self.root / f"go-{phase}").touch()
        for job in (first, second):
            result = self.jobs(["wait", job])
            self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(alias.wait(timeout=10), 0)
        self.entered("second")
        self.entered("alias-writer")

    def test_surviving_writer(self):
        launcher = self.launch("child")
        self.entered("alive")
        launcher.kill()
        launcher.wait(timeout=5)
        contender = self.launch("next")
        self.assertFalse(wait_for((self.root / "next").exists, 1))
        (self.root / "go-alive").touch()
        self.assertEqual(contender.wait(timeout=10), 0)
        self.entered("next")

    def test_interrupted_archive_recovery(self):
        lua = self.tree / "sub/CMakeFiles/luajit_build.dir/cmake_clean.cmake"
        lua.parent.mkdir(parents=True)
        lua.write_text('file(REMOVE_RECURSE\n "../libluajit.a"\n "CMakeFiles/luajit_build"\n)\n')
        custom = self.tree / "libluajit.a"
        unrelated = self.tree / "input.a"
        launcher = self.launch("child")
        self.entered("alive")
        for path in (self.archive, custom, unrelated):
            shutil.copy2(self.root / "short.a", path)
        launcher.kill()
        launcher.wait(timeout=5)
        (self.root / "go-alive").touch()
        self.assertEqual(self.launch("recover").wait(timeout=10), 0)
        self.assertFalse(self.archive.exists())
        self.assertFalse(custom.exists())
        self.assertTrue(unrelated.exists())
        shutil.copy2(unrelated, self.archive)
        self.assertEqual(self.launch("clean").wait(timeout=10), 0)
        self.assertTrue(self.archive.exists())

    def test_recovery_with_external_luajit(self):
        external = self.root / "src/libluajit.a"
        external.parent.mkdir()
        shutil.copy2(self.root / "short.a", external)
        lua = self.tree / "sub/CMakeFiles/luajit_build.dir/cmake_clean.cmake"
        lua.parent.mkdir(parents=True)
        lua.write_text(f'file(REMOVE_RECURSE\n "{external}"\n "CMakeFiles/luajit_build"\n)\n')
        self.assertEqual(self.launch("fail").wait(timeout=10), 7)
        shutil.copy2(external, self.archive)
        self.assertEqual(self.launch("recover").wait(timeout=10), 0)
        self.entered("recover")
        self.assertEqual(external.read_bytes(), (self.root / "short.a").read_bytes())
        self.assertFalse(self.archive.exists())
        self.assertFalse((self.tree / ".ir-build.in-progress").exists())

    def test_reject_escape(self):
        self.assertEqual(self.launch("fail").wait(timeout=10), 7)
        self.metadata.write_text('file(REMOVE_RECURSE "../short.a")')
        self.assertNotEqual(self.launch("unsafe").wait(timeout=10), 0)
        self.assertFalse((self.root / "unsafe").exists())
        (self.tree / "outside").symlink_to(self.root)
        self.metadata.write_text('file(REMOVE_RECURSE "outside/short.a")')
        self.assertNotEqual(self.launch("escape").wait(timeout=10), 0)
        self.assertFalse((self.root / "escape").exists())
        self.assertTrue((self.root / "short.a").exists())

    def test_failed_job(self):
        job = self.launch("fail", detach=True)
        result = self.jobs(["wait", job])
        self.assertEqual(result.returncode, 7, result.stderr)
        self.entered("check")
        final = self.status(job)
        self.assertEqual((final["status"], final["exit_code"]), ("failed", 7))


if __name__ == "__main__":
    unittest.main()
