#!/usr/bin/env python3
"""Ratchet raw suite-stage construction and empty-tick systems in creations."""

from __future__ import annotations

import argparse
import json
import os
import re
import subprocess
import sys
from pathlib import Path

import ratchet_against

REPO = Path(__file__).resolve().parents[1]
BASELINE_NAME = "lint_creation_pipelines_baseline.json"
REGISTRY = "engine/prefabs/irreden/render/pipeline_suite_registry.hpp"
KINDS = ("suite_stages", "empty_ticks")
SOURCE_SUFFIXES = (".cpp", ".hpp")
STAGE_TABLE = re.compile(r"\bStageRow\s+k[A-Za-z0-9_]+\s*\[\s*\]\s*=\s*\{")
STAGE_ROW = re.compile(r"\{\s*IRSystem::([A-Z][A-Z0-9_]*)\s*,")
SUITE_CREATE = re.compile(r"\bcreateSystem\s*<\s*IRSystem::([A-Z][A-Z0-9_]*)\s*>\s*\(")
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
            1 for match in SUITE_CREATE.finditer(masked) if match.group(1) in suites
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


def _ref_texts(root: Path, ref: str, paths: list[str]) -> dict[str, str]:
    files = ratchet_against.ref_files(root, ref)
    selected = {path: files[path] for path in paths if path in files}
    blobs = ratchet_against.read_blobs(root, selected.values())
    return {path: ratchet_against.decode(blobs[oid]) for path, oid in selected.items()}


def scan_ref(
    root: Path, ref: str
) -> tuple[dict[str, dict[str, int]], dict[str, dict[str, int]], bool]:
    try:
        files = ratchet_against.ref_files(root, ref)
        source_paths = sorted(
            path
            for path in files
            if path.startswith("creations/") and path.endswith(SOURCE_SUFFIXES)
        )
        texts = _ref_texts(root, ref, source_paths + [REGISTRY])
        suites = stage_names(texts[REGISTRY])
        counts = {path: count_text(texts[path], suites) for path in source_paths}
        baseline_text = ratchet_against.ref_text(root, ref, f"scripts/{BASELINE_NAME}")
    except (KeyError, ratchet_against.RefError, LintError) as error:
        raise LintError(str(error)) from error
    return (
        counts,
        parse_baseline(baseline_text) if baseline_text is not None else {},
        baseline_text is not None,
    )


def parse_baseline(text: str) -> dict[str, dict[str, int]]:
    try:
        data = json.loads(text)
    except json.JSONDecodeError as error:
        raise LintError(f"invalid baseline: {error}") from error
    if not isinstance(data, dict):
        raise LintError("baseline must be an object")
    parsed: dict[str, dict[str, int]] = {}
    for path, row in data.items():
        if not isinstance(path, str) or not isinstance(row, dict):
            raise LintError("baseline entries must map paths to objects")
        if set(row) != set(KINDS) or any(
            type(row[kind]) is not int or row[kind] < 0 for kind in KINDS
        ):
            raise LintError(f"invalid baseline entry for {path}")
        parsed[path] = {kind: row[kind] for kind in KINDS}
    return parsed


def load_baseline(root: Path) -> dict[str, dict[str, int]]:
    path = root / "scripts" / BASELINE_NAME
    if not path.exists():
        return {}
    try:
        return parse_baseline(path.read_text())
    except OSError as error:
        raise LintError(f"{path}: {error}") from error


def budget(baseline: dict[str, dict[str, int]], path: str, kind: str) -> int:
    return baseline.get(path, {}).get(kind, 0)


def finding(path: str, counts: dict[str, int], baseline: dict[str, dict[str, int]]) -> str:
    details = [
        f"{kind} {counts[kind]}, budget {budget(baseline, path, kind)}"
        for kind in KINDS
        if counts[kind] > budget(baseline, path, kind)
    ]
    return f"{path}: {'; '.join(details)}"


def offenders(counts: dict[str, dict[str, int]], baseline: dict[str, dict[str, int]]) -> list[str]:
    return [
        path
        for path in sorted(counts)
        if any(counts[path][kind] > budget(baseline, path, kind) for kind in KINDS)
    ]


def report_flat(counts: dict[str, dict[str, int]], baseline: dict[str, dict[str, int]]) -> int:
    failed = offenders(counts, baseline)
    if not failed:
        print(f"ok: {len(counts)} tracked creation C++ file(s) within pipeline budgets")
        return 0
    for path in failed:
        print(finding(path, counts[path], baseline))
    print(
        "creation pipeline budget exceeded; adopt the suites/createFrameSystem or hand-edit "
        f"scripts/{BASELINE_NAME} for reviewer-visible debt",
        file=sys.stderr,
    )
    return 1


def report_against(
    counts: dict[str, dict[str, int]],
    baseline: dict[str, dict[str, int]],
    base_counts: dict[str, dict[str, int]],
    base_baseline: dict[str, dict[str, int]],
    base_has_baseline: bool,
) -> int:
    raised = []
    if base_has_baseline:
        for path, row in sorted(baseline.items()):
            for kind in KINDS:
                before = budget(base_baseline, path, kind)
                if row[kind] > before:
                    raised.append(f"budget raised: {path}: {kind} {before} -> {row[kind]}")
    for line in raised:
        print(line)

    introduced, inherited = [], []
    tight = (os.environ.get("RATCHET_TIGHT_BASE") == "1"
             and os.environ.get("RATCHET_ALLOW_BASELINE_RAISE") != "1")
    for path in sorted(counts):
        is_introduced = False
        is_offender = False
        for kind in KINDS:
            head_budget = budget(baseline, path, kind)
            base_count = base_counts.get(path, {}).get(kind, 0)
            base_budget = budget(base_baseline, path, kind)
            if tight:
                head_budget = min(head_budget, base_count, base_budget)
            excess = counts[path][kind] - head_budget
            if excess <= 0:
                continue
            is_offender = True
            prior = max(
                base_count - base_budget,
                0,
            )
            is_introduced = is_introduced or excess > prior
        if is_offender:
            (introduced if is_introduced else inherited).append(path)
    if introduced or inherited:
        print("introduced:")
        for path in introduced:
            line = finding(path, counts[path], baseline)
            print(line)
            print(f"::error file={path}::{line}")
        print("inherited:")
        for path in inherited:
            print(finding(path, counts[path], baseline))
    else:
        print(f"ok: {len(counts)} tracked creation C++ file(s) within pipeline budgets")
    return 1 if introduced else 0


def update_baseline(
    root: Path,
    counts: dict[str, dict[str, int]],
    baseline: dict[str, dict[str, int]],
) -> int:
    raised = []
    for path, row in sorted(counts.items()):
        for kind in KINDS:
            if row[kind] > budget(baseline, path, kind):
                raised.append((path, kind, budget(baseline, path, kind), row[kind]))
    if raised:
        print("refused to raise the pipeline baseline:", file=sys.stderr)
        for path, kind, before, after in raised:
            print(f"  {path}: {kind} {before} -> {after}", file=sys.stderr)
        return 1
    lowered = {
        path: {kind: row[kind] for kind in KINDS}
        for path, row in sorted(counts.items())
        if any(row[kind] for kind in KINDS)
    }
    (root / "scripts" / BASELINE_NAME).write_text(json.dumps(lowered, indent=1) + "\n")
    print(f"baseline updated: {len(lowered)} file(s) retain pipeline debt")
    return 0


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--root", type=Path, default=REPO)
    parser.add_argument("--against", metavar="REF")
    parser.add_argument("--update-baseline", action="store_true")
    args = parser.parse_args(argv)
    if args.against and args.update_baseline:
        parser.error("--against does not combine with --update-baseline")
    root = args.root.resolve()
    try:
        counts = scan_tree(root)
        baseline = load_baseline(root)
        if args.update_baseline:
            return update_baseline(root, counts, baseline)
        if args.against:
            base_counts, base_baseline, base_has_baseline = scan_ref(root, args.against)
            return report_against(counts, baseline, base_counts, base_baseline, base_has_baseline)
        return report_flat(counts, baseline)
    except (LintError, ratchet_against.RefError) as error:
        print(f"cannot lint creation pipelines: {error}", file=sys.stderr)
        return 2


if __name__ == "__main__":
    raise SystemExit(main())
