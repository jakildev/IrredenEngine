"""Positive-fire coverage for lint_rules_sweeps.py."""

import importlib.util
import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[3]
SUBJECT = REPO_ROOT / "scripts/fleet/lint_rules_sweeps.py"
SWEEP_TOOL = REPO_ROOT / "scripts/fleet/fleet-rules-sweep"
RULE_NAMES = (
    "cpp-environment.md",
    "cpp-lua-enums.md",
    "cpp-math.md",
    "cpp-systems.md",
    "cpp-text-metrics.md",
    "engine-process-launches.md",
)
PLANTED = {
    ("cpp-environment.md", 0): (
        "engine/planted_env.cpp",
        'auto value = std::getenv("IR_PLANTED");\n',
    ),
    ("cpp-lua-enums.md", 0): (
        "engine/script/src/lua_planted.cpp",
        'if (mode == "planted") {}\n',
    ),
    ("cpp-math.md", 0): (
        "engine/planted_math.cpp",
        "auto value = std::sin(angle);\n",
    ),
    ("cpp-systems.md", 0): (
        "engine/prefabs/demo/system_planted.hpp",
        "        static int state = 0;\n",
    ),
    ("cpp-systems.md", 1): (
        "engine/prefabs/demo/system_planted.hpp",
        "        static const int *state = nullptr;\n",
    ),
    ("cpp-text-metrics.md", 0): (
        "engine/planted_text.cpp",
        "auto width = glyphWidth();\n",
    ),
    ("engine-process-launches.md", 0): (
        "scripts/planted_launch.sh",
        "./IRPlanted\n",
    ),
    ("engine-process-launches.md", 1): (
        "scripts/planted_launch.py",
        'subprocess.run(["IR' + 'Planted"])\n',
    ),
}


def _load_subject():
    spec = importlib.util.spec_from_file_location("lint_rules_sweeps", SUBJECT)
    module = importlib.util.module_from_spec(spec)
    sys.modules[spec.name] = module
    spec.loader.exec_module(module)
    return module


SUBJECT_EXISTS = SUBJECT.is_file()
lint = _load_subject() if SUBJECT_EXISTS else None


def _write(root, relative, body):
    path = root / relative
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(body, encoding="utf-8")
    return path


def _path(*parts):
    return "/".join(parts)


def _git(root, *args):
    subprocess.run(
        ["git", "-C", str(root), *args],
        check=True,
        capture_output=True,
        text=True,
    )


def _run(root):
    return subprocess.run(
        [sys.executable, str(SUBJECT), "--repo-root", str(root)],
        capture_output=True,
        text=True,
    )


def _init_fixture(root):
    _git(root, "init", "--quiet")
    tool = root / "scripts/fleet/fleet-rules-sweep"
    tool.parent.mkdir(parents=True, exist_ok=True)
    shutil.copy2(SWEEP_TOOL, tool)


def _track_fixture(root):
    _git(root, "add", ".")


def _real_rules_fixture(root):
    _init_fixture(root)
    for name in RULE_NAMES:
        destination = root / ".claude/rules" / name
        destination.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(REPO_ROOT / ".claude/rules" / name, destination)

    _write(
        root,
        _path(
            "engine",
            "prefabs",
            "irreden",
            "render",
            "systems",
            "system_shapes_to_trixel.hpp",
        ),
        "        static thread_local int scratch = 0;\n",
    )
    _write(
        root,
        _path("engine", "script", "include", "irreden", "script", "lua_ecs_schema.hpp"),
        'if (type == "int") {}\nif (mode == "eval") {}\n',
    )
    _write(
        root,
        _path("engine", "script", "include", "irreden", "script", "lua_enum_def.hpp"),
        'if (enumName == "register") {}\n',
    )
    _write(
        root,
        "scripts/fleet/tests/test_engine_process_launch_rule.sh",
        './IRFixture\nsubprocess.run(["IR' + 'Fixture"])\n',
    )
    _track_fixture(root)


class TemporaryRepo(unittest.TestCase):
    def setUp(self):
        self._temporary = tempfile.TemporaryDirectory()
        self.root = Path(self._temporary.name)
        self.addCleanup(self._temporary.cleanup)


class SubjectPresence(unittest.TestCase):
    def test_harness_exists(self):
        self.assertTrue(SUBJECT_EXISTS, f"missing subject: {SUBJECT}")


@unittest.skipUnless(SUBJECT_EXISTS, "lint_rules_sweeps.py is not present")
class RealRulesControls(TemporaryRepo):
    def test_every_violation_sweep_has_a_planted_case(self):
        discovered = {}
        for rule in lint.discover_rules(REPO_ROOT / ".claude/rules"):
            violation_index = 0
            for sweep in rule.sweeps:
                if sweep.kind == "violation":
                    discovered[(rule.path.name, violation_index)] = sweep
                    violation_index += 1
        self.assertEqual(set(discovered), set(PLANTED))

    def test_baseline_fixture_passes(self):
        _real_rules_fixture(self.root)
        result = _run(self.root)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)

    def test_each_violation_sweep_names_its_planted_file(self):
        for key, (relative, body) in PLANTED.items():
            with self.subTest(sweep=key):
                with tempfile.TemporaryDirectory() as directory:
                    root = Path(directory)
                    _real_rules_fixture(root)
                    _write(root, relative, body)
                    _track_fixture(root)
                    result = _run(root)
                    self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
                    self.assertIn(key[0], result.stderr)
                    self.assertIn(relative, result.stderr)


@unittest.skipUnless(SUBJECT_EXISTS, "lint_rules_sweeps.py is not present")
class SyntheticControls(TemporaryRepo):
    def setUp(self):
        super().setUp()
        _init_fixture(self.root)

    def rule(self, body):
        _write(self.root, ".claude/rules/cpp-example.md", body)

    def test_stale_and_untracked_register_entries_fail_by_name(self):
        self.rule(
            "## Detection\n\n```\n"
            "fleet-rules-sweep --glob 'src/*.cpp' --pattern 'BAD' .\n"
            "```\n\n## Live deviations\n\n"
            "- `src/stale.cpp`: tracked but clean.\n"
            "- `src/missing.cpp`: absent.\n"
        )
        _write(self.root, "src/stale.cpp", "GOOD\n")
        _track_fixture(self.root)
        result = _run(self.root)
        self.assertEqual(result.returncode, 1)
        self.assertIn("stale register entry: src/stale.cpp", result.stderr)
        self.assertIn("stale register entry is not tracked: src/missing.cpp", result.stderr)

    def test_zero_file_scope_is_an_error(self):
        self.rule(
            "## Detection\n\n```\n"
            "fleet-rules-sweep --glob 'absent/*.cpp' --pattern 'BAD' .\n"
            "```\n\n## Live deviations\n\n**None.**\n"
        )
        _track_fixture(self.root)
        result = _run(self.root)
        self.assertEqual(result.returncode, 1)
        self.assertIn("sweep error (exit 2)", result.stderr)

    def test_crashed_sweep_is_an_error(self):
        self.rule(
            "## Detection\n\n```\n"
            "fleet-rules-sweep --glob 'src/*.cpp' --pattern 'BAD' .\n"
            "```\n\n## Live deviations\n\n**None.**\n"
        )
        _write(self.root, "src/clean.cpp", "GOOD\n")
        _write(
            self.root,
            "scripts/fleet/fleet-rules-sweep",
            "raise RuntimeError('planted sweep crash')\n",
        )
        _track_fixture(self.root)
        result = _run(self.root)
        self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
        self.assertIn("sweep error (exit 1): invalid JSON output", result.stderr)

    def test_successful_sweep_reporting_zero_files_is_an_error(self):
        self.rule(
            "## Detection\n\n```\n"
            "fleet-rules-sweep --glob 'src/*.cpp' --pattern 'BAD' .\n"
            "```\n\n## Live deviations\n\n**None.**\n"
        )
        _write(
            self.root,
            "scripts/fleet/fleet-rules-sweep",
            "print('{\"files_scanned\": 0, \"hits\": []}')\n",
        )
        _track_fixture(self.root)
        result = _run(self.root)
        self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
        self.assertIn("sweep error (exit 0): swept zero files", result.stderr)

    def test_candidate_and_manual_markers_do_not_fail(self):
        self.rule(
            "## Detection\n\n"
            "<!-- rules-sweep: candidates -- requires human judgment -->\n"
            "```\n"
            "fleet-rules-sweep --glob 'src/*.cpp' --pattern 'BAD' .\n"
            "```\n\n"
            "<!-- rules-sweep: manual -- compares two generated file lists -->\n"
            "```\n"
            "fleet-rules-sweep --glob 'absent/*.cpp' --pattern 'BAD' . | sort\n"
            "```\n\n## Live deviations\n\n**None.**\n"
        )
        _write(self.root, "src/candidate.cpp", "BAD\n")
        _track_fixture(self.root)
        result = _run(self.root)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertIn("candidates: src/candidate.cpp", result.stdout)
        self.assertIn("1 manual fence(s)", result.stdout)

    def test_unknown_marker_is_an_error(self):
        self.rule(
            "<!-- rules-sweep: advisory -- not a supported kind -->\n"
            "```\n"
            "fleet-rules-sweep --pattern 'BAD' .\n"
            "```\n\n## Live deviations\n\n**None.**\n"
        )
        _track_fixture(self.root)
        result = _run(self.root)
        self.assertEqual(result.returncode, 1)
        self.assertIn("unknown rules-sweep marker 'advisory'", result.stderr)


@unittest.skipUnless(SUBJECT_EXISTS, "lint_rules_sweeps.py is not present")
class CommittedTree(unittest.TestCase):
    def test_real_tree_passes_with_registered_positive_fires(self):
        result = _run(REPO_ROOT)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        for line in result.stdout.splitlines():
            print(f"EVIDENCE: {line}")
        for rule in ("cpp-systems.md", "cpp-lua-enums.md", "engine-process-launches.md"):
            line = next(
                line for line in result.stdout.splitlines() if line.startswith(f"{rule}:")
            )
            registered_hits = int(line.rsplit(", ", 1)[1].split()[0])
            self.assertGreater(registered_hits, 0, line)


if __name__ == "__main__":
    unittest.main()
