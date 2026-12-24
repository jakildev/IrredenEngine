"""lint_comment_refs.py: comment detection per language family.

Hermetic: the scanner is pointed at a temporary tree."""
import importlib.util
import io
import re
import subprocess
import sys
import tempfile
import unittest
from contextlib import redirect_stderr, redirect_stdout
from pathlib import Path
from unittest.mock import patch

SUBJECT = Path(__file__).resolve().parents[2] / "lint_comment_refs.py"
if not SUBJECT.is_file():
    print("SKIP: lint_comment_refs.py subject absent", file=sys.stderr)
    sys.exit(3)

sys.path.insert(0, str(SUBJECT.parent))
_spec = importlib.util.spec_from_file_location("lint_comment_refs", SUBJECT)
lint = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(lint)


def lines(text, family):
    return [n for n, _ in lint.scan_text(text, family)]


class Tokenizer(unittest.TestCase):
    def test_slash_comments(self):
        self.assertEqual(lines("int x;  // #1234\n", "slash"), [1])
        self.assertEqual(lines("   /// #1234\n", "slash"), [1])
        self.assertEqual(lines("/* block\n   #1234 inside\n */ int y; // #5678\n", "slash"), [2, 3])
        self.assertEqual(lines("int x = 1234;\n#include \"a.hpp\" // #1234\n", "slash"), [2])

    def test_slash_strings_are_not_comments(self):
        self.assertEqual(lines('value = "#1234";\n', "slash"), [])
        self.assertEqual(lines('auto value = "// #1234";\n', "slash"), [])
        self.assertEqual(lines('auto s = "a\\"#1234"; int z;\n', "slash"), [])
        self.assertEqual(lines("char c = '\"'; // #999\n", "slash"), [1])
        self.assertEqual(lines("int a = 1'000'000; // #1234\n", "slash"), [1])
        self.assertEqual(lines("int n = 1'000; // #1234\n", "slash"), [1])
        self.assertEqual(lines("auto h = 0xFF'FF; char c = u8'x'; // #1234\n", "slash"), [1])
        self.assertEqual(lines("char c = L'/'; char d = '1'; // #1234\n", "slash"), [1])

    def test_slash_code_blanks_comments_and_literals(self):
        text = ("int n = 1'000; // views::chunk\n"
                "auto s = R\"(x)\" \"y\" 'z'; /* a\n b */ f();\n")
        code = lint.slash_code(text)
        self.assertEqual(len(code), len(text))
        rows = code.split("\n")
        self.assertEqual(rows[0].rstrip(), "int n = 1'000;")
        self.assertEqual(rows[1].split(), ["auto", "s", "=", ";"])
        self.assertEqual(rows[2].strip(), "f();")
        self.assertEqual(code.index("f();"), text.index("f();"))

    def test_slash_raw_strings(self):
        self.assertEqual(lines('auto s = R"lua(-- #1234 // #4321)lua";\n', "slash"), [])
        self.assertEqual(lines('auto s = R"(#1234)"; // #2222\n', "slash"), [1])
        self.assertEqual(lines('auto s = u8R"x(\n#1234\n)x"; int z;\n', "slash"), [])

    def test_python(self):
        self.assertEqual(lines("x = 1  # #1234\n", "python"), [1])
        self.assertEqual(lines("#1234: deferred\n", "python"), [1])
        self.assertEqual(lines('value = "#1234"\n', "python"), [])
        self.assertEqual(lines("s = 'it\\'s #1234'\n", "python"), [])
        self.assertEqual(lines('"""doc\n#1234 in a docstring\n"""\nx = 1\n', "python"), [2])
        self.assertEqual(lines("#!/usr/bin/env python3\nx = 1\n", "python"), [])

    def test_python_docstrings_are_comments(self):
        self.assertEqual(lines('"""#1234"""\n', "python"), [1], "module")
        self.assertEqual(lines('class C:\n    """#1234"""\n', "python"), [2], "class")
        self.assertEqual(lines('def f():\n    """#1234"""\n', "python"), [2], "function")
        self.assertEqual(lines('async def f():\n    """\n    #1234\n    """\n', "python"),
                         [3], "async function")
        self.assertEqual(lines("class C:\n    def f(self):\n        r'see #1234'\n",
                               "python"), [3], "any quoting, at any depth")
        self.assertEqual(lines('def f(): """#1234"""\n', "python"), [1])

    def test_python_strings_outside_docstring_position_are_values(self):
        self.assertEqual(lines('x = 1\n"""\n#1234\n"""\n', "python"), [])
        self.assertEqual(lines('def f():\n    pass\n    """#1234"""\n', "python"), [])
        self.assertEqual(lines('def f():\n    x = """#1234"""\n', "python"), [])
        self.assertEqual(lines('if x:\n    """#1234"""\n', "python"), [])

    def test_python_docstring_backtick_spans_are_quoted_examples(self):
        self.assertEqual(lines('"""Parses `#1234, #5678` and ``#4321``."""\n', "python"), [])
        self.assertEqual(lines('"""Parses `a` as in #1234."""\n', "python"), [1],
                         "only what sits between the backticks is exempt")
        self.assertEqual(lines('"""A stray ` tick.\n#1234\nAnother ` tick."""\n', "python"),
                         [2], "a span does not cross lines")
        self.assertEqual(lines("x = 1  # `#1234`\n", "python"), [1],
                         "a `#` comment has no exemption")

    def test_python_docstring_offsets_count_characters(self):
        text = 'def f(): "é — ü"; x = "#1234"\nclass C: "— —"; y = "#5678"  # #4321\n'
        self.assertEqual(lines(text, "python"), [2])
        self.assertEqual(lines('def é(): """— #1234"""\n', "python"), [1])
        self.assertEqual(lines('x = 1\r\ndef f():\r\n    """#1234"""\r\n', "python"), [3])

    def test_unparsed_python_reads_only_hash_comments(self):
        self.assertEqual(lines('"""#1234"""\ndef (:\n# #5678\n', "python"), [3])
        self.assertEqual(lines('"""#1234"""\n\0\n', "python"), [])

    def test_shell(self):
        self.assertEqual(lines("# see #1234\n", "shell"), [1])
        self.assertEqual(lines("echo hi  # #1234\n", "shell"), [1])
        self.assertEqual(lines("echo '#1234' # #4321\n", "shell"), [1])
        self.assertEqual(lines('x="a\\"#1234"\n', "shell"), [])
        self.assertEqual(lines("echo 'a\\' # #1234\n", "shell"), [1],
                         "a shell single quote takes no escapes")
        self.assertEqual(lines("x=$'a\\'b' # #1234\n", "shell"), [1],
                         "`$'...'` is the one single-quoted form that does")
        self.assertEqual(lines("url=https://h/pull#1234\n", "shell"), [],
                         "a `#` mid-word opens no comment")
        self.assertEqual(lines("echo \\#1234\n", "shell"), [])
        self.assertEqual(lines("x='\n#1234\n'\necho\n", "shell"), [],
                         "a shell quoted string spans lines")

    def test_shell_here_documents_are_not_comments(self):
        self.assertEqual(lines("cat <<'EOF'\n#1234\nEOF\n", "shell"), [])
        self.assertEqual(lines("cat <<EOF\n#1234\nEOF\necho done\n", "shell"), [])
        self.assertEqual(lines('cat <<"EOF"\n#1234\nEOF\n', "shell"), [])
        self.assertEqual(lines("\tcat <<-EOF\n\t#1234\n\tEOF\n", "shell"), [])
        self.assertEqual(lines("cmd <<A <<B\n#1111\nA\n#2222\nB\n", "shell"), [],
                         "two documents open on one line, bodies in order")
        self.assertEqual(lines('grep x <<< "$v" # #1234\n', "shell"), [1],
                         "`<<<` is a here-string, not a here-document")
        self.assertEqual(lines("n=$(( 1 << 3 ))\n# #1234\n3\n", "shell"), [2],
                         "an arithmetic left shift opens no here-document, so "
                         "it cannot swallow the lines after it")

    def test_shell_embedded_source_is_still_scanned(self):
        self.assertEqual(lines("python3 <<'PY'\n# see #1234\nPY\n", "shell"), [2])
        self.assertEqual(lines("python3 <<'PY'\nx = \"#1234\"\nPY\n", "shell"), [])
        self.assertEqual(lines("A=1 \\\n  python3 <<'PY'\n# #1234\nPY\n", "shell"), [3],
                         "the command word may sit on a continued line")
        self.assertEqual(
            lines("cat > s <<'EOF'\n#!/usr/bin/env bash\n# see #1234\nEOF\n", "shell"),
            [3], "a document whose body is a script declares itself by shebang")
        self.assertEqual(
            lines("cat > s.bat <<'EOF'\n@echo off\nrem #1234\nEOF\n", "shell"), [])
        self.assertEqual(lines("python3 -c '\n# see #1234\n'\n", "shell"), [2])
        self.assertEqual(lines("python3 -c '\nx = \"#1234\"\n'\n", "shell"), [])
        self.assertEqual(lines("python3 -c $'\n# see #1234\n'\n", "shell"), [2],
                         "bash and zsh quote an escaped program as `$'...'`")
        self.assertEqual(lines("python3 -c$'\n# see #1234\n'\n", "shell"), [2],
                         "the space before the program argument is optional")
        self.assertEqual(lines('python3 -c $"\n# see #1234\n"\n', "shell"), [2],
                         '`$"..."` is bash\'s other quoting prefix, and it '
                         "opens the program argument just the same")
        self.assertEqual(lines('sudo -u root python3 -c $"\n# see #1234\n"\n',
                               "shell"), [2],
                         "the prefix spelling survives an option-bearing "
                         "command prefix")
        self.assertEqual(lines("python3 script.py $'#1234'\n", "shell"), [],
                         "only the `-c` argument is source; an interpreter's "
                         "other `$'...'` arguments stay values")
        self.assertEqual(lines('python3 script.py $"#1234"\n', "shell"), [],
                         'the same boundary holds for `$"..."`')
        self.assertEqual(lines("msg='release #1234'\n", "shell"), [])
        self.assertEqual(lines("grep -c '#1234' f\n", "shell"), [],
                         "`-c` on a non-interpreter is not a program string")
        self.assertEqual(lines("python3 <<'PY'\n\"\"\"see #1234\"\"\"\nPY\n", "shell"), [2])
        self.assertEqual(lines("python3 -c '\ndef f():\n    \"see #1234\"\n'\n", "shell"),
                         [3])
        self.assertEqual(lines("cat <<'EOF'\n\"\"\"see #1234\"\"\"\nEOF\n", "shell"), [])

    def test_cmake(self):
        self.assertEqual(lines("set(X 1234) # #1234\n", "cmake"), [1])
        self.assertEqual(lines("set(message [=[\n#1234\n]=])\n", "cmake"), [],
                         "a bracket argument is a value, not a comment")
        self.assertEqual(lines('set(X "\n#1234\n")\n', "cmake"), [],
                         "a quoted argument spans lines")
        self.assertEqual(lines("#[[\nsee #1234 here\n]]\nset(X 1)\n", "cmake"), [2],
                         "a bracket comment is a comment for every line it spans")
        self.assertEqual(lines('#[[ note ]] set(X "#1234")\n', "cmake"), [],
                         "a bracket comment ends where its bracket does, so the "
                         "code after it on the same line is still code")

    def test_powershell(self):
        self.assertEqual(lines("$x = 1 # #1234\n", "powershell"), [1])
        self.assertEqual(lines("<#\nsee #1234 here\n#>\n$x = 1\n", "powershell"), [2],
                         "a block comment is a comment for every line it spans")
        self.assertEqual(lines('<# note #> $x = "#1234"\n', "powershell"), [],
                         "a block comment ends where `#>` does, so the code "
                         "after it on the same line is still code")
        self.assertEqual(lines('$t = @"\nhe said "#1234" here\n"@\n$x = 1\n',
                                "powershell"), [],
                         "a here-string is a value, not a comment, and an "
                         "unpaired quote inside it does not end it")
        self.assertEqual(lines("$t = @'\nit's #1234 here\n'@\n$x = 1\n",
                               "powershell"), [])

    def test_starlark_reads_as_python(self):
        self.assertEqual(lines('"""doc\n#1234\n"""\nx = 1\n', "python"), [2])
        self.assertEqual(lines("# #1234\nx = 1\n", "python"), [1])

    def test_dash(self):
        self.assertEqual(lines("local n = 1 -- #1234\n", "dash"), [1])
        self.assertEqual(lines("local n = 1234\n", "dash"), [])
        self.assertEqual(lines('local value = "-- #1234"\n', "dash"), [])
        self.assertEqual(lines("local s = [[\n#1234 long string\n]]\n", "dash"), [])
        self.assertEqual(lines("--[[ block\n#1234\n]] local q = 1\n", "dash"), [2])
        self.assertEqual(lines("--[==[ #1111 ]==] -- #2222\n", "dash"), [1])


class Families(unittest.TestCase):
    def test_every_supported_class_selects_a_family(self):
        expected = {
            "a.hpp": "slash", "a.cpp": "slash", "a.h": "slash", "a.cc": "slash",
            "a.c": "slash", "a.tpp": "slash", "a.inl": "slash",
            "engine/render/src/metal/metal_cocoa_bridge.mm": "slash",
            "a.glsl": "slash", "a.metal": "slash",
            "a.py": "python",
            "a.sh": "shell", "scripts/fleet/completions/fleet-run.bash": "shell",
            "scripts/fleet/completions/irreden-fleet.zsh": "shell",
            "a.ps1": "powershell", "a.cmake": "cmake", "x/CMakeLists.txt": "cmake",
            "a.bzl": "python", "BUILD.bazel": "python",
            "a.lua": "dash",
        }
        for rel, family in expected.items():
            self.assertEqual(lint.comment_family(rel), family, rel)

    def test_untyped_and_skipped_paths(self):
        for rel in ("docs/x.md", "a.png", "a.json", "a.yml",
                    "engine/render/third_party/x.cpp", "third_party/x.py",
                    "build/x.cpp", "engine/render/include/irreden/render/gl_wrap/x.h",
                    ".gitignore"):
            self.assertIsNone(lint.comment_family(rel), rel)


class ReferenceShape(unittest.TestCase):
    """A reference is `#` plus three or more digits, ending on a word
    boundary. The floor keeps ordinals out; the absent ceiling keeps the
    ratchet true after the tracker passes 9,999."""

    def test_references_longer_than_four_digits_count(self):
        text = "// see #1234\n// see #12345\n// see #123456\n"
        self.assertEqual(lines(text, "slash"), [1, 2, 3])

    def test_short_numbers_are_ordinals_not_references(self):
        text = "// Rule #5 applies\n// override #12 wins\n// invariant #1\n"
        self.assertEqual(lines(text, "slash"), [])

    def test_a_trailing_word_character_breaks_the_match_at_any_length(self):
        text = "// #1234abc\n// #12345abc\n// issue-12345\n"
        self.assertEqual(lines(text, "slash"), [])


class Scanning(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.root = Path(self.tmp.name)
        self.files = {}
        self.p = []
        for target, value in (("REPO", self.root),):
            patcher = patch.object(lint, target, value)
            patcher.start()
            self.p.append(patcher)
        patcher = patch.object(lint, "tracked_files", lambda: list(self.files))
        patcher.start()
        self.p.append(patcher)

    def tearDown(self):
        for patcher in self.p:
            patcher.stop()
        self.tmp.cleanup()

    def add(self, rel, text):
        path = self.root / rel
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(text)
        self.files[rel] = True

    def run_main(self, *argv):
        out, err = io.StringIO(), io.StringIO()
        with redirect_stdout(out), redirect_stderr(err):
            rc = lint.main(list(argv))
        return rc, out.getvalue(), err.getvalue()

    def test_extensionless_interpreter_files_are_scanned(self):
        self.add("engine/tools/bin/ir-build", "#!/usr/bin/env bash\nset -e # #1234\n")
        self.add("scripts/fleet/fleet-up", "#!/usr/bin/env python3\nx = '#1234'\n")
        self.assertEqual(lint.comment_family("engine/tools/bin/ir-build"), "shell")
        self.assertEqual(lint.comment_family("scripts/fleet/fleet-up"), "python")
        rc, out, _ = self.run_main()
        self.assertEqual(rc, 1)
        self.assertIn("engine/tools/bin/ir-build:2:", out)
        self.assertNotIn("fleet-up", out)

    def test_clean_tree_passes(self):
        self.add("engine/a.cpp", "int x = 1;  // a real contract note\n")
        rc, out, _ = self.run_main()
        self.assertEqual(rc, 0)
        self.assertIn("none above its budget", out)

    def test_new_reference_fails_and_names_the_line(self):
        self.add("engine/a.cpp", "int x = 1;\nint y = 2;  // added for #1234\n")
        rc, out, err = self.run_main()
        self.assertEqual(rc, 1)
        self.assertIn("engine/a.cpp:2:", out)
        self.assertIn("budget 0", out)
        self.assertIn(".claude/rules/comments.md", err)

    def test_retired_flags_are_rejected(self):
        for flag in ("--baseline", "--update-baseline"):
            with self.assertRaises(SystemExit):
                self.run_main(flag)

    def test_skipped_and_untyped_paths_are_ignored(self):
        self.add("engine/render/third_party/vendor.hpp", "// vendored #1234\n")
        self.add("docs/notes.md", "see #1234\n")
        self.add("engine/b.hpp", "// keeper\n")
        rc, out, _ = self.run_main()
        self.assertEqual(rc, 0)
        self.assertIn("0 reference line(s)", out)


class AgainstRef(unittest.TestCase):
    """`--against`: a real git repo, the base committed first and the head
    left in the working tree, as CI measures a merge commit against its first
    parent."""

    NEW_TEST = "scripts/fleet/tests/test_fleet_pr_body_lint.py"

    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.root = Path(self.tmp.name)
        self.p = []
        for target, value in (("REPO", self.root),):
            patcher = patch.object(lint, target, value)
            patcher.start()
            self.p.append(patcher)
        self.git("init", "-q")
        self.git("config", "user.email", "t@example.com")
        self.git("config", "user.name", "t")

    def tearDown(self):
        for patcher in self.p:
            patcher.stop()
        self.tmp.cleanup()

    def git(self, *args):
        return subprocess.run(["git", "-C", str(self.root), *args], check=True,
                              capture_output=True, text=True).stdout.strip()

    def write(self, files):
        for rel, text in files.items():
            path = self.root / rel
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(text)
        self.git("add", "-A")

    def commit_base(self, files):
        self.write(files)
        self.git("commit", "-qm", "base")
        return self.git("rev-parse", "HEAD")

    def run_main(self, *argv):
        out, err = io.StringIO(), io.StringIO()
        with redirect_stdout(out), redirect_stderr(err):
            rc = lint.main(list(argv))
        return rc, out.getvalue(), err.getvalue()

    @staticmethod
    def offenders(out, header):
        """The `-> file` summary paths printed under `header`."""
        lines = out.splitlines()
        rest = lines[lines.index(header) + 1:]
        end = next((i for i, line in enumerate(rest) if line in ("introduced:", "inherited:")),
                   len(rest))
        return [line.split("-> ", 1)[1].split(":", 1)[0]
                for line in rest[:end] if line.startswith("  -> ")]

    def inherited_base(self):
        """Two files already over budget on the base, one reference each."""
        files = {"engine/a.cpp": "int a;  // see #1111\n",
                 "engine/tools/bin/ir-tool": "#!/usr/bin/env bash\ntrue  # #2222\n"}
        return files, self.commit_base(files)

    def test_a_new_file_past_budget_0_is_introduced(self):
        files, base = self.inherited_base()
        self.write({**files, self.NEW_TEST: "# #3001\n# #3002\n# #3003\nx = 1\n"})
        rc, out, err = self.run_main("--against", base)
        self.assertEqual(rc, 1)
        self.assertEqual(self.offenders(out, "introduced:"), [self.NEW_TEST])
        self.assertIn(f"  -> {self.NEW_TEST}: 3 issue/PR reference(s) in comments, budget 0",
                      out)
        self.assertEqual(self.offenders(out, "inherited:"),
                         ["engine/a.cpp", "engine/tools/bin/ir-tool"])
        self.assertIn("beyond what", err)

    def test_inherited_offenders_alone_pass(self):
        files, base = self.inherited_base()
        self.write(files)
        rc, out, err = self.run_main("--against", base)
        self.assertEqual(rc, 0)
        self.assertEqual(self.offenders(out, "introduced:"), [])
        self.assertEqual(self.offenders(out, "inherited:"),
                         ["engine/a.cpp", "engine/tools/bin/ir-tool"])
        self.assertIn("engine/a.cpp:1: int a;  // see #1111", out)
        self.assertIn("2 inherited offender(s)", err)
        rc, _, _ = self.run_main()
        self.assertEqual(rc, 1, "without the flag the same tree is flat red")

    def test_one_more_reference_in_an_inherited_offender_is_introduced(self):
        files, base = self.inherited_base()
        self.write({**files, "engine/a.cpp": "int a;  // see #1111\nint b;  // #1112\n"})
        rc, out, _ = self.run_main("--against", base)
        self.assertEqual(rc, 1)
        self.assertEqual(self.offenders(out, "introduced:"), ["engine/a.cpp"])

    def test_the_ref_side_honours_its_own_skips_and_families(self):
        base = self.commit_base({"engine/render/third_party/v.hpp": "// #1234\n",
                                 "docs/notes.md": "see #1234\n"})
        self.assertEqual(lint.scan_ref(base)[0], {})

    def test_the_ref_scan_matches_the_working_tree_scan(self):
        self.inherited_base()
        self.assertEqual(lint.scan_ref("HEAD")[:2], lint.scan_tree())


class CommandWord(unittest.TestCase):
    """Only the command word decides whether a `-c` string or a here-document
    is interpreter source; interpreter-shaped arguments to another command
    are data."""

    def test_interpreter_named_as_an_argument_is_data(self):
        for line in ("echo python3 -c '# see #1234'\n",
                     "printf '%s' python3 -c '# #1234'\n",
                     "command echo python3 -c '# #1234'\n",
                     "echo bash <<'EOF'\n# #1234\nEOF\n",
                     "grep python3 -c '#1234' f\n"):
            self.assertEqual(lines(line, "shell"), [], line)

    def test_interpreter_as_the_command_word_is_source(self):
        for line in ("python3 -c '# #1234'\n",
                     "command python3 -c '# #1234'\n",
                     "/usr/bin/env python3 -c '# #1234'\n",
                     "FOO=1 python3 -u -c '# #1234'\n",
                     "x=1; python3 -c '# #1234'\n",
                     "echo hi | python3 -c '# #1234'\n",
                     "timeout 30 python3 -c '# #1234'\n",
                     "if true; then python3 -c '# #1234'; fi\n",
                     "sudo bash <<'EOF'\n# #1234\nEOF\n"):
            self.assertEqual(lines(line, "shell"), [1] if "EOF" not in line else [2], line)

    def test_prefix_option_operand_is_not_the_command_word(self):
        """A prefix option's separate operand reads as a command word unless it
        is consumed with its option, hiding the interpreter behind it."""
        for line in ("sudo -u root python3 -c '# #1234'\n",
                     "env -u FLEET_ROLE python3 -c '# #1234'\n",
                     "timeout -s KILL 30 python3 -c '# #1234'\n",
                     "xargs -E END python3 -c '# #1234'\n",
                     "sudo -u root bash <<'EOF'\n# #1234\nEOF\n"):
            self.assertEqual(lines(line, "shell"), [1] if "EOF" not in line else [2], line)

    def test_an_option_without_an_operand_consumes_nothing(self):
        """`-E` takes no operand and `--user=root` carries its own, so neither
        may swallow the interpreter that follows it."""
        for line in ("sudo -E python3 -c '# #1234'\n",
                     "sudo --user=root python3 -c '# #1234'\n"):
            self.assertEqual(lines(line, "shell"), [1], line)

    def test_the_word_after_a_consumed_operand_still_decides(self):
        """Consuming `-u root` reaches the command word, it does not assume the
        next interpreter-shaped word anywhere on the line is one."""
        self.assertEqual(lines("sudo -u root echo python3 -c '# #1234'\n", "shell"), [])

    def test_a_quoted_assignment_value_is_not_the_command_word(self):
        """A space inside an assignment value splits the word unless quoting is
        honoured, leaving the value's tail where the interpreter should be."""
        for line in ("FOO=\"x y\" python3 -c '# #1234'\n",
                     "FOO='x y' python3 -c '# #1234'\n",
                     "env FOO=\"x y\" python3 -c '# #1234'\n",
                     "FOO=\"a\\\" b\" python3 -c '# #1234'\n",
                     "sudo -u root FOO='x y' bash <<'EOF'\n# #1234\nEOF\n"):
            self.assertEqual(lines(line, "shell"), [1] if "EOF" not in line else [2], line)

    def test_a_continued_line_reaches_the_command_word(self):
        """Assignments continued onto the next line are an ordinary spelling of
        an interpreter here-document; the continuation the shell deletes must
        not read as a command word before the interpreter is reached."""
        self.assertEqual(
            lines("FOO=\"a b\" \\\n    python3 <<'PY'\n# #1234\nPY\n", "shell"), [3])

    def test_a_separator_inside_a_quoted_value_is_not_a_boundary(self):
        """A separator character the shell never acts on — quoted, or escaped —
        leaves one simple command whose command word is the interpreter. Read as
        a boundary it cuts the segment mid-value, so the command word is never
        reached and the source the interpreter runs goes unscanned."""
        for line in ("FOO=\"x; y\" python3 -c '# #1234'\n",
                     "FOO=\"x| y\" python3 -c '# #1234'\n",
                     "FOO=\"x& y\" python3 -c '# #1234'\n",
                     "FOO=\"x( y\" python3 -c '# #1234'\n",
                     "FOO=\"x{ y\" python3 -c '# #1234'\n",
                     "FOO=\"x$( y\" python3 -c '# #1234'\n",
                     "FOO=\"x` y\" python3 -c '# #1234'\n",
                     "FOO='x; y' python3 -c '# #1234'\n",
                     "env FOO=\"x; y\" python3 -c '# #1234'\n",
                     "FOO=a\\;b python3 -c '# #1234'\n",
                     "sudo -u root FOO='x| y' bash <<'EOF'\n# #1234\nEOF\n"):
            self.assertEqual(lines(line, "shell"), [1] if "EOF" not in line else [2], line)

    def test_an_unquoted_separator_is_still_a_boundary(self):
        """The control for the case above: honouring quoting may not cost the
        separators the shell does act on. One of those still ends the preceding
        simple command, so the command word is decided afresh after it — even
        where an earlier quoted separator was passed over."""
        self.assertEqual(lines("echo python3 -c 'a'; python3 -c '# #1234'\n", "shell"), [1])
        self.assertEqual(lines("echo \"a; b\" | python3 -c '# #1234'\n", "shell"), [1])

    def test_quoting_does_not_promote_data_to_source(self):
        """Reaching past a quoted value must stop at the command word all the
        same: an argument that merely looks like an assignment is not one."""
        for line in ("FOO=\"x y\" echo python3 -c '# #1234'\n",
                     "echo \"FOO=x y\" python3 -c '# #1234'\n",
                     "FOO=\"x; y\" echo python3 -c '# #1234'\n",
                     "echo \"FOO=x; y\" python3 -c '# #1234'\n"):
            self.assertEqual(lines(line, "shell"), [], line)


class RootFlag(unittest.TestCase):
    """`--root`: the script, run as a process from its own checkout, measures
    a foreign git tree and names nothing from the checkout holding it."""

    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.root = Path(self.tmp.name)
        self.git("init", "-q")
        self.git("config", "user.email", "t@example.com")
        self.git("config", "user.name", "t")
        (self.root / "src").mkdir()
        (self.root / "src" / "a.cpp").write_text("int x;\n")
        (self.root / "CLAUDE.md").write_text("".join(f"line {i}\n" for i in range(201)))
        self.git("add", "-A")
        self.git("commit", "-qm", "base")

    def tearDown(self):
        self.tmp.cleanup()

    def git(self, *args):
        subprocess.run(["git", "-C", str(self.root), *args], check=True,
                       capture_output=True)

    def run_lint(self, *argv):
        proc = subprocess.run([sys.executable, str(SUBJECT), "--root", str(self.root), *argv],
                              cwd=SUBJECT.parent, capture_output=True, text=True)
        return proc.returncode, proc.stdout, proc.stderr

    def add_reference(self):
        (self.root / "src" / "a.cpp").write_text("int x;  // see #1234\n")
        self.git("commit", "-qam", "head")

    def named_paths(self, out):
        return {m.group(1) for m in re.finditer(r"^\s*(?:-> )?([^\s:]+):", out, re.M)
                if m.group(1) not in ("introduced", "inherited")}

    def test_a_clean_foreign_tree_passes(self):
        rc, out, _ = self.run_lint()
        self.assertEqual(rc, 0)
        self.assertIn("ok: 0 reference line(s) across 0 file(s)", out)

    def test_the_foreign_offender_fails_and_is_the_only_path_named(self):
        self.add_reference()
        rc, out, _ = self.run_lint()
        self.assertEqual(rc, 1)
        self.assertIn("src/a.cpp:1: int x;  // see #1234", out)
        self.assertEqual(self.named_paths(out), {"src/a.cpp"})

    def test_against_reads_the_ref_from_the_foreign_tree(self):
        self.add_reference()
        rc, out, _ = self.run_lint("--against", "HEAD^")
        self.assertEqual(rc, 1)
        self.assertEqual(self.after(out, "introduced:"), "src/a.cpp:1: int x;  // see #1234")
        self.assertEqual(self.named_paths(out), {"src/a.cpp"})
        rc, out, _ = self.run_lint("--against", "HEAD")
        self.assertEqual(rc, 0)
        self.assertEqual(self.after(out, "inherited:"), "src/a.cpp:1: int x;  // see #1234")

    @staticmethod
    def after(out, header):
        lines = out.splitlines()
        return lines[lines.index(header) + 1]

    def test_a_root_that_is_not_a_directory_is_a_usage_error(self):
        proc =subprocess.run([sys.executable, str(SUBJECT), "--root",
                               str(self.root / "absent")], capture_output=True, text=True)
        self.assertEqual(proc.returncode, 2)
        self.assertIn("is not a directory", proc.stderr)


class Check07Scope(unittest.TestCase):
    """The executed ratchet and `simplify` Check 7 are the two halves of one
    rule, so they must cover the same population. Not hermetic by design: the
    drift this pins is between the real checker and the real check doc."""

    CHECK = (Path(__file__).resolve().parents[3]
             / ".claude/skills/simplify/checks/check-07-reference-comments.md")
    SKILL = (Path(__file__).resolve().parents[3]
             / ".claude/skills/simplify/SKILL.md")

    def setUp(self):
        if not self.CHECK.is_file():
            self.skipTest("check-07 doc absent")
        self.doc = self.CHECK.read_text()
        self.globs = re.findall(r"glob:\s*'([^']+)'", self.doc)
        self.assertTrue(self.globs, "the doc names no Grep glob")

    def test_every_family_extension_is_inside_the_check_glob(self):
        listed = set()
        for g in self.globs:
            m = re.search(r"\{([^}]*)\}", g)
            if m:
                listed.update("." + e.strip() for e in m.group(1).split(","))
        wanted = (lint.SLASH_COMMENT_EXTS | lint.PYTHON_EXTS
                  | lint.SHELL_COMMENT_EXTS | lint.POWERSHELL_COMMENT_EXTS
                  | lint.CMAKE_COMMENT_EXTS | lint.DASH_COMMENT_EXTS
                  | {Path(n).suffix for n in lint.CMAKE_COMMENT_NAMES})
        self.assertEqual(sorted(wanted - listed), [],
                         "a class the ratchet counts that Check 7 never greps")

    def test_the_glob_carries_a_marker_for_every_comment_syntax(self):
        pattern = re.search(r"pattern:\s*'([^']+)'", self.doc).group(1)
        for ext, marker in ((".lua", "--"), (".py", "#"), (".hpp", "//")):
            self.assertIn(marker, pattern,
                          f"{ext} is in the glob but its comment marker is not "
                          "in the pattern, so those files are swept blind")

    def test_extensionless_executables_have_a_glob_arm(self):
        arms = [g for g in self.globs if "{" not in g]
        uncovered = sorted(
            p for p in lint.tracked_files()
            if Path(p).suffix == "" and lint.comment_family(p)
            and not any(p.startswith(a.rstrip("*")) for a in arms))
        self.assertEqual(uncovered, [],
                         f"extensionless interpreter files outside {arms}")

    def test_both_halves_agree_on_what_a_reference_looks_like(self):
        """Scope parity has a second dimension: the same file classes counted
        against a different reference shape is the same hole in disguise."""
        pattern = re.search(r"pattern:\s*'([^']+)'", self.doc).group(1)
        doc_ref = re.compile(pattern[pattern.rindex("#"):].replace("[0-9]", r"\d"))
        for probe in ("#123", "#1234", "#12345", "#1234567",
                      "#1", "#12", "#1234abc", "#12345abc"):
            self.assertEqual(bool(doc_ref.search(probe)),
                             bool(lint.REF_RE.search(probe)),
                             f"Check 7 and the ratchet disagree on {probe}")

    def test_the_skill_index_row_defers_to_the_checker(self):
        if not self.SKILL.is_file():
            self.skipTest("SKILL.md absent")
        row = next(ln for ln in self.SKILL.read_text().splitlines()
                   if "check-07-reference-comments.md" in ln)
        self.assertIn("lint_comment_refs.py", row,
                      "the §2b trigger row re-enumerates the population "
                      "instead of deferring to the checker that defines it")


if __name__ == "__main__":
    unittest.main()
