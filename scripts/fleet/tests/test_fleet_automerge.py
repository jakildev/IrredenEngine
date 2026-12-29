"""Hermetic tests for fleet-automerge, the tier-0 auto-merge executor.

`gh` is a fail-closed PATH stub over one JSON state file: it models exactly
the shapes the executor issues (paged candidate list, PR view, paginated files,
label events, comments, the red-master tracker list, the expected-head squash
merge and its asynchronous form for a stack member, label and comment writes,
the merged-revert search, a head's paged status, check-run and workflow-run
listings, and the one workflow-files query) and exits 2 on anything else. The
conf, the kill switch, the ledger and the lock all live under a temp HOME.

`run_tool` spawns the executor and one stub per request; `run_in_process` runs
the same `main` and the same stub source inside the suite, for the cases that
grade a decision rather than the program.
"""

import contextlib
import importlib.machinery
import importlib.util
import io
import itertools
import json
import os
import re
import stat
import subprocess
import sys
import tempfile
import types
import unittest
from pathlib import Path
from shutil import rmtree, which
from unittest import mock

ROOT = Path(__file__).resolve().parents[1]
SUBJECT = ROOT / "fleet-automerge"
if not SUBJECT.is_file():
    print("SKIP: fleet-automerge subject absent", file=sys.stderr)
    sys.exit(3)
sys.path.insert(0, str(ROOT))
import fleet_checks_aggregate as agg  # noqa: E402
import fleet_github  # noqa: E402
import fleet_merge_class as mc  # noqa: E402
import test_fleet_checks_aggregate as aggregate_suite  # noqa: E402
from fleet_runtime import REPO_SLUGS  # noqa: E402

_loader = importlib.machinery.SourceFileLoader("fleet_automerge", str(SUBJECT))
_spec = importlib.util.spec_from_loader(_loader.name, _loader)
lane = importlib.util.module_from_spec(_spec)
_loader.exec_module(lane)

SLUG = "jakildev/IrredenEngine"
NOW = "2026-10-20T12:00:00Z"
HEAD_A = "a" * 40
HEAD_B = "b" * 40
MASTER_TIP = "f" * 40
NEW_TIP = "8" * 40
REGISTRY_OID = "c" * 40
CHECKER_OID = "d" * 40
PERMIT = "human:baseline-raise"


def graded(permitted):
    """A green baseline-edits answer, graded with the owner's permit on or off."""
    return {"context": "baseline-edits", "state": "SUCCESS",
            "description": f"b:master;l:{int(permitted)};r:{REGISTRY_OID};c:{CHECKER_OID}"}
GREEN = [{"__typename": "CheckRun", "name": "linux-build", "workflowName": "Engine Tests",
          "status": "COMPLETED", "conclusion": "SUCCESS", "detailsUrl": "https://x/1"},
         {"__typename": "CheckRun", "name": "closes-lint", "workflowName": "PR closes lint",
          "status": "COMPLETED", "conclusion": "SKIPPED", "detailsUrl": "https://x/2"}]
REREVIEW_GREEN = {"__typename": "CheckRun", "name": "swap-approval-label",
                  "workflowName": "Auto re-review on push to approved PR",
                  "status": "COMPLETED", "conclusion": "SUCCESS", "detailsUrl": "https://x/rr"}
# Synthetic paths: shaped like the real trees, naming no tracked file.
REBLESS_FILES = ["creations/demos/fixture_demo/test/references/macos-debug/zoom4_origin.png",
                 "docs/pr-screenshots/fixture/after.png"]
DOCS_FILE = "docs/design/fixture-topic.md"
CODE_FILE = "engine/fixture/src/fixture.cpp"
OBJECTIVE_FILE = "docs/design/objectives/fixture-objective.md"
CANDIDATE_READ = f"api repos/{SLUG}/pulls?"
TRACKER_READ = f"api repos/{SLUG}/issues?state=open&labels=fleet:master-red"
KEY = SLUG.replace("/", "_")
ASYNC_PUT = "api -X PUT"
STACK_REFUSAL = ("GraphQL: This pull request is part of a stack and must be merged using the "
                 "asynchronous merge REST API. (mergePullRequest)")
REAL_TRIAL_RUNNER = """#!/usr/bin/env bash
set -u
[[ -z "${REAL_TRIAL_RUNS:-}" ]] || printf 'run\\n' >> "$REAL_TRIAL_RUNS"
failed=0
if [[ -f checker && -f subject ]] && ! grep -qx subject registry; then
  failed=1
fi
if [[ -f mode-cap ]] && (( $(wc -c < cap.txt) > 12000 )); then
  failed=1
fi
if (( failed )); then
  printf 'FAIL  test_probe.sh (exit 1)\\n'
  printf 'run_all.sh: failed: test_probe.sh\\n' >&2
  exit 1
fi
printf 'run_all.sh: 1 suite(s) — 1 passed, 0 failed, 0 skipped\\n'
"""
ASYNC_PUT_TIMEOUT = ('Put "https://api.github.com/repos/jakildev/IrredenEngine/'
                     'pulls/10/merge-async": context deadline exceeded')

GH_STUB = r'''#!/usr/bin/env python3
import base64, json, os, sys

def load():
    with open(os.environ["GH_STUB_STATE"], encoding="utf-8") as f:
        return json.load(f)

def save(state):
    with open(os.environ["GH_STUB_STATE"], "w", encoding="utf-8") as f:
        json.dump(state, f, indent=1, sort_keys=True)

def log(argv):
    with open(os.environ["GH_STUB_LOG"], "a", encoding="utf-8") as f:
        f.write(" ".join(argv) + "\n")

def die(msg, rc=2):
    sys.stderr.write("stub gh: " + msg + "\n")
    sys.exit(rc)

def opt(argv, name):
    if name in argv:
        return argv[argv.index(name) + 1]
    return None

WORKFLOW_QUERY = """query($owner: String!, $name: String!, $at: String!) {
  repository(owner: $owner, name: $name) { object(expression: $at) {
    oid ... on Commit { file(path: ".github/workflows") {
      object { ... on Tree { entries { name object { ... on Blob { text isTruncated } } } } }
    } } } } }"""

LAST_READ_QUERY = """
query($owner: String!, $name: String!, $number: Int!, $asked: Boolean!, $ran: Boolean!,
      $run: ID!, $workflow: URI!) {
  repository(owner: $owner, name: $name) {
    pullRequest(number: $number) { labels(first: 100) { totalCount nodes { name } } }
    ref(qualifiedName: "refs/heads/master") { target { oid } }
  }
  run: node(id: $run) @include(if: $ran) {
    ... on WorkflowRun { databaseId updatedAt checkSuite { status conclusion } }
  }
  workflow: resource(url: $workflow) @include(if: $asked) {
    ... on Workflow {
      runs(first: 100, orderBy: {field: CREATED_AT, direction: DESC}) {
        pageInfo { hasNextPage }
        nodes { databaseId createdAt checkSuite { commit { oid } branch { name } } }
      }
    }
  }
}"""

def listing(state, argv):
    """One page of a head's REST listing: the combined status, its check runs,
    or its workflow runs. A head answers under `rec["head"]` or, once it has
    moved, `rec["was"]`."""
    path, _, query = argv[1].partition("?")
    parts = path.split("/")[3:]
    params = dict(kv.split("=", 1) for kv in query.split("&"))
    page, size = int(params.pop("page", 0)), int(params.pop("per_page", 0))
    if len(argv) != 2 or page < 1 or size != 100: die("unmodeled listing " + " ".join(argv))
    if parts[:1] == ["commits"] and parts[2:] == ["status"] and not params:
        sha, key = parts[1], "statuses"
    elif (parts[:1] == ["commits"] and parts[2:] == ["check-runs"]
          and params == {"filter": "latest"}):
        sha, key = parts[1], "check_runs"
    elif parts == ["actions", "runs"] and set(params) == {"head_sha"}:
        sha, key = params["head_sha"], "workflow_runs"
    else:
        die("unmodeled listing " + argv[1])
    if state.get("fail_read") == key: die("gh: Bad Gateway (HTTP 502)", 1)
    rec = next((r for r in state["pulls"].values() if sha in (r["head"], r.get("was"))),
               None) or die("no head " + sha, 1)
    rows = rec.get(key)
    if rows is None: die("no " + key + " fixture for " + sha)
    print(json.dumps({key: rows[(page - 1) * size:page * size]}))
    if rec.get("moves_to") and rec.get("moves_after") == key:
        rec["was"], rec["head"] = rec["head"], rec.pop("moves_to")
        save(state)

def suite_run_read(state, path):
    """GateReader's reads of the suite workflow, over `state["suite_runs"]`:
    rows of id, sha, base (the commit its checkout merged into), conclusion and
    failed (its annotation's text, None for no annotation). Its checkout names
    `pull`, by default the first pull request at the sha. `log` replaces the
    checkout's log, None for one GitHub no longer has. One job per run."""
    route, _, query = path.partition("?")
    parts = route.split("/")[3:]
    params = dict(kv.split("=", 1) for kv in query.split("&")) if query else {}
    size = params.pop("per_page", None)
    runs = state.get("suite_runs", [])

    def run_of(job_id):
        return next((r for r in runs if r["id"] * 10 == int(job_id)), None) \
            or die("no job " + job_id, 1)

    def row(r):
        done = r["conclusion"] is not None
        return {"id": r["id"], "head_sha": r["sha"], "conclusion": r["conclusion"],
                "status": "completed" if done else "in_progress",
                "node_id": "WFR_%d" % r["id"], "updated_at": updated(r),
                "created_at": created(r),
                "event": r.get("event", "pull_request" if r.get("base") else "push"),
                "run_attempt": r.get("attempt", 1), "head_branch": r.get("branch"),
                "path": r.get("path", ".github/workflows/fleet-tests.yml")}
    if not parts: return {"default_branch": "master"}
    if parts == ["actions", "runs"] and set(params) == {"head_sha"}:
        return {"workflow_runs": [row(r) for r in runs if r["sha"] == params["head_sha"]]}
    if parts == ["actions", "workflows", "fleet-tests.yml", "runs"] \
            and params.pop("branch", None) == "master":
        if set(params) == {"head_sha"}:
            return {"workflow_runs": [row(r) for r in runs if r["sha"] == params["head_sha"]
                                      and not r.get("base")]}
        if params == {"status": "completed"}:
            return {"workflow_runs": [row(r) for r in runs if r["conclusion"]
                                      and not r.get("base")]}
    if parts == ["actions", "workflows", "fleet-tests.yml", "runs"] and not params:
        return {"workflow_runs": [row(r) for r in newest_first(runs)[:int(size)]]}
    if parts[:2] == ["actions", "runs"] and parts[3:] == ["jobs"] and not params:
        r = next((r for r in runs if r["id"] == int(parts[2])), None) or die("no run", 1)
        return {"jobs": [{"id": r["id"] * 10, "name": "fleet-tests", "steps": [{"number": 1}],
                          "conclusion": r["conclusion"]}]}
    if parts[:1] == ["check-runs"] and parts[2:] == ["annotations"]:
        failed = run_of(parts[1]).get("failed")
        return [] if failed is None else [{"title": "fleet-tests failed suites",
                                           "annotation_level": "failure", "message": failed}]
    if parts[:2] == ["actions", "jobs"] and parts[3:] == ["logs"]:
        r = run_of(parts[2])
        if state.get("fail_read") == "logs": die("gh: Bad Gateway (HTTP 502)", 1)
        if "log" in r: return die("gh: Gone (HTTP 410)", 1) if r["log"] is None else r["log"]
        pull = r.get("pull") or next(
            (n for n, rec in state["pulls"].items() if rec["head"] == r["sha"]), None)
        return ("Note: switching to 'refs/remotes/pull/%s/merge'.\n" % pull if pull else "") \
            + "HEAD is now at 1234567 Merge %s into %s\n" % (r["sha"], r["base"])
    if parts[:1] == ["compare"] and parts[1].endswith("...master"):
        later = state.get("later_commits", [])
        return {"status": "ahead", "total_commits": len(later),
                "commits": [{"sha": sha} for sha in later]}
    die("unmodeled suite read " + path)

def master_tip(state):
    tips = state.get("master_tips")
    if not tips:
        return state.get("master_tip", "f" * 40)
    tip = tips.pop(0) if len(tips) > 1 else tips[0]
    save(state)
    return tip

def updated(run):
    return "2026-10-20T10:%02d:00Z" % run.get("attempt", 1)

def created(run):
    return run.get("created_at", "2026-10-20T09:00:00Z")

def newest_first(runs):
    return sorted(runs, key=lambda r: (created(r), r["id"]), reverse=True)

def last_read(state, argv):
    """LAST_READ_QUERY: a pull request's labels, master's tip and its suite run."""
    given = [(argv[i], *argv[i + 1].split("=", 1)) for i in range(2, len(argv), 2)]
    fields = {key: value for _, key, value in given}
    typed = {key for flag, key, _ in given if flag == "-F"}
    if len(argv) % 2 or typed != {"number", "asked", "ran"} or set(fields) - typed != {
            "query", "owner", "name", "run", "workflow"} \
            or fields["query"].split() != LAST_READ_QUERY.split() \
            or fields["owner"] + "/" + fields["name"] != state["repo"] \
            or fields["workflow"] != ("https://github.com/" + state["repo"]
                                      + "/actions/workflows/fleet-tests.yml"):
        die("unmodeled query " + " ".join(argv))
    labels = [{"name": n} for n in state["pulls"][fields["number"]]["labels"]]
    data = {"repository": {
        "pullRequest": {"labels": {"totalCount": len(labels), "nodes": labels[:100]}},
        "ref": {"target": {"oid": master_tip(state)}}}}
    runs = state.get("suite_runs", [])
    if fields["ran"] == "true":
        run = next((r for r in runs if "WFR_%d" % r["id"] == fields["run"]), None)
        if run is None:
            print(json.dumps({"data": {**data, "run": None}, "errors": [{"type": "NOT_FOUND"}]}))
            die("gh: Could not resolve to a node with the global id", 1)
        done = run["conclusion"]
        data["run"] = {"databaseId": run["id"], "updatedAt": updated(run),
                       "checkSuite": {"status": "COMPLETED" if done else "IN_PROGRESS",
                                      "conclusion": done and done.upper()}}
    if fields["asked"] == "true":
        data["workflow"] = {"runs": {"pageInfo": {"hasNextPage": len(runs) > 100}, "nodes": [
            {"databaseId": r["id"], "createdAt": created(r),
             "checkSuite": {"commit": {"oid": r["sha"]},
                            "branch": {"name": "feature" if r.get("base") else "master"}}}
            for r in newest_first(runs)[:100]]}}
    print(json.dumps({"data": data}))

def workflow_files(state, argv):
    """The files at master's ref, read on commit 555..., or at one commit:
    `state["workflow_files_at"]` holds those of a commit that differ."""
    fields = dict(argv[i + 1].split("=", 1) for i in range(2, len(argv), 2) if argv[i] == "-f")
    if len(fields) != (len(argv) - 2) / 2 or set(fields) != {"query", "owner", "name", "at"} \
            or fields["query"].split() != WORKFLOW_QUERY.split() \
            or fields["owner"] + "/" + fields["name"] != state["repo"]:
        die("unmodeled query " + " ".join(argv))
    if state.get("fail_read") == "workflow_files": die("gh: Bad Gateway (HTTP 502)", 1)
    if "graphql_answer" in state:
        answer = state["graphql_answer"]
        print(json.dumps(answer))
        # gh prints a GraphQL error's body and still exits 1.
        if isinstance(answer, dict) and answer.get("errors"):
            die("gh: " + answer["errors"][0]["message"], 1)
        return
    at = fields["at"]
    entries = state.get("workflow_files_at", {}).get(at, state["workflow_files"])
    print(json.dumps({"data": {"repository": {"object": {
        "oid": "5" * 40 if at == "refs/heads/master" else at,
        "file": {"object": {"entries": entries}}}}}}))

def historical_workflows(state, argv):
    path, _, query = argv[1].partition("?")
    params = dict(kv.split("=", 1) for kv in query.split("&")) if query else {}
    commit = state.get("history_commit", "4" * 40)
    if path == f"repos/{state['repo']}/commits":
        if params.get("sha") != "master" or params.get("per_page") != "1":
            die("unmodeled historical commit " + argv[1])
        expected = state.get("history_time")
        if expected is not None and params.get("until") != expected:
            die("wrong historical time " + str(params.get("until")))
        print(json.dumps([{"sha": commit}])); return True
    prefix = f"repos/{state['repo']}/contents/"
    if not path.startswith(prefix) or params != {"ref": commit}:
        return False
    rel = path[len(prefix):]
    files = state.get("history_workflow_files", [])
    if rel == ".github/workflows":
        print(json.dumps([
            {"type": "file", "name": row["name"],
             "path": ".github/workflows/" + row["name"]}
            for row in files
        ])); return True
    row = next((item for item in files if ".github/workflows/" + item["name"] == rel), None)
    if row is None: die("no historical workflow " + rel, 1)
    text = (row.get("object") or {}).get("text")
    if not isinstance(text, str): die("unreadable historical workflow " + rel, 1)
    print(json.dumps({"encoding": "base64",
                      "content": base64.b64encode(text.encode()).decode()})); return True

def view_obj(rec, number):
    return {"number": number, "title": rec["title"], "body": rec.get("body", ""),
            "state": rec["state"], "isDraft": rec.get("draft", False),
            "baseRefName": rec.get("base", "master"),
            "mergeable": rec.get("mergeable", "MERGEABLE"),
            "headRefOid": rec["head"], "labels": [{"name": n} for n in rec.get("labels", [])],
            "reviews": rec.get("reviews", []), "statusCheckRollup": rec.get("rollup", []),
            "changedFiles": rec.get("changedFiles", len(rec.get("files", []))),
            "url": "https://github.com/x/pull/%d" % number,
            "author": rec.get("author", {"login": "jakildev"}),
            "isCrossRepository": rec.get("cross", False),
            "headRefName": (rec.get("branch") or rec.get("head_branch")
                            or "feat/pr-%d" % number),
            "createdAt": rec.get("createdAt", ""),
            "closingIssuesReferences": [
                {"number": n, "repository": {"name": "IrredenEngine",
                                             "owner": {"login": "jakildev"}}}
                for n in rec.get("closes", [])],
            "mergeCommit": ({"oid": rec["merge_sha"]} if rec.get("merge_sha") else None)}

def main():
    argv = sys.argv[1:]
    log(argv)
    state = load()
    if state.get("status_fail") and argv[:3] == ["api", "-X", "POST"] and "/statuses/" in argv[3]:
        die(state["status_fail"], 1)
    if argv[:2] == ["pr", "list"]:
        # Real `gh pr list` returns newest first and stops at --limit (default 30).
        st = opt(argv, "--state"); base = opt(argv, "--base"); label = opt(argv, "--label")
        limit = int(opt(argv, "--limit") or 30)
        fields = (opt(argv, "--json") or "").split(",")
        if st == "merged":
            # A --search list is GitHub search: at most 1000 results whatever --limit says.
            terms = (opt(argv, "--search") or "").split()
            if terms[:2] != ["Revert", "in:title"] or any(
                    not t.startswith("merged:>=") for t in terms[2:]):
                die("unmodeled search " + str(opt(argv, "--search")))
            since = [t.split(">=", 1)[1] for t in terms[2:]]
            state["searches"] = state.get("searches", []) + [" ".join(terms)]
            save(state)
            rows = [r for r in state.get("reverts", [])
                    if not since or r.get("mergedAt", "9999") >= since[0]]
            rows = rows[:min(limit, 1000)]
            print(json.dumps([{k: r.get(k) for k in fields} for r in rows])); return
        rows = []
        for num, rec in sorted(state["pulls"].items(), key=lambda kv: -int(kv[0])):
            if rec["state"] != "OPEN": continue
            if base and rec.get("base", "master") != base: continue
            if label and label not in rec.get("labels", []): continue
            rows.append({k: view_obj(rec, int(num))[k] for k in fields})
        print(json.dumps(rows[:limit])); return
    if argv[:1] == ["api"] and len(argv) == 2 and argv[1] in state.get("proof", {}):
        # A read of settled_runs, answered from the fixture under its whole path.
        if state.get("fail_read") == argv[1]: die("gh: Bad Gateway (HTTP 502)", 1)
        answer = state["proof"][argv[1]]
        print(answer if isinstance(answer, str) else json.dumps(answer)); return
    if argv[:1] == ["api"] and argv[1].startswith("repos/") and "/pulls?" in argv[1]:
        # GET /pulls is newest first, one per_page page unless --paginate walks them all.
        path, _, query = argv[1].partition("?")
        params = dict(kv.split("=", 1) for kv in query.split("&"))
        import urllib.parse
        if "base" in params:
            params["base"] = urllib.parse.unquote(params["base"])
        if path.split("/")[3:] != ["pulls"] or params.get("state") != "open":
            die("unmodeled api " + argv[1])
        if opt(argv, "--jq") is None:
            print(json.dumps([{"number": int(num)} for num, rec in state["pulls"].items()
                              if rec["state"] == "OPEN"])); return
        want = opt(argv, "--jq")
        candidate_jq = '.[] | select(any(.labels[]; .name == "fleet:approved")) | .number'
        if want not in (candidate_jq, ".[].number"): die("unmodeled jq " + str(want))
        if want == ".[].number" and state.get("branch_fail") == "list":
            die("gh: Bad Gateway (HTTP 502)", 1)
        rows = [(int(num), rec) for num, rec in sorted(state["pulls"].items(),
                                                       key=lambda kv: -int(kv[0]))
                if rec["state"] == "OPEN"
                and rec.get("base", "master") == params.get("base", rec.get("base", "master"))]
        if "--paginate" not in argv:
            rows = rows[:int(params.get("per_page", 30))]
        if want == ".[].number" and state.get("branch_fail") == "malformed-list":
            print("not-a-number")
            return
        if want == candidate_jq:
            rows = [(n, rec) for n, rec in rows if "fleet:approved" in rec.get("labels", [])]
        print("\n".join(str(n) for n, _rec in rows))
        return
    pull = argv[1].split("/") if argv[:1] == ["api"] and len(argv) > 1 else []
    if len(pull) in (5, 6) and pull[3] == "pulls" and pull[4].isdigit() \
            and pull[5:] in ([], ["reviews?per_page=100"]):
        # fleet-rebase's pre-push pending-review read: the live head, then reviews.
        rec = state["pulls"].get(pull[4]) or die("no PR " + pull[4], 1)
        print(json.dumps([] if pull[5:] else {
            "head": {"sha": rec["head"]},
            "labels": [{"name": n} for n in rec.get("labels", [])]}))
        return
    if argv[:2] == ["pr", "view"]:
        num = argv[2]; rec = state["pulls"].get(num) or die("no PR " + num, 1)
        obj = view_obj(rec, int(num)); fields = (opt(argv, "--json") or "").split(",")
        jq = opt(argv, "--jq")
        if jq == ".labels[].name":
            print("\n".join(n["name"] for n in obj["labels"]))
            return
        if jq == '[.state, .baseRefName, ([.labels[].name] | join(","))] | @tsv':
            print("\t".join((obj["state"], obj["baseRefName"], ",".join(rec.get("labels", [])))))
            return
        if jq: die("unmodeled jq " + jq)
        print(json.dumps({k: obj[k] for k in fields})); return
    if argv[:1] == ["api"] and "/issues?" in argv[1]:
        path, _, query = argv[1].partition("?")
        params = dict(kv.split("=", 1) for kv in query.split("&"))
        if (path.split("/")[3:] != ["issues"] or params.get("state") != "open"
                or params.get("labels") != "fleet:master-red" or "--paginate" not in argv):
            die("unmodeled api " + argv[1])
        select = '.[] | select(has("pull_request") | not) | '
        shapes = {
            select + ".number": str,
            select + "{number, body, user} | tojson": lambda n: json.dumps({
                "number": n, "body": state.get("tracker_bodies", {}).get(str(n), ""),
                "user": {"login": state.get("tracker_author", "jakildev"), "type": "User"}}),
        }
        shape = shapes.get(opt(argv, "--jq")) or die("unmodeled jq " + str(opt(argv, "--jq")))
        if state.get("trackers_fail"): die("tracker list refused by fixture", 1)
        print("\n".join(shape(n) for n in state.get("master_red", []))); return
    if argv[:3] == ["api", "-X", "PUT"]:
        # PUT .../pulls/N/merge-async: 202 with a request uuid, or an HTTP error
        # whose body gh prints on stdout and whose message goes to stderr.
        parts = argv[3].split("/")
        if parts[3] != "pulls" or parts[5:] != ["merge-async"] or len(argv) != 6 \
                or argv[4] != "--input":
            die("unmodeled api " + " ".join(argv[1:]))
        num = parts[4]; rec = state["pulls"][num]
        with open(argv[5], encoding="utf-8") as f:
            body = json.load(f)
        rec.setdefault("async_requests", []).append(body)
        if rec.get("async_fail"):
            save(state)
            die(rec["async_fail"], 1)
        mode = rec.get("async", "merged")
        if mode == "refuse":
            save(state)
            sys.stdout.write(json.dumps({"message": "Not ready"}))
            die("gh: Pull request is not ready to be merged (HTTP 400)", 1)
        inflight = rec.get("inflight")
        if inflight:
            # A request already in flight: 409 naming it. `completes` merges the
            # PR at that request's head, as GitHub would finish it.
            # GitHub returns that request's options, which may differ from
            # the ones this call asked for.
            details = {"uuid": "uuid-" + num,
                       "merge_method": inflight.get("merge_method", "squash"),
                       "merge_action": inflight.get("merge_action", "direct_merge"),
                       "bypass_rules": inflight.get("bypass_rules", False)}
            if inflight.get("head"):
                details["expected_head_sha"] = inflight["head"]
            if inflight.get("completes"):
                rec.update(state="MERGED", head=inflight["head"], merge_sha="e" * 40)
            save(state)
            sys.stdout.write(json.dumps({"message": "A merge request is already in progress",
                                         "details": details}))
            die("gh: A merge request is already in progress (HTTP 409)", 1)
        if body.get("sha") != rec["head"]:
            save(state); die("gh: head mismatch (HTTP 409)", 1)
        if mode == "merged":
            rec["state"] = "MERGED"; rec["merge_sha"] = "m" * 39 + num[-1]
            rec["merged_subject"] = body.get("commit_title")
            rec["merged_body"] = body.get("commit_message")
            state["merges"] = state.get("merges", 0) + 1
        if mode == "merged_elsewhere":
            rec.update(state="MERGED", head="b" * 40, merge_sha="e" * 40)
        if mode == "already_enqueued":
            # 200: the PR is already in a merge queue; `enqueued` is final.
            save(state)
            print(json.dumps({"status": "enqueued",
                              "details": {"message": "already in a merge queue"}}))
            return
        if mode == "already_merged":
            # 200: somebody merged the PR before this request.
            rec.update(state="MERGED", merge_sha="e" * 40)
            save(state)
            print(json.dumps({"status": "merged",
                              "details": {"message": "already merged", "sha": "e" * 40}}))
            return
        if rec.get("merged_by_other"):
            # Somebody else merges the same head while the request is in flight.
            rec.update(state="MERGED", merge_sha="e" * 40)
        if mode == "enqueued" and rec.get("queue_merges"):
            rec.update(state="MERGED", merge_sha="q" * 40)
        save(state)
        print(json.dumps({"status": "pending", "details": {
            "message": "queued", "uuid": "uuid-" + num, "merge_method": "squash",
            "merge_action": "direct_merge", "expected_head_sha": rec["head"]}}))
        return
    if argv[:2] == ["api", "graphql"]:
        last = any(arg.startswith("run=") for arg in argv)
        (last_read if last else workflow_files)(state, argv); return
    if argv[:3] == ["api", "-X", "POST"] and "/statuses/" in argv[3]:
        parts = argv[3].split("/")
        if parts[:3] != ["repos", "jakildev", "IrredenEngine"] or parts[3] != "statuses":
            die("unmodeled status repo " + argv[3])
        fields = dict(argv[i + 1].split("=", 1) for i in range(4, len(argv), 2)
                      if argv[i] == "-f")
        if set(fields) != {"state", "context", "description"}:
            die("unmodeled status fields " + str(fields))
        state.setdefault("statuses", []).append({"head": parts[4], **fields})
        save(state); print(json.dumps({"state": fields["state"]})); return
    if argv[:1] == ["api"] and ("/commits?sha=" in argv[1] or "/contents/" in argv[1]):
        if historical_workflows(state, argv): return
    if argv[:1] == ["api"] and "per_page=100&page=" in argv[1]:
        listing(state, argv); return
    if argv[:1] == ["api"] and len(argv) == 2 and (
            argv[1] == "repos/" + state["repo"] or "/actions/" in argv[1]
            or "/check-runs/" in argv[1] or "/compare/" in argv[1]):
        answer = suite_run_read(state, argv[1])
        print(answer if isinstance(answer, str) else json.dumps(answer)); return
    if argv[:1] == ["api"]:
        if argv[1:3] == ["-X", "DELETE"]:
            import urllib.parse
            parts = argv[3].split("/")
            if parts[3:6] != ["git", "refs", "heads"]: die("unmodeled delete " + argv[3])
            if state.get("branch_fail") == "delete": die("gh: Bad Gateway (HTTP 502)", 1)
            branch = urllib.parse.unquote("/".join(parts[6:]))
            if branch not in state.get("branches", {}): die("gh: Not Found (HTTP 404)", 1)
            del state["branches"][branch]
            for child in state["pulls"].values():
                if child["state"] == "OPEN" and child.get("base", "master") == branch:
                    child["state"] = "CLOSED"
            save(state); return
        path = argv[1]; jq = opt(argv, "--jq")
        if "/comments?per_page=100" in path and argv[2:] == ["--paginate"]:
            rec = state["pulls"][path.split("/")[4]]
            print(json.dumps([{"user": {"login": "jakildev"}, "body": c,
                               "html_url": "https://example.invalid/comment",
                               "created_at": "2099-01-01T00:00:00Z"}
                              for c in rec.get("comments", [])]))
            return
        parts = path.split("/")
        if parts == ["repos", "jakildev", "IrredenEngine", "commits", "master"]:
            print(json.dumps({"sha": master_tip(state)})); return
        if (len(parts) == 6 and parts[:3] == ["repos", "jakildev", "IrredenEngine"]
                and parts[3] == "commits" and parts[5] == "pulls"):
            collision_map = state.get("collision_prs")
            if collision_map is not None and parts[4] not in collision_map:
                die("unmodeled collision commit " + parts[4])
            collision = (collision_map or {}).get(parts[4], state.get("collision_pr", 77))
            print(json.dumps([{"number": collision, "merged_at": "2026-10-19T00:00:00Z"}]))
            return
        if parts[3:6] == ["git", "ref", "heads"]:
            import urllib.parse
            branch = urllib.parse.unquote("/".join(parts[6:]))
            if argv[1:3] == ["-X", "DELETE"]:
                die("unmodeled delete placement")
            if state.get("branch_fail") == "tip": die("gh: Bad Gateway (HTTP 502)", 1)
            tip = state.get("branches", {}).get(branch)
            if tip is None: die("gh: Not Found (HTTP 404)", 1)
            if jq != ".object.sha": die("unmodeled jq " + str(jq))
            print(tip); return
        if len(parts) == 6 and parts[3] == "commits" and parts[5] == "status":
            rec = next((row for row in state["pulls"].values()
                        if row["head"] == parts[4]), None) or die("no head " + parts[4], 1)
            answer = rec.get("baseline_status")
            print(json.dumps({"statuses": [answer] if answer is not None else []})); return
        if len(parts) == 5 and parts[3] == "commits":
            # GET /commits/<sha>: `files` is the change against the parent.
            if jq != ('.files[] | select(.filename | startswith(".github/workflows/")) '
                      '| select(.status != "removed") | [.filename, .sha] | @tsv') \
                    or "--paginate" not in argv:
                die("unmodeled jq " + str(jq))
            files = state.get("commits", {}).get(parts[4])
            if files is None: die("gh: No commit found for SHA (HTTP 422)", 1)
            for name, blob, status in files:
                if name.startswith(".github/workflows/") and status != "removed":
                    print(name + "\t" + blob)
            return
        if parts[3:5] == ["contents", ".github"] and parts[5].startswith("workflows?ref="):
            if jq != ".[] | [.path, .sha] | @tsv": die("unmodeled jq " + str(jq))
            tree = state.get("workflow_trees", {}).get(parts[5].split("=", 1)[1])
            if tree is None: die("gh: Not Found (HTTP 404)", 1)
            print("\n".join(k + "\t" + v for k, v in tree.items())); return
        if len(parts) >= 5 and parts[3] == "contents":
            rel = "/".join(parts[4:])
            oid = state.get("rule_oids", {}).get(rel)
            if oid:
                print(json.dumps({"sha": oid})); return
            ref = next((value[4:] for value in argv if value.startswith("ref=")), None)
            content = state.get("contents", {}).get(f"{ref}:{rel}")
            if content is None: die("no content " + rel + " at " + str(ref), 1)
            encoded = base64.b64encode(content.encode()).decode()
            print(json.dumps({"content": encoded})); return
        num = parts[4]; rec = state["pulls"].get(num) or die("no PR " + num, 1)
        if parts[3] == "pulls" and parts[5:6] == ["merge-async"]:
            if parts[6:] != ["uuid-" + num]: die("gh: Not Found (HTTP 404)", 1)
            if rec.get("async") == "expired": die("gh: Not Found (HTTP 404)", 1)
            status = rec.get("async", "merged")
            if rec.get("inflight"):
                status = "merged" if rec["inflight"].get("completes") else "pending"
            if status not in ("merged", "failed", "enqueued"): status = "pending"
            message = {"failed": "merge conflict", "enqueued": "added to a merge queue"}
            details = {"message": message.get(status, status)}
            if status == "merged": details["sha"] = rec["merge_sha"]
            print(json.dumps({"status": status, "details": details}))
            return
        if parts[3] == "pulls" and parts[5] == "files":
            if jq != ".[] | [.filename, .previous_filename] | tojson":
                die("unmodeled jq " + str(jq))
            for name in rec.get("files", []):
                print(json.dumps([name, rec.get("renamed", {}).get(name)]))
            return
        if parts[3] == "issues" and parts[5] == "events":
            print(json.dumps(rec.get("events", []))); return
        if parts[3] == "issues" and argv[2:] == [] and parts[5] == "comments?per_page=100":
            if state.get("fail_read") == "hold_comments": die("gh: Bad Gateway (HTTP 502)", 1)
            print(json.dumps(rec.get("hold_comments", []))); return
        if parts[3] == "issues" and parts[5] == "comments":
            if jq != ".[] | {body, user, performed_via_github_app} | tojson":
                die("unmodeled jq " + str(jq))
            for key, login in (("comments", "jakildev"), ("outside_comments", "someone-else")):
                for c in rec.get(key, []):
                    print(json.dumps({"body": c, "user": {"login": login, "type": "User"},
                                      "performed_via_github_app": None}))
            return
        die("unmodeled api " + path)
    if argv[:2] == ["pr", "merge"]:
        num = argv[2]; rec = state["pulls"][num]
        for flag in ("--squash",):
            if flag not in argv: die("merge without " + flag)
        if rec.get("stack"):
            die("GraphQL: This pull request is part of a stack and must be merged using the "
                "asynchronous merge REST API. (mergePullRequest)", 1)
        # The refusals one head gets, in order; the last one repeats.
        errors = rec.get("merge_errors", {}).get(rec["head"])
        if errors:
            error = errors.pop(0) if len(errors) > 1 else errors[0]
            save(state); die(error, 1)
        fail = rec.get("merge_fail") or state.get("merge_fail")
        if fail: die(fail if isinstance(fail, str) else "merge refused by fixture", 1)
        if opt(argv, "--match-head-commit") != rec["head"]: die("head mismatch", 1)
        rec["state"] = "MERGED"; rec["merge_sha"] = "m" * 39 + num[-1]
        rec["merged_subject"] = opt(argv, "--subject")
        with open(opt(argv, "--body-file"), encoding="utf-8") as f:
            rec["merged_body"] = f.read()
        state["merges"] = state.get("merges", 0) + 1
        if "--delete-branch" in argv:
            branch = rec.get("head_branch", "feat/pr-" + num)
            state.setdefault("branches", {}).pop(branch, None)
            for child in state["pulls"].values():
                if child["state"] == "OPEN" and child.get("base", "master") == branch:
                    child["state"] = "CLOSED"
        save(state); return
    if argv[:2] == ["pr", "edit"]:
        num = argv[2]; rec = state["pulls"][num]
        if state.get("label_fail"): die("label write refused by fixture", 1)
        lab = opt(argv, "--add-label")
        if lab not in rec["labels"]: rec["labels"].append(lab)
        save(state); return
    if argv[:2] == ["pr", "comment"]:
        num = argv[2]; rec = state["pulls"][num]
        if state.get("comment_fail"): die("GraphQL: comment refused by fixture", 1)
        with open(opt(argv, "--body-file"), encoding="utf-8") as f:
            rec.setdefault("comments", []).append(f.read())
        save(state); return
    die("unmodeled " + " ".join(argv))

main()
'''

GH_STUB_CODE = compile(GH_STUB, "gh-stub", "exec")

NIT_STUB = '''#!/usr/bin/env bash
printf 'fleet-nit-close-for-pr %s\\n' "$*" >> "$GH_STUB_LOG"
[[ -f "$NIT_FAIL_FILE" ]] && exit 1
echo "closed #900 (nit of PR)"
exit 0
'''


def run_stub(args, before_launch=None, **_):
    """`fleet_github.run`, answered by the stub source in this process."""
    if before_launch is not None:
        before_launch()
    out, err, rc = io.StringIO(), io.StringIO(), 0
    with contextlib.redirect_stdout(out), contextlib.redirect_stderr(err), \
            mock.patch.object(sys, "argv", ["gh", *args]):
        try:
            exec(GH_STUB_CODE, {"__name__": "gh_stub"})
        except SystemExit as exc:
            rc = exc.code
    return subprocess.CompletedProcess(args, rc, out.getvalue(), err.getvalue())


def eligible_pr(number, head, labels=None, **over):
    rec = {"title": f"test(macos): re-bless {number}", "body": f"## Summary\n- bless {number}\n",
           "state": "OPEN", "draft": False, "base": "master", "mergeable": "MERGEABLE",
           "head": head, "labels": labels or ["fleet:approved", "fleet:author-claude",
                                              "fleet:needs-macos-smoke"],
           "reviews": [{"author": {"login": "jakildev"}, "body": "## Review\n**Verdict:** approve",
                        "commit": {"oid": head}, "state": "COMMENTED",
                        "submittedAt": "2026-10-20T11:00:00Z"}],
           "rollup": [dict(x) for x in GREEN], "files": list(REBLESS_FILES),
           "events": [{"event": "labeled", "label": {"name": "fleet:approved"},
                       "created_at": "2026-10-20T11:05:00Z"}],
           "comments": []}
    rec["baseline_status"] = {
        "context": "baseline-edits", "state": "SUCCESS",
        "description": f"b:master;l:0;r:{REGISTRY_OID};c:{CHECKER_OID}",
    }
    rec.update(over)
    return rec


class AutomergeCase(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.dir = Path(self.temp.name)
        self.home = self.dir / "home"
        (self.home / ".fleet" / "logs").mkdir(parents=True)
        self.bin = self.dir / "bin"
        self.bin.mkdir()
        for name, text in (("gh", GH_STUB), ("fleet-nit-close-for-pr", NIT_STUB)):
            p = self.bin / name
            p.write_text(text, encoding="utf-8")
            p.chmod(p.stat().st_mode | stat.S_IXUSR)
        (self.bin / "gh.bat").write_text('@echo off\npython3 "%~dp0gh" %*\n', encoding="utf-8")
        self.state_file = self.dir / "gh-state.json"
        self.gh_log = self.dir / "gh.log"
        self.gh_log.write_text("")
        self.conf = self.home / ".fleet" / "fleet-up.conf"
        self.ledger = self.home / ".fleet" / "logs" / "automerge-audit.log"
        self.state_dir = self.dir / "state"
        self.state_dir.mkdir()
        self.reading_fixture = self.dir / "master-reading.json"
        self.reading_fixture.write_text(
            json.dumps({"default": {"verdict": "green", "suites": []}}),
            encoding="utf-8",
        )
        self.trial_fixture = self.dir / "trial-merge.json"
        self.trial_fixture.write_text(
            json.dumps({"default": {"verdict": "green", "suites": ["test_probe.py"],
                                     "tree": "7" * 40, "elapsed_seconds": 1.25}}),
            encoding="utf-8",
        )
        self.env = {k: v for k, v in os.environ.items()
                    if not k.startswith("FLEET_AUTOMERGE") and k not in ("GH_TOKEN",
                                                                         "GITHUB_TOKEN")}
        self.env.update({"HOME": str(self.home), "FLEET_STATE_DIR": str(self.state_dir),
                         "PATH": f"{self.bin}{os.pathsep}{os.environ.get('PATH', '')}",
                         "GH_STUB_STATE": str(self.state_file), "GH_STUB_LOG": str(self.gh_log),
                         "NIT_FAIL_FILE": str(self.dir / "nit-fail"),
                         "FLEET_AUTOMERGE_NOW": NOW, "GH_CONFIG_DIR": str(self.dir / "ghcfg"),
                         "GH_HOST": "github.invalid",
                         "FLEET_MASTER_READING_FIXTURE": str(self.reading_fixture),
                         "FLEET_TRIAL_MERGE_FIXTURE": str(self.trial_fixture)})
        self.write_conf("FLEET_AUTOMERGE_CLASSES=rebless\n")
        self.set_state({"10": eligible_pr(10, HEAD_A)})

    def tearDown(self):
        self.temp.cleanup()

    def write_conf(self, text):
        self.conf.write_text(text, encoding="utf-8")

    def set_state(self, pulls, **extra):
        branches = {(rec.get("head_branch") or rec.get("branch") or f"feat/pr-{number}"):
                    rec["head"]
                    for number, rec in pulls.items()}
        state = {"repo": SLUG, "pulls": pulls, "branches": branches,
                 "rule_oids": {"scripts/ratchet_registry.py": REGISTRY_OID,
                                "scripts/check_ratchet_baseline_edits.py": CHECKER_OID},
                 "workflow_files": [workflow_file("fixture-lint.yml",
                                                  ALWAYS_YML.format("Fixture Lint"))],
                 **extra}
        self.state_file.write_text(json.dumps(state), encoding="utf-8")

    def state(self):
        return json.loads(self.state_file.read_text(encoding="utf-8"))

    def run_tool(self, *args, env_extra=None):
        env = dict(self.env)
        if env_extra:
            env.update(env_extra)
        return subprocess.run([sys.executable, str(SUBJECT), *args], capture_output=True,
                              text=True, timeout=120, env=env, check=False)

    def run_in_process(self, *args, env_extra=None):
        out, err = io.StringIO(), io.StringIO()
        with mock.patch.dict(os.environ, {**self.env, **(env_extra or {})}, clear=True), \
                mock.patch.object(fleet_github, "run", run_stub), \
                contextlib.redirect_stdout(out), contextlib.redirect_stderr(err):
            rc = lane.main(list(args))
        return subprocess.CompletedProcess(args, rc, out.getvalue(), err.getvalue())

    def gh_calls(self, prefix):
        return [ln for ln in self.gh_log.read_text(encoding="utf-8").splitlines()
                if ln.startswith(prefix)]

    def events(self, kind=None):
        rows = []
        if self.ledger.exists():
            for line in self.ledger.read_text(encoding="utf-8").splitlines():
                if line.strip():
                    rows.append(json.loads(line))
        return [r for r in rows if kind is None or r["event"] == kind]

    def assert_no_writes(self):
        for prefix in ("pr merge", "pr edit", "pr comment", "api -X DELETE",
                       "fleet-nit-close-for-pr"):
            self.assertEqual(self.gh_calls(prefix), [], f"unexpected write: {prefix}")

    def assert_refused(self, reason_fragment):
        result = self.run_in_process("--auto", "--repo", SLUG)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn(reason_fragment, result.stderr)
        self.assert_no_writes()
        self.assertEqual(self.events("merge"), [])
        dry = self.run_in_process("--dry-run", "--repo", SLUG)
        self.assertIn("human", dry.stdout)
        self.assertIn(reason_fragment, dry.stdout)
        return result


class Enablement(AutomergeCase):
    def test_disabled_lane_is_a_noop_logged_once(self):
        self.write_conf("FLEET_RUNTIMES=claude\n")
        first = self.run_tool("--auto", "--repo", SLUG)
        second = self.run_tool("--auto", "--repo", SLUG)
        self.assertEqual((first.returncode, second.returncode), (0, 0))
        self.assertIn("lane disabled", first.stderr)
        self.assertNotIn("lane disabled", second.stderr)
        self.assert_no_writes()
        self.assertEqual(self.gh_calls(CANDIDATE_READ), [])
        self.assertFalse(self.ledger.exists())

    def test_disabled_log_rearms_after_enablement(self):
        self.write_conf("FLEET_RUNTIMES=claude\n")
        self.run_tool("--auto", "--repo", SLUG)
        self.write_conf("FLEET_AUTOMERGE_CLASSES=rebless\n")
        self.run_tool("--auto", "--repo", SLUG)
        self.assertEqual(len(self.events("merge")), 1)
        self.write_conf("FLEET_RUNTIMES=claude\n")
        again = self.run_tool("--auto", "--repo", SLUG)
        self.assertIn("lane disabled", again.stderr)

    def test_environment_cannot_enable(self):
        self.write_conf("FLEET_RUNTIMES=claude\n")
        result = self.run_tool("--auto", "--repo", SLUG,
                               env_extra={"FLEET_AUTOMERGE_CLASSES": "rebless",
                                          "FLEET_AUTOMERGE_HOLD_SECS": "0"})
        self.assertIn("lane disabled", result.stderr)
        self.assert_no_writes()

    def test_cli_cannot_enable(self):
        self.write_conf("FLEET_RUNTIMES=claude\n")
        for argv in (["--auto", "--classes", "rebless"], ["--auto", "--enable", "rebless"],
                     ["--auto", "--dry-run"], ["--auto", "rebless"]):
            with self.subTest(argv=argv):
                result = self.run_tool(*argv, "--repo", SLUG)
                self.assertEqual(result.returncode, 2, result.stderr)
        self.assert_no_writes()

    def test_repo_outside_the_opt_in_is_a_noop_logged_once(self):
        first = self.run_tool("--auto", "--repo", "game")
        second = self.run_tool("--auto", "--repo", "game")
        self.assertEqual((first.returncode, second.returncode), (0, 0))
        self.assertIn("is not in FLEET_AUTOMERGE_REPOS (engine)", first.stderr)
        self.assertNotIn("FLEET_AUTOMERGE_REPOS", second.stderr)
        self.assert_no_writes()
        self.assertEqual(self.gh_calls("pr list"), [])
        dry = self.run_tool("--dry-run", "--repo", "game")
        self.assertIn("repos=engine", dry.stdout)
        self.assertIn("auto:rebless: repo not in FLEET_AUTOMERGE_REPOS", dry.stdout)
        self.assertIn("1 candidate(s), 0 would merge, 0 writes", dry.stdout)
        self.assert_no_writes()

    def test_repo_opt_in_merges_there(self):
        self.set_state({"10": eligible_pr(10, HEAD_A)}, repo=REPO_SLUGS["game"])
        self.write_conf('FLEET_AUTOMERGE_CLASSES=rebless\nFLEET_AUTOMERGE_REPOS="engine game"\n')
        result = self.run_tool("--auto", "--repo", "game")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual([(e["repo"], e["pr"]) for e in self.events("merge")],
                         [(REPO_SLUGS["game"], 10)])
        self.assertEqual(len(self.gh_calls("pr merge")), 1)

    def test_environment_cannot_add_a_repo(self):
        result = self.run_tool("--auto", "--repo", "game",
                               env_extra={"FLEET_AUTOMERGE_REPOS": "engine game"})
        self.assertIn("is not in FLEET_AUTOMERGE_REPOS", result.stderr)
        self.assert_no_writes()

    def test_malformed_conf_enables_nothing(self):
        self.write_conf("FLEET_AUTOMERGE_CLASSES=rebless,code\n")
        result = self.run_tool("--auto", "--repo", SLUG)
        self.assertIn("lane disabled", result.stderr)
        self.assertIn("unknown class", result.stderr)
        self.assert_no_writes()

    def test_kill_switch_logged_once_and_rearmed(self):
        (self.home / ".fleet" / "automerge.off").write_text("")
        result = self.run_tool("--auto", "--repo", SLUG)
        self.assertIn("kill switch", result.stderr)
        self.assertNotIn("kill switch", self.run_tool("--auto", "--repo", SLUG).stderr)
        self.assert_no_writes()
        (self.home / ".fleet" / "automerge.off").unlink()
        self.run_tool("--auto", "--repo", SLUG)
        self.assertEqual(len(self.events("merge")), 1)
        (self.home / ".fleet" / "automerge.off").write_text("")
        self.assertIn("kill switch", self.run_tool("--auto", "--repo", SLUG).stderr)
        dry = self.run_tool("--dry-run", "--repo", SLUG)
        self.assertIn("kill-switch=present", dry.stdout)
        self.assertIn("0 would merge", dry.stdout)

    def test_lock_held_elsewhere_stands_down(self):
        lock = self.state_dir / "automerge.lock.d"
        lock.mkdir()
        (lock / "pid").write_text(f"{os.getpid()}\n")
        result = self.run_tool("--auto", "--repo", SLUG)
        self.assertIn("holds the lock", result.stderr)
        self.assert_no_writes()

    def test_stale_lock_is_broken(self):
        lock = self.state_dir / "automerge.lock.d"
        lock.mkdir()
        (lock / "pid").write_text("999999\n")
        self.run_tool("--auto", "--repo", SLUG)
        self.assertEqual(len(self.events("merge")), 1)


class Gates(AutomergeCase):
    def mutate(self, **over):
        self.set_state({"10": eligible_pr(10, HEAD_A, **over)})

    def test_draft(self):
        self.mutate(draft=True)
        self.assert_refused("draft")

    def test_closed(self):
        self.mutate(state="CLOSED")
        dry = self.run_tool("--dry-run", "--repo", SLUG)
        self.assertIn("0 candidate(s)", dry.stdout)

    def test_stacked_base(self):
        self.mutate(base="claude/4563-voxel-text")
        dry = self.run_tool("--dry-run", "--repo", SLUG)
        self.assertIn("0 candidate(s)", dry.stdout)
        self.run_tool("--auto", "--repo", SLUG)
        self.assert_no_writes()

    def test_mergeable_states(self):
        for state in ("CONFLICTING", "UNKNOWN", ""):
            with self.subTest(mergeable=state):
                self.gh_log.write_text("")
                self.mutate(mergeable=state)
                if state:
                    self.assert_refused(f"mergeable={state}")
                else:
                    self.assert_refused("unreadable field")

    def test_every_blocking_label_refuses(self):
        for label in sorted(mc.BLOCKING_EXACT) + [p + "mac-pool-2" for p in mc.BLOCKING_PREFIXES]:
            with self.subTest(label=label):
                self.gh_log.write_text("")
                self.mutate(labels=["fleet:approved", label])
                self.assert_refused(f"blocked by label {label}")

    def test_human_hold_refuses(self):
        self.mutate(labels=["fleet:approved", "human:hold"])
        self.assert_refused("blocked by label human:hold")

    def test_the_owners_baseline_permit_merges_once_its_answer_is_graded_with_it(self):
        labels = ["fleet:approved", "human:baseline-raise"]
        self.mutate(labels=labels)
        self.assert_refused("label input changed")
        self.gh_log.write_text("")
        self.mutate(labels=labels, baseline_status={
            "context": "baseline-edits", "state": "SUCCESS",
            "description": f"b:master;l:1;r:{REGISTRY_OID};c:{CHECKER_OID}"})
        result = self.run_in_process("--auto", "--repo", SLUG)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual([e["pr"] for e in self.events("merge")], [10])

    def test_the_owners_baseline_permit_leaves_every_other_gate(self):
        for case, over, says in (
                ("the owner's stop", {"labels": ["fleet:approved", PERMIT, "human:hold"]},
                 "blocked by label human:hold"),
                ("a red answer", {"baseline_status": {**graded(True), "state": "FAILURE"}},
                 "baseline-edits"),
                ("a red check", {"rollup": [dict(GREEN[0], conclusion="FAILURE"), GREEN[1]]},
                 "linux-build is COMPLETED/FAILURE")):
            with self.subTest(case=case):
                self.gh_log.write_text("")
                self.mutate(**{"labels": ["fleet:approved", PERMIT],
                               "baseline_status": graded(True), **over})
                self.assert_refused(says)
        self.mutate(labels=[PERMIT], baseline_status=graded(True))
        self.assertIn("0 candidate(s)", self.run_tool("--dry-run", "--repo", SLUG).stdout)

    def test_a_permit_that_comes_or_goes_after_the_assessment_stops_the_request(self):
        """The baseline answer was graded for the label state the assessment
        read, so the request needs that state at the last read too."""
        refusal = lane.stale_trial_refusal
        for permitted, says in ((True, "removed"), (False, "added")):
            with self.subTest(permitted=permitted):
                self.tearDown()
                self.setUp()
                self.mutate(labels=["fleet:approved", *[PERMIT] * permitted],
                            baseline_status=graded(permitted))

                def flip(*args, permitted=permitted):
                    result = refusal(*args)
                    state = self.state()
                    state["pulls"]["10"]["labels"] = [
                        "fleet:approved", *[PERMIT] * (not permitted)]
                    self.state_file.write_text(json.dumps(state), encoding="utf-8")
                    return result
                with mock.patch.object(lane, "stale_trial_refusal", flip):
                    result = self.run_in_process("--auto", "--repo", SLUG)
                self.assertIn(f"refused at the merge request: {PERMIT} was {says} after "
                              "baseline-edits was read", result.stderr)
                self.assertEqual(self.gh_calls("pr merge") + self.gh_calls(ASYNC_PUT), [])
                self.assertEqual(self.events("merge"), [])
                self.mutate(labels=["fleet:approved", *[PERMIT] * permitted],
                            baseline_status=graded(permitted))
                self.assertIn("merged=1",
                              self.run_in_process("--auto", "--repo", SLUG).stderr)

    def test_missing_approval_never_lists(self):
        self.mutate(labels=["fleet:needs-macos-smoke"])
        dry = self.run_tool("--dry-run", "--repo", SLUG)
        self.assertIn("0 candidate(s)", dry.stdout)

    def test_check_rollup_arms(self):
        failed = dict(GREEN[0], conclusion="FAILURE")
        neutral = dict(GREEN[0], conclusion="NEUTRAL")
        pending = dict(GREEN[0], status="IN_PROGRESS", conclusion=None)
        status_ctx = {"__typename": "StatusContext", "context": "perf-gate", "state": "PENDING"}
        for rollup, fragment in (([], "no checks on the head"),
                                 ([failed, GREEN[1]], "linux-build is COMPLETED/FAILURE"),
                                 ([GREEN[1], neutral], "linux-build is COMPLETED/NEUTRAL"),
                                 ([pending], "linux-build is IN_PROGRESS"),
                                 (GREEN + [status_ctx], "status perf-gate is PENDING")):
            with self.subTest(fragment=fragment):
                self.gh_log.write_text("")
                self.mutate(rollup=rollup)
                self.assert_refused(fragment)

    def test_missing_red_or_pending_baseline_answer_refuses(self):
        for answer, fragment in (
            (None, "baseline-edits has no answer"),
            ({"context": "baseline-edits", "state": "FAILURE",
              "description": f"b:master;l:0;r:{REGISTRY_OID};c:{CHECKER_OID}"},
             "baseline-edits is current and red"),
            ({"context": "baseline-edits", "state": "PENDING",
              "description": f"b:master;l:0;r:{REGISTRY_OID};c:{CHECKER_OID}"},
             "baseline-edits is PENDING"),
        ):
            with self.subTest(fragment=fragment):
                self.gh_log.write_text("")
                self.mutate(baseline_status=answer)
                self.assert_refused(fragment)

    def test_changed_rules_or_label_hold_an_old_green(self):
        cases = (
            ({"context": "baseline-edits", "state": "SUCCESS",
              "description": f"b:master;l:0;r:{'e' * 40};c:{CHECKER_OID}"},
             ["fleet:approved"], "registry input changed"),
            ({"context": "baseline-edits", "state": "SUCCESS",
              "description": f"b:master;l:1;r:{REGISTRY_OID};c:{CHECKER_OID}"},
             ["fleet:approved"], "label input changed"),
        )
        for answer, labels, fragment in cases:
            with self.subTest(labels=labels, description=answer["description"]):
                self.gh_log.write_text("")
                self.mutate(baseline_status=answer, labels=labels)
                self.assert_refused(fragment)

    def test_non_required_check_red_or_running_refuses(self):
        """Branch protection requires only the five lint contexts; the lane
        refuses on any other check that failed or has not finished."""
        required = [dict(GREEN[0], name=name, workflowName=name, detailsUrl=f"https://x/r{i}")
                    for i, name in enumerate(("comment-refs", "instruction-size",
                                              "no-plan-files", "closes-lint", "whitespace"))]
        perf_failed = dict(GREEN[0], name="perf-gate", workflowName="Perf Gate",
                           conclusion="FAILURE", detailsUrl="https://x/p")
        harness_running = dict(GREEN[0], name="render-harness-tests",
                               workflowName="Render Harness Tests", status="IN_PROGRESS",
                               conclusion=None, detailsUrl="https://x/h")
        for extra, fragment in ((perf_failed, "check perf-gate is COMPLETED/FAILURE"),
                                (harness_running, "check render-harness-tests is IN_PROGRESS")):
            with self.subTest(fragment=fragment):
                self.gh_log.write_text("")
                self.mutate(rollup=required + [extra])
                self.assert_refused(fragment)

    def test_a_cancelled_run_a_later_green_run_replaced_does_not_refuse(self):
        """A body edit landing on a push cancels the first run of a check and
        GitHub lists both on the head."""
        cancelled = dict(GREEN[1], conclusion="CANCELLED", startedAt="2026-01-01T00:00:01Z",
                         detailsUrl="https://x/c")
        rerun = dict(GREEN[1], conclusion="SUCCESS", startedAt="2026-01-01T00:00:02Z")
        self.mutate(rollup=[GREEN[0], cancelled, rerun])
        dry = self.run_tool("--dry-run", "--repo", SLUG)
        self.assertIn("1 candidate(s), 1 would merge, 0 writes", dry.stdout)

    def test_a_cancelled_run_nothing_green_replaced_refuses(self):
        cancelled = dict(GREEN[1], conclusion="CANCELLED", startedAt="2026-01-01T00:00:02Z")
        earlier = dict(GREEN[1], conclusion="SUCCESS", startedAt="2026-01-01T00:00:01Z")
        failed = dict(GREEN[1], conclusion="FAILURE", startedAt="2026-01-01T00:00:01Z")
        later = dict(GREEN[1], conclusion="SUCCESS", startedAt="2026-01-01T00:00:03Z")
        for rollup, fragment in (
                ([GREEN[0], cancelled], "check closes-lint is COMPLETED/CANCELLED"),
                ([GREEN[0], earlier, cancelled], "check closes-lint is COMPLETED/CANCELLED"),
                ([GREEN[0], failed, later], "check closes-lint is COMPLETED/FAILURE")):
            with self.subTest(fragment=fragment, runs=len(rollup)):
                self.gh_log.write_text("")
                self.mutate(rollup=rollup)
                self.assert_refused(fragment)

    def test_one_code_file_needs_the_all_class(self):
        self.mutate(files=REBLESS_FILES + ["engine/render/src/trixel.cpp"])
        result = self.assert_refused("engine/render/src/trixel.cpp is outside the rebless and "
                                     "docs classes; class all not enabled")
        self.assertIn("class=auto:all", result.stderr)

    def test_file_count_mismatch_refuses(self):
        self.mutate(changedFiles=5)
        self.assert_refused("changed-file count 5 != listed 2")

    def test_docs_class_waits_for_its_wave(self):
        self.mutate(files=[DOCS_FILE])
        result = self.assert_refused("class docs not enabled")
        self.assertIn("class=auto:docs", result.stderr)

    def test_docs_merge_when_enabled(self):
        self.write_conf('FLEET_AUTOMERGE_CLASSES="rebless, docs"\n')
        self.mutate(files=[DOCS_FILE, "README.md"])
        self.run_tool("--auto", "--repo", SLUG)
        self.assertEqual(self.events("merge")[0]["class"], "docs")

    def test_instruction_markdown_is_not_a_docs_merge(self):
        self.write_conf('FLEET_AUTOMERGE_CLASSES="rebless, docs"\n')
        for path in ("docs/agents/fixture-protocol.md", ".claude/commands/role-fixture.md",
                     "engine/fixture/CLAUDE.md"):
            with self.subTest(path=path):
                self.gh_log.write_text("")
                self.mutate(files=[DOCS_FILE, path])
                self.assert_refused(f"{path} is outside the rebless and docs classes")

    def test_review_on_old_head_without_rereview_refuses(self):
        self.mutate(reviews=[{"author": {"login": "jakildev"}, "body": "approve",
                              "commit": {"oid": HEAD_B}, "state": "COMMENTED",
                              "submittedAt": "2026-10-20T11:00:00Z"}])
        self.assert_refused("no review on the current head")

    def test_empty_review_body_does_not_count(self):
        self.mutate(reviews=[{"author": {"login": "jakildev"}, "body": "",
                              "commit": {"oid": HEAD_A}, "state": "COMMENTED",
                              "submittedAt": "2026-10-20T11:00:00Z"}])
        self.assert_refused("no review on the current head")

    def test_rereview_run_restores_provenance(self):
        self.mutate(reviews=[{"author": {"login": "jakildev"}, "body": "approve",
                              "commit": {"oid": HEAD_B}, "state": "COMMENTED",
                              "submittedAt": "2026-10-20T11:00:00Z"}],
                    rollup=GREEN + [REREVIEW_GREEN])
        dry = self.run_tool("--dry-run", "--repo", SLUG)
        self.assertIn("auto-rereview kept fleet:approved", dry.stdout)
        result = self.run_tool("--auto", "--repo", SLUG)
        self.assertIn("merged=1", result.stderr)
        merge = self.events("merge")[0]
        self.assertEqual(merge["provenance"]["review_sha"], HEAD_B)
        self.assertEqual(merge["provenance"]["rereview_run"], "https://x/rr")
        comment = self.state()["pulls"]["10"]["comments"][0]
        self.assertIn(f"auto-rereview kept fleet:approved on {HEAD_A[:9]}", comment)

    def test_skipped_rereview_reads_as_no_run(self):
        skipped = dict(REREVIEW_GREEN, conclusion="SKIPPED")
        old_review = {"author": {"login": "jakildev"}, "body": "approve",
                      "commit": {"oid": HEAD_B}, "state": "COMMENTED",
                      "submittedAt": "2026-10-20T11:00:00Z"}
        self.mutate(reviews=[old_review], rollup=GREEN + [skipped])
        self.assert_refused("no review on the current head")
        self.gh_log.write_text("")
        self.mutate(reviews=[old_review, dict(old_review, commit={"oid": HEAD_A},
                                              submittedAt="2026-10-20T11:30:00Z")],
                    rollup=GREEN + [skipped])
        dry = self.run_tool("--dry-run", "--repo", SLUG)
        self.assertIn(f"would merge: approved by jakildev on {HEAD_A[:9]}, checks green",
                      dry.stdout)

    def test_hold_window(self):
        self.write_conf("FLEET_AUTOMERGE_CLASSES=rebless\nFLEET_AUTOMERGE_HOLD_SECS=1800\n")
        self.mutate(events=[{"event": "labeled", "label": {"name": "fleet:approved"},
                             "created_at": "2026-10-20T11:58:00Z"}])
        self.assert_refused("hold window: 1680s left")
        self.gh_log.write_text("")
        self.mutate(events=[{"event": "labeled", "label": {"name": "fleet:approved"},
                             "created_at": "2026-10-20T11:00:00Z"}])
        self.run_tool("--auto", "--repo", SLUG)
        self.assertEqual(len(self.events("merge")), 1)

    def test_hold_without_label_history_refuses(self):
        self.write_conf("FLEET_AUTOMERGE_CLASSES=rebless\nFLEET_AUTOMERGE_HOLD_SECS=60\n")
        self.mutate(events=[])
        self.assert_refused("no fleet:approved label event")

    def test_github_refusing_the_merge_is_recorded_not_retried(self):
        self.set_state({"10": eligible_pr(10, HEAD_A)}, merge_fail=True)
        result = self.run_tool("--auto", "--repo", SLUG)
        self.assertIn("merge refused by GitHub", result.stderr)
        self.assertEqual(len(self.gh_calls("pr merge")), 1)
        self.assertEqual(len(self.events("merge-failed")), 1)
        self.assertEqual(self.events("merge"), [])
        self.assertEqual(self.gh_calls("pr edit"), [])


PENDING_STATUS = {"__typename": "StatusContext", "context": "all-checks", "state": "PENDING"}
STALE = {"context": "all-checks", "state": "pending", "updated_at": "2026-10-20T10:15:00Z",
         "description": "waiting on: fleet-tests, linux-build"}
BASELINE_ROW = {"context": "baseline-edits", "state": "success", "description": "current"}
ALWAYS_YML = "name: {}\non:\n  pull_request:\n"
FILTERED_YML = "name: Filtered\non:\n  pull_request:\n    paths:\n      - 'engine/**'\n"
DEFERRED_JOBS = ("jobs:\n  build:\n    if: github.event_name != 'pull_request' || "
                 "github.event.pull_request.base.ref == 'master'\n")


def deferred_yml(name, directory, trigger="", jobs=DEFERRED_JOBS):
    """A workflow that builds only for a pull request aimed at master."""
    return (f"name: {name}\non:\n  pull_request:\n    branches: [master]\n    paths:\n"
            f"      - '{directory}/**'\n{trigger}{jobs}")


def workflow_file(name, text, truncated=False):
    return {"name": name, "object": {"text": text, "isTruncated": truncated}}


def check_run(id_, name, conclusion="success", status="completed", suite=1):
    return {"id": id_, "name": name, "status": status, "conclusion": conclusion,
            "check_suite": {"id": suite}}


def workflow_run(id_, stem, conclusion="success", status="completed", suite=1,
                 event="pull_request", created_at=None):
    row = {"id": id_, "name": stem.title(), "status": status, "conclusion": conclusion,
           "check_suite_id": suite, "path": f".github/workflows/{stem}.yml"}
    if event is not None:
        row["event"] = event
    if created_at is not None:
        row["created_at"] = created_at
    return row


class ComputedAllChecks(AutomergeCase):
    """A pending `all-checks` status is settled by the aggregator's verdict on
    the head's live checks, and by nothing else."""

    FILES = [workflow_file("all-checks.yml", ALWAYS_YML.format("All Checks")),
             workflow_file("fixture-lint.yml", ALWAYS_YML.format("Fixture Lint")),
             workflow_file("fixture-filtered.yml", FILTERED_YML),
             {"name": "README.md", "object": {"text": None, "isTruncated": False}}]
    ALWAYS = {".github/workflows/fixture-lint.yml": "Fixture Lint"}
    CHECKS = [check_run(1, "closes-lint"), check_run(2, "linux-build", suite=2)]
    RUNS = [workflow_run(10, "fixture-lint"), workflow_run(11, "fixture-filtered", suite=2)]
    LISTINGS = ("statuses", "check_runs", "workflow_runs", "workflow_files")

    def stale_pr(self, number=10, head=HEAD_A, **over):
        fields = {"rollup": [dict(PENDING_STATUS)] + GREEN, "statuses": [BASELINE_ROW, STALE],
                  "check_runs": self.CHECKS, "workflow_runs": self.RUNS, **over}
        return eligible_pr(number, head, **fields)

    def head(self, files=None, extra=None, **over):
        self.gh_log.write_text("")
        self.set_state({"10": self.stale_pr(**over)},
                       workflow_files=self.FILES if files is None else files, **(extra or {}))

    def reads(self):
        return [ln for ln in self.gh_calls("api") if "&page=" in ln or "graphql" in ln]

    def refused(self, fragment):
        """Both modes refuse with `fragment`, and neither writes."""
        auto = self.run_in_process("--auto", "--repo", SLUG)
        self.assertEqual(auto.returncode, 0, auto.stderr)
        self.assertIn(fragment, auto.stderr)
        self.assertIn("merged=0", auto.stderr)
        self.assert_no_writes()
        self.assertEqual(self.events(), [])
        # A head that moved in the first run is read again from its old commit.
        state = self.state()
        for rec in state["pulls"].values():
            if "was" in rec:
                rec["moves_to"], rec["head"] = rec["head"], rec.pop("was")
        self.state_file.write_text(json.dumps(state), encoding="utf-8")
        dry = self.run_in_process("--dry-run", "--repo", SLUG)
        self.assertIn(fragment, dry.stdout)
        self.assertIn("0 would merge", dry.stdout)

    def test_a_green_head_under_a_stale_pending_status_merges(self):
        self.head()
        result = self.run_tool("--auto", "--repo", SLUG)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual([(e["pr"], e["head"]) for e in self.events("merge")], [(10, HEAD_A)])
        line = ("PR #10: all-checks verdict computed as success: 2 checks passed (workflows of "
                "master 555555555; the posted status is pending since 2026-10-20T10:15:00Z: "
                "waiting on: fleet-tests, linux-build)")
        self.assertIn(line, result.stderr)
        self.assertLess(result.stderr.index(line), result.stderr.index("PR #10: merged"))

    def test_the_dry_run_shows_the_computed_verdict(self):
        self.head()
        dry = self.run_tool("--dry-run", "--repo", SLUG)
        self.assertIn("PR #10  auto:rebless", dry.stdout)
        self.assertIn("checks green, all-checks verdict computed as success: 2 checks passed",
                      dry.stdout)
        self.assertIn("pending since 2026-10-20T10:15:00Z: waiting on: fleet-tests", dry.stdout)
        self.assertIn("1 would merge, 0 writes", dry.stdout)
        self.assert_no_writes()
        self.head(check_runs=self.CHECKS + [check_run(3, "perf-gate", "failure")])
        dry = self.run_tool("--dry-run", "--repo", SLUG)
        self.assertIn("all-checks verdict computed as failure: failed: perf-gate", dry.stdout)
        self.assertIn("0 would merge, 0 writes", dry.stdout)

    def test_every_answer_is_the_modules_own(self):
        cases = {
            "green": ({}, "success"),
            "neutral check": ({"check_runs": self.CHECKS + [check_run(3, "x", "neutral")]},
                              "success"),
            "failed check": ({"check_runs": self.CHECKS + [check_run(3, "perf-gate", "failure")]},
                             "failure"),
            "failed on the second page": (
                {"check_runs": [check_run(100 + i, f"c{i}") for i in range(100)]
                 + [check_run(300, "late", "failure")]}, "failure"),
            "startup failure": ({"workflow_runs": self.RUNS + [
                workflow_run(12, "broken", "startup_failure", suite=9)]}, "failure"),
            "no always-run run": ({"workflow_runs": self.RUNS[1:]}, "pending"),
            "newest run cancelled": ({"check_runs": self.CHECKS + [
                check_run(3, "closes-lint", "cancelled")]}, "pending"),
            "run queued without a check": ({"workflow_runs": self.RUNS + [
                workflow_run(12, "slow", None, "queued", suite=9)]}, "pending"),
            "check running": ({"check_runs": self.CHECKS + [
                check_run(3, "perf-gate", None, "in_progress")]}, "pending"),
            "baseline pending": ({"statuses": [STALE, dict(BASELINE_ROW, state="pending")]},
                                 "pending"),
            "baseline absent": ({"statuses": [STALE]}, "pending"),
        }
        for name, (over, expected) in cases.items():
            with self.subTest(case=name):
                rec = self.stale_pr(**over)
                state, description = agg.verdict(rec["check_runs"], rec["workflow_runs"],
                                                 self.ALWAYS, rec["statuses"])
                self.assertEqual(state, expected)
                self.head(**over)
                answer = f"all-checks verdict computed as {state}: {description} ("
                if state != "success":
                    self.refused(answer)
                    continue
                dry = self.run_in_process("--dry-run", "--repo", SLUG)
                self.assertIn(answer, dry.stdout)
                self.assertIn("1 would merge", dry.stdout)

    def test_the_module_is_asked_with_the_heads_inputs(self):
        self.head()
        with mock.patch.object(agg, "verdict", return_value=("pending", "sentinel")) as verdict:
            self.refused("all-checks verdict computed as pending: sentinel")
        for call in verdict.call_args_list:
            self.assertEqual(call.args, (self.CHECKS, self.RUNS, self.ALWAYS,
                                         [BASELINE_ROW, STALE]))
            self.assertEqual(call.kwargs, {"owed": {}})

    def test_every_other_entry_is_judged_first_and_costs_no_read(self):
        """The set-aside covers `all-checks` in state PENDING alone."""
        def status(context, state):
            return {"__typename": "StatusContext", "context": context, "state": state}

        for extra, fragment in (
                ([status("perf-gate", "PENDING")], "status perf-gate is PENDING"),
                ([status("baseline-edits", "PENDING")], "status baseline-edits is PENDING"),
                ([status("all-checks", "FAILURE")], "status all-checks is FAILURE"),
                ([status("all-checks", "ERROR")], "status all-checks is ERROR"),
                ([status("all-checks", "EXPECTED")], "status all-checks is EXPECTED"),
                ([dict(GREEN[0], name="all-checks", status="PENDING", conclusion=None)],
                 "check all-checks is PENDING/?"),
                ([dict(GREEN[0], conclusion="NEUTRAL")], "linux-build is COMPLETED/NEUTRAL"),
                ([dict(GREEN[0], status="QUEUED", conclusion=None)], "linux-build is QUEUED/?")):
            with self.subTest(fragment=fragment):
                self.head(rollup=[dict(PENDING_STATUS)] + GREEN + extra)
                self.refused(fragment)
                self.assertEqual(self.reads(), [])

    def test_a_later_gate_refuses_before_any_read(self):
        self.head(reviews=[])
        self.refused("no review on the current head")
        self.assertEqual(self.reads(), [])

    def test_a_status_that_turned_red_after_the_rollup_refuses(self):
        self.head(statuses=[BASELINE_ROW, dict(STALE, state="failure")])
        self.refused("status all-checks is FAILURE")
        self.head(statuses=[BASELINE_ROW])
        self.refused("status all-checks is gone from the head")

    def test_an_api_error_on_any_read_refuses(self):
        for name in self.LISTINGS:
            with self.subTest(read=name):
                self.head(extra={"fail_read": name})
                self.refused("HTTP 502")

    def test_a_listing_full_at_the_page_limit_refuses(self):
        full = agg.PER_PAGE * agg.MAX_PAGES
        for over in ({"check_runs": [check_run(i, f"c{i}") for i in range(full)]},
                     {"workflow_runs": self.RUNS + [workflow_run(100 + i, "fixture-lint")
                                                    for i in range(full)]}):
            with self.subTest(listing=list(over)):
                self.head(**over)
                self.refused(f"more than {full} items")

    def test_an_unreadable_workflow_file_refuses(self):
        named = "master's workflow file fixture-bad.yml is unreadable"
        other = workflow_file("fixture-other.yml", ALWAYS_YML.format("Fixture Lint"))
        for bad, fragment in (
                (workflow_file("fixture-bad.yml", None), named),
                (workflow_file("fixture-bad.yml", FILTERED_YML, truncated=True), named),
                (workflow_file("fixture-bad.yml", FILTERED_YML, truncated=None), named),
                ({"name": "fixture-bad.yml", "object": {}}, named),
                ({"name": "fixture-bad.yml", "object": None}, "not computed: AttributeError"),
                (workflow_file("fixture-bad.yml", FILTERED_YML + "# \udc80\n"),
                 "not computed: UnicodeEncodeError"),
                (workflow_file("fixture-lint.yml", FILTERED_YML),
                 "not computed: FileExistsError")):
            with self.subTest(bad=bad):
                self.head(files=self.FILES + [other, bad])
                self.refused(fragment)

    def test_a_malformed_graphql_answer_refuses_its_own_head_only(self):
        """Each answer is an HTTP 200. What a head owes is read from the same
        files, so both PRs are refused; the run still reaches the second."""
        def commit(value):
            return {"data": {"repository": {"object": value}}}

        error = {"message": "Something went wrong"}
        for answer, fragment in (
                ({"errors": [error]}, "gh: Something went wrong"),
                ({"data": None, "errors": [error]}, "gh: Something went wrong"),
                ({}, "not computed: KeyError"),
                ([], "not computed: TypeError"),
                ({"data": None}, "not computed: TypeError"),
                ({"data": {"repository": None}}, "not computed: TypeError"),
                (commit(None), "not computed: TypeError"),
                (commit({}), "not computed: KeyError"),
                (commit({"oid": "5" * 40}), "not computed: KeyError"),
                (commit({"oid": "5" * 40, "file": None}), "not computed: TypeError")):
            with self.subTest(answer=answer):
                self.head(extra={"graphql_answer": answer})
                self.refused(fragment)
                self.set_state({"10": self.stale_pr(), "11": eligible_pr(11, HEAD_B)},
                               graphql_answer=answer)
                dry = self.run_in_process("--dry-run", "--repo", SLUG)
                self.assertIn("2 candidate(s), 0 would merge", dry.stdout)
                auto = self.run_in_process("--auto", "--repo", SLUG)
                self.assertIn("PR #10: refused: unreadable: ", auto.stderr)
                self.assertIn("PR #11: refused: unreadable: ", auto.stderr)
                self.assert_no_writes()

    def test_an_empty_workflow_listing_refuses(self):
        self.head(files=[])
        self.refused("master's workflow file listing is empty")

    def test_an_empty_always_run_set_refuses(self):
        self.head(files=[self.FILES[0], self.FILES[2]])
        self.refused("master's workflow files name no always-run workflow")

    def test_a_head_that_moved_refuses_and_is_never_counted_as_a_refusal(self):
        for after in ("statuses", "check_runs", "workflow_runs"):
            with self.subTest(after=after):
                self.head(moves_to=HEAD_B, moves_after=after)
                self.refused("head moved from aaaaaaaaa to bbbbbbbbb")
                self.assertFalse((self.state_dir / "automerge-latch").exists())

    def test_an_always_run_workflow_only_master_has_is_required(self):
        """The set is master's own, not the checkout's the executor runs from."""
        self.assertFalse((ROOT.parents[1] / agg.WORKFLOW_DIR / "fixture-new.yml").exists())
        self.head(files=self.FILES + [workflow_file("fixture-new.yml",
                                                    ALWAYS_YML.format("Fixture New"))])
        self.refused("computed as pending: not reported: Fixture New (workflows of master "
                     "555555555;")

    def test_workflow_added_after_the_first_run_does_not_hold_the_head(self):
        first = "2026-10-19T11%3A00%3A00Z"
        runs = [
            workflow_run(10, "fixture-lint", event="pull_request",
                         created_at="2026-10-19T11:00:00Z"),
            workflow_run(11, "fixture-filtered", suite=2, event="pull_request",
                         created_at="2026-10-20T11:00:00Z"),
        ]
        files = self.FILES + [workflow_file("fixture-new.yml",
                                            ALWAYS_YML.format("Fixture New"))]
        history = [workflow_file("fixture-lint.yml", ALWAYS_YML.format("Fixture Lint"))]
        extra = {"history_time": first, "history_workflow_files": history}
        self.head(files=files, extra=extra, workflow_runs=runs)
        dry = self.run_in_process("--dry-run", "--repo", SLUG)
        self.assertIn("1 would merge", dry.stdout)
        self.assertNotIn("not reported: Fixture New", dry.stdout)
        self.head(files=files, extra=extra, workflow_runs=runs)
        auto = self.run_in_process("--auto", "--repo", SLUG)
        self.assertIn("PR #10: merged", auto.stderr)
        for command in ("pr update-branch", "pr close", "pr reopen"):
            self.assertEqual(self.gh_calls(command), [])

    def test_workflow_present_at_the_first_run_still_holds_the_head(self):
        created = "2026-10-20T11:00:00Z"
        runs = [workflow_run(10, "fixture-lint", event="pull_request",
                             created_at=created)]
        new = workflow_file("fixture-new.yml", ALWAYS_YML.format("Fixture New"))
        self.head(
            files=self.FILES + [new],
            extra={
                "history_time": "2026-10-20T11%3A00%3A00Z",
                "history_workflow_files": [self.FILES[1], new],
            },
            workflow_runs=runs,
        )
        self.refused("computed as pending: not reported: Fixture New")

    def test_unreadable_push_history_refuses(self):
        new = workflow_file("fixture-new.yml", ALWAYS_YML.format("Fixture New"))
        runs = [workflow_run(10, "fixture-lint", created_at="2026-10-20T11:00:00Z")]
        for extra in ({"history_commit": None},
                      {"history_workflow_files": [workflow_file("fixture-new.yml", None)]}):
            with self.subTest(extra=extra):
                self.head(files=self.FILES + [new], extra=extra, workflow_runs=runs)
                self.refused("all-checks not computed: ApiError")

    # The last read before a merge is a query too, and none of the workflow files.
    @mock.patch.object(lane, "last_labels", lambda *_: ["fleet:approved"])
    def test_an_uncomputable_head_does_not_end_the_run(self):
        """A row the module cannot read refuses its own head only; the workflow
        files are read once for both, and once at the tip the second goes onto."""
        self.set_state({"10": self.stale_pr(check_runs=[{"id": 1}]),
                        "11": self.stale_pr(11, HEAD_B)}, workflow_files=self.FILES)
        result = self.run_in_process("--auto", "--repo", SLUG)
        self.assertIn("PR #10: refused: unreadable: all-checks not computed: KeyError",
                      result.stderr)
        self.assertEqual([e["pr"] for e in self.events("merge")], [11])
        self.assertEqual([call.rsplit(" at=", 1)[1].strip()
                          for call in self.gh_log.read_text(encoding="utf-8").splitlines()
                          if " at=" in call], ["refs/heads/master", MASTER_TIP])

    def twin_head(self, twin, **extra):
        """PR #10's head with `twin`'s two lint runs beside the green rest."""
        self.head(check_runs=self.CHECKS[1:] + [twin.check, twin.cancelled_check],
                  workflow_runs=self.RUNS + [twin.green, twin.cancelled],
                  extra={"proof": twin.proof(), **extra})

    def test_a_cancelled_lint_twin_merges_with_no_rerun(self):
        twin = aggregate_suite.TwinHead(repo=SLUG, number=10)
        self.assertEqual(twin.green["head_sha"], HEAD_A)
        self.twin_head(twin)
        result = self.run_in_process("--auto", "--repo", SLUG)
        self.assertIn("all-checks verdict computed as success: 2 checks passed", result.stderr)
        self.assertEqual([e["pr"] for e in self.events("merge")], [10])
        calls = self.gh_log.read_text(encoding="utf-8").splitlines()
        self.assertEqual([c for c in calls if "rerun" in c or "/dispatches" in c], [])
        reads = [calls.index(f"api {path}") for path in twin.lane_paths()]
        # The head is read again after the last of them, so a push is seen.
        self.assertTrue(any(c.startswith("pr view 10") and c.endswith("--json headRefOid")
                            for c in calls[max(reads):]), calls)

    def test_a_twin_of_another_pull_request_at_the_same_head_blocks(self):
        twin = aggregate_suite.TwinHead(repo=SLUG, number=11)
        self.twin_head(twin)
        self.refused("computed as pending: waiting on: PR Closes Lint")

    def posted_head(self, twin, posted, numbers=(10,), **extra):
        """Each of `numbers` at `twin`'s head, whose `all-checks` status is `posted`."""
        self.gh_log.write_text("")
        state, description = posted
        row = {"__typename": "StatusContext", "context": "all-checks", "state": state.upper()}
        over = {"rollup": [row] + GREEN,
                "statuses": [BASELINE_ROW, dict(STALE, state=state, description=description)],
                "check_runs": self.CHECKS[1:] + [twin.check, twin.cancelled_check],
                "workflow_runs": self.RUNS + [twin.green, twin.cancelled]}
        self.set_state({str(n): self.stale_pr(n, **over) for n in numbers},
                       workflow_files=self.FILES, proof=twin.proof(), **extra)

    def success_of_a_twin(self):
        """What the aggregator posts while the linted pull request is alone at the head."""
        workflows = self.dir / "master" / agg.WORKFLOW_DIR
        workflows.mkdir(parents=True)
        (workflows / "always.yml").write_text(aggregate_suite.ALWAYS_YML, encoding="utf-8")
        api = aggregate_suite.TwinHead(number=11).api()
        posted = agg.reconcile(api, aggregate_suite.REPO, HEAD_A, self.dir / "master")
        self.assertEqual(posted[0], "success")
        return posted

    def test_a_posted_success_of_a_twin_passes_the_linted_pull_request_alone(self):
        """#10 opens at the head after the status turned green, and no later
        verdict has replaced it."""
        self.posted_head(aggregate_suite.TwinHead(repo=SLUG, number=11),
                         self.success_of_a_twin(), numbers=(10, 11))
        dry = self.run_in_process("--dry-run", "--repo", SLUG)
        self.assertIn("2 candidate(s), 1 would merge", dry.stdout)
        self.assertRegex(dry.stdout, r"PR #10  human .*computed as pending: "
                                     r"waiting on: PR Closes Lint")
        self.assertRegex(dry.stdout, r"PR #11  auto:rebless .*computed as success: "
                                     r"2 checks passed")
        self.run_in_process("--auto", "--repo", SLUG)
        self.assertEqual([e["pr"] for e in self.events("merge")], [11])

    def test_an_ordinary_posted_success_costs_one_read(self):
        self.posted_head(aggregate_suite.TwinHead(repo=SLUG), ("success", "2 checks passed"))
        dry = self.run_in_process("--dry-run", "--repo", SLUG)
        self.assertIn("1 would merge", dry.stdout)
        self.assertNotIn("verdict computed", dry.stdout)
        status = f"/commits/{HEAD_A}/status?per_page="
        self.assertEqual(len([c for c in self.reads() if status in c]), 1)
        self.assertEqual([c for c in self.reads() if "/check-runs?" in c], [])

    def test_a_posted_success_that_cannot_be_read_or_has_gone_refuses(self):
        twin = aggregate_suite.TwinHead(repo=SLUG)
        self.posted_head(twin, ("success", "2 checks passed"), fail_read="statuses")
        self.refused("status all-checks is unreadable: ApiError")
        self.posted_head(twin, ("success", "2 checks passed"))
        state = self.state()
        state["pulls"]["10"]["statuses"] = [BASELINE_ROW]
        self.state_file.write_text(json.dumps(state), encoding="utf-8")
        self.refused("status all-checks is gone from the head")

    def test_a_twin_that_ran_its_own_copy_of_the_lint_blocks(self):
        twin = aggregate_suite.TwinHead(repo=SLUG, number=10)
        twin.files.append({"filename": "scripts/fleet/fleet-pr-closes-lint"})
        self.twin_head(twin)
        self.refused("computed as pending: waiting on: PR Closes Lint")

    def test_a_cancelled_lint_run_for_a_later_edit_still_blocks(self):
        for created in ("2026-12-27T14:20:00Z", "2026-12-27T14:18:27Z"):
            with self.subTest(created=created):
                twin = aggregate_suite.TwinHead(repo=SLUG, number=10)
                twin.cancelled["created_at"] = created
                self.twin_head(twin)
                self.refused("computed as pending: waiting on: PR Closes Lint")

    def test_a_cancelled_lint_twin_with_an_unreadable_proof_refuses(self):
        twin = aggregate_suite.TwinHead(repo=SLUG, number=10)
        for path in twin.lane_paths():
            with self.subTest(path=path):
                self.twin_head(twin, fail_read=path)
                self.refused("all-checks not computed: ApiError")
                self.refused("HTTP 502")

    def test_a_held_head_stays_quiet(self):
        self.head(merge_fail="GraphQL: Resource not accessible by integration (mergePullRequest)")
        self.run_in_process("--auto", "--repo", SLUG)
        self.assertEqual(len(self.gh_calls("pr merge")), 1)
        again = self.run_in_process("--auto", "--repo", SLUG)
        self.assertEqual(len(self.gh_calls("pr merge")), 1)
        self.assertNotIn("PR #10", again.stderr)


class OwedWorkflows(AutomergeCase):
    """A head is merged only with a passing pull_request run of every workflow
    that skips stacked pull requests and that its changed files admit."""

    LONG = "Long Build (.github/workflows/long-build.yml)"
    FILES = [workflow_file("fixture-lint.yml", ALWAYS_YML.format("Fixture Lint")),
             workflow_file("long-build.yml", deferred_yml("Long Build", "engine")),
             workflow_file("long-perf.yml", deferred_yml("Long Perf", "engine/perf"))]
    LINT = workflow_run(10, "fixture-lint")
    BUILD = workflow_run(11, "long-build", suite=2)
    CHECKS = [check_run(1, "closes-lint"), check_run(2, "linux-build", suite=2)]
    PASSED = {"__typename": "StatusContext", "context": "all-checks", "state": "SUCCESS"}

    def setUp(self):
        super().setUp()
        self.write_conf("FLEET_AUTOMERGE_CLASSES=all\n")

    def head(self, runs, posted=None, workflow_files=None, **over):
        self.gh_log.write_text("")
        rollup = GREEN + ([posted] if posted else [])
        fields = {"files": [CODE_FILE], "rollup": rollup, "check_runs": self.CHECKS,
                  "statuses": [BASELINE_ROW, STALE], "workflow_runs": runs, **over}
        self.set_state({"10": eligible_pr(10, HEAD_A, **fields)},
                       workflow_files=workflow_files or self.FILES)

    def refused(self, *fragments):
        dry = self.run_in_process("--dry-run", "--repo", SLUG)
        auto = self.run_in_process("--auto", "--repo", SLUG)
        for fragment in fragments:
            self.assertIn(fragment, dry.stdout)
            self.assertIn(fragment, auto.stderr)
        self.assertIn("1 candidate(s), 0 would merge, 0 writes", dry.stdout)
        self.assert_no_writes()
        self.assertEqual(self.gh_calls(ASYNC_PUT), [])

    def merged(self):
        result = self.run_in_process("--auto", "--repo", SLUG)
        self.assertIn("merged=1", result.stderr)
        self.assertEqual([(e["pr"], e["head"]) for e in self.events("merge")], [(10, HEAD_A)])

    def test_a_green_head_with_no_run_of_an_owed_workflow_refuses(self):
        for name, posted in (("success", self.PASSED), ("pending", PENDING_STATUS),
                             ("missing", None)):
            with self.subTest(all_checks=name):
                self.head([self.LINT], posted)
                self.refused(f"head {HEAD_A[:9]} owes a passing pull_request run of {self.LONG}: "
                             "no pull_request run")

    def test_a_run_on_an_earlier_head_does_not_pay(self):
        """The earlier head is another commit's listing; the run is only there."""
        for posted in (self.PASSED, PENDING_STATUS, None):
            with self.subTest(posted=posted):
                self.head([self.LINT], posted)
                state = self.state()
                state["pulls"]["9"] = eligible_pr(9, HEAD_B, labels=[], state="CLOSED",
                                                  workflow_runs=[self.LINT, self.BUILD])
                self.state_file.write_text(json.dumps(state), encoding="utf-8")
                self.refused(f"head {HEAD_A[:9]} owes", self.LONG)

    def test_a_run_that_has_not_passed_does_not_pay(self):
        def build(*args, **kwargs):
            return workflow_run(12, "long-build", *args, **kwargs)

        for runs, reading in (
                ([build(None, "queued")], "queued/?"),
                ([build(None, "in_progress")], "in_progress/?"),
                ([build("failure")], "completed/failure"),
                ([self.BUILD, build("cancelled")], "completed/cancelled"),
                ([build("skipped")], "newest pull_request run was skipped"),
                ([self.BUILD, build("skipped")], "newest pull_request run was skipped"),
                ([build("neutral")], "completed/neutral"),
                ([build(event="workflow_dispatch")], "no pull_request run")):
            with self.subTest(reading=reading):
                self.head([self.LINT, *runs])
                self.refused(f"{self.LONG}: {reading}")

    def test_every_owed_workflow_paid_merges_that_head(self):
        self.head([self.LINT, self.BUILD])
        self.merged()
        self.assertIn(f"--match-head-commit {HEAD_A}", self.gh_calls("pr merge")[0])

    def test_two_owed_workflows_are_both_required(self):
        files = ["engine/perf/fixture.cpp"]
        self.head([self.LINT, self.BUILD], files=files)
        self.refused("run of Long Perf (.github/workflows/long-perf.yml): no pull_request run")
        self.head([self.LINT, self.BUILD, workflow_run(12, "long-perf")], files=files)
        self.merged()

    def test_a_stack_member_that_paid_merges_through_the_asynchronous_endpoint(self):
        self.head([self.LINT, self.BUILD], stack=True)
        self.merged()
        self.assertEqual(self.state()["pulls"]["10"]["async_requests"][0]["sha"], HEAD_A)

    def test_a_paid_head_under_a_pending_status_merges(self):
        self.head([self.LINT, self.BUILD], PENDING_STATUS)
        self.merged()

    def test_a_change_no_deferred_workflow_admits_owes_nothing(self):
        self.head([self.LINT], files=[DOCS_FILE])
        self.merged()

    def test_a_repository_that_defers_nothing_reads_no_runs(self):
        # The trial's own check of the suite runs reads them for every head.
        self.write_conf("FLEET_AUTOMERGE_CLASSES=all\nFLEET_AUTOMERGE_TRIAL=off\n")
        self.head([self.LINT], workflow_files=self.FILES[:1])
        self.merged()
        self.assertEqual(self.gh_calls(f"api repos/{SLUG}/actions/runs"), [])

    def test_a_repository_with_no_always_run_workflow_still_merges(self):
        self.head([self.BUILD], workflow_files=self.FILES[1:])
        self.merged()

    def test_an_owed_set_that_cannot_be_computed_refuses(self):
        for bad in (deferred_yml("Long Build", "engine", "    types: [opened]\n"),
                    deferred_yml("Long Build", "engine", "      - 'a?b'\n"),
                    deferred_yml("Long Build", "engine", jobs="jobs:\n  build:\n    runs-on: x\n")):
            with self.subTest(text=bad):
                self.head([self.LINT, self.BUILD],
                          workflow_files=[self.FILES[0], workflow_file("long-build.yml", bad)])
                self.refused("owed workflows not computed: OwedError")
        self.head([self.LINT, self.BUILD])
        state = self.state()
        self.state_file.write_text(json.dumps({**state, "fail_read": "workflow_runs"}),
                                   encoding="utf-8")
        self.refused("owed workflows not computed: ApiError", "HTTP 502")


class AllClass(AutomergeCase):
    """`all` admits any path, the fleet's own control files included."""

    def setUp(self):
        super().setUp()
        self.write_conf("FLEET_AUTOMERGE_CLASSES=all\n")

    def test_code_merges_and_the_ledger_says_what_it_touched(self):
        self.set_state({"10": eligible_pr(10, HEAD_A, files=[
            CODE_FILE, "engine/fixture/src/other.cpp", "engine/fixture/CLAUDE.md",
            "scripts/fleet/fleet-fixture", ".github/workflows/fixture.yml"])})
        result = self.run_tool("--auto", "--repo", SLUG)
        self.assertIn("merged=1", result.stderr)
        merge = self.events("merge")[0]
        self.assertEqual(merge["class"], "all")
        self.assertEqual(merge["files"], 5)
        self.assertEqual(merge["areas"], ["engine/fixture", ".github", "scripts/fleet"])
        self.assertEqual(merge["flags"], ["fleet-control", "instructions"])
        self.assertTrue(self.state()["pulls"]["10"]["comments"][0].startswith(
            "Auto-merged (class=all): approved by jakildev"))

    def test_narrower_sets_keep_their_own_class(self):
        self.run_tool("--auto", "--repo", SLUG)
        self.assertEqual(self.events("merge")[0]["class"], "rebless")

    def test_a_set_past_the_file_listing_still_refuses(self):
        self.set_state({"10": eligible_pr(10, HEAD_A, files=[CODE_FILE], changedFiles=3001)})
        self.assert_refused("changed-file count 3001 != listed 1")


class ObjectiveFiles(AutomergeCase):
    """An objective file keeps its pull request for the owner under any class
    list; the same pull request without it merges."""

    REASON = f"{OBJECTIVE_FILE} is an objective file, which only the owner merges"

    def setUp(self):
        super().setUp()
        self.write_conf("FLEET_AUTOMERGE_CLASSES=all\n")

    def assert_owners(self, **over):
        self.gh_log.write_text("")
        self.set_state({"10": eligible_pr(10, HEAD_A, **over)})
        result = self.assert_refused(self.REASON)
        self.assertNotIn("class=", result.stderr)
        self.assertEqual(self.gh_calls(ASYNC_PUT), [])
        dry = self.run_in_process("--dry-run", "--repo", SLUG)
        self.assertRegex(dry.stdout, r"PR #10  human .*reason=" + re.escape(self.REASON))

    def merge_event(self, **over):
        self.set_state({"10": eligible_pr(10, HEAD_A, **over)})
        result = self.run_in_process("--auto", "--repo", SLUG)
        self.assertIn("merged=1", result.stderr)
        return self.events("merge")[-1]

    def test_the_owners_baseline_permit_does_not_admit_an_objective_file(self):
        self.assert_owners(files=[CODE_FILE, OBJECTIVE_FILE],
                           labels=["fleet:approved", PERMIT], baseline_status=graded(True))

    def test_one_objective_file_holds_the_pull_request(self):
        for files in ([CODE_FILE, OBJECTIVE_FILE], [OBJECTIVE_FILE], [DOCS_FILE, OBJECTIVE_FILE]):
            with self.subTest(files=files):
                self.assert_owners(files=files)

    def test_no_class_list_admits_it(self):
        self.write_conf('FLEET_AUTOMERGE_CLASSES="rebless docs ratchet all"\n')
        self.assert_owners(files=[CODE_FILE, OBJECTIVE_FILE])

    def test_a_rename_out_of_the_directory_is_held(self):
        self.assert_owners(files=[DOCS_FILE], renamed={DOCS_FILE: OBJECTIVE_FILE})

    def test_the_same_pull_request_without_it_merges(self):
        self.assertEqual(self.merge_event(files=[CODE_FILE])["class"], "all")

    def test_another_rename_keeps_its_class_and_file_count(self):
        event = self.merge_event(files=[DOCS_FILE, "README.md"], renamed={DOCS_FILE: CODE_FILE})
        self.assertEqual((event["class"], event["files"], event["areas"]),
                         ("docs", 2, ["(root)", "docs/design"]))


class BranchLifecycle(AutomergeCase):
    PARENT_BRANCH = "feat/parent"

    def parent_and_child(self):
        parent = eligible_pr(10, HEAD_A, head_branch=self.PARENT_BRANCH)
        child = eligible_pr(11, HEAD_B, base=self.PARENT_BRANCH,
                            head_branch="feat/child", labels=["fleet:wip"])
        self.set_state({"10": parent, "11": child})

    def seed_owed_branch(self, **state_overrides):
        parent = eligible_pr(10, HEAD_A, head_branch=self.PARENT_BRANCH, state="MERGED")
        self.set_state({"10": parent}, **state_overrides)
        event = {"event": "merge", "repo": SLUG, "pr": 10, "head": HEAD_A,
                 "branch": self.PARENT_BRANCH, "ts": NOW}
        self.ledger.write_text(json.dumps(event) + "\n", encoding="utf-8")

    def test_an_unlinked_child_survives_and_the_branch_is_deleted_later(self):
        self.parent_and_child()
        first = self.run_in_process("--auto", "--repo", SLUG)
        state = self.state()
        self.assertEqual(state["pulls"]["10"]["state"], "MERGED")
        self.assertEqual(state["pulls"]["11"]["state"], "OPEN")
        self.assertEqual(state["pulls"]["11"]["base"], self.PARENT_BRANCH)
        self.assertEqual(state["branches"][self.PARENT_BRANCH], HEAD_A)
        self.assertEqual(self.events("merge")[0]["branch"], self.PARENT_BRANCH)
        self.assertEqual(self.gh_calls("api -X DELETE"), [])
        self.assertIn("kept for open child pull request(s) #11", first.stderr)

        self.gh_log.write_text("")
        second = self.run_in_process("--auto", "--repo", SLUG)
        self.assertNotIn("branch 'feat/parent' kept", second.stderr)
        self.assertEqual(self.gh_calls("api -X DELETE"), [])

        state = self.state()
        state["pulls"]["11"]["base"] = "master"
        self.state_file.write_text(json.dumps(state), encoding="utf-8")
        self.run_in_process("--auto", "--repo", SLUG)
        self.assertNotIn(self.PARENT_BRANCH, self.state()["branches"])
        self.assertEqual(len(self.gh_calls("api -X DELETE")), 1)
        self.assertEqual(self.events("branch-settled")[0]["reason"], "deleted")

        self.gh_log.write_text("")
        self.run_in_process("--auto", "--repo", SLUG)
        self.assertEqual(self.gh_calls("api -X DELETE"), [])

    def test_stub_delete_branch_closes_the_unlinked_child(self):
        self.parent_and_child()
        body = self.dir / "merge-body.md"
        body.write_text("fixture body\n", encoding="utf-8")
        proc = subprocess.run(
            [sys.executable, str(self.bin / "gh"), "pr", "merge", "10", "--repo", SLUG,
             "--squash", "--delete-branch", "--match-head-commit", HEAD_A,
             "--body-file", str(body)],
            capture_output=True, text=True, timeout=60, env=self.env, check=False)
        self.assertEqual(proc.returncode, 0, proc.stderr)
        self.assertEqual(self.state()["pulls"]["11"]["state"], "CLOSED")

    def test_moved_and_missing_branches_are_settled_without_delete(self):
        for branch_state, reason in ((HEAD_B, "tip-moved"), (None, "already-gone")):
            with self.subTest(reason=reason):
                self.seed_owed_branch()
                state = self.state()
                if branch_state is None:
                    del state["branches"][self.PARENT_BRANCH]
                else:
                    state["branches"][self.PARENT_BRANCH] = branch_state
                self.state_file.write_text(json.dumps(state), encoding="utf-8")
                self.run_in_process("--auto", "--repo", SLUG)
                self.assertEqual(self.events("branch-settled")[-1]["reason"], reason)
                self.assertEqual(self.gh_calls("api -X DELETE"), [])
                self.ledger.unlink()
                self.gh_log.write_text("")

    def test_a_closed_or_merged_child_releases_the_branch(self):
        for child_state in ("CLOSED", "MERGED"):
            with self.subTest(child_state=child_state):
                self.parent_and_child()
                self.run_in_process("--auto", "--repo", SLUG)
                state = self.state()
                state["pulls"]["11"]["state"] = child_state
                self.state_file.write_text(json.dumps(state), encoding="utf-8")
                self.gh_log.write_text("")
                self.run_in_process("--auto", "--repo", SLUG)
                self.assertNotIn(self.PARENT_BRANCH, self.state()["branches"])
                self.assertEqual(len(self.gh_calls("api -X DELETE")), 1)
                self.ledger.unlink()
                self.gh_log.write_text("")

    def test_branch_read_and_delete_failures_keep_the_debt_and_log_once(self):
        for failure in ("list", "malformed-list", "tip", "delete"):
            with self.subTest(failure=failure):
                self.seed_owed_branch(branch_fail=failure)
                first = self.run_in_process("--auto", "--repo", SLUG)
                second = self.run_in_process("--auto", "--repo", SLUG)
                self.assertEqual(self.events("branch-settled"), [])
                self.assertIn("branch 'feat/parent' kept", first.stderr)
                self.assertNotIn("branch 'feat/parent' kept", second.stderr)
                state = self.state()
                state.pop("branch_fail")
                self.state_file.write_text(json.dumps(state), encoding="utf-8")
                self.run_in_process("--auto", "--repo", SLUG)
                self.assertEqual(self.events("branch-settled")[-1]["reason"], "deleted")
                self.ledger.unlink()
                self.gh_log.write_text("")

    def test_a_merge_whose_branch_step_fails_is_recorded_and_says_why(self):
        reasons = {"list": "open-child read failed", "malformed-list": "open-child read failed",
                   "tip": "tip read failed", "delete": "delete failed"}
        for failure, reason in reasons.items():
            with self.subTest(failure=failure):
                self.set_state({"10": eligible_pr(10, HEAD_A, head_branch=self.PARENT_BRANCH)},
                               branch_fail=failure)
                with mock.patch.dict(os.environ, self.env, clear=True):
                    standing = lane.Paths().branch_error_marker(SLUG)
                standing.parent.mkdir(parents=True, exist_ok=True)
                standing.write_text("")
                first = self.run_in_process("--auto", "--repo", SLUG)
                self.assertEqual(self.state()["pulls"]["10"]["state"], "MERGED")
                self.assertEqual(self.events("merge")[-1]["pr"], 10)
                self.assertIn(f"PR #10: branch 'feat/parent' kept; {reason}", first.stderr)
                self.assertIn(self.PARENT_BRANCH, self.state()["branches"])
                self.assertEqual(self.events("branch-settled"), [])
                later = "".join(self.run_in_process("--auto", "--repo", SLUG).stderr
                                for _ in range(3))
                self.assertLessEqual(later.count("kept; "), 1)
                self.ledger.unlink()

    def test_an_unread_master_does_not_hold_the_branch_step(self):
        self.seed_owed_branch()
        self.reading_fixture.write_text(
            json.dumps({"default": {"verdict": "unread", "error": "deadline"}}),
            encoding="utf-8")
        result = self.run_in_process("--auto", "--repo", SLUG)
        self.assertIn("merging nothing", result.stderr)
        self.assertEqual(self.events("branch-settled")[-1]["reason"], "deleted")

    def test_switches_and_dry_run_do_not_settle_owed_branches(self):
        self.seed_owed_branch()
        kill = self.home / ".fleet" / "automerge.off"
        kill.write_text("")
        self.run_in_process("--auto", "--repo", SLUG)
        self.assertIn(self.PARENT_BRANCH, self.state()["branches"])
        kill.unlink()
        self.run_in_process("--dry-run", "--repo", SLUG)
        self.assertIn(self.PARENT_BRANCH, self.state()["branches"])
        self.assertEqual(self.events("branch-settled"), [])


class LaneAccounts(AutomergeCase):
    """The repository is public: only a lane account's PR, from a branch of the
    repository itself, vouched for by a lane account's review, merges."""

    def mutate(self, **over):
        self.set_state({"10": eligible_pr(10, HEAD_A, **over)})

    def test_another_account_is_left_to_the_human(self):
        for login in ("stranger", "app/dependabot"):
            with self.subTest(login=login):
                self.gh_log.write_text("")
                self.mutate(author={"login": login})
                self.assert_refused(f"opened by {login}, not a lane account")

    def test_a_fork_head_is_left_to_the_human(self):
        self.mutate(cross=True)
        self.assert_refused("head branch is in a fork")

    def test_unreadable_author_refuses(self):
        for author, fragment in ((None, "unreadable field(s) author"),
                                 ({}, "PR author unreadable"),
                                 ({"login": ""}, "PR author unreadable")):
            with self.subTest(author=author):
                self.gh_log.write_text("")
                self.mutate(author=author)
                self.assert_refused(fragment)

    def test_the_default_account_is_the_repository_owner_in_any_case(self):
        self.mutate(author={"login": "JakilDev"})
        self.run_tool("--auto", "--repo", SLUG)
        self.assertEqual(len(self.events("merge")), 1)

    def test_configured_accounts_replace_the_owner(self):
        self.write_conf('FLEET_AUTOMERGE_CLASSES=rebless\nFLEET_AUTOMERGE_AUTHORS="app/fleet-bot"\n')
        self.assert_refused("opened by jakildev, not a lane account")
        self.gh_log.write_text("")
        review = {"author": {"login": "app/fleet-bot"}, "body": "approve",
                  "commit": {"oid": HEAD_A}, "state": "COMMENTED",
                  "submittedAt": "2026-10-20T11:00:00Z"}
        self.mutate(author={"login": "app/fleet-bot"}, reviews=[review])
        dry = self.run_tool("--dry-run", "--repo", SLUG)
        self.assertIn("authors=app/fleet-bot", dry.stdout)
        self.run_tool("--auto", "--repo", SLUG)
        self.assertEqual(self.events("merge")[0]["provenance"]["review_author"], "app/fleet-bot")

    def test_malformed_accounts_enable_nothing(self):
        self.write_conf("FLEET_AUTOMERGE_CLASSES=rebless\nFLEET_AUTOMERGE_AUTHORS=jakildev/x\n")
        result = self.run_tool("--auto", "--repo", SLUG)
        self.assertIn("lane disabled", result.stderr)
        self.assertIn("not an account login", result.stderr)
        self.assert_no_writes()

    def test_environment_cannot_add_an_account(self):
        self.mutate(author={"login": "stranger"})
        result = self.run_tool("--auto", "--repo", SLUG,
                               env_extra={"FLEET_AUTOMERGE_AUTHORS": "stranger"})
        self.assertIn("not a lane account", result.stderr)
        self.assert_no_writes()

    def test_a_strangers_review_is_not_provenance(self):
        self.mutate(reviews=[{"author": {"login": "stranger"}, "body": "LGTM, approve",
                              "commit": {"oid": HEAD_A}, "state": "APPROVED",
                              "submittedAt": "2026-10-20T11:30:00Z"}])
        self.assert_refused("no review on the current head by a lane account")

    def test_a_dismissed_review_is_not_provenance(self):
        dismissed = {"author": {"login": "jakildev"}, "body": "approve",
                     "commit": {"oid": HEAD_A}, "state": "DISMISSED",
                     "submittedAt": "2026-10-20T11:30:00Z"}
        for rollup in (GREEN, GREEN + [REREVIEW_GREEN]):
            with self.subTest(checks=len(rollup)):
                self.gh_log.write_text("")
                self.mutate(reviews=[dismissed], rollup=rollup)
                self.assert_refused("no review on the current head by a lane account")


class SmokeDebt(AutomergeCase):
    """Smoke debt rides onto the merged PR unless the conf says the lane waits."""

    WAIT = "FLEET_AUTOMERGE_CLASSES=rebless\nFLEET_AUTOMERGE_SMOKE_DEBT=wait\n"

    def test_owed_smoke_waits_where_configured(self):
        self.write_conf(self.WAIT)
        for label in ("fleet:needs-windows-smoke", "fleet:needs-macos-smoke"):
            with self.subTest(label=label):
                self.gh_log.write_text("")
                self.set_state({"10": eligible_pr(10, HEAD_A, labels=["fleet:approved", label])})
                self.assert_refused(f"smoke still owed ({label}; FLEET_AUTOMERGE_SMOKE_DEBT=wait)")
        dry = self.run_tool("--dry-run", "--repo", SLUG)
        self.assertIn("smoke-debt=wait", dry.stdout)

    def test_a_verified_host_does_not_wait(self):
        self.write_conf(self.WAIT)
        self.set_state({"10": eligible_pr(10, HEAD_A, labels=[
            "fleet:approved", "fleet:verified-windows", "fleet:authored-on-macos"])})
        self.run_tool("--auto", "--repo", SLUG)
        self.assertEqual(len(self.events("merge")), 1)

    def test_an_unknown_policy_enables_nothing(self):
        self.write_conf("FLEET_AUTOMERGE_CLASSES=rebless\nFLEET_AUTOMERGE_SMOKE_DEBT=block\n")
        result = self.run_tool("--auto", "--repo", SLUG)
        self.assertIn("lane disabled", result.stderr)
        self.assertIn("not merge or wait", result.stderr)
        self.assert_no_writes()

    def test_environment_cannot_set_the_policy(self):
        self.run_tool("--auto", "--repo", SLUG,
                      env_extra={"FLEET_AUTOMERGE_SMOKE_DEBT": "wait"})
        self.assertEqual(len(self.events("merge")), 1)


class MasterRed(AutomergeCase):
    """An open red-master tracker holds the lane for every PR but its fix."""

    def test_moot_revert_cannot_merge_even_if_close_failed(self):
        revert = eligible_pr(10, HEAD_A, branch="fleet/revert-12-900-abcdef123456",
                             title='Revert "change"', closes=[900])
        self.set_state({"10": revert})
        self.assert_refused("revert incident #900 is no longer open")
        self.set_state({"10": revert}, master_red=[900])
        self.run_tool("--auto", "--repo", SLUG)
        self.assertEqual([e["pr"] for e in self.events("merge")], [10])

    def test_open_tracker_holds_an_unrelated_pr(self):
        self.set_state({"10": eligible_pr(10, HEAD_A)}, master_red=[905, 900])
        self.assert_refused("master is red (#900, #905): only a PR that closes it merges")

    def test_the_fix_merges_through_the_hold(self):
        self.set_state({"10": eligible_pr(10, HEAD_A),
                        "11": eligible_pr(11, HEAD_B, closes=[905])}, master_red=[900, 905])
        result = self.run_tool("--auto", "--repo", SLUG)
        self.assertIn("PR #10: refused: master is red", result.stderr)
        self.assertEqual([e["pr"] for e in self.events("merge")], [11])

    def test_unreadable_tracker_list_refuses(self):
        self.set_state({"10": eligible_pr(10, HEAD_A)}, trackers_fail=True)
        result = self.run_tool("--auto", "--repo", SLUG)
        self.assertIn("PR #10: refused: unreadable", result.stderr)
        self.assert_no_writes()

    def test_the_list_is_read_once_and_only_for_a_pr_that_reaches_it(self):
        self.set_state({"10": eligible_pr(10, HEAD_A, draft=True),
                        "11": eligible_pr(11, HEAD_B, draft=True)})
        self.run_tool("--auto", "--repo", SLUG)
        self.assertEqual(self.gh_calls(TRACKER_READ), [])
        self.gh_log.write_text("")
        self.set_state({"10": eligible_pr(10, HEAD_A), "11": eligible_pr(11, HEAD_B)},
                       master_red=[900])
        self.run_tool("--auto", "--repo", SLUG)
        self.assertEqual(len(self.gh_calls(TRACKER_READ)), 1)


class StackMember(AutomergeCase):
    """GitHub refuses the synchronous merge of a stack member; the lane merges
    it through the asynchronous endpoint and never loses track of the request."""

    WAIT_NONE = {"FLEET_AUTOMERGE_ASYNC_WAIT_SECS": "0"}

    def stack(self, **over):
        self.set_state({"10": eligible_pr(10, HEAD_A, stack=True, **over)})

    def later(self, seconds):
        return {"FLEET_AUTOMERGE_NOW": f"2026-10-20T12:{seconds // 60:02d}:{seconds % 60:02d}Z"}

    def test_stub_refuses_a_stack_member_like_github(self):
        self.stack()
        proc = subprocess.run(
            [sys.executable, str(self.bin / "gh"), "pr", "merge", "10", "--repo", SLUG, "--squash",
             "--delete-branch", "--match-head-commit", HEAD_A], capture_output=True, text=True,
            timeout=60, env=self.env, check=False)
        self.assertEqual(proc.returncode, 1)
        self.assertIn(STACK_REFUSAL, proc.stderr)

    def test_merges_through_the_asynchronous_endpoint(self):
        self.stack()
        result = self.run_tool("--auto", "--repo", SLUG, env_extra=self.WAIT_NONE)
        self.assertIn("merged=1", result.stderr)
        self.assertEqual(len(self.gh_calls("pr merge")), 1)
        self.assertEqual(len(self.gh_calls(ASYNC_PUT)), 1)
        rec = self.state()["pulls"]["10"]
        self.assertEqual(rec["async_requests"], [{
            "sha": HEAD_A, "merge_method": "squash", "merge_action": "direct_merge",
            "commit_title": "test(macos): re-bless 10 (#10)",
            "commit_message": "## Summary\n- bless 10\n"}])
        self.assertEqual([e["event"] for e in self.events()], ["merge", "audit-complete"])
        self.assertEqual(self.events("merge")[0]["merge_sha"], "m" * 39 + "0")
        self.assertNotIn("branch", self.events("merge")[0])
        self.assertEqual(self.gh_calls("api -X DELETE"), [])
        self.assertIn("fleet:auto-merged", rec["labels"])

    def test_a_refused_request_is_a_merge_failure(self):
        self.stack(**{"async": "refuse"})
        result = self.run_in_process("--auto", "--repo", SLUG, env_extra=self.WAIT_NONE)
        self.assertIn("merge refused by GitHub", result.stderr)
        self.assertIn("HTTP 400", self.events("merge-failed")[0]["error"])
        self.assertEqual(self.events("merge"), [])

    def test_a_failed_request_is_a_merge_failure(self):
        self.stack(**{"async": "failed"})
        self.run_in_process("--auto", "--repo", SLUG, env_extra=self.WAIT_NONE)
        self.assertEqual([e["event"] for e in self.events()], ["merge-failed"])
        self.assertEqual(self.events("merge-failed")[0]["error"], "merge conflict")

    def test_a_transport_failure_on_the_put_is_retried_and_never_held(self):
        self.stack(async_fail=ASYNC_PUT_TIMEOUT)
        attempts = 0
        for _ in range(4):
            result = self.run_in_process("--auto", "--repo", SLUG, env_extra=self.WAIT_NONE)
            self.assertEqual(result.returncode, 0, result.stderr)
            attempts += len(self.gh_calls(ASYNC_PUT))
            self.gh_log.write_text("")
        latch = self.state_dir / "automerge-latch" / "jakildev_IrredenEngine.10.json"
        alert = self.home / ".fleet" / "alerts" / "fleet-automerge-refused-jakildev_IrredenEngine"
        self.assertEqual(attempts, 4)
        self.assertEqual(len(self.events("merge-failed")), 4)
        self.assertFalse(latch.exists())
        self.assertFalse(alert.exists())

    def test_an_in_flight_request_for_another_head_is_not_this_merge(self):
        for completes in (False, True):
            with self.subTest(completes=completes):
                self.ledger.unlink(missing_ok=True)
                self.stack(inflight={"head": HEAD_B, "completes": completes})
                result = self.run_in_process("--auto", "--repo", SLUG, env_extra=self.WAIT_NONE)
                self.assertIn("merged=0", result.stderr)
                self.assertEqual([e["event"] for e in self.events()], ["merge-failed"])
                failed = self.events("merge-failed")[0]
                self.assertEqual(failed["head"], HEAD_A)
                self.assertIn("for head bbbbbbbbb is already in flight", failed["error"])
                self.assertNotIn("fleet:auto-merged", self.state()["pulls"]["10"]["labels"])

    def test_an_in_flight_request_naming_no_head_is_not_this_merge(self):
        self.stack(inflight={"completes": False})
        self.run_in_process("--auto", "--repo", SLUG, env_extra=self.WAIT_NONE)
        self.assertEqual([e["event"] for e in self.events()], ["merge-failed"])
        self.assertIn("(unnamed) is already in flight", self.events("merge-failed")[0]["error"])

    def test_an_in_flight_request_for_the_classified_head_is_waited_on(self):
        self.stack(inflight={"head": HEAD_A, "completes": True})
        result = self.run_in_process("--auto", "--repo", SLUG, env_extra=self.WAIT_NONE)
        self.assertIn("merged=1", result.stderr)
        self.assertEqual([e["event"] for e in self.events()], ["merge", "audit-complete"])
        self.assertEqual(self.events("merge")[0]["head"], HEAD_A)

    def test_an_in_flight_request_with_other_options_is_not_this_merge(self):
        for option, value in (("merge_method", "merge"), ("merge_method", "rebase"),
                              ("merge_action", "merge_queue"), ("merge_action", "default"),
                              ("bypass_rules", True)):
            for completes in (False, True):
                with self.subTest(option=option, value=value, completes=completes):
                    self.ledger.unlink(missing_ok=True)
                    (self.state_dir / "automerge-latch" /
                     "jakildev_IrredenEngine.10.json").unlink(missing_ok=True)
                    self.stack(inflight={"head": HEAD_A, "completes": completes, option: value})
                    result = self.run_in_process("--auto", "--repo", SLUG, env_extra=self.WAIT_NONE)
                    self.assertIn("merged=0", result.stderr)
                    self.assertEqual([e["event"] for e in self.events()], ["merge-failed"])
                    self.assertIn(f"with {option} {value!r} is already in flight",
                                  self.events("merge-failed")[0]["error"])
                    self.assertNotIn("fleet:auto-merged", self.state()["pulls"]["10"]["labels"])

    def test_an_already_enqueued_pr_is_not_this_merge(self):
        self.stack(**{"async": "already_enqueued"})
        result = self.run_in_process("--auto", "--repo", SLUG, env_extra=self.WAIT_NONE)
        self.assertIn("merged=0", result.stderr)
        self.assertEqual([e["event"] for e in self.events()], ["merge-failed"])
        self.assertIn("added to a merge queue", self.events("merge-failed")[0]["error"])

    def test_a_request_enqueued_while_polling_is_not_this_merge(self):
        for queue_merges in (False, True):
            with self.subTest(queue_merges=queue_merges):
                self.ledger.unlink(missing_ok=True)
                self.stack(**{"async": "enqueued", "queue_merges": queue_merges})
                result = self.run_in_process("--auto", "--repo", SLUG, env_extra=self.WAIT_NONE)
                self.assertIn("merged=0", result.stderr)
                self.assertEqual([e["event"] for e in self.events()], ["merge-failed"])
                self.assertIn("added to a merge queue", self.events("merge-failed")[0]["error"])
                self.assertNotIn("fleet:auto-merged", self.state()["pulls"]["10"]["labels"])

    def test_a_merge_at_another_head_while_polling_is_not_this_merge(self):
        self.stack(**{"async": "merged_elsewhere"})
        result = self.run_in_process("--auto", "--repo", SLUG, env_extra=self.WAIT_NONE)
        self.assertIn("merged=0", result.stderr)
        self.assertEqual([e["event"] for e in self.events()], ["merge-failed"])
        self.assertIn("MERGED at another head", self.events("merge-failed")[0]["error"])

    def test_a_pr_already_merged_at_the_request_is_not_this_merge(self):
        self.stack(**{"async": "already_merged"})
        result = self.run_in_process("--auto", "--repo", SLUG, env_extra=self.WAIT_NONE)
        self.assertIn("merged=0", result.stderr)
        self.assertEqual([e["event"] for e in self.events()], ["merge-failed"])
        self.assertIn("already merged when it was requested",
                      self.events("merge-failed")[0]["error"])
        self.assertNotIn("fleet:auto-merged", self.state()["pulls"]["10"]["labels"])

    def test_a_merge_by_somebody_else_while_polling_is_not_this_merge(self):
        for mode, event in (("failed", "merge-failed"), ("pending", "merge-pending"),
                            ("expired", "merge-pending")):
            with self.subTest(mode=mode):
                self.ledger.unlink(missing_ok=True)
                self.stack(**{"async": mode, "merged_by_other": True})
                result = self.run_in_process("--auto", "--repo", SLUG, env_extra=self.WAIT_NONE)
                self.assertEqual(self.state()["pulls"]["10"]["state"], "MERGED")
                self.assertIn("merged=0", result.stderr)
                self.assertEqual([e["event"] for e in self.events()], [event])
                self.assertNotIn("fleet:auto-merged", self.state()["pulls"]["10"]["labels"])

    def settle_merged(self, mode, now):
        """The run at `now`, of a request left in flight at 12:00 whose PR has
        since merged at the requested head and whose result reads `mode`."""
        self.ledger.unlink(missing_ok=True)
        self.stack(**{"async": "pending"})
        self.run_in_process("--auto", "--repo", SLUG, env_extra=self.WAIT_NONE)
        state = self.state()
        state["pulls"]["10"].update(state="MERGED", merge_sha="e" * 40, **{"async": mode})
        self.state_file.write_text(json.dumps(state), encoding="utf-8")
        return self.run_in_process("--auto", "--repo", SLUG,
                                   env_extra={**self.WAIT_NONE, "FLEET_AUTOMERGE_NOW": now})

    def test_a_failed_request_whose_pr_somebody_else_merged_is_a_merge_failure(self):
        self.settle_merged("failed", "2026-10-20T12:01:00Z")
        self.assertEqual([e["event"] for e in self.events()], ["merge-pending", "merge-failed"])
        self.assertEqual(self.events("merge-failed")[0]["error"], "merge conflict")
        self.assertEqual(self.gh_calls("pr edit"), [])
        self.assertEqual(self.gh_calls("pr comment"), [])

    def test_a_merged_pr_waits_for_its_request_to_claim_the_merge(self):
        for mode in ("pending", "expired"):
            with self.subTest(mode=mode):
                self.settle_merged(mode, "2026-10-21T11:59:59Z")
                self.assertEqual([e["event"] for e in self.events()], ["merge-pending"])
                self.settle_merged(mode, "2026-10-21T12:00:00Z")
                self.assertEqual([e["event"] for e in self.events()],
                                 ["merge-pending", "merge-failed"])
                self.assertIn("never reported the merge as its own",
                              self.events("merge-failed")[0]["error"])
                self.assertEqual(self.gh_calls("pr edit"), [])
        self.settle_merged("merged", "2026-10-21T11:59:59Z")
        self.assertEqual([e["event"] for e in self.events()],
                         ["merge-pending", "merge", "audit-complete"])

    def test_a_request_in_flight_is_settled_by_a_later_run(self):
        self.set_state({"10": eligible_pr(10, HEAD_A, stack=True, **{"async": "pending"}),
                        "11": eligible_pr(11, HEAD_B)})
        first = self.run_in_process("--auto", "--repo", SLUG, env_extra=self.WAIT_NONE)
        self.assertIn("asynchronous merge still in flight", first.stderr)
        self.assertIn("merged=0", first.stderr)
        pending = self.events("merge-pending")
        self.assertEqual([(e["pr"], e["head"], e["uuid"], e["class"]) for e in pending],
                         [(10, HEAD_A, "uuid-10", "rebless")])
        self.assertEqual(self.state()["pulls"]["11"]["state"], "OPEN")

        dry = self.run_in_process("--dry-run", "--repo", SLUG, env_extra=self.later(60))
        self.assertIn("asynchronous merge in flight since 2026-10-20T12:00:00Z", dry.stdout)

        self.gh_log.write_text("")
        second = self.run_in_process("--auto", "--repo", SLUG,
                                     env_extra={**self.WAIT_NONE, **self.later(60)})
        self.assertIn("PR #10: refused: asynchronous merge in flight", second.stderr)
        self.assertEqual(self.gh_calls(ASYNC_PUT), [])
        self.assertEqual(self.gh_calls("pr merge"), [])

        state = self.state()
        state["pulls"]["10"].update(state="MERGED", merge_sha="f" * 40, **{"async": "merged"})
        self.state_file.write_text(json.dumps(state), encoding="utf-8")
        self.gh_log.write_text("")
        third = self.run_in_process("--auto", "--repo", SLUG,
                                    env_extra={**self.WAIT_NONE, **self.later(120)})
        self.assertIn("PR #10: merged (auto:rebless)", third.stderr)
        self.assertEqual(self.gh_calls(ASYNC_PUT), [])
        self.assertEqual([m.split()[2] for m in self.gh_calls("pr merge")], ["11"])
        merges = {e["pr"]: e for e in self.events("merge")}
        self.assertEqual(merges[10]["merge_sha"], "f" * 40)
        self.assertEqual(merges[10]["provenance"]["review_author"], "jakildev")
        self.assertIn("fleet:auto-merged", self.state()["pulls"]["10"]["labels"])

        self.gh_log.write_text("")
        fourth = self.run_in_process("--auto", "--repo", SLUG,
                                     env_extra={**self.WAIT_NONE, **self.later(180)})
        self.assertNotIn("PR #10", fourth.stderr)
        self.assertEqual(len(self.events("merge")), 2)

    def test_a_request_github_dropped_is_retried_after_the_bound(self):
        self.stack(**{"async": "pending"})
        self.run_in_process("--auto", "--repo", SLUG, env_extra=self.WAIT_NONE)
        self.gh_log.write_text("")
        early = self.run_in_process("--auto", "--repo", SLUG,
                                    env_extra={**self.WAIT_NONE, **self.later(1799)})
        self.assertEqual(self.gh_calls(ASYNC_PUT), [])
        self.assertEqual(self.events("merge-failed"), [])
        self.assertIn("asynchronous merge in flight", early.stderr)
        late = self.run_in_process("--auto", "--repo", SLUG, env_extra={
            **self.WAIT_NONE, "FLEET_AUTOMERGE_NOW": "2026-10-20T12:30:00Z"})
        self.assertIn("asynchronous merge unsettled after 1800s", late.stderr)
        self.assertEqual(len(self.gh_calls(ASYNC_PUT)), 1)
        self.assertEqual([e["event"] for e in self.events()],
                         ["merge-pending", "merge-failed", "merge-pending"])

    def test_a_pr_merged_at_another_head_is_not_the_lanes_merge(self):
        self.stack(**{"async": "pending"})
        self.run_in_process("--auto", "--repo", SLUG, env_extra=self.WAIT_NONE)
        state = self.state()
        state["pulls"]["10"].update(state="MERGED", head=HEAD_B, merge_sha="f" * 40)
        self.state_file.write_text(json.dumps(state), encoding="utf-8")
        result = self.run_in_process("--auto", "--repo", SLUG, env_extra=self.WAIT_NONE)
        self.assertIn("the PR is MERGED at another head", result.stderr)
        self.assertEqual(self.events("merge"), [])
        self.assertEqual(self.gh_calls("pr edit"), [])

    def test_a_request_enqueued_by_a_later_run_is_not_the_lanes_merge(self):
        for queue_merged in (False, True):
            with self.subTest(queue_merged=queue_merged):
                self.ledger.unlink(missing_ok=True)
                self.stack(**{"async": "pending"})
                self.run_in_process("--auto", "--repo", SLUG, env_extra=self.WAIT_NONE)
                state = self.state()
                state["pulls"]["10"]["async"] = "enqueued"
                if queue_merged:
                    state["pulls"]["10"].update(state="MERGED", merge_sha="q" * 40)
                self.state_file.write_text(json.dumps(state), encoding="utf-8")
                result = self.run_in_process("--auto", "--repo", SLUG, env_extra=self.WAIT_NONE)
                self.assertIn("added to a merge queue", result.stderr)
                # A PR still open is assessed afresh, and that run's request
                # reads enqueued too; a merged one is no longer a candidate.
                failures = 1 if queue_merged else 2
                self.assertEqual([e["event"] for e in self.events()],
                                 ["merge-pending"] + ["merge-failed"] * failures)
                for failed in self.events("merge-failed"):
                    self.assertIn("added to a merge queue", failed["error"])
                self.assertEqual(self.events("merge"), [])
                self.assertNotIn("fleet:auto-merged", self.state()["pulls"]["10"]["labels"])

    def test_a_pr_closed_while_in_flight_is_a_merge_failure(self):
        self.stack(**{"async": "pending"})
        self.run_in_process("--auto", "--repo", SLUG, env_extra=self.WAIT_NONE)
        state = self.state()
        state["pulls"]["10"].update(state="CLOSED")
        self.state_file.write_text(json.dumps(state), encoding="utf-8")
        result = self.run_in_process("--auto", "--repo", SLUG, env_extra=self.WAIT_NONE)
        self.assertIn("asynchronous merge: the PR is CLOSED", result.stderr)
        self.assertNotIn("another head", result.stderr)
        self.assertEqual([e["event"] for e in self.events()], ["merge-pending", "merge-failed"])
        self.assertEqual(self.gh_calls("pr edit"), [])


PERMISSION = "GraphQL: Resource not accessible by integration (mergePullRequest)"
NOT_MERGEABLE = "GraphQL: Pull request is not mergeable (mergePullRequest)"
RATE_LIMIT = "HTTP 403: API rate limit exceeded for installation (https://api.github.com/graphql)"


class RefusalRecord(AutomergeCase):
    """GitHub refusals are counted per head and held after a bounded retry."""

    def setUp(self):
        super().setUp()
        self.alerts = self.home / ".fleet" / "alerts"
        self.alert = self.alerts / "fleet-automerge-refused-jakildev_IrredenEngine"
        self.latch = self.state_dir / "automerge-latch" / "jakildev_IrredenEngine.10.json"

    def refuse(self, head=HEAD_A, error=PERMISSION, **extra):
        self.set_state({"10": eligible_pr(10, head, merge_fail=error)}, **extra)
        return self.run_in_process("--auto", "--repo", SLUG)

    def rerun(self):
        self.gh_log.write_text("")
        return self.run_in_process("--auto", "--repo", SLUG)

    def test_permission_refusal_latches_and_the_next_run_makes_no_merge_call(self):
        first = self.refuse()
        self.assertEqual(first.returncode, 0, first.stderr)
        self.assertEqual(len(self.gh_calls("pr merge")), 1)
        self.assertEqual(json.loads(self.latch.read_text())["head"], HEAD_A)
        head_line = self.alert.read_text().splitlines()[0]
        self.assertEqual(head_line.split()[:2], [f"repo={SLUG}", "reason=merge-refusal"])
        self.assertIn("since=", head_line)
        self.assertIn("count=1", head_line)
        self.assertIn(f"PR #10 head={HEAD_A} refusals=1 error=", self.alert.read_text())
        self.assertIn("Resource not accessible by", self.alert.read_text())
        self.assertEqual(len(self.events("merge-failed")), 1)

        second = self.rerun()
        self.assertEqual(second.returncode, 0, second.stderr)
        self.assertEqual(self.gh_calls("pr merge"), [])
        self.assertEqual(len(self.events("merge-failed")), 1)
        self.assertNotIn("PR #10", second.stderr)
        self.assertIn("merged=0", second.stderr)
        self.assertTrue(self.alert.exists())

    def test_other_eligible_prs_are_still_attempted_in_the_run_that_latches(self):
        self.set_state({"10": eligible_pr(10, HEAD_A, merge_fail=PERMISSION),
                        "11": eligible_pr(11, HEAD_B)})
        result = self.run_in_process("--auto", "--repo", SLUG)
        merges = self.gh_calls("pr merge")
        self.assertEqual([m.split()[2] for m in merges], ["10", "11"], result.stderr)
        self.assertEqual(self.state()["pulls"]["11"]["state"], "MERGED")

    def test_another_merge_releases_only_the_permission_hold_and_keeps_the_count(self):
        self.refuse()
        self.assertTrue(self.alert.exists())
        pulls = self.state()["pulls"]
        pulls["11"] = eligible_pr(11, HEAD_B)
        self.set_state(pulls)
        result = self.rerun()
        self.assertEqual(self.state()["pulls"]["11"]["state"], "MERGED", result.stderr)
        record = json.loads(self.latch.read_text())
        self.assertEqual(record["count"], 1)
        self.assertFalse(record["permission_hold"])
        self.assertFalse(self.alert.exists())
        self.assertIn("permission hold released after another merge", result.stderr)

        self.gh_log.write_text("")
        self.set_state({"10": eligible_pr(10, HEAD_A)})
        merged = self.run_in_process("--auto", "--repo", SLUG)
        self.assertEqual(self.state()["pulls"]["10"]["state"], "MERGED", merged.stderr)
        self.assertFalse(self.latch.exists())
        self.assertFalse(self.alert.exists())

    def test_a_new_head_is_attempted_again(self):
        self.refuse()
        result = self.refuse(head=HEAD_B, error=PERMISSION)
        self.assertEqual(len(self.gh_calls("pr merge")), 2, result.stderr)
        self.assertIn("the head changed", result.stderr)
        self.assertEqual(json.loads(self.latch.read_text())["head"], HEAD_B)

    def test_incident_refusal_is_attempted_three_times_then_stays_quiet(self):
        incident = ("GraphQL: Unable to determine if workflow can be created or updated "
                    "due to timeout; workflows scope may be required. (mergePullRequest)")
        attempts = 0
        for run in range(5):
            result = self.refuse(error=incident) if run == 0 else self.rerun()
            attempts += len(self.gh_calls("pr merge"))
            if run >= 3:
                self.assertNotIn("PR #10", result.stderr)
        self.assertEqual(attempts, 3)
        self.assertEqual(len(self.events("merge-failed")), 3)
        self.assertEqual(json.loads(self.latch.read_text())["count"], 3)
        self.assertIn("PR #10", self.alert.read_text())
        self.assertIn("workflows scope may be required", self.alert.read_text())

    def test_transient_failures_are_attempted_every_run_and_never_held(self):
        for error in (RATE_LIMIT, "HTTP 502: upstream unavailable",
                      'Post "https://api.github.com/graphql": EOF'):
            with self.subTest(error=error):
                self.latch.unlink(missing_ok=True)
                self.alert.unlink(missing_ok=True)
                self.gh_log.write_text("")
                attempts = 0
                for run in range(4):
                    result = self.refuse(error=error) if run == 0 else self.rerun()
                    attempts += len(self.gh_calls("pr merge"))
                    self.assertEqual(result.returncode, 0, result.stderr)
                self.assertEqual(attempts, 4)
                self.assertFalse(self.latch.exists())
                self.assertFalse(self.alert.exists())

    def test_dry_run_lists_the_hold_and_writes_nothing(self):
        for _ in range(3):
            self.refuse(error=NOT_MERGEABLE)
        before = (self.latch.read_text(), self.alert.read_text(), self.ledger.read_text())
        self.gh_log.write_text("")
        dry = self.run_in_process("--dry-run", "--repo", SLUG)
        self.assertIn("PR #10  human", dry.stdout)
        self.assertIn("merge refusal held after 3 attempt(s) since 2026-10-20T12:00:00Z",
                      dry.stdout)
        self.assertIn("0 would merge", dry.stdout)
        self.assert_no_writes()
        self.assertEqual(before, (self.latch.read_text(), self.alert.read_text(),
                                  self.ledger.read_text()))

    def test_deleting_the_record_rearms_and_a_closed_pr_is_pruned(self):
        self.refuse()
        self.latch.unlink()
        again = self.rerun()
        self.assertEqual(len(self.gh_calls("pr merge")), 1, again.stderr)
        self.assertTrue(self.latch.exists())

        pulls = self.state()["pulls"]
        pulls["10"]["state"] = "CLOSED"
        self.set_state(pulls)
        pruned = self.rerun()
        self.assertFalse(self.latch.exists())
        self.assertFalse(self.alert.exists())
        self.assertIn("no longer an open approved PR", pruned.stderr)
        self.assertEqual(self.gh_calls("pr merge"), [])

    def test_counting_record_is_still_mergeable_in_dry_run(self):
        self.refuse(error=NOT_MERGEABLE)
        dry = self.run_in_process("--dry-run", "--repo", SLUG)
        self.assertIn("PR #10  auto:rebless", dry.stdout)
        self.assertIn("1 would merge", dry.stdout)

    def test_three_permission_refusals_survive_other_merges(self):
        pulls = {"10": eligible_pr(10, HEAD_A, merge_fail=PERMISSION)}
        attempts = 0
        for number in range(11, 16):
            pulls[str(number)] = eligible_pr(number, HEAD_B[:-2] + f"{number:02d}")
            self.set_state(pulls)
            result = self.run_in_process("--auto", "--repo", SLUG)
            attempts += len([call for call in self.gh_calls("pr merge")
                             if call.split()[2] == "10"])
            pulls = self.state()["pulls"]
            self.gh_log.write_text("")
            self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(attempts, 3)
        self.assertEqual(json.loads(self.latch.read_text())["count"], 3)
        self.assertTrue(self.alert.exists())


WORKFLOW_FILE = ".github/workflows/fixture.yml"
WORKFLOW_REFUSAL = ("GraphQL: refusing to allow a GitHub App to create or update workflow "
                    f"`{WORKFLOW_FILE}` without `workflows` permission (mergePullRequest)")
POLICY_REFUSAL = (f"X Pull request {SLUG}#10 is not mergeable: the base branch policy prohibits "
                  "the merge.\nTo have the pull request merged after all the requirements have "
                  "been met, add the `--auto` flag.")
HOLD_REASON = "edits a workflow file; the fleet's app may not merge it"
MERGED_11 = "m" * 39 + "1"  # the squash commit the stub gives PR 11


def workflow_pr(number, head, **over):
    """An approved PR that edits a workflow file; `refusals` is what GitHub
    answers a merge of this head, in order."""
    refusals = over.pop("refusals", None)
    if refusals:
        over["merge_errors"] = {head: list(refusals)}
    return eligible_pr(number, head, files=[WORKFLOW_FILE], **over)


class WorkflowHoldCase(AutomergeCase):
    def setUp(self):
        super().setUp()
        self.write_conf("FLEET_AUTOMERGE_CLASSES=all\n")
        self.alert = self.home / ".fleet" / "alerts" / f"fleet-automerge-refused-{KEY}"
        self.latch = self.state_dir / "automerge-latch" / f"{KEY}.10.json"
        self.answer = self.state_dir / "workflow-update" / f"{KEY}.10.json"

    def auto(self):
        self.gh_log.write_text("")
        result = self.run_in_process("--auto", "--repo", SLUG)
        self.assertEqual(result.returncode, 0, result.stderr)
        return result

    def attempts(self, number=10):
        return [c for c in self.gh_calls("pr merge") if c.split()[2] == str(number)]

    def record(self):
        return json.loads(self.latch.read_text(encoding="utf-8"))

    def refuse(self, *refusals, **over):
        refusals = refusals or (WORKFLOW_REFUSAL, POLICY_REFUSAL)
        self.set_state({"10": workflow_pr(10, HEAD_A, refusals=refusals, **over)})
        return self.auto()

    def write_legacy_incident(self, head=HEAD_A):
        """The ledger and record a lane without the classification left behind:
        three counted refusals, the record keeping only the last text."""
        stamps = ("2026-10-20T06:37:11Z", "2026-10-20T06:38:42Z", "2026-10-20T06:41:29Z")
        errors = (WORKFLOW_REFUSAL, POLICY_REFUSAL, POLICY_REFUSAL)
        self.ledger.write_text("".join(json.dumps(
            {"event": "merge-failed", "repo": SLUG, "pr": 10, "head": head, "ts": ts,
             "error": error}) + "\n" for ts, error in zip(stamps, errors)), encoding="utf-8")
        self.latch.parent.mkdir(parents=True, exist_ok=True)
        self.latch.write_text(json.dumps(
            {"repo": SLUG, "pr": 10, "head": head, "error": POLICY_REFUSAL.replace("\n", " "),
             "count": 3, "permission_hold": False, "since": stamps[0]}), encoding="utf-8")

    def write_answer(self, reason="fixture"):
        self.answer.parent.mkdir(parents=True, exist_ok=True)
        rec = self.record()
        self.answer.write_text(json.dumps(
            {"head": rec["head"], "since": rec["since"], "attempts": 0, "answer": "owner",
             "reason": reason}), encoding="utf-8")

    def merge_eleven(self, merged_blob, head_blob, changed=True):
        """Merge PR 11, whose squash commit holds `merged_blob` for the
        workflow file and whose head holds `head_blob`."""
        state = self.state()
        state["pulls"]["11"] = workflow_pr(11, HEAD_B)
        state["commits"] = {MERGED_11: [[WORKFLOW_FILE, merged_blob, "modified"]] if changed
                            else [["docs/x.md", merged_blob, "modified"]]}
        state["workflow_trees"] = {HEAD_B: {WORKFLOW_FILE: head_blob}}
        self.state_file.write_text(json.dumps(state), encoding="utf-8")
        result = self.auto()
        self.assertEqual(self.state()["pulls"]["11"]["state"], "MERGED", result.stderr)
        return result


class WorkflowHold(WorkflowHoldCase):
    """A refusal for want of the `workflows` permission is its own hold."""

    def test_the_first_refusal_holds_and_no_second_attempt_is_made(self):
        first = self.refuse()
        self.assertEqual(len(self.attempts()), 1)
        self.assertIn(f"PR #10: {HOLD_REASON}; holding head", first.stderr)
        self.assertNotIn("is removed", first.stderr)
        self.assertEqual((self.record()["workflow_hold"], self.record()["count"]), (True, 0))
        for _ in range(3):
            self.assertNotIn("refused by GitHub", self.auto().stderr)
            self.assertEqual(self.attempts(), [])
        self.assertEqual(len(self.events("merge-failed")), 1)

    def test_ordinary_refusals_before_it_neither_delay_the_hold_nor_are_lost(self):
        self.refuse(NOT_MERGEABLE, WORKFLOW_REFUSAL)
        self.auto()
        self.assertEqual(len(self.attempts()), 1)
        self.auto()
        self.assertEqual(self.attempts(), [])
        self.assertEqual((self.record()["workflow_hold"], self.record()["count"]), (True, 1))

    def test_the_incident_replay_never_reaches_three_refusals(self):
        out = self.refuse(WORKFLOW_REFUSAL, POLICY_REFUSAL, POLICY_REFUSAL).stderr
        out += self.auto().stderr + self.auto().stderr
        self.assertNotIn("3 refusals; holding head", out)
        self.assertEqual(len(self.events("merge-failed")), 1)

    def test_an_incident_already_counted_to_three_is_read_as_a_workflow_hold(self):
        self.set_state({"10": workflow_pr(10, HEAD_A)})
        self.write_legacy_incident()
        self.auto()
        self.assertEqual(self.attempts(), [])
        self.assertEqual((self.record()["workflow_hold"], self.record()["count"]), (True, 0))
        self.assertFalse(self.alert.exists(), "a pending update is not the owner's")

    def test_the_policy_text_alone_stays_an_ordinary_refusal(self):
        out = self.refuse(POLICY_REFUSAL).stderr + self.auto().stderr + self.auto().stderr
        self.assertIn("3 refusals; holding head", out)
        self.assertIn("base branch policy", self.alert.read_text())
        self.assertNotIn("workflow_hold", self.record())

    def test_a_stack_member_is_held_the_same_way(self):
        self.refuse(stack=True, async_fail=f"gh: {WORKFLOW_REFUSAL} (HTTP 403)")
        self.assertTrue(self.record()["workflow_hold"])
        self.auto()
        self.assertEqual(self.gh_calls(ASYNC_PUT), [])

    def test_the_owner_outcome_is_recorded_once_and_reaches_the_alert(self):
        self.refuse()
        self.assertFalse(self.alert.exists())
        self.write_answer("another pull request is stacked on its branch")
        out = self.auto().stderr + self.auto().stderr
        self.assertEqual(len(self.events("workflow-hold")), 1)
        self.assertEqual(self.events("workflow-hold")[0]["outcome"], "owner")
        alert = self.alert.read_text()
        self.assertEqual(alert.count("PR #10"), 1)
        self.assertIn(HOLD_REASON, alert)
        for text in ("refusing to allow", "base branch policy", "is removed"):
            self.assertNotIn(text, alert + out)

    def test_an_answer_for_another_hold_is_ignored(self):
        self.refuse()
        self.write_answer()
        self.answer.write_text(self.answer.read_text().replace(HEAD_A, HEAD_B))
        self.auto()
        self.assertEqual(self.events("workflow-hold"), [])

    def test_the_dry_run_names_the_hold_and_whose_move_it_is(self):
        self.refuse()
        dry = self.run_in_process("--dry-run", "--repo", SLUG).stdout
        self.assertIn(HOLD_REASON, dry)
        self.assertIn("a branch update by fleet-rebase is due", dry)
        self.write_answer()
        self.auto()
        self.assertIn("merge it yourself", self.run_in_process("--dry-run", "--repo", SLUG).stdout)

    def test_a_new_head_drops_the_hold(self):
        self.refuse()
        state = self.state()
        state["pulls"]["10"] = workflow_pr(10, HEAD_B)
        self.state_file.write_text(json.dumps(state), encoding="utf-8")
        result = self.auto()
        self.assertEqual(self.state()["pulls"]["10"]["state"], "MERGED", result.stderr)
        self.assertFalse(self.latch.exists())

    def test_a_merge_or_a_close_by_hand_drops_the_hold(self):
        for ended in ("MERGED", "CLOSED"):
            with self.subTest(ended=ended):
                self.ledger.unlink(missing_ok=True)
                self.refuse()
                self.write_answer()
                self.auto()
                self.assertTrue(self.alert.exists())
                state = self.state()
                state["pulls"]["10"]["state"] = ended
                self.state_file.write_text(json.dumps(state), encoding="utf-8")
                self.auto()
                self.assertFalse(self.latch.exists())
                self.assertFalse(self.alert.exists())

    def test_a_merge_with_new_workflow_content_releases_the_hold(self):
        self.refuse()
        result = self.merge_eleven(merged_blob="1" * 40, head_blob="2" * 40)
        self.assertIn("workflow hold released", result.stderr)
        self.assertEqual(self.events("workflow-hold-released")[0]["files"], [WORKFLOW_FILE])
        self.assertFalse(self.record()["workflow_hold"])

    def test_a_merge_that_proves_nothing_keeps_the_hold(self):
        cases = {"the merged file is the head's": ("1" * 40, "1" * 40, True),
                 "no workflow file changed; the head's copy is old": ("1" * 40, "2" * 40, False)}
        for name, (merged, head, changed) in cases.items():
            with self.subTest(name):
                self.ledger.unlink(missing_ok=True)
                self.refuse()
                self.merge_eleven(merged, head, changed)
                self.assertEqual(self.events("workflow-hold-released"), [])
                self.assertTrue(self.record()["workflow_hold"])
                self.auto()
                self.assertEqual(self.attempts(), [])

    def test_an_unreadable_merge_commit_keeps_the_hold(self):
        self.refuse()
        state = self.state()
        state["pulls"]["11"] = workflow_pr(11, HEAD_B)
        self.state_file.write_text(json.dumps(state), encoding="utf-8")
        result = self.auto()
        self.assertIn("workflow holds kept", result.stderr)
        self.assertEqual(len(self.events("audit-complete")), 1, "the audit still runs")
        self.assertTrue(self.record()["workflow_hold"])

    def test_a_released_incident_gets_exactly_one_new_attempt(self):
        for name, answer in (("the workflow text", WORKFLOW_REFUSAL),
                             ("the policy text", POLICY_REFUSAL)):
            with self.subTest(name):
                self.set_state({"10": workflow_pr(10, HEAD_A, refusals=[answer])})
                self.write_legacy_incident()
                self.answer.unlink(missing_ok=True)
                self.auto()
                self.write_answer()
                self.auto()
                self.assertTrue(self.alert.exists())
                self.merge_eleven(merged_blob="1" * 40, head_blob="2" * 40)
                self.assertFalse(self.alert.exists(), "a released head is no longer the owner's")
                attempts = 0
                for _ in range(4):
                    self.auto()
                    attempts += len(self.attempts())
                self.assertEqual(attempts, 1)
                self.assertTrue(self.record()["workflow_hold"])
                self.assertFalse(self.alert.exists(), "an answer to the released hold is stale")


class PositiveFire(AutomergeCase):
    def test_two_eligible_merge_exactly_one_per_run(self):
        self.set_state({"10": eligible_pr(10, HEAD_A), "11": eligible_pr(11, HEAD_B)})
        result = self.run_tool("--auto", "--repo", SLUG)
        self.assertEqual(result.returncode, 0, result.stderr)
        merges = self.gh_calls("pr merge")
        self.assertEqual(len(merges), 1)
        self.assertIn("pr merge 10 --repo", merges[0])
        self.assertNotIn("--delete-branch", merges[0])
        self.assertIn(f"--match-head-commit {HEAD_A}", merges[0])
        self.assertEqual(len(self.gh_calls("api -X DELETE")), 1)
        self.assertIn("merged=1", result.stderr)
        rec = self.state()["pulls"]["10"]
        self.assertEqual(rec["state"], "MERGED")
        self.assertEqual(rec["merged_subject"], "test(macos): re-bless 10 (#10)")
        self.assertEqual(rec["merged_body"], "## Summary\n- bless 10\n")
        self.assertIn("fleet:auto-merged", rec["labels"])
        self.assertIn("fleet:needs-macos-smoke", rec["labels"])
        self.assertEqual(len(rec["comments"]), 1)
        self.assertTrue(rec["comments"][0].startswith("Auto-merged (class=rebless): approved by "
                                                      "jakildev on aaaaaaaaa"))
        self.assertIn("hold 0s elapsed", rec["comments"][0])
        self.assertEqual(self.gh_calls("fleet-nit-close-for-pr"),
                         [f"fleet-nit-close-for-pr --repo {SLUG}"])
        kinds = [e["event"] for e in self.events()]
        self.assertEqual(kinds, ["merge", "branch-settled", "audit-complete"])
        merge = self.events("merge")[0]
        self.assertEqual((merge["pr"], merge["class"], merge["head"]), (10, "rebless", HEAD_A))
        self.assertEqual(merge["merge_sha"], "m" * 39 + "0")
        self.assertEqual(merge["provenance"]["review_author"], "jakildev")
        self.assertEqual((merge["files"], merge["areas"], merge["flags"]),
                         (2, ["creations/demos", "docs/pr-screenshots"], []))
        self.assertEqual(len(self.gh_calls(TRACKER_READ)), 2)
        self.assertEqual(self.events("audit-complete")[0]["nit_closed"],
                         ["closed #900 (nit of PR)"])
        self.assertEqual(self.state()["pulls"]["11"]["state"], "OPEN")

        self.gh_log.write_text("")
        again = self.run_tool("--auto", "--repo", SLUG)
        self.assertEqual(again.returncode, 0, again.stderr)
        merges = self.gh_calls("pr merge")
        self.assertEqual(len(merges), 1)
        self.assertIn("pr merge 11 --repo", merges[0])
        self.assertEqual([e["pr"] for e in self.events("merge")], [10, 11])

        self.gh_log.write_text("")
        third = self.run_tool("--auto", "--repo", SLUG)
        self.assertIn("candidates=0 merged=0", third.stderr)
        self.assert_no_writes()

    def test_dry_run_partitions_and_writes_nothing(self):
        self.set_state({"10": eligible_pr(10, HEAD_A),
                        "12": eligible_pr(12, HEAD_B, files=["engine/a.cpp"]),
                        "13": eligible_pr(13, HEAD_B, labels=["fleet:approved", "fleet:has-nits"])})
        result = self.run_tool("--dry-run", "--repo", SLUG)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("enabled=rebless", result.stdout)
        self.assertIn("PR #10  auto:rebless", result.stdout)
        self.assertIn("would merge: approved by jakildev", result.stdout)
        self.assertIn("authors=jakildev  smoke-debt=merge", result.stdout)
        self.assertIn("PR #12  human", result.stdout)
        self.assertIn("engine/a.cpp is outside the rebless and docs classes; class all not "
                      "enabled  class=auto:all", result.stdout)
        self.assertIn("PR #13  human", result.stdout)
        self.assertIn("blocked by label fleet:has-nits", result.stdout)
        self.assertIn("class=auto:rebless", result.stdout)
        self.assertIn("3 candidate(s), 1 would merge, 0 writes", result.stdout)
        self.assert_no_writes()
        self.assertFalse(self.ledger.exists())


class RatchetContent(AutomergeCase):
    PATH = "scripts/lint_instruction_size_baseline.json"

    def setUp(self):
        super().setUp()
        self.write_conf("FLEET_AUTOMERGE_CLASSES=ratchet\n")

    def ratchet_pr(self):
        return eligible_pr(10, HEAD_A, files=[self.PATH])

    def test_raise_is_refused(self):
        self.set_state(
            {"10": self.ratchet_pr()},
            contents={
                f"master:{self.PATH}": '{"a": 1}',
                f"{HEAD_A}:{self.PATH}": '{"a": 2}',
            },
        )
        self.assert_refused("raises a")

    def test_added_entry_is_refused(self):
        self.set_state(
            {"10": self.ratchet_pr()},
            contents={
                f"master:{self.PATH}": '{"a": 1}',
                f"{HEAD_A}:{self.PATH}": '{"a": 1, "b": 1}',
            },
        )
        self.assert_refused("adds b")

    def test_unreadable_content_is_refused(self):
        self.set_state(
            {"10": self.ratchet_pr()},
            contents={f"master:{self.PATH}": '{"a": 1}'},
        )
        self.assert_refused("unreadable")

    def test_other_repository_is_refused(self):
        game = REPO_SLUGS["game"]
        self.write_conf(
            'FLEET_AUTOMERGE_CLASSES=ratchet\nFLEET_AUTOMERGE_REPOS="game"\n'
        )
        self.set_state({"10": self.ratchet_pr()})
        state = json.loads(self.state_file.read_text())
        state["repo"] = game
        self.state_file.write_text(json.dumps(state))
        result = self.run_tool("--auto", "--repo", game)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("ratchet class is engine-only", result.stderr)
        self.assert_no_writes()

    def test_engine_namespace_resolves(self):
        result = self.run_tool("--dry-run", "--repo", "engine")
        self.assertIn(f"repo={SLUG}", result.stdout)
        bad = self.run_tool("--dry-run", "--repo", "nope")
        self.assertEqual(bad.returncode, 2)


class MasterReadingHold(AutomergeCase):
    COMMIT = "9" * 40

    def prior_merge(self):
        rows = [
            {
                "ts": NOW,
                "event": "merge",
                "repo": SLUG,
                "pr": 9,
                "merge_sha": self.COMMIT,
                "head": HEAD_B,
            },
            {
                "ts": NOW,
                "event": "audit-complete",
                "repo": SLUG,
                "pr": 9,
                "steps": ["label", "comment", "nit-close"],
            },
        ]
        self.ledger.write_text(
            "".join(json.dumps(row) + "\n" for row in rows),
            encoding="utf-8",
        )

    def fixture(self, verdict, **fields):
        self.reading_fixture.write_text(
            json.dumps({"default": {"verdict": verdict, **fields}}), encoding="utf-8"
        )

    def test_unread_previous_merge_refuses_before_candidate_assessment(self):
        self.prior_merge()
        self.fixture("unread", error="checkout failed")
        result = self.run_tool("--auto", "--repo", SLUG)
        self.assertIn("has an unread master reading", result.stderr)
        self.assertEqual(self.gh_calls(CANDIDATE_READ), [])
        self.assertEqual(self.state().get("merges", 0), 0)

    def test_green_previous_merge_admits_the_next_candidate(self):
        self.prior_merge()
        self.fixture("green", suites=["test_probe.py"])
        result = self.run_tool("--auto", "--repo", SLUG)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("merged=1", result.stderr)

    def test_delivered_red_delegates_to_gate_eight_and_the_fix_can_merge(self):
        self.prior_merge()
        self.fixture("red", failed_suites=["test_probe.py"], suites=["test_probe.py"])
        lane.fleet_master_reading.fixture_reading(
            self.reading_fixture, self.home / ".fleet", SLUG, self.COMMIT
        )
        lane.fleet_master_reading.mark_delivered(
            self.home / ".fleet", SLUG, self.COMMIT, 900
        )
        state = self.state()
        state["master_red"] = [900]
        state["pulls"]["10"]["closes"] = [900]
        self.state_file.write_text(json.dumps(state), encoding="utf-8")
        result = self.run_tool("--auto", "--repo", SLUG)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("merged=1", result.stderr)

    def test_undelivered_red_creates_incident_and_gate_eight_refuses(self):
        self.prior_merge()
        self.fixture("red", failed_suites=["test_probe.py"], suites=["test_probe.py"])
        created = []

        def trackers(_workflow):
            return []

        def create(_workflow, _reading, _git_root, _writer):
            created.append(900)
            state = self.state()
            state["master_red"] = [900]
            self.state_file.write_text(json.dumps(state), encoding="utf-8")
            return 900

        with mock.patch.object(lane.fleet_master_ci, "_trackers", trackers), \
                mock.patch.object(lane.fleet_master_ci, "_create_host_tracker", create):
            result = self.run_in_process("--auto", "--repo", SLUG)
        record = lane.fleet_master_reading.read_commit_record(
            self.home / ".fleet", SLUG, self.COMMIT
        )
        self.assertEqual(created, [900])
        self.assertEqual(record["delivered_issue"], 900)
        self.assertIn("master is red (#900)", result.stderr)
        self.assertEqual(self.state().get("merges", 0), 0)

    def test_open_incident_lets_its_fix_merge_even_when_the_reading_is_unread(self):
        self.prior_merge()
        self.fixture("unread", error="runner unavailable")
        state = self.state()
        state["master_red"] = [900]
        state["pulls"]["10"]["closes"] = [900]
        self.state_file.write_text(json.dumps(state), encoding="utf-8")
        result = self.run_tool("--auto", "--repo", SLUG)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("merged=1", result.stderr)

    def test_dry_run_reports_the_hold_without_writing(self):
        self.prior_merge()
        self.fixture("unread", error="deadline")
        lane.fleet_master_reading.fixture_reading(
            self.reading_fixture, self.home / ".fleet", SLUG, self.COMMIT
        )
        before = self.state_file.read_bytes()
        result = self.run_tool("--dry-run", "--repo", SLUG)
        self.assertIn("master-reading hold", result.stdout)
        self.assertIn("0 writes", result.stdout)
        self.assertEqual(self.state_file.read_bytes(), before)

    def test_three_unread_ticks_escalate_once_and_the_fourth_is_quiet(self):
        self.prior_merge()
        self.fixture("unread", error="deadline")
        outputs = [self.run_tool("--auto", "--repo", SLUG).stderr for _ in range(4)]
        self.assertIn("has an unread master reading", outputs[0])
        self.assertIn("has an unread master reading", outputs[1])
        self.assertIn("still unread after 3 attempts", outputs[2])
        self.assertEqual(outputs[3], "")
        alert = self.home / ".fleet" / "alerts" / "fleet-automerge-unread-jakildev_IrredenEngine"
        self.assertIn("count=4", alert.read_text())
        self.fixture("green", suites=["test_probe.py"])
        recovered = self.run_tool("--auto", "--repo", SLUG)
        self.assertIn("merged=1", recovered.stderr)
        self.assertFalse(alert.exists())


class TrialMergeGate(AutomergeCase):
    TIP_PASSES = {"test_probe.py": "pass"}

    def trial(self, verdict, **fields):
        self.trial_fixture.write_text(
            json.dumps({"default": {"verdict": verdict, "tree": "7" * 40, **fields},
                        "suites": {MASTER_TIP: self.TIP_PASSES}}),
            encoding="utf-8",
        )

    def assert_change_during_trial_refuses(self, change, message):
        original = lane.trial_gate
        changed = False

        def trial_then_change(*args, **kwargs):
            nonlocal changed
            result = original(*args, **kwargs)
            if not changed and kwargs.get("take"):
                change()
                changed = True
            return result

        with mock.patch.object(lane, "trial_gate", trial_then_change):
            result = self.run_in_process("--auto", "--repo", SLUG)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn(message, result.stderr)
        self.assertEqual(self.state().get("merges", 0), 0)

    def test_hold_added_during_trial_refuses_merge(self):
        def add_hold():
            state = self.state()
            state["pulls"]["10"]["labels"].append("human:hold")
            self.state_file.write_text(json.dumps(state), encoding="utf-8")

        self.assert_change_during_trial_refuses(add_hold, "blocked by label human:hold")

    def test_needs_fix_replacing_approval_during_trial_refuses_merge(self):
        def request_fix():
            state = self.state()
            labels = state["pulls"]["10"]["labels"]
            labels.remove("fleet:approved")
            labels.append("fleet:needs-fix")
            self.state_file.write_text(json.dumps(state), encoding="utf-8")

        self.assert_change_during_trial_refuses(request_fix, "missing fleet:approved")

    def test_kill_switch_set_during_trial_refuses_merge(self):
        def set_kill_switch():
            (self.home / ".fleet" / "automerge.off").touch()

        self.assert_change_during_trial_refuses(
            set_kill_switch, "kill switch set"
        )

    def test_master_red_opened_during_trial_refuses_merge(self):
        def open_tracker():
            state = self.state()
            state["master_red"] = [900]
            self.state_file.write_text(json.dumps(state), encoding="utf-8")

        self.assert_change_during_trial_refuses(open_tracker, "master is red (#900)")

    def test_a_head_that_moves_during_the_trial_is_the_logged_reason(self):
        reviewed = eligible_pr(10, HEAD_B)["reviews"]
        for name, reviews in (("reviewed", reviewed), ("not reviewed", [])):
            def move_head(reviews=reviews):
                state = self.state()
                state["pulls"]["10"].update(head=HEAD_B, reviews=reviews)
                self.state_file.write_text(json.dumps(state), encoding="utf-8")

            with self.subTest(name):
                self.set_state({"10": eligible_pr(10, HEAD_A)})
                self.assert_change_during_trial_refuses(
                    move_head,
                    "PR #10: refused at the merge request: the head moved from "
                    f"{HEAD_A[:9]} to {HEAD_B[:9]}")

    STATUS_REFUSAL = "Resource not accessible by integration (HTTP 403)"

    def refuse_status(self, text):
        state = self.state()
        state["status_fail"] = text
        self.state_file.write_text(json.dumps(state), encoding="utf-8")

    def test_a_refused_status_write_alerts_once_and_merges_nothing(self):
        alerts = self.home / ".fleet" / "alerts"
        alert = alerts / "trial-merge-status-unread-jakildev_IrredenEngine"
        red = {"suites": ["test_probe.py"], "failed_suites": ["test_probe.py"],
               "collision_commit": "6" * 40}
        for verdict, fields in (("green", {"suites": ["test_probe.py"]}), ("red", red)):
            with self.subTest(verdict):
                self.set_state({"10": eligible_pr(10, HEAD_A)})
                self.trial(verdict, **fields)
                self.refuse_status(self.STATUS_REFUSAL)
                self.gh_log.write_text("")
                logs = []
                for run in range(1, 6):
                    logs.append(self.run_in_process("--auto", "--repo", SLUG).stderr)
                    self.assertEqual(alert.exists(), run >= 3, logs[-1])
                self.assertEqual([p.name for p in alerts.iterdir()], [alert.name])
                self.assertIn(
                    f"error=trial-merge status write refused: POST repos/{SLUG}/statuses/"
                    f"{HEAD_A}: stub gh: {self.STATUS_REFUSAL}\n",
                    alert.read_text(encoding="utf-8"))
                self.assertEqual([str(alert) in text for text in logs],
                                 [False, False, True, False, False])
                self.assertEqual(self.state().get("merges", 0), 0)
                self.assertEqual(self.gh_calls("pr merge"), [])

                self.refuse_status("")
                self.run_in_process("--auto", "--repo", SLUG)
                self.assertFalse(alert.exists())
                self.assertEqual(len(self.state()["statuses"]), 1)
                self.assertEqual(self.state().get("merges", 0), int(verdict == "green"))

    def test_a_status_write_between_two_refusals_restarts_the_count(self):
        alert = (self.home / ".fleet" / "alerts"
                 / "trial-merge-status-unread-jakildev_IrredenEngine")
        refusals = (self.STATUS_REFUSAL, self.STATUS_REFUSAL, "", self.STATUS_REFUSAL)
        for run, refusal in enumerate(refusals):
            self.set_state({"10": eligible_pr(10, HEAD_A)})
            self.trial("green", suites=["test_probe.py"], tree=f"{run}" * 40)
            self.refuse_status(refusal)
            self.run_in_process("--auto", "--repo", SLUG)
            self.assertFalse(alert.exists())

    def real_lane(self, kind="head-alone"):
        """One candidate, tried for real: the head of a `kind` of pair, by
        default one that is red on its own merge base. Returns a function that
        runs the lane and gives its log and the number of suite runs it made."""
        repo, head, tip, _collision = self.real_trial_pair(kind)
        self.set_state({"10": eligible_pr(10, head)}, master_tip=tip)
        runs = self.dir / "suite-runs"
        self.env.update(FLEET_ENGINE_ROOT=str(repo), REAL_TRIAL_RUNS=str(runs))
        del self.env["FLEET_TRIAL_MERGE_FIXTURE"]

        def auto():
            runs.write_text("", encoding="utf-8")
            result = self.run_in_process("--auto", "--repo", SLUG)
            self.assertEqual(result.returncode, 0, result.stderr)
            return result.stderr, len(runs.read_text(encoding="utf-8").splitlines())
        return auto

    ALONE = ("trial red: test_probe.sh; collision unavailable: "
             "the head fails on its merge base")

    def test_a_head_that_fails_on_its_merge_base_is_searched_once(self):
        auto = self.real_lane()
        first, suite_runs = auto()
        self.assertIn(self.ALONE, first)
        self.assertGreater(suite_runs, 0)
        for _ in range(2):
            again, suite_runs = auto()
            self.assertIn(self.ALONE, again)
            self.assertEqual(suite_runs, 0)
        self.assertEqual([row["state"] for row in self.state()["statuses"]], ["failure"])
        self.assertEqual(len(self.state()["pulls"]["10"]["comments"]), 1)

    def test_a_refused_status_is_posted_later_without_a_second_search(self):
        auto = self.real_lane()
        self.refuse_status(self.STATUS_REFUSAL)
        auto()
        self.assertNotIn("statuses", self.state())
        self.refuse_status("")
        log, suite_runs = auto()
        self.assertIn(self.ALONE, log)
        self.assertEqual(suite_runs, 0)
        self.assertEqual([row["state"] for row in self.state()["statuses"]], ["failure"])

    def test_a_search_that_ended_in_an_error_is_tried_again(self):
        auto = self.real_lane()
        with mock.patch.object(lane.fleet_trial_merge, "find_collision",
                               side_effect=lane.fleet_trial_merge.TrialMergeError("no answer")):
            self.assertIn("collision unavailable: TrialMergeError: no answer", auto()[0])
        log, suite_runs = auto()
        self.assertIn(self.ALONE, log)
        self.assertGreater(suite_runs, 0)
        self.assertEqual(auto()[1], 0)

    def test_heads_that_share_a_merged_tree_are_each_searched_once(self):
        # Head 10 breaks only with master's commit; 11 and 12 carry that commit's
        # file themselves, so they fail alone and merge to the same tree.
        auto = self.real_lane("pair-one")
        repo = Path(self.env["FLEET_ENGINE_ROOT"])

        def git(*args):
            return subprocess.run(["git", *args], cwd=repo, text=True, capture_output=True,
                                  check=True).stdout.strip()

        def add_candidate(number):
            state = self.state()
            state["pulls"][str(number)] = eligible_pr(number, git("rev-parse", "HEAD"))
            self.state_file.write_text(json.dumps(state), encoding="utf-8")

        git("checkout", "master-side", "--", "subject")
        git("commit", "-m", "the same file as master")
        add_candidate(11)
        git("commit", "--allow-empty", "-m", "same tree")
        add_candidate(12)

        for run in range(3):
            log, suite_runs = auto()
            self.assertEqual(log.count("trial red: test_probe.sh; collision PR #77"), 1, log)
            self.assertEqual(log.count(self.ALONE), 2, log)
            self.assertEqual(suite_runs > 0, run == 0, suite_runs)
        self.assertEqual(len(self.state()["statuses"]), 3)
        records = (self.home / ".fleet" / "master-reading").glob("*/records/*.json")
        red = [path for path in records
               if "collision_searches" in path.read_text(encoding="utf-8")]
        self.assertEqual(len(red), 1, red)

    def test_a_new_tip_is_a_new_search(self):
        auto = self.real_lane()
        auto()
        repo = Path(self.env["FLEET_ENGINE_ROOT"])
        state = self.state()
        # The same files under another commit, so the merged tree stays the same.
        state["master_tip"] = subprocess.run(
            ["git", "commit-tree", f"{state['master_tip']}^{{tree}}", "-p", state["master_tip"],
             "-m", "same tree"],
            cwd=repo, text=True, capture_output=True, check=True).stdout.strip()
        self.state_file.write_text(json.dumps(state), encoding="utf-8")
        log, suite_runs = auto()
        self.assertIn(self.ALONE, log)
        self.assertGreater(suite_runs, 0)
        self.assertEqual(auto()[1], 0)

    def test_a_held_head_takes_no_trial_and_a_new_head_gets_one(self):
        def tick(tip, head=HEAD_A, **over):
            """The lane at `tip`: the trials it took and the statuses it posted."""
            self.gh_log.write_text("")
            self.set_state({"10": eligible_pr(10, head, **over)}, master_tip=tip)
            with mock.patch.object(lane.fleet_trial_merge, "take_trial",
                                   side_effect=lane.fleet_trial_merge.take_trial) as taken:
                result = self.run_in_process("--auto", "--repo", SLUG)
            self.assertEqual(result.returncode, 0, result.stderr)
            return taken.call_count, len(self.state().get("statuses", [])), result.stderr

        refused = {"merge_fail": "GraphQL: Pull request is not mergeable (mergePullRequest)"}
        for run in range(3):
            self.trial("green", suites=["test_probe.py"], tree=f"{run}" * 40)
            self.assertEqual(tick(f"{run}" * 40, **refused)[:2], (1, 1))
            self.assertEqual(len(self.gh_calls("pr merge")), 1)
        for run in range(3, 5):
            self.trial("green", suites=["test_probe.py"], tree=f"{run}" * 40)
            taken, posted, log = tick(f"{run}" * 40, **refused)
            self.assertEqual((taken, posted), (0, 0))
            self.assertEqual(self.gh_calls("pr merge"), [])
            self.assertNotIn("PR #10", log)

        self.assertEqual(tick("5" * 40, head=HEAD_B)[:2], (1, 1))
        self.assertEqual(self.state()["pulls"]["10"]["state"], "MERGED")

    def real_trial_pair(self, kind):
        repo = self.dir / f"trial-{kind}"
        repo.mkdir()

        def git(*args):
            return subprocess.run(
                ["git", *args], cwd=repo, text=True, capture_output=True, check=True
            ).stdout.strip()

        def commit(message):
            git("add", "-A")
            git("commit", "-m", message)
            return git("rev-parse", "HEAD")

        git("init", "-b", "master")
        git("config", "user.name", "fleet test")
        git("config", "user.email", "fleet-test@invalid")
        tests = repo / "scripts" / "fleet" / "tests"
        tests.mkdir(parents=True)
        (tests / "run_all.sh").write_text(REAL_TRIAL_RUNNER, encoding="utf-8")
        (tests / "run_all.sh").chmod(0o755)
        (tests / "tier_fast.txt").write_text("test_probe.sh\n", encoding="utf-8")
        (tests / "test_probe.sh").write_text("", encoding="utf-8")
        (repo / "registry").write_text("", encoding="utf-8")
        base = commit("base")

        if kind == "pair-one":
            git("checkout", "-B", "master-side", base)
            (repo / "subject").write_text("present\n", encoding="utf-8")
            collision = commit("add subject")
            tip = collision
            git("checkout", "-B", "head-side", base)
            (repo / "checker").write_text("enabled\n", encoding="utf-8")
            head = commit("add checker")
        elif kind == "head-alone":
            collision = None
            git("checkout", "-B", "master-side", base)
            (repo / "unrelated").write_text("master\n", encoding="utf-8")
            tip = commit("unrelated")
            git("checkout", "-B", "head-side", base)
            (repo / "subject").write_text("present\n", encoding="utf-8")
            (repo / "checker").write_text("enabled\n", encoding="utf-8")
            head = commit("head fails alone")
        else:
            git("checkout", "-B", "cap-base", base)
            (repo / (".git" + "attributes")).write_text(
                "cap.txt merge=union\n", encoding="utf-8"
            )
            (repo / "mode-cap").write_text("enabled\n", encoding="utf-8")
            (repo / "cap.txt").write_text("x" * 11966 + "\n", encoding="utf-8")
            cap_base = commit("cap base")
            git("checkout", "-B", "master-side", cap_base)
            collision = None
            for index in range(12):
                (repo / f"step-{index}").write_text(f"{index}\n", encoding="utf-8")
                if index == 6:
                    with (repo / "cap.txt").open("a", encoding="utf-8") as handle:
                        handle.write("m" * 14 + "\n")
                current = commit(f"master step {index}")
                if index == 6:
                    collision = current
            tip = git("rev-parse", "HEAD")
            git("checkout", "-B", "head-side", cap_base)
            with (repo / "cap.txt").open("a", encoding="utf-8") as handle:
                handle.write("h" * 23 + "\n")
            head = commit("head adds 24 bytes")
        git("remote", "add", "origin", str(repo))
        return repo, head, tip, collision

    def test_green_trial_merges_and_records_tree_and_duration(self):
        self.trial("green", suites=["test_probe.py"], elapsed_seconds=2.5)
        result = self.run_in_process("--auto", "--repo", SLUG)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("merged=1", result.stderr)
        event = self.events("merge")[0]
        self.assertEqual(event["trial_tree"], "7" * 40)
        self.assertEqual(event["trial_duration"], 2.5)
        self.assertEqual(self.state()["statuses"][-1]["state"], "success")

    def test_red_trial_refuses_names_collision_and_comments_once(self):
        self.trial(
            "red",
            suites=["test_probe.py"],
            failed_suites=["test_probe.py"],
            collision_commit="6" * 40,
        )
        first = self.run_in_process("--auto", "--repo", SLUG)
        marker, = (self.state_dir / "trial-merge-comments").glob("*/*")
        marker.unlink()
        second = self.run_tool("--auto", "--repo", SLUG)
        self.assertTrue(marker.exists())
        self.assertIn("trial red: test_probe.py; collision PR #77", first.stderr)
        self.assertIn("trial red: test_probe.py; collision PR #77", second.stderr)
        state = self.state()
        self.assertEqual(state.get("merges", 0), 0)
        self.assertEqual(len(state["pulls"]["10"]["comments"]), 1)
        self.assertIn("First colliding pull request: #77", state["pulls"]["10"]["comments"][0])
        self.assertTrue(all(row["state"] == "failure" for row in state["statuses"]))

    def test_unread_trial_refuses_and_uses_its_own_alert(self):
        self.trial("unread", error="trial checkout failed")
        outputs = [self.run_in_process("--auto", "--repo", SLUG).stderr for _ in range(3)]
        self.assertTrue(all("trial unread: trial checkout failed" in out for out in outputs))
        alert = self.home / ".fleet" / "alerts" / "trial-merge-unread-jakildev_IrredenEngine"
        self.assertTrue(alert.is_file())
        self.assertIn("trial-merge unread", alert.read_text(encoding="utf-8"))
        master_alert = (
            self.home / ".fleet" / "alerts" / "fleet-automerge-unread-jakildev_IrredenEngine"
        )
        self.assertFalse(master_alert.exists())
        self.assertNotIn("statuses", self.state())
        self.trial("green", suites=["test_probe.py"])
        recovered = self.run_in_process("--auto", "--repo", SLUG)
        self.assertIn("merged=1", recovered.stderr)
        self.assertFalse(alert.exists())

    def test_unread_streak_accumulates_across_candidates(self):
        self.trial("unread", error="deadline")
        with mock.patch.dict(os.environ, self.env, clear=True), \
                mock.patch.object(fleet_github, "run", run_stub), \
                contextlib.redirect_stdout(io.StringIO()), \
                contextlib.redirect_stderr(io.StringIO()):
            paths = lane.Paths()
            for index in range(3):
                head = ("a" if index % 2 == 0 else "b") * 40
                result, _, passed = lane.trial_gate(
                    paths, SLUG, 10, head, MASTER_TIP, take=True,
                    deadline=lane.time.monotonic() + 300,
                )
                self.assertFalse(passed)
                self.assertEqual(result["unread_count"], index + 1)
        alert = self.home / ".fleet" / "alerts" / "trial-merge-unread-jakildev_IrredenEngine"
        self.assertIn("count=3", alert.read_text(encoding="utf-8"))

    def test_dry_run_takes_no_trial_and_reports_not_taken(self):
        self.trial("red", failed_suites=["test_probe.py"], collision_commit="6" * 40)
        before = self.state_file.read_bytes()
        result = self.run_in_process("--dry-run", "--repo", SLUG)
        self.assertIn("trial: not taken", result.stdout)
        self.assertIn("0 writes", result.stdout)
        self.assertEqual(self.state_file.read_bytes(), before)
        self.assertFalse((self.home / ".fleet" / "trial-merge").exists())

    def test_trial_status_is_not_a_rollup_gate(self):
        rollup = [
            *GREEN,
            {"__typename": "StatusContext", "context": "trial-merge", "state": "FAILURE"},
        ]
        self.assertIsNone(lane.check_block_reason(rollup))

    def test_switch_off_merges_without_a_trial(self):
        self.write_conf("FLEET_AUTOMERGE_CLASSES=rebless\nFLEET_AUTOMERGE_TRIAL=off\n")
        self.trial("red", failed_suites=["test_probe.py"], collision_commit="6" * 40)
        result = self.run_in_process("--auto", "--repo", SLUG)
        self.assertIn("merged=1", result.stderr)
        self.assertNotIn("statuses", self.state())

    def test_master_moving_during_the_trial_refuses_the_stale_tree(self):
        state = self.state()
        state["master_tips"] = [MASTER_TIP, "8" * 40]
        self.state_file.write_text(json.dumps(state), encoding="utf-8")
        result = self.run_in_process("--auto", "--repo", SLUG)
        self.assertIn("trial stale: master moved", result.stderr)
        self.assertEqual(self.state().get("merges", 0), 0)
        self.assertNotIn("statuses", self.state())

    def test_collision_search_failure_still_posts_red_refusal(self):
        self.trial("red", suites=["test_probe.py"], failed_suites=["test_probe.py"])
        with mock.patch.object(
            lane.fleet_master_reading, "origin_url", return_value="fixture-origin"
        ), mock.patch.object(
            lane.fleet_master_reading, "reference_repository", return_value=None
        ), mock.patch.object(
            lane.fleet_trial_merge,
            "find_collision",
            side_effect=lane.fleet_trial_merge.TrialMergeError("flaky suite"),
        ):
            result = self.run_in_process("--auto", "--repo", SLUG)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("collision unavailable: TrialMergeError: flaky suite", result.stderr)
        state = self.state()
        self.assertEqual(state["statuses"][-1]["state"], "failure")
        self.assertIn(
            "No colliding pull request was identified",
            state["pulls"]["10"]["comments"][0],
        )

    def test_collision_pr_lookup_failure_still_posts_red_refusal(self):
        self.trial(
            "red",
            suites=["test_probe.py"],
            failed_suites=["test_probe.py"],
            collision_commit="6" * 40,
        )
        state = self.state()
        state["collision_pr"] = None
        self.state_file.write_text(json.dumps(state), encoding="utf-8")
        result = self.run_in_process("--auto", "--repo", SLUG)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("collision unavailable", result.stderr)
        state = self.state()
        self.assertEqual(state["statuses"][-1]["state"], "failure")
        self.assertIn(
            "No colliding pull request was identified",
            state["pulls"]["10"]["comments"][0],
        )

    def test_each_candidate_reads_the_current_master_tip(self):
        first_tip = "e" * 40
        second_tip = "f" * 40
        self.trial_fixture.write_text(
            json.dumps(
                {
                    f"{HEAD_A}:{first_tip}": {
                        "verdict": "red",
                        "tree": "6" * 40,
                        "failed_suites": ["test_probe.py"],
                        "collision_commit": "5" * 40,
                    },
                    f"{HEAD_B}:{second_tip}": {
                        "verdict": "green",
                        "tree": "7" * 40,
                        "suites": ["test_probe.py"],
                    },
                    "suites": {first_tip: self.TIP_PASSES},
                }
            ),
            encoding="utf-8",
        )
        self.set_state(
            {"10": eligible_pr(10, HEAD_A), "11": eligible_pr(11, HEAD_B)},
            master_tips=[first_tip, first_tip, second_tip, second_tip],
        )

        result = self.run_in_process("--auto", "--repo", SLUG)

        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("PR #10: refused: trial red", result.stderr)
        self.assertIn("merged=1", result.stderr)
        self.assertEqual(self.events("merge")[0]["pr"], 11)

    def test_real_collision_search_names_each_master_side_pull_request(self):
        for index, kind in enumerate(("pair-one", "pair-two"), start=77):
            with self.subTest(kind=kind):
                repo, head, tip, collision = self.real_trial_pair(kind)
                self.set_state(
                    {"10": eligible_pr(10, head)},
                    master_tip=tip,
                    collision_prs={collision: index},
                )
                env = dict(self.env, FLEET_ENGINE_ROOT=str(repo))
                env.pop("FLEET_TRIAL_MERGE_FIXTURE")
                out, err = io.StringIO(), io.StringIO()
                with mock.patch.dict(os.environ, env, clear=True), \
                        mock.patch.object(fleet_github, "run", run_stub), \
                        contextlib.redirect_stdout(out), \
                        contextlib.redirect_stderr(err):
                    rc = lane.main(["--auto", "--repo", SLUG])
                self.assertEqual(rc, 0, err.getvalue())
                self.assertIn(f"collision PR #{index}", err.getvalue())
                state = self.state()
                self.assertIn(
                    f"First colliding pull request: #{index}",
                    state["pulls"]["10"]["comments"][0],
                )


    # --- a green suite run from before master moved a shared path -------------

    WRAP = "scripts/fleet/fleet-dispatch-wrap"
    SESSION = "scripts/fleet/tests/test_dispatch_wrap_session.sh"
    SUITE_YML = ("name: Fleet Tests\non:\n  pull_request:\njobs:\n  fleet-tests:\n    steps:\n"
                 "        with:\n          filters: |\n            covered:\n"
                 "              - 'scripts/**'\n              - 'docs/agents/**'\n")

    def lease_pair(self, head_files=None):
        """The lease-id change on master, and a head from before it whose new
        case stands in a lock tool that takes only the older form. Each side
        passes alone; the fast tier does not run the session suite."""
        self.write_conf("FLEET_AUTOMERGE_CLASSES=all\n")
        repo = self.lease_repo = self.dir / f"lease-{len(list(self.dir.glob('lease-*')))}"
        (repo / "scripts" / "fleet" / "tests").mkdir(parents=True)

        def lease_git(*args):
            return subprocess.run(["git", *args], cwd=repo, text=True, capture_output=True,
                                  check=True).stdout.strip()

        def commit(message, files):
            for name, text in files.items():
                (repo / name).parent.mkdir(parents=True, exist_ok=True)
                (repo / name).write_text(text, encoding="utf-8")
            lease_git("add", "-A")
            lease_git("commit", "--allow-empty", "-m", message)
            return lease_git("rev-parse", "HEAD")

        self.lease_git, self.lease_commit = lease_git, commit
        wrap = "#!/usr/bin/env bash\n\n\n\n\n\"$LOCK\" create{}\n\n\n\n\nexit 0{}\n"
        suite = ("stand_in={}\n\n\n\n\nset -e\nLOCK=$(mktemp)\n"
                 "printf '%s\\n' \"$stand_in\" > \"$LOCK\"\nchmod +x \"$LOCK\"\n\n\n\n\n"
                 "LOCK=$LOCK bash -e scripts/fleet/fleet-dispatch-wrap{}\n")
        lease_git("init", "-b", "master")
        lease_git("config", "user.name", "fleet test")
        lease_git("config", "user.email", "fleet-test@invalid")
        lease_git("config", "commit.gpgsign", "false")
        self.lease_base = commit("base", {
            "scripts/fleet/tests/run_all.sh": REAL_TRIAL_RUNNER,
            "scripts/fleet/tests/tier_fast.txt": "test_probe.sh\n",
            "scripts/fleet/tests/test_probe.sh": "",
            self.WRAP: wrap.format("", ""), self.SESSION: suite.format("'exit 0'", "")})
        self.lease_id = commit("fleet: create leases with --print-id (#6793)", {
            self.WRAP: wrap.format(" --print-id", ""),
            self.SESSION: suite.format("'exit 0'", " # lease ids")})
        self.lease_tip = commit("docs: elsewhere (#6794)", {"docs/agents/other.md": "x\n"})
        lease_git("checkout", "-b", "head-side", self.lease_base)
        self.lease_head = commit("the head's change", head_files or {
            self.WRAP: wrap.format("", " # the head's"),
            self.SESSION: suite.format("'[ $# = 1 ]'", "")})
        lease_git("remote", "add", "origin", str(repo))
        lease_git("checkout", "master")
        self.env["FLEET_ENGINE_ROOT"] = str(repo)
        self.env.pop("FLEET_TRIAL_MERGE_FIXTURE", None)
        return head_files or {self.WRAP: "", self.SESSION: ""}

    def lease_run(self, base=None, id_=800, sha=None, **over):
        return {"id": id_, "sha": sha or self.lease_head, "base": base or self.lease_base,
                "conclusion": "success", **over}

    def lease_state(self, *runs, files=(WRAP, SESSION), head=None, tip=None, extra=None, **over):
        self.gh_log.write_text("")
        self.set_state(
            {"10": eligible_pr(10, head or self.lease_head, files=list(files), **over)},
            **{"master_tip": tip or self.lease_tip, "suite_runs": list(runs),
               "workflow_files": [workflow_file("fleet-tests.yml", self.SUITE_YML)],
               **(extra or {})})

    def lease_auto(self, merged=0):
        result = self.run_in_process("--auto", "--repo", SLUG)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(self.state().get("merges", 0), merged, result.stderr)
        if not merged:
            self.assertEqual(self.gh_calls("pr merge"), [])
            self.assertEqual(self.gh_calls(ASYNC_PUT), [])
        return result.stderr

    def lease_holds(self):
        root = self.state_dir / "suite-freshness"
        return [json.loads(path.read_text(encoding="utf-8"))
                for path in sorted(root.glob("*.hold.json"))]

    FRESHNESS_ALERT = f"fleet-automerge-suite-freshness-{KEY}"

    def freshness_alert(self):
        path = self.home / ".fleet" / "alerts" / self.FRESHNESS_ALERT
        return path.read_text(encoding="utf-8") if path.exists() else ""

    def session_suite_passes(self, *commits):
        """The session suite on the last commit, merged onto the first."""
        tree = self.lease_git("merge-tree", "--write-tree", *commits).splitlines()[0]
        with tempfile.TemporaryDirectory(dir=self.dir) as out:
            archive = subprocess.run(["git", "archive", tree], cwd=self.lease_repo,
                                     capture_output=True, check=True).stdout
            subprocess.run(["tar", "-xf", "-", "-C", out], input=archive, check=True)
            return subprocess.run([which("bash") or "bash", self.SESSION], cwd=out,
                                  capture_output=True, check=False).returncode == 0

    def test_the_lease_id_pair_waits_for_a_run_on_the_combination(self):
        self.lease_pair()
        self.assertTrue(self.session_suite_passes(self.lease_base, self.lease_head))
        self.assertFalse(self.session_suite_passes(self.lease_tip, self.lease_head))
        passed = {"verdict": "green", "suites": ["test_probe.sh"], "failed_suites": [],
                  "passed_suites": ["test_probe.sh"], "elapsed_seconds": 1.0}
        fleet = self.home / ".fleet"
        tree = self.lease_git("merge-tree", "--write-tree", self.lease_tip, self.lease_head)
        lane.fleet_master_reading.write_tree_record(fleet, SLUG, {**passed, "tree": tree})
        lane.fleet_trial_merge._write_trial_index(
            fleet, SLUG, self.lease_head, self.lease_tip, tree)
        self.lease_state(self.lease_run())
        for _ in range(2):
            err = self.lease_auto()
            self.assertIn(f"{self.WRAP}, {self.SESSION}: changed by #6793 "
                          f"({self.lease_id[:9]}); waiting for a refresh by fleet-rebase", err)
            self.assertNotIn("6794", err)
        (hold,) = self.lease_holds()
        self.assertEqual((hold["pr"], hold["head"], hold["refresh"], hold["owner"]),
                         (10, self.lease_head, True, ""))
        self.assertEqual(self.freshness_alert(), "")
        self.assertNotIn("statuses", self.state())

        # The refreshed head: its run on the combination is pending, then red.
        self.lease_git("checkout", "head-side")
        self.lease_git("rebase", "-X", "theirs", self.lease_tip)
        refreshed = self.lease_git("rev-parse", "HEAD")
        check = {**GREEN[0], "name": "fleet-tests"}
        for conclusion, status in ((None, "IN_PROGRESS"), ("FAILURE", "COMPLETED")):
            run = self.lease_run(self.lease_tip, 801, refreshed,
                                 conclusion=conclusion and conclusion.lower(), failed=None)
            self.lease_state(run, head=refreshed, rollup=[
                *GREEN, {**check, "status": status, "conclusion": conclusion}])
            self.assertIn("PR #10: refused: check fleet-tests is " + status, self.lease_auto())
            self.assertEqual(len(self.lease_holds()), 1)

        # The author's fix, green on a base that holds the lease change.
        fixed = self.lease_commit("take the new form", {
            self.SESSION: (self.lease_repo / self.SESSION).read_text().replace(
                "[ $# = 1 ]", "true")})
        self.assertTrue(self.session_suite_passes(self.lease_tip, fixed))
        self.lease_state(self.lease_run(self.lease_tip, 802, fixed), head=fixed)
        self.lease_auto(merged=1)
        self.assertEqual(self.lease_holds(), [])

    def test_an_unshared_or_already_tested_change_merges_as_before(self):
        cases = (("nothing shared", {"docs/agents/mine.md": "y\n"}, None),
                 ("already in the tested base", None, "lease_id"),
                 ("no covered path", {"engine/fixture.txt": "y\n"}, None))
        for name, head_files, base in cases:
            with self.subTest(name):
                files = self.lease_pair(head_files)
                run = self.lease_run(getattr(self, base) if base else None)
                self.lease_state(run, files=files)
                runs = self.dir / "suite-runs"
                runs.write_text("")
                self.env["REAL_TRIAL_RUNS"] = str(runs)
                self.lease_auto(merged=1)
                self.assertEqual(len(runs.read_text().splitlines()), 1)
                self.assertEqual(self.lease_holds(), [])

    def test_the_detector_is_the_pinned_tips_own(self):
        """Master starts to cover a file and edits it, after the lane first
        read the workflow files: in this run, or for an earlier candidate."""
        note = "notes/shared.txt"
        self.lease_pair()
        body = "one\n\n\n\n\n\ntwo{}\n"
        base = self.lease_commit("add the notes", {note: body.format("")})
        self.lease_git("checkout", "-b", "notes-side")
        self.lease_head = self.lease_commit("the head's", {note: "head " + body.format("")})
        self.lease_git("checkout", "master")
        covering = self.lease_commit("cover the notes (#6795)", {note: body.format(" more")})
        old = [workflow_file("fleet-tests.yml", self.SUITE_YML)]
        new = [workflow_file("fleet-tests.yml", self.SUITE_YML + "              - 'notes/**'\n")]

        def state(tips, stack, **extra):
            self.lease_state(self.lease_run(base), files=[note], stack=stack, extra={
                "workflow_files": old, "workflow_files_at": {covering: new},
                "master_tips": tips, **extra})

        held = f"{note}: changed by #6795 ({covering[:9]});"
        for stack in (False, True):
            with self.subTest("the first candidate", stack=stack):
                state([covering], stack)
                self.assertIn(held, self.lease_auto())
            with self.subTest("a later candidate", stack=stack):
                state([base, covering], stack)
                pulls = self.state()
                pulls["pulls"]["9"] = eligible_pr(9, HEAD_B, files=["scripts/fleet/fleet-mine"])
                pulls["suite_runs"].append(
                    self.lease_run(base, 801, HEAD_B, conclusion="failure"))
                self.state_file.write_text(json.dumps(pulls), encoding="utf-8")
                err = self.lease_auto()
                self.assertIn("PR #9: refused: head bbbbbbbbb: the newest suite run 801", err)
                self.assertIn(held, err)
            with self.subTest("a tip that does not cover it, and no hold", stack=stack):
                lane.freshness.Records(self.state_dir, SLUG).forget(10)
                state([covering], stack, workflow_files_at={})
                self.lease_auto(merged=1)

    def test_a_change_of_coverage_does_not_end_a_hold(self):
        """The suite workflow drops the shared path after the hold: only a run
        that tested the change ends it, and the lane merges in that same run."""
        dropped = self.SUITE_YML.replace("              - 'scripts/**'\n", "")
        shared = "scripts/mine.sh"
        for name, files in (("no covered path is left", [shared]),
                            ("another covered path is left", ["docs/agents/mine.md", shared])):
            with self.subTest(name):
                self.lease_pair({path: "y\n" for path in files})
                moved = self.lease_commit("move it (#6796)", {shared: "\n"})
                tip = self.lease_commit("cover less (#6797)", {"docs/agents/less.md": "x\n"})
                self.lease_state(self.lease_run(), files=files, tip=moved)
                self.assertIn(f"{shared}: changed by #6796", self.lease_auto())
                less = {"workflow_files": [workflow_file("fleet-tests.yml", dropped)]}
                for _ in range(2):
                    self.lease_state(self.lease_run(), files=files, tip=tip, extra=less)
                    self.assertIn(f"{shared}: changed by #6796", self.lease_auto())
                    (hold,) = self.lease_holds()
                    self.assertEqual((hold["refresh"], hold["tip"]), (True, tip))
                self.lease_git("checkout", "head-side")
                self.lease_git("rebase", "-X", "theirs", tip)
                refreshed = self.lease_git("rev-parse", "HEAD")
                self.lease_state(self.lease_run(tip, 801, refreshed), head=refreshed,
                                 files=files, tip=tip, extra=less)
                self.lease_auto(merged=1)
                self.assertEqual(self.lease_holds(), [])

    def test_a_hold_answered_by_one_run_is_not_answered_by_another(self):
        """The workflow drops the held path, a run on the refreshed head answers
        the hold, and a newer green run from before the held change shows up at
        the last look. It stops that request and is compared in the next run."""
        dropped = self.SUITE_YML.replace("              - 'scripts/**'\n", "")
        shared = "scripts/mine.sh"
        self.lease_pair({shared: "y\n"})
        moved = self.lease_commit("move it (#6796)", {shared: "\n"})
        tip = self.lease_commit("cover less (#6797)", {"docs/agents/less.md": "x\n"})
        less = {"workflow_files": [workflow_file("fleet-tests.yml", dropped)]}
        records = lane.freshness.Records(self.state_dir, SLUG)
        old_head = self.lease_head
        self.lease_git("checkout", "head-side")
        self.lease_git("rebase", "-X", "theirs", tip)
        refreshed = self.lease_git("rev-parse", "HEAD")
        later = {"id_": 805, "sha": refreshed, "created_at": "2026-10-20T10:00:00Z"}
        answering = self.lease_run(tip, 801, refreshed)
        held = f"{shared}: changed by #6796 ({moved[:9]})"
        cases = (("no other run", [answering], True, True),
                 ("one from before the change", [answering, self.lease_run(**later)],
                  False, False),
                 ("one that tested the change", [answering, self.lease_run(tip, **later)],
                  False, True),
                 ("a rerun", [{**answering, "attempt": 2}], False, True))
        for stack, (name, runs, merges, next_merges) in itertools.product((False, True), cases):
            with self.subTest(name, stack=stack):
                records.forget(10)
                rmtree(self.home / ".fleet" / "trial-merge", ignore_errors=True)
                rmtree(self.state_dir / "trial-merge-status", ignore_errors=True)
                self.lease_state(self.lease_run(sha=old_head), head=old_head, files=[shared],
                                 tip=moved)
                self.assertIn(held, self.lease_auto())

                def show(shown, stack=stack):
                    self.lease_state(*shown, head=refreshed, files=[shared], tip=tip,
                                     extra=less, stack=stack)
                show([answering])
                # Right before the last look: after the trial, or for a stack
                # member after GitHub refused the synchronous merge.
                seam = "gh" if stack else "_post_trial_status"
                real = getattr(lane, seam)

                def then_shown(*args, runs=runs, stack=stack, real=real, **kwargs):
                    answer = real(*args, **kwargs)
                    if not stack or args[0][:2] == ["pr", "merge"]:
                        show(runs)
                    return answer
                with mock.patch.object(lane, seam, then_shown):
                    err = self.lease_auto(merged=int(merges))
                if not merges:
                    self.assertIn("refused at the merge request: the green suite run changed", err)
                    err = self.lease_auto(merged=int(next_merges))
                if not next_merges:
                    self.assertIn(held, err)
                self.assertEqual([hold["refresh"] for hold in self.lease_holds()],
                                 [] if next_merges else [True])

    def test_a_rename_a_reverted_edit_and_a_direct_push_each_count(self):
        self.lease_pair()
        moved = "scripts/fleet/fleet-old-name"
        base = self.lease_commit("add (#1)", {moved: "one\ntwo\nthree\n"})
        self.lease_git("mv", moved, "scripts/fleet/fleet-new-name")
        renamed = self.lease_commit("rename (#2)", {})
        edited = self.lease_commit("edit it by hand", {"scripts/fleet/fleet-probe": "a\n"})
        self.lease_git("revert", "--no-edit", "HEAD")
        tip = self.lease_git("rev-parse", "HEAD")
        run = self.lease_run(base)
        for path, mover in ((moved, f"#2 ({renamed[:9]})"),
                            ("scripts/fleet/fleet-new-name", f"#2 ({renamed[:9]})"),
                            ("scripts/fleet/fleet-probe", f"{tip[:9]}, {edited[:9]}")):
            with self.subTest(path):
                self.lease_state(run, files=[path], tip=tip)
                self.assertIn(f"{path}: changed by {mover};", self.lease_auto())
        self.lease_state(run, files=["scripts/fleet/fleet-mine"], tip=tip,
                         renamed={"scripts/fleet/fleet-mine": moved})
        self.assertIn(f"{moved}: changed by", self.lease_auto())

        self.lease_git("checkout", "-b", "side", tip)
        side = self.lease_commit("side one", {"scripts/fleet/fleet-side": "s\n"})
        self.lease_git("checkout", "master")
        self.lease_git("merge", "--no-ff", "side", "-m", "Merge pull request #9 from x/side")
        merge = self.lease_git("rev-parse", "HEAD")
        self.lease_state(self.lease_run(tip), files=["scripts/fleet/fleet-side"], tip=merge)
        self.assertIn(f"scripts/fleet/fleet-side: changed by #9 ({merge[:9]});",
                      self.lease_auto())
        self.lease_state(self.lease_run(side, id_=801), files=["scripts/fleet/fleet-side"],
                         tip=merge)
        self.assertIn("which is not a commit of master", self.lease_auto())

    def test_evidence_that_does_not_answer_for_the_head_merges_nothing(self):
        files = self.lease_pair({"docs/agents/mine.md": "y\n"})
        merge = "HEAD is now at 1234567 Merge {} into {}\n"
        pull = "Note: switching to 'refs/remotes/pull/{}/merge'.\n"
        other = pull.format(10) + merge.format("9" * 40, self.lease_base)
        own = merge.format(self.lease_head, self.lease_base)
        cases = (("another head", {"log": other}, "tested 999999999 of #10, not this head", False),
                 ("another pull request", {"log": pull.format(11) + own},
                  "of #11, not this head", False),
                 ("no pull request", {"log": own}, "names no pull request it tested", False),
                 ("no merge line", {"log": "nothing\n"}, "names no commit it tested", False),
                 ("no log", {"log": None}, "names no commit it tested", False),
                 ("a base off master", {"base": self.lease_head},
                  "which is not a commit of master", True),
                 ("a base nobody has", {"base": "9" * 40}, "which is not a commit of master", True))
        for name, over, why, refresh in cases:
            with self.subTest(name):
                rmtree(self.home / ".fleet" / "trial-merge", ignore_errors=True)
                self.lease_state(self.lease_run(**over), files=files)
                self.assertIn(why, self.lease_auto())
                (hold,) = self.lease_holds()
                self.assertEqual(hold["refresh"], refresh)
                self.assertEqual("push the branch" in self.freshness_alert(), not refresh)
        rmtree(self.home / ".fleet" / "trial-merge")
        self.lease_state(self.lease_run(event="workflow_dispatch"), files=files)
        self.assertIn("waits for a green suite run of its own", self.lease_auto())
        self.lease_state(self.lease_run(log=pull.format(10) + own), files=files)
        self.lease_auto(merged=1)
        self.assertEqual((self.lease_holds(), self.freshness_alert()), ([], ""))

    def test_a_run_answers_only_for_the_pull_request_it_tested(self):
        files = self.lease_pair({"docs/agents/mine.md": "y\n"})
        run = self.lease_run(pull=10)

        def both(*runs, **first):
            self.lease_state(*runs, files=files, extra={}, **first)
            state = self.state()
            state["pulls"]["11"] = eligible_pr(
                11, self.lease_head, files=list(files), branch="feat/second")
            self.state_file.write_text(json.dumps(state), encoding="utf-8")

        # #10 is stopped at the merge request, so its comparison is on record.
        both(run)
        with mock.patch.object(lane, "merge_one", return_value="stale") as asked:
            err = self.lease_auto()
        self.assertEqual([call.args[2].number for call in asked.call_args_list], [10])
        self.assertIn(f"PR #11: refused: suite run 800 tested {self.lease_head[:9]} of #10", err)
        both(run, labels=["fleet:needs-fix"])
        self.assertIn("PR #11: refused: suite run 800 tested", self.lease_auto())

        # A run that says its branch is not #11's at all, then #11's own.
        run["branch"] = "feat/pr-10"
        both(run, labels=["fleet:needs-fix"])
        self.assertIn("PR #11: refused: ", self.lease_auto())
        own = self.lease_run(id_=799, pull=11, branch="feat/second",
                             created_at="2026-10-20T08:00:00Z")
        both(run, own, labels=["fleet:needs-fix"])
        self.lease_auto(merged=1)
        (merge,) = self.events("merge")
        self.assertEqual(merge["pr"], 11)

    def test_answers_on_record_do_not_outlive_the_deadline(self):
        files = self.lease_pair({"docs/agents/mine.md": "y\n"})
        clock, real = [0.0], lane.time.monotonic
        runs, stale_trial = lane.suite_runs, lane.stale_trial_reason

        def lookup(*args):
            clock[0] += late["comparison"]
            return runs(*args)

        def tip_read(*args):
            clock[0] += late["trial"]
            return stale_trial(*args)

        late = {"comparison": 0, "trial": 0}
        with mock.patch.object(lane, "suite_runs", lookup), \
                mock.patch.object(lane, "stale_trial_reason", tip_read), \
                mock.patch.object(lane, "time", mock.Mock(
                    monotonic=lambda: real() + clock[0], sleep=lane.time.sleep)):
            self.lease_state(self.lease_run(), files=files)
            with mock.patch.object(lane, "merge_one", return_value="stale") as asked:
                self.lease_auto()
            asked.assert_called_once()
            for slow, why in (("comparison", "refused: unreadable: suite run not compared with "
                                             "master: TimeoutError: no answer within 300s"),
                              ("trial", "refused at the merge request: unreadable: suite run not "
                                        "compared with master: TimeoutError")):
                with self.subTest(slow):
                    late.update(comparison=0, trial=0)
                    late[slow] = 301
                    self.lease_state(self.lease_run(), files=files)
                    self.assertIn(why, self.lease_auto())
            late.update(comparison=0, trial=0)
            self.lease_state(self.lease_run(), files=files)
            self.lease_auto(merged=1)

    def test_the_last_read_before_a_merge_request_can_spend_the_deadline(self):
        files = self.lease_pair({"docs/agents/mine.md": "y\n"})
        clock, reads, real = [0.0], [0], lane.time.monotonic
        stale_trial = lane.stale_trial_reason

        def tip_read(*args):
            answer = stale_trial(*args)
            reads[0] += 1
            if reads[0] == slow_read:
                clock[0] += spent
            return answer

        # The trial reads the tip once, and each merge request once before it.
        for name, stack, slow_read, requests in (
                ("synchronous", False, 2, (0, 0)), ("asynchronous", True, 3, (1, 0))):
            for spent in (301, 0):
                with self.subTest(name, spent=spent):
                    clock[0], reads[0] = 0.0, 0
                    self.lease_state(self.lease_run(), files=files, stack=stack)
                    with mock.patch.object(lane, "stale_trial_reason", tip_read), \
                            mock.patch.object(lane, "time", mock.Mock(
                                monotonic=lambda: real() + clock[0], sleep=lane.time.sleep)):
                        err = self.run_in_process("--auto", "--repo", SLUG).stderr
                    self.assertEqual(reads[0], slow_read, err)
                    self.assertEqual(self.state().get("merges", 0), int(not spent), err)
                    made = (len(self.gh_calls("pr merge")), len(self.gh_calls(ASYNC_PUT)))
                    self.assertEqual(made, requests if spent else (1, int(stack)), err)
                    self.assertEqual("refused at the merge request: no answer within 300s" in err,
                                     bool(spent), err)
                    self.assertEqual(self.events("merge-failed"), [])

    def test_no_step_of_a_merge_can_carry_a_request_past_the_deadline(self):
        """Each call `merge_one` makes up to a process launch, in turn, takes
        the clock past the deadline. The run is direct, with the launch and the
        lane's records stubbed and the GitHub CLI calls counted, as in the
        fleet."""
        def merge(stack, slow_call):
            clock, calls, sent = [0.0], [0], []

            def launch(command, **_kwargs):
                verb = command[command.index(real) + 1]
                sent.append((verb, clock[0]))
                err = "" if not stack else lane.STACK_REFUSAL if verb == "pr" else "HTTP 500"
                return subprocess.CompletedProcess(command, int(stack), "", err)

            def on_call(frame, event, _arg):
                if event not in ("call", "c_call") or frame.f_code is launch.__code__:
                    return
                calls[0] += 1
                if calls[0] == slow_call:
                    clock[0] = 301.0

            assessment = lane.Assessment(10, "t", "k", "", True, head=HEAD_A, body="b",
                                         computed="computed", deadline=300.0)
            with mock.patch.object(fleet_github.subprocess, "run", launch), \
                    mock.patch.object(fleet_github.random, "randrange", lambda _n: 0), \
                    mock.patch.object(lane, "record_merge", lambda *_a: None), \
                    mock.patch.object(lane, "record_refusal", lambda *_a: None), \
                    mock.patch.object(lane, "log", lambda _message: None), \
                    mock.patch.object(lane, "time", types.SimpleNamespace(
                        monotonic=lambda: clock[0])):
                sys.setprofile(on_call)
                try:
                    outcome = lane.merge_one(paths, SLUG, assessment, 0, lambda: None)
                finally:
                    sys.setprofile(None)
            return outcome, sent, calls[0]

        with tempfile.TemporaryDirectory() as root, \
                tempfile.TemporaryDirectory() as fleet, \
                mock.patch.object(tempfile, "tempdir", root):
            events = Path(fleet) / "events"
            real = str(Path(fleet) / ("gh.exe" if os.name == "nt" else "gh"))
            Path(real).touch(mode=0o755)
            counted = mock.patch.dict(os.environ, {
                "PATH": fleet, "FLEET_GH_ACCOUNTING": "1", "FLEET_GH_REAL": real,
                "FLEET_GH_LAUNCHER": str(Path(fleet) / "launcher"),
                "FLEET_GH_EVENT_ROOT": str(events)})
            counted.start()
            self.addCleanup(counted.stop)
            paths = types.SimpleNamespace(kill_switch=Path(root) / "absent")
            for stack, requests, end in ((False, ["pr"], "merged"),
                                         (True, ["pr", "api"], "failed")):
                # The first run also imports and compiles what later ones reuse.
                merge(stack, None)
                rmtree(events)
                outcome, sent, total = merge(stack, None)
                self.assertEqual((outcome, [verb for verb, _ in sent]), (end, requests))
                self.assertEqual(len(list(events.rglob("*.json"))), len(requests))
                stale = 0
                for slow_call in range(1, total + 1):
                    outcome, sent, _ = merge(stack, slow_call)
                    self.assertEqual([at for _, at in sent if at > 300], [],
                                     f"stack={stack}: call {slow_call} of {total}")
                    self.assertEqual(outcome, end if len(sent) == len(requests) else "stale")
                    stale += outcome == "stale"
                self.assertGreater(stale, 10 * len(requests))
            self.assertEqual(os.listdir(root), [])

    def test_a_trial_past_the_deadline_is_unread(self):
        self.lease_pair({"docs/agents/mine.md": "y\n"})
        self.lease_state(self.lease_run())
        with mock.patch.dict(os.environ, self.env, clear=True), \
                mock.patch.object(fleet_github, "run", run_stub), \
                contextlib.redirect_stderr(io.StringIO()):
            paths = lane.Paths()
            for left, passes in ((300, True), (-1, False)):
                result, reason, passed = lane.trial_gate(
                    paths, SLUG, 10, self.lease_head, self.lease_tip, take=True,
                    deadline=lane.time.monotonic() + left)
                self.assertEqual(passed, passes, reason)
            self.assertIn("no answer within 300s", reason)
            _, reason, passed = lane.trial_gate(
                paths, SLUG, 10, self.lease_head, self.lease_tip, take=False,
                deadline=lane.time.monotonic() - 1)
        self.assertFalse(passed)
        self.assertIn("trial unread: no answer within 300s", reason)
        self.assertEqual(result["verdict"], "unread")

    def test_an_unread_comparison_refuses_and_alerts_on_the_third(self):
        files = self.lease_pair({"docs/agents/mine.md": "y\n"})
        alert = self.home / ".fleet" / "alerts" / f"suite-freshness-unread-{KEY}"
        for run in range(1, 4):
            self.lease_state(self.lease_run(), files=files, extra={"fail_read": "logs"})
            self.assertIn("suite run not compared with master: Unreadable", self.lease_auto())
            self.assertEqual(alert.exists(), run == 3)
        self.assertIn("HTTP 502", alert.read_text(encoding="utf-8"))
        self.lease_state(self.lease_run(), files=files)
        with mock.patch.object(lane.fleet_trial_merge, "DEFAULT_DEADLINE_SECONDS", 0):
            self.assertIn("TimeoutError", self.lease_auto())
        self.lease_state(self.lease_run(), files=files,
                         extra={"workflow_files": [workflow_file(
                             "fleet-tests.yml", "name: x\non:\n  pull_request:\n")]})
        self.assertIn("declares no covered paths", self.lease_auto())
        self.lease_state(self.lease_run(), files=files)
        self.lease_auto(merged=1)
        self.assertFalse(alert.exists())

    def test_a_missing_run_refuses_only_where_one_is_owed(self):
        files = self.lease_pair({"docs/agents/mine.md": "y\n"})
        self.lease_state(files=files)
        self.assertIn("has no green suite run", self.lease_auto())
        other = {"id": 900, "sha": self.lease_head, "base": self.lease_base,
                 "conclusion": "success", "path": ".github/workflows/fixture-lint.yml"}
        for history, merged in (([workflow_file("fleet-tests.yml", self.SUITE_YML)], 0),
                                ([workflow_file("fixture-lint.yml", "x")], 1)):
            with self.subTest(merged=merged):
                self.lease_state(other, files=files, extra={"history_workflow_files": history})
                self.lease_auto(merged=merged)

    def test_the_trial_gets_what_the_comparison_left_of_the_budget(self):
        files = self.lease_pair({"docs/agents/mine.md": "y\n"})
        self.lease_state(self.lease_run(), files=files)
        take, compare, budgets = (lane.fleet_trial_merge.take_trial,
                                  lane.compare_suite_run, [])

        def slow(*args):
            clock[0] += 100
            budgets.append(args[-1])
            return compare(*args)

        def taken(*args, **kwargs):
            budgets.append(kwargs["deadline_seconds"])
            return take(*args, **kwargs)

        clock, real = [0.0], lane.time.monotonic
        with mock.patch.object(lane.fleet_trial_merge, "take_trial", taken), \
                mock.patch.object(lane, "compare_suite_run", slow), \
                mock.patch.object(lane, "time", mock.Mock(
                    monotonic=lambda: real() + clock[0], sleep=lane.time.sleep)):
            self.lease_auto(merged=1)
        self.assertGreater(budgets[0], 295)
        self.assertLessEqual(budgets[1], 200)
        self.assertGreater(budgets[1], 150)

    def test_a_change_before_the_merge_request_merges_nothing(self):
        files = self.lease_pair({"docs/agents/mine.md": "y\n"})
        post = lane._post_trial_status

        def newer_run():
            self.lease_state(self.lease_run(), self.lease_run(
                id_=805, created_at="2026-10-20T10:00:00Z"), files=files)

        def rerun():
            self.lease_state(self.lease_run(attempt=2), files=files)

        def new_tip():
            self.lease_state(self.lease_run(), files=files, tip=self.lease_id)

        for change, why in ((newer_run, "the green suite run changed"),
                            (rerun, "the green suite run changed"),
                            (new_tip, "trial stale: master moved")):
            with self.subTest(change.__name__):
                def posted(*args, change=change):
                    post(*args)
                    change()
                self.lease_state(self.lease_run(), files=files)
                with mock.patch.object(lane, "_post_trial_status", posted):
                    self.assertIn(f"refused at the merge request: {why}", self.lease_auto())
                rmtree(self.home / ".fleet" / "trial-merge", ignore_errors=True)
                rmtree(self.state_dir / "trial-merge-status", ignore_errors=True)

        # A stack member's asynchronous request is made after a second look.
        gh = lane.gh

        def refused_then_rerun(args, **kwargs):
            answer = gh(args, **kwargs)
            if args[:2] == ["pr", "merge"]:
                self.assertIn(lane.STACK_REFUSAL, answer[2])
                self.lease_state(self.lease_run(attempt=2), files=files, stack=True)
            return answer
        self.lease_state(self.lease_run(), files=files, stack=True)
        with mock.patch.object(lane, "gh", refused_then_rerun):
            self.assertIn("refused at the merge request: the green suite run changed",
                          self.lease_auto())

    def test_a_dry_run_compares_nothing_and_reports_a_comparison_on_record(self):
        self.lease_pair()
        self.lease_state(self.lease_run())
        before = sorted(self.home.rglob("*")), sorted(self.state_dir.rglob("*"))
        dry = self.run_in_process("--dry-run", "--repo", SLUG).stdout
        self.assertIn("suite run not compared with master, trial: not taken", dry)
        self.assertEqual((sorted(self.home.rglob("*")), sorted(self.state_dir.rglob("*"))), before)
        self.lease_auto()
        dry = self.run_in_process("--dry-run", "--repo", SLUG).stdout
        self.assertIn("changed by #6793", dry)
        self.assertIn("0 would merge", dry)

    def test_a_hold_the_owner_has_to_end_is_alerted_until_it_ends(self):
        self.lease_pair()
        records = lane.freshness.Records(self.state_dir, SLUG)
        child = {"11": eligible_pr(11, HEAD_B, labels=["fleet:wip"], base="feat/pr-10")}

        def two_refreshes():
            for old, new in (("1", "2"), ("2", "3")):
                records.intend(10, old, new)
                records.pushed(10)

        def failures():
            for _ in range(3):
                records.failed(10, self.lease_head)

        for name, prepare, pulls, why in (
                ("an open child", lambda: None, child,
                 "refresh the stack together: open child pull request(s) #11"),
                ("a third overlap", two_refreshes, {}, "refreshed 2 times already"),
                ("failed refreshes", failures, {}, "3 refreshes failed")):
            with self.subTest(name):
                prepare()
                self.lease_state(self.lease_run())
                state = self.state()
                state["pulls"].update(pulls)
                self.state_file.write_text(json.dumps(state), encoding="utf-8")
                self.assertIn(f"owner: {why}", self.lease_auto())
                alert = self.freshness_alert()
                self.assertIn(f"PR #10 head={self.lease_head} ", alert)
                self.assertIn(why, alert)
                records.pushes_path(10).unlink(missing_ok=True)
                self.lease_state(self.lease_run())
                self.assertIn("waiting for a refresh by fleet-rebase", self.lease_auto())
                self.assertEqual(self.freshness_alert(), "")
        two_refreshes()
        self.lease_state(self.lease_run(self.lease_tip, 801))
        self.lease_auto(merged=1)
        self.assertFalse(records.pushes_path(10).exists())


SUITE_RUN = 700
TESTED_BASE = "1" * 40
LATER_COMMIT = "2" * 40
SUITE_A = "test_fixture_a.py"
SUITE_B = "test_fixture_b.sh"
SLOW_SUITE = "test_fixture_slow.py"
SUITE_INCIDENT = "<!-- fleet-master-ci workflow=fleet-tests.yml -->\n\nred"
BUILD_INCIDENT = "<!-- fleet-master-ci workflow=engine-tests.yml -->\n\nred"


class MergeHold(AutomergeCase):
    """The merge-only hold, set and lifted by its own tool. The label is spelled
    out: it is what GitHub, the scout and the docs share."""

    LABEL = "fleet:merge-hold"
    CONDITIONS = {
        "merge": ("--after-merge", "#20"), "close": ("--after-close", "#30"),
        "reading": ("--reading", "a frame time"),
        "owner": ("--owner-step", "apply human:baseline-raise")}

    def hold_tool(self, *args, change=None):
        """`fleet-merge-hold <args>` over its own GitHub, whose label state the
        lane's then shows. `change` edits that GitHub first."""
        import fleet_merge_hold
        import lib_merge_hold_gh as gh
        env = {**self.env, **gh.environment(self.dir), "FLEET_MERGE_HOLD_POLL_SECS": "0"}
        env.pop("FLEET_DISPATCH_ID", None)
        key = f"{SLUG}#10"
        with mock.patch.dict(os.environ, env, clear=True), \
                mock.patch.object(fleet_github, "run", gh.run):
            if not Path(env["HOLD_GH_STATE"]).exists():
                gh.save(gh.new_state(**{key: gh.item(head=HEAD_A), f"{SLUG}#20": gh.item(),
                                        f"{SLUG}#30": gh.item(pull=False)}))
            if change:
                held = gh.load()
                change(gh, held)
                gh.save(held)
            before = len(gh.writes())
            status, _, err = gh.tool(fleet_merge_hold, *args)
            row = gh.load()["items"][key]
            wrote = len(gh.writes()) - before
        self.set_label(*(name for name in row["labels"] if fleet_merge_hold.is_hold(name)),
                       hold_comments=row["comments"])
        return status, err, wrote

    def set_label(self, *held, **comments):
        """Make `held` the hold labels the lane reads, and `hold_comments` the
        comment list behind them."""
        state = self.state()
        state["pulls"]["10"].update(comments)
        labels = state["pulls"]["10"]["labels"]
        labels[:] = [name for name in labels if not name.startswith(self.LABEL)] + [*held]
        self.state_file.write_text(json.dumps(state), encoding="utf-8")

    def lane_pass(self):
        result = self.run_in_process("--auto", "--repo", SLUG)
        self.assertEqual(result.returncode, 0, result.stderr)
        return self.state().get("merges", 0), result.stderr

    def release(self, kind):
        def meet(gh, state):
            state["items"][f"{SLUG}#20"].update(state="closed", merged_at=gh.STAMP)
            state["items"][f"{SLUG}#30"]["state"] = "closed"
            if kind == "reading":
                gh.comment(state, f"{SLUG}#10", "Frame time: 4 ms.")
        if kind == "reading":
            status, err, _ = self.hold_tool("reading", "10", "--evidence", "102",
                                            "--head", HEAD_A, change=meet)
            self.assertEqual(status, 0, err)
            meet = None
        done = ("--owner-done",) if kind == "owner" else ()
        status, err, _ = self.hold_tool("release", "10", *done, change=meet)
        self.assertEqual(status, 0, err)

    def test_a_merge_hold_of_each_kind_makes_no_merge_call_then_merges_once(self):
        for kind, condition in self.CONDITIONS.items():
            with self.subTest(kind=kind):
                self.tearDown()
                self.setUp()
                status, err, _ = self.hold_tool("set", "10", "--reason", "it goes second",
                                                *condition)
                self.assertEqual(status, 0, err)
                self.assert_refused(f"blocked by label {self.LABEL}")
                self.assertEqual(self.gh_calls(ASYNC_PUT), [])
                self.release(kind)
                self.assertEqual(self.lane_pass()[0], 1)
                self.assertEqual(self.lane_pass()[0], 1)

    def test_a_merge_hold_put_back_by_hand_is_judged_by_its_record_again(self):
        key = f"{SLUG}#10"
        for kind, condition in self.CONDITIONS.items():
            with self.subTest(kind=kind):
                self.tearDown()
                self.setUp()
                self.assertEqual(self.hold_tool("set", "10", "--reason", "it goes second",
                                                *condition)[0], 0)
                first, = self.hold_labels()
                self.release(kind)
                if kind == "reading":
                    bound, = self.hold_labels()
                    self.hold_tool("show", "10",
                                   change=lambda gh, state, bound=bound: gh.put_back(
                                       state, key, bound))
                    self.assertEqual(self.hold_labels(), [bound])
                else:
                    self.hold_tool("show", "10",
                                   change=lambda gh, state, first=first: gh.label_on(
                                       state, key, first))
                    self.assert_refused(f"blocked by label {first}")
                    done = ("--owner-done",) if kind == "owner" else ()
                    self.assertEqual(self.hold_tool("release", "10", *done)[0], 0)
                    self.assertEqual(self.hold_labels(), [])
                self.assertEqual(self.lane_pass()[0], 1)

    def hold_labels(self):
        return [name for name in self.state()["pulls"]["10"]["labels"]
                if name.startswith(self.LABEL)]

    def permit(self, on=True, graded_with=None, also=()):
        """Put the owner's baseline label on PR #10 or take it off, beside a
        baseline answer graded with it on or off, and the labels `also`."""
        state = self.state()
        pull = state["pulls"]["10"]
        pull["labels"][:] = [name for name in pull["labels"]
                             if name not in (PERMIT, "human:hold")] + [PERMIT] * on + [*also]
        pull["baseline_status"] = graded(on if graded_with is None else graded_with)
        self.state_file.write_text(json.dumps(state), encoding="utf-8")

    def owner_hold(self):
        """Hold PR #10 for the owner's baseline label: `(label, hold_comments)`."""
        status, err, _ = self.hold_tool("set", "10", "--reason", "a baseline moves",
                                        *self.CONDITIONS["owner"])
        self.assertEqual(status, 0, err)
        label, = self.hold_labels()
        return label, self.state()["pulls"]["10"]["hold_comments"]

    def test_the_owners_label_merges_through_the_hold_it_meets_and_no_other(self):
        """The hold's record is the proof. Reconcile takes the label off later,
        and the merge does not wait for that."""
        held, comments = self.owner_hold()
        self.assert_refused(f"blocked by label {held}")
        self.permit(graded_with=False)
        self.assert_refused("label input changed")
        self.permit()
        reading = {**self.with_record(comments, "kind", "reading")[0],
                   "id": comments[0]["id"] + 1000}
        beside = f"{self.LABEL}-{reading['id']}"
        for case, labels, behind, says in (
                ("another owner step", [held],
                 self.with_record(comments, "what", "Decide when to merge"),
                 f"blocked by label {held}"),
                ("a reading under the same number", [held],
                 self.with_record(comments, "kind", "reading"), f"blocked by label {held}"),
                ("no record", [held], [], f"blocked by label {held}"),
                ("a second hold that waits", [held, beside], [*comments, reading],
                 f"blocked by label {beside}")):
            with self.subTest(case=case):
                self.set_label(*labels, hold_comments=behind)
                self.assert_refused(says)
        self.set_label(held, hold_comments=comments)
        self.edit_state(fail_read="hold_comments")
        self.assert_refused("the merge hold is unreadable")
        self.edit_state(fail_read=None)
        self.permit(also=["human:hold"])
        self.assert_refused("blocked by label human:hold")
        self.permit()
        self.assertEqual(self.gh_calls("pr merge") + self.gh_calls(ASYNC_PUT), [])
        self.assertEqual(self.lane_pass()[0], 1)
        self.assertEqual(self.hold_labels(), [held])
        self.assertEqual(self.lane_pass()[0], 1)

    def test_a_hold_the_owners_label_met_is_proven_again_at_the_request(self):
        """The label or the record can go between the assessment and the request."""
        held, comments = self.owner_hold()
        self.permit()
        refusal = lane.stale_trial_refusal
        for case, change, says in (
                ("the label goes", lambda: self.permit(False, graded_with=True),
                 f"{PERMIT} was removed after baseline-edits was read"),
                ("the record names another step", lambda: self.set_label(
                    held, hold_comments=self.with_record(comments, "what", "Decide it")),
                 f"blocked by label {held}")):
            with self.subTest(case=case):
                def late(*args, change=change):
                    result = refusal(*args)
                    change()
                    return result
                with mock.patch.object(lane, "stale_trial_refusal", late):
                    merges, err = self.lane_pass()
                self.assertEqual(merges, 0)
                self.assertEqual(self.gh_calls("pr merge") + self.gh_calls(ASYNC_PUT), [])
                self.assertIn(f"refused at the merge request: {says}", err)
                self.permit()
                self.set_label(held, hold_comments=comments)
        self.assertEqual(self.lane_pass()[0], 1)

    def test_a_merge_hold_without_one_condition_is_refused_with_no_writes(self):
        why = ("--reason", "it goes second")
        for args in (why, (*why, "--owner-step", " "), self.CONDITIONS["owner"],
                     (*why, *self.CONDITIONS["merge"], *self.CONDITIONS["close"])):
            with self.subTest(args=args):
                status, err, wrote = self.hold_tool("set", "10", *args)
                self.assertNotEqual(status, 0)
                self.assertEqual(wrote, 0, err)
        self.assertEqual(self.lane_pass()[0], 1)

    def test_a_merge_hold_set_during_a_release_blocks_though_no_read_shows_its_record(self):
        """The second session's record is on GitHub, and the comment list still
        answers from before it."""
        status, err, _ = self.hold_tool("set", "10", "--reason", "it goes second",
                                        *self.CONDITIONS["merge"])
        self.assertEqual(status, 0, err)

        def second(gh, state):
            key = f"{SLUG}#10"
            state["items"][f"{SLUG}#20"].update(state="closed", merged_at=gh.STAMP)
            gh.lag(state, key)
            record = {"v": 1, "kind": "close", "repo": SLUG, "number": 30, "reason": "newer"}
            number = gh.comment(state, key, f"<!-- fleet-merge-hold {json.dumps(record)} -->")
            gh.label_on(state, key, f"{self.LABEL}-{number}")
        status, err, _ = self.hold_tool("release", "10", change=second)
        self.assertEqual(status, 0, err)
        held = self.hold_labels()
        self.assertEqual(len(held), 1)
        self.assert_refused(f"blocked by label {held[0]}")
        self.assertEqual(self.gh_calls("pr merge") + self.gh_calls(ASYNC_PUT), [])

    def test_a_push_right_before_a_read_hold_comes_off_needs_a_reading_of_its_own(self):
        """The reading is of HEAD_A, and HEAD_B is the head from right before
        the first removal of a label on."""
        import lib_merge_hold_gh as gh
        status, err, _ = self.hold_tool("set", "10", "--reason", "it goes second",
                                        *self.CONDITIONS["reading"])
        self.assertEqual(status, 0, err)
        run, pushed = gh.run, []

        def push_then_run(args, *rest, **kwargs):
            if "DELETE" in args and not pushed:
                pushed.append(args)
                state = gh.load()
                state["items"][f"{SLUG}#10"]["head"] = HEAD_B
                gh.save(state)
            return run(args, *rest, **kwargs)

        with mock.patch.object(gh, "run", push_then_run):
            self.release("reading")
        self.assertEqual(len(pushed), 1)
        held, comments = self.hold_labels(), self.state()["pulls"]["10"]["hold_comments"]
        self.set_state({"10": eligible_pr(10, HEAD_B, labels=["fleet:approved", *held])})
        self.set_label(*held, hold_comments=comments)
        self.assert_refused(f"blocked by label {self.LABEL}")
        self.assertEqual(self.gh_calls("pr merge") + self.gh_calls(ASYNC_PUT), [])
        status, err, _ = self.hold_tool("reading", "10", "--evidence", "102", "--head", HEAD_B)
        self.assertEqual(status, 0, err)
        self.assert_refused(f"blocked by label {self.LABEL}")
        status, err, _ = self.hold_tool("release", "10")
        self.assertEqual(status, 0, err)
        self.assertEqual(self.lane_pass()[0], 1)

    def test_a_merge_hold_released_for_another_head_refuses_the_request(self):
        """A push and its reading land between the assessment and the request:
        the labels then admit HEAD_B, and the request would pin HEAD_A."""
        refusal = lane.stale_trial_refusal

        def released_for_the_next_head(*args):
            result = refusal(*args)
            self.set_label(f"{self.LABEL}-7.{HEAD_B[:12]}")
            return result

        with mock.patch.object(lane, "stale_trial_refusal", released_for_the_next_head):
            self.assert_no_merge_while_held()
        self.set_label()
        self.assertEqual(self.lane_pass()[0], 1)

    @staticmethod
    def with_record(comments, field, value):
        """`comments` with one field of the hold's record set to `value`."""
        import fleet_merge_hold
        marker = json.dumps(fleet_merge_hold.parse_record(comments[0]), sort_keys=True)
        body = comments[0]["body"]
        assert marker in body
        bad = json.dumps({**json.loads(marker), field: value}, sort_keys=True)
        return [{**comments[0], "body": body.replace(marker, bad)}, *comments[1:]]

    @staticmethod
    def with_receipt(comments, field, value):
        """`comments` with one field of the posted receipt set to `value`."""
        import fleet_merge_hold
        changed = []
        for row in comments:
            receipt = fleet_merge_hold.parse_receipt(row)
            changed.append(row if receipt is None else {
                **row, "body": fleet_merge_hold.receipt_body({**receipt, field: value}, "x")})
        assert changed != comments
        return changed

    def bound_labels(self):
        """What a hold label bound to HEAD_A can have behind it that is no
        proof: `(label, hold_comments), ((case, hold_comments, says), ...)`."""
        import lib_merge_hold_gh as gh
        self.assertEqual(self.hold_tool("set", "10", "--reason", "it goes second",
                                        *self.CONDITIONS["reading"])[0], 0)
        self.release("reading")
        label, = self.hold_labels()
        comments = self.state()["pulls"]["10"]["hold_comments"]
        owner = [{**comments[0], "body": comments[0]["body"].replace(
            '"kind": "reading"', '"kind": "owner"')}, *comments[1:]]
        self.assertNotEqual(owner, comments)
        return (label, comments), (
            ("nothing", [], "has no record"),
            ("no receipt", comments[:1], "no reading is posted"),
            ("no evidence", [comments[0], *comments[2:]], "names evidence"),
            *((f"receipt {field} {value!r}", self.with_receipt(comments, field, value),
               "no reading is posted")
              for field, values in gh.MALFORMED_RECEIPT.items() for value in values),
            *((f"record {field} {value!r}", self.with_record(comments, field, value),
               "has no record")
              for field, values in gh.MALFORMED_WORDS.items() for value in values),
            ("an owner step", owner, "has no record"))

    def test_a_bound_merge_hold_without_its_proof_makes_no_merge_call(self):
        """At the assessment, and when the proof goes right after it."""
        (label, comments), cases = self.bound_labels()
        for case, bad_comments, says in cases:
            with self.subTest(case=case):
                self.set_label(label, hold_comments=bad_comments)
                refused = self.assert_refused(f"blocked by label {label}: ")
                self.assertIn(says, refused.stderr)
                self.set_label(label, hold_comments=comments)
                refusal = lane.stale_trial_refusal

                def spoil(*args, refusal=refusal, bad=bad_comments):
                    result = refusal(*args)
                    self.set_label(label, hold_comments=bad)
                    return result
                with mock.patch.object(lane, "stale_trial_refusal", spoil):
                    merges, err = self.lane_pass()
                self.assertEqual(merges, 0)
                self.assertIn(f"refused at the merge request: blocked by label {label}: ", err)
                self.assertIn(says, err)
        self.set_label(label, hold_comments=comments)
        self.edit_state(fail_read="hold_comments")
        self.assert_refused("the merge hold is unreadable")
        self.edit_state(fail_read=None)
        self.assertEqual(self.gh_calls("pr merge") + self.gh_calls(ASYNC_PUT), [])
        self.assertEqual(self.lane_pass()[0], 1)

    def edit_state(self, **fields):
        self.state_file.write_text(json.dumps({**self.state(), **fields}), encoding="utf-8")

    def test_a_merge_hold_set_while_the_proof_is_read_refuses_the_merge(self):
        (label, _), _ = self.bound_labels()
        hold_refusal, calls = lane.hold_refusal, []

        def set_another(*args):
            result = hold_refusal(*args)
            calls.append(result)
            if len(calls) == 2:
                self.set_label(label, f"{self.LABEL}-7")
            return result
        self.write_conf("FLEET_AUTOMERGE_CLASSES=rebless\nFLEET_AUTOMERGE_TRIAL=off\n")
        with mock.patch.object(lane, "hold_refusal", set_another):
            self.assert_no_merge_while_held()
        self.assertEqual(calls, [None, None])

    def test_a_merge_hold_added_during_the_trial_refuses_the_merge(self):
        trial_gate = lane.trial_gate

        def hold_after_the_trial(*args, **kwargs):
            result = trial_gate(*args, **kwargs)
            if kwargs.get("take"):
                self.set_label(f"{self.LABEL}-7")
            return result

        with mock.patch.object(lane, "trial_gate", hold_after_the_trial):
            self.assert_no_merge_while_held()
        self.set_label()
        self.assertEqual(self.lane_pass()[0], 1)

    def test_a_merge_hold_added_after_the_assessment_refuses_the_merge(self):
        """With trials on the hold arrives after the second assessment too."""
        for trial in ("on", "off"):
            with self.subTest(trial=trial):
                self.tearDown()
                self.setUp()
                self.write_conf(f"FLEET_AUTOMERGE_CLASSES=rebless\nFLEET_AUTOMERGE_TRIAL={trial}\n")
                refusal = lane.stale_trial_refusal

                def hold_after_it(*args, refusal=refusal):
                    result = refusal(*args)
                    self.set_label(f"{self.LABEL}-7")
                    return result

                with mock.patch.object(lane, "stale_trial_refusal", hold_after_it):
                    self.assert_no_merge_while_held()
                self.set_label()
                self.assertEqual(self.lane_pass()[0], 1)

    def test_labels_that_cannot_be_read_at_the_request_refuse_it(self):
        gh_json = lane.gh_json
        whole = {"repository": {"pullRequest": {"labels": {"totalCount": 1, "nodes": [
            {"name": "fleet:approved"}]}}, "ref": {"target": {"oid": MASTER_TIP}}}}
        cut = json.loads(json.dumps(whole))
        cut["repository"]["pullRequest"]["labels"]["totalCount"] = 101
        for trial, answer, says in (("off", None, "HTTP 502"), ("on", None, "HTTP 502"),
                                    ("on", cut, "only 1 of 101 labels were listed"),
                                    ("on", {"repository": None}, "")):
            def answered(args, answer=answer, **kwargs):
                if args[-1] != "labels" and "asked=false" not in args:
                    return gh_json(args, **kwargs)
                if answer is None:
                    raise lane.GhError("HTTP 502")
                return {"data": answer}

            with self.subTest(trial=trial, says=says):
                self.write_conf(f"FLEET_AUTOMERGE_CLASSES=rebless\nFLEET_AUTOMERGE_TRIAL={trial}\n")
                with mock.patch.object(lane, "gh_json", answered):
                    merges, err = self.lane_pass()
                self.assertEqual((merges, self.gh_calls("pr merge")), (0, []))
                self.assertIn(f"refused at the merge request: unreadable: {says}", err)

    def assert_no_merge_while_held(self):
        """A pass during which a hold arrives makes no merge request."""
        merges, err = self.lane_pass()
        self.assertEqual(merges, 0)
        self.assertEqual(self.gh_calls("pr merge") + self.gh_calls(ASYNC_PUT), [])
        self.assertIn(f"refused at the merge request: blocked by label {self.LABEL}-7", err)

    def test_a_released_merge_hold_leaves_every_other_gate(self):
        for labels, says in ((["fleet:approved", "human:hold"], "blocked by label human:hold"),
                             (["fleet:approved", "fleet:needs-fix"], "blocked by label")):
            with self.subTest(labels=labels):
                self.tearDown()
                self.setUp()
                self.set_state({"10": eligible_pr(10, HEAD_A, labels=[*labels, self.LABEL])})
                self.lane_pass()
                self.set_label()
                merges, err = self.lane_pass()
                self.assertEqual(merges, 0)
                self.assertIn(says, err)


class SuiteCase(AutomergeCase):
    """Fixtures for heads and trials that name failed suites."""

    TIER = [SUITE_A, SUITE_B, "test_fixture_c.py"]

    def setUp(self):
        """The suite incident is a real tracker over the stub's state, where a
        tracker body outside `master_red` is a closed incident: `told` lists
        each write as `(issue, commit, suites)`, and one that names a suite in
        `undeliverable` fails."""
        super().setUp()
        self.told, self.undeliverable, notes = [], set(), []
        ci, owner = lane.fleet_master_ci, {"login": "jakildev", "type": "User"}

        def trackers(_workflow):
            state = self.state()
            return [{"number": int(n), "user": owner, "body": body,
                     "state": "open" if int(n) in state.get("master_red", []) else "closed"}
                    for n, body in sorted(state.get("tracker_bodies", {}).items())]

        def send_body(args, text, _git_root):
            (row,) = ci._event_rows({"body": text}, [])
            if self.undeliverable & set(row["failed_suites"]):
                raise ci.MasterCiError("no answer")
            if args[1] == "create":
                number = 900 + len(self.state().get("tracker_bodies", {}))
                self.open_incident(number, text)
            else:
                number = int(args[2])
                notes.append((number, {"body": text, "user": owner}))
            self.told.append((number, row["id"], row["failed_suites"]))
            return mock.Mock(stdout=f"https://github.com/{SLUG}/issues/{number}\n")

        def comments(number):
            return [note for issue, note in notes if issue == number]

        for name, stub in (("_trackers", trackers), ("_comments", comments),
                           ("_send_body", send_body)):
            patch = mock.patch.object(ci, name, stub)
            patch.start()
            self.addCleanup(patch.stop)

    def open_incident(self, number=None, body=SUITE_INCIDENT):
        """Close every open incident, then open `number` if there is one."""
        state = self.state()
        state["master_red"] = [number] if number else []
        if number:
            state.setdefault("tracker_bodies", {})[str(number)] = body
        self.state_file.write_text(json.dumps(state), encoding="utf-8")

    def trial(self, failed=(), suites=None, **readings):
        """The tier fails `failed` on every trial tree. `suites` maps a commit,
        or `head:tip`, to the host's one-suite readings there."""
        self.trial_fixture.write_text(json.dumps({
            "default": {"verdict": "red" if failed else "green", "tree": "7" * 40,
                        "suites": self.TIER, "failed_suites": sorted(failed),
                        "elapsed_seconds": 2, **readings},
            "suites": suites or {}}), encoding="utf-8")

    def red_head(self, number=10, head=HEAD_A, checks=(), **over):
        """An approved head whose one failed workflow run is the suite run."""
        url = f"https://github.com/{SLUG}/actions/runs/{SUITE_RUN}/job/"
        rollup = [{"__typename": "CheckRun", "name": "fleet-tests", "workflowName": "Fleet Tests",
                   "status": "COMPLETED", "conclusion": "FAILURE", "detailsUrl": url + "1"}]
        status = {"__typename": "StatusContext", "context": "all-checks", "state": "FAILURE"}
        fields = {
            "rollup": [dict(x) for x in GREEN] + rollup + [status],
            "statuses": [BASELINE_ROW, {**STALE, "state": "failure"}],
            "check_runs": [check_run(1, "closes-lint"),
                           check_run(2, "fleet-tests", "failure", suite=7), *checks],
            "workflow_runs": [workflow_run(10, "fixture-lint"),
                              workflow_run(SUITE_RUN, "fleet-tests", "failure", suite=7)],
        }
        fields.update(over)
        return eligible_pr(number, head, **fields)

    def head_run(self, failed=f"{SUITE_A}@11 {SUITE_B}@22", **over):
        return {"id": SUITE_RUN, "sha": HEAD_A, "base": TESTED_BASE, "conclusion": "failure",
                "failed": failed, **over}

    def master_run(self, sha=TESTED_BASE, conclusion="failure",
                   failed=f"{SUITE_A}@33 {SUITE_B}@44", id_=600):
        return {"id": id_, "sha": sha, "conclusion": conclusion, "failed": failed}

    def set_heads(self, pulls, *suite_runs, **extra):
        self.gh_log.write_text("")
        self.set_state(pulls, **{"workflow_files": ComputedAllChecks.FILES,
                                 "suite_runs": list(suite_runs), **extra})

    def auto(self):
        result = self.run_in_process("--auto", "--repo", SLUG)
        self.assertEqual(result.returncode, 0, result.stderr)
        return result.stderr

    def auto_with_change_after_the_trial(self, change):
        """Run once, calling `change` right after the trial's status is posted."""
        post = lane._post_trial_status

        def posted(*args):
            post(*args)
            change()

        with mock.patch.object(lane, "_post_trial_status", posted):
            return self.auto()

    def auto_with_change_at_the_stack_refusal(self, change):
        """Run once, calling `change` right after GitHub refuses the
        synchronous merge of a stack member. The calls logged so far are kept."""
        gh = lane.gh

        def answered(args, **kwargs):
            rc, out, err = gh(args, **kwargs)
            if args[:2] == ["pr", "merge"]:
                self.assertIn(lane.STACK_REFUSAL, err)
                calls = self.gh_log.read_text()
                change()
                self.gh_log.write_text(calls)
            return rc, out, err

        with mock.patch.object(lane, "gh", answered):
            return self.auto()

    def assert_stale(self, err, merge_calls, reason):
        """The run merged nothing and counted no refusal by GitHub."""
        self.assertIn(f"PR #10: refused at the merge request: {reason}", err)
        self.assertEqual(len(self.gh_calls("pr merge")), merge_calls)
        self.assertEqual(self.gh_calls("api -X PUT"), [])
        for event in ("merge", "merge-pending", "merge-failed"):
            self.assertEqual(self.events(event), [])

    def trials_taken(self):
        """The head-on-tip trials recorded, one index file per tried pair."""
        return sorted(path.name for path in
                      (self.home / ".fleet" / "trial-merge").glob("*/*.json"))

    def refused(self, *fragments):
        err = self.auto()
        for fragment in fragments:
            self.assertIn(fragment, err)
        self.assertEqual(self.events("merge"), [])
        self.assertEqual(self.gh_calls("pr merge"), [])
        return err


class SupersededSuiteRun(SuiteCase):
    """A failed suite run is no refusal when its base explains every failure
    and the trial tree has none of them."""

    TODAY = "PR #10: refused: check fleet-tests is COMPLETED/FAILURE"

    def perf_control_red(self, child=False, own=False):
        workflows = ROOT.parents[1] / ".github/workflows"
        gate = (workflows / "perf-gate.yml").read_text()
        if "scripts/tests/run_all.sh scripts/perf" in gate:
            workflow, suite = "perf-gate", "test_repeat_profile.py"
        else:
            (workflow,) = [path.stem for path in workflows.glob("*.yml")
                           if "bash scripts/fleet/tests/run_all.sh" in path.read_text()]
            (suite,) = [path.name for path in (ROOT / "tests").glob("test_*.py")
                        if re.search(r"^from fleet_test_subjects import PERF_CONTROLS",
                                     path.read_text(encoding="utf-8"), re.M)]

        parent = self.red_head(stack=child, head_branch="perf-parent")
        parent["rollup"][-2].update(name=workflow, workflowName=workflow.replace("-", " ").title())
        parent["check_runs"][1]["name"] = workflow
        parent["workflow_runs"][1] = workflow_run(SUITE_RUN, workflow, "failure", suite=7)
        pulls = {"10": parent}
        if child:
            pulls["11"] = eligible_pr(11, HEAD_B, base=parent["head_branch"])
        view = {"number": 10, "headRefName": parent["head_branch"], "baseRefName": parent["base"],
                "labels": parent["labels"], "mergeable": parent["mergeable"], "headRefOid": HEAD_A}
        children = [{"number": 11, "baseRefName": pulls["11"]["base"]}] if child else []
        commit = {"sha": HEAD_A, "parents": [HEAD_B, TESTED_BASE]}
        compare = {"status": "ahead", "commits": [commit]}
        reader = lane.fleet_gate_reader
        with mock.patch.object(reader, "gh_api", return_value=compare):
            result = reader.classify_pr(reader.GateReader(SLUG), view, children)
        self.assertEqual(result["reason"], "open child" if child else "merge commit in range")

        self.trial(suites={f"{HEAD_A}:{MASTER_TIP}": {suite: "pass"}})
        base = (self.master_run(conclusion="success", failed=None) if own
                else self.master_run(failed=f"{suite}@42"))
        self.set_heads(pulls, self.head_run(failed=f"{suite}@42"), base)
        if own:
            self.refused("its base 111111111 does not fail " + suite)
            self.assertEqual(self.trials_taken(), [])
            return
        with mock.patch.object(subprocess, "Popen", wraps=subprocess.Popen) as calls:
            err = self.auto()
        for call in calls.call_args_list:
            self.assertNotIn("push", call.args[0])
        self.assertEqual(len(self.events("merge")), 1, err)
        (merge,) = self.events("merge")
        self.assertEqual((merge["pr"], merge["head"]), (10, HEAD_A))
        self.assertEqual(merge["superseded_run"], {
            "run": SUITE_RUN, "attempt": 1, "suites": [suite],
            "base": TESTED_BASE, "base_reading": "hosted run 600"})
        for command in ("pr close", "pr reopen", "pr update-branch"):
            self.assertEqual(self.gh_calls(command), [])
        if child:
            self.assertEqual(self.state()["pulls"]["11"]["state"], "OPEN")

    def test_perf_control_red_on_a_merge_commit(self):
        self.perf_control_red()

    def test_perf_control_red_with_an_open_child(self):
        self.perf_control_red(child=True)

    def test_perf_control_green_at_base_refuses_without_trial(self):
        self.perf_control_red(own=True)

    def test_a_stack_bottom_red_from_its_base_merges_with_seven_open_children(self):
        parent = self.red_head(stack=True, head_branch="stack-parent")
        children = {str(n): eligible_pr(n, f"{n:040d}", base=parent["head_branch"])
                    for n in range(11, 18)}
        self.trial()
        self.set_heads({"10": parent, **children}, self.head_run(), self.master_run())
        with mock.patch.dict(os.environ, self.env, clear=True), \
                mock.patch.object(fleet_github, "run", run_stub):
            view = lane.gh_json(["pr", "view", "10", "--repo", SLUG, "--json", "headRefName"])
            self.assertEqual(lane.open_children(SLUG, view["headRefName"]), list(range(11, 18)))
        self.auto()
        (merge,) = self.events("merge")
        self.assertEqual((merge["pr"], merge["head"]), (10, HEAD_A))
        self.assertEqual(merge["superseded_run"], {
            "run": SUITE_RUN, "attempt": 1, "suites": [SUITE_A, SUITE_B],
            "base": TESTED_BASE, "base_reading": "hosted run 600"})
        self.assertEqual(merge["trial_tree"], "7" * 40)
        self.assertNotIn("merged_through", merge)
        (comment,) = self.state()["pulls"]["10"]["comments"]
        self.assertIn(f"checks green but for suite run {SUITE_RUN}, superseded: its base "
                      f"111111111 fails {SUITE_A}, {SUITE_B} too (hosted run 600), "
                      "trial tree 777777777 passes, hold 0s", comment)
        self.assertEqual({n: rec["state"] for n, rec in self.state()["pulls"].items()
                          if n != "10"}, dict.fromkeys(children, "OPEN"))

    def cancelled_base(self, readings, **extra):
        """The base's own master run was cancelled and a later one is red."""
        self.trial(suites={TESTED_BASE: readings})
        self.set_heads({"10": self.red_head()}, self.head_run(),
                       self.master_run(conclusion="cancelled", failed=None),
                       self.master_run(sha=LATER_COMMIT, id_=601),
                       later_commits=[LATER_COMMIT], **extra)
        with mock.patch.dict(os.environ, self.env, clear=True), \
                mock.patch.object(fleet_github, "run", run_stub):
            state, run = lane.fleet_gate_reader.GateReader(SLUG).base_reading(
                lane.SUITE_WORKFLOW_PATH, TESTED_BASE)
        self.assertEqual((state, run["id"]), ("read", 601))

    def test_a_base_with_no_hosted_reading_is_read_on_the_host(self):
        self.cancelled_base({SUITE_A: "fail", SUITE_B: "fail"})
        self.auto()
        (merge,) = self.events("merge")
        self.assertEqual(merge["superseded_run"]["base_reading"], "host reading")
        self.assertEqual(merge["superseded_run"]["base"], TESTED_BASE)

    def test_a_suite_the_base_passes_is_the_heads_own_and_takes_no_trial(self):
        self.trial()
        for name, master in (("a red base without it", self.master_run(failed=f"{SUITE_B}@44")),
                             ("a green base", self.master_run(conclusion="success", failed=None))):
            with self.subTest(name):
                self.set_heads({"10": self.red_head()}, self.head_run(), master)
                self.refused(self.TODAY, "its base 111111111 does not fail " + SUITE_A,
                             "(hosted run 600)")
                self.assertEqual(self.trials_taken(), [])

    def test_a_red_run_after_the_base_does_not_vouch_for_the_base(self):
        self.cancelled_base({SUITE_A: "pass", SUITE_B: "fail"})
        self.refused(self.TODAY, f"does not fail {SUITE_A} (host reading)")
        self.assertEqual(self.trials_taken(), [])

    def test_an_unread_or_missing_suite_at_the_base_refuses(self):
        self.cancelled_base({SUITE_A: "fail"})
        self.refused(f"host suite reading: no usable reading of {SUITE_B}")
        self.cancelled_base({SUITE_A: "fail", SUITE_B: "absent"})
        self.refused(self.TODAY, f"does not fail {SUITE_B}")
        self.assertEqual(self.trials_taken(), [])

    def test_any_other_check_short_of_green_refuses(self):
        others = {
            "a second failure": {**GREEN[0], "conclusion": "FAILURE"},
            "a running check": {**GREEN[0], "status": "IN_PROGRESS", "conclusion": None},
            "a red status": {"__typename": "StatusContext", "context": "x", "state": "FAILURE"},
            "another job of the run": {**GREEN[0], "name": "changes", "conclusion": "FAILURE",
                                       "detailsUrl": f"https://x/actions/runs/{SUITE_RUN}/job/3"},
            "an older failed suite run": {**GREEN[0], "name": "fleet-tests",
                                          "conclusion": "FAILURE",
                                          "detailsUrl": "https://x/actions/runs/699/job/3"},
        }
        self.trial()
        for name, entry in others.items():
            with self.subTest(name):
                pr = self.red_head()
                pr["rollup"].append(entry)
                self.set_heads({"10": pr}, self.head_run(), self.master_run())
                self.refused("PR #10: refused: ")
                self.assertEqual(self.trials_taken(), [])

    def test_a_run_whose_suite_list_cannot_be_trusted_refuses(self):
        cases = {
            "no annotation": (self.head_run(failed=None), "no well-formed list"),
            "malformed": (self.head_run(failed=f"{SUITE_A}@11 <b>"), "no well-formed list"),
            "cut short": (self.head_run(failed=f"{SUITE_A}@host-worktree-mutation"),
                          "stopped before it read every suite"),
            "a check no host runs": (self.head_run(failed=f"{SUITE_A}@undeclared-read-5"),
                                     f"{SUITE_A} opened undeclared files"),
        }
        self.trial()
        for name, (run, why) in cases.items():
            with self.subTest(name):
                self.set_heads({"10": self.red_head()}, run, self.master_run())
                self.refused(self.TODAY, why)
        newer = self.head_run(id=701, conclusion=None, created_at="2026-10-20T10:00:00Z")
        self.set_heads({"10": self.red_head()}, self.head_run(), newer, self.master_run())
        self.refused(self.TODAY, "is not the head's newest fleet-tests.yml run")
        self.set_heads({"10": self.red_head()}, self.head_run(),
                       self.master_run(failed=None))
        self.refused(self.TODAY, "hosted run 600 at the base has no well-formed list")
        self.assertEqual(self.trials_taken(), [])

    def test_a_trial_that_still_fails_a_named_suite_refuses(self):
        self.trial(failed=[SUITE_A], suites={MASTER_TIP: {SUITE_A: "pass"}})
        self.set_heads({"10": self.red_head()}, self.head_run(), self.master_run())
        self.refused(f"trial red: {SUITE_A}")

    def test_a_named_suite_outside_the_tier_is_added_to_the_trial(self):
        pair = f"{HEAD_A}:{MASTER_TIP}"
        for value, fragment in (("fail", f"trial red: {SLOW_SUITE}"),
                                ("absent", f"trial unread: {SLOW_SUITE} is not in the trial tree"),
                                (None, "trial unread: host suite reading"),
                                ("pass", "")):
            with self.subTest(value=value):
                self.trial(suites={pair: {SLOW_SUITE: value}, MASTER_TIP: {SLOW_SUITE: "pass"}})
                self.set_heads({"10": self.red_head()}, self.head_run(failed=f"{SLOW_SUITE}@1"),
                               self.master_run(failed=f"{SLOW_SUITE}@2"))
                if fragment:
                    self.refused(fragment)
                    for record in (self.home / ".fleet" / "trial-merge").glob("*/suites/*"):
                        record.unlink()
                else:
                    self.auto()
                    self.assertEqual(len(self.events("merge")), 1)

    def test_a_named_suite_the_trial_skips_refuses(self):
        pair = f"{HEAD_A}:{MASTER_TIP}"
        skipped = {pair: {SLOW_SUITE: "skip", SUITE_A: "skip"}}
        for name, suite, readings in (("outside the tier", SLOW_SUITE, {}),
                                      ("in the tier", SUITE_A, {"skipped_suites": [SUITE_A]})):
            with self.subTest(name):
                self.trial(suites=skipped, **readings)
                self.set_heads({"10": self.red_head()}, self.head_run(failed=f"{suite}@1"),
                               self.master_run(failed=f"{suite}@2"))
                self.refused(f"trial unread: {suite} is skipped on the trial tree")

    def test_a_suite_the_base_skips_is_the_heads_own(self):
        self.cancelled_base({SUITE_A: "fail", SUITE_B: "skip"})
        self.refused(self.TODAY, f"does not fail {SUITE_B} (host reading)")
        self.assertEqual(self.trials_taken(), [])

    UNCOVERED = "engine/fixture.txt"

    def held_for_a_suite_run(self, *runs, files=(TrialMergeGate.WRAP,), **over):
        """A change to `files` whose newest suite run fails as its base does."""
        self.write_conf("FLEET_AUTOMERGE_CLASSES=all\n")
        self.trial()
        self.set_heads(
            {"10": self.red_head(files=list(files), **over)}, *runs, self.head_run(),
            self.master_run(), workflow_files=[*ComputedAllChecks.FILES, workflow_file(
                "fleet-tests.yml", TrialMergeGate.SUITE_YML)])

    def test_a_held_pull_request_needs_its_own_green_run(self):
        records = lane.freshness.Records(self.state_dir, SLUG)
        for path in (TrialMergeGate.WRAP, self.UNCOVERED):
            with self.subTest(path):
                records.write_hold({"repo": SLUG, "pr": 10, "head": HEAD_B, "tip": MASTER_TIP,
                                    "paths": [path], "refresh": True, "owner": "",
                                    "reason": "master moved x"})
                for _ in range(2):
                    self.held_for_a_suite_run(files=[path])
                    self.refused("waits for a green suite run of its own: head "
                                 f"{HEAD_B[:9]} was held because master moved x")
                self.assertIsNotNone(records.hold(10))
                # A run on a head the branch has left answered it.
                records.answer_hold(10, HEAD_B)
                self.held_for_a_suite_run(files=[path])
                self.auto()
                (merge,) = self.events("merge")
                self.assertEqual(merge["superseded_run"]["run"], SUITE_RUN)
                self.ledger.unlink()

    def test_a_failed_run_does_not_hide_what_the_green_one_before_it_missed(self):
        green = {"id": 650, "sha": HEAD_A, "base": LATER_COMMIT, "conclusion": "success",
                 "created_at": "2026-10-20T08:00:00Z"}
        moved = [{"commit": "3" * 40, "pr": 6793, "paths": [TrialMergeGate.WRAP]}]
        with mock.patch.object(lane.fleet_master_reading, "origin_url", return_value="x"), \
                mock.patch.object(lane.fleet_master_reading, "reference_repository",
                                  return_value=None), \
                mock.patch.object(lane.freshness, "read_changes", return_value=moved) as read:
            self.held_for_a_suite_run(green)
            self.refused("suite run 650 tested master 222222222", "changed by #6793")
        self.assertEqual(read.call_args.args[1:3], (LATER_COMMIT, MASTER_TIP))

    def test_no_change_in_what_let_a_head_through_reaches_a_merge_request(self):
        """Each way the freshness check lets a head through, changed into each
        other one before either merge request. Unchanged, the head merges."""
        def green(id_, **over):
            return {"id": id_, "sha": HEAD_A, "base": LATER_COMMIT, "conclusion": "success",
                    "created_at": "2026-10-20T08:00:00Z", **over}

        def superseded(*runs):
            return lambda: self.held_for_a_suite_run(*runs, stack=True)

        def checks_green(*runs):
            def change():
                self.held_for_a_suite_run(stack=True)
                files = self.state()["workflow_files"]
                lint = {"id": 640, "sha": HEAD_A, "base": TESTED_BASE, "conclusion": "success",
                        "path": ".github/workflows/fixture-lint.yml"}
                self.set_heads({"10": eligible_pr(10, HEAD_A, files=[TrialMergeGate.WRAP],
                                                  stack=True)},
                               lint, *runs, workflow_files=files,
                               history_workflow_files=[workflow_file("fixture-lint.yml", "x")])
            return change

        ways = {"superseded, no green run": superseded(),
                "superseded, a green run": superseded(green(650)),
                "superseded, that run again": superseded(green(650, attempt=2)),
                "superseded, another green run": superseded(green(651)),
                "no run owed": checks_green(),
                "a green run": checks_green(green(650))}
        moments = ((self.auto_with_change_after_the_trial, 0),
                   (self.auto_with_change_at_the_stack_refusal, 1))
        with mock.patch.object(lane.fleet_master_reading, "origin_url", return_value="x"), \
                mock.patch.object(lane.fleet_master_reading, "reference_repository",
                                  return_value=None), \
                mock.patch.object(lane.freshness, "read_changes", return_value=[]):
            for (first, before), (then, after) in itertools.product(ways.items(), repeat=2):
                for run, merge_calls in moments:
                    with self.subTest(first=first, then=then, merge_calls=merge_calls):
                        rmtree(self.home / ".fleet" / "trial-merge", ignore_errors=True)
                        rmtree(self.state_dir)
                        self.state_dir.mkdir()
                        self.ledger.unlink(missing_ok=True)
                        before()
                        err = run(after)
                        if first == then:
                            self.assertEqual(len(self.events("merge")), 1, err)
                        else:
                            self.assert_stale(err, merge_calls, "")

    def test_a_run_the_pull_requests_checks_did_not_show_yet_stops_a_merge_request(self):
        """A run GitHub lists only after the last look at the pull request, for
        each way a head is let through and before either merge request."""
        green = {"id": 650, "sha": HEAD_A, "base": LATER_COMMIT, "conclusion": "success",
                 "created_at": "2026-10-20T08:00:00Z"}
        later = {**green, "id": 805, "created_at": "2026-10-20T10:00:00Z"}

        def checks_green(*runs, path=TrialMergeGate.WRAP):
            self.held_for_a_suite_run(stack=True)
            files = self.state()["workflow_files"]
            self.set_heads(
                {"10": eligible_pr(10, HEAD_A, files=[path], stack=True)},
                {**green, "id": 640, "path": ".github/workflows/fixture-lint.yml"}, *runs,
                workflow_files=files,
                history_workflow_files=[workflow_file("fixture-lint.yml", "x")])

        ways = {"superseded, no green run": lambda: self.held_for_a_suite_run(stack=True),
                "superseded, a green run": lambda: self.held_for_a_suite_run(green, stack=True),
                "no run owed": checks_green,
                "a green run": lambda: checks_green(green),
                "no covered path": lambda: checks_green(green, path=self.UNCOVERED),
                "no covered path, no run": lambda: checks_green(path=self.UNCOVERED),
                "superseded, no covered path": lambda: self.held_for_a_suite_run(
                    files=[self.UNCOVERED], stack=True)}
        changes = {"nothing": (None, ""),
                   "unfinished": ({**later, "conclusion": None}, "suite run 805 is not finished"),
                   "failed": ({**later, "conclusion": "failure", "failed": f"{SUITE_A}@11"},
                              "the newest suite run 805 ended in failure"),
                   "cancelled": ({**later, "conclusion": "cancelled"},
                                 "the newest suite run 805 ended in cancelled"),
                   "green": (later, "the green suite run changed"),
                   "a rerun of the failed run": (self.head_run(attempt=2),
                                                 f"the newest suite run {SUITE_RUN} ended in")}
        read, freshness = [0], lane.suite_freshness

        def listed_late(*args, **kwargs):
            read[0] += 1
            if read[0] == last and run:
                state = self.state()
                state["suite_runs"] = [row for row in state["suite_runs"]
                                       if row["id"] != run["id"]] + [run]
                self.state_file.write_text(json.dumps(state), encoding="utf-8")
            return freshness(*args, **kwargs)

        with mock.patch.object(lane.fleet_master_reading, "origin_url", return_value="x"), \
                mock.patch.object(lane.fleet_master_reading, "reference_repository",
                                  return_value=None), \
                mock.patch.object(lane.freshness, "read_changes", return_value=[]), \
                mock.patch.object(lane, "suite_freshness", listed_late):
            for (way, before), (name, (run, why)) in itertools.product(
                    ways.items(), changes.items()):
                if name.startswith("a rerun") and not way.startswith("superseded"):
                    continue
                if name == "green" and way == "superseded, no covered path":
                    continue  # the gate for superseded runs answers for that change
                # A green run has nothing to answer for where no path is compared.
                merges = not run or (name == "green" and "no covered path" in way)
                # The first look lets the head through; each request has one more.
                for last, merge_calls in ((2, 0), (3, 1)):
                    with self.subTest(way=way, then=name, merge_calls=merge_calls):
                        rmtree(self.home / ".fleet" / "trial-merge", ignore_errors=True)
                        rmtree(self.state_dir)
                        self.state_dir.mkdir()
                        self.ledger.unlink(missing_ok=True)
                        read[0] = 0
                        before()
                        err = self.auto()
                        if not merges:
                            self.assertEqual(read[0], last, err)
                            self.assert_stale(err, merge_calls, "")
                            self.assertIn(why, err)
                        else:
                            self.assertEqual(len(self.events("merge")), 1, err)

    RUN_CHANGED = "the failed suite run changed"

    def failing(self, suite, **over):
        return lambda: self.set_heads(
            {"10": self.red_head(**over)}, self.head_run(failed=f"{suite}@1"),
            self.master_run(failed=f"{SUITE_A}@2 {SLOW_SUITE}@3"))

    def passing(self, **over):
        self.set_heads({"10": eligible_pr(10, HEAD_A, **over)})

    def next_run_answers_for_the_slow_suite(self, value):
        """The next run merges past the slow suite when its trial reading is
        "pass", and is refused by that suite when it is "fail"."""
        err = self.auto()
        if value == "fail":
            self.assertIn(f"trial red: {SLOW_SUITE}", err)
            self.assertEqual(self.events("merge"), [])
            for record in (self.home / ".fleet" / "trial-merge").glob("*/suites/*"):
                record.unlink()
        else:
            (merge,) = self.events("merge")
            self.assertEqual(merge["superseded_run"]["suites"], [SLOW_SUITE])

    def waits_for_the_reading_of_a_newly_named_suite(self, run, merge_calls, **over):
        """The failed run names another suite during `run`, which must merge
        nothing; the next run answers for that suite."""
        for value in ("fail", "pass"):
            with self.subTest(value=value):
                self.trial(suites={f"{HEAD_A}:{MASTER_TIP}": {SLOW_SUITE: value},
                                   MASTER_TIP: {SLOW_SUITE: "pass"}})
                self.failing(SUITE_A, **over)()
                self.assert_stale(run(self.failing(SLOW_SUITE, **over)), merge_calls,
                                  self.RUN_CHANGED)
                self.next_run_answers_for_the_slow_suite(value)

    def test_a_rerun_that_names_another_suite_after_the_trial_waits_for_its_reading(self):
        self.waits_for_the_reading_of_a_newly_named_suite(
            self.auto_with_change_after_the_trial, 0)

    def test_a_rerun_that_names_another_suite_at_the_stack_refusal_waits_for_its_reading(self):
        self.waits_for_the_reading_of_a_newly_named_suite(
            self.auto_with_change_at_the_stack_refusal, 1, stack=True)

    def test_a_hold_or_kill_switch_at_the_stack_refusal_sends_no_asynchronous_request(self):
        def hold():
            state = self.state()
            state["pulls"]["10"]["labels"].append("human:hold")
            self.state_file.write_text(json.dumps(state), encoding="utf-8")

        kill_switch = self.home / ".fleet" / "automerge.off"
        for change, reason in ((hold, "blocked by label human:hold"),
                               (kill_switch.touch, "kill switch set")):
            with self.subTest(reason):
                self.trial()
                self.passing(stack=True)
                self.assert_stale(self.auto_with_change_at_the_stack_refusal(change), 1, reason)

    def stop_after(self, last_read, call=1):
        """A context in which the owner's stop appears right after call number
        `call` of the lane's `last_read` returns."""
        original, calls = getattr(lane, last_read), []

        def read(*args, **kwargs):
            answer = original(*args, **kwargs)
            calls.append(args)
            if len(calls) == call:
                (self.home / ".fleet" / "automerge.off").touch()
            return answer

        return mock.patch.object(lane, last_read, read)

    def test_a_kill_switch_set_during_the_last_reads_sends_no_request(self):
        """The two calls are the assessments before the two merge requests."""
        for call, merge_calls in ((1, 0), (2, 1)):
            for read in ("open_master_red", "stale_trial_reason"):
                with self.subTest(read=read, merge_calls=merge_calls):
                    self.trial()
                    self.passing(stack=True)
                    # The first call of either read belongs to the trial's own assessment.
                    with self.stop_after(read, call + 1):
                        self.assert_stale(self.auto(), merge_calls, "kill switch set")
                    (self.home / ".fleet" / "automerge.off").unlink()

    def test_a_kill_switch_stops_a_stack_member_without_a_trial(self):
        self.write_conf("FLEET_AUTOMERGE_CLASSES=rebless\nFLEET_AUTOMERGE_TRIAL=off\n")
        self.passing(stack=True)
        stop = (self.home / ".fleet" / "automerge.off").touch
        self.assert_stale(self.auto_with_change_at_the_stack_refusal(stop), 1, "kill switch set")

    def advance_master(self):
        state = self.state()
        state["master_tip"] = NEW_TIP
        self.state_file.write_text(json.dumps(state), encoding="utf-8")

    def lose_the_tip(self):
        patch = mock.patch.object(lane, "master_tip", side_effect=lane.GhError("no answer"))
        patch.start()
        self.addCleanup(patch.stop)

    def waits_for_a_trial_on_the_new_tip(self, run, merge_calls, **over):
        """`run` advances master during a run, which must merge nothing; the
        next run answers for the named suite on the new tip."""
        for value in ("fail", "pass"):
            with self.subTest(value=value):
                self.trial(suites={f"{HEAD_A}:{MASTER_TIP}": {SLOW_SUITE: "pass"},
                                   f"{HEAD_A}:{NEW_TIP}": {SLOW_SUITE: value},
                                   NEW_TIP: {SLOW_SUITE: "pass"}})
                self.failing(SLOW_SUITE, **over)()
                self.assert_stale(run(self.advance_master), merge_calls,
                                  f"trial stale: master moved from {MASTER_TIP[:9]} to "
                                  f"{NEW_TIP[:9]}")
                self.next_run_answers_for_the_slow_suite(value)

    def test_master_moving_after_the_trial_waits_for_a_trial_on_the_new_tip(self):
        self.waits_for_a_trial_on_the_new_tip(self.auto_with_change_after_the_trial, 0)

    def test_master_moving_at_the_stack_refusal_sends_no_asynchronous_request(self):
        self.waits_for_a_trial_on_the_new_tip(self.auto_with_change_at_the_stack_refusal, 1,
                                              stack=True)

    def test_a_tip_unreadable_after_the_trial_refuses(self):
        self.trial()
        self.passing()
        self.assert_stale(self.auto_with_change_after_the_trial(self.lose_the_tip), 0,
                          "unreadable: no answer")

    def test_a_tip_unreadable_at_the_stack_refusal_sends_no_asynchronous_request(self):
        self.trial()
        self.passing(stack=True)
        self.assert_stale(self.auto_with_change_at_the_stack_refusal(self.lose_the_tip), 1,
                          "unreadable: no answer")

    def test_a_green_run_that_turns_red_after_the_trial_waits_for_its_reading(self):
        self.trial(suites={f"{HEAD_A}:{MASTER_TIP}": {SLOW_SUITE: "fail"},
                           MASTER_TIP: {SLOW_SUITE: "pass"}})
        self.passing()
        self.assert_stale(self.auto_with_change_after_the_trial(self.failing(SLOW_SUITE)), 0,
                          self.RUN_CHANGED)
        self.refused(f"trial red: {SLOW_SUITE}")

    def test_a_red_run_that_turns_green_after_the_trial_is_not_recorded_as_superseded(self):
        self.trial()
        self.failing(SUITE_A)()
        self.assert_stale(self.auto_with_change_after_the_trial(self.passing), 0,
                          self.RUN_CHANGED)
        self.auto()
        (merge,) = self.events("merge")
        self.assertNotIn("superseded_run", merge)

    def test_an_all_checks_verdict_short_of_success_refuses(self):
        self.trial()
        self.set_heads({"10": self.red_head(checks=[check_run(9, "perf-gate", "failure")])},
                       self.head_run(), self.master_run())
        self.refused("all-checks verdict computed as failure: failed: perf-gate")
        self.assertEqual(self.trials_taken(), [])

    def test_the_trial_switched_off_leaves_nothing_to_supersede_with(self):
        self.write_conf("FLEET_AUTOMERGE_CLASSES=rebless\nFLEET_AUTOMERGE_TRIAL=off\n")
        self.set_heads({"10": self.red_head()}, self.head_run(), self.master_run())
        self.refused(self.TODAY)

    def test_a_dry_run_reads_nothing_on_the_host(self):
        self.cancelled_base({SUITE_A: "fail", SUITE_B: "fail"})
        dry = self.run_in_process("--dry-run", "--repo", SLUG)
        self.assertIn("(host reading not taken)", dry.stdout)
        self.assertIn("trial: not taken", dry.stdout)
        self.assertFalse((self.home / ".fleet" / "trial-merge").exists())
        self.assert_no_writes()

    def test_the_workflow_has_no_job_the_lane_does_not_know(self):
        text = (ROOT.parents[1] / lane.SUITE_WORKFLOW_PATH).read_text(encoding="utf-8")
        self.assertEqual(set(lane.owed_workflows.job_conditions(text)), {lane.SUITE_JOB})


class MergeThroughIncident(SuiteCase):
    """An open incident for the suite workflow holds only a PR that adds a
    failure to the ones master's tip already has."""

    HELD = "PR #10: refused: master is red (#900): only a PR that closes it merges"

    def incident(self, *failed, pr=None, bodies=None, **extra):
        self.trial(failed=failed, suites={MASTER_TIP: {SUITE_A: "fail", SUITE_B: "pass"}})
        bodies = bodies or {"900": SUITE_INCIDENT}
        self.set_heads({"10": pr or eligible_pr(10, HEAD_A)},
                       master_red=sorted(int(n) for n in bodies), tracker_bodies=bodies, **extra)

    def test_a_trial_failing_only_what_the_tip_fails_merges(self):
        self.incident(SUITE_A)
        err = self.auto()
        self.assertNotIn("refused", err)
        (merge,) = self.events("merge")
        self.assertEqual(merge["merged_through"], {"incidents": [900], "suites": [SUITE_A]})
        self.assertEqual(self.told, [(900, MASTER_TIP, [SUITE_A])])
        self.assertEqual([row["state"] for row in self.state()["statuses"]], ["success"])
        (comment,) = self.state()["pulls"]["10"]["comments"]
        self.assertIn("trial tree 777777777 adds no failure to master's tip, which fails "
                      f"{SUITE_A}, merged through suite incident #900", comment)

    def test_a_trial_failing_one_suite_more_is_refused_by_that_suite(self):
        self.incident(SUITE_A, SUITE_B)
        self.refused(f"trial red: {SUITE_B} (master's tip passes)")
        self.assertEqual([row["state"] for row in self.state()["statuses"]], ["failure"])

    def test_a_red_trial_that_names_no_suite_refuses(self):
        self.incident()
        self.trial(verdict="red")
        self.refused("trial unread: the red trial names no failed suite")

    def test_a_tip_that_cannot_be_read_refuses(self):
        self.incident(SUITE_A, "test_fixture_c.py")
        self.refused("trial unread: host suite reading: no usable reading of test_fixture_c.py")

    def test_the_fix_merges_as_before_on_a_green_trial_alone(self):
        self.incident(pr=eligible_pr(10, HEAD_A, closes=[900]))
        self.auto()
        self.assertNotIn("merged_through", self.events("merge")[0])

    def test_the_fix_with_a_red_trial_is_refused(self):
        self.incident(SUITE_A, pr=eligible_pr(10, HEAD_A, closes=[900]))
        self.refused(f"trial red: {SUITE_A}")

    def test_another_workflows_incident_holds_the_suite_fix_as_well(self):
        both = {"900": SUITE_INCIDENT, "905": BUILD_INCIDENT}
        fix = eligible_pr(10, HEAD_A, closes=[900])
        self.incident(pr=fix, bodies=both)
        self.refused("PR #10: refused: master is red (#905): only a PR that closes it merges")
        self.assertEqual(self.trials_taken(), [])
        self.write_conf("FLEET_AUTOMERGE_CLASSES=rebless\nFLEET_AUTOMERGE_MASTER_RED=hold\n")
        self.incident(pr=fix, bodies=both)
        self.auto()
        self.assertEqual(len(self.events("merge")), 1)

    def test_another_workflows_fix_needs_a_green_trial_beside_the_suite_incident(self):
        both = {"900": SUITE_INCIDENT, "905": BUILD_INCIDENT}
        fix = eligible_pr(10, HEAD_A, closes=[905])
        self.incident(SUITE_A, pr=fix, bodies=both)
        self.refused(f"trial red: {SUITE_A}")
        self.incident(pr=fix, bodies=both)
        self.auto()
        (merge,) = self.events("merge")
        self.assertNotIn("merged_through", merge)

    def test_one_pr_that_fixes_both_incidents_merges_on_a_green_trial(self):
        self.incident(pr=eligible_pr(10, HEAD_A, closes=[900, 905]),
                      bodies={"900": SUITE_INCIDENT, "905": BUILD_INCIDENT})
        self.auto()
        self.assertEqual(len(self.events("merge")), 1)

    def test_an_incident_for_any_other_workflow_holds_every_pr(self):
        for name, bodies, extra in (
                ("a second incident", {"900": SUITE_INCIDENT, "905": BUILD_INCIDENT}, {}),
                ("no marker", {"900": "red"}, {}),
                ("two markers", {"900": SUITE_INCIDENT + BUILD_INCIDENT}, {}),
                ("another account's marker", {"900": SUITE_INCIDENT},
                 {"tracker_author": "stranger"})):
            with self.subTest(name):
                self.incident(SUITE_A, bodies=bodies, **extra)
                self.refused("PR #10: refused: master is red (")
                self.assertEqual(self.trials_taken(), [])

    def test_a_superseded_run_may_name_a_suite_the_tip_still_fails(self):
        self.incident(SUITE_A, pr=self.red_head(),
                      suite_runs=[self.head_run(), self.master_run()])
        self.auto()
        (merge,) = self.events("merge")
        self.assertEqual(merge["superseded_run"]["run"], SUITE_RUN)
        self.assertEqual(merge["merged_through"]["suites"], [SUITE_A])

    def test_hold_keeps_every_pr_but_the_fix_out(self):
        for policy in ("MASTER_RED=hold", "TRIAL=off"):
            self.write_conf(f"FLEET_AUTOMERGE_CLASSES=rebless\nFLEET_AUTOMERGE_{policy}\n")
            for failed in ((), (SUITE_A,), (SUITE_A, SUITE_B)):
                with self.subTest(policy=policy, failed=failed):
                    self.incident(*failed)
                    self.refused(self.HELD)
                    self.assertEqual(self.trials_taken(), [])
        self.write_conf("FLEET_AUTOMERGE_CLASSES=rebless\nFLEET_AUTOMERGE_MASTER_RED=hold\n")
        self.incident(pr=eligible_pr(10, HEAD_A, closes=[900]))
        self.auto()
        self.assertEqual(len(self.events("merge")), 1)

    def test_a_merge_left_in_flight_keeps_its_readings(self):
        self.incident(SUITE_A, pr=eligible_pr(10, HEAD_A, stack=True, **{"async": "pending"}))
        self.env["FLEET_AUTOMERGE_ASYNC_WAIT_SECS"] = "0"
        self.auto()
        (pending,) = self.events("merge-pending")
        self.assertEqual(pending["merged_through"]["incidents"], [900])
        stub = lane.recorded_assessment(pending)
        self.assertIn("merged through suite incident #900", lane.audit_comment(stub, 0))


    def real_suites(self):
        """`(repo, head, tip)` for the real runner over two tier suites:
        test_shared.sh fails everywhere on `tip`, and test_new.sh leaves a file
        in the profile directory only where head and tip meet."""
        repo = self.dir / "engine"
        tests = repo / "scripts" / "fleet" / "tests"
        tests.mkdir(parents=True)

        def git(*args):
            return subprocess.run(["git", *args], cwd=repo, text=True, capture_output=True,
                                  check=True).stdout.strip()

        def commit(name):
            (repo / name).write_text(f"{name}\n", encoding="utf-8")
            git("add", "-A")
            git("commit", "-m", name)
            return git("rev-parse", "HEAD")

        git("init", "-b", "master")
        git("config", "user.name", "fleet test")
        git("config", "user.email", "fleet-test@invalid")
        for name in ("tests/run_all.sh", "fleet-dispatch-wrap"):
            (repo / "scripts/fleet" / name).write_bytes((SUBJECT.parent / name).read_bytes())
        (tests / "test_shared.sh").write_text(
            "if [[ -f ../../../on-tip ]]; then exit 1; fi\n", encoding="utf-8")
        (tests / "test_new.sh").write_text(
            "if [[ -f ../../../on-tip && -f ../../../on-head ]]; then\n"
            '    echo stray > "$USERPROFILE/stray"\nfi\n', encoding="utf-8")
        (tests / "tier_fast.txt").write_text("test_new.sh\ntest_shared.sh\n", encoding="utf-8")
        base = commit("base")
        tip = commit("on-tip")
        git("checkout", "-B", "head-side", base)
        head = commit("on-head")
        git("remote", "add", "origin", str(repo))
        return repo, head, tip

    def test_a_failure_of_another_kind_is_not_hidden_by_a_shared_one(self):
        repo, head, tip = self.real_suites()
        self.set_heads({"10": eligible_pr(10, head)}, master_tip=tip, master_red=[900],
                       tracker_bodies={"900": SUITE_INCIDENT})
        self.env["FLEET_ENGINE_ROOT"] = str(repo)
        del self.env["FLEET_TRIAL_MERGE_FIXTURE"]
        self.refused("trial unread: runner did not produce a usable reading: "
                     "test_new.sh (wrote into the profile directory)")
        self.assertNotIn("statuses", self.state())


class SuiteThatHangs(SuiteCase):
    """The slow suite hangs on master's tip and on the trial tree. The host's
    timeout is a failure only while the tip's hosted run fails that suite too."""

    TIP_RUN = 610
    PAIR = f"{HEAD_A}:{MASTER_TIP}"
    LABEL = f"{SLOW_SUITE} (timed out on this host, and hosted run 610 fails it too)"
    UNREAD = (f"trial unread: host suite reading: no usable reading of {SLOW_SUITE} on "
              f"{MASTER_TIP[:9]}: it timed out on this host")
    UNTOLD = (f"master {MASTER_TIP[:9]} now fails {SLOW_SUITE} too, which this run has told no "
              "incident")
    GONE = f"master {MASTER_TIP[:9]} no longer fails {SLOW_SUITE} on this host"

    def setUp(self):
        super().setUp()
        self.started = []
        record = lane.fleet_trial_merge._record_suite

        def recorded(root, slug, commit, head, suite, value):
            self.started.append((f"{head}:{commit}" if head else commit, suite))
            record(root, slug, commit, head, suite, value)

        for target, name, stub in (
                (lane.fleet_trial_merge, "_record_suite", recorded),
                (lane.fleet_master_reading, "_utc_now", lambda: self.clock)):
            patch = mock.patch.object(target, name, stub)
            patch.start()
            self.addCleanup(patch.stop)
        self.at(0)
        self.hang()

    def at(self, seconds):
        stamp = lane.dt.datetime(2026, 10, 20, 12) + lane.dt.timedelta(seconds=seconds)
        self.clock = stamp.strftime("%Y-%m-%dT%H:%M:%SZ")

    def hang(self, tip="timeout", merged="timeout"):
        self.trial(suites={MASTER_TIP: {SLOW_SUITE: tip}, self.PAIR: {SLOW_SUITE: merged}})

    def on_record(self, value, head=None):
        lane.fleet_trial_merge._record_suite(
            self.home / ".fleet", SLUG, MASTER_TIP, head, SLOW_SUITE, value)

    def hang_on_record_with_a_trial_pass(self):
        self.on_record("timeout")
        self.on_record("pass", HEAD_A)

    def tip_run(self, failed=f"{SLOW_SUITE}@?", conclusion="failure"):
        return self.master_run(MASTER_TIP, conclusion, failed, self.TIP_RUN)

    def heads(self, *tip_runs, incident=900, **over):
        self.set_heads({"10": self.red_head(**over)}, self.head_run(failed=f"{SLOW_SUITE}@1"),
                       self.master_run(failed=f"{SLOW_SUITE}@2"), *tip_runs,
                       master_red=[incident] if incident else [],
                       tracker_bodies={"900": SUITE_INCIDENT} if incident else {})

    def merged(self):
        (merge,) = self.events("merge")
        return merge["merged_through"]

    def test_a_hang_the_hosted_run_confirms_merges_through_the_incident(self):
        self.heads(self.tip_run())
        err = self.auto()
        self.assertNotIn("refused", err)
        self.assertIn(f"PR #10: master {MASTER_TIP[:9]} fails {self.LABEL}", err)
        self.assertEqual(self.merged(), {"incidents": [900], "suites": [SLOW_SUITE],
                                         "timed_out": {SLOW_SUITE: "hosted run 610"}})
        self.assertEqual(self.started, [(MASTER_TIP, SLOW_SUITE)])
        self.assertEqual(self.told, [(900, MASTER_TIP, [SLOW_SUITE])])
        (comment,) = self.state()["pulls"]["10"]["comments"]
        self.assertIn(f"which fails {self.LABEL}, merged through suite incident #900", comment)

    def test_a_merge_left_in_flight_keeps_the_hosted_run(self):
        self.heads(self.tip_run(), stack=True, **{"async": "pending"})
        self.env["FLEET_AUTOMERGE_ASYNC_WAIT_SECS"] = "0"
        self.auto()
        (pending,) = self.events("merge-pending")
        self.assertIn(self.LABEL, lane.audit_comment(lane.recorded_assessment(pending), 0))

    def test_a_hang_no_hosted_run_confirms_refuses_and_blames_nobody(self):
        cases = {
            "no hosted run": (),
            "cancelled": (self.tip_run(conclusion="cancelled", failed=None),),
            "green": (self.tip_run(conclusion="success", failed=None),),
            "another suite": (self.tip_run(f"{SUITE_A}@5"),),
            "malformed": (self.tip_run(f"{SLOW_SUITE}@? <b>"),),
            "an undeclared read": (self.tip_run(f"{SLOW_SUITE}@undeclared-read-5"),),
            "a changed checkout": (self.tip_run(f"{SLOW_SUITE}@host-worktree-mutation"),),
        }
        for merged in ("timeout", "fail"):
            for name, runs in cases.items():
                with self.subTest(name, merged=merged):
                    self.hang(merged=merged)
                    self.heads(*runs)
                    self.refused(f"trial unread: host suite reading: no usable reading of "
                                 f"{SLOW_SUITE}", "it timed out on this host")
                    self.assertNotIn("statuses", self.state())
                    self.assertEqual(self.told, [])
                    for record in (self.home / ".fleet" / "trial-merge").glob("*/suites/*"):
                        record.unlink()

    def test_an_unreadable_hosted_run_is_not_a_disagreement(self):
        self.heads(self.tip_run())
        with mock.patch.object(lane.fleet_gate_reader.HostedSuites, "_run",
                               side_effect=lane.fleet_gate_reader.Unreadable("HTTP 502")):
            err = self.refused("trial unread: ", "HTTP 502")
        self.assertNotIn("no hosted run", err)
        self.assertEqual(self.started, [])

    def test_a_rerun_after_the_trial_stops_the_merge(self):
        unanswered = f"no reading on record answers for {SLOW_SUITE} any more"
        withdrawn = self.UNREAD.removeprefix("trial unread: ")
        for name, conclusion, passed_before, reason in (
                ("green", "success", False, unanswered),
                ("running", None, False, self.UNREAD),
                ("green, the trial tree passed", "success", True, withdrawn),
                ("cancelled, the trial tree passed", "cancelled", True, withdrawn),
                ("running, the trial tree passed", None, True, self.UNREAD)):
            for run, merge_calls, over in (
                    (self.auto_with_change_after_the_trial, 0, {}),
                    (self.auto_with_change_at_the_stack_refusal, 1, {"stack": True})):
                with self.subTest(name, merge_calls=merge_calls):
                    if passed_before:
                        lane.fleet_trial_merge._record_suite(
                            self.home / ".fleet", SLUG, MASTER_TIP, HEAD_A, SLOW_SUITE, "pass")
                    self.heads(self.tip_run(), **over)
                    rerun = self.tip_run(conclusion=conclusion, failed=None)
                    self.assert_stale(run(lambda rerun=rerun, over=over: self.heads(rerun, **over)),
                                      merge_calls, reason)

    def test_a_rerun_while_the_tip_is_looked_up_at_the_merge_stops_it(self):
        """The hosted run turns green, or stops being green on a failure the trial
        counted for nothing, or another reader replaces the hang on record, as the last lookup
        of master's tip returns, at each of the two merge requests."""
        stale = lane.stale_trial_reason
        red, green = self.tip_run(), self.tip_run(conclusion="success", failed=None)
        delivered = [(900, MASTER_TIP, [SLOW_SUITE])]
        unread = self.UNREAD.removeprefix("trial unread: ")
        for before, after, record, told, reason in (
                (green, red, "timeout", [], self.UNTOLD),
                (green, self.tip_run(None, None), "fail", [], self.UNTOLD),
                (green, self.tip_run(None, None), "timeout", [], unread),
                (red, green, "timeout", delivered, unread),
                (red, green, "pass", delivered, self.GONE),
                (red, red, "pass", delivered, self.GONE),
                (red, red, "fail", delivered, f"what confirms that {SLOW_SUITE} hangs")):
            for request, merge_calls, over in ((2, 0, {}), (3, 1, {"stack": True})):
                with self.subTest(before=before["conclusion"], after=after["conclusion"],
                                  record=record, merge_calls=merge_calls):
                    self.hang_on_record_with_a_trial_pass()
                    self.heads(before, **over)
                    lookups = []

                    def looked_up(*args, request=request, after=after, record=record,
                                  over=over, lookups=lookups):
                        answer = stale(*args)
                        lookups.append(answer)
                        if len(lookups) == request:
                            calls = self.gh_log.read_text()
                            self.heads(after, **over)
                            self.on_record(record)
                            self.gh_log.write_text(calls)
                        return answer

                    with mock.patch.object(lane, "stale_trial_reason", looked_up):
                        err = self.auto()
                    self.assert_stale(err, merge_calls, reason)
                    self.assertEqual(lookups, [None] * request)
                    self.assertEqual(self.told, told)

    def test_a_tip_failure_the_trial_was_not_judged_by_holds_nothing(self):
        """The tip has a failure on record, its hosted run does not name the
        suite, and the trial tree passes it. The merge rests on that pass."""
        for name, incident, conclusion, over in (
                ("green", 900, "success", {}),
                ("green, a stack", 900, "success", {"stack": True}),
                ("green, no incident", None, "success", {}),
                ("unfinished, no incident", None, None, {})):
            with self.subTest(name):
                self.on_record("fail")
                self.on_record("pass", HEAD_A)
                self.heads(self.tip_run(conclusion=conclusion, failed=None),
                           incident=incident, **over)
                self.auto()
                self.assertEqual(self.events("merge")[-1].get("merged_through"),
                                 {"incidents": [900], "suites": []} if incident else None)
                self.assertEqual(self.told, [])
                self.ledger.unlink()

    def test_a_run_that_changes_while_its_jobs_are_read_gives_no_answer(self):
        self.heads(self.tip_run())
        started = lane.fleet_gate_reader.GateReader.known_started

        def rerun(reader, run):
            started(reader, run)
            self.heads(self.tip_run(None, None))
            return False

        hosted = lane.fleet_gate_reader.HostedSuites(SLUG, MASTER_TIP)
        with mock.patch.dict(os.environ, self.env), \
                mock.patch.object(lane.fleet_gate_reader.GateReader, "known_started", rerun), \
                self.assertRaisesRegex(lane.fleet_gate_reader.Unreadable, "run 610 changed"):
            hosted.fails(SLOW_SUITE)

    def test_the_hosted_run_is_read_right_before_each_write(self):
        """A merge request follows the one answer that also has the labels. Also when
        a merge hold has to be proven, which takes reads of its own."""
        last = "api graphql -f query=" + lane.LAST_READ_QUERY
        bound = ["fleet:approved", f"fleet:merge-hold-7.{HEAD_A[:12]}"]
        hosted = (f"api repos/{SLUG}/actions/workflows/fleet-tests.yml/runs"
                  f"?branch=master&head_sha={MASTER_TIP}&per_page=100")
        ci = lane.fleet_master_ci
        for over, writes in (({}, ["incident", "api -X POST", "pr merge"]),
                             ({"stack": True}, ["pr merge", "api -X PUT"]),
                             ({"labels": bound}, ["pr merge"]),
                             ({"labels": bound, "stack": True}, ["pr merge", "api -X PUT"])):
            with self.subTest(over=over), contextlib.ExitStack() as patches:
                calls = []
                patches.enter_context(mock.patch.object(
                    lane.fleet_merge_hold, "block_reason",
                    lambda *_args, calls=calls: calls.append("read the hold's proof")))
                for owner, name, label in ((sys.modules[__name__], "run_stub", None),
                                           (ci, "_trackers", "read the trackers"),
                                           (ci, "_comments", "read the incident"),
                                           (ci, "_send_body", "incident")):
                    def noted(*args, answer=getattr(owner, name), label=label, **kwargs):
                        # Once it returns: a write can ask for a last check itself.
                        found = answer(*args, **kwargs)
                        calls.append(label or " ".join(args[0]))
                        return found
                    patches.enter_context(mock.patch.object(owner, name, noted))
                self.heads(self.tip_run(), **over)
                self.auto()
                merged = next(i for i, call in enumerate(calls) if call.startswith(writes[-1]))
                at = [i for i, call in enumerate(calls[:merged + 1])
                      if call.startswith(("incident", "api -X", "pr merge", "pr comment"))]
                self.assertEqual([next(kind for kind in writes if calls[i].startswith(kind))
                                  for i in at], writes)
                merges = [i for i in at if calls[i].startswith(("pr merge", "api -X PUT"))]
                self.assertTrue(merges)
                for i in merges:
                    self.assertTrue(calls[i - 1].startswith(last), calls[i - 1])
                    self.assertIn("-F asked=true -F ran=true -f run=WFR_610", calls[i - 1])
                self.assertEqual([calls[i - 1 - (i in merges)] for i in at], [hosted] * len(at))

    def test_a_hang_replaced_while_a_write_asks_its_hosted_run_is_not_written(self):
        """The retry of an expired hang ends as the last GitHub answer before the incident's
        post, or before the trial status, comes back. That run is as red as before."""
        confirm, hosted = lane.confirm_tip_failures, lane.fleet_gate_reader.HostedSuites
        run = hosted._run
        for write, check, incident, record in (
                ("the incident", 1, 900, "pass"), ("the incident", 1, 900, "fail"),
                ("a new incident", 1, None, "pass"), ("a new incident", 1, None, "fail"),
                # The first of these tells the incident, so the next run does not.
                ("the status", 2, 900, "pass"), ("the status", 1, 900, "fail")):
            with self.subTest(write, record=record):
                self.on_record("timeout")
                self.heads(self.tip_run(), incident=incident)
                checks, answers = [], []

                def checked(*args, checks=checks, **kwargs):
                    checks.append(args)
                    return confirm(*args, **kwargs)

                def answered(asked, check=check, record=record, checks=checks, answers=answers):
                    answer = run(asked)
                    if len(checks) == check:
                        answers.append(answer["conclusion"])
                        if len(answers) == 2:
                            self.on_record(record)
                    return answer

                with mock.patch.object(lane, "confirm_tip_failures", checked), \
                        mock.patch.object(hosted, "_run", answered):
                    self.refused()
                self.assertEqual(answers, ["failure"] * 2)
                self.assertEqual(len(checks), check)
                self.assertNotIn("statuses", self.state())
                self.assertEqual(self.told, [(900, MASTER_TIP, [SLOW_SUITE])]
                                 if write == "the status" else [])

    def auto_with_change_at_the_last_read(self, request, change):
        """Run once, calling `change` after everything before the last answer of
        merge request `request` was read, and right before GitHub gives it."""
        gh, reads = lane.gh, []

        def answered(args, **kwargs):
            if f"query={lane.LAST_READ_QUERY}" in args:
                reads.append(args)
                if len(reads) == request:
                    calls = self.gh_log.read_text()
                    change()
                    self.gh_log.write_text(calls)
            return gh(args, **kwargs)

        with mock.patch.object(lane, "gh", answered):
            err = self.auto()
        self.assertGreaterEqual(len(reads), request)
        return err

    def test_what_changes_while_the_labels_are_read_stops_the_merge(self):
        """The hosted run, the tip, this host's record and the labels, at each of
        the two merge requests."""
        changed = f"unreadable: the hosted run on {MASTER_TIP[:9]} changed during the last reads"
        red = self.tip_run()
        newer = {**self.master_run(MASTER_TIP, None, None, 611),
                 "created_at": "2026-10-20T09:30:00Z"}
        held = ["fleet:approved", "fleet:merge-hold-7"]
        for name, runs, over, extra, record, reason in (
                ("green", [self.tip_run(conclusion="success", failed=None)], {}, {}, None, changed),
                ("cancelled", [self.tip_run("", "cancelled")], {}, {}, None, changed),
                ("running", [self.tip_run(None, None)], {}, {}, None, changed),
                ("red again", [{**red, "attempt": 2}], {}, {}, None, changed),
                ("a newer run", [red, newer], {}, {}, None, changed),
                ("the run is gone", [], {}, {}, None, "unreadable: "),
                ("the tip moved", [red], {}, {"master_tips": ["9" * 40]}, None,
                 "trial stale: master moved from"),
                ("a pass on record", [red], {}, {}, "pass", self.GONE),
                ("a plain failure on record", [red], {}, {}, "fail",
                 f"what confirms that {SLOW_SUITE} hangs"),
                ("a hold", [red], {"labels": held}, {}, None,
                 "blocked by label fleet:merge-hold-7")):
            for request, stack in ((1, {}), (2, {"stack": True})):
                with self.subTest(name, request=request):
                    self.on_record("timeout")
                    self.heads(red, **stack)

                    def change(runs=runs, over={**stack, **over}, extra=extra, record=record):
                        self.heads(*runs, **over)
                        self.state_file.write_text(json.dumps({**self.state(), **extra}))
                        if record:
                            self.on_record(record)

                    self.assert_stale(self.auto_with_change_at_the_last_read(request, change),
                                      request - 1, reason)

    def branch_runs(self, count, created_at, id_=800):
        """`count` pull request runs, which share the workflow with master's."""
        return [{**self.master_run("8" * 40, None, None, id_ + i), "base": TESTED_BASE,
                 "created_at": created_at} for i in range(count)]

    def test_a_newer_run_behind_runs_of_other_branches_stops_the_merge(self):
        """The last answer lists the runs of all branches together, newest first and
        100 at most. A run on the tip that the page may lack stops both requests."""
        red = self.tip_run()
        newer = {**self.master_run(MASTER_TIP, None, None, 611),
                 "created_at": "2026-10-20T09:30:00Z"}
        listed = f"unreadable: the hosted run on {MASTER_TIP[:9]} changed during the last reads"
        beyond = "unreadable: GitHub's last answer does not list every newer hosted run"
        for later, there, reason in (
                (20, [newer], listed), (96, [newer], listed), (100, [newer], beyond),
                # Nothing newer on the tip, which a full page cannot tell.
                (100, [], beyond)):
            for request, stack in ((1, {}), (2, {"stack": True})):
                with self.subTest(later=later, newer=len(there), request=request):
                    self.on_record("timeout")
                    self.heads(red, **stack)
                    rows = [red, *there, *self.branch_runs(later, "2026-10-20T09:31:00Z")]
                    self.assert_stale(self.auto_with_change_at_the_last_read(
                        request, lambda rows=rows, stack=stack: self.heads(*rows, **stack)),
                        request - 1, reason)

    def test_a_full_page_that_ends_within_the_noted_second_stops_the_merge(self):
        """The noted run shares its second with a later run on the tip that the page cut."""
        red, second = self.tip_run(), "2026-10-20T09:30:00Z"
        noted = self.branch_runs(1, second, id_=690)
        newer = {**self.master_run(MASTER_TIP, None, None, 611), "created_at": second}
        self.on_record("timeout")
        self.heads(red, *noted)
        rows = [red, newer, *noted, *self.branch_runs(99, "2026-10-20T09:31:00Z")]
        self.assert_stale(
            self.auto_with_change_at_the_last_read(1, lambda: self.heads(*rows)), 0,
            "unreadable: GitHub's last answer does not list every newer hosted run")

    def test_a_last_answer_without_the_noted_run_stops_the_merge(self):
        """GitHub's two APIs can lag each other, and then a newer run can be missing."""
        red = self.tip_run()
        self.on_record("timeout")
        self.heads(red, *self.branch_runs(1, "2026-10-20T09:30:00Z"))
        self.assert_stale(
            self.auto_with_change_at_the_last_read(1, lambda: self.heads(red)), 0,
            "unreadable: GitHub's last answer does not list every newer hosted run")

    def test_a_tip_run_older_than_the_page_still_merges(self):
        """The page has to reach back past the noted run only, not to the tip's."""
        red = self.tip_run()
        old, noted = (self.branch_runs(1, f"2026-10-20T09:{minute}:00Z", id_=id_)
                      for minute, id_ in ((10, 680), (20, 690)))
        during = self.branch_runs(98, "2026-10-20T09:31:00Z")
        for request, stack in ((1, {}), (2, {"stack": True})):
            with self.subTest(request=request):
                self.on_record("timeout")
                self.heads(red, *old, *noted, **stack)
                self.auto_with_change_at_the_last_read(
                    request,
                    lambda stack=stack: self.heads(red, *old, *noted, *during, **stack))
                self.assertEqual(self.merged()["timed_out"], {SLOW_SUITE: "hosted run 610"})
                self.ledger.unlink()

    def test_what_leaves_the_evidence_alone_during_the_last_read_holds_nothing(self):
        red = self.tip_run()
        older = {**self.master_run(MASTER_TIP, "cancelled", None, 609),
                 "created_at": "2026-10-20T08:00:00Z"}
        branch = {**self.master_run(MASTER_TIP, None, None, 612), "base": TESTED_BASE,
                  "created_at": "2026-10-20T09:30:00Z"}
        other = {**self.master_run("9" * 40, None, None, 613),
                 "created_at": "2026-10-20T09:30:00Z"}
        for request, stack in ((1, {}), (2, {"stack": True})):
            with self.subTest(request=request):
                self.on_record("timeout")
                self.heads(red, **stack)
                self.auto_with_change_at_the_last_read(
                    request, lambda stack=stack: self.heads(older, red, branch, other, **stack))
                self.assertEqual(self.merged()["timed_out"], {SLOW_SUITE: "hosted run 610"})
                self.ledger.unlink()

    def test_a_failure_the_tip_has_while_its_run_is_unfinished_merges_until_it_ends(self):
        """A plain failure needs no hosted run. The suites it was compared by do."""
        for after, merges in ((self.tip_run(None, None), 1), (self.tip_run(), 0)):
            with self.subTest(merges=merges):
                self.on_record("pass")
                self.on_record("pass", HEAD_A)
                self.heads(self.tip_run(None, None))
                err = self.auto_with_change_at_the_last_read(
                    1, lambda after=after: self.heads(after))
                self.assertEqual(len(self.events("merge")), merges, err)
                if merges:
                    self.ledger.unlink()

    def test_a_run_that_starts_on_a_tip_without_one_stops_the_merge(self):
        for after, merges in (((), 1), ((self.tip_run(None, None),), 0)):
            with self.subTest(merges=merges):
                self.on_record("pass", HEAD_A)
                self.heads()
                err = self.auto_with_change_at_the_last_read(
                    1, lambda after=after: self.heads(*after))
                self.assertEqual(len(self.events("merge")), merges, err)
                if merges:
                    self.ledger.unlink()

    def test_a_rerun_while_the_hosted_list_is_read_confirms_nothing(self):
        self.heads(self.tip_run())
        listed = lane.fleet_gate_reader.GateReader.listed_suites

        def rerun(reader, run_id):
            answer = listed(reader, run_id)
            if run_id == self.TIP_RUN:
                self.heads(self.tip_run(None, None))
            return answer

        with mock.patch.object(lane.fleet_gate_reader.GateReader, "listed_suites", rerun):
            self.refused("hosted run 610 changed while its suites were read")
        self.assertEqual((self.told, self.started), ([], []))

    def test_another_hosted_run_on_the_tip_is_not_the_one_the_merge_cites(self):
        self.heads(self.tip_run())
        other = self.master_run(MASTER_TIP, "failure", f"{SLOW_SUITE}@?", self.TIP_RUN + 1)
        self.assert_stale(self.auto_with_change_after_the_trial(lambda: self.heads(other)), 0,
                          f"what confirms that {SLOW_SUITE} hangs on {MASTER_TIP[:9]} changed "
                          "from hosted run 610 to hosted run 611")

    def test_a_rerun_that_confirms_the_hang_after_the_trial_waits_for_the_delivery(self):
        for run, merge_calls, over in (
                (self.auto_with_change_after_the_trial, 0, {}),
                (self.auto_with_change_at_the_stack_refusal, 1, {"stack": True})):
            with self.subTest(merge_calls=merge_calls):
                self.hang_on_record_with_a_trial_pass()
                self.heads(self.tip_run(conclusion="success", failed=None), **over)
                self.assert_stale(
                    run(lambda over=over: self.heads(self.tip_run(), **over)), merge_calls,
                    self.UNTOLD)
                self.assertEqual(self.told, [])
        self.auto()
        self.assertEqual(self.told, [(900, MASTER_TIP, [SLOW_SUITE])])
        self.assertEqual(self.merged()["timed_out"], {SLOW_SUITE: "hosted run 610"})

    def test_a_record_that_is_lost_before_the_merge_stops_it(self):
        """The hosted run confirms the hang after the trial, and from then on this host
        cannot read a record, or has none. The next run reads or makes it again, tells
        the incident and merges."""
        lost_trial = f"the trial of {HEAD_A[:9]} on master {MASTER_TIP[:9]} is not readable"
        lost_tip = f"no reading on record answers for {SLOW_SUITE} any more"
        read = Path.read_text
        for name, part, reason in (
                ("the trial's index", f"/{HEAD_A}.{MASTER_TIP}.json", lost_trial),
                ("the trial's reading", "/records/", lost_trial),
                ("the tip's reading", f"/suites/{MASTER_TIP}.", lost_tip)):
            for error in (OSError(24, "Too many open files"), FileNotFoundError(2, "gone")):
                for run, merge_calls, over in (
                        (self.auto_with_change_after_the_trial, 0, {}),
                        (self.auto_with_change_at_the_stack_refusal, 1, {"stack": True})):
                    with self.subTest(name, error=error, merge_calls=merge_calls):
                        told = list(self.told)
                        self.hang_on_record_with_a_trial_pass()
                        self.heads(self.tip_run(conclusion="success", failed=None), **over)
                        confirmed = []

                        def change(over=over, confirmed=confirmed):
                            self.heads(self.tip_run(), **over)
                            confirmed.append(True)

                        def answered(path, *args, part=part, error=error, confirmed=confirmed,
                                     **kwargs):
                            if confirmed and part in path.as_posix():
                                raise error
                            return read(path, *args, **kwargs)

                        with mock.patch.object(Path, "read_text", answered):
                            err = run(change)
                        self.assert_stale(err, merge_calls, reason)
                        self.assertEqual(self.told, told)
                        self.auto()
                        self.assertEqual(self.merged()["timed_out"],
                                         {SLOW_SUITE: "hosted run 610"})
                        self.ledger.unlink()
        self.assertEqual(self.told, [(900, MASTER_TIP, [SLOW_SUITE])])

    def test_a_tip_reading_that_is_lost_during_the_last_look_stops_the_merge(self):
        """The hosted run confirms the hang before the new comparison, which shares it,
        or after. The tip's record goes as that look asks for master's tip."""
        stale = lane.stale_trial_reason
        green, red = self.tip_run(conclusion="success", failed=None), self.tip_run()
        unanswered = (f"host suite reading: no reading on record answers for {SLOW_SUITE} on "
                      f"{MASTER_TIP[:9]}")
        record = lane.fleet_trial_merge._suite_record_path(
            self.home / ".fleet", SLUG, MASTER_TIP, None, SLOW_SUITE)
        for shared, reason in ((True, self.UNTOLD), (False, unanswered)):
            for request, run, over in (
                    (2, self.auto_with_change_after_the_trial, {}),
                    (3, self.auto_with_change_at_the_stack_refusal, {"stack": True})):
                with self.subTest(shared=shared, request=request):
                    self.hang_on_record_with_a_trial_pass()
                    self.heads(green, **over)
                    lookups = []

                    def looked_up(*args, request=request, over=over, lookups=lookups):
                        answer = stale(*args)
                        lookups.append(answer)
                        if len(lookups) == request:
                            calls = self.gh_log.read_text()
                            self.heads(red, **over)
                            self.gh_log.write_text(calls)
                            record.unlink()
                        return answer

                    with mock.patch.object(lane, "stale_trial_reason", looked_up):
                        err = run(lambda shared=shared, over=over: self.heads(
                            red if shared else green, **over))
                    self.assert_stale(err, request - 2, reason)
                    self.assertEqual(self.told, [])

    def test_a_confirmed_hang_merges_though_the_trial_tree_passed_before(self):
        lane.fleet_trial_merge._record_suite(
            self.home / ".fleet", SLUG, MASTER_TIP, HEAD_A, SLOW_SUITE, "pass")
        self.heads(self.tip_run())
        self.auto()
        self.assertEqual(self.merged()["timed_out"], {SLOW_SUITE: "hosted run 610"})

    def test_a_rerun_before_the_delivery_tells_the_incident_nothing(self):
        self.heads(self.tip_run())
        stale = lane.stale_trial_reason

        def rerun_then_read(*args):
            self.heads(self.tip_run(conclusion="success", failed=None))
            return stale(*args)

        with mock.patch.object(lane, "stale_trial_reason", rerun_then_read):
            self.refused("it timed out on this host")
        self.assertEqual(self.told, [])
        self.assertNotIn("statuses", self.state())

    def refused_when_the_tracker_read_ends_with(self, *tip_runs, incident=900, record="timeout",
                                                reason):
        """The hosted runs become `tip_runs`, and the tip's reading `record`, right
        after the delivery has read the incident, or the tracker list when there is
        none."""
        ci = lane.fleet_master_ci
        last = "_comments" if incident else "_trackers"
        read = getattr(ci, last)

        def changed(*args):
            answer = read(*args)
            self.heads(*tip_runs, incident=incident)
            self.on_record(record)
            return answer

        with mock.patch.object(ci, last, changed):
            self.refused(reason)
        self.assertNotIn("statuses", self.state())

    def test_a_rerun_while_the_incident_is_read_tells_it_nothing(self):
        self.reading_fixture.write_text(json.dumps(
            {"default": {"verdict": "green", "suites": self.TIER}}), encoding="utf-8")
        green = self.tip_run(conclusion="success", failed=None)
        other = self.master_run(MASTER_TIP, "failure", f"{SLOW_SUITE}@?", self.TIP_RUN + 1)
        for incident, rerun, record, reason in (
                (incident, *change) for incident in (900, None) for change in (
                    (green, "timeout", "it timed out on this host"),
                    (green, "pass", self.GONE),
                    (self.tip_run(), "pass", self.GONE),
                    (other, "timeout", "changed from hosted run 610 to hosted run 611"))):
            with self.subTest(incident=incident, record=record, reason=reason):
                self.on_record("timeout")
                self.heads(self.tip_run(), incident=incident)
                self.refused_when_the_tracker_read_ends_with(
                    rerun, incident=incident, record=record, reason=reason)
                self.assertEqual(self.told, [])
                self.assertEqual(self.gh_calls("issue create"), [])

    def test_a_rerun_while_a_told_incident_is_read_posts_no_status(self):
        other = self.master_run(MASTER_TIP, "failure", f"{SLOW_SUITE}@?", self.TIP_RUN + 1)
        self.heads(self.tip_run())
        with mock.patch.object(lane, "_post_trial_status", side_effect=lane.GhError("no answer")):
            self.refused("no answer")
        self.assertEqual(self.told, [(900, MASTER_TIP, [SLOW_SUITE])])
        for name, rerun, record, reason in (
                ("green", self.tip_run(conclusion="success", failed=None), "timeout",
                 "it timed out on this host"),
                ("another run", other, "timeout",
                 "changed from hosted run 610 to hosted run 611"),
                ("a replaced record", self.tip_run(), "pass", self.GONE)):
            with self.subTest(name):
                self.on_record("timeout")
                self.heads(self.tip_run())
                self.refused_when_the_tracker_read_ends_with(rerun, record=record, reason=reason)
                self.assertEqual(len(self.told), 1)

    def test_a_hang_is_not_run_again_within_the_hour(self):
        for name, runs, where in (("no hosted run", (), self.PAIR),
                                  ("an unfinished one", (self.tip_run(None, None),), MASTER_TIP)):
            with self.subTest(name):
                for seconds, started in ((0, 1), (3599, 0), (3600, 1), (3601, 0)):
                    self.at(seconds)
                    self.heads(*runs)
                    self.started.clear()
                    self.refused("it timed out on this host")
                    self.assertEqual(self.started, [(where, SLOW_SUITE)] * started, seconds)

    def test_a_hosted_run_that_finishes_confirms_the_hang_on_record(self):
        self.heads(self.tip_run(None, None))
        self.refused(self.UNREAD)
        self.assertEqual(self.started, [(MASTER_TIP, SLOW_SUITE)])
        # An agreed timeout does not expire either.
        self.at(100_000)
        self.heads(self.tip_run())
        self.auto()
        self.assertEqual(self.merged()["timed_out"], {SLOW_SUITE: "hosted run 610"})
        self.assertEqual(len(self.started), 1)

    def test_the_trial_tree_is_read_first_unless_the_tip_may_fail_the_suite(self):
        for name, incident, runs, first in (
                ("named", 900, (self.tip_run(),), MASTER_TIP),
                ("named, no incident", None, (self.tip_run(),), MASTER_TIP),
                ("unfinished, no incident", None, (self.tip_run(None, None),), self.PAIR),
                ("not named", 900, (self.tip_run(f"{SUITE_A}@5"),), self.PAIR)):
            with self.subTest(name):
                self.hang(tip="pass", merged="pass")
                self.started.clear()
                self.heads(*runs, incident=incident)
                self.auto()
                self.assertEqual(self.started[0], (first, SLOW_SUITE))
                self.assertIn((self.PAIR, SLOW_SUITE), self.started)
                self.assertEqual(self.events("merge")[-1].get("merged_through"),
                                 {"incidents": [900], "suites": []} if incident else None)
                for record in (self.home / ".fleet" / "trial-merge").glob("*/suites/*"):
                    record.unlink()

    def test_the_fix_still_has_to_pass_the_suite(self):
        """And it merges once it does, whatever hang the tip has on record."""
        lane.fleet_trial_merge._record_suite(
            self.home / ".fleet", SLUG, MASTER_TIP, None, SLOW_SUITE, "timeout")
        self.started.clear()
        self.heads(self.tip_run(), closes=[900])
        self.refused(f"no usable reading of {SLOW_SUITE} on {HEAD_A[:9]} on {MASTER_TIP[:9]}")
        self.hang(merged="pass")
        self.at(3600)
        self.auto()
        self.assertEqual(len(self.events("merge")), 1)
        self.assertEqual(self.started, [(self.PAIR, SLOW_SUITE)] * 2)

    def test_with_no_incident_the_hang_opens_one(self):
        self.reading_fixture.write_text(json.dumps(
            {"default": {"verdict": "green", "suites": self.TIER}}), encoding="utf-8")
        self.heads(self.tip_run(), incident=None)
        self.refused(f"master {MASTER_TIP[:9]} fails {self.LABEL} without this head")
        self.assertEqual(self.told, [(900, MASTER_TIP, [SLOW_SUITE])])

    def test_a_dry_run_judges_the_record_and_writes_nothing(self):
        self.heads(self.tip_run())
        with mock.patch.object(lane, "merge_one", return_value="failed"):
            self.auto()
        dry = self.run_in_process("--dry-run", "--repo", SLUG)
        self.assertIn(f"master {MASTER_TIP[:9]} fails {self.LABEL} too", dry.stdout)
        self.assertIn("1 would merge", dry.stdout)
        self.heads(self.tip_run(None, None))
        dry = self.run_in_process("--dry-run", "--repo", SLUG)
        self.assertIn(self.UNREAD, dry.stdout)
        self.assertIn("0 would merge", dry.stdout)
        self.assertEqual(len(self.started), 1)


class TipBrokenWithNoIncident(SuiteCase):
    """Master broke without the lane seeing it: a suite the tip fails by itself
    is never reported as the head's failure."""

    def broken_tip(self, *failed, readings=None, **over):
        self.trial(failed=failed, suites={
            MASTER_TIP: readings or {SUITE_A: "fail", SUITE_B: "pass"}})
        self.reading_fixture.write_text(json.dumps({
            "default": {"verdict": "green", "suites": self.TIER},
            MASTER_TIP: {"verdict": "red", "suites": self.TIER, "failed_suites": [SUITE_A]},
        }), encoding="utf-8")
        self.set_heads({"10": eligible_pr(10, HEAD_A, **over)})

    def test_the_head_waits_unblamed_and_merges_once_the_incident_is_open(self):
        self.broken_tip(SUITE_A)
        reason = f"master {MASTER_TIP[:9]} fails {SUITE_A} without this head"
        self.refused(f"PR #10: refused: {reason}")
        self.assertNotIn("statuses", self.state())
        self.assertEqual(self.gh_calls("pr comment"), [])
        self.assertEqual(self.told, [(900, MASTER_TIP, [SUITE_A])])
        record = lane.fleet_master_reading.read_commit_record(
            self.home / ".fleet", SLUG, MASTER_TIP)
        self.assertEqual((record["verdict"], record["delivered_issue"]), ("red", 900))
        self.auto()
        (merge,) = self.events("merge")
        self.assertEqual(merge["merged_through"], {"incidents": [900], "suites": [SUITE_A]})
        self.assertEqual([row["state"] for row in self.state()["statuses"]], ["success"])

    def slow_suite_broken_on_the_tip(self, readings=None):
        """The head's superseded run names a suite outside the tier, which the
        tip and the trial fail while the tier is green on both."""
        self.broken_tip()
        self.trial(suites={commit: {SLOW_SUITE: "fail"}
                           for commit in (MASTER_TIP, f"{HEAD_A}:{MASTER_TIP}")})
        self.reading_fixture.write_text(json.dumps({
            "default": {"verdict": "green", "suites": self.TIER}, **(readings or {})}),
            encoding="utf-8")
        self.set_heads({"10": self.red_head()}, self.head_run(failed=f"{SLOW_SUITE}@1"),
                       self.master_run(failed=f"{SLOW_SUITE}@2"))

    def tip_record(self):
        return lane.fleet_master_reading.read_commit_record(
            self.home / ".fleet", SLUG, MASTER_TIP)

    def test_a_suite_outside_the_tier_opens_the_incident_too(self):
        self.slow_suite_broken_on_the_tip()
        self.refused(f"PR #10: refused: master {MASTER_TIP[:9]} fails {SLOW_SUITE} "
                     "without this head")
        self.assertNotIn("statuses", self.state())
        self.assertEqual(self.told, [(900, MASTER_TIP, [SLOW_SUITE])])
        record = self.tip_record()
        self.assertEqual((record["verdict"], record["suites"], record["delivered_issue"]),
                         ("green", self.TIER, None))
        self.auto()
        (merge,) = self.events("merge")
        self.assertEqual(merge["merged_through"], {"incidents": [900], "suites": [SLOW_SUITE]})
        self.assertEqual(len(self.told), 1)

    def test_an_unread_tier_does_not_keep_the_tips_failure_back(self):
        self.slow_suite_broken_on_the_tip({MASTER_TIP: {"verdict": "unread"}})
        self.refused(f"fails {SLOW_SUITE} without this head")
        self.assertEqual(self.told, [(900, MASTER_TIP, [SLOW_SUITE])])
        self.assertEqual(self.tip_record()["verdict"], "unread")

    def test_a_failure_that_cannot_be_delivered_is_tried_again_and_alerts(self):
        self.slow_suite_broken_on_the_tip()
        self.undeliverable = {SLOW_SUITE}
        alert = self.home / ".fleet" / "alerts" / f"suite-incident-unread-{SLUG.replace('/', '_')}"
        for attempt in range(3):
            self.assertFalse(alert.exists(), attempt)
            err = self.refused(f"fails {SLOW_SUITE} without this head")
            self.assertEqual("not delivered: no answer" in err, attempt == 0)
        self.assertTrue(alert.exists())
        self.undeliverable.clear()
        self.refused(f"fails {SLOW_SUITE} without this head")
        self.assertEqual(self.told, [(900, MASTER_TIP, [SLOW_SUITE])])
        self.assertFalse(alert.exists())

    def test_an_incident_opened_by_half_the_failures_gets_the_rest_before_a_merge(self):
        self.broken_tip(SUITE_A)
        self.trial(failed=[SUITE_A], suites={
            MASTER_TIP: {SUITE_A: "fail", SLOW_SUITE: "fail"},
            f"{HEAD_A}:{MASTER_TIP}": {SLOW_SUITE: "fail"}})
        both = f"{SUITE_A}@1 {SLOW_SUITE}@2"
        self.set_heads({"10": self.red_head()}, self.head_run(failed=both),
                       self.master_run(failed=both))
        self.undeliverable = {SLOW_SUITE}
        self.refused(f"fails {SUITE_A}, {SLOW_SUITE} without this head")
        self.refused(f"master {MASTER_TIP[:9]} fails {SUITE_A}, {SLOW_SUITE}, "
                     "and the suite incident does not have all of that yet")
        self.assertEqual(self.told, [(900, MASTER_TIP, [SUITE_A])])
        self.assertNotIn("statuses", self.state())
        self.undeliverable.clear()
        self.auto()
        (merge,) = self.events("merge")
        self.assertEqual(merge["merged_through"],
                         {"incidents": [900], "suites": [SUITE_A, SLOW_SUITE]})
        self.assertEqual(self.told[1:], [(900, MASTER_TIP, [SLOW_SUITE])])

    def assert_the_replacement_is_told(self, suite):
        """Incident 901 has replaced 900, which was given `suite`."""
        self.assertEqual(self.told, [(900, MASTER_TIP, [suite])])
        self.undeliverable = {suite}
        self.refused(f"fails {suite}, and the suite incident does not have all of that yet")
        self.undeliverable.clear()
        self.auto()
        (merge,) = self.events("merge")
        self.assertEqual(merge["merged_through"], {"incidents": [901], "suites": [suite]})
        self.assertEqual(self.told[1:], [(901, MASTER_TIP, [suite])])

    def test_a_replacement_incident_is_told_before_a_merge(self):
        self.slow_suite_broken_on_the_tip()
        self.refused("without this head")
        self.open_incident(901)
        self.assert_the_replacement_is_told(SLOW_SUITE)

    def test_a_replacement_incident_is_told_with_no_local_record_left(self):
        self.slow_suite_broken_on_the_tip()
        self.refused("without this head")
        self.open_incident(901)
        for record in (self.home / ".fleet" / "trial-merge").rglob("*.json"):
            record.unlink()
        self.assert_the_replacement_is_told(SLOW_SUITE)

    def test_a_replacement_incident_is_told_what_the_tier_reading_gave_the_first(self):
        self.broken_tip(SUITE_A)
        self.refused("without this head")
        self.open_incident(901)
        self.assertEqual(self.tip_record()["delivered_issue"], 900)
        self.assert_the_replacement_is_told(SUITE_A)

    def test_an_incident_closed_on_a_broken_tip_is_opened_again(self):
        self.broken_tip(SUITE_A)
        self.refused("without this head")
        self.open_incident(None)
        self.refused(f"fails {SUITE_A} without this head")
        self.assertEqual(self.told[1:], [(901, MASTER_TIP, [SUITE_A])])
        self.auto()
        self.assertEqual(self.events("merge")[0]["merged_through"]["incidents"], [901])

    def test_an_incident_replaced_during_the_trial_is_not_merged_through(self):
        self.broken_tip(SUITE_A)
        self.refused("without this head")
        take = lane.fleet_trial_merge.take_trial

        def replaced(*args, **kwargs):
            self.open_incident(901)
            return take(*args, **kwargs)

        with mock.patch.object(lane.fleet_trial_merge, "take_trial", replaced):
            self.refused(f"fails {SUITE_A}, and the suite incident does not have all of that yet")
        self.auto()
        self.assertEqual(self.events("merge")[0]["merged_through"]["incidents"], [901])
        self.assertEqual(self.told[1:], [(901, MASTER_TIP, [SUITE_A])])

    def replace_incident(self, run):
        """`run` once with incident 900 replaced by 901 when delivery is
        already settled."""
        self.open_incident(900)
        return run(lambda: self.open_incident(901))

    def waits_for_delivery_to_the_replacement(self, run, merge_calls, **over):
        self.broken_tip(SUITE_A, **over)
        self.assert_stale(self.replace_incident(run), merge_calls,
                          "the open suite incidents changed, and what is open now may lack "
                          f"{SUITE_A}")
        self.assertEqual(self.told, [(900, MASTER_TIP, [SUITE_A])])
        self.auto()
        (merge,) = self.events("merge")
        self.assertEqual(merge["merged_through"], {"incidents": [901], "suites": [SUITE_A]})
        self.assertEqual(self.told[1:], [(901, MASTER_TIP, [SUITE_A])])

    def test_an_incident_replaced_after_delivery_is_not_merged_through(self):
        self.waits_for_delivery_to_the_replacement(self.auto_with_change_after_the_trial, 0)

    def test_an_incident_replaced_at_the_stack_refusal_is_not_merged_through(self):
        self.waits_for_delivery_to_the_replacement(self.auto_with_change_at_the_stack_refusal, 1,
                                                   stack=True)

    def merges_through_the_replacement(self, run, **over):
        self.broken_tip(**over)
        self.replace_incident(run)
        (merge,) = self.events("merge")
        self.assertEqual(merge["merged_through"], {"incidents": [901], "suites": []})
        self.assertEqual(self.told, [])

    def test_a_head_that_shares_no_failure_merges_through_the_replacement(self):
        self.merges_through_the_replacement(self.auto_with_change_after_the_trial)

    def test_a_stack_member_that_shares_no_failure_merges_through_the_replacement(self):
        self.merges_through_the_replacement(self.auto_with_change_at_the_stack_refusal,
                                            stack=True)

    def test_a_dry_run_gives_the_same_reason_and_opens_nothing(self):
        self.broken_tip(SUITE_A)
        self.auto()
        state = self.state()
        del state["master_red"]
        self.state_file.write_text(json.dumps(state), encoding="utf-8")
        self.told.clear()
        dry = self.run_in_process("--dry-run", "--repo", SLUG)
        self.assertIn(f"fails {SUITE_A} without this head", dry.stdout)
        self.assertIn("0 would merge", dry.stdout)
        self.assertEqual(self.told, [])

    def test_only_the_heads_own_suite_is_blamed_on_it(self):
        self.broken_tip(SUITE_A, SUITE_B)
        self.refused(f"trial red: {SUITE_B}")
        self.assertEqual(self.told, [(900, MASTER_TIP, [SUITE_A])])
        (status,) = self.state()["statuses"]
        self.assertEqual(status["state"], "failure")
        (comment,) = self.state()["pulls"]["10"]["comments"]
        self.assertIn(f"Failed suite(s): `{SUITE_B}`.", comment)
        self.assertNotIn(SUITE_A, comment + json.dumps(status))

    def test_a_tip_that_cannot_be_read_blames_nobody(self):
        self.broken_tip(SUITE_A, readings={SUITE_B: "pass"})
        self.refused(f"trial unread: host suite reading: no usable reading of {SUITE_A}")
        self.assertNotIn("statuses", self.state())
        self.assertEqual(self.told, [])


class QueueCompleteness(AutomergeCase):
    """More approved PRs than one 100-row page: the oldest must stay reachable."""

    COUNT = 101

    def set_full_queue(self):
        pulls = {str(n): eligible_pr(n, HEAD_B, draft=True) for n in range(2, self.COUNT + 1)}
        pulls["1"] = eligible_pr(1, HEAD_A)
        self.set_state(pulls)

    def stub(self, *args):
        return subprocess.run([sys.executable, str(self.bin / "gh"), *args], capture_output=True,
                              text=True, timeout=60, env=self.env, check=True).stdout

    def test_stub_truncates_like_gh(self):
        self.set_full_queue()
        listed = json.loads(self.stub("pr", "list", "--repo", SLUG, "--state", "open", "--base",
                                      "master", "--label", "fleet:approved", "--limit", "100",
                                      "--json", "number"))
        self.assertEqual(len(listed), 100)
        self.assertNotIn({"number": 1}, listed)
        jq = '.[] | select(any(.labels[]; .name == "fleet:approved")) | .number'
        page = self.stub("api", f"repos/{SLUG}/pulls?state=open&base=master&per_page=100",
                         "--jq", jq).split()
        self.assertEqual(len(page), 100)
        self.assertNotIn("1", page)

    def test_every_candidate_is_partitioned_and_the_oldest_merges(self):
        self.set_full_queue()
        dry = self.run_in_process("--dry-run", "--repo", SLUG)
        self.assertEqual(dry.returncode, 0, dry.stderr)
        self.assertIn(f"{self.COUNT} candidate(s), 1 would merge, 0 writes", dry.stdout)
        for n in range(1, self.COUNT + 1):
            self.assertIn(f"PR #{n}  ", dry.stdout)
        self.assert_no_writes()

        result = self.run_in_process("--auto", "--repo", SLUG)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn(f"candidates={self.COUNT} merged=1", result.stderr)
        self.assertEqual([e["pr"] for e in self.events("merge")], [1])
        self.assertEqual(self.state()["pulls"]["1"]["state"], "MERGED")

    def test_unreadable_candidate_list_fails_closed(self):
        bad = self.dir / "garbage-gh"
        bad.mkdir()
        self.env["PATH"] = f"{bad}{os.pathsep}{self.env['PATH']}"
        (bad / "gh").write_text("#!/usr/bin/env bash\necho garbage\n", encoding="utf-8")
        (bad / "gh").chmod(0o755)
        (bad / "gh.bat").write_text("@echo off\necho garbage\n", encoding="utf-8")
        dry = self.run_tool("--dry-run", "--repo", SLUG)
        self.assertEqual(dry.returncode, 1)
        self.assertIn("candidate list unreadable", dry.stdout)
        auto = self.run_tool("--auto", "--repo", SLUG)
        self.assertEqual(auto.returncode, 1)
        self.assertIn("candidate list unreadable", auto.stderr)
        self.assertEqual(self.events("merge"), [])


class AuditRecovery(AutomergeCase):
    def test_partial_audit_completes_on_the_next_run_without_a_second_merge(self):
        self.set_state({"10": eligible_pr(10, HEAD_A)}, comment_fail=True)
        first = self.run_tool("--auto", "--repo", SLUG)
        self.assertIn("audit step comment failed", first.stderr)
        self.assertEqual([e["event"] for e in self.events()],
                         ["merge", "branch-settled", "audit-error"])
        self.assertEqual(self.events("audit-error")[0]["step"], "comment")
        self.assertIn("fleet:auto-merged", self.state()["pulls"]["10"]["labels"])

        state = self.state()
        state["comment_fail"] = False
        self.state_file.write_text(json.dumps(state), encoding="utf-8")
        self.gh_log.write_text("")
        second = self.run_tool("--auto", "--repo", SLUG)
        self.assertIn("completing the audit left behind", second.stderr)
        self.assertEqual(self.gh_calls("pr merge"), [])
        self.assertEqual(len(self.state()["pulls"]["10"]["comments"]), 1)
        self.assertEqual([e["event"] for e in self.events()],
                         ["merge", "branch-settled", "audit-error", "audit-complete"])

        self.gh_log.write_text("")
        third = self.run_tool("--auto", "--repo", SLUG)
        self.assertNotIn("completing the audit", third.stderr)
        self.assertEqual(self.gh_calls("pr comment"), [])
        self.assertEqual(len(self.events()), 4)

    def recover_beside(self, key):
        """Audit comments posted when recovery finds one already in `key`."""
        self.set_state({"10": eligible_pr(10, HEAD_A)}, comment_fail=True)
        self.run_tool("--auto", "--repo", SLUG)
        state = self.state()
        state["comment_fail"] = False
        state["pulls"]["10"][key] = ["Auto-merged (class=rebless): approved by someone"]
        self.state_file.write_text(json.dumps(state), encoding="utf-8")
        self.gh_log.write_text("")
        self.run_tool("--auto", "--repo", SLUG)
        self.assertEqual(len(self.events("audit-complete")), 1)
        return len(self.gh_calls("pr comment"))

    def test_recovery_does_not_repost_its_own_audit_comment(self):
        self.assertEqual(self.recover_beside("comments"), 0)

    def test_an_outside_audit_comment_does_not_stand_in(self):
        self.assertEqual(self.recover_beside("outside_comments"), 1)

    def fail_every_step(self, failing):
        state = self.state()
        state["label_fail"] = state["comment_fail"] = failing
        self.state_file.write_text(json.dumps(state), encoding="utf-8")
        nit_fail = self.dir / "nit-fail"
        if failing:
            nit_fail.write_text("")
        elif nit_fail.exists():
            nit_fail.unlink()

    def test_one_pass_failing_every_step_is_one_attempt(self):
        self.fail_every_step(True)
        self.run_tool("--auto", "--repo", SLUG)
        errors = self.events("audit-error")
        self.assertEqual([e["step"] for e in errors], ["label", "comment", "nit-close"])

        self.fail_every_step(False)
        second = self.run_tool("--auto", "--repo", SLUG)
        self.assertIn("completing the audit left behind", second.stderr)
        self.assertNotIn("a human finishes it", second.stderr)
        self.assertEqual(len(self.events("audit-complete")), 1)
        self.assertIn("fleet:auto-merged", self.state()["pulls"]["10"]["labels"])
        self.assertEqual(len(self.state()["pulls"]["10"]["comments"]), 1)
        self.assertEqual({e["attempt"] for e in errors}, {1})

    def test_three_failed_passes_exhaust_the_budget(self):
        self.fail_every_step(True)
        for _ in range(3):
            self.run_tool("--auto", "--repo", SLUG)
        self.assertEqual(len(self.events("audit-error")), 9)
        self.assertEqual(sorted({e["attempt"] for e in self.events("audit-error")}), [1, 2, 3])
        self.fail_every_step(False)
        self.gh_log.write_text("")
        result = self.run_tool("--auto", "--repo", SLUG)
        self.assertIn("after 3 failed pass(es); a human finishes it", result.stderr)
        self.assertEqual(self.gh_calls("pr comment"), [])
        self.assertEqual(self.events("audit-complete"), [])

    def test_recovered_comment_states_the_merge_hold(self):
        self.set_state({"10": eligible_pr(10, HEAD_A)}, comment_fail=True)
        self.run_tool("--auto", "--repo", SLUG)
        self.assertEqual(self.events("merge")[0]["hold_secs"], 0)
        self.write_conf("FLEET_AUTOMERGE_CLASSES=rebless\nFLEET_AUTOMERGE_HOLD_SECS=1800\n")
        state = self.state()
        state["comment_fail"] = False
        self.state_file.write_text(json.dumps(state), encoding="utf-8")
        self.run_tool("--auto", "--repo", SLUG)
        comments = self.state()["pulls"]["10"]["comments"]
        self.assertEqual(len(comments), 1)
        self.assertIn("hold 0s elapsed", comments[0])
        self.assertNotIn("1800", comments[0])

    def test_audit_retries_are_bounded(self):
        self.set_state({"10": eligible_pr(10, HEAD_A)}, comment_fail=True)
        for _ in range(4):
            self.run_tool("--auto", "--repo", SLUG)
        self.assertEqual(len(self.events("audit-error")), 3)
        self.gh_log.write_text("")
        result = self.run_tool("--auto", "--repo", SLUG)
        self.assertIn("a human finishes it", result.stderr)
        self.assertEqual(self.gh_calls("pr comment"), [])
        self.assertEqual(len(self.gh_calls("pr merge")), 0)


class Rollbacks(AutomergeCase):
    def merged_ledger(self):
        self.run_tool("--auto", "--repo", SLUG)
        self.assertEqual(len(self.events("merge")), 1)

    def test_no_revert_records_nothing(self):
        self.merged_ledger()
        result = self.run_tool("--reconcile", "--repo", SLUG)
        self.assertIn("rollbacks recorded=0", result.stderr)
        self.assertEqual(self.events("rollback"), [])

    def test_exact_revert_records_one_rollback_once(self):
        self.merged_ledger()
        state = self.state()
        state["reverts"] = [{"number": 20, "title": 'Revert "test(macos): re-bless 10"',
                             "body": f"Reverts {SLUG}#10\n", "mergeCommit": {"oid": "r" * 40}}]
        self.state_file.write_text(json.dumps(state), encoding="utf-8")
        self.run_tool("--reconcile", "--repo", SLUG)
        self.run_tool("--reconcile", "--repo", SLUG)
        rollbacks = self.events("rollback")
        self.assertEqual(len(rollbacks), 1)
        self.assertEqual((rollbacks[0]["pr"], rollbacks[0]["revert_pr"]), (10, 20))
        self.assertEqual(rollbacks[0]["merge_sha"], "m" * 39 + "0")
        self.assertEqual(rollbacks[0]["revert_merge_sha"], "r" * 40)

    def test_two_reverts_of_one_pr_record_one_rollback(self):
        self.merged_ledger()
        state = self.state()
        state["reverts"] = [
            {"number": 20, "title": 'Revert "test(macos): re-bless 10"',
             "body": f"Reverts {SLUG}#10\n", "mergeCommit": {"oid": "r" * 40}},
            {"number": 21, "title": 'Revert "test(macos): re-bless 10"',
             "body": f"Reverts {SLUG}#10\n", "mergeCommit": {"oid": "s" * 40}},
        ]
        self.state_file.write_text(json.dumps(state), encoding="utf-8")
        result = self.run_tool("--reconcile", "--repo", SLUG)
        self.assertIn("rollbacks recorded=1", result.stderr)
        self.run_tool("--reconcile", "--repo", SLUG)
        rollbacks = self.events("rollback")
        self.assertEqual(len(rollbacks), 1)
        self.assertEqual((rollbacks[0]["pr"], rollbacks[0]["revert_pr"]), (10, 20))

    def test_lookalikes_do_not_count(self):
        self.merged_ledger()
        state = self.state()
        state["reverts"] = [
            {"number": 21, "title": 'Revert "something else"', "body": "no backlink here",
             "mergeCommit": {"oid": "1" * 40}},
            {"number": 22, "title": "fix: undo the re-bless", "body": f"Reverts {SLUG}#10",
             "mergeCommit": {"oid": "2" * 40}},
            {"number": 23, "title": 'Revert "x"', "body": f"Reverts {SLUG}#100",
             "mergeCommit": {"oid": "3" * 40}},
        ]
        self.state_file.write_text(json.dumps(state), encoding="utf-8")
        self.run_tool("--reconcile", "--repo", SLUG)
        self.assertEqual(self.events("rollback"), [])

    def unrelated_reverts(self, count, start=1000):
        return [{"number": start + i, "title": f'Revert "unrelated {i}"',
                 "body": f"Reverts {SLUG}#{start + i + 5000}\n",
                 "mergeCommit": {"oid": "u" * 40}} for i in range(count)]

    def test_backlink_past_the_first_hundred_reverts_is_found(self):
        self.merged_ledger()
        state = self.state()
        state["reverts"] = self.unrelated_reverts(100) + [
            {"number": 20, "title": 'Revert "test(macos): re-bless 10"',
             "body": f"Reverts {SLUG}#10\n", "mergeCommit": {"oid": "r" * 40}}]
        self.state_file.write_text(json.dumps(state), encoding="utf-8")
        result = self.run_tool("--reconcile", "--repo", SLUG)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("rollbacks recorded=1", result.stderr)
        self.assertEqual([(e["pr"], e["revert_pr"]) for e in self.events("rollback")], [(10, 20)])

    def test_scan_is_bounded_by_the_oldest_pending_merge(self):
        self.merged_ledger()
        state = self.state()
        state["reverts"] = [
            {"number": 20, "title": 'Revert "test(macos): re-bless 10"',
             "body": f"Reverts {SLUG}#10\n", "mergeCommit": {"oid": "r" * 40},
             "mergedAt": "2026-10-20T13:00:00Z"},
            {"number": 5, "title": 'Revert "test(macos): re-bless 10"',
             "body": f"Reverts {SLUG}#10\n", "mergeCommit": {"oid": "o" * 40},
             "mergedAt": "2026-10-01T00:00:00Z"}]
        self.state_file.write_text(json.dumps(state), encoding="utf-8")
        self.run_tool("--reconcile", "--repo", SLUG)
        self.assertEqual(self.state()["searches"], ["Revert in:title merged:>=2026-10-19"])
        self.assertEqual([e["revert_pr"] for e in self.events("rollback")], [20])

    def test_search_ceiling_fails_closed(self):
        self.merged_ledger()
        state = self.state()
        state["reverts"] = self.unrelated_reverts(1000) + [
            {"number": 20, "title": 'Revert "test(macos): re-bless 10"',
             "body": f"Reverts {SLUG}#10\n", "mergeCommit": {"oid": "r" * 40}}]
        self.state_file.write_text(json.dumps(state), encoding="utf-8")
        result = self.run_tool("--reconcile", "--repo", SLUG)
        self.assertEqual(result.returncode, 1)
        self.assertIn("reconcile incomplete: 1000 merged reverts match", result.stderr)
        self.assertEqual(self.events("rollback"), [])
        incomplete = self.events("rollback-scan-incomplete")
        self.assertEqual([(e["read"], e["recorded"]) for e in incomplete], [(1000, 0)])

    def test_reconcile_without_merges_queries_nothing(self):
        result = self.run_tool("--reconcile", "--repo", SLUG)
        self.assertEqual(result.returncode, 0)
        self.assertEqual(self.gh_calls("pr list"), [])


if __name__ == "__main__":
    unittest.main()
