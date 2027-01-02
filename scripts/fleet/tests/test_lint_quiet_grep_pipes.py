"""Test quiet-pipe detection and its shared lexer in lint_crlf_producers.py."""

import io
import re
import sys
import tempfile
import textwrap
import unittest
from contextlib import redirect_stderr, redirect_stdout
from pathlib import Path
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import lint_quiet_grep_pipes as lint

# Each place runs the command at `@`. At `%` Bash drops one level of backslashes first.
PLACES = {
    "substitution": ": $(@)",
    "quoted substitution": ': "$(@)"',
    "backquotes": ": `%`",
    "default": ": ${u:-$(@)}",
    "backquotes in a default": ": ${u:-`%`}",
    "backquotes in a quoted default": ': "${u:-`%`}"',
    "quotes in a default": ': ${u:-"$(@)"}',
    "quotes in a quoted default": ': "${u:-"$(@)"}"',
    "default in a default": ": ${u:-${u:-$(@)}}",
    "process substitution in a default": ": ${u:-<(@)}",
    "pattern": ": ${b//$(@)/x}",
    "arithmetic": ": $(( (1) + $(@) ))",
    "backquotes in arithmetic": ": $(( `%` + 1 ))",
    "arithmetic command": "(( $(@) + 1 ))",
    "arithmetic in a default": ": ${u:-$(( $(@) + 1 ))}",
    "subshell in a substitution": ": $((@); :)",
    "nested subshells": "((@); :)",
    "here-document": ": <<E\nit's \" $(@)\nE",
    "backquotes in a here-document": ": <<-E\n\t`%`\n\tE",
    "default in a here-document": ": <<E\n${u:-$(@)}\nE",
    "here-string": ": <<<$(@)",
    "arithmetic in an array": "a=($(( $(@) + 1 )))",
    "array": 'a=(case "$(@)" [[ x)',
    "test": "[[ a &&\n -n $(@) ]]",
    "case branch": "case x in y) : ;;\n x|z) @\n;; esac",
    "case after a keyword": "if :; then case x in x) @\n;; esac; fi",
    "case in a subshell": "(case x in x) @\n;; esac)",
    "function keyword": "function f { @\n}",
}
# What can stand before a command, with what closes it. Each is read as Bash's parser does.
PREFIXES = (
    ("time", ""), ("time -p", ""), ("time --", ""), ("time -p --", ""), ("! time -p", ""),
    ("time ! time", ""), ("if", "\nthen :; fi"), ("if :; then", "\nfi"),
    ("if :; then :; else", "\nfi"), ("if :; then :; elif", "\nthen :; fi"),
    ("if [[ a ]] then", "\nfi"), ("if ((1)) then", "\nfi"), ("if ((1))then", "\nfi"),
    ("if (:) then", "\nfi"), ("if { :; } then", "\nfi"), ("if case x in x) ;; esac then", "\nfi"),
    ("if if :; then :; fi then", "\nfi"), ("if for i in 1; do :; done then", "\nfi"),
    ("while", "\ndo :; done"), ("until", "\ndo :; done"), ("while :; do", "\ndone"),
    ("for i do", "\ndone"), ("for i\ndo", "\ndone"), ("for do do", "\ndone"),
    ("for in in case; do", "\ndone"), ("for case in x; do", "\ndone"), ("for ((;;)) do", "\ndone"),
    ("for ((;;)) {", "\n}"), ("select i do", "\ndone"), ("select i in case; do", "\ndone"),
    ("function f", ""), ("function f {", "\n}"), ("function f()", ""), ("f()", ""), ("coproc", ""),
    ("coproc N {", "\n}"), ("coproc N if", "\nthen :; fi"), ("case x in esac;", ""),
    ("case esac in esac;", ""), ("case x\nin\nx)", "\n;; esac"),
    ("case case in case)", "\n;; esac"), ("case x in x)", "\nesac"),
    ("case x in y) ;& case) ;; x)", "\n;; esac"), ("(\nin a;", "\n)"),
    ("case in in (in)", "\n;; esac"), ("case x in y|esac) ;; (esac) ;& x)", "\n;; esac"),
    ("case x in case) ;; [[) ;;& if|case) ;;\n{) ;; x)", "\n;; esac"),
    ("case x in @(case|y)) ;; x)", "\n;; esac"), ("case x in (x) (", "\n);; esac"),
    ("case x in (x) if [[ a ]] then", "\nfi;; esac"),
    ("echo case;", ""), ("echo [[ time -p case;", ""), ("a=(case [[);", ""), ("a=(\ncase [[);", ""),
    ("A=b case;", ""),
)
# Text that must neither end the construct around it nor hide the code after it.
DATA = (
    "'}'", '"}"', "')'", '")"', "'\"'", '"\'"', "\\\"", "\\'", "\\}", "\\)", "\\`", "'\\'",
    "$'\\''", "${u:-$'\\''}", "$$'a\\'",
    "${u:-'}'}", '${u:-"}"}', '"${u:-"}"}"', "${u:-\\}}", "${b%%'\\'}",
    "${b/\\}/)}", "${u:-(}", "${#b}", "$((1 + (2)))", "$(: ')')", "`: '}'`", "# it's ) `",
    "case", "[[", "esac", '"$$(x)"', "<<'D'\nit's $( `\nD", "<<D\nit's \\$( \\`\nD",
    "'echo x | grep -q x'",
)


def place(name, command):
    before, marker, after = re.split(r"([@%])", PLACES[name])
    if marker == "%":
        command = re.sub(r"[\\`$]", r"\\\g<0>", command)
    return before + command + after


def finding_lines(source):
    """Return the line of each hazard. Unread code shows as its message, never as a hit."""
    return [line if message == lint.QUIET_PIPE else message
            for line, message in lint.findings(source)]


class QuietGrepPipes(unittest.TestCase):
    def test_pipeline_forms(self):
        cases = {
            "printf and short flag": ("printf '%s' x | grep -q x", [2]),
            "echo and grouped flag": ("echo x | grep -Fxq x", [2]),
            "quiet long flag": ("printf x | grep --quiet x", [2]),
            "silent long flag": ("printf x | grep --silent x", [2]),
            "intermediate stage": ("echo x | sort | grep -q x", [2]),
            "multiple producers": ("printf x |\n  echo x |\n  grep -q x", [2, 3]),
            "pipe with stderr": ("echo x |& grep -q x", [2]),
            "command substitution": ('result="$(echo x | grep -q x)"', [2]),
            "backtick substitution": ('result="`echo x | grep -q x`"', [2]),
            "escaped quotes in quoted backquotes": (
                'v="`: \\"\'\\"\necho x | grep -q x`"', [3]),
            "escaped quote in backquotes": ('v=`: \\"\necho x | grep -q x`', [3]),
            "substitution in a default": ('v="${a:-$(echo x | grep -q x)}"', [2]),
            "code after a literal brace in an expansion": (
                'v="${a:+{\\"n\\"\\}}"\necho x | grep -q x', [3]),
            "code after an expansion with a brace group": (
                "v=${a:-$({ :; })}\necho x | grep -q x", [3]),
            "process substitution": ("cat <(echo x | grep -q x)", [2]),
            "producer line": ("if \\\n  printf x | grep -q x; then :; fi", [3]),
            "wrapper and quoted flag": ("builtin echo x | command /usr/bin/grep '-q' x", [2]),
            "timed producer": ("time echo x | grep -q x", [2]),
            "timed producer in POSIX format": ("time -p printf x | grep -q x", [2]),
            "timed producer after end of options": ("time -- echo x | grep -q x", [2]),
            "timed producer after both options": ("time -p -- echo x | grep -q x", [2]),
            "timed producer after keywords": ("if ! time -p echo x | grep -q x; then :; fi", [2]),
            "timed producer with assignment": ("time -p A=b echo x | grep -q x", [2]),
            "option before time's option": ("time -x echo x | grep -q x", []),
            "timed case": (
                "r=\"$(time -p case x in\n  x) printf x | grep -qx x;;\nesac)\"", [3]),
            "time as a program after a redirect": ("2>/dev/null time echo x | grep -q x", []),
            "timed wrapper": ("time -p command builtin printf x | grep -q x", [2]),
            "command then builtin": ("command builtin printf x | grep -q x", [2]),
            "builtin then command": ("builtin command echo x | grep -q x", [2]),
            "repeated wrappers": ("command command builtin builtin echo x | grep -q x", [2]),
            "wrapper options in a chain": (
                "command -p -pp -- builtin -- command -p echo x | grep -q x", [2]),
            "quoted wrappers": ("\\command \"builtin\" $'printf' x | grep -q x", [2]),
            "redirect inside a chain": (
                "command 2>/dev/null builtin 2> /dev/null echo x | grep -q x", [2]),
            "chain on producer line": (
                "time -p \\\n  command \\\n  builtin echo x | grep -q x", [4]),
            "chain before grep": ("echo x | command builtin command -p grep -q x", [2]),
            "wrapper that only describes": ("command -v echo | grep -q x", []),
            "wrapper that only describes grep": ("echo x | command -v grep -q", []),
            "describing wrapper in a chain": ("builtin command -pV echo | grep -q x", []),
            "option builtin does not take": ("builtin -p echo x | grep -q x", []),
            "wrapper around an assignment": ("command A=b echo x | grep -q x", []),
            "wrapper around an external producer": ("command builtin cat f | grep -q x", []),
            "wrapper with no operand": ("command | grep -q x", []),
            "producer run as a program": ("env printf x | grep -q x", []),
            "grep run by another program": ("echo x | env LC_ALL=C timeout 5 grep -q x", [2]),
            "grep replacing the shell": ("echo x | exec /usr/bin/grep -q x", [2]),
            "timed grep with an option": ("echo x | time -l grep -q x", [2]),
            "grep as an argument of a program env runs": (
                "echo x | env bash -c 'cat' grep -q", []),
            "grep as a variable env removes": ("echo x | env -u grep -- grep -qx x", [2]),
            "grep as a variable env removes before another program": (
                "echo x | env -u grep cat -q", []),
            "grep as an attached option value": ("echo x | env -ugrep cat -q", []),
            "option value after grouped flags": ("echo x | env -iu cat grep -q x", [2]),
            "long option with a value": ("echo x | env --unset cat grep -q x", [2]),
            "long option with an attached value": ("echo x | env --unset=cat grep -q x", [2]),
            "shortened long option": ("echo x | timeout --sig cat 5 grep -q x", [2]),
            "env with a lone dash": ("echo x | env - A=b grep -q x", [2]),
            "env with options after a lone dash": ("echo x | env - -u cat grep -q x", [2]),
            "env with an assignment of grep": ("echo x | env A=grep cat -q", []),
            "exec with a name": ("echo x | exec -cla cat grep -q x", [2]),
            "nice with a value": ("echo x | nice -n 5 grep -q x", [2]),
            "nice with a number": ("echo x | nice -5 grep -q x", [2]),
            "attached option value before grep": ("echo x | env -ucat grep -q x", [2]),
            "nohup before grep": ("echo x | nohup grep -q x", [2]),
            "env with a lone dash after end of options": ("echo x | env -- - grep -q x", [2]),
            "quiet flag after an operand": ("echo x | grep x -q", [2]),
            "nohup before another program": ("echo x | nohup cat grep -q", []),
            "stdbuf with a value": ("echo x | stdbuf -o L grep -q x", [2]),
            "time with an output file": ("echo x | time -o cat grep -q x", [2]),
            "timeout with options": ("echo x | timeout -k 1 -s grep 5 grep -q x", [2]),
            "timeout before another program": ("echo x | timeout 5 cat grep -q", []),
            "timeout with only a duration": ("echo x | timeout grep -q", []),
            "runner by path": ("echo x | /usr/bin/env -u cat /usr/bin/grep -q x", [2]),
            "runner around a wrapper": ("echo x | env command -p grep -q x", [2]),
            "runner around a wrapper that only describes": (
                "echo x | env command -v grep -q", []),
            "producer run by the time program": ("cat f | time -p echo x | grep -q x", []),
            "shortened quiet option": ("echo x | grep --qui x", [2]),
            "shortened option with a value": ("echo x | grep --reg --quiet", []),
            "binary option before quiet": ("echo x | grep --binary -q x", [2]),
            "context option before quiet": ("echo x | grep --context -qx x", [2]),
            "shortened context option before quiet": ("echo x | grep --cont -qx x", [2]),
            "attached context value before quiet": ("echo x | grep --context=1 -qx x", [2]),
            "separate context value before quiet": ("echo x | grep --context 1 -qx x", [2]),
            "group separator argument": ("echo x | grep -A 1 --group-separator -q x", []),
            "quiet flag after a group separator": (
                "echo x | grep -A 1 --group-separator -q -q x", [2]),
            "attached group separator": ("echo x | grep --group-separator=-- -q x", [2]),
            "shortened group separator": ("echo x | grep --group -q x", []),
            "option without a group separator": ("echo x | grep --no-group-separator -q x", [2]),
            "non-quiet grep run by another program": ("echo x | env -q grep x", []),
            "grep as an operand": ("echo x | cat grep -q", []),
            "redirect before grep": ("printf x | 2>/dev/null grep -qx x", [2]),
            "redirect before producer": ("2>/dev/null printf x | grep -q x", [2]),
            "detached operand before grep": ("echo x | 2> /dev/null grep -q x", [2]),
            "detached operand before producer": ("2> /dev/null echo x | grep -q x", [2]),
            "several leading redirects": ("echo x | 2>/dev/null 3>&1 grep -q x", [2]),
            "closed descriptor": ("2>&- echo x | 2>&- grep 3<&- -q x", [2]),
            "named descriptor": ("{fd}>/dev/null echo x | grep -q x", [2]),
            "redirect around assignment": ("2>/dev/null A=b echo x | A=b 2>&1 grep -q x", [2]),
            "redirect after keyword": ("if 2>/dev/null echo x | grep -q x; then :; fi", [2]),
            "redirect after wrapper": ("command 2>/dev/null echo x | grep -q x", [2]),
            "redirect on producer line": ("2>/dev/null \\\n  echo x | grep -q x", [3]),
            "redirect touching grep": ("printf x | grep>/dev/null -qx x", [2]),
            "redirect touching producer": ("printf>&2 x | grep -q x", [2]),
            "redirect touching flag": ("echo x | grep -q>/dev/null x", [2]),
            "input redirect touching grep": ("echo x | grep</dev/null -q x", [2]),
            "both streams touching grep": ("echo x | grep&>/dev/null -q x", [2]),
            "appended streams touching grep": ("echo x | grep&>>/dev/null -q x", [2]),
            "here-string touching grep": ("echo x | grep<<<x -q x", [2]),
            "touching redirects": ("echo x | 2>/dev/null>/dev/null grep -q x", [2]),
            "append with detached operand": ("echo x | 2>> /dev/null grep -q x", [2]),
            "append both with detached operand": ("echo x | &>> /dev/null grep -q x", [2]),
            "clobber before grep": ("printf x | 2>|/dev/null grep -qx x", [2]),
            "clobber with detached operand": ("echo x | >| /dev/null grep -q x", [2]),
            "clobber before producer": ("2>|/dev/null echo x | grep -q x", [2]),
            "clobber touching grep": ("echo x | grep>|/dev/null -q x", [2]),
            "pipe touching a finished redirect": ("echo x 2>&1|grep -q x", [2]),
            "escaped angle before pipe": ("echo \\>|grep -q x", [2]),
            "code after heredoc touching redirect": (
                "cat <<SH>/dev/null\ndata\nSH\necho x | grep -q x", [5]),
            "redirect operand touching external": ("cat>echo x | grep -q x", []),
            "redirect operand is not a command": ("2> echo cat x | grep -q x", []),
            "redirect before non-quiet grep": ("echo x | 2>/dev/null grep x", []),
            "process substitution operand": ("echo x | grep -f <(cat p) -q", [2]),
            "external producer": ("cat file | grep -q x", []),
            "external printf": ("/usr/bin/printf x | grep -q x", []),
            "grep is not last": ("printf x | grep -q x | cat", []),
            "here-string": ('grep -q x <<< "$(printf x)"', []),
            "redirected non-quiet grep": ("printf x | grep x >/dev/null", []),
            "end of options": ("printf x | grep -- '-q' --silent", []),
            "short pattern argument": ("printf x | grep -Fe -q", []),
            "attached short pattern": ("printf x | grep -Fe--quiet", []),
            "long pattern argument": ("printf x | grep --regexp --quiet", []),
            "attached long pattern": ("printf x | grep --regexp=--quiet", []),
            "attached long option argument": ("echo x | grep --include=-q x", []),
            "long pattern file argument": ("printf x | grep --file --silent", []),
            "pattern file argument": ("printf x | grep -f --silent", []),
            "file option followed by real flag": ("echo x | grep -f -q --quiet", [2]),
            "redirection operand": ("printf x | grep --regexp x > -q", []),
            "comment": ("# printf x | grep -q x", []),
            "quoted data": ("echo 'printf x | grep -q x'", []),
            "heredoc": ("cat <<'SH'\nprintf x | grep -q x\nSH", []),
        }
        for case, (source, lines) in cases.items():
            with self.subTest(case=case):
                self.assertEqual(finding_lines(f"set -euo pipefail\n{source}\n"), lines)

    def test_short_option_arguments(self):
        for flag in lint.GREP.short:
            with self.subTest(flag=flag):
                source = f"set -o pipefail\necho x | grep -{flag} -q x"
                self.assertEqual(finding_lines(source), [])
                self.assertEqual(finding_lines(f"{source} -q"), [2])
        self.assertEqual(lint.GREP.short, "ABCDdefm")

    def assert_reports_inside_and_after(self, code):
        source = f"set -o pipefail\n{code}\necho after | grep -q x\n"
        self.assertEqual(finding_lines(source),
                         [source[:source.index(word)].count("\n") + 1
                          for word in ("echo inside", "echo after")])

    def test_command_in_every_pair_of_places(self):
        for outer in PLACES:
            for inner in PLACES:
                with self.subTest(outer=outer, inner=inner):
                    nested = place(inner, "echo inside | grep -q x").replace("E", "INNER")
                    self.assert_reports_inside_and_after(place(outer, f"{nested}\n:"))

    def test_data_beside_a_command_in_every_place(self):
        for name in PLACES:
            for data in DATA:
                with self.subTest(place=name, data=data):
                    self.assert_reports_inside_and_after(
                        place(name, f": {data}\necho inside | grep -q x\n:"))

    def test_command_after_every_prefix(self):
        commands = ("echo inside | grep -q x",
                    "case x in\n x) echo inside | grep -q x\n;; esac",
                    "case x in (x) echo inside | grep -q x;; esac")
        for prefix, closer in PREFIXES:
            for command in commands:
                with self.subTest(prefix=prefix, command=command):
                    # Quotes, so that ending the substitution early hides the rest.
                    self.assert_reports_inside_and_after(
                        f": \"$({prefix} {command}{closer}\n)\"")

    def test_split_operator_is_reported(self):
        # Bash removes a backslash-newline, here `~`, before it reads the operator.
        for operator in ("$~(", "$~{", "$~'", '"$~(', "<~(", ">~(", "<~<", "<<~<", "<<~-", ">~>",
                         ">~|", ">~&", "&~&", "&~>", "|~|", "|~&", ";~;", ";~&", "(~(",
                         "${a:-<~(b)}"):
            with self.subTest(operator=operator):
                source = "true\n: " + operator.replace("~", "\\\n")
                self.assertIn((2, lint.UNREAD), lint.findings(source))
        for source in ("echo x | ~ grep x", "echo x |~ grep x", "echo $~HOME", "a ~&& b",
                       "${a:-<~b}", "cat <<'E'\n$~(\nE", "ec~ho x", ": '$~('"):
            with self.subTest(source=source):
                self.assertEqual(lint.findings(source.replace("~", "\\\n")), [])

    def test_pipefail_gate(self):
        cases = {
            "standalone option": ("set -o pipefail", [2]),
            "bundled option": ("set -euo pipefail", [2]),
            "option through wrappers": ("builtin command set -o pipefail", [2]),
            "another option": ("set -o errexit", []),
            "option of another command": ("run -o pipefail", []),
            "disabled option": ("set +o pipefail", []),
            "positional argument": ("set -- -o pipefail", []),
            "mentioned in data": ("echo 'set -o pipefail'", []),
            "commented out": ("# set -o pipefail", []),
            "no pipefail option": ("set -eu", []),
        }
        for case, (setup, lines) in cases.items():
            with self.subTest(case=case):
                self.assertEqual(finding_lines(f"{setup}\necho x | grep -q x\n"), lines)

    def test_cli_scans_both_roots(self):
        with tempfile.TemporaryDirectory() as directory:
            repo = Path(directory)
            script = repo / "scripts/fixture.sh"
            tool = repo / "engine/tools/bin/fixture"
            for path in (script, tool):
                path.parent.mkdir(parents=True, exist_ok=True)
                path.write_text("#!/usr/bin/env bash\nset -o pipefail\necho x | grep -q x\n",
                                encoding="utf-8")
            out, err = io.StringIO(), io.StringIO()
            linter = repo / "scripts/fleet/lint_quiet_grep_pipes.py"
            with patch.object(lint, "__file__", str(linter)):
                with redirect_stdout(out), redirect_stderr(err):
                    self.assertEqual(lint.main(), 1)
                    tool.write_text("#!/usr/bin/env bash\n", encoding="utf-8")
                    script.write_text("true\n", encoding="utf-8")
                    self.assertEqual(lint.main(), 0)
                    tool.unlink()
                    self.assertEqual(lint.main(), 2)
            for path in (script, tool):
                self.assertIn(f"{path.relative_to(repo).as_posix()}:3:", out.getvalue())
                root = path.parent.relative_to(repo).as_posix()
                self.assertIn(f"-- swept 1 Bash file(s) under {root}", err.getvalue())
            self.assertEqual(len(out.getvalue().splitlines()), 2)

    def test_heredoc_ends_where_bash_ends_it(self):
        cases = {
            "quoted angle": ("<<'END>MARK'", "END>MARK"),
            "double-quoted angle": ('<<"A<B"', "A<B"),
            "quoted blank and separators": ("<<'A ;|&)B'", "A ;|&)B"),
            "escaped angle": (r"<<A\>B", "A>B"),
            "escaped first letter": (r"<<\AB", "AB"),
            "partly quoted": ("""<<A'>'"<"B""", "A><B"),
            "quote inside other quotes": ('''<<"A'B"''', "A'B"),
            "escaped quote inside quotes": (r'<<"A\"B"', 'A"B'),
            "literal backslash in double quotes": (r'<<"A\B"', r"A\B"),
            "literal backslash in single quotes": (r"<<'A\'", "A\\"),
            "dollar quotes": ("<<$'A>B'", "A>B"),
            "dollar quotes with an escaped quote": (r"<<$'A\'B'", "A'B"),
            "hex escape": (r"<<$'EO\x46'", "EOF"),
            "octal escape": (r"<<$'\105OF'", "EOF"),
            "unicode escapes": (r"<<$'\u0045\U0000004fF'", "EOF"),
            "named escape": (r"<<$'A\tB'", "A\tB"),
            "control escape": (r"<<$'A\cIB'", "A\tB"),
            "unknown escape": (r"<<$'A\qB'", r"A\qB"),
            "translated quotes": ('<<$"A>B"', "A>B"),
            "continued line": ("<<A\\\nB", "AB"),
            "empty": ("<<''", ""),
            "redirect touching a quoted tag": ("<<'A>B'>/dev/null", "A>B"),
            "indented": ("<<- 'A>B'", "\tA>B"),
            "tag on continued lines": ("<<EOF", "E\\\nO\\\nF"),
            "tag after an escaped backslash": ("<<EOF", "x\\\\\nEOF"),
            "tag continued onto a data line": ("<<EOF", "x\\\nEOF\nit's\nEOF"),
            "continued lines in a quoted body": ("<<'EOF'", "EO\\\nF\nit's\nEOF"),
            "continued lines under an escaped tag": (r"<<\EOF", "EO\\\nF\nit's\nEOF"),
            "continued lines under a dollar-quoted tag": ("<<$'EOF'", "EO\\\nF\nit's\nEOF"),
            "indented tag on continued lines": ("<<-EOF", "\tEO\\\nF"),
            "indented tag that is data": ("<<A", "\tA\nit's\nA"),
        }
        for case, (redirect, rest) in cases.items():
            with self.subTest(case=case):
                # The apostrophe hides the last line from a lexer that ends the body early.
                head = f"set -o pipefail\ncat {redirect}\nit's\necho x | grep -q x\n{rest}\n"
                self.assertEqual(finding_lines(f"{head}echo x | grep -q x\n"),
                                 [head.count("\n") + 1])

    def test_unclosed_construct_is_reported(self):
        for opener in ("cat <<EOF", "v='", 'v="', "v=$'", "cat <<$'A", "v=$(", "v=`", "cat <(",
                       "v=${a", "v=$((", "((", "v=(", 'v="$(', 'v="${a', 'v="$(cat <<EOF', "(",
                       "case x in", "v=`'`", "v=${a:-`", 'v=${a:-"', "v=$(( `", "v=${ :; }"):
            with self.subTest(opener=opener):
                # No pipefail in view: the option could be set in the unread part.
                source = f"true\n{opener}\nset -o pipefail\n: | cat\n"
                self.assertEqual(lint.findings(source), [(2, lint.UNREAD)])
        nested = 'v="$(\ncat <<EOF\n)"\n'
        self.assertEqual(lint.findings(nested), [(2, lint.UNREAD)])

    def test_closed_constructs_at_the_end_are_read(self):
        for source in ("cat <<EOF\nx\nEOF", "v=''", 'v=""', "v=$'a'", "v=$(:)", "v=`:`",
                       "cat <(:)", "v=${a}", "v=$((1))", "((1))", "v=(a)", 'v="$(:)"'):
            with self.subTest(source=source):
                self.assertEqual(lint.findings(source), [])

    def test_data_and_following_command(self):
        source = textwrap.dedent("""\
            cat <<'SH'
            set -o pipefail
            echo x | grep -q x
            SH
            set -o pipefail
            echo x | grep -q x
            """)
        self.assertEqual(finding_lines(source), [6])


if __name__ == "__main__":
    unittest.main()
