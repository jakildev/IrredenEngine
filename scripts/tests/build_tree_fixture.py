"""A synthetic source tree and build tree with build records, for verifier suites.

The record's JSON is spelled out here rather than written through
``ir_build_record``, so these suites also pin the format ``ir-build`` writes,
and they still run against a checkout that has no such module.
"""

import json
import os
from pathlib import Path

START_NS = 1_700_000_000 * 10**9
OLDER_NS = START_NS - 10**9
NEWER_NS = START_NS + 10**9


class BuildTree:
    """``build`` configured from ``source``; every target starts out current.

    ``source`` must be a real path: a link above it, such as macOS's ``/var``,
    is an input too, and it is newer than these dates.
    """

    def __init__(self, source: Path, creations: dict[str, str],
                 build: Path | None = None) -> None:
        self.source = source
        self.build = build or source / "build"
        self.creations = creations
        self._configured(self.build, source)
        (self.build / "CMakeCache.txt").write_text(
            f"CMAKE_BUILD_TYPE:STRING=Debug\nCMAKE_HOME_DIRECTORY:INTERNAL={source}\n")
        self.write("engine/render/fixture.cpp")
        self.write("engine/render/src/shaders/fixture.glsl")
        for target, creation in creations.items():
            self.write(f"{creation}/main.cpp")
            self._configured(self.build / creation, source / creation)
            self.stage(target)
            self.relink(target)
            self.complete_build(target)

    @staticmethod
    def _configured(binary: Path, source: Path) -> None:
        binary.mkdir(parents=True, exist_ok=True)
        (binary / "cmake_install.cmake").write_text(
            f"# Install script for directory: {source}\n")

    def write(self, relative: str, modified_ns: int = OLDER_NS) -> Path:
        path = self.source / relative
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text("fixture\n")
        os.utime(path, ns=(modified_ns, modified_ns))
        return path

    def exe(self, target: str) -> Path:
        return self.build / self.creations[target] / target

    def record(self, target: str) -> Path:
        return self.build / ".ir-build" / "records" / f"{target}.json"

    def stage(self, target: str, *paths: Path) -> None:
        """The makefile configure generates for ``target``'s asset copies."""
        binary = self.build / self.creations[target]
        rules = binary / "CMakeFiles" / f"{target}Assets.dir" / "build.make"
        rules.parent.mkdir(parents=True, exist_ok=True)
        rules.write_text("".join(
            f"\tcd {binary} && /usr/bin/cmake -E copy_directory {path} {binary}/data\n"
            for path in (self.source / "engine/render/data", self.source / "engine/data", *paths)))
        listing = self.build / "CMakeFiles" / "TargetDirectories.txt"
        listing.parent.mkdir(exist_ok=True)
        with listing.open("a") as stream:
            stream.write(f"{rules.parent}\n")

    def relink(self, target: str, modified_ns: int = OLDER_NS) -> None:
        exe = self.exe(target)
        exe.write_text("binary\n")
        exe.chmod(0o755)
        os.utime(exe, ns=(modified_ns, modified_ns))

    def complete_build(self, target: str, start_ns: int = START_NS) -> None:
        """Record a successful build that did not relink the executable."""
        info = self.exe(target).stat()
        record = self.record(target)
        record.parent.mkdir(parents=True, exist_ok=True)
        record.write_text(json.dumps({
            "version": 1,
            "target": target,
            "source_root": str(self.source),
            "build_type": "Debug",
            "start_ns": start_ns,
            "executable": {
                "path": self.exe(target).relative_to(self.build).as_posix(),
                "size": info.st_size,
                "mtime_ns": info.st_mtime_ns,
            },
        }))
