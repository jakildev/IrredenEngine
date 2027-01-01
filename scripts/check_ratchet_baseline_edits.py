#!/usr/bin/env python3
"""Grade baseline edits using the default branch's canonical registry."""

from __future__ import annotations

import argparse
import ast
import json
import subprocess
import sys
from dataclasses import dataclass
from pathlib import Path

import ratchet_registry


class EditError(RuntimeError):
    pass


def git(root: Path, *args: str, check=True) -> str:
    proc = subprocess.run(
        ["git", "-C", str(root), *args], capture_output=True, text=True, check=False
    )
    if check and proc.returncode:
        raise EditError(proc.stderr.strip() or f"git {' '.join(args)} failed")
    return proc.stdout


def blob(root: Path, rev: str, path: str) -> str | None:
    proc = subprocess.run(
        ["git", "-C", str(root), "show", f"{rev}:./{path}"],
        capture_output=True,
        text=True,
        check=False,
    )
    if proc.returncode == 0:
        return proc.stdout
    return None


def has_ungraded_edits(root: Path, head: str) -> bool:
    """True when `head` is the checkout and tracked files differ from it."""
    graded = git(root, "rev-parse", f"{head}^{{commit}}")
    if graded != git(root, "rev-parse", "HEAD", check=False):
        return False
    return bool(git(root, "status", "--porcelain", "--untracked-files=no", check=False))


def registry_paths_at(root: Path, ref: str) -> tuple[set[str], set[str]]:
    text = blob(root, ref, "scripts/ratchet_registry.py")
    if text is None:
        return set(ratchet_registry.registry_paths()), set(ratchet_registry.LEFT_OUT)
    try:
        tree = ast.parse(text)
    except SyntaxError as error:
        raise EditError(f"cannot parse ratchet registry at {ref}: {error}") from error
    registered: set[str] = set()
    left_out: set[str] = set()
    for node in ast.walk(tree):
        if (
            isinstance(node, ast.Call)
            and isinstance(node.func, ast.Name)
            and node.func.id == "Ratchet"
            and node.args
            and isinstance(node.args[0], ast.Constant)
            and isinstance(node.args[0].value, str)
        ):
            registered.add(node.args[0].value)
        if isinstance(node, ast.Assign) and any(
            isinstance(target, ast.Name) and target.id == "LEFT_OUT" for target in node.targets
        ):
            if isinstance(node.value, ast.Dict):
                left_out.update(
                    key.value
                    for key in node.value.keys
                    if isinstance(key, ast.Constant) and isinstance(key.value, str)
                )
    if not registered:
        raise EditError(f"ratchet registry at {ref} contains no Ratchet rows")
    return registered, left_out


@dataclass(frozen=True)
class Verdict:
    ok: bool
    reason: str
    restore: str = ""


def grade(
    root: Path, head: str, base_ref: str, master_ref: str, allow_raise: bool = False
) -> Verdict:
    base = git(root, "merge-base", head, base_ref).strip()
    master_base = git(root, "merge-base", head, master_ref).strip()
    registered, left_out_at_master = registry_paths_at(root, master_ref)
    changed = set(git(root, "diff", "--name-only", base, head).splitlines())
    changed_master = set(git(root, "diff", "--name-only", master_base, head).splitlines())
    edited = sorted(path for path in registered if path in changed and path in changed_master)
    left_out = sorted(
        path for path in left_out_at_master if path in changed and path in changed_master
    )
    if not edited and not left_out:
        return Verdict(True, "no registered ratchet baseline edited")
    if allow_raise:
        return Verdict(True, "human:baseline-raise permits the baseline edit")

    restore_paths = edited + left_out
    restore = "git restore --source %s -- %s" % (
        base,
        " ".join(json.dumps(path) for path in restore_paths),
    )
    for path in left_out:
        before = blob(root, base, path) or ""
        after = blob(root, head, path) or ""
        before_rows = {line for line in before.splitlines() if line.strip()}
        after_rows = {line for line in after.splitlines() if line.strip()}
        if after_rows - before_rows:
            return Verdict(False, f"{path} adds a left-out baseline row", restore)

    debt = [path for path in edited if path in ratchet_registry.DEBT_PATHS]
    if not debt:
        return Verdict(True, "declaration baseline edits are reviewed as declarations")
    if changed != set(edited):
        return Verdict(
            False,
            "an ordinary PR cannot edit a ratchet debt baseline; baselines are tightened on master",
            restore,
        )
    for path in debt:
        before = blob(root, base, path)
        after = blob(root, head, path)
        if before is None:
            continue
        if after is None:
            continue
        ok, reason = ratchet_registry.lowers_only(path, before, after)
        if not ok:
            return Verdict(False, f"{path} {reason}; tightening PRs only lower", restore)
    return Verdict(True, "baseline-only change only lowers counts or drops entries")


def main(argv=None):
    parser = argparse.ArgumentParser()
    parser.add_argument("--root", type=Path, default=Path(__file__).resolve().parent.parent)
    parser.add_argument("--head", default="HEAD")
    parser.add_argument("--base", required=True)
    parser.add_argument("--master", default="origin/master")
    parser.add_argument("--allow-baseline-raise", action="store_true")
    parser.add_argument("--json", action="store_true")
    args = parser.parse_args(argv)
    try:
        verdict = grade(args.root, args.head, args.base, args.master, args.allow_baseline_raise)
        if has_ungraded_edits(args.root, args.head):
            print(
                "baseline-edits: warning: uncommitted changes to tracked files are not "
                "graded; this verdict covers the committed HEAD only",
                file=sys.stderr,
            )
    except (EditError, ratchet_registry.RegistryError) as exc:
        print(f"baseline-edits: unreadable: {exc}", file=sys.stderr)
        return 2
    payload = {"ok": verdict.ok, "reason": verdict.reason, "restore": verdict.restore}
    if args.json:
        print(json.dumps(payload, sort_keys=True))
    else:
        print(f"baseline-edits: {'ok' if verdict.ok else 'failed'}: {verdict.reason}")
        if verdict.restore:
            print(f"restore with: {verdict.restore}")
    return 0 if verdict.ok else 1


if __name__ == "__main__":
    sys.exit(main())
