"""Shared freshness reading for the ``baseline-edits`` commit status."""

from __future__ import annotations

import re
import subprocess
from dataclasses import dataclass
from pathlib import Path

CONTEXT = "baseline-edits"
OWNER_LABEL = "human:baseline-raise"
RULE_PATHS = ("scripts/ratchet_registry.py", "scripts/check_ratchet_baseline_edits.py")
_DESCRIPTION = re.compile(
    r"^b:(?P<base>[0-9a-f]{40}|master);l:(?P<label>[01]);"
    r"r:(?P<registry>[0-9a-f]{40});c:(?P<check>[0-9a-f]{40})$"
)


@dataclass(frozen=True)
class Reading:
    state: str
    reason: str


def description(base: str, labelled: bool, registry_oid: str, check_oid: str) -> str:
    return f"b:{base};l:{int(labelled)};r:{registry_oid};c:{check_oid}"


def parse(text: str):
    match = _DESCRIPTION.fullmatch(text or "")
    return match.groupdict() if match else None


def rule_oids(root: Path, ref="origin/master") -> tuple[str, str] | None:
    values = []
    for path in RULE_PATHS:
        proc = subprocess.run(
            ["git", "-C", str(root), "rev-parse", f"{ref}:./{path}"],
            capture_output=True,
            text=True,
            check=False,
        )
        if proc.returncode:
            return None
        values.append(proc.stdout.strip())
    return tuple(values)


def read(status, *, base: str, labelled: bool, registry_oid: str, check_oid: str) -> Reading:
    if not isinstance(status, dict):
        return Reading("held", "baseline-edits has no answer")
    inputs = parse(str(status.get("description") or ""))
    if inputs is None:
        return Reading("held", "baseline-edits answer has unreadable inputs")
    expected = {
        "base": base,
        "label": str(int(labelled)),
        "registry": registry_oid,
        "check": check_oid,
    }
    for key in ("base", "label", "registry", "check"):
        if inputs[key] != expected[key]:
            return Reading("held", f"baseline-edits {key} input changed")
    state = str(status.get("state") or "").upper()
    if state == "SUCCESS":
        return Reading("green", "baseline-edits is current and green")
    if state in ("FAILURE", "ERROR"):
        return Reading("red", "baseline-edits is current and red")
    return Reading("held", f"baseline-edits is {state or 'unreadable'}")


def latest_status(payload):
    statuses = payload.get("statuses") if isinstance(payload, dict) else None
    if not isinstance(statuses, list):
        return None
    return next((row for row in statuses if row.get("context") == CONTEXT), None)
