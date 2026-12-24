#!/usr/bin/env python3
"""Normalize personal home paths in text prepared for the repository."""

import argparse
import re
import subprocess
import sys
from pathlib import Path

PATH_BOUNDARY = r"(?:(?<=-I)|(?<![A-Za-z0-9_$/<>]))"
ACCOUNT = r"(?P<account><[^>\r\n]+>|[A-Za-z0-9_][^/\\\s\"'<>]*)"
HOME_PATTERNS = (
    re.compile(PATH_BOUNDARY + r"(?P<prefix>/Users/)" + ACCOUNT + r"(?P<sep>/)"),
    re.compile(PATH_BOUNDARY + r"(?P<prefix>/home/)" + ACCOUNT + r"(?P<sep>/)"),
    re.compile(PATH_BOUNDARY + r"(?i:(?P<prefix>[a-z]:[\\/]+Users[\\/]+))" + ACCOUNT
               + r"(?P<sep>[\\/]+)"),
    re.compile(PATH_BOUNDARY + r"(?i:(?P<prefix>/[a-z]/Users/))" + ACCOUNT
               + r"(?P<sep>/)"),
)
HOSTED_RUNNER_ACCOUNTS = {"runner", "runneradmin"}
POSIX_CHECKOUT_ROOT = re.compile(
    r"(?i)(?P<root>(?:[^/\\\s\"']+/)*IrredenEngine"
    r"(?:/\.claude/worktrees/[^/\\\s\"']+)?)(?:(?P<sep>/)(?=[^/\\\s\"']))?"
)
WINDOWS_CHECKOUT_ROOT = re.compile(
    r"(?i)(?P<root>(?:[^/\\\s\"']+[\\/]+)*IrredenEngine"
    r"(?:[\\/]+\.claude[\\/]+worktrees[\\/]+[^/\\\s\"']+)?)"
    r"(?:(?P<sep>[\\/]+)(?=[^/\\\s\"']))?"
)
SELF_HOSTING_PATHS = {
    "scripts/portable_paths.py",
    "scripts/lint_home_paths.py",
    "scripts/tests/test_lint_home_paths.py",
}


def allowed_account(account):
    """Whether an account component is portable by construction."""
    return ((account.startswith("<") and account.endswith(">"))
            or account.casefold() in HOSTED_RUNNER_ACCOUNTS)


def iter_home_matches(text):
    """Yield non-allowlisted home-path prefix matches in source order."""
    matches = []
    for pattern in HOME_PATTERNS:
        matches.extend(match for match in pattern.finditer(text)
                       if not allowed_account(match.group("account")))
    yield from sorted(matches, key=lambda match: (match.start(), match.end()))


def neutralize_text(text):
    """Replace personal home prefixes, preferring checkout-relative tokens."""
    out = []
    cursor = 0
    for match in iter_home_matches(text):
        if match.start() < cursor:
            continue
        out.append(text[cursor:match.start()])
        windows = len(match.group("prefix")) > 1 and match.group("prefix")[1] == ":"
        checkout_pattern = WINDOWS_CHECKOUT_ROOT if windows else POSIX_CHECKOUT_ROOT
        checkout = checkout_pattern.match(text, match.end())
        if checkout:
            out.append("<worktree>" + ("/" if checkout.group("sep") else ""))
            cursor = checkout.end()
        else:
            out.append("<home>/")
            cursor = match.end()
    out.append(text[cursor:])
    return "".join(out)


def neutralize_value(value):
    """Return nested JSON-like data with every string made portable."""
    if isinstance(value, str):
        return neutralize_text(value)
    if isinstance(value, list):
        return [neutralize_value(item) for item in value]
    if isinstance(value, tuple):
        return tuple(neutralize_value(item) for item in value)
    if isinstance(value, dict):
        return {key: neutralize_value(item) for key, item in value.items()}
    return value


def tracked_files(root):
    result = subprocess.run(
        ["git", "-C", str(root), "ls-files", "-z"],
        check=True,
        capture_output=True,
    )
    for raw in result.stdout.split(b"\0"):
        if not raw:
            continue
        rel = raw.decode(errors="surrogateescape")
        if rel not in SELF_HOSTING_PATHS:
            yield root / rel


def input_files(paths):
    for path in paths:
        if path.is_symlink():
            continue
        if path.is_dir():
            yield from (candidate for candidate in path.rglob("*")
                        if candidate.is_file() and not candidate.is_symlink())
        elif path.is_file():
            yield path


def normalize_file(path):
    data = path.read_bytes()
    if b"\0" in data:
        return False
    text = data.decode(errors="surrogateescape")
    normalized = neutralize_text(text)
    if normalized == text:
        return False
    path.write_bytes(normalized.encode(errors="surrogateescape"))
    return True


def main(argv):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--in-place", action="store_true",
                        help="rewrite text files instead of printing one input")
    parser.add_argument("--tracked", action="store_true",
                        help="process every tracked regular text file")
    parser.add_argument("paths", nargs="*", type=Path)
    args = parser.parse_args(argv)
    root = Path.cwd()
    files = list(tracked_files(root) if args.tracked else input_files(args.paths))
    if args.in_place:
        changed = sum(normalize_file(path) for path in files)
        print(f"normalized {changed} text file(s)")
        return 0
    if len(files) != 1:
        parser.error("printing requires exactly one input file")
    data = files[0].read_bytes()
    if b"\0" in data:
        parser.error(f"{files[0]} is not text")
    sys.stdout.write(neutralize_text(data.decode(errors="surrogateescape")))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
