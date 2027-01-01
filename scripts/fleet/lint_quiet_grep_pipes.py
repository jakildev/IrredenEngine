#!/usr/bin/env python3
"""Reject Bash builtin pipelines ending in quiet grep in pipefail files.

A file the lexer cannot read to its end is a finding too, never a clean pass.
"""

import re
import sys
from pathlib import Path

from lint_crlf_producers import Command, iter_files, lex_source, split_statements, unquote

SCAN_ROOTS = ("scripts", "engine/tools/bin")
BUILTINS = {"echo", "printf"}
# Builtins that run their first operand as a command, with the options that still run it.
WRAPPERS = {"builtin": re.compile(r"(?!)"), "command": re.compile(r"-p+")}
# Commands that run an external command given among their arguments.
RUNNERS = {"env", "exec", "nice", "nohup", "stdbuf", "time", "timeout"}
QUIET_LONG = {"--quiet", "--silent"}
GREP_LONG_WITH_VALUE = {
    "--after-context", "--before-context", "--binary-files", "--context", "--devices",
    "--directories", "--exclude", "--exclude-dir", "--exclude-from", "--file",
    "--include", "--include-dir", "--label", "--max-count", "--regexp",
}
GREP_SHORT_WITH_VALUE = "ABCDdefm"
# `<(` and `>(` open a process substitution, which is an ordinary argument.
REDIRECTION = re.compile(r"(?:(?:[0-9]*|\{\w+\})[<>](?!\()|&>)[<>&|]*")
SET_FLAGS = re.compile(r"[-+]([abefhkmnoptuvxBCEHPT]+)")
QUIET_PIPE = ("builtin pipe to quiet grep can fail under pipefail. "
              "Use a here-string or let grep read to EOF.")
UNREAD = ("the lint cannot read this quote, expansion or here-document to its end, "
          "so code in or after it is unchecked. Close it or write it more simply.")


def walk_pipelines(pipelines):
    for pipeline in pipelines:
        yield pipeline
        for command in pipeline.commands:
            for word in command.words:
                for sub in word.subs + word.opaque_subs:
                    yield from walk_pipelines(sub.statements)


def without_redirects(words):
    """Drop redirections, which Bash allows before, between and after arguments."""
    kept = []
    words = iter(words)
    for word in words:
        redirect = REDIRECTION.match(word.text)
        if not redirect:
            kept.append(word)
        elif redirect.end() == len(word.text):
            next(words, None)
    return kept


def invocation(command):
    """Return the static command name, its word, and arguments without redirects."""
    words = without_redirects(command.words)
    index = Command(words).name_index if words else None
    if index is None:
        return "", None, []
    texts = [unquote(word.text) for word in words]
    while texts[index] in WRAPPERS:
        target = index + 1
        while target < len(texts) and WRAPPERS[texts[index]].fullmatch(texts[target]):
            target += 1
        if texts[target:target + 1] == ["--"]:
            target += 1
        elif texts[target:target + 1] and texts[target].startswith("-"):
            break   # `command -v name` runs nothing
        if target >= len(texts):
            break
        index = target
    return texts[index], words[index], texts[index + 1:]


def base_name(name):
    return name.rsplit("/", 1)[-1]


def enables_pipefail(name, args):
    if name != "set":
        return False
    args = iter(args)
    for arg in args:
        flags = SET_FLAGS.fullmatch(arg)
        if not flags:
            break
        if "o" in flags[1] and next(args, None) == "pipefail" and arg.startswith("-"):
            return True
    return False


def is_quiet_grep(name, args):
    words = [base_name(name), *map(base_name, args)]
    # After a pipe `time` is a program, so an option of its own can be read as the name.
    runs_operand = words[0] in RUNNERS or name.startswith("-")
    if "grep" not in (words if runs_operand else words[:1]):
        return False
    args = iter(args[words.index("grep"):])
    for arg in args:
        if arg == "--":
            break
        if arg in QUIET_LONG:
            return True
        if arg.startswith("--"):
            if arg in GREP_LONG_WITH_VALUE:
                next(args, None)
        elif arg.startswith("-"):
            for index, flag in enumerate(arg[1:], start=1):
                if flag == "q":
                    return True
                if flag in GREP_SHORT_WITH_VALUE:
                    if index == len(arg) - 1:
                        next(args, None)
                    break
    return False


def findings(source):
    """Return (line, message) pairs in line order."""
    items, unclosed = lex_source(source)
    pipelines = [
        [invocation(command) for command in pipeline.commands]
        for pipeline in walk_pipelines(split_statements(items))
    ]
    found = set()
    if unclosed is not None:
        found.add((unclosed, UNREAD))
    if any(enables_pipefail(name, args) for pipeline in pipelines for name, _, args in pipeline):
        found.update(
            (word.pos, QUIET_PIPE)
            for pipeline in pipelines
            if len(pipeline) > 1 and is_quiet_grep(pipeline[-1][0], pipeline[-1][2])
            for name, word, _ in pipeline[:-1]
            if name in BUILTINS
        )
    return sorted({(source.count("\n", 0, pos) + 1, message) for pos, message in found})


def main():
    repo = Path(__file__).resolve().parents[2]
    found = False
    empty_scope = False
    for root in SCAN_ROOTS:
        paths = list(iter_files([repo / root]))
        print(f"-- swept {len(paths)} Bash file(s) under {root}", file=sys.stderr)
        empty_scope |= not paths
        for path in paths:
            for line, message in findings(path.read_text(encoding="utf-8", errors="replace")):
                found = True
                print(f"{path.relative_to(repo).as_posix()}:{line}: {message}")
    if empty_scope:
        return 2
    return int(found)


if __name__ == "__main__":
    sys.exit(main())
