#!/usr/bin/env python3
"""Records which targets a build tree has completed, and checks one is current.

``ir-build`` calls ``begin`` before it configures and ``publish`` after a
successful build of explicitly named targets. ``publish`` writes
``<build>/.ir-build/records/<target>.json``: when the build started, the source
tree and build type it used, and the identity of the executable it left. The
verifiers call ``prove`` before they launch a target, and ``Proof.confirm`` after
each launch.

The build's start is what inputs are compared with, not the executable's
modification time. A shader edit is staged without relinking, so a current
executable can be older than its newest input. An edit made while the build
runs is newer than the start and still reads as stale.

A successful build proves its outputs current only if the build tool noticed
every edit, and make compares the times of the files it was told about. It keeps
an output that is as new as its input. That hides an edit made after a compile
read the file and before it wrote the object, a link moved to an older file, and,
where make compares whole seconds, an edit in the second of the last write. It
also knows nothing of a new file: one that an ``#include`` now finds before the
file it found last time, or that a CMake glob would now list.

``begin`` closes the gap from both sides. The build starts in a later second than
every output there is. Each output that make would keep although an input
changed, or a new file may have taken an input's place, is made older than any
source, so make remakes it. ``settled`` in the state directory holds what this
compares with: the source files, and the files in every directory a compile
searches, as they were when the last build started. In a tree without it nothing
shows what the outputs were made from, so every one is made old, and each target
is built in full once.

A new file matters to a compile only if it has a name the compile looked for: that
of a file it read, or one that stands in quotes or brackets in such a file or in the
compile's options, as the operand of an ``__has_include`` does. Where the preprocessor
puts the name together, it can be any. That is assumed of each ``#if``, and of each
macro one may use, unless every name it asks for is plainly there, and of each compile
that has the pieces from which a ``##`` could make an ``__has_include``. So the test
can remake an object that would come out the same. It keeps a stale one only if the name
comes from a macro that the compiler itself defines.

A file in the build directory matters only if the compile may look where it lies. Its
whole command says where that is, with the options of its target and of its source
file, the files of options it names, and the environment. A command that has any word
in it whose effect is not known here may look anywhere, and so may a name that the
preprocessor puts together. A file of options, a script or another file that the
command names is an input of its own, which make knows nothing of.

So is each file that a link line leads to, unless its rule lists it: an object or a
library, named by its path, by an option, or in a list or a script that the line
names, and one that ``-l`` or ``-framework`` finds in a directory that they name.
A link can write files besides its output, such as a map, but its words alone do not
settle which: the value of one option can look like another. So a file counts as one
that a link wrote only if every way to read the words says so, neither make nor the
linker lists it as read, and the build that made the output wrote the file too.
``linked`` in the state directory keeps what it was then, for that output alone. One
that is no longer as that link left it is an input again. When one build runs several
links that may write the same file, that holds only for an output made after the file, or
last: an earlier one may have read what was there before. So two programs that both do
write one file, such as a map, may never be current together.

A build also writes files that its own compiles read, and may do so too late.
``settled`` therefore lists the build directory as well. An object is out of date
when a file it looked for has appeared there since, and it did not read that file,
or when one it did read has been given other content after the object was written.
A linked output is out of date when a file its line leads to was written after it, and
one that a command of the project generates, when that is so for a file its rule lists.
One that ran after everything that writes the file has left its output alone, and is not.

A recipe can also copy a file that its rule does not list, so that make does not run it
again, or have no output, so that nothing dates it. There the copy itself tells. It is out
of date if it differs from the file and is not newer.

``publish`` looks for all of these, whichever targets the build was given and in
whatever order it ran them, and then records no target that such an output is part of.
The next ``begin`` makes those outputs old, or deletes one whose rule lists nothing.

Only files in the build directory are ever changed. A hard link shares its times
with every other name of the file, so such an output is replaced by a copy first.
When an output that lies elsewhere, also by a symbolic link, would have to be
made old, ``begin`` raises ``OutsideOutput``: that build gets no record, and the
next one looks again.

Any build can run any target's staging recipes: a default build does, and so
does a target that depends on another. ``begin`` therefore sets every record of
the directory aside, and ``publish`` brings back those of the targets it was not
given, unless the build wrote a file that one of them is made from. A failed or
interrupted build leaves no record at all. Neither does a dry run, or a native option
this module does not know. The caller keeps every other build of the directory out from
``begin`` to ``publish``: a record says nothing about a build that ran beside its own.

A reader takes no lock, so a build can start while it scans, waits or runs a
target. ``begin`` names each build in ``<build>/.ir-build/generation``. A proof
keeps the name it read before anything else, and holds only while that is still
the latest build and each target still has the record and the executable the
proof first read. ``begin`` writes the name after it moves the records and before
anything in the tree changes, so a reader sees no record, a new name, or a tree
that no later build has touched.

The makefiles CMake generated name what no file name shows to be an input:
files staged from outside a creation, and every file a rule depends on, such as
one the linker embeds. So this works for a tree configured by any version of the
engine.

They also name what a target is made from: its own rules, those of every target it
depends on, and the rule of each output of another target that one of these names. What
these list, name or have written down as read counts, headers outside the source tree
included. What any other target compiles or links does not. What another target of the
creation copies or generates does, since demos that share a directory find it there,
except for a file that a link of the checked target itself wrote.

An input is what a build opens, by whatever path: the file, and every symbolic
link followed to reach it. One rule leaves things out: what lies in the build
directory is output, which only a build changes, so it is not compared. A link
from the source tree to an output is still an input itself.

The check compares file times. It does not see a deleted input, or one whose
modification time is older than the build because it was restored or came with
the file. A build does see the latter. Neither sees a new header in the source tree
whose suffix is not one of ``_CODE_SUFFIXES``, a new file among the compiler's own
headers or a system's own frameworks, a library found by name in a directory that only
the linker knows of, or one that an object rather than the link line asks for. Nor do
they see a directory outside the build directory that only the compiler, its
configuration or a script that starts it knows of, a search variable such as ``CPATH``
that is not what it was in the last build, a file that a custom command reads but its
rule does not list, unless ``cmake -E copy`` or a relative of it copies the file, or an
input that a link line gives as a file to write, if something other than a link writes it
in the build that links it. Such an input that another link writes while this one runs
goes unseen too, as does a header that is rewritten while a file that includes it
compiles: only a missing dependency between the two lets that happen.

Usage:
    ir_build_record.py begin   --build-dir DIR
    ir_build_record.py publish --build-dir DIR --start-ns N -- <cmake --build arguments>
    ir_build_record.py check   --build-dir DIR TARGET...

``begin`` prints the start in nanoseconds, or exits 1 when the build cannot be
recorded. ``check`` exits 1 when a target is not a current build.
"""

from __future__ import annotations

import argparse
import codecs
import filecmp
import functools
import hashlib
import itertools
import json
import os
import re
import secrets
import shutil
import stat
import sys
import tempfile
import time
import unicodedata
from collections.abc import Callable, Iterator, Set
from dataclasses import dataclass, field
from pathlib import Path
from typing import Any

STATE_DIR = ".ir-build"
RECORD_VERSION = 1

# irreden_package_target's output directory. It holds a second copy of a
# packaged target's executable, which no build of the target itself refreshes.
PACKAGE_DIR = "package"

# ir-run's own search depth, so both see the same set of executables.
MAX_EXE_DEPTH = 8

_ON_WINDOWS = os.name == "nt" or sys.platform in ("msys", "cygwin")

_TARGET_RE = re.compile(r"[A-Za-z0-9_.+-]+")

# Native build-tool options that leave a zero exit status meaning "every named
# target is up to date". Anything else (-n, -q, -t, -i, a variable override)
# can exit zero without that being true.
_SAFE_NATIVE_RE = re.compile(
    r"-[ksw]*([jl][\d.]*)?|--keep-going|--silent|--quiet|--(no-)?print-directory"
    r"|--(jobs|load-average|max-load)(=[\d.]+)?|-O\w*|--output-sync(=\w+)?"
    r"|--jobserver-(auth|fds)=\S+|VERBOSE=\S*|[\d.]+"
)

_CODE_SUFFIXES = frozenset({
    ".c", ".cc", ".cpp", ".cxx", ".m", ".mm", ".h", ".hh", ".hpp", ".hxx", ".inl", ".ipp",
    ".tpp", ".tcc", ".txx", ".inc", ".def", ".rc", ".glsl", ".vert", ".frag", ".comp",
    ".geom", ".metal", ".hlsl", ".lua", ".json", ".cmake", ".in",
})
_CMAKE_LISTS = "CMakeLists.txt"
_SHARED_CODE_DIRS = ("engine", "cmake", "tools")
_SHARED_FILES = (_CMAKE_LISTS, "CMakePresets.json", "CMakeUserPresets.json")
# A generated makefile's copy command: its operands, the last one the destination.
_STAGE_COMMAND_RE = re.compile(r" -E copy(_directory)?(?:_[a-z_]+)? (.+)")
# One that runs the link line which CMake keeps in a file.
_LINK_COMMAND_RE = re.compile(r" -E cmake_link_script (.+)")
# A line that names an output. CMake writes one for each prerequisite, and one
# without any for a recipe that always runs.
_RULE_RE = re.compile(r"([^# \t].*?):(?: (.+))?")
_MAKE_ESCAPE_RE = re.compile(r"\\([ #])|\$(\$)")
# A row of DependInfo.cmake: source, output, format, and the file that lists
# what the compiler or tool read to make the output.
_DEPFILE_ROW_RE = re.compile(r'^  "([^"]*)" "([^"]+)" "[^"]*" "([^"]+)"', re.MULTILINE)
_DEPFILE_WORD_RE = re.compile(r"(?:\\[ #\\]|[^ \t\r\n])+")
_DEPFILE_ESCAPE_RE = re.compile(r"\\([ #\\])|\$(\$)")
_FLAGS_FILE = "flags.make"
# What a linker read, where CMake has it say so.
_LINK_DEPFILE = "link.d"
# A directory the compiler searches, as an options file lists it.
_SEARCH_IN_OPTIONS_RE = re.compile(
    rb'(?:^|\s)-(?:I|isystem|iquote|idirafter)\s*("[^"]*"|(?:\\ |[^\s"])+)', re.MULTILINE)
_COMMENT_LINE_RE = re.compile(rb"^#.*$", re.MULTILINE)
# One target that another depends on, in CMake's makefile of targets.
_DEPENDENCY_RE = re.compile(r"^(\S.*\.dir)/all: (.+\.dir)/all$", re.MULTILINE)
_VARIABLE_RE = re.compile(r"^(\w+) = ?(.*)$", re.MULTILINE)
_REFERENCE_RE = re.compile(r"\$\((\w+)\)")
# A blank that is not ASCII is a character of a word like any other, here as in every
# other text that make, a shell, a compiler or a linker reads.
_SHELL_WORD_RE = re.compile(r"""(?:"(?:\\.|[^"\\])*"|'[^']*'|\\.|[^ \t\r\n"'\\])+""")
# A quoted part of a word, or a character that a backslash keeps from the shell. On
# Windows a backslash before any other character separates directories.
_SHELL_QUOTE_RE = re.compile(r"""'([^']*)'|"((?:\\.|[^"\\])*)"|\\([\\"' ()<>#;&|$`*])""")
# A word of a file of options, which has rules of its own: an open quote runs to the
# end, and a backslash keeps any character. Clang and GCC differ in the blanks.
_LISTED_WORD_RE, _LISTED_WORD_GNU_RE = (re.compile(
    r"""(?:\\.|"(?:\\.|[^"\\])*(?:"|\\?\Z)|'(?:\\.|[^'\\])*(?:'|\\?\Z)|[^%s"'\\]|\\\Z)+""" % blanks,
    re.DOTALL) for blanks in (r" \t\r\n\0", r" \t\v\f\r\n\0"))
_LISTED_QUOTE_RE = re.compile(
    r"""\\(.)|"((?:\\.|[^"\\])*)"?|'((?:\\.|[^'\\])*)'?""", re.DOTALL)
_LISTED_ESCAPE_RE = re.compile(r"\\(.)", re.DOTALL)
# A line of a configuration file, with those that a backslash joins to it, but for comments.
_CONFIGURED_LINE_RE = re.compile(r"[ \t\r\n]+|#[^\n]*|((?:\\\r?\n|\\.|[^\\\n]|\\\Z)+)", re.DOTALL)
_JOINED_LINE_RE = re.compile(r"\\(?:\r?\n|(.))", re.DOTALL)
# What makes of a command more than one program with its arguments.
_SHELL_RE = re.compile(r"[|;&<>]")
# This the shell replaces in double quotes too.
_EXPANDED_RE = re.compile(r"(?<!\\)[$`]")
_CHANGE_DIRECTORY_RE = re.compile(r"""cd (?:/d )?("[^"]*"|(?:\\.|[^ \t"\\])+) && """)
_LAUNCHERS = frozenset({"ccache", "sccache", "distcc"})
# What a script needs in it to give the compiler another place to search.
_GIVES_OPTIONS_RE = re.compile(
    rb"(?<![\w-])-(?:[IFBX]|i[a-z]|Wp|-(?:include|config|sysroot|embed))"
    rb"|(?:^|[\s\"'])@[\w./$]|INCLUDE|CPATH|_OPTIONS", re.MULTILINE)
_SEARCH_OPTION_RE = re.compile(
    r"-(?:I|F|isystem|iquote|idirafter|cxx-isystem|iframework(?!withsysroot)"
    r"|(?P<prefixed>iwithprefix(?:before)?)|(?P<prefix>iprefix))(?P<value>.*)", re.DOTALL)
# Says only which part of the compiler, or which processor, the next word is for.
_PASSING_ON_RE = re.compile(r"-X(?:clang|preprocessor|arch_\w+)")
# The options that leave a search as the others describe it. Any other may name a
# directory, or a file that does.
_IDLE_OPTION_RE = re.compile(
    r"-(?:[SEvw]|[OgmM].*|W(?![pal],).*|f(?!module|plugin|pass-plugin|build-session).*"
    r"|std=.*|stdlib=.*|pthread|pipe|ansi|emit-pch|pedantic(?:-errors)?"
    r"|nostdinc(?:\+\+)?|nostdlibinc|-target=.*|Qunused-arguments)", re.DOTALL)
_SYSTEM_ROOT_RE = re.compile(r"\.sdk(?:/|$)")
# Those whose value is the next word. That of the first is what is compiled.
_VALUED_OPTION_RE = re.compile(
    r"-(?:[cox]|M[FTQ]|arch|include|imacros|include-pch|target)")
_ROOT_OPTION_RE = re.compile(r"-(?:isysroot|-sysroot)(?:=(?P<value>.*))?")
# Where in a word a path can begin.
_PATH_START_RE = re.compile(r"\.{0,2}/|\b[A-Za-z]:[/\\]")
# What can separate the parts of a word that is not known here.
_WORD_PART_RE = re.compile(rf"[,=]|{re.escape(os.pathsep)}")
# Passes the next word, or its own parts, on to the linker.
_TO_LINKER_RE = re.compile(r"-Xlinker|-Wl")
# What the parts of a word of a link line, or of a file that it names, stand between.
_LINK_PART_RE = re.compile(rf"[,=;()\[\]{{}}\"']|{re.escape(os.pathsep)}")
# The same text as a linker script or a list has it, where a quote may only be a character.
_SCRIPT_WORD_RE = re.compile(r"[^ \t\v\f\r\n\0]+")
_SCRIPT_QUOTED_RE = re.compile(r"""(?=(["'])(.*?)\1)""")
_SCRIPT_COMMENT_RE = re.compile(r"/\*.*?\*/", re.DOTALL)
# The options of a link whose value is a file that it writes.
_LINK_OUTPUT_RE = re.compile(
    r"-o|--?(?:output|out-implib|output-def|Map|map|dependency-file|dependency_info"
    r"|object_path_lto|cref-file|pdb)")
# A library, or with a colon a file, that a link looks for in each of its directories.
_LIBRARY_RE = re.compile(r"--?(?:[a-z]+-)?l(?:ibrary)?(?P<name>.*)", re.DOTALL)
_FRAMEWORK_RE = re.compile(r"-(?:[a-z]+_)*framework")
_LIBRARY_FORMS = ("{}", "lib{}.a", "lib{}.so", "lib{}.dylib", "lib{}.tbd", "lib{}.dll.a",
                  "lib{}.lib", "{}.lib", "{}.dll", "lib{}.dll")
_FRAMEWORK_FORMS = ("{0}.framework/{0}", "{0}.framework/{0}.tbd")
_LIBRARY_VARIABLES = ("LIBRARY_PATH", "LPATH")
# Lists of directories that a compiler searches as well.
_SEARCH_VARIABLES = ("CPATH", "C_INCLUDE_PATH", "CPLUS_INCLUDE_PATH", "OBJC_INCLUDE_PATH",
                     "OBJCPLUS_INCLUDE_PATH")
# These can change any option of a compile.
_OPTION_VARIABLES = ("CCC_OVERRIDE_OPTIONS", "CCC_ADD_ARGS", "GCC_EXEC_PREFIX", "COMPILER_PATH")
# What an #include or __has_include is given, wherever it is written: directly, in
# a macro, or on the command line, where a backslash can come before the quote.
_OPERAND_NAME_RE = re.compile(rb'[<"/\\]([^<>"/\\\n]+)(?=[>"\\])')
_SPELLED_RE = rb'[<"]((?:[^<>"\n]*[/\\])?[ \t]*%s)[ \t]*\\?[>"]'
_CONTINUED_RE = re.compile(rb'(?:\\|\?\?/)[ \t]*\r?\n')
_ASKERS = frozenset({b"__has_include", b"__has_include_next", b"__has_embed"})
_WORD_RE = re.compile(rb"\w+")
_HASH_RE = re.compile(rb"#|%:|\?\?=")
# From the first # of a line to its end, or further where a comment may hold that end.
_DIRECTIVE_RE = re.compile(
    rb"^([^\n]*?)((?:#|%:|\?\?=)(?:/\*.*?\*/|[^\n])*)", re.DOTALL | re.MULTILINE)
# What can stand before a directive besides a comment, a byte order mark included.
_BLANKS = b" \t\v\f\r\xef\xbb\xbf"
# A match may have started inside a comment. So what holds the end of one is taken
# for neither a string nor a comment.
_QUOTED_RE = rb'"(?:\\.|(?!\*/)[^"\\\n])*"' rb"|'(?:\\.|[^'\\\n])'"
_LEXEME_RE = re.compile(
    rb"(%s)|//(?![^\n]*\*/)[^\n]*|/\*.*?\*/" % _QUOTED_RE, re.DOTALL)
_WORD_OR_QUOTED_RE = re.compile(rb"%s|(\w+)" % _QUOTED_RE)
_DEFINITION_RE = re.compile(
    rb"(?:#|%:|\?\?=)\s*define\s+(\w+)(\([^()\n]*\))?((?:(?!\*/)[^\n])*)\n?")
# One that neither asks nor defines anything.
_IDLE_RE = re.compile(
    rb"(?:#|%:|\?\?=)\s*(?:include|include_next|import|pragma|error|warning|line)\b(?:(?!\*/).)*",
    re.DOTALL)
_LATER_RE = re.compile(rb"(?:#|%:|\?\?=)\s*(?:if|elif|define)")
_MACRO_NAME_RE = re.compile(rb"\bdefine(?:\s|/\*.*?\*/)+(\w+)", re.DOTALL)
_OPTION_NAME_RE = re.compile(rb"[-/]D[\s\"'\\]*(\w+)")
_PASTE_RE = re.compile(rb"(?:#|\?\?=){2}|%:%:")
# Comes before a name that is only defined or asked about.
_MENTION_RE = re.compile(rb"\b(?:defined\s*\(?|define|undef|(?:el)?ifn?def)\s*\Z")
_ARGUMENT_RE = rb'\\?"[^"\n]*"|<[^>\n]*>|\w+'
_ARGUMENTS_RE = re.compile(
    rb"\s*\(\s*((?:%s)(?:\s*,\s*(?:%s))*)\s*\)" % (_ARGUMENT_RE, _ARGUMENT_RE))
# How a program begins, which a rule can list as read when it runs it. Text can begin
# with the same characters, but a program has a NUL soon after them.
_PROGRAM_MAGIC = (b"\x7fELF", b"MZ", b"\xcf\xfa\xed\xfe", b"\xca\xfe\xba\xbe")
_HEAD_LENGTH = 4096
# This macro stands for an underscore on some systems, and no file says so.
_UNDERSCORE_MACRO = b"__USER_LABEL_PREFIX__"
# Stands for a computed name, which can be any.
_ANY_NAME = "*"
_CMAKE_DEPENDS_RE = re.compile(r"set\(CMAKE_MAKEFILE_DEPENDS\n(.*?)\n  \)", re.DOTALL)
# How a library of objects begins.
_ARCHIVE_MAGIC = b"!<arch>"
# How a file begins that names no other for a linker to read: a program, a library, or
# an object for Windows or of LLVM.
_NO_LIST_MAGIC = (*_PROGRAM_MAGIC, _ARCHIVE_MAGIC, b"BC\xc0\xde", b"\xde\xc0\x17\x0b",
                  b"d\x86", b"d\xaa", b"L\x01", b"\0\0\xff\xff")
# A stub of a library, which is text. Those of a system name only what it comes with.
_STUB_MAGIC = b"--- !tapi"
# What make keeps of the depfiles.
_KEPT_DEPFILES = ("compiler_depend.internal", "compiler_depend.make")
# Rewritten by every compile and too many to read again; no digest means changed.
_COMPILE_OUTPUTS = (".o", ".obj", ".d")
_SKIPPED_DIRS = frozenset({"save_files", "__pycache__"})
# More links than any system follows for one path; ends a link that names itself.
_MAX_LINKS = 64
_SECOND_NS = 1_000_000_000
# A larger file is taken for changed whenever it was written.
_MAX_DIGESTED = 1 << 20
# Older than any source. Zero can read as a missing file.
_OLDEST_NS = _SECOND_NS


# For each linked output, the state in which its own link left the files that it wrote
# besides that.
_Linked = dict[str, dict[str, list[int]]]


class StaleBuild(Exception):
    """A target's executable is not proven to match its sources."""

    def __init__(self, target: str, reason: str, newer: Path | None = None) -> None:
        super().__init__(reason)
        self.target = target
        self.reason = reason
        self.newer = newer


class OutsideOutput(Exception):
    """Outputs that may be stale lie where this module changes nothing."""

    def __init__(self, outputs: list[Path]) -> None:
        super().__init__("these outputs may lack an input's latest content, and they are not in "
                         "the build directory; delete each and build the target twice: "
                         + ", ".join(map(str, outputs)))


def _records_dir(build_dir: Path) -> Path:
    return build_dir / STATE_DIR / "records"


def _held_dir(build_dir: Path) -> Path:
    """Where the records wait while a build runs."""
    return build_dir / STATE_DIR / "held"


def _generation_path(build_dir: Path) -> Path:
    return build_dir / STATE_DIR / "generation"


def _generation(build_dir: Path) -> str:
    """The name of the latest build started in ``build_dir``; empty without one."""
    try:
        return _generation_path(build_dir).read_text(encoding="utf-8")
    except OSError:
        return ""


def _settled_path(build_dir: Path) -> Path:
    return build_dir / STATE_DIR / "settled"


def _linked_path(build_dir: Path) -> Path:
    return build_dir / STATE_DIR / "linked"


def _record_path(build_dir: Path, target: str) -> Path:
    return _records_dir(build_dir) / f"{target}.json"


def _decoded(text: bytes) -> str:
    """``text`` as names in it are given to the system, whatever its bytes are."""
    if os.name == "nt":
        return text.decode("utf-8", errors="surrogateescape")
    return os.fsdecode(text)


def _text(path: Path) -> str:
    """The content of a file that CMake, make or a compiler wrote."""
    return _decoded(path.read_bytes()).replace("\r\n", "\n")


def _is_binary(text: bytes, magic: tuple[bytes, ...]) -> bool:
    """Whether what begins with ``text`` is of a kind in ``magic``, and no text."""
    return text.startswith(magic) and b"\0" in text[:_HEAD_LENGTH]


def read_cache(build_dir: Path) -> dict[str, str]:
    """``CMakeCache.txt`` as ``{name: value}``; empty when the tree is not configured."""
    try:
        text = _text(build_dir / "CMakeCache.txt")
    except OSError:
        return {}
    entries = {}
    for line in text.split("\n"):
        name, separator, value = line.partition("=")
        if separator and not line.startswith(("#", "//")):
            entries[name.partition(":")[0]] = value
    return entries


def parse_build_args(args: list[str], environ: dict[str, str]) -> tuple[list[str], bool]:
    """``(explicit targets, whether exit 0 proves them built)``."""
    split = args.index("--") if "--" in args else len(args)
    targets: list[str] = []
    collecting = False
    for arg in args[:split]:
        if arg in ("--target", "-t"):
            collecting = True
        elif arg.startswith(("--target=", "-t=")):
            targets.append(arg.partition("=")[2])
            collecting = False
        elif arg.startswith("-"):
            collecting = False
        elif collecting:
            targets.append(arg)

    native = args[split + 1:]
    for name in ("MAKEFLAGS", "GNUMAKEFLAGS"):
        words = environ.get(name, "").split()
        # make drops the dash from the leading cluster of short options.
        if words and not words[0].startswith("-") and "=" not in words[0]:
            words[0] = f"-{words[0]}"
        native += [word for word in words if word != "--"]
    certifies = all(_SAFE_NATIVE_RE.fullmatch(word) for word in native)
    return [t for t in dict.fromkeys(targets) if _TARGET_RE.fullmatch(t)], certifies


def _is_executable(path: Path, windows: bool) -> bool:
    try:
        info = path.lstat()
        if not stat.S_ISREG(info.st_mode):
            return False
        if not windows:
            return bool(info.st_mode & stat.S_IXUSR)
        if path.suffix.lower() == ".exe":
            return True
        # Windows has no execute bit; MSYS reads one from the file's first bytes.
        with path.open("rb") as stream:
            return stream.read(2) in (b"#!", b"MZ")
    except OSError:
        return False


def find_executables(build_dir: Path, target: str,
                     windows: bool = _ON_WINDOWS,
                     ) -> list[Path]:
    """Every file ``ir-run`` could launch as ``target``, sorted.

    On Windows both spellings count: which one runs depends on the target.
    """
    names = (target, f"{target}.exe") if windows else (target,)
    found: list[Path] = []
    for root, dirs, files in os.walk(build_dir):
        here = Path(root)
        depth = len(here.relative_to(build_dir).parts)
        if depth == 0:
            dirs[:] = [d for d in dirs if d not in (PACKAGE_DIR, STATE_DIR)]
        if depth + 1 >= MAX_EXE_DEPTH:
            dirs.clear()
        for name in names:
            if name in files and _is_executable(here / name, windows):
                found.append(here / name)
    return sorted(found)


def _identity(exe: Path, build_dir: Path) -> dict[str, Any]:
    info = exe.stat()
    return {"path": exe.relative_to(build_dir).as_posix(),
            "size": info.st_size, "mtime_ns": info.st_mtime_ns}


def _discard_held(build_dir: Path) -> None:
    held = _held_dir(build_dir)
    if held.exists():
        shutil.rmtree(held)


@dataclass(frozen=True)
class _Made:
    """A file in the build directory, as a build found it."""

    mtime_ns: int
    # Unlike the other time, this one moves when a file is put there by a rename
    # or by a copy that keeps its age.
    ctime_ns: int
    # Of its content. Empty for a file no build is known to have written.
    digest: str = ""

    def is_as(self, other: _Made) -> bool:
        return ((self.mtime_ns, self.ctime_ns) == (other.mtime_ns, other.ctime_ns)
                or (self.digest != "" and self.digest == other.digest))


@dataclass(frozen=True)
class _Settled:
    """What the last build whose start was settled found."""

    start_ns: int
    # The directories it listed in full: a file it does not name there is new.
    roots: frozenset[str]
    # The modification time of each file outside the build directory.
    files: dict[str, int]
    # The files in it.
    made: dict[str, _Made]
    # Where in it links from outside lead, whether or not anything is there.
    exposed: frozenset[str]


def _load_settled(build_dir: Path) -> _Settled | None:
    try:
        state = json.loads(_settled_path(build_dir).read_text(encoding="utf-8"))
        return _Settled(int(state["start_ns"]), frozenset(state["roots"]), dict(state["files"]),
                        {path: _Made(*made) for path, made in state["made"].items()},
                        frozenset(state["exposed"]))
    except (OSError, ValueError, KeyError, TypeError, AttributeError):
        return None


def _store_settled(build_dir: Path, settled: _Settled) -> None:
    with tempfile.NamedTemporaryFile("w", encoding="utf-8", dir=build_dir / STATE_DIR,
                                     prefix="settled.", delete=False) as stream:
        json.dump({"start_ns": settled.start_ns, "roots": sorted(settled.roots),
                   "files": settled.files, "exposed": sorted(settled.exposed),
                   "made": {path: (made.mtime_ns, made.ctime_ns, made.digest)
                            for path, made in settled.made.items()}}, stream)
    os.replace(stream.name, _settled_path(build_dir))


def _left_state(path: str) -> list[int] | None:
    """What tells a file that a link wrote from another in its place."""
    try:
        info = os.stat(path)
    except OSError:
        return None
    return [info.st_mtime_ns, info.st_size, info.st_ino]


def _load_linked(build_dir: Path) -> _Linked:
    try:
        stored = json.loads(_linked_path(build_dir).read_text(encoding="utf-8"))
        return {output: dict(left) for output, left in stored.items()}
    except (OSError, ValueError, TypeError, AttributeError):
        return {}


def _store_linked(build_dir: Path, linked: _Linked) -> None:
    with tempfile.NamedTemporaryFile("w", encoding="utf-8", dir=build_dir / STATE_DIR,
                                     prefix="linked.", delete=False) as stream:
        json.dump(linked, stream)
    os.replace(stream.name, _linked_path(build_dir))


def begin(build_dir: Path) -> int:
    """Set every record aside, name the build and return its start time.

    Records still held from an earlier build belong to one that did not finish.

    The time is the modification time of the file that holds the name, so it
    comes from the clock that stamps the sources rather than the host's.

    Raises ``OutsideOutput`` before it changes any output.
    """
    state = build_dir / STATE_DIR
    state.mkdir(parents=True, exist_ok=True)
    _discard_held(build_dir)
    if _records_dir(build_dir).exists():
        os.replace(_records_dir(build_dir), _held_dir(build_dir))
    targets = list(_with_sources(_present_rule_dirs(build_dir)))
    all_rules = _rules(build_dir, targets)
    rules = _existing(all_rules)
    commands = _Commands(all_rules, build_dir, _load_linked(build_dir))
    with tempfile.NamedTemporaryFile("w", encoding="utf-8", dir=state,
                                     prefix="generation.", delete=False) as stream:
        stream.write(secrets.token_hex(16))
    start_ns = os.stat(stream.name).st_mtime_ns
    written_s, unusable = _last_written(rules, start_ns // _SECOND_NS)
    while start_ns // _SECOND_NS <= written_s:
        time.sleep(((written_s + 1) * _SECOND_NS - start_ns) / _SECOND_NS)
        os.utime(stream.name)
        start_ns = os.stat(stream.name).st_mtime_ns
    os.replace(stream.name, _generation_path(build_dir))
    # After the wait, so an edit that the scan misses is one that make sees.
    before = _load_settled(build_dir)
    scan = _Scan(before, build_dir)
    made = _made(build_dir, before)
    aged = [*unusable, *_unproven(build_dir, targets, rules, commands, scan, made, written_s)]
    _make_old(build_dir, aged, {rule.output for rule in rules
                                if rule.copies and not rule.prerequisites})
    for path in {str(output) for output in aged} & made.keys():
        info = _lstat(Path(path))
        if info is None:
            del made[path]
            continue
        made[path] = _Made(info.st_mtime_ns, info.st_ctime_ns, made[path].digest)
    _store_settled(build_dir, _Settled(start_ns, frozenset(scan.roots), scan.files, made,
                                       frozenset(scan.exposed)))
    return start_ns


def publish(build_dir: Path, start_ns: int, args: list[str],
            environ: dict[str, str]) -> list[str]:
    """Record every named target with one executable; return notes on the rest.

    The records of the other targets come back as they were. A target with no
    executable (``help``, ``format-changed``) is not an error and gets no note.
    """
    targets, certifies = parse_build_args(args, environ)
    if not certifies:
        _discard_held(build_dir)
        return ["native build options do not prove the targets are up to date; "
                "no build record written, and earlier ones dropped"]
    _records_dir(build_dir).mkdir(parents=True, exist_ok=True)
    held = {path.stem: path for path in _held_dir(build_dir).glob("*.json")
            if path.stem not in targets}
    late = _held_up(build_dir, start_ns, targets, list(held))
    for target in held.keys() - late.keys():
        os.replace(held[target], _records_dir(build_dir) / held[target].name)
    _discard_held(build_dir)
    cache = read_cache(build_dir)
    notes = []
    for target in targets:
        if target in late:
            notes.append(f"{late[target]}; no build record written for {target}, build the "
                         "target again")
            continue
        executables = find_executables(build_dir, target)
        if len(executables) > 1:
            notes.append(f"{target} matches {len(executables)} executables "
                         f"({', '.join(map(str, executables))}); no build record written")
        if len(executables) != 1:
            continue
        record = {
            "version": RECORD_VERSION,
            "target": target,
            "source_root": cache.get("CMAKE_HOME_DIRECTORY", ""),
            "build_type": cache.get("CMAKE_BUILD_TYPE", ""),
            "start_ns": start_ns,
            "executable": _identity(executables[0], build_dir),
        }
        path = _record_path(build_dir, target)
        with tempfile.NamedTemporaryFile("w", encoding="utf-8", dir=path.parent,
                                         suffix=".tmp", delete=False) as stream:
            json.dump(record, stream, indent=2)
        os.replace(stream.name, path)
    return notes


def _source_dir(binary: Path) -> Path | None:
    """The source of a binary directory, which its ``cmake_install.cmake`` names."""
    try:
        text = _text(binary / "cmake_install.cmake")
    except OSError:
        return None
    named = text.partition("\n")[0].partition("directory: ")[2]
    return Path(named) if named else None


def _creation_dir(exe: Path, build_dir: Path, source_root: Path) -> Path | None:
    """The source directory of the creation that builds ``exe``.

    A creation split over several CMake directories is taken whole: the walk
    goes up while the parent also has a CMakeLists.txt, and stops below the
    engine's own ``creations/``.
    """
    for binary in exe.parents:
        creation = _source_dir(binary)
        if creation is not None or binary == build_dir:
            break
    if creation is None or creation == source_root or not creation.is_dir():
        return None
    shared = (source_root, source_root / "creations")
    while creation.parent not in shared and (creation.parent / _CMAKE_LISTS).is_file():
        creation = creation.parent
    return creation


@dataclass(frozen=True)
class _Copy:
    """One copy command of a recipe."""

    sources: list[Path]
    destination: Path
    # Whether it copies what the sources hold, and not the sources themselves.
    is_content: bool

    @classmethod
    def of(cls, words: list[str], here: Path, *, is_content: bool) -> _Copy:
        """The copy of ``words``, what follows the command's name, when it runs in ``here``."""
        ends = [index for index, word in enumerate(words) if _SHELL_RE.match(word)]
        words = words[:ends[0]] if ends else words
        if "-t" in words[:-1]:
            at = words.index("-t")
            return cls([here / word for word in (*words[:at], *words[at + 2:])],
                       here / words[at + 1], is_content)
        return cls([here / word for word in words[:-1]], here / words[-1] if words else here,
                   is_content)

    def place_of(self, source: Path, path: str) -> str:
        """Where the copy of ``path`` lies, one of the files that a copy of ``source`` takes."""
        if self.is_content:
            return os.path.join(self.destination, os.path.relpath(path, source))
        return str(self.destination / source.name if self.destination.is_dir()
                   else self.destination)


@dataclass(frozen=True)
class _Rule:
    """One output of a generated makefile, or a name that stands for no file."""

    output: Path
    # Where its recipe runs, and its listed inputs are relative to.
    binary: Path
    prerequisites: list[Path]
    # What its recipe copies, in that order.
    copies: list[_Copy]
    # What the compiler or tool wrote down as read, if it does.
    depfile: Path | None = None
    # What it compiles. No search leads to it, unlike the rest of the depfile.
    source: str = ""
    # Where the makefiles keep the options that a target's compiles share.
    rule_dir: Path | None = None
    # The commands that make it, but for those that only show a message.
    recipe: list[str] = field(default_factory=list)
    # The files that hold its link lines.
    links: list[Path] = field(default_factory=list)

    @property
    def staged(self) -> list[Path]:
        """What its recipe copies, which make does not compare with the output."""
        return [source for copy in self.copies for source in copy.sources]

    @property
    def is_generated(self) -> bool:
        """Whether commands of the project make it from files that the rule lists."""
        return (not self.source and not self.links and self.rule_dir is not None
                and bool(self.prerequisites and self.recipe)
                # Those are steps of CMake's own.
                and self.output.parent != self.rule_dir)


def _listed_rule_dirs(build_dir: Path) -> list[Path]:
    """The rule directory of every target CMake last generated.

    Raises ``FileNotFoundError`` when it generated no makefiles.
    """
    listing = build_dir / "CMakeFiles" / "TargetDirectories.txt"
    return [Path(line) for line in _text(listing).split("\n") if line]


def _present_rule_dirs(build_dir: Path) -> list[Path]:
    """The rule directory of every target that has had one.

    A target that is gone after a branch switch keeps its outputs, and comes
    back with them.
    """
    found: list[Path] = []
    for directory, dirs, _ in os.walk(build_dir):
        here = Path(directory)
        if here == build_dir:
            dirs[:] = [d for d in dirs if d not in (PACKAGE_DIR, STATE_DIR)]
        if here.name == "CMakeFiles":
            found += [here / name for name in dirs if name.endswith(".dir")]
            dirs.clear()
    return found


def _with_sources(rule_dirs: list[Path]) -> Iterator[tuple[Path, Path, Path]]:
    """``(source directory, binary directory, rule directory)`` of each that has rules."""
    sources: dict[Path, Path | None] = {}
    for rule_dir in rule_dirs:
        binary = rule_dir.parent.parent
        if binary not in sources:
            sources[binary] = _source_dir(binary)
        source = sources[binary]
        if source is not None and (rule_dir / "build.make").is_file():
            yield source, binary, rule_dir


def _rules(build_dir: Path, targets: list[tuple[Path, Path, Path]]) -> list[_Rule]:
    """The rule of every output, whether or not it is there."""
    return [*_configure_rules(build_dir),
            *(rule for _, binary, rule_dir in targets
              for rule in _read_rules(build_dir, binary, rule_dir))]


def _existing(rules: list[_Rule]) -> list[_Rule]:
    return [rule for rule in rules if rule.output.is_file()]


def _read_rules(build_dir: Path, binary: Path, rule_dir: Path) -> list[_Rule]:
    """The rules of one target's makefile."""
    try:
        listed = _text(rule_dir / "DependInfo.cmake")
    except OSError:
        listed = ""
    compiled = {build_dir / output: (build_dir / depfile, source)
                for source, output, depfile in _DEPFILE_ROW_RE.findall(listed)}
    rules: dict[str, _Rule] = {}
    rule = None
    text = _text(rule_dir / "build.make")
    for line in text.split("\n"):
        if line.startswith("\t"):
            # One that make does not show is a progress message.
            if rule and not line.startswith("\t@"):
                rule.recipe.append(line[1:])
            link = _LINK_COMMAND_RE.search(line) if rule else None
            if rule and link:
                rule.links.append(binary / _command_words(_made_plain(link[1]))[0])
            command = _STAGE_COMMAND_RE.search(line) if rule else None
            if rule and command:
                moved = _CHANGE_DIRECTORY_RE.match(line, 1)
                here = binary / _command_words(_made_plain(moved[1]))[0] if moved else binary
                rule.copies.append(_Copy.of(_command_words(_made_plain(command[2])), here,
                                            is_content=bool(command[1])))
            continue
        header = _RULE_RE.fullmatch(line)
        if not header:
            continue
        # Relative to the top of the tree, so an output or a rule's name lies in it.
        name, prerequisite = (_MAKE_ESCAPE_RE.sub(r"\1\2", word or "")
                              for word in header.groups())
        if name not in rules:
            output = build_dir / name
            rules[name] = _Rule(output, binary, [], [], *compiled.get(output, (None, "")), rule_dir)
        rule = rules[name]
        if prerequisite:
            rule.prerequisites.append(build_dir / prerequisite)
    return list(rules.values())


def _configured(build_dir: Path) -> Path:
    """The file CMake compares its inputs with; an old one makes it run again."""
    return build_dir / "CMakeFiles" / "cmake.check_cache"


def _configure_rules(build_dir: Path) -> list[_Rule]:
    """The rule by which CMake itself decides to generate the tree again."""
    files = build_dir / "CMakeFiles"
    try:
        text = _text(files / "Makefile.cmake")
    except FileNotFoundError:
        return []
    depends = _CMAKE_DEPENDS_RE.search(text)
    names = re.findall(r'"([^"]+)"', depends[1]) if depends else []
    return [_Rule(_configured(build_dir), build_dir,
                  [build_dir / name for name in names], [])]


def _last_written(rules: list[_Rule], now_s: int) -> tuple[int, list[Path]]:
    """``(the latest second in which an output was written, the outputs dated after now_s)``.

    An output from the future would hide every edit until then.
    """
    latest_s = 0
    future = []
    for rule in rules:
        written_s = rule.output.stat().st_mtime_ns // _SECOND_NS
        if written_s > now_s:
            future.append(rule.output)
        else:
            latest_s = max(latest_s, written_s)
    return latest_s, future


def _make_old(build_dir: Path, outputs: list[Path], unlisted: set[Path]) -> None:
    """Date ``outputs`` before any source, or raise ``OutsideOutput`` and change none.

    Those that are ``unlisted``, whose rule lists nothing it is made from, are deleted: make
    keeps one of any age.
    """
    outside = [output for output in outputs if not output.resolve().is_relative_to(build_dir)]
    if outside:
        raise OutsideOutput(outside)
    for output in set(outputs):
        if output in unlisted:
            output.unlink()
            continue
        if output.stat().st_nlink > 1:
            _unshare(build_dir, output)
        os.utime(output, ns=(_OLDEST_NS, _OLDEST_NS))


def _unshare(build_dir: Path, output: Path) -> None:
    """Put a copy in the place of ``output``, whose other hard links may lie anywhere."""
    copy = build_dir / STATE_DIR / "unshared"
    # An interrupted build may have left one that cannot be written to.
    copy.unlink(missing_ok=True)
    shutil.copy2(output, copy)
    os.replace(copy, output.resolve())


class _Scan:
    """The files there are now, compared with those the last settled build found."""

    def __init__(self, before: _Settled | None, build_dir: Path) -> None:
        self.before = before
        self.build_dir = build_dir
        self.roots: set[str] = set()
        self.files: dict[str, int] = {}
        self.changed: dict[str, os.stat_result] = {}
        # Where a compile or CMake searches: the new files, and the changed links.
        self.new: set[str] = set()
        self.moved_links: set[str] = set()
        # Where links lead into the build directory.
        self.exposed: set[str] = set()

    def _is_since(self, info: os.stat_result) -> bool:
        """Whether something was changed, or put where it is, after the last build started."""
        return (self.before is not None
                and max(info.st_mtime_ns, info.st_ctime_ns) > self.before.start_ns)

    def look(self, paths: Iterator[Path], root: str = "", *, searched: bool = False,
             named: bool = False) -> bool:
        """Take in ``paths``, and return whether one is new or changed.

        ``root`` names a complete listing. A file missing from the last listing
        of the same root is new, whatever its time; elsewhere only times tell, and
        where a compile searches, or for what a command has ``named``, also those of
        the directories above it.
        """
        before = self.before
        listed = before is not None and root in before.roots
        self.roots.update([root] if root else [])
        found = False
        top = Path(root.partition(" ")[2])

        @functools.cache
        def is_changed(directory: Path) -> bool:
            return (self._is_since(directory.stat())
                    or directory != top and directory != directory.parent
                    and is_changed(directory.parent))

        for path in paths:
            try:
                info = path.lstat()
                if stat.S_ISLNK(info.st_mode):
                    end = Path(os.path.realpath(path))
                    if end.is_relative_to(self.build_dir):
                        self.exposed.add(str(end))
                    # A link to nothing is no file to anyone who opens it.
                    if not end.exists():
                        continue
            except OSError:
                continue
            name = str(path)
            self.files[name] = info.st_mtime_ns
            if before is None:
                continue
            known_ns = before.files.get(name)
            if known_ns is None:
                if not (listed or info.st_mtime_ns > before.start_ns or (searched or named)
                        and (self._is_since(info) or is_changed(path.parent))):
                    continue
                if searched:
                    self.new.add(name)
            elif known_ns == info.st_mtime_ns:
                continue
            if searched and stat.S_ISLNK(info.st_mode):
                self.moved_links.add(name)
            self.changed[name] = info
            found = True
        return found


def _unproven(build_dir: Path, targets: list[tuple[Path, Path, Path]], rules: list[_Rule],
              commands: _Commands, scan: _Scan, made: dict[str, _Made],
              written_s: int) -> Iterator[Path]:
    """Each output that make would keep although it may lack an input's latest content.

    A changed file is left to make when it is of a later second than
    ``written_s``, and so than every output. A link never is: make compares the
    file it leads to.
    """
    roots = _source_roots(build_dir, targets)
    scan.look(path for path in {path for rule in rules for path in rule.prerequisites}
              if not path.is_relative_to(build_dir) for path in _opened(path, build_dir))
    for root in roots:
        scan.look(_walk(root, build_dir, code_only=True), f"code {root}", searched=True)
    for directory in _outermost(commands.searched()):
        if not directory.is_relative_to(build_dir) and not _reached(directory, roots):
            scan.look(_names(directory, build_dir), f"names {directory}", searched=True)
    # A rule can copy what its own link wrote just before.
    left = {rule.output: commands.left_by(rule) for rule in rules if rule.staged}
    restaged = {(source, own): scan.look(_staged(source, own, build_dir), f"all {source}")
                for source, own in {(source, left[rule.output])
                                    for rule in rules for source in rule.staged}}
    renamed = {path for path in commands.named()
               if not Path(path).is_relative_to(build_dir)
               and scan.look(_opened(Path(path), build_dir), named=True)}
    names = _new_names(scan, build_dir)
    if scan.before is None:
        yield from (rule.output for rule in rules)
        return

    copied = _Copied(build_dir, _changed(scan.before, made))
    # By file number: a compiler may spell a path in another case.
    unseen = {(info.st_dev, info.st_ino) for info in scan.changed.values()
              if stat.S_ISLNK(info.st_mode) or info.st_mtime_ns // _SECOND_NS <= written_s}

    @functools.cache
    def is_unseen(path: str) -> bool:
        return any((info.st_dev, info.st_ino) in unseen
                   for info in map(_lstat, _opened(Path(path), build_dir)) if info)

    compiles = _Compiles(rules, commands)
    seeking = {rule.output for rule, _ in compiles.seeking(names)} if names else set()
    if scan.new and _configured(build_dir).is_file():
        yield _configured(build_dir)
    for rule in rules:
        if (any(restaged[source, left[rule.output]] for source in rule.staged)
                or copied.older(rule)
                or renamed and not renamed.isdisjoint(commands.named_by(rule))):
            yield rule.output
        elif unseen or names:
            if rule.depfile is not None and not rule.depfile.is_file():
                yield rule.output
            elif (rule.output in seeking
                    or any(is_unseen(str(path)) for path in rule.prerequisites)
                    or any(map(is_unseen, compiles.inputs(rule)))):
                yield rule.output
    yield from (rule.output for rule, _ in _outdated(
        compiles, scan.before, made, [rule for rule in rules if rule.is_generated]))


def _lstat(path: Path) -> os.stat_result | None:
    try:
        return path.lstat()
    except OSError:
        return None


def _folded(name: str) -> str:
    """What two spellings share that some file system takes for one name."""
    return (name.lower() if name.isascii()
            else unicodedata.normalize("NFC", unicodedata.normalize("NFD", name).casefold()))


def _name(path: str) -> str:
    """What two paths must share for one ``#include`` to find either."""
    return _folded(os.path.basename(path))


def _new_names(scan: _Scan, build_dir: Path) -> set[str]:
    """The names under which a search may now find a file it did not find before."""
    names = {_name(path) for path in scan.new}
    for path in scan.moved_links:
        if os.path.isdir(path):
            names.update(_name(str(found)) for found in _names(Path(path), build_dir))
    return names


def _directives(text: bytes) -> list[bytes]:
    """The lines of ``text`` that may be directives, without most comments."""
    def without_comment(found: re.Match[bytes]) -> bytes:
        lines = found[0].split(b"\n")
        # Not a comment if it began in a string, and then these are directives.
        if found[1] or any(map(_HASH_RE.search, lines[1:])):
            return found[0]
        return b" "

    directives = []
    for before, directive in _DIRECTIVE_RE.findall(text):
        if before.strip(_BLANKS) and b"*/" not in before and b"*/" not in directive:
            continue
        if b"/" in directive:
            directive = _LEXEME_RE.sub(without_comment, directive)
            earlier, end, rest = directive.partition(b"*/")
            # The rest of a comment that began on an earlier line.
            if end and not any(map(earlier.__contains__, (b"/*", b'"', b"'"))):
                directive = rest.lstrip()
        directives.append(directive)
    return directives


@dataclass(frozen=True)
class _Macro:
    """A definition in a source file."""

    name: bytes
    # None for a macro that takes no arguments.
    parameters: frozenset[bytes] | None
    body: bytes


class _Askers:
    """The macros by which some files ask whether a header exists.

    Only an #if can ask, with the names on its line and what those are defined
    as. A name that is not plainly there makes a file ask for any. So does each use
    of a macro that this cannot follow.
    """

    def __init__(self, sources: dict[str, bytes], options: dict[str, bytes]) -> None:
        self.options = options
        self.macros: list[_Macro] = []
        # What the directives of each file say, other than definitions.
        self.uses: dict[str, list[bytes]] = {}
        # The words each file can give a ##, which itself is one of them.
        self.words: dict[str, set[bytes]] = {}
        self.defined = {name for text in sources.values() for name in _MACRO_NAME_RE.findall(text)}
        for path, text in sources.items():
            self._read(path, _directives(text))
        for path, text in options.items():
            self.defined.update(_OPTION_NAME_RE.findall(text))
            self.words[path] = set(_WORD_RE.findall(_SEARCH_IN_OPTIONS_RE.sub(b" ", text)))
            if _PASTE_RE.search(text):
                self.words[path].add(b"##")
        # Those that ask for what they are given, and those that may ask for any name.
        self.handing = set(_ASKERS)
        self.joining: set[bytes] = set()
        self._follow()
        self._parts = {name[start:end] for name in self.handing | self.joining
                       for start in range(len(name)) for end in range(start + 1, len(name) + 1)}
        self._parts = (self._parts - self.handing - self.joining) | {b"##"}

    def _read(self, path: str, directives: list[bytes]) -> None:
        uses = self.uses[path] = []
        words = self.words[path] = set()
        for directive in directives:
            # One in a comment can come before the real one of the same line.
            alone = not _LATER_RE.search(directive, 1)
            if alone and _IDLE_RE.fullmatch(directive):
                continue
            definition = _DEFINITION_RE.fullmatch(directive) if alone else None
            if definition:
                name, listed, body = definition.groups()
                parameters = None if listed is None else frozenset(
                    (b"__VA_ARGS__", *_WORD_RE.findall(listed)))
                self.macros.append(_Macro(name, parameters, body))
                words.update(set(_WORD_OR_QUOTED_RE.findall(body)) - (parameters or frozenset()))
            else:
                uses.append(directive)
                words.update(_WORD_OR_QUOTED_RE.findall(directive))
            if _PASTE_RE.search(directive):
                words.add(b"##")
        if _UNDERSCORE_MACRO in words:
            words.add(b"_")

    def _follow(self) -> None:
        """Find every macro whose use asks, through others too."""
        size = -1
        while size != len(self.handing) + len(self.joining):
            size = len(self.handing) + len(self.joining)
            names = self.handing | self.joining
            for macro in self.macros:
                if names.isdisjoint(_WORD_RE.findall(macro.body)):
                    continue
                for given in self._asked(macro.body, macro):
                    (self.handing if given else self.joining).add(macro.name)

    def _asked(self, text: bytes, macro: _Macro | None) -> Iterator[bool]:
        """Whether ``macro`` is given the name, for each name ``text`` asks for but does not say."""
        for found in _WORD_OR_QUOTED_RE.finditer(text):
            name = found[1]
            if name not in self.handing and name not in self.joining:
                continue
            if _MENTION_RE.search(text[max(0, found.start() - 64):found.start()]):
                continue
            call = _ARGUMENTS_RE.match(text, found.end())
            if name in self.joining:
                yield False
            elif not call:
                # Another name for this one, if there is nothing else to it.
                yield (macro is not None and macro.parameters is None
                       and not text[found.end():].strip())
            else:
                for argument in re.findall(_ARGUMENT_RE, call[1]):
                    if macro and macro.parameters and argument in macro.parameters:
                        yield True
                    elif not self._is_plain(argument, macro, direct=name in _ASKERS):
                        yield False

    def _is_plain(self, argument: bytes, macro: _Macro | None, *, direct: bool) -> bool:
        """Whether ``argument`` is the name of a header as it stands."""
        if not argument.startswith(b"<"):
            return argument.endswith(b'"')
        if direct and macro is None:
            return True
        # Elsewhere the name is a row of words, and each can be a macro.
        words = set(_WORD_RE.findall(argument))
        return (words.isdisjoint(self.defined)
                and (macro is None or words.isdisjoint(macro.parameters or ())))

    def asking_any(self) -> Iterator[str]:
        """The files that make a compile ask for any name."""
        names = self.handing | self.joining
        for path, text in self.options.items():
            if any(map(text.__contains__, names)):
                yield path
        for path, directives in self.uses.items():
            if not names.isdisjoint(self.words[path]) and any(
                    True for directive in directives for _ in self._asked(directive, None)):
                yield path

    def parts(self, path: str) -> set[bytes]:
        """The words of a file that a ## may put together to one that asks."""
        return self.words.get(path, set()) & self._parts

    def can_join(self, parts: frozenset[bytes]) -> bool:
        """Whether ``parts`` are enough to put together the name of one that asks."""
        if b"##" not in parts:
            return False
        for name in self.handing | self.joining:
            reached = {0}
            for end in range(1, len(name) + 1):
                if any(name[start:end] in parts for start in reached):
                    reached.add(end)
            if len(name) in reached:
                return True
        return False


class _Compiles:
    """What each compile read, and which files it looked for by name.

    Most compiles of a tree read the same files, so each is looked at once.
    """

    def __init__(self, rules: list[_Rule], commands: _Commands) -> None:
        self.rules = [rule for rule in rules if rule.depfile and rule.depfile.is_file()]
        self.links = [rule for rule in rules if rule.links]
        self.commands = commands
        self._inputs: dict[Path, frozenset[str]] = {}
        self._joined: dict[Path, dict[str, str]] = {}

    def told(self, rule: _Rule) -> frozenset[str]:
        """What a compile or a link takes in besides what it wrote down as read.

        Another rule may leave its output alone when it comes out the same, so that it is
        older than what the rule lists proves nothing.
        """
        named = self.commands.named_by(rule)
        return named.union(map(str, rule.prerequisites)) if rule.source or rule.links else named

    def inputs(self, rule: _Rule) -> frozenset[str]:
        found = self._inputs.get(rule.output)
        if found is None:
            joined = self._joined.setdefault(rule.binary, {})
            words = _depfile_words(rule)
            for word in words - joined.keys():
                joined[word] = os.path.join(rule.binary, word)
            found = self._inputs[rule.output] = frozenset(map(joined.__getitem__, words))
        return found

    def every_input(self) -> set[str]:
        return set().union(*map(self.inputs, self.rules),
                           *map(self.told, [*self.rules, *self.links]))

    def seeking(self, names: set[str]) -> Iterator[tuple[_Rule, set[str]]]:
        """Each compile that may have looked for one of ``names``, and the spellings it used.

        Where in a file a name stands is not looked at: whatever hands it to the
        preprocessor, its text has to be there. The exception is a name the
        preprocessor puts together, for which a file asks for any name.
        """
        # A linker lists what it read as well, but looks for no header.
        rules = [rule for rule in self.rules if rule.depfile.name != _LINK_DEPFILE]
        searches = {rule.output: self.commands.search(rule) for rule in rules}
        inputs = set().union(*map(self.inputs, rules))
        sources = _read_texts(inputs)
        # A comment there gives the options of one source, which its command has too.
        options = {path: _COMMENT_LINE_RE.sub(b"", text) for path, text in _read_texts(
            {str(rule.rule_dir / _FLAGS_FILE) for rule in rules}).items()}
        options |= {definitions: os.fsencode(definitions) for search in searches.values()
                    if (definitions := search.definitions)}
        spelled = {path: spellings for path, text in (sources | options).items()
                   if (spellings := _spellings(text, names))}
        for path in inputs:
            if _name(path) in names:
                spelled.setdefault(path, set())
        askers = _Askers(sources, options)
        for path in askers.asking_any():
            spelled.setdefault(path, set()).add(_ANY_NAME)
        parts = {path: found for path in sources | options if (found := askers.parts(path))}
        can_join = functools.cache(askers.can_join)
        for rule in rules:
            read = self.inputs(rule)
            given = (str(rule.rule_dir / _FLAGS_FILE), searches[rule.output].definitions)
            found = set().union(*(spelled[path] for path in read & spelled.keys()))
            # No search leads to the source itself.
            found.update(path for path in read & spelled.keys()
                         if path != rule.source and _name(path) in names)
            options_found = set().union(*(spelled.get(path, ()) for path in given))
            if can_join(frozenset().union(*(parts[path] for path in read & parts.keys()),
                                          *(parts.get(path, ()) for path in given))):
                found.add(_ANY_NAME)
            # What an option gives a macro is asked for only by a computed name.
            if _ANY_NAME in found | options_found:
                found |= options_found
            if found:
                yield rule, found


def _read_texts(paths: set[str]) -> dict[str, bytes]:
    """The content of each file a preprocessor can read, continued lines joined.

    A rule that runs CMake lists what that read as well.
    """
    texts = {}
    for path in paths:
        if path.endswith((".cmake", _CMAKE_LISTS)):
            continue
        try:
            with open(path, "rb") as stream:
                text = stream.read()
        except OSError:
            continue
        if not _is_binary(text, _PROGRAM_MAGIC):
            texts[path] = _CONTINUED_RE.sub(b"", text)
    return texts


def _spellings(text: bytes, names: set[str]) -> set[str]:
    """How ``text`` spells each of ``names`` that it has in quotes or brackets."""
    return {_decoded(whole).replace("\\", "/").strip(" \t")
            for operand in set(_OPERAND_NAME_RE.findall(text))
            if _folded(_decoded(operand).strip(" \t")) in names
            for whole in re.findall(_SPELLED_RE % re.escape(operand), text)}


@dataclass(frozen=True)
class _Search:
    """Where the command of one compile has it look for an ``#include``."""

    # Real paths, whether or not anything is there.
    places: frozenset[str]
    # Whether it may look in other places of the build directory too.
    anywhere: bool
    # The macros that only this command defines, one option a line.
    definitions: str
    # Those of ``places`` that hold frameworks.
    frameworks: frozenset[str]
    # The files of options, scripts and other files that the command names. The
    # compiler lists only what the preprocessor read.
    named: frozenset[str]


class _Commands:
    """Where each compile looks for a file, as its whole command says.

    A place can come from an option of the target or of one source, a file of
    options, or the environment. A command that has anything else in it than the
    options known here may look anywhere in the build directory: each word is either
    accounted for or has that effect. Another tool than a compiler looks only where
    the same options say.
    """

    def __init__(self, rules: list[_Rule], build_dir: Path, linked: _Linked,
                 built_ns: int | None = None) -> None:
        """``built_ns`` is when the build started that has just ended, if one has."""
        self.build_dir = build_dir
        self.linked = linked
        self.built_ns = built_ns
        self.rules = [rule for rule in rules if self._is_compile(rule)]
        self.links = [rule for rule in rules if rule.links]
        self._named: dict[Path, frozenset[str]] = {}
        self._claims: dict[Path, set[str]] = {}
        self._searches: dict[Path, _Search] = {}
        self._variables: dict[Path, dict[str, str]] = {}
        self._words: dict[tuple[Path, str], list[str]] = {}
        self.real = functools.cache(os.path.realpath)
        self.is_file = functools.cache(os.path.isfile)
        self.is_dir = functools.cache(os.path.isdir)
        self.keeps_options = functools.cache(_keeps_options)
        self.link_text = functools.cache(_link_text)

    def search(self, rule: _Rule) -> _Search:
        found = self._searches.get(rule.output)
        if found is None:
            found = self._searches[rule.output] = self._read(rule)
        return found

    def searched(self) -> set[Path]:
        """Every directory that a compile searches, but for the frameworks of a system."""
        return {Path(place) for search in map(self.search, self.rules)
                for place in search.places
                if place not in search.frameworks or not _SYSTEM_ROOT_RE.search(place)}

    def _read(self, rule: _Rule) -> _Search:
        reading = _Reading(self, str(rule.binary), is_compile=bool(rule.source))
        for line in rule.recipe:
            reading.take(rule.rule_dir, _CHANGE_DIRECTORY_RE.sub("", line, count=1))
        reading.take_environment()
        return _Search(frozenset(map(self.real, reading.places)),
                       bool(rule.source) and (reading.anywhere or not rule.recipe),
                       "\n".join(reading.definitions),
                       frozenset(map(self.real, reading.frameworks)),
                       frozenset(reading.named - {str(rule.output), str(rule.depfile)}))

    @staticmethod
    def _is_compile(rule: _Rule) -> bool:
        return bool(rule.depfile and rule.rule_dir and rule.depfile.name != _LINK_DEPFILE)

    def named(self) -> set[str]:
        """Every file that a command names, other than what it writes."""
        return set().union(*map(self.named_by, [*self.rules, *self.links]))

    def named_by(self, rule: _Rule) -> frozenset[str]:
        """The files that the commands of ``rule`` name, which make knows nothing of."""
        found = self._named.get(rule.output)
        if found is None:
            found = self.search(rule).named if self._is_compile(rule) else frozenset()
            if rule.links and self._built_at(rule.output):
                self.linked.pop(str(rule.output), None)
            found = self._named[rule.output] = found.union(
                *(self._linked(rule, path) for path in rule.links))
        return found

    def _linked(self, rule: _Rule, path: Path) -> set[str]:
        """Every file that a link line leads to, but for those that the link writes."""
        return self._link(rule, path, functools.partial(self._is_left, rule)).named()

    def _link(self, rule: _Rule, path: Path, is_left: Callable[[str], bool]) -> _Link:
        link = _Link(self, str(rule.binary), {str(path), str(rule.output), str(rule.depfile)},
                     is_left)
        link.take_line(str(path))
        return link

    def _built_at(self, output: Path) -> int:
        """When the build that has just ended made ``output``; 0 if it did not."""
        try:
            made_ns = output.stat().st_mtime_ns
        except OSError:
            return 0
        return made_ns if self.built_ns is not None and made_ns >= self.built_ns else 0

    def _is_left(self, rule: _Rule, path: str) -> bool:
        """Whether a file that the link of ``rule`` seems to write is as that link left it.

        If the link has just run, what it wrote is new, and an older file is one that it
        can only have read. What another link writes tells nothing about this one.
        """
        state = _left_state(path)
        if state is None or path in self._read_by(rule):
            return False
        left = self.linked.get(str(rule.output), {})
        if (path not in left and self.built_ns is not None and state[0] >= self.built_ns
                and (built_ns := self._built_at(rule.output))
                and (built_ns > state[0] or not self._is_claimed_later(rule, path))):
            left = self.linked.setdefault(str(rule.output), {})
            left[path] = state
        return left.get(path) == state

    def left_by(self, rule: _Rule) -> frozenset[str]:
        """The files besides its output that the link of ``rule`` wrote, those still as it left."""
        return frozenset(path for path, state in self.linked.get(str(rule.output), {}).items()
                         if _left_state(path) == state)

    def _is_claimed_later(self, rule: _Rule, path: str) -> bool:
        """Whether the build made another output, not before that of ``rule``, whose link may
        write ``path``.

        That of ``rule`` may then have read what was there earlier.
        """
        return any(other.output != rule.output
                   and self._built_at(other.output) >= self._built_at(rule.output)
                   and path in self._claimed_by(other) for other in self.links)

    def _claimed_by(self, rule: _Rule) -> set[str]:
        """Every file that the link of ``rule`` writes by some way to read its words."""
        claims = self._claims.get(rule.output)
        if claims is None:
            claims = self._claims[rule.output] = set()
            for path in rule.links:
                link = self._link(rule, path, lambda _: True)
                link.named()
                claims |= link.maybe_claimed
            if claims:
                claims -= self._read_by(rule)
        return claims

    def _read_by(self, rule: _Rule) -> set[str]:
        """What make, or the linker where it says so, lists as read to make the output."""
        try:
            words = _depfile_words(rule)
        except OSError:
            words = set()
        return {self.real(os.path.join(rule.binary, name))
                for name in (*map(str, rule.prerequisites), *words)}

    def variables(self, rule_dir: Path) -> dict[str, str]:
        """What the makefiles of one target define."""
        found = self._variables.get(rule_dir)
        if found is None:
            found = self._variables[rule_dir] = {}
            for name in ("build.make", _FLAGS_FILE):
                try:
                    text = _text(rule_dir / name)
                except OSError:
                    continue
                found.update(_VARIABLE_RE.findall(text))
        return found

    def shared_words(self, rule_dir: Path, name: str) -> list[str] | None:
        """The words that a variable of the makefiles stands for."""
        words = self._words.get((rule_dir, name))
        if words is None:
            text = self.variables(rule_dir).get(name)
            if text is None:
                return None
            words = self._words[rule_dir, name] = _SHELL_WORD_RE.findall(text)
        return words


@dataclass(frozen=True)
class _Parts:
    """What an executable is made from."""

    # The rule directories of its target and of every target that one depends on.
    targets: frozenset[str]
    # The outputs of other targets that a rule of those names, and what those name.
    outputs: frozenset[str]


class _Dependencies:
    """Which rules decide whether an executable is current.

    Those of its target and of the targets that one depends on, and the rule of each
    other output that one of these names. What another target compiles or links is not
    part of the executable. What it copies or generates may be, as demos that share a
    directory find it there.
    """

    def __init__(self, build_dir: Path, rules: list[_Rule], commands: _Commands) -> None:
        self.commands = commands
        self.real = commands.real
        self._needed: dict[str, set[str]] = {}
        self._rules: dict[str, list[_Rule]] = {}
        # Of each output that is there. Every target has rules for some that never are.
        self._makers: dict[str, list[_Rule]] = {}
        self._written: dict[str, set[str]] | None = None
        for rule in rules:
            if rule.rule_dir:
                self._rules.setdefault(self.real(rule.rule_dir), []).append(rule)
        for rule in _existing(rules):
            if rule.rule_dir:
                self._makers.setdefault(str(rule.output), []).append(rule)
        try:
            text = _text(build_dir / "CMakeFiles" / "Makefile2")
        except OSError:
            # Without it no target is known to be apart from another.
            self._makers.clear()
            return
        for names in _DEPENDENCY_RE.findall(text):
            target, needed = (self.real(build_dir / _MAKE_ESCAPE_RE.sub(r"\1\2", name))
                              for name in names)
            self._needed.setdefault(target, set()).add(needed)

    def needed_by(self, targets: set[str]) -> set[str]:
        """The rule directories ``targets``, and those of every target that they depend on."""
        found = set(targets)
        pending = list(targets)
        while pending:
            needed = self._needed.get(pending.pop(), set()) - found
            found |= needed
            pending += needed
        return found

    def named(self, names: list[str]) -> set[str]:
        """The rule directories of the targets with these names."""
        wanted = {f"{name}.dir" for name in names}
        return {target for target in self._rules if os.path.basename(target) in wanted}

    def runs_after(self, rule: _Rule, path: str) -> bool:
        """Whether a build that runs ``rule`` has run whatever writes ``path`` before it."""
        if rule.rule_dir is None:
            return False
        return self.is_written_by(self.needed_by({self.real(rule.rule_dir)}), path)

    def is_written_by(self, targets: Set[str], path: str) -> bool:
        """Whether ``path`` is known to be written, and by none but ``targets``: as an output,
        by a copy or by a link."""
        if self._written is None:
            self._written = {}
            for makers in self._rules.values():
                for rule in makers:
                    written = {copy.place_of(source, str(source)) for copy in rule.copies
                               if not copy.is_content for source in copy.sources}
                    if str(rule.output) in self._makers:
                        written |= {str(rule.output), *self.commands.left_by(rule)}
                    for output in written:
                        self._written.setdefault(output, set()).add(self.real(rule.rule_dir))
        writers = self._written.get(path, set())
        return bool(writers) and writers <= targets

    def of(self, exe: Path) -> _Parts | None:
        """What ``exe`` is made from, or ``None`` if that is not known."""
        targets = {self.real(rule.rule_dir) for rule in self._makers.get(str(exe), ())}
        if not targets:
            return None
        targets = self.needed_by(targets)
        outputs: set[str] = set()
        rules = [rule for target in targets for rule in self._rules.get(target, ())]
        while rules:
            rule = rules.pop()
            for path in (*map(str, rule.prerequisites), *self.commands.named_by(rule)):
                makers = self._makers.get(path, [])
                if path not in outputs and not any(self.real(maker.rule_dir) in targets
                                                   for maker in makers):
                    outputs.update(str(maker.output) for maker in makers)
                    rules += makers
        return _Parts(frozenset(targets), frozenset(outputs))

    def is_part(self, rule: _Rule, parts: _Parts | None) -> bool:
        """Whether ``rule`` makes a part of what ``parts`` is the answer of ``of`` for."""
        return (parts is None or str(rule.output) in parts.outputs
                or (rule.rule_dir is not None and self.real(rule.rule_dir) in parts.targets))

    def decides(self, rule: _Rule, parts: _Parts | None) -> bool:
        """Whether an old output of ``rule`` makes that out of date."""
        return self.is_part(rule, parts) or not (rule.source or rule.links)


def _keeps_options(path: str, is_compiler: bool) -> bool:
    """Whether the program ``path`` gives a compile no place to search of its own.

    A compiler that is a script may be written to add some.
    """
    try:
        with open(path, "rb") as stream:
            text = stream.read(_HEAD_LENGTH)
            if _is_binary(text, _PROGRAM_MAGIC):
                return is_compiler or Path(path).stem.lower() in _LAUNCHERS
            text += stream.read()
    except OSError:
        return False
    return not _GIVES_OPTIONS_RE.search(text)


def _link_text(path: str, is_options: bool) -> str:
    """What ``path`` says, if a linker may read it as text that names more files.

    A file of options is always read, as the compiler does.
    """
    try:
        with open(path, "rb") as stream:
            text = stream.read(_HEAD_LENGTH)
            if not is_options and (
                    _is_binary(text, _NO_LIST_MAGIC)
                    or (text.startswith(_STUB_MAGIC) and _SYSTEM_ROOT_RE.search(path))):
                return ""
            text += stream.read()
    except OSError:
        return ""
    return _options_text(text)


def _options_text(text: bytes) -> str:
    """``text`` as a compiler takes it from a file of options."""
    if text.startswith((codecs.BOM_UTF16_LE, codecs.BOM_UTF16_BE)):
        return text.decode("utf-16", errors="replace")
    return _decoded(text.removeprefix(codecs.BOM_UTF8))


def _clang_words(text: str) -> list[str]:
    """The words in a file of options, as Clang takes them."""
    return _listed_words(_LISTED_WORD_RE, text)


def _gnu_words(text: str) -> list[str]:
    """The words in a file of options, as GCC and the GNU tools take them."""
    return _listed_words(_LISTED_WORD_GNU_RE, text)


def _configured_words(text: str) -> list[str]:
    """The words in a configuration file of Clang."""
    lines = (_JOINED_LINE_RE.sub(lambda found: found[0] if found[1] else "", line)
             for line in _CONFIGURED_LINE_RE.findall(text) if line)
    return [word for line in lines for word in _clang_words(line)]


# Which program reads a file is not known here, so each of these counts.
_READERS = (_clang_words, _gnu_words, _configured_words)


def _listed_words(pattern: re.Pattern[str], text: str) -> list[str]:
    def plain(found: re.Match[str]) -> str:
        return found[1] or _LISTED_ESCAPE_RE.sub(r"\1", found[2] or found[3] or "")

    # To the program a word ends at a NUL.
    return [word if word.isalnum() else _LISTED_QUOTE_RE.sub(plain, word).partition("\0")[0]
            for word in pattern.findall(text)]


def _link_parts(words: list[str]) -> list[str]:
    """The words of a link's command, and what stands between the commas of each."""
    return [part for word in words for part in (word, *_LINK_PART_RE.split(word))
            if part and not _TO_LINKER_RE.fullmatch(part)]


def _link_outputs(words: list[str]) -> set[str]:
    """The files that a link's command seems to say it writes.

    Only a comma after ``-Wl`` divides a word, and only the first ``=`` ends an option:
    either can be a character of the file's name.
    """
    given = [part for word in words if not _TO_LINKER_RE.fullmatch(word)
             for part in (word.split(",")[1:] if word.startswith("-Wl,") else [word])]
    outputs = set()
    for part, following in zip(given, [*given[1:], ""]):
        option, divided, value = part.partition("=")
        if _LINK_OUTPUT_RE.fullmatch(option):
            outputs.add(value if divided else following)
    return outputs - {""}


def _spans(word: str) -> list[str]:
    """Every part of ``word`` between two places where it may be divided.

    One of several lines is what an open quote took in, and is read in other ways too.
    """
    if "\n" in word:
        return [word, *_LINK_PART_RE.split(word)]
    cuts = [(-1, 0), *(found.span() for found in _LINK_PART_RE.finditer(word)), (len(word), 0)]
    return [word[start:end] for at, (_, start) in enumerate(cuts)
            for end, _ in cuts[at + 1:] if end > start]


class _Link:
    """The files that a link line leads to.

    A linker takes a file by its path, by the name of a library, or from a list, a
    script or another file that it was given, and those can name more. So each word
    of each such text counts as the name of whatever file it can lead to, in any
    directory that one of them names. That can only relink too often.
    """

    def __init__(self, commands: _Commands, binary: str, known: set[str],
                 is_left: Callable[[str], bool]) -> None:
        """``is_left`` says whether the link wrote a file that it seems to write."""
        self.commands = commands
        self.binary = binary
        self.is_left = is_left
        # What CMake says the link writes, and its own line.
        self.known = {commands.real(path) for path in known}
        # What its words seem to say that it writes, by every way to read them and by some.
        self.claimed: set[str] = set()
        self.maybe_claimed: set[str] = set()
        self.places = {binary}
        for name in _LIBRARY_VARIABLES:
            self.places.update(os.path.join(binary, place)
                               for place in os.environ.get(name, "").split(os.pathsep) if place)
        self.names: set[str] = set()
        # Those that a word gives as files of options.
        self._options: set[str] = set()
        self._texts: set[str] = set()

    def named(self) -> set[str]:
        """The files, found again until none of them names another."""
        while True:
            found = self._found(self.names)
            options = self._found(self._options)
            texts = {path for path in found - self._texts
                     if self.commands.link_text(path, path in options)}
            if not texts:
                return found
            for path in texts:
                self.take(path, is_options=path in options)

    def _found(self, names: set[str]) -> set[str]:
        found = {path for place in self.places for name in names
                 if self.commands.is_file(path := os.path.normpath(os.path.join(place, name)))}
        return {path for path in found if not self._is_written(self.commands.real(path))}

    def _is_written(self, path: str) -> bool:
        return path in self.known or (path in self.claimed and self.is_left(path))

    def _claim(self, readings: list[list[str]]) -> None:
        claims = [{self.commands.real(os.path.join(self.binary, name))
                   for name in _link_outputs(words)} for words in readings]
        self.claimed |= set.intersection(*claims)
        self.maybe_claimed |= set.union(*claims)

    def take_line(self, path: str) -> None:
        """Take in the names in the link line itself, which a shell reads."""
        self._texts.add(path)
        words = _command_words(self.commands.link_text(path, True))
        self._take_words(words)
        self._claim([words])

    def take(self, path: str, *, is_options: bool) -> None:
        """Take in the names in one file, whose own directory they can be relative to."""
        self._texts.add(path)
        self.places.add(os.path.dirname(path))
        text = self.commands.link_text(path, is_options)
        readings = [read(text) for read in _READERS]
        for words in readings:
            self._take_words(words)
        if is_options:
            self._claim(readings)
        # A list of files has one a line, spaces and all.
        for line in text.split("\n"):
            self._take_name(line)
            self._take_name(line.strip(" \t\r"))
        # A script has quotes and comments of its own.
        for script in {text, _SCRIPT_COMMENT_RE.sub(" ", text)}:
            self._take_words([*_SCRIPT_WORD_RE.findall(script),
                              *(quoted for _, quoted in _SCRIPT_QUOTED_RE.findall(script))])

    def _take_words(self, words: list[str]) -> None:
        for word in words:
            for span in _spans(word):
                self._take_name(span)
        parts = _link_parts(words)
        for part, following in itertools.zip_longest(parts, parts[1:], fillvalue=""):
            library = _LIBRARY_RE.fullmatch(part)
            if library:
                name = library["name"] or following
                self.names.update([name[1:]] if name.startswith(":")
                                  else [form.format(name) for form in _LIBRARY_FORMS])
            elif _FRAMEWORK_RE.fullmatch(part):
                self.names.update(form.format(following) for form in _FRAMEWORK_FORMS)

    def _take_name(self, word: str) -> None:
        """Take in ``word``, and what stands in it after ``@`` or an option such as ``-L``."""
        if word.startswith("@"):
            self._options.add(word[1:])
        absolute = _PATH_START_RE.search(word)
        starts = (0, 1, 2, absolute.start() if absolute else 0)
        for name in {word[start:] for start in starts} - {""}:
            path = os.path.join(self.binary, name)
            if self.commands.is_dir(path):
                self.places.add(path)
            else:
                self.names.add(name)


class _Reading:
    """The words of one compile's commands, taken in one after the other."""

    def __init__(self, commands: _Commands, binary: str, *, is_compile: bool) -> None:
        self.commands = commands
        self.is_compile = is_compile
        self.binary = binary
        self.places: set[str] = set()
        self.frameworks: set[str] = set()
        self.anywhere = False
        self.definitions: list[str] = []
        self.named: set[str] = set()
        self._prefix = ""
        # The files of options that a word not known here has named.
        self._entered: set[str] = set()

    def take(self, rule_dir: Path, line: str) -> None:
        words: list[tuple[str, bool]] = []
        for word in self._split(line):
            reference = _REFERENCE_RE.fullmatch(word)
            shared = self.commands.shared_words(rule_dir, reference[1]) if reference else None
            words += [(each, False) for each in shared] if shared is not None else [(word, True)]
        plain = []
        for word, own in words:
            word = _made_plain(word)
            if _SHELL_RE.search(_SHELL_QUOTE_RE.sub("", word)) or _EXPANDED_RE.search(word):
                self.anywhere = True
            plain.append((_unquoted(word), own))
        count = next((at for at, (word, _) in enumerate(plain) if word.startswith(("-", "@"))),
                     len(plain))
        self._take_programs(plain[:count])
        self._take_options(plain[count:])

    def take_environment(self) -> None:
        for name in _SEARCH_VARIABLES:
            listed = os.environ.get(name)
            # An empty entry is the directory where the compile runs.
            for place in listed.split(os.pathsep) if listed else ():
                self.places.add(os.path.join(self.binary, place))
        if any(map(os.environ.get, _OPTION_VARIABLES)):
            self.anywhere = True

    def _split(self, text: str) -> list[str]:
        """The words of ``text``, still quoted."""
        if _SHELL_WORD_RE.sub("", text).strip():
            self.anywhere = True
        return _SHELL_WORD_RE.findall(text)

    def _take_programs(self, words: list[tuple[str, bool]]) -> None:
        """Take in the compiler, and before it what starts it, with its arguments."""
        for at, (word, own) in enumerate(words):
            is_compiler = at == len(words) - 1
            if "/" in word or "\\" in word:
                path = os.path.join(self.binary, word)
            elif at == 0 or is_compiler:
                path = shutil.which(word) or ""
            else:
                path = ""
            if not is_compiler and not (self.commands.is_file(path) and os.access(path, os.X_OK)):
                # An argument of a script that hands it to nothing the compiler reads.
                if at > 0 and not self.anywhere:
                    self._take_name(word)
                else:
                    self._take_unknown(word, own)
                continue
            if not self.commands.keeps_options(path, is_compiler):
                self.anywhere = True
            self.named.add(path)

    def _take_options(self, words: list[tuple[str, bool]]) -> None:
        """Take in options; those with ``True`` belong to this compile alone."""
        for expanded in dict.fromkeys(tuple(self._expanded(words, read)) for read in _READERS):
            self._take_expanded(expanded)

    def _take_expanded(self, words: tuple[tuple[str, bool], ...]) -> None:
        following = iter([each for each in words if not _PASSING_ON_RE.fullmatch(each[0])])
        for word, own in following:
            option = _SEARCH_OPTION_RE.fullmatch(word)
            root = _ROOT_OPTION_RE.fullmatch(word)
            if option:
                self._take_place(option, option["value"] or next(following, ("", own))[0])
            elif word.startswith(("-D", "-U")):
                name = word[2:] or next(following, ("", own))[0]
                if own and word.startswith("-D"):
                    self.definitions.append(f"-D{name}")
            elif word.startswith("--config"):
                self.anywhere = True
                name = word.partition("=")[2] or next(following, ("", own))[0]
                self._take_options([(f"@{name}", own)])
            elif root:
                value = root["value"] or next(following, ("", own))[0]
                if not _SYSTEM_ROOT_RE.search(value):
                    self._take_unknown(value, own)
            elif _VALUED_OPTION_RE.fullmatch(word):
                next(following, None)
            elif word.startswith("-") and _IDLE_OPTION_RE.fullmatch(word):
                self._take_name(word.partition("=")[2])
            else:
                self._take_unknown(word, own)

    def _expanded(self, words: list[tuple[str, bool]], read: Callable[[str], list[str]],
                  above: tuple[str, ...] = ()) -> Iterator[tuple[str, bool]]:
        """``words`` with those of each file of options in place of its name.

        A compiler does this first, so an option can stand apart from its value.
        """
        for word, own in words:
            if not word.startswith("@"):
                yield word, own
                continue
            path = os.path.join(self.binary, word[1:])
            try:
                text = _options_text(Path(path).read_bytes())
            except OSError:
                text = None
            if text is None or path in above:
                self.anywhere = True
                continue
            self.named.add(path)
            yield from self._expanded([(each, True) for each in read(text)], read,
                                      (*above, path))

    def _take_place(self, option: re.Match[str], value: str) -> None:
        if option["prefix"]:
            self._prefix = value
            return
        if option["prefixed"]:
            self.anywhere = self.anywhere or not self._prefix
            value = self._prefix + value
        place = os.path.join(self.binary, value)
        # A name below the system root, or a file that lists headers.
        if value.startswith(("=", "$")) or self.commands.is_file(place):
            self.anywhere = True
            self._take_name(value)
        self.places.add(place)
        if option[0].startswith(("-F", "-iframework")):
            self.frameworks.add(place)

    def _take_name(self, name: str) -> None:
        path = os.path.join(self.binary, name)
        if name and self.commands.is_file(path):
            self.named.add(path)

    def _take_unknown(self, word: str, own: bool) -> None:
        """Take in a word that can have any effect."""
        if not self.is_compile:
            return
        self.anywhere = True
        if own:
            self.definitions.append(word)
        self._take_paths(word)

    def _take_paths(self, word: str) -> None:
        """Take in every file and directory that ``word`` holds the path of."""
        for part in {word, *_WORD_PART_RE.split(word)}:
            if part.startswith("@"):
                if part not in self._entered:
                    self._entered.add(part)
                    self._take_options([(part, True)])
                continue
            self._take_name(part)
            for found in _PATH_START_RE.finditer(part):
                path = os.path.join(self.binary, part[found.start():])
                if self.commands.is_dir(path):
                    self.places.add(path)
                elif self.commands.is_file(path):
                    self.named.add(path)
                else:
                    continue
                break


def _made_plain(text: str) -> str:
    """Text of a recipe as make hands it to the shell."""
    return text.replace("$$", "$").replace("\\#", "#")


def _command_words(text: str) -> list[str]:
    """The words of a command as the program gets them."""
    return [_unquoted(word) for word in _SHELL_WORD_RE.findall(text)]


def _unquoted(word: str) -> str:
    """A word of a command as the program gets it."""
    if not any(map(word.__contains__, "\"'\\")):
        return word
    return _SHELL_QUOTE_RE.sub(
        lambda found: (found[1] or found[3] or re.sub(r'\\(["\\$`])', r"\1", found[2] or "")), word)


def _outermost(directories: set[Path]) -> list[Path]:
    kept: list[Path] = []
    for directory in sorted(directories):
        if not any(directory.is_relative_to(root) for root in kept):
            kept.append(directory)
    return kept


def _entries(directory: str, build_dir: str,
             above: tuple[str, ...] = ()) -> Iterator[os.DirEntry[str]]:
    """Every file a search below ``directory`` can find, by the path it would use.

    Unlike ``_walk`` it names a file once for each link that leads to it, and
    leaves none out for its kind or its place: a target may search any directory,
    CMake's own among them.
    """
    own = os.path.join(build_dir, STATE_DIR)
    real = os.path.realpath(directory)
    if real in above or (above and real == build_dir):
        return
    try:
        entries = list(os.scandir(directory))
    except OSError:
        return
    for entry in entries:
        if not entry.is_dir():
            yield entry
        elif entry.path != own:
            yield from _entries(entry.path, build_dir, (*above, real))


def _files_below(directory: str) -> Iterator[str]:
    """Every file that a copy of the content of ``directory`` takes, links followed."""
    for here, dirs, files in os.walk(directory):
        yield from (os.path.join(here, name) for name in files)
        real = Path(os.path.realpath(here))
        for name in dirs:
            path = os.path.join(here, name)
            if os.path.islink(path) and not real.is_relative_to(os.path.realpath(path)):
                yield from _files_below(path)


class _Copied:
    """Which files of the build directory the rules copy, and whether their copies are new.

    Many targets copy the same directories, so each is listed once.
    """

    def __init__(self, build_dir: Path, changed: set[str]) -> None:
        self.build_dir = build_dir
        # The files there that are new, or have other content, since the last build started.
        self.changed = changed
        self._files: dict[tuple[Path, bool], list[tuple[str, int]]] = {}

    def _taken(self, source: Path, *, is_content: bool) -> list[tuple[str, int]]:
        """``(path, when it was written or put there)`` of each file in the build directory
        that a copy of ``source`` takes."""
        found = self._files.get((source, is_content))
        if found is None:
            real = functools.cache(os.path.realpath)
            found = self._files[source, is_content] = []
            for path in _files_below(str(source)) if is_content else [str(source)]:
                end = (real(path) if os.path.islink(path)
                       else os.path.join(real(os.path.dirname(path)), os.path.basename(path)))
                if end.startswith(os.path.join(self.build_dir, "")):
                    found.append((path, _touched_ns(path)))
        return found

    def older(self, rule: _Rule, since_ns: int = 0) -> str:
        """A file that ``rule`` copies, if what it made is an older one.

        The copy itself tells, so it does not matter whether make knows of the file, or in
        which order the build ran. A copy made after the file is taken for a good one, as
        the recipe may have changed it since. A missing one tells nothing, and neither does
        its directory, which anything can change: the recipe may have moved it, or not have
        run since the file was put there. So it is taken for a good one only if the file is
        as it was when the last build started. One more build settles that.

        With ``since_ns`` only a file counts that was written, or put there, then or later,
        and only if the rule has run before.
        """
        for copy in rule.copies:
            for source in copy.sources:
                for path, written_ns in self._taken(source, is_content=copy.is_content):
                    if written_ns < since_ns:
                        continue
                    if self._is_older(rule, copy.place_of(source, path), path, written_ns,
                                      has_run=bool(since_ns)):
                        return path
        return ""

    def _is_older(self, rule: _Rule, place: str, path: str, written_ns: int, *,
                  has_run: bool) -> bool:
        try:
            return written_ns >= os.stat(place).st_mtime_ns and not _is_same(path, place)
        except OSError:
            if has_run and not rule.output.exists():
                return False
        if os.path.realpath(path) in self.changed:
            return True
        while not os.path.exists(place):
            place = os.path.dirname(place)
        return written_ns >= os.stat(place).st_mtime_ns


def _touched_ns(path: str) -> int:
    """When ``path``, or the file that it leads to, was last written or put there."""
    found = [info for info in (_lstat(Path(path)), _lstat(Path(os.path.realpath(path)))) if info]
    return max((max(info.st_mtime_ns, info.st_ctime_ns) for info in found), default=0)


def _is_same(one: str, other: str) -> bool:
    try:
        return os.path.samefile(one, other) or filecmp.cmp(one, other, shallow=False)
    except OSError:
        return False


def _names(directory: Path, build_dir: Path) -> Iterator[Path]:
    return (Path(entry.path) for entry in _entries(str(directory), str(build_dir)))


def _made(build_dir: Path, before: _Settled | None) -> dict[str, _Made]:
    """The files in the build directory, except those this module keeps there.

    A digest is taken only of what was written since ``before``: a file that each
    build writes again has one from the second build on.
    """
    found = {}
    for entry in _entries(str(build_dir), str(build_dir)):
        name = entry.path
        try:
            # On Windows an entry's own times can lag behind the file's.
            info = os.stat(name) if os.name == "nt" else entry.stat()
            modified_ns = info.st_mtime_ns
            if entry.is_symlink():
                modified_ns = max(modified_ns, os.lstat(name).st_mtime_ns)
            made = _Made(modified_ns, info.st_ctime_ns)
            last = before.made.get(name) if before else None
            if last and last.is_as(made):
                made = last
            elif (before and stat.S_ISREG(info.st_mode) and info.st_size <= _MAX_DIGESTED
                  and not name.endswith(_COMPILE_OUTPUTS)):
                made = _Made(made.mtime_ns, made.ctime_ns,
                             hashlib.blake2b(Path(name).read_bytes()).hexdigest())
        except OSError:
            continue
        found[name] = made
    return found


def _changed(before: _Settled, made: dict[str, _Made]) -> set[str]:
    """The files of ``made`` that are new, or have other content, since ``before``."""
    return {path for path, now in made.items()
            if path not in before.made or not now.is_as(before.made[path])}


def _file_id(path: str) -> tuple[int, int] | None:
    """What two paths to one file share, however each is spelled or linked."""
    try:
        info = os.stat(path)
    except OSError:
        return None
    return info.st_dev, info.st_ino


def _may_be_header(path: str) -> bool:
    """Whether a file in the build directory can be what a computed name leads to.

    What a compile, a link or make itself writes is not, and each build may add some.
    """
    if path.endswith((*_COMPILE_OUTPUTS, *_KEPT_DEPFILES)):
        return False
    try:
        with open(path, "rb") as stream:
            return not _is_binary(stream.read(_HEAD_LENGTH), (*_PROGRAM_MAGIC, _ARCHIVE_MAGIC))
    except OSError:
        return True


def _outdated(compiles: _Compiles, before: _Settled, made: dict[str, _Made],
              generated: list[_Rule]) -> Iterator[tuple[_Rule, list[str]]]:
    """Each rule that ran without what the build directory has held since ``before``.

    With it come the files that it was given earlier, or none for one it only looked for.
    Of the rules ``generated``, which are no compiles or links, only what they list is
    known. One without an output may have run at any time.

    A new file counts whenever it was written. No time tells whether a compile
    looked before it was there, as an object is dated by its end. One that came
    first is normally among the files the compile read. An output that was made
    old, and that no build has remade, is left out: make will do it anyway.
    """
    new = {path for path in made if path not in before.made}
    rewritten = _changed(before, made) - new
    if not new and not rewritten:
        return
    listed = {rule.output: set(map(str, rule.prerequisites)) for rule in generated}
    ids = {path: _file_id(path) for path in compiles.every_input().union(*listed.values())}
    new_ids = {path: _file_id(path) for path in new}
    changed_ns = {path: max(made[path].mtime_ns, made[path].ctime_ns)
                  for path in new | rewritten}
    # A new link to a file changes nothing for those who open it by another path.
    written_ns = {new_ids.get(path) or _file_id(path): at_ns
                  for path, at_ns in changed_ns.items() if not os.path.islink(path)}
    fresh = set(new_ids.values())
    late_inputs = {path: at_ns for path, file_id in ids.items()
                   if (at_ns := max(changed_ns.get(path, 0), written_ns.get(file_id, 0)))}
    rules = {rule.output: rule for rule in [*compiles.rules, *compiles.links]}
    output_ns = {output: output.stat().st_mtime_ns for output in rules}
    for rule in rules.values() if late_inputs else ():
        at_ns = output_ns[rule.output]
        if at_ns == _OLDEST_NS:
            continue
        told = compiles.told(rule)
        read = {path for path in compiles.inputs(rule) if ids[path] not in fresh}
        late = sorted(path for path in (read | told) & late_inputs.keys()
                      if late_inputs[path] >= at_ns)
        if late:
            yield rule, late
    for rule in generated if late_inputs else ():
        output = _lstat(rule.output)
        late = sorted(path for path in listed[rule.output] & late_inputs.keys()
                      if output is None or late_inputs[path] >= output.st_mtime_ns)
        if late:
            yield rule, late

    if not new:
        return
    by_name: dict[str, list[str]] = {}
    for path in new:
        by_name.setdefault(_name(path), []).append(path)
    # Two spellings that a file system may take for one path count as one here.
    above = {path: {_folded(str(parent)) for parent in Path(path).parents} for path in new}
    exposed_places = set(map(_folded, before.exposed))
    exposed = {path for path in new
               if _folded(path) in exposed_places or not above[path].isdisjoint(exposed_places)}
    parents = {path: os.path.dirname(path) for path in ids}
    resolved = {parent: _folded(os.path.realpath(parent)) for parent in set(parents.values())}

    @functools.cache
    def headers() -> list[str]:
        return [path for path in new if _may_be_header(path)]

    @functools.cache
    def origins(path: str, spelling: str) -> tuple[frozenset[str], str]:
        """The directories below which ``spelling`` may lead to ``path``, and its plain form."""
        plain = _folded(os.path.normpath(spelling))
        sought = os.path.join(os.sep, plain)
        whole = _folded(path)
        return (frozenset(place for place in above[path]
                          if sought.endswith(whole[len(place.rstrip(os.sep)):])), plain)

    def may_find(path: str, spelling: str, search: _Search, places: set[str],
                 frameworks: set[str]) -> bool:
        """Whether a compile that looks for ``spelling`` may come upon ``path``.

        Demos may each generate a header of one name, and find only their own.
        ``spelling`` is the whole path of a file that was read: what the source
        calls it is then an end of that.
        """
        # A computed name can lead out of every directory that is searched.
        if path in exposed or search.anywhere or spelling == _ANY_NAME:
            return True
        # A framework keeps its headers further down than their names say.
        if not above[path].isdisjoint(frameworks):
            return True
        below, plain = origins(path, spelling)
        if not below.isdisjoint(places):
            return True
        if not plain.startswith(os.pardir):
            return plain == _folded(path)
        return any(os.path.normpath(os.path.join(place, plain)) == _folded(path)
                   for place in places)

    for rule, spellings in compiles.seeking(set(by_name)):
        if output_ns[rule.output] == _OLDEST_NS:
            continue
        inputs = compiles.inputs(rule)
        read = {ids[path] for path in inputs}
        search = compiles.commands.search(rule)
        places = {*map(_folded, search.places), *(resolved[parents[path]] for path in inputs)}
        frameworks = set(map(_folded, search.frameworks))
        if any(new_ids[path] not in read and may_find(path, spelling, search, places, frameworks)
               for spelling in spellings
               for path in (headers() if spelling == _ANY_NAME else by_name[_name(spelling)])):
            yield rule, []


def _ran_too_early(build_dir: Path) -> tuple[list[tuple[_Rule, list[str]]], set[str]]:
    """The rules this build may have run before it wrote a file they need, as ``_outdated``,
    and the files of the build directory that it changed.

    Also keeps what the links of the build wrote.
    """
    before = _load_settled(build_dir)
    if before is None:
        return [], set()
    targets = list(_with_sources(_present_rule_dirs(build_dir)))
    rules = _rules(build_dir, targets)
    made = _made(build_dir, before)
    commands = _Commands(rules, build_dir, _load_linked(build_dir), before.start_ns)
    late = list(_outdated(_Compiles(_existing(rules), commands), before,
                          made, [rule for rule in rules if rule.is_generated]))
    # The scan above reads no link line if nothing in the build directory has changed.
    commands.named()
    _store_linked(build_dir, commands.linked)
    return late, _changed(before, made)


@dataclass(frozen=True)
class _Flaw:
    """A rule whose result this build left behind what is there now."""

    rule: _Rule
    reason: str
    # What it copied, if this build wrote that.
    copied: str = ""


def _flaws(copied: _Copied, start_ns: int, late: list[tuple[_Rule, list[str]]],
           rules: list[_Rule], dependencies: _Dependencies, ran: set[str]) -> Iterator[_Flaw]:
    """What the build that started at ``start_ns`` and ran the targets ``ran`` left behind."""
    for rule, inputs in late:
        if not rule.is_generated or not inputs:
            yield _Flaw(rule, f"{rule.output} may have been compiled before this build wrote "
                        "a file that it looks for")
            continue
        # One that ran after all that writes the file has left its output alone.
        if dependencies.real(rule.rule_dir) in ran:
            inputs = [path for path in inputs if not dependencies.runs_after(rule, path)]
        if inputs:
            yield _Flaw(rule, f"{rule.output} may have been made before this build wrote "
                        f"{inputs[0]}")
    for rule in rules:
        source = copied.older(rule)
        if source:
            yield _Flaw(rule, f"{source} was written after {rule.output} was made, and the copy "
                        "of it is an older one", copied.older(rule, start_ns))


def _held_up(build_dir: Path, start_ns: int, targets: list[str],
             others: list[str]) -> dict[str, str]:
    """Why each of ``targets``, which the build was asked for, or ``others`` is out of date.

    A part of it was compiled too early, or generated or copied from a file that has other
    content now. What another target of the creation copies counts too, in the build that
    wrote the file, as demos that share a directory find it there. It does not for the
    target that writes the file: building that again would change nothing.
    """
    # First, as it keeps what the links wrote, which the rest reads.
    late, changed = _ran_too_early(build_dir)
    tree = list(_with_sources(_present_rule_dirs(build_dir)))
    rules = _rules(build_dir, tree)
    dependencies = _Dependencies(build_dir, rules,
                                 _Commands(rules, build_dir, _load_linked(build_dir)))
    flaws = list(_flaws(_Copied(build_dir, changed), start_ns, late, rules, dependencies,
                        dependencies.needed_by(dependencies.named(targets))))
    if not flaws:
        return {}
    source_root = Path(read_cache(build_dir).get("CMAKE_HOME_DIRECTORY", build_dir))
    sources = {binary: source for source, binary, _ in tree}
    found = {}
    for target in (*targets, *others):
        executables = find_executables(build_dir, target)
        if not executables and target in targets:
            continue
        is_one = len(executables) == 1
        parts = dependencies.of(executables[0]) if is_one else None
        creation = _creation_dir(executables[0], build_dir, source_root) if is_one else None
        for flaw in flaws:
            source = sources.get(flaw.rule.binary)
            if dependencies.is_part(flaw.rule, parts) or (
                    flaw.copied and creation and source and source.is_relative_to(creation)
                    and not dependencies.is_written_by(parts.targets, flaw.copied)):
                found[target] = flaw.reason
                break
    return found


def _source_roots(build_dir: Path, targets: list[tuple[Path, Path, Path]]) -> list[Path]:
    """The source tree, and every source directory a walk of it does not reach."""
    source_root = Path(read_cache(build_dir).get("CMAKE_HOME_DIRECTORY", build_dir))
    roots = [source_root]
    for source in sorted({source for source, _, _ in targets}):
        if not _reached(source, roots):
            roots.append(source)
    return roots


def _reached(directory: Path, roots: list[Path]) -> bool:
    """Whether a walk of ``roots`` for code comes by ``directory``."""
    return any(directory.is_relative_to(root) and _is_walked(directory.relative_to(root))
               for root in roots)


def _is_walked(relative: Path) -> bool:
    return not any(part.startswith(".") or part in _SKIPPED_DIRS for part in relative.parts)


def _depfile_words(rule: _Rule) -> set[str]:
    """What the compiler or tool read to make the output, by the names it used.

    Text, as the depfiles of a large tree list millions of names, mostly the same.
    """
    if rule.depfile is None:
        return set()
    text = _text(rule.depfile)
    # The output comes first, and its colon is the only one before a space.
    listed = re.split(r":[ \t\n]", text.replace("\\\n", " "), maxsplit=1)[-1]
    if "\\" not in listed and "$" not in listed:
        return set(listed.replace("\n", " ").replace("\t", " ").split(" ")) - {""}
    return {_DEPFILE_ESCAPE_RE.sub(r"\1\2", word) for word in _DEPFILE_WORD_RE.findall(listed)}


@dataclass(frozen=True)
class _MakefileInputs:
    """The inputs the generated makefiles name."""

    # Each with the files below it that do not count.
    staged: dict[Path, frozenset[str]]
    prerequisites: list[Path]


def _makefile_inputs(build_dir: Path, source_root: Path, creation: Path,
                     exe: Path) -> _MakefileInputs | None:
    """What the rules that ``exe`` is made by depend on, and what those of ``creation`` copy.

    Demos that share an executable directory stage through one of the targets, so the
    whole creation's rules for that apply to each of them. What the links of ``exe``
    wrote is no input of theirs: the next build of ``exe`` would change nothing for
    them. ``None`` when the generated makefiles do not say what is staged.
    """
    shared = [source_root / name for name in _SHARED_CODE_DIRS]
    rules: list[_Rule] = []
    in_creation: set[Path | None] = set()
    near: set[Path | None] = set()
    try:
        for source, binary, rule_dir in _with_sources(_listed_rule_dirs(build_dir)):
            rules += _read_rules(build_dir, binary, rule_dir)
            if source.is_relative_to(creation):
                in_creation.add(rule_dir)
            if any(source.is_relative_to(root) for root in (creation, *shared)):
                near.add(rule_dir)
    except FileNotFoundError:
        return None
    if not in_creation:
        return None
    commands = _Commands(rules, build_dir, _load_linked(build_dir))
    dependencies = _Dependencies(build_dir, rules, commands)
    parts = dependencies.of(exe)
    made_by = [rule for rule in rules if dependencies.is_part(rule, parts)
               and (parts is not None or rule.rule_dir in near)]
    written: frozenset[str] = frozenset()
    if parts is not None:
        written = written.union(*map(commands.left_by, made_by))
    prerequisites = {path for rule in made_by
                     for path in (*rule.prerequisites, *map(Path, commands.named_by(rule)))}
    read: dict[Path, set[str]] = {}
    for rule in made_by:
        if rule.depfile and rule.depfile.is_file():
            read.setdefault(rule.binary, set()).update(_depfile_words(rule))
    prerequisites.update(binary / word for binary, words in read.items() for word in words)
    staged: dict[Path, frozenset[str]] = {}
    for rule in rules:
        is_part = dependencies.is_part(rule, parts)
        if rule.rule_dir in near and not is_part and dependencies.decides(rule, parts):
            prerequisites.update(
                path for path in (*rule.prerequisites, *map(Path, commands.named_by(rule)))
                if commands.real(path) not in written)
        if rule.rule_dir in in_creation:
            own = commands.left_by(rule) if is_part else written
            for path in rule.staged:
                staged[path] = staged.get(path, own) & own
    return _MakefileInputs(staged, list(prerequisites))


def _follow(path: Path) -> tuple[list[Path], Path]:
    """``(the links followed to open path, where it ends)``, each by its real location."""
    links: list[Path] = []
    here = Path(path.anchor)
    pending = list(reversed(path.parts[1:]))
    while pending:
        part = pending.pop()
        if part == "..":
            here = here.parent
            continue
        here /= part
        if len(links) == _MAX_LINKS or not here.is_symlink():
            continue
        links.append(here)
        # Windows reports an absolute target in its extended-length form.
        target = Path(os.readlink(here).removeprefix("\\\\?\\"))
        here = Path(target.anchor) if target.is_absolute() else here.parent
        pending += reversed(target.parts[1:] if target.is_absolute() else target.parts)
    return links, here


def _is_code_input(path: Path) -> bool:
    """Whether a compile or CMake may read ``path``.

    A name without a suffix can be a header's, as in the standard library, or
    that of a script, which can be run.
    """
    if path.name.startswith("."):
        return False
    return (path.suffix.lower() in _CODE_SUFFIXES or path.name == _CMAKE_LISTS
            or (not path.suffix and not _is_executable(path, _ON_WINDOWS)))


def _walk(root: Path, build_dir: Path, *, code_only: bool) -> Iterator[Path]:
    """The inputs a build opens at or under ``root``, links included.

    ``code_only`` leaves out what no compile reads. Without it every file
    counts, hidden ones and documents too, as ``cmake -E copy_directory``
    copies them all.
    """
    visited: set[Path] = set()
    pending = [root]
    while pending:
        links, end = _follow(pending.pop())
        yield from (link for link in links if not link.is_relative_to(build_dir))
        if end.is_relative_to(build_dir):
            continue
        if not end.is_dir():
            yield end
            continue
        for directory, dirs, files in os.walk(end):
            here = Path(directory)
            if (here in visited or here == build_dir
                    or (code_only and "CMakeCache.txt" in files)):
                dirs.clear()
                continue
            visited.add(here)
            if code_only:
                dirs[:] = [d for d in dirs
                           if _is_walked(Path(d))
                           and not (d == "references" and here.name == "test")]
                files = [name for name in files if _is_code_input(here / name)]
            linked = [here / name for name in (*dirs, *files) if (here / name).is_symlink()]
            pending += linked
            yield from (here / name for name in files if here / name not in linked)


def _staged(source: Path, own: frozenset[str], build_dir: Path) -> Iterator[Path]:
    """The inputs below ``source``, which a rule copies, but for the files ``own``."""
    return (path for path in _walk(source, build_dir, code_only=False) if str(path) not in own)


def _opened(path: Path, build_dir: Path) -> Iterator[Path]:
    """``path`` itself, as make compares it, and the links followed to it."""
    links, end = _follow(path)
    yield from (step for step in (*links, end) if not step.is_relative_to(build_dir))


def _input_files(source_root: Path, creation: Path, named: _MakefileInputs,
                 build_dir: Path) -> Iterator[Path]:
    for name in (*_SHARED_FILES, f"creations/{_CMAKE_LISTS}", *_SHARED_CODE_DIRS):
        yield from _walk(source_root / name, build_dir, code_only=True)
    yield from _walk(creation, build_dir, code_only=True)
    for path, own in named.staged.items():
        yield from _staged(path, own, build_dir)
    for path in named.prerequisites:
        yield from _opened(path, build_dir)


def _newest(paths: Iterator[Path]) -> tuple[int, Path | None]:
    newest: tuple[int, Path | None] = (0, None)
    for path in paths:
        try:
            modified = path.lstat().st_mtime_ns
        except OSError:
            continue
        if modified > newest[0]:
            newest = (modified, path)
    return newest


@dataclass(frozen=True)
class _RecordedBuild:
    """The build a target's record describes, and the executable it left."""

    source_root: Path
    start_ns: int
    exe: Path
    identity: dict[str, Any]


def _recorded_build(build_dir: Path, target: str) -> _RecordedBuild:
    """The recorded build whose executable is the one in the tree now.

    Raises ``StaleBuild`` without one. It does not look at the inputs.
    """
    cache = read_cache(build_dir)
    source_root = cache.get("CMAKE_HOME_DIRECTORY", "")
    if not source_root:
        raise StaleBuild(target, "the build tree is not configured")

    executables = find_executables(build_dir, target)
    if not executables:
        raise StaleBuild(target, "the target has no executable")
    if len(executables) > 1:
        raise StaleBuild(target, "more than one executable has the target's name, so the one "
                         f"that would run is not certain: {', '.join(map(str, executables))}")
    exe = executables[0]

    try:
        record = json.loads(_record_path(build_dir, target).read_text(encoding="utf-8"))
        start_ns = int(record["start_ns"])
        recorded = (record["version"], record["target"], record["source_root"],
                    record["build_type"])
        identity = record["executable"]
    except FileNotFoundError:
        raise StaleBuild(target, "no completed build of the target is recorded, or a later "
                         "build of the directory did not finish") from None
    except (OSError, ValueError, KeyError, TypeError) as error:
        raise StaleBuild(target, f"the build record is not readable ({error!r})") from None
    if recorded != (RECORD_VERSION, target, source_root, cache.get("CMAKE_BUILD_TYPE", "")):
        raise StaleBuild(target, "the build record is for another source tree or configuration")
    if identity != _identity(exe, build_dir):
        raise StaleBuild(target, "the executable was replaced after the recorded build")
    return _RecordedBuild(Path(source_root), start_ns, exe, identity)


def _check_inputs(build_dir: Path, target: str, build: _RecordedBuild) -> None:
    """Raise ``StaleBuild`` if an input of ``target`` is newer than ``build``."""
    creation = _creation_dir(build.exe, build_dir, build.source_root)
    if creation is None:
        raise StaleBuild(target, "the target's source directory is not known")
    named = _makefile_inputs(build_dir, build.source_root, creation, build.exe)
    if named is None:
        raise StaleBuild(target, "the build tree has no makefile that names the files it stages")
    modified, path = _newest(_input_files(build.source_root, creation, named, build_dir))
    if modified > build.start_ns:
        raise StaleBuild(target, "an input changed after the recorded build started", path)


@dataclass(frozen=True)
class Proof:
    """Targets that were current, tied to the latest build at the time."""

    build_dir: Path
    generation: str
    builds: dict[str, _RecordedBuild]

    def confirm(self) -> None:
        """Raise ``StaleBuild`` if a build started, or a target changed, since the proof began.

        A later build invalidates it whatever that build's outcome or targets:
        it can stage files under a running executable. A raw ``cmake --build``
        names no build, so the record and the executable are read again too.
        """
        latest = _generation(self.build_dir)
        for target, build in self.builds.items():
            if latest != self.generation:
                raise StaleBuild(target, "another build of the directory started "
                                 "after the target was checked")
            try:
                unchanged = _recorded_build(self.build_dir, target) == build
            except OSError:
                unchanged = False
            if not unchanged:
                raise StaleBuild(target, "the build tree changed after the target was checked")


def prove(build_dir: Path, targets: list[str]) -> Proof:
    """Proof that every target is current, or ``StaleBuild`` for the first that is not.

    The scan of the inputs takes time, so the proof is confirmed after it: what
    was read before the scan must still hold when it ends.
    """
    generation = _generation(build_dir)
    builds = {}
    for target in targets:
        try:
            builds[target] = _recorded_build(build_dir, target)
            _check_inputs(build_dir, target, builds[target])
        except OSError as error:
            raise StaleBuild(target, f"the build tree changed during the check ({error})") from None
        if not generation:
            raise StaleBuild(target, "the build tree does not name its latest build")
    proof = Proof(build_dir, generation, builds)
    proof.confirm()
    return proof


def main(argv: list[str]) -> int:
    split = argv.index("--") if "--" in argv else len(argv)
    build_args = argv[split + 1:]
    parser = argparse.ArgumentParser(description=(__doc__ or "").splitlines()[0])
    commands = parser.add_subparsers(dest="command", required=True)
    for name in ("begin", "publish", "check"):
        command = commands.add_parser(name)
        command.add_argument("--build-dir", type=Path, required=True)
        if name == "publish":
            command.add_argument("--start-ns", type=int, required=True)
        if name == "check":
            command.add_argument("targets", nargs="+")
    options = parser.parse_args(argv[:split])
    build_dir = options.build_dir.resolve()

    if options.command == "begin":
        try:
            print(begin(build_dir))
        except OutsideOutput as outside:
            print(outside, file=sys.stderr)
            return 1
        return 0
    if options.command == "publish":
        for note in publish(build_dir, options.start_ns, build_args, dict(os.environ)):
            print(note, file=sys.stderr)
        return 0
    status = 0
    for target in options.targets:
        try:
            exe = prove(build_dir, [target]).builds[target].exe
            print(f"{target}: current ({exe})")
        except StaleBuild as stale:
            where = f": {stale.newer}" if stale.newer else ""
            print(f"{target}: stale, {stale.reason}{where}", file=sys.stderr)
            status = 1
    return status


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
