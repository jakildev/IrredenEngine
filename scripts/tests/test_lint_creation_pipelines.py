"""Executable contract for lint_creation_pipelines.py."""

from __future__ import annotations

import json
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

    def run_lint(self, *args: str) -> subprocess.CompletedProcess[str]:
        return subprocess.run(
            [sys.executable, str(SUBJECT), "--root", str(self.root), *args],
            capture_output=True,
            text=True,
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

    def test_suite_stage_system_create_fails(self) -> None:
        self.write(
            "creations/demos/fixture/main.cpp",
            "auto id = IRSystem::System<IRSystem::TRIXEL_TO_FRAMEBUFFER>\n"
            "    ::create();\n",
        )
        self.track()
        result = self.run_lint()
        self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
        self.assertIn("suite_stages 1, budget 0", result.stdout)

    def test_unqualified_suite_stage_fails(self) -> None:
        self.write(
            "creations/demos/fixture/main.cpp",
            "using namespace IRSystem;\n"
            "auto id = createSystem<TRIXEL_TO_FRAMEBUFFER>();\n",
        )
        self.track()
        result = self.run_lint()
        self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
        self.assertIn("suite_stages 1, budget 0", result.stdout)

    def test_suite_stage_static_helper_passes(self) -> None:
        self.write(
            "creations/demos/fixture/main.cpp",
            "auto value = IRSystem::System<IRSystem::TRIXEL_TO_FRAMEBUFFER>::someStaticHelper();\n",
        )
        self.track()
        result = self.run_lint()
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)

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

    def test_a_baseline_entry_cannot_admit_a_suite_stage(self) -> None:
        path = "creations/demos/fixture/main.cpp"
        self.write(path, "auto a = IRSystem::createSystem<IRSystem::TRIXEL_TO_FRAMEBUFFER>();\n")
        self.seed({path: {"suite_stages": 1, "empty_ticks": 0}})
        self.track()
        result = self.run_lint()
        self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
        self.assertIn(f"{path}: suite_stages 1, budget 0", result.stdout)

    def test_a_baseline_entry_cannot_admit_an_empty_tick(self) -> None:
        path = "creations/demos/fixture/main.cpp"
        self.write(path, 'auto id = IRSystem::createSystem<C_Name>("Empty", [](C_Name &) {});\n')
        self.seed({path: {"suite_stages": 0, "empty_ticks": 1}})
        self.track()
        result = self.run_lint()
        self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
        self.assertIn(f"{path}: empty_ticks 1, budget 0", result.stdout)

    def test_a_leftover_entry_is_a_notice_on_a_clean_tree(self) -> None:
        path = "creations/demos/fixture/main.cpp"
        self.write(path, "void init() {}\n")
        self.seed({path: {"suite_stages": 1, "empty_ticks": 0}})
        self.track()
        result = self.run_lint()
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertIn(f"notice: {path}:", result.stdout)

    def test_a_missing_baseline_passes_a_clean_tree(self) -> None:
        (self.root / "scripts/lint_creation_pipelines_baseline.json").unlink()
        self.write("creations/demos/fixture/main.cpp", "void init() {}\n")
        self.track()
        result = self.run_lint()
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertNotIn("notice:", result.stdout)

    def test_an_unreadable_baseline_is_not_a_pass(self) -> None:
        self.write("scripts/lint_creation_pipelines_baseline.json", "not json\n")
        self.write("creations/demos/fixture/main.cpp", "void init() {}\n")
        self.track()
        result = self.run_lint()
        self.assertEqual(result.returncode, 2, result.stdout + result.stderr)

    def test_against_reports_what_the_flat_run_reports(self) -> None:
        path = "creations/demos/fixture/main.cpp"
        self.write(path, "auto a = IRSystem::createSystem<IRSystem::TRIXEL_TO_FRAMEBUFFER>();\n")
        self.seed({path: {"suite_stages": 1, "empty_ticks": 0}})
        self.track()
        flat = self.run_lint()
        against = self.run_lint("--against", "HEAD^1")
        self.assertEqual(against.returncode, 1, against.stdout + against.stderr)
        self.assertEqual(against.stdout, flat.stdout)

    def test_update_baseline_empties_only_over_a_clean_tree(self) -> None:
        path = "creations/demos/fixture/main.cpp"
        baseline = self.root / "scripts/lint_creation_pipelines_baseline.json"
        self.write(path, "auto a = IRSystem::createSystem<IRSystem::TRIXEL_TO_FRAMEBUFFER>();\n")
        self.seed({path: {"suite_stages": 1, "empty_ticks": 0}})
        self.track()
        seeded = baseline.read_text()
        refused = self.run_lint("--update-baseline")
        self.assertEqual(refused.returncode, 1, refused.stdout + refused.stderr)
        self.assertEqual(baseline.read_text(), seeded)

        self.write(path, "void init() {}\n")
        emptied = self.run_lint("--update-baseline")
        self.assertEqual(emptied.returncode, 0, emptied.stdout + emptied.stderr)
        self.assertEqual(json.loads(baseline.read_text()), {})


if __name__ == "__main__":
    unittest.main()
