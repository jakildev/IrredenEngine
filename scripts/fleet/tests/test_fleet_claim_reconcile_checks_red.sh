#!/usr/bin/env bash
# Tests for reconcile R12: an approved PR on master whose head has a failed
# check of its own is handed to an owner, once per head.
#
#   first head        one pass swaps fleet:approved for fleet:needs-fix and
#                     posts one comment naming every failed check and its run;
#                     the same head again writes nothing
#   already labeled   an approved head labeled before it was ever routed loses
#                     the label and is routed the same way
#   later head        a second distinct failed head goes to fleet:needs-human
#                     and its comment names both heads' runs; no loop after it
#   interrupted       a failure on either side of the comment/verdict pair
#                     converges to one transition and one comment, and a head
#                     that was never sent back does not count as routed
#   forged            a marker in a comment the fleet did not post changes
#                     nothing
#   label lifetime    fleet:checks-red stays while a routed head is red, and
#                     comes off when the head is green, moved, or was never
#                     routed and lost its approval
#   not its own       red on master (alert or newest run), never started, a
#                     replaced run, stale runs tier-0 refreshes, the all-checks
#                     aggregate: no transition, no handoff comment
#   stack child       a head based on another PR's branch, or retargeted since
#                     its checks failed, keeps its approval and gets no write
#   not yet           a running check or run, a claim, another owner label and
#                     an unmergeable head write nothing
#   inherited         an all-inherited red names its tracker once
#   live confirmation the classifier's live read, and the apply arm's re-read,
#                     each block a write the cache alone would make
#   gates             no fresh master-CI watch, an unreadable answer, or a repo
#                     no master-CI lane watches: nothing is written
#
# gh is a fail-closed PATH stub answering from canned JSON and logging every
# call. Label edits take effect on every later read. A head's workflow runs are
# derived from its rollup. state.json, the master-CI marker and the alert files
# are real files under a sandboxed HOME.

set -euo pipefail
SCRIPT_DIR=$(cd "$(dirname "$0")/.." && pwd)
source "$(dirname "$0")/lib_preflight.sh"
source "$(dirname "$0")/lib_assert.sh"
FLEET_CLAIM="$SCRIPT_DIR/fleet-claim"
[[ -x "$FLEET_CLAIM" ]] || { echo "SKIP: fleet-claim not found at $FLEET_CLAIM" >&2; exit 3; }

TMPROOT=""; cleanup(){ [[ -n "$TMPROOT" && -d "$TMPROOT" ]] && rm -rf "$TMPROOT"; }
trap cleanup EXIT
TMPROOT=$(mktemp -d "${TMPDIR:-/tmp}/checks-red.XXXXXX")
source "$(dirname "$0")/lib_hermetic.sh"
hermetic_poison_gh_env "$TMPROOT"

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
EVENTS_JQ = ('.[] | select(.event == "base_ref_changed" or .label.name == "%s" '
             'or .label.name == "%s") | {event, created_at, label}' % (LABEL, APPROVED))
SLUG = "repos/jakildev/IrredenEngine"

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
    match = re.match(SLUG + r"/actions/runs\?head_sha=(\w+)&per_page=100$", path)
    if match:
        return {"workflow_runs": head_runs(match.group(1))}
    match = re.match(SLUG + r"/actions/workflows/([\w.-]+)/runs\?branch=master"
                     r"&status=completed&per_page=20$", path)
    if match:
        run = {"id": 9001, "conclusion": "success", "created_at": "2026-11-10T09:00:00Z"}
        run.update(load("master.json", {}).get(match.group(1), {}))
        return {"workflow_runs": [run]}
    match = re.match(SLUG + r"/actions/runs/(\d+)/jobs\?per_page=100$", path)
    if match:
        conclusion = "success" if match.group(1) == "9001" else "failure"
        job = {"id": int(match.group(1)) * 10, "conclusion": conclusion, "steps": [{"number": 1}]}
        if match.group(1) in load("never-started.json", []):
            job["steps"] = []
        return {"jobs": [job]}
    match = re.match(SLUG + r"/check-runs/(\d+)/annotations\?per_page=100$", path)
    if match:
        never = str(int(match.group(1)) // 10) in load("never-started.json", [])
        return [{"annotation_level": "failure", "message": "spending limit"}] if never else []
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
elif argv[:1] == ["api"] and "/comments?per_page=100" in argv[1] and "--slurp" in argv:
    if flag_file("comments-unreadable"):
        fail("gh: Bad Gateway (HTTP 502)")
    n = argv[1].split("/issues/")[1].split("/")[0]
    print(json.dumps([load("comments.json", {}).get(n, [])]))
elif argv[:2] == ["api", "--paginate"] and "labels=fleet:state-drift" in argv[2]:
    pass  # no open drift tracker
elif argv[:1] == ["repo"]:
    sys.exit(1)
elif argv[:1] == ["api"] and len(argv) == 2 and api(argv[1]) is not None:
    print(json.dumps(api(argv[1])))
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
# <labels> <head> <rollup-spec>; LIVE_MERGEABLE and LIVE_BASE override.
live() {
    python3 - "$1" "$2" "$(rollup "$3")" "$STUB_DATA/live-5101.json" \
        "${LIVE_MERGEABLE:-MERGEABLE}" "${LIVE_BASE:-master}" <<'PY'
import json, os, sys
labels, head, rollup, path, mergeable, base = sys.argv[1:]
reads = json.load(open(path)) if os.path.exists(path) else []
reads.append({"number": 5101, "state": "OPEN", "headRefOid": head,
              "headRefName": "claude/fleet-thing-5100", "baseRefName": base,
              "mergeable": mergeable,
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

echo "=== 1. first failed head on master: back to the author, naming every failed run ==="
ON_MASTER="fleet:approved,fleet:authored-on-macos,fleet:author-codex"
arm "$ON_MASTER" red "$H1"
live "$ON_MASTER" "$H1" "$GREEN_SET,$RED_PERF,fleet-tests:Fleet Tests:COMPLETED:FAILURE:2026-11-10T12:21:00Z:703,$AGGREGATE_RED"
out=$(reconcile)
assert_contains "$out" "$R12_AUTHOR: head 111111111 failed fleet-tests, perf-gate" "report-only names the PR and the failed checks"
assert_eq "$(writes)" 0 "report-only writes nothing"
: > "$CALLS"; out=$(reconcile --apply)
assert_contains "$out" "R12 handed $SLUG PR#5101 to the author lane" "--apply reports the handoff"
assert_eq "$(labels_now)" "fleet:author-codex fleet:authored-on-macos fleet:checks-red fleet:needs-fix" "approved is swapped for needs-fix, checks-red added"
assert_eq "$(edits)" 1 "the verdict moves in one edit"
assert_eq "$(commented)" 1 "one comment is posted"
body=$(comment_body 0)
assert_contains "$body" "\`perf-gate\`: https://x.invalid/actions/runs/702/job/1" "the comment names perf-gate and its run"
assert_contains "$body" "\`fleet-tests\`: https://x.invalid/actions/runs/703/job/1" "the comment names fleet-tests and its run"
assert_absent "$body" "all-checks" "the aggregate status is not named"
assert_eq "$(unmodelled)" "" "no unmodelled gh call"
report=$(python3 -c 'import json,sys; print(json.load(open(sys.argv[1]))["summary"])' "$FLEET_STATE_DIR/drift-report.json")
assert_contains "$report" "'R12': 1" "the drift report's summary counts R12"
assert_quiet "the same head again"

echo "=== 2. an approved head labeled before it was ever routed ==="
arm "fleet:approved,fleet:checks-red" red "$H1"
live "fleet:approved,fleet:checks-red" "$H1" "$RED_BUILD"
event labeled "2026-11-10T13:00:00Z"
out=$(reconcile --apply)
assert_contains "$out" "$R12_REMOVE: head 111111111 was never handed off" "a label without a ledger entry is removed"
assert_eq "$(removed)/$(writes)" "1/1" "the label is the one write"
out=$(reconcile --apply)
assert_contains "$out" "$R12_AUTHOR" "and the next pass routes the head"
assert_eq "$(labels_now)" "fleet:checks-red fleet:needs-fix" "the verdict moves"
assert_eq "$(commented)" 1 "one comment is posted"

echo "=== 3. a later failed head goes to a human, once ==="
arm "fleet:approved,fleet:has-nits" red "$H2"
live "fleet:approved,fleet:has-nits" "$H2" "$GREEN_SET,$RED_PERF"
seed_routed author "$H1"
out=$(reconcile --apply)
assert_contains "$out" "$R12_HUMAN: head 222222222 failed perf-gate" "the second head is a human handoff"
assert_eq "$(labels_now)" "fleet:checks-red fleet:needs-human" "approved is swapped for needs-human, not needs-fix"
assert_eq "$(edits)" 1 "in one edit"
assert_eq "$(commented)" 1 "one comment is posted"
body=$(comment_body 1)
assert_contains "$body" "\`perf-gate\`: https://x.invalid/actions/runs/702/job/1" "it names this head's run"
assert_contains "$body" "The earlier head \`111111111\` failed:" "it names the earlier head"
assert_contains "$body" "\`linux-build\`: https://x.invalid/actions/runs/701/job/1" "it names the earlier head's run"
assert_contains "$body" "replace \`fleet:needs-human\` with \`fleet:needs-fix\`" "it says how to return the PR to the author"
assert_contains "$body" "remove \`fleet:needs-human\`" "it says how to return the PR to review"
assert_quiet "the parked head, second pass"
assert_quiet "the parked head, third pass"

echo "=== 3b. a routed head approved again while still red is not routed again ==="
for route in author human; do
    arm "fleet:approved,fleet:checks-red" red "$H1"
    live "fleet:approved,fleet:checks-red" "$H1" "$RED_BUILD"
    seed_routed "$route" "$H1"
    assert_quiet "re-approved after the $route route"
    assert_contains "$LAST_OUT" "already routed once" "the pass says why"
done
echo "--- control: a quoted marker is not a ledger entry"
arm "fleet:approved" red "$H1"
live "fleet:approved" "$H1" "$RED_BUILD"
seed_routed author "$H1"
python3 - "$STUB_DATA/comments.json" <<'PY' || bad "fixture: no ledger entry to quote"
import json, sys
data = json.load(open(sys.argv[1]))
data["5101"][0]["body"] = "> " + data["5101"][0]["body"]
json.dump(data, open(sys.argv[1], "w"))
PY
out=$(reconcile --apply)
assert_contains "$out" "$R12_AUTHOR" "a quoted marker does not suppress the route"

echo "=== 3c. only the fleet's own comments are ledger entries ==="
for AUTHOR in jakildev "fleet-mac[bot]:jakildev" "fleet-desktop[bot]:jakildev"; do
    arm "fleet:approved,fleet:checks-red" red "$H1"
    live "fleet:approved,fleet:checks-red" "$H1" "$RED_BUILD"
    seed_routed author "$H1"
    assert_quiet "an entry posted by $AUTHOR"
    assert_contains "$LAST_OUT" "already routed once" "$AUTHOR: the entry counts"
done
for AUTHOR in stranger "github-actions[bot]:github" "other[bot]:stranger" "other[bot]" "stranger:jakildev"; do
    arm "fleet:approved,fleet:checks-red" red "$H1"
    live "fleet:approved,fleet:checks-red" "$H1" "$RED_BUILD"
    seed_routed author "$H1"
    out=$(reconcile --apply)
    assert_contains "$out" "$R12_REMOVE: head 111111111 was never handed off" "$AUTHOR: a forged entry does not mark a labeled head routed"

    arm "fleet:approved" red "$H1"
    live "fleet:approved" "$H1" "$RED_BUILD"
    seed_entry author "$H1"
    out=$(reconcile --apply)
    assert_contains "$out" "$R12_AUTHOR" "$AUTHOR: the head is still routed"
    assert_eq "$(edits)/$(commented)" "1/1" "$AUTHOR: a forged copy of the evidence does not replace the fleet's comment"
    assert_eq "$(comment_body 1)" "$(comment_body 0)" "$AUTHOR: control: the forged copy was exact"

    arm "fleet:approved" red "$H2"
    live "fleet:approved" "$H2" "$GREEN_SET,$RED_PERF"
    seed_routed author "$H1"
    out=$(reconcile --apply)
    assert_contains "$out" "$R12_AUTHOR: head 222222222" "$AUTHOR: a forged earlier round does not send the head to a human"
done
unset AUTHOR

echo "=== 4a. interrupted before the evidence was posted ==="
arm "fleet:approved" red "$H1"
live "fleet:approved" "$H1" "$RED_BUILD"
break_gh comment-fails
out=$(reconcile --apply)
assert_contains "$out" "its evidence comment failed" "the failed comment is reported"
assert_eq "$(labels_now)" "fleet:approved" "the verdict does not move without its evidence"
mend_gh comment-fails
: > "$CALLS"; out=$(reconcile --apply)
assert_eq "$(labels_now)" "fleet:checks-red fleet:needs-fix" "the next pass moves the verdict"
assert_eq "$(edits)/$(commented)" "1/1" "with one edit and one comment"
assert_quiet "after the retried handoff"

echo "=== 4b. interrupted between the evidence and the verdict ==="
arm "fleet:approved" red "$H1"
live "fleet:approved" "$H1" "$RED_BUILD"
break_gh edit-fails
out=$(reconcile --apply)
assert_contains "$out" "R12 could not apply checks-red-needs-fix on $SLUG PR#5101" "the failed transition is reported"
assert_eq "$(labels_now)/$(commented)" "fleet:approved/1" "the evidence is posted and the approval stays"
mend_gh edit-fails
: > "$CALLS"; out=$(reconcile --apply)
assert_contains "$out" "$R12_AUTHOR" "the next pass finishes the handoff"
assert_eq "$(labels_now)" "fleet:checks-red fleet:needs-fix" "the verdict moves"
assert_eq "$(edits)/$(commented)" "1/0" "with the edit alone, no second comment"
assert_quiet "after the finished handoff"

echo "=== 4c. the human route interrupted between the evidence and the verdict ==="
arm "fleet:approved" red "$H2"
live "fleet:approved" "$H2" "$GREEN_SET,$RED_PERF"
seed_routed author "$H1"
break_gh edit-fails
reconcile --apply >/dev/null
assert_contains "$(comment_body 1)" "The earlier head \`111111111\` failed:" "the evidence names both heads"
mend_gh edit-fails
: > "$CALLS"; out=$(reconcile --apply)
assert_contains "$out" "$R12_HUMAN" "the next pass still goes to a human"
assert_eq "$(labels_now)" "fleet:checks-red fleet:needs-human" "and parks the PR"
assert_eq "$(edits)/$(commented)" "1/0" "with the edit alone"

echo "=== 4d. the same head goes green before the retry, then a later head fails ==="
for broken in comment-fails edit-fails; do
    arm "fleet:approved" red "$H1"
    live "fleet:approved" "$H1" "$RED_BUILD"
    break_gh "$broken"
    reconcile --apply >/dev/null
    mend_gh "$broken"
    advance green "$H1" "$GREEN_BUILD"
    assert_quiet "$broken: the green head"
    assert_eq "$(labels_now)" "fleet:approved" "$broken: it was never sent back, so it keeps its approval"
    advance red "$H2" "$GREEN_SET,$RED_PERF"
    out=$(reconcile --apply)
    assert_contains "$out" "$R12_AUTHOR: head 222222222 failed perf-gate" "$broken: the later head is the author's first round"
    assert_eq "$(labels_now)" "fleet:checks-red fleet:needs-fix" "$broken: and goes to the author"
done
echo "--- control: the handoff completed before the same head went green"
arm "fleet:approved" red "$H1"
live "fleet:approved" "$H1" "$RED_BUILD"
reconcile --apply >/dev/null
advance green "$H1" "$GREEN_BUILD"
out=$(reconcile --apply)
assert_contains "$out" "$R12_REMOVE" "the green head loses the label"
assert_contains "$(comment_body 0)" "\`linux-build\`" "its ledger entry stays"
set_labels --add-label fleet:approved --remove-label fleet:needs-fix
advance red "$H1" "$RED_BUILD"
assert_quiet "the same head failing again after a new approval"
assert_contains "$LAST_OUT" "already routed once" "the entry outlives the label"
advance red "$H2" "$GREEN_SET,$RED_PERF"
out=$(reconcile --apply)
assert_contains "$out" "$R12_HUMAN: head 222222222 failed perf-gate" "a later failed head goes to a human"
assert_contains "$(comment_body 1)" "The earlier head \`111111111\` failed:" "naming both heads"
assert_eq "$(labels_now)" "fleet:checks-red fleet:needs-human" "and is parked"

echo "=== 4e. a claim taken while the evidence is posted ==="
arm "fleet:approved" red "$H1"
for labels in fleet:approved fleet:approved fleet:approved,fleet:amending-mac-pool-1; do
    live "$labels" "$H1" "$RED_BUILD"
done
out=$(reconcile --apply)
assert_contains "$out" "moved while the evidence was posted" "the second re-read sees the claim"
assert_eq "$(edits)/$(commented)" "0/1" "the verdict does not move under it"
advance red "$H1" "$RED_BUILD"
: > "$CALLS"; reconcile --apply >/dev/null
assert_eq "$(edits)/$(commented)" "1/0" "once the claim is gone the verdict moves, with no second comment"

echo "=== 4f. the failures change before an interrupted handoff is retried ==="
arm "fleet:approved" red "$H1"
live "fleet:approved" "$H1" "$RED_BUILD"
break_gh edit-fails
reconcile --apply >/dev/null
mend_gh edit-fails
advance red "$H1" "$GREEN_BUILD,$RED_PERF"
: > "$CALLS"; reconcile --apply >/dev/null
assert_eq "$(edits)/$(commented)" "1/1" "the verdict moves with a new comment"
assert_contains "$(comment_body 1)" "\`perf-gate\`" "which names the failure it was sent back for"
assert_quiet "after it"

echo "=== 4g. GitHub has not listed the label events yet ==="
arm "fleet:approved" red "$H2"
live "fleet:approved" "$H2" "$GREEN_SET,$RED_PERF"
seed_routed author "$H1"
break_gh events-lag
assert_quiet "an event list without the approval"
assert_contains "$LAST_OUT" "is not listed yet" "the pass says why"
mend_gh events-lag
out=$(reconcile --apply)
assert_contains "$out" "$R12_HUMAN" "once they are listed the later head goes to a human"

echo "=== 5a. the label stays while a routed head is red ==="
for labels in "fleet:needs-fix,fleet:checks-red" "fleet:needs-human,fleet:checks-red" "human:re-review,fleet:checks-red"; do
    arm "$labels" red "$H1"
    live "$labels" "$H1" "$RED_BUILD"
    seed_routed author "$H1"
    assert_quiet "$labels"
done

echo "=== 5b. removal: green, running, moved, never routed ==="
arm "fleet:needs-fix,fleet:checks-red" green "$H1"
live "fleet:needs-fix,fleet:checks-red" "$H1" "$GREEN_BUILD"
out=$(reconcile --apply)
assert_contains "$out" "$R12_REMOVE: head 111111111 has no failed check of its own" "a green head is reported for removal"
assert_eq "$(removed)/$(writes)" "1/1" "the label is the one write"
arm "fleet:needs-fix,fleet:checks-red" unread "$H2"
live "fleet:needs-fix,fleet:checks-red" "$H2" "$GREEN_SET,linux-build:Engine Tests:IN_PROGRESS::"
out=$(reconcile --apply)
assert_contains "$out" "$R12_REMOVE: head 222222222 has no failed check of its own" "a running new head is reported for removal"
assert_eq "$(removed)/$(writes)" "1/1" "the label is the one write"
arm "fleet:needs-fix,fleet:checks-red" red "$H2"
live "fleet:needs-fix,fleet:checks-red" "$H2" "$GREEN_SET,linux-build:Engine Tests:COMPLETED:FAILURE:2026-11-10T15:00:00Z"
seed_routed author "$H1"
out=$(reconcile --apply)
assert_contains "$out" "$R12_REMOVE: head 222222222 was never handed off" "a new red head is not read as an interrupted handoff"
assert_eq "$(removed)/$(writes)" "1/1" "the label is the one write"
arm "fleet:checks-red,human:re-review" red "$H1"
live "fleet:checks-red,human:re-review" "$H1" "$RED_BUILD"
out=$(reconcile --apply)
assert_contains "$out" "$R12_REMOVE: head 111111111 was never handed off" "an unrouted head that lost its approval is reported for removal"
assert_eq "$(removed)/$(writes)" "1/1" "the label is the one write"

echo "=== 6a. not its own: the workflow has a master-CI alert ==="
arm "fleet:approved" red "$H1"
live "fleet:approved" "$H1" "$RED_BUILD"
printf 'master CI red: engine-tests.yml\n' > "$FLEET_ALERTS_DIR/scout-master-ci-engine-tests.yml"
assert_quiet "inherited master red"
rm -f "$STUB_DATA"/live-5101.*; live "fleet:approved" "$H1" "$RED_BUILD,$RED_PERF"
: > "$CALLS"; out=$(reconcile --apply)
assert_contains "$out" "$R12_AUTHOR: head 111111111 failed perf-gate" "control: a failure master does not share is still routed"
assert_absent "$(comment_body 0)" "linux-build" "control: and the inherited one is not named"

echo "=== 6b. not its own: master's newest run failed before the alert exists ==="
arm "fleet:approved" red "$H1"
live "fleet:approved" "$H1" "$RED_BUILD"
master_run engine-tests.yml failure "2026-11-10T13:00:00Z"
assert_quiet "red on master's newest run"
assert_contains "$LAST_OUT" "red on master" "the pass says why"

echo "=== 6c. not its own: GitHub never started the job ==="
arm "fleet:approved" red "$H1" "The job was not started because your spending limit needs to be increased."
live "fleet:approved" "$H1" "$RED_BUILD"
assert_quiet "a never-started head"
arm "fleet:approved" red "$H1"
live "fleet:approved" "$H1" "$RED_BUILD,$RED_PERF"
echo '["702"]' > "$STUB_DATA/never-started.json"
out=$(reconcile --apply)
assert_contains "$out" "$R12_AUTHOR: head 111111111 failed linux-build" "control: a real failure beside a never-started one is routed"
assert_absent "$(comment_body 0)" "perf-gate" "control: and the never-started one is not named"

echo "=== 6d. tier-0 owns it: every failed run is stale relative to master ==="
arm "fleet:approved" red "$H1"
live "fleet:approved" "$H1" "$RED_BUILD"
master_run engine-tests.yml success "2026-11-10T13:00:00Z"
assert_quiet "a stale red head"
assert_contains "$LAST_OUT" "tier-0 refreshes the branch" "the pass names the owner"
ARM_CHILD=1 arm "fleet:approved" red "$H1"
live "fleet:approved" "$H1" "$RED_BUILD"
master_run engine-tests.yml success "2026-11-10T13:00:00Z"
out=$(reconcile --apply)
assert_contains "$out" "$R12_AUTHOR" "a stale head with an open child is not tier-0's, so it is routed"

echo "=== 6e. not its own: a later run of the workflow replaced it ==="
arm "fleet:approved" red "$H1"
live "fleet:approved" "$H1" "$RED_BUILD"
cat > "$STUB_DATA/runs-extra.json" <<'JSON'
[{"id": 790, "created_at": "2026-11-10T11:45:00Z", "path": ".github/workflows/engine-tests.yml",
  "status": "completed", "conclusion": "success"}]
JSON
assert_quiet "a replaced run"

echo "=== 6f. the all-checks aggregate beside an inherited master red ==="
arm "fleet:approved" red "$H1"
live "fleet:approved" "$H1" "$GREEN_SET,fleet-tests:Fleet Tests:COMPLETED:FAILURE:$T_FAIL,$AGGREGATE_RED"
printf 'master CI red: fleet-tests.yml\n' > "$FLEET_ALERTS_DIR/scout-master-ci-fleet-tests.yml"
assert_quiet "a failed all-checks over an inherited red"

echo "=== 6g. a routed head whose failure goes red on master loses the label ==="
arm "fleet:needs-fix,fleet:checks-red" red "$H1"
live "fleet:needs-fix,fleet:checks-red" "$H1" "$RED_BUILD"
seed_routed author "$H1"
printf 'master CI red: engine-tests.yml\n' > "$FLEET_ALERTS_DIR/scout-master-ci-engine-tests.yml"
out=$(reconcile --apply)
assert_contains "$out" "$R12_REMOVE: head 111111111 has no failed check of its own" "a failure master now shares is reported for removal"
assert_eq "$(removed)/$(writes)" "1/1" "the label is the one write"

echo "=== 6h. a stack child keeps its approval ==="
# A recorded case: an approved child of an open parent. Both workflows are green
# on master, and the failures are in files the child's diff does not touch: its
# parent's branch lacked fixes master already had. R12 cannot see that from the
# checks, only that the base is another PR's branch.
PARENT="claude/5690-detection-index"
CHILD_RED="$GREEN_SET,perf-gate:Perf Gate:COMPLETED:FAILURE:2026-12-19T14:33:30Z:702,fleet-tests:Fleet Tests:COMPLETED:FAILURE:2026-12-19T14:48:09Z:703,gate:Fleet Tests:COMPLETED:FAILURE:2026-12-19T14:48:19Z:703,$AGGREGATE_RED"
for labels in "$ON_MASTER" "$ON_MASTER,fleet:checks-red"; do
    ARM_BASE="$PARENT" arm "$labels" red "$H1"
    LIVE_BASE="$PARENT" live "$labels" "$H1" "$CHILD_RED"
    assert_quiet "stack child ($labels)"
    assert_contains "$LAST_OUT" "stacked on $PARENT" "the pass names the base it waits on"
    assert_eq "$(labels_now)" "$(tr ',' '\n' <<< "$labels" | sort | xargs)" "the approval and every other label stay"
done
echo "--- a child moved off approval by hand is not read as an interrupted handoff"
ARM_BASE="$PARENT" arm "fleet:needs-fix,fleet:checks-red" red "$H1"
LIVE_BASE="$PARENT" live "fleet:needs-fix,fleet:checks-red" "$H1" "$CHILD_RED"
event labeled "2026-12-19T15:00:00Z"
assert_quiet "stack child on fleet:needs-fix"
echo "--- stacked between the classifier's read and the write"
arm "fleet:approved" red "$H1"
live "fleet:approved" "$H1" "$RED_BUILD"
LIVE_BASE="$PARENT" live "fleet:approved" "$H1" "$RED_BUILD"
out=$(reconcile --apply)
assert_contains "$out" "R12 left $SLUG PR#5101 alone" "the apply arm's re-read sees the new base"
assert_eq "$(writes)" 0 "nothing is written to a PR that became a stack child"
echo "--- retargeted to master since the scout's read, the event not listed yet"
ARM_BASE="$PARENT" arm "fleet:approved" red "$H1"
live "fleet:approved" "$H1" "$RED_BUILD"
assert_quiet "a head the scout still saw stacked"
assert_contains "$LAST_OUT" "the live base differs from the cached read" "the pass says why"
echo "--- retargeted to master after its checks failed"
arm "fleet:approved" red "$H1"
live "fleet:approved" "$H1" "$RED_BUILD"
event base_ref_changed "2026-11-10T12:30:00Z"
assert_quiet "a retargeted head whose checks ran on the old base"
assert_contains "$LAST_OUT" "the base it was retargeted from" "the pass says why"
master_run engine-tests.yml success "2026-11-10T13:00:00Z"
assert_quiet "the same head once master has a newer run"
assert_contains "$LAST_OUT" "tier-0 refreshes the branch" "tier-0 takes it, approval intact"
arm "fleet:approved" red "$H1"
live "fleet:approved" "$H1" "$RED_BUILD"
event base_ref_changed "2026-11-10T11:00:00Z"
out=$(reconcile --apply)
assert_contains "$out" "$R12_AUTHOR" "control: a failure after the retarget is routed"

echo "=== 7. not yet: nothing is written while the head cannot be judged ==="
for cached in unread red; do
    arm "fleet:approved" "$cached" "$H1"
    live "fleet:approved" "$H1" "$GREEN_SET,linux-build:Engine Tests:IN_PROGRESS::"
    assert_quiet "only a running check (cached reading: $cached)"
done
arm "fleet:approved" red "$H1"
live "fleet:approved" "$H1" "$RED_BUILD,fleet-tests:Fleet Tests:IN_PROGRESS::"
assert_quiet "a failed check beside a running one"
assert_contains "$LAST_OUT" "still running" "the pass says what it waits for"
arm "fleet:approved" red "$H1"
live "fleet:approved" "$H1" "$RED_BUILD"
master_run engine-tests.yml success "2026-11-10T13:00:00Z"
echo '[{"id": 791, "created_at": "2026-11-10T11:30:00Z", "path": ".github/workflows/fleet-tests.yml", "status": "in_progress", "conclusion": null}]' > "$STUB_DATA/runs-extra.json"
assert_quiet "a stale failure beside a run still in flight"
assert_contains "$LAST_OUT" "still in flight" "the pass says what it waits for"
for held in fleet:amending-mac-pool-1 fleet:reviewing-mac-pool-1 fleet:claim-mac-pool-1 \
    fleet:resolving-mac-pool-1 human:needs-fix fleet:semantic-conflict fleet:gated; do
    arm "fleet:approved,$held" red "$H1"
    live "fleet:approved,$held" "$H1" "$RED_BUILD"
    assert_quiet "$held"
done
for mergeable in UNKNOWN CONFLICTING; do
    arm "fleet:approved" red "$H1"
    LIVE_MERGEABLE="$mergeable" live "fleet:approved" "$H1" "$RED_BUILD"
    assert_quiet "mergeable=$mergeable"
done

echo "=== 8. an unapproved PR whose failures are all inherited names the tracker once ==="
arm "" red "$H1"
live "" "$H1" "$RED_BUILD"
master_alert engine-tests.yml
out=$(reconcile --apply)
assert_contains "$out" "report inherited failure: all failed workflows are red on master; tracker #900" "the inherited report names its tracker"
assert_contains "$out" "R12 reported inherited master failure on $SLUG PR#5101" "the apply arm posts the report"
assert_eq "$(commented)/$(edits)" "1/0" "one inherited report is posted and no label moves"
body=$(comment_body 0)
assert_contains "$body" "tracked by #900" "the comment names the tracking issue"
assert_contains "$body" "head=$H1 issues=900" "the comment carries the head-and-tracker dedup marker"
assert_quiet "the same head and tracker set"
python3 - "$STUB_DATA/comments.json" <<'PY' || bad "fixture: no inherited report to forge"
import json, sys
data = json.load(open(sys.argv[1]))
data["5101"][0]["user"]["login"] = "stranger"
json.dump(data, open(sys.argv[1], "w"))
PY
: > "$CALLS"; reconcile --apply >/dev/null
assert_eq "$(commented)/$(edits)" "1/0" "a forged report does not replace the fleet's"
arm "" red "$H1"
live "" "$H1" "$RED_BUILD,$RED_PERF"
master_alert engine-tests.yml
assert_quiet "an unapproved own failure beside an inherited one"

echo "=== 9. live confirmation ==="
arm "fleet:approved" red "$H1"
live "fleet:approved" "$H1" "$GREEN_BUILD"
assert_quiet "a live green under a cached red"
arm "fleet:approved" red "$H1"
live "fleet:approved" "$H2" "$RED_BUILD"
assert_quiet "a live head that differs from the cache"
arm "fleet:approved" red "$H1"
live "fleet:approved" "$H1" "$RED_BUILD"
live "fleet:approved" "$H1" "$GREEN_BUILD"
out=$(reconcile --apply)
assert_contains "$out" "$R12_AUTHOR" "the classifier's live read finds the failure"
assert_contains "$out" "R12 left $SLUG PR#5101 alone" "the apply arm's re-read sees the head go green"
assert_eq "$(writes)" 0 "nothing is written when the re-read disagrees"
arm "fleet:approved" red "$H1"
live "fleet:approved" "$H1" "$RED_BUILD"
live "fleet:approved,fleet:amending-mac-pool-1" "$H1" "$RED_BUILD"
out=$(reconcile --apply)
assert_contains "$out" "R12 left $SLUG PR#5101 alone" "a claim taken between the reads blocks the write"
assert_eq "$(writes)" 0 "nothing is written under the new claim"

echo "=== 10. an unreadable answer writes nothing ==="
for broken in comments-unreadable api-fails; do
    arm "fleet:approved" red "$H1"
    live "fleet:approved" "$H1" "$RED_BUILD"
    : > "$STUB_DATA/$broken"
    assert_quiet "$broken"
    assert_contains "$LAST_OUT" "could not be read" "$broken: the pass says why"
done

echo "=== 11. a host with no fresh master-CI watch reports and writes nothing ==="
arm "fleet:approved" red "$H1"
live "fleet:approved" "$H1" "$RED_BUILD"
rm -f "$FLEET_STATE_DIR/seen-hashes/master-ci.last-run"
assert_quiet "no marker"
echo $(( $(date +%s) - 3 * 900 - 60 )) > "$FLEET_STATE_DIR/seen-hashes/master-ci.last-run"
assert_quiet "a stale marker"

echo "=== 12. a repo whose master no master-CI lane watches is skipped ==="
GAME_SLUG="jakildev/irreden"
ARM_REPO_KEY=game arm "fleet:approved" red "$H1"
live "fleet:approved" "$H1" "$RED_BUILD"
RECONCILE_SLUG="$GAME_SLUG" assert_quiet "an approved red game PR"
assert_eq "$(grep -c '^pr view 5101' "$CALLS" || true)" 0 "and it costs no live read"
ARM_REPO_KEY=game arm "fleet:approved,fleet:checks-red" green "$H1"
live "fleet:approved,fleet:checks-red" "$H1" "$GREEN_SET"
RECONCILE_SLUG="$GAME_SLUG" assert_quiet "a labeled game PR"

summarize "reconcile R12 fleet:checks-red"
