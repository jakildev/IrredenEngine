#!/usr/bin/env bash
# Tests for fleet-decisions (the human decision digest): what one run lists
# and counts, and the command line. The test_decisions_*.sh suites source this
# file for its fixture: FLEET_DECISIONS, $TMP with every fixture file under it,
# run_decisions, which leaves the digest in $TMP/out.txt and $TMP/err.txt, and
# assert_codex_unused.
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
#   - cues: untriaged count, unread feedback roles, a stray
#     coding-improvement ticket
#     (file newer than .last-reviewed counts, older does not)
#   - drain thresholds: untriaged cue flips to OVERDUE at >= 12
#     awaiting (informational below); feedback cue flips to OVERDUE when the
#     .last-reviewed marker is >= 14 days old or absent (informational when
#     fresh) — both arms of each threshold exercised
#   - headline decision count = merge queue + decisions
#   - unreachable repo is skipped with a warning, not fatal
#   - both repos reachable at once: each repo's manifest-indexed artifacts
#     resolve independently, not cross-contaminated
#   - --repo=engine equals-form works; empty --repo= rejected (dual-spelling)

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
unset FLEET_STATE_DIR FLEET_RUNTIMES FLEET_DISPATCH_ID "${!FLEET_CODEX_MODEL_@}"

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
for path, payload in spec.get("raw", {}).items():
    put(f"repos/{slug}/{path}", payload)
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

# A reachable game repo, for the runs that pass these to the stub.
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
elif key == ("pr", "view", "jakildev/IrredenEngine"):
    # A head's check rollup, by PR number, from the file GH_STUB_ROLLUPS names.
    rollups = os.environ.get("GH_STUB_ROLLUPS")
    if args[3:] != ["--repo", repo, "--json", "statusCheckRollup"] or not rollups:
        sys.stderr.write(f"gh stub: unexpected invocation: {' '.join(args)}\n")
        sys.exit(99)
    with open(rollups, encoding="utf-8") as fh:
        rollup = json.load(fh).get(args[2])
    if rollup is None:
        sys.stderr.write("gh: Bad Gateway (HTTP 502)\n")
        sys.exit(1)
    sys.stdout.write(json.dumps({"statusCheckRollup": rollup}))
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
# and assert_codex_unused checks that no other digest started a CLI.
write_closed_codex() {
    printf '#!/usr/bin/env bash\necho "$*" >> "%s/codex-calls"\nexit 99\n' "$TMP" \
        > "$TMP/bin/codex"
    chmod +x "$TMP/bin/codex"
}
write_closed_codex
# The model digest reads this override ahead of PATH and, on Windows, ahead of
# the desktop app's install: it starts the stub at this path or nothing.
export FLEET_CODEX_BIN="$TMP/bin/codex"

run_decisions() {
    PATH="$TMP/bin:$PATH" FLEET_HOME="$TMP/fleet-home" \
        "$FLEET_DECISIONS" "$@" > "$TMP/out.txt" 2> "$TMP/err.txt"
    echo $?
}

# The digest of a head with cancelled runs, at the time the fixture is written for.
run_cancelled_decisions() {
    FLEET_DECISIONS_NOW=2026-12-29T05:00:00Z GH_STUB_ENGINE_PRS="$1-prs.json" \
        GH_STUB_ROLLUPS="$1-rollups.json" GH_STUB_API="$1-api" run_decisions --repo=engine
}

assert_codex_unused() {
    assert_eq "$(cat "$TMP/codex-calls" 2>/dev/null)" "" \
        "no digest outside the model-decision block started codex"
}

# Sourced for the fixture: the cases below are this suite's own.
[[ "${BASH_SOURCE[0]}" == "$0" ]] || return 0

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
assert_contains "$out" "fleet:coding-improvement: 1 open — the channel is retired" "a stray coding-improvement ticket is cued for closing"
assert_absent  "$out" "triage-coding-improvements" "no cue names the retired skill"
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

cat > "$TMP/fleet-home/feedback/.fix-log.jsonl" << 'EOF'
{"id":"fix-001","source_pass":"weekly-a","outcome":"propose","status":"dropped","proposal":"Declined proposal"}
{"id":"fix-002","source_pass":"weekly-a","outcome":"propose","status":"proposed","proposal":"Pending proposal"}
EOF
status=$(run_decisions --repo=engine)
assert_eq "$status" "0" "weekly feedback digest exits 0"
weekly=$(awk '/^## /{show = ($0 == "## Weekly feedback review")} show' "$TMP/out.txt")
assert_contains "$weekly" "proposal fix-002: Pending proposal" "weekly feedback lists the pending proposal"
assert_absent "$weekly" "proposal fix-001" "weekly feedback omits the declined proposal"
rm -f "$TMP/fleet-home/feedback/.fix-log.jsonl"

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

# --- a required check whose only runs on the head were cancelled --------------
#
# The two runs are of one head, a second apart: the workflow's concurrency group
# cancelled the first, the job's time limit the second. No run passed.

python3 - "$TMP/stall" << 'PYEOF'
import json
import sys

out, head, path = sys.argv[1], "976cdadcb" + "0" * 31, ".github/workflows/pr-closes-lint.yml"
branch, slug = "claude/fixture-stall", "jakildev/IrredenEngine"
times = {52444969469: ("2026-12-29T03:57:37Z", "2026-12-29T03:57:37Z", "2026-12-29T03:57:39Z"),
         52444970962: ("2026-12-29T03:57:38Z", "2026-12-29T03:58:02Z", "2026-12-29T04:04:12Z")}
runs = [{"id": i, "path": path, "name": "PR Closes Lint", "event": "pull_request",
         "status": "completed", "conclusion": "cancelled", "run_attempt": 1, "head_sha": head,
         "head_branch": branch, "head_repository": {"full_name": slug}, "pull_requests": [],
         "created_at": created, "updated_at": ended}
        for i, (created, _, ended) in times.items()]
spec = {"workflows": {"pr-closes-lint.yml": "on:\n  pull_request:\n"}, "runs": {head: runs},
        "files": {"6916": ["engine/fixture.cpp"]},
        "raw": {"branches/master": {"protection": {"required_status_checks": {
                    "contexts": ["closes-lint"]}}},
                f"git/matching-refs/fleet/rerun/{head}/?per_page=100": [],
                f"pulls?state=all&head=jakildev%3A{branch.replace('/', '%2F')}&per_page=100": [
                    {"number": 6916, "created_at": "2026-12-28T00:00:00Z", "closed_at": None,
                     "head": {"ref": branch, "repo": {"full_name": slug}}}]}}
prs = [{"number": 6916, "title": "fleet: stalled head", "url": "u", "headRefOid": head,
        "headRefName": branch, "baseRefName": "master", "mergeable": "MERGEABLE",
        "isDraft": False, "isCrossRepository": False, "author": {"login": "jakildev"},
        "labels": [{"name": "fleet:approved"}]}]
rollups = {"6916": [
    {"__typename": "CheckRun", "name": "closes-lint", "workflowName": "PR Closes Lint",
     "status": "COMPLETED", "conclusion": "CANCELLED", "startedAt": started,
     "detailsUrl": f"https://github.com/{slug}/actions/runs/{i}/job/1"}
    for i, (_, started, _) in times.items()]}
for name, value in (("spec", spec), ("prs", prs), ("rollups", rollups)):
    with open(f"{out}-{name}.json", "w", encoding="utf-8") as f:
        json.dump(value, f)
PYEOF
python3 "$TMP/write_api.py" "$TMP/stall-api" "$TMP/stall-spec.json"
echo 'FLEET_AUTOMERGE_CLASSES=all' > "$TMP/fleet-home/fleet-up.conf"
status=$(run_cancelled_decisions "$TMP/stall")
rm "$TMP/fleet-home/fleet-up.conf"
out=$(cat "$TMP/out.txt")
assert_eq "$status" "0" "the stalled head's run exits 0"
assert_contains "$out" \
    "hold: .github/workflows/pr-closes-lint.yml run 52444970962 was cancelled on head 976cdadcb — the auto-merge lane re-runs it" \
    "a head whose only runs of a required check were cancelled names the run the lane re-runs"
assert_absent "$out" "Update branch" "a head whose cure is a re-run is not sent to Update branch"
assert_contains "$out" "(0 ready to merge, 1 held)" "the head the lane re-runs is still held"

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

assert_codex_unused

summarize "fleet-decisions digest tests"
