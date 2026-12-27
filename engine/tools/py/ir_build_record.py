#!/usr/bin/env python3
"""Records which targets a build tree has completed, and checks one is current.

``ir-build`` calls ``begin`` before it configures and ``publish`` after a
successful build of explicitly named targets. ``publish`` writes
``<build>/.ir-build/records/<target>.json``: when the build started, the source
tree and build type it used, and the identity of the executable it left. The
verifiers call ``check_target`` before a run that skips the build.

The build's start is what inputs are compared with, not the executable's
modification time. A shader edit is staged without relinking, so a current
executable can be older than its newest input. An edit made while the build
runs is newer than the start and still reads as stale.

``begin`` deletes the records of the targets it is given, so a failed or
interrupted build leaves them without one. A dry run or any native option this
module does not know never writes a record.

The check compares file times. It does not see a deleted input or one whose
modification time was restored.

Usage:
    ir_build_record.py begin   --build-dir DIR -- <cmake --build arguments>
    ir_build_record.py publish --build-dir DIR --start-ns N -- <same arguments>
    ir_build_record.py check   --build-dir DIR TARGET...

``begin`` prints the start in nanoseconds. ``check`` exits 1 when a target is
not a current build.
"""

from __future__ import annotations

import argparse
import json
import os
import re
import stat
import sys
import tempfile
from collections.abc import Iterator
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
_SHARED_STAGED_DIRS = ("engine/data", "engine/render/data")
_SKIPPED_DIRS = frozenset({"docs", "save_files", "__pycache__"})


class StaleBuild(Exception):
    """A target's executable is not proven to match its sources."""

    def __init__(self, target: str, reason: str, newer: Path | None = None) -> None:
        super().__init__(reason)
        self.target = target
        self.reason = reason
        self.newer = newer


def _record_path(build_dir: Path, target: str) -> Path:
    return build_dir / STATE_DIR / "records" / f"{target}.json"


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
    """Every file ``ir-run`` could launch as ``target``, sorted."""
    names = (target, f"{target}.exe") if windows else (target,)
    found: dict[str, list[Path]] = {name: [] for name in names}
    for root, dirs, files in os.walk(build_dir):
        here = Path(root)
        depth = len(here.relative_to(build_dir).parts)
        if depth == 0:
            dirs[:] = [d for d in dirs if d not in (PACKAGE_DIR, STATE_DIR)]
        if depth + 1 >= MAX_EXE_DEPTH:
            dirs.clear()
        for name in names:
            if name in files and _is_executable(here / name, windows):
                found[name].append(here / name)
    # ir-run looks for the bare name first and the suffixed one only without it.
    return next((sorted(found[name]) for name in names if found[name]), [])


def _identity(exe: Path, build_dir: Path) -> dict[str, Any]:
    info = exe.stat()
    return {"path": exe.relative_to(build_dir).as_posix(),
            "size": info.st_size, "mtime_ns": info.st_mtime_ns}


def begin(build_dir: Path, args: list[str]) -> int:
    """Drop the named targets' records and return the build's start time.

    The time is a new file's modification time in the build tree, so it comes
    from the clock that stamps the sources rather than the host's.
    """
    state = build_dir / STATE_DIR
    state.mkdir(parents=True, exist_ok=True)
    for target in parse_build_args(args, {})[0]:
        _record_path(build_dir, target).unlink(missing_ok=True)
    descriptor, name = tempfile.mkstemp(prefix="start.", dir=state)
    try:
        return os.fstat(descriptor).st_mtime_ns
    finally:
        os.close(descriptor)
        os.unlink(name)


def publish(build_dir: Path, start_ns: int, args: list[str],
            environ: dict[str, str]) -> list[str]:
    """Record every named target with one executable; return notes on the rest.

    A target with no executable (``help``, ``format-changed``) is not an error
    and gets no note.
    """
    targets, certifies = parse_build_args(args, environ)
    if not certifies:
        return ["native build options do not prove the targets are up to date; "
                "no build record written"]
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
        path.parent.mkdir(parents=True, exist_ok=True)
        with tempfile.NamedTemporaryFile("w", encoding="utf-8", dir=path.parent,
                                         suffix=".tmp", delete=False) as stream:
            json.dump(record, stream, indent=2)
        os.replace(stream.name, path)
    return notes


def _creation_dir(exe: Path, build_dir: Path, source_root: Path) -> Path | None:
    """The source directory of the creation that builds ``exe``.

    CMake names each binary directory's source in its ``cmake_install.cmake``.
    A creation split over several CMake directories is taken whole: the walk
    goes up while the parent also has a CMakeLists.txt, and stops below the
    engine's own ``creations/``.
    """
    for binary in exe.parents:
        script = binary / "cmake_install.cmake"
        if script.is_file():
            first = script.read_text(encoding="utf-8", errors="replace").partition("\n")[0]
            creation = Path(first.partition("directory: ")[2].strip())
            break
        if binary == build_dir:
            return None
    else:
        return None
    if creation == source_root or not creation.is_dir():
        return None
    shared = (source_root, source_root / "creations")
    while creation.parent not in shared and (creation.parent / _CMAKE_LISTS).is_file():
        creation = creation.parent
    return creation


def _staged_paths(build_dir: Path, creation: Path) -> list[Path]:
    """What ``irreden_bundle_assets`` stages for the targets of ``creation``.

    Demos that share an executable directory stage through one of the targets,
    so the lists of the whole creation apply to each of them.
    """
    staged = []
    for listing in sorted((build_dir / STATE_DIR / "staged").glob("*.txt")):
        source, *paths = listing.read_text(encoding="utf-8").splitlines() or [""]
        if Path(source).is_relative_to(creation):
            staged += [Path(path) for path in paths if path]
    return staged


def _walk(root: Path, *, code_only: bool) -> Iterator[Path]:
    if root.is_file():
        yield root
        return
    for directory, dirs, files in os.walk(root):
        here = Path(directory)
        if "CMakeCache.txt" in files:
            dirs.clear()
            continue
        dirs[:] = [d for d in dirs
                   if not d.startswith(".") and d not in _SKIPPED_DIRS
                   and not (d == "references" and here.name == "test")]
        for name in files:
            suffix = os.path.splitext(name)[1].lower()
            if name.startswith(".") or suffix == ".md":
                continue
            if not code_only or suffix in _CODE_SUFFIXES or name == _CMAKE_LISTS:
                yield here / name


def _input_files(build_dir: Path, source_root: Path, creation: Path) -> Iterator[Path]:
    for name in _SHARED_FILES:
        yield source_root / name
    yield source_root / "creations" / _CMAKE_LISTS
    for name in _SHARED_CODE_DIRS:
        yield from _walk(source_root / name, code_only=True)
    yield from _walk(creation, code_only=True)
    for name in _SHARED_STAGED_DIRS:
        yield from _walk(source_root / name, code_only=False)
    for path in _staged_paths(build_dir, creation):
        yield from _walk(path, code_only=False)


def _newest(paths: Iterator[Path]) -> tuple[int, Path | None]:
    newest: tuple[int, Path | None] = (0, None)
    for path in paths:
        try:
            modified = path.stat().st_mtime_ns
        except OSError:
            continue
        if modified > newest[0]:
            newest = (modified, path)
    return newest


def lists_staged_files(build_dir: Path) -> bool:
    """False for a tree configured before CMake listed what it stages."""
    return (build_dir / STATE_DIR / "staged").is_dir()


def check_target(build_dir: Path, target: str) -> Path:
    """The executable of ``target``, or ``StaleBuild`` when it is not current."""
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
        raise StaleBuild(target, "no completed build of the target is recorded") from None
    except (OSError, ValueError, KeyError, TypeError) as error:
        raise StaleBuild(target, f"the build record is not readable ({error!r})") from None
    if recorded != (RECORD_VERSION, target, source_root, cache.get("CMAKE_BUILD_TYPE", "")):
        raise StaleBuild(target, "the build record is for another source tree or configuration")
    if identity != _identity(exe, build_dir):
        raise StaleBuild(target, "the executable was replaced after the recorded build")

    creation = _creation_dir(exe, build_dir, Path(source_root))
    if creation is None:
        raise StaleBuild(target, "the target's source directory is not known")
    modified, path = _newest(_input_files(build_dir, Path(source_root), creation))
    if modified > start_ns:
        raise StaleBuild(target, "an input changed after the recorded build started", path)
    return exe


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
        print(begin(build_dir, build_args))
        return 0
    if options.command == "publish":
        for note in publish(build_dir, options.start_ns, build_args, dict(os.environ)):
            print(note, file=sys.stderr)
        return 0
    status = 0
    for target in options.targets:
        try:
            print(f"{target}: current ({check_target(build_dir, target)})")
        except StaleBuild as stale:
            where = f": {stale.newer}" if stale.newer else ""
            print(f"{target}: stale, {stale.reason}{where}", file=sys.stderr)
            status = 1
    return status


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
