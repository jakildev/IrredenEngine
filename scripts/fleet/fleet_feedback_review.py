"""Deterministic state for the weekly fleet-feedback review lane."""

from __future__ import annotations

import hashlib
import json
import re
from dataclasses import dataclass
from datetime import datetime, timedelta, timezone
from pathlib import Path
from typing import Iterable

ENTRY_HEADER = re.compile(
    r"^#{1,2}\s+"
    r"(?:[A-Za-z][\w-]*(?:\s+feedback)?[,\s—–-]*\s+)?"
    r"(\d{4}-\d{2}-\d{2}(?:[ T]\d{2}:\d{2}(?::\d{2})?)?)"
    r"(?:\s*(?:Z|UTC))?"
    r"(?:\s*(?:[—–:-]+\s*)?(.*?))?\s*$"
)
DEFAULT_DAYS = 7
DEFAULT_MIN_ENTRIES = 20
DEFAULT_SLICE_BYTES = 80 * 1024
DEFAULT_MAX_SLICES = 6


def parse_time(value: str) -> datetime | None:
    value = value.strip().removesuffix("Z").replace(" ", "T")
    for fmt in ("%Y-%m-%dT%H:%M:%S", "%Y-%m-%dT%H:%M", "%Y-%m-%d"):
        try:
            return datetime.strptime(value, fmt).replace(tzinfo=timezone.utc)
        except ValueError:
            pass
    return None


@dataclass(frozen=True)
class FeedbackEntry:
    role: str
    header: str
    timestamp: str
    body: str

    @property
    def identity(self) -> str:
        payload = "\0".join((self.role, self.header, self.body)).encode()
        return hashlib.sha256(payload).hexdigest()

    @property
    def sort_key(self) -> tuple[datetime, str]:
        return (parse_time(self.timestamp) or datetime.min.replace(tzinfo=timezone.utc),
                self.identity)

    @property
    def text(self) -> str:
        return self.header + ("\n" + self.body if self.body else "") + "\n"


def parse_feedback(path: Path) -> list[FeedbackEntry]:
    entries: list[FeedbackEntry] = []
    header = ""
    timestamp = ""
    body: list[str] = []
    for line in path.read_text(encoding="utf-8", errors="replace").splitlines():
        match = ENTRY_HEADER.match(line)
        if match:
            if header:
                entries.append(FeedbackEntry(path.stem, header, timestamp,
                                             "\n".join(body).rstrip()))
            header = line
            timestamp = match.group(1).replace("T", " ")
            body = []
        elif header:
            body.append(line)
    if header:
        entries.append(FeedbackEntry(path.stem, header, timestamp,
                                     "\n".join(body).rstrip()))
    return entries


def read_entries(feedback_dir: Path) -> list[FeedbackEntry]:
    entries = [entry for path in sorted(feedback_dir.glob("*.md"))
               if not path.name.startswith(".") for entry in parse_feedback(path)]
    return sorted(entries, key=lambda entry: entry.sort_key)


def load_reviewed(path: Path) -> set[str]:
    if not path.exists():
        return set()
    return {line.strip() for line in path.read_text().splitlines() if line.strip()}


def unread_entries(entries: Iterable[FeedbackEntry], reviewed: set[str],
                   marker: datetime | None, now: datetime) -> tuple[list[FeedbackEntry], set[str]]:
    """Return unread entries plus old identities that seed a newly-created set."""
    entries = list(entries)
    if reviewed:
        return ([entry for entry in entries if entry.identity not in reviewed], set())
    floor = ((marker or now - timedelta(days=DEFAULT_DAYS)).date()
             - timedelta(days=1))
    old = {entry.identity for entry in entries
           if entry.sort_key[0].date() < floor}
    return ([entry for entry in entries
             if entry.identity not in old], old)


def slice_entries(
    entries: Iterable[FeedbackEntry],
    max_bytes: int = DEFAULT_SLICE_BYTES,
    max_slices: int = DEFAULT_MAX_SLICES,
) -> tuple[list[list[FeedbackEntry]], list[FeedbackEntry]]:
    slices: list[list[FeedbackEntry]] = []
    current: list[FeedbackEntry] = []
    size = 0
    ordered = list(entries)
    for index, entry in enumerate(ordered):
        entry_size = len(entry.text.encode())
        if current and size + entry_size > max_bytes:
            slices.append(current)
            if len(slices) == max_slices:
                return slices, ordered[index:]
            current, size = [], 0
        current.append(entry)
        size += entry_size
        if entry_size > max_bytes:
            slices.append(current)
            if len(slices) == max_slices:
                return slices, ordered[index + 1:]
            current, size = [], 0
    if current and len(slices) < max_slices:
        slices.append(current)
    return slices, []


def due(marker: datetime | None, unread_count: int, now: datetime,
        days: int = DEFAULT_DAYS, minimum: int = DEFAULT_MIN_ENTRIES) -> bool:
    return unread_count >= minimum and (marker is None or now - marker >= timedelta(days=days))


FILE_REQUIRED = {"incident_entries", "master_commit", "master_check",
                 "issue_search", "target_repo", "model", "title", "body"}


def validate_decision(row: dict) -> str | None:
    outcome = row.get("outcome")
    if outcome not in {"file", "covered", "gone", "propose"}:
        return "outcome must be file, covered, gone, or propose"
    if outcome == "file":
        missing = sorted(key for key in FILE_REQUIRED if not row.get(key))
        if missing:
            return "file record missing " + ", ".join(missing)
        if row.get("kind") != "defect":
            return "only defect records may be filed"
        paths = " ".join(row.get("paths", []))
        if re.search(r"(?:^|/)\.claude/(?:commands/|agents/|skills/[^/]+/SKILL\.md)", paths):
            return "gated self-config is proposal-only"
        if row.get("new_capability"):
            return "new capability is proposal-only"
    elif outcome == "covered" and not row.get("issue"):
        return "covered record requires issue"
    elif outcome == "gone" and not (row.get("master_commit") and row.get("master_check")):
        return "gone record requires master evidence"
    return None


def dump_reviewed(path: Path, identities: Iterable[str]) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    payload = "".join(identity + "\n" for identity in sorted(set(identities)))
    temp = path.with_name(path.name + ".tmp")
    temp.write_text(payload)
    temp.replace(path)


def pass_id(marker_text: str) -> str:
    return hashlib.sha256((marker_text or "cold-start").encode()).hexdigest()[:16]


def cluster_id(pass_identifier: str, row: dict) -> str:
    name = row.get("name")
    if not name:
        name = json.dumps(row, sort_keys=True, separators=(",", ":"))
    payload = pass_identifier + "\0" + name
    return hashlib.sha256(payload.encode()).hexdigest()[:16]


def json_record(entry: FeedbackEntry) -> dict[str, str]:
    return {"id": entry.identity, "role": entry.role, "timestamp": entry.timestamp,
            "text": entry.text}


def write_manifest(path: Path, data: dict) -> None:
    path.write_text(json.dumps(data, indent=2) + "\n")
