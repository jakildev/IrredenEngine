"""Pure policy seams for the dormant master-side ratchet tightener."""

import importlib.machinery
import importlib.util
import json
import subprocess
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


if __name__ == "__main__":
    unittest.main()
