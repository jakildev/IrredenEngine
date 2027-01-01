#!/usr/bin/env bash
# Tests for the workflow runs fleet-decisions reads a gate from: which
# workflows gate, whose red a failure is, and which head's runs count.
# Runs on test_decisions.sh's fixture.
#
# Covers:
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
#   - master's reading steps over a skipped-job green: the hold line and the
#     inherited note read the run behind it, and a jobs miss mid-walk is an
#     unreadable hold, never a stepped-over run
#   - jobs GitHub never started: one uncounted repo line above the merge
#     queue and no failed / later-failure / missing-run holds, read from every
#     PR's runs (an unapproved PR's refused run included) whatever the order,
#   - a cancelled run: one line per state of the merge lane's re-run, each with
#     who acts, and Update branch only for a head with no run of the gate

set -uo pipefail

SCRIPT_DIR=$(cd "$(dirname "$0")/.." && pwd)
source "$(dirname "$0")/lib_preflight.sh"
# shellcheck source=scripts/fleet/tests/test_decisions.sh
source "$(dirname "$0")/test_decisions.sh"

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
     "conclusion": "cancelled", "created_at": "2026-01-01T00:00:00Z",
     "event": "pull_request", "head_branch": "claude/spellings",
     "head_repository": {"full_name": "jakildev/IrredenEngine"}}]}
raw = {f"git/matching-refs/fleet/rerun/{next(iter(runs))}/?per_page=100": [],
       "pulls?state=all&head=jakildev%3Aclaude%2Fspellings&per_page=100": [
    {"number": 900, "created_at": "2025-12-31T00:00:00Z", "closed_at": None,
     "head": {"ref": "claude/spellings", "repo": {"full_name": "jakildev/IrredenEngine"}}}]}
with open(sys.argv[1], "w", encoding="utf-8") as f:
    json.dump({"workflows": workflows, "runs": runs, "raw": raw}, f)
PYEOF
python3 "$TMP/write_api.py" "$TMP/api-spellings" "$TMP/api-spellings.json"

cat > "$TMP/engine-prs-spellings.json" << 'EOF'
[
  {"number": 900, "title": "engine: approved, no run on the head", "url": "u",
   "headRefOid": "bbbbbbbbb2000000000000000000000000000000",
   "labels": [{"name": "fleet:approved"}]}
]
EOF

echo '{"900": []}' > "$TMP/rollups-spellings.json"
status=$(GH_STUB_ENGINE_PRS="$TMP/engine-prs-spellings.json" GH_STUB_API="$TMP/api-spellings" \
    GH_STUB_ROLLUPS="$TMP/rollups-spellings.json" \
    run_decisions --repo=engine)
out=$(cat "$TMP/out.txt")
assert_eq "$status" "0" "spellings run exits 0"
derived=$(sed -n 's|.*hold: \.github/workflows/\([^ ]*\) has no completed run.*|\1|p' "$TMP/out.txt" \
    | sort | tr '\n' ' ')
assert_eq "$derived" \
    "block-list.yml map-bare.yml types-block.yml types-superset.yml " \
    "only pull_request triggers that fire on every head push are gates"
assert_contains "$out" \
    "hold: .github/workflows/flow-list.yml run 3 was cancelled on head bbbbbbbbb and has no check, so" \
    "a cancelled run is no reading, and a re-run is its remedy"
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

# --- a cancelled run of a required check: who acts ----------------------------
#
# One held PR per state of the lane's re-run, at 05:00Z. A row is the PR number,
# a workflow, and what its one line says.

python3 - "$TMP/rerun" "$TMP/fleet-home/logs/automerge-audit.log" << 'PYEOF'
import base64
import json
import os
import sys

out, ledger = sys.argv[1:]
slug, path = "jakildev/IrredenEngine", ".github/workflows/pr-closes-lint.yml"
size_path = ".github/workflows/instruction-size.yml"
LANE = "the auto-merge lane re-runs it once no other check is running, nothing to do"
spec = {"workflows": {"pr-closes-lint.yml": "on:\n  pull_request:\n"}, "runs": {}, "files": {},
        "raw": {"branches/master": {"protection": {"required_status_checks": {
            "contexts": ["closes-lint", "instruction-size"]}}}}}
prs, rollups, rows, events = [], {}, [], []


def check(run_id, name="closes-lint", conclusion="CANCELLED", started="2026-12-29T04:00:05Z"):
    return {"__typename": "CheckRun", "name": name, "workflowName": "PR Closes Lint",
            "status": "COMPLETED" if conclusion else "QUEUED", "conclusion": conclusion,
            "startedAt": started,
            "detailsUrl": f"https://github.com/{slug}/actions/runs/{run_id}/job/1"}


def head(number, says, ended="2026-12-29T04:30:00Z", attempt=1, reserved=None, for_run=None,
         refused=None, before=(), after=(), more=(), owners=None, pr=None, checks=None,
         cancelled=True, blob=None):
    """A PR with run <number>0 cancelled on it, the runs `before` and `after` it
    as (id, status, conclusion), and a reservation made at `reserved`."""
    sha, branch, run_id = f"{number}" * 10, f"claude/fixture-{number}", number * 10

    def run(i, status, conclusion, created):
        return {"id": i, "path": path, "name": "PR Closes Lint", "event": "pull_request",
                "status": status, "conclusion": conclusion, "run_attempt": 1, "head_sha": sha,
                "head_branch": branch, "head_repository": {"full_name": slug},
                "pull_requests": [], "created_at": created, "updated_at": ended}
    main = {**run(run_id, "completed", "cancelled", "2026-12-29T04:00:00Z"),
            "run_attempt": attempt}
    runs = [*(run(*row, "2026-12-29T03:50:00Z") for row in before), *([main] * cancelled),
            *(run(*row, "2026-12-29T04:40:00Z") for row in after)]
    spec["runs"][sha], spec["files"][str(number)] = runs, ["engine/fixture.cpp"]
    pulls = f"pulls?state=all&head=jakildev%3A{branch.replace('/', '%2F')}&per_page=100"
    spec["raw"][pulls] = [
        {"number": n, "created_at": "2026-12-28T00:00:00Z", "closed_at": None,
         "head": {"ref": branch, "repo": {"full_name": slug}}} for n in owners or (number,)]
    if owners == "unreadable":
        spec["raw"][pulls] = [{"number": number}]
    spec["raw"][reservations(sha)] = []
    if reserved or blob:
        reserve(sha, "pr-closes-lint", number, for_run or run_id, reserved, blob)
    if refused:
        refuse(number, sha, path, run_id, reserved, refused)
    rollups[str(number)] = ([
        *(check(i, conclusion=c and c.upper(), started="2026-12-29T03:50:05Z")
          for i, _, c in before), *([check(run_id)] * cancelled),
        *(check(i, conclusion=c and c.upper(), started="2026-12-29T04:40:05Z")
          for i, _, c in after), *more] if checks is None else checks)
    if checks == "unreadable":
        del rollups[str(number)]
    prs.append({"number": number, "title": f"fixture {number}", "url": "u", "headRefOid": sha,
                "headRefName": branch, "baseRefName": "master", "mergeable": "MERGEABLE",
                "isDraft": False, "isCrossRepository": False, "author": {"login": "jakildev"},
                "labels": [{"name": "fleet:approved"}], **(pr or {})})
    rows.append((number, "pr-closes-lint", says.replace("RUN", str(run_id))))


def reservations(sha):
    return f"git/matching-refs/fleet/rerun/{sha}/?per_page=100"


def reserve(sha, workflow, number, run_id, at, blob=None):
    """A reservation of the lane's re-run, or whatever `blob` is in its place."""
    oid = f"{sha}-{workflow}"
    spec["raw"][reservations(sha)].append(
        {"ref": f"refs/fleet/rerun/{sha}/{workflow}.yml", "object": {"sha": oid}})
    body = blob or json.dumps({"pr": number, "run": run_id, "host": "windows", "at": at,
                               "nonce": "n"})
    spec["raw"][f"git/blobs/{oid}"] = {
        "encoding": "base64", "content": base64.b64encode(body.encode()).decode()}


def refuse(number, sha, workflow, run_id, at, error):
    events.append({"ts": at, "event": "rerun", "repo": slug, "pr": number, "head": sha,
                   "workflow": workflow, "run": run_id, "outcome": "refused", "error": error})


def add_size_run(number, says, reserved=None, blob=None, refused=None, **over):
    """A second workflow's run on `head(number)`, which sorts before the lint."""
    sha, run_id = f"{number}" * 10, number * 10 + 1
    run = {**spec["runs"][sha][0], "id": run_id, "path": size_path, "name": "Instruction Size",
           **over}
    spec["runs"][sha].append(run)
    rollups[str(number)].append(check(run_id, "instruction-size", (run["conclusion"] or "").upper()))
    if reserved or blob:
        reserve(sha, "instruction-size", number, run_id, reserved, blob)
    if refused:
        refuse(number, sha, size_path, run_id, reserved, refused)
    if says:
        rows.append((number, "instruction-size", says.replace("RUN", str(run_id))))


HAND = "re-run it by hand: gh run rerun RUN --repo jakildev/IrredenEngine"
FOREIGN = ("no one pull request can be named for it — check which one it belongs to before you "
           "re-run it")
UNKNOWN = "host windows reserved its re-run at {} with no known outcome — " + HAND
head(1001, LANE)
head(1002, "has not acted on it — " + HAND, ended="2026-12-29T03:00:00Z")
head(1003, "the auto-merge lane has not acted", ended="2026-12-29T05:00:01Z")
head(1004, "has not acted on it — " + HAND, ended=None)
head(1005, "is queued on head 100510051 (run created 2026-12-29T04:40:00Z) — nothing to trigger",
     after=[(5, "queued", None)])
head(1006, "host windows reserved its re-run at 2026-12-29T04:50:01Z, nothing to do yet",
     reserved="2026-12-29T04:50:01Z")
head(1007, UNKNOWN.format("2026-12-29T04:50:00Z"), reserved="2026-12-29T04:50:00Z")
head(1008, UNKNOWN.format("2026-12-29T05:00:01Z"), reserved="2026-12-29T05:00:01Z")
head(1009, "lacks write access to Actions — restore it, and " + HAND,
     reserved="2026-12-29T04:59:00Z",
     refused="gh: Resource not accessible by integration (HTTP 403)")
head(1010, "GitHub refused its re-run (gh: too old (HTTP 403)) — " + HAND,
     reserved="2026-12-29T04:59:00Z", refused="gh: too old (HTTP 403)")
head(1011, "again after a re-run — " + HAND, attempt=2, reserved="2026-12-29T04:59:00Z")
head(1012, "again after a re-run — " + HAND, attempt=2)
head(1013, "again after a re-run — " + HAND, reserved="2026-12-29T04:59:00Z", for_run=7,
     before=[(7, "completed", "cancelled")])
head(1014, "does not re-run it (blocked by label fleet:needs-fix) — " + HAND,
     pr={"labels": [{"name": "fleet:approved"}, {"name": "fleet:needs-fix"}]})
head(1015, "does not re-run it (draft) — " + HAND, pr={"isDraft": True})
head(1016, "does not re-run it (mergeable=CONFLICTING) — " + HAND,
     pr={"mergeable": "CONFLICTING"})
head(1017, "does not re-run it (check build is COMPLETED/FAILURE) — " + HAND,
     more=[check(8, "build", "FAILURE")])
head(1018, LANE, more=[check(8, "build", None)])
head(1019, "the auto-merge lane does not re-run it — " + HAND, more=[check(10190, "extra")])
head(1020, "no one pull request can be named for it", owners=(1020, 4))
head(1021, "no one pull request can be named for it", owners=(4,))
head(1022, "whether the auto-merge lane reserved its re-run is unreadable", blob="not json")
head(1023, "has no completed run on head 102310231 — Update branch to trigger it",
     cancelled=False)
head(1024, LANE, before=[(9, "completed", "success")])
head(1025, LANE)
head(1026, "and has no check, so the auto-merge lane does not re-run it — " + HAND, checks=[])
head(1027, "has a cancelled run on head 102710271, and its checks are unreadable",
     checks="unreadable")
head(1028, FOREIGN, checks=[], owners=(4,))
head(1029, FOREIGN, checks=[], owners=(1029, 4))
head(1030, FOREIGN + " (unreadable: ", checks=[], owners="unreadable")
head(1031, FOREIGN, owners=(4,), after=[(6, "completed", "success")],
     checks=[check(10310), check(6, "renamed", "SUCCESS")])
# Two cancelled workflows: what became of one is no part of the other's line.
head(1032, LANE)
add_size_run(1032, "GitHub refused its re-run (gh: no (HTTP 422)) — " + HAND,
             reserved="2026-12-29T04:59:00Z", refused="gh: no (HTTP 422)")
head(1033, LANE)
add_size_run(1033, LANE)
head(1034, UNKNOWN.format("2026-12-29T04:40:00Z"), reserved="2026-12-29T04:40:00Z")
add_size_run(1034, LANE)
head(1035, LANE)
add_size_run(1035, "whether the auto-merge lane reserved its re-run is unreadable",
             blob="not json")
# The two hours count from the end of the head's last run.
head(1036, LANE, ended="2026-12-29T02:00:00Z")
add_size_run(1036, None, conclusion="success", run_attempt=2, updated_at="2026-12-29T04:55:00Z")
# The other workflow's re-run has no check on the head yet.
head(1037, LANE)
add_size_run(1037, None, reserved="2026-12-29T04:59:00Z", conclusion=None, status="queued",
             run_attempt=2)
rollups["1037"].pop()
head(1038, "whether the auto-merge lane reserved its re-run is unreadable")
del spec["raw"][reservations("1038" * 10)]
# A reserved run with no check, or whose check is not a required one.
RECENT = "host windows reserved its re-run at 2026-12-29T04:59:30Z, nothing to do yet"
head(1039, RECENT, checks=[], reserved="2026-12-29T04:59:30Z")
head(1040, UNKNOWN.format("2026-12-29T04:50:00Z"), checks=[], reserved="2026-12-29T04:50:00Z")
head(1041, "GitHub refused its re-run (gh: too old (HTTP 403)) — " + HAND, checks=[],
     reserved="2026-12-29T04:59:30Z", refused="gh: too old (HTTP 403)")
head(1042, "again after a re-run — " + HAND, checks=[], attempt=2,
     reserved="2026-12-29T04:59:30Z")
head(1043, "whether the auto-merge lane reserved its re-run is unreadable", checks=[],
     blob="not json")
head(1044, FOREIGN, checks=[], owners=(4,), reserved="2026-12-29T04:50:00Z")
head(1045, RECENT, more=[check(10450, "extra")], reserved="2026-12-29T04:59:30Z")
# An older run with a higher id is not the newest.
head(1046, "pr-closes-lint.yml run RUN was cancelled", checks=[],
     before=[(10469, "completed", "cancelled")])
# The cancelled run on show is not the reserved one. Only one that GitHub's list
# shows to be later gets a command.
OTHER = "host windows reserved run {}'s re-run at {}"
OPEN = "open run {} before you re-run this workflow"
head(1047, OTHER.format(10479, "2026-12-29T04:59:30Z, nothing to do yet"), checks=[],
     reserved="2026-12-29T04:59:30Z", for_run=10479)
head(1048, OTHER.format(10489, "2026-12-29T04:50:00Z with no known outcome — ")
     + OPEN.format(10489), checks=[], reserved="2026-12-29T04:50:00Z", for_run=10489)
head(1049, "GitHub refused run 10499's re-run (gh: no (HTTP 422)) — " + OPEN.format(10499),
     checks=[], reserved="2026-12-29T04:59:30Z", for_run=10499, refused="gh: no (HTTP 422)")
head(1050, OTHER.format(10509, "2026-12-29T04:59:30Z, nothing to do yet"),
     reserved="2026-12-29T04:59:30Z", for_run=10509)
head(1051, OTHER.format(7, "2026-12-29T04:59:30Z, nothing to do yet"), checks=[check(10510)],
     after=[(7, "completed", "success")], reserved="2026-12-29T04:59:30Z", for_run=7)
head(1052, OTHER.format(7, "2026-12-29T04:59:30Z, nothing to do yet"), checks=[],
     before=[(7, "completed", "cancelled")], reserved="2026-12-29T04:59:30Z", for_run=7)
spec["runs"]["1052" * 10][0]["created_at"] = None
head(1053, "again after a re-run — " + HAND, checks=[],
     before=[(10539, "completed", "cancelled")], reserved="2026-12-29T04:59:30Z", for_run=10539)
prs.append({"number": 999, "title": "child of 1025", "url": "u", "headRefOid": "9" * 40,
            "headRefName": "claude/child", "baseRefName": "claude/fixture-1025", "labels": []})
spec["runs"]["9" * 40] = []
for name, value in (("spec", spec), ("prs", prs), ("rollups", rollups)):
    with open(f"{out}-{name}.json", "w", encoding="utf-8") as f:
        json.dump(value, f)
with open(f"{out}-rows.tsv", "w", encoding="utf-8", newline="\n") as f:
    f.writelines("\t".join(map(str, row)) + "\n" for row in rows)
os.makedirs(os.path.dirname(ledger), exist_ok=True)
with open(ledger, "w", encoding="utf-8") as f:
    f.writelines(json.dumps(event) + "\n" for event in events)
PYEOF
python3 "$TMP/write_api.py" "$TMP/rerun-api" "$TMP/rerun-spec.json"

# The digest's lines for one PR's workflow, the closes-lint with none named.
lint_lines() {
    awk -v pr="#$1" -v hold="hold: .github/workflows/${2:-pr-closes-lint}.yml" \
        '/^  engine PR /{on = ($3 == pr)} on && index($0, hold)' "$TMP/out.txt"
}

echo 'FLEET_AUTOMERGE_CLASSES=all' > "$TMP/fleet-home/fleet-up.conf"
status=$(run_cancelled_decisions "$TMP/rerun")
assert_eq "$status" "0" "the cancelled-run digest exits 0"
while IFS=$'\t' read -r number workflow says; do
    lines=$(lint_lines "$number" "$workflow")
    assert_contains "$lines" "$says" "cancelled run, PR $number says who acts on $workflow"
    assert_eq "$(printf '%s\n' "$lines" | grep -c 'hold: ')" "1" \
        "PR $number has one line for $workflow"
done < "$TMP/rerun-rows.tsv"
for number in 1020 1021 1028 1029 1030 1031 1044; do
    assert_absent "$(lint_lines "$number")" "gh run rerun" \
        "PR $number gives no command for a run that may be another PR's"
done
for number in 1006 1039 1045; do
    assert_absent "$(lint_lines "$number")" "gh run rerun" \
        "PR $number gives no command for a run reserved less than ten minutes ago"
done
for number in 1047 1048 1049 1050 1051 1052; do
    assert_absent "$(lint_lines "$number")" "gh run rerun" \
        "PR $number gives no command for a run not known to be later than the reserved one"
done
assert_eq "$(grep -c 'Update branch' "$TMP/out.txt")" "1" \
    "Update branch is the remedy only for the head with no run of the gate"
assert_contains "$(cat "$TMP/out.txt")" "53 held)" "every such head stays held"

# The lane takes only documents, or is stopped here: a person acts on every head.
for conf in 'FLEET_AUTOMERGE_CLASSES=docs' ''; do
    printf '%s\n' "$conf" > "$TMP/fleet-home/fleet-up.conf"
    run_cancelled_decisions "$TMP/rerun" > /dev/null
    assert_contains "$(lint_lines 1001)" \
        "does not re-run it (it is not on here for every path) — re-run it by hand" \
        "a lane with '$conf' promises no re-run"
done
echo 'FLEET_AUTOMERGE_CLASSES=all' > "$TMP/fleet-home/fleet-up.conf"
touch "$TMP/fleet-home/automerge.off"
run_cancelled_decisions "$TMP/rerun" > /dev/null
assert_contains "$(lint_lines 1001)" "re-run it by hand" "a stopped lane promises no re-run"
rm "$TMP/fleet-home/automerge.off" "$TMP/fleet-home/fleet-up.conf" \
    "$TMP/fleet-home/logs/automerge-audit.log"

assert_codex_unused

summarize "fleet-decisions run-reading tests"
