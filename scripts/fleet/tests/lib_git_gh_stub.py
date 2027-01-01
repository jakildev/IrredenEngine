#!/usr/bin/env python3
"""Hermetic `gh` stub whose git facts come from a bare repository.

Copied into a suite's PATH bin as `gh` (plus a `gh.bat` twin), never run as a
suite. The name avoids the test_* pattern. Heads, branch tips, blobs, changed
files and ancestry are read from the origin at call time, so a real push or
commit changes what the next call answers. Pull-request metadata, events and
posted commit statuses live in one JSON state file.

Env:
  GH_STUB_ORIGIN    the bare repository
  GH_STUB_STATE     JSON state file (read, and rewritten by a status POST)
  GH_STUB_MISSES    one line per call shape the stub does not model

State:
  {"clock": seconds since EPOCH,
   "pulls": {"<N>": {"branch", "base", "labels": [names],
                     "events": [REST issue events]}},
   "statuses": {"<sha>": [REST statuses, newest first, one per context]}}

Every head carries one finished, green `gate` check and a review by the
owner; every other check is a posted status. An unmodeled command, flag,
field, route or `--jq` program is recorded and exits 64.
"""

import base64
import datetime as dt
import json
import os
import subprocess
import sys
import urllib.parse

SLUG = "jakildev/IrredenEngine"
OWNER = "jakildev"
EPOCH = dt.datetime(2026, 11, 10, 12, 0, 0)
WORKFLOW = ".github/workflows/gate.yml"
HEAD_RUN, MASTER_RUN, SUITE = 700, 9001, 5
EXIT_UNMODELED = 64

VALUE_FLAGS = {
    "pr": {"--repo", "--state", "--limit", "--json"},
    "issue": {"--repo", "--state", "--limit", "--json"},
    "api": {"--method", "-f", "--jq"},
}
SWITCHES = {"pr": set(), "issue": set(), "api": {"--paginate", "--slurp"}}
JSON_FIELDS = {
    "pr": {"number", "title", "body", "state", "isDraft", "url", "headRefOid", "headRefName",
           "baseRefName", "labels", "mergeable", "mergeStateStatus", "statusCheckRollup",
           "changedFiles", "reviews", "author", "isCrossRepository", "closingIssuesReferences",
           "updatedAt"},
    "issue": {"number", "title", "body", "labels", "url", "createdAt", "updatedAt", "author"},
}


def stamp(seconds):
    return (EPOCH + dt.timedelta(seconds=seconds)).strftime("%Y-%m-%dT%H:%M:%SZ")


def miss(why):
    line = f"{why}: {' '.join(sys.argv[1:])}"
    with open(os.environ["GH_STUB_MISSES"], "a", encoding="utf-8") as f:
        f.write(line + "\n")
    print(f"stub gh: unmodeled ({line})", file=sys.stderr)
    sys.exit(EXIT_UNMODELED)


def not_found():
    print("gh: Not Found (HTTP 404)", file=sys.stderr)
    sys.exit(1)


def git(*args):
    """stdout of a git command on the origin, or None when it fails."""
    proc = subprocess.run(["git", "-C", os.environ["GH_STUB_ORIGIN"], *args], capture_output=True)
    return proc.stdout.decode("utf-8") if proc.returncode == 0 else None


def object_id(rev):
    found = git("rev-parse", "--verify", "--quiet", rev)
    return found.strip() if found else None


def load():
    with open(os.environ["GH_STUB_STATE"], encoding="utf-8") as f:
        return json.load(f)


def save(state):
    with open(os.environ["GH_STUB_STATE"], "w", encoding="utf-8") as f:
        json.dump(state, f, indent=1, sort_keys=True)


def parse(kind, argv):
    """(positionals, {flag: [values]}) with the flags `kind` accepts."""
    positional, flags = [], {}
    rest = iter(argv)
    for token in rest:
        if token in VALUE_FLAGS[kind]:
            value = next(rest, None)
            if value is None:
                miss("flag without a value")
            flags.setdefault(token, []).append(value)
        elif token in SWITCHES[kind]:
            flags[token] = []
        elif token.startswith("-"):
            miss("flag")
        else:
            positional.append(token)
    return positional, flags


# --- pull requests ------------------------------------------------------------------

def changed_files(pull, head):
    """The pull request's changed-file rows. A rename is one row, at its new
    path, with the old one in `previous_filename`."""
    rows = []
    for line in git("diff", "--name-status", "-M", f"{pull['base']}...{head}").splitlines():
        status, *paths = line.split("\t")
        row = {"filename": paths[-1]}
        if status.startswith("R"):
            row["previous_filename"] = paths[0]
        rows.append(row)
    return rows


def rollup(state, head):
    rows = [{"__typename": "CheckRun", "name": "gate", "workflowName": "Gate",
             "status": "COMPLETED", "conclusion": "SUCCESS", "completedAt": stamp(0),
             "detailsUrl": f"https://example.invalid/actions/runs/{HEAD_RUN}/job/1"}]
    for status in state["statuses"].get(head, []):
        rows.append({"__typename": "StatusContext", "context": status["context"],
                     "state": status["state"].upper(), "startedAt": status["created_at"],
                     "targetUrl": ""})
    return rows


def pull_view(state, number):
    pull = state["pulls"][number]
    head = object_id(f"refs/pull/{number}/head")
    checks = rollup(state, head)
    settled = all("SUCCESS" in (row.get("conclusion"), row.get("state")) for row in checks)
    return {
        "number": int(number), "title": f"fixture {number}", "body": "", "state": "OPEN",
        "isDraft": False, "url": f"https://example.invalid/pull/{number}",
        "headRefOid": head, "headRefName": pull["branch"], "baseRefName": pull["base"],
        "labels": [{"name": name} for name in pull["labels"]],
        "mergeable": "MERGEABLE", "mergeStateStatus": "CLEAN" if settled else "UNSTABLE",
        "statusCheckRollup": checks, "changedFiles": len(changed_files(pull, head)),
        "reviews": [{"author": {"login": OWNER}, "body": "Reviewed.", "commit": {"oid": head},
                     "state": "COMMENTED", "submittedAt": stamp(0)}],
        "author": {"login": OWNER}, "isCrossRepository": False,
        "closingIssuesReferences": [], "updatedAt": stamp(state["clock"]),
    }


def listing_command(kind, argv):
    state = load()
    positional, flags = parse(kind, argv[1:])
    if flags.get("--repo") != [SLUG] or "--json" not in flags:
        miss("repository or fields")
    fields = flags["--json"][0].split(",")
    if not JSON_FIELDS[kind].issuperset(fields):
        miss("json field")

    def view(number):
        full = pull_view(state, number)
        return {name: full[name] for name in fields}

    if argv[0] == "list" and not positional and flags.get("--state") == ["open"]:
        if kind == "issue":
            return []
        return [view(number) for number in sorted(state["pulls"], key=int, reverse=True)]
    if kind == "pr" and argv[0] == "view" and len(positional) == 1:
        if positional[0] not in state["pulls"]:
            not_found()
        return view(positional[0])
    return miss("subcommand")


# --- REST ---------------------------------------------------------------------------

def workflow_run(run_id):
    return {"id": run_id, "path": WORKFLOW, "name": "Gate", "status": "completed",
            "conclusion": "success", "created_at": stamp(0), "check_suite_id": SUITE}


def contents(path, ref):
    oid = object_id(f"{ref}:{path}")
    if oid is None:
        not_found()
    if git("cat-file", "-t", oid).strip() == "tree":
        names = git("ls-tree", "--name-only", oid).splitlines()
        return [{"name": name, "path": f"{path}/{name}", "type": "file"} for name in names]
    blob = git("cat-file", "blob", oid)
    return {"sha": oid, "content": base64.b64encode(blob.encode("utf-8")).decode("ascii")}


def compare(span):
    base, _, head = span.partition("...")
    commits = [{"sha": row.split()[0], "parents": [{"sha": sha} for sha in row.split()[1:]]}
               for row in git("rev-list", "--parents", f"{base}..{head}").splitlines()]
    behind = git("rev-list", "--count", f"{head}..{base}").strip() != "0"
    if commits:
        status = "diverged" if behind else "ahead"
    else:
        status = "behind" if behind else "identical"
    return {"status": status, "total_commits": len(commits), "commits": commits}


def get(state, route, query):
    """The body of one GET on the engine repository."""
    parts = route.split("/")
    if route == "":
        return {"default_branch": "master"}
    if route == "commits/master":
        return {"sha": object_id("refs/heads/master")}
    if route.startswith("git/ref/heads/"):
        sha = object_id(f"refs/heads/{route[len('git/ref/heads/'):]}")
        return {"object": {"sha": sha}} if sha else not_found()
    if parts[0] == "commits" and parts[2:] == ["status"]:
        return {"statuses": state["statuses"].get(parts[1], [])}
    if parts[0] == "commits" and parts[2:] == ["check-runs"] and query.get("filter") == "latest":
        return {"check_runs": [{"id": 1, "name": "gate", "status": "completed",
                                "conclusion": "success", "check_suite": {"id": SUITE}}]}
    if parts[0] == "contents":
        return contents("/".join(parts[1:]), query.get("ref", "master"))
    if route == "actions/runs" and "head_sha" in query:
        return {"total_count": 1, "workflow_runs": [workflow_run(HEAD_RUN)]}
    if route == "actions/workflows/gate.yml/runs" and query.get("branch") == "master":
        return {"total_count": 1, "workflow_runs": [workflow_run(MASTER_RUN)]}
    if parts[:2] == ["actions", "runs"] and parts[3:] == ["jobs"]:
        return {"total_count": 1, "jobs": [{"id": 1, "conclusion": "success"}]}
    if parts[0] == "compare" and len(parts) == 2:
        return compare(parts[1])
    if route == "issues" and query.get("labels") == "fleet:master-red":
        return []
    if route == "pulls" and "base" in query:
        return [{"number": int(number), "labels": [{"name": name} for name in pull["labels"]]}
                for number, pull in state["pulls"].items() if pull["base"] == query["base"]]
    if len(parts) == 3 and parts[1] in state["pulls"]:
        pull = state["pulls"][parts[1]]
        if parts[0] == "pulls" and parts[2] == "files":
            return changed_files(pull, f"refs/pull/{parts[1]}/head")
        if parts[0] == "issues" and parts[2] == "events":
            return pull["events"]
        if parts[0] == "issues" and parts[2] == "comments":
            return []
    return miss("route")


def workflow_files(at):
    """The commit `at` names and the text of its workflow files, in GraphQL's
    shape."""
    directory = os.path.dirname(WORKFLOW)
    names = git("ls-tree", "--name-only", f"{at}:{directory}").splitlines()
    entries = [{"name": name, "object": {
        "text": git("cat-file", "blob", f"{at}:{directory}/{name}"),
        "isTruncated": False}} for name in names]
    return {"data": {"repository": {"object": {
        "oid": object_id(at), "file": {"object": {"entries": entries}}}}}}


def graphql(fields):
    """The one query a consumer sends: the workflow files of master, by its ref
    or by the commit it is at."""
    query = fields.get("query", "")
    asked = (f'file(path: "{os.path.dirname(WORKFLOW)}")',
             "object(expression: $at)")
    if set(fields) != {"query", "owner", "name", "at"} or not all(part in query for part in asked):
        miss("graphql query")
    if f"{fields['owner']}/{fields['name']}" != SLUG:
        miss("repository")
    if fields["at"] not in ("refs/heads/master", object_id("refs/heads/master")):
        miss("graphql commit")
    return workflow_files(fields["at"])


def approved_numbers(rows):
    return [row["number"] for row in rows
            if any(label["name"] == "fleet:approved" for label in row["labels"])]


def routing_events(events):
    names = ("fleet:checks-red", "fleet:approved")
    return [{key: event.get(key) for key in ("event", "created_at", "label")}
            for event in events
            if event["event"] in ("base_ref_changed", "automatic_base_change_succeeded")
            or (event.get("label") or {}).get("name") in names]


# The programs the consumers send, each as the values gh would print.
JQ = {
    '.[] | select(any(.labels[]; .name == "fleet:approved")) | .number': approved_numbers,
    '.[] | select(has("pull_request") | not) | {number, body, user} | tojson':
        lambda rows: [json.dumps({key: row.get(key) for key in ("number", "body", "user")})
                      for row in rows if "pull_request" not in row],
    ".[].filename": lambda rows: [row["filename"] for row in rows],
    '.[] | select(.event == "base_ref_changed" or '
    '.event == "automatic_base_change_succeeded" or .label.name == "fleet:checks-red" '
    'or .label.name == "fleet:approved") | {event, created_at, label}': routing_events,
    ".[] | [.filename, .previous_filename] | tojson":
        lambda rows: [json.dumps([row["filename"], row.get("previous_filename")])
                      for row in rows],
}


def post_status(state, sha, fields):
    if not {"state", "context", "description"} <= set(fields):
        miss("status fields")
    state["clock"] += 1
    kept = [row for row in state["statuses"].get(sha, []) if row["context"] != fields["context"]]
    row = {key: fields[key] for key in ("state", "context", "description")}
    row["created_at"] = stamp(state["clock"])
    state["statuses"][sha] = [row, *kept]
    save(state)
    return row


def api_command(argv):
    state = load()
    positional, flags = parse("api", argv)
    if len(positional) != 1:
        miss("endpoint")
    fields = dict(field.split("=", 1) for field in flags.get("-f", []))
    if positional == ["graphql"] and set(flags) == {"-f"}:
        return graphql(fields)
    path, _, raw_query = positional[0].partition("?")
    prefix = f"repos/{SLUG}"
    if path != prefix and not path.startswith(prefix + "/"):
        miss("repository")
    route = urllib.parse.unquote(path[len(prefix) + 1:])
    # gh sends a request with fields as a POST unless --method says otherwise.
    method = flags.get("--method", ["POST" if fields else "GET"])[-1]
    if method == "POST" and route.startswith("statuses/"):
        return post_status(state, route[len("statuses/"):], fields)
    if method != "GET":
        miss("method")
    body = get(state, route, {**dict(urllib.parse.parse_qsl(raw_query)), **fields})
    if "--jq" in flags:
        program = flags["--jq"][-1]
        if program not in JQ or "--slurp" in flags:
            miss("jq program")
        for value in JQ[program](body):
            print(value if isinstance(value, str) else json.dumps(value))
        sys.exit(0)
    return [body] if "--slurp" in flags else body


def main():
    argv = sys.argv[1:]
    if len(argv) >= 2 and argv[0] in ("pr", "issue"):
        body = listing_command(argv[0], argv[1:])
    elif argv[:1] == ["api"]:
        body = api_command(argv[1:])
    else:
        body = miss("command")
    print(json.dumps(body))


if __name__ == "__main__":
    main()
