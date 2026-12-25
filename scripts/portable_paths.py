#!/usr/bin/env python3
"""Normalize personal home paths in text prepared for the repository."""

import argparse
import re
import subprocess
import sys
from pathlib import Path

PATH_BOUNDARY = (
    r"(?:(?<=-I)|(?<=-L)|(?<=file://)|(?<=\\n)|"
    r"(?<![A-Za-z0-9_$/<>]))"
)
PLACEHOLDER_ACCOUNT = r"<[^>\r\n]+>"
SIMPLE_ACCOUNT = r"[A-Za-z0-9_][A-Za-z0-9_.-]*"
SPACE_ACCOUNT = SIMPLE_ACCOUNT + r"(?: [A-Za-z0-9_.-]+)?"
NATIVE_ACCOUNT = rf"(?P<account>{PLACEHOLDER_ACCOUNT}|{SIMPLE_ACCOUNT})"
WINDOWS_ACCOUNT = rf"(?P<account>{PLACEHOLDER_ACCOUNT}|{SPACE_ACCOUNT})"
BARE_END = r"(?P<sep>)(?=$|[\s\"'<>),;\]}])"
NATIVE_HOME_PREFIXES = (r"/Users/", r"/home/")
WINDOWS_POSIX_HOME_PREFIXES = (r"(?i:/mnt/[a-z]/Users/)",
                               r"(?i:/[a-z]/Users/)")
WINDOWS_HOME_PREFIX = r"(?i:[a-z]:[\\/]+Users[\\/]+)"
HOME_PATTERNS = tuple(
    re.compile(PATH_BOUNDARY + rf"(?P<prefix>{prefix})" +
               NATIVE_ACCOUNT + r"(?P<sep>/)")
    for prefix in NATIVE_HOME_PREFIXES
) + tuple(
    re.compile(PATH_BOUNDARY + rf"(?P<prefix>{prefix})" + NATIVE_ACCOUNT + BARE_END)
    for prefix in NATIVE_HOME_PREFIXES
) + tuple(
    re.compile(PATH_BOUNDARY + rf"(?P<prefix>{prefix})" +
               WINDOWS_ACCOUNT + r"(?P<sep>/)")
    for prefix in WINDOWS_POSIX_HOME_PREFIXES
) + tuple(
    re.compile(PATH_BOUNDARY + rf"(?P<prefix>{prefix})" + WINDOWS_ACCOUNT + BARE_END)
    for prefix in WINDOWS_POSIX_HOME_PREFIXES
) + (
    re.compile(PATH_BOUNDARY + rf"(?P<prefix>{WINDOWS_HOME_PREFIX})" +
               WINDOWS_ACCOUNT + r"(?P<sep>[\\/]+)"),
    re.compile(PATH_BOUNDARY + rf"(?P<prefix>{WINDOWS_HOME_PREFIX})" +
               WINDOWS_ACCOUNT + BARE_END),
)
ENCODED_ACCOUNT_PATTERNS = (
    re.compile(r"(?P<encoded_prefix>-Users-)(?P<account>[A-Za-z0-9_.-]+?)"
               r"(?P<encoded_suffix>-src-)"),
    re.compile(r"(?P<encoded_prefix>/tmp/irreden-)(?P<account>[A-Za-z0-9_.-]+)"
               r"(?P<encoded_suffix>/)"),
)
HOSTED_RUNNER_ACCOUNTS = {"runner", "runneradmin"}
POSIX_CHECKOUT_ROOT = re.compile(
    r"(?i)(?P<root>(?:[^/\\\s\"']+/)*?IrredenEngine(?![A-Za-z0-9_.\-])"
    r"(?:/\.claude/worktrees/[^/\\\s\"']+)?)(?:(?P<sep>/)(?=[^/\\\s\"']))?"
)
WINDOWS_CHECKOUT_ROOT = re.compile(
    r"(?i)(?P<root>(?:[^/\\\s\"']+[\\/]+)*?IrredenEngine(?![A-Za-z0-9_.\-])"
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
    for pattern in HOME_PATTERNS + ENCODED_ACCOUNT_PATTERNS:
        matches.extend(match for match in pattern.finditer(text)
                       if not allowed_account(match.group("account")))
    previous_span = None
    for match in sorted(matches, key=lambda item: (item.start(), -item.end())):
        span = match.span()
        if span == previous_span:
            continue
        previous_span = span
        yield match


def neutralize_text(text):
    """Replace personal home prefixes, preferring checkout-relative tokens."""
    out = []
    cursor = 0
    for match in iter_home_matches(text):
        if match.start() < cursor:
            continue
        out.append(text[cursor:match.start()])
        if match.groupdict().get("encoded_prefix"):
            out.append(match.group("encoded_prefix") + "<account>" +
                       match.group("encoded_suffix"))
            cursor = match.end()
            continue
        windows = len(match.group("prefix")) > 1 and match.group("prefix")[1] == ":"
        checkout_pattern = WINDOWS_CHECKOUT_ROOT if windows else POSIX_CHECKOUT_ROOT
        checkout = checkout_pattern.match(text, match.end())
        if checkout:
            out.append("<worktree>" + ("/" if checkout.group("sep") else ""))
            cursor = checkout.end()
        else:
            out.append("<home>" + ("/" if match.group("sep") else ""))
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
        if path.is_symlink() or path.name == ".git":
            continue
        if path.is_dir():
            yield from (candidate for candidate in path.rglob("*")
                        if candidate.is_file() and not candidate.is_symlink()
                        and ".git" not in candidate.relative_to(path).parts)
        elif path.is_file() and path.name != ".git":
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
    missing = [str(path) for path in args.paths if not path.exists()]
    if missing:
        parser.error("input path does not exist: " + ", ".join(missing))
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
