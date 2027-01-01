"""Drive scripts/perf/build_time.py with a stub build and a stub hold.

The stub cmake keeps real object files and compares real timestamps, so the
object counts come from the tool's own measurement. The stub ir-acquire takes
its verdicts from a queue file, one per hold asked for.
"""
import contextlib
import io
import json
import os
import shutil
import stat
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

REPO_ROOT = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(REPO_ROOT / "scripts/perf"))
import build_time  # noqa: E402

STUB_CMAKE = """#!{python}
import os
import sys
from pathlib import Path
args = sys.argv[1:]
if args == ["--version"]:
    print("cmake version 0-stub")
    sys.exit(0)
if "--preset" in args:
    build = Path(args[args.index("-B") + 1])
    build.mkdir(parents=True, exist_ok=True)
    settings = "CMAKE_GENERATOR:INTERNAL=Stub\\nCMAKE_CXX_COMPILER:FILEPATH={python}\\n"
    if "-Dcached" in args:
        settings += "IRREDEN_CCACHE:FILEPATH=/tools/ccache\\n"
    (build / "CMakeCache.txt").write_text(settings)
    sys.exit(0)
build = Path(args[args.index("--build") + 1])
if (build.parent / "broken").exists():
    print("stub compile error")
    sys.exit(2)
header = build.parent / "{header}"
for source in (build.parent / "{leaf}", build.parent / "test/other_test.cpp"):
    built = build / (source.name + ".o")
    newest = max(source.stat().st_mtime_ns, header.stat().st_mtime_ns)
    if not built.exists() or built.stat().st_mtime_ns < newest:
        built.write_text("object")
        if "IRREDEN_CCACHE:" in (build / "CMakeCache.txt").read_text():
            with open(os.environ["CCACHE_STATSLOG"], "a") as log:
                log.write("# " + source.name + "\\ncache_miss\\ndirect_cache_miss\\n")
(build / "IrredenEngineTest").write_text("executable")
"""

STUB_ACQUIRE = """#!{python}
import json, os, subprocess, sys
from pathlib import Path
args = sys.argv[1:]
if args[0] == "--quiet-status":
    print(json.dumps({{"state": "off", "budget_seconds": 1800, "budget_left_seconds": 1800}}))
    sys.exit(1)
if args[0] == "--info":
    print("cpu budget: 4 (0 in use, 4 free)")
    sys.exit(0)
command = args[args.index("--") + 1:]
if "benchmark" not in args:
    sys.exit(subprocess.run(command).returncode)
queue = Path({queue!r})
verdicts = queue.read_text().split()
verdict = verdicts.pop(0) if verdicts else "GUARDED"
queue.write_text(" ".join(verdicts))
report = Path(args[args.index("--quiet-report") + 1])
if verdict == "REFUSED":
    report.write_text("REFUSED\\n- budget\\n")
    sys.exit(75)
status = subprocess.run(command).returncode
report.write_text(verdict + ("\\nsome-lease busy 1.50 0-4\\n" if verdict == "BREACH" else "\\n"))
sys.exit(76 if verdict == "BREACH" and not status else status)
"""


class FakeTree(build_time.ScratchTree):
    """The scratch tree with three files in place of a git worktree."""

    def __enter__(self):
        for name, text in (
            (build_time.LEAF_SOURCE, "int leaf;\n"),
            ("test/other_test.cpp", "int other;\n"),
            (build_time.WIDE_HEADER, "#ifndef H\n#define H\nint wide();\n#endif /* H */\n"),
        ):
            path = self.source / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(text)
        return self

    def __exit__(self, *_):
        shutil.rmtree(self.home)


class BuildTimeCase(unittest.TestCase):
    def setUp(self):
        holder = tempfile.TemporaryDirectory()
        self.addCleanup(holder.cleanup)
        self.root = Path(holder.name).resolve()
        self.output = self.root / "records"
        self.queue = self.root / "verdicts"
        self.queue.write_text("")
        tools = self.root / "bin"
        tools.mkdir()
        acquire = self.install(tools / "ir-acquire", STUB_ACQUIRE.format(
            python=sys.executable, queue=str(self.queue)))
        self.install(tools / "cmake", STUB_CMAKE.format(
            python=sys.executable, header=build_time.WIDE_HEADER, leaf=build_time.LEAF_SOURCE))
        environment = {"IR_ACQUIRE": str(acquire),
                       "PATH": f"{tools}{os.pathsep}{os.environ['PATH']}"}
        bounds = {**build_time.OBJECT_BOUNDS, "header": (2, None)}
        for patcher in (
            mock.patch.dict(os.environ, environment),
            mock.patch.object(build_time, "ScratchTree", FakeTree),
            mock.patch.object(build_time, "host_slug", lambda: "stub-host"),
            mock.patch.object(build_time, "OBJECT_BOUNDS", bounds),
            mock.patch.object(build_time.signal, "signal"),
        ):
            patcher.start()
            self.addCleanup(patcher.stop)

    def install(self, path: Path, text: str) -> Path:
        path.write_text(text)
        path.chmod(path.stat().st_mode | stat.S_IXUSR)
        return path

    def run_tool(self, *arguments: str, guard: bool = True) -> tuple:
        argv = ["--label", "sample", "--output", str(self.output), "--jobs", "3",
                "--poll", "0", "--retry-after", "0", *arguments]
        if guard:
            argv.append("--quiet-guard")
        text = io.StringIO()
        with contextlib.redirect_stdout(text), contextlib.redirect_stderr(text):
            status = build_time.main(argv)
        return status, text.getvalue()

    def manifest(self) -> dict:
        path = self.output / "stub-host/sample/manifest.json"
        return json.loads(path.read_text()) if path.is_file() else {"runs": [], "set_aside": []}

    def evidence(self) -> subprocess.CompletedProcess:
        return subprocess.run(
            [sys.executable, str(REPO_ROOT / "scripts/perf/capture_evidence.py"), "records"],
            cwd=self.root, capture_output=True, text=True)


class Rounds(BuildTimeCase):
    def test_a_round_times_every_scenario_and_counts_as_evidence(self):
        status, text = self.run_tool()
        self.assertEqual(status, 0, text)
        runs = self.manifest()["runs"]
        self.assertEqual([run["scenario"] for run in runs], list(build_time.SCENARIOS))
        self.assertEqual([run["objects_rebuilt"] for run in runs], [0, 2, 0, 0, 1, 2])
        for run in runs:
            self.assertEqual(run["quiet"], "guarded")
            for field in ("host", "compiler", "commit", "preset", "jobs", "wall_seconds",
                          "cpu_seconds", "peak_process_rss_bytes", "compiler_launcher"):
                self.assertTrue(run[field], field)
        graded = self.evidence()
        self.assertEqual(graded.returncode, 0, graded.stdout + graded.stderr)
        self.assertEqual(graded.stdout.count("accepted (guarded)"), 6)

    def test_a_scenario_alone_gets_an_untimed_build_first(self):
        status, text = self.run_tool("--scenario", "leaf")
        self.assertEqual(status, 0, text)
        self.assertIn("preparing the tree, untimed: full", text)
        self.assertEqual([(run["scenario"], run["objects_rebuilt"])
                          for run in self.manifest()["runs"]], [("leaf", 1)])

    def test_only_the_timed_compile_counts_in_a_shared_cache(self):
        shared = self.root / "host.log"
        with mock.patch.dict(os.environ, {"CCACHE_STATSLOG": str(shared)}):
            status, text = self.run_tool("--cmake-arg=-Dcached", "--scenario", "leaf",
                                         "--scenario", "header")
        self.assertEqual(status, 0, text)
        self.assertEqual(shared.read_text().splitlines().count("cache_miss"), 2)
        leaf, header = self.manifest()["runs"]
        self.assertEqual(leaf["compiler_launcher"], "ccache")
        self.assertEqual(leaf["ccache"]["cache_miss"], 1)
        self.assertEqual(header["ccache"]["cache_miss"], 2)
        self.assertEqual(header["ccache"]["direct_cache_hit"], 0)

    def test_launcher_without_the_project_cache(self):
        with FakeTree(mock.Mock(preset="test", cmake_arg=[]), "test") as tree:
            tree.build_dir.mkdir()
            cache = tree.build_dir / "CMakeCache.txt"
            cache.write_text("IRREDEN_CCACHE:FILEPATH=IRREDEN_CCACHE-NOTFOUND\n")
            self.assertEqual(tree.facts()["compiler_launcher"], "none")
            cache.write_text("CMAKE_CXX_COMPILER_LAUNCHER:STRING=/tools/ccache;max_size=1G\n")
            self.assertEqual(tree.facts()["compiler_launcher"], "ccache")

    def test_a_later_call_adds_a_round(self):
        self.run_tool("--scenario", "noop")
        self.run_tool("--scenario", "noop")
        self.assertEqual([run["round"] for run in self.manifest()["runs"]], [1, 2])

    def test_a_failed_build_is_not_recorded(self):
        enter = FakeTree.__enter__

        def broken(tree):
            enter(tree)
            (tree.source / "broken").write_text("")
            return tree

        with mock.patch.object(FakeTree, "__enter__", broken):
            status, text = self.run_tool("--scenario", "full")
        self.assertEqual(status, 1)
        self.assertIn("stub compile error", text)
        self.assertEqual(self.manifest()["runs"], [])

    def test_a_run_that_rebuilt_the_wrong_number_is_not_recorded(self):
        with mock.patch.dict(build_time.OBJECT_BOUNDS, {"header": (395, None)}):
            status, text = self.run_tool("--scenario", "header")
        self.assertEqual(status, 1)
        self.assertIn("header rebuilt 2 objects, expected at least 395", text)
        self.assertEqual(self.manifest()["runs"], [])


class Guard(BuildTimeCase):
    def test_an_unguarded_hold_is_refused_as_evidence(self):
        self.queue.write_text("UNGUARDED")
        status, text = self.run_tool("--scenario", "configure")
        self.assertEqual(status, 1)
        self.assertIn("reads UNGUARDED; not recorded", text)
        self.assertEqual(self.manifest()["runs"], [])

    def test_a_refused_hold_is_a_wait(self):
        self.queue.write_text("REFUSED GUARDED")
        status, text = self.run_tool("--scenario", "configure")
        self.assertEqual(status, 0, text)
        self.assertIn("WAIT: configure was refused (REFUSED, - budget)", text)
        self.assertEqual(len(self.manifest()["runs"]), 1)

    def test_the_wait_limit_exits_75(self):
        self.queue.write_text("REFUSED")
        status, text = self.run_tool("--scenario", "configure", "--wait-limit", "0")
        self.assertEqual(status, 75, text)
        self.assertIn("wait limit passed", text)
        self.assertEqual(self.manifest()["runs"], [])

    def test_a_breached_run_is_set_aside_and_timed_again(self):
        self.queue.write_text("BREACH GUARDED")
        status, text = self.run_tool("--scenario", "full")
        self.assertEqual(status, 0, text)
        record = self.manifest()
        self.assertEqual([run["quiet"] for run in record["set_aside"]], ["breach"])
        self.assertEqual([run["objects_rebuilt"] for run in record["runs"]], [2])
        self.assertEqual(self.evidence().returncode, 0)

    def test_every_attempt_breached_exits_76(self):
        self.queue.write_text("BREACH BREACH")
        status, text = self.run_tool("--scenario", "noop", "--attempts", "2")
        self.assertEqual(status, 76, text)
        self.assertEqual(self.manifest()["runs"], [])

    def test_an_unguarded_call_is_marked_diagnostic(self):
        status, text = self.run_tool("--scenario", "configure", guard=False)
        self.assertEqual(status, 0, text)
        self.assertIn("diagnostic", self.evidence().stdout)
        status, text = self.run_tool("--scenario", "configure")
        self.assertEqual(status, 2)
        self.assertIn("cannot share a label", text)

    def test_a_failed_unguarded_call_keeps_its_label_diagnostic(self):
        with mock.patch.dict(build_time.OBJECT_BOUNDS, {"noop": (9, 9)}):
            status, text = self.run_tool("--scenario", "noop", guard=False)
        self.assertEqual(status, 1, text)
        self.assertFalse((self.output / "stub-host/sample/manifest.json").exists())
        status, text = self.run_tool("--scenario", "noop")
        self.assertEqual(status, 2, text)
        self.assertIn("cannot share a label", text)
        self.assertEqual(self.manifest()["runs"], [])
        status, text = self.run_tool("--scenario", "noop", guard=False)
        self.assertEqual(status, 0, text)

    def test_a_guarded_label_takes_no_unguarded_run(self):
        self.run_tool("--scenario", "noop")
        status, text = self.run_tool("--scenario", "noop", guard=False)
        self.assertEqual(status, 2, text)
        self.assertEqual(len(self.manifest()["runs"]), 1)
        self.assertEqual(self.evidence().returncode, 0)

    def test_what_blocks_a_hold(self):
        status = {"state": "off", "budget_seconds": 1800, "budget_left_seconds": 700}
        full = {**status, "budget_left_seconds": 1800}
        for used, state, needed, wanted in (
            (1, status, 600, None),
            (1, full, 2400, None),
            (0, {**full, "state": "linger"}, 600, None),
            (2, status, 600, "slots"),
        ):
            with mock.patch.object(build_time, "slots_used", lambda used=used: used):
                blocker = build_time.window_blocker(state, needed)
            if wanted is None:
                self.assertEqual(blocker, "")
            else:
                self.assertIn(wanted, blocker)
        with mock.patch.object(build_time, "slots_used", side_effect=AssertionError):
            self.assertEqual(build_time.window_blocker(status, 600, patient=False), "")
            self.assertIn("budget", build_time.window_blocker(status, 800))
            self.assertIn("held", build_time.window_blocker({**status, "state": "held"}, 600))

    def test_other_builds_are_waited_for_only_so_long(self):
        with mock.patch.object(build_time, "slots_used", lambda: 6), \
                mock.patch.object(build_time, "SLOT_PATIENCE_SECONDS", 0):
            status, text = self.run_tool("--scenario", "configure")
        self.assertEqual(status, 0, text)
        self.assertIn("WAIT: 6 CPU slots are in use", text)


class Table(unittest.TestCase):
    def setUp(self):
        holder = tempfile.TemporaryDirectory()
        self.addCleanup(holder.cleanup)
        self.root = Path(holder.name)

    def side(self, label: str, *walls: float, **fields: object) -> str:
        directory = self.root / label
        directory.mkdir()
        runs = [{"scenario": "full", "wall_seconds": wall, "cpu_seconds": wall,
                 "quiet": "guarded", "host": "stub-host", "jobs": 3, **fields}
                for wall in walls]
        (directory / "manifest.json").write_text(json.dumps({"label": label, "runs": runs}))
        return str(directory)

    def table(self, *sides: str) -> tuple:
        out, errors = io.StringIO(), io.StringIO()
        with contextlib.redirect_stdout(out), contextlib.redirect_stderr(errors):
            status = build_time.main(["--table", *sides])
        return status, out.getvalue(), errors.getvalue()

    def refused(self, head: str, reason: str) -> None:
        status, out, errors = self.table(self.side("base", 10, 11), head)
        self.assertEqual((status, out), (2, ""))
        self.assertIn(reason, errors)

    def test_guarded_sides_on_one_host_get_a_verdict(self):
        status, out, _ = self.table(self.side("base", 10, 11), self.side("head", 7, 8))
        self.assertEqual(status, 0)
        self.assertIn("| 7.0 / 8.0 | improved |", out)

    def test_one_guarded_run_on_a_side_is_not_enough(self):
        status, out, _ = self.table(self.side("base", 10, 11), self.side("head", 7))
        self.assertEqual(status, 0)
        self.assertIn("| needs two runs each |", out)

    def test_a_faster_diagnostic_side_is_refused(self):
        head = self.side("head", 7, 8, quiet="unguarded")
        (Path(head) / "DIAGNOSTIC").write_text("unguarded\n")
        self.refused(head, "marked DIAGNOSTIC")
        status, out, _ = self.table(head)
        self.assertEqual(status, 0)
        self.assertNotIn("improved", out)

    def test_an_unguarded_run_without_the_marker_is_refused(self):
        self.refused(self.side("head", 7, 8, quiet="unguarded"), "not guarded")

    def test_sides_from_two_hosts_are_refused(self):
        self.refused(self.side("head", 7, 8, host="other-host"), "differ in host")

    def test_sides_with_different_jobs_are_refused(self):
        self.refused(self.side("head", 7, 8, jobs=12), "differ in jobs")


class Parts(unittest.TestCase):
    def test_a_header_edit_lands_inside_the_include_guard(self):
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / "wide.hpp"
            path.write_text("#ifndef H\n#ifdef A\n#endif\nint a;\n\n#endif /* H */\n")
            build_time.insert_code(path, "inline int b() { return 1; }\n")
            lines = path.read_text().split("\n")
        self.assertLess(lines.index("inline int b() { return 1; }"),
                        lines.index("#endif /* H */"))
        self.assertGreater(lines.index("inline int b() { return 1; }"), lines.index("int a;"))

    def test_trace_costs_read_nested_and_complete_events(self):
        total, headers = build_time.trace_costs({"traceEvents": [
            {"name": "ExecuteCompiler", "ph": "X", "ts": 0, "dur": 9_000_000},
            {"name": "Source", "ph": "b", "ts": 0, "args": {"detail": "outer.hpp"}},
            {"name": "Source", "ph": "b", "ts": 1_000_000, "args": {"detail": "inner.hpp"}},
            {"name": "Source", "ph": "e", "ts": 3_000_000},
            {"name": "Source", "ph": "e", "ts": 4_000_000},
            {"name": "Source", "ph": "X", "ts": 5_000_000, "dur": 500_000,
             "args": {"detail": "inner.hpp"}},
        ]})
        self.assertEqual(total, 9.0)
        self.assertEqual(dict(headers), {"inner.hpp": 2.5, "outer.hpp": 4.0})

    def test_improved_needs_both_head_runs_below_both_base_runs(self):
        self.assertEqual(build_time.wall_verdict([10, 12], [8, 9]), "improved")
        self.assertEqual(build_time.wall_verdict([10, 12], [8, 11]), "not improved")
        self.assertEqual(build_time.wall_verdict([10], [8, 9]), "needs two runs each")


if __name__ == "__main__":
    unittest.main()
