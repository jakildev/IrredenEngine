#!/usr/bin/env python3
"""Hermetic coverage for the include-layering ratchet."""

import contextlib
import importlib.util
import io
import json
import os
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

SUBJECT = Path(__file__).resolve().parents[2] / "lint_include_layering.py"
if not SUBJECT.exists():
    print(f"SKIP: missing subject {SUBJECT}")
    raise SystemExit(3)

sys.path.insert(0, str(SUBJECT.parent))
spec = importlib.util.spec_from_file_location("lint_include_layering", SUBJECT)
lint = importlib.util.module_from_spec(spec)
sys.modules[spec.name] = lint
spec.loader.exec_module(lint)

LAYERS = {
    "layers": [
        {"name": "foundation", "ordered": True,
         "modules": ["engine/low", "engine/high"]},
        {"name": "prefab", "ordered": False,
         "modules": ["engine/prefabs/irreden/*"]},
        {"name": "composition", "ordered": False,
         "modules": ["engine/script", "engine", "glue"]},
        {"name": "app", "ordered": False,
         "modules": ["creations/**", "test", "tools", "engine/tools"]},
    ],
    "overrides": [
        {"module": "glue", "contains": "kHasLuaBinding",
         "globs": ["engine/prefabs/irreden/*/components/component_*_lua.hpp"]},
    ],
}


class IncludeLayeringTest(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.root = Path(self.temp.name)
        self.old = (lint.REPO, lint.LAYERS, lint.BASELINE)
        lint.REPO = self.root
        lint.LAYERS = self.root / "engine/layers.json"
        lint.BASELINE = self.root / "scripts/lint_include_layering_baseline.json"
        self.write("engine/layers.json", json.dumps(LAYERS))
        self.write("scripts/lint_include_layering_baseline.json",
                   json.dumps({"violations": {}, "orphans": []}))
        self.write("engine/low/include/irreden/low.hpp", "#pragma once\n")
        self.write("engine/high/src/main.cpp", "#include <irreden/low.hpp>\n")
        self.git("init", "-q")
        self.git("config", "user.email", "fixture@example.invalid")
        self.git("config", "user.name", "Fixture")
        self.git("add", ".")
        self.git("commit", "-qm", "base")

    def tearDown(self):
        lint.REPO, lint.LAYERS, lint.BASELINE = self.old
        self.temp.cleanup()

    def write(self, rel, text):
        path = self.root / rel
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(text)

    def git(self, *args):
        return subprocess.run(["git", "-C", str(self.root), *args],
                              check=True, capture_output=True, text=True).stdout

    def track(self):
        self.git("add", ".")

    def run_lint(self, *args):
        stdout, stderr = io.StringIO(), io.StringIO()
        with contextlib.redirect_stdout(stdout), contextlib.redirect_stderr(stderr):
            rc = lint.main(list(args))
        return rc, stdout.getvalue() + stderr.getvalue()

    def baseline_head(self):
        scan, _ = lint.scan(lint.working_texts(), lint.LayerMap(lint.load_layers()))
        self.write("scripts/lint_include_layering_baseline.json", json.dumps({
            "violations": dict(scan.violations), "orphans": sorted(scan.orphans)}))
        self.track()

    def test_clean_and_empty_listed_module(self):
        rc, out = self.run_lint()
        self.assertEqual(rc, 0, out)
        self.assertIn("files: 2", out)
        self.assertIn("0 pair(s)", out)

    def test_new_and_raised_edges_name_pair(self):
        self.write("engine/prefabs/irreden/render/a.hpp", "#pragma once\n")
        self.write("engine/high/src/main.cpp", "#include <irreden/render/a.hpp>\n")
        self.track()
        rc, out = self.run_lint()
        self.assertEqual(rc, 1)
        self.assertIn("engine/high -> engine/prefabs/irreden/render", out)
        self.baseline_head()
        self.write("engine/prefabs/irreden/render/b.hpp", "#pragma once\n")
        self.write("engine/high/src/main.cpp",
                   "#include <irreden/render/a.hpp>\n#include <irreden/render/b.hpp>\n")
        self.track()
        rc, out = self.run_lint()
        self.assertEqual(rc, 1)
        self.assertIn("baseline 1", out)

    def test_ordered_layer_and_orphan(self):
        self.write("engine/high/include/irreden/high.hpp", "#pragma once\n")
        self.write("engine/low/src/wrong.cpp", "#include <irreden/high.hpp>\n")
        self.track()
        rc, out = self.run_lint()
        self.assertEqual(rc, 1)
        self.assertIn("engine/low -> engine/high", out)
        self.write("engine/high/include/irreden/lost.hpp", "#pragma once\n")
        self.track()
        rc, out = self.run_lint()
        self.assertIn("orphan: engine/high/include/irreden/lost.hpp", out)

    def test_private_include_and_ambiguous_spelling(self):
        self.write("engine/high/src/private.hpp", "#pragma once\n")
        self.write("creations/demo/main.cpp", "#include <high/src/private.hpp>\n")
        self.track()
        rc, out = self.run_lint()
        self.assertEqual(rc, 1)
        self.assertIn("private/backend include", out)
        self.write("engine/low/include/irreden/dup.hpp", "#pragma once\n")
        self.write("engine/high/include/irreden/dup.hpp", "#pragma once\n")
        self.write("creations/demo/main.cpp", "#include <irreden/dup.hpp>\n")
        self.track()
        rc, out = self.run_lint()
        self.assertEqual(rc, 1)
        self.assertIn("ambiguous include", out)
        self.assertIn("engine/low/include/irreden/dup.hpp", out)
        self.assertIn("engine/high/include/irreden/dup.hpp", out)

    def test_quoted_include_prefers_sibling_over_roots(self):
        self.write("creations/demo/main.cpp", '#include "helpers.hpp"\n')
        self.write("creations/demo/helpers.hpp", "#pragma once\n")
        self.write("test/helpers.hpp", "#pragma once\n")
        self.track()
        rc, out = self.run_lint()
        self.assertEqual(rc, 0, out)
        self.assertNotIn("ambiguous include", out)

    def test_comment_markers_in_line_comments_do_not_hide_includes(self):
        self.write("engine/prefabs/irreden/render/a.hpp", "#pragma once\n")
        self.write(
            "engine/high/src/main.cpp",
            '// see engine/prefabs/*\n'
            'const char *url = "https://example.invalid/*";\n'
            "#include <irreden/render/a.hpp>\n"
            "/** trailing block */\n",
        )
        self.track()
        rc, out = self.run_lint()
        self.assertEqual(rc, 1)
        self.assertIn("engine/high -> engine/prefabs/irreden/render", out)

    def test_glue_requires_token_and_unplaced_directory_fails_closed(self):
        self.write("engine/script/include/irreden/script.hpp", "#pragma once\n")
        self.write("engine/prefabs/irreden/demo/components/component_bad_lua.hpp",
                   "#include <irreden/script.hpp>\n")
        self.write("creations/demo/main.cpp",
                   "#include <irreden/demo/components/component_bad_lua.hpp>\n")
        self.track()
        rc, out = self.run_lint()
        self.assertEqual(rc, 1)
        self.assertIn("engine/prefabs/irreden/demo -> engine/script", out)
        self.write("engine/new_module/main.cpp", "int main() {}\n")
        self.track()
        rc, out = self.run_lint()
        self.assertIn("unplaced engine directory: engine/new_module", out)

    def test_forwarder_shape_direction_and_orphan_exemption(self):
        self.write("engine/high/include/irreden/old.hpp",
                   "// DEPRECATED — use <irreden/low.hpp> instead.\n"
                   "#include <irreden/low.hpp>\n")
        self.track()
        rc, out = self.run_lint()
        self.assertEqual(rc, 0, out)
        self.assertIn("forwarding headers: 1", out)
        self.assertNotIn("orphan: engine/high/include/irreden/old.hpp", out)
        self.write("engine/low/include/irreden/bad.hpp",
                   "// DEPRECATED — use <irreden/high.hpp> instead.\n"
                   "#include <irreden/high.hpp>\n")
        self.write("engine/high/include/irreden/high.hpp", "#pragma once\n")
        self.write("engine/high/src/main.cpp",
                   "#include <irreden/low.hpp>\n#include <irreden/high.hpp>\n")
        self.track()
        self.baseline_head()
        rc, out = self.run_lint()
        self.assertEqual(rc, 1)
        self.assertIn("forwarding header must target a lower layer", out)

    def test_against_new_forwarding_use_is_introduced(self):
        self.write("engine/high/include/irreden/old.hpp",
                   "// DEPRECATED — use <irreden/low.hpp> instead.\n"
                   "#include <irreden/low.hpp>\n")
        self.write("creations/demo/main.cpp", "#include <irreden/old.hpp>\n")
        self.track()
        rc, out = self.run_lint("--against", "HEAD")
        self.assertEqual(rc, 1, out)
        self.assertIn("introduced:\nforwarding use: creations/demo/main.cpp", out)

    def test_against_untouched_forwarding_use_is_inherited(self):
        self.write("creations/demo/main.cpp", "#include <irreden/old.hpp>\n")
        self.track()
        self.git("commit", "-qm", "unresolved old spelling")
        self.write("engine/high/include/irreden/old.hpp",
                   "// DEPRECATED — use <irreden/low.hpp> instead.\n"
                   "#include <irreden/low.hpp>\n")
        self.track()
        self.baseline_head()
        rc, out = self.run_lint("--against", "HEAD")
        self.assertEqual(rc, 0, out)
        self.assertIn("inherited:\nforwarding use: creations/demo/main.cpp", out)

    PAIR = "engine/high -> engine/prefabs/irreden/render"

    def write_baseline(self, violations, orphans):
        self.write("scripts/lint_include_layering_baseline.json",
                   json.dumps({"violations": violations, "orphans": orphans}))
        self.track()

    def commit_baseline(self, violations, orphans):
        self.write_baseline(violations, orphans)
        self.git("commit", "-qm", "baseline")

    def notices(self, out):
        return [line for line in out.splitlines() if line.startswith("::notice")]

    def test_against_hand_added_orphan_prints_notice(self):
        self.write_baseline({}, ["engine/high/include/irreden/ghost.hpp"])
        rc, out = self.run_lint("--against", "HEAD")
        self.assertEqual(rc, 1, out)
        notices = self.notices(out)
        self.assertEqual(len(notices), 1, out)
        self.assertIn("engine/high/include/irreden/ghost.hpp", notices[0])

    def test_against_hand_raised_pair_count_prints_notice(self):
        self.write("engine/prefabs/irreden/render/a.hpp", "#pragma once\n")
        self.write("engine/prefabs/irreden/render/b.hpp", "#pragma once\n")
        self.write("engine/high/src/main.cpp",
                   "#include <irreden/render/a.hpp>\n#include <irreden/render/b.hpp>\n")
        self.track()
        self.commit_baseline({self.PAIR: 1}, [])
        self.write_baseline({self.PAIR: 2}, [])
        rc, out = self.run_lint("--against", "HEAD")
        self.assertEqual(rc, 0, out)
        notices = self.notices(out)
        self.assertEqual(len(notices), 1, out)
        self.assertIn(self.PAIR, notices[0])
        self.assertIn("1 -> 2", notices[0])

    def test_against_new_pair_reads_base_count_as_zero(self):
        self.write("engine/prefabs/irreden/render/a.hpp", "#pragma once\n")
        self.write("engine/high/src/main.cpp",
                   "#include <irreden/low.hpp>\n#include <irreden/render/a.hpp>\n")
        self.track()
        self.write_baseline({self.PAIR: 1}, [])
        rc, out = self.run_lint("--against", "HEAD")
        self.assertEqual(rc, 0, out)
        self.assertIn("0 -> 1", "\n".join(self.notices(out)))

    def test_against_lowered_baseline_prints_no_notice(self):
        self.commit_baseline({self.PAIR: 3}, ["engine/high/include/irreden/gone.hpp"])
        self.write_baseline({self.PAIR: 2}, [])
        rc, out = self.run_lint("--against", "HEAD")
        self.assertEqual(rc, 0, out)
        self.assertEqual(self.notices(out), [], out)

    def test_against_unchanged_baseline_prints_no_notice(self):
        self.commit_baseline({}, ["engine/high/include/irreden/gone.hpp"])
        rc, out = self.run_lint("--against", "HEAD")
        self.assertEqual(rc, 0, out)
        self.assertEqual(self.notices(out), [], out)

    def test_against_through_symlinked_repo_path(self):
        link = Path(self.temp.name + "-link")
        link.symlink_to(self.root, target_is_directory=True)
        self.addCleanup(link.unlink)
        lint.BASELINE = link / "scripts/lint_include_layering_baseline.json"
        rc, out = self.run_lint("--against", "HEAD")
        self.assertEqual(rc, 0, out)

    def test_stale_entries_and_shrink_only_update(self):
        self.write("scripts/lint_include_layering_baseline.json", json.dumps({
            "violations": {"engine/high -> engine/prefabs/irreden/render": 2},
            "orphans": ["engine/high/include/irreden/gone.hpp"]}))
        self.track()
        rc, out = self.run_lint()
        self.assertEqual(rc, 1)
        self.assertIn("stale edge", out)
        self.assertIn("stale orphan", out)
        rc, out = self.run_lint("--update-baseline")
        self.assertEqual(rc, 0, out)
        data = json.loads(lint.BASELINE.read_text())
        self.assertEqual(data, {"violations": {}, "orphans": []})

    def test_update_refuses_new_entries(self):
        self.write("engine/prefabs/irreden/render/a.hpp", "#pragma once\n")
        self.write("engine/high/src/main.cpp", "#include <irreden/render/a.hpp>\n")
        self.track()
        rc, out = self.run_lint("--update-baseline")
        self.assertEqual(rc, 1)
        self.assertIn("refused to add or raise", out)

    def test_update_retains_budget_when_count_rises(self):
        self.write("engine/prefabs/irreden/render/a.hpp", "#pragma once\n")
        self.write("engine/prefabs/irreden/render/b.hpp", "#pragma once\n")
        self.write("engine/high/src/main.cpp",
                   "#include <irreden/render/a.hpp>\n#include <irreden/render/b.hpp>\n")
        pair = "engine/high -> engine/prefabs/irreden/render"
        self.write("scripts/lint_include_layering_baseline.json", json.dumps({
            "violations": {pair: 1}, "orphans": []}))
        self.track()
        rc, out = self.run_lint("--update-baseline")
        self.assertEqual(rc, 1)
        self.assertIn("1 -> 2", out)
        data = json.loads(lint.BASELINE.read_text())
        self.assertEqual(data["violations"], {pair: 1})

    def test_zero_scope_and_malformed_layer_file_exit_two(self):
        for rel in ("engine/low/include/irreden/low.hpp", "engine/high/src/main.cpp"):
            os.remove(self.root / rel)
        self.git("add", "-u")
        rc, out = self.run_lint()
        self.assertEqual(rc, 2)
        self.assertIn("zero including files", out)
        self.write("engine/layers.json", "not json\n")
        rc, out = self.run_lint()
        self.assertEqual(rc, 2)
        self.assertIn("malformed layer file", out)

    def test_recursive_glob_matches_zero_directories(self):
        self.assertTrue(lint._glob(
            "engine/world/chunk_a.hpp", "engine/world/**/chunk_*.hpp"))


if __name__ == "__main__":
    unittest.main()
