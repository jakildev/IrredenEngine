"""Duplicate-function census, backend twins, baseline, and ref ratchet."""

import importlib.util
import io
import json
import subprocess
import sys
import tempfile
import unittest
from contextlib import redirect_stderr, redirect_stdout
from pathlib import Path
from unittest.mock import patch

SUBJECT = Path(__file__).resolve().parents[2] / "lint_duplicate_functions.py"
if not SUBJECT.is_file():
    print("SKIP: lint_duplicate_functions.py subject absent", file=sys.stderr)
    sys.exit(3)

sys.path.insert(0, str(SUBJECT.parent))
SPEC = importlib.util.spec_from_file_location("lint_duplicate_functions", SUBJECT)
lint = importlib.util.module_from_spec(SPEC)
sys.modules[SPEC.name] = lint
SPEC.loader.exec_module(lint)


def function(name, local="value", literal='"same"', lines=10):
    statements = [f"    int {local} = 0;"]
    statements.extend(f"    {local} += {index};" for index in range(lines - 2))
    statements.append(f"    return {local} + sizeof({literal});")
    return f"int {name}() {{\n" + "\n".join(statements) + "\n}\n"


class TempTree(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.root = Path(self.tmp.name)
        self.baseline = self.root / "scripts" / lint.BASELINE.name
        self.files = []
        self.patchers = [
            patch.object(lint, "REPO", self.root),
            patch.object(lint, "BASELINE", self.baseline),
            patch.object(lint, "tracked_files", lambda: list(self.files)),
        ]
        for patcher in self.patchers:
            patcher.start()

    def tearDown(self):
        for patcher in self.patchers:
            patcher.stop()
        self.tmp.cleanup()

    def add(self, rel, text):
        path = self.root / rel
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(text)
        if rel not in self.files:
            self.files.append(rel)

    def seed(self, entries):
        self.baseline.parent.mkdir(parents=True, exist_ok=True)
        self.baseline.write_text(json.dumps(entries))

    def run_main(self, *args):
        stdout, stderr = io.StringIO(), io.StringIO()
        with redirect_stdout(stdout), redirect_stderr(stderr):
            result = lint.main(list(args))
        return result, stdout.getvalue(), stderr.getvalue()


class Census(TempTree):
    def test_copied_cpp_function_fails_and_names_both_paths(self):
        body = function("copied")
        self.add("engine/a.cpp", body)
        self.add("tools/b.cpp", body)
        result, output, _ = self.run_main()
        self.assertEqual(result, 1)
        self.assertIn("engine/a.cpp:copied", output)
        self.assertIn("tools/b.cpp:copied", output)
        self.assertIn("read 2 C++, 0 GLSL and 0 Metal", output)

    def test_copied_glsl_function_fails(self):
        body = function("shade")
        self.add("engine/render/a.glsl", body)
        self.add("engine/render/b.glsl", body)
        result, output, _ = self.run_main()
        self.assertEqual(result, 1)
        self.assertIn("engine/render/a.glsl:shade", output)
        self.assertIn("engine/render/b.glsl:shade", output)

    def test_glsl_metal_pair_is_an_expected_twin(self):
        body = function("shade")
        self.add("engine/render/a.glsl", body)
        self.add("engine/render/a.metal", body)
        result, output, _ = self.run_main()
        self.assertEqual(result, 0)
        self.assertIn("skipped 1 backend twin(s)", output)
        self.assertIn("0 duplicate cluster(s)", output)

    def test_identifier_renamed_copy_is_blind(self):
        self.add("engine/a.cpp", function("first", "alpha"))
        self.add("tools/b.cpp", function("second", "beta"))
        result, output, _ = self.run_main()
        self.assertEqual(result, 1)
        self.assertIn("new blind cluster", output)

    def test_string_literals_are_not_blinded(self):
        self.add("engine/a.cpp", function("first", "alpha", '"left"'))
        self.add("tools/b.cpp", function("second", "beta", '"right"'))
        result, output, _ = self.run_main()
        self.assertEqual(result, 0)
        self.assertIn("0 duplicate cluster(s)", output)

    def test_zero_file_scope_exits_two(self):
        result, _, error = self.run_main()
        self.assertEqual(result, 2)
        self.assertIn("zero files", error)

    def test_raw_strings_and_preprocessor_alternatives_keep_braces_balanced(self):
        source = """int parse() {
#ifdef FIRST
    const char *text = R"tag({ not structure })tag";
#else
    const char *text = "}";
#endif
    return text[0];
}
"""
        functions, errors = lint.extract_functions("engine/a.cpp", source)
        self.assertEqual(errors, [])
        self.assertEqual([item.name for item in functions], ["parse"])


class Baseline(TempTree):
    def setUp(self):
        super().setUp()
        body = function("copy")
        self.add("engine/a.cpp", body)
        self.add("tools/b.cpp", body)
        clusters = lint.scan_tree()[0]
        self.entry = {
            "kind": clusters[0].kind,
            "count": clusters[0].count,
            "members": list(clusters[0].members),
        }

    def test_stale_entry_is_a_notice(self):
        self.seed([self.entry])
        self.add("tools/b.cpp", function("different", literal='"different"'))
        result, output, _ = self.run_main()
        self.assertEqual(result, 0)
        self.assertIn("stale baseline entry", output)

    def test_update_lowers_drops_and_never_raises(self):
        raised = {**self.entry, "count": 3}
        self.seed([raised])
        result, output, _ = self.run_main("--update-baseline")
        self.assertEqual(result, 0)
        self.assertIn("baseline updated", output)
        self.assertEqual(json.loads(self.baseline.read_text())[0]["count"], 2)

        self.add("test/c.cpp", function("copy"))
        before = self.baseline.read_text()
        result, _, error = self.run_main("--update-baseline")
        self.assertEqual(result, 1)
        self.assertIn("refused to add or raise", error)
        self.assertEqual(self.baseline.read_text(), before)

        self.add("tools/b.cpp", function("different", literal='"different"'))
        self.add("test/c.cpp", function("other", literal='"other"'))
        result, output, _ = self.run_main("--update-baseline")
        self.assertEqual(result, 0)
        self.assertIn("dropped 1 stale", output)
        self.assertEqual(json.loads(self.baseline.read_text()), [])

    def test_exact_to_blind_transition_matches_and_rewrites_kind(self):
        self.seed([self.entry])
        self.add("tools/b.cpp", function("copy", "renamed"))
        result, output, _ = self.run_main()
        self.assertEqual(result, 0)
        self.assertIn("within baseline", output)
        result, _, _ = self.run_main("--update-baseline")
        self.assertEqual(result, 0)
        self.assertEqual(json.loads(self.baseline.read_text())[0]["kind"], "blind")


class AgainstRef(TempTree):
    def setUp(self):
        super().setUp()
        subprocess.run(["git", "-C", str(self.root), "init", "-q"], check=True)
        subprocess.run(
            ["git", "-C", str(self.root), "config", "user.email", "test@example.com"],
            check=True,
        )
        subprocess.run(
            ["git", "-C", str(self.root), "config", "user.name", "test"], check=True
        )

    def git(self, *args):
        return subprocess.run(
            ["git", "-C", str(self.root), *args],
            check=True,
            capture_output=True,
            text=True,
        ).stdout.strip()

    def commit_base(self):
        self.seed([])
        self.git("add", "-A")
        self.git("commit", "-qm", "base")
        return self.git("rev-parse", "HEAD")

    def test_same_offender_is_inherited_but_an_added_copy_is_introduced(self):
        body = function("copy")
        self.add("engine/a.cpp", body)
        self.add("tools/b.cpp", body)
        base = self.commit_base()

        result, output, _ = self.run_main("--against", base)
        self.assertEqual(result, 0)
        self.assertIn("inherited:", output)

        self.add("test/c.cpp", body)
        result, output, _ = self.run_main("--against", base)
        self.assertEqual(result, 1)
        self.assertIn("introduced:", output)
        self.assertIn("::notice", output)

    def test_unreadable_ref_exits_two(self):
        self.add("engine/a.cpp", function("only"))
        self.commit_base()
        result, _, error = self.run_main("--against", "missing")
        self.assertEqual(result, 2)
        self.assertIn("cannot measure missing", error)


if __name__ == "__main__":
    unittest.main()
