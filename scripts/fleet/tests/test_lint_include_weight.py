"""Exercise the include budget through the CLI in a build-free repository."""

import json
import os
import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

SCRIPTS = Path(__file__).resolve().parents[2]
LINT = "lint_include_weight.py"
if not (SCRIPTS / LINT).exists():
    print(f"SKIP: missing subject {LINT}", file=sys.stderr)
    sys.exit(3)


class IncludeWeight(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        scripts = self.root / "scripts"
        scripts.mkdir()
        for name in (LINT, "lint_include_layering.py", "ratchet_against.py"):
            shutil.copy(SCRIPTS / name, scripts)
        self.baseline = scripts / "lint_include_weight_baseline.json"
        self.baseline.write_text(
            json.dumps(
                {
                    "engine/src/a.cpp": 3,
                    "engine/src/b.cpp": 5,
                    "engine/src/c.cpp": 1,
                    "test/c.cpp": 20,
                }
            )
        )
        (scripts / "lint_include_weight_table.json").write_text(
            json.dumps({"lib/": 3, "lib/heavy": 6, "other": 5})
        )
        self.write("engine/src/a.cpp", '#include "a.hpp"\n')
        self.write("engine/src/a.hpp", '#include "b.hpp"\n#include <lib/one>\n')
        self.write("engine/src/b.hpp", '#include "a.hpp"\n#include <lib/two>\n')
        self.write("engine/src/b.cpp", "#include <other>\n")
        self.write("engine/src/c.cpp", "")
        self.write("test/c.cpp", "")
        self.git("init", "-q")
        self.git("add", ".")
        self.git("-c", "user.name=t", "-c", "user.email=t@example.invalid", "commit", "-qm", "base")

    def git(self, *args):
        subprocess.run(["git", *args], cwd=self.root, check=True)

    def write(self, name, text):
        path = self.root / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(text)

    def lint(self, *args, code=0, tight="0", allow="0"):
        result = subprocess.run(
            [sys.executable, "scripts/" + LINT, *args],
            cwd=self.root,
            env=dict(os.environ, RATCHET_TIGHT_BASE=tight, RATCHET_ALLOW_BASELINE_RAISE=allow),
            capture_output=True,
            text=True,
        )
        self.assertEqual(result.returncode, code, result.stdout + result.stderr)
        return result.stdout

    def test_cycle_and_shared_prefix_count_once(self):
        self.assertIn("0 sources raised", self.lint())
        self.write("engine/src/b.hpp", "#include <lib/heavy>\n")
        self.assertIn("a.cpp: 9 kB > 3 kB", self.lint(code=1))
        self.assertIn("includes: lib/heavy", self.lint("--against", "HEAD", code=1))

    def test_lower_and_grow_first_party(self):
        self.write("engine/src/a.hpp", "// hi\n" * 50)
        self.assertIn("::notice file=engine/src/a.cpp", self.lint("--against", "HEAD"))
        self.lint("--update-baseline")
        self.assertEqual(json.loads(self.baseline.read_text())["engine/src/a.cpp"], 0)

    def test_missing_even_in_unreached_header(self):
        self.write("engine/src/b.hpp", "#include <unknown.h>\n")
        self.write("engine/src/a.cpp", "")
        self.assertIn("missing weight: unknown.h", self.lint(code=1))

    def test_missing_weight_on_the_base_is_inherited(self):
        self.write("engine/src/c.cpp", "#include <unknown.h>\n")
        self.git("-c", "user.name=t", "-c", "user.email=t@example.invalid", "commit", "-aqm", "add")
        out = self.lint("--against", "HEAD")
        self.assertIn("inherited missing weight: unknown.h", out)
        self.assertIn("0 sources raised", out)
        self.assertIn("missing weight: unknown.h", self.lint(code=1))

    def test_missing_weight_added_by_the_change_fails(self):
        self.write("engine/src/c.cpp", "#include <unknown.h>\n")
        self.git("-c", "user.name=t", "-c", "user.email=t@example.invalid", "commit", "-aqm", "add")
        self.write("engine/src/b.cpp", "#include <added.h>\n")
        out = self.lint("--against", "HEAD", code=1)
        self.assertIn("inherited missing weight: unknown.h\nmissing weight: added.h\n", out)

    def test_new_source_inherits_nearest_subtree_maximum(self):
        for name in ("engine/src/new.cpp", "engine/src/sub/new.cpp", "engine/sibling/new.cpp"):
            self.write(name, "#include <other>\n")
            self.git("add", name)
            self.lint()
            self.write(name, "#include <lib/heavy>\n")
            self.assertIn(f"{name}: 6 kB > 5 kB", self.lint(code=1))
            self.write(name, "#include <other>\n")
        self.lint("--update-baseline")
        self.assertEqual(len(json.loads(self.baseline.read_text())), 4)

    def test_target_specific_headers(self):
        for root, header in (
            ("creations/demos/lighting", "common/lighting_demo_scene.hpp"),
            ("creations/demos", "collision_overlap_demo/playground_hits.hpp"),
            ("engine/render/src/metal", "metal_library.hpp"),
        ):
            with self.subTest(header=header):
                self.write(f"{root}/{header}", "#include <lib/heavy>\n")
                self.write("engine/src/a.cpp", f'#include "{header}"\n')
                self.git("add", f"{root}/{header}")
                self.assertIn("a.cpp: 6 kB > 3 kB", self.lint(code=1))

    def test_tightening_preserves_borrowed_budget(self):
        new = "engine/src/sub/new.cpp"
        donor = "engine/src/b.cpp"
        self.write(new, "#include <other>\n")
        self.git("add", new)
        self.git("-c", "user.name=t", "-c", "user.email=t@example.invalid", "commit", "-qm", "add")
        self.write(donor, "")
        for deleted in (False, True):
            with self.subTest(deleted=deleted):
                if deleted:
                    self.git("rm", "-qf", donor)
                self.lint("--update-baseline")
                self.assertNotIn(new, json.loads(self.baseline.read_text()))
                self.lint()
                self.lint("--against", "HEAD", tight="1")
        self.write(new, "")
        self.lint("--update-baseline")
        self.assertNotIn(donor, json.loads(self.baseline.read_text()))

    def test_tight_base_and_owner_override(self):
        self.write("test/c.cpp", "#include <other>\n")
        self.assertIn("5 kB > 0 kB", self.lint("--against", "HEAD", tight="1", code=1))
        self.lint("--against", "HEAD", tight="1", allow="1")


if __name__ == "__main__":
    unittest.main()
