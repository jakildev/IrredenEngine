#!/usr/bin/env python3
"""Check the audio and video lock contracts with Apple Clang's thread-safety analysis.

Opt-in and local to macOS. Replays every engine/audio and engine/video entry of
a built tree's compile_commands.json with the installed Apple compiler, syntax
only, with IR_THREAD_SAFETY_ANALYSIS defined so the annotations in
engine/common/include/irreden/ir_thread_safety.hpp take effect. Nothing is
written to the build tree.

    python3 scripts/check_thread_safety.py

Findings are advisory: each one needs a reader. docs/agents/THREAD-SAFETY.md
lists the contracts and says how to read a finding.

Exit 0: the analysis is complete, with or without findings. Exit 2: it is not,
and the `incomplete:` lines say why. Any findings printed above them are real,
but the absence of one proves nothing.
"""

import argparse
import json
import os
import re
import shlex
import subprocess
import sys
import tempfile
import time
from concurrent.futures import ThreadPoolExecutor
from dataclasses import dataclass, field
from pathlib import Path

REPO = Path(__file__).resolve().parents[1]
# Apple's shim. It supplies the SDK that CMake's commands leave implicit.
COMPILER = "/usr/bin/clang++"
MODULES = ("engine/audio/src", "engine/video/src")
# Sources of a render backend that no macOS build compiles.
FOREIGN_BACKEND = "engine/video/src/opengl/"
RECORDER = "engine/video/src/video_recorder.cpp"
# The translation units that lock the guarded members.
GUARD_SITES = (
    "engine/audio/src/midi_out.cpp",
    "engine/video/src/video_manager.cpp",
    RECORDER,
)

ANALYSIS_FLAGS = (
    "-fsyntax-only",
    "-DIR_THREAD_SAFETY_ANALYSIS=1",
    "-Wthread-safety",
    "-Wno-error",
    "-fno-color-diagnostics",
    "-fno-caret-diagnostics",
    "-fdiagnostics-show-option",
)
# Flags that write a file or silence every warning, and whether each takes a value.
DROPPED_FLAGS = {
    "-c": False,
    "-o": True,
    "-MD": False,
    "-MMD": False,
    "-MP": False,
    "-MF": True,
    "-MT": True,
    "-MQ": True,
    "-w": False,
}

DIAGNOSTIC = re.compile(
    r"^(?P<path>.+?):(?P<line>\d+):(?P<column>\d+): (?P<level>warning|error|fatal error): "
    r"(?P<message>.*?)(?: \[(?P<flag>-W[^\]]+)\])?$"
)
SOURCE_SUFFIXES = {".c", ".cc", ".cpp", ".cxx", ".m", ".mm"}
# A guard the analyzer could not apply checks nothing.
BROKEN_GUARD_FLAG = "-Wthread-safety-attributes"

PROBE = """\
#include <irreden/ir_thread_safety.hpp>
#include <mutex>
struct Probe {
    std::mutex mutex;
    int value IR_GUARDED_BY(mutex) = 0;
    void locked() {
        std::lock_guard<std::mutex> lock(mutex);
        value = 1;
    }
    void uniqueLocked() {
        IRThreadSafety::UniqueLock lock(mutex);
        value = 1;
    }
    void unlocked() {
        value = 1;  // expected finding
    }
#if IR_VIDEO_HAS_FFMPEG
    void unlockedWithFfmpeg() {
        value = 1;  // expected finding with FFmpeg
    }
#endif
};
"""
PROBE_LINE = PROBE.splitlines().index("        value = 1;  // expected finding") + 1
FFMPEG_PROBE_LINE = (
    PROBE.splitlines().index("        value = 1;  // expected finding with FFmpeg") + 1
)


class Incomplete(Exception):
    """The analysis cannot run, so there is no result to report."""


@dataclass(frozen=True, order=True)
class Finding:
    path: str
    line: int
    column: int
    flag: str
    message: str = field(compare=False)


@dataclass(frozen=True)
class Entry:
    source: str  # relative to the checkout
    file: Path
    directory: Path
    arguments: tuple


@dataclass
class Report:
    compiler: str
    files: list
    findings: list
    ffmpeg: bool
    problems: list
    seconds: float


def recorded_arguments(row, directory, file):
    """The argument vector of a database row, which must compile exactly `file`."""
    if "arguments" in row:
        arguments = row["arguments"]
        if not isinstance(arguments, list) or not all(isinstance(each, str) for each in arguments):
            raise ValueError("arguments is not a list of strings")
    elif isinstance(row["command"], str):
        arguments = shlex.split(row["command"])
    else:
        raise ValueError("command is not a string")
    compiled = [
        argument
        for argument in kept_arguments(arguments)
        if not argument.startswith("-") and Path(argument).suffix in SOURCE_SUFFIXES
    ]
    if [os.path.realpath(directory / each) for each in compiled] != [os.path.realpath(file)]:
        raise ValueError(f"the command for {file} compiles {compiled or 'no source'}")
    return tuple(arguments)


def load_entries(root, database):
    """The audio and video entries of a CMake compile database."""
    try:
        rows = json.loads(database.read_text(encoding="utf-8"))
    except FileNotFoundError:
        raise Incomplete(
            f"no compile database at {database}; build once with fleet-build"
        ) from None
    except (OSError, ValueError) as error:
        raise Incomplete(f"cannot read the compile database {database}: {error}") from None
    if not isinstance(rows, list):
        raise Incomplete(f"malformed compile database {database}: not a list")

    entries = []
    for index, row in enumerate(rows):
        try:
            directory = Path(row["directory"])
            file = directory / row["file"]
            source = os.path.relpath(os.path.realpath(file), root)
            if not source.startswith(tuple(f"{module}/" for module in MODULES)):
                continue
            arguments = recorded_arguments(row, directory, file)
        except (KeyError, TypeError, AttributeError, ValueError) as error:
            raise Incomplete(
                f"malformed compile database {database}: entry {index}: {error!r}"
            ) from None
        entries.append(Entry(source, file, directory, arguments))
    return entries


def missing_sources(root, entries):
    """Module sources that a macOS build compiles and the database does not name."""
    wanted = set(GUARD_SITES)
    for module in MODULES:
        for path in (root / module).rglob("*"):
            source = path.relative_to(root).as_posix()
            if path.suffix in {".cpp", ".mm"} and not source.startswith(FOREIGN_BACKEND):
                wanted.add(source)
    return sorted(wanted - {entry.source for entry in entries})


def apple_clang_version():
    """Version line of the installed Apple compiler."""
    if sys.platform != "darwin":
        raise Incomplete("unsupported toolchain: this check needs Apple Clang and libc++ on macOS")
    try:
        version = subprocess.run(
            [COMPILER, "--version"], capture_output=True, text=True, check=True
        ).stdout.splitlines()[0]
    except (OSError, subprocess.CalledProcessError, IndexError) as error:
        raise Incomplete(f"unsupported toolchain: no working Apple Clang: {error}") from None
    if not version.startswith("Apple clang version"):
        raise Incomplete(f"unsupported toolchain: {COMPILER} is {version!r}, not Apple Clang")
    return version


def kept_arguments(arguments):
    """The arguments after the compiler, without DROPPED_FLAGS and their values."""
    kept = []
    rest = iter(arguments[1:])
    for argument in rest:
        if argument not in DROPPED_FLAGS:
            kept.append(argument)
        elif DROPPED_FLAGS[argument]:
            next(rest, None)
    return kept


def analysis_command(entry, source=None):
    """`entry` as a syntax-only analysis, of `source` when one is given."""
    kept = kept_arguments(entry.arguments)
    if source:
        own_source = os.path.realpath(entry.file)
        kept = [
            str(source) if os.path.realpath(entry.directory / argument) == own_source else argument
            for argument in kept
        ]
    return [COMPILER, *kept, *ANALYSIS_FLAGS]


def run_analysis(root, entry, command):
    """Thread-safety findings of one compile, and why it is incomplete, if it is."""
    try:
        result = subprocess.run(
            command, cwd=entry.directory, capture_output=True, text=True, errors="replace"
        )
    except OSError as error:
        return [], [f"cannot compile {entry.source}: {error}"]
    findings = []
    problems = []
    errors = []
    for line in result.stderr.splitlines():
        match = DIAGNOSTIC.match(line)
        if not match:
            continue
        if match["level"] != "warning":
            errors.append(line)
            continue
        flag = match["flag"] or ""
        if flag == BROKEN_GUARD_FLAG:
            problems.append(f"a guard has no effect: {line}")
        elif flag.startswith("-Wthread-safety"):
            path = os.path.realpath(entry.directory / match["path"])
            if path.startswith(f"{root}{os.sep}"):
                path = os.path.relpath(path, root)
            findings.append(
                Finding(path, int(match["line"]), int(match["column"]), flag, match["message"])
            )
    if result.returncode != 0:
        detail = errors[0] if errors else result.stderr.strip()[-400:]
        problems.append(f"{entry.source} failed to compile (exit {result.returncode}): {detail}")
    return findings, problems


def probe_analysis(root, entries):
    """The sources that compile with FFmpeg, according to the compiler.

    Refuses flags under which it misses a planted write or flags a locked one:
    they can also hide the findings of the real source. Each distinct set of
    flags is probed once.
    """
    with_ffmpeg = set()
    answers = {}
    with tempfile.TemporaryDirectory(prefix="ir-thread-safety-") as scratch:
        probe = Path(scratch) / "probe.cpp"
        probe.write_text(PROBE, encoding="utf-8")
        for entry in entries:
            command = analysis_command(entry, probe)
            key = (entry.directory, *command)
            if key not in answers:
                answers[key] = run_analysis(root, entry, command)
            findings, problems = answers[key]
            lines = sorted(finding.line for finding in findings)
            if lines == [PROBE_LINE, FFMPEG_PROBE_LINE]:
                with_ffmpeg.add(entry.source)
            elif lines != [PROBE_LINE]:
                problems = problems or [f"findings on lines {lines}, not [{PROBE_LINE}]"]
            if problems:
                raise Incomplete(
                    "unsupported analysis: the toolchain probe gave a wrong answer "
                    f"with the flags of {entry.source}: {problems[0]}"
                )
    return with_ffmpeg


def check(root, database, extra_flags=()):
    """Analyze the audio and video modules of `root` from `database`."""
    started = time.monotonic()
    root = Path(os.path.realpath(root))
    entries = load_entries(root, database)
    version = apple_clang_version()
    problems = [f"no compile entry for {source}" for source in missing_sources(root, entries)]

    ffmpeg = RECORDER in probe_analysis(root, entries)
    if not ffmpeg and any(entry.source == RECORDER for entry in entries):
        problems.append(
            "queue coverage: this tree builds the recorder as a stub without FFmpeg, "
            "so the encoder queue was not analyzed"
        )

    def analyze(entry):
        return run_analysis(root, entry, [*analysis_command(entry), *extra_flags])

    findings = set()
    with ThreadPoolExecutor(max_workers=min(8, os.cpu_count() or 1)) as pool:
        for found, trouble in pool.map(analyze, entries):
            findings.update(found)
            problems.extend(trouble)
    return Report(
        compiler=version,
        files=sorted({entry.source for entry in entries}),
        findings=sorted(findings),
        ffmpeg=ffmpeg,
        problems=list(dict.fromkeys(problems)),
        seconds=time.monotonic() - started,
    )


def main(argv=None):
    parser = argparse.ArgumentParser(
        description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter
    )
    parser.add_argument(
        "--build-dir",
        type=Path,
        default=REPO / "build",
        help="built tree holding compile_commands.json (default: this checkout's build/)",
    )
    args = parser.parse_args(argv)
    try:
        report = check(REPO, args.build_dir / "compile_commands.json")
    except Incomplete as error:
        print(f"incomplete: {error}", file=sys.stderr)
        return 2

    print(f"compiler: {report.compiler}")
    print(f"analyzed {len(report.files)} file(s):")
    for source in report.files:
        print(f"  {source}")
    print(f"FFmpeg queue: {'analyzed' if report.ffmpeg else 'NOT analyzed'}")
    for finding in report.findings:
        print(f"{finding.path}:{finding.line}:{finding.column}: {finding.message} [{finding.flag}]")
    print(f"{len(report.findings)} unique finding(s) in {report.seconds:.2f} s")
    sys.stdout.flush()
    for problem in report.problems:
        print(f"incomplete: {problem}", file=sys.stderr)
    return 2 if report.problems else 0


if __name__ == "__main__":
    sys.exit(main())
