#!/usr/bin/env python3
"""Reject Bash builtin pipelines ending in quiet grep in pipefail files.

A file the lexer cannot read to its end is a finding too, never a clean pass.
"""

import re
import sys
from pathlib import Path
from typing import NamedTuple

from lint_crlf_producers import Command, iter_files, lex_source, split_statements, unquote

SCAN_ROOTS = ("scripts", "engine/tools/bin")
BUILTINS = {"echo", "printf"}


class Options(NamedTuple):
    """The options of a command that take a value from the next argument."""
    short: str = ""
    long: tuple = ()


# Builtins that run their first operand as a command, with the options that still run it.
WRAPPERS = {"builtin": "", "command": "p"}
# Commands that run one of their operands, with the GNU and macOS options together.
# A string given to `env -S` is not read.
RUNNERS = {
    "builtin": Options(),
    "command": Options(),
    "env": Options("CPau", ("--argv0", "--chdir", "--unset")),
    "exec": Options("a"),
    "nice": Options("n", ("--adjustment",)),
    "nohup": Options(),
    "stdbuf": Options("eio", ("--error", "--input", "--output")),
    "time": Options("fo", ("--format", "--output")),
    "timeout": Options("ks", ("--kill-after", "--signal")),
}
QUIET_LONG = ("--quiet", "--silent")
# `--context` is left out: macOS reads its value only after `=`, so the next word can be `-q`.
GREP = Options("ABCDdefm", (
    "--after-context", "--before-context", "--binary-files", "--devices", "--directories",
    "--exclude", "--exclude-dir", "--exclude-from", "--file", "--include", "--include-dir",
    "--label", "--max-count", "--regexp",
))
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


def split_options(args, options, permute=False):
    """Split arguments into option names and operands as getopt does.

    Options end at the first operand, or are read among the operands with `permute`.
    """
    names, operands = [], []
    args = iter(args)
    for arg in args:
        if arg == "--":
            break
        if arg.startswith("--"):
            names.append(arg.partition("=")[0])
            # The start of a long option stands for it. `--binary` is a grep option of its own.
            if arg != "--binary" and any(name.startswith(arg) for name in options.long):
                next(args, None)
        elif arg.startswith("-"):
            for index, flag in enumerate(arg[1:], start=1):
                names.append(flag)
                if flag in options.short:
                    if index == len(arg) - 1:
                        next(args, None)
                    break
        else:
            operands.append(arg)
            if not permute:
                break
    return names, operands + list(args)


def operand_command(name, args):
    """Return the command a wrapper or runner runs, as the tail of `args`."""
    names, operands = split_options(args, RUNNERS[name])
    if name in WRAPPERS and not set(names) <= set(WRAPPERS[name]):
        return []   # `command -v name` runs nothing
    if name == "timeout":
        return operands[1:]
    if name == "env":
        # A lone `-` means `-i`.
        while operands and (operands[0] == "-" or "=" in operands[0]):
            del operands[0]
    return operands


def invocation(command, piped=False):
    """Return the static command name, its word, and arguments without redirects."""
    words = without_redirects(command.words)
    index = Command(words).name_index if words else None
    if index is None:
        return "", None, []
    if piped:
        # Bash reads `time` as a keyword only where a pipeline starts.
        index = next((i for i in range(index) if words[i].text == "time"), index)
    texts = [unquote(word.text) for word in words[index:]]
    while texts[0] in WRAPPERS:
        target = operand_command(texts[0], texts[1:])
        if not target:
            break
        texts = target
    return texts[0], words[-len(texts)], texts[1:]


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
    command = [name, *args]
    while command and base_name(command[0]) in RUNNERS:
        command = operand_command(base_name(command[0]), command[1:])
    if not command or base_name(command[0]) != "grep":
        return False
    names, _ = split_options(command[1:], GREP, permute=True)
    return any(name == "q" or long.startswith(name) for name in names for long in QUIET_LONG)


def findings(source):
    """Return (line, message) pairs in line order."""
    items, unclosed = lex_source(source)
    pipelines = [
        [invocation(command, piped=stage > 0) for stage, command in enumerate(pipeline.commands)]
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
