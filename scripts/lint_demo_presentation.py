#!/usr/bin/env python3
"""Ratchet the presentation-standard rules for every tracked creation target."""

from __future__ import annotations

import argparse
import json
import re
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
BASELINE = "scripts/lint_demo_presentation_baseline.json"
TIERS = {"showcase", "example", "fixture", "tool"}
RULES = {
    "showcase": tuple(f"R{i}" for i in range(1, 11)),
    "example": tuple(f"R{i}" for i in range(1, 12)),
    "fixture": ("R1", "R12"),
    "tool": ("R2", "R3", "R4", "R5", "R8"),
}
UNEVALUATED = {"R3", "R5", "R6", "R7", "R8", "R10"}
HARNESS_NAMES = (
    "render-verify",
    "gui-verify",
    "light-verify",
    "pipeline-verify",
    "cull-verify",
    "perf",
    "engine-tests",
    "fleet-run",
)
SOURCE_SUFFIXES = {".c", ".cc", ".cpp", ".cxx", ".h", ".hpp", ".lua"}


class LintError(RuntimeError):
    pass


def tracked_files(root: Path) -> set[str]:
    result = subprocess.run(
        ["git", "-C", str(root), "ls-files", "-z"],
        check=False,
        capture_output=True,
        text=True,
    )
    if result.returncode:
        raise LintError(result.stderr.strip() or "git ls-files failed")
    return set(result.stdout.split("\0"))


def creation_manifests(root: Path, tracked: set[str]) -> list[Path]:
    return [
        root / relative
        for relative in sorted(tracked)
        if relative.startswith(("creations/demos/", "creations/editors/", "creations/launcher/"))
        and relative.endswith("/creation.json")
        and "/test/" not in relative
    ]


def source_texts(root: Path, creation: Path, tracked: set[str]) -> list[str]:
    prefix = creation.relative_to(root).as_posix() + "/"
    texts = []
    for relative in sorted(tracked):
        if not relative.startswith(prefix) or "/test/" in relative:
            continue
        path = root / relative
        if path.suffix in SOURCE_SUFFIXES:
            texts.append(path.read_text(errors="replace"))
    return texts


def call_argument_count(text: str, opening: int) -> int:
    depth = 1
    commas = 0
    quote = ""
    escaped = False
    i = opening + 1
    while i < len(text):
        char = text[i]
        if quote:
            if escaped:
                escaped = False
            elif char == "\\":
                escaped = True
            elif char == quote:
                quote = ""
            i += 1
            continue
        if char in "\"'":
            quote = char
        elif text.startswith("//", i):
            end = text.find("\n", i + 2)
            i = len(text) if end < 0 else end
            continue
        elif text.startswith("/*", i):
            end = text.find("*/", i + 2)
            i = len(text) if end < 0 else end + 2
            continue
        elif char in "([{":
            depth += 1
        elif char in ")]}":
            depth -= 1
            if depth == 0:
                return commas + 1
        elif char == "," and depth == 1:
            commas += 1
        i += 1
    return 0


def r4_count(texts: list[str]) -> int:
    count = 0
    for text in texts:
        for match in re.finditer(r"\bcreateCommand\s*\(", text):
            if call_argument_count(text, match.end() - 1) < 8:
                count += 1
        for match in re.finditer(r"checkKeyMouseButton\s*\(([^,]+),\s*IRInput::PRESSED", text):
            if "MouseButton" not in match.group(1):
                count += 1
    return count


def effective(target: dict, manifest: dict, key: str):
    return target[key] if key in target else manifest.get(key)


def scan(root: Path) -> tuple[dict[str, dict[str, int]], list[str], dict[str, str]]:
    tracked = tracked_files(root)
    counts: dict[str, dict[str, int]] = {}
    hard_errors: list[str] = []
    locations: dict[str, str] = {}
    for manifest_path in creation_manifests(root, tracked):
        relative = manifest_path.relative_to(root).as_posix()
        try:
            manifest = json.loads(manifest_path.read_text())
        except (OSError, json.JSONDecodeError) as error:
            hard_errors.append(f"{relative}: {error}")
            continue
        creation = manifest_path.parent
        creation_r4 = r4_count(source_texts(root, creation, tracked))
        for target in manifest.get("targets", []):
            name = target.get("name", "<unnamed>")
            tier = effective(target, manifest, "tier")
            locations[name] = relative
            if tier not in TIERS:
                hard_errors.append(f"{relative}: {name}: R1 tier is missing or invalid")
                continue
            description = effective(target, manifest, "description") or ""
            sources = effective(target, manifest, "source") or []
            row: dict[str, int] = {}
            for rule in RULES[tier]:
                if rule == "R1":
                    continue
                if rule == "R2":
                    value = 0 if 80 <= len(description) <= 400 else 1
                elif rule == "R4":
                    value = creation_r4
                elif rule == "R9":
                    value = sum(
                        1
                        for source in sources
                        if not isinstance(source, dict)
                        or source.get("path") not in tracked
                        or not source.get("note")
                    )
                    if not sources:
                        value = 1
                elif rule == "R11":
                    own_prefix = creation.relative_to(root).as_posix() + "/"
                    value = (
                        0
                        if sources
                        and isinstance(sources[0], dict)
                        and sources[0].get("path", "").startswith(own_prefix)
                        else 1
                    )
                elif rule == "R12":
                    value = 0
                    if not 80 <= len(description) <= 400 or not any(
                        harness in description for harness in HARNESS_NAMES
                    ):
                        hard_errors.append(
                            f"{relative}: {name}: R12 description must be 80-400 characters "
                            "and name its harness"
                        )
                elif rule in UNEVALUATED:
                    value = 1
                else:
                    value = 1
                if value:
                    row[rule] = value
            counts[name] = row
    return counts, hard_errors, locations


def load_baseline(root: Path) -> dict[str, dict[str, int]]:
    path = root / BASELINE
    if not path.is_file():
        return {}
    try:
        data = json.loads(path.read_text())
    except (OSError, json.JSONDecodeError) as error:
        raise LintError(f"{BASELINE}: {error}") from error
    if not isinstance(data, dict):
        raise LintError(f"{BASELINE}: expected an object")
    return data


def baseline_at(root: Path, ref: str) -> dict[str, dict[str, int]] | None:
    result = subprocess.run(
        ["git", "-C", str(root), "show", f"{ref}:./{BASELINE}"],
        check=False,
        capture_output=True,
        text=True,
    )
    if result.returncode:
        return None
    try:
        return json.loads(result.stdout)
    except json.JSONDecodeError as error:
        raise LintError(f"{ref}:{BASELINE}: {error}") from error


def overages(
    counts: dict[str, dict[str, int]], baseline: dict[str, dict[str, int]]
) -> list[str]:
    errors = []
    for target, row in sorted(counts.items()):
        for rule, value in sorted(row.items()):
            budget = baseline.get(target, {}).get(rule, 0)
            if value > budget:
                errors.append(f"{target}: {rule}={value}, baseline={budget}")
    return errors


def write_baseline(
    root: Path, counts: dict[str, dict[str, int]], baseline: dict[str, dict[str, int]]
) -> int:
    raised = overages(counts, baseline) if baseline else []
    if raised:
        print("refused to raise the demo presentation baseline:", file=sys.stderr)
        for error in raised:
            print(f"  {error}", file=sys.stderr)
        return 1
    lowered = {target: row for target, row in sorted(counts.items()) if row}
    path = root / BASELINE
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(json.dumps(lowered, indent=2) + "\n")
    print(f"baseline updated: {len(lowered)} target(s) retain presentation debt")
    return 0


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--root", type=Path, default=ROOT)
    parser.add_argument("--against", metavar="REF")
    parser.add_argument("--update-baseline", action="store_true")
    parser.add_argument("--list", action="store_true")
    selection = parser.add_mutually_exclusive_group()
    selection.add_argument("--target")
    selection.add_argument("--creation")
    args = parser.parse_args(argv)
    if args.against and args.update_baseline:
        parser.error("--against does not combine with --update-baseline")
    if (args.target or args.creation) and not args.list:
        parser.error("--target and --creation require --list")
    root = args.root.resolve()
    try:
        counts, hard_errors, locations = scan(root)
        for error in hard_errors:
            print(error, file=sys.stderr)
        if hard_errors:
            return 1
        if args.list:
            selected = counts
            if args.target:
                selected = {k: v for k, v in counts.items() if k == args.target}
            elif args.creation:
                needle = args.creation.rstrip("/")
                selected = {
                    k: v
                    for k, v in counts.items()
                    if needle in locations[k] or Path(locations[k]).parent.name == needle
                }
            if not selected:
                print("no matching creation targets", file=sys.stderr)
                return 1
            for target, row in sorted(selected.items()):
                detail = " ".join(f"{rule}={value}" for rule, value in sorted(row.items()))
                print(f"{target}: {detail or 'met'}")
            return 0
        baseline = load_baseline(root)
        if args.update_baseline:
            return write_baseline(root, counts, baseline)
        budget = baseline_at(root, args.against) if args.against else baseline
        if budget is None:
            budget = baseline
        errors = overages(counts, budget)
        for error in errors:
            print(error, file=sys.stderr)
        if errors:
            return 1
        suffix = f" against {args.against}" if args.against else ""
        print(f"demo presentation: {len(counts)} target(s) within baseline{suffix}")
        return 0
    except LintError as error:
        print(f"cannot lint demo presentation: {error}", file=sys.stderr)
        return 2


if __name__ == "__main__":
    raise SystemExit(main())
