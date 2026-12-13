#!/usr/bin/env python3
"""Run rule-file sweeps and reconcile their hits with live deviations.

Marker placement and register semantics are documented in
`.claude/rules/README.md` under "Adding a rule".
"""

import argparse
import json
import re
import shlex
import subprocess
import sys
from dataclasses import dataclass
from pathlib import Path

FENCE_RE = re.compile(r"^\s*```")
MARKER_RE = re.compile(r"^<!--\s*rules-sweep:\s*(\S+)(?:\s+--\s+(.+))?\s*-->$")
REGISTER_PATH_RE = re.compile(r"`([^`]+)`")


@dataclass(frozen=True)
class Sweep:
    argv: tuple[str, ...]
    kind: str
    line: int


@dataclass(frozen=True)
class Rule:
    path: Path
    sweeps: tuple[Sweep, ...]
    manual_fences: int
    errors: tuple[str, ...]
    register_entries: tuple[tuple[int, str], ...]


@dataclass(frozen=True)
class SweepResult:
    returncode: int
    files_scanned: int
    hit_paths: frozenset[str]
    stderr: str
    output_error: str | None


def _join_command(lines, start):
    parts = []
    index = start
    while index < len(lines):
        stripped = lines[index].strip()
        continued = stripped.endswith("\\")
        parts.append(stripped[:-1].rstrip() if continued else stripped)
        index += 1
        if not continued:
            break
    return " ".join(parts), index


def _register_entries(lines):
    start = next(
        (index + 1 for index, line in enumerate(lines)
         if line.strip() == "## Live deviations"),
        None,
    )
    if start is None:
        return ()

    entries = []
    for index in range(start, len(lines)):
        line = lines[index]
        if line.startswith("## "):
            break
        stripped = line.strip()
        if not (stripped.startswith("- ") or stripped.startswith("|")):
            continue
        match = REGISTER_PATH_RE.search(line)
        if not match:
            continue
        token = re.sub(r":\d+$", "", match.group(1))
        if "/" in token:
            entries.append((index + 1, token))
    return tuple(entries)


def parse_rule(path):
    lines = path.read_text(encoding="utf-8").splitlines()
    sweeps = []
    errors = []
    manual_fences = 0
    pending_marker = None
    index = 0

    while index < len(lines):
        line = lines[index]
        if not FENCE_RE.match(line):
            if line.strip():
                pending_marker = MARKER_RE.match(line.strip())
            index += 1
            continue

        opening_line = index + 1
        marker = pending_marker
        pending_marker = None
        index += 1
        fence_lines = []
        while index < len(lines) and not FENCE_RE.match(lines[index]):
            fence_lines.append(lines[index])
            index += 1
        index += 1

        has_sweep = any(
            candidate.strip().startswith("fleet-rules-sweep")
            for candidate in fence_lines
        )
        if not has_sweep:
            continue

        kind = marker.group(1) if marker else "violation"
        if kind not in {"violation", "candidates", "manual"}:
            errors.append(f"{path.name}:{opening_line}: unknown rules-sweep marker {kind!r}")
            continue
        if marker and kind != "violation" and not marker.group(2):
            errors.append(f"{path.name}:{opening_line}: {kind} marker needs a reason")
            continue
        if kind == "manual":
            manual_fences += 1
            continue

        command_index = 0
        while command_index < len(fence_lines):
            if not fence_lines[command_index].strip().startswith("fleet-rules-sweep"):
                command_index += 1
                continue
            command, next_index = _join_command(fence_lines, command_index)
            try:
                argv = tuple(shlex.split(command))
            except ValueError as exc:
                errors.append(f"{path.name}:{opening_line + command_index + 1}: {exc}")
                command_index = next_index
                continue
            sweeps.append(Sweep(argv, kind, opening_line + command_index + 1))
            command_index = next_index

    return Rule(
        path=path,
        sweeps=tuple(sweeps),
        manual_fences=manual_fences,
        errors=tuple(errors),
        register_entries=_register_entries(lines),
    )


def discover_rules(rules_dir):
    return tuple(
        parse_rule(path)
        for path in sorted(Path(rules_dir).glob("*.md"))
        if path.name != "README.md"
    )


def _without_negative_globs(argv):
    output = []
    index = 0
    removed = False
    while index < len(argv):
        if argv[index] == "--glob" and index + 1 < len(argv):
            if argv[index + 1].startswith("!"):
                removed = True
                index += 2
                continue
        output.append(argv[index])
        index += 1
    return tuple(output) if removed else None


def run_sweep(repo_root, argv):
    tool = Path(repo_root) / "scripts/fleet/fleet-rules-sweep"
    command = [
        sys.executable,
        str(tool),
        "--repo-root",
        str(repo_root),
        "--json",
        *argv[1:],
    ]
    completed = subprocess.run(command, capture_output=True, text=True)
    output_error = None
    try:
        payload = json.loads(completed.stdout)
        if not isinstance(payload, dict):
            raise ValueError("top-level JSON value is not an object")
        files_scanned = int(payload["files_scanned"])
        hits = payload["hits"]
        if not isinstance(hits, list):
            raise ValueError("hits is not a list")
        hit_paths = frozenset(hit["path"] for hit in hits)
    except (json.JSONDecodeError, KeyError, TypeError, ValueError) as exc:
        files_scanned = 0
        hit_paths = frozenset()
        output_error = f"invalid JSON output: {exc}"
    return SweepResult(
        returncode=completed.returncode,
        files_scanned=files_scanned,
        hit_paths=hit_paths,
        stderr=completed.stderr,
        output_error=output_error,
    )


def tracked_files(repo_root):
    completed = subprocess.run(
        ["git", "-C", str(repo_root), "ls-files"],
        capture_output=True,
        text=True,
    )
    if completed.returncode != 0:
        raise RuntimeError(completed.stderr.strip() or "git ls-files failed")
    return frozenset(completed.stdout.splitlines())


def check_rule(rule, repo_root, tracked):
    relative_rule = rule.path.relative_to(repo_root).as_posix()
    registered = {entry for _line, entry in rule.register_entries}
    findings = list(rule.errors)
    register_hits = set()

    for sweep_number, sweep in enumerate(rule.sweeps, 1):
        result = run_sweep(repo_root, sweep.argv)
        print(
            f"{rule.path.name} sweep {sweep_number}: {result.files_scanned} files, "
            f"{len(result.hit_paths)} matching files ({sweep.kind})"
        )
        if result.output_error or result.files_scanned == 0 or result.returncode not in {0, 1}:
            diagnostics = [result.output_error] if result.output_error else []
            if result.stderr.strip():
                diagnostics.append(result.stderr.strip().splitlines()[-1])
            detail = "; ".join(diagnostics) or "swept zero files"
            findings.append(
                f"{rule.path.name}:{sweep.line}: sweep error "
                f"(exit {result.returncode}): {detail}"
            )
            continue

        register_hits.update(result.hit_paths)
        unregistered = sorted(result.hit_paths - registered)
        if sweep.kind == "violation":
            findings.extend(
                f"{rule.path.name}: unregistered violation: {path}"
                for path in unregistered
            )
        elif unregistered:
            print(f"    candidates: {', '.join(unregistered)}")

        relaxed = _without_negative_globs(sweep.argv)
        if relaxed is not None:
            relaxed_result = run_sweep(repo_root, relaxed)
            if relaxed_result.returncode in {0, 1}:
                register_hits.update(relaxed_result.hit_paths & registered)

    if rule.sweeps:
        for line, entry in rule.register_entries:
            if entry not in tracked:
                findings.append(
                    f"{rule.path.name}:{line}: stale register entry is not tracked: {entry}"
                )
            elif entry != relative_rule and entry not in register_hits:
                findings.append(f"{rule.path.name}:{line}: stale register entry: {entry}")

    print(
        f"{rule.path.name}: {len(rule.sweeps)} sweep(s), "
        f"{rule.manual_fences} manual fence(s), "
        f"{len(register_hits & registered)} registered hit file(s)"
    )
    return findings


def main(argv=None):
    parser = argparse.ArgumentParser(
        description="Run every rules sweep and reconcile its live deviations."
    )
    parser.add_argument("--repo-root", type=Path, default=Path.cwd())
    parser.add_argument("--rules-dir", type=Path)
    args = parser.parse_args(argv)

    repo_root = args.repo_root.resolve()
    rules_dir = (args.rules_dir or repo_root / ".claude/rules").resolve()
    try:
        tracked = tracked_files(repo_root)
    except RuntimeError as exc:
        print(f"lint_rules_sweeps: {exc}", file=sys.stderr)
        return 2

    findings = []
    for rule in discover_rules(rules_dir):
        findings.extend(check_rule(rule, repo_root, tracked))

    if findings:
        for finding in findings:
            print(finding, file=sys.stderr)
        print(f"lint_rules_sweeps: {len(findings)} finding(s)", file=sys.stderr)
        return 1
    print("lint_rules_sweeps: PASS")
    return 0


if __name__ == "__main__":
    sys.exit(main())
