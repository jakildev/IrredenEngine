#!/usr/bin/env bash
# Tests for fleet-decisions' CI gate holds on the head an approved PR carries.
# Runs on test_decisions.sh's fixture.
#
# Covers:
#   - CI gate holds per approved PR, keyed on (head sha, workflow path): a
#     replay of a recorded head whose runs predate one gate (a
#     no-completed-run hold) and failed another (a failed-on-head hold naming
#     master's conclusion), path-filtered workflows never held for a missing
#     run, the latest completed run winning over an older failure, a queued
#     or cancelled run not counting, an API failure printing an unreadable
#     hold, and the gate derivation over every `on:` spelling
#   - a workflow that starts only for a PR aimed at master: an approved PR on
#     master that owes it and never ran it is held with tier-0's remedy or a
#     person's, a stacked one is held until its replay, one whose changed files
#     do not admit it is listed as before, and an unreadable answer is a hold
#   - merge queue split: an approved PR with no hold is listed under the
#     ready section, one with a hold under the held section with its hold
#     lines, and the headline gives the two counts
#   - a red head reconcile R12 routed: the first one is in no held row and is
#     admitted by the author lane, a parked one is a decision, and a routed
#     head approved again while still red is a decision, not a hold; with no
#     marker for the head it stays held, and an unreadable ledger is a hold
#   - a red stack child stays held even with a marker, and its first hold names
#     the parent PR it waits on, or says that its base has no open PR
#   - re-review of the pushed head: an approved PR is held while its head's
#     re-review run is unfinished or ended neither success nor skipped, ready
#     with no such run or a kept one, and the hold survives a stale-check
#     rewrite

set -uo pipefail

SCRIPT_DIR=$(cd "$(dirname "$0")/.." && pwd)
source "$(dirname "$0")/lib_preflight.sh"
# shellcheck source=scripts/fleet/tests/test_decisions.sh
source "$(dirname "$0")/test_decisions.sh"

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

assert_codex_unused

summarize "fleet-decisions CI gate tests"
