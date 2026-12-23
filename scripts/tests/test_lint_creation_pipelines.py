"""Executable contract for lint_creation_pipelines.py."""

from __future__ import annotations

import json
import os
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

SUBJECT = Path(__file__).resolve().parents[1] / "lint_creation_pipelines.py"


class CreationPipelineLint(unittest.TestCase):
    def setUp(self) -> None:
        self.temp = tempfile.TemporaryDirectory()
        self.root = Path(self.temp.name)
        self.git("init", "-q")
        self.git("config", "user.email", "test@example.com")
        self.git("config", "user.name", "Test")
        self.write(
            "engine/prefabs/irreden/render/pipeline_suite_registry.hpp",
            """
            inline constexpr StageRow kFixtureSuite[] = {
                {IRSystem::TRIXEL_TO_FRAMEBUFFER, true},
            };
            """,
        )
        self.write("scripts/lint_creation_pipelines_baseline.json", "{}\n")

    def tearDown(self) -> None:
        self.temp.cleanup()

    def git(self, *args: str) -> str:
        return subprocess.run(
            ["git", "-C", str(self.root), *args],
            check=True,
            capture_output=True,
            text=True,
        ).stdout.strip()

    def write(self, relative: str, text: str) -> None:
        path = self.root / relative
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(text)

    def track(self) -> None:
        self.git("add", "-A")

    def commit(self, message: str = "fixture") -> str:
        self.track()
        self.git("commit", "-qm", message)
        return self.git("rev-parse", "HEAD")

    def run_lint(
        self, *args: str, tight_base: bool = False
    ) -> subprocess.CompletedProcess[str]:
        env = os.environ.copy()
        env.pop("RATCHET_TIGHT_BASE", None)
        env.pop("RATCHET_ALLOW_BASELINE_RAISE", None)
        if tight_base:
            env["RATCHET_TIGHT_BASE"] = "1"
            env["RATCHET_ALLOW_BASELINE_RAISE"] = "0"
        return subprocess.run(
            [sys.executable, str(SUBJECT), "--root", str(self.root), *args],
            capture_output=True,
            text=True,
            env=env,
        )

    def seed(self, rows: dict[str, dict[str, int]]) -> None:
        self.write("scripts/lint_creation_pipelines_baseline.json", json.dumps(rows))

    def test_new_clean_file_starts_at_zero(self) -> None:
        self.write("creations/demos/fixture/main.cpp", "void init() {}\n")
        self.track()
        result = self.run_lint()
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)

    def test_planted_suite_stage_fails(self) -> None:
        self.write(
            "creations/demos/fixture/main.cpp",
            "auto id = IRSystem::createSystem<IRSystem::TRIXEL_TO_FRAMEBUFFER>();\n",
        )
        self.track()
        result = self.run_lint()
        self.assertEqual(result.returncode, 1)
        self.assertIn("suite_stages 1, budget 0", result.stdout)

    def test_stage_population_comes_from_the_registry(self) -> None:
        self.write(
            "creations/demos/fixture/main.cpp",
            "auto id = IRSystem::createSystem<IRSystem::NOT_IN_THE_TABLE>();\n",
        )
        self.track()
        result = self.run_lint()
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)

    def test_planted_empty_tick_fails_but_a_nonempty_tick_passes(self) -> None:
        path = "creations/demos/fixture/main.cpp"
        self.write(path, 'auto id = IRSystem::createSystem<C_Name>("Empty", [](C_Name &) {});\n')
        self.track()
        result = self.run_lint()
        self.assertEqual(result.returncode, 1)
        self.assertIn("empty_ticks 1, budget 0", result.stdout)

        self.write(
            path,
            'auto id = IRSystem::createSystem<C_Name>("Live", [](C_Name & name) { use(name); });\n',
        )
        result = self.run_lint()
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)

    def test_comments_do_not_make_an_empty_tick_nonempty(self) -> None:
        self.write(
            "creations/demos/fixture/main.hpp",
            'auto id = IRSystem::createSystem<C_Name>("Empty", [](C_Name &) { /* no work */ });\n',
        )
        self.track()
        result = self.run_lint()
        self.assertEqual(result.returncode, 1)
        self.assertIn("empty_ticks 1", result.stdout)

    def test_const_qualified_and_main_thread_empty_tick_spelling_fails(self) -> None:
        self.write(
            "creations/demos/fixture/main.cpp",
            "auto id = IRSystem::createSystem<IRComponents::C_Name, IRSystem::MainThread>(\n"
            '    "Empty", [](const IRComponents::C_Name &) {});\n',
        )
        self.track()
        result = self.run_lint()
        self.assertEqual(result.returncode, 1)
        self.assertIn("empty_ticks 1", result.stdout)

    def test_untracked_and_ignored_creation_files_are_not_read(self) -> None:
        self.write(".gitignore", "creations/private/\n")
        self.write(
            "creations/private/main.cpp",
            "auto id = IRSystem::createSystem<IRSystem::TRIXEL_TO_FRAMEBUFFER>();\n",
        )
        self.track()
        result = self.run_lint()
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertIn("0 tracked", result.stdout)

    def test_update_baseline_lowers_and_never_raises(self) -> None:
        path = "creations/demos/fixture/main.cpp"
        self.write(
            path,
            "auto a = IRSystem::createSystem<IRSystem::TRIXEL_TO_FRAMEBUFFER>();\n",
        )
        self.seed({path: {"suite_stages": 1, "empty_ticks": 0}})
        self.track()
        self.assertEqual(self.run_lint().returncode, 0)

        self.write(
            path,
            "auto a = IRSystem::createSystem<IRSystem::TRIXEL_TO_FRAMEBUFFER>();\n"
            "auto b = IRSystem::createSystem<IRSystem::TRIXEL_TO_FRAMEBUFFER>();\n",
        )
        raised = self.run_lint("--update-baseline")
        self.assertEqual(raised.returncode, 1)
        self.assertIn("refused to raise", raised.stderr)

        self.write(path, "void init() {}\n")
        lowered = self.run_lint("--update-baseline")
        self.assertEqual(lowered.returncode, 0, lowered.stdout + lowered.stderr)
        self.assertEqual(
            json.loads((self.root / "scripts/lint_creation_pipelines_baseline.json").read_text()),
            {},
        )

    def test_against_prints_a_hand_raised_budget(self) -> None:
        path = "creations/demos/fixture/main.cpp"
        self.write(
            path,
            "auto a = IRSystem::createSystem<IRSystem::TRIXEL_TO_FRAMEBUFFER>();\n",
        )
        self.seed({path: {"suite_stages": 1, "empty_ticks": 0}})
        base = self.commit("base")
        self.write(
            path,
            "auto a = IRSystem::createSystem<IRSystem::TRIXEL_TO_FRAMEBUFFER>();\n"
            "auto b = IRSystem::createSystem<IRSystem::TRIXEL_TO_FRAMEBUFFER>();\n",
        )
        self.seed({path: {"suite_stages": 2, "empty_ticks": 0}})
        result = self.run_lint("--against", base)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertIn(f"budget raised: {path}: suite_stages 1 -> 2", result.stdout)

        tight = self.run_lint("--against", base, tight_base=True)
        self.assertEqual(tight.returncode, 1, tight.stdout + tight.stderr)
        self.assertIn("introduced:", tight.stdout)
        self.assertIn(path, tight.stdout)

    def test_against_fails_only_a_new_excess(self) -> None:
        path = "creations/demos/fixture/main.cpp"
        self.write(
            path,
            "auto a = IRSystem::createSystem<IRSystem::TRIXEL_TO_FRAMEBUFFER>();\n",
        )
        self.seed({path: {"suite_stages": 0, "empty_ticks": 0}})
        base = self.commit("red base")
        inherited = self.run_lint("--against", base)
        self.assertEqual(inherited.returncode, 0, inherited.stdout + inherited.stderr)
        self.assertIn("inherited:", inherited.stdout)

        self.write(
            path,
            "auto a = IRSystem::createSystem<IRSystem::TRIXEL_TO_FRAMEBUFFER>();\n"
            "auto b = IRSystem::createSystem<IRSystem::TRIXEL_TO_FRAMEBUFFER>();\n",
        )
        introduced = self.run_lint("--against", base)
        self.assertEqual(introduced.returncode, 1)
        self.assertIn("introduced:", introduced.stdout)
        self.assertIn("::error", introduced.stdout)

    def test_initial_baseline_is_not_reported_as_a_raise(self) -> None:
        path = "creations/demos/fixture/main.cpp"
        (self.root / "scripts/lint_creation_pipelines_baseline.json").unlink()
        self.write(
            path,
            "auto a = IRSystem::createSystem<IRSystem::TRIXEL_TO_FRAMEBUFFER>();\n",
        )
        base = self.commit("before ratchet")
        self.seed({path: {"suite_stages": 1, "empty_ticks": 0}})
        result = self.run_lint("--against", base)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertNotIn("budget raised", result.stdout)


if __name__ == "__main__":
    unittest.main()
