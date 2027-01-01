"""A synthetic source tree and build tree with build records, for verifier suites.

The record's JSON is spelled out here rather than written through
``ir_build_record``, so these suites also pin the format ``ir-build`` writes,
and they still run against a checkout that has no such module.
"""

import json
import os
import secrets
import shutil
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
        self.complete_build(*creations)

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
        rules.write_text(f"{self.creations[target]}/CMakeFiles/{target}Assets:\n" + "".join(
            f"\tcd {binary} && /usr/bin/cmake -E copy_directory {path} {binary}/data\n"
            for path in (self.source / "engine/render/data", self.source / "engine/data", *paths)))
        listing = self.build / "CMakeFiles" / "TargetDirectories.txt"
        listing.parent.mkdir(exist_ok=True)
        with listing.open("a") as stream:
            stream.write(f"{rules.parent}\n")

    def configured_from(self, *paths: Path) -> None:
        """The list configure writes of the files that generated the tree."""
        names = "".join(f'  "{path}"\n' for path in paths)
        (self.build / "CMakeFiles" / "Makefile.cmake").write_text(
            f"set(CMAKE_MAKEFILE_DEPENDS\n{names}  )\n")

    def depend(self, target: str, *paths: Path) -> None:
        """The makefile configure generates for ``target``'s link, which depends on ``paths``."""
        creation = self.creations[target]
        rules = self.build / creation / "CMakeFiles" / f"{target}.dir" / "build.make"
        rules.parent.mkdir(parents=True, exist_ok=True)
        names = [f"{creation}/main.o", *(str(path).replace(" ", r"\ ") for path in paths)]
        rules.write_text("# Produced: by CMake\n" + "".join(
            f"{creation}/{target}: {name}\n" for name in names))
        with (self.build / "CMakeFiles" / "TargetDirectories.txt").open("a") as stream:
            stream.write(f"{rules.parent}\n")

    def relink(self, target: str, modified_ns: int = OLDER_NS) -> None:
        exe = self.exe(target)
        exe.write_text("binary\n")
        exe.chmod(0o755)
        os.utime(exe, ns=(modified_ns, modified_ns))

    def start_build(self) -> None:
        """What a build does first; one that then fails does nothing more here."""
        state = self.build / ".ir-build"
        shutil.rmtree(state / "records", ignore_errors=True)
        state.mkdir(exist_ok=True)
        (state / "generation").write_text(secrets.token_hex(16))

    def complete_build(self, *targets: str, start_ns: int = START_NS) -> None:
        """Record a successful build of ``targets`` that relinked no executable.

        No other target keeps a record.
        """
        self.start_build()
        for target in targets:
            self.record(target).parent.mkdir(exist_ok=True)
            info = self.exe(target).stat()
            self.record(target).write_text(json.dumps({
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
