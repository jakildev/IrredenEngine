#!/usr/bin/env python3
"""Verify the native package carries its complete runtime-library closure.

On Windows, the probe walks the built executable with the package helper's
search directories and the audit walks the unpacked zip using only the bundle
and ``%SystemRoot%``. On macOS, the probe exercises CMake's recursive Mach-O
resolver and the audit inspects every unpacked Mach-O load command, rpath, and
ad-hoc signature. On Linux, the probe runs the package helper's resolver and
ownership rule over the built executable, and the audit asks the loader
(``ldd``, with ``LD_LIBRARY_PATH`` unset) which file every dependency of the
unpacked executable selects: each must be in the bundle, or on the host and in
``cmake/linux_system_library_allowlist.txt``. Every bundled library must also have
its license notice, the license texts that notice names, and a source version.

Build the package first (``fleet-build --target <target>Package``).

Usage:
  package-verify.py [--target NAME] [--build-dir DIR] [--zip FILE]
                    [--check probe|audit]...

Exit codes:
  0 — every selected check passed
  1 — a check failed
  2 — usage error, unsupported host, or a missing build artifact
"""

from __future__ import annotations

import argparse
import os
import re
import shutil
import subprocess
import sys
import tempfile
import zipfile
from collections.abc import Callable
from dataclasses import dataclass, field
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from verify_common import select_package_zip  # noqa: E402

REPO_ROOT = Path(__file__).resolve().parent.parent
WINDOWS_WALK_SCRIPT = REPO_ROOT / "cmake" / "windows_dll_walk.cmake"
MACOS_WALK_SCRIPT = REPO_ROOT / "cmake" / "macos_bundle_dylibs.cmake"
LINUX_WALK_SCRIPT = REPO_ROOT / "cmake" / "linux_bundle_so.cmake"
LINUX_ALLOWLIST = REPO_ROOT / "cmake" / "linux_system_library_allowlist.txt"

FFMPEG_WINDOWS_ROOT_RES = {
    "avcodec": r"^avcodec-[0-9]+\.dll$",
    "avformat": r"^avformat-[0-9]+\.dll$",
    "avutil": r"^avutil-[0-9]+\.dll$",
    "swscale": r"^swscale-[0-9]+\.dll$",
}
FFMPEG_MACOS_ROOT_RES = {
    "avcodec": r"^libavcodec\.[0-9]+\.dylib$",
    "avformat": r"^libavformat\.[0-9]+\.dylib$",
    "avutil": r"^libavutil\.[0-9]+\.dylib$",
    "swscale": r"^libswscale\.[0-9]+\.dylib$",
}
FFMPEG_LINUX_ROOT_RES = {
    "avcodec": r"^libavcodec\.so\.[0-9]+$",
    "avformat": r"^libavformat\.so\.[0-9]+$",
    "avutil": r"^libavutil\.so\.[0-9]+$",
    "swscale": r"^libswscale\.so\.[0-9]+$",
}


@dataclass
class Walk:
    resolved: list[str] = field(default_factory=list)
    unresolved: list[str] = field(default_factory=list)
    conflicts: list[str] = field(default_factory=list)
    owned: list[str] = field(default_factory=list)
    promoted: list[str] = field(default_factory=list)


@dataclass
class ElfDynamic:
    needed: list[str] = field(default_factory=list)
    rpath: str | None = None
    runpath: str | None = None


@dataclass
class LddReading:
    """The file the loader selected per dependency name; ``None`` = not found."""
    selected: dict[str, str | None] = field(default_factory=dict)
    errors: list[str] = field(default_factory=list)


@dataclass
class LinuxClosure:
    in_bundle: list[str] = field(default_factory=list)
    on_host: list[str] = field(default_factory=list)
    outside: list[str] = field(default_factory=list)
    unresolved: list[str] = field(default_factory=list)
    transitive: list[str] = field(default_factory=list)
    roots: dict[str, str] = field(default_factory=dict)
    failures: list[str] = field(default_factory=list)


def fail_usage(msg: str) -> None:
    print(f"package-verify: {msg}", file=sys.stderr)
    sys.exit(2)


def read_cache(build_dir: Path) -> dict[str, str]:
    cache = build_dir / "CMakeCache.txt"
    if not cache.is_file():
        fail_usage(f"no CMakeCache.txt at {cache}; configure the build first")
    entries: dict[str, str] = {}
    for line in cache.read_text(encoding="utf-8", errors="replace").splitlines():
        match = re.match(r"^([A-Za-z0-9_.+-]+):[A-Z]+=(.*)$", line)
        if match:
            entries[match.group(1)] = match.group(2)
    return entries


def norm(path: str) -> str:
    return path.replace("\\", "/").lower()


def under(path: str, root: str) -> bool:
    return norm(path).startswith(norm(root).rstrip("/") + "/")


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


def run_windows_walk(cmake: str, objdump: str, exe: Path, dirs: list[Path],
                     library_dir: Path | None = None,
                     skip: list[str] | None = None) -> Walk:
    cmd = [cmake, f"-DEXE={exe.as_posix()}", f"-DOBJDUMP={objdump}",
           "-DDIRS=" + ";".join(directory.as_posix() for directory in dirs)]
    if library_dir is not None:
        cmd.append(f"-DLIBRARY_DIR={library_dir.as_posix()}")
    if skip:
        cmd.append("-DSKIP_REGEXES=" + ";".join(skip))
    cmd += ["-P", str(WINDOWS_WALK_SCRIPT)]
    proc = subprocess.run(cmd, capture_output=True, text=True, errors="replace",
                          stdin=subprocess.DEVNULL)
    if proc.returncode != 0:
        print(proc.stdout + proc.stderr, file=sys.stderr)
        fail_usage(f"dependency walk failed (rc={proc.returncode}) for {exe}")
    return parse_walk_output(proc.stdout)


def run_report_walk(cmake: str, script: Path, tool: str, exe: Path) -> Walk:
    """Run a package helper in report mode; ``tool`` is its ``NAME=path`` setting."""
    cmd = [cmake, f"-DEXE={exe.as_posix()}", f"-D{tool}",
           "-DREPORT_ONLY=ON", "-P", str(script)]
    proc = subprocess.run(cmd, capture_output=True, text=True, errors="replace",
                          stdin=subprocess.DEVNULL)
    output = proc.stdout + proc.stderr
    walk = parse_walk_output(output)
    if proc.returncode != 0 and not (walk.unresolved or walk.conflicts):
        print(output, file=sys.stderr)
        fail_usage(f"dependency walk failed (rc={proc.returncode}) for {exe}")
    return walk


def find_built_exe(build_dir: Path, target: str, suffix: str) -> Path:
    name = f"{target}{suffix}"
    candidates = [path for path in (build_dir / "creations").rglob(name)
                  if path.is_file()]
    if not candidates:
        fail_usage(f"no {name} under {build_dir / 'creations'}; build {target} first")
    candidates.sort(key=lambda path: len(path.parts))
    return candidates[0]


def windows_search_dirs(cache: dict[str, str], exe_dir: Path) -> list[Path]:
    dirs = [exe_dir]
    ffmpeg_root = cache.get("IRREDEN_FFMPEG_ROOT", "")
    if ffmpeg_root:
        dirs.append(Path(ffmpeg_root) / "bin")
    dirs.append(Path(cache["CMAKE_CXX_COMPILER"]).parent)
    return dirs


def report_failures(walk: Walk, noun: str) -> list[str]:
    failures = []
    if walk.unresolved:
        failures.append(f"unresolved {noun}: {walk.unresolved}")
    if walk.conflicts:
        failures.append(f"conflicting library names: {walk.conflicts}")
    return failures


def check_windows_probe(cache: dict[str, str], cmake: str, build_dir: Path,
                        target: str, sysroot: str) -> bool:
    objdump = cache.get("CMAKE_OBJDUMP", "")
    if not objdump or not cache.get("CMAKE_CXX_COMPILER"):
        fail_usage("CMakeCache.txt lacks CMAKE_OBJDUMP or CMAKE_CXX_COMPILER")
    exe = find_built_exe(build_dir, target, ".exe")
    dirs = windows_search_dirs(cache, exe.parent)
    print(f"probe: exe={exe}")
    print(f"probe: dirs={[directory.as_posix() for directory in dirs]}")

    full = run_windows_walk(cmake, objdump, exe, dirs)
    without = run_windows_walk(
        cmake, objdump, exe, dirs, skip=list(FFMPEG_WINDOWS_ROOT_RES.values()))

    def non_system(walk: Walk) -> dict[str, str]:
        return {os.path.basename(norm(path)): path for path in walk.resolved
                if not under(path, sysroot)}

    full_set = non_system(full)
    without_set = non_system(without)
    roots = {}
    for label, pattern in FFMPEG_WINDOWS_ROOT_RES.items():
        for name, path in full_set.items():
            if re.match(pattern, name):
                roots[label] = path
    ffmpeg_only = sorted(set(full_set) - set(without_set)
                         - {os.path.basename(norm(path))
                            for path in roots.values()})

    print(f"probe: resolved non-system={len(full_set)} "
          f"system={len(full.resolved) - len(full_set)}")
    for label in FFMPEG_WINDOWS_ROOT_RES:
        print(f"probe: root {label}: {roots.get(label, 'MISSING')}")
    print(f"probe: reachable only through the FFmpeg roots={len(ffmpeg_only)}: "
          f"{', '.join(ffmpeg_only)}")
    print(f"probe: unresolved={full.unresolved} conflicts={full.conflicts}")

    failures = report_failures(full, "imports")
    missing = [label for label in FFMPEG_WINDOWS_ROOT_RES if label not in roots]
    if missing:
        failures.append(f"FFmpeg roots not resolved: {missing}")
    if not ffmpeg_only:
        failures.append("no DLL is reachable only through the FFmpeg roots")
    return verdict("probe", failures)


def check_windows_audit(cache: dict[str, str], cmake: str, build_dir: Path,
                        target: str, zip_path: Path | None, sysroot: str) -> bool:
    objdump = cache.get("CMAKE_OBJDUMP", "")
    if not objdump:
        fail_usage("CMakeCache.txt lacks CMAKE_OBJDUMP")
    zip_path = select_zip(build_dir, target, "windows", zip_path)
    with tempfile.TemporaryDirectory(prefix="package-verify-") as tmp:
        names, bundle = extract_zip(zip_path, Path(tmp), target)
        exe = bundle / f"{target}.exe"
        bundled = sorted(path.name for path in bundle.glob("*.dll"))
        print(f"audit: zip={zip_path} ({zip_path.stat().st_size} B) "
              f"top-level={top_levels(names)}")
        print(f"audit: bundled DLLs={len(bundled)}")

        failures = validate_archive_shape(names, bundle, exe, target)
        if failures:
            return verdict("audit", failures)
        walk = run_windows_walk(cmake, objdump, exe, [bundle], library_dir=bundle)
        in_bundle = [path for path in walk.resolved if under(path, str(bundle))]
        in_system = [path for path in walk.resolved if under(path, sysroot)]
        outside = [path for path in walk.resolved
                   if not under(path, str(bundle)) and not under(path, sysroot)]
        print(f"audit: resolved in bundle={len(in_bundle)} system={len(in_system)} "
              f"outside={outside}")
        print(f"audit: unresolved={walk.unresolved} conflicts={walk.conflicts}")

    failures += report_failures(walk, "imports")
    if outside:
        failures.append(f"resolved outside the bundle and {sysroot}: {outside}")
    if not in_bundle:
        failures.append("nothing resolved from the bundle; the walk saw no bundled DLL")
    return verdict("audit", failures)


def command_path(name: str) -> str:
    path = shutil.which(name)
    if path is None:
        fail_usage(f"{name} is not on PATH")
    return path


def run_tool(cmd: list[str],
             env: dict[str, str] | None = None) -> subprocess.CompletedProcess[str]:
    return subprocess.run(cmd, capture_output=True, text=True, errors="replace",
                          stdin=subprocess.DEVNULL, env=env)


def macos_dependencies(otool: str, macho: Path) -> list[str]:
    proc = run_tool([otool, "-L", str(macho)])
    if proc.returncode != 0:
        fail_usage(f"otool -L failed for {macho}: {proc.stderr.strip()}")
    dependencies = []
    for line in proc.stdout.splitlines()[1:]:
        match = re.match(r"^\s+(.+) \(compatibility", line)
        if match:
            dependencies.append(match.group(1))
    return dependencies


def macos_rpaths(otool: str, macho: Path) -> list[str]:
    proc = run_tool([otool, "-l", str(macho)])
    if proc.returncode != 0:
        fail_usage(f"otool -l failed for {macho}: {proc.stderr.strip()}")
    rpaths = []
    expect_path = False
    for line in proc.stdout.splitlines():
        if "cmd LC_RPATH" in line:
            expect_path = True
        elif expect_path:
            match = re.search(r"path (.+) \(offset", line)
            if match:
                rpaths.append(match.group(1))
                expect_path = False
    return rpaths


def is_macos_system(reference: str) -> bool:
    return reference.startswith("/usr/lib/") or reference.startswith(
        "/System/Library/")


def dependency_leaf(reference: str) -> str:
    return reference.rsplit("/", 1)[-1]


def check_macos_probe(cmake: str, build_dir: Path, target: str,
                      otool: str) -> bool:
    exe = find_built_exe(build_dir, target, "")
    full = run_report_walk(cmake, MACOS_WALK_SCRIPT, f"OTOOL={otool}", exe)
    closure = {Path(path).name: path for path in full.resolved}
    direct = {dependency_leaf(reference) for reference in macos_dependencies(otool, exe)
              if not is_macos_system(reference)}
    roots = {}
    for label, pattern in FFMPEG_MACOS_ROOT_RES.items():
        for name in direct:
            if re.match(pattern, name):
                roots[label] = closure.get(name, "MISSING")
    transitive = sorted(set(closure) - direct)

    print(f"probe: exe={exe}")
    print(f"probe: resolved non-system={len(closure)} direct={len(direct)} "
          f"transitive-only={len(transitive)}")
    for label in FFMPEG_MACOS_ROOT_RES:
        print(f"probe: root {label}: {roots.get(label, 'MISSING')}")
    print(f"probe: transitive-only dylibs={len(transitive)}: {', '.join(transitive)}")
    print(f"probe: unresolved={full.unresolved} conflicts={full.conflicts}")

    failures = report_failures(full, "dependencies")
    missing = [label for label in FFMPEG_MACOS_ROOT_RES
               if roots.get(label, "MISSING") == "MISSING"]
    if missing:
        failures.append(f"FFmpeg roots not resolved directly: {missing}")
    if not transitive:
        failures.append("no dylib is reachable only through a direct dependency")
    return verdict("probe", failures)


def check_macos_audit(build_dir: Path, target: str, zip_path: Path | None,
                      otool: str, codesign: str) -> bool:
    zip_path = select_zip(build_dir, target, "macos", zip_path)
    with tempfile.TemporaryDirectory(prefix="package-verify-") as tmp:
        names, bundle = extract_zip(zip_path, Path(tmp), target)
        exe = bundle / target
        failures = validate_archive_shape(names, bundle, exe, target)
        machos = [exe] + sorted(bundle.glob("*.dylib")) if exe.is_file() else []
        bundled = {path.name for path in machos[1:]}
        direct = set()
        local_edges = 0
        external_edges = []
        package_rpaths = []
        signature_failures = []

        for macho in machos:
            signature = run_tool([codesign, "--verify", "--strict", str(macho)])
            if signature.returncode != 0:
                signature_failures.append(
                    f"{macho.name}: {(signature.stderr or signature.stdout).strip()}")
            for reference in macos_dependencies(otool, macho):
                if is_macos_system(reference):
                    continue
                leaf = dependency_leaf(reference)
                if macho == exe:
                    direct.add(leaf)
                if reference == f"@loader_path/{macho.name}" and macho != exe:
                    continue
                if reference.startswith("@loader_path/") and leaf in bundled:
                    local_edges += 1
                else:
                    external_edges.append(f"{macho.name}: {reference}")
            for rpath in macos_rpaths(otool, macho):
                if rpath.startswith(("/opt/homebrew", "/usr/local")):
                    package_rpaths.append(f"{macho.name}: {rpath}")

        transitive = sorted(bundled - direct)
        print(f"audit: zip={zip_path} ({zip_path.stat().st_size} B) "
              f"top-level={top_levels(names)}")
        print(f"audit: bundled dylibs={len(bundled)} direct={len(direct)} "
              f"transitive-only={len(transitive)} local-edges={local_edges}")
        print(f"audit: external non-system edges={external_edges}")
        print(f"audit: package-manager rpaths={package_rpaths}")
        print(f"audit: signature failures={signature_failures}")

    if external_edges:
        failures.append(f"non-system load commands do not resolve in bundle: {external_edges}")
    if package_rpaths:
        failures.append(f"package-manager rpaths remain: {package_rpaths}")
    if signature_failures:
        failures.append(f"invalid Mach-O signatures: {signature_failures}")
    if not transitive:
        failures.append("no transitive-only dylib is bundled")
    return verdict("audit", failures)


def read_linux_allowlist(path: Path = LINUX_ALLOWLIST) -> set[str]:
    names = {line for line in path.read_text(encoding="utf-8").splitlines()
             if line and not line.startswith("#")}
    if not names:
        fail_usage(f"no library names in {path}")
    return names


def linux_tool_env() -> dict[str, str]:
    """The caller's environment without loader overrides or translated output."""
    env = {name: value for name, value in os.environ.items()
           if name not in ("LD_LIBRARY_PATH", "LD_PRELOAD")}
    env["LC_ALL"] = "C"
    return env


def parse_readelf_dynamic(output: str) -> ElfDynamic:
    dynamic = ElfDynamic()
    for line in output.splitlines():
        match = re.search(r"\((NEEDED|RPATH|RUNPATH)\)\s+[^\[]*\[(.*)\]", line)
        if match is None:
            continue
        tag, value = match.groups()
        if tag == "NEEDED":
            dynamic.needed.append(value)
        elif tag == "RPATH":
            dynamic.rpath = value
        else:
            dynamic.runpath = value
    return dynamic


def parse_ldd(output: str) -> LddReading:
    """Read ``ldd`` output; a line of any other shape is a loader error."""
    reading = LddReading()
    for line in filter(None, (raw.strip() for raw in output.splitlines())):
        if re.match(r"linux-(vdso|gate)\S* \(0x", line):
            continue
        if match := re.match(r"(\S+) => not found$", line):
            reading.selected[match.group(1)] = None
        elif match := re.match(r"(\S+) => (/.*) \(0x[0-9a-f]+\)$", line):
            reading.selected[dependency_leaf(match.group(1))] = match.group(2)
        elif match := re.match(r"(/\S+) \(0x[0-9a-f]+\)$", line):
            reading.selected[dependency_leaf(match.group(1))] = match.group(1)
        else:
            reading.errors.append(line)
    return reading


def grade_linux_closure(exe: str, bundle: str, staged: list[str], reading: LddReading,
                        dynamic: Callable[[str], ElfDynamic],
                        allowed: set[str]) -> LinuxClosure:
    """Grade what the loader selected for ``exe`` against the bundle contract.

    ``staged`` holds the library names in ``bundle``, and ``dynamic`` reads one
    ELF file's dynamic section.
    """
    closure = LinuxClosure()
    failures = closure.failures
    direct = dynamic(exe).needed
    in_bundle: set[str] = set()
    unreported = []
    host_to_bundle = []

    # Breadth-first over load edges, so every name is reported with a parent.
    queue = [(exe, name) for name in direct]
    visited: set[str] = set()
    while queue:
        parent, name = queue.pop(0)
        path = reading.selected.get(name)
        if path is not None and path.startswith(f"{bundle}/") \
                and not parent.startswith(f"{bundle}/"):
            host_to_bundle.append(f"{dependency_leaf(parent)} -> {name}")
        if name in visited:
            continue
        visited.add(name)
        if name not in reading.selected:
            unreported.append(f"{name} (needed by {dependency_leaf(parent)})")
            continue
        if path is None:
            closure.unresolved.append(f"{name} (needed by {dependency_leaf(parent)})")
            continue
        if path.startswith(f"{bundle}/"):
            in_bundle.add(name)
        elif name in allowed:
            closure.on_host.append(name)
        else:
            closure.outside.append(f"{name} => {path}")
        queue += [(path, needed) for needed in dynamic(path).needed]

    closure.in_bundle = sorted(in_bundle)
    closure.transitive = sorted(in_bundle - set(direct))
    closure.roots = {label: name for label, pattern in FFMPEG_LINUX_ROOT_RES.items()
                     for name in direct if re.match(pattern, name) and name in in_bundle}

    if reading.errors:
        failures.append(f"the loader reported errors: {reading.errors}")
    if closure.unresolved:
        failures.append(f"unresolved dependencies: {closure.unresolved}")
    if unreported:
        failures.append(f"load edges the loader did not report: {unreported}")
    if closure.outside:
        failures.append("resolved outside the bundle and not platform runtime: "
                        f"{closure.outside}")
    if host_to_bundle:
        failures.append("host libraries need bundled ones, which they cannot find by "
                        f"themselves: {host_to_bundle}")
    if unselected := sorted(set(staged) - in_bundle):
        failures.append(f"bundled but not selected by the loader: {unselected}")
    bad_runpaths = []
    for path in [exe] + [f"{bundle}/{name}" for name in staged]:
        section = dynamic(path)
        if section.runpath != "$ORIGIN" or section.rpath is not None:
            bad_runpaths.append(f"{dependency_leaf(path)}: RUNPATH={section.runpath} "
                                f"RPATH={section.rpath}")
    if bad_runpaths:
        failures.append(f"RUNPATH is not exactly $ORIGIN: {bad_runpaths}")
    if missing := [label for label in FFMPEG_LINUX_ROOT_RES if label not in closure.roots]:
        failures.append(f"FFmpeg roots not resolved from the bundle: {missing}")
    if not closure.transitive:
        failures.append("no transitive-only library is bundled")
    return closure


def common_license_references(notice: str) -> set[str]:
    """The texts a Debian copyright file names under /usr/share/common-licenses.

    The names sit in prose, so sentence punctuation can follow them, and one
    reference can list several names in braces.
    """
    references: set[str] = set()
    for group, name in re.findall(
            r"/common-licenses/(?:\{([^}]*)\}|([A-Za-z0-9][A-Za-z0-9.+-]*))", notice):
        names = group.split(",") if group else [name]
        references.update(entry.strip().rstrip(".") for entry in names)
    return references


def linux_notice_failures(bundle: Path, staged: list[str]) -> tuple[int, int, list[str]]:
    """The notice count, the count of common texts they name, and the gaps."""
    failures = []
    if not (bundle / "LICENSE").is_file():
        failures.append("no LICENSE in the bundle")
    manifest = bundle / "licenses" / "manifest.tsv"
    rows = manifest.read_text(encoding="utf-8").splitlines()[1:] if manifest.is_file() else []
    notices = {fields[0]: fields[3] for fields in (row.split("\t") for row in rows)
               if len(fields) == 6 and all(fields)}
    unattributed = [name for name in staged
                    if name not in notices or not (bundle / notices[name]).is_file()]
    if unattributed:
        failures.append("bundled libraries without a license notice or source version: "
                        f"{unattributed}")
    referenced: set[str] = set()
    for notice in set(notices.values()):
        if (bundle / notice).is_file():
            referenced |= common_license_references(
                (bundle / notice).read_text(encoding="utf-8", errors="replace"))
    if absent := sorted(name for name in referenced
                        if not (bundle / "licenses" / "common-licenses" / name).is_file()):
        failures.append(f"license texts the notices refer to are not in the bundle: {absent}")
    return len(set(notices.values())), len(referenced), failures


def linux_dynamic_reader(readelf: str) -> Callable[[str], ElfDynamic]:
    readings: dict[str, ElfDynamic] = {}

    def read(path: str) -> ElfDynamic:
        if path not in readings:
            proc = run_tool([readelf, "-d", "-W", path], env=linux_tool_env())
            if proc.returncode != 0:
                fail_usage(f"readelf -d failed for {path}: {proc.stderr.strip()}")
            readings[path] = parse_readelf_dynamic(proc.stdout)
        return readings[path]

    return read


def check_linux_probe(cache: dict[str, str], cmake: str, build_dir: Path,
                      target: str, readelf: str) -> bool:
    objdump = cache.get("CMAKE_OBJDUMP", "")
    if not objdump:
        fail_usage("CMakeCache.txt lacks CMAKE_OBJDUMP")
    exe = find_built_exe(build_dir, target, "")
    full = run_report_walk(cmake, LINUX_WALK_SCRIPT, f"OBJDUMP={objdump}", exe)
    direct = linux_dynamic_reader(readelf)(str(exe)).needed
    closure = {Path(path).name: path for path in full.resolved}
    roots = {label: closure[name] for label, pattern in FFMPEG_LINUX_ROOT_RES.items()
             for name in direct if re.match(pattern, name) and name in closure}
    transitive = sorted(set(full.owned) - set(direct))

    print(f"probe: exe={exe}")
    print(f"probe: resolved={len(closure)} bundle-owned={len(full.owned)} "
          f"platform={len(closure) - len(full.owned)} transitive-only={len(transitive)}")
    for label in FFMPEG_LINUX_ROOT_RES:
        print(f"probe: root {label}: {roots.get(label, 'MISSING')}")
    print(f"probe: allowlisted but bundled for what they need={full.promoted}")
    print(f"probe: unresolved={full.unresolved} conflicts={full.conflicts}")

    failures = report_failures(full, "dependencies")
    if missing := [label for label in FFMPEG_LINUX_ROOT_RES if label not in roots]:
        failures.append(f"FFmpeg roots not resolved directly: {missing}")
    if not transitive:
        failures.append("no bundled library is reachable only through another one")
    return verdict("probe", failures)


def check_linux_audit(build_dir: Path, target: str, zip_path: Path | None,
                      readelf: str, ldd: str) -> bool:
    zip_path = select_zip(build_dir, target, "linux", zip_path)
    with tempfile.TemporaryDirectory(prefix="package-verify-") as tmp:
        names, bundle = extract_zip(zip_path, Path(tmp).resolve(), target)
        exe = bundle / target
        failures = validate_archive_shape(names, bundle, exe, target)
        print(f"audit: zip={zip_path} ({zip_path.stat().st_size} B) "
              f"top-level={top_levels(names)}")
        if failures:
            return verdict("audit", failures)
        extracted = sum(path.stat().st_size for path in bundle.rglob("*") if path.is_file())
        staged = sorted(path.name for path in bundle.glob("*.so*"))
        exe.chmod(0o755)
        proc = run_tool([ldd, str(exe)], env=linux_tool_env())
        if proc.returncode != 0:
            return verdict("audit", [f"ldd failed on {target}: "
                                     f"{(proc.stderr or proc.stdout).strip()}"])
        closure = grade_linux_closure(
            str(exe), str(bundle), staged, parse_ldd(proc.stdout),
            linux_dynamic_reader(readelf), read_linux_allowlist())
        notices, texts, notice_failures = linux_notice_failures(bundle, staged)

    print(f"audit: extracted={extracted} B bundled ELF={len(staged) + 1} "
          f"({len(staged)} libraries) notices={notices} "
          f"license texts referenced={texts}")
    print(f"audit: selected in bundle={len(closure.in_bundle)} "
          f"platform={len(closure.on_host)} outside={closure.outside} "
          f"unresolved={closure.unresolved}")
    print(f"audit: platform libraries={', '.join(sorted(closure.on_host))}")
    for label in FFMPEG_LINUX_ROOT_RES:
        print(f"audit: root {label}: {closure.roots.get(label, 'MISSING')}")
    print(f"audit: transitive-only={len(closure.transitive)}")
    return verdict("audit", closure.failures + notice_failures)


def select_zip(build_dir: Path, target: str, platform: str,
               zip_path: Path | None) -> Path:
    try:
        return select_package_zip(build_dir, target, platform, zip_path)
    except ValueError as exc:
        fail_usage(str(exc))
        raise


def extract_zip(zip_path: Path, root: Path,
                target: str) -> tuple[list[str], Path]:
    with zipfile.ZipFile(zip_path) as archive:
        names = archive.namelist()
        archive.extractall(root)
    return names, root / target


def top_levels(names: list[str]) -> list[str]:
    return sorted({name.split("/")[0] for name in names})


def validate_archive_shape(names: list[str], bundle: Path, exe: Path,
                           target: str) -> list[str]:
    failures = []
    top = top_levels(names)
    if top != [target]:
        failures.append(f"archive top level is {top}, not [{target!r}]")
    if not exe.is_file():
        failures.append(f"no {exe.name} in the archive's {target}/ folder")
    return failures


def verdict(check: str, failures: list[str]) -> bool:
    for failure in failures:
        print(f"{check}: FAIL {failure}")
    print(f"{check}: RESULT={'FAIL' if failures else 'PASS'}")
    return not failures


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("--target", default="IRShapeDebug")
    parser.add_argument("--build-dir", type=Path, default=REPO_ROOT / "build")
    parser.add_argument("--zip", type=Path, default=None,
                        help="package to audit (default: native target package zip)")
    parser.add_argument("--check", action="append", choices=("probe", "audit"),
                        help="run only these checks (default: both)")
    args = parser.parse_args()

    if sys.platform not in ("win32", "darwin", "linux"):
        fail_usage("native Windows, macOS or Linux only")
    build_dir = args.build_dir.resolve()
    cache = read_cache(build_dir)
    cmake = cache.get("CMAKE_COMMAND", "")
    if not cmake:
        fail_usage("CMakeCache.txt lacks CMAKE_COMMAND")

    checks = args.check or ["probe", "audit"]
    ok = True
    if sys.platform == "win32":
        sysroot = os.environ.get("SystemRoot", "")
        if not sysroot:
            fail_usage("SystemRoot is not set")
        if "probe" in checks:
            ok &= check_windows_probe(cache, cmake, build_dir, args.target, sysroot)
        if "audit" in checks:
            ok &= check_windows_audit(
                cache, cmake, build_dir, args.target, args.zip, sysroot)
    elif sys.platform == "linux":
        readelf = command_path("readelf")
        if "probe" in checks:
            ok &= check_linux_probe(cache, cmake, build_dir, args.target, readelf)
        if "audit" in checks:
            ok &= check_linux_audit(
                build_dir, args.target, args.zip, readelf, command_path("ldd"))
    else:
        otool = command_path("otool")
        if "probe" in checks:
            ok &= check_macos_probe(cmake, build_dir, args.target, otool)
        if "audit" in checks:
            ok &= check_macos_audit(
                build_dir, args.target, args.zip, otool, command_path("codesign"))
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
