# Fixtures for the three suites that run reconcile R12 (fleet:checks-red) end to
# end: test_fleet_claim_reconcile_checks_red.sh (the handoff),
# test_fleet_claim_reconcile_checks_red_holds.sh (when it does not happen) and
# test_fleet_claim_reconcile_checks_red_ungraded.sh (a base master never graded).
# Sourced, never executed, after lib_assert.sh and hermetic_poison_gh_env, with
# SCRIPT_DIR, FLEET_CLAIM and TMPROOT set.
#
# gh is a fail-closed PATH stub answering from canned JSON and logging every
# call. Label edits take effect on every later read. A head's workflow runs are
# derived from its rollup. state.json, the master-CI marker and the alert files
# are real files under a sandboxed HOME. R12's clock is pinned one hour after the
# failed checks, inside the bound on an unread failure.
#
# A reconcile pass is most of a case's cost and the runner gives a suite 120
# seconds, so these suites run one case of each kind. A combination that differs
# only in a comment's author or in an approved head's labels, base or check
# states is a row in test_fleet_checks_red.py, which calls the decision directly.

unset FLEET_DISPATCH_ID FLEET_ROLE_MODEL FLEET_DISPATCH_TARGET FLEET_DISPATCH_KIND \
    FLEET_CLAIM_STALE_SECS FLEET_CLAIM_CROSSHOST_STALE_SECS FLEET_AMEND_SNAPSHOTS_DIR \
    FLEET_MASTER_CI_INTERVAL_SECS
export HOME="$TMPROOT/home"
export FLEET_CLAIMS_DIR="$TMPROOT/claims"
export FLEET_RESERVATIONS_DIR="$TMPROOT/reservations"
export FLEET_HEARTBEATS_DIR="$TMPROOT/heartbeats"
export FLEET_STATE_DIR="$TMPROOT/state"
export FLEET_ORPHANS_DIR="$TMPROOT/orphans"
export FLEET_ALERTS_DIR="$TMPROOT/alerts"
export FLEET_TEST_HOST="mac"
export FLEET_CLAIM_NO_SLEEP=1
export FLEET_SKIP_CLONE_FRESHNESS=1
BOUND=1794326806  # four hours after T_FAIL
export FLEET_CHECKS_RED_NOW=$((BOUND - 3 * 3600))

export STUB_DATA="$TMPROOT/data"
mkdir -p "$STUB_DATA"
CALLS="$STUB_DATA/calls.log"
STUB_BIN="$TMPROOT/bin"; mkdir -p "$STUB_BIN"
cat > "$STUB_BIN/gh_stub.py" <<'PY'
import json, os, re, sys
data = os.environ["STUB_DATA"]
argv = sys.argv[1:]
LABEL = "fleet:checks-red"
APPROVED = "fleet:approved"
EVENTS_JQ = ('.[] | select(.event == "base_ref_changed" or '
             '.event == "automatic_base_change_succeeded" or .label.name == "%s" '
             'or .label.name == "%s") | {event, created_at, label}' % (LABEL, APPROVED))
SLUG = "repos/jakildev/IrredenEngine"
BASE = "b" * 40

def load(name, default):
    try:
        with open(os.path.join(data, name)) as fh:
            return json.load(fh)
    except (OSError, ValueError):
        return default

def save(name, value):
    with open(os.path.join(data, name), "w") as fh:
        json.dump(value, fh)

def opt(flag):
    return argv[argv.index(flag) + 1] if flag in argv else None

def opts(flag):
    return [argv[i + 1] for i, arg in enumerate(argv) if arg == flag]

def flag_file(name):
    return os.path.exists(os.path.join(data, name))

def fail(text, code=1):
    print(text, file=sys.stderr)
    sys.exit(code)

def tick():
    """GitHub's clock: one minute later at every write."""
    n = load("clock", 0) + 1
    save("clock", n)
    return "2026-11-10T13:%02d:00Z" % n

def edited(number, labels):
    """`labels` with every edit made so far applied."""
    names = [l["name"] for l in labels]
    for edit in load("edits.json", {}).get(str(number), []):
        names = [n for n in names if n not in edit["remove"]]
        names += [n for n in edit["add"] if n not in names]
    return [{"name": n} for n in names]

def live(number, advance):
    """The queued live read: served in order, the last one repeating."""
    reads = load("live-%s.json" % number, None)
    if reads is None:
        fail("gh stub: no live fixture for PR %s" % number)
    n = load("live-%s.count" % number, 0)
    if advance:
        save("live-%s.count" % number, n + 1)
    else:
        n = max(n - 1, 0)
    read = dict(reads[min(n, len(reads) - 1)])
    read["labels"] = edited(number, read["labels"])
    return read

def run_id(node):
    match = re.search(r"/actions/runs/(\d+)/", node.get("detailsUrl") or "")
    return int(match.group(1)) if match else None

def head_runs(sha):
    """The workflow runs behind the head's rollup, plus runs-extra.json."""
    runs = {}
    for read in load("live-5101.json", []):
        if read["headRefOid"] != sha:
            continue
        for node in read["statusCheckRollup"]:
            if run_id(node) is None:
                continue
            runs[run_id(node)] = {
                "id": run_id(node), "created_at": "2026-11-10T11:30:00Z",
                "path": ".github/workflows/%s.yml" % node["workflowName"].lower().replace(" ", "-"),
                "status": node["status"].lower(),
                "conclusion": (node["conclusion"] or "").lower() or None}
    return list(runs.values()) + load("runs-extra.json", [])

def api(path):
    if flag_file("api-fails"):
        fail("gh: Bad Gateway (HTTP 502)")
    if path == SLUG:
        return {"default_branch": "master"}
    match = re.match(SLUG + r"/pulls/(\d+)$", path)
    if match:
        read = live(match.group(1), advance=False)
        return {"head": {"sha": read["headRefOid"]}, "labels": read["labels"]}
    match = re.match(SLUG + r"/actions/runs\?head_sha=(\w+)&per_page=100$", path)
    if match:
        return {"workflow_runs": head_runs(match.group(1))}
    match = re.match(SLUG + r"/actions/workflows/([\w.-]+)/runs\?branch=master"
                     r"&head_sha=(\w+)&per_page=100$", path)
    if match:
        history = load("master-history.json", {}).get(match.group(1))
        if history is not None:
            return {"workflow_runs": [run for run in history
                                      if run.get("head_sha") == match.group(2)]}
        run = {"id": 9001, "head_sha": BASE, "status": "completed",
               "conclusion": "success", "created_at": "2026-11-10T09:00:00Z"}
        run.update(load("master.json", {}).get(match.group(1), {}))
        return {"workflow_runs": [run] if match.group(2) == BASE else []}
    match = re.match(SLUG + r"/actions/workflows/([\w.-]+)/runs\?branch=master"
                     r"&status=completed&per_page=20$", path)
    if match:
        history = load("master-history.json", {}).get(match.group(1))
        if history is not None:
            return {"workflow_runs": [run for run in history
                                      if run.get("status") == "completed"]}
        run = {"id": 9001, "head_sha": BASE, "status": "completed",
               "conclusion": "success", "created_at": "2026-11-10T09:00:00Z"}
        run.update(load("master.json", {}).get(match.group(1), {}))
        return {"workflow_runs": [run]}
    match = re.match(SLUG + r"/actions/workflows/([\w.-]+)/runs\?(branch=master|event=pull_request)"
                     r"&created=([\w:-]+)\.\.([\w:-]+|\*)&per_page=100$", path)
    if match:
        workflow, query, start, end = match.groups()
        rows = load("master-history.json" if query == "branch=master" else "pr-runs.json", {})
        return {"workflow_runs": [run for run in rows.get(workflow, [])
                                  if start <= run["created_at"]
                                  and (end == "*" or run["created_at"] <= end)]}
    if path == SLUG + "/contents/scripts/ratchet_registry.py?ref=master":
        return {"sha": "1" * 40}
    if path == SLUG + "/contents/scripts/check_ratchet_baseline_edits.py?ref=master":
        return {"sha": "2" * 40}
    match = re.match(SLUG + r"/commits/(\w+)/status$", path)
    if match:
        override = load("baseline-status.json", None)
        if override is not None:
            return override
        reads = load("live-5101.json", [])
        row = next((read for read in reversed(reads)
                    if read.get("headRefOid") == match.group(1)), {})
        base = "9" * 40 if row.get("baseRefName", "master") != "master" else "master"
        labelled = any(label.get("name") == "human:baseline-raise"
                       for label in row.get("labels", []))
        return {"statuses": [{"context": "baseline-edits", "state": "SUCCESS",
                              "description": "b:%s;l:%d;r:%s;c:%s" %
                              (base, labelled, "1" * 40, "2" * 40)}]}
    if path.startswith(SLUG + "/git/ref/heads/"):
        return {"object": {"sha": "9" * 40}}
    match = re.match(SLUG + r"/actions/runs/(\d+)/jobs\?per_page=100$", path)
    if match:
        run_id = int(match.group(1))
        known = [run for name in ("master-history.json", "pr-runs.json")
                 for runs in load(name, {}).values() for run in runs]
        history = next((run for run in known if run.get("id") == run_id), None) or {}
        conclusion = (history.get("job") or history.get("conclusion") or
                      ("success" if match.group(1) == "9001" else "failure"))
        job = {"id": int(match.group(1)) * 10, "conclusion": conclusion, "steps": [{"number": 1}]}
        if match.group(1) in load("never-started.json", []):
            job["steps"] = []
        return {"jobs": [job]}
    match = re.match(SLUG + r"/check-runs/(\d+)/annotations\?per_page=100$", path)
    if match:
        run = str(int(match.group(1)) // 10)
        if run in load("never-started.json", []):
            return [{"annotation_level": "failure", "message": "spending limit"}]
        suites = load("suites.json", {}).get(run)
        return [{"title": "fleet-tests failed suites", "message": suites}] if suites else []
    match = (re.match(SLUG + r"/compare/(\w+)\.\.\.master\?per_page=100$", path)
             or re.match(SLUG + r"/commits\?sha=(\w+)&per_page=100$", path))
    if match:
        commits = [{"sha": run["head_sha"], "commit": {"committer": {"date": run["created_at"]}}}
                   for runs in load("master-history.json", {}).values() for run in runs]
        at = next((i for i, row in enumerate(commits) if row["sha"] == match.group(1)), -1)
        if "/commits?" in path:
            return commits[at::-1]
        return {"status": "ahead", "total_commits": len(commits) - at - 1,
                "commits": commits[at + 1:]}
    if path.startswith(SLUG + "/compare/master..."):
        return {"status": "ahead", "total_commits": 1, "commits": [{"parents": [{}]}]}
    return None

with open(os.path.join(data, "calls.log"), "a") as fh:
    fh.write(" ".join(argv) + "\n")

if argv[:2] == ["pr", "list"]:
    print(json.dumps([dict(pr, labels=edited(pr["number"], pr["labels"]))
                      for pr in load("prs.json", [])]))
elif argv[:2] == ["issue", "list"]:
    print("[]")
elif argv[:2] == ["pr", "view"] and opt("--json") == "labels" and opt("--jq") == ".labels[].name":
    for label in live(argv[2], advance=False)["labels"]:
        print(label["name"])
elif argv[:2] == ["pr", "view"] and "statusCheckRollup" in (opt("--json") or ""):
    print(json.dumps(live(argv[2], advance=True)))
elif argv[:2] in (["pr", "edit"], ["issue", "edit"]) and (opts("--add-label") or opts("--remove-label")):
    if flag_file("edit-fails"):
        fail("'%s' not found" % LABEL)
    edits = load("edits.json", {})
    edits.setdefault(argv[2], []).append({"add": opts("--add-label"),
                                          "remove": opts("--remove-label")})
    save("edits.json", edits)
    events, now = load("events.json", {}), tick()
    events.setdefault(argv[2], []).extend(
        {"event": event, "created_at": now, "label": {"name": name}}
        for event, flag in (("labeled", "--add-label"), ("unlabeled", "--remove-label"))
        for name in opts(flag) if name in (LABEL, APPROVED))
    save("events.json", events)
elif argv[:2] == ["issue", "comment"] and opt("--body-file"):
    if flag_file("comment-fails"):
        fail("gh: Bad Gateway (HTTP 502)")
    comments = load("comments.json", {})
    comments.setdefault(argv[2], []).append({"body": open(opt("--body-file")).read(),
                                             "created_at": tick(),
                                             "user": {"login": "jakildev", "type": "User"},
                                             "performed_via_github_app": None})
    save("comments.json", comments)
    print("https://example.invalid/comment")
elif argv[:1] == ["api"] and argv[1].endswith("/events") and "--paginate" in argv:
    if opt("--jq") != EVENTS_JQ:
        fail("gh stub: unmodelled --jq %r" % opt("--jq"), 64)
    n = argv[1].split("/issues/")[1].split("/")[0]
    for e in [] if flag_file("events-lag") else load("events.json", {}).get(n, []):
        print(json.dumps(e))
elif argv[:1] == ["api"] and "/comments?per_page=100" in argv[1] and "--paginate" in argv:
    if flag_file("comments-unreadable"):
        fail("gh: Bad Gateway (HTTP 502)")
    n = argv[1].split("/issues/")[1].split("/")[0]
    rows = load("comments.json", {}).get(n, [])
    if "&since=" in argv[1]:
        since = argv[1].split("&since=")[1]
        rows = [row for row in rows if row["created_at"] >= since]
    print(json.dumps([rows] if "--slurp" in argv else rows))
elif len(argv) == 3 and argv[2] == "--paginate" and re.match(
        SLUG + r"/pulls/\d+/reviews\?per_page=100$", argv[1]):
    if flag_file("reviews-fail"):
        fail("gh: Bad Gateway (HTTP 502)")
    print(json.dumps(load("reviews.json", [])))
elif argv[:2] == ["api", "--paginate"] and "labels=fleet:state-drift" in argv[2]:
    pass  # no open drift tracker
elif argv[:1] == ["repo"]:
    sys.exit(1)
elif argv[:1] == ["api"] and len(argv) == 2 and api(argv[1]) is not None:
    print(json.dumps(api(argv[1])))
# R17's read of the repository's label list, with no merge hold's name in it.
elif argv[:1] == ["api"] and len(argv) == 2 and re.fullmatch(
        r"repos/jakildev/(?:IrredenEngine|irreden)/labels\?per_page=100&page=1", argv[1]):
    print("[]")
elif argv[:1] == ["api"] and len(argv) == 2 and re.match(
        SLUG + r"/actions/jobs/\d+/logs$", argv[1]):
    run = int(argv[1].split("/jobs/")[1].split("/")[0]) // 10
    tested = next((row["tested"] for rows in load("pr-runs.json", {}).values()
                   for row in rows if row["id"] == run), BASE)
    print("Merge %s into %s" % ("a" * 40, tested))
else:
    print("gh stub: unmodelled call: %s" % " ".join(argv), file=sys.stderr)
    with open(os.path.join(data, "unmodelled.log"), "a") as fh:
        fh.write(" ".join(argv) + "\n")
    sys.exit(64)
PY
cat > "$STUB_BIN/gh" <<'GH'
#!/usr/bin/env bash
exec python3 "$(dirname "$0")/gh_stub.py" "$@"
GH
chmod +x "$STUB_BIN/gh"
export PATH="$STUB_BIN:$PATH"

SLUG="jakildev/IrredenEngine"
H1="1111111110000000000000000000000000000001"
H2="2222222220000000000000000000000000000002"
T_FAIL="2026-11-10T12:06:46Z"

# A rollup: <name>:<workflow>:<status>:<conclusion>:<completedAt>[:<run id>],
# comma-separated. Without a run id each check gets one from its name. The
# workflow `@status` makes a commit StatusContext:
# <context>:@status:<state>::<startedAt>.
rollup() {
    python3 - "$1" <<'PY'
import json, sys, zlib
out = []
for spec in filter(None, sys.argv[1].split(",")):
    name, wf, status, conclusion, rest = spec.split(":", 4)
    if wf == "@status":
        out.append({"__typename": "StatusContext", "context": name, "state": status,
                    "startedAt": rest or None, "targetUrl": "https://x.invalid/" + name})
        continue
    done, sep, run = rest.partition("Z:")
    done += "Z" if sep else ""
    run = run or str(10000 + zlib.crc32(name.encode()) % 80000)
    out.append({"__typename": "CheckRun", "name": name, "workflowName": wf,
                "status": status, "conclusion": conclusion or None,
                "completedAt": done or None,
                "detailsUrl": "https://x.invalid/actions/runs/%s/job/1" % run})
print(json.dumps(out))
PY
}
GREEN_SET="comment-refs:Comment Refs:COMPLETED:SUCCESS:2026-11-10T11:30:00Z,whitespace:Whitespace:COMPLETED:SUCCESS:2026-11-10T11:30:00Z"
RED_BUILD="$GREEN_SET,linux-build:Engine Tests:COMPLETED:FAILURE:$T_FAIL:701"
GREEN_BUILD="$GREEN_SET,linux-build:Engine Tests:COMPLETED:SUCCESS:$T_FAIL:701"
RED_PERF="perf-gate:Perf Gate:COMPLETED:FAILURE:$T_FAIL:702"
AGGREGATE_RED="all-checks:@status:FAILURE::2026-11-10T12:07:00Z"

# Fresh surfaces for PR 5101: <cached-labels> <cached-checks> <cached-head>
# [not_started]. The reconcile PR list carries the same labels. The state
# record sits under the repo key $ARM_REPO_KEY (default engine); ARM_CHILD=1
# adds an open PR stacked on this one, and ARM_BASE=<branch> bases this one on
# an open parent PR's branch.
arm() {
    rm -rf "$FLEET_CLAIMS_DIR" "$FLEET_RESERVATIONS_DIR" "$FLEET_HEARTBEATS_DIR" \
        "$FLEET_STATE_DIR" "$FLEET_ORPHANS_DIR" "$FLEET_ALERTS_DIR" "$STUB_DATA"
    mkdir -p "$FLEET_CLAIMS_DIR" "$FLEET_RESERVATIONS_DIR" "$FLEET_HEARTBEATS_DIR" \
        "$FLEET_STATE_DIR/dispatch" "$FLEET_STATE_DIR/seen-hashes" "$FLEET_ORPHANS_DIR" \
        "$FLEET_ALERTS_DIR" "$STUB_DATA"
    date +%s > "$FLEET_STATE_DIR/seen-hashes/master-ci.last-run"
    python3 - "$1" "$2" "$3" "${4:-}" "$STUB_DATA/prs.json" "$FLEET_STATE_DIR/state.json" \
        "${ARM_REPO_KEY:-engine}" "${ARM_CHILD:-}" "${ARM_BASE:-master}" <<'PY'
import json, sys, time
labels, checks, head, not_started, prs_path, state_path, repo_key, child, base = sys.argv[1:]
labels = [l for l in labels.split(",") if l]
json.dump([{"number": 5101, "headRefName": "claude/fleet-thing-5100",
            "body": "Closes #5100", "labels": [{"name": l} for l in labels]}],
          open(prs_path, "w"))
record = {"number": 5101, "labels": sorted(labels), "checks": checks, "headRefOid": head,
          "headRefName": "claude/fleet-thing-5100", "baseRefName": base}
if not_started:
    record["not_started"] = not_started
records = [record]
if base != "master":
    records.append({"number": 5103, "labels": ["fleet:approved"], "checks": "green",
                    "headRefOid": "d" * 40, "headRefName": base, "baseRefName": "master"})
if child:
    records.append({"number": 5102, "labels": [], "checks": "green", "headRefOid": "c" * 40,
                    "headRefName": "claude/child", "baseRefName": "claude/fleet-thing-5100"})
json.dump({"generated_at": time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime()),
           "repos": {repo_key: {"prs": records, "tasks": {"open": [], "in_progress": []}}}},
          open(state_path, "w"))
PY
    [[ ",$1," != *,fleet:approved,* ]] || event labeled "2026-11-10T08:00:00Z" fleet:approved
    : > "$CALLS"
}
# The PR as the next pass finds it: <cached-checks> <head> <rollup-spec>. Its
# labels, comments and events carry over.
advance() {
    python3 - "$1" "$2" "$FLEET_STATE_DIR/state.json" <<'PY'
import json, sys
checks, head, path = sys.argv[1:]
state = json.load(open(path))
state["repos"]["engine"]["prs"][0].update(checks=checks, headRefOid=head)
json.dump(state, open(path, "w"))
PY
    rm -f "${STUB_DATA:?}"/live-5101.*
    live "fleet:approved" "$2" "$3"
}
set_labels() { "$STUB_BIN/gh" pr edit 5101 "$@"; }
break_gh() { : > "$STUB_DATA/$1"; }  # <stub flag file>
mend_gh() { rm -f "${STUB_DATA:?}/${1:?}"; }
# One live read of PR 5101 (repeat the call to queue further reads):
# <labels> <head> <rollup-spec>; LIVE_BASE overrides.
live() {
    python3 - "$1" "$2" "$(rollup "$3")" "$STUB_DATA/live-5101.json" \
        "${LIVE_BASE:-master}" <<'PY'
import json, os, sys
labels, head, rollup, path, base = sys.argv[1:]
reads = json.load(open(path)) if os.path.exists(path) else []
reads.append({"number": 5101, "state": "OPEN", "headRefOid": head,
              "headRefName": "claude/fleet-thing-5100", "baseRefName": base,
              "mergeable": "MERGEABLE",
              "labels": [{"name": l} for l in labels.split(",") if l],
              "statusCheckRollup": json.loads(rollup)})
json.dump(reads, open(path, "w"))
PY
}
event() {  # <event> <created_at> [label]
    python3 - "$1" "$2" "${3:-fleet:checks-red}" "$STUB_DATA/events.json" <<'PY'
import json, os, sys
event, at, label, path = sys.argv[1:]
data = json.load(open(path)) if os.path.exists(path) else {}
data.setdefault("5101", []).append({"event": event, "created_at": at,
                                    "label": {"name": label}
                                    if event.endswith("labeled") else None})
json.dump(data, open(path, "w"))
PY
}
# The comment and label event a route of <head> by a failed linux-build leaves
# behind. The head was approved again since.
seed_routed() {  # <route> <head>
    seed_entry "$1" "$2"
    event labeled "2026-11-10T07:00:01Z"
}
# The comment alone. AUTHOR is who posted it, `<login>` or `<app>[bot]:<owner>`;
# `<login>:<owner>` is a person posting through that owner's App.
seed_entry() {  # <route> <head>
    PYTHONPATH="$SCRIPT_DIR" python3 - "$1" "$2" "$STUB_DATA/comments.json" "${AUTHOR:-jakildev}" <<'PY' || bad "fixture: no ledger entry seeded"
import json, os, sys
import fleet_checks_red as subject
route, head, path, author = sys.argv[1:]
login, _, app_owner = author.partition(":")
data = json.load(open(path)) if os.path.exists(path) else {}
data.setdefault("5101", []).append({
    "created_at": "2026-11-10T07:00:00Z",
    "user": {"login": login, "type": "Bot" if login.endswith("[bot]") else "User"},
    "performed_via_github_app": {"owner": {"login": app_owner}} if app_owner else None,
    "body": subject.evidence_body({
    "route": route, "head": head, "prior": None,
    "comparisons": {"701": {"base": "b" * 40, "master_run": 9001}},
    "runs": [["linux-build", "https://x.invalid/actions/runs/701/job/1"]]})})
json.dump(data, open(path, "w"))
PY
}
master_alert() {  # <workflow file>
    cat > "$FLEET_ALERTS_DIR/scout-master-ci-$1" <<EOF
master CI red: $1
workflow=$1
run=700
sha=$H1
created_at=2026-11-10T12:00:00Z
url=https://example.invalid/runs/700
issue=900
EOF
}
master_run() {  # <workflow file> <conclusion> <created_at>
    printf '{"%s": {"conclusion": "%s", "created_at": "%s"}}\n' "$1" "$2" "$3" > "$STUB_DATA/master.json"
}
baseline_status() {  # <state> <description>
    python3 - "$1" "$2" "$STUB_DATA/baseline-status.json" <<'PY'
import json, sys
state, description, path = sys.argv[1:]
json.dump({"statuses": [{"context": "baseline-edits", "state": state,
                          "description": description}]}, open(path, "w"))
PY
}
MASTER_RUN=9001  # the stub's id for master's newest run of every workflow
failed_suites() {  # <run id> <annotation message>; empty removes the annotation
    python3 - "$1" "$2" "$STUB_DATA/suites.json" <<'PY'
import json, os, sys
run, message, path = sys.argv[1:]
data = json.load(open(path)) if os.path.exists(path) else {}
data[run] = message
json.dump(data, open(path, "w"))
PY
}
# Master's Engine Tests runs around the base the head tested, whose own run was
# cancelled: a green graded run on each side, a skipped-job one nearer than it.
ungraded_base() {
    python3 - "$STUB_DATA/master-history.json" <<'PY'
import json, sys
rows = ((8001, "c", "08:00", "success", "success"), (8002, "d", "08:30", "success", "skipped"),
        (9001, "b", "09:00", "cancelled", "cancelled"),
        (9002, "e", "10:00", "success", "skipped"), (9003, "f", "10:30", "success", "success"))
json.dump({"engine-tests.yml": [
    {"id": run, "head_sha": sha * 40, "status": "completed", "conclusion": conclusion,
     "job": job, "created_at": "2026-11-10T%s:00Z" % at}
    for run, sha, at, conclusion, job in rows]}, open(sys.argv[1], "w"))
PY
}
# Another pull request's failed Engine Tests run on that base, run id 9500.
other_failure() {
    printf '%s\n' '{"engine-tests.yml":[{"id":9500,"head_branch":"claude/other","status":"completed","conclusion":"failure","created_at":"2026-11-10T09:10:00Z","tested":"bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb","pull_requests":[{"number":5300,"base":{"ref":"master"}}]}]}' > "$STUB_DATA/pr-runs.json"
}
reconcile() { "$FLEET_CLAIM" reconcile "$@" --repo "${RECONCILE_SLUG:-$SLUG}" 2>&1 || true; }
writes() { grep -cE '^(issue|pr) (edit|comment)|^api .*-X' "$CALLS" || true; }
edits() { grep -cE '^(issue|pr) edit 5101 ' "$CALLS" || true; }
removed() { grep -cxF -- "issue edit 5101 --repo $SLUG --remove-label fleet:checks-red" "$CALLS" || true; }
commented() { grep -c '^issue comment 5101 ' "$CALLS" || true; }
unmodelled() { cat "$STUB_DATA/unmodelled.log" 2>/dev/null || true; }
labels_now() {  # the labels of the last live read after every edit, sorted
    python3 - "$STUB_DATA" <<'PY'
import json, os, sys
data = sys.argv[1]
names = [l["name"] for l in json.load(open(os.path.join(data, "live-5101.json")))[-1]["labels"]]
path = os.path.join(data, "edits.json")
for edit in json.load(open(path)).get("5101", []) if os.path.exists(path) else []:
    names = [n for n in names if n not in edit["remove"]]
    names += [n for n in edit["add"] if n not in names]
print(" ".join(sorted(names)))
PY
}
comment_body() {  # <index>; empty when no such comment was posted
    python3 - "$STUB_DATA/comments.json" "$1" <<'PY'
import json, os, sys
path, index = sys.argv[1], int(sys.argv[2])
bodies = json.load(open(path)).get("5101", []) if os.path.exists(path) else []
print(bodies[index]["body"] if index < len(bodies) else "")
PY
}
assert_quiet() {  # <case>: a full --apply pass makes no finding and no write
    local out
    : > "$CALLS"; out=$(reconcile --apply)
    assert_absent "$out" "[R12" "$1: no finding"
    assert_eq "$(writes)" 0 "$1: nothing is written"
    assert_eq "$(unmodelled)" "" "$1: no unmodelled gh call"
    LAST_OUT="$out"
}
R12_AUTHOR="[R12 fix ] $SLUG pr#5101: hand off to the author lane"
R12_HUMAN="[R12 fix ] $SLUG pr#5101: hand off to a human"
R12_REMOVE="[R12 fix ] $SLUG pr#5101: remove fleet:checks-red"
ON_MASTER="fleet:approved,fleet:authored-on-macos,fleet:author-codex"
