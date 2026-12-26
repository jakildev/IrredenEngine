#!/usr/bin/env python3
"""Run every presentation-bound creation through its ``--help-probe``."""

from __future__ import annotations

import argparse
import json
import subprocess
import sys
from pathlib import Path

REPO = Path(__file__).resolve().parents[1]
MANIFESTS = ("creations/demos", "creations/editors", "creations/launcher")
PROBED_TIERS = {"showcase", "example", "tool"}


def manifests(root: Path) -> list[tuple[Path, dict]]:
    found: list[tuple[Path, dict]] = []
    for base in MANIFESTS:
        directory = root / base
        if not directory.exists():
            continue
        for path in directory.rglob("creation.json"):
            if "test" in path.relative_to(root).parts:
                continue
            try:
                document = json.loads(path.read_text(encoding="utf-8"))
            except (OSError, json.JSONDecodeError) as error:
                raise ValueError(f"cannot read {path.relative_to(root)}: {error}") from error
            found.append((path, document))
    return sorted(found)


def selected(root: Path, *, target: str | None, creation: str | None,
             all_targets: bool) -> list[tuple[str, str]]:
    rows: list[tuple[str, str]] = []
    for path, manifest in manifests(root):
        relative = str(path.parent.relative_to(root))
        if creation and relative != creation.rstrip("/"):
            continue
        tier = manifest.get("tier")
        for entry in manifest.get("targets", []):
            name = entry.get("name")
            effective_tier = entry.get("tier", tier)
            if not isinstance(name, str):
                continue
            if target and name != target:
                continue
            if effective_tier == "fixture":
                rows.append((name, "not probed (fixture)"))
            elif effective_tier in PROBED_TIERS:
                rows.append((name, relative))
    if not rows and (target or creation):
        raise ValueError("no matching presentation targets")
    if not all_targets and not (target or creation):
        raise ValueError("choose --target, --creation, or --all")
    return rows


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    group = parser.add_mutually_exclusive_group()
    group.add_argument("--target")
    group.add_argument("--creation")
    group.add_argument("--all", action="store_true")
    parser.add_argument("--root", type=Path, default=REPO)
    args = parser.parse_args(argv)
    try:
        rows = selected(args.root.resolve(), target=args.target, creation=args.creation,
                        all_targets=args.all)
    except ValueError as error:
        print(f"presentation-verify: {error}", file=sys.stderr)
        return 2
    failures = 0
    for target, detail in rows:
        if detail.startswith("not probed"):
            print(f"{target:32} {detail}")
            continue
        result = subprocess.run(
            [sys.executable, str(REPO / "scripts/gui-verify.py"), target, "--", "--help-probe"],
            cwd=args.root, check=False, text=True, capture_output=True,
        )
        if result.returncode:
            failures += 1
            print(f"{target:32} FAIL")
            if result.stdout:
                print(result.stdout, end="")
            if result.stderr:
                print(result.stderr, end="", file=sys.stderr)
        else:
            print(f"{target:32} PASS")
    return int(bool(failures))


if __name__ == "__main__":
    raise SystemExit(main())
