#!/usr/bin/env python3
"""Whether a head's green hosted suite run still answers for master's tip.

A hosted run tests the head merged into the master of its day. Once master
changes a path the head changes too, that run says nothing about the
combination, and the trial reads the fast tier alone. This module finds such
paths, and keeps the two records the merge lane and tier-0 share while a head
waits for a new run:

  <state>/suite-freshness/<owner_repo>.<pr>.hold.json     written by fleet-automerge
  <state>/suite-freshness/<owner_repo>.<pr>.pushes.json   written by fleet-rebase

A hold outlives the head it was written for: the pull request owes a green run
of its own. A run that answers it is recorded in the hold as `answered: <head>`,
and the hold's paths stay compared for that head; a hold answered on an earlier
head is over. The merge removes the file. The pushes file counts the
refreshes tier-0 made for holds, over every head the pull request has had.

    fleet_suite_freshness.py requests --state-dir DIR --repo SLUG [--dry-run]
    fleet_suite_freshness.py intend   --state-dir DIR --repo SLUG --pr N --from SHA --to SHA
    fleet_suite_freshness.py pushed   --state-dir DIR --repo SLUG --pr N
    fleet_suite_freshness.py failed   --state-dir DIR --repo SLUG --pr N --from SHA

`requests` prints `refresh<TAB>pr<TAB>branch<TAB>head` for each head tier-0 may
refresh now and `note<TAB>text` for each it may not. Exit 1 means the open pull
requests, or a record, could not be read.
"""

from __future__ import annotations

import argparse
import json
import re
import subprocess
import sys
import time
from pathlib import Path

import fleet_gate_reader
import fleet_master_reading as reading
import fleet_test_subjects as subjects
import fleet_trial_merge
from fleet_test_selection import in_run_everything_tree

MAX_REFRESHES = 2
MAX_FAILURES = 3
PR_SUBJECT_RE = re.compile(r"\(#(\d+)\)\s*$|^Merge pull request #(\d+) ")


class FreshnessError(RuntimeError):
    """What master gained, or what a record says, could not be read."""


# --- what master gained ------------------------------------------------------------------

def covered_paths(workflow_text, paths):
    """The `paths` a hosted suite run may read, by the detector in the suite
    workflow's own text."""
    detector = subjects.filter_paths(workflow_text)
    if not detector:
        raise FreshnessError("the suite workflow declares no covered paths")
    return sorted({path for path in paths if in_run_everything_tree(path)
                   or any(subjects.filter_entry_matches(entry, path) for entry in detector)})


def _parse_log(text):
    """`[{commit, parent, pr, paths}]`, newest first."""
    rows = []
    for block in text.split("\x01")[1:]:
        fields = block.split("\x02")
        if len(fields) != 4:
            raise FreshnessError("master's history is not in the expected form")
        commit, parents, subject, names = fields
        match = PR_SUBJECT_RE.search(subject)
        rows.append({
            "commit": commit,
            "parent": parents.split(" ")[0],
            "pr": int(match[1] or match[2]) if match else None,
            "paths": [name for name in names.lstrip("\0\n").split("\0") if name],
        })
    return rows


def master_changes(clone, base, tip, deadline, env, *, runner=reading._run_process,
                   clock=time.monotonic):
    """What each first-parent commit after `base`, up to and with `tip`, touched,
    newest first. A rename touches both its names, and a change a later commit
    reverts still counts. None when `base` is not on master's own line."""
    def git(*args):
        return runner(["git", *args], clone, deadline, env, clock)

    if reading._checked(git("rev-parse", "--is-shallow-repository"), "history depth") != "false":
        raise FreshnessError("the reading clone is shallow")
    if git("cat-file", "-e", f"{base}^{{commit}}").returncode != 0:
        reading._remaining(deadline, clock)
        return None
    if reading._checked(git("merge-base", base, tip), "merge base") != base:
        return None
    rows = _parse_log(reading._checked(git(
        "log", "-z", "--first-parent", "-m", "--no-renames", "--ignore-submodules=none",
        "--no-show-signature", "--name-only", "--format=%x01%H%x02%P%x02%s%x02",
        f"{base}..{tip}"), "master history"))
    line = [tip, *(row["parent"] for row in rows)]
    if [row["commit"] for row in rows] != line[:-1]:
        raise FreshnessError("master's history is incomplete")
    return rows if line[-1] == base else None


def read_changes(repository, base, tip, origin_url, fleet_root, *, deadline_seconds,
                 reference_repo=None, runner=reading._run_process, clock=time.monotonic,
                 env=None):
    """`master_changes` in the merge lane's own clone, within `deadline_seconds`."""
    deadline = clock() + deadline_seconds
    child_env = fleet_trial_merge._child_env(env)
    try:
        clone = fleet_trial_merge._prepare(
            repository, None, tip, origin_url, fleet_root, deadline, child_env, runner,
            clock, reference_repo)
        return master_changes(clone, base, tip, deadline, child_env, runner=runner, clock=clock)
    except (reading.MasterReadingError, fleet_trial_merge.TrialMergeError, OSError,
            TimeoutError, subprocess.SubprocessError) as exc:
        raise FreshnessError(f"{type(exc).__name__}: {exc}") from exc


def shared_changes(changes, paths):
    """`[{commit, pr, paths}]`: the changes that touch one of `paths`."""
    wanted = set(paths)
    return [{"commit": row["commit"], "pr": row["pr"], "paths": sorted(wanted & set(row["paths"]))}
            for row in changes if wanted & set(row["paths"])]


def describe(shared):
    """`<paths>: changed by <pull requests and commits>`."""
    paths = sorted({path for row in shared for path in row["paths"]})
    movers = [f"#{row['pr']} ({row['commit'][:9]})" if row["pr"] else row["commit"][:9]
              for row in shared]
    return f"{', '.join(paths)}: changed by {', '.join(movers)}"


# --- records -----------------------------------------------------------------------------

def _read_json(path):
    """None when there is no file. A damaged one is an error: read as absent, it
    would drop a hold or a count."""
    try:
        text = Path(path).read_text(encoding="utf-8")
    except FileNotFoundError:
        return None
    except OSError as exc:
        raise FreshnessError(f"{path}: {exc}") from exc
    try:
        row = json.loads(text)
    except ValueError as exc:
        raise FreshnessError(f"{path}: {exc}") from exc
    if not isinstance(row, dict):
        raise FreshnessError(f"{path}: not an object")
    return row


def reading_path(fleet_root, repository, number, head, tip):
    key = repository.replace("/", "_")
    return (Path(fleet_root) / "trial-merge" / key / "suite-freshness"
            / f"{number}.{head}.{tip}.json")


def read_reading(fleet_root, repository, number, head, tip, run, paths):
    """The recorded comparison of `head`'s run with `tip` for pull request
    `number`, or None when there is none for this attempt of this run that
    answers for `paths`. One that found no change to more paths does. Two pull
    requests can share a head, and a run tests only one."""
    try:
        row = _read_json(reading_path(fleet_root, repository, number, head, tip))
    except FreshnessError:
        return None
    if row is None or (row.get("pr"), row.get("run"), row.get("attempt")) != (
            number, run["id"], run.get("run_attempt", 1)):
        return None
    compared = row.get("paths")
    if compared == paths or (not row.get("shared") and set(paths) <= set(compared or ())):
        return row
    return None


def write_reading(fleet_root, repository, row):
    reading._write_atomic(
        reading_path(fleet_root, repository, row["pr"], row["head"], row["tip"]), row)


class Records:
    """The hold and pushes files of one repository."""

    def __init__(self, state_dir, repository):
        self.root = Path(state_dir) / "suite-freshness"
        self.repository = repository
        self.key = repository.replace("/", "_")

    def hold_path(self, number):
        return self.root / f"{self.key}.{number}.hold.json"

    def pushes_path(self, number):
        return self.root / f"{self.key}.{number}.pushes.json"

    def hold(self, number):
        return _read_json(self.hold_path(number))

    def holds(self):
        """`{pull request: hold}`."""
        rows = [_read_json(path) for path in sorted(self.root.glob(f"{self.key}.*.hold.json"))]
        return {int(row["pr"]): row for row in rows if row}

    def write_hold(self, row):
        """Write `row` unless the file already says so; `since` stays that of
        the first hold on the same head."""
        prior = self.hold(row["pr"]) or {}
        since = prior.get("since") if prior.get("head") == row["head"] else None
        row = {**row, "since": since or reading._utc_now()}
        if row != prior:
            reading._write_atomic(self.hold_path(row["pr"]), row)
        return row

    def hold_on(self, number, head):
        """The hold whose paths `head` is compared on, open or answered by a run
        on this very head, or None."""
        row = self.hold(number)
        return row if row and row.get("answered") in (None, head) else None

    def answer_hold(self, number, head):
        """Record that a run on `head` answers the hold on it, if there is one.
        It asks for nothing more, and every later look at `head` compares what
        this one did."""
        row = self.hold_on(number, head)
        if row:
            self.write_hold({**row, "answered": head, "refresh": False, "owner": ""})

    def forget(self, number):
        self.hold_path(number).unlink(missing_ok=True)
        self.pushes_path(number).unlink(missing_ok=True)

    def pushes(self, number):
        row = _read_json(self.pushes_path(number)) or {}
        return {"pushes": list(row.get("pushes") or []), "pending": row.get("pending"),
                "failures": row.get("failures") or {}}

    def write_pushes(self, number, row):
        reading._write_atomic(self.pushes_path(number), row)

    def refreshes(self, number):
        """How many refreshes the pull request has had, one whose push may have
        landed included."""
        row = self.pushes(number)
        return len(row["pushes"]) + bool(row["pending"])

    def failures(self, number, head):
        failed = self.pushes(number)["failures"]
        return int(failed.get("count") or 0) if failed.get("head") == head else 0

    def intend(self, number, old, new):
        """Record a push before it is made, so a run that dies after it still
        counts it."""
        row = self.pushes(number)
        row["pending"] = {"from": old, "to": new, "at": reading._utc_now()}
        self.write_pushes(number, row)

    def pushed(self, number):
        row = self.pushes(number)
        if row["pending"]:
            row["pushes"].append(row["pending"])
            row["pending"] = None
            self.write_pushes(number, row)

    def settle(self, number, live_head):
        """Decide an intended push whose outcome no run recorded. The branch
        still at the old head says it never landed. Any other head counts as a
        push, also when somebody else made it."""
        row = self.pushes(number)
        if not row["pending"]:
            return
        if row["pending"]["from"] == live_head:
            row["pending"] = None
            self.write_pushes(number, row)
        else:
            self.pushed(number)

    def failed(self, number, head):
        row = self.pushes(number)
        row["failures"] = {"head": head, "count": self.failures(number, head) + 1}
        self.write_pushes(number, row)


# --- tier-0 ------------------------------------------------------------------------------

def tier0_requests(records, shapes, run_state, *, write=True):
    """`(ready, notes)` for the holds that ask for a refresh. `shapes` and
    `run_state(head)` are `fleet_gate_reader`'s answers. A hold for a head the
    branch has left asks for nothing."""
    ready, notes = [], []
    live = {row["number"]: row for row in shapes}
    for number, hold in sorted(records.holds().items()):
        shape = live.get(number)
        if shape is None:
            continue
        head = shape["headRefOid"]
        if write:
            records.settle(number, head)
        if not hold.get("refresh") or hold["head"] != head:
            continue
        if shape["reason"]:
            why = shape["reason"]
        elif records.refreshes(number) >= MAX_REFRESHES:
            why = f"refreshed {MAX_REFRESHES} times already; the owner decides"
        elif records.failures(number, head) >= MAX_FAILURES:
            why = f"{MAX_FAILURES} refreshes of this head failed; the owner decides"
        elif run_state(head) == "unfinished":
            why = "the head has an unfinished run"
        else:
            ready.append((number, shape["headRefName"], head))
            continue
        notes.append(f"#{number}: suite-freshness refresh waits: {why}")
    return ready, notes


def main(argv=None):
    parser = argparse.ArgumentParser(
        description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    commands = parser.add_subparsers(dest="command", required=True)
    for name, flags in (("requests", ()), ("intend", ("--from", "--to")), ("pushed", ()),
                        ("failed", ("--from",))):
        command = commands.add_parser(name)
        command.add_argument("--state-dir", required=True)
        command.add_argument("--repo", required=True)
        if name == "requests":
            command.add_argument("--dry-run", action="store_true")
        else:
            command.add_argument("--pr", type=int, required=True)
        for flag in flags:
            command.add_argument(flag, required=True, dest=flag.strip("-") + "_sha")
    args = parser.parse_args(argv)
    records = Records(args.state_dir, args.repo)
    try:
        if args.command == "intend":
            records.intend(args.pr, args.from_sha, args.to_sha)
        elif args.command == "pushed":
            records.pushed(args.pr)
        elif args.command == "failed":
            records.failed(args.pr, args.from_sha)
        elif any(hold.get("refresh") for hold in records.holds().values()):
            ready, notes = tier0_requests(
                records, fleet_gate_reader.shape_repo(args.repo),
                lambda head: fleet_gate_reader.run_state(args.repo, head),
                write=not args.dry_run)
            for row in ready:
                print("refresh", *row, sep="\t")
            for note in notes:
                print("note", note, sep="\t")
    except (FreshnessError, fleet_gate_reader.Unreadable, OSError, LookupError, TypeError,
            ValueError) as exc:
        print(f"fleet_suite_freshness: {type(exc).__name__}: {exc}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
