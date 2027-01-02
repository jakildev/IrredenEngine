"""Canonical registry and value readers for shrink-only ratchet baselines.

The registry is deliberately executable data: the author-side edit check,
the master-side tightener, and the automatic-merge classifier all import the
same table.  Readers normalize every debt file to ``key -> integer`` so a
consumer can prove that a change only lowers counts or removes entries.
"""

from __future__ import annotations

import json
import re
from dataclasses import dataclass
from pathlib import Path


@dataclass(frozen=True)
class Ratchet:
    path: str
    kind: str
    updater: tuple[str, ...] = ()


RATCHETS = (
    Ratchet(
        "scripts/compiler_warnings_baseline.json",
        "nested-counts",
        ("python3", "scripts/tighten_compiler_warnings_baseline.py"),
    ),
    Ratchet(
        "scripts/lint_include_layering_baseline.json",
        "layering",
        ("python3", "scripts/lint_include_layering.py", "--update-baseline"),
    ),
    Ratchet(
        "scripts/lint_include_weight_baseline.json",
        "integer-map",
        ("python3", "scripts/lint_include_weight.py", "--update-baseline"),
    ),
    Ratchet(
        "scripts/lint_duplicate_functions_baseline.json",
        "duplicate-functions",
        ("python3", "scripts/lint_duplicate_functions.py", "--update-baseline"),
    ),
    Ratchet(
        "scripts/lint_creation_args_baseline.json",
        "nested-counts",
        ("python3", "scripts/lint_creation_args.py", "--update-baseline"),
    ),
    Ratchet(
        "scripts/lint_creation_pipelines_baseline.json",
        "nested-counts",
        ("python3", "scripts/lint_creation_pipelines.py", "--update-baseline"),
    ),
    Ratchet(
        "scripts/lint_demo_presentation_baseline.json",
        "nested-counts",
        ("python3", "scripts/lint_demo_presentation.py", "--update-baseline"),
    ),
    Ratchet(
        "scripts/lint_instruction_refs_baseline.json",
        "string-lists",
        ("python3", "scripts/lint_instruction_refs.py", "--update-baseline"),
    ),
    Ratchet(
        "scripts/lint_instruction_size_baseline.json",
        "integer-map",
        ("python3", "scripts/lint_instruction_size.py", "--update-baseline"),
    ),
    Ratchet(
        "scripts/lint_instruction_size_bytes_baseline.json",
        "integer-map",
        ("python3", "scripts/lint_instruction_size.py", "--update-baseline"),
    ),
    Ratchet(
        "scripts/lua_api_check_baseline.json",
        "string-lists",
        ("python3", "scripts/lua_api_check.py", "--update-baseline"),
    ),
    Ratchet(
        "scripts/fleet/lint_tick_singletons_baseline.json",
        "object-count-map",
        ("python3", "scripts/fleet/lint_tick_singletons.py", "--update-baseline"),
    ),
    Ratchet(
        "cmake/header_using_directive_baseline.cmake",
        "cmake-count-list",
        ("python3", "scripts/tighten_cmake_ratchets.py"),
    ),
    Ratchet(
        "cmake/common_cross_domain_include_baseline.txt",
        "space-count-list",
        ("python3", "scripts/tighten_cmake_ratchets.py"),
    ),
    Ratchet(
        "cmake/include_resolution_baseline.txt",
        "line-set",
        ("python3", "scripts/tighten_cmake_ratchets.py"),
    ),
    Ratchet(
        "cmake/commented_file_baseline.txt",
        "line-set",
        ("python3", "scripts/tighten_cmake_ratchets.py"),
    ),
    Ratchet(
        "cmake/prefab_header_compile_baseline.txt",
        "line-set",
        ("python3", "scripts/tighten_prefab_header_baseline.py"),
    ),
    Ratchet(
        "cmake/save_inventory_consumer_allowlist.cmake",
        "consumer-list",
        (
            "cmake",
            "-DPROJECT_ROOT=.",
            "-DUPDATE_RATCHET_BASELINES=ON",
            "-P",
            "cmake/run_save_inventory_population_check.cmake",
        ),
    ),
    Ratchet(
        "engine/render/src/shaders/parity_allowlist.json",
        "declaration",
        ("python3", "scripts/shader_parity_audit.py", "--update-baseline"),
    ),
)

# Debt files no updater can lower. A row added here still needs the owner label.
LEFT_OUT = {}

# Files that discover_baselines finds by name and that hold no debt.
NOT_DEBT = {
    "cmake/linux_system_library_allowlist.txt": (
        "names the libraries a Linux package leaves to the host; a packaging declaration"
    ),
}

BY_PATH = {entry.path: entry for entry in RATCHETS}
DEBT_PATHS = frozenset(entry.path for entry in RATCHETS if entry.kind != "declaration")
DECLARATION_PATHS = frozenset(entry.path for entry in RATCHETS if entry.kind == "declaration")


class RegistryError(ValueError):
    pass


def _json(text: str, path: str):
    try:
        return json.loads(text)
    except json.JSONDecodeError as exc:
        raise RegistryError(f"{path}: invalid JSON: {exc}") from exc


def _flatten_counts(value, prefix=""):
    out = {}
    if isinstance(value, bool):
        raise RegistryError(f"{prefix or '<root>'}: boolean is not a count")
    if isinstance(value, int):
        out[prefix] = value
    elif isinstance(value, dict):
        for key, child in value.items():
            child_prefix = f"{prefix}/{key}" if prefix else str(key)
            out.update(_flatten_counts(child, child_prefix))
    else:
        raise RegistryError(f"{prefix or '<root>'}: expected an integer or object")
    return out


def _stable_key(value):
    return json.dumps(value, sort_keys=True, separators=(",", ":"))


_CMAKE_COMMENT_OR_STRING = re.compile(r'#[^\n]*|"([^"]*)"')


def _consumer_list(text: str, path: str) -> dict[str, int]:
    """Component name -> 1. Anything outside the quoted rows of the one set()
    is refused, so no row the checker would accept goes unread here."""
    rows = [match[1] for match in _CMAKE_COMMENT_OR_STRING.finditer(text) if match[1] is not None]
    frame = "".join(_CMAKE_COMMENT_OR_STRING.sub("", text).split())
    if frame != "set(IR_SAVE_INVENTORY_CONSUMER_ALLOWLIST)":
        raise RegistryError(f"{path}: expected one set() of quoted C_Name|reason rows")
    out = {}
    for row in rows:
        match = re.fullmatch(r"(C_[A-Za-z0-9_]+)\|[^|;]+", row)
        if not match:
            raise RegistryError(f"{path}: invalid consumer row {row!r}")
        out[match[1]] = 1
    return out


def read_entries(path: str, text: str) -> dict[str, int]:
    """Normalize a registered debt file to ``key -> count``.

    Declaration files have no shrink-only interpretation and return an empty
    mapping; callers allow their rows to move in either direction.
    """
    entry = BY_PATH.get(path)
    if entry is None:
        raise RegistryError(f"unregistered ratchet baseline: {path}")
    kind = entry.kind
    if kind == "declaration":
        data = _json(text, path)
        return {
            f"{section}:{_stable_key(row)}": 1
            for section in ("entries", "twins")
            for row in data.get(section, [])
        }
    if kind == "integer-map":
        return _flatten_counts(_json(text, path))
    if kind == "object-count-map":
        data = _json(text, path)
        return {str(key): int(value["count"]) for key, value in data.items()}
    if kind == "string-lists":
        data = _json(text, path)
        return {f"{rel}\0{token}": 1 for rel, tokens in data.items() for token in tokens}
    if kind == "nested-counts":
        return _flatten_counts(_json(text, path))
    if kind == "layering":
        data = _json(text, path)
        out = {f"violation:{key}": int(value) for key, value in data.get("violations", {}).items()}
        out.update({f"orphan:{rel}": 1 for rel in data.get("orphans", [])})
        return out
    if kind == "duplicate-functions":
        rows = _json(text, path)
        out = {}
        for row in rows:
            identity = {key: value for key, value in row.items() if key != "count"}
            out[_stable_key(identity)] = int(row["count"])
        return out
    if kind == "cmake-count-list":
        match = re.search(
            r"set\s*\(\s*header_using_directive_baseline(.*?)\)", text, flags=re.DOTALL
        )
        if not match:
            raise RegistryError(f"{path}: header_using_directive_baseline set() not found")
        out = {}
        for raw in re.findall(r'"([^"\n]+)"', match.group(1)):
            rel, sep, count = raw.rpartition("=")
            if not sep or not count.isdigit():
                raise RegistryError(f"{path}: invalid count row {raw!r}")
            out[rel] = int(count)
        return out
    if kind == "line-set":
        return {
            line.strip(): 1
            for line in text.splitlines()
            if line.strip() and not line.lstrip().startswith("#")
        }
    if kind == "consumer-list":
        return _consumer_list(text, path)
    if kind == "space-count-list":
        out = {}
        for line in text.splitlines():
            if not line.strip() or line.lstrip().startswith("#"):
                continue
            key, sep, count = line.strip().rpartition(" ")
            if not sep or not count.isdigit():
                raise RegistryError(f"{path}: invalid count row {line!r}")
            out[key] = int(count)
        return out
    raise RegistryError(f"{path}: unsupported registry kind {kind}")


def lowers_only(path: str, before: str, after: str) -> tuple[bool, str]:
    old = read_entries(path, before)
    new = read_entries(path, after)
    added = sorted(set(new) - set(old))
    raised = sorted(key for key in set(new) & set(old) if new[key] > old[key])
    if added:
        return False, f"adds {added[0]}"
    if raised:
        key = raised[0]
        return False, f"raises {key}: {old[key]} -> {new[key]}"
    return True, "only lowers counts or drops entries"


def registry_paths() -> tuple[str, ...]:
    return tuple(entry.path for entry in RATCHETS)


def discover_baselines(root: Path) -> set[str]:
    found = set()
    for base in (root / "scripts", root / "cmake"):
        for pattern in ("*baseline*", "*allowlist*"):
            for path in base.rglob(pattern):
                if path.is_file() and path.suffix in (".json", ".txt", ".cmake"):
                    found.add(path.relative_to(root).as_posix())
    return found
