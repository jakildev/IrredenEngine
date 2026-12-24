#!/usr/bin/env python3
"""Reject personal home-directory paths in tracked text files.

The scanner recognizes macOS, Linux, Windows drive, WSL, MSYS, and encoded
home-directory spellings. Literal ``<home>`` and ``<worktree>`` paths do not
match. An angle-bracket account component is allowed when documentation needs
to show a shape. Hosted CI accounts ``runner`` and ``runneradmin`` are also
allowed.

The matcher, normalizer, and this suite are the only skipped tracked files;
they must spell the rejected forms to implement and prove the rule. NUL-bearing
blobs and symlinks are outside the tracked-text population.
"""

import argparse
import subprocess
import sys
from pathlib import Path

import ratchet_against
from portable_paths import SELF_HOSTING_PATHS, iter_home_matches

REPO = Path(__file__).resolve().parents[1]


def tracked_files(root):
    result = subprocess.run(
        ["git", "-C", str(root), "ls-files", "-z"],
        check=True,
        capture_output=True,
    )
    return [raw.decode(errors="surrogateescape")
            for raw in result.stdout.split(b"\0") if raw]


def scan_text(text):
    hits = []
    for line_no, line in enumerate(text.splitlines(), 1):
        matches = list(iter_home_matches(line))
        hits.extend((line_no, line.strip()) for _ in matches)
    return hits


def scan_tree(root):
    counts = {}
    details = {}
    for rel in tracked_files(root):
        if rel in SELF_HOSTING_PATHS:
            continue
        path = root / rel
        if path.is_symlink():
            continue
        try:
            data = path.read_bytes()
        except OSError:
            continue
        if b"\0" in data:
            continue
        hits = scan_text(data.decode(errors="replace"))
        if hits:
            counts[rel] = len(hits)
            details[rel] = hits
    return counts, details


def scan_ref(root, ref):
    files = {rel: oid for rel, oid in ratchet_against.ref_files(root, ref).items()
             if rel not in SELF_HOSTING_PATHS}
    blobs = ratchet_against.read_blobs(root, files.values())
    counts = {}
    for rel, oid in files.items():
        data = blobs[oid]
        if b"\0" in data:
            continue
        hits = scan_text(ratchet_against.decode(data))
        if hits:
            counts[rel] = len(hits)
    return counts


def print_hits(rel, hits):
    for line_no, line in hits:
        print(f"{rel}:{line_no}: {line}")


def report_against(root, ref, counts, details):
    try:
        base_counts = scan_ref(root, ref)
    except ratchet_against.RefError as error:
        print(f"cannot measure {ref}: {error}", file=sys.stderr)
        return 2
    introduced, inherited = ratchet_against.split(
        {rel: (count, 0) for rel, count in counts.items()},
        {rel: (count, 0) for rel, count in base_counts.items()},
    )
    if introduced:
        print("introduced:")
        for rel in introduced:
            print_hits(rel, details[rel])
    if inherited:
        print("inherited:")
        for rel in inherited:
            print_hits(rel, details[rel])
    if introduced:
        print(f"{len(introduced)} tracked text file(s) gained personal home paths",
              file=sys.stderr)
        return 1
    if inherited:
        print(f"ok: {len(inherited)} inherited offender file(s), none worsened")
        return 0
    return None


def main(argv):
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--against", metavar="REF")
    parser.add_argument("--root", type=Path, default=REPO)
    args = parser.parse_args(argv)
    root = args.root.resolve()
    counts, details = scan_tree(root)
    if args.against:
        result = report_against(root, args.against, counts, details)
        if result is not None:
            return result
    for rel in sorted(details):
        print_hits(rel, details[rel])
    if details:
        print(f"{len(details)} tracked text file(s) contain personal home paths",
              file=sys.stderr)
        return 1
    print("ok: no personal home paths in tracked text files")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
