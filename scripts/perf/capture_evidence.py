#!/usr/bin/env python3
"""Accept performance capture records only when their quiet guard held."""

from __future__ import annotations

import argparse
import json
import subprocess
import sys
from dataclasses import dataclass
from pathlib import Path, PurePosixPath
from typing import Callable

RECORD_NAMES = {"manifest.json", "report.json"}
MARKER_NAMES = {"quiet.report", "DIAGNOSTIC"}


@dataclass(frozen=True)
class Finding:
    label: str
    verdict: str
    accepted: bool


@dataclass(frozen=True)
class Record:
    path: PurePosixPath
    findings: tuple[Finding, ...]
    skipped: str = ""

    @property
    def refused(self) -> bool:
        return any(not finding.accepted for finding in self.findings)


Reader = Callable[[PurePosixPath], bytes | None]


def _ancestors(path: PurePosixPath, root: PurePosixPath):
    current = path.parent
    while current == root or root in current.parents:
        yield current
        if current == root:
            break
        current = current.parent


def _first_line(data: bytes | None) -> str:
    if not data:
        return "missing"
    lines = data.decode("utf-8", errors="replace").splitlines()
    return lines[0].strip() if lines else "missing"


def _covering_marker(
    path: PurePosixPath, root: PurePosixPath, name: str, read: Reader
) -> tuple[PurePosixPath | None, str]:
    for directory in _ancestors(path, root):
        marker = directory / name
        data = read(marker)
        if data is not None:
            return marker, _first_line(data)
    return None, ""


def _set_aside(path: PurePosixPath, root: PurePosixPath) -> str:
    for directory in _ancestors(path, root):
        if directory.name == ".contaminated" or directory.name.startswith(".rejected-"):
            return f"set aside by {directory.name}"
    return ""


def _evaluate(path: PurePosixPath, root: PurePosixPath, read: Reader) -> Record | None:
    data = read(path)
    if data is None:
        return None
    try:
        document = json.loads(data)
    except (UnicodeDecodeError, json.JSONDecodeError) as error:
        return Record(path, (Finding("record", f"invalid-json: {error}", False),))

    set_aside = _set_aside(path, root)
    if set_aside:
        return Record(path, (), set_aside)
    _, diagnostic = _covering_marker(path, root, "DIAGNOSTIC", read)
    if diagnostic:
        return Record(path, (), f"diagnostic: {diagnostic}")

    _, hold = _covering_marker(path, root, "quiet.report", read)
    if path.name == "manifest.json" and isinstance(document, dict):
        runs = document.get("runs")
        if isinstance(runs, list):
            if not runs:
                return Record(path, (Finding("record", "missing runs", False),))
            findings = []
            for index, run in enumerate(runs, 1):
                quiet = run.get("quiet", "missing") if isinstance(run, dict) else "missing"
                verdict = str(quiet).lower()
                accepted = verdict == "guarded" or (
                    verdict == "unknown" and hold == "GUARDED"
                )
                findings.append(Finding(f"run {index}", verdict, accepted))
            return Record(path, tuple(findings))
        if isinstance(document.get("cells"), list):
            verdict = hold or "missing"
            return Record(path, (Finding("matrix", verdict.lower(), hold == "GUARDED"),))
        return Record(path, (), "not a capture manifest")

    if path.name == "report.json" and isinstance(document, dict):
        guard = document.get("guard")
        if isinstance(guard, dict) and "outcome" in guard:
            verdict = str(guard["outcome"])
            return Record(path, (Finding("guard", verdict.lower(), verdict == "GUARDED"),))
        return Record(path, (Finding("guard", "missing", False),))
    return None


def _worktree_reader(root: Path) -> Reader:
    def read(path: PurePosixPath) -> bytes | None:
        candidate = root / Path(path)
        try:
            return candidate.read_bytes()
        except (FileNotFoundError, IsADirectoryError):
            return None

    return read


def _git_reader(repo: Path, ref: str) -> Reader:
    def read(path: PurePosixPath) -> bytes | None:
        result = subprocess.run(
            ["git", "show", f"{ref}:./{path.as_posix()}"],
            cwd=repo,
            capture_output=True,
        )
        return result.stdout if result.returncode == 0 else None

    return read


def _record_paths(root: Path, relative_root: PurePosixPath) -> list[PurePosixPath]:
    return sorted(
        PurePosixPath(path.relative_to(root).as_posix())
        for name in RECORD_NAMES
        for path in (root / Path(relative_root)).rglob(name)
    )


def _diff(repo: Path, ref: str, roots: list[PurePosixPath]):
    result = subprocess.run(
        ["git", "diff", "--name-status", "-M", ref, "HEAD", "--", *map(str, roots)],
        cwd=repo,
        capture_output=True,
        text=True,
    )
    if result.returncode:
        raise RuntimeError(result.stderr.strip() or "git diff failed")
    changed: set[PurePosixPath] = set()
    renamed: dict[PurePosixPath, PurePosixPath] = {}
    markers: set[PurePosixPath] = set()
    for line in result.stdout.splitlines():
        fields = line.split("\t")
        status = fields[0]
        paths = [PurePosixPath(field) for field in fields[1:]]
        if status.startswith("R") and len(paths) == 2:
            renamed[paths[1]] = paths[0]
            changed.add(paths[1])
        elif status[:1] in {"A", "M"} and paths:
            changed.add(paths[-1])
        for path in paths:
            if path.name in MARKER_NAMES:
                markers.add(path.parent)
    return changed, renamed, markers


def _under(path: PurePosixPath, directory: PurePosixPath) -> bool:
    return path == directory or directory in path.parents


def _print_record(prefix: str, record: Record) -> None:
    if record.skipped:
        print(f"{prefix} {record.path}: {record.skipped}")
        return
    for finding in record.findings:
        state = "accepted" if finding.accepted else "refused"
        print(f"{prefix} {record.path} {finding.label}: {state} ({finding.verdict})")


def check(repo: Path, roots: list[PurePosixPath], against: str | None) -> int:
    worktree = _worktree_reader(repo)
    paths = [path for root in roots for path in _record_paths(repo, root)]
    records = []
    for path in paths:
        root = next(root for root in roots if _under(path, root))
        record = _evaluate(path, root, worktree)
        if record is not None:
            records.append((root, record))

    if against is None:
        counted = [record for _, record in records if record.findings]
        for _, record in records:
            _print_record("CAPTURE", record)
        capture_records = [
            record
            for _, record in records
            if record.findings or record.skipped != "not a capture manifest"
        ]
        if not capture_records:
            print("capture-evidence: no capture record found", file=sys.stderr)
            return 2
        return 1 if any(record.refused for record in counted) else 0

    changed, renamed, marker_dirs = _diff(repo, against, roots)
    base = _git_reader(repo, against)
    failed = False
    considered = 0
    for root, record in records:
        forced = any(_under(record.path, directory) for directory in marker_dirs)
        if record.path not in changed and not forced:
            continue
        considered += 1
        if record.skipped:
            _print_record("CAPTURE", record)
            continue
        if not record.refused:
            _print_record("CAPTURE", record)
            continue
        old_path = renamed.get(record.path, record.path)
        old_root = root if _under(old_path, root) else next(
            (candidate for candidate in roots if _under(old_path, candidate)), root
        )
        inherited = _evaluate(old_path, old_root, base)
        if not forced and inherited is not None and inherited.refused:
            _print_record("INHERITED", record)
            continue
        _print_record("REFUSED", record)
        failed = True
    if considered == 0:
        print("capture-evidence: no changed capture records")
    return 1 if failed else 0


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--against", metavar="REF")
    parser.add_argument("directories", nargs="+")
    args = parser.parse_args(argv)
    repo = Path.cwd().resolve()
    roots = []
    for value in args.directories:
        path = (repo / value).resolve()
        if not path.is_dir() or repo not in (path, *path.parents):
            parser.error(f"not a directory in this checkout: {value}")
        roots.append(PurePosixPath(path.relative_to(repo).as_posix()))
    try:
        return check(repo, roots, args.against)
    except RuntimeError as error:
        print(f"capture-evidence: {error}", file=sys.stderr)
        return 2


if __name__ == "__main__":
    raise SystemExit(main())
