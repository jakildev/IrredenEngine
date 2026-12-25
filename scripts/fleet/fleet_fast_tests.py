#!/usr/bin/env python3
"""Run the fast fleet-test tier when the working diff is CI-covered."""

import argparse
import shutil
import subprocess
import sys
from pathlib import Path

import fleet_test_subjects

_REPO_ROOT = Path(__file__).resolve().parent.parent.parent
_WORKFLOW = ".github/workflows/fleet-tests.yml"
_RUNNER = "scripts/fleet/tests/run_all.sh"


class GateError(Exception):
    """The gate could not produce a trustworthy verdict."""


def git(root, *args):
    try:
        return subprocess.run(
            ["git", *args], cwd=root, check=True, capture_output=True, text=True,
        ).stdout
    except (OSError, subprocess.CalledProcessError) as exc:
        detail = exc.stderr.strip() if isinstance(exc, subprocess.CalledProcessError) else str(exc)
        command = f"git {' '.join(args)}"
        raise GateError(f"{command} failed: {detail or 'no diagnostic'}") from exc


def changed_paths(root, base):
    git(root, "rev-parse", "--verify", f"{base}^{{commit}}")
    merge_base = git(root, "merge-base", base, "HEAD").strip()
    if not merge_base:
        raise GateError(f"could not resolve merge-base for {base}")
    diff_output = git(
        root, "diff", "--name-only", "--no-renames", "-z", merge_base, "--"
    )
    changed = {path for path in diff_output.split("\0") if path}
    untracked = set(
        path for path in git(root, "ls-files", "--others", "--exclude-standard", "-z").split("\0")
        if path
    )
    return changed, untracked


def covered_entries(root):
    try:
        text = (root / _WORKFLOW).read_text(encoding="utf-8")
    except OSError as exc:
        raise GateError(f"cannot read {_WORKFLOW}: {exc}") from exc
    entries = fleet_test_subjects.filter_paths(text)
    if not entries:
        raise GateError(f"{_WORKFLOW} has no covered filter")
    return entries


def is_covered(path, entries):
    return any(fleet_test_subjects.filter_entry_matches(entry, path) for entry in entries)


def main(argv):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--base", default="origin/master")
    args = parser.parse_args(argv[1:])

    try:
        entries = covered_entries(_REPO_ROOT)
        changed, untracked = changed_paths(_REPO_ROOT, args.base)
        untracked_covered = sorted(path for path in untracked if is_covered(path, entries))
        if untracked_covered:
            joined = ", ".join(untracked_covered)
            raise GateError(
                f"untracked CI-covered path(s): {joined}; git add them or remove them"
            )
    except GateError as exc:
        print(f"fleet_fast_tests: no verdict: {exc}", file=sys.stderr)
        return 2

    covered = sorted(path for path in changed if is_covered(path, entries))
    if not covered:
        print("fleet_fast_tests: no CI-covered changes; fast tier not run")
        return 0

    print(
        f"fleet_fast_tests: running fast tier for {len(covered)} CI-covered path(s)",
        flush=True,
    )
    bash = shutil.which("bash") or "bash"
    try:
        return subprocess.run(
            [bash, _RUNNER, "--tier", "fast"], cwd=_REPO_ROOT, check=False,
        ).returncode
    except OSError as exc:
        print(f"fleet_fast_tests: no verdict: cannot launch runner: {exc}", file=sys.stderr)
        return 2


if __name__ == "__main__":
    sys.exit(main(sys.argv))
