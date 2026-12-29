#!/usr/bin/env python3
"""Validate the checked-in creation catalog manifests and the fleet-run-targets roster."""

import argparse
import json
import re
import subprocess
import sys
from pathlib import Path

KINDS = {"demo", "editor", "game", "tool", "test"}
TIERS = {"showcase", "example", "fixture", "tool"}
WINDOWS_DEVICE_PATTERN = re.compile(r"^(?:CON|PRN|AUX|NUL|COM[0-9]|LPT[0-9])$")
# The editors .gitignore tracks; every other creations/editors/* is private.
TRACKED_EDITORS = ("font_maker", "voxel_editor")
# Prefixes of the build targets a manifest may name.
TARGET_PREFIXES = ("IR", "Irreden")
TARGET_NAME_PATTERN = re.compile(r"^IR[A-Z][A-Za-z0-9]*$")
# scripts/fleet/fleet-run-targets keeps a hand-written roster of the targets it plans to run.
RUN_TARGETS_SCRIPT = "scripts/fleet/fleet-run-targets"
ROSTER_PATTERN = re.compile(r"grep -E '\^\(((?:IR|Irreden)\w*(?:\|(?:IR|Irreden)\w*)*)\)\$'")
# The roster also names targets that only exist outside this tree; each needs a reason.
ROSTER_OUTSIDE_TREE = {
    "IRGame": "defined in the private game repo",
    "IRGameAll": "defined in the private game repo",
}
CMAKE_FILE_PATTERN = re.compile(r"(?:^|/)(?:CMakeLists\.txt|[^/]+\.cmake)$")
# The project browser's deprecated per-creation link list, replaced by `shared`.
LEGACY_LINKS_NAME = "launcher.assets"
# Written at configure time by irreden_args_descriptor (cmake/ir_functions.cmake): the
# targets that write an IRArgs launch descriptor, one per line.
DESCRIPTOR_TARGETS_NAME = "irargs_descriptor_targets.txt"


def creation_dirs(root: Path) -> list[Path]:
    demos = sorted(path for path in (root / "creations/demos").iterdir() if path.is_dir())
    editors = [root / "creations/editors" / editor for editor in TRACKED_EDITORS]
    return demos + editors + [root / "creations/launcher"]


def fail(path: Path, message: str) -> None:
    print(f"{path}: {message}", file=sys.stderr)


def validate_target_name(path: Path, key: str, name: object) -> bool:
    if not isinstance(name, str):
        fail(path, f"{key} must be a string")
        return False
    if not TARGET_NAME_PATTERN.fullmatch(name) or "Ui" in name:
        fail(path, f"{key} {name!r} must be IR followed by PascalCase words (with UI capitalized)")
        return False
    stem = name.split(".", maxsplit=1)[0]
    if WINDOWS_DEVICE_PATTERN.fullmatch(stem.upper()):
        fail(path, f"{key} has a reserved Windows device stem")
        return False
    return True


def validate_tracked_path(
    path: Path, key: str, value: object, base: Path, root: Path, tracked_files: set[str]
) -> bool:
    if not isinstance(value, str) or not value:
        fail(path, f"{key} must be a non-empty string")
        return False
    if "\0" in value:
        fail(path, f"{key} must not contain NUL")
        return False
    if value.startswith(("/", "\\")) or re.match(r"^[A-Za-z]:", value):
        fail(path, f"{key} must be relative")
        return False
    if ".." in re.split(r"[/\\]+", value):
        fail(path, f"{key} must not contain a '..' component")
        return False

    resolved_base = base.resolve()
    candidate = base / value
    try:
        candidate.resolve().relative_to(resolved_base)
    except ValueError:
        fail(path, f"{key} escapes its base directory")
        return False

    relative = candidate.relative_to(root).as_posix()
    if relative not in tracked_files or not candidate.is_file():
        fail(path, f"{key} must name a tracked file")
        return False
    return True


def owns(creation_dir: Path, candidate: Path) -> bool:
    """Whether candidate sits under creation_dir and outside every nested creation or checkout."""
    try:
        relative = candidate.relative_to(creation_dir)
    except ValueError:
        return False
    current = creation_dir
    for part in relative.parts[:-1]:
        current = current / part
        if (current / "creation.json").exists() or (current / ".git").exists():
            return False
    return True


def validate_shared(path: Path, data: dict, root: Path, tracked_files: set[str]) -> bool:
    shared = data["shared"]
    if not isinstance(shared, list):
        fail(path, "shared must be an array")
        return False
    docs = data.get("docs", [])
    seen: set[str] = set()
    for index, entry in enumerate(shared):
        key = f"shared[{index}]"
        if not validate_tracked_path(path, key, entry, root, root, tracked_files):
            return False
        if owns(path.parent, root / entry):
            fail(
                path,
                f"{key} {entry!r} is under the creation's own directory; files there are "
                "owned or excluded, never shared",
            )
            return False
        if entry in seen or entry in docs:
            fail(path, f"{key} {entry!r} is already listed in shared or docs")
            return False
        seen.add(entry)
    return True


def validate_source(
    path: Path, key: str, value: object, root: Path, tracked_files: set[str]
) -> bool:
    if not isinstance(value, list) or not 1 <= len(value) <= 3:
        fail(path, f"{key} must be an array of one to three entries")
        return False
    for index, entry in enumerate(value):
        entry_key = f"{key}[{index}]"
        if not isinstance(entry, dict):
            fail(path, f"{entry_key} must be an object")
            return False
        if not {"path", "note"} <= set(entry):
            fail(path, f"{entry_key} must contain path and note")
            return False
        if not validate_tracked_path(
            path, f"{entry_key}.path", entry["path"], root, root, tracked_files
        ):
            return False
        if not isinstance(entry["note"], str) or not entry["note"]:
            fail(path, f"{entry_key}.note must be a non-empty string")
            return False
    return True


def legacy_links(root: Path, tracked_files: set[str]) -> bool:
    valid = True
    for relative in sorted(tracked_files):
        if relative.rsplit("/", maxsplit=1)[-1] != LEGACY_LINKS_NAME:
            continue
        lines = (root / relative).read_text(errors="replace").splitlines()
        entries = [entry for entry in map(str.strip, lines) if entry and not entry.startswith("#")]
        fail(
            root / relative,
            f"{LEGACY_LINKS_NAME} is deprecated; delete it and add to the sibling creation.json: "
            f'"shared": {json.dumps(entries)}',
        )
        valid = False
    return valid


def validate(path: Path, root: Path, tracked_files: set[str]) -> list[tuple[str, bool]] | None:
    try:
        data = json.loads(path.read_text())
    except (OSError, json.JSONDecodeError) as error:
        fail(path, str(error))
        return None
    if not isinstance(data, dict):
        fail(path, "manifest must be an object")
        return None
    required = (
        "version",
        "name",
        "description",
        "group",
        "tags",
        "kind",
        "tier",
        "targets",
    )
    missing = [key for key in required if key not in data]
    if missing:
        fail(path, f"missing required key(s): {', '.join(missing)}")
        return None
    if type(data["version"]) is not int or data["version"] != 1:
        fail(path, "version must be 1")
        return None
    if not isinstance(data["kind"], str) or data["kind"] not in KINDS:
        fail(path, f"kind must be one of: {', '.join(sorted(KINDS))}")
        return None
    if not isinstance(data["tier"], str) or data["tier"] not in TIERS:
        fail(path, f"tier must be one of: {', '.join(sorted(TIERS))}")
        return None
    for key in ("name", "description", "group"):
        if not isinstance(data[key], str) or not data[key]:
            fail(path, f"{key} must be a non-empty string")
            return None
    if not isinstance(data["tags"], list) or not all(isinstance(tag, str) for tag in data["tags"]):
        fail(path, "tags must be an array of strings")
        return None
    if "thumbnail" in data and not validate_tracked_path(
        path, "thumbnail", data["thumbnail"], path.parent, root, tracked_files
    ):
        return None
    if "docs" in data:
        if not isinstance(data["docs"], list):
            fail(path, "docs must be an array")
            return None
        for index, doc in enumerate(data["docs"]):
            if not validate_tracked_path(path, f"docs[{index}]", doc, root, root, tracked_files):
                return None
    if "shared" in data and not validate_shared(path, data, root, tracked_files):
        return None
    if "source" in data and not validate_source(
        path, "source", data["source"], root, tracked_files
    ):
        return None
    if not isinstance(data["targets"], list) or not data["targets"]:
        fail(path, "targets must be a non-empty array")
        return None
    targets = []
    for target_index, target in enumerate(data["targets"]):
        target_key = f"targets[{target_index}]"
        if not isinstance(target, dict):
            fail(path, f"{target_key} must be an object")
            return None
        if not validate_target_name(path, f"{target_key}.name", target.get("name")):
            return None
        for key in ("display", "description"):
            if key in target and not isinstance(target[key], str):
                fail(path, f"{target_key}.{key} must be a string")
                return None
        if "tier" in target and (
            not isinstance(target["tier"], str) or target["tier"] not in TIERS
        ):
            fail(path, f"{target_key}.tier must be one of: {', '.join(sorted(TIERS))}")
            return None
        if "source" in target and not validate_source(
            path, f"{target_key}.source", target["source"], root, tracked_files
        ):
            return None
        package = target.get("package", False)
        if not isinstance(package, bool):
            fail(path, f"{target_key}.package must be a boolean")
            return None
        targets.append((target["name"], package))
        presets = target.get("presets", [])
        if not isinstance(presets, list):
            fail(path, f"{target_key}.presets must be an array")
            return None
        for preset_index, preset in enumerate(presets):
            preset_key = f"{target_key}.presets[{preset_index}]"
            if not isinstance(preset, dict):
                fail(path, f"{preset_key} must be an object")
                return None
            if not isinstance(preset.get("name"), str) or not preset["name"]:
                fail(path, f"{preset_key}.name must be a non-empty string")
                return None
            args = preset.get("args")
            if not isinstance(args, list) or not all(isinstance(arg, str) for arg in args):
                fail(path, f"{preset_key}.args must contain only strings")
                return None
        if not isinstance(target.get("display"), str) or not target["display"]:
            fail(path, f"{target_key}.display must be a non-empty string")
            return None
    return targets


def git_tracked_files(root: Path) -> set[str]:
    result = subprocess.run(
        ["git", "-C", str(root), "ls-files", "-z"],
        check=False,
        capture_output=True,
        text=True,
    )
    if result.returncode:
        print(result.stderr, file=sys.stderr, end="")
        raise RuntimeError("git ls-files failed")
    return set(result.stdout.split("\0"))


def build_targets(build_dir: Path) -> set[str]:
    result = subprocess.run(
        ["cmake", "--build", str(build_dir), "--target", "help"],
        check=False,
        capture_output=True,
        text=True,
    )
    if result.returncode:
        print(result.stderr, file=sys.stderr, end="")
        raise RuntimeError("cmake target help failed")
    names = set()
    for line in result.stdout.splitlines():
        name = line.strip().removeprefix("...").strip().split(maxsplit=1)[0]
        if name.startswith(TARGET_PREFIXES):
            names.add(name)
    return names


def descriptor_targets(build_dir: Path) -> set[str] | None:
    path = build_dir / DESCRIPTOR_TARGETS_NAME
    try:
        return set(path.read_text().split())
    except OSError:
        fail(
            path,
            "missing; configure the build so irreden_args_descriptor records its targets",
        )
        return None


def roster_names(root: Path) -> list[str] | None:
    try:
        text = (root / RUN_TARGETS_SCRIPT).read_text()
    except OSError as error:
        fail(root / RUN_TARGETS_SCRIPT, str(error))
        return None
    names: list[str] = []
    for match in ROSTER_PATTERN.finditer(text):
        names.extend(match.group(1).split("|"))
    if not names:
        fail(root / RUN_TARGETS_SCRIPT, "no curated target roster found")
        return None
    return names


def cmake_text(root: Path, tracked_files: set[str]) -> str:
    chunks = []
    for relative in sorted(tracked_files):
        if CMAKE_FILE_PATTERN.search(relative) and (root / relative).is_file():
            chunks.append((root / relative).read_text(errors="replace"))
    return "\n".join(chunks)


def check_roster(root: Path, tracked_files: set[str], target_names: set[str] | None) -> bool:
    names = roster_names(root)
    if names is None:
        return False
    text = cmake_text(root, tracked_files)
    valid = True
    for name in names:
        if name in ROSTER_OUTSIDE_TREE:
            continue
        if not re.search(rf"\b{re.escape(name)}\b", text):
            fail(root / RUN_TARGETS_SCRIPT, f"roster name {name} is defined by no CMakeLists.txt")
            valid = False
        elif target_names is not None and name not in target_names:
            fail(
                root / RUN_TARGETS_SCRIPT,
                f"roster name {name} is no target in the configured build",
            )
            valid = False
    return valid


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--root", type=Path, default=Path(__file__).resolve().parents[1])
    parser.add_argument("--build-dir", type=Path)
    args = parser.parse_args()
    args.root = args.root.resolve()
    target_names = build_targets(args.build_dir) if args.build_dir else None
    descriptor_names = descriptor_targets(args.build_dir) if args.build_dir else None
    tracked_files = git_tracked_files(args.root)
    manifests = 0
    valid = descriptor_names is not None or not args.build_dir
    declared: dict[str, Path] = {}
    for directory in creation_dirs(args.root):
        manifest = directory / "creation.json"
        if not manifest.is_file():
            fail(directory, "missing creation.json")
            valid = False
            continue
        targets = validate(manifest, args.root, tracked_files)
        if targets is None:
            valid = False
            continue
        manifests += 1
        for name, _ in targets:
            if name in declared:
                fail(manifest, f"target {name} is also declared by {declared[name]}")
                valid = False
            declared.setdefault(name, manifest)
        if target_names is not None:
            for name, package in targets:
                if name not in target_names:
                    fail(manifest, f"unknown build target: {name}")
                    valid = False
                elif descriptor_names is not None and name not in descriptor_names:
                    fail(
                        manifest,
                        f"{name} writes no launch descriptor; call "
                        f"irreden_args_descriptor({name}) after its asset and DLL staging",
                    )
                    valid = False
                package_target = f"{name}Package"
                if package and package_target not in target_names:
                    fail(manifest, f"{name} sets package; no build target {package_target}")
                    valid = False
                elif not package and package_target in target_names:
                    fail(manifest, f"build target {package_target} needs package: true on {name}")
                    valid = False
    valid = legacy_links(args.root, tracked_files) and valid
    valid = check_roster(args.root, tracked_files, target_names) and valid
    print(f"creation manifests: {manifests}/{len(creation_dirs(args.root))}")
    return 0 if valid else 1


if __name__ == "__main__":
    raise SystemExit(main())
