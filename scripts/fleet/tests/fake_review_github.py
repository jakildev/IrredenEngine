#!/usr/bin/env python3
"""A stateful `gh` for the review-transaction suites.

One PR whose reviews, labels and label events behave like GitHub's: a label
edit makes an event only when it changes the set, a login holds one pending
review, a pending review is served only to its author, and a submitted one can
be neither edited nor deleted. An argument shape it does not model exits 64.

State is the JSON file $FAKE_GH_STATE (`new_state()`); suites edit it between
calls. `log` records every write. `faults` is consumed in order, each entry
matched once against `<METHOD> <endpoint>`:
  {"match": "PUT reviews", "mode": "fail"}   nothing happens, exit 1
  {"match": "PUT reviews", "mode": "lost"}   it happens, exit 1
  {"match": "GET events", "mode": "ok", "then": [["label", "x"], ["head", "y"]]}
`then` applies after the matched call, so another actor can act between two.
"""
import json
import os
import re
import sys

REPO = "owner/engine"


def new_state(number=7, head="a" * 40, labels=(), login="jakildev", viewer=None):
    return {"number": number, "head": head, "labels": list(labels), "login": login,
            "viewer": viewer or login, "reviews": [], "comments": [], "events": [], "next_id": 100,
            "log": [], "faults": [], "draft": False}


def _id(state):
    state["next_id"] += 1
    return state["next_id"]


def set_label(state, name, on=True, actor="jakildev"):
    if (name in state["labels"]) == on:
        return
    if on:
        state["labels"].append(name)
    else:
        state["labels"].remove(name)
    state["events"].append({"id": _id(state), "event": "labeled" if on else "unlabeled",
                            "label": {"name": name}, "actor": {"login": actor},
                            "created_at": "2026-12-19T00:00:00Z"})


def _apply(state, step):
    kind, value = step
    if kind == "head":
        state["head"] = value
    else:
        set_label(state, value, kind == "label", "evin-other")


class Unmodeled(Exception):
    pass


def _require(condition, args):
    if not condition:
        raise Unmodeled(" ".join(args))


def _review(state, review_id):
    return next((r for r in state["reviews"] if r["id"] == int(review_id)), None)


def _reviews_write(state, method, rest, payload):
    """(exit code, answer) of one reviews write."""
    if method == "POST" and not rest:
        if (payload.get("event") or payload["commit_id"] != state["head"]
                or any(r["state"] == "PENDING" and r["user"]["login"] == state["viewer"]
                       for r in state["reviews"])):
            return 1, "422"
        # A REST review row always carries its author's association, and the
        # head-review reader drops a row without a trusted one.
        review = {"id": _id(state), "user": {"login": state["viewer"]}, "state": "PENDING",
                  "author_association": "OWNER",
                  "commit_id": payload["commit_id"], "body": payload["body"]}
        state["reviews"].append(review)
        return 0, review
    review = _review(state, rest[0])
    if review is None or review["user"]["login"] != state["viewer"] or review["state"] != "PENDING":
        return 1, "404"
    if method == "PUT" and len(rest) == 1:
        review["body"] = payload["body"]
    elif method == "DELETE" and len(rest) == 1:
        state["reviews"].remove(review)
    elif method == "POST" and rest[1:] == ["events"]:
        if payload["event"] != "COMMENT":
            return 1, "422"
        review.update(state="COMMENTED", body=payload["body"],
                      submitted_at="2026-12-19T01:00:00Z")
    else:
        return 64, "unmodeled review write"
    return 0, review


def _api(state, args, stdin):
    rest, method, paginate, payload, jq, fields = list(args[1:]), "GET", False, None, None, {}
    endpoint = None
    while rest:
        arg = rest.pop(0)
        if arg == "-X":
            method = rest.pop(0)
        elif arg == "--paginate":
            paginate = True
        elif arg == "--input":
            _require(rest.pop(0) == "-", args)
            payload = json.loads(stdin)
        elif arg == "--jq":
            jq = rest.pop(0)
        elif arg == "-f":
            key, value = rest.pop(0).split("=", 1)
            fields[key] = value
        else:
            _require(endpoint is None and not arg.startswith("-"), args)
            endpoint = arg
    visible = [r for r in state["reviews"]
               if r["state"] != "PENDING" or r["user"]["login"] == state["viewer"]]
    if endpoint == "user":
        _require(jq in (None, ".login"), args)
        return "GET user", 0, state["viewer"] if jq else json.dumps({"login": state["viewer"]})
    if endpoint == "graphql":
        _require(paginate and "reviews(states:PENDING" in fields["query"], args)
        nodes = [{"number": state["number"], "headRefOid": state["head"], "reviews": {"nodes": [
            {"body": r["body"], "state": r["state"], "author": r["user"],
             "commit": {"oid": r["commit_id"]}} for r in visible if r["state"] == "PENDING"]}}]
        return "GET graphql", 0, json.dumps({"data": {"repository": {"pullRequests": {
            "pageInfo": {"hasNextPage": False, "endCursor": None}, "nodes": nodes}}}})
    _require(jq is None or jq.startswith(".[] | select(.state != "), args)
    base = f"repos/{REPO}/"
    if endpoint == f"{base}pulls/{state['number']}" and method == "GET":
        return "GET pull", 0, json.dumps({
            "head": {"sha": state["head"]}, "labels": [{"name": x} for x in state["labels"]]})
    if endpoint == f"{base}issues/{state['number']}/events?per_page=100":
        _require(paginate and method == "GET", args)
        return "GET events", 0, json.dumps(state["events"])
    if endpoint == f"{base}issues/{state['number']}/comments?per_page=100":
        _require(paginate and method == "GET", args)
        return "GET comments", 0, json.dumps(state["comments"])
    if endpoint == f"{base}issues/{state['number']}/comments":
        _require(method == "POST" and payload and "body" in payload, args)
        return "POST comments", None, payload
    match = re.fullmatch(rf"{re.escape(base)}pulls/{state['number']}/reviews((?:/\w+)*)"
                         r"(?:\?per_page=100)?", endpoint or "")
    _require(match, args)
    if method == "GET":
        _require(paginate and not match.group(1), args)
        if jq:
            return "GET reviews", 0, "\n".join(
                r["commit_id"] for r in visible if r["state"] != "PENDING")
        return "GET reviews", 0, json.dumps(visible)
    return f"{method} reviews", None, (method, match.group(1).split("/")[1:], payload)


def _view(state, args):
    _require(args[2] == str(state["number"]), args)
    flags = dict(zip(args[3::2], args[4::2]))
    _require(set(flags) <= {"--repo", "--json", "--jq"}, args)
    answer = {"labels": ".labels[].name", "url,labels": ".url, .labels[].name",
              "headRefOid": ".headRefOid", "isDraft": ".isDraft"}
    _require(flags.get("--jq") == answer.get(flags.get("--json")), args)
    url = f"https://github.com/{flags.get('--repo', REPO)}/pull/{state['number']}"
    return "GET " + flags["--json"].removeprefix("url,"), 0, {
        "labels": "\n".join(state["labels"]), "url,labels": "\n".join([url, *state["labels"]]),
        "headRefOid": state["head"],
        "isDraft": str(state["draft"]).lower()}[flags["--json"]]


def call(state, args, stdin=None):
    """(exit code, stdout, stderr) of one `gh <args>`, updating `state`."""
    if args[0] == "api":
        name, code, answer = _api(state, args, stdin)
    elif args[:2] == ["pr", "view"]:
        name, code, answer = _view(state, args)
    elif args[:2] == ["pr", "edit"]:
        _require(args[2] == str(state["number"]), args)
        name, code, answer = "EDIT labels", None, None
    else:
        raise Unmodeled(" ".join(args))
    fault = {}
    if state["faults"] and state["faults"][0]["match"] == name:
        fault = state["faults"].pop(0)
    mode = fault.get("mode", "ok")
    if mode == "fail":
        code, answer = 1, "injected failure"
    elif name == "EDIT labels":
        for flag, value in zip(args[3::2], args[4::2]):
            _require(flag in ("--add-label", "--remove-label", "--repo"), args)
            for label in () if flag == "--repo" else value.split(","):
                set_label(state, label, flag == "--add-label")
        code, answer = 0, ""
        state["log"].append(name)
    elif name == "POST comments":
        comment = {**answer, "id": _id(state), "user": {"login": state["viewer"]}}
        state["comments"].append(comment)
        state["log"].append(name)
        code, answer = 0, json.dumps(comment)
    elif code is None:
        code, answer = _reviews_write(state, *answer)
        if code == 0:
            state["log"].append(name)
        answer = json.dumps(answer) if code == 0 else answer
    if mode == "lost":
        code, answer = 1, "injected lost answer"
    for step in fault.get("then", ()):
        _apply(state, step)
    return (code, answer + "\n", "") if code == 0 else (code, "", answer + "\n")


def main():
    path = os.environ["FAKE_GH_STATE"]
    with open(path, encoding="utf-8") as handle:
        state = json.load(handle)
    stdin = sys.stdin.read() if "--input" in sys.argv else None
    try:
        code, out, err = call(state, sys.argv[1:], stdin)
    except Unmodeled as exc:
        code, out, err = 64, "", f"fake gh: unmodeled call: {exc}\n"
    with open(path, "w", encoding="utf-8") as handle:
        json.dump(state, handle)
    sys.stdout.write(out)
    sys.stderr.write(err)
    return code


if __name__ == "__main__":
    sys.exit(main())
