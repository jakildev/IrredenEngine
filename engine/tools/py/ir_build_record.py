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

Any build can run any target's staging recipes: a default build does, and so
does a target that depends on another. ``begin`` therefore sets every record of
the directory aside, and ``publish`` brings back those of the targets it was not
given. A failed or interrupted build leaves no record at all. Neither does a dry
run, or a native option this module does not know. The caller keeps every other
build of the directory out from ``begin`` to ``publish``: a record says nothing
about a build that ran beside its own.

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

An input is what a build opens, by whatever path: the file, and every symbolic
link followed to reach it. One rule leaves things out: what lies in the build
directory is output, which only a build changes, so it is not compared. A link
from the source tree to an output is still an input itself.

The check compares file times. It does not see a deleted input or one whose
modification time was restored.

Usage:
    ir_build_record.py begin   --build-dir DIR
    ir_build_record.py publish --build-dir DIR --start-ns N -- <cmake --build arguments>
    ir_build_record.py check   --build-dir DIR TARGET...

``begin`` prints the start in nanoseconds. ``check`` exits 1 when a target is
not a current build.
"""

from __future__ import annotations

import argparse
import json
import os
import re
import secrets
import shutil
import stat
import sys
import tempfile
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
# A generated makefile's copy command: its operands, the last one the destination.
_STAGE_COMMAND_RE = re.compile(r" -E copy(?:_[a-z_]+)? (.+)")
_OPERAND_RE = re.compile(r'"[^"]*"|(?:\\ |[^\s"])+')
# One of its dependency lines, which CMake writes with a single prerequisite each.
_PREREQUISITE_RE = re.compile(r"^[^#\s].*?: (.+)$", re.MULTILINE)
_MAKE_ESCAPE_RE = re.compile(r"\\([ #])|\$(\$)")
_SKIPPED_DIRS = frozenset({"docs", "save_files", "__pycache__"})
# More links than any system follows for one path; ends a link that names itself.
_MAX_LINKS = 64


class StaleBuild(Exception):
    """A target's executable is not proven to match its sources."""

    def __init__(self, target: str, reason: str, newer: Path | None = None) -> None:
        super().__init__(reason)
        self.target = target
        self.reason = reason
        self.newer = newer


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


def _record_path(build_dir: Path, target: str) -> Path:
    return _records_dir(build_dir) / f"{target}.json"


def read_cache(build_dir: Path) -> dict[str, str]:
    """``CMakeCache.txt`` as ``{name: value}``; empty when the tree is not configured."""
    try:
        text = (build_dir / "CMakeCache.txt").read_text(encoding="utf-8", errors="replace")
    except OSError:
        return {}
    entries = {}
    for line in text.splitlines():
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
                     windows: bool = os.name == "nt" or sys.platform in ("msys", "cygwin"),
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


def begin(build_dir: Path) -> int:
    """Set every record aside, name the build and return its start time.

    Records still held from an earlier build belong to one that did not finish.

    The time is the modification time of the file that holds the name, so it
    comes from the clock that stamps the sources rather than the host's.
    """
    state = build_dir / STATE_DIR
    state.mkdir(parents=True, exist_ok=True)
    _discard_held(build_dir)
    if _records_dir(build_dir).exists():
        os.replace(_records_dir(build_dir), _held_dir(build_dir))
    with tempfile.NamedTemporaryFile("w", encoding="utf-8", dir=state,
                                     prefix="generation.", delete=False) as stream:
        stream.write(secrets.token_hex(16))
    start_ns = os.stat(stream.name).st_mtime_ns
    os.replace(stream.name, _generation_path(build_dir))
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
    for held in _held_dir(build_dir).glob("*.json"):
        if held.stem not in targets:
            os.replace(held, _records_dir(build_dir) / held.name)
    _discard_held(build_dir)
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
        text = (binary / "cmake_install.cmake").read_text(encoding="utf-8", errors="replace")
    except OSError:
        return None
    named = text.partition("\n")[0].partition("directory: ")[2].strip()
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
class _MakefileInputs:
    """The inputs the generated makefiles name."""

    staged: list[Path]
    prerequisites: list[Path]


def _makefile_inputs(build_dir: Path, source_root: Path,
                     creation: Path) -> _MakefileInputs | None:
    """What the rules of ``creation`` copy, and what they and the engine's depend on.

    Demos that share an executable directory stage through one of the targets,
    so the whole creation's rules apply to each of them. ``None`` when the
    generated makefiles do not say what is staged.
    """
    try:
        listing = (build_dir / "CMakeFiles" / "TargetDirectories.txt").read_text(encoding="utf-8")
    except OSError:
        return None
    shared = [source_root / name for name in _SHARED_CODE_DIRS]
    sources: dict[Path, Path | None] = {}
    staged: dict[Path, None] = {}
    prerequisites: dict[Path, None] = {}
    readable = False
    for line in listing.splitlines():
        rules = Path(line) / "build.make"
        binary = rules.parent.parent.parent
        if binary not in sources:
            sources[binary] = _source_dir(binary)
        source = sources[binary]
        if source is None or not rules.is_file():
            continue
        in_creation = source.is_relative_to(creation)
        if not in_creation and not any(source.is_relative_to(root) for root in shared):
            continue
        text = rules.read_text(encoding="utf-8", errors="replace")
        for name in _PREREQUISITE_RE.findall(text):
            # Relative to the top of the tree, so an output or a rule's name lies in it.
            prerequisites[build_dir / _MAKE_ESCAPE_RE.sub(r"\1\2", name)] = None
        if not in_creation:
            continue
        readable = True
        for operands in _STAGE_COMMAND_RE.findall(text):
            for word in _OPERAND_RE.findall(operands)[:-1]:
                staged[binary / word.strip('"').replace("\\ ", " ")] = None
    return _MakefileInputs(list(staged), list(prerequisites)) if readable else None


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
                           if not d.startswith(".") and d not in _SKIPPED_DIRS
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
    named = _makefile_inputs(build_dir, build.source_root, creation)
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
        print(begin(build_dir))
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
