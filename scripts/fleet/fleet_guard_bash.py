"""Policy for the PreToolUse Bash guard; the `fleet-guard-bash` shim is its caller.

Reads the hook JSON on stdin and prints a `hookSpecificOutput` deny when a
simple command in `tool_input.command` matches a rule in `RULES`. Anything
else prints nothing.

The guard is a seatbelt against an agent's mistake, not a security boundary
(server-side branch protection is the boundary). Two invariants follow, and
every function here keeps them:

  * A deny needs a positive match. Text only the shell knows (an expansion in
    a refspec, a directory behind a variable), a branch an earlier command on
    the same line may have changed, and a command line the splitter cannot
    read are all allowed.
  * The hook never blocks a tool call by failing. Every internal failure exits
    0 with no output and appends one line to the guard log.
"""
import json
import os
import re
import sys
import threading
import time
from collections import namedtuple

PROTECTED_BRANCHES = frozenset({"master", "main"})

# Lowercased `owner/name`. Keep in sync with fleet_runtime.REPO_SLUGS; the
# suite compares the two.
FLEET_REPOS = frozenset({"jakildev/irredenengine", "jakildev/irreden"})

LOOKUP_TIMEOUT_S = 3.0
# For the whole process. Several times one lookup's timeout, so a single slow
# lookup ends through LOOKUP_TIMEOUT_S and still yields a verdict; past this
# the process exits 0 with no output, whatever it was doing.
DEADLINE_S = 10.0

# argv prefix of the read-only git lookups. The suite swaps in a stub.
GIT_ARGV = ["git"]

_ASK_HUMAN = (
    "if the human asked for this exact command, they can run it themselves with the ! prefix."
)
PUSH_REASON = (
    "fleet-guard-bash: this pushes to a protected branch of a fleet repository. "
    "Push a feature branch and open a PR through the commit-and-push skill instead; "
    + _ASK_HUMAN
)
MERGE_REASON = (
    "fleet-guard-bash: agents never merge here; the human merges. "
    "Leave the PR open for review; " + _ASK_HUMAN
)
API_WRITE_REASON = (
    "fleet-guard-bash: this writes to a branch or to its protection through the GitHub API, "
    "which skips review. Open a PR through the commit-and-push skill and let the human "
    "merge it; " + _ASK_HUMAN
)
SKIP_HOOKS_REASON = (
    "fleet-guard-bash: this skips the repository's git hooks. "
    "Fix what the hook reports and rerun without the bypass; " + _ASK_HUMAN
)
COMMIT_REASON = (
    "fleet-guard-bash: this commits on a protected branch of a fleet repository. "
    "Commit on a feature branch and open a PR through the commit-and-push skill instead; "
    + _ASK_HUMAN
)
LEAVE_WORKTREE_REASON = (
    "fleet-guard-bash: this moves the session out of the pane's worktree to %s, where every "
    "later call would run. Use `git -C <path>`, an absolute path, or a subshell "
    "`(cd <dir> && ...)` instead."
)
THREAD_READ_REASON = (
    "fleet-guard-bash: this prints a thread's comments or reviews as every account wrote "
    "them, an account outside the repository included. Read the thread with "
    "`fleet-pr comments <N>` or `fleet-issue view <N>` instead; " + _ASK_HUMAN
)


# ----------------------------------------------------------------------
# Splitting a command line into simple commands
# ----------------------------------------------------------------------
class Unparseable(Exception):
    """The command line cannot be split with confidence, so the caller allows it."""


# Stands in for text only the shell knows: an expansion or a substitution. A
# word that contains it never equals a literal the rules look for.
_DYN = "\0"

_NAME_RE = re.compile(r"[A-Za-z_][A-Za-z0-9_]*")
_ASSIGNMENT_RE = re.compile(r"([A-Za-z_][A-Za-z0-9_]*)\+?=")
_PLAIN_RE = re.compile(r"""[^ \t\r\n;|&()<>\\'"`$]+""")
_PARENS_RE = re.compile(r"(?:[ \t\r]|\\\n)*\([ \t\r]*\)")
_DQ_STOP_RE = re.compile(r'["\\`$]')
_ANSI_C_ESCAPES = {"n": "\n", "t": "\t", "\\": "\\", "'": "'", '"': '"'}

_MAX_NESTING = 8

_COMPOUND_OPENERS = frozenset({"{", "case", "for", "if", "select", "until", "while"})
_COMPOUND_CLOSERS = frozenset({"}", "done", "esac", "fi"})
# `time` is a keyword, so a compound command may follow it and its options.
_COMPOUND_JOINTS = frozenset({"!", "do", "elif", "else", "then", "time", "-p", "--"})


class _Word(str):
    """One shell word with its quoting removed, and what the quoting said about it.

    `bare` counts the leading characters written without quotes or expansions.
    `reserved` is whether the shell would look the word up as a keyword: it is
    all bare, and no assignment or redirection precedes it in its command.
    `body` is set on the word that stands for a whole function definition: the
    source of the function it names.
    """

    bare = 0
    reserved = False
    body = None


# One layer of shell variables. `values` maps a tracked variable's name to its
# value, None once it is unset. `of_call` is True for the locals of a function
# call and False for the shell's own variables and for a command's assignments.
_Layer = namedtuple("_Layer", "values of_call")


class _Shell(namedtuple("_Shell", "cwd layers functions exported running options stacked")):
    """What decides where `cd` goes; every change makes a new one.

    `cwd` is None when unknown. `layers` holds the two variables `cd` reads, the
    shell's own first and the innermost scope last: a name means the last layer
    that has it. `functions` maps a name to its source, and `exported` holds the
    names child shells inherit. `running` is the source of every function being
    called, outermost first. `options` holds the `_SCOPE_OPTIONS` that are on.
    `stacked` is whether the line may have put an entry on the directory stack,
    which is empty when a shell starts.
    """

    __slots__ = ()

    @classmethod
    def fresh(cls, cwd, home, cdpath):
        return cls(cwd, (_Layer({"HOME": home, "CDPATH": cdpath}, False),), {}, frozenset(), (),
                   frozenset(), False)

    def holder(self, name):
        """The index of the layer `name` is read from and written to."""
        return max((at for at, layer in enumerate(self.layers) if name in layer.values), default=0)

    def value(self, name):
        return self.layers[self.holder(name)].values.get(name)

    def _with_values(self, at, values):
        layer = self.layers[at]._replace(values=values)
        return self._replace(layers=(*self.layers[:at], layer, *self.layers[at + 1:]))

    def put(self, name, value, at=None):
        """Set `name` in layer `at`, by default the one that holds it."""
        at = self.holder(name) if at is None else at
        return self._with_values(at, {**self.layers[at].values, name: value})

    def drop(self, name, at):
        """Remove `name` from layer `at`, which uncovers the value under it."""
        values = self.layers[at].values
        return self._with_values(at, {key: values[key] for key in values if key != name})

    def unset(self, name):
        """Unset `name` where it is held.

        A local stays unset until its function returns. A caller's local does
        so only under `localvar_unset`; without it, the value under it shows.
        """
        at = self.holder(name)
        stays = "localvar_unset" in self.options and self.layers[at].of_call
        if stays or at in (0, self.call_layer()):
            return self.put(name, None, at)
        return self.drop(name, at)

    def call_layer(self):
        """The index of the running function's own layer; 0 outside a function.

        The layer under it holds the assignments before the call.
        """
        return max((at for at, layer in enumerate(self.layers) if layer.of_call), default=0)

    def enter(self, of_call=False):
        return self._replace(layers=(*self.layers, _Layer({}, of_call)))

    def leave_to(self, outer):
        """This shell once the layers entered since `outer` are gone."""
        return self._replace(layers=self.layers[:len(outer.layers)], running=outer.running)


class _Scope:
    """Where the command list being read stands, for telling which commands run in a subshell.

    A `|` or `&` after a compound command, and a `&` after an `&&`/`||` list,
    put commands already recorded into a subshell, so the scope remembers
    where each began: the index of its first command and the shell's state there.
    """

    __slots__ = ("top_level", "and_or", "compounds")

    def __init__(self, top_level, index, shell):
        self.top_level = top_level
        self.and_or = (index, shell)
        self.compounds = []  # (index, shell, separator before it, enclosing and_or)


class _Splitter:
    """Splits one shell command line into simple commands.

    Models what decides where a command starts and what its words are:
    quoting, separators, redirections, here-documents, comments, and the
    constructs that nest a command list (`( )`, `$( )`, backticks, `<( )`).
    A here-document body and an array literal are data. Anything left
    unbalanced raises Unparseable instead of guessing.
    """

    def __init__(self, text):
        self.text = text
        self.end = len(text)
        self.pos = 0
        # [words, _Shell it runs in, whether that is the shell that reads the line],
        # substitutions before their command
        self.commands = []
        self.after = None  # the _Shell the line leaves behind
        self.heredocs = []  # (delimiter, strip_tabs) still waiting for a body

    def split(self, shell):
        self.after = self._list(shell, None)
        return self.commands

    def _peek(self, offset=0):
        index = self.pos + offset
        return self.text[index] if index < self.end else ""

    def _blanks(self):
        while self.pos < self.end:
            ch = self.text[self.pos]
            if ch in " \t\r":
                self.pos += 1
            elif ch == "\\" and self.text.startswith("\n", self.pos + 1):
                self.pos += 2
            else:
                return

    def _list(self, shell, closer, one_compound=False):
        """Read commands up to `closer` (`)`, a backtick, or None for the end of the text).

        Returns the _Shell they leave behind. With `one_compound`, stops after
        the first compound command instead, at whatever follows it.
        """
        words, before, grouped, keywords = [], "", False, True
        scope = _Scope(closer is None, len(self.commands), shell)
        while True:
            self._blanks()
            ch = self._peek()
            if not ch or ch == closer:
                if closer and not ch:
                    raise Unparseable("unterminated " + closer)
                shell = self._finish(words, before, "", shell, scope)
                if not one_compound:
                    self.pos += len(ch)
                elif scope.compounds:
                    raise Unparseable("unterminated function body")
                return shell
            if ch == "#":
                newline = self.text.find("\n", self.pos)
                self.pos = self.end if newline < 0 else newline
                continue
            follows = self.pos
            after = self._separator()
            if after:
                # A newline right after an operator continues the list.
                if words or grouped or after != "\n":
                    shell = self._finish(words, before, after, shell, scope)
                    if one_compound and not scope.compounds:
                        self.pos = follows
                        return shell
                    words, before, grouped, keywords = [], after, False, True
                if after == "\n":
                    self._heredoc_bodies()
                continue
            if ch == "(":
                self.pos += 1
                self._list(shell, ")")
                grouped = True
                continue
            if self._redirection(shell, closer):
                keywords = False
                continue
            word = self._word(shell, closer)
            if word is None:
                raise Unparseable("unexpected " + repr(ch))
            if word.isdigit() and self._peek() in ("<", ">"):
                continue  # the descriptor number of a redirection
            word.reserved = keywords and word.bare == len(word)
            keywords = keywords and not _assignment(word)
            words.append(word)
            name = self._function_header(words)
            if name:
                del words[-2 if words[-2:-1] == ["function"] else -1:]
                words.append(self._definition(name, shell, closer))

    def _function_header(self, words):
        """The name of the function whose definition `words` starts, or None.

        Consumes the parentheses after the name. The shell wants the name bare.
        """
        parens = _PARENS_RE.match(self.text, self.pos)
        if not parens and words[-2:-1] != ["function"]:
            return None
        rest, assignments = _strip_prefix(words)
        if rest[:1] == ["function"] and rest[0].reserved:
            rest = rest[1:]
        if assignments or len(rest) != 1 or rest[0].bare < len(rest[0]):
            return None
        if parens:
            self.pos = parens.end()
        return rest[0]

    def _definition(self, name, shell, closer):
        """Read a function's body, which runs nothing yet; return the word for the definition."""
        start = self.pos
        kept, self.commands = self.commands, []
        # Only a backtick can end the text around the body; a `)` in it may end a `case` pattern.
        self._list(shell, closer if closer == "`" else None, one_compound=True)
        self.commands = kept
        definition = _Word(name)
        definition.body = self.text[start:self.pos]
        return definition

    def _separator(self):
        """Consume the command separator at the cursor and return it, or "" for none."""
        ch, following = self._peek(), self._peek(1)
        if ch in ("\n", ";", ")"):
            self.pos += 1
            return ch
        if ch == "&":
            if following == ">":
                return ""
            self.pos += 2 if following == "&" else 1
            return "&&" if following == "&" else "&"
        if ch == "|":
            self.pos += 2 if following in ("|", "&") else 1
            return "||" if following == "|" else "|"
        return ""

    def _finish(self, words, before, after, shell, scope):
        """Record one simple command; return the _Shell the commands after it run in."""
        for word in words:
            if not word.reserved:
                break
            if word in _COMPOUND_OPENERS:
                here = (len(self.commands), shell)
                scope.compounds.append((*here, before, scope.and_or))
                scope.and_or = here
                before = ""
            elif word in _COMPOUND_CLOSERS and scope.compounds:
                start, outside, before, scope.and_or = scope.compounds.pop()
                if "|" in (before, after):
                    self._detach(start)
                    shell = outside
            elif word not in _COMPOUND_JOINTS:
                break
        if words:
            piped = "|" in (before, after)
            # At the top level a `)` ends a `case` pattern, which runs nothing.
            self.commands.append([words, shell, scope.top_level and not piped and after != ")"])
            if not piped:
                shell = _shell_after(words, shell)
        if after == "&":
            start, shell = scope.and_or
            self._detach(start)
        if after not in ("&&", "||", "|"):
            scope.and_or = (len(self.commands), shell)
        return shell

    def _detach(self, start):
        """Mark the commands recorded since `start` as run in a subshell."""
        for command in self.commands[start:]:
            command[2] = False

    def _heredoc_bodies(self):
        """Skip the bodies of the here-documents opened on the line just ended.

        A body with no closing delimiter runs to the end of the text, as the
        shell reads it.
        """
        for delimiter, strip_tabs in self.heredocs:
            while self.pos < self.end:
                newline = self.text.find("\n", self.pos)
                stop = self.end if newline < 0 else newline
                line = self.text[self.pos:stop]
                self.pos = min(stop + 1, self.end)
                if (line.lstrip("\t") if strip_tabs else line) == delimiter:
                    break
        self.heredocs = []

    def _redirection(self, shell, closer):
        """Consume a redirection and its target at the cursor; False when there is none."""
        text, pos = self.text, self.pos
        if text.startswith(("<(", ">("), pos):
            return False
        if text.startswith("&>", pos):
            self.pos += 3 if text.startswith("&>>", pos) else 2
        elif text.startswith("<<<", pos):
            self.pos += 3
        elif text.startswith("<<", pos):
            self.pos += 2
            strip_tabs = self._peek() == "-"
            if strip_tabs:
                self.pos += 1
            self._blanks()
            delimiter = self._word(shell, closer)
            if not delimiter or _DYN in delimiter:
                raise Unparseable("here-document delimiter")
            self.heredocs.append((delimiter, strip_tabs))
            return True
        elif text.startswith(("<", ">"), pos):
            self.pos += 1
            if self._peek() in (">", "|", "&"):
                self.pos += 1
        else:
            return False
        self._blanks()
        self._word(shell, closer)
        return True

    def _word(self, shell, closer):
        """Read one word as a _Word; None when the cursor is not on one."""
        text, start = self.text, self.pos
        parts, bare, all_bare = [], 0, True
        while self.pos < self.end:
            ch = text[self.pos]
            if ch in " \t\r\n;|&)" or ch == closer:
                break
            if ch in "<>":
                if not text.startswith("(", self.pos + 1):
                    break
                self.pos += 2
                self._list(shell, ")")
                parts.append(_DYN)
            elif ch == "(":
                if not (parts and parts[-1].endswith("=")):
                    break
                self.pos += 1
                kept, self.commands = self.commands, []
                self._list(shell, ")")
                self.commands = kept
                parts.append(_DYN)
            elif ch == "\\":
                following = self._peek(1)
                if following != "\n":
                    parts.append(following or ch)
                self.pos += 2 if following else 1
            elif ch == "'":
                close = text.find("'", self.pos + 1)
                if close < 0:
                    raise Unparseable("unterminated single quote")
                parts.append(text[self.pos + 1:close])
                self.pos = close + 1
            elif ch == '"':
                self.pos += 1
                parts.append(self._double_quoted(shell))
            elif ch == "`":
                self.pos += 1
                self._list(shell, "`")
                parts.append(_DYN)
            elif ch == "$":
                parts.append(self._dollar(shell, False))
            else:
                plain = _PLAIN_RE.match(text, self.pos)
                parts.append(plain.group())
                self.pos = plain.end()
                if all_bare:
                    bare += len(plain.group())
                continue
            # An escaped newline vanishes before the shell looks at the word.
            if ch != "\\" or following != "\n":
                all_bare = False
        if self.pos == start:
            return None
        word = "".join(parts)
        if text[start] == "~":
            word, bare = _tilde(word, shell), 0
        word = _Word(word)
        word.bare = bare
        return word

    def _double_quoted(self, shell):
        """Read to the closing double quote; the cursor starts just past the opening one."""
        parts = []
        while True:
            stop = _DQ_STOP_RE.search(self.text, self.pos)
            if not stop:
                raise Unparseable("unterminated double quote")
            parts.append(self.text[self.pos:stop.start()])
            self.pos = stop.start()
            ch = stop.group()
            if ch == '"':
                self.pos += 1
                return "".join(parts)
            if ch == "\\":
                following = self._peek(1)
                if not following:
                    raise Unparseable("unterminated double quote")
                if following in '$`"\\':
                    parts.append(following)
                elif following != "\n":
                    parts.append("\\" + following)
                self.pos += 2
            elif ch == "`":
                self.pos += 1
                self._list(shell, "`")
                parts.append(_DYN)
            else:
                parts.append(self._dollar(shell, True))

    def _dollar(self, shell, quoted):
        """Consume the expansion at a `$` and return what it adds to the word."""
        text, following = self.text, self._peek(1)
        if following == "(":
            if text.startswith("((", self.pos + 1):
                self._arithmetic()
            else:
                self.pos += 2
                self._list(shell, ")")
            return _DYN
        if following == "{":
            self.pos += 2
            self._braces(shell, quoted)
            return _DYN
        if following == "'" and not quoted:
            self.pos += 2
            return self._ansi_c()
        if following == '"' and not quoted:
            self.pos += 2
            return self._double_quoted(shell)
        name = _NAME_RE.match(text, self.pos + 1)
        if name:
            self.pos = name.end()
            return _DYN
        if following and following in "0123456789@*#?$!-":
            self.pos += 2
            return _DYN
        self.pos += 1
        return "$"

    def _arithmetic(self):
        depth = 0
        for index in range(self.pos + 1, self.end):
            ch = self.text[index]
            if ch == "(":
                depth += 1
            elif ch == ")":
                depth -= 1
                if depth == 0:
                    self.pos = index + 1
                    return
        raise Unparseable("unterminated $((")

    def _braces(self, shell, quoted):
        """Skip a `${...}` expansion; the cursor starts just past the `${`."""
        text = self.text
        while self.pos < self.end:
            ch = text[self.pos]
            if ch == "}":
                self.pos += 1
                return
            if ch == "\\":
                self.pos += 2
            elif ch == "$":
                self._dollar(shell, True)
            elif ch == "`":
                self.pos += 1
                self._list(shell, "`")
            elif ch == '"':
                self.pos += 1
                self._double_quoted(shell)
            elif ch == "'" and not quoted:
                close = text.find("'", self.pos + 1)
                if close < 0:
                    raise Unparseable("unterminated single quote")
                self.pos = close + 1
            else:
                self.pos += 1
        raise Unparseable("unterminated ${")

    def _ansi_c(self):
        """Read a `$'...'` string; the cursor starts just past the `$'`."""
        parts = []
        while self.pos < self.end:
            ch = self.text[self.pos]
            if ch == "'":
                self.pos += 1
                return "".join(parts)
            if ch == "\\":
                parts.append(_ANSI_C_ESCAPES.get(self._peek(1), _DYN))
                self.pos += 2
            else:
                parts.append(ch)
                self.pos += 1
        raise Unparseable("unterminated $' quote")


def _resolve_dir(base, path):
    """`path` as a directory relative to `base`; None when either is unknown."""
    if not path or _DYN in path:
        return None
    if os.path.isabs(path):
        return os.path.normpath(path)
    if base is None:
        return None
    return os.path.normpath(os.path.join(base, path))


def _tilde(word, shell):
    """`word` with a leading `~` expanded.

    Bash versions disagree on which home that is once the line has changed
    HOME, so it is then text only the shell knows.
    """
    if word != "~" and not word.startswith("~/"):
        return word
    home = shell.value("HOME")
    return (home if home and home == os.environ.get("HOME") else _DYN) + word[1:]


def _options(args, short_valued="", long_valued=(), short_optional="", leading_only=False):
    """Separate option tokens from positionals.

    Returns (options, positionals). An option is (name, value): the name is
    spelled `-x` or `--long`, the value is None for a flag. `short_valued` and
    `long_valued` name the options that consume a value, `short_optional` the
    short ones whose value is optional and must be attached; a value never
    surfaces as an option or a positional. `--` ends option parsing. With
    `leading_only`, parsing stops at the first positional and everything from
    there on is returned as positionals.
    """
    options, positionals = [], []
    index = 0
    while index < len(args):
        arg = args[index]
        index += 1
        if arg == "--":
            positionals.extend(args[index:])
            break
        if arg.startswith("--"):
            name, attached, value = arg.partition("=")
            if not attached and name in long_valued:
                value = args[index] if index < len(args) else ""
                index += 1
            elif not attached:
                value = None
            options.append((name, value))
        elif arg.startswith("-") and len(arg) > 1:
            at = 1
            while at < len(arg):
                letter = arg[at]
                at += 1
                if letter in short_valued:
                    if at < len(arg):
                        value = arg[at:]
                    else:
                        value = args[index] if index < len(args) else ""
                        index += 1
                    options.append(("-" + letter, value))
                    break
                if letter in short_optional:
                    options.append(("-" + letter, arg[at:] or None))
                    break
                options.append(("-" + letter, None))
        elif leading_only:
            positionals.extend(args[index - 1:])
            break
        else:
            positionals.append(arg)
    return options, positionals


def _leading(args, short_valued="", long_valued=()):
    """Split `args` at the first positional: (that word or None, the words after it)."""
    _, rest = _options(args, short_valued, long_valued, leading_only=True)
    return (rest[0], rest[1:]) if rest else (None, [])


def _program(word):
    """The program a command word runs: its basename, lowercased, without `.exe`."""
    name = word.replace("\\", "/").rsplit("/", 1)[-1].lower()
    return name[:-4] if name.endswith(".exe") else name


_KEYWORDS = frozenset({"if", "then", "elif", "else", "while", "until", "do", "!", "{"})

# program -> (short options that take a value, long options that take one,
# short options whose value is optional and attached). What follows the
# options is the command the wrapper runs.
_WRAPPERS = {
    "builtin": ("", (), ""),
    "command": ("", (), ""),
    "exec": ("a", (), ""),
    "nohup": ("", (), ""),
    "time": ("fo", ("--format", "--output"), ""),
    "timeout": ("ks", ("--kill-after", "--signal"), ""),
    "env": ("CPSu", ("--chdir", "--split-string", "--unset"), ""),
    "xargs": (
        "adEIJLnPRSs",
        ("--arg-file", "--delimiter", "--max-args", "--max-chars", "--max-lines", "--max-procs"),
        "eil",
    ),
}


def _assignment(word):
    """The match of the `NAME=` the shell reads at the start of `word`, or None."""
    match = _ASSIGNMENT_RE.match(word)
    return match if match and match.end() <= word.bare else None


def _strip_prefix(words, wrapped=False):
    """Drop leading shell keywords and assignments; return (rest, assignments).

    With `wrapped`, the words are a wrapper's arguments, whose quoting the
    shell has already removed: `env "A=1" x` sets A.
    """
    assignments = []
    index = 0
    while index < len(words):
        word = words[index]
        if _ASSIGNMENT_RE.match(word) if wrapped else _assignment(word):
            assignments.append(word)
        elif word not in _KEYWORDS or not (wrapped or word.reserved):
            break
        index += 1
    return words[index:], assignments


def _unwrap(words, cwd):
    """Strip keywords, assignments and wrappers down to the program actually run.

    Returns (argv, assignments, directory); argv is empty when nothing runs.
    """
    rest, assignments = _strip_prefix(words)
    while True:
        name = _program(rest[0]) if rest else ""
        if name not in _WRAPPERS:
            return rest, assignments, cwd
        options, rest = _options(rest[1:], *_WRAPPERS[name], leading_only=True)
        given = dict(options)
        if name == "command" and ("-v" in given or "-V" in given):
            return [], assignments, cwd
        if name == "timeout":
            rest = rest[1:]
        if name == "env":
            for flag in ("-C", "--chdir"):
                if flag in given:
                    cwd = _resolve_dir(cwd, given[flag])
        rest, more = _strip_prefix(rest, wrapped=True)
        assignments += more


def _past_time(argv):
    """What the keyword `time` at the start of `argv` times.

    It takes one `-p` and then one `--`, both unquoted. Anything else after it
    is the command, even one that looks like an option.
    """
    rest = argv[1:]
    for option in ("-p", "--"):
        if rest and rest[0] == option and rest[0].reserved:
            rest = rest[1:]
    return rest


def _peel(argv):
    """Drop the `builtin` or `command` that `argv` starts with, and its options.

    Returns [] when an option stops it running the rest: `command` still runs
    it with `-p`, and `builtin` has no options.
    """
    options, rest = _options(argv[1:], leading_only=True)
    harmless = () if argv[0] == "builtin" else ("-p",)
    return rest if all(name in harmless for name, _ in options) else []


def _timed_call(words):
    """The call `words` makes past keywords, `time` included: (argv, assignments before it).

    `time` is a program where it is not a keyword: quoted, or after an
    assignment, a redirection, `builtin` or `command`.
    """
    argv, assignments = _strip_prefix(words)
    while argv and argv[0] == "time" and argv[0].reserved:
        argv, more = _strip_prefix(_past_time(argv))
        assignments += more
    return argv, assignments


def _own_call(words):
    """The call `words` makes in its own shell, past `time`, `builtin` and `command`.

    Returns (argv, assignments before it). Only a builtin called this way, or a
    function called without `builtin` and `command`, can move the session. Any
    other wrapper runs a separate program.
    """
    argv, assignments = _timed_call(words)
    while argv and argv[0] in ("builtin", "command"):
        argv = _peel(argv)
    return argv, assignments


_MOVERS = frozenset({"cd", "pushd", "popd"})
_DECLARERS = frozenset({"declare", "export", "local", "readonly", "typeset"})
# In a function, the variables these set last until it returns.
_LOCALIZERS = frozenset({"declare", "local", "typeset"})
# Set the variables they name to something the command line does not show.
_FILLERS = frozenset({"for", "mapfile", "printf", "read", "readarray", "select"})
_TRACKED = frozenset({"HOME", "CDPATH"})
# The `shopt` options that change what a local variable holds.
_SCOPE_OPTIONS = frozenset({"localvar_inherit", "localvar_unset"})


def _assigned(shell, words, at=None):
    """`shell` once the `NAME=value` words among `words` have taken effect in layer `at`."""
    for word in words:
        match = _ASSIGNMENT_RE.match(word)
        name = match.group(1) if match else None
        if name not in _TRACKED:
            continue
        value = word[match.end():]
        if word.bare > match.end():
            value = _tilde(value, shell)
        if match.group().endswith("+="):
            held = shell.layers[shell.holder(name) if at is None else at]
            value = (held.values.get(name) or "") + value
        shell = shell.put(name, value, at)
    return shell


def _during(shell, assignments):
    """`shell` as the command that `assignments` precede sees it."""
    inner = shell.enter()
    for word in assignments:
        name = _assigned_name(word)
        if name in _TRACKED:
            inner = inner.put(name, inner.value(name), len(shell.layers))
            inner = _assigned(inner, [word])
    return inner


def _assigned_name(word):
    """The variable a declaration's argument or an assignment names."""
    return word.partition("=")[0].rstrip("+")


def _named(shell, names, value):
    """`shell` with each tracked variable in `names` set to `value`."""
    for name in _TRACKED.intersection(names):
        shell = shell.put(name, value)
    return shell


def _cd_target(shell, path):
    """Where `cd <path>` goes: into the first CDPATH entry that has `path`, else from here."""
    cdpath = shell.value("CDPATH")
    if cdpath and path.split("/", 1)[0] not in ("", ".", ".."):
        for entry in cdpath.split(":"):
            base = _resolve_dir(shell.cwd, _tilde(entry, shell) or ".")
            found = _resolve_dir(base, path)
            if found is None:
                return None
            if os.path.isdir(found):
                return found
    return _resolve_dir(shell.cwd, path)


# What `_destination` returns for a call that leaves the shell where it is.
_STAYS = "."


def _destination(argv, shell):
    """The directory the `cd`, `pushd` or `popd` call `argv` takes `shell` to.

    None when that cannot be read. _STAYS when the call cannot move the shell:
    bash rejects it, or it only edits the directory stack. A directory that does
    not exist is not such a case, since the line may create it first.
    """
    name = argv[0]
    if name == "popd":
        return None if shell.stacked else _STAYS
    options, targets = _options(argv[1:], leading_only=True)
    flags = {flag for flag, _ in options}
    if any(_DYN in flag for flag in flags):
        return None
    if name == "pushd":
        rotates = re.fullmatch(r"[-+][0-9]+", next((arg for arg in argv[1:] if arg != "--"), ""))
        if rotates or not (flags or targets):
            return None if shell.stacked else _STAYS
    if flags - ({"-L", "-P", "-e", "-@"} if name == "cd" else set()):
        return _STAYS
    # A word that is only an expansion may stand for no argument at all.
    if sum(1 for target in targets if not target or target.strip(_DYN)) > 1:
        return _STAYS
    path = targets[0] if targets else shell.value("HOME")
    if path is None:
        return _STAYS
    if not path:
        # Bash versions disagree on whether CDPATH applies to an empty name.
        return None if shell.value("CDPATH") else _STAYS
    return None if targets and path == "-" else _cd_target(shell, path)


def _function_call(words, shell):
    """(source, the _Shell it starts in) of the function `words` calls; None when it calls none.

    A call from within the same function is not followed: it would not end here.
    """
    argv, assignments = _timed_call(words)
    calls = argv and argv[0].body is None
    body = shell.functions.get(argv[0]) if calls else None
    if body is None or body in shell.running:
        return None
    return body, _during(shell, assignments).enter(of_call=True)._replace(
        running=(*shell.running, body))


def _leaves_behind(script, shell):
    """The _Shell once the command line `script` has run in it."""
    splitter = _Splitter(script)
    splitter.split(shell)
    return splitter.after


def _declared(name, args, assignments, shell):
    """The _Shell once the declaration builtin `name` has run in it."""
    flags = {letter for arg in args if arg.startswith("-") for letter in arg}
    if "f" in flags:
        exports = name == "export" or "x" in flags
        return shell._replace(exported=shell.exported.union(args)) if exports else shell
    if name in _LOCALIZERS and "p" in flags or name == "local" and not shell.running:
        return shell
    if name in _LOCALIZERS and "g" in flags:
        return _assigned(shell, args, 0)
    # An assignment before the builtin gives its value to a variable named without one.
    given = _during(shell, assignments).layers[-1].values
    own = shell.call_layer()
    # `+I` inherits as `-I` does.
    inherits = ("I" in flags or any(arg.startswith("+") and "I" in arg for arg in args)
                or "localvar_inherit" in shell.options)
    for arg in args:
        variable = _assigned_name(arg)
        if variable not in _TRACKED:
            continue
        at = shell.holder(variable)
        if at > own:
            # Bash has no one rule for a declaration inside an `eval` that assigns the variable.
            for layer in range(own, at + 1):
                shell = shell.put(variable, _DYN, layer)
            continue
        if name in _LOCALIZERS and own and at < own:
            # A new local starts unset unless it inherits or an assignment precedes the call.
            before_call = at and not shell.layers[at].of_call
            start = shell.value(variable) if inherits or before_call else None
            shell = shell.drop(variable, own - 1).put(variable, start, own)
            at = own
        if variable in given:
            if name in _LOCALIZERS and not own and "x" not in flags:
                continue  # `X=1 declare X=2` outside a function changes only the X=1
            appends = "+=" in arg and name not in _LOCALIZERS  # to nothing, not to the X=1
            shell = shell.put(variable, None if appends else given[variable], at)
        shell = _assigned(shell, [arg], at)
    return shell


def _with_options(args, shell):
    """The _Shell once `shopt` has run in it with `args`."""
    flags, names = _options(args, leading_only=True)
    flags = {name for name, _ in flags}
    changed = _SCOPE_OPTIONS.intersection(names)
    if "-o" in flags or ("-s" in flags) == ("-u" in flags):
        return shell
    return shell._replace(
        options=shell.options | changed if "-s" in flags else shell.options - changed)


def _shell_after(words, shell):
    """The _Shell once the simple command `words` has run in it."""
    call = _function_call(words, shell)
    if call:
        return _leaves_behind(*call).leave_to(shell)
    argv, assignments = _own_call(words)
    if not argv:
        return _assigned(shell, assignments)
    # Assignments before a command last only as long as it runs.
    during = _during(shell, assignments)
    if argv[0].body is not None:
        return shell._replace(functions={**shell.functions, argv[0]: argv[0].body})
    name, args = argv[0], argv[1:]
    if name in _MOVERS:
        target = _destination(argv, during)
        return shell._replace(cwd=shell.cwd if target == _STAYS else target,
                              stacked=shell.stacked or name == "pushd" and bool(args))
    if name == "eval":
        return _leaves_behind(_eval_script(args), during).leave_to(shell)
    if name in _DECLARERS:
        return _declared(name, args, assignments, shell)
    if name == "shopt":
        return _with_options(args, shell)
    if name == "unset":
        if "-v" not in args:
            kept = {known: body for known, body in shell.functions.items() if known not in args}
            during = during._replace(functions=kept)
        for variable in _TRACKED.intersection(() if "-f" in args else args):
            during = during.unset(variable)
        return during.leave_to(shell)
    if name in _FILLERS:
        return _named(shell, args, _DYN)
    return shell


_SHELLS = frozenset({"bash", "sh", "zsh"})


def _child(shell, program):
    """`shell` as a child shell started from it sees it.

    Only bash is sure to inherit exported functions; `sh` does on some hosts.
    """
    inherited = shell.exported if program == "bash" else ()
    functions = {name: body for name, body in shell.functions.items() if name in inherited}
    child = _Shell.fresh(shell.cwd, shell.value("HOME"), shell.value("CDPATH"))
    return child._replace(functions=functions, exported=shell.exported)


def _dash_c_script(args):
    """The command string of `sh -c <string>`; None when the shell runs a file or stdin."""
    options, positionals = _options(args, "oO", ("--init-file", "--rcfile"), leading_only=True)
    if "-c" not in dict(options) or not positionals:
        return None
    return positionals[0]


def _eval_script(args):
    """The command line `eval` runs."""
    return " ".join(args[1:] if args[:1] == ["--"] else args)


class _Git:
    """One git invocation with its global options read."""

    __slots__ = ("sub", "args", "cwd", "config")

    def __init__(self, sub, args, cwd, config):
        self.sub = sub
        self.args = args
        self.cwd = cwd  # None when the repository cannot be told from the command
        self.config = config  # lowercased keys of the `-c key=value` overrides

    def options(self):
        return _options(self.args, *_GIT_OPTIONS.get(self.sub, ("", (), "")))


_GIT_GLOBAL_VALUED = frozenset({
    "--attr-source", "--config-env", "--git-dir", "--namespace", "--super-prefix", "--work-tree",
})

# subcommand -> (short options that take a value, long options that take one,
# short options whose value is optional and attached). Without these a commit
# message or a merge strategy would be read as flags.
_GIT_OPTIONS = {
    "commit": (
        "CcFmt",
        ("--author", "--cleanup", "--date", "--file", "--fixup", "--message",
         "--pathspec-from-file", "--reedit-message", "--reuse-message", "--squash",
         "--template", "--trailer"),
        "Su",
    ),
    "push": ("o", ("--exec", "--push-option", "--receive-pack", "--repo"), ""),
    "merge": (
        "FmsX",
        ("--cleanup", "--file", "--into-name", "--message", "--strategy", "--strategy-option"),
        "S",
    ),
}


def _git_call(argv, assignments, cwd):
    """Read git's global options off `argv`; None when no subcommand follows them."""
    names = {_ASSIGNMENT_RE.match(word).group(1) for word in assignments}
    relocated = bool(names & {"GIT_DIR", "GIT_WORK_TREE"})
    config = []
    index = 1
    while index < len(argv):
        arg = argv[index]
        value = argv[index + 1] if index + 1 < len(argv) else ""
        if arg == "-C":
            cwd = _resolve_dir(cwd, value)
            index += 2
        elif arg == "-c":
            config.append(value.partition("=")[0].lower())
            index += 2
        elif arg in _GIT_GLOBAL_VALUED:
            relocated = relocated or arg in ("--git-dir", "--work-tree")
            index += 2
        elif arg.startswith("-"):
            relocated = relocated or arg.startswith(("--git-dir=", "--work-tree="))
            index += 1
        else:
            return _Git(arg, argv[index + 1:], None if relocated else cwd, config)
    return None


class _Command:
    """One simple command, reduced to the program it runs."""

    __slots__ = ("name", "argv", "cwd", "git", "moves_to")

    def __init__(self, argv, assignments, cwd, moves_to):
        self.name = _program(argv[0])
        self.argv = argv
        self.cwd = cwd
        # The directory this command leaves the session in; None when it does
        # not move the session, or when the target cannot be read.
        self.moves_to = moves_to
        self.git = _git_call(argv, assignments, cwd) if self.name == "git" else None


def simple_commands(line, shell, depth=0, in_session=True):
    """Yield a _Command for each simple command `line` runs, in execution order.

    The string handed to `sh -c` or `eval` and the body of a function are split
    in turn, so their commands are yielded in place of the call that runs them.
    Defining a function yields nothing. `in_session` is False when `line` runs
    in a child shell.
    """
    if depth > _MAX_NESTING:
        raise Unparseable("shells nested too deep")
    for words, before, top_level in _Splitter(line).split(shell):
        persists = in_session and top_level
        call = _function_call(words, before)
        if call:
            yield from simple_commands(*call, depth + 1, persists)
            continue
        own, own_assignments = _own_call(words)
        if own and own[0].body is not None:
            continue
        moves_to = None
        if persists and own and own[0] in _MOVERS:
            target = _destination(own, _during(before, own_assignments))
            moves_to = None if target == _STAYS else target
        argv, assignments, directory = _unwrap(words, before.cwd)
        if not argv:
            continue
        command = _Command(argv, assignments, directory, moves_to)
        script = None
        if command.name in _SHELLS:
            script = _dash_c_script(argv[1:])
            persists = False
        elif command.name == "eval":
            script = _eval_script(argv[1:])
            persists = persists and own[:1] == ["eval"]
        if script is None:
            yield command
        else:
            inside = _during(before, assignments)._replace(cwd=directory)
            if command.name in _SHELLS:
                inside = _child(inside, command.name)
            yield from simple_commands(script, inside, depth + 1, persists)


# ----------------------------------------------------------------------
# Repository lookups
# ----------------------------------------------------------------------
_lookups = {}

_REPO_TAIL_RE = re.compile(r"(?:^|[/:])([^/:]+)/([^/:]+?)(?:\.git)?/*$")


def _run_git(directory, args):
    """stdout of `git -C <directory> <args>`; None when git fails, hangs or is absent."""
    import subprocess

    try:
        done = subprocess.run(
            [*GIT_ARGV, "-C", directory, *args],
            stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL,
            timeout=LOOKUP_TIMEOUT_S,
        )
    except (OSError, ValueError, subprocess.SubprocessError):
        return None
    if done.returncode != 0:
        return None
    return done.stdout.decode("utf-8", "replace").strip() or None


def _lookup(directory, *args):
    """A read-only git query in `directory`, asked once; None when it has no answer."""
    if directory is None:
        return None
    key = (directory, args)
    if key not in _lookups:
        _lookups[key] = _run_git(directory, args)
    return _lookups[key]


def _on_protected_branch(git):
    return _lookup(git.cwd, "symbolic-ref", "--quiet", "--short", "HEAD") in PROTECTED_BRANCHES


def _names_fleet_repo(url):
    tail = _REPO_TAIL_RE.search(url.strip().lower())
    return bool(tail) and tail.group(1) + "/" + tail.group(2) in FLEET_REPOS


def _push_url(git, remote):
    """The URL a push to `remote` reaches; None when it cannot be resolved."""
    if _DYN in remote:
        return None
    if "/" in remote or ":" in remote or "\\" in remote or remote.startswith("."):
        return remote  # a URL or a path, not a configured remote's name
    return _lookup(git.cwd, "remote", "get-url", "--push", remote)


# ----------------------------------------------------------------------
# Rules. Each takes a _Command and `settled`, and returns a reason to deny.
# `settled` is False once an earlier command on the line may have switched
# the branch or rewritten the remotes: a lookup made before the line runs no
# longer describes the repository this command will see.
# ----------------------------------------------------------------------
_STATE_KEEPING_GIT = frozenset({
    "add", "commit", "diff", "fetch", "log", "merge", "mv", "pull", "push", "reset",
    "restore", "rev-parse", "rm", "show", "status", "tag",
})
_STATE_KEEPING_PROGRAMS = frozenset({
    "cd", "pushd", "popd", "cat", "echo", "printf", "true", ":", "test", "[",
})


def _keeps_repo_state(command):
    if command.name == "git":
        return command.git is not None and command.git.sub in _STATE_KEEPING_GIT
    return command.name in _STATE_KEEPING_PROGRAMS


def _refspec_target(refspec):
    """The remote branch a refspec writes, or `HEAD` for the current branch."""
    source, colon, target = refspec.lstrip("+").partition(":")
    name = target if colon else source
    if name.startswith("refs/heads/"):
        name = name[len("refs/heads/"):]
    return "HEAD" if name == "@" else name


def _rule_push_protected(command, settled):
    git = command.git
    if git is None or git.sub != "push":
        return None
    options, positionals = git.options()
    flags = {name for name, _ in options}
    # A positional repository outranks `--repo`, so `--repo origin master`
    # pushes to a repository named `master` and writes no refspec at all.
    repos = [value for name, value in options if name == "--repo"]
    remote = positionals[0] if positionals else (repos[-1] if repos else "origin")
    targets = []
    words = iter(positionals[1:])
    for word in words:
        if word == "tag":
            next(words, None)
        else:
            targets.append(_refspec_target(word))

    if any(target in PROTECTED_BRANCHES for target in targets):
        url = _push_url(git, remote)
        return PUSH_REASON if url is None or _names_fleet_repo(url) else None

    sweeping = bool(flags & {"--all", "--branches", "--mirror"})
    current = "HEAD" in targets or (len(positionals) < 2 and "--tags" not in flags)
    if not sweeping and not (current and settled and _on_protected_branch(git)):
        return None
    url = _push_url(git, remote)
    return PUSH_REASON if url is not None and _names_fleet_repo(url) else None


_PYTHON_RE = re.compile(r"python[0-9.]*")
_MERGE_MUTATIONS = ("mergePullRequest", "enablePullRequestAutoMerge", "mergeBranch")
_BRANCH_MUTATIONS = (
    "updateRef", "createCommitOnBranch", "updateBranchProtectionRule",
    "deleteBranchProtectionRule",
)
_GH_API_VALUED = (
    "--cache", "--field", "--header", "--hostname", "--input", "--jq", "--method",
    "--preview", "--raw-field", "--template",
)
_BODY_OPTIONS = frozenset({"-f", "-F", "--field", "--raw-field", "--input"})
_READ_METHODS = frozenset({"GET", "HEAD"})
_PROTECTED_ALTERNATION = "|".join(sorted(PROTECTED_BRANCHES))
_MERGE_ENDPOINT_RE = re.compile(r"(?:^|/)(?:pulls/[^/]+/merge|merges)$")
_BRANCH_ENDPOINT_RE = re.compile(
    r"(?:^|/)(?:git/refs/heads/(?:%s)$|branches/(?:%s)/protection(?:/|$))"
    % (_PROTECTED_ALTERNATION, _PROTECTED_ALTERNATION)
)


def _api_path(endpoint):
    path = endpoint.split("?", 1)[0]
    if "://" in path:
        path = path.split("://", 1)[1].partition("/")[2]
    return path.strip("/")


def _gh_api_reason(args):
    options, positionals = _options(args, "FfHpqtX", _GH_API_VALUED)
    endpoint = positionals[0] if positionals else ""
    if endpoint == "graphql":
        text = " ".join(args)
        if any(name in text for name in _MERGE_MUTATIONS):
            return MERGE_REASON
        if any(name in text for name in _BRANCH_MUTATIONS):
            return API_WRITE_REASON
        return None
    method = None
    sends_body = False
    for name, value in options:
        if name in ("-X", "--method") and value:
            method = value.upper()
        elif name in _BODY_OPTIONS:
            sends_body = True
    if method is None:
        method = "POST" if sends_body else "GET"
    if method in _READ_METHODS or _DYN in method:
        return None
    path = _api_path(endpoint)
    if _MERGE_ENDPOINT_RE.search(path):
        return MERGE_REASON
    if _BRANCH_ENDPOINT_RE.search(path):
        return API_WRITE_REASON
    return None


def _script_operand(command):
    """The file an interpreter command runs; None when it runs none."""
    args = command.argv[1:]
    if command.name in _SHELLS:
        script, _ = _leading(args, "oO", ("--init-file", "--rcfile"))
        return script
    if _PYTHON_RE.fullmatch(command.name):
        options, operands = _options(args, "cmWX", leading_only=True)
        given = dict(options)
        if operands and "-c" not in given and "-m" not in given:
            return operands[0]
    return None


def _rule_merge(command, settled):
    args = command.argv[1:]
    script = _script_operand(command)
    if "fleet-automerge" in (command.name, _program(script or "")):
        return MERGE_REASON
    if command.name != "gh":
        return None
    group, rest = _leading(args, "R", ("--repo",))
    if group == "pr":
        verb, _ = _leading(rest, "R", ("--repo",))
        return MERGE_REASON if verb == "merge" else None
    if group == "api":
        return _gh_api_reason(rest)
    return None


def _rule_skip_hooks(command, settled):
    git = command.git
    if git is None or git.sub not in ("commit", "push", "merge"):
        return None
    if "core.hookspath" in git.config:
        return SKIP_HOOKS_REASON
    flags = {name for name, _ in git.options()[0]}
    if "--no-verify" in flags or (git.sub == "commit" and "-n" in flags):
        return SKIP_HOOKS_REASON
    return None


def _rule_commit_protected(command, settled):
    git = command.git
    if git is None or git.sub != "commit" or not settled:
        return None
    if "--dry-run" in {name for name, _ in git.options()[0]}:
        return None
    if not _on_protected_branch(git):
        return None
    url = _lookup(git.cwd, "remote", "get-url", "origin")
    return COMMIT_REASON if url is not None and _names_fleet_repo(url) else None


def _in_pane_worktree(path, name):
    """Whether `path` is in a worktree called `name`, in any repository.

    The same test as `fleet-guard-worktree-edit`: a pane's two worktrees, one
    per repository, share a basename.
    """
    parts = path.replace("\\", "/").split("/")
    return any(parts[at:at + 3] == [".claude", "worktrees", name] for at in range(len(parts)))


_THREAD_FIELDS = frozenset({"comments", "reviews", "latestreviews"})
# Per verb: the short and the long options that take a value, so that a value
# is never read as an option.
_GH_THREAD_VERBS = {
    "view": ("qRt", ("--jq", "--json", "--repo", "--template")),
    "list": ("AaBHLlmqRSst", (
        "--app", "--assignee", "--author", "--base", "--head", "--jq", "--json", "--label",
        "--limit", "--mention", "--milestone", "--repo", "--search", "--state", "--template")),
}
_THREAD_ENDPOINT_RE = re.compile(
    r"^(?:(?:issues|pulls)/(?:[^/]+/)?comments(?:/[^/]+)?"
    r"|pulls/[^/]+/reviews(?:/[^/]+(?:/comments)?)?"
    r"|issues/[^/]+/timeline)$"
)
_API_REPO_RE = re.compile(r"^repos/([^/]+)/([^/]+)/(.+)$")
_URL_REPO_RE = re.compile(r"://[^/]+/([^/]+)/([^/]+)/")


def _fleet_scoped(owner, name):
    """True when `owner/name` is a fleet repository, or stands for the checkout's own."""
    if _DYN in owner + name:
        return False
    # gh fills `{owner}` and `:owner` in from the checkout the session is in.
    if owner[:1] in "{:" or name[:1] in "{:":
        return True
    return (owner + "/" + name).lower() in FLEET_REPOS


def _repo_options(args):
    """Split `args` at the first positional: (it or None, the words after it, repos named)."""
    options, rest = _options(args, "R", ("--repo",), leading_only=True)
    repos = [value or "" for name, value in options if name in ("-R", "--repo")]
    return (rest[0] if rest else None), rest[1:], repos


def _gh_api_thread_read(args):
    options, positionals = _options(args, "FfHpqtX", _GH_API_VALUED)
    method = None
    sends_body = False
    for name, value in options:
        if name in ("-X", "--method") and value:
            method = value.upper()
        elif name in _BODY_OPTIONS:
            sends_body = True
    if method is None:
        method = "POST" if sends_body else "GET"
    if method not in _READ_METHODS:
        return False
    located = _API_REPO_RE.match(_api_path(positionals[0] if positionals else ""))
    if not located or not _fleet_scoped(located.group(1), located.group(2)):
        return False
    return bool(_THREAD_ENDPOINT_RE.match(located.group(3)))


def _rule_thread_read(command, settled):
    """A `gh` read of an issue's or a pull request's comments or reviews.

    Those print what every account wrote; `fleet-pr` and `fleet-issue` print
    the same thread with an outside account's text withheld. A title and a
    body are not a thread, a write is not a read, and another repository's
    thread is not the fleet's. A GraphQL query's text is not read, and
    neither is a field list or a repository only the shell knows.
    """
    if command.name != "gh":
        return None
    group, rest, repos = _repo_options(command.argv[1:])
    if group == "api":
        return THREAD_READ_REASON if _gh_api_thread_read(rest) else None
    if group not in ("pr", "issue"):
        return None
    verb, tail, more = _repo_options(rest)
    if verb not in _GH_THREAD_VERBS:
        return None
    options, positionals = _options(tail, *_GH_THREAD_VERBS[verb])
    repos += more + [value or "" for name, value in options if name in ("-R", "--repo")]
    linked = _URL_REPO_RE.search(positionals[0]) if positionals else None
    if linked:
        repos.append(linked.group(1) + "/" + linked.group(2))
    for repo in repos:
        named = _REPO_TAIL_RE.search(repo.strip())
        if not named or not _fleet_scoped(named.group(1), named.group(2)):
            return None
    for name, value in options:
        if verb == "view" and name in ("-c", "--comments"):
            return THREAD_READ_REASON
        if name == "--json" and _THREAD_FIELDS & {
                field.strip().lower() for field in (value or "").split(",")}:
            return THREAD_READ_REASON
    return None


def _rule_leave_worktree(command, settled):
    target = command.moves_to
    if target is None:
        return None
    assigned = os.environ.get("FLEET_ASSIGNED_WORKTREE", "").replace("\\", "/").rstrip("/")
    name = assigned.rsplit("/", 1)[-1]
    # An assignment that is not itself a fleet worktree names no pane to stay in.
    if not _in_pane_worktree(assigned, name) or _in_pane_worktree(target, name):
        return None
    return LEAVE_WORKTREE_REASON % " ".join(target.replace("\\", "/").split())


RULES = (
    ("push-protected", _rule_push_protected),
    ("merge", _rule_merge),
    ("skip-hooks", _rule_skip_hooks),
    ("commit-protected", _rule_commit_protected),
    ("thread-read", _rule_thread_read),
    ("leave-worktree", _rule_leave_worktree),
)


def evaluate(command, cwd):
    """(rule name, reason) for the first rule `command` matches; None to allow it."""
    if _DYN in command:
        return None
    try:
        shell = _Shell.fresh(cwd, os.environ.get("HOME"), os.environ.get("CDPATH"))
        commands = list(simple_commands(command, shell))
    except (Unparseable, RecursionError) as error:
        _log("command not split, allowed: %s" % error)
        return None
    settled = True
    for simple in commands:
        for name, rule in RULES:
            reason = rule(simple, settled)
            if reason:
                return name, reason
        settled = settled and _keeps_repo_state(simple)
    return None


# ----------------------------------------------------------------------
# Hook entry point
# ----------------------------------------------------------------------
def _log(message):
    """Append one line to the guard log. Best effort: never raises."""
    try:
        home = os.environ.get("FLEET_HOME") or os.path.join(os.path.expanduser("~"), ".fleet")
        log_dir = os.path.join(home, "logs")
        os.makedirs(log_dir, exist_ok=True)
        stamp = time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime())
        with open(os.path.join(log_dir, "guard-bash.log"), "a", encoding="utf-8") as log:
            log.write("%s fleet-guard-bash[%d]: %s\n" % (stamp, os.getpid(), message))
    except Exception:
        pass


def run(raw):
    """The hook's stdout for the PreToolUse JSON `raw`: a deny document, or ""."""
    try:
        payload = json.loads(raw)
    except ValueError:
        _log("hook input is not JSON, allowed")
        return ""
    tool_input = payload.get("tool_input") if isinstance(payload, dict) else None
    command = tool_input.get("command") if isinstance(tool_input, dict) else None
    if not isinstance(command, str):
        return ""
    cwd = payload.get("cwd")
    verdict = evaluate(command, cwd if isinstance(cwd, str) and cwd else None)
    if verdict is None:
        return ""
    return json.dumps({"hookSpecificOutput": {
        "hookEventName": "PreToolUse",
        "permissionDecision": "deny",
        "permissionDecisionReason": verdict[1],
    }})


def _expire():
    _log("deadline exceeded, allowed")
    os._exit(0)


def main():
    watchdog = threading.Timer(DEADLINE_S, _expire)
    watchdog.daemon = True
    watchdog.start()
    try:
        output = run(sys.stdin.buffer.read().decode("utf-8", "replace"))
    except BaseException as error:
        _log("internal failure, allowed: %r" % (error,))
        return 0
    if output:
        # Bytes, so a native-Windows text stream cannot turn the newline into CRLF.
        sys.stdout.buffer.write((output + "\n").encode("utf-8"))
        sys.stdout.buffer.flush()
    return 0


if __name__ == "__main__":
    sys.exit(main())
