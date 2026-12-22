#!/usr/bin/env bash
# Tests for fleet-claim's check_model_tag gate (issue-based).
#
# The gate reads model affinity from GitHub issue labels (fleet:opus /
# fleet:sonnet) with a body **Model:** field fallback. These tests stub
# `gh issue view` to drive both resolution paths without a live GitHub
# round-trip.
#
# Covers:
#   - sonnet role rejects fleet:opus-labeled issue
#   - opus role accepts fleet:opus-labeled issue
#   - sonnet role accepts fleet:sonnet-labeled issue
#   - opus role rejects fleet:sonnet-labeled issue
#   - body **Model:** field is the fallback when no label is set
#   - FLEET_ROLE_MODEL unset/empty passes any task
#   - issue with neither label nor body field passes any role
#   - gh failure passes (soft-degrade contract)
#   - legacy T-NNN input is rejected with a migration hint
#   - garbage input rejected

set -euo pipefail

# This suite exercises cmd_claim against the real (possibly-stale) main clone but
# does not care about clone freshness — disable the freshness gate.
export FLEET_SKIP_CLONE_FRESHNESS=1

SCRIPT_DIR=$(cd "$(dirname "$0")/.." && pwd)
source "$(dirname "$0")/lib_preflight.sh"
FLEET_CLAIM="$SCRIPT_DIR/fleet-claim"

if [[ ! -x "$FLEET_CLAIM" ]]; then
    echo "test setup: fleet-claim not found at $FLEET_CLAIM" >&2
    exit 1
fi

PASS=0
FAIL=0
TMPROOT=""

cleanup() {
    [[ -n "$TMPROOT" && -d "$TMPROOT" ]] && rm -rf "$TMPROOT"
}
trap cleanup EXIT

assert_exit() {
    local actual_exit="$1" expected_exit="$2" msg="$3"
    if [[ "$actual_exit" -eq "$expected_exit" ]]; then
        PASS=$((PASS + 1))
        echo "  ok: $msg"
    else
        FAIL=$((FAIL + 1))
        echo "  FAIL: $msg"
        echo "        expected exit: $expected_exit"
        echo "        actual exit:   $actual_exit"
    fi
}

TMPROOT=$(mktemp -d)
source "$(dirname "$0")/lib_hermetic.sh"
hermetic_poison_gh_env "$TMPROOT"
export FLEET_CLAIMS_DIR="$TMPROOT/claims"
export FLEET_RESERVATIONS_DIR="$TMPROOT/reservations"
mkdir -p "$FLEET_CLAIMS_DIR" "$FLEET_RESERVATIONS_DIR"

# Stub `gh` so check_model_tag reads canned JSON instead of hitting
# GitHub. The stub dispatches on the issue number passed via
# `gh issue view <N>`, returning a fixture matching the test under test.
STUB_DIR="$TMPROOT/bin"
mkdir -p "$STUB_DIR"

cat >"$STUB_DIR/gh" <<'GHSTUB'
#!/usr/bin/env bash
# Minimal `gh` stub used by check_model_tag tests. Recognized invocations:
#   gh issue view <N> --repo ... --json state,labels,body
#   gh api repos/.../issues/<N>/labels --method POST -f labels[]=...
#       → emulate the cross-host fleet:claim-* lock acquire: echo the
#         requested label as a single-element JSON array so _acquire_label_on
#         sees it as the lex-min winner.
#   gh api repos/.../issues/<N>                       → author row.
#   gh issue edit ... (--add-label / --remove-label)  → no-op success.
if [[ "$1" == "api" && "$2" =~ ^repos/[^/]+/[^/]+/issues/[0-9]+$ ]]; then
    # The item's REST row, which names who opened it. STUB_AUTHOR replaces the
    # association; `null` leaves it out and `fail` fails the read.
    case "${STUB_AUTHOR:-OWNER}" in
        fail) exit 1 ;;
        null) echo '{"user":{"login":"someone","type":"User"}}' ;;
        *) echo '{"user":{"login":"someone","type":"User"},"author_association":"'"${STUB_AUTHOR:-OWNER}"'"}' ;;
    esac
    exit 0
fi
case "$1 $2" in
    "issue view")
        issue_num="$3"
        case "$issue_num" in
            1001)
                echo '{"state":"OPEN","labels":[{"name":"fleet:opus"},{"name":"fleet:queued"}],"body":""}'
                ;;
            1002)
                echo '{"state":"OPEN","labels":[{"name":"fleet:sonnet"},{"name":"fleet:queued"}],"body":""}'
                ;;
            1003)
                # JSON body has escaped newlines (\\n in printf → \n literal in stdout)
                printf '%s' '{"state":"OPEN","labels":[{"name":"fleet:queued"}],"body":"## Context\n\n**Model:** opus\n\nSome more text."}'
                ;;
            1004)
                printf '%s' '{"state":"OPEN","labels":[{"name":"fleet:queued"}],"body":"**Model:** sonnet (small fix)\n"}'
                ;;
            1005)
                echo '{"state":"OPEN","labels":[{"name":"fleet:queued"}],"body":"No model here."}'
                ;;
            1006)
                exit 1
                ;;
            1007)
                printf '%s' '{"state":"OPEN","labels":[{"name":"fleet:queued"}],"body":"**Model:** `sonnet`\n"}'
                ;;
            1008)
                printf '%s' '{"state":"OPEN","labels":[],"body":"**Model:** [fable]\n"}'
                ;;
            *)
                echo '{"state":"OPEN","labels":[],"body":""}'
                ;;
        esac
        exit 0
        ;;
    "api "*)
        # gh api repos/.../issues/<N>/labels --method POST -f "labels[]=X"
        # Extract the requested label from the -f arg and echo it back as
        # a single-element JSON array so the lex-min winner is us.
        label=""
        while [[ $# -gt 0 ]]; do
            case "$1" in
                -f) shift
                    case "$1" in
                        labels\[\]=*) label="${1#labels[]=}" ;;
                    esac
                    ;;
            esac
            shift || true
        done
        if [[ -n "$label" ]]; then
            printf '[{"name":"%s"}]\n' "$label"
        else
            printf '[[{"name":"%s"}]]\n' "${FLEET_CLAIM_CANDIDATE:-}"
        fi
        exit 0
        ;;
    "issue edit"|"label "*)
        exit 0
        ;;
esac
exit 0
GHSTUB
chmod +x "$STUB_DIR/gh"

export PATH="$STUB_DIR:$PATH"

release_quiet() {
    "$FLEET_CLAIM" release "$1" >/dev/null 2>&1 || true
}

# --- T1: sonnet rejects fleet:opus-labeled issue ----------------------------
echo "T1: sonnet role rejects fleet:opus-labeled issue"
actual=0; FLEET_ROLE_MODEL=sonnet "$FLEET_CLAIM" claim 1001 test-agent 2>/dev/null || actual=$?
assert_exit "$actual" 1 "sonnet rejects fleet:opus → exit 1"
release_quiet 1001

# --- T2: opus accepts fleet:opus-labeled issue ------------------------------
echo "T2: opus role accepts fleet:opus-labeled issue"
actual=0; FLEET_ROLE_MODEL=opus "$FLEET_CLAIM" claim 1001 test-agent 2>/dev/null || actual=$?
assert_exit "$actual" 0 "opus accepts fleet:opus → exit 0"
release_quiet 1001

# --- T3: sonnet accepts fleet:sonnet-labeled issue --------------------------
echo "T3: sonnet role accepts fleet:sonnet-labeled issue"
actual=0; FLEET_ROLE_MODEL=sonnet "$FLEET_CLAIM" claim 1002 test-agent 2>/dev/null || actual=$?
assert_exit "$actual" 0 "sonnet accepts fleet:sonnet → exit 0"
release_quiet 1002

# --- T4: opus rejects fleet:sonnet-labeled issue ----------------------------
echo "T4: opus role rejects fleet:sonnet-labeled issue"
actual=0; FLEET_ROLE_MODEL=opus "$FLEET_CLAIM" claim 1002 test-agent 2>/dev/null || actual=$?
assert_exit "$actual" 1 "opus rejects fleet:sonnet → exit 1"

# --- T5: body **Model:** opus fallback (sonnet role rejects) ----------------
echo "T5: sonnet role rejects body **Model:** opus fallback"
actual=0; FLEET_ROLE_MODEL=sonnet "$FLEET_CLAIM" claim 1003 test-agent 2>/dev/null || actual=$?
assert_exit "$actual" 1 "body **Model:** opus, sonnet role → exit 1"

# --- T6: body **Model:** sonnet (annotated) fallback ------------------------
echo "T6: opus role rejects body **Model:** sonnet (annotated)"
actual=0; FLEET_ROLE_MODEL=opus "$FLEET_CLAIM" claim 1004 test-agent 2>/dev/null || actual=$?
assert_exit "$actual" 1 "body **Model:** sonnet (annotated), opus role → exit 1"

# --- T7: FLEET_ROLE_MODEL unset passes any task -----------------------------
echo "T7: FLEET_ROLE_MODEL unset passes fleet:opus issue"
actual=0; env -u FLEET_ROLE_MODEL "$FLEET_CLAIM" claim 1001 test-agent 2>/dev/null || actual=$?
assert_exit "$actual" 0 "unset FLEET_ROLE_MODEL bypasses gate → exit 0"
release_quiet 1001

# --- T8: issue with neither label nor body field passes any role ------------
echo "T8: issue with neither label nor body field passes any role"
actual=0; FLEET_ROLE_MODEL=sonnet "$FLEET_CLAIM" claim 1005 test-agent 2>/dev/null || actual=$?
assert_exit "$actual" 0 "no signal → fall-through exit 0"
release_quiet 1005

# --- T9: gh failure soft-degrades to pass -----------------------------------
echo "T9: gh failure soft-degrades to pass"
actual=0; FLEET_ROLE_MODEL=sonnet "$FLEET_CLAIM" claim 1006 test-agent 2>/dev/null || actual=$?
assert_exit "$actual" 0 "gh failure → soft-pass exit 0"
release_quiet 1006

# --- T10: legacy T-NNN input rejected with migration hint -------------------
echo "T10: legacy T-NNN input rejected"
actual=0; "$FLEET_CLAIM" claim T-001 test-agent 2>/dev/null || actual=$?
assert_exit "$actual" 2 "T-NNN form → exit 2 (migration hint)"

# --- T11: non-numeric junk rejected -----------------------------------------
echo "T11: garbage input rejected"
actual=0; "$FLEET_CLAIM" claim "not-an-issue" test-agent 2>/dev/null || actual=$?
assert_exit "$actual" 2 "garbage input → exit 2"

# --- T12: decorated body fallback is resolved and gated --------------------
echo "T12: opus role rejects backticked body **Model:** sonnet"
actual=0; FLEET_ROLE_MODEL=opus "$FLEET_CLAIM" claim 1007 test-agent 2>/dev/null || actual=$?
assert_exit "$actual" 1 "backticked body **Model:** sonnet, opus role → exit 1"

# --- T13: reservation-role uses the same decorated-field reader ------------
echo "T13: reservation-role resolves a bracketed body model"
cat >"$FLEET_RESERVATIONS_DIR/test-agent.json" <<'JSON'
{"task_id":"1008","branch":"claude/1008-test"}
JSON
actual_role=$("$FLEET_CLAIM" reservation-role test-agent)
if [[ "$actual_role" == "worker" ]]; then
    PASS=$((PASS + 1))
    echo "  ok: bracketed body model maps reservation to worker"
else
    FAIL=$((FAIL + 1))
    echo "  FAIL: bracketed body model did not map reservation to worker"
    echo "        actual role: $actual_role"
fi

# --- T14: a body model counts only on a trusted account's issue ------------
echo "T14: body model of an issue no trusted account is known to have opened"
for author in NONE CONTRIBUTOR null fail; do
    actual=0
    err=$(STUB_AUTHOR=$author FLEET_ROLE_MODEL=opus "$FLEET_CLAIM" claim 1003 test-agent 2>&1 >/dev/null) || actual=$?
    assert_exit "$actual" 1 "author $author: body **Model:** opus, opus role → exit 1"
    assert_exit "$([[ "$err" == *"its text is not read"* ]]; echo $?)" 0 "author $author: the refusal names the author"
    release_quiet 1003
    actual_role=$(STUB_AUTHOR=$author "$FLEET_CLAIM" reservation-role test-agent 2>/dev/null)
    assert_exit "$([[ -z "$actual_role" ]]; echo $?)" 0 "author $author: body model maps no reservation"
done
for author in OWNER MEMBER COLLABORATOR; do
    actual=0; STUB_AUTHOR=$author FLEET_ROLE_MODEL=opus "$FLEET_CLAIM" claim 1003 test-agent 2>/dev/null || actual=$?
    assert_exit "$actual" 0 "author $author: body **Model:** opus, opus role → exit 0"
    release_quiet 1003
done

# --- T15: a class label needs no word from the body ------------------------
echo "T15: a labeled issue with an empty body reads no author"
actual=0; STUB_AUTHOR=fail FLEET_ROLE_MODEL=opus "$FLEET_CLAIM" claim 1001 test-agent 2>/dev/null || actual=$?
assert_exit "$actual" 0 "label class, unreadable author → exit 0"
release_quiet 1001

echo ""
echo "PASS: $PASS  FAIL: $FAIL"
[[ "$FAIL" -eq 0 ]]
