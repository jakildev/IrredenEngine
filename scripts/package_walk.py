"""CMake dependency reports shared by package and build-tree checks."""

from __future__ import annotations

import subprocess
from dataclasses import dataclass, field
from pathlib import Path

MACOS_WALK_SCRIPT = Path(__file__).resolve().parents[1] / "cmake" / "macos_bundle_dylibs.cmake"


@dataclass
class Walk:
    resolved: list[str] = field(default_factory=list)
    unresolved: list[str] = field(default_factory=list)
    conflicts: list[str] = field(default_factory=list)
    owned: list[str] = field(default_factory=list)
    promoted: list[str] = field(default_factory=list)


def parse_walk_output(output: str) -> Walk:
    walk = Walk()
    for line in output.splitlines():
        if line.startswith("-- R "):
            walk.resolved.append(line[5:])
        elif line.startswith("-- U "):
            walk.unresolved.append(line[5:])
        elif line.startswith("-- C "):
            walk.conflicts.append(line[5:])
        elif line.startswith("-- B "):
            walk.owned.append(line[5:])
        elif line.startswith("-- P "):
            walk.promoted.append(line[5:])
    return walk


def run_report_walk(cmake: str, script: Path, tool: str, exe: Path) -> Walk:
    """Run a package helper in report mode; ``tool`` is its ``NAME=path`` setting."""
    cmd = [cmake, f"-DEXE={exe.as_posix()}", f"-D{tool}", "-DREPORT_ONLY=ON", "-P", str(script)]
    proc = subprocess.run(
        cmd, capture_output=True, text=True, errors="replace", stdin=subprocess.DEVNULL
    )
    output = proc.stdout + proc.stderr
    walk = parse_walk_output(output)
    if proc.returncode != 0 and not (walk.unresolved or walk.conflicts):
        raise RuntimeError(f"dependency walk failed (rc={proc.returncode}) for {exe}: {output}")
    return walk


def report_failures(walk: Walk, noun: str) -> list[str]:
    failures = []
    if walk.unresolved:
        failures.append(f"unresolved {noun}: {walk.unresolved}")
    if walk.conflicts:
        failures.append(f"conflicting library names: {walk.conflicts}")
    return failures
