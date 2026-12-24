#!/usr/bin/env python3
"""Ratchet the tracked creations toward the demo presentation standard."""

from __future__ import annotations

import argparse
import json
import re
import subprocess
import sys
from pathlib import Path

import ratchet_against

REPO = Path(__file__).resolve().parents[1]
BASELINE_NAME = "lint_demo_presentation_baseline.json"
TIERS = {"showcase", "example", "fixture", "tool"}
RULES = {
    "showcase": tuple(f"R{number}" for number in range(2, 11)),
    "example": tuple(f"R{number}" for number in range(2, 12)),
    "fixture": (),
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
SOURCE_SUFFIXES = (".cpp", ".hpp", ".h", ".lua")
POLLED_KEY = re.compile(
    r"\bcheckKeyMouseButton\s*\(\s*IRInput::kKeyButton[A-Za-z0-9_]*\s*,"
    r"\s*IRInput::PRESSED\s*\)"
)
UNNAMED_COMMAND = re.compile(r"\bIRCommand::createCommand\s*\(")


class LintError(Exception):
    """The tree, baseline, or reference could not be read."""


def git_files(root: Path) -> list[str]:
    result = subprocess.run(
        ["git", "-C", str(root), "ls-files", "-z"],
        check=False,
        capture_output=True,
        text=True,
    )
    if result.returncode:
        raise LintError(result.stderr.strip() or "git ls-files failed")
    return [path for path in result.stdout.split("\0") if path]


def manifest_paths(paths: set[str]) -> list[str]:
    selected = []
    for path in paths:
        parts = Path(path).parts
        if len(parts) == 4 and parts[:2] == ("creations", "demos") and parts[-1] == "creation.json":
            selected.append(path)
        elif path in {
            "creations/editors/font_maker/creation.json",
            "creations/editors/voxel_editor/creation.json",
            "creations/launcher/creation.json",
        }:
            selected.append(path)
    return sorted(selected)


def current_texts(root: Path) -> dict[str, str]:
    paths = set(git_files(root))
    selected = set(manifest_paths(paths))
    for manifest in selected.copy():
        prefix = str(Path(manifest).parent) + "/"
        selected.update(
            path
            for path in paths
            if path.startswith(prefix) and path.endswith(SOURCE_SUFFIXES) and "/test/" not in path
        )
    texts = {path: (root / path).read_text(errors="replace") for path in selected}
    for path in paths:
        texts.setdefault(path, "")
    return texts


def effective(target: dict, manifest: dict, key: str, default):
    return target[key] if key in target else manifest.get(key, default)


def source_text(manifest_path: str, texts: dict[str, str]) -> str:
    prefix = str(Path(manifest_path).parent) + "/"
    return "\n".join(
        text
        for path, text in texts.items()
        if path.startswith(prefix) and path.endswith(SOURCE_SUFFIXES)
    )


def r4_count(text: str) -> int:
    return len(UNNAMED_COMMAND.findall(text)) + len(POLLED_KEY.findall(text))


def source_count(sources: object, tracked: set[str]) -> int:
    if not isinstance(sources, list) or not 1 <= len(sources) <= 3:
        return 1
    for entry in sources:
        if (
            not isinstance(entry, dict)
            or not isinstance(entry.get("path"), str)
            or entry["path"] not in tracked
            or not isinstance(entry.get("note"), str)
            or not entry["note"]
        ):
            return 1
    return 0


def scan(texts: dict[str, str]) -> tuple[dict[str, dict[str, int]], list[str], dict[str, str]]:
    tracked = set(texts)
    counts: dict[str, dict[str, int]] = {}
    hard_failures: list[str] = []
    target_creations: dict[str, str] = {}
    for manifest_path in manifest_paths(set(texts)):
        try:
            manifest = json.loads(texts[manifest_path])
        except json.JSONDecodeError as error:
            raise LintError(f"{manifest_path}: {error}") from error
        creation = str(Path(manifest_path).parent)
        static_r4 = r4_count(source_text(manifest_path, texts))
        for target in manifest.get("targets", []):
            name = target.get("name", "<unnamed>")
            tier = effective(target, manifest, "tier", None)
            target_creations[name] = creation
            if tier not in TIERS:
                hard_failures.append(f"{name}: R1 tier is not declared")
                continue
            description = effective(target, manifest, "description", "")
            sources = effective(target, manifest, "source", [])
            if tier == "fixture":
                if not (
                    isinstance(description, str)
                    and 80 <= len(description) <= 400
                    and any(harness in description for harness in HARNESS_NAMES)
                ):
                    hard_failures.append(
                        f"{name}: R12 description must be 80-400 characters and name its harness"
                    )
                counts[name] = {}
                continue
            row: dict[str, int] = {}
            for rule in RULES[tier]:
                if rule in UNEVALUATED:
                    row[rule] = 1
                elif rule == "R2":
                    valid_length = (
                        isinstance(description, str) and 80 <= len(description) <= 400
                    )
                    row[rule] = int(not valid_length)
                elif rule == "R4":
                    row[rule] = static_r4
                elif rule == "R9":
                    row[rule] = source_count(sources, tracked)
                elif rule == "R11":
                    missing = source_count(sources, tracked)
                    first = sources[0]["path"] if not missing else ""
                    row[rule] = int(missing or not first.startswith(creation + "/"))
            counts[name] = {rule: value for rule, value in row.items() if value > 0}
    return counts, hard_failures, target_creations


def parse_baseline(text: str) -> dict[str, dict[str, int]]:
    try:
        data = json.loads(text)
    except json.JSONDecodeError as error:
        raise LintError(f"invalid baseline: {error}") from error
    if not isinstance(data, dict):
        raise LintError("baseline must be an object")
    for target, row in data.items():
        if not isinstance(target, str) or not isinstance(row, dict):
            raise LintError("baseline entries must map target names to objects")
        for rule, count in row.items():
            if not re.fullmatch(r"R(?:[2-9]|1[01])", rule) or type(count) is not int or count <= 0:
                raise LintError(f"invalid baseline entry {target}/{rule}")
    return data


def load_baseline(root: Path) -> tuple[dict[str, dict[str, int]], bool]:
    path = root / "scripts" / BASELINE_NAME
    if not path.exists():
        return {}, False
    return parse_baseline(path.read_text()), True


def failures(
    counts: dict[str, dict[str, int]], baseline: dict[str, dict[str, int]]
) -> list[str]:
    result = []
    for target, row in sorted(counts.items()):
        for rule, count in sorted(row.items()):
            budget = baseline.get(target, {}).get(rule, 0)
            if count > budget:
                result.append(f"{target}: {rule}={count}, budget={budget}")
    return result


def report_flat(
    counts: dict[str, dict[str, int]], hard: list[str], baseline: dict[str, dict[str, int]]
) -> int:
    for line in hard:
        print(line)
    exceeded = failures(counts, baseline)
    for line in exceeded:
        print(line)
    if hard or exceeded:
        return 1
    print(f"demo presentation: {len(counts)} target(s) within rule budgets")
    return 0


def report_against(
    root: Path,
    ref: str,
    counts: dict[str, dict[str, int]],
    hard: list[str],
    baseline: dict[str, dict[str, int]],
) -> int:
    baseline_text = ratchet_against.ref_text(root, ref, f"scripts/{BASELINE_NAME}")
    raised: list[str] = []
    if baseline_text is not None:
        base = parse_baseline(baseline_text)
        for target, row in sorted(baseline.items()):
            for rule, count in sorted(row.items()):
                before = base.get(target, {}).get(rule, 0)
                if count > before:
                    raised.append(f"baseline raises {target}/{rule}: {before} -> {count}")
    for line in raised:
        print(line)
    return 1 if report_flat(counts, hard, baseline) or raised else 0


def update_baseline(
    root: Path,
    counts: dict[str, dict[str, int]],
    baseline: dict[str, dict[str, int]],
    existed: bool,
) -> int:
    if existed:
        raised = failures(counts, baseline)
        if raised:
            print("refused to raise the demo presentation baseline:", file=sys.stderr)
            for line in raised:
                print(f"  {line}", file=sys.stderr)
            return 1
    lowered = {
        target: row
        for target, row in sorted(counts.items())
        if row
    }
    (root / "scripts" / BASELINE_NAME).write_text(json.dumps(lowered, indent=2) + "\n")
    print(f"baseline updated: {len(lowered)} target(s) retain presentation debt")
    return 0


def list_targets(
    counts: dict[str, dict[str, int]],
    hard: list[str],
    creations: dict[str, str],
    target: str | None,
    creation: str | None,
) -> int:
    hard_targets = {line.split(":", maxsplit=1)[0] for line in hard}
    names = sorted(counts)
    if target:
        names = [name for name in names if name == target]
    if creation:
        normalized = creation.rstrip("/")
        names = [name for name in names if creations[name] == normalized]
    if not names:
        print("no matching presentation targets", file=sys.stderr)
        return 2
    for name in names:
        row = counts[name]
        details = " ".join(f"{rule}={count}" for rule, count in sorted(row.items()))
        if name in hard_targets:
            details = "hard-failure" + (f" {details}" if details else "")
        print(f"{name}: {details or 'met'}")
    return 0


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--root", type=Path, default=REPO)
    parser.add_argument("--against", metavar="REF")
    parser.add_argument("--update-baseline", action="store_true")
    parser.add_argument("--list", action="store_true")
    group = parser.add_mutually_exclusive_group()
    group.add_argument("--target")
    group.add_argument("--creation")
    args = parser.parse_args(argv)
    if args.against and args.update_baseline:
        parser.error("--against does not combine with --update-baseline")
    if (args.target or args.creation) and not args.list:
        parser.error("--target and --creation require --list")
    root = args.root.resolve()
    try:
        texts = current_texts(root)
        counts, hard, creations = scan(texts)
        baseline, existed = load_baseline(root)
        if args.list:
            return list_targets(counts, hard, creations, args.target, args.creation)
        if args.update_baseline:
            if hard:
                for line in hard:
                    print(line, file=sys.stderr)
                return 1
            return update_baseline(root, counts, baseline, existed)
        if args.against:
            return report_against(root, args.against, counts, hard, baseline)
        return report_flat(counts, hard, baseline)
    except (LintError, OSError, ratchet_against.RefError) as error:
        print(f"cannot lint demo presentation: {error}", file=sys.stderr)
        return 2


if __name__ == "__main__":
    raise SystemExit(main())
