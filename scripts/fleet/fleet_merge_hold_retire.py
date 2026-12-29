#!/usr/bin/env python3
"""Retire the label names of merge holds that nothing carries any more.

Every hold has a label name of its own (`fleet_merge_hold.py`), so each one
leaves a name in the repository's label list, and a released reading a second.
A release cannot tidy that up: deleting a name in the repository takes it off
every item that carries it, and the list of an item's carriers can be behind, or
answer `[]` once over a label that is on.

A name is therefore retired in steps, at most one in a pass over it:

1. It comes off every pull request that has merged or closed. That is read from
   the pull request itself, right before each removal.
2. When no item in any state shows it, the label is archived. GitHub adds an
   archived label to nothing, and keeps it on what already carries it.
3. When two reads at least RETIRE_WAIT seconds apart, both made while it is
   archived, show no item with it, it is deleted by its node id. A label made
   meanwhile under the same name has another id and survives.

A carrier, a read that fails or a label that is not the one seen before starts
the two readings again. A carrier also undoes the archive this host made. An
open pull request and an issue keep the label whatever else happens.

The evidence is this host's own file. An archive made by another host counts
from what GitHub shows, starts two readings here, and is not undone here.

The label itself is read last before the delete. A person who unarchives it in the
web page and puts it on an item after that read loses it, because GitHub's delete
takes no condition. So does one who reopens a pull request after the read in step 1.

`fleet-claim reconcile` R17 runs it. Without --apply it reads, says what it would
do, and writes nothing, its evidence included. A dispatched session writes
nothing either: a name in the label list is not one session's to delete.

CLI: `fleet_merge_hold_retire.py <owner/repo> --evidence <file> [--apply]`
"""
import argparse
import contextlib
import json
import math
import os
import subprocess
import sys
import time
from pathlib import Path
from urllib.parse import quote

if os.name == "nt":
    import msvcrt
else:
    import fcntl

sys.path.insert(0, str(Path(__file__).resolve().parent))
import fleet_github  # noqa: E402
import fleet_label_guard  # noqa: E402
import fleet_merge_hold as merge_hold  # noqa: E402
from fleet_gate_reader import Unreadable, gh_api  # noqa: E402
from fleet_host_gap import write_atomic  # noqa: E402
from fleet_merge_class import hold_name  # noqa: E402
from fleet_merge_hold import Refused  # noqa: E402

RETIRE_WAIT = 300
# Names read in one pass. Those read longest ago come first, so all get a turn.
NAMES_PER_PASS = 10
PAGE_ROWS = 100
CATALOG_PAGES = 30
CARRIER_PAGES = 10
DELETE_LABEL = ("mutation($id: ID!) { deleteLabel(input: {id: $id}) "
                "{ clientMutationId } }")


def _rows(path, max_pages):
    """A complete REST list. A page that is missing or no list is Unreadable,
    never empty: what is absent here gets deleted."""
    rows = []
    for page in range(1, max_pages + 1):
        joint = "&" if "?" in path else "?"
        found = gh_api(f"{path}{joint}per_page={PAGE_ROWS}&page={page}")
        if not isinstance(found, list) or not all(isinstance(row, dict) for row in found):
            raise Unreadable(f"{path.split('?')[0]} page {page} is no list")
        rows += found
        if len(found) < PAGE_ROWS:
            return rows
    raise Unreadable(f"{path.split('?')[0]} has more than {max_pages * PAGE_ROWS} rows")


def _identity(label):
    """What makes a label the one seen before: its node and when it was archived."""
    node = label.get("node_id") if isinstance(label, dict) else None
    if not node or not isinstance(node, str) or "archived_at" not in label:
        raise Unreadable("a label came back without its id or archive state")
    return {"node_id": node, "archived_at": label["archived_at"]}


def catalog(repo):
    """`{name: identity}` of the generated hold names in the label list."""
    return {row["name"]: _identity(row) for row in _rows(f"repos/{repo}/labels", CATALOG_PAGES)
            if hold_name(str(row.get("name")))}


def carriers(repo, name):
    """The issue rows of every item, in any state, that carries `name`."""
    rows = _rows(f"repos/{repo}/issues?labels={quote(name, safe='')}&state=all", CARRIER_PAGES)
    if not all(type(row.get("number")) is int and name in merge_hold.labels_of(row)
               for row in rows):
        raise Unreadable(f"the items with {name} came back without it")
    return rows


def _label_path(repo, name):
    return f"repos/{repo}/labels/{quote(name, safe='')}"


def _read_identity(repo, name):
    """The label's identity now, or None when the name is gone."""
    label = gh_api(_label_path(repo, name))
    return None if label is None else _identity(label)


def _gh(args, action):
    """The output of one write; None on a 404."""
    try:
        done = fleet_github.run(args, capture_output=True, text=True,
                                timeout=merge_hold.GH_TIMEOUT)
    except (OSError, subprocess.SubprocessError) as exc:
        raise Refused(f"{action} failed: {exc}") from exc
    if done.returncode == 0:
        return done.stdout
    if "HTTP 404" in done.stderr:
        return None
    raise Refused(f"{action} failed: {' '.join(done.stderr.split())}")


def _set_archived(repo, name, archived):
    """Archive or unarchive a label; its identity after it, None when it is gone."""
    action = f"{'' if archived else 'un'}archiving {name}"
    out = _gh(["api", "-X", "PATCH", _label_path(repo, name),
               "-F", f"archived={str(archived).lower()}"], action)
    if out is None:
        return None
    try:
        return _identity(json.loads(out))
    except ValueError as exc:
        raise Refused(f"{action}: the answer is not JSON") from exc


def _detach(repo, number, name):
    """Take `name` off a pull request that is closed at this read."""
    pull = merge_hold.read_pull(repo, number)
    if (pull.get("number") != number or pull.get("state") != "closed"
            or name not in merge_hold.labels_of(pull)):
        return f"left {name} on #{number}: it is not a closed pull request with that label now"
    merge_hold._remove_label(repo, number, name)
    return f"took {name} off #{number}, which is closed"


class Name:
    """One hold name in one pass, with this host's evidence about it: `row` holds
    its identity, `ours` when this host archived it, `empty_at` of the first
    empty reading, and `refused` when GitHub did not archive it."""

    def __init__(self, repo, name, seen, row, now, apply):
        self.repo, self.name, self.now, self.apply = repo, name, now, apply
        same = all(row.get(key) == value for key, value in seen.items())
        self.row = dict(row) if same else dict(seen)
        self.gone = False

    def step(self):
        """Do the one thing that is due; what to say about it."""
        try:
            items = carriers(self.repo, self.name)
            if items:
                return self._carried(items)
            if not self.row["archived_at"]:
                return [self._archive()]
            return self._observe()
        except (Unreadable, Refused) as exc:
            self.row["empty_at"] = None
            return [f"left {self.name} in the label list: {exc}"]

    def _carried(self, items):
        self.row["empty_at"] = None
        lines = []
        if self.row.get("ours"):
            lines.append(self._attempt(self._unarchive))
        for item in items:
            number = item["number"]
            if item.get("pull_request") is None or item.get("state") != "closed":
                if self.row["archived_at"] and not self.row.get("ours"):
                    lines.append(f"{self.name} is archived, not by this host, and is still on "
                                 f"#{number}, where it counts as before")
            elif self.apply:
                lines.append(self._attempt(lambda n=number: _detach(self.repo, n, self.name)))
            else:
                lines.append(f"would take {self.name} off #{number}, which is closed")
        return lines

    def _attempt(self, write):
        """One write among several: its failure leaves the others to be tried."""
        try:
            return write()
        except (Unreadable, Refused) as exc:
            return f"left {self.name} as it is: {exc}"

    def _same_label(self):
        """Read the label again; whether it is still the one in the evidence."""
        live = _read_identity(self.repo, self.name)
        self.gone = live is None
        if live and live != {key: self.row[key] for key in live}:
            self.row = live
            return False
        return not self.gone

    def _unarchive(self):
        if not self.apply:
            return f"would unarchive {self.name}, which is in use"
        if not self._same_label():
            return f"left {self.name} alone: it changed since this host archived it"
        after = _set_archived(self.repo, self.name, False)
        if after and after["archived_at"]:
            raise Refused(f"{self.name} is still archived")
        self.gone, self.row = after is None, after or self.row
        return f"unarchived {self.name}, which is in use"

    def _archive(self):
        if not self.apply:
            return f"would archive {self.name}, which nothing carries"
        after = _set_archived(self.repo, self.name, True)
        if after is None:
            self.gone = True
            return f"{self.name} is already gone"
        done = bool(after["archived_at"])
        self.row = {**after, "ours": done, "refused": not done}
        return (f"archived {self.name}, which nothing carries" if done else
                f"left {self.name} in the label list: GitHub did not archive it")

    def _observe(self):
        first = self.row.get("empty_at")
        if first is None or self.now < first:
            self.row["empty_at"] = self.now
            return []
        if self.now - first < RETIRE_WAIT:
            return []
        if not self.apply:
            return [f"would delete {self.name}, which nothing carries"]
        return [self._delete()]

    def _delete(self):
        if not self._same_label():
            return f"{self.name} is already gone" if self.gone else (
                f"left {self.name} in the label list: it changed since the first reading")
        node = self.row["node_id"]
        try:
            if _gh(["api", "graphql", "-f", f"query={DELETE_LABEL}", "-f", f"id={node}"],
                   f"deleting {self.name}") is None:
                raise Refused(f"deleting {self.name} failed: HTTP 404")
        except Refused:
            live = _read_identity(self.repo, self.name)
            if live and live["node_id"] == node:
                raise
            self.gone = True
            return f"{self.name} is already gone"
        self.gone = True
        return f"deleted {self.name}, which nothing carries"


# --- this host's evidence ------------------------------------------------------


def _valid(row):
    """Whether an evidence row can be used. A damaged one is no evidence."""
    return (isinstance(row, dict) and isinstance(row.get("node_id"), str)
            and isinstance(row.get("archived_at", 0), (str, type(None)))
            and (row.get("empty_at") is None or type(row["empty_at"]) in (int, float)
                 and math.isfinite(row["empty_at"]))
            and type(row.get("visited", 0)) is int
            and all(type(row.get(key, False)) is bool for key in ("ours", "refused")))


def load(path):
    """`{repo: {name: row}}` as saved, without what is damaged."""
    try:
        saved = json.loads(Path(path).read_text(encoding="utf-8"))
    except (OSError, ValueError):
        saved = {}
    if not isinstance(saved, dict):
        return {}
    return {repo: {name: row for name, row in rows.items() if _valid(row)}
            for repo, rows in saved.items() if isinstance(rows, dict)}


@contextlib.contextmanager
def _only_one(path):
    """Whether this is the one pass on this host, while the block runs."""
    with open(f"{path}.lock", "a+b") as handle:
        try:
            if os.name == "nt":
                handle.seek(0)
                msvcrt.locking(handle.fileno(), msvcrt.LK_NBLCK, 1)
            else:
                fcntl.flock(handle, fcntl.LOCK_EX | fcntl.LOCK_NB)
        except OSError:
            yield False
            return
        yield True


def retire(repo, path, now, apply):
    """One pass over the names of `repo`, as the lines to print."""
    evidence = load(path)
    rows = evidence.setdefault(repo, {})

    def save():
        if apply:
            write_atomic(Path(path), evidence)

    try:
        names = catalog(repo)
    except Unreadable as exc:
        for row in rows.values():
            row["empty_at"] = None
        save()
        yield f"retired no label names of {repo}: {exc}"
        return
    for name in rows.keys() - names.keys():
        del rows[name]

    def visited(name):
        return rows.get(name, {}).get("visited", 0)

    def refused(name):
        row = rows.get(name, {})
        return row.get("refused") and {key: row[key] for key in names[name]} == names[name]

    # The number of this pass, one above every earlier one.
    turn = 1 + max(map(visited, rows), default=0)
    due = sorted((name for name in names if not refused(name)),
                 key=lambda name: (visited(name), name))
    for name in due[:NAMES_PER_PASS]:
        one = Name(repo, name, names[name], rows.get(name, {}), now, apply)
        lines = one.step()
        if one.gone:
            rows.pop(name, None)
        else:
            rows[name] = {"empty_at": None, **one.row, "visited": turn}
        save()
        yield from lines
    save()


def main(argv=None):
    parser = argparse.ArgumentParser(description="Retire merge-hold label names nothing carries.")
    parser.add_argument("repo")
    parser.add_argument("--evidence", required=True, metavar="FILE")
    parser.add_argument("--apply", action="store_true")
    args = parser.parse_args(argv)
    if args.apply and fleet_label_guard.dispatched():
        print(f"R17 retires no label names of {args.repo} from a dispatched session")
        return 0
    # Only tests set this clock.
    now = float(os.environ.get("FLEET_MERGE_HOLD_NOW") or time.time())
    try:
        if not args.apply:
            for line in retire(args.repo, args.evidence, now, False):
                print(f"R17 {line}")
            return 0
        with _only_one(args.evidence) as alone:
            for line in retire(args.repo, args.evidence, now, True) if alone else ():
                print(f"R17 {line}")
    except OSError as exc:
        print(f"R17 stopped retiring label names of {args.repo}: {exc}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
