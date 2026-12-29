#!/usr/bin/env python3
"""Reject raw suite-stage construction and empty-tick systems in creations.

Every tracked creation C++ file has a budget of zero. The baseline file is a
registered ratchet that admits nothing; its entries are only reported.
"""

from __future__ import annotations

import argparse
import json
import re
import subprocess
import sys
from pathlib import Path

REPO = Path(__file__).resolve().parents[1]
BASELINE_NAME = "lint_creation_pipelines_baseline.json"
REGISTRY = "engine/prefabs/irreden/render/pipeline_suite_registry.hpp"
KINDS = ("suite_stages", "empty_ticks")
SOURCE_SUFFIXES = (".cpp", ".hpp")
STAGE_TABLE = re.compile(r"\bStageRow\s+k[A-Za-z0-9_]+\s*\[\s*\]\s*=\s*\{")
STAGE_ROW = re.compile(r"\{\s*IRSystem::([A-Z][A-Z0-9_]*)\s*,")
SUITE_STAGE_ARGUMENT = r"\s*<\s*(?:IRSystem\s*::\s*)?([A-Z][A-Z0-9_]*)\s*>"
SUITE_CREATE_PATTERNS = (
    re.compile(rf"\bcreateSystem{SUITE_STAGE_ARGUMENT}\s*\("),
    re.compile(rf"\bSystem{SUITE_STAGE_ARGUMENT}\s*::\s*create\s*\("),
)
CREATE_START = re.compile(r"\bcreateSystem\s*<")
LAMBDA_START = re.compile(
    r"\[[^\]\n]*\]\s*(?:\([^)]*\))?\s*"
    r"(?:(?:mutable|constexpr|consteval|noexcept)\s*)*"
    r"(?:->\s*[^\{]+)?\s*\{",
    re.DOTALL,
)


class LintError(Exception):
    """The tree, baseline, or registry could not be read."""


def git(root: Path, *args: str, stdin: bytes | None = None) -> bytes:
    try:
        return subprocess.run(
            ["git", "-C", str(root), *args],
            input=stdin,
            capture_output=True,
            check=True,
        ).stdout
    except subprocess.CalledProcessError as error:
        message = error.stderr.decode(errors="replace").strip()
        raise LintError(message or f"git {' '.join(args)} failed") from error


def tracked_sources(root: Path) -> list[str]:
    output = git(root, "ls-files", "-z", "--", "creations").decode(errors="replace")
    return [
        relative
        for relative in output.split("\0")
        if relative.endswith(SOURCE_SUFFIXES) and (root / relative).is_file()
    ]


def _matching(text: str, start: int, opening: str, closing: str) -> int | None:
    depth = 0
    for index in range(start, len(text)):
        if text[index] == opening:
            depth += 1
        elif text[index] == closing:
            depth -= 1
            if depth == 0:
                return index
    return None


def mask_comments_and_literals(text: str) -> str:
    """Replace comments and literal contents with spaces, preserving newlines."""
    masked = list(text)
    index = 0
    while index < len(text):
        if text.startswith("//", index):
            end = text.find("\n", index + 2)
            end = len(text) if end < 0 else end
        elif text.startswith("/*", index):
            found = text.find("*/", index + 2)
            end = len(text) if found < 0 else found + 2
        elif text[index] in ('"', "'"):
            quote = text[index]
            end = index + 1
            while end < len(text):
                if text[end] == "\\":
                    end += 2
                    continue
                end += 1
                if text[end - 1] == quote:
                    break
        elif text.startswith('R"', index):
            delimiter_end = text.find("(", index + 2)
            if delimiter_end < 0:
                end = len(text)
            else:
                delimiter = text[index + 2 : delimiter_end]
                found = text.find(")" + delimiter + '"', delimiter_end + 1)
                end = len(text) if found < 0 else found + len(delimiter) + 2
        else:
            index += 1
            continue
        for position in range(index, end):
            if masked[position] != "\n":
                masked[position] = " "
        index = end
    return "".join(masked)


def stage_names(registry_text: str) -> set[str]:
    names: set[str] = set()
    masked = mask_comments_and_literals(registry_text)
    for table in STAGE_TABLE.finditer(masked):
        body_end = _matching(masked, table.end() - 1, "{", "}")
        if body_end is None:
            raise LintError("unterminated StageRow suite table")
        names.update(STAGE_ROW.findall(masked[table.end() : body_end]))
    if not names:
        raise LintError(f"no StageRow suite rows found in {REGISTRY}")
    return names


def count_empty_ticks(source_text: str) -> int:
    masked = mask_comments_and_literals(source_text)
    count = 0
    for call in CREATE_START.finditer(masked):
        template_end = _matching(masked, call.end() - 1, "<", ">")
        if template_end is None:
            continue
        position = template_end + 1
        while position < len(masked) and masked[position].isspace():
            position += 1
        if position >= len(masked) or masked[position] != "(":
            continue
        call_end = _matching(masked, position, "(", ")")
        if call_end is None:
            continue
        tick = LAMBDA_START.search(masked, position + 1, call_end)
        if tick is None:
            continue
        tick_end = _matching(masked, tick.end() - 1, "{", "}")
        if (
            tick_end is not None
            and tick_end < call_end
            and not masked[tick.end() : tick_end].strip()
        ):
            count += 1
    return count


def count_text(source_text: str, suites: set[str]) -> dict[str, int]:
    masked = mask_comments_and_literals(source_text)
    return {
        "suite_stages": sum(
            1
            for pattern in SUITE_CREATE_PATTERNS
            for match in pattern.finditer(masked)
            if match.group(1) in suites
        ),
        "empty_ticks": count_empty_ticks(source_text),
    }


def scan_tree(root: Path) -> dict[str, dict[str, int]]:
    try:
        suites = stage_names((root / REGISTRY).read_text(errors="replace"))
    except OSError as error:
        raise LintError(f"{REGISTRY}: {error}") from error
    return {
        relative: count_text((root / relative).read_text(errors="replace"), suites)
        for relative in tracked_sources(root)
    }


def leftover_entries(root: Path) -> list[str]:
    path = root / "scripts" / BASELINE_NAME
    if not path.exists():
        return []
    try:
        data = json.loads(path.read_text())
    except (OSError, json.JSONDecodeError) as error:
        raise LintError(f"{path}: {error}") from error
    if not isinstance(data, dict):
        raise LintError(f"{path}: baseline must be an object")
    return sorted(data)


def findings(counts: dict[str, dict[str, int]]) -> list[str]:
    lines = []
    for path, row in sorted(counts.items()):
        details = [f"{kind} {row[kind]}, budget 0" for kind in KINDS if row[kind]]
        if details:
            lines.append(f"{path}: {'; '.join(details)}")
    return lines


def report(counts: dict[str, dict[str, int]], leftovers: list[str]) -> int:
    for path in leftovers:
        print(
            f"notice: {path}: entry in scripts/{BASELINE_NAME} admits nothing; "
            "the master-side ratchet step drops it"
        )
    failed = findings(counts)
    if not failed:
        print(f"ok: {len(counts)} tracked creation C++ file(s) within pipeline budgets")
        return 0
    for line in failed:
        print(line)
    print(
        "creation pipeline budget exceeded; compose the stage through its suite "
        "or use createFrameSystem",
        file=sys.stderr,
    )
    return 1


def update_baseline(root: Path, counts: dict[str, dict[str, int]]) -> int:
    failed = findings(counts)
    if failed:
        print("refused to empty the pipeline baseline over a failing tree:", file=sys.stderr)
        for line in failed:
            print(f"  {line}", file=sys.stderr)
        return 1
    (root / "scripts" / BASELINE_NAME).write_text("{}\n")
    print("baseline emptied")
    return 0


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--root", type=Path, default=REPO)
    parser.add_argument(
        "--against",
        metavar="REF",
        help="accepted for the ratchet workflow; budgets are zero, so REF is not read",
    )
    parser.add_argument("--update-baseline", action="store_true")
    args = parser.parse_args(argv)
    if args.against and args.update_baseline:
        parser.error("--against does not combine with --update-baseline")
    root = args.root.resolve()
    try:
        counts = scan_tree(root)
        if args.update_baseline:
            return update_baseline(root, counts)
        return report(counts, leftover_entries(root))
    except LintError as error:
        print(f"cannot lint creation pipelines: {error}", file=sys.stderr)
        return 2


if __name__ == "__main__":
    raise SystemExit(main())
