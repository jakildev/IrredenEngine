#!/usr/bin/env python3
"""Records which targets a build tree has completed, and checks one is current.

``ir-build`` calls ``begin`` before it configures and ``publish`` after a
successful build of explicitly named targets. ``publish`` writes
``<build>/.ir-build/records/<target>.json``: when the build started, the source
tree and build type it used, and the identity of the executable it left. The
verifiers call ``prove`` before they launch a target, and ``Proof.confirm`` after
each launch.

A record is current while all of these hold:

- A build that named the target succeeded, and no build of the directory has
  started since.
- The executable that ``ir-run`` would launch is the file that build left.
- No input is newer than that build's start. The inputs are the code of the
  engine, of the shared build files and of the target's creation, every file
  that the makefiles of these list as read or copied, every file that CMake
  read to generate the tree, and every symbolic link followed to reach one. What
  lies in the build directory is output, which only a build changes, so it is
  not compared.
- An edit that make's comparison of times can miss still reaches the program.

The build's start is what inputs are compared with, not the executable's
modification time. A shader edit is staged without relinking, so a current
executable can be older than its newest input. An edit made while the build
runs is newer than the start and still reads as stale.

The last point is the work of ``begin``. Make keeps an output that is as new as
its input. That hides an edit made after a compile read the file and before it
wrote the object, a link moved to an older file, and, where make compares whole
seconds, an edit in the second of the last write. Nor does make compare what a
recipe copies. So the build starts in a later second than every output there is,
and each output is made older than any source, for make to remake it, if it
lists an input that changed since the last build started in a way make would not
see. An output lists what its rule names, what its recipe copies, and what the
compiler or linker wrote to its depfile. ``settled`` in the state directory holds
the start that this has been done up to. In a tree without it nothing shows what
the outputs were made from, so every one is made old, and each target is built in
full once.

The dependency lists of the build are taken as complete. ``engine/tools/README.md``
§"Build records" lists what that leaves uncovered. Build the target clean after
one of these:

- a deleted input, or one whose modification time was restored or kept;
- an input that no rule or depfile lists: a new file that an existing compile
  would now find, one that only a command line names, or one that a recipe reads
  without naming it in ``DEPENDS``;
- two rules whose order no dependency fixes;
- the compiler, and anything else outside the source tree that no makefile names;
- a build not run through ``ir-build``.

Only files in the build directory are ever changed. A hard link shares its times
with every other name of the file, so such an output is replaced by a copy first.
When an output that lies elsewhere, also by a symbolic link, would have to be
made old, ``begin`` raises ``OutsideOutput``: that build gets no record, and the
next one looks again.

Any build can change what another target staged or reads: it can run that
target's staging recipes, or write a file that they copy. ``begin`` therefore
drops every record of the directory, and ``publish`` writes one for each target
it was given. A failed or interrupted build leaves no record at all. Neither does
a dry run, or a native option this module does not know. The caller keeps every
other build of the directory out from ``begin`` to ``publish``: a record says
nothing about a build that ran beside its own.

A reader takes no lock, so a build can start while it scans, waits or runs a
target. ``begin`` names each build in ``<build>/.ir-build/generation``. A proof
keeps the name it read before anything else, and holds only while that is still
the latest build and each target still has the record and the executable the
proof first read. ``begin`` writes the name after it drops the records and before
anything in the tree changes, so a reader sees no record, a new name, or a tree
that no later build has touched.

The makefiles are the ones CMake generated, so this works for a tree configured
by any version of the engine.

Usage:
    ir_build_record.py begin   --build-dir DIR
    ir_build_record.py publish --build-dir DIR --start-ns N -- <cmake --build arguments>
    ir_build_record.py check   --build-dir DIR TARGET...

``begin`` prints the start in nanoseconds, or exits 1 when the build cannot be
recorded. ``check`` exits 1 when a target is not a current build.
"""

from __future__ import annotations

import argparse
import functools
import json
import os
import re
import secrets
import shutil
import stat
import sys
import tempfile
import time
from collections.abc import Iterator
from dataclasses import dataclass
from pathlib import Path
from typing import Any

STATE_DIR = ".ir-build"
RECORD_VERSION = 1

# irreden_package_target's output directory. It holds a second copy of a
# packaged target's executable, which no build of the target itself refreshes.
PACKAGE_DIR = "package"

# ir-run's own search depth, so both see the same set of executables.
MAX_EXE_DEPTH = 8

# The one target that ir-run opens by a fixed path on Windows, before any search.
_LAUNCHER = "IRLauncher"
_LAUNCHER_PARTS = ("creations", "launcher", f"{_LAUNCHER}.exe")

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
    ".tpp", ".inc", ".def", ".rc", ".glsl", ".vert", ".frag", ".comp", ".geom", ".metal",
    ".hlsl", ".lua", ".json", ".cmake", ".in",
})
_CMAKE_LISTS = "CMakeLists.txt"
_SHARED_CODE_DIRS = ("engine", "cmake", "tools")
_SHARED_FILES = (_CMAKE_LISTS, "CMakePresets.json", "CMakeUserPresets.json")
# A generated makefile's copy command and its operands.
_STAGE_COMMAND_RE = re.compile(r" -E copy(?:_[a-z_]+)? (.+)")
_CHANGE_DIRECTORY_RE = re.compile(r"""cd (?:/d )?("[^"]*"|(?:\\.|[^ \t"\\])+) && """)
_SHELL_WORD_RE = re.compile(r"""(?:"(?:\\.|[^"\\])*"|'[^']*'|\\.|[^ \t"'\\])+""")
# A quoted part of a word, or a character that a backslash keeps from the shell. On
# Windows a backslash before any other character separates directories.
_SHELL_QUOTE_RE = re.compile(r"""'([^']*)'|"((?:\\.|[^"\\])*)"|\\([\\"' ()<>#;&|$`*])""")
# What ends the arguments of a command.
_SHELL_END_RE = re.compile(r"\d?[|;&<>]")
# A line that names an output. CMake writes one for each prerequisite, and one
# without any for a recipe that always runs. Here and below only make's own blanks
# separate: any other is part of a name.
_RULE_RE = re.compile(r"([^# \t].*?):(?: (.+))?")
_MAKE_ESCAPE_RE = re.compile(r"\\([ #])|\$(\$)")
# A row of DependInfo.cmake: source, output, format, and the file that lists
# what the compiler or tool read to make the output.
_DEPFILE_ROW_RE = re.compile(r'^  "[^"]*" "([^"]+)" "[^"]*" "([^"]+)"', re.MULTILINE)
_DEPFILE_WORD_RE = re.compile(r"(?:\\[ #\\]|[^ \t\r\n])+")
_DEPFILE_ESCAPE_RE = re.compile(r"\\([ #\\])|\$(\$)")
_CMAKE_DEPENDS_RE = re.compile(r"set\(CMAKE_MAKEFILE_DEPENDS\n(.*?)\n  \)", re.DOTALL)
_SKIPPED_DIRS = frozenset({"docs", "save_files", "__pycache__"})
# More links than any system follows for one path; ends a link that names itself.
_MAX_LINKS = 64
_SECOND_NS = 1_000_000_000
# Older than any source: 1980-01-02T00:00:00Z. Zero can read as a missing file.
# Make on Windows takes a time before 1970 in local time for the newest there
# is, and FAT stores none before 1980 in local time, so the stamp is past both
# in every time zone.
_OLDEST_NS = 315_619_200 * _SECOND_NS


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


def _record_path(build_dir: Path, target: str) -> Path:
    return _records_dir(build_dir) / f"{target}.json"


def _text(path: Path) -> str:
    """The content of a file that CMake, make or a compiler wrote.

    A name in it reads as the system would give it, whatever its bytes are.
    """
    content = path.read_bytes()
    text = (content.decode("utf-8", errors="surrogateescape") if os.name == "nt"
            else os.fsdecode(content))
    return text.replace("\r\n", "\n")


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


def _as_configured(build_dir: Path) -> Path:
    """``build_dir`` as CMake spells it in the makefiles, whose paths are compared with it.

    A file system that ignores case also opens it under other names.
    """
    configured = read_cache(build_dir).get("CMAKE_CACHEFILE_DIR", "")
    try:
        if configured and os.path.samefile(configured, build_dir):
            return Path(configured).resolve()
    except OSError:
        pass
    return build_dir.resolve()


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
                     windows: bool = os.name == "nt" or sys.platform in ("msys", "cygwin"),
                     ) -> list[Path]:
    """Every file ``ir-run`` could launch as ``target``, sorted.

    On Windows both spellings count: which one runs depends on the target. The
    launcher's fixed path counts as the file system reads it, whatever the case of
    the name on disk, while the search compares names exactly.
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
    if windows and target == _LAUNCHER:
        fixed = build_dir.joinpath(*_LAUNCHER_PARTS)
        linked = any(step.is_symlink() for step in (fixed.parent.parent, fixed.parent))
        if (not linked and _is_executable(fixed, windows)
                and str(fixed).lower() not in [str(exe).lower() for exe in found]):
            found.append(fixed)
    return sorted(found)


def _identity(exe: Path, build_dir: Path) -> dict[str, Any]:
    info = exe.stat()
    return {"path": exe.relative_to(build_dir).as_posix(),
            "size": info.st_size, "mtime_ns": info.st_mtime_ns}


def begin(build_dir: Path) -> int:
    """Drop every record, name the build and return its start time.

    The time is the modification time of the file that holds the name, so it
    comes from the clock that stamps the sources rather than the host's.

    Raises ``OutsideOutput`` before it changes any output.
    """
    state = build_dir / STATE_DIR
    state.mkdir(parents=True, exist_ok=True)
    if _records_dir(build_dir).exists():
        shutil.rmtree(_records_dir(build_dir))
    rules = [rule for rule in (*_configure_rules(build_dir),
                               *(rule for _, binary, rule_dir
                                 in _with_sources(_present_rule_dirs(build_dir))
                                 for rule in _read_rules(build_dir, binary, rule_dir)))
             if rule.output.is_file()]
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
    # Make on Windows can take an output dated before the stamp for the newest there is.
    unreadable = [rule.output for rule in rules
                  if rule.output.stat().st_mtime_ns < _OLDEST_NS]
    _make_old(build_dir, [*unusable, *unreadable, *_unproven(build_dir, rules, written_s)],
              {rule.output for rule in rules if rule.staged and not rule.prerequisites})
    with tempfile.NamedTemporaryFile("w", encoding="utf-8", dir=state,
                                     prefix="settled.", delete=False) as stream:
        stream.write(str(start_ns))
    os.replace(stream.name, _settled_path(build_dir))
    return start_ns


def publish(build_dir: Path, start_ns: int, args: list[str],
            environ: dict[str, str]) -> list[str]:
    """Record every named target with one executable; return notes on the rest.

    A target with no executable (``help``, ``format-changed``) is not an error and
    gets no note. ``start_ns`` is what ``begin`` returned: nothing is recorded once
    another build has started.
    """
    targets, certifies = parse_build_args(args, environ)
    if not certifies:
        return ["native build options do not prove the targets are up to date; "
                "no build record written"]
    if _generation_path(build_dir).stat().st_mtime_ns != start_ns:
        return ["another build of the directory started during this one; "
                "no build record written"]
    _records_dir(build_dir).mkdir(parents=True, exist_ok=True)
    cache = read_cache(build_dir)
    notes = []
    for target in targets:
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
class _Rule:
    """One output of a generated makefile, or a name that stands for no file."""

    output: Path
    # Where its recipe runs, and its listed inputs are relative to.
    binary: Path
    prerequisites: list[Path]
    # What its recipe copies, which make does not compare with the output.
    staged: list[Path]
    # What the compiler or tool wrote down as read, if it does.
    depfile: Path | None = None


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


def _command_words(text: str) -> list[str]:
    """The words of a recipe's command as the program gets them."""
    def plain(found: re.Match[str]) -> str:
        return found[1] or found[3] or re.sub(r'\\(["\\$`])', r"\1", found[2] or "")

    # Make takes its own escapes out before the shell sees the line.
    text = text.replace("$$", "$").replace("\\#", "#")
    return [_SHELL_QUOTE_RE.sub(plain, word) for word in _SHELL_WORD_RE.findall(text)]


def _copied(line: str, binary: Path) -> list[Path]:
    """What a recipe line copies, if it is a copy command."""
    command = _STAGE_COMMAND_RE.search(line)
    if not command:
        return []
    moved = _CHANGE_DIRECTORY_RE.match(line, 1)
    here = binary / _command_words(moved[1])[0] if moved else binary
    words = _command_words(command[1])
    ends = [index for index, word in enumerate(words) if _SHELL_END_RE.match(word)]
    words = words[:ends[0]] if ends else words
    # The destination comes last, or after -t.
    at = words.index("-t") if "-t" in words[:-1] else len(words) - 1
    return [here / word for word in (*words[:at], *words[at + 2:])]


def _read_rules(build_dir: Path, binary: Path, rule_dir: Path) -> list[_Rule]:
    """The rules of one target's makefile."""
    try:
        listed = _text(rule_dir / "DependInfo.cmake")
    except OSError:
        listed = ""
    depfiles = {build_dir / output: build_dir / depfile
                for output, depfile in _DEPFILE_ROW_RE.findall(listed)}
    rules: dict[str, _Rule] = {}
    rule = None
    for line in _text(rule_dir / "build.make").split("\n"):
        if line.startswith("\t"):
            if rule:
                rule.staged.extend(_copied(line, binary))
            continue
        header = _RULE_RE.fullmatch(line)
        if not header:
            continue
        # Relative to the top of the tree, so an output or a rule's name lies in it.
        name, prerequisite = (_MAKE_ESCAPE_RE.sub(r"\1\2", word or "")
                              for word in header.groups())
        if name not in rules:
            output = build_dir / name
            rules[name] = _Rule(output, binary, [], [], depfiles.get(output))
        rule = rules[name]
        if prerequisite:
            rule.prerequisites.append(build_dir / prerequisite)
    return list(rules.values())


def _configure_rules(build_dir: Path) -> list[_Rule]:
    """The rule by which CMake itself decides to generate the tree again."""
    files = build_dir / "CMakeFiles"
    try:
        text = _text(files / "Makefile.cmake")
    except FileNotFoundError:
        return []
    depends = _CMAKE_DEPENDS_RE.search(text)
    names = re.findall(r'"([^"]+)"', depends[1]) if depends else []
    return [_Rule(files / "cmake.check_cache", build_dir,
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

    Those that are ``unlisted``, whose rule has no prerequisite, are deleted: make
    keeps one of any age.
    """
    outside = [output for output in outputs if not output.resolve().is_relative_to(build_dir)]
    if outside:
        raise OutsideOutput(outside)
    for output in dict.fromkeys(outputs):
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


def _unproven(build_dir: Path, rules: list[_Rule], written_s: int) -> Iterator[Path]:
    """Each output that make would keep although it may lack an input's latest content.

    Covers what changed since the last settled build started. Such a change is
    left to make when it is a file of a later second than ``written_s``, and so
    than every output. A link never is, as make compares the file it leads to, nor
    is what a recipe copies.
    """
    try:
        since_ns = int(_settled_path(build_dir).read_text(encoding="utf-8"))
    except (FileNotFoundError, ValueError):
        yield from (rule.output for rule in rules)
        return

    @functools.cache
    def is_unseen(path: str) -> bool:
        return any(stat.S_ISLNK(info.st_mode) or info.st_mtime_ns // _SECOND_NS <= written_s
                   for info in _changed(_opened(Path(path), build_dir), since_ns))

    # Most compiles of a tree read the same files, so each name is looked at once.
    known: dict[Path, set[str]] = {}
    unseen: dict[Path, set[str]] = {}

    def read_unseen(rule: _Rule) -> bool:
        if rule.depfile is None:
            return False
        # Without its list, make knows nothing of what the output was made from.
        if not rule.depfile.is_file():
            return True
        words = _depfile_words(rule.depfile)
        looked_at = known.setdefault(rule.binary, set())
        found = unseen.setdefault(rule.binary, set())
        found.update(word for word in words - looked_at
                     if is_unseen(os.path.join(rule.binary, word)))
        looked_at |= words
        return not words.isdisjoint(found)

    for rule in rules:
        copied = (path for source in rule.staged
                  for path in _walk(source, build_dir, code_only=False))
        if (any(True for _ in _changed(copied, since_ns))
                or any(is_unseen(str(path)) for path in rule.prerequisites)
                or read_unseen(rule)):
            yield rule.output


def _changed(paths: Iterator[Path], since_ns: int) -> Iterator[os.stat_result]:
    for path in paths:
        try:
            info = path.lstat()
        except OSError:
            continue
        if info.st_mtime_ns > since_ns:
            yield info


def _is_walked(relative: Path) -> bool:
    return not any(part.startswith(".") or part in _SKIPPED_DIRS for part in relative.parts)


def _depfile_words(depfile: Path) -> set[str]:
    """What a compiler or linker wrote down as read, by the names it used.

    Text, as the depfiles of a large tree list millions of names, mostly the same.
    """
    # The output comes first, and its colon is the only one before a blank.
    listed = re.split(r":[ \t\n]", _text(depfile).replace("\\\n", " "), maxsplit=1)[-1]
    if "\\" not in listed and "$" not in listed:
        return set(listed.replace("\n", " ").replace("\t", " ").split(" ")) - {""}
    return {_DEPFILE_ESCAPE_RE.sub(r"\1\2", word) for word in _DEPFILE_WORD_RE.findall(listed)}


@dataclass(frozen=True)
class _MakefileInputs:
    """The inputs the generated makefiles name, and those the depfiles do."""

    staged: list[Path]
    read: list[Path]


def _makefile_inputs(build_dir: Path, source_root: Path,
                     creation: Path) -> _MakefileInputs | None:
    """What the rules of ``creation`` and of the engine copy and read, and what CMake read.

    Demos that share an executable directory stage through one of the targets,
    so the whole creation's rules apply to each of them. ``None`` when the
    generated makefiles do not say what is staged.
    """
    shared = [source_root / name for name in _SHARED_CODE_DIRS]
    staged: dict[Path, None] = {}
    read: dict[Path, None] = {}
    # Text until all are known, as most depfiles list the same names.
    words: dict[Path, set[str]] = {}
    readable = False
    try:
        for source, binary, rule_dir in _with_sources(_listed_rule_dirs(build_dir)):
            in_creation = source.is_relative_to(creation)
            if not in_creation and not any(source.is_relative_to(root) for root in shared):
                continue
            readable = readable or in_creation
            for rule in _read_rules(build_dir, binary, rule_dir):
                read.update(dict.fromkeys(rule.prerequisites))
                if rule.depfile and rule.depfile.is_file():
                    words.setdefault(binary, set()).update(_depfile_words(rule.depfile))
                staged.update(dict.fromkeys(rule.staged))
    except FileNotFoundError:
        return None
    # Another creation's CMakeLists.txt too: it can set what this one compiles with, and
    # CMake does not say which targets a file reaches.
    for rule in _configure_rules(build_dir):
        read.update(dict.fromkeys(rule.prerequisites))
    read.update((binary / word, None) for binary, listed in words.items() for word in listed)
    return _MakefileInputs(list(staged), list(read)) if readable else None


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


def _is_code_input(name: str) -> bool:
    suffix = os.path.splitext(name)[1].lower()
    return not name.startswith(".") and (suffix in _CODE_SUFFIXES or name == _CMAKE_LISTS)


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
                files = [name for name in files if _is_code_input(name)]
            linked = [here / name for name in (*dirs, *files) if (here / name).is_symlink()]
            pending += linked
            yield from (here / name for name in files if here / name not in linked)


def _opened(path: Path, build_dir: Path) -> Iterator[Path]:
    """``path`` itself, as make compares it, and the links followed to it."""
    links, end = _follow(path)
    yield from (step for step in (*links, end) if not step.is_relative_to(build_dir))


def _input_files(source_root: Path, creation: Path, named: _MakefileInputs,
                 build_dir: Path) -> Iterator[Path]:
    for name in (*_SHARED_FILES, f"creations/{_CMAKE_LISTS}", *_SHARED_CODE_DIRS):
        yield from _walk(source_root / name, build_dir, code_only=True)
    yield from _walk(creation, build_dir, code_only=True)
    for path in named.staged:
        yield from _walk(path, build_dir, code_only=False)
    for path in named.read:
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
        raise StaleBuild(target, "the latest build of the directory did not name the target, "
                         "or did not finish") from None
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
    named = _makefile_inputs(build_dir, build.source_root, creation)
    if named is None:
        generator = read_cache(build_dir).get("CMAKE_GENERATOR", "an unnamed generator")
        raise StaleBuild(target, "the build tree has no makefile that names the files it stages "
                         f"(its generator is {generator}; only Makefile trees can be checked)")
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
    build_dir = _as_configured(build_dir)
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
    build_dir = _as_configured(options.build_dir)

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
