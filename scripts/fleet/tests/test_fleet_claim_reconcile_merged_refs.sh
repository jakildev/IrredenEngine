#!/usr/bin/env bash
# Tests for reconcile R16: merged work on an issue that stays open.
#
#   merged_refs       one line per row, naming the repo, issue, PR and whole
#                     days since the merge; a stale snapshot prints none
#   --apply           zero GitHub writes, the issue's state and labels read the
#                     same, no drift counter moves however often it repeats
#   master-red        a queued incident is reported only when this host's watch
#                     is fresh and every alert was read with none naming it
#
# gh is a fail-closed PATH stub: it serves the two listings and logs, then
# fails, anything else.

set -euo pipefail
SCRIPT_DIR=$(cd "$(dirname "$0")/.." && pwd)
source "$(dirname "$0")/lib_preflight.sh"
source "$(dirname "$0")/lib_assert.sh"
FLEET_CLAIM="$SCRIPT_DIR/fleet-claim"
[[ -x "$FLEET_CLAIM" ]] || { echo "SKIP: fleet-claim not found at $FLEET_CLAIM" >&2; exit 3; }

TMPROOT=""; cleanup(){ [[ -n "$TMPROOT" && -d "$TMPROOT" ]] && rm -rf "$TMPROOT"; }
trap cleanup EXIT
TMPROOT=$(mktemp -d "${TMPDIR:-/tmp}/merged-refs.XXXXXX")
source "$(dirname "$0")/lib_hermetic.sh"
hermetic_poison_gh_env "$TMPROOT"

unset FLEET_DISPATCH_ID FLEET_ROLE_MODEL FLEET_DISPATCH_TARGET FLEET_DISPATCH_KIND \
    FLEET_CLAIM_STALE_SECS FLEET_AMEND_SNAPSHOTS_DIR FLEET_HOME FLEET_MASTER_CI_INTERVAL_SECS
export HOME="$TMPROOT/home"
export FLEET_ENGINE_ROOT="$TMPROOT/engine"
export FLEET_CLAIMS_DIR="$TMPROOT/claims"
export FLEET_RESERVATIONS_DIR="$TMPROOT/reservations"
export FLEET_HEARTBEATS_DIR="$TMPROOT/heartbeats"
export FLEET_STATE_DIR="$TMPROOT/state"
export FLEET_ORPHANS_DIR="$TMPROOT/orphans"
export FLEET_ALERTS_DIR="$TMPROOT/alerts"
export FLEET_TEST_HOST="mac"
export FLEET_CLAIM_NO_SLEEP=1
export FLEET_SKIP_CLONE_FRESHNESS=1
export FLEET_RECONCILE_DRIFT_TICKS=2
mkdir -p "$HOME" "$FLEET_CLAIMS_DIR" "$FLEET_RESERVATIONS_DIR" "$FLEET_HEARTBEATS_DIR" \
    "$FLEET_STATE_DIR/seen-hashes" "$FLEET_ORPHANS_DIR" "$FLEET_ALERTS_DIR"

export STUB_DATA="$TMPROOT/data"
STUB_BIN="$TMPROOT/bin"; mkdir -p "$STUB_BIN" "$STUB_DATA"
UNMODELLED="$STUB_DATA/unmodelled.log"; : > "$UNMODELLED"
cat > "$STUB_BIN/gh" <<'PY'
#!/usr/bin/env python3
import json, os, sys
data, argv = os.environ["STUB_DATA"], sys.argv[1:]
LISTS = {("issue", "list"): ("issues.json", {"--repo", "--state", "--search", "--json", "--limit"}),
         ("pr", "list"): ("prs.json", {"--repo", "--state", "--json", "--limit"})}
# The drift tracker's read, which a clean pass makes to close a stale tracker.
if argv[:2] == ["api", "--paginate"] and "labels=fleet:state-drift" in argv[2]:
    sys.exit(0)
# R17's read of the repository's label list, with no merge hold's name in it.
if argv[:1] == ["api"] and argv[1].endswith("/labels?per_page=100&page=1") and len(argv) == 2:
    print("[]")
    sys.exit(0)
name, flags = LISTS.get(tuple(argv[:2]), (None, set()))
rest = argv[2:]
if name is None or len(rest) % 2 or not set(rest[::2]) <= flags:
    with open(os.path.join(data, "unmodelled.log"), "a") as fh:
        fh.write(" ".join(argv) + "\n")
    print("gh stub: unmodelled: " + " ".join(argv), file=sys.stderr)
    sys.exit(64)
opts = dict(zip(rest[::2], rest[1::2]))
fields = opts["--json"].split(",")
rows = json.load(open(os.path.join(data, name))) if opts["--repo"] == "jakildev/IrredenEngine" else []
print(json.dumps([{f: row[f] for f in fields} for row in rows]))
PY
chmod +x "$STUB_BIN/gh"
printf '@python3 "%%~dp0gh" %%*\r\n' > "$STUB_BIN/gh.bat"
export PATH="$STUB_BIN:$PATH"

ENGINE="jakildev/IrredenEngine"
GAME="jakildev/irreden"
PERSIST="$FLEET_STATE_DIR/drift-persistence.json"

# <snapshot age in seconds>: rows merged 23 hours ago, 3 days and 1 hour ago
# and, in the other repository, 10 days and 1 hour ago.
snapshot() {
    python3 - "$FLEET_STATE_DIR/state.json" "$1" <<'PY'
import json, sys, time
def ago(secs):
    return time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime(time.time() - secs))
HOUR, DAY = 3600, 86400
json.dump({"generated_at": ago(int(sys.argv[2])), "repos": {
    "engine": {"prs": [], "tasks": {"open": [], "in_progress": []}, "merged_refs": [
        {"issue": 500, "pr": 601, "mergedAt": ago(23 * HOUR)},
        {"issue": 500, "pr": 600, "mergedAt": ago(3 * DAY + HOUR), "baseRefName": "claude/499-x"}]},
    "game": {"prs": [], "tasks": {"open": [], "in_progress": []}, "merged_refs": [
        {"issue": 500, "pr": 70, "mergedAt": ago(10 * DAY + HOUR)}]}}},
    open(sys.argv[1], "w"))
PY
}
issues() {  # <number>[:<extra label>]...
    python3 - "$STUB_DATA/issues.json" "$@" <<'PY'
import json, sys
rows = []
for spec in sys.argv[2:]:
    number, _, label = spec.partition(":")
    rows.append({"number": int(number), "state": "OPEN", "labels": [
        {"name": n} for n in ["fleet:queued", label] if n]})
json.dump(rows, open(sys.argv[1], "w"))
PY
}
reconcile() { "$FLEET_CLAIM" reconcile "$@" 2>&1; }
r16() { grep -F '[R16' <<< "$1" | sed 's/^ *//' || true; }
engine_r16() { r16 "$(reconcile --repo "$ENGINE")"; }
printf '[]' > "$STUB_DATA/prs.json"

echo "=== 1. one line per row, with the day count ==="
issues 500; snapshot 0
out=$(reconcile --repo "$ENGINE" --repo "$GAME")
assert_eq "$(r16 "$out")" "[R16 flag] $ENGINE issue#500: open, and merged PR #601 names it with Refs (merged 0 day(s) ago); check what that PR left
[R16 flag] $ENGINE issue#500: open, and merged PR #600 names it with Refs (merged 3 day(s) ago); check what that PR left
[R16 flag] $GAME issue#500: open, and merged PR #70 names it with Refs (merged 10 day(s) ago); check what that PR left" \
    "repository, issue, PR and whole days, per row"
assert_eq "$(r16 "$(reconcile --repo "$GAME")" | wc -l | tr -d ' ')" 1 "--repo bounds the report"

echo "=== 2. --apply changes nothing ==="
before=$(cat "$STUB_DATA/issues.json")
for _ in 1 2 3; do out=$(reconcile --apply --repo "$ENGINE" --repo "$GAME"); done
assert_eq "$(r16 "$out" | wc -l | tr -d ' ')" 3 "--apply still reports every row"
assert_eq "$(cat "$UNMODELLED")" "" "no GitHub call past the reads, so no write"
assert_eq "$(cat "$STUB_DATA/issues.json")" "$before" "the issue's state and labels read the same"
assert_eq "$(grep -c R16 "$PERSIST" || true)" 0 "past the drift threshold, no R16 key was counted"

echo "=== 3. a stale snapshot is skipped ==="
snapshot 700
assert_eq "$(engine_r16)" "" "no row from a snapshot older than the limit"

echo "=== 4. a master-red incident ==="
GREEN="[R16 flag] $ENGINE issue#800: green on master, not closed by a PR; check which merge fixed it"
MARKER="$FLEET_STATE_DIR/seen-hashes/master-ci.last-run"
ALERT="$FLEET_ALERTS_DIR/scout-master-ci-fleet-tests.yml"
alert() {  # <issue line>
    printf 'master CI red: fleet-tests.yml\nworkflow=fleet-tests.yml\nrun=1\n%s\n' "$1" > "$ALERT"
}
incident() { rm -f "$ALERT"; date +%s > "$MARKER"; issues 800:fleet:master-red; }
incident
assert_eq "$(engine_r16)" "$GREEN" "fresh watch, no alert: reported"
reconcile --apply --repo "$ENGINE" >/dev/null
assert_eq "$(cat "$UNMODELLED")" "" "--apply neither closes nor relabels it"
incident; alert "issue=801"
assert_eq "$(engine_r16)" "$GREEN" "an alert naming another incident does not hide it"
incident; alert "issue=800"
assert_eq "$(engine_r16)" "" "an alert names it: still red"
incident; printf 'torn write' > "$ALERT"
assert_eq "$(engine_r16)" "" "an unreadable alert: unknown, so silent"
incident; alert ""
assert_eq "$(engine_r16)" "" "an alert that names no incident could be this one"
incident; rm -f "$MARKER"
assert_eq "$(engine_r16)" "" "no watch on this host"
incident; echo $(( $(date +%s) - 86400 )) > "$MARKER"
assert_eq "$(engine_r16)" "" "a stale watch"
incident; issues 800
assert_eq "$(engine_r16)" "" "a queued issue without the incident label"

echo "=== 5. stub fidelity ==="
assert_eq "$(gh issue close 500 --repo "$ENGINE" >/dev/null 2>&1; echo $?)" 64 "the stub fails a write"

summarize "reconcile R16 merged refs"
