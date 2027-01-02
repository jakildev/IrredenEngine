"""Pure policy seams for the dormant master-side ratchet tightener."""

import contextlib
import importlib.machinery
import importlib.util
import io
import json
import os
import shutil
import subprocess
import sys
import tempfile
import unittest
from contextlib import contextmanager
from pathlib import Path
from unittest import mock

SUBJECT = Path(__file__).resolve().parents[1] / "fleet-ratchet-tighten"
LOADER = importlib.machinery.SourceFileLoader("fleet_ratchet_tighten", str(SUBJECT))
SPEC = importlib.util.spec_from_loader(LOADER.name, LOADER)
MODULE = importlib.util.module_from_spec(SPEC)
LOADER.exec_module(MODULE)

ROOT = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(ROOT / "scripts"))
import tighten_prefab_header_baseline as prefab  # noqa: E402


class RatchetTightenTest(unittest.TestCase):
    MASTER = "a" * 40
    OLD = "b" * 40

    @staticmethod
    def pr(base, mergeable="MERGEABLE", rollup=()):
        return {
            "baseRefOid": base,
            "mergeable": mergeable,
            "statusCheckRollup": list(rollup),
        }

    def test_master_must_move_before_any_rebuild(self):
        failed = {"__typename": "CheckRun", "status": "COMPLETED", "conclusion": "FAILURE"}
        self.assertIsNone(MODULE.refresh_reason(self.pr(self.MASTER, rollup=[failed]), self.MASTER))

    def test_pending_or_unknown_pr_is_left_alone(self):
        pending = {"__typename": "CheckRun", "status": "IN_PROGRESS", "conclusion": None}
        self.assertIsNone(MODULE.refresh_reason(self.pr(self.OLD, rollup=[pending]), self.MASTER))
        self.assertIsNone(
            MODULE.refresh_reason(self.pr(self.OLD, mergeable="UNKNOWN"), self.MASTER)
        )

    def test_failed_or_conflicting_pr_rebuilds_after_master_moves(self):
        failed = {
            "__typename": "StatusContext",
            "context": "all-checks",
            "state": "FAILURE",
        }
        self.assertIn(
            "failed after master moved",
            MODULE.refresh_reason(self.pr(self.OLD, rollup=[failed]), self.MASTER),
        )
        self.assertEqual(
            MODULE.refresh_reason(
                self.pr(self.OLD, mergeable="CONFLICTING"), self.MASTER
            ),
            "conflicting after master moved",
        )

    def test_green_pr_is_left_alone(self):
        green = {"__typename": "CheckRun", "status": "COMPLETED", "conclusion": "SUCCESS"}
        self.assertIsNone(MODULE.refresh_reason(self.pr(self.OLD, rollup=[green]), self.MASTER))

    @staticmethod
    def closes_lint(conclusion, started):
        return {
            "__typename": "CheckRun",
            "workflowName": "PR Closes Lint",
            "name": "closes-lint",
            "status": "COMPLETED",
            "conclusion": conclusion,
            "startedAt": started,
        }

    def test_a_cancelled_run_that_a_later_green_run_replaced_is_no_failure(self):
        cancelled = self.closes_lint("CANCELLED", "2026-12-28T02:09:51Z")
        replaced = self.closes_lint("SUCCESS", "2026-12-28T02:10:41Z")
        for rollup in ([cancelled, replaced], [replaced, cancelled]):
            with self.subTest(first=rollup[0]["conclusion"]):
                self.assertIsNone(
                    MODULE.refresh_reason(self.pr(self.OLD, rollup=rollup), self.MASTER)
                )

    def test_a_run_still_going_holds_the_rebuild_wherever_it_is_listed(self):
        queued = {**self.closes_lint("", "2026-12-28T02:10:41Z"), "status": "QUEUED"}
        for conclusion in ("CANCELLED", "FAILURE"):
            ended = self.closes_lint(conclusion, "2026-12-28T02:09:51Z")
            for rollup in ([ended, queued], [queued, ended]):
                with self.subTest(rows=[row["conclusion"] or "QUEUED" for row in rollup]):
                    self.assertIsNone(
                        MODULE.refresh_reason(self.pr(self.OLD, rollup=rollup), self.MASTER)
                    )

    def test_a_cancelled_run_with_no_later_green_run_still_rebuilds(self):
        cancelled = self.closes_lint("CANCELLED", "2026-12-28T02:09:51Z")
        earlier = self.closes_lint("SUCCESS", "2026-12-28T02:00:00Z")
        later_failure = self.closes_lint("FAILURE", "2026-12-28T02:10:41Z")
        for rollup in ([cancelled], [earlier, cancelled], [cancelled, later_failure]):
            with self.subTest(rows=[row["conclusion"] for row in rollup]):
                self.assertEqual(
                    MODULE.refresh_reason(self.pr(self.OLD, rollup=rollup), self.MASTER),
                    "check closes-lint failed after master moved",
                )

    def test_remote_branch_oid_distinguishes_absent_leftover_and_error(self):
        with mock.patch.object(
            MODULE, "run", return_value=subprocess.CompletedProcess([], 2, "", "")
        ):
            self.assertEqual(MODULE.remote_branch_oid(), "")
        with mock.patch.object(
            MODULE,
            "run",
            return_value=subprocess.CompletedProcess(
                [], 0, f"{self.OLD}\trefs/heads/{MODULE.BRANCH}\n", ""
            ),
        ):
            self.assertEqual(MODULE.remote_branch_oid(), self.OLD)
        with mock.patch.object(
            MODULE,
            "run",
            return_value=subprocess.CompletedProcess([], 1, "", "network down"),
        ):
            with self.assertRaisesRegex(RuntimeError, "network down"):
                MODULE.remote_branch_oid()


class EnabledTest(unittest.TestCase):
    CONF_LINES = (
        ('"all"', True),
        ('"ratchet"', True),
        ('"all ratchet"', True),
        ('"rebless"', False),
        ('"docs"', False),
        ('""', False),
        ('"all', False),
        ('"all bogus"', False),
    )

    def test_the_conf_file_class_list_decides(self):
        with tempfile.TemporaryDirectory() as home:
            conf = Path(home) / ".fleet" / "fleet-up.conf"
            conf.parent.mkdir()
            with mock.patch.dict("os.environ", {"HOME": home, "USERPROFILE": home}):
                for value, expected in self.CONF_LINES:
                    with self.subTest(value=value):
                        conf.write_text(f"FLEET_AUTOMERGE_CLASSES={value}\n")
                        self.assertIs(MODULE.enabled(), expected)


class MainPolicyTest(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.state = Path(self.temp.name) / "state"
        self.env = mock.patch.dict(
            "os.environ",
            {
                "FLEET_STATE_DIR": str(self.state),
                "FLEET_GH_IDENTITY": "app",
                "GH_TOKEN": "app-token",
                "GITHUB_TOKEN": "app-token",
            },
        )
        self.env.start()

    def tearDown(self):
        self.env.stop()
        self.temp.cleanup()

    def main_run(self, *, update=(0, ["baseline.json"]), push_rc=0):
        calls = []

        def fake_run(argv, cwd=MODULE.ENGINE, **kwargs):
            calls.append(list(argv))
            if argv[:2] == ["git", "rev-parse"]:
                return subprocess.CompletedProcess(argv, 0, "a" * 40 + "\n", "")
            if argv[:2] == ["git", "push"]:
                return subprocess.CompletedProcess(argv, push_rc, "", "")
            return subprocess.CompletedProcess(argv, 0, "", "")

        patches = (
            mock.patch.object(MODULE, "enabled", return_value=True),
            mock.patch.object(MODULE, "existing_pr", return_value=None),
            mock.patch.object(MODULE, "remote_branch_oid", return_value="b" * 40),
            mock.patch.object(MODULE, "tighten_worktree", return_value=update),
            mock.patch.object(MODULE, "run", side_effect=fake_run),
            mock.patch.object(
                MODULE.fleet_github,
                "argv",
                side_effect=lambda args, **_kwargs: ["gh", *args],
            ),
            mock.patch.object(
                MODULE.subprocess,
                "run",
                return_value=subprocess.CompletedProcess(
                    [], 0, "https://example.invalid/pr/1\n", ""
                ),
            ),
        )
        with patches[0], patches[1], patches[2], patches[3], patches[4], patches[5], patches[6]:
            result = MODULE.main()
            gh_calls = list(MODULE.subprocess.run.call_args_list)
            argv_calls = list(MODULE.fleet_github.argv.call_args_list)
        return result, calls, gh_calls, argv_calls

    def test_disabled_class_exits_before_git_or_github(self):
        with mock.patch.object(MODULE, "enabled", return_value=False), mock.patch.object(
            MODULE, "run"
        ) as run_mock, mock.patch.object(MODULE.fleet_github, "run") as gh_mock:
            self.assertEqual(MODULE.main(), 0)
        run_mock.assert_not_called()
        gh_mock.assert_not_called()

    def test_leftover_branch_is_the_push_lease_and_pr_is_opened(self):
        result, calls, gh_calls, argv_calls = self.main_run()
        self.assertEqual(result, 0)
        push = next(argv for argv in calls if argv[:2] == ["git", "push"])
        self.assertIn(
            f"--force-with-lease=refs/heads/{MODULE.BRANCH}:{'b' * 40}", push
        )
        self.assertEqual(len(gh_calls), 1)
        self.assertEqual(gh_calls[0].args[0][:3], ["gh", "pr", "create"])
        self.assertEqual(argv_calls[0].kwargs["env"]["FLEET_GH_IDENTITY"], "user")
        create_env = gh_calls[0].kwargs["env"]
        self.assertEqual(create_env["FLEET_GH_IDENTITY"], "user")
        self.assertNotIn("GH_TOKEN", create_env)
        self.assertNotIn("GITHUB_TOKEN", create_env)

    def test_lost_push_lease_exits_cleanly_without_opening_pr(self):
        result, _calls, gh_calls, argv_calls = self.main_run(push_rc=1)
        self.assertEqual(result, 0)
        self.assertEqual(gh_calls, [])
        self.assertEqual(argv_calls, [])

    def test_worse_tree_exits_nonzero_without_opening_pr(self):
        result, calls, gh_calls, argv_calls = self.main_run(update=(1, []))
        self.assertEqual(result, 1)
        self.assertFalse(any(argv[:2] == ["git", "push"] for argv in calls))
        self.assertEqual(gh_calls, [])
        self.assertEqual(argv_calls, [])


class TightenFixture(unittest.TestCase):
    BASELINE = "scripts/lint_instruction_size_baseline.json"
    CMAKE_BASELINE = "cmake/header_using_directive_baseline.cmake"

    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.root = Path(self.temp.name)
        self.git("init", "-q")
        self.git("config", "user.email", "ratchet@example.invalid")
        self.git("config", "user.name", "Ratchet Test")
        self.write("tokens/a", "a\n")
        self.write("tokens/b", "b\n")
        self.write("tokens/c", "c\n")
        self.write(self.BASELINE, json.dumps({"tokens": 3}) + "\n")
        self.write(
            self.CMAKE_BASELINE,
            'set(header_using_directive_baseline\n  "tokens=3"\n)\n',
        )
        self.write(
            "check.py",
            "import json, pathlib, re, sys\n"
            "root=pathlib.Path('.')\n"
            "count=sum(1 for p in (root/'tokens').glob('*') if p.is_file())\n"
            "budget=json.loads((root/'scripts/lint_instruction_size_baseline.json').read_text())['tokens']\n"
            "cmake=(root/'cmake/header_using_directive_baseline.cmake').read_text()\n"
            "cmake_budget=int(re.search(r'tokens=(\\d+)', cmake).group(1))\n"
            "raise SystemExit(count > budget or count > cmake_budget)\n",
        )
        self.write(
            "update.py",
            "import json, pathlib, re\n"
            "root=pathlib.Path('.')\n"
            "count=sum(1 for p in (root/'tokens').glob('*') if p.is_file())\n"
            "path=root/'scripts/lint_instruction_size_baseline.json'\n"
            "before=json.loads(path.read_text())['tokens']\n"
            "path.write_text(json.dumps({'tokens': min(before, count)})+'\\n')\n"
            "cmake_path=root/'cmake/header_using_directive_baseline.cmake'\n"
            "cmake=cmake_path.read_text()\n"
            "cmake_before=int(re.search(r'tokens=(\\d+)', cmake).group(1))\n"
            "cmake_path.write_text(f'set(header_using_directive_baseline\\n  "
            "\"tokens={min(cmake_before, count)}\"\\n)\\n')\n",
        )
        self.git("add", ".")
        self.git("commit", "-qm", "base")

    def tearDown(self):
        self.temp.cleanup()

    def git(self, *args):
        return subprocess.run(
            ["git", "-C", str(self.root), *args],
            check=True,
            capture_output=True,
            text=True,
        ).stdout.strip()

    def write(self, rel, text):
        path = self.root / rel
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(text)

    @contextmanager
    def policy(self):
        entry = MODULE.ratchet_registry.Ratchet(
            self.BASELINE,
            "integer-map",
            ("python3", "update.py", "--update-baseline"),
        )
        cmake_entry = MODULE.ratchet_registry.Ratchet(
            self.CMAKE_BASELINE,
            "cmake-count-list",
            ("python3", "update.py", "--update-baseline"),
        )
        checks = mock.patch.object(MODULE, "FLAT_CHECKS", (("python3", "check.py"),))
        entries = mock.patch.object(
            MODULE.ratchet_registry, "RATCHETS", (entry, cmake_entry)
        )
        paths = mock.patch.object(
            MODULE.ratchet_registry,
            "BY_PATH",
            {self.BASELINE: entry, self.CMAKE_BASELINE: cmake_entry},
        )
        with checks, entries, paths:
            yield


class TightenTest(TightenFixture):
    def test_two_improvements_tighten_after_either_merge_order(self):
        base = self.git("rev-parse", "HEAD")
        for name, removed in (("a", "tokens/a"), ("b", "tokens/b")):
            self.git("checkout", "-qb", name, base)
            self.git("rm", "-q", removed)
            self.git("commit", "-qm", f"remove {name}")
        for first, second in (("a", "b"), ("b", "a")):
            with self.subTest(order=(first, second)):
                self.git("checkout", "-qB", "trial", base)
                self.git("reset", "--hard", "-q", base)
                self.git("merge", "-q", "--no-edit", first)
                self.git("merge", "-q", "--no-edit", second)
                self.assertEqual(json.loads((self.root / self.BASELINE).read_text())["tokens"], 3)
                self.assertIn("tokens=3", (self.root / self.CMAKE_BASELINE).read_text())
                with self.policy():
                    rc, changed = MODULE.tighten_worktree(self.root)
                    self.assertEqual(
                        (rc, changed), (0, [self.CMAKE_BASELINE, self.BASELINE])
                    )
                    self.assertEqual(
                        json.loads((self.root / self.BASELINE).read_text())["tokens"], 1
                    )
                    self.assertIn("tokens=1", (self.root / self.CMAKE_BASELINE).read_text())
                    self.git("add", self.BASELINE, self.CMAKE_BASELINE)
                    self.git("commit", "-qm", "tighten")
                    rc, changed = MODULE.tighten_worktree(self.root)
                    self.assertEqual((rc, changed), (0, []))
                self.git("reset", "--hard", "-q", "HEAD")

    def test_worse_tree_changes_nothing(self):
        self.write("tokens/d", "d\n")
        before = {
            path: (self.root / path).read_bytes()
            for path in (self.BASELINE, self.CMAKE_BASELINE)
        }
        with self.policy():
            rc, changed = MODULE.tighten_worktree(self.root)
        self.assertEqual((rc, changed), (1, []))
        self.assertEqual(
            {path: (self.root / path).read_bytes() for path in before}, before
        )


class PrefabReportTest(unittest.TestCase):
    """The prefab updater against recorded GitHub responses. fleet_github.run
    is the seam; an endpoint with no recorded response fails the read."""

    PREFIX = "engine/prefabs/irreden/"
    KEPT = PREFIX + "render/kept.hpp"
    COMPILES = PREFIX + "render/compiles.hpp"
    DELETED = PREFIX + "update/deleted.hpp"
    BEFORE = f"# header line\n{COMPILES}\n{KEPT}\n{DELETED}\n"

    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)
        self.baseline = self.root / prefab.BASELINE
        self.baseline.parent.mkdir(parents=True)
        self.baseline.write_bytes(self.BEFORE.encode())
        self.responses = {}
        self.record_runs((1, "success"))
        self.record_log(1, self.report())

    def record_runs(self, *runs):
        """Newest first; each is (run id, conclusion of its prefab job)."""
        runs_path = f"actions/workflows/{prefab.WORKFLOW}/runs?branch=master&event=push"
        self.responses[f"{runs_path}&per_page={prefab.RUNS_READ}"] = json.dumps(
            {"workflow_runs": [{"id": run, "conclusion": "cancelled"} for run, _ in runs]}
        )
        for run, conclusion in runs:
            jobs = [
                {"id": run * 10, "name": "linux-build", "conclusion": "success"},
                {"id": run * 10 + 1, "name": prefab.JOB, "conclusion": conclusion},
            ]
            self.responses[f"actions/runs/{run}/jobs?per_page=100"] = json.dumps({"jobs": jobs})

    def record_log(self, run, lines):
        stamped = "".join(f"2026-12-27T01:30:30.6022239Z {line}\n" for line in lines)
        self.responses[f"actions/jobs/{run * 10 + 1}/logs"] = "\ufeff" + stamped

    def report(self, stale=2):
        return [
            f"{self.COMPILES} now compiles; master tightening will delete its line from "
            "cmake/prefab_header_compile_baseline.txt.",
            f"Prefab baseline confirmed failing: {self.KEPT}",
            f"Stale prefab baseline entry: {self.COMPILES} (compiles)",
            f"Stale prefab baseline entry: {self.DELETED} (not a tracked prefab header)",
            "Prefab header compile checked 3 header(s): 1 compiled, 1 GNU-baselined, "
            f"{stale} stale.",
            "[100%] Built target prefab-header-compile",
        ]

    def tighten(self):
        def answer(args, **_kwargs):
            path = args[1].removeprefix(f"repos/{prefab.REPO}/")
            if args[0] != "api" or path not in self.responses:
                return subprocess.CompletedProcess(args, 1, "", f"HTTP 502: {path}")
            return subprocess.CompletedProcess(args, 0, self.responses[path], "")

        said = io.StringIO()
        with mock.patch.object(prefab.fleet_github, "run", side_effect=answer):
            with contextlib.redirect_stderr(said):
                self.assertEqual(prefab.main(["--root", str(self.root)]), 0)
        return self.baseline.read_bytes().decode(), said.getvalue()

    def assert_left_alone(self, reason):
        after, said = self.tighten()
        self.assertEqual(after, self.BEFORE)
        self.assertEqual(len(said.splitlines()), 1)
        self.assertIn(reason, said)

    def test_reported_lines_go_and_nothing_else(self):
        self.assertEqual(self.tighten(), (f"# header line\n{self.KEPT}\n", ""))

    def test_a_report_with_no_stale_entry_changes_nothing(self):
        lines = [line for line in self.report(0) if not line.startswith("Stale")]
        self.record_log(1, lines)
        self.assertEqual(self.tighten(), (self.BEFORE, ""))

    def test_a_missing_row_leaves_the_file(self):
        self.record_log(1, [line for line in self.report() if self.DELETED not in line])
        self.assert_left_alone("counts 2 stale and names 1")

    def test_a_repeated_row_is_one_entry(self):
        lines = [line for line in self.report() if self.DELETED not in line]
        self.record_log(1, [lines[2], *lines])
        self.assert_left_alone("counts 2 stale and names 1")

    def test_a_missing_closing_line_leaves_the_file(self):
        self.record_log(1, [line for line in self.report() if "checked" not in line])
        self.assert_left_alone("0 closing line(s)")

    def test_a_failed_read_leaves_the_file(self):
        for path in list(self.responses):
            with self.subTest(path=path):
                saved = self.responses.pop(path)
                self.assert_left_alone("HTTP 502")
                self.responses[path] = saved

    def test_an_unexpected_response_leaves_the_file(self):
        for path, key in (
            (next(iter(self.responses)), "workflow_runs"),
            ("actions/runs/1/jobs?per_page=100", "jobs"),
        ):
            saved = self.responses[path]
            without_id = [{"name": prefab.JOB, "conclusion": "success"}]
            for body in (
                "[]",
                "null",
                *(json.dumps({key: rows}) for rows in (None, {}, ["run"], without_id)),
            ):
                with self.subTest(path=path, body=body):
                    self.responses[path] = body
                    self.assert_left_alone("unexpected response")
            self.responses[path] = saved

    def test_a_timeout_leaves_the_file(self):
        said = io.StringIO()
        expired = subprocess.TimeoutExpired("gh", prefab.API_TIMEOUT_SECONDS)
        with mock.patch.object(prefab.fleet_github, "run", side_effect=expired):
            with contextlib.redirect_stderr(said):
                self.assertEqual(prefab.main(["--root", str(self.root)]), 0)
        self.assertEqual(self.baseline.read_bytes().decode(), self.BEFORE)
        self.assertIn("timed out", said.getvalue())

    def test_the_newest_run_whose_job_succeeded_is_read(self):
        # Run 1's own conclusion is `cancelled`; only its job is graded.
        self.record_runs((3, None), (2, "failure"), (1, "success"), (0, "success"))
        self.assertEqual(self.tighten(), (f"# header line\n{self.KEPT}\n", ""))

    def test_no_green_job_leaves_the_file(self):
        self.record_runs((2, "failure"), (1, "cancelled"))
        self.assert_left_alone("no green prefab-header-compile job")


class NewUpdaterTest(TightenFixture):
    """The registered updaters of the prefab baseline and the consumer list,
    run by the tightening step beside another ratchet."""

    PREFAB = "cmake/prefab_header_compile_baseline.txt"
    CONSUMERS = "cmake/save_inventory_consumer_allowlist.cmake"
    CONSUMER_ROW = '    "{}|kept pending an owner decision"\n'

    def setUp(self):
        super().setUp()
        for rel in (
            "scripts/tighten_prefab_header_baseline.py",
            "scripts/fleet/fleet_github.py",
            "scripts/fleet/fleet_gh_fallback.py",
            "scripts/fleet/fleet_github_identity.py",
            "scripts/fleet/fleet_label_guard.py",
            "scripts/fleet/fleet_runtime.py",
            "scripts/fleet/fleet_launch_admission.py",
            "scripts/fleet/fleet_decline.py",
            "scripts/fleet/fleet_codex_usage.py",
            "scripts/fleet/fleet_codex_host.py",
            "scripts/fleet/fleet_trust.py",
            "cmake/run_save_inventory_population_check.cmake",
        ):
            (self.root / rel).parent.mkdir(parents=True, exist_ok=True)
            shutil.copy(ROOT / rel, self.root / rel)
        self.write(".gitignore", "__pycache__/\n")
        self.write(self.PREFAB, "engine/prefabs/irreden/a.hpp\n")
        self.write(
            "engine/components.hpp",
            "namespace IRComponents { struct C_Used {}; struct C_Unused {}; }\n",
        )
        self.write("engine/use.cpp", "void use(IRComponents::C_Used &) {}\n")
        self.write(
            "engine/world/include/irreden/world/save_component_inventory.hpp",
            "IR_SAVE_OPT_OUT(IRComponents::C_Used)\nIR_SAVE_OPT_OUT(IRComponents::C_Unused)\n"
            "using AllEngineComponents = std::tuple<IRComponents::C_Used, "
            "IRComponents::C_Unused>;\n",
        )
        self.write(self.CONSUMERS, self.consumer_list("C_Unused", "C_Used"))
        self.git("rm", "-q", "tokens/a")
        self.git("add", ".")
        self.git("commit", "-qm", "outgrown entries")

    def path_with_gh(self, body):
        stubs = tempfile.TemporaryDirectory()
        self.addCleanup(stubs.cleanup)
        gh = Path(stubs.name) / "gh"
        gh.write_text(f"#!/usr/bin/env python3\n{body}\n")
        gh.chmod(0o755)
        gh.with_suffix(".bat").write_text('@echo off\npython3 "%~dp0gh" %*\n')
        return os.pathsep.join((stubs.name, os.environ["PATH"]))

    def consumer_list(self, *components):
        rows = "".join(self.CONSUMER_ROW.format(name) for name in components)
        return f"# a comment\nset(IR_SAVE_INVENTORY_CONSUMER_ALLOWLIST\n{rows})\n"

    def test_consumer_list_tightens_while_an_unreadable_report_changes_nothing(self):
        for body in (
            "raise SystemExit('HTTP 502')",
            """print('{"workflow_runs": null}')""",
            """print('{"workflow_runs": [{}]}')""",
        ):
            with self.subTest(gh=body):
                self.git("checkout", "-q", "--", ".")
                self.assert_only_the_prefab_list_stays(self.path_with_gh(body))

    def assert_only_the_prefab_list_stays(self, path):
        registered = {
            path: MODULE.ratchet_registry.BY_PATH[path] for path in (self.PREFAB, self.CONSUMERS)
        }
        with self.policy():
            entries = (*registered.values(), *MODULE.ratchet_registry.RATCHETS)
            paths = {**registered, **MODULE.ratchet_registry.BY_PATH}
            unreadable = {"FLEET_GH_ACCOUNTING": "0", "PATH": path}
            with mock.patch.object(MODULE.ratchet_registry, "RATCHETS", entries), mock.patch.object(
                MODULE.ratchet_registry, "BY_PATH", paths
            ), mock.patch.dict("os.environ", unreadable):
                rc, changed = MODULE.tighten_worktree(self.root)
        self.assertEqual(rc, 0)
        self.assertEqual(
            sorted(changed), sorted([self.CONSUMERS, self.CMAKE_BASELINE, self.BASELINE])
        )
        self.assertEqual(
            (self.root / self.CONSUMERS).read_text(), self.consumer_list("C_Unused")
        )
        self.assertEqual(
            (self.root / self.PREFAB).read_text(), "engine/prefabs/irreden/a.hpp\n"
        )


if __name__ == "__main__":
    unittest.main()
