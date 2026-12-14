#!/usr/bin/env bash
# Tests for reconcile's handling of a host-pinned PR that has feedback owing.
#
# A host pin (`fleet:needs-gl-host` / `fleet:needs-macos-host`) refuses every
# host it does not name at dispatch and at amending-claim. The verdict edges
# drop it when they add a tier; R14 covers a tier applied by hand or by a raw
# label edit, removing the pin only when the newest tier `labeled` event is
# strictly newer than the pin's. A pin stamped after the review is the state a
# pane leaves when the residual is host-only, so a tie, a newer pin, or any
# unreadable event keeps it.
#
# R2 names the pin when it is what keeps a claimless feedback PR off this host.
#
# Covers:
#   - R14 positive fire: report carries the finding, --apply removes the pin
#     (GL pin under human:needs-fix; macOS pin under fleet:needs-fix)
#   - R14 keeps: newer pin, tie, unreadable pin event, unreadable tier event,
#     one of two tiers unreadable
#   - R14 never fires: fleet:amending-* present, a design/infra park, both
#     pins, a pin with no tier
#   - R2 names the pin on a claimless pinned feedback PR, not on an unpinned one
#
# `gh` is stubbed: the label surfaces are canned JSON and the events endpoint
# answers from a per-arm label→timestamp table.

set -euo pipefail

SCRIPT_DIR=$(cd "$(dirname "$0")/.." && pwd)
source "$(dirname "$0")/lib_preflight.sh"
source "$(dirname "$0")/lib_assert.sh"
FLEET_CLAIM="$SCRIPT_DIR/fleet-claim"

if [[ ! -x "$FLEET_CLAIM" ]]; then
    echo "SKIP: fleet-claim not found at $FLEET_CLAIM" >&2
    exit 3
fi

TMPROOT=""
cleanup() { [[ -n "$TMPROOT" && -d "$TMPROOT" ]] && rm -rf "$TMPROOT"; }
trap cleanup EXIT

TMPROOT=$(mktemp -d)
source "$(dirname "$0")/lib_hermetic.sh"
hermetic_poison_gh_env "$TMPROOT"
export FLEET_CLAIMS_DIR="$TMPROOT/claims"
export FLEET_RESERVATIONS_DIR="$TMPROOT/reservations"
export FLEET_STATE_DIR="$TMPROOT/state"
export FLEET_ORPHANS_DIR="$TMPROOT/orphans"
export FLEET_HEARTBEATS_DIR="$TMPROOT/heartbeats"
export FLEET_AMEND_SNAPSHOTS_DIR="$TMPROOT/amend-snapshots"
export FLEET_TEST_HOST="mac"
export FLEET_CLAIM_STALE_SECS=1800
export FLEET_RECONCILE_DRIFT_TICKS=3

REPORT="$FLEET_STATE_DIR/drift-report.json"

export ISSUES_JSON="$TMPROOT/issues.json"
export PRS_JSON="$TMPROOT/prs.json"
export EVENTS_TABLE="$TMPROOT/events.tsv"
export EDIT_LOG="$TMPROOT/edit.log"
STUB_DIR="$TMPROOT/bin"
mkdir -p "$STUB_DIR"
cat > "$STUB_DIR/gh" <<'GHSTUB'
#!/usr/bin/env bash
case "$1" in
    issue)
        case "$2" in
            list)
                if printf '%s ' "$@" | grep -q 'fleet:state-drift'; then
                    exit 0
                fi
                cat "$ISSUES_JSON"; exit 0 ;;
            edit)
                printf '%s\n' "$*" >> "$EDIT_LOG"
                exit 0 ;;
            view)
                echo "gh stub: unmodelled 'issue view': $*" >&2
                exit 64 ;;
            *) exit 0 ;;
        esac ;;
    pr)
        case "$2" in
            list) cat "$PRS_JSON"; exit 0 ;;
            *) exit 0 ;;
        esac ;;
    api)
        # label_added_epoch passes the label through the environment and
        # reads the created_at lines the --jq filter selects.
        if printf '%s ' "$@" | grep -q '/events'; then
            awk -F'\t' -v l="${FLEET_LABEL_NAME:-}" '$1 == l { print $2 }' "$EVENTS_TABLE"
        fi
        exit 0 ;;
    repo)  exit 1 ;;
    *)     exit 0 ;;
esac
GHSTUB
chmod +x "$STUB_DIR/gh"
export PATH="$STUB_DIR:$PATH"

run_reconcile() { "$FLEET_CLAIM" reconcile "$@" --repo jakildev/IrredenEngine >/dev/null 2>&1; }

# reset_arm <pr-labels> [<label> <timestamp>]...
#   PR 850 (claude/800-*) carries <pr-labels>; issue 800 is queued with no
#   claim. Each label/timestamp pair is one `labeled` event on PR 850.
reset_arm() {
    local pr_labels="$1"; shift
    rm -rf "$FLEET_CLAIMS_DIR" "$FLEET_RESERVATIONS_DIR" "$FLEET_STATE_DIR" \
        "$FLEET_ORPHANS_DIR" "$FLEET_AMEND_SNAPSHOTS_DIR"
    mkdir -p "$FLEET_CLAIMS_DIR" "$FLEET_RESERVATIONS_DIR" "$FLEET_STATE_DIR/dispatch"
    : > "$EDIT_LOG"
    : > "$EVENTS_TABLE"
    while [[ $# -ge 2 ]]; do
        printf '%s\t%s\n' "$1" "$2" >> "$EVENTS_TABLE"
        shift 2
    done
    python3 - "$ISSUES_JSON" "$PRS_JSON" "$pr_labels" <<'PY'
import sys, json
issues_path, prs_path, pr_labels = sys.argv[1:4]
json.dump([{"number": 800, "state": "OPEN",
            "labels": [{"name": "fleet:queued"}]}], open(issues_path, "w"))
json.dump([{"number": 850, "headRefName": "claude/800-pinned-review",
            "body": "Closes #800",
            "labels": [{"name": l} for l in pr_labels.split()]}], open(prs_path, "w"))
PY
}

# finding_field <rule> <field>: the field of the report's finding for PR 850.
finding_field() {
    python3 - "$REPORT" "$1" "$2" <<'PY'
import sys, json
r = json.load(open(sys.argv[1]))
for f in r["findings"]:
    if f["rule"] == sys.argv[2] and f["target"] == 850:
        v = f.get(sys.argv[3])
        print(json.dumps(v) if isinstance(v, (dict, list)) else v)
        break
PY
}

pin_removals() {  # <pin>
    grep -c -- "^issue edit 850 .*--remove-label $1\$" "$EDIT_LOG" 2>/dev/null || true
}

assert_r14_fires_and_removes() {  # <what> <pin>
    local what="$1" pin="$2"
    run_reconcile
    assert_contains "$(finding_field R14 action)" "$pin" "$what: report carries R14 naming $pin"
    assert_contains "$(finding_field R14 apply)" "drop_stale_host_pin" "$what: R14 carries its apply action"
    assert_eq "$(pin_removals "$pin")" "0" "$what: report-only removes nothing"
    run_reconcile --apply
    assert_eq "$(pin_removals "$pin")" "1" "$what: --apply removes $pin once"
}

assert_r14_keeps() {  # <what> <pin>
    local what="$1" pin="$2"
    run_reconcile --apply
    assert_contains "$(finding_field R14 action)" "$pin" "$what: R14 still reports the candidate"
    assert_eq "$(pin_removals "$pin")" "0" "$what: --apply keeps $pin"
}

assert_r14_silent() {  # <what>
    local what="$1"
    run_reconcile --apply
    assert_eq "$(finding_field R14 rule)" "" "$what: no R14 finding"
    assert_eq "$(grep -c -- '--remove-label fleet:needs-' "$EDIT_LOG" 2>/dev/null || true)" "0" \
        "$what: no pin removed"
}

GL=fleet:needs-gl-host
MAC=fleet:needs-macos-host
T1=2026-12-12T01:00:00Z
T2=2026-12-12T02:00:00Z

echo "=== R14 fire: human:needs-fix applied after the GL pin ==="
reset_arm "$GL human:needs-fix" "$GL" "$T1" human:needs-fix "$T2"
assert_r14_fires_and_removes "GL pin, later human:needs-fix" "$GL"

echo "=== R14 fire: a raw fleet:needs-fix applied after the macOS pin ==="
reset_arm "$MAC fleet:needs-fix" "$MAC" "$T1" fleet:needs-fix "$T2"
assert_r14_fires_and_removes "macOS pin, later fleet:needs-fix" "$MAC"

echo "=== R14 fire: the pin re-added earlier than the last tier re-add ==="
reset_arm "$GL human:blocker" "$GL" "$T1" human:blocker 2026-12-12T00:30:00Z human:blocker "$T2"
assert_r14_fires_and_removes "newest tier event counts" "$GL"

echo "=== R14 keep: the pin was stamped after the review ==="
reset_arm "$GL human:needs-fix" human:needs-fix "$T1" "$GL" "$T2"
assert_r14_keeps "newer pin" "$GL"

echo "=== R14 keep: timestamps tie ==="
reset_arm "$GL human:needs-fix" "$GL" "$T2" human:needs-fix "$T2"
assert_r14_keeps "tie" "$GL"

echo "=== R14 keep: the pin's event is unreadable, the tier's is not ==="
reset_arm "$GL human:needs-fix" human:needs-fix "$T2"
assert_r14_keeps "unreadable pin event" "$GL"

echo "=== R14 keep: the tier's event is unreadable ==="
reset_arm "$GL human:needs-fix" "$GL" "$T1"
assert_r14_keeps "unreadable tier event" "$GL"

echo "=== R14 keep: one of two tiers is unreadable ==="
reset_arm "$GL fleet:has-nits human:needs-fix" "$GL" "$T1" human:needs-fix "$T2"
assert_r14_keeps "one tier unreadable" "$GL"

echo "=== R14 silent: an amend claim is in flight ==="
reset_arm "$GL human:needs-fix fleet:amending-linux-pool-2" "$GL" "$T1" human:needs-fix "$T2"
assert_r14_silent "fleet:amending-* present"

echo "=== R14 silent: parked PRs ==="
for park in fleet:design-blocked fleet:design-proposed fleet:awaiting-infra; do
    reset_arm "$GL human:needs-fix $park" "$GL" "$T1" human:needs-fix "$T2"
    assert_r14_silent "$park"
done

echo "=== R14 silent: both pins (refused everywhere on purpose) ==="
reset_arm "$GL $MAC human:needs-fix" "$GL" "$T1" "$MAC" "$T1" human:needs-fix "$T2"
assert_r14_silent "both pins"

echo "=== R14 silent: a pin with no tier ==="
reset_arm "$GL fleet:changes-made" "$GL" "$T1"
assert_r14_silent "no tier"

echo "=== R2 names the pin on a claimless pinned feedback PR ==="
reset_arm "$GL fleet:needs-fix" fleet:needs-fix "$T1" "$GL" "$T2"
run_reconcile
r2=$(finding_field R2 action)
assert_contains "$r2" "open feedback PR for #800" "pinned feedback PR is flagged by R2"
assert_contains "$r2" "pinned by $GL" "R2 names the GL pin"
assert_contains "$r2" "linux/windows" "R2 names the hosts the pin admits"
assert_contains "$r2" "this host: mac" "R2 names this host"

reset_arm "$MAC fleet:needs-fix" fleet:needs-fix "$T1" "$MAC" "$T2"
run_reconcile
assert_contains "$(finding_field R2 action)" "pinned by $MAC, which admits only mac" "R2 names the macOS pin"

echo "=== R2 says nothing about a pin on an unpinned feedback PR ==="
reset_arm "fleet:needs-fix" fleet:needs-fix "$T1"
run_reconcile
r2=$(finding_field R2 action)
assert_contains "$r2" "open feedback PR for #800" "unpinned feedback PR is flagged by R2"
assert_absent "$r2" "pinned by" "unpinned R2 action names no pin"

summarize "reconcile host-pin tests"
