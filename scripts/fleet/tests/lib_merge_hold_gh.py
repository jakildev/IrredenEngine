#!/usr/bin/env python3
"""Stateful `gh` stand-in for the merge-hold suites: labels, their events,
comments, and the state of an issue or a pull request.

Run as `gh` from a suite's PATH bin (with the `gh.bat` twin on native Windows),
or called in process: `run` has the shape of `fleet_github.run`. It models only
the calls fleet_merge_hold.py makes and exits 99 on any other.

Env:
  HOLD_GH_STATE   the JSON state file, rewritten by each mutation
  HOLD_GH_LOG     one line per call; `WRITE ` starts a mutation

State, built by `item` and `new_state`:
  {"next": int, "fail": [path fragments answered with HTTP 502],
   "items": {"<owner/repo>#<N>": {"pull": bool, "state", "merged_at", "head",
       "labels": [...], "events": [...], "comments": [...],
       optional "moved": "<owner/repo>" for a transferred issue}},
   optional "on_delete": {"label": <name>, optional "record": {...}, optional
       "fail": [path fragments]}: a second session applies the label again, with
       that record, just before the next label DELETE reaches GitHub, and the
       fragments fail from then on}
"""
import contextlib
import io
import json
import os
import subprocess
import sys
from pathlib import Path
from urllib.parse import parse_qs, unquote, urlsplit

FLEET = "jakildev"
STAMP = "2026-10-20T10:00:00Z"


def item(pull=True, state="open", merged_at=None, head="a" * 40, labels=(), **extra):
    return {"pull": pull, "state": state, "merged_at": merged_at, "head": head,
            "labels": list(labels), "events": [], "comments": [], **extra}


def new_state(**items):
    return {"next": 100, "fail": [], "items": items}


def load():
    return json.loads(Path(os.environ["HOLD_GH_STATE"]).read_text(encoding="utf-8"))


def save(state):
    Path(os.environ["HOLD_GH_STATE"]).write_text(json.dumps(state), encoding="utf-8")


def take_id(state):
    state["next"] += 1
    return state["next"]


def label_on(state, key, name):
    """Apply a label as GitHub does: no event when it is already on."""
    row = state["items"][key]
    if name not in row["labels"]:
        row["labels"].append(name)
        row["events"].append({"id": take_id(state), "event": "labeled",
                              "label": {"name": name}, "created_at": STAMP})
    return max((e["id"] for e in row["events"]), default=None)


def label_off(state, key, name):
    row = state["items"][key]
    row["labels"].remove(name)
    row["events"].append({"id": take_id(state), "event": "unlabeled",
                          "label": {"name": name}, "created_at": STAMP})


def comment(state, key, body, login=FLEET):
    number = take_id(state)
    state["items"][key]["comments"].append(
        {"id": number, "body": body, "created_at": STAMP,
         "html_url": f"https://github.com/{key.replace('#', '/pull/')}#issuecomment-{number}",
         "user": {"login": login, "type": "User"}, "performed_via_github_app": None})
    return number


class Failed(Exception):
    def __init__(self, message, code=1):
        super().__init__(message)
        self.code = code


def _log(line):
    with open(os.environ["HOLD_GH_LOG"], "a", encoding="utf-8") as handle:
        handle.write(line + "\n")


def _page(rows, query):
    size, page = (int(query.get(key, [default])[0]) for key, default in
                  (("per_page", 30), ("page", 1)))
    return json.dumps(rows[(page - 1) * size:page * size])


def _read(state, path):
    parts = urlsplit(path)
    words = parts.path.split("/")
    repo, kind, number = "/".join(words[1:3]), words[3], words[4]
    row = state["items"].get(f"{repo}#{number}")
    if row is None or (kind == "pulls" and not row["pull"]):
        raise Failed("gh: Not Found (HTTP 404)")
    query = parse_qs(parts.query)
    if words[5:] in (["events"], ["comments"]) and kind == "issues":
        return _page(row[words[5]], query)
    shown = {"number": int(number), "state": row["state"],
             "labels": [{"name": name} for name in row["labels"]]}
    if words[5:] or query or kind not in ("issues", "pulls"):
        raise Failed("unmodeled read " + path, 99)
    if kind == "pulls":
        return json.dumps({**shown, "head": {"sha": row["head"]}, "merged_at": row["merged_at"]})
    shown["repository_url"] = "https://api.github.com/repos/" + row.get("moved", repo)
    if row["pull"]:
        shown["pull_request"] = {"merged_at": row["merged_at"]}
    return json.dumps(shown)


def answer(argv, stdin):
    state = load()
    target = next((word for word in argv if word.startswith("repos/")), "")
    write = argv[:2] in (["api", "-X"], ["pr", "comment"])
    _log(("WRITE " if write else "") + " ".join(argv))
    if any(fragment in " ".join(argv) for fragment in state["fail"]):
        raise Failed("gh: Bad Gateway (HTTP 502)")
    words = target.split("/")
    key = "/".join(words[1:3]) + "#" + words[4] if len(words) > 4 else ""
    if argv[:1] == ["api"] and target and argv[2:] in ([], ["--paginate"]):
        return _read(state, target)
    if argv[:3] == ["api", "-X", "POST"] and words[5:] == ["labels"] and argv[4] == "-f" \
            and argv[5].startswith("labels[]=") and len(argv) == 6:
        label_on(state, key, argv[5].partition("=")[2])
        save(state)
        return "[]"
    if argv[:3] == ["api", "-X", "DELETE"] and words[5:6] == ["labels"] and len(argv) == 4:
        name = unquote(words[6])
        again = state.pop("on_delete", None)
        if again:
            label_off(state, key, again["label"])
            event = label_on(state, key, again["label"])
            if again.get("record"):
                record = {"v": 1, "event": event, **again["record"]}
                comment(state, key, f"<!-- fleet-merge-hold {json.dumps(record)} -->\nheld")
            state["fail"] += again.get("fail", [])
        if name not in state["items"][key]["labels"]:
            raise Failed("gh: Label does not exist (HTTP 404)")
        label_off(state, key, name)
        save(state)
        return "[]"
    if argv[:2] == ["pr", "comment"] and argv[3:4] == ["--repo"] and argv[5:] == ["--body-file",
                                                                                 "-"]:
        key = f"{argv[4]}#{argv[2]}"
        comment(state, key, stdin)
        save(state)
        return state["items"][key]["comments"][-1]["html_url"]
    raise Failed("unmodeled " + " ".join(argv), 99)


def run(args, *_unused, **kwargs):
    """`fleet_github.run`, answered in this process."""
    try:
        return subprocess.CompletedProcess(args, 0, answer(list(args), kwargs.get("input")), "")
    except Failed as exc:
        return subprocess.CompletedProcess(args, exc.code, "", f"{exc}\n")


def environment(path):
    """The variables that put the state file and the log under `path`."""
    log = Path(path, "hold-gh.log")
    log.touch()
    return {"HOLD_GH_STATE": str(Path(path, "hold-state.json")), "HOLD_GH_LOG": str(log)}


def writes():
    log = Path(os.environ["HOLD_GH_LOG"]).read_text(encoding="utf-8")
    return [line.removeprefix("WRITE ") for line in log.splitlines() if line.startswith("WRITE ")]


def tool(module, *args):
    """`(status, stdout, stderr)` of the hold command, run in this process."""
    out, err = io.StringIO(), io.StringIO()
    with contextlib.redirect_stdout(out), contextlib.redirect_stderr(err):
        try:
            status = module.main(list(args))
        except SystemExit as exc:
            status = exc.code
    return status, out.getvalue(), err.getvalue()


if __name__ == "__main__":
    stdin = sys.stdin.read() if sys.argv[-1:] == ["-"] else None
    try:
        print(answer(sys.argv[1:], stdin))
    except Failed as exc:
        print(exc, file=sys.stderr)
        sys.exit(exc.code)
