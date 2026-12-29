#!/usr/bin/env bash
# Tests for fleet-decisions (the human decision digest).
#
# Hermetic: `gh` is a PATH stub that serves fixtures for the engine repo,
# fails for the game repo by default (exercising the skip-with-warning path,
# overridable per-test via GH_STUB_GAME_PRS/GH_STUB_GAME_ISSUES), and exits
# 99 on any unexpected invocation (fails closed — no live GitHub).
# FLEET_HOME points at a temp dir for the feedback-channel check.
#
# Covers:
#   - merge queue: approved PR listed; +nits annotation; smoke-debt note sub-line
#   - merge queue: an approved PR whose title still carries [WIP] with no
#     fleet:wip label gets a warn sub-line; clean approved PRs get none
#   - decisions: gated / design-blocked PRs and fleet:needs-human issues
#   - a wip-only PR appears in no decision bucket
#   - cues: coding-improvement count, untriaged count, unread feedback roles
#     (file newer than .last-reviewed counts, older does not)
#   - drain thresholds: coding-improvement cue flips to OVERDUE at >= 12
#     open (informational below); untriaged cue flips to OVERDUE at >= 12
#     awaiting (informational below); feedback cue flips to OVERDUE when the
#     .last-reviewed marker is >= 14 days old or absent (informational when
#     fresh) — both arms of each threshold exercised
#   - auto-merge lane reading: where the lane serves a repo, a PR it takes
#     is listed under "auto-merging" and leaves the headline count; one it
#     leaves alone (another account, a fork, an unreadable author, smoke
#     owed under FLEET_AUTOMERGE_SMOKE_DEBT=wait, red master) stays ready
#     with the reason; a kill switch or a repo outside the opt-in prints no
#     reading
#   - objective files: a PR that touches one, by either side of a rename, is
#     ready with the reason under every class list and ahead of a red master;
#     one whose file list is unreadable or incomplete is never the lane's; the
#     files are asked for once, and never with the lane off
#   - outside pull requests: one opened by another account or from a fork is
#     listed apart and counted, lane or no lane
#   - auto-merged section: touched areas, the by-area roll-up and the
#     fleet-control / instructions call-outs
#   - merge queue split: an approved PR with no hold is listed under the
#     ready section, one with a hold under the held section with its hold
#     lines, and the headline gives the two counts
#   - re-review of the pushed head: an approved PR is held while its head's
#     re-review run is unfinished or ended neither success nor skipped, ready
#     with no such run or a kept one, and the hold survives a stale-check
#     rewrite
#   - a red head reconcile R12 routed: the first one is in no held row and is
#     admitted by the author lane, a parked one is a decision, and a routed
#     head approved again while still red is a decision, not a hold; with no
#     marker for the head it stays held, and an unreadable ledger is a hold
#   - a red stack child stays held even with a marker, and its first hold names
#     the parent PR it waits on, or says that its base has no open PR
#   - headline decision count = merge queue + decisions
#   - unreachable repo is skipped with a warning, not fatal
#   - both repos reachable at once: each repo's manifest-indexed artifacts
#     resolve independently, not cross-contaminated
#   - --repo=engine equals-form works; empty --repo= rejected (dual-spelling)
#   - agent-approved stamps: a graduated triage stamp in the audit log renders
#     once under "Agent-approved since last digest", names issue, class, mode
#     and time, skips lines without a timestamp, human:approved lines and the
#     other repo, and never renders again; the per-repo byte-offset cursor
#     survives out-of-order and same-second stamps, leaves a scoped-out
#     repo's stamps unread, waits on an unterminated line and restarts on a
#     replaced log
#   - auto-closed ledger: each issue reconcile R13 closed renders once under
#     its own heading with its PR, reason and residuals; a failed comment is
#     named; a scoped run leaves the other repo's offset unmoved
#   - CI gate holds per approved PR, keyed on (head sha, workflow path): a
#     replay of a recorded head whose runs predate one gate (a
#     no-completed-run hold) and failed another (a failed-on-head hold naming
#     master's conclusion), path-filtered workflows never held for a missing
#     run, the latest completed run winning over an older failure, a queued
#     or cancelled run not counting, an API failure printing an unreadable
#     hold, and the gate derivation over every `on:` spelling
#   - master's reading steps over a skipped-job green: the hold line and the
#     inherited note read the run behind it, and a jobs miss mid-walk is an
#     unreadable hold, never a stepped-over run
#   - a workflow that starts only for a PR aimed at master: an approved PR on
#     master that owes it and never ran it is held with tier-0's remedy or a
#     person's, a stacked one is held until its replay, one whose changed files
#     do not admit it is listed as before, and an unreadable answer is a hold
#   - restack carry: a trusted restack-carry check on a head with no runs
#     reads the old head's runs (green and red), names its source, follows a
#     chain longer than three markers (a cycle ends it), and accounts for
#     UNSTABLE; BLOCKED and UNKNOWN on a carried head are holds with no
#     Update-branch advice, and BLOCKED with no carry adds none; a wrong-app,
#     malformed or failed marker never substitutes, a partial source leaves
#     the gate it lacks held, and the head's own completed run supersedes a
#     carried one; with every gate finished, a path-filtered workflow still
#     running on the head is read from the old head, and is held when no head
#     in the chain finished it
#   - jobs GitHub never started: one uncounted repo line above the merge
#     queue and no failed / later-failure / missing-run holds, read from every
#     PR's runs (an unapproved PR's refused run included) whatever the order,
#     with a control whose failed job ran a step

set -uo pipefail

SCRIPT_DIR=$(cd "$(dirname "$0")/.." && pwd)
source "$(dirname "$0")/lib_preflight.sh"
FLEET_DECISIONS="$SCRIPT_DIR/fleet-decisions"
source "$(dirname "$0")/lib_assert.sh"

if [[ ! -x "$FLEET_DECISIONS" ]]; then
    echo "test setup: fleet-decisions not found at $FLEET_DECISIONS" >&2
    exit 1
fi

TMP=$(mktemp -d "${TMPDIR:-/tmp}/test-decisions.XXXXXX")
source "$(dirname "$0")/lib_hermetic.sh"
hermetic_poison_gh_env "$TMP"
trap 'rm -rf "$TMP"' EXIT

# The digest reads these from the environment before fleet-up.conf, so a
# caller's exports would choose the runtimes and models the fixtures choose.
unset FLEET_RUNTIMES FLEET_DISPATCH_ID "${!FLEET_CODEX_MODEL_@}"

# --- fixtures ---------------------------------------------------------------

cat > "$TMP/engine-prs.json" << 'EOF'
[
  {"number": 101, "title": "render: clean approved", "url": "u",
   "headRefOid": "aaaaaaaaa1010000000000000000000000000000",
   "labels": [{"name": "fleet:approved"}]},
  {"number": 102, "title": "engine: approved with nits", "url": "u",
   "headRefOid": "aaaaaaaaa1020000000000000000000000000000",
   "labels": [{"name": "fleet:approved"}, {"name": "fleet:has-nits"},
              {"name": "fleet:needs-linux-smoke"}]},
  {"number": 103, "title": "fleet: parked gated edit", "url": "u",
   "labels": [{"name": "fleet:gated"}]},
  {"number": 104, "title": "render: needs design answer", "url": "u",
   "labels": [{"name": "fleet:design-blocked"}, {"name": "fleet:wip"}]},
  {"number": 105, "title": "engine: plain wip", "url": "u",
   "labels": [{"name": "fleet:wip"}]},
  {"number": 106, "title": "engine: approved but title still says [WIP]", "url": "u",
   "headRefOid": "aaaaaaaaa1060000000000000000000000000000",
   "labels": [{"name": "fleet:approved"}]},
  {"number": 107, "title": "fleet: feedback waits for owner", "url": "u",
   "labels": [{"name": "fleet:claim-mac-interactive"}, {"name": "human:needs-fix"}]},
  {"number": 108, "title": "parked on delivered task", "url": "u",
   "body": "Parked-until: #204\n", "labels": [{"name": "fleet:awaiting-infra"}]}
]
EOF

cat > "$TMP/engine-issues.json" << 'EOF'
[
  {"number": 201, "title": "task: parked for a human decision", "url": "u",
   "body": "**Blocked by:** #204\n",
   "labels": [{"name": "fleet:needs-human"}, {"name": "human:approved"}]},
  {"number": 202, "title": "improvement: rule tweak", "url": "u",
   "body": "Discussion only: #204 is mentioned in prose.\n",
   "labels": [{"name": "fleet:coding-improvement"}]},
  {"number": 203, "title": "idea: untriaged thing", "url": "u", "labels": []},
  {"number": 204, "title": "task: queued", "url": "u",
   "updatedAt": "2026-10-07T12:00:00Z",
   "labels": [{"name": "fleet:queued"}, {"name": "human:approved"}]},
  {"number": 205, "title": "task: needs plan", "url": "u",
   "labels": [{"name": "fleet:needs-plan"}, {"name": "human:approved"}]},
  {"number": 206, "title": "idea: triaged, verdict pending", "url": "u",
   "labels": [{"name": "fleet:triage-recommend"}]},
  {"number": 208, "title": "epic with delivered child", "url": "u",
   "body": "## Children\n- [ ] #204\n", "labels": [{"name": "fleet:epic"}]},
  {"number": 209, "title": "master red: fleet-tests.yml", "url": "u",
   "body": "<!-- fleet-master-ci workflow=fleet-tests.yml -->\n<!-- fleet-master-ci run=700 conclusion=red -->\n",
   "labels": [{"name": "fleet:master-red"}]}
]
EOF

# --- REST fixtures for the CI gate reading -----------------------------------
#
# Each `gh api <path>` response is a file named after the path with `/`, `?`,
# `&` and `=` mapped to `_`, under $GH_STUB_API (a missing file is GitHub's
# 404). `write_api.py <dir> <spec.json>` renders a spec — the default
# branch's workflow files, the runs per head sha, and master's completed runs
# per workflow (one run, or a newest-first list; each a bare conclusion or a
# run object, given a default id when it has none) — into that layout. A list
# response is paged 100 per file, page 1 at the bare path and page N at
# `&page=N`, as GitHub serves it. `GH_STUB_API_FAIL_PATH` names one translated
# path the stub answers with a non-404 failure.

cat > "$TMP/write_api.py" << 'PYEOF'
import base64
import json
import re
import sys
from pathlib import Path
from urllib.parse import quote

out, spec = Path(sys.argv[1]), json.loads(Path(sys.argv[2]).read_text())
slug = "jakildev/IrredenEngine"
out.mkdir(parents=True, exist_ok=True)


def put(path, payload):
    (out / re.sub(r"[/?&=]", "_", path)).write_text(json.dumps(payload))


def put_list(path, items, key=None):
    for start in range(0, max(len(items), 1), 100):
        page = items[start:start + 100]
        suffix = f"&page={start // 100 + 1}" if start else ""
        put(path + suffix, {"total_count": len(items), key: page} if key else page)


put(f"repos/{slug}", {"default_branch": "master"})
put(f"repos/{slug}/contents/.github/workflows?ref=master", [
    {"name": name, "path": f".github/workflows/{name}", "type": "file"}
    for name in spec["workflows"]])
for name, text in spec["workflows"].items():
    put(f"repos/{slug}/contents/.github/workflows/{name}?ref=master",
        {"content": base64.b64encode(text.encode()).decode()})
history_sha = "3" * 40
history_listing = [
    {"name": name, "path": f".github/workflows/{name}", "type": "file"}
    for name in spec["workflows"]
]
put(f"repos/{slug}/contents/.github/workflows?ref={history_sha}", history_listing)
for name, text in spec["workflows"].items():
    put(
        f"repos/{slug}/contents/.github/workflows/{name}?ref={history_sha}",
        {"encoding": "base64", "content": base64.b64encode(text.encode()).decode()},
    )
first_run_times = {
    run.get("created_at")
    for runs in spec["runs"].values()
    for run in runs
    if run.get("event") == "pull_request" and run.get("created_at")
}
for created_at in first_run_times:
    put(
        f"repos/{slug}/commits?sha=master&until={quote(created_at, safe='')}&per_page=1",
        [{"sha": history_sha}],
    )
registry_oid = "1" * 40
checker_oid = "2" * 40
put(f"repos/{slug}/contents/scripts/ratchet_registry.py?ref=master", {"sha": registry_oid})
put(f"repos/{slug}/contents/scripts/check_ratchet_baseline_edits.py?ref=master",
    {"sha": checker_oid})
for sha, runs in spec["runs"].items():
    put_list(f"repos/{slug}/actions/runs?head_sha={sha}&per_page=100", runs, "workflow_runs")
    status = spec.get("statuses", {}).get(sha, {
        "context": "baseline-edits", "state": "SUCCESS",
        "description": f"b:master;l:0;r:{registry_oid};c:{checker_oid}"})
    put(f"repos/{slug}/commits/{sha}/status", {"statuses": [status]})
default_ids = iter(range(80000, 90000))
for name, value in spec.get("master", {}).items():
    runs = [{"id": next(default_ids), **(run if isinstance(run, dict) else {"conclusion": run})}
            for run in (value if isinstance(value, list) else [value])]
    put(f"repos/{slug}/actions/workflows/{name}/runs?branch=master&status=completed&per_page=20",
        {"total_count": len(runs), "workflow_runs": runs})
for run_id, job_ids in spec.get("jobs", {}).items():
    put_list(f"repos/{slug}/actions/runs/{run_id}/jobs?per_page=100",
             [j if isinstance(j, dict) else {"id": j} for j in job_ids], "jobs")
for job_id, annotations in spec.get("annotations", {}).items():
    put_list(f"repos/{slug}/check-runs/{job_id}/annotations?per_page=100", annotations)
for sha, checks in spec.get("carry_checks", {}).items():
    put(f"repos/{slug}/commits/{sha}/check-runs?check_name=restack-carry&filter=all&per_page=100",
        {"total_count": len(checks), "check_runs": checks})
for number, files in spec.get("files", {}).items():
    put(f"repos/{slug}/pulls/{number}",
        {"changed_files": spec.get("changed_files", {}).get(number, len(files))})
    put_list(f"repos/{slug}/pulls/{number}/files?per_page=100",
             [name if isinstance(name, dict) else {"filename": name} for name in files])
for issue, events in spec.get("events", {}).items():
    put_list(f"repos/{slug}/issues/{issue}/events?per_page=100", events)
PYEOF

# The default fixture: three gates and two path-filtered workflows; every
# approved PR's head carries a green completed run of all three gates. PR
# 102's head also carries an older failed comment-refs run that a later
# success supersedes.
python3 - "$TMP/api-default.json" << 'PYEOF'
import json
import sys

unfiltered = "on:\n  push:\n    branches: [master]\n  pull_request:\n  workflow_dispatch:\n"
filtered = "on:\n  pull_request:\n    paths:\n      - 'engine/**'\n"
gates = ["comment-refs.yml", "instruction-size.yml", "no-plan-files.yml"]


def run(i, name, conclusion, created="2026-01-02T00:00:00Z"):
    return {"id": i, "path": f".github/workflows/{name}", "status": "completed",
            "conclusion": conclusion, "created_at": created}


runs = {sha: [run(i, name, "success") for i, name in enumerate(gates)]
        for sha in ("aaaaaaaaa1010000000000000000000000000000",
                    "aaaaaaaaa1060000000000000000000000000000",
                    "aaaaaaaaa4060000000000000000000000000000")}
runs["aaaaaaaaa1020000000000000000000000000000"] = [
    run(1, "comment-refs.yml", "failure", "2026-01-01T00:00:00Z"),
    run(2, "comment-refs.yml", "success", "2026-01-02T00:00:00Z"),
    run(3, "instruction-size.yml", "success"),
    run(4, "no-plan-files.yml", "success")]
spec = {"workflows": {**{name: unfiltered for name in gates},
                      "format-check.yml": filtered, "header-checks.yml": filtered},
        "runs": runs,
        # The PRs the lane's account, label and base predicates admit.
        "files": {
            **{number: ["engine/fixture.cpp"] for number in ("401", "402", "411", "412", "413")},
            "421": ["engine/fixture.cpp", "docs/design/objectives/fixture.md"],
            "422": [{"filename": "docs/design/fixture-moved.md", "status": "renamed",
                     "previous_filename": "docs/design/objectives/fixture-moved.md"}],
            "423": [{"filename": "docs/design/objectives-notes.md", "status": "renamed",
                     "previous_filename": "docs/design/fixture-notes.md"}],
            "425": ["engine/fixture.cpp"],
        },
        "changed_files": {"425": 2},
        "statuses": {
            "aaaaaaaaa4060000000000000000000000000000": {
                "context": "baseline-edits",
                "state": "SUCCESS",
                "description": f"b:{'9' * 40};l:0;r:{'1' * 40};c:{'2' * 40}",
            }
        }}
with open(sys.argv[1], "w", encoding="utf-8") as f:
    json.dump(spec, f)
PYEOF
python3 "$TMP/write_api.py" "$TMP/api-default" "$TMP/api-default.json"
cat > "$TMP/api-default/repos_jakildev_IrredenEngine_issues_209_comments_per_page_100" <<'EOF'
[{"user":{"login":"jakildev","type":"User"},"body":"<!-- fleet-master-ci run=701 conclusion=green -->\n\nMaster is green at commit `abcdef1`."},
 {"user":{"login":"jakildev","type":"User"},"body":"<!-- fleet-master-ci host=abcdef2 conclusion=green -->\n\nMaster is green at commit `abcdef2` from a fleet-host reading."},
 {"user":{"login":"someone-else","type":"User"},"author_association":"COLLABORATOR","body":"<!-- fleet-master-ci run=799 conclusion=red -->"}]
EOF

# --- gh stub (fails closed) -------------------------------------------------

mkdir -p "$TMP/bin"
# FIXTURES_DIR travels through the environment, not interpolated into the
# stub's source text: MSYS translates a POSIX path at the argv/env boundary
# for a native-Windows python process, but a path baked directly into program
# text is never rewritten (scripts/fleet/CLAUDE.md's native-Windows PATHEXT
# rule; the same hazard fleet-queue-ingest's own SCOPE_PY comment documents).
export FIXTURES_DIR="$TMP"
cat > "$TMP/bin/gh" << 'PYEOF'
#!/usr/bin/env python3
import json, os, re, sys

FIXTURES = os.environ["FIXTURES_DIR"]
args = sys.argv[1:]
repo = ""
prev = ""
for arg in args:
    if prev == "--repo":
        repo = arg
    prev = arg

if args[:1] == ["api"] and args[2:] == ["--paginate"] and args[1].endswith("/issues?state=open&per_page=100"):
    rows = os.environ.get("GH_STUB_OPEN_ISSUES_REST")
    if not rows:
        sys.stderr.write("gh: Bad Gateway (HTTP 502)\n")
        sys.exit(1)
    sys.stdout.write(rows)
    sys.exit(0)

if args[:1] == ["api"]:
    # `gh api <path>`: a GET with no flags. Anything else is a call this stub
    # does not model, so it fails closed.
    if len(args) != 2 or args[1].startswith("-"):
        sys.stderr.write(f"gh stub: unexpected api invocation: {' '.join(args)}\n")
        sys.exit(99)
    if os.environ.get("GH_STUB_API_LOG"):
        with open(os.environ["GH_STUB_API_LOG"], "a", encoding="utf-8") as fh:
            fh.write(args[1] + "\n")
    if os.environ.get("GH_STUB_API_FAIL"):
        sys.stderr.write("gh: API rate limit exceeded (HTTP 403)\n")
        sys.exit(1)
    translated = args[1]
    for ch in "/?&=":
        translated = translated.replace(ch, "_")
    if translated == os.environ.get("GH_STUB_API_FAIL_PATH"):
        sys.stderr.write("gh: Bad Gateway (HTTP 502)\n")
        sys.exit(1)
    api_dir = os.environ.get("GH_STUB_API") or os.path.join(FIXTURES, "api-default")
    f = os.path.join(api_dir, translated)
    if os.path.isfile(f):
        with open(f, "r", encoding="utf-8") as fh:
            sys.stdout.write(fh.read())
        sys.exit(0)
    if re.fullmatch(r"repos_jakildev_IrredenEngine_commits_[0-9a-f]+_status", translated):
        registry_oid, checker_oid = "1" * 40, "2" * 40
        head = translated.removeprefix("repos_jakildev_IrredenEngine_commits_").removesuffix("_status")
        prs_path = os.environ.get("GH_STUB_ENGINE_PRS") or os.path.join(FIXTURES, "engine-prs.json")
        with open(prs_path, encoding="utf-8") as fh:
            pr = next((row for row in json.load(fh) if row.get("headRefOid") == head), {})
        base = "9" * 40 if pr.get("baseRefName", "master") != "master" else "master"
        sys.stdout.write(json.dumps({"statuses": [{
            "context": "baseline-edits", "state": "SUCCESS",
            "description": f"b:{base};l:0;r:{registry_oid};c:{checker_oid}"}]}))
        sys.exit(0)
    if translated.startswith("repos_jakildev_IrredenEngine_git_ref_heads_"):
        sys.stdout.write(json.dumps({"object": {"sha": "9" * 40}}))
        sys.exit(0)
    sys.stderr.write("gh: Not Found (HTTP 404)\n")
    sys.exit(1)

key = (args[0] if len(args) > 0 else "", args[1] if len(args) > 1 else "", repo)
if key == ("pr", "list", "jakildev/IrredenEngine"):
    p = os.environ.get("GH_STUB_ENGINE_PRS") or os.path.join(FIXTURES, "engine-prs.json")
    sys.stdout.write(open(p, encoding="utf-8").read())
elif key == ("issue", "list", "jakildev/IrredenEngine"):
    p = os.environ.get("GH_STUB_ENGINE_ISSUES") or os.path.join(FIXTURES, "engine-issues.json")
    sys.stdout.write(open(p, encoding="utf-8").read())
elif key == ("pr", "list", "jakildev/irreden"):
    p = os.environ.get("GH_STUB_GAME_PRS")
    if not p:
        sys.exit(1)
    sys.stdout.write(open(p, encoding="utf-8").read())
elif key == ("issue", "list", "jakildev/irreden"):
    p = os.environ.get("GH_STUB_GAME_ISSUES")
    if not p:
        sys.exit(1)
    sys.stdout.write(open(p, encoding="utf-8").read())
else:
    sys.stderr.write(f"gh stub: unexpected invocation: {' '.join(args)}\n")
    sys.exit(99)
PYEOF
chmod +x "$TMP/bin/gh"
# Native-Windows twin: fleet-decisions invokes `gh` from PYTHON (subprocess),
# which cannot exec an extensionless shebang script on native-Windows python3
# (mingw64) — see scripts/fleet/CLAUDE.md's native-Windows PATHEXT rule.
# Inert on POSIX hosts.
cat > "$TMP/bin/gh.bat" << 'BATEOF'
@echo off
python3 "%~dp0gh" %*
BATEOF

# --- feedback channel fixture ----------------------------------------------

mkdir -p "$TMP/fleet-home/feedback"
mkdir -p "$TMP/fleet-home/state/declined"
cat > "$TMP/fleet-home/state/state.json" <<'EOF'
{"generated_at":"2099-01-01T00:00:00Z","repos":{"engine":{"tasks":{"open":[{"id":"#204","issue":"#204","updatedAt":"2026-10-07T12:00:00Z","shadow_merged_pr":{"number":900}}]}}}}
EOF
cp "$TMP/fleet-home/state/state.json" "$TMP/state-baseline.json"
printf '%s\n' '2026-10-07T12:00:00Z' '[delivered-by #900] implementation already merged' 'worker' 'shadow_merged_pr=900' > "$TMP/fleet-home/state/declined/task-engine-204"
touch -t 202401010000 "$TMP/fleet-home/feedback/role-worker.md"
touch -t 202401020000 "$TMP/fleet-home/feedback/.last-reviewed"
touch -t 202401030000 "$TMP/fleet-home/feedback/merger.md"

# `codex` fails closed: only the model-decision block swaps in a working stub,
# and the last case asserts that no other digest started a CLI.
write_closed_codex() {
    printf '#!/usr/bin/env bash\necho "$*" >> "%s/codex-calls"\nexit 99\n' "$TMP" \
        > "$TMP/bin/codex"
    chmod +x "$TMP/bin/codex"
}
write_closed_codex

run_decisions() {
    PATH="$TMP/bin:$PATH" FLEET_HOME="$TMP/fleet-home" \
        "$FLEET_DECISIONS" "$@" > "$TMP/out.txt" 2> "$TMP/err.txt"
    echo $?
}

# --- default run (engine + game; game unreachable) --------------------------

status=$(run_decisions)
out=$(cat "$TMP/out.txt")
err=$(cat "$TMP/err.txt")

assert_eq "$status" "0" "default run exits 0 despite unreachable game repo"
assert_contains "$err" "skipping jakildev/irreden" "unreachable repo warned on stderr"

assert_contains "$out" "10 decision(s) waiting" "headline counts merge queue, decisions, incidents and close-outs"
assert_contains "$out" "Master red (1)" "open red-master incidents get their own section"
assert_contains "$out" "engine issue #209  master red: fleet-tests.yml  [green host abcdef2]" "the incident names its newest lane event from either source"
master_line=$(grep -n '^## Master red' "$TMP/out.txt" | cut -d: -f1)
merge_line=$(grep -n '^## Merge queue' "$TMP/out.txt" | head -1 | cut -d: -f1)
[[ "$master_line" -lt "$merge_line" ]]
assert_eq "$?" "0" "the master-red section precedes the merge queue"
assert_contains "$out" "Merge queue: ready (3)" "merge queue counts all three approved PRs as ready"
assert_absent "$out" "Merge queue: held" "no held section when no approved PR has a hold"
assert_contains "$out" "(3 ready to merge, 0 held)" "headline gives the ready and held counts"
assert_contains "$out" "engine PR #101" "clean approved PR listed"
assert_contains "$out" "#102" "approved-with-nits PR listed"
assert_contains "$out" "[approved+nits]" "has-nits annotated"
assert_contains "$out" "note: fleet:needs-linux-smoke rides onto the merged PR as smoke debt (not a gate)" "smoke debt note sub-line"
assert_absent "$out" "hold: fleet:needs-linux-smoke" "smoke label is never a hold"
assert_contains "$out" "engine PR #106" "approved PR with a stale [WIP] title is listed"
assert_contains "$out" "warn: title still carries [WIP] with no fleet:wip label" "wip-title/label mismatch is flagged"
warn_lines=$(grep -c "warn: title still carries \[WIP\]" "$TMP/out.txt")
assert_eq "$warn_lines" "1" "only the mismatched PR gets the warn line, not #101/#102"
assert_contains "$out" "Decisions (5)" "decision bucket includes a stranded persistent owner"
assert_contains "$out" "engine PR #103" "gated PR in decisions"
assert_contains "$out" "gated self-config edit" "gated tag rendered"
assert_contains "$out" "engine PR #104" "design-blocked PR in decisions"
assert_contains "$out" "engine issue #201" "needs-human issue in decisions"
assert_contains "$out" "engine issue #206" "triage-recommend issue in decisions"
assert_contains "$out" "triage verdict to review" "triage tag rendered"
assert_contains "$out" "engine PR #107" "owned PR with feedback appears in decisions"
assert_contains "$out" "persistent owner fleet:claim-mac-interactive with outstanding human:needs-fix" "owned feedback names the handback surface"
assert_absent  "$out" "#105" "wip-only PR appears in no bucket"
assert_contains "$out" "Shadowed queued close-outs (1)" "compound close-out gets a counted section"
assert_contains "$out" "engine issue #204  shadowed by PR #900" "close-out names task and merged PR"
assert_contains "$out" "close: gh issue close 204 --repo jakildev/IrredenEngine" "human close command rendered"
assert_contains "$out" "issue #201 declares Blocked by: #204" "survey blocker impact rendered"
assert_contains "$out" "PR #108 declares Parked-until: #204" "survey park impact rendered"
assert_contains "$out" "epic #208 has unchecked child #204" "survey epic impact rendered"
assert_absent "$out" "issue #202 declares Blocked by: #204" "prose-only issue reference is not an impact"
assert_contains "$out" "fleet:coding-improvement: 1 open — cue" "coding-improvement cue informational below drain threshold"
assert_absent  "$out" "fleet:coding-improvement: 1 open — OVERDUE" "1 open never reads as overdue"
assert_contains "$out" "stale threshold 14d" "ancient .last-reviewed marker flips feedback cue to OVERDUE"
assert_contains "$out" "untriaged (no state labels): 1" "untriaged cue counts label-less issue"
assert_contains "$out" "engine #203" "untriaged cue names the issue"
assert_absent  "$out" "untriaged (no state labels): 1 awaiting triage — OVERDUE" "1 untriaged never reads as overdue"
assert_contains "$out" "merger" "feedback role newer than marker is unread"
assert_absent  "$out" "role-worker" "feedback role older than marker is not unread"
assert_contains "$out" "engine: 8 open PR(s) · 1 queued · 1 needs-plan" "status footer"
assert_absent  "$out" "has no completed run" "every gate ran on every approved head: no coverage hold"
assert_absent  "$out" "failed on head" \
    "a failed run superseded by a later success on the same head is no hold"
assert_absent  "$out" "gate coverage unreadable" "a readable coverage answer prints no unreadable hold"

# One outdated Codex class is one counted host decision. The same state is
# excluded from a game-only digest, and a matching ledger answer hides it.
cat > "$TMP/bin/codex" << 'EOF'
#!/usr/bin/env bash
case "$*" in
    "debug models")
        printf '%s\n' '{"models":[{"slug":"gpt-6.3-astra","visibility":"list","priority":1},{"slug":"gpt-6.2-sol","visibility":"list","priority":1},{"slug":"gpt-5.6-sol","visibility":"hide","priority":9},{"slug":"gpt-6.1-terra","visibility":"list","priority":1}]}'
        ;;
    "debug models --bundled")
        printf '%s\n' '{"models":[{"slug":"gpt-6-astra","visibility":"list","priority":1}]}'
        ;;
    "--version") printf '%s\n' 'codex-cli 9.9.9' ;;
    *) exit 2 ;;
esac
EOF
chmod +x "$TMP/bin/codex"
cat > "$TMP/fleet-home/fleet-up.conf" << 'EOF'
FLEET_RUNTIMES=claude,codex
FLEET_CODEX_MODEL_FABLE=gpt-6.3-astra
FLEET_CODEX_MODEL_OPUS=gpt-5.6-sol
FLEET_CODEX_MODEL_SONNET=gpt-6.1-terra
EOF
rm -f "$TMP/fleet-home/state/codex-models.json"
status=$(run_decisions --repo=engine)
out=$(cat "$TMP/out.txt")
assert_eq "$status" "0" "digest with a model finding exits 0"
assert_contains "$out" "11 decision(s) waiting" "model finding increments the headline"
assert_contains "$out" "## Decisions (6)" "model finding increments the Decisions heading"
assert_contains "$out" "host codex-model opus:gpt-6.2-sol" "model finding has a stable identity"
assert_contains "$out" "opus uses gpt-5.6-sol (visibility is hide); best listed model is gpt-6.2-sol" \
    "model finding names the class, current model, reason and replacement"
assert_contains "$out" "source FLEET_CODEX_MODEL_OPUS" "model finding names its override source"

printf '[]\n' > "$TMP/empty-game-prs.json"
printf '[]\n' > "$TMP/empty-game-issues.json"
status=$(GH_STUB_GAME_PRS="$TMP/empty-game-prs.json" \
    GH_STUB_GAME_ISSUES="$TMP/empty-game-issues.json" run_decisions --repo=game)
assert_eq "$status" "0" "game-only digest with model state exits 0"
assert_absent "$(cat "$TMP/out.txt")" "codex-model" "game-only digest does not repeat host model decisions"

mkdir -p "$TMP/fleet-home/decisions"
printf '%s\n' '{"outcome":"answered","model":"gpt-6.2-sol","item":{"repo":"host","kind":"codex-model","identity":"opus:gpt-6.2-sol"}}' \
    > "$TMP/fleet-home/decisions/ledger.jsonl"
status=$(run_decisions --repo=engine)
assert_eq "$status" "0" "answered model digest exits 0"
assert_absent "$(cat "$TMP/out.txt")" "host codex-model" "matching model answer hides the digest row"
rm -f "$TMP/fleet-home/decisions/ledger.jsonl" "$TMP/fleet-home/state/codex-models.json"
rm -f "$TMP/fleet-home/fleet-up.conf"
write_closed_codex

# --- baseline-edits ready-list holds ---------------------------------------

python3 - "$TMP/api-default.json" "$TMP/api-baseline.json" "$TMP/engine-prs-baseline.json" <<'PYEOF'
import json
import sys

spec = json.load(open(sys.argv[1], encoding="utf-8"))
red_head = "b" * 40
held_head = "c" * 40
gates = ["comment-refs.yml", "instruction-size.yml", "no-plan-files.yml"]
spec["runs"] = {
    head: [
        {"id": index + 1, "path": f".github/workflows/{name}",
         "status": "completed", "conclusion": "success",
         "created_at": "2026-01-02T00:00:00Z"}
        for index, name in enumerate(gates)
    ]
    for head in (red_head, held_head)
}
spec["statuses"] = {
    red_head: {"context": "baseline-edits", "state": "FAILURE",
               "description": f"b:master;l:0;r:{'1' * 40};c:{'2' * 40}"},
    held_head: {"context": "baseline-edits", "state": "SUCCESS",
                "description": f"b:master;l:0;r:{'3' * 40};c:{'2' * 40}"},
}
json.dump(spec, open(sys.argv[2], "w", encoding="utf-8"))
json.dump([
    {"number": 1101, "title": "red baseline answer", "url": "u",
     "headRefOid": red_head, "baseRefName": "master", "mergeStateStatus": "CLEAN",
     "labels": [{"name": "fleet:approved"}]},
    {"number": 1102, "title": "held baseline answer", "url": "u",
     "headRefOid": held_head, "baseRefName": "master", "mergeStateStatus": "CLEAN",
     "labels": [{"name": "fleet:approved"}]},
], open(sys.argv[3], "w", encoding="utf-8"))
PYEOF
python3 "$TMP/write_api.py" "$TMP/api-baseline" "$TMP/api-baseline.json"
status=$(GH_STUB_API="$TMP/api-baseline" GH_STUB_ENGINE_PRS="$TMP/engine-prs-baseline.json" \
    run_decisions --repo=engine)
out=$(cat "$TMP/out.txt")
assert_eq "$status" "0" "baseline-answer ready-list fixture exits 0"
assert_contains "$out" "baseline-edits is current and red" "a red baseline answer holds the ready list"
assert_contains "$out" "baseline-edits registry input changed" "a held baseline answer names its stale input"
assert_contains "$out" "(0 ready to merge, 2 held)" "neither red nor held baseline answer is ready"

decisions_source=$(cat "$FLEET_DECISIONS")
assert_contains "$decisions_source" 'survey_args=(--state "$FLEET_HOME/state/state.json" --json --require-fresh)' \
    "decisions requests the survey JSON contract"
assert_contains "$decisions_source" '"$FLEET_LIB_DIR/fleet-survey" "${survey_args[@]}"' \
    "decisions delegates close-out enrichment to fleet-survey"
assert_absent "$decisions_source" "parked_until_issue_numbers" \
    "decisions carries no Parked-until parser"
parked_tokens=$(grep -c 'Parked-until' "$FLEET_DECISIONS")
assert_eq "$parked_tokens" "1" "Parked-until appears only in the rendered survey result"

# Capture debt is informational before two hours and overdue at two hours.
cat > "$TMP/engine-issues-captures.json" <<'EOF'
[
  {"number": 6101, "title": "capture: almost overdue", "url": "u",
   "labels": [{"name": "fleet:needs-perf-capture"}]},
  {"number": 6102, "title": "capture: overdue", "url": "u",
   "labels": [{"name": "fleet:needs-perf-capture"}]}
]
EOF
cp -R "$TMP/api-default" "$TMP/api-captures"
python3 - "$TMP/api-captures" <<'PYEOF'
import json
import sys
from datetime import datetime, timedelta, timezone
from pathlib import Path

root = Path(sys.argv[1])
now = datetime.now(timezone.utc)
for number, seconds in ((6101, 7140), (6102, 7200)):
    stamp = (now - timedelta(seconds=seconds)).isoformat().replace("+00:00", "Z")
    name = f"repos_jakildev_IrredenEngine_issues_{number}_events_per_page_100"
    (root / name).write_text(json.dumps([
        {"event": "labeled", "created_at": stamp,
         "label": {"name": "fleet:needs-perf-capture"}}
    ]))
PYEOF
status=$(GH_STUB_ENGINE_ISSUES="$TMP/engine-issues-captures.json" \
    GH_STUB_API="$TMP/api-captures" run_decisions --repo=engine)
out=$(cat "$TMP/out.txt")
assert_eq "$status" "0" "capture-debt run exits 0"
assert_contains "$out" "Owed performance captures (2)" "capture debt gets its own section"
almost_line=$(grep "capture: almost overdue" "$TMP/out.txt")
overdue_line=$(grep "capture: overdue" "$TMP/out.txt")
assert_contains "$almost_line" "119m old" "a 1h59m capture remains informational"
assert_absent "$almost_line" "OVERDUE" "a 1h59m capture is not overdue"
assert_contains "$overdue_line" "OVERDUE" "a two-hour capture is overdue"
assert_contains "$overdue_line" "waiting-hours" "capture debt names its runner state"

python3 - "$TMP/fleet-home" <<'PYEOF'
import json
import sys
from datetime import datetime, timedelta, timezone
from pathlib import Path

fleet_home = Path(sys.argv[1])
now = datetime.now(timezone.utc)
status = {
    "written_at": now.isoformat().replace("+00:00", "Z"),
    "waiting_count": 2,
    "oldest_label_at": (now - timedelta(hours=2)).isoformat().replace("+00:00", "Z"),
    "reason": "live-dispatches",
    "reason_value": "3",
    "whole_window_count": 0,
}
(fleet_home / "state" / "perf-capture-status.json").write_text(json.dumps(status))
PYEOF
status=$(GH_STUB_ENGINE_ISSUES="$TMP/engine-issues-captures.json" \
    GH_STUB_API="$TMP/api-captures" run_decisions --repo=engine)
assert_eq "$status" "0" "fresh capture-status run exits 0"
fresh_line=$(grep "capture: overdue" "$TMP/out.txt")
assert_contains "$fresh_line" "live-dispatches" "fresh lane reason replaces waiting-hours"

python3 - "$TMP/fleet-home/state/perf-capture-status.json" <<'PYEOF'
import json
import sys
from datetime import datetime, timedelta, timezone
from pathlib import Path

path = Path(sys.argv[1])
status = json.loads(path.read_text())
status["written_at"] = (
    datetime.now(timezone.utc) - timedelta(seconds=601)
).isoformat().replace("+00:00", "Z")
path.write_text(json.dumps(status))
PYEOF
status=$(GH_STUB_ENGINE_ISSUES="$TMP/engine-issues-captures.json" \
    GH_STUB_API="$TMP/api-captures" run_decisions --repo=engine)
stale_line=$(grep "capture: overdue" "$TMP/out.txt")
assert_eq "$status" "0" "stale capture-status run exits 0"
assert_contains "$stale_line" "waiting-hours" "stale lane reason falls back to waiting-hours"
assert_absent "$stale_line" "live-dispatches" "stale lane reason is not reused"

python3 - "$TMP/fleet-home" <<'PYEOF'
import json
import sys
from datetime import datetime, timedelta, timezone
from pathlib import Path

fleet_home = Path(sys.argv[1])
now = datetime.now(timezone.utc)
status = {
    "written_at": now.isoformat().replace("+00:00", "Z"),
    "waiting_count": 2,
    "oldest_label_at": (now - timedelta(hours=2)).isoformat().replace("+00:00", "Z"),
    "reason": "live-dispatches",
    "reason_value": "3",
    "whole_window_count": 0,
}
(fleet_home / "state" / "perf-capture-status.json").write_text(json.dumps(status))
PYEOF

mkdir -p "$TMP/fleet-home/captures/owed/issue-6102/fixture"
printf '%s\n' '{"status":"failed"}' > \
    "$TMP/fleet-home/captures/owed/issue-6102/fixture/state.json"
status=$(GH_STUB_ENGINE_ISSUES="$TMP/engine-issues-captures.json" \
    GH_STUB_API="$TMP/api-captures" run_decisions --repo=engine)
out=$(cat "$TMP/out.txt")
failed_line=$(grep "capture: overdue" "$TMP/out.txt")
assert_eq "$status" "0" "attempt-state capture run exits 0"
assert_contains "$failed_line" "failed" "request attempt state outranks lane-wide reason"

rm -f "$TMP/fleet-home/state/declined/task-engine-204"
status=$(run_decisions --repo=engine)
out=$(cat "$TMP/out.txt")
assert_eq "$status" "0" "missing-decline run exits 0"
assert_absent "$out" "Shadowed queued close-outs" "row shadow alone is not a close-out"

printf '%s\n' '2026-10-07T12:00:00Z' '[delivered-by #900] implementation already merged' 'worker' 'shadow_merged_pr=900' > "$TMP/fleet-home/state/declined/task-engine-204"
cat > "$TMP/fleet-home/state/state.json" <<'EOF'
{"generated_at":"2099-01-01T00:00:00Z","repos":{"engine":{"tasks":{"open":[{"id":"#204","issue":"#204","updatedAt":"2026-10-07T12:00:00Z"}]}}}}
EOF
status=$(run_decisions --repo=engine)
out=$(cat "$TMP/out.txt")
assert_eq "$status" "0" "durable-decline run exits 0"
assert_contains "$out" "Shadowed queued close-outs (1)" \
    "decline line four preserves the close-out after row shadow eviction"
assert_contains "$out" "engine issue #204  shadowed by PR #900" \
    "durable decline retains the shadowing PR"

cat > "$TMP/fleet-home/state/state.json" <<'EOF'
{"generated_at":"2099-01-01T00:00:00Z","repos":{"engine":{"tasks":{"open":[{"id":"#204","issue":"#204","updatedAt":"2026-10-07T12:00:00Z","has_open_blocker":true,"blocked_by":"#4904"}]}}}}
EOF
status=$(run_decisions --repo=engine)
out=$(cat "$TMP/out.txt")
assert_eq "$status" "0" "blocked shadow run exits 0"
assert_absent "$out" "Shadowed queued close-outs" \
    "open blocker suppresses the shadowed close-out row"
assert_absent "$out" "close: gh issue close 204" \
    "open blocker suppresses the ready-to-run close command"
cp "$TMP/state-baseline.json" "$TMP/fleet-home/state/state.json"

# --- merge holds (fleet:merge-hold-<record id>) -----------------------------
# Every PR here is approved and green, so without its hold each would be in a
# merge queue: the human's with the lane off, the lane's with it on.
python3 - "$TMP/api-default" "$TMP/hold-prs.json" << 'PYEOF'
import datetime
import json
import sys
from pathlib import Path

api, prs = Path(sys.argv[1]), []
slug = "jakildev/IrredenEngine"
since = (datetime.datetime.now(datetime.timezone.utc)
         - datetime.timedelta(days=3, hours=1)).strftime("%Y-%m-%dT%H:%M:%SZ")
records = {
    601: {"kind": "owner", "what": "apply human:baseline-raise"},
    602: {"kind": "merge", "repo": slug, "number": 610},
    603: {"kind": "reading", "what": "a frame time"},
    604: None,
    605: {"kind": "close", "repo": "o/other", "number": 611},
    606: "unreadable",
    607: "no hold",
    608: {"kind": "reading", "what": "read on this head"},
    609: {"kind": "reading", "what": "read on another head"},
    612: {"kind": "reading", "what": "never read"},
    613: {"kind": "owner", "what": "bound by hand"},
    614: {"kind": "owner", "what": "apply human:baseline-raise"},
    615: {"kind": "owner", "what": "decide when to merge"},
}
permitted = {614, 615}
this_head = "." + "aaaaaaaaa101"
bound = {608: this_head, 609: "." + "b" * 12, 612: this_head, 613: this_head}
receipts = {608: "aaaaaaaaa1010000000000000000000000000000", 609: "b" * 40}
for number, record in records.items():
    label = f"fleet:merge-hold-{number}{bound.get(number, '')}"
    labels = ["fleet:approved"] + [label] * (record != "no hold")
    labels += ["human:baseline-raise"] * (number in permitted)
    prs.append({"number": number, "title": f"fleet: held {number}", "url": "u",
                "headRefOid": "aaaaaaaaa1010000000000000000000000000000",
                "author": {"login": "jakildev"}, "isCrossRepository": False,
                "labels": [{"name": name} for name in labels]})
    (api / f"repos_jakildev_IrredenEngine_pulls_{number}").write_text('{"changed_files": 1}')
    (api / f"repos_jakildev_IrredenEngine_pulls_{number}_files_per_page_100").write_text(
        '[{"filename": "engine/fixture.cpp"}]')
    comments = [] if not isinstance(record, dict) else [{
        "id": number, "created_at": since, "user": {"login": "jakildev", "type": "User"},
        "body": "<!-- fleet-merge-hold %s -->" % json.dumps(
            {"v": 1, "reason": "the baseline moves first", **record})}]
    if number in receipts:
        comments += [{**comments[0], "id": 9000, "body": "Frame time: 4 ms."},
                     {**comments[0], "id": 9001, "body": "<!-- fleet-merge-hold-reading %s -->"
                      % json.dumps({"v": 1, "hold": number, "head": receipts[number],
                                    "evidence": 9000})}]
    stem = f"repos_jakildev_IrredenEngine_issues_{number}"
    if isinstance(record, str):
        (api / f"{stem}_comments_per_page_100").write_text("not a list")
        continue
    (api / f"{stem}_comments_per_page_100").write_text(json.dumps(comments))
Path(sys.argv[2]).write_text(json.dumps(prs))
PYEOF
HOLD_CONF="$TMP/fleet-home/fleet-up.conf"
printf '[]\n' > "$TMP/hold-issues.json"
hold_section() {
    printf '%s\n' "$1" | awk -v head="$2" 'index($0, head) == 1 {p=1; print; next} /^## /{p=0} p'
}
for classes in "" all; do
    if [[ -n "$classes" ]]; then printf 'FLEET_AUTOMERGE_CLASSES=%s\n' "$classes" > "$HOLD_CONF"; else rm -f "$HOLD_CONF"; fi
    out=$(GH_STUB_ENGINE_PRS="$TMP/hold-prs.json" GH_STUB_ENGINE_ISSUES="$TMP/hold-issues.json" run_decisions --repo=engine > /dev/null; cat "$TMP/out.txt")
    decisions=$(hold_section "$out" "## Decisions")
    assert_contains "$decisions" "engine PR #601  fleet: held 601  [merge hold waits for the owner: apply human:baseline-raise; reason: the baseline moves first; 3d old; when done: nothing more, the label lifts it]" "lane '$classes': an owner-step hold is a decision with its step, reason and age"
    for number in 602 603 604 605 606 608 609 612 613 614; do
        assert_absent "$decisions" "#$number" "lane '$classes': hold $number asks the owner for nothing"
    done
    queues=$(printf '%s\n' "$out" | awk '/^## /{p = index($0, "## Merge queue") == 1} p')
    assert_contains "$queues" "engine PR #607" "lane '$classes': the PR with no hold is in a merge queue"
    assert_contains "$queues" "engine PR #608" "lane '$classes': a PR whose reading is for its current head is in a merge queue"
    assert_contains "$queues" "engine PR #614" "lane '$classes': a PR whose owner step the owner's label has met is in a merge queue"
    for number in 601 602 603 604 605 606 609 612 613 615; do
        assert_absent "$queues" "#$number" "lane '$classes': held PR $number is in no merge queue"
    done
    assert_contains "$decisions" "engine PR #615  fleet: held 615  [merge hold waits for the owner: decide when to merge; reason: the baseline moves first; 3d old; when done: fleet-merge-hold release 615 --repo engine --owner-done --hold 615]" "lane '$classes': the owner's label meets no other owner step"
    assert_eq "$(grep -c "merge holds (" "$TMP/out.txt")" "1" "lane '$classes': the other holds are on one status line"
    assert_contains "$(hold_section "$out" "## Status")" "merge holds (8): engine PR #602 waits for #610 to merge; engine PR #603 waits for a posted reading: a frame time; engine PR #604 names no valid condition (bare); engine PR #605 waits for o/other#611 to close; engine PR #606 is unreadable (" "lane '$classes': the status line names each PR and what it waits for"
    assert_contains "$(hold_section "$out" "## Status")" "engine PR #609 waits for a posted reading: read on another head" "lane '$classes': a reading of an older head is waited for again"
    assert_contains "$(hold_section "$out" "## Status")" "engine PR #612 waits for a posted reading: never read; engine PR #613 names no valid condition (bare)" "lane '$classes': a label bound to the current head with no reading behind it still holds"
    assert_absent "$(hold_section "$out" "## Status")" "PR #608" "lane '$classes': a hold that lets the current head merge is not listed"
    assert_absent "$(hold_section "$out" "## Status")" "PR #614" "lane '$classes': an owner step the owner's label has met is not listed as a hold"
done
rm -f "$HOLD_CONF"

# --- drain thresholds: both arms of each cue --------------------------------

# Fresh marker (now), one feedback file made newer a second later: unread
# but not stale — the feedback cue must render informational, not OVERDUE.
touch "$TMP/fleet-home/feedback/.last-reviewed"
sleep 1
touch "$TMP/fleet-home/feedback/merger.md"

status=$(run_decisions --repo=engine)
out=$(cat "$TMP/out.txt")
assert_eq "$status" "0" "fresh-marker run exits 0"
assert_contains "$out" "merger" "feedback file newer than fresh marker is still unread"
assert_contains "$out" "cue \`review-fleet-feedback\`" "fresh-marker feedback cue still points at the skill"
assert_absent  "$out" "stale threshold" "fresh marker keeps the feedback cue informational"

# 12 open coding-improvement tickets: the cue flips to OVERDUE.
python3 - "$TMP/engine-issues-many.json" << 'PYEOF'
import json
import sys

issues = [
    {
        "number": 300 + i,
        "title": f"improvement: rule {i}",
        "url": "u",
        "labels": [{"name": "fleet:coding-improvement"}],
    }
    for i in range(12)
]
with open(sys.argv[1], "w", encoding="utf-8") as f:
    json.dump(issues, f)
PYEOF

status=$(GH_STUB_ENGINE_ISSUES="$TMP/engine-issues-many.json" run_decisions --repo=engine)
out=$(cat "$TMP/out.txt")
assert_eq "$status" "0" "threshold run exits 0"
assert_contains "$out" "fleet:coding-improvement: 12 open — OVERDUE" "12 open flips the cue to OVERDUE"
assert_contains "$out" "drain threshold 12" "overdue cue names the threshold"

# 11 untriaged (label-less) issues: the cue stays informational, one under
# the drain threshold.
python3 - "$TMP/engine-issues-untriaged-11.json" << 'PYEOF'
import json
import sys

issues = [
    {"number": 400 + i, "title": f"idea: untriaged {i}", "url": "u", "labels": []}
    for i in range(11)
]
with open(sys.argv[1], "w", encoding="utf-8") as f:
    json.dump(issues, f)
PYEOF

status=$(GH_STUB_ENGINE_ISSUES="$TMP/engine-issues-untriaged-11.json" run_decisions --repo=engine)
out=$(cat "$TMP/out.txt")
assert_eq "$status" "0" "11-untriaged run exits 0"
assert_contains "$out" "untriaged (no state labels): 11 awaiting triage — engine #400" \
    "11 open renders informational, no OVERDUE marker"
assert_absent  "$out" "OVERDUE" "11 untriaged never reads as overdue"

# 12 untriaged issues: the cue flips to OVERDUE.
python3 - "$TMP/engine-issues-untriaged-12.json" << 'PYEOF'
import json
import sys

issues = [
    {"number": 400 + i, "title": f"idea: untriaged {i}", "url": "u", "labels": []}
    for i in range(12)
]
with open(sys.argv[1], "w", encoding="utf-8") as f:
    json.dump(issues, f)
PYEOF

status=$(GH_STUB_ENGINE_ISSUES="$TMP/engine-issues-untriaged-12.json" run_decisions --repo=engine)
out=$(cat "$TMP/out.txt")
assert_eq "$status" "0" "12-untriaged run exits 0"
assert_contains "$out" "untriaged (no state labels): 12 awaiting triage — OVERDUE" \
    "12 open flips the untriaged cue to OVERDUE"
assert_contains "$out" "drain threshold 12" "overdue untriaged cue names the threshold"
assert_contains "$out" "triage-protocol.md" "overdue untriaged cue names the drain"

# Restore the ancient marker layout for any later cases.
touch -t 202401010000 "$TMP/fleet-home/feedback/role-worker.md"
touch -t 202401020000 "$TMP/fleet-home/feedback/.last-reviewed"
touch -t 202401030000 "$TMP/fleet-home/feedback/merger.md"

# --- marker age under GNU stat ----------------------------------------------
#
# The marker-age read must try GNU's `-c %Y` before BSD's `-f %m`: GNU reads
# `-f`'s argument as a path, so it emits a filesystem block on stdout that
# poisons the captured mtime and aborts the digest under `set -e`. This stub
# emulates GNU stat so a macOS host still exercises the Linux path.
cat > "$TMP/bin/stat" << 'EOF'
#!/usr/bin/env bash
# Delegate to the host's real stat, trying both spellings (this stub runs on
# macOS and Linux alike); the shim's job is only to mimic GNU's *interface*.
real_mtime() {
    /usr/bin/stat -c %Y "$1" 2>/dev/null || /usr/bin/stat -f %m "$1" 2>/dev/null
}
if [[ "$1" == "-c" && "$2" == "%Y" ]]; then
    real_mtime "$3"
    exit $?
fi
if [[ "$1" == "-f" ]]; then
    # GNU: %m is not a format here, it's a path that does not exist.
    echo "  File: \"$3\""
    echo "Blocks: Total: 1  Free: 1  Available: 1"
    echo "stat: cannot read file system information for '$2'" >&2
    exit 1
fi
exit 1
EOF
chmod +x "$TMP/bin/stat"

status=$(run_decisions --repo=engine)
out=$(cat "$TMP/out.txt")
assert_eq "$status" "0" "GNU-stat run exits 0"
assert_contains "$out" "stale threshold 14d" \
    "ancient marker still flips the feedback cue to OVERDUE under GNU stat"
assert_absent "$out" "Blocks: Total" \
    "GNU stat's filesystem block never leaks into the report"

rm -f "$TMP/bin/stat"

# --- CI gate holds: a recorded head replayed ---------------------------------
#
# The runs payload below is recorded from `actions/runs?head_sha=` for a PR
# that merged on checks completed about 16 hours before the instruction-size
# gate landed, with a failed comment-refs run among them.

cat > "$TMP/engine-prs-replay.json" << 'EOF'
[
  {"number": 3333, "title": "engine: approved on checks that predate a gate", "url": "u",
   "headRefOid": "2f0ebed838762bc4ff38bb2a27be70ae85d2c1fb",
   "labels": [{"name": "fleet:approved"}]}
]
EOF

python3 - "$TMP/api-default.json" "$TMP/api-replay.json" << 'PYEOF'
import json
import sys

HEAD = "2f0ebed838762bc4ff38bb2a27be70ae85d2c1fb"
with open(sys.argv[1], encoding="utf-8") as f:
    spec = json.load(f)
spec["runs"] = {HEAD: [
    {"conclusion": "success", "created_at": "2026-09-12T02:24:01Z", "event": "pull_request",
     "head_sha": HEAD, "id": 34667552839, "name": "Format Check",
     "path": ".github/workflows/format-check.yml", "status": "completed"},
    {"conclusion": "failure", "created_at": "2026-09-12T02:24:01Z", "event": "pull_request",
     "head_sha": HEAD, "id": 34667552882, "name": "Comment Refs",
     "path": ".github/workflows/comment-refs.yml", "status": "completed"},
    {"conclusion": "success", "created_at": "2026-09-12T02:24:01Z", "event": "pull_request",
     "head_sha": HEAD, "id": 34667552846, "name": "Header Checks",
     "path": ".github/workflows/header-checks.yml", "status": "completed"},
    {"conclusion": "success", "created_at": "2026-09-12T02:24:01Z", "event": "pull_request",
     "head_sha": HEAD, "id": 34667552864, "name": "No Plan Files",
     "path": ".github/workflows/no-plan-files.yml", "status": "completed"}]}
spec["master"] = {"comment-refs.yml": "success"}
with open(sys.argv[2], "w", encoding="utf-8") as f:
    json.dump(spec, f)
PYEOF
python3 "$TMP/write_api.py" "$TMP/api-replay" "$TMP/api-replay.json"

status=$(GH_STUB_ENGINE_PRS="$TMP/engine-prs-replay.json" GH_STUB_API="$TMP/api-replay" \
    run_decisions --repo=engine)
out=$(cat "$TMP/out.txt")
assert_eq "$status" "0" "replay run exits 0"
assert_contains "$out" \
    "hold: .github/workflows/instruction-size.yml has no completed run on head 2f0ebed83 — Update branch to trigger it" \
    "a gate with no run on the head is held"
assert_contains "$out" \
    "hold: .github/workflows/comment-refs.yml failed on head 2f0ebed83 (master: success)" \
    "a failed run on the head is held, naming master's conclusion"
hold_lines=$(grep -c "      hold: " "$TMP/out.txt")
assert_eq "$hold_lines" "2" "exactly the two gate holds"
assert_absent "$out" "format-check.yml" "a path-filtered workflow that passed is never held"
assert_absent "$out" "header-checks.yml" "a second path-filtered workflow is never held"

status=$(GH_STUB_ENGINE_PRS="$TMP/engine-prs-replay.json" GH_STUB_API_FAIL=1 \
    run_decisions --repo=engine)
out=$(cat "$TMP/out.txt")
assert_eq "$status" "0" "an API failure is not fatal to the digest"
assert_contains "$out" \
    "hold: gate coverage unreadable (gh api repos/jakildev/IrredenEngine: gh: API rate limit exceeded (HTTP 403))" \
    "an API failure prints an unreadable hold, never a clean reading"

# --- retargeted heads with no workflow run ----------------------------------

python3 - "$TMP/api-retarget.json" "$TMP/engine-prs-retarget.json" <<'PYEOF'
import json
import sys

unfiltered = "on:\n  push:\n    branches: [master]\n  pull_request:\n"
heads = {number: f"{number}" * 10 for number in range(6101, 6106)}


def push_event(number, created):
    return {"event": "head_ref_force_pushed", "created_at": created,
            "commit_id": heads[number]}


def base_event(created):
    return {"event": "base_ref_changed", "created_at": created}


spec = {
    "workflows": {"instruction-size.yml": unfiltered},
    "runs": {
        heads[6101]: [], heads[6102]: [],
        heads[6103]: [{"id": 6103, "path": ".github/workflows/instruction-size.yml",
                       "status": "queued", "conclusion": None,
                       "created_at": "2026-12-18T01:02:00Z"}],
        heads[6104]: [], heads[6105]: [],
    },
    "events": {
        "6101": [push_event(6101, "2026-12-18T01:00:00Z"),
                 base_event("2026-12-18T01:01:00Z")],
        "6102": [base_event("2026-12-18T01:00:00Z"),
                 push_event(6102, "2026-12-18T01:01:00Z")],
        "6103": [push_event(6103, "2026-12-18T01:00:00Z"),
                 base_event("2026-12-18T01:01:00Z")],
        "6104": [push_event(6104, "2026-12-18T01:00:00Z"),
                 base_event("2026-12-18T01:01:00Z")],
    },
}
prs = [
    {"number": number, "title": f"fleet: retarget control {number}", "url": "u",
     "headRefOid": heads[number], "headRefName": f"feature-{number}",
     "baseRefName": "master",
     "mergeable": "CONFLICTING" if number == 6104 else "MERGEABLE",
     "labels": [{"name": "fleet:approved"}]}
    for number in heads
]
with open(sys.argv[1], "w", encoding="utf-8") as f:
    json.dump(spec, f)
with open(sys.argv[2], "w", encoding="utf-8") as f:
    json.dump(prs, f)
PYEOF
python3 "$TMP/write_api.py" "$TMP/api-retarget" "$TMP/api-retarget.json"

status=$(GH_STUB_ENGINE_PRS="$TMP/engine-prs-retarget.json" GH_STUB_API="$TMP/api-retarget" \
    run_decisions --repo=engine)
out=$(cat "$TMP/out.txt")
assert_eq "$status" "0" "retarget reading exits 0"
retarget_block() {
    awk -v head="engine PR #$1 " '/^  [a-z]+ PR #/{on = index($0, head) > 0} on' "$TMP/out.txt"
}
assert_contains "$(retarget_block 6101)" \
    "hold: .github/workflows/instruction-size.yml has no workflow run on head 610161016 after its base changed — tier-0 will close and reopen the PR" \
    "push-before-retarget head names the tier-0 repair"
assert_absent "$(retarget_block 6101)" "Update branch" \
    "push-before-retarget head does not advise Update branch"
mkdir -p "$TMP/fleet-home/state/stranded-pr-repair"
cat > "$TMP/fleet-home/state/stranded-pr-repair/engine-6101.json" <<'EOF'
{"repo":"engine","slug":"jakildev/IrredenEngine","pr":6101,"head":"6101610161016101610161016101610161016101","status":"failed","commented":true}
EOF
status=$(GH_STUB_ENGINE_PRS="$TMP/engine-prs-retarget.json" GH_STUB_API="$TMP/api-retarget" \
    run_decisions --repo=engine)
assert_eq "$status" "0" "failed-repair digest exits 0"
assert_contains "$(retarget_block 6101)" "close and reopen the PR to trigger it" \
    "a failed tier-0 repair becomes an owner action"
rm -f "$TMP/fleet-home/state/stranded-pr-repair/engine-6101.json"
for number in 6102 6104 6105; do
    assert_contains "$(retarget_block "$number")" "Update branch to trigger it" \
        "control PR $number keeps the ordinary missing-run remedy"
done
assert_contains "$(retarget_block 6103)" \
    "hold: .github/workflows/instruction-size.yml is queued on head 610361036 (run created 2026-12-18T01:02:00Z) — nothing to trigger" \
    "a queued gate reads as waiting"
assert_absent "$(retarget_block 6103)" "Update branch" \
    "a queued gate does not advise Update branch"
assert_contains "$out" "9 decision(s) waiting (0 ready to merge, 5 held)" \
    "a waiting gate is still held, not ready"

# --- a workflow that starts only for a pull request aimed at master ----------

python3 - "$TMP/api-owed.json" "$TMP/engine-prs-owed.json" <<'PYEOF'
import datetime
import json
import sys

lint = ".github/workflows/lint.yml"
long_build = ".github/workflows/long.yml"
now = datetime.datetime.now(datetime.timezone.utc)


def ago(minutes):
    return (now - datetime.timedelta(minutes=minutes)).strftime("%Y-%m-%dT%H:%M:%SZ")


def run(path, created, **over):
    return {"id": 1, "path": path, "status": "completed", "conclusion": "success",
            "event": "pull_request", "created_at": created, **over}


linted = [run(lint, ago(90))]
built = run(long_build, ago(85), id=2)
# A native stack member's run: started, and its one job skipped.
skipped = run(long_build, ago(80), id=3, conclusion="skipped")
linting = run(lint, ago(70), id=4, status="in_progress", conclusion=None)
building = run(long_build, ago(70), id=5, status="in_progress", conclusion=None)
retarget = [{"event": "base_ref_changed", "created_at": ago(60)}]
rows = {  # number: (base, extra labels, changed files, runs on the head, events)
    6201: ("master", [], ["engine/a.cpp"], linted, retarget),
    6202: ("master", ["fleet:claim-host"], ["engine/a.cpp"], linted, retarget),
    6203: ("master", [], ["engine/a.cpp"], linted, []),
    6204: ("master", [], ["engine/a.cpp"], linted,
           retarget + [{"event": "reopened", "created_at": ago(1)}]),
    6205: ("master", [], ["engine/a.cpp"], linted,
           retarget + [{"event": "reopened", "created_at": ago(30)}]),
    6206: ("master", [], ["docs/a.md"], linted, retarget),
    6207: ("master", [], ["engine/a.cpp"], linted + [run(long_build, ago(80), id=2)], retarget),
    6208: ("master", [], ["engine/a.cpp"], linted, retarget),
    6209: ("master", [], ["engine/a.cpp"], linted + [skipped], retarget),
    6210: ("master", [], ["engine/a.cpp"], linted + [built, skipped], retarget),
    6211: ("claude/1-parent", [], ["engine/a.cpp"], linted, []),
    6212: ("claude/1-parent", [], ["docs/a.md"], linted, []),
    6213: ("claude/1-parent", [], ["engine/a.cpp"], linted, []),
    6214: ("claude/1-parent", [], ["engine/a.cpp"], linted + [built], []),
    6215: ("claude/1-parent", [], ["engine/a.cpp"], linted + [skipped], []),
    6216: ("claude/1-parent", [], ["engine/a.cpp"], linted + [built, skipped], []),
    6217: ("claude/1-parent", [], ["engine/a.cpp"], [linting, skipped], []),
    6218: ("master", [], ["engine/a.cpp"], [linting, skipped], retarget),
    6219: ("master", [], ["engine/a.cpp"], linted + [building], retarget),
    6221: ("master", [], ["engine/a.cpp"], linted, retarget),
}
heads = {number: f"{number}" * 10 for number in rows}
# Replaced heads a restack-carry check names: one that built the long workflow,
# and one whose pull request run of it failed under a later dispatched pass.
BUILT, DISPATCHED = "b" * 40, "d" * 40
carries = {6217: BUILT, 6218: BUILT, 6219: DISPATCHED}
spec = {
    "workflows": {
        "lint.yml": "on:\n  pull_request:\n",
        "long.yml": ("name: Long Build\non:\n  pull_request:\n    branches: [master]\n"
                     "    paths:\n      - 'engine/**'\njobs:\n  build:\n"
                     "    if: github.event_name != 'pull_request' || "
                     "github.event.pull_request.base.ref == 'master'\n")},
    "runs": {**{heads[number]: row[3] for number, row in rows.items()}, "6222" * 10: linted,
             BUILT: linted + [built],
             DISPATCHED: linted + [run(long_build, ago(85), id=6, conclusion="failure"),
                                   run(long_build, ago(80), id=7, event="workflow_dispatch")]},
    "carry_checks": {heads[number]: [{
        "id": number, "name": "restack-carry", "app": {"id": 15368}, "status": "completed",
        "conclusion": "success", "external_id": f"restack-carry:{source}"}]
        for number, source in carries.items()},
    "files": {str(number): row[2] for number, row in rows.items()},
    "changed_files": {"6208": 2, "6213": 2},
    "statuses": {heads[number]: {
        "context": "baseline-edits", "state": "SUCCESS",
        "description": f"b:{'9' * 40};l:0;r:{'1' * 40};c:{'2' * 40}"}
        for number, row in rows.items() if row[0] != "master"},
    "events": {str(number): row[4] for number, row in rows.items()},
}
prs = [{"number": number, "title": f"engine: owed control {number}", "url": "u",
        "headRefOid": heads[number], "headRefName": f"feature-{number}",
        "baseRefName": row[0], "mergeable": "MERGEABLE",
        "labels": [{"name": name} for name in ["fleet:approved", *row[1]]]}
       for number, row in rows.items()]
# An open child on 6221 keeps tier-0 off it.
prs.append({"number": 6222, "title": "engine: child of 6221", "url": "u", "labels": [],
            "headRefOid": "6222" * 10, "headRefName": "feature-6222",
            "baseRefName": "feature-6221", "mergeable": "MERGEABLE"})
with open(sys.argv[1], "w", encoding="utf-8") as f:
    json.dump(spec, f)
with open(sys.argv[2], "w", encoding="utf-8") as f:
    json.dump(prs, f)
PYEOF
python3 "$TMP/write_api.py" "$TMP/api-owed" "$TMP/api-owed.json"
owed_digest() {
    status=$(GH_STUB_ENGINE_PRS="$TMP/engine-prs-owed.json" GH_STUB_API="$TMP/api-owed" \
        run_decisions --repo=engine)
}
owed_holds() { retarget_block "$1" | grep -E '^ +hold:' | sed 's/^ *//'; }
section_of() {  # the merge-queue section PR $1 is listed under
    awk -v head="engine PR #$1 " '/^## /{section = $0} index($0, head){print section; exit}' \
        "$TMP/out.txt"
}
owed_line() {
    echo "hold: Long Build (.github/workflows/long.yml) never ran on head $1, which owes it before master — $2"
}
by_hand="close and reopen the PR to trigger it"
owed_digest
assert_eq "$status" "0" "the owed-workflow digest exits 0"
assert_eq "$(owed_holds 6201)" "$(owed_line 620162016 "tier-0 will close and reopen the PR")" \
    "a head retargeted to master names the workflow, the head and tier-0's repair, once"
assert_eq "$(owed_holds 6202)" "$(owed_line 620262026 "$by_hand")" "a claimed PR is a person's"
assert_eq "$(owed_holds 6203)" "$(owed_line 620362036 "$by_hand")" \
    "with no base change on record it is a person's"
assert_eq "$(owed_holds 6204)" \
    "$(owed_line 620462046 "tier-0 reopened the PR; waiting for workflow delivery")" \
    "a reopen inside the delivery window is waited for"
assert_eq "$(owed_holds 6205)" "$(owed_line 620562056 "$by_hand")" \
    "a reopen that started nothing becomes a person's"
assert_eq "$(owed_holds 6221)" "$(owed_line 622162216 "$by_hand")" "an open child is a person's"
assert_eq "$(owed_holds 6209)" "$(owed_line 620962096 "tier-0 will close and reopen the PR")" \
    "a head whose newest run was skipped is held as one with no run"
assert_eq "$(owed_holds 6210)" "$(owed_line 621062106 "tier-0 will close and reopen the PR")" \
    "an older passing run under a skipped one is no build"
for number in 6201 6202 6203 6204 6205 6208 6209 6210 6211 6213 6215 6216 6217 6219 6221; do
    assert_contains "$(section_of "$number")" "Merge queue: held" "PR $number is listed as held"
done
for number in 6206 6207 6212 6214; do
    assert_contains "$(section_of "$number")" "Merge queue: ready" "PR $number is listed as ready"
    assert_eq "$(owed_holds "$number")" "" "PR $number has no hold"
done
assert_eq "$(owed_holds 6211)" \
    "hold: long workflows (Long Build) run when this PR is replayed onto master — nothing to trigger, and a merge from the stack would land it unbuilt" \
    "a stacked PR waits for its replay and asks nobody to trigger a run"
for number in 6215 6216; do
    assert_eq "$(owed_holds "$number")" "$(owed_holds 6211)" \
        "PR $number: a stacked head whose newest run was skipped waits for its replay"
done
assert_contains "$(owed_holds 6217)" "$(owed_holds 6211)" \
    "a build carried from a replaced head does not stand in for the replay of a stacked head"
assert_absent "$(owed_holds 6218)" "never ran on head" \
    "a head aimed at master with a carried build of the workflow is not held for it"
assert_contains "$(owed_holds 6219)" \
    "hold: .github/workflows/long.yml failed on head 621962196 (carried from ddddddddd)" \
    "a dispatched pass on a replaced head does not stand in for its failed pull request run"
for number in 6208 6213; do
    assert_eq "$(owed_holds "$number")" \
        "hold: owed workflows unreadable (changed-file count 2 != listed 1)" \
        "PR $number: an owed set that cannot be computed is one hold"
done
assert_absent "$(cat "$TMP/out.txt")" "Update branch to trigger it" "nobody is told to Update branch"
mkdir -p "$TMP/fleet-home/state/stranded-pr-repair"
printf '{"repo":"engine","slug":"jakildev/IrredenEngine","pr":6201,"head":"%s","status":"failed","commented":true}\n' \
    "$(printf '6201%.0s' {1..10})" > "$TMP/fleet-home/state/stranded-pr-repair/engine-6201.json"
owed_digest
assert_eq "$(owed_holds 6201)" "$(owed_line 620162016 "$by_hand")" "a failed repair is a person's"
rm -f "$TMP/fleet-home/state/stranded-pr-repair/engine-6201.json"

# --- merge queue split: ready apart from held --------------------------------
#
# One clean approved PR and one whose head failed a workflow: the clean one is
# listed as ready, the red one as held with its hold, and the headline counts
# each. GitHub's merge button is enabled on both.

cat > "$TMP/engine-prs-split.json" << 'EOF'
[
  {"number": 4101, "title": "engine: clean approved", "url": "u",
   "headRefOid": "aaaaaaaaa1010000000000000000000000000000",
   "labels": [{"name": "fleet:approved"}]},
  {"number": 4102, "title": "engine: approved on a red head", "url": "u",
   "headRefOid": "fffffffff4102000000000000000000000000000",
   "headRefName": "feature-4102", "baseRefName": "master",
   "mergeable": "MERGEABLE", "mergeStateStatus": "UNSTABLE",
   "labels": [{"name": "fleet:approved"}, {"name": "fleet:checks-red"}]}
]
EOF
python3 - "$TMP/api-default.json" "$TMP/api-split.json" << 'PYEOF'
import json
import sys

with open(sys.argv[1], encoding="utf-8") as f:
    spec = json.load(f)
for run in spec["runs"]["aaaaaaaaa1010000000000000000000000000000"]:
    run["created_at"] = "2026-01-04T00:00:00Z"
spec["runs"]["fffffffff4102000000000000000000000000000"] = [
    {"id": 41 + i, "path": f".github/workflows/{name}", "status": "completed",
     "conclusion": conclusion, "created_at": "2026-01-02T00:00:00Z"}
    for i, (name, conclusion) in enumerate((("comment-refs.yml", "success"),
                                            ("instruction-size.yml", "failure")))]
spec["master"] = {
    "comment-refs.yml": {
        "conclusion": "failure", "created_at": "2026-01-03T00:00:00Z",
    },
    "instruction-size.yml": {
        "conclusion": "success", "created_at": "2026-01-03T00:00:00Z",
    },
    "no-plan-files.yml": {
        "conclusion": "success", "created_at": "2026-01-03T00:00:00Z",
    },
}
with open(sys.argv[2], "w", encoding="utf-8") as f:
    json.dump(spec, f)
PYEOF
python3 "$TMP/write_api.py" "$TMP/api-split" "$TMP/api-split.json"
python3 - "$TMP/api-split" << 'PYEOF'
import json
import re
import sys
from pathlib import Path

path = "repos/jakildev/IrredenEngine/compare/master...feature-4102"
(Path(sys.argv[1]) / re.sub(r"[/?&=]", "_", path)).write_text(
    json.dumps({"status": "ahead", "commits": [{"parents": [{}]}]})
)
PYEOF

status=$(GH_STUB_ENGINE_PRS="$TMP/engine-prs-split.json" GH_STUB_API="$TMP/api-split" \
    run_decisions --repo=engine)
out=$(cat "$TMP/out.txt")
assert_eq "$status" "0" "split run exits 0"
assert_contains "$out" "(1 ready to merge, 1 held)" "the headline counts ready and held apart"
ready_section=$(awk '/^## Merge queue: ready/{on=1; print; next} /^## /{on=0} on' "$TMP/out.txt")
held_section=$(awk '/^## Merge queue: held/{on=1; print; next} /^## /{on=0} on' "$TMP/out.txt")
assert_contains "$ready_section" "## Merge queue: ready (1)" "the ready section carries its count"
assert_contains "$ready_section" "engine PR #4101" "the clean approved PR is ready"
assert_absent "$ready_section" "#4102" "the red PR is not listed as ready"
assert_contains "$held_section" "## Merge queue: held (1)" "the held section carries its count"
assert_contains "$held_section" "engine PR #4102" "the red PR is held"
assert_contains "$held_section" \
    "hold: stale failed checks: .github/workflows/instruction-size.yml — tier-0 will refresh the branch" \
    "a covered red head names the fleet refresh instead of Update branch"
covered_hold_lines=$(grep -c "      hold: " <<< "$held_section")
assert_eq "$covered_hold_lines" "1" \
    "the covered red head has only the tier-0 refresh hold"
assert_absent "$held_section" "Update branch" \
    "covered stale, passed-then-master-failed, and missing-run holds are replaced"
assert_absent "$held_section" "#4101" "the clean PR is not listed as held"

python3 - "$TMP/engine-prs-split.json" "$TMP/engine-prs-split-claimed.json" << 'PYEOF'
import json
import sys

prs = json.load(open(sys.argv[1], encoding="utf-8"))
prs[1]["labels"].append({"name": "fleet:reviewing-mac-pool-1"})
json.dump(prs, open(sys.argv[2], "w", encoding="utf-8"))
PYEOF
status=$(GH_STUB_ENGINE_PRS="$TMP/engine-prs-split-claimed.json" GH_STUB_API="$TMP/api-split" \
    run_decisions --repo=engine)
out=$(cat "$TMP/out.txt")
assert_eq "$status" "0" "claimed stale-head control exits 0"
assert_contains "$out" \
    "hold: .github/workflows/instruction-size.yml failed on head fffffffff (master: success)" \
    "an uncovered red head keeps the pre-fix hold text"

# --- red heads reconcile R12 routed -------------------------------------------
#
# Every head failed a gate that is green on master and not stale. 4301 is the
# author's (first red head), 4302 a human's (a later one). 4303 to 4305 are
# approved: 4303's head is in the ledger, 4304 has an entry for an earlier head
# only, and 4305 has none. 4308 and 4309 are approved, in the ledger and without
# the label: only 4308's was added after its entry, so 4309 was not sent back
# yet. 4306 is an approved child of 4305 whose head is in the
# ledger, and 4307 a child of a branch with no open PR. 4310 and 4311 match 4303
# and 4308, but a stranger posted their entries. A fleet App posted 4308's.

python3 - "$TMP/api-default.json" "$TMP/api-routed.json" "$TMP/engine-prs-routed.json" << 'PYEOF'
import json
import sys

with open(sys.argv[1], encoding="utf-8") as f:
    spec = json.load(f)
labels = {4301: ["fleet:needs-fix", "fleet:checks-red"],
          4302: ["fleet:needs-human", "fleet:checks-red"],
          4303: ["fleet:approved", "fleet:checks-red"],
          4304: ["fleet:approved"], 4305: ["fleet:approved"],
          4306: ["fleet:approved", "fleet:checks-red"], 4307: ["fleet:approved"],
          4308: ["fleet:approved"], 4309: ["fleet:approved"],
          4310: ["fleet:approved", "fleet:checks-red"], 4311: ["fleet:approved"]}
bases = {4306: "feature-4305", 4307: "feature-gone"}
heads = {number: f"{number}" * 10 for number in labels}
gates = ["comment-refs.yml", "instruction-size.yml", "no-plan-files.yml"]
for number, head in heads.items():
    spec["runs"][head] = [
        {"id": number * 10 + i, "path": f".github/workflows/{name}", "status": "completed",
         "conclusion": "failure" if i == 0 else "success",
         "created_at": "2026-01-02T00:00:00Z"} for i, name in enumerate(gates)]
spec["master"] = {name: {"conclusion": "success", "created_at": "2026-01-01T00:00:00Z"}
                  for name in gates}
spec["events"] = {number: [{"event": "labeled", "label": {"name": "fleet:checks-red"},
                            "created_at": at}]
                  for number, at in ((4308, "2026-01-02T02:00:00Z"),
                                     (4311, "2026-01-02T02:00:00Z"),
                                     (4309, "2026-01-01T00:00:00Z"))}
with open(sys.argv[2], "w", encoding="utf-8") as f:
    json.dump(spec, f)
with open(sys.argv[3], "w", encoding="utf-8") as f:
    json.dump([{"number": number, "title": f"engine: red {number}", "url": "u",
                "headRefOid": heads[number], "headRefName": f"feature-{number}",
                "baseRefName": bases.get(number, "master"), "mergeable": "MERGEABLE",
                "mergeStateStatus": "UNSTABLE",
                "labels": [{"name": name} for name in labels[number]]}
               for number in labels], f)
PYEOF
python3 "$TMP/write_api.py" "$TMP/api-routed" "$TMP/api-routed.json"
PYTHONPATH="$SCRIPT_DIR" python3 - "$TMP/api-routed" << 'PYEOF'
import json
import sys
from pathlib import Path

import fleet_checks_red

owner = {"user": {"login": "jakildev", "type": "User"}, "performed_via_github_app": None}
app = {"user": {"login": "fleet-mac[bot]", "type": "Bot"},
       "performed_via_github_app": {"owner": {"login": "jakildev"}}}
stranger = {"user": {"login": "stranger", "type": "User"}, "performed_via_github_app": None}
for number, head, author in (
        (4303, "4303" * 10, owner), (4304, "a" * 40, owner), (4306, "4306" * 10, owner),
        (4308, "4308" * 10, app), (4309, "4309" * 10, owner),
        (4310, "4310" * 10, stranger), (4311, "4311" * 10, stranger)):
    body = fleet_checks_red.evidence_body(
        {"route": "author", "head": head, "runs": [["comment-refs", "u"]]})
    (Path(sys.argv[1]) / f"repos_jakildev_IrredenEngine_issues_{number}_comments_per_page_100"
     ).write_text(json.dumps([{**author, "body": body, "created_at": "2026-01-02T01:00:00Z"}]))
PYEOF
status=$(GH_STUB_ENGINE_PRS="$TMP/engine-prs-routed.json" GH_STUB_API="$TMP/api-routed" \
    run_decisions --repo=engine)
out=$(cat "$TMP/out.txt")
assert_eq "$status" "0" "routed-head reading exits 0"
held_section=$(awk '/^## Merge queue: held/{on=1; print; next} /^## /{on=0} on' "$TMP/out.txt")
decision_section=$(awk '/^## Decisions/{on=1; print; next} /^## /{on=0} on' "$TMP/out.txt")
assert_absent "$out" "PR #4301" "a first red head is the author's, so the digest does not list it"
owned=$(python3 - "$SCRIPT_DIR" "$TMP/engine-prs-routed.json" << 'PYEOF'
import importlib.machinery
import importlib.util
import json
import sys

sys.path.insert(0, sys.argv[1])
loader = importlib.machinery.SourceFileLoader("scout", sys.argv[1] + "/fleet-state-scout")
scout = importlib.util.module_from_spec(importlib.util.spec_from_loader("scout", loader))
loader.exec_module(scout)
print(" ".join(str(pr["number"]) for pr in json.load(open(sys.argv[2], encoding="utf-8"))
               if scout.worker_feedback_labels({label["name"] for label in pr["labels"]})))
PYEOF
)
assert_eq "$owned" "4301" "the author lane admits the first red head and only that one"
assert_contains "$decision_section" "engine PR #4302  engine: red 4302  [needs human]" \
    "a later red head is a human decision"
assert_contains "$decision_section" \
    "engine PR #4303  engine: red 4303  [approved again with checks still red" \
    "a routed head approved again while red is a human decision"
assert_absent "$held_section" "#4303" "and is not a held row"
assert_contains "$decision_section" "engine PR #4308  engine: red 4308  [approved again" \
    "a routed head whose label came off since is still a human decision"
for number in 4304 4305 4309 4310 4311; do
    assert_contains "$held_section" "engine PR #$number" "unrouted red head $number stays held"
    assert_absent "$decision_section" "#$number" "unrouted red head $number is no decision"
done
first_hold() { grep -A1 "engine PR #$1 " <<< "$held_section" | tail -1; }
assert_contains "$(first_hold 4306)" "hold: waits on parent PR #4305 (feature-4305)" \
    "a red stack child's first hold names its parent PR"
assert_absent "$decision_section" "#4306" "a stack child in the ledger is no decision"
assert_contains "$(first_hold 4307)" "hold: its base feature-gone has no open PR" \
    "a red child of a branch with no open PR says so"
assert_absent "$(first_hold 4305)" "waits on" "a red head on master names no parent"
status=$(GH_STUB_ENGINE_PRS="$TMP/engine-prs-routed.json" GH_STUB_API="$TMP/api-routed" \
    GH_STUB_API_FAIL_PATH="repos_jakildev_IrredenEngine_issues_4303_comments_per_page_100" \
    run_decisions --repo=engine)
held_section=$(awk '/^## Merge queue: held/{on=1; print; next} /^## /{on=0} on' "$TMP/out.txt")
assert_contains "$held_section" "hold: red-head handoffs unreadable" \
    "an unreadable ledger keeps the row held and says so"

# --- re-review of the pushed head: held until it settles ---------------------
#
# A push keeps fleet:approved until the head's re-review run has looked at it.
# Each head carries three green gates and the re-review runs named for it,
# oldest first, as `status[:conclusion]`. PR 5211 adds a stale red gate that
# tier-0 will refresh, which rewrites that PR's gate holds.

python3 - "$TMP/api-default.json" "$TMP/api-split.json" "$TMP/api-rereview.json" \
    "$TMP/engine-prs-rereview.json" << 'PYEOF'
import json
import sys

default_path, split_path, api_out, prs_out = sys.argv[1:]
with open(default_path, encoding="utf-8") as f:
    spec = json.load(f)
with open(split_path, encoding="utf-8") as f:
    split = json.load(f)

cases = {
    5201: ["queued"],
    5202: ["in_progress"],
    5203: ["completed:cancelled"],
    5204: ["completed:failure"],
    5205: ["completed:success"],
    5206: ["completed:skipped"],
    5207: [],
    5208: ["completed:cancelled", "completed:success"],
    5209: ["completed:success", "queued"],
    5210: ["queued", "completed:success"],
}


def rereview(run_id, minute, state):
    status, _, conclusion = state.partition(":")
    return {"id": run_id, "name": "Auto re-review on push to approved PR",
            "path": ".github/workflows/auto-rereview.yml", "status": status,
            "conclusion": conclusion or None, "created_at": f"2026-01-02T00:{minute:02d}:00Z"}


prs = []
for number, states in cases.items():
    sha = f"{number}".ljust(40, "c")
    gates = [{"id": number * 10 + i, "path": f".github/workflows/{name}", "status": "completed",
              "conclusion": "success", "created_at": "2026-01-02T00:00:00Z"}
             for i, name in enumerate(("comment-refs.yml", "instruction-size.yml",
                                       "no-plan-files.yml"))]
    spec["runs"][sha] = gates + [rereview(number * 100 + i, i + 1, state)
                                 for i, state in enumerate(states)]
    prs.append({"number": number, "title": f"engine: re-review case {number}", "url": "u",
                "headRefOid": sha, "labels": [{"name": "fleet:approved"}]})

red = "fffffffff4102000000000000000000000000000"
spec["runs"][red] = split["runs"][red] + [rereview(521100, 1, "completed:cancelled")]
spec["master"] = split["master"]
for sha, runs in spec["runs"].items():
    for run in runs:
        if sha != red and run["path"].endswith("comment-refs.yml"):
            run["created_at"] = "2026-01-04T00:00:00Z"
prs.append({"number": 5211, "title": "engine: stale red and a cancelled re-review", "url": "u",
            "headRefOid": red, "headRefName": "feature-4102", "baseRefName": "master",
            "mergeable": "MERGEABLE", "labels": [{"name": "fleet:approved"}]})

with open(api_out, "w", encoding="utf-8") as f:
    json.dump(spec, f)
with open(prs_out, "w", encoding="utf-8") as f:
    json.dump(prs, f)
PYEOF
python3 "$TMP/write_api.py" "$TMP/api-rereview" "$TMP/api-rereview.json"
cp "$TMP/api-split/repos_jakildev_IrredenEngine_compare_master...feature-4102" "$TMP/api-rereview/"

status=$(GH_STUB_ENGINE_PRS="$TMP/engine-prs-rereview.json" GH_STUB_API="$TMP/api-rereview" \
    run_decisions --repo=engine)
assert_eq "$status" "0" "re-review run exits 0"
ready_section=$(awk '/^## Merge queue: ready/{on=1; print; next} /^## /{on=0} on' "$TMP/out.txt")
held_section=$(awk '/^## Merge queue: held/{on=1; print; next} /^## /{on=0} on' "$TMP/out.txt")
pr_block() {
    awk -v head="engine PR #$1 " '/^  [a-z]+ PR #/{on = index($0, head) > 0} on' "$TMP/out.txt"
}
for number in 5201 5202 5203 5204 5209 5210 5211; do
    assert_absent "$ready_section" "#$number " "PR $number is not listed as ready"
    assert_contains "$held_section" "engine PR #$number " "PR $number is held"
done
for number in 5205 5206 5207 5208; do
    assert_contains "$ready_section" "engine PR #$number " "PR $number is ready"
    assert_absent "$(pr_block "$number")" "hold: re-review" "PR $number carries no re-review hold"
done
assert_contains "$(pr_block 5201)" \
    "hold: re-review pending on head 5201ccccc: its run is queued, so fleet:approved may predate this push" \
    "a queued re-review is named as pending"
assert_contains "$(pr_block 5202)" "hold: re-review pending on head 5202ccccc: its run is in_progress" \
    "a running re-review is named as pending"
assert_contains "$(pr_block 5203)" \
    "hold: re-review still owed on head 5203ccccc: its run ended cancelled — re-run it before merging" \
    "a cancelled re-review holds the head"
assert_contains "$(pr_block 5204)" "hold: re-review still owed on head 5204ccccc: its run ended failure" \
    "a failed re-review holds the head"
assert_contains "$(pr_block 5209)" "hold: re-review pending on head 5209ccccc" \
    "a newer queued run outranks an older success"
assert_contains "$(pr_block 5210)" "hold: re-review pending on head 5210ccccc" \
    "an unfinished run outranks a newer finished one"
assert_contains "$(pr_block 5211)" "hold: stale failed checks:" \
    "the stale red gate is still reported for tier-0"
assert_contains "$(pr_block 5211)" "hold: re-review still owed on head fffffffff" \
    "the re-review hold survives the stale-check rewrite"

# --- CI gate derivation over every `on:` spelling ---------------------------
#
# The head has no usable run, so every derived gate prints a no-completed-run
# hold and the hold set is the derived set. One filtered workflow did run and
# fail on the head, with no run on master: it is held as failed, master none.

python3 - "$TMP/api-spellings.json" << 'PYEOF'
import json
import sys

workflows = {
    "map-filtered.yml": "on:\n  push:\n  pull_request:\n    paths: ['a/**']\n",
    "map-branches.yml": "on:\n  pull_request:\n    branches:\n      - main\n",
    "map-bare.yml": "# a comment\n'on':\n  push:\n    branches: [master]\n  pull_request:\n",
    "scalar.yml": "name: x\non: pull_request\njobs: {}\n",
    "flow-list.yml": "on: [push, pull_request]\n",
    "block-list.yml": "on:\n  - push\n  - pull_request\n",
    "push-only.yml": "on:\n  push:\n    branches: [master]\n",
    "target-only.yml": "on:\n  pull_request_target:\n",
    "types-superset.yml": "on:\n  pull_request:\n"
                          "    types: [opened, reopened, synchronize, edited]\n",
    "types-block.yml": "on:\n  pull_request:\n    types:\n      - reopened\n"
                       "      - synchronize\n      - opened\n",
    "types-narrow.yml": "on:\n  pull_request:\n    types: [synchronize]\n",
    "notes.txt": "on: pull_request\n",
}
runs = {"bbbbbbbbb2000000000000000000000000000000": [
    {"id": 1, "path": ".github/workflows/map-filtered.yml", "status": "completed",
     "conclusion": "failure", "created_at": "2026-01-01T00:00:00Z"},
    {"id": 2, "path": ".github/workflows/scalar.yml", "status": "in_progress",
     "conclusion": None, "created_at": "2026-01-01T00:00:00Z"},
    {"id": 3, "path": ".github/workflows/flow-list.yml", "status": "completed",
     "conclusion": "cancelled", "created_at": "2026-01-01T00:00:00Z"}]}
with open(sys.argv[1], "w", encoding="utf-8") as f:
    json.dump({"workflows": workflows, "runs": runs}, f)
PYEOF
python3 "$TMP/write_api.py" "$TMP/api-spellings" "$TMP/api-spellings.json"

cat > "$TMP/engine-prs-spellings.json" << 'EOF'
[
  {"number": 900, "title": "engine: approved, no run on the head", "url": "u",
   "headRefOid": "bbbbbbbbb2000000000000000000000000000000",
   "labels": [{"name": "fleet:approved"}]}
]
EOF

status=$(GH_STUB_ENGINE_PRS="$TMP/engine-prs-spellings.json" GH_STUB_API="$TMP/api-spellings" \
    run_decisions --repo=engine)
out=$(cat "$TMP/out.txt")
assert_eq "$status" "0" "spellings run exits 0"
derived=$(sed -n 's|.*hold: \.github/workflows/\([^ ]*\) has no completed run.*|\1|p' "$TMP/out.txt" \
    | sort | tr '\n' ' ')
assert_eq "$derived" \
    "block-list.yml flow-list.yml map-bare.yml types-block.yml types-superset.yml " \
    "only pull_request triggers that fire on every head push are gates; a cancelled run is no reading"
assert_contains "$out" \
    "hold: .github/workflows/scalar.yml is running on head bbbbbbbbb (run created 2026-01-01T00:00:00Z) — nothing to trigger" \
    "a running gate reads as waiting"
assert_absent "$out" "scalar.yml has no completed run" \
    "a running gate has no Update-branch line"
assert_contains "$out" "5 decision(s) waiting (0 ready to merge, 1 held)" \
    "a waiting gate leaves the derivation headline unchanged"
assert_contains "$out" \
    "hold: .github/workflows/map-filtered.yml failed on head bbbbbbbbb (master: none)" \
    "a failed filtered workflow is held; no master run reads as none"

# --- own red vs inherited red, by failed-suite identity ----------------------
#
# fleet-tests failed on master (alpha with identity 111, and gamma
# unitemized) and on six heads. Head 700's run annotated alpha@111 and
# beta@222: beta is its own and is held. Head 701 failed exactly as master
# does on alpha: inherited, a note. Head 702 passed fleet-tests before
# master's later run failed: its green predates the break and is held to
# re-run. Head 703 is BEHIND; head 704 is UNSTABLE with every run green, so
# the merge-box reading is the only signal and is held as unaccounted. Head
# 707 fails alpha with a different identity: a second failure in a suite
# master already fails is its own. Head 708 fails gamma unitemized, as master
# does: nothing proves the two failed alike, so it is held.

python3 - "$TMP/api-suites.json" << 'PYEOF'
import json
import sys

unfiltered = "on:\n  push:\n    branches: [master]\n  pull_request:\n  workflow_dispatch:\n"
filtered = "on:\n  pull_request:\n    paths:\n      - 'scripts/**'\n"
OWN, SAME, STALE, BEHIND, UNSTABLE = ("c" * 40, "d" * 40, "e" * 40, "f" * 40, "1" * 40)
OTHER, UNITEMIZED = "4" * 40, "5" * 40


def run(i, name, conclusion, created):
    return {"id": i, "path": f".github/workflows/{name}", "status": "completed",
            "conclusion": conclusion, "created_at": created}


runs = {
    OWN: [run(11, "comment-refs.yml", "success", "2026-02-01T00:00:00Z"),
          run(12, "fleet-tests.yml", "failure", "2026-02-01T00:00:00Z")],
    SAME: [run(21, "comment-refs.yml", "success", "2026-02-01T00:00:00Z"),
           run(22, "fleet-tests.yml", "failure", "2026-02-01T00:00:00Z")],
    STALE: [run(31, "comment-refs.yml", "success", "2026-01-15T00:00:00Z"),
            run(32, "fleet-tests.yml", "success", "2026-01-15T00:00:00Z")],
    BEHIND: [run(41, "comment-refs.yml", "success", "2026-02-02T00:00:00Z"),
             run(42, "fleet-tests.yml", "success", "2026-02-02T00:00:00Z")],
    UNSTABLE: [run(51, "comment-refs.yml", "success", "2026-02-02T00:00:00Z"),
               run(52, "fleet-tests.yml", "success", "2026-02-02T00:00:00Z")],
    OTHER: [run(81, "comment-refs.yml", "success", "2026-02-01T00:00:00Z"),
            run(82, "fleet-tests.yml", "failure", "2026-02-01T00:00:00Z")],
    UNITEMIZED: [run(91, "comment-refs.yml", "success", "2026-02-01T00:00:00Z"),
                 run(92, "fleet-tests.yml", "failure", "2026-02-01T00:00:00Z")],
}
spec = {
    "workflows": {"comment-refs.yml": unfiltered, "fleet-tests.yml": filtered},
    "runs": runs,
    "master": {"comment-refs.yml": "success",
               "fleet-tests.yml": {"conclusion": "failure", "id": 900,
                                   "created_at": "2026-02-01T12:00:00Z"}},
    "jobs": {"12": [1201], "22": [2201], "82": [8201], "92": [9201], "900": [9001]},
    "annotations": {
        "1201": [{"title": "fleet-tests failed suites",
                  "message": "test_alpha.sh@111 test_beta.py@222"}],
        "2201": [{"title": "fleet-tests failed suites", "message": "test_alpha.sh@111"}],
        "8201": [{"title": "fleet-tests failed suites", "message": "test_alpha.sh@333"}],
        "9201": [{"title": "fleet-tests failed suites", "message": "test_gamma.sh@?"}],
        "9001": [{"title": "unrelated", "message": "x"},
                 {"title": "fleet-tests failed suites",
                  "message": "test_alpha.sh@111 test_gamma.sh@?"}],
    },
}
with open(sys.argv[1], "w", encoding="utf-8") as f:
    json.dump(spec, f)
PYEOF
python3 "$TMP/write_api.py" "$TMP/api-suites" "$TMP/api-suites.json"

python3 - "$TMP/engine-prs-suites.json" << 'PYEOF'
import json
import sys

approved = [{"name": "fleet:approved"}]
prs = [
    {"number": 700, "title": "engine: own red suite", "headRefOid": "c" * 40,
     "mergeStateStatus": "UNSTABLE"},
    {"number": 701, "title": "engine: inherited red", "headRefOid": "d" * 40,
     "mergeStateStatus": "UNSTABLE"},
    {"number": 702, "title": "engine: stale green", "headRefOid": "e" * 40,
     "mergeStateStatus": "CLEAN"},
    {"number": 703, "title": "engine: behind master", "headRefOid": "f" * 40,
     "mergeStateStatus": "BEHIND"},
    {"number": 704, "title": "engine: unstable, unaccounted", "headRefOid": "1" * 40,
     "mergeStateStatus": "UNSTABLE"},
    {"number": 707, "title": "engine: new failure in a red suite", "headRefOid": "4" * 40,
     "mergeStateStatus": "UNSTABLE"},
    {"number": 708, "title": "engine: unitemized red", "headRefOid": "5" * 40,
     "mergeStateStatus": "UNSTABLE"},
]
for pr in prs:
    pr.update({"url": "u", "labels": approved})
with open(sys.argv[1], "w", encoding="utf-8") as f:
    json.dump(prs, f)
PYEOF

status=$(GH_STUB_ENGINE_PRS="$TMP/engine-prs-suites.json" GH_STUB_API="$TMP/api-suites" \
    run_decisions --repo=engine)
out=$(cat "$TMP/out.txt")
assert_eq "$status" "0" "suite-set run exits 0"
assert_contains "$out" \
    "hold: .github/workflows/fleet-tests.yml failed on head ccccccccc (master: failure) — 1 suite(s) not failing this way on master: test_beta.py" \
    "a suite failing on the head but not on master is the PR's own red and is held by name"
assert_contains "$out" \
    "note: .github/workflows/fleet-tests.yml failed on head ddddddddd with the same failures as master — inherited, not this PR's to fix" \
    "a head failing exactly as master does is a note"
assert_absent "$out" "hold: .github/workflows/fleet-tests.yml failed on head ddddddddd" \
    "an inherited red is never a hold"
assert_contains "$out" \
    "hold: .github/workflows/fleet-tests.yml failed on head 444444444 (master: failure) — 1 suite(s) not failing this way on master: test_alpha.sh" \
    "a different failure in a suite master already fails is the PR's own red"
assert_absent "$out" "note: .github/workflows/fleet-tests.yml failed on head 444444444" \
    "a same-suite, different-failure red is never read as inherited"
assert_contains "$out" \
    "hold: .github/workflows/fleet-tests.yml failed on head 555555555 (master: failure) — 1 suite(s) not failing this way on master: test_gamma.sh" \
    "an unitemized failure never matches master's, even when master's is unitemized too"
assert_contains "$out" \
    "hold: .github/workflows/fleet-tests.yml passed on head eeeeeeeee at 2026-01-15T00:00:00Z, but master's later run (2026-02-01T12:00:00Z) failed — Update branch to re-run before merging" \
    "a green run that predates master's break is held to re-run"
assert_contains "$out" "hold: behind master — Update branch" "BEHIND is an Update-branch hold"
unstable_lines=$(grep -c "mergeStateStatus UNSTABLE" "$TMP/out.txt")
assert_eq "$unstable_lines" "1" \
    "the merge-box UNSTABLE hold prints only where no run or note accounts for it (#704), not on #700/#701"
assert_contains "$out" \
    "hold: GitHub reports a check on the head that has not passed (mergeStateStatus UNSTABLE: failed or still running) that no completed run above accounts for" \
    "UNSTABLE with every run green is held as unread"
stale_lines=$(grep -c "Update branch to re-run" "$TMP/out.txt")
assert_eq "$stale_lines" "1" "only the head whose green predates master's failure is held stale"

# --- restack carry: a patch-equal restacked head reads its old head's runs ----
#
# Every head below has no runs of its own, and GitHub reports UNSTABLE for
# it, unless noted. A trusted restack-carry check (GitHub Actions app,
# success, external id naming a full sha) on head 62.. makes it read 61..'s
# green runs: a note names the source and neither the missing-run nor the
# unexplained-UNSTABLE hold appears. 64.. carries 63..'s failure as a failure.
# 65.. (wrong app), 66.. (malformed external id) and 67.. (failed marker)
# never substitute. 69.. carries from 68.., which lacks instruction-size, so
# that gate stays a missing-run hold. 6a..'s own completed failure wins over
# the carried green. 6b.. follows a two-hop chain through 6c.. to 61...
# 6d.. (BLOCKED), 6e.. (UNKNOWN) and 6f.. (CLEAN) carry from 61..: the merge
# box still holds the first two, the third reads as UNSTABLE does. 71.. walks
# five markers (71 -> 72 -> 73 -> 74 -> 75 -> 61). 76.. is BLOCKED with runs
# of its own and no marker. 77.. and 78.. name each other. 79.., 7a.. and 7b..
# have finished both gates while path-filtered workflows still run: 79.. reads
# engine-tests from 81.., 7a.. reads 82..'s engine-tests failure, and 7b.. also
# runs perf-gate, which 81.. never finished. 7c.. is 79.. without a marker.

python3 - "$TMP/api-carry.json" "$TMP/engine-prs-carry.json" << 'PYEOF'
import json
import sys

unfiltered = "on:\n  push:\n    branches: [master]\n  pull_request:\n  workflow_dispatch:\n"
OLD, NEW, FAIL_OLD, FAIL_NEW = "61" * 20, "62" * 20, "63" * 20, "64" * 20
WRONG_APP, MALFORMED, MARKER_FAILED = "65" * 20, "66" * 20, "67" * 20
PART_OLD, PART_NEW, FRESH, CHAIN, HOP = "68" * 20, "69" * 20, "6a" * 20, "6b" * 20, "6c" * 20
BLOCKED, UNKNOWN, CLEAN = "6d" * 20, "6e" * 20, "6f" * 20
LONG = [f"{n}" * 20 for n in range(71, 76)]
OWN_BLOCKED, LOOP_A, LOOP_B = "76" * 20, "77" * 20, "78" * 20
LATE, LATE_RED, LATE_UNREAD, LATE_BARE = "79" * 20, "7a" * 20, "7b" * 20, "7c" * 20
LATE_OLD, LATE_RED_OLD = "81" * 20, "82" * 20
filtered = "on:\n  pull_request:\n    paths:\n      - 'engine/**'\n"


def run(i, name, conclusion):
    return {"id": i, "path": f".github/workflows/{name}", "status": "completed",
            "conclusion": conclusion, "created_at": "2026-03-01T00:00:00Z"}


def running(i, name):
    return {**run(i, name, None), "status": "in_progress"}


def own_gates(i):
    return [run(i, "comment-refs.yml", "success"), run(i + 1, "instruction-size.yml", "success")]


def marker(source, app=15368, conclusion="success", run_id=7000):
    return [{"id": run_id, "name": "restack-carry", "app": {"id": app}, "status": "completed",
             "conclusion": conclusion, "external_id": f"restack-carry:{source}"}]


spec = {
    "workflows": {"comment-refs.yml": unfiltered, "instruction-size.yml": unfiltered,
                  "engine-tests.yml": filtered, "perf-gate.yml": filtered},
    "master": {"comment-refs.yml": "success", "instruction-size.yml": "success",
               "engine-tests.yml": "success"},
    "runs": {
        OLD: [run(61, "comment-refs.yml", "success"), run(62, "instruction-size.yml", "success")],
        FAIL_OLD: [run(63, "comment-refs.yml", "failure"),
                   run(64, "instruction-size.yml", "success")],
        PART_OLD: [run(68, "comment-refs.yml", "success")],
        FRESH: [run(69, "instruction-size.yml", "failure")],
        OWN_BLOCKED: [run(76, "comment-refs.yml", "success"),
                      run(77, "instruction-size.yml", "success")],
        LATE_OLD: own_gates(810) + [run(812, "engine-tests.yml", "success"),
                                    running(813, "perf-gate.yml")],
        LATE_RED_OLD: own_gates(820) + [run(822, "engine-tests.yml", "failure")],
        LATE: own_gates(790) + [running(792, "engine-tests.yml")],
        LATE_RED: own_gates(794) + [running(796, "engine-tests.yml")],
        LATE_UNREAD: own_gates(800) + [running(802, "engine-tests.yml"),
                                       running(803, "perf-gate.yml")],
        LATE_BARE: own_gates(805) + [running(807, "engine-tests.yml")],
    },
    "carry_checks": {
        NEW: [{"id": 6999, "name": "restack-carry", "app": {"id": 15368}, "status": "completed",
               "conclusion": "success", "external_id": "restack-carry:" + "0" * 40}]
             + marker(OLD),
        FAIL_NEW: marker(FAIL_OLD),
        WRONG_APP: marker(OLD, app=99),
        MALFORMED: [{**marker(OLD)[0], "external_id": "restack-carry:not-a-sha"}],
        MARKER_FAILED: marker(OLD, conclusion="failure"),
        PART_NEW: marker(PART_OLD),
        FRESH: marker(OLD),
        CHAIN: marker(HOP),
        HOP: marker(OLD),
        BLOCKED: marker(OLD),
        UNKNOWN: marker(OLD),
        CLEAN: marker(OLD),
        **{head: marker(source) for head, source in zip(LONG, [*LONG[1:], OLD])},
        LOOP_A: marker(LOOP_B),
        LOOP_B: marker(LOOP_A),
        LATE: marker(LATE_OLD),
        LATE_RED: marker(LATE_RED_OLD),
        LATE_UNREAD: marker(LATE_OLD),
    },
}
titles = {NEW: "carried green", FAIL_NEW: "carried red", WRONG_APP: "wrong-app marker",
          MALFORMED: "malformed marker", MARKER_FAILED: "failed marker",
          PART_NEW: "partial carry", FRESH: "fresh run wins", CHAIN: "two-hop carry",
          BLOCKED: "blocked carry", UNKNOWN: "unknown carry", CLEAN: "clean carry",
          LONG[0]: "five-hop carry", OWN_BLOCKED: "blocked own runs", LOOP_A: "marker cycle",
          LATE: "late filtered run", LATE_RED: "late filtered red",
          LATE_UNREAD: "late filtered unread", LATE_BARE: "late filtered no marker"}
states = {BLOCKED: "BLOCKED", UNKNOWN: "UNKNOWN", CLEAN: "CLEAN", OWN_BLOCKED: "BLOCKED",
          LOOP_A: "CLEAN"}
prs = [{"number": 750 + i, "title": f"engine: {title}", "url": "u", "headRefOid": sha,
        "mergeStateStatus": states.get(sha, "UNSTABLE"), "labels": [{"name": "fleet:approved"}]}
       for i, (sha, title) in enumerate(titles.items())]
with open(sys.argv[1], "w", encoding="utf-8") as f:
    json.dump(spec, f)
with open(sys.argv[2], "w", encoding="utf-8") as f:
    json.dump(prs, f)
PYEOF
python3 "$TMP/write_api.py" "$TMP/api-carry" "$TMP/api-carry.json"

status=$(GH_STUB_ENGINE_PRS="$TMP/engine-prs-carry.json" GH_STUB_API="$TMP/api-carry" \
    run_decisions --repo=engine)
out=$(cat "$TMP/out.txt")
assert_eq "$status" "0" "restack-carry run exits 0"
assert_contains "$out" \
    "note: 2 workflow reading(s) carried from 616161616: a restack-carry check on head 626262626 proves its patch equals that head's" \
    "a trusted marker reads the old head's runs and names the head they came from"
assert_absent "$out" "has no completed run on head 626262626" \
    "a carried head is not held for its missing runs"
assert_contains "$out" \
    "hold: .github/workflows/comment-refs.yml failed on head 646464646 (carried from 636363636) (master: success)" \
    "an old-head failure is carried as a failure, naming its source"
for head in 656565656 666666666 676767676; do
    assert_contains "$out" \
        "hold: .github/workflows/comment-refs.yml has no completed run on head $head — Update branch to trigger it" \
        "untrusted carry evidence on $head never substitutes for a run"
done
assert_absent "$out" "carried from 616161616: a restack-carry check on head 65" \
    "a wrong-app marker is not followed"
assert_contains "$out" \
    "note: 1 workflow reading(s) carried from 686868686: a restack-carry check on head 696969696" \
    "a partial source carries only what it has"
assert_contains "$out" \
    "hold: .github/workflows/instruction-size.yml has no completed run on head 696969696 — Update branch to trigger it" \
    "a gate the source lacks stays a missing-run hold"
assert_contains "$out" \
    "hold: .github/workflows/instruction-size.yml failed on head 6a6a6a6a6 (master: success)" \
    "the head's own completed run supersedes the carried reading"
assert_contains "$out" \
    "note: 1 workflow reading(s) carried from 616161616: a restack-carry check on head 6a6a6a6a6" \
    "only the missing gate is carried beside a fresh run"
assert_contains "$out" \
    "note: 2 workflow reading(s) carried from 616161616: a restack-carry check on head 6b6b6b6b6" \
    "a two-hop chain of trusted markers reaches the head that ran"
assert_contains "$out" \
    "hold: GitHub's merge box is BLOCKED on restacked head 6d6d6d6d6 (readings carried from 616161616): the head's own required runs have not all finished — nothing to trigger, the next read settles it" \
    "BLOCKED on a carried head is a hold naming the head and its source"
assert_contains "$out" \
    "hold: GitHub's merge box is UNKNOWN on restacked head 6e6e6e6e6 (readings carried from 616161616): GitHub has not computed the merge state yet — nothing to trigger, the next read settles it" \
    "UNKNOWN on a carried head is a hold naming the head and its source"
for head in 6d6d6d6d6 6e6e6e6e6 6f6f6f6f6; do
    assert_contains "$out" \
        "note: 2 workflow reading(s) carried from 616161616: a restack-carry check on head $head" \
        "$head reads its carried gates whatever the merge-box state"
    assert_absent "$out" "has no completed run on head $head" \
        "a carried gate on $head gets no Update-branch advice"
done
assert_absent "$out" "merge box is CLEAN" "CLEAN on a carried head adds no hold"
assert_contains "$out" \
    "note: 2 workflow reading(s) carried from 616161616: a restack-carry check on head 717171717" \
    "a chain of five trusted markers reaches the head that ran"
assert_absent "$out" "on restacked head 767676767" \
    "BLOCKED adds no hold on a head that carries nothing"
assert_contains "$out" \
    "hold: .github/workflows/comment-refs.yml has no completed run on head 777777777 — Update branch to trigger it" \
    "a cycle of markers carries nothing"
unstable_lines=$(grep -c "mergeStateStatus UNSTABLE" "$TMP/out.txt")
assert_eq "$unstable_lines" "4" \
    "a carry note accounts for UNSTABLE; only the four heads without a trusted marker keep the unread hold"
assert_contains "$out" \
    "note: 1 workflow reading(s) carried from 818181818: a restack-carry check on head 797979797" \
    "with every gate finished, a filtered workflow still running is read from the old head"
assert_absent "$out" "still running on head 797979797" \
    "a running workflow the old head finished is not held"
assert_contains "$out" \
    "hold: .github/workflows/engine-tests.yml failed on head 7a7a7a7a7 (carried from 828282828) (master: success)" \
    "a filtered workflow's old-head failure is carried as a failure"
assert_contains "$out" \
    "hold: .github/workflows/perf-gate.yml is still running on head 7b7b7b7b7 and no carried head finished it — nothing to trigger" \
    "a running workflow no carried head finished keeps a hold beside the carry note"
assert_absent "$out" "a restack-carry check on head 7c7c7c7c7" \
    "a running workflow without a marker is not carried"

# --- master's reading steps over skipped-job greens -------------------------
#
# A master `success` whose path filter skipped a job carries no reading, so
# the hold line names the run behind it. fleet-tests.yml's newest
# master run is such a green in front of a failure: head 760 fails with no
# suite annotation and reads `(master: failure)`; head 761 fails exactly as
# that failure did and is the inherited note. other.yml's skipped-job green
# sits in front of a green that ran its jobs, so head 762's failure reads
# `(master: success)`. A failed jobs read on other.yml's second run is a
# miss mid-walk: never stepped over, so every head reads unreadable.

python3 - "$TMP/api-skipped.json" "$TMP/engine-prs-skipped.json" << 'PYEOF'
import json
import sys

unfiltered = "on:\n  push:\n    branches: [master]\n  pull_request:\n  workflow_dispatch:\n"
SKIPPED = [{"id": 1, "conclusion": "success"}, {"id": 2, "conclusion": "skipped"}]


def run(i, name, conclusion):
    return {"id": i, "path": f".github/workflows/{name}", "status": "completed",
            "conclusion": conclusion, "created_at": "2026-03-01T00:00:00Z"}


spec = {
    "workflows": {"fleet-tests.yml": unfiltered, "other.yml": unfiltered},
    "runs": {
        "6" * 40: [run(76, "fleet-tests.yml", "failure"), run(66, "other.yml", "success")],
        "7" * 40: [run(77, "fleet-tests.yml", "failure"), run(67, "other.yml", "success")],
        "8" * 40: [run(78, "fleet-tests.yml", "success"), run(68, "other.yml", "failure")],
    },
    "master": {"fleet-tests.yml": [{"conclusion": "success", "id": 960},
                                   {"conclusion": "failure", "id": 961}],
               "other.yml": [{"conclusion": "success", "id": 970},
                             {"conclusion": "success", "id": 971}]},
    "jobs": {"960": SKIPPED, "970": SKIPPED, "77": [7701], "961": [9611]},
    "annotations": {str(job): [{"title": "fleet-tests failed suites",
                                "message": "test_validation_index.py@abc"}]
                    for job in (7701, 9611)},
}
with open(sys.argv[1], "w", encoding="utf-8") as f:
    json.dump(spec, f)
prs = [{"number": n, "title": f"engine: head {n}", "url": "u", "headRefOid": sha,
        "labels": [{"name": "fleet:approved"}]}
       for n, sha in ((760, "6" * 40), (761, "7" * 40), (762, "8" * 40))]
with open(sys.argv[2], "w", encoding="utf-8") as f:
    json.dump(prs, f)
PYEOF
python3 "$TMP/write_api.py" "$TMP/api-skipped" "$TMP/api-skipped.json"

status=$(GH_STUB_ENGINE_PRS="$TMP/engine-prs-skipped.json" GH_STUB_API="$TMP/api-skipped" \
    run_decisions --repo=engine)
out=$(cat "$TMP/out.txt")
assert_eq "$status" "0" "skipped-job master run exits 0"
assert_contains "$out" \
    "hold: .github/workflows/fleet-tests.yml failed on head 666666666 (master: failure)" \
    "a failure behind a skipped-job green on master names master's failure"
assert_contains "$out" \
    "note: .github/workflows/fleet-tests.yml failed on head 777777777 with the same failures as master — inherited, not this PR's to fix" \
    "a head failing as the run behind the skipped-job green did is inherited"
assert_absent "$out" "hold: .github/workflows/fleet-tests.yml failed on head 777777777" \
    "an inherited red behind a skipped-job green is never a hold"
assert_contains "$out" \
    "hold: .github/workflows/other.yml failed on head 888888888 (master: success)" \
    "a green that ran its jobs behind a skipped-job green reads success"
assert_absent "$out" "unreadable" "every walk resolved"

status=$(GH_STUB_ENGINE_PRS="$TMP/engine-prs-skipped.json" GH_STUB_API="$TMP/api-skipped" \
    GH_STUB_API_FAIL_PATH="repos_jakildev_IrredenEngine_actions_runs_971_jobs_per_page_100" \
    run_decisions --repo=engine)
out=$(cat "$TMP/out.txt")
assert_eq "$status" "0" "a jobs miss mid-walk is not fatal"
assert_contains "$out" \
    "hold: gate coverage unreadable (gh api repos/jakildev/IrredenEngine/actions/runs/971/jobs: gh: Bad Gateway (HTTP 502))" \
    "a jobs miss mid-walk is an unreadable hold, never a stepped-over run"
assert_absent "$out" "(master: none)" "the unreadable run is not read as no run"
unreadable_lines=$(grep -c "gate coverage unreadable" "$TMP/out.txt")
assert_eq "$unreadable_lines" "3" "every head walks other.yml, so every head is unreadable"

# --- every list read pages ---------------------------------------------------
#
# Head 705's runs, its failed run's jobs, and that job's annotations each put
# the item that matters on page 2: 100 cancelled runs precede its two real
# runs, 100 jobs precede the annotated one, and 100 unrelated annotations
# precede the suite annotation. Read to the end, its red is master's — a
# note. Head 706's failed run has 300 jobs, a list still full at the page
# cap: its tail was never read, so the reading is unreadable, not complete.

python3 - "$TMP/api-paged.json" << 'PYEOF'
import json
import sys

unfiltered = "on:\n  push:\n    branches: [master]\n  pull_request:\n  workflow_dispatch:\n"
filtered = "on:\n  pull_request:\n    paths:\n      - 'scripts/**'\n"
PAGED, CAPPED = "2" * 40, "3" * 40


def run(i, name, conclusion, created="2026-02-01T00:00:00Z"):
    return {"id": i, "path": f".github/workflows/{name}", "status": "completed",
            "conclusion": conclusion, "created_at": created}


suite = {"title": "fleet-tests failed suites", "message": "test_alpha.sh@111"}
spec = {
    "workflows": {"comment-refs.yml": unfiltered, "fleet-tests.yml": filtered},
    "runs": {
        PAGED: [run(1000 + i, "comment-refs.yml", "cancelled") for i in range(100)]
        + [run(61, "comment-refs.yml", "success"), run(62, "fleet-tests.yml", "failure")],
        CAPPED: [run(71, "comment-refs.yml", "success"), run(72, "fleet-tests.yml", "failure")],
    },
    "master": {"comment-refs.yml": "success",
               "fleet-tests.yml": {"conclusion": "failure", "id": 900,
                                   "created_at": "2026-02-01T12:00:00Z"}},
    "jobs": {"62": list(range(6200, 6301)), "72": list(range(7000, 7300)), "900": [9001]},
    "annotations": {
        "6300": [{"title": "unrelated", "message": str(i)} for i in range(100)] + [suite],
        "9001": [suite],
    },
}
with open(sys.argv[1], "w", encoding="utf-8") as f:
    json.dump(spec, f)
PYEOF
python3 "$TMP/write_api.py" "$TMP/api-paged" "$TMP/api-paged.json"

python3 - "$TMP/engine-prs-paged.json" << 'PYEOF'
import json
import sys

prs = [
    {"number": 705, "title": "engine: red read past page 1", "headRefOid": "2" * 40},
    {"number": 706, "title": "engine: jobs past the page cap", "headRefOid": "3" * 40},
]
for pr in prs:
    pr.update({"url": "u", "labels": [{"name": "fleet:approved"}],
               "mergeStateStatus": "UNSTABLE"})
with open(sys.argv[1], "w", encoding="utf-8") as f:
    json.dump(prs, f)
PYEOF

status=$(GH_STUB_ENGINE_PRS="$TMP/engine-prs-paged.json" GH_STUB_API="$TMP/api-paged" \
    run_decisions --repo=engine)
out=$(cat "$TMP/out.txt")
assert_eq "$status" "0" "paged run exits 0"
assert_contains "$out" \
    "note: .github/workflows/fleet-tests.yml failed on head 222222222 with the same failures as master — inherited, not this PR's to fix" \
    "a suite annotation on page 2 of a page-2 job of a page-2 run is read"
assert_absent "$out" "has no completed run on head 222222222" \
    "a head run past the first page of the runs list is read"
assert_absent "$out" "hold: .github/workflows/fleet-tests.yml failed on head 222222222" \
    "an inherited red read past page 1 is never a hold"
assert_contains "$out" \
    "hold: gate coverage unreadable (gh api repos/jakildev/IrredenEngine/actions/runs/72/jobs: more than 300 items)" \
    "a list still full at the page cap is unreadable, never read as complete"

# --- jobs GitHub never started ------------------------------------------------
#
# Every Actions job on the repo completes `failure` with no steps and one
# failure-level annotation (an account billing refusal), beside a notice-level
# one. Head 713 carries no run at all and is read first, so the repo-level
# condition must come from the PRs read after it. The control repeats the
# shape with a real step: an ordinary failed job renders exactly as before.

python3 - "$TMP" << 'PYEOF'
import json
import sys

tmp = sys.argv[1]
BILLING = ("The job was not started because recent account payments have failed or your "
           "spending limit needs to be increased. Please check the 'Billing & plans' "
           "section in your settings")
annotations = [{"annotation_level": "notice", "title": "", "message": "ubuntu-latest migration"},
               {"annotation_level": "failure", "title": "", "message": BILLING}]
unfiltered = "on:\n  push:\n    branches: [master]\n  pull_request:\n  workflow_dispatch:\n"
gates = ["comment-refs.yml", "instruction-size.yml", "no-plan-files.yml"]
EMPTY, ONE, TWO = "7" * 40, "8" * 40, "9" * 40


def run(i, name, created):
    return {"id": i, "path": f".github/workflows/{name}", "status": "completed",
            "conclusion": "failure", "created_at": created}


def build(steps):
    job = {"conclusion": "failure", "steps": steps}
    return {
        "workflows": {name: unfiltered for name in gates},
        "runs": {
            EMPTY: [],
            ONE: [run(101, "comment-refs.yml", "2026-10-24T06:00:00Z"),
                  run(102, "no-plan-files.yml", "2026-10-24T06:00:00Z")],
            TWO: [run(111, "comment-refs.yml", "2026-10-24T06:05:00Z"),
                  run(112, "instruction-size.yml", "2026-10-24T06:05:00Z"),
                  run(113, "no-plan-files.yml", "2026-10-24T06:05:00Z")],
        },
        "master": {"comment-refs.yml": {"conclusion": "failure", "id": 900,
                                        "created_at": "2026-10-24T05:01:00Z"}},
        "jobs": {"101": [{**job, "id": 1011}], "102": [{**job, "id": 1021}],
                 "111": [{**job, "id": 1111}], "112": [{**job, "id": 1121}],
                 "113": [{**job, "id": 1131}], "900": [{**job, "id": 9001}]},
        "annotations": {str(i): annotations
                        for i in (1011, 1021, 1111, 1121, 1131, 9001)},
    }


for name, steps in (("never", []), ("control", [{"name": "build", "conclusion": "failure"}])):
    with open(f"{tmp}/api-{name}.json", "w", encoding="utf-8") as f:
        json.dump(build(steps), f)

prs = [{"number": 713, "title": "engine: no run on the head", "headRefOid": EMPTY},
       {"number": 714, "title": "engine: two never-started runs", "headRefOid": ONE},
       {"number": 715, "title": "engine: three never-started runs", "headRefOid": TWO}]
for pr in prs:
    pr.update({"url": "u", "labels": [{"name": "fleet:approved"}],
               "mergeStateStatus": "UNSTABLE"})
with open(f"{tmp}/engine-prs-never.json", "w", encoding="utf-8") as f:
    json.dump(prs, f)
PYEOF
python3 "$TMP/write_api.py" "$TMP/api-never" "$TMP/api-never.json"
python3 "$TMP/write_api.py" "$TMP/api-never-control" "$TMP/api-control.json"

status=$(GH_STUB_ENGINE_PRS="$TMP/engine-prs-never.json" GH_STUB_API="$TMP/api-never" \
    run_decisions --repo=engine)
out=$(cat "$TMP/out.txt")
assert_eq "$status" "0" "never-started run exits 0"
repo_line='actions not starting on engine since 2026-10-24T05:01:00Z: "The job was not started because recent account payments have failed or your spending limit needs to be increased. Please check the "Billing & plans" section in your settings"'
assert_contains "$out" "$repo_line" "one repo-level line names the earliest run's time and the annotation"
repo_lines=$(grep -c "^actions not starting on " "$TMP/out.txt")
assert_eq "$repo_lines" "1" "the repo line prints once however many PRs and runs show it"
line_at=$(grep -n "^actions not starting on " "$TMP/out.txt" | cut -d: -f1)
queue_at=$(grep -n "^## Merge queue" "$TMP/out.txt" | cut -d: -f1)
[[ -n "$line_at" && -n "$queue_at" && "$line_at" -lt "$queue_at" ]] \
    && ok "the repo line sits above the merge queue" \
    || bad "the repo line sits above the merge queue (line $line_at, queue $queue_at)"
assert_absent "$out" "failed on head" "a never-started run is no per-PR failure hold"
assert_absent "$out" "Update branch to trigger it" \
    "a missing run is not told to re-trigger CI that cannot start"
assert_absent "$out" "master's later run" "a never-started master run is no later-failure hold"
assert_absent "$out" "mergeStateStatus UNSTABLE" \
    "a never-started head run accounts for UNSTABLE; no replacement hold appears"
never_total=$(sed -n 's/^fleet-decisions: \([0-9]*\) decision.*/\1/p' "$TMP/out.txt")

status=$(GH_STUB_ENGINE_PRS="$TMP/engine-prs-never.json" GH_STUB_API="$TMP/api-never-control" \
    run_decisions --repo=engine)
out=$(cat "$TMP/out.txt")
assert_eq "$status" "0" "control run exits 0"
control_total=$(sed -n 's/^fleet-decisions: \([0-9]*\) decision.*/\1/p' "$TMP/out.txt")
assert_eq "$never_total" "$control_total" \
    "the repo line is not a counted decision: the total matches the control's"
assert_absent "$out" "actions not starting" "a failed job that ran steps prints no repo line"
assert_contains "$out" \
    "hold: .github/workflows/comment-refs.yml failed on head 888888888 (master: failure)" \
    "a failed job that ran steps is still a per-PR failure hold"
assert_contains "$out" \
    "hold: .github/workflows/instruction-size.yml has no completed run on head 888888888 — Update branch to trigger it" \
    "a missing run is still held when no job was refused"

# The only refused run belongs to an unapproved PR, and master's gates all
# ran: the approved PR's missing gate must still read the repo condition.
# The control gives the unapproved PR's job a step, so the hold returns.

python3 - "$TMP" << 'PYEOF'
import json
import sys

tmp = sys.argv[1]
BILLING = "The job was not started because recent account payments have failed"
unfiltered = "on:\n  push:\n    branches: [master]\n  pull_request:\n  workflow_dispatch:\n"
gates = ["comment-refs.yml", "no-plan-files.yml"]
APPROVED, UNAPPROVED = "a" * 40, "b" * 40


def build(steps):
    return {
        "workflows": {name: unfiltered for name in gates},
        "runs": {
            APPROVED: [{"id": 201, "path": ".github/workflows/comment-refs.yml",
                        "status": "completed", "conclusion": "success",
                        "created_at": "2026-10-24T07:00:00Z"}],
            UNAPPROVED: [{"id": 211, "path": ".github/workflows/no-plan-files.yml",
                          "status": "completed", "conclusion": "failure",
                          "created_at": "2026-10-24T07:05:00Z"}],
        },
        "master": {name: {"conclusion": "success", "id": 950 + i,
                          "created_at": "2026-10-24T06:30:00Z"}
                   for i, name in enumerate(gates)},
        "jobs": {"211": [{"id": 2111, "conclusion": "failure", "steps": steps}]},
        "annotations": {"2111": [{"annotation_level": "failure", "title": "",
                                  "message": BILLING}]},
    }


for name, steps in (("unapproved", []),
                    ("unapproved-control", [{"name": "build", "conclusion": "failure"}])):
    with open(f"{tmp}/api-{name}.json", "w", encoding="utf-8") as f:
        json.dump(build(steps), f)

prs = [{"number": 716, "title": "engine: approved, missing a gate", "headRefOid": APPROVED,
        "labels": [{"name": "fleet:approved"}]},
       {"number": 717, "title": "engine: unapproved, refused run", "headRefOid": UNAPPROVED,
        "labels": []}]
for pr in prs:
    pr.update({"url": "u", "mergeStateStatus": "BLOCKED"})
with open(f"{tmp}/engine-prs-unapproved.json", "w", encoding="utf-8") as f:
    json.dump(prs, f)
PYEOF
python3 "$TMP/write_api.py" "$TMP/api-unapproved" "$TMP/api-unapproved.json"
python3 "$TMP/write_api.py" "$TMP/api-unapproved-control" "$TMP/api-unapproved-control.json"

status=$(GH_STUB_ENGINE_PRS="$TMP/engine-prs-unapproved.json" GH_STUB_API="$TMP/api-unapproved" \
    run_decisions --repo=engine)
out=$(cat "$TMP/out.txt")
assert_eq "$status" "0" "unapproved never-started run exits 0"
assert_contains "$out" \
    "actions not starting on engine since 2026-10-24T07:05:00Z: \"The job was not started because recent account payments have failed\"" \
    "an unapproved PR's never-started run prints the repo line"
assert_absent "$out" "Update branch to trigger it" \
    "an approved PR's missing gate reads the repo condition an unapproved PR showed"
assert_absent "$out" "#717" "an unapproved PR still has no merge-queue row"
assert_contains "$out" "#716" "the approved PR keeps its merge-queue row"

status=$(GH_STUB_ENGINE_PRS="$TMP/engine-prs-unapproved.json" GH_STUB_API="$TMP/api-unapproved-control" \
    run_decisions --repo=engine)
out=$(cat "$TMP/out.txt")
assert_eq "$status" "0" "unapproved control run exits 0"
assert_absent "$out" "actions not starting" "an unapproved PR's failed job that ran steps prints no repo line"
assert_contains "$out" \
    "hold: .github/workflows/no-plan-files.yml has no completed run on head aaaaaaaaa — Update branch to trigger it" \
    "the approved PR's missing gate is held when no job was refused"

# --- --repo equals-form + dual-spelling validation --------------------------

status=$(run_decisions --repo=engine)
out=$(cat "$TMP/out.txt")
err=$(cat "$TMP/err.txt")
assert_eq "$status" "0" "--repo=engine equals-form accepted"
assert_contains "$out" "[engine]" "equals-form scopes to engine only"
assert_absent "$err" "skipping" "engine-only run never touches the game repo"

status=$(run_decisions --repo engine)
assert_eq "$status" "0" "--repo engine space-form accepted"

status=$(run_decisions --repo=)
assert_eq "$status" "1" "empty --repo= rejected (dual-spelling rule)"

status=$(run_decisions --bogus)
assert_eq "$status" "1" "unknown flag rejected with usage"

# --- both repos reachable: manifest artifact index isn't cross-contaminated -
#
# The manifest carries only a repo slug and an artifact index (never a host
# path); each repo's `<idx>-prs.json`/`<idx>-issues.json` is derived in
# Python from that index. Two simultaneously-reachable repos is the only way
# to prove index 0 and index 1 each resolve to their own artifacts rather
# than the last repo queried overwriting the read.

cat > "$TMP/game-prs.json" << 'EOF'
[
  {"number": 301, "title": "game: gated edit", "url": "u",
   "labels": [{"name": "fleet:gated"}]}
]
EOF

cat > "$TMP/game-issues.json" << 'EOF'
[
  {"number": 401, "title": "game: parked for a human decision", "url": "u",
   "labels": [{"name": "fleet:needs-human"}]}
]
EOF

status=$(GH_STUB_GAME_PRS="$TMP/game-prs.json" GH_STUB_GAME_ISSUES="$TMP/game-issues.json" \
    run_decisions)
out=$(cat "$TMP/out.txt")
err=$(cat "$TMP/err.txt")
assert_eq "$status" "0" "both-repos-reachable run exits 0"
assert_absent "$err" "skipping" "neither repo is reported unreachable"
assert_contains "$out" "[engine+game]" "scope lists both repos"
assert_contains "$out" "engine PR #101" "engine's own PR survives alongside game's"
assert_contains "$out" "game PR #301  game: gated edit" "game's PR is read from its own artifact, not engine's"
assert_contains "$out" "game issue #401" "game's issue is read from its own artifact, not engine's"

# --- agent-approved stamps: seen once --------------------------------------
# A graduated triage stamp (triage-protocol.md § Graduation) lands in the
# digest once. The seen marker is a per-repo byte offset into the
# append-only log, so stamp order and equal timestamps cannot skip or repeat
# one, and a scoped digest never consumes the other repo's stamps.

mkdir -p "$TMP/fleet-home/triage"
cat > "$TMP/fleet-home/triage/log.jsonl" << 'EOF'
{"repo":"jakildev/IrredenEngine","issue":203,"labels":["fleet:agent-approved","fleet:sonnet"],"ts":"2026-10-17T00:00:00Z","mode":"stamp","class":"default","verdict":"recommend-approve"}
{"repo":"jakildev/IrredenEngine","issue":999,"labels":["fleet:agent-approved","fleet:opus"],"ts":"2026-10-17T00:01:00Z","mode":"apply","class":"docs-capture","verdict":"recommend-approve"}
{"repo":"jakildev/IrredenEngine","issue":204,"labels":["human:approved","fleet:sonnet"],"ts":"2026-10-17T00:02:00Z","mode":"apply"}
{"repo":"jakildev/IrredenEngine","issue":205,"labels":["fleet:agent-approved","fleet:sonnet"]}
{"repo":"jakildev/irreden","issue":7,"labels":["fleet:agent-approved","fleet:sonnet"],"ts":"2026-10-17T00:03:00Z","mode":"stamp","class":"rebless"}
EOF
rm -f "$TMP/fleet-home/triage/.decisions-seen"
status=$(run_decisions --repo=engine)
out=$(cat "$TMP/out.txt")
assert_eq "$status" "0" "digest with agent-approved stamps exits 0"
assert_contains "$out" "## Agent-approved since last digest (2)" "every unseen graduated stamp in scope renders"
assert_contains "$out" "engine issue #203  idea: untriaged thing  [recommend-approve · default via stamp, 2026-10-17T00:00:00Z]" \
    "a default stamp names its issue, verdict, class, mode and time"
assert_contains "$out" "engine issue #999  (not open)" "a stamp on an issue no longer open still renders"
section=$(printf '%s\n' "$out" | awk '/^## Agent-approved since last digest/{p=1; next} /^## /{p=0} p')
assert_absent  "$section" "#204" "a human:approved apply line is not an agent-approved stamp"
assert_absent  "$section" "#205" "a line without a timestamp never renders"
assert_absent  "$section" "#7 " "a game stamp stays out of an engine-only digest"
LOG="$TMP/fleet-home/triage/log.jsonl"
SEEN="$TMP/fleet-home/triage/.decisions-seen"
seen_offset() {
    python3 -c 'import json, sys; print(json.load(open(sys.argv[1])).get(sys.argv[2], "none"))' "$SEEN" "$1"
}
log_size() { wc -c < "$LOG" | tr -d ' '; }
stamp_section() {
    printf '%s\n' "$1" | awk '/^## Agent-approved since last digest/{p=1; next} /^## /{p=0} p'
}
assert_eq "$(seen_offset engine)" "$(log_size)" "the engine cursor advances to the end of the log"
assert_eq "$(seen_offset game)" "none" "an engine-only digest leaves the game cursor unset"

status=$(run_decisions --repo=engine)
out=$(cat "$TMP/out.txt")
assert_eq "$status" "0" "second digest exits 0"
assert_absent "$out" "Agent-approved since last digest" "a stamp already seen never renders again"

# Out of order: the newer stamp is logged first. Both render, in log order.
cat >> "$LOG" << 'EOF'
{"repo":"jakildev/IrredenEngine","issue":206,"labels":["fleet:agent-approved","fleet:sonnet"],"ts":"2026-10-17T00:05:00Z","mode":"stamp","class":"rebless"}
{"repo":"jakildev/IrredenEngine","issue":207,"labels":["fleet:agent-approved","fleet:sonnet"],"ts":"2026-10-17T00:04:00Z","mode":"stamp","class":"rebless"}
EOF
run_decisions --repo=engine > /dev/null
section=$(stamp_section "$(cat "$TMP/out.txt")")
assert_contains "$(cat "$TMP/out.txt")" "## Agent-approved since last digest (2)" "out-of-order stamps both render"
assert_eq "$(printf '%s\n' "$section" | grep -o '#20[67]' | tr '\n' ' ')" "#206 #207 " \
    "stamps render in log order, not timestamp order"

# Same second as the newest seen stamp, and older than it: neither is skipped,
# and neither earlier stamp repeats.
cat >> "$LOG" << 'EOF'
{"repo":"jakildev/IrredenEngine","issue":208,"labels":["fleet:agent-approved","fleet:sonnet"],"ts":"2026-10-17T00:05:00Z","mode":"stamp","class":"rebless"}
{"repo":"jakildev/IrredenEngine","issue":209,"labels":["fleet:agent-approved","fleet:sonnet"],"ts":"2026-10-17T00:04:30Z","mode":"stamp","class":"rebless"}
EOF
run_decisions --repo=engine > /dev/null
section=$(stamp_section "$(cat "$TMP/out.txt")")
assert_contains "$(cat "$TMP/out.txt")" "## Agent-approved since last digest (2)" \
    "a stamp sharing the seen second and an older-stamped one both render"
assert_contains "$section" "#208" "a stamp in the same second as the newest seen one renders"
assert_contains "$section" "#209" "a stamp older than the newest seen one renders"
assert_absent  "$section" "#206" "an out-of-order stamp already seen does not repeat"
assert_absent  "$section" "#207" "an in-order stamp already seen does not repeat"

# The game stamp the engine-only digests passed over is still unread.
GH_STUB_GAME_PRS="$TMP/game-prs.json" GH_STUB_GAME_ISSUES="$TMP/game-issues.json" \
    run_decisions --repo=game > /dev/null
section=$(stamp_section "$(cat "$TMP/out.txt")")
assert_contains "$(cat "$TMP/out.txt")" "## Agent-approved since last digest (1)" \
    "a game digest renders the stamp the engine digests skipped"
assert_contains "$section" "game issue #7 " "the skipped game stamp renders in its own repo's digest"
assert_absent  "$section" "#208" "a game digest renders no engine stamp"
assert_eq "$(seen_offset game)" "$(log_size)" "the game cursor advances to the end of the log"

# A line still being appended (no newline yet) waits for the next digest.
printf '%s' '{"repo":"jakildev/IrredenEngine","issue":210,"labels":["fleet:agent-approved","fleet:sonnet"],"ts":"2026-10-17T00:06:00Z","mode":"stamp","class":"rebless"}' >> "$LOG"
run_decisions --repo=engine > /dev/null
assert_absent "$(cat "$TMP/out.txt")" "Agent-approved since last digest" "an unterminated line does not render"
printf '\n' >> "$LOG"
run_decisions --repo=engine > /dev/null
assert_contains "$(stamp_section "$(cat "$TMP/out.txt")")" "#210" "the line renders once its newline lands"

# A replaced log (shorter than the cursor) is read from its start.
cat > "$LOG" << 'EOF'
{"repo":"jakildev/IrredenEngine","issue":211,"labels":["fleet:agent-approved","fleet:sonnet"],"ts":"2026-10-17T00:07:00Z","mode":"stamp","class":"rebless"}
EOF
run_decisions --repo=engine > /dev/null
assert_contains "$(cat "$TMP/out.txt")" "## Agent-approved since last digest (1)" "a replaced log renders from its start"
assert_contains "$(stamp_section "$(cat "$TMP/out.txt")")" "#211" "the replaced log's stamp renders"

# --- auto-closed ledger: each reconcile R13 close seen once ------------------
# Same seen-marker mechanism as the stamps, over its own log and marker.

mkdir -p "$TMP/fleet-home/reconcile"
CLOSED="$TMP/fleet-home/reconcile/closed-delivered.jsonl"
CLOSED_SEEN="$TMP/fleet-home/reconcile/.decisions-seen"
closed_section() {
    printf '%s\n' "$1" | awk '/^## Auto-closed as delivered since last digest/{p=1; next} /^## /{p=0} p'
}
closed_offset() {
    python3 -c 'import json, sys; print(json.load(open(sys.argv[1])).get(sys.argv[2], "none"))' "$CLOSED_SEEN" "$1"
}
cat > "$CLOSED" << 'EOF'
{"ts":"2026-11-22T12:00:00Z","repo":"jakildev/IrredenEngine","issue":7204,"title":"task: delivered","pr":7900,"merge_sha":"abc","reason":"shipped whole by the PR","residuals":["#7300"],"commented":true,"host":"mac"}
{"ts":"2026-11-22T12:01:00Z","repo":"jakildev/irreden","issue":88,"title":"game task","pr":89,"merge_sha":"def","reason":"shipped","residuals":[],"commented":false,"host":"mac"}
EOF
status=$(run_decisions --repo=engine)
out=$(cat "$TMP/out.txt")
section=$(closed_section "$out")
assert_eq "$status" "0" "digest with an auto-closed issue exits 0"
assert_contains "$out" "## Auto-closed as delivered since last digest (1)" "an auto-close renders under its own heading"
assert_contains "$section" "engine issue #7204  task: delivered  [delivered by PR #7900, 2026-11-22T12:00:00Z]" \
    "the close names its issue, title, PR and time"
assert_contains "$section" "declined: shipped whole by the PR" "the close carries the decline reason"
assert_contains "$section" "decline also names: #7300" "the close carries the residual"
assert_absent "$section" "closing comment failed" "a posted comment prints no warning"
assert_absent "$section" "#88 " "a game close stays out of an engine-only digest"
assert_eq "$(closed_offset engine)" "$(wc -c < "$CLOSED" | tr -d ' ')" "the engine cursor advances to the end of the ledger"
assert_eq "$(closed_offset game)" "none" "an engine-only digest leaves the game offset unmoved"
assert_eq "$(seen_offset engine)" "$(log_size)" "the stamps cursor is its own, unmoved by the closes"

run_decisions --repo=engine > /dev/null
assert_absent "$(cat "$TMP/out.txt")" "Auto-closed as delivered" "a close already seen never renders again"

GH_STUB_GAME_PRS="$TMP/game-prs.json" GH_STUB_GAME_ISSUES="$TMP/game-issues.json" \
    run_decisions --repo=game > /dev/null
section=$(closed_section "$(cat "$TMP/out.txt")")
assert_contains "$section" "game issue #88 " "the close the engine digests skipped renders in its own repo's digest"
assert_contains "$section" "warn: the closing comment failed to post" "a failed comment is named"
assert_absent "$section" "#7204" "a game digest renders no engine close"

# --- auto-merge ledger: rendered from the digest-tick cursor, never moved here --

AM_LEDGER="$TMP/fleet-home/logs/automerge-audit.log"
AM_CURSOR="$TMP/fleet-home/digest/automerge-cursor"
mkdir -p "$(dirname "$AM_LEDGER")" "$(dirname "$AM_CURSOR")"
am_section() {
    printf '%s\n' "$1" | awk '/^## Auto-merged since last digest/{p=1; next} /^## /{p=0} p'
}
cat > "$AM_LEDGER" << 'EOF'
{"ts":"2026-10-20T12:00:00Z","event":"merge","repo":"jakildev/IrredenEngine","pr":301,"class":"rebless","title":"test(macos): re-bless nine refs","provenance":{"review_author":"jakildev"}}
{"ts":"2026-10-20T12:00:01Z","event":"audit-complete","repo":"jakildev/IrredenEngine","pr":301}
{"ts":"2026-10-20T12:30:00Z","event":"merge","repo":"jakildev/irreden","pr":44,"class":"rebless","title":"game re-bless","provenance":{"review_author":"jakildev"}}
{"ts":"2026-10-20T13:00:00Z","event":"rollback","repo":"jakildev/IrredenEngine","pr":301,"revert_pr":305}
EOF
rm -f "$AM_CURSOR"
run_decisions --repo=engine > /dev/null
out=$(cat "$TMP/out.txt")
assert_contains "$out" "## Auto-merged since last digest (2)" "engine merge and rollback render; the other repo's merge does not"
assert_contains "$(am_section "$out")" "engine PR #301  test(macos): re-bless nine refs  [auto-merged class=rebless, approved by jakildev, 2026-10-20T12:00:00Z]" "merge line names PR, title, class, approver, time"
assert_contains "$(am_section "$out")" "engine PR #301  ROLLED BACK by revert PR #305" "rollback line names the revert PR"
assert_absent "$(am_section "$out")" "#44" "a scoped-out repo's merge does not render"
assert_absent "$(am_section "$out")" "audit-complete" "audit bookkeeping events do not render"
[[ -e "$AM_CURSOR" ]] && bad "fleet-decisions wrote the auto-merge cursor (the digest tick owns it)" || ok "fleet-decisions never writes the auto-merge cursor"

run_decisions --repo=engine > /dev/null
assert_contains "$(cat "$TMP/out.txt")" "## Auto-merged since last digest (2)" "with no cursor movement a hand-run digest renders the same events again"

# The digest tick's cursor past the first two lines hides them.
head -2 "$AM_LEDGER" | wc -c | tr -d ' ' > "$AM_CURSOR"
run_decisions --repo=engine > /dev/null
out=$(cat "$TMP/out.txt")
assert_contains "$out" "## Auto-merged since last digest (1)" "events before the cursor are not rendered again"
assert_contains "$(am_section "$out")" "ROLLED BACK" "the event past the cursor renders"

# The tick's pinned end hides a line appended after the pin.
pinned=$(head -3 "$AM_LEDGER" | wc -c | tr -d ' ')
printf '0\n' > "$AM_CURSOR"
PATH="$TMP/bin:$PATH" FLEET_HOME="$TMP/fleet-home" FLEET_AUTOMERGE_LEDGER_END="$pinned" \
    "$FLEET_DECISIONS" --repo=engine > "$TMP/out.txt" 2> "$TMP/err.txt"
out=$(cat "$TMP/out.txt")
assert_contains "$out" "## Auto-merged since last digest (1)" "only events before the pinned end render"
assert_absent "$(am_section "$out")" "ROLLED BACK" "the event appended after the pin waits"

# An off-boundary cursor (replaced ledger) reads from the start.
printf '7\n' > "$AM_CURSOR"
run_decisions --repo=engine > /dev/null
assert_contains "$(cat "$TMP/out.txt")" "## Auto-merged since last digest (2)" "an off-boundary cursor reads the ledger from its start"

rm -f "$AM_LEDGER" "$AM_CURSOR"
run_decisions --repo=engine > /dev/null
assert_absent "$(cat "$TMP/out.txt")" "Auto-merged since last digest" "no ledger, no section"

# --- auto-merged section: what each merge touched --------------------------------

mkdir -p "$(dirname "$AM_LEDGER")" "$(dirname "$AM_CURSOR")"
cat > "$AM_LEDGER" << 'EOF'
{"ts":"2026-10-21T12:00:00Z","event":"merge","repo":"jakildev/IrredenEngine","pr":311,"class":"all","title":"render: trim a pass","provenance":{"review_author":"jakildev"},"files":4,"areas":["engine/render","test"],"flags":[]}
{"ts":"2026-10-21T12:05:00Z","event":"merge","repo":"jakildev/IrredenEngine","pr":312,"class":"all","title":"fleet: tune a lane","provenance":{"review_author":"jakildev"},"files":3,"areas":["scripts/fleet","docs/agents"],"flags":["fleet-control"]}
{"ts":"2026-10-21T12:10:00Z","event":"merge","repo":"jakildev/IrredenEngine","pr":313,"class":"all","title":"render: note a pattern","provenance":{"review_author":"jakildev"},"files":2,"areas":["engine/render"],"flags":["instructions"]}
{"ts":"2026-10-21T12:11:00Z","event":"merge-pending","repo":"jakildev/IrredenEngine","pr":314,"class":"all","title":"stack bottom"}
EOF
rm -f "$AM_CURSOR"
run_decisions --repo=engine > /dev/null
section=$(am_section "$(cat "$TMP/out.txt")")
assert_contains "$(cat "$TMP/out.txt")" "## Auto-merged since last digest (3)" "a merge still in flight is not a merge yet"
assert_contains "$section" "by area: engine/render 2 · scripts/fleet 1" "merges roll up by their largest area"
assert_contains "$section" "touching fleet-control: #312" "a merge into the fleet's own tooling is called out"
assert_contains "$section" "touching instructions: #313" "a merge into an agent-instruction file is called out"
assert_contains "$section" "touched: 4 file(s) in engine/render, test" "each merge names its file count and areas"
assert_contains "$section" "touched: 3 file(s) in scripts/fleet, docs/agents  [fleet-control]" "flags ride on the touched line"
assert_absent "$section" "#314" "the pending request renders nowhere"
rm -f "$AM_LEDGER" "$AM_CURSOR"

# --- auto-merge lane reading and outside pull requests -------------------------------

# Every fixture PR shares the head of the default fixture's clean approved
# PR, which the default API fixtures read as green on every gate, so no CI
# hold stands between a row and the lane reading under test.
LANE_CONF="$TMP/fleet-home/fleet-up.conf"
cat > "$TMP/lane-prs.json" << 'EOF'
[
  {"number": 401, "title": "render: lane takes this", "url": "u", "baseRefName": "master",
   "headRefOid": "aaaaaaaaa1010000000000000000000000000000",
   "author": {"login": "JakilDev"}, "isCrossRepository": false,
   "labels": [{"name": "fleet:approved"}]},
  {"number": 402, "title": "render: smoke still owed", "url": "u", "baseRefName": "master",
   "headRefOid": "aaaaaaaaa1010000000000000000000000000000",
   "author": {"login": "jakildev"}, "isCrossRepository": false,
   "labels": [{"name": "fleet:approved"}, {"name": "fleet:needs-windows-smoke"}]},
  {"number": 403, "title": "docs: a stranger's fix", "url": "u", "baseRefName": "master",
   "headRefOid": "aaaaaaaaa1010000000000000000000000000000",
   "author": {"login": "stranger"}, "isCrossRepository": true,
   "labels": [{"name": "fleet:approved"}]},
  {"number": 404, "title": "docs: a stranger's draft", "url": "u", "baseRefName": "master",
   "author": {"login": "other-person"}, "isCrossRepository": false, "labels": []},
  {"number": 405, "title": "engine: author field missing", "url": "u", "baseRefName": "master",
   "headRefOid": "aaaaaaaaa1010000000000000000000000000000",
   "labels": [{"name": "fleet:approved"}]},
  {"number": 406, "title": "engine: stack child", "url": "u", "baseRefName": "claude/400-parent",
   "headRefOid": "aaaaaaaaa4060000000000000000000000000000",
   "author": {"login": "jakildev"}, "isCrossRepository": false,
   "labels": [{"name": "fleet:approved"}]}
]
EOF
printf '[]\n' > "$TMP/lane-issues.json"
run_lane() {
    GH_STUB_ENGINE_PRS="${LANE_PRS:-$TMP/lane-prs.json}" GH_STUB_ENGINE_ISSUES="${LANE_ISSUES:-$TMP/lane-issues.json}" \
        run_decisions --repo=engine > /dev/null
    cat "$TMP/out.txt"
}
section_of() {
    printf '%s\n' "$1" | awk -v head="$2" 'index($0, head) == 1 {p=1; print; next} /^## /{p=0} p'
}

rm -f "$LANE_CONF"
out=$(run_lane)
assert_absent "$out" "auto-merge lane" "with the lane off no PR carries a lane reading"
assert_absent "$out" "auto-merging" "with the lane off nothing is listed as auto-merging"
assert_contains "$out" "(5 ready to merge, 0 held)" "with the lane off every approved PR is the human's"
assert_contains "$out" "## Outside pull requests (2)" "outside pull requests are listed with the lane off"
outside=$(section_of "$out" "## Outside pull requests")
assert_contains "$outside" "engine PR #403  docs: a stranger's fix  [opened by stranger, from a fork]" "a fork PR names its author and origin"
assert_contains "$outside" "engine PR #404  docs: a stranger's draft  [opened by other-person, from a branch of this repository]" "another account's branch PR is outside too, approved or not"
assert_contains "$outside" "no fleet lane merges it: review and merge it yourself, or close it" "the outside row says whose move it is"
assert_absent "$outside" "#401" "the owner's PR, in any letter case, is not outside"
assert_absent "$outside" "#405" "a PR whose author this digest cannot read is not called outside"
lane_off_total=$(printf '%s\n' "$out" | head -1 | awk '{print $2}')

printf 'FLEET_AUTOMERGE_CLASSES=all\n' > "$LANE_CONF"
out=$(run_lane)
assert_contains "$out" "(3 ready to merge, 0 held, 2 auto-merging)" "smoke debt does not keep a PR from the lane by default"
assert_absent "$out" "FLEET_AUTOMERGE_SMOKE_DEBT" "by default the lane names no smoke hold"

printf 'FLEET_AUTOMERGE_CLASSES=all\nFLEET_AUTOMERGE_SMOKE_DEBT=wait\n' > "$LANE_CONF"
out=$(run_lane)
assert_contains "$out" "(4 ready to merge, 0 held, 1 auto-merging)" "the headline splits off what the lane takes"
assert_eq "$(printf '%s\n' "$out" | head -1 | awk '{print $2}')" "$((lane_off_total - 1))" "a PR the lane takes is not waiting on the human"
taking=$(section_of "$out" "## Merge queue: auto-merging")
assert_contains "$taking" "## Merge queue: auto-merging (1)" "the auto-merging section carries its count"
assert_contains "$taking" "engine PR #401" "the owner's clean approved PR is the lane's"
assert_contains "$taking" "note: the auto-merge lane merges this once every check on the head is green" "the lane's row says when it merges"
ready_section=$(section_of "$out" "## Merge queue: ready")
assert_absent "$ready_section" "#401" "a PR the lane takes leaves the ready section"
assert_contains "$ready_section" "note: the auto-merge lane leaves this to you: smoke still owed (fleet:needs-windows-smoke; FLEET_AUTOMERGE_SMOKE_DEBT=wait)" "owed smoke is the lane's reason where it waits"
assert_contains "$ready_section" "note: fleet:needs-windows-smoke rides onto the merged PR as smoke debt (not a gate)" "the human's merge is still not gated on smoke"
assert_contains "$ready_section" "note: the auto-merge lane leaves this to you: opened by stranger, not a lane account (FLEET_AUTOMERGE_AUTHORS)" "another account is the lane's reason"
assert_contains "$ready_section" "note: the auto-merge lane leaves this to you: PR author unreadable" "an unreadable author is never the lane's"
assert_contains "$ready_section" "note: the auto-merge lane leaves this to you: base claude/400-parent (it waits for the retarget to master)" "a stack child waits for its retarget"

cat > "$AM_LEDGER" << 'EOF'
{"ts":"2026-10-21T14:00:00Z","event":"merge-failed","repo":"jakildev/IrredenEngine","pr":401,"head":"aaaaaaaaa1010000000000000000000000000000","error":"GraphQL: workflow update due to timeout;\nworkflows scope may be required"}
{"ts":"2026-10-21T14:01:00Z","event":"merge-failed","repo":"jakildev/IrredenEngine","pr":401,"head":"aaaaaaaaa1010000000000000000000000000000","error":"HTTP 502: upstream unavailable"}
EOF
printf '0\n' > "$AM_CURSOR"
printf 'FLEET_AUTOMERGE_CLASSES=all\n' > "$LANE_CONF"
out=$(run_lane)
assert_contains "$out" "(4 ready to merge, 0 held, 1 auto-merging)" "a refused head returns to the owner's headline count"
ready_section=$(section_of "$out" "## Merge queue: ready")
assert_contains "$ready_section" "engine PR #401" "a refused head is ready for the owner"
assert_contains "$ready_section" "GitHub refused the auto-merge lane: GraphQL: workflow update due to timeout; workflows scope may be required; merge this yourself" "the ready row carries GitHub's refusal text"
assert_absent "$(section_of "$out" "## Merge queue: auto-merging")" "#401" "a refused head is absent from auto-merging"
wc -c < "$AM_LEDGER" | tr -d ' ' > "$AM_CURSOR"
out=$(run_lane)
assert_contains "$(section_of "$out" "## Merge queue: ready")" "GitHub refused the auto-merge lane" "the refusal reading ignores the digest cursor"

printf 'FLEET_AUTOMERGE_CLASSES=rebless\n' > "$LANE_CONF"
out=$(run_lane)
assert_contains "$out" "GitHub refused the auto-merge lane" "a narrower lane still returns a refused PR to the owner"

cat > "$AM_LEDGER" << 'EOF'
{"ts":"2026-10-21T14:00:00Z","event":"merge-failed","repo":"jakildev/IrredenEngine","pr":401,"head":"bbbbbbbbb1010000000000000000000000000000","error":"older head refused"}
{"ts":"2026-10-21T14:01:00Z","event":"merge-failed","repo":"jakildev/IrredenEngine","pr":401,"head":"aaaaaaaaa1010000000000000000000000000000","error":"Post \"https://api.github.com/graphql\": EOF"}
EOF
printf 'FLEET_AUTOMERGE_CLASSES=all\n' > "$LANE_CONF"
out=$(run_lane)
assert_contains "$(section_of "$out" "## Merge queue: auto-merging")" "engine PR #401" "an older-head refusal and a lone transport failure do not displace the lane"

cat >> "$AM_LEDGER" << 'EOF'
{"ts":"2026-10-21T14:02:00Z","event":"merge-failed","repo":"jakildev/IrredenEngine","pr":401,"head":"aaaaaaaaa1010000000000000000000000000000","error":"current head refused"}
{"ts":"2026-10-21T14:03:00Z","event":"merge-pending","repo":"jakildev/IrredenEngine","pr":401,"head":"aaaaaaaaa1010000000000000000000000000000"}
EOF
out=$(run_lane)
assert_contains "$(section_of "$out" "## Merge queue: auto-merging")" "engine PR #401" "merge-pending after a refusal says the lane is working again"

# A refusal for want of the `workflows` permission: the fleet's until the lane
# records that the owner merges it, never GitHub's raw text.
WORKFLOW_REASON="edits a workflow file; the fleet's app may not merge it"
cat > "$AM_LEDGER" << 'EOF'
{"ts":"2026-10-21T14:00:00Z","event":"merge-failed","repo":"jakildev/IrredenEngine","pr":401,"head":"aaaaaaaaa1010000000000000000000000000000","error":"GraphQL: refusing to allow a GitHub App to create or update workflow `.github/workflows/x.yml` without `workflows` permission (mergePullRequest)"}
{"ts":"2026-10-21T14:01:00Z","event":"merge-failed","repo":"jakildev/IrredenEngine","pr":401,"head":"aaaaaaaaa1010000000000000000000000000000","error":"X Pull request jakildev/IrredenEngine#401 is not mergeable: the base branch policy prohibits the merge."}
EOF
out=$(run_lane)
taking=$(section_of "$out" "## Merge queue: auto-merging")
assert_contains "$taking" "engine PR #401" "a pending workflow update is the fleet's, not the owner's"
assert_contains "$taking" "the fleet updates this branch, then the auto-merge lane merges it" "the row says what the fleet does next"
assert_absent "$(section_of "$out" "## Merge queue: ready")" "#401" "a pending workflow update is not in the owner's list"
assert_absent "$out" "refusing to allow" "GitHub's workflow text is shown nowhere"
printf 'FLEET_AUTOMERGE_CLASSES=rebless\n' > "$LANE_CONF"
assert_contains "$(section_of "$(run_lane)" "## Merge queue: auto-merging")" "engine PR #401" "a pending update is the fleet's under a narrower class too"
printf 'FLEET_AUTOMERGE_CLASSES=all\n' > "$LANE_CONF"

cat >> "$AM_LEDGER" << 'EOF'
{"ts":"2026-10-21T14:02:00Z","event":"workflow-hold","repo":"jakildev/IrredenEngine","pr":401,"head":"aaaaaaaaa1010000000000000000000000000000","outcome":"owner","reason":"fixture"}
EOF
out=$(run_lane)
ready_section=$(section_of "$out" "## Merge queue: ready")
row="engine PR #401"
assert_eq "$(printf '%s\n' "$ready_section" | grep -cF "$row")" "1" "an owner outcome lists the PR once under the owner's merges"
assert_contains "$ready_section" "$WORKFLOW_REASON; merge this yourself" "the row gives the reason"
assert_absent "$ready_section" "base branch policy" "the later policy text is attributed to the hold"
assert_absent "$(section_of "$out" "## Merge queue: auto-merging")" "#401" "an owner outcome leaves the lane's list"

cat >> "$AM_LEDGER" << 'EOF'
{"ts":"2026-10-21T14:03:00Z","event":"workflow-hold-released","repo":"jakildev/IrredenEngine","pr":399,"files":[".github/workflows/x.yml"]}
EOF
out=$(run_lane)
taking=$(section_of "$out" "## Merge queue: auto-merging")
assert_contains "$taking" "engine PR #401" "a released head is the lane's again"
assert_contains "$taking" "note: the auto-merge lane merges this once every check on the head is green" "a released head carries no refusal"
rm -f "$AM_LEDGER" "$AM_CURSOR"

printf 'FLEET_AUTOMERGE_CLASSES=rebless\n' > "$LANE_CONF"
out=$(run_lane)
assert_absent "$out" "auto-merging" "without the all class this digest cannot say the lane takes a PR"
assert_contains "$out" "the auto-merge lane leaves this to you: opened by stranger" "a narrower lane still names what it leaves alone"

printf 'FLEET_AUTOMERGE_CLASSES=all\nFLEET_AUTOMERGE_AUTHORS="stranger"\n' > "$LANE_CONF"
out=$(run_lane)
assert_contains "$out" "the auto-merge lane leaves this to you: opened by JakilDev, not a lane account" "configured accounts replace the owner"
assert_contains "$out" "the auto-merge lane leaves this to you: head branch is in a fork" "a lane account's fork PR is still left alone"
assert_absent "$out" "auto-merging" "nothing is the lane's when the owner is not a lane account"
outside=$(section_of "$out" "## Outside pull requests")
assert_absent "$outside" "#401" "the repository owner is never outside, whatever the lane accounts"
assert_contains "$outside" "engine PR #403" "a lane account's fork PR is still outside"
assert_contains "$out" "## Outside pull requests (2)" "the lane accounts widen who is inside, never narrow it"

# The owner's baseline permit is the owner's approval, so it is no reason the
# lane leaves a PR alone. The baseline answer still has to be graded with it.
python3 - "$TMP/api-default.json" "$TMP/api-permit.json" "$TMP/permit-prs.json" << 'PYEOF'
import json
import sys

spec = json.load(open(sys.argv[1], encoding="utf-8"))
clean = "aaaaaaaaa1010000000000000000000000000000"
rows = []
for number, graded_with_label in ((427, 1), (428, 0)):
    head = f"aaaaaaaaa{number}0000000000000000000000000000"
    spec["runs"][head] = spec["runs"][clean]
    spec["statuses"][head] = {
        "context": "baseline-edits", "state": "SUCCESS",
        "description": f"b:master;l:{graded_with_label};r:{'1' * 40};c:{'2' * 40}"}
    spec["files"][str(number)] = ["engine/fixture.cpp"]
    rows.append({"number": number, "title": f"perf: permitted raise {number}", "url": "u",
                 "baseRefName": "master", "headRefOid": head,
                 "author": {"login": "jakildev"}, "isCrossRepository": False,
                 "labels": [{"name": "fleet:approved"}, {"name": "human:baseline-raise"}]})
json.dump(spec, open(sys.argv[2], "w", encoding="utf-8"))
json.dump(rows, open(sys.argv[3], "w", encoding="utf-8"))
PYEOF
python3 "$TMP/write_api.py" "$TMP/api-permit" "$TMP/api-permit.json"
printf 'FLEET_AUTOMERGE_CLASSES=all\n' > "$LANE_CONF"
out=$(GH_STUB_API="$TMP/api-permit" LANE_PRS="$TMP/permit-prs.json" run_lane)
taking=$(section_of "$out" "## Merge queue: auto-merging")
assert_contains "$taking" "engine PR #427" "a PR the owner permitted, graded with the permit, is the lane's"
assert_absent "$out" "blocked by label human:baseline-raise" "the owner's permit is not a label the lane refuses"
assert_absent "$out" "the auto-merge lane leaves this to you" "nothing leaves a permitted PR to the owner"
assert_absent "$taking" "#428" "a permitted PR whose baseline answer predates the permit is not the lane's yet"
assert_contains "$(section_of "$out" "## Merge queue: held")" "baseline-edits label input changed" "it waits for the baseline answer to be graded with the permit"

printf 'FLEET_AUTOMERGE_CLASSES=all\n' > "$LANE_CONF"
printf '%s\n' '[{"number": 490, "title": "master red: fleet-tests.yml", "url": "u", "body": "", "labels": [{"name": "fleet:master-red"}]}]' > "$TMP/lane-red-issues.json"
out=$(LANE_ISSUES="$TMP/lane-red-issues.json" run_lane)
assert_absent "$out" "auto-merging" "a red master pauses the lane"
assert_contains "$out" "note: the auto-merge lane is paused while master is red (#490): only a PR that closes it merges" "the paused row names the tracker"
printf '%s\n' '[{"number": 490, "title": "master red: fleet-tests.yml", "url": "u", "body": "<!-- fleet-master-ci workflow=fleet-tests.yml -->", "labels": [{"name": "fleet:master-red"}]}]' > "$TMP/lane-suite-red-issues.json"
lane_conf_before=$(<"$LANE_CONF")
out=$(LANE_ISSUES="$TMP/lane-suite-red-issues.json" run_lane)
assert_contains "$out" "and its trial adds no failure to red master (#490)" "a suite incident leaves the PR to the lane"
assert_absent "$out" "the auto-merge lane is paused" "a suite incident does not pause the lane"
printf 'FLEET_AUTOMERGE_MASTER_RED=hold\n' >> "$LANE_CONF"
out=$(LANE_ISSUES="$TMP/lane-suite-red-issues.json" run_lane)
assert_contains "$out" "the auto-merge lane is paused while master is red (#490)" "hold pauses the lane on a suite incident"
printf '%s\n' "$lane_conf_before" > "$LANE_CONF"

# An outside account's issue keeps its row and loses its text. The gh stub
# ignores --json, so the field request is pinned on the source as well.
printf '%s\n' '[{"number": 491, "title": "INJECTED title", "url": "u", "body": "INJECTED body", "author": {"login": "stranger", "is_bot": false}, "labels": [{"name": "fleet:needs-human"}]}]' > "$TMP/outside-issues.json"
opened_by() {  # <association>
    printf '[{"number": 491, "user": {"login": "stranger", "type": "User"}, "author_association": "%s"}]' "$1"
}
out=$(GH_STUB_OPEN_ISSUES_REST=$(opened_by NONE) LANE_ISSUES="$TMP/outside-issues.json" run_lane)
assert_absent "$out" "INJECTED" "an outside account's issue title is not printed"
assert_contains "$out" "issue #491  (withheld)" "the withheld issue keeps its row"
out=$(LANE_ISSUES="$TMP/outside-issues.json" run_lane)
assert_contains "$out" "issue #491  (withheld)" "an issue whose author cannot be read is withheld"
for association in MEMBER COLLABORATOR; do
    out=$(GH_STUB_OPEN_ISSUES_REST=$(opened_by "$association") LANE_ISSUES="$TMP/outside-issues.json" run_lane)
    assert_contains "$out" "issue #491  INJECTED title" "a $association's issue is printed"
done
assert_contains "$(<"$FLEET_DECISIONS")" "url,body,createdAt,updatedAt,author --limit 200" \
    "the issue query asks for the author"

# The lane exempts a PR that closes the tracker (the shared
# master_red_block_reason), so the digest lists it as the lane's. The gh stub
# ignores --json, so the field request is pinned on the source as well.
cat > "$TMP/lane-red-prs.json" << 'EOF'
[
  {"number": 411, "title": "fleet: fix the red master", "url": "u", "baseRefName": "master",
   "headRefOid": "aaaaaaaaa1010000000000000000000000000000",
   "author": {"login": "jakildev"}, "isCrossRepository": false,
   "labels": [{"name": "fleet:approved"}],
   "closingIssuesReferences": [{"number": 490, "repository": {"name": "IrredenEngine", "owner": {"login": "jakildev"}}}]},
  {"number": 412, "title": "game: closes the game's own 490", "url": "u", "baseRefName": "master",
   "headRefOid": "aaaaaaaaa1010000000000000000000000000000",
   "author": {"login": "jakildev"}, "isCrossRepository": false,
   "labels": [{"name": "fleet:approved"}],
   "closingIssuesReferences": [{"number": 490, "repository": {"name": "irreden", "owner": {"login": "jakildev"}}}]},
  {"number": 413, "title": "render: unrelated", "url": "u", "baseRefName": "master",
   "headRefOid": "aaaaaaaaa1010000000000000000000000000000",
   "author": {"login": "jakildev"}, "isCrossRepository": false,
   "labels": [{"name": "fleet:approved"}]}
]
EOF
cat > "$AM_LEDGER" << 'EOF'
{"ts":"2026-10-21T15:00:00Z","event":"merge-failed","repo":"jakildev/IrredenEngine","pr":413,"head":"aaaaaaaaa1010000000000000000000000000000","error":"GraphQL: current head refused"}
EOF
out=$(LANE_PRS="$TMP/lane-red-prs.json" LANE_ISSUES="$TMP/lane-red-issues.json" run_lane)
taking=$(section_of "$out" "## Merge queue: auto-merging")
assert_contains "$taking" "## Merge queue: auto-merging (1)" "only the tracker-closing PR is the lane's while master is red"
assert_contains "$taking" "engine PR #411" "a PR that closes the red-master tracker stays the lane's"
ready_section=$(section_of "$out" "## Merge queue: ready")
assert_absent "$ready_section" "#411" "the tracker-closing PR is not put back in the human queue"
assert_contains "$ready_section" "engine PR #412" "closing another repository's issue of the same number is no exemption"
assert_contains "$ready_section" "engine PR #413" "a PR that closes nothing stays paused"
assert_contains "$ready_section" "GitHub refused the auto-merge lane: GraphQL: current head refused" "a refused PR keeps GitHub's text while master is red"
assert_contains "$ready_section" "the auto-merge lane is paused while master is red" "the red-master reason stays beside the refusal"
printf '%s\n' '[{"number": 490, "title": "master red: fleet-tests.yml", "url": "u", "body": "<!-- fleet-master-ci workflow=fleet-tests.yml -->", "labels": [{"name": "fleet:master-red"}]}, {"number": 495, "title": "master red: engine-tests.yml", "url": "u", "body": "<!-- fleet-master-ci workflow=engine-tests.yml -->", "labels": [{"name": "fleet:master-red"}]}]' > "$TMP/lane-two-red-issues.json"
out=$(LANE_PRS="$TMP/lane-red-prs.json" LANE_ISSUES="$TMP/lane-two-red-issues.json" run_lane)
assert_absent "$(section_of "$out" "## Merge queue: auto-merging")" "#411" "a suite fix is not the lane's while another workflow's incident is open"
assert_contains "$out" "paused while master is red (#495): only a PR that closes it merges" "the paused row names the incident that holds it"
assert_contains "$decisions_source" "isCrossRepository,closingIssuesReferences --limit 200" \
    "the PR list requests the closing references the red-master exemption reads"
rm -f "$AM_LEDGER" "$AM_CURSOR"

# A PR that touches an objective file is the owner's merge under every class
# list. 422 shows one only as the old path of a rename; 424's file list is a
# 404 and 425's is shorter than the PR's own count.
python3 - "$TMP/lane-objective-prs.json" << 'EOF'
import json
import sys

titles = {421: "docs: move an objective row", 422: "docs: retire an objective",
          423: "docs: rename a near miss", 424: "engine: file list missing",
          425: "engine: file list cut short"}
with open(sys.argv[1], "w", encoding="utf-8") as f:
    json.dump([{"number": number, "title": title, "url": "u", "baseRefName": "master",
                "headRefOid": "aaaaaaaaa1010000000000000000000000000000",
                "author": {"login": "jakildev"}, "isCrossRepository": False,
                "labels": [{"name": "fleet:approved"}]} for number, title in titles.items()], f)
EOF
run_objective_lane() {
    LANE_PRS="$TMP/lane-objective-prs.json" run_lane
}
row_of() {  # <section> <number>: the PR's row and its sub-lines
    printf '%s\n' "$1" | awk -v row="engine PR #$2 " 'index($0, "PR #") {p = index($0, row)} p'
}
export GH_STUB_API_LOG="$TMP/api-reads"
file_reads() {
    grep -c '/pulls/4[0-9]*/files' "$GH_STUB_API_LOG"
}
LEFT="the auto-merge lane leaves this to you:"
for classes in all rebless "rebless docs ratchet all"; do
    printf 'FLEET_AUTOMERGE_CLASSES="%s"\n' "$classes" > "$LANE_CONF"
    : > "$GH_STUB_API_LOG"
    out=$(run_objective_lane)
    assert_eq "$(file_reads)" "5" "[$classes] each PR's files are asked for once"
    ready_section=$(section_of "$out" "## Merge queue: ready")
    taking=$(section_of "$out" "## Merge queue: auto-merging")
    assert_contains "$(row_of "$ready_section" 421)" "$LEFT docs/design/objectives/fixture.md is an objective file, which only the owner merges" "[$classes] an objective file is the owner's merge"
    assert_contains "$(row_of "$ready_section" 422)" "$LEFT docs/design/objectives/fixture-moved.md is an objective file, which only the owner merges" "[$classes] so is an objective renamed out of the directory"
    assert_contains "$(row_of "$ready_section" 424)" "$LEFT its changed files could not be read (GitHub listed 0 of ? changed files)" "[$classes] a missing file list is not the lane's"
    assert_contains "$(row_of "$ready_section" 425)" "$LEFT its changed files could not be read (GitHub listed 1 of 2 changed files)" "[$classes] an incomplete file list is not the lane's"
    for number in 421 422 424 425; do
        assert_absent "$taking" "#$number" "[$classes] #$number is not under auto-merging"
    done
    if [[ "$classes" == rebless ]]; then
        assert_contains "$out" "(5 ready to merge, 0 held)" "[$classes] every one is counted ready"
    else
        assert_contains "$out" "(4 ready to merge, 0 held, 1 auto-merging)" "[$classes] the four are counted ready"
        assert_contains "$taking" "engine PR #423" "[$classes] a near-miss path stays the lane's"
    fi
done
printf 'FLEET_AUTOMERGE_CLASSES=all\n' > "$LANE_CONF"
out=$(GH_STUB_API_FAIL_PATH=repos_jakildev_IrredenEngine_pulls_423_files_per_page_100 run_objective_lane)
assert_contains "$(row_of "$(section_of "$out" "## Merge queue: ready")" 423)" "$LEFT its changed files could not be read (gh api" "a failed file read is not the lane's"
out=$(LANE_ISSUES="$TMP/lane-red-issues.json" run_objective_lane)
ready_section=$(section_of "$out" "## Merge queue: ready")
assert_contains "$(row_of "$ready_section" 421)" "is an objective file" "a red master does not hide the objective reason"
assert_absent "$(row_of "$ready_section" 421)" "paused while master is red" "the row gives the reason that outlasts the red master"
assert_contains "$(row_of "$ready_section" 423)" "paused while master is red" "the ordinary PR carries the pause"
rm -f "$LANE_CONF"
: > "$GH_STUB_API_LOG"
out=$(run_objective_lane)
assert_eq "$(file_reads)" "0" "with the lane off no PR's files are read"
assert_contains "$out" "(5 ready to merge, 0 held)" "with the lane off the owner has every one"
unset GH_STUB_API_LOG
printf 'FLEET_AUTOMERGE_CLASSES=all\n' > "$LANE_CONF"

touch "$TMP/fleet-home/automerge.off"
out=$(run_lane)
assert_absent "$out" "auto-merge lane" "the kill switch silences every lane reading"
rm -f "$TMP/fleet-home/automerge.off"

printf 'FLEET_AUTOMERGE_CLASSES=all\nFLEET_AUTOMERGE_REPOS=game\n' > "$LANE_CONF"
out=$(run_lane)
assert_absent "$out" "auto-merge lane" "a repo outside the opt-in carries no lane reading"
rm -f "$LANE_CONF"

cat > "$TMP/fleet-home/feedback/.fix-log.jsonl" <<'EOF'
{"id":"fix-901","source_pass":"pass-a","outcome":"propose","proposal":"owner must choose a rule","tracking_issue":null}
{"id":"fix-902","source_pass":"pass-a","outcome":"carried","proposal":"over-cap defect","tracking_issue":null}
{"id":"fix-903","source_pass":"pass-a","outcome":"file","proposal":"filed defect","tracking_issue":"https://example.test/issues/903"}
{"id":"fix-904","source_pass":"pass-b","outcome":"file","proposal":"same issue","tracking_issue":"https://example.test/issues/903"}
EOF
cat > "$TMP/fleet-home/feedback/.weekly-filed.jsonl" <<'EOF'
{"pass_id":"pass-a","row":"feedback-a","repo":"engine","url":"https://example.test/issues/903"}
{"pass_id":"pass-b","row":"feedback-b","repo":"engine","url":"https://example.test/issues/903"}
EOF
status=$(run_decisions --repo=engine)
out=$(cat "$TMP/out.txt")
assert_eq "$status" "0" "weekly-feedback rows run exits 0"
assert_contains "$out" "11 decision(s) waiting" "standing owner proposal is counted"
assert_contains "$out" "proposal fix-901: owner must choose a rule" "standing proposal is listed"
assert_absent "$out" "over-cap defect" "carried rows are not owner decisions"
filed_count=$(grep -c 'https://example.test/issues/903' "$TMP/out.txt")
assert_eq "$filed_count" "1" "a filed issue is shown once"
run_decisions --repo=engine > /dev/null
assert_absent "$(cat "$TMP/out.txt")" "https://example.test/issues/903" "a filed issue is omitted after its first digest"

assert_eq "$(cat "$TMP/codex-calls" 2>/dev/null)" "" "no digest outside the model-decision block started codex"

summarize "fleet-decisions tests"
