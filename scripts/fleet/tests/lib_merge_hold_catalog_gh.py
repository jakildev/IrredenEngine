#!/usr/bin/env python3
"""The repository's label list, on top of `lib_merge_hold_gh`: what GitHub does
when a label is listed, archived, put on while archived, or deleted there.

Used as `gh` or in process like that module, over the same state and log, with
these keys more in the state:

  "catalog": {name: {"node_id", "archived_at"}} of the one repository; a label
             that an item carries is in it from the next call on
  "empty_reads": numbers of the carrier reads, from 1, that answer `[]` whatever
             carries the label
  "carrier_reads": how many were asked for
  "discussions": {number: [labels]} of the one repository

Deleting a label takes it off every item, as on GitHub. The issue list shows no
discussion, and the list of discussions takes no label filter.
"""
import json
import subprocess
import sys
from pathlib import Path
from urllib.parse import parse_qs, unquote, urlsplit

sys.path.insert(0, str(Path(__file__).resolve().parent))
import lib_merge_hold_gh as gh  # noqa: E402

DELETE = "mutation($id: ID!) { deleteLabel(input: {id: $id}) { clientMutationId } }"


def add(state, name, archived_at=None):
    """A new label of that name, whatever was there before."""
    state.setdefault("catalog", {})[name] = {
        "node_id": f"LA_{gh.take_id(state)}", "archived_at": archived_at}


def labelled(state):
    """The label list of every item, discussions included."""
    return [*(row["labels"] for row in state["items"].values()),
            *state.get("discussions", {}).values()]


def sync(state):
    for labels in labelled(state):
        for name in labels:
            if name not in state.setdefault("catalog", {}):
                add(state, name)


def delete(state, node):
    """Delete the label with that id, or None when there is none."""
    name = next((n for n, row in state["catalog"].items() if row["node_id"] == node), None)
    if name is not None:
        del state["catalog"][name]
        for labels in labelled(state):
            labels[:] = [other for other in labels if other != name]
    return name


def _carriers(state, repo, query):
    state["carrier_reads"] = state.get("carrier_reads", 0) + (query.get("page") in (None, ["1"]))
    if state["carrier_reads"] in state.get("empty_reads", ()):
        return "[]"
    wanted, which = query["labels"][0], query.get("state", ["open"])[0]
    rows = []
    for key, row in state["items"].items():
        home, number = key.split("#")
        if home == repo and wanted in row["labels"] and which in ("all", row["state"]):
            shown = {"number": int(number), "state": row["state"],
                     "labels": [{"name": name} for name in row["labels"]]}
            if row["pull"]:
                shown["pull_request"] = {"merged_at": row["merged_at"]}
            rows.append(shown)
    return gh._page(rows, query)


def _discussions(state, fields):
    """A page of 100 discussions; the cursor is the number of rows before it."""
    rows = [{"number": int(number),
             "labels": {"totalCount": len(labels), "nodes": [{"name": name} for name in labels]}}
            for number, labels in state.get("discussions", {}).items()]
    start = int(fields.get("after", 0))
    return json.dumps({"data": {"repository": {"discussions": {
        "pageInfo": {"hasNextPage": len(rows) > start + 100, "endCursor": str(start + 100)},
        "nodes": rows[start:start + 100]}}}})


def is_write(argv):
    return argv[1:2] == ["-X"] or argv[1:2] == ["graphql"] and "query=mutation" in " ".join(argv)


def _catalog(state, argv):
    """The answer to a call about the label list; None for any other call."""
    if argv[:2] == ["api", "graphql"] and "discussions(" in argv[3]:
        return _discussions(state, dict(word.split("=", 1) for word in argv[5::2]))
    if argv[:2] == ["api", "graphql"]:
        if argv[2:5] != ["-f", f"query={DELETE}", "-f"] or not argv[5].startswith("id="):
            raise gh._unmodeled(argv)
        node = argv[5].removeprefix("id=")
        if delete(state, node) is None:
            raise gh.Failed(f"gh: Could not resolve to a node with the global id of '{node}'")
        return "{}"
    target = next((word for word in argv if word.startswith("repos/")), "")
    parts = urlsplit(target)
    words, query = parts.path.split("/"), parse_qs(parts.query)
    repo, rest = "/".join(words[1:3]), words[3:]
    catalog = state["catalog"]
    if argv[:1] != ["api"] or not rest:
        return None
    if argv[2:] == [] and rest == ["labels"]:
        return gh._page([{"name": name, **row} for name, row in catalog.items()], query)
    if argv[2:] == [] and rest == ["issues"] and "labels" in query:
        return _carriers(state, repo, query)
    if argv[1:3] == ["-X", "POST"] and rest[2:] == ["labels"]:
        row = catalog.get(argv[5].partition("=")[2])
        if row and row["archived_at"]:
            raise gh.Failed("gh: Archived labels cannot be added (HTTP 422)")
        return None
    if rest[:1] != ["labels"] or len(rest) != 2:
        return None
    name = unquote(rest[1])
    if name not in catalog:
        raise gh.Failed("gh: Not Found (HTTP 404)")
    if argv[1:3] == ["-X", "PATCH"] and argv[4:] in (["-F", "archived=true"],
                                                     ["-F", "archived=false"]):
        stamp = gh.take_id(state)
        catalog[name]["archived_at"] = (
            f"2026-10-20T{stamp // 3600 % 24:02}:{stamp // 60 % 60:02}:{stamp % 60:02}Z"
            if argv[5] == "archived=true" and not state.get("never_archives") else None)
    elif argv[2:]:
        raise gh._unmodeled(argv)
    return json.dumps({"name": name, **catalog[name]})


def answer(argv, stdin):
    state = gh.load()
    sync(state)
    line = " ".join(" ".join(argv).split())
    failed = any(fragment in line for fragment in state["fail"])
    try:
        found = "" if failed else _catalog(state, argv)
    finally:
        gh.save(state)
    if found is None:
        return gh.answer(argv, stdin)
    gh._log(("WRITE " if is_write(argv) else "") + line)
    if failed or any(fragment in line for fragment in state.get("lost", ())):
        raise gh.Failed("gh: Bad Gateway (HTTP 502)")
    return found


def run(args, *_unused, **kwargs):
    """`fleet_github.run`, answered in this process."""
    try:
        return subprocess.CompletedProcess(args, 0, answer(list(args), kwargs.get("input")), "")
    except gh.Failed as exc:
        return subprocess.CompletedProcess(args, exc.code, "", f"{exc}\n")


if __name__ == "__main__":
    text = sys.stdin.read() if sys.argv[-1:] == ["-"] else None
    try:
        print(answer(sys.argv[1:], text))
    except gh.Failed as exc:
        print(exc, file=sys.stderr)
        sys.exit(exc.code)
