#!/usr/bin/env bash
# Tests for `fleet-claim decline <kind> <N> [<agent>] --reason "<why>"` — the
# honest exit for a dispatch target the iteration cannot work
# (docs/agents/FLEET-RUNTIME.md § The dispatch target). Pins:
#
#   - the `declined:` comment grammar, round-tripped through its reader
#     (fleet_completion.py assess -> `declined`), not just string-matched;
#   - the release routed through FLEET_TARGET_RELEASE — the same kind table
#     the dispatcher claimed with — for every kind;
#   - the argument gates, the agent default (the cwd basename — the pane's
#     worktree), the game namespace, and that a failed comment still
#     releases (a labelled target over a readable record beats a silent one).
#
# The release commands themselves are covered by their own suites; here they
# are overridden to log the routing, EXCEPT T10, which runs the real
# `cmd_release` (task/stack) as an external process — a stub can't reject an
# argument shape it never checks. gh is a function stub for the
# sourced-library tests; T10 supplies its own `gh` binary on PATH for the
# external-process run.

set -euo pipefail

SCRIPT_DIR=$(cd "$(dirname "$0")/.." && pwd)
# shellcheck source=lib_assert.sh
source "$SCRIPT_DIR/tests/lib_assert.sh"
FLEET_CLAIM="$SCRIPT_DIR/fleet-claim"

# `fleet-claim decline` reads these values to describe the caller. This suite's
# unknown-role fallback case cannot distinguish an intentionally unknown caller
# from a fleet iteration that exported its own role, so keep the harness clean.
unset FLEET_ROLE FLEET_ROLE_MODEL

if [[ ! -x "$FLEET_CLAIM" ]]; then
    echo "test setup: fleet-claim not found at $FLEET_CLAIM" >&2
    exit 1
fi

TMPROOT=$(mktemp -d)
source "$(dirname "$0")/lib_hermetic.sh"
hermetic_poison_gh_env "$TMPROOT"
trap 'rm -rf "$TMPROOT"' EXIT
export FLEET_STATE_DIR="$TMPROOT/state"
export FLEET_CLAIMS_DIR="$TMPROOT/claims"
export FLEET_ORPHANS_DIR="$TMPROOT/orphans"
mkdir -p "$FLEET_CLAIMS_DIR"
export FLEET_TEST_HOST="mac"
export FLEET_CLAIM_NO_SLEEP=1
cat > "$TMPROOT/repos.json" <<'JSON'
{"engine":"jakildev/IrredenEngine","other":"secret/FakeRepo"}
JSON
export FLEET_PUBLIC_TEXT_REPO_MAP="$TMPROOT/repos.json"
GH_LOG="$TMPROOT/gh.log"
REL_LOG="$TMPROOT/release.log"

set --
FLEET_CLAIM_LIB=1 source "$FLEET_CLAIM"

STUB_COMMENT_FAIL=0
STUB_PR_STATE=MERGED
gh() {
    printf '%s\n' "$*" >> "$GH_LOG"
    case "$*" in
        *"/comments -f body="*) (( STUB_COMMENT_FAIL )) && return 1; return 0 ;;
        "pr view "*) printf '%s\n' "$STUB_PR_STATE"; return 0 ;;
    esac
    return 0
}
cmd_release()           { printf 'release %s\n' "$*" >> "$REL_LOG"; }
cmd_amending_release()  { printf 'amending-release %s\n' "$*" >> "$REL_LOG"; }
cmd_resolving_release() { printf 'resolving-release %s\n' "$*" >> "$REL_LOG"; }
cmd_planning_release()  { printf 'planning-release %s\n' "$*" >> "$REL_LOG"; }
cmd_review_release()    { printf 'review-release %s\n' "$*" >> "$REL_LOG"; }

reset_state() { : > "$GH_LOG"; : > "$REL_LOG"; REPO_NS=""; }
decline() {  # runs cmd_decline, echoes its exit status; stdout/stderr to $TMPROOT/out
    local rc=0
    cmd_decline "$@" > "$TMPROOT/out" 2>&1 || rc=$?
    printf '%s\n' "$rc"
}

echo "T1: argument gates — unknown kind, bad number, missing reason, unknown flag"
reset_state
assert_eq "$(decline bogus 42 pool-3 --reason x)" "2" "unknown kind exits 2"
assert_eq "$(decline task abc pool-3 --reason x)" "2" "non-numeric target exits 2"
assert_eq "$(decline task 42 pool-3)" "2" "missing --reason exits 2"
assert_eq "$(decline task 42 pool-3 --reason)" "2" "missing --reason value exits 2"
assert_eq "$(decline task 42 pool-3 --reason x --delivered-by)" "2" \
    "missing --delivered-by value exits 2"
assert_eq "$(decline task 42 pool-3 --reason x --delivered-by=)" "2" \
    "empty --delivered-by= exits 2"
assert_eq "$(decline task 42 pool-3 --bogus)" "2" "unknown flag exits 2"
assert_eq "$(cat "$GH_LOG" "$REL_LOG")" "" "a refused decline posts nothing and releases nothing"

echo "T2: a task decline posts the record first, then releases"
reset_state
assert_eq "$(FLEET_ROLE=worker FLEET_ROLE_MODEL=opus decline task 42 pool-3 --reason "needs a mac host")" "0" \
    "decline exits 0"
assert_eq "$(cat "$GH_LOG")" \
    "api repos/jakildev/IrredenEngine/issues/42/comments -f body=declined: worker/opus @mac-pool-3 needs a mac host" \
    "one gh call: the declined: comment, in the grammar fleet_completion reads"
assert_eq "$(cat "$REL_LOG")" "release 42" "task kind releases via cmd_release, agent dropped"
assert_contains "$(cat "$TMPROOT/out")" "declined: task#42 (worker/opus @mac-pool-3): needs a mac host" \
    "stdout names the target, who, and why"

echo "T3: the posted comment round-trips through the reader"
body=$(sed -n 's/.*-f body=//p' "$GH_LOG" | head -n 1)
printf '["fleet:claim-mac-pool-3"]\n' > "$TMPROOT/labels.json"
printf '[{"created_at":"2026-09-06T17:26:19Z","user":{"login":"jakildev","type":"User"},"body":"%s"}]\n' "$body" > "$TMPROOT/comments.json"
verdict=$(python3 "$SCRIPT_DIR/fleet_completion.py" assess --claim-label fleet:claim-mac-pool-3 \
    --host-agent mac-pool-3 --since 0 --issue-json "$TMPROOT/labels.json" \
    --comments-json "$TMPROOT/comments.json" | cut -f1 | tr -d '\r' || true)
assert_eq "$verdict" "declined" "fleet_completion.py reads the posted comment as a decline"

echo "T3b: explicit markers are posted and reserved from raw reasons"
reset_state
assert_eq "$(decline task 42 pool-3 --reason "item contract is wrong" --objection)" "0" \
    "objection decline exits 0"
assert_contains "$(cat "$GH_LOG")" "[objection] item contract is wrong" \
    "objection marker follows the agent"
assert_eq "$(cat "$REL_LOG")" "release 42" "objection releases the task claim"

reset_state
assert_eq "$(decline task 42 pool-3 --reason "already shipped" --delivered-by 77)" "0" \
    "delivered decline exits 0"
assert_contains "$(cat "$GH_LOG")" "pr view 77 --repo jakildev/IrredenEngine --json state --jq .state" \
    "delivered PR state is verified"
assert_contains "$(cat "$GH_LOG")" "[delivered-by #77] already shipped" \
    "delivered marker names the verified PR"
assert_eq "$(cat "$REL_LOG")" "release 42" "delivered decline releases the task claim"

reset_state
assert_eq "$(decline task 42 pool-3 --reason "already shipped" --objection --delivered-by 77)" "0" \
    "combined flags are accepted"
assert_contains "$(cat "$GH_LOG")" "[delivered-by #77] already shipped" \
    "delivered marker wins when both flags are passed"
assert_absent "$(cat "$GH_LOG")" "[objection]" "combined flags emit one marker"

for reserved in "[objection] synthetic" "[delivered-by #77] synthetic"; do
    reset_state
    assert_eq "$(decline task 42 pool-3 --reason "$reserved")" "2" \
        "raw reason cannot synthesize marker: $reserved"
    assert_eq "$(cat "$GH_LOG" "$REL_LOG")" "" "reserved prefix posts and releases nothing"
done

echo "T3c: delivered marker refuses PR targets and unmerged evidence"
reset_state
assert_eq "$(decline feedback 42 pool-3 --reason "already shipped" --delivered-by 77)" "2" \
    "PR target kind rejects --delivered-by"
assert_eq "$(cat "$GH_LOG" "$REL_LOG")" "" "wrong target kind changes nothing"
reset_state
STUB_PR_STATE=OPEN
assert_eq "$(decline task 42 pool-3 --reason "already shipped" --delivered-by 77)" "2" \
    "unmerged PR is refused"
STUB_PR_STATE=MERGED
assert_contains "$(cat "$GH_LOG")" "pr view 77" "unmerged evidence was queried"
assert_absent "$(cat "$GH_LOG")" "/comments" "unmerged evidence posts no comment"
assert_eq "$(cat "$REL_LOG")" "" "unmerged evidence keeps the claim held"

echo "T4: the game namespace posts to the game repo"
reset_state
REPO_NS=game
assert_eq "$(decline feedback 7 pool-3 --reason "no")" "0" "game decline exits 0"
assert_contains "$(cat "$GH_LOG")" "api repos/jakildev/irreden/issues/7/comments -f body=declined: " \
    "comment posted on the game repo"
assert_eq "$(cat "$REL_LOG")" "amending-release 7 pool-3" "feedback releases via amending-release under the agent"
REPO_NS=""

echo "T4b: public-target private text is refused before comment or release"
reset_state
assert_eq "$(decline task 42 pool-3 --reason "see secret/FakeRepo")" "1" \
    "engine decline with a foreign slug is refused"
assert_eq "$(cat "$GH_LOG" "$REL_LOG")" "" "refusal writes no comment and changes no claim"
assert_contains "$(cat "$TMPROOT/out")" "foreign-repository line 1" \
    "refusal names the class and line"
reset_state
assert_eq "$(decline task 42 pool-3 --reason "see jakildev/IrredenEngine#12")" "0" \
    "engine decline with its own slug posts"
assert_contains "$(cat "$GH_LOG")" "jakildev/IrredenEngine#12" \
    "engine-slug reason reaches the engine comment"
assert_eq "$(cat "$REL_LOG")" "release 42" \
    "engine-slug reason releases the claim"
REPO_NS=game
assert_eq "$(decline task 42 pool-3 --reason "see secret/FakeRepo")" "0" \
    "the same text is allowed on the non-public namespace"
assert_contains "$(cat "$GH_LOG")" "secret/FakeRepo" "non-public comment posts"
REPO_NS=""

echo "T5: every kind releases through FLEET_TARGET_RELEASE"
for pair in "stack:release 9" "conflict:resolving-release 9 pool-3" "plan:planning-release 9 pool-3" \
            "review:review-release 9 pool-3" "planreview:review-release 9 pool-3" "smoke:review-release 9 pool-3"; do
    kind="${pair%%:*}"; expected="${pair#*:}"
    reset_state
    assert_eq "$(decline "$kind" 9 pool-3 --reason r)" "0" "$kind decline exits 0"
    assert_eq "$(cat "$REL_LOG")" "$expected" "$kind -> $expected"
done

echo "T6: a failed comment warns but still releases"
reset_state
STUB_COMMENT_FAIL=1
assert_eq "$(decline task 42 pool-3 --reason "x")" "0" "decline exits 0 despite the failed comment"
STUB_COMMENT_FAIL=0
assert_contains "$(cat "$TMPROOT/out")" "WARN could not post the declined: comment" "warned"
assert_eq "$(cat "$REL_LOG")" "release 42" "still released, agent dropped"

echo "T7: agent defaults to the cwd basename; --reason= form accepted"
reset_state
assert_eq "$(unset FLEET_ROLE FLEET_ROLE_MODEL; decline task 42 --reason="inline form")" "0" \
    "agent-less decline exits 0"
assert_contains "$(cat "$GH_LOG")" "body=declined: unknown/unknown @mac-$(basename "$PWD") inline form" \
    "unknown role/class spelled out, agent = cwd basename, reason from --reason="

echo "T8: the CLI arm gates its arguments before dispatching"
rc=0; "$FLEET_CLAIM" decline task >/dev/null 2>&1 || rc=$?
assert_eq "$rc" "2" "decline with no number exits 2"
rc=0; "$FLEET_CLAIM" decline >/dev/null 2>&1 || rc=$?
assert_eq "$rc" "2" "bare decline exits 2"

echo "T10: task/stack decline against the REAL cmd_release (not the T1-T8 stub)"
GH_STUB_DIR="$TMPROOT/bin"
mkdir -p "$GH_STUB_DIR"
cat > "$GH_STUB_DIR/gh" <<'GHSTUB'
#!/usr/bin/env bash
case "$1" in
    pr) [[ "$2" == "list" ]] && echo "[]" ;;
esac
exit 0
GHSTUB
chmod +x "$GH_STUB_DIR/gh"
export FLEET_RESERVATIONS_DIR="$TMPROOT/reservations"

make_real_claim() {
    mkdir -p "$FLEET_CLAIMS_DIR/$1"
    printf '%s\n' "$2" > "$FLEET_CLAIMS_DIR/$1/owner"
}

for kind in task stack; do
    make_real_claim 555 pool-3
    rc=0
    real_out=$(PATH="$GH_STUB_DIR:$PATH" "$FLEET_CLAIM" decline "$kind" 555 pool-3 --reason "real release check" 2>&1) || rc=$?
    assert_eq "$rc" "0" "$kind decline exits 0 against the real cmd_release"
    assert_absent "$real_out" "unknown flag" "$kind decline: cmd_release does not reject the agent arg"
    [[ ! -d "$FLEET_CLAIMS_DIR/555" ]] \
        && ok "$kind decline released the real FS claim" \
        || bad "$kind decline left the FS claim standing"
    check_rc=0
    PATH="$GH_STUB_DIR:$PATH" "$FLEET_CLAIM" check 555 >/dev/null 2>&1 || check_rc=$?
    assert_eq "$check_rc" "0" "$kind: fleet-claim check reports free after decline"
done

if [[ -z "${FLEET_TEST_SELFCHECK:-}" ]]; then
    echo "T9: suite is hermetic against ambient fleet role variables"
    if ! FLEET_TEST_SELFCHECK=1 FLEET_ROLE=worker FLEET_ROLE_MODEL=opus \
        bash "$0" >"$TMPROOT/selfcheck.log" 2>&1; then
        cat "$TMPROOT/selfcheck.log" >&2
        exit 1
    fi
fi

if [[ -z "${FLEET_TEST_SELFCHECK:-}" ]]; then
echo "T11: live waits and shared immutable comments"
export PATH="$GH_STUB_DIR:$PATH" WAIT_DB="$TMPROOT/waits" FLEET_ROLE=worker FLEET_ROLE_MODEL=opus
mkdir "$WAIT_DB"
cat > "$GH_STUB_DIR/gh" <<'GHSTUB'
#!/usr/bin/env bash
set -eu
db="$WAIT_DB"
case "$*" in
    "api repos/"*"/pulls/"*)
        [[ -z "${NO_HEAD:-}" ]] || exit 1
        jq -cn --arg sha "$SHA" --argjson merge "${MERGEABLE:-true}" \
            '{head:{sha:$sha},labels:[],mergeable:$merge}' ;;
    "api repos/"*"/actions/runs/"*) echo "{\"status\":\"${RUN_STATUS:-queued}\"}" ;;
    "api repos/"*"/comments?per_page=100 --paginate")
        [[ -z "${FAIL_THREAD:-}" ]] || exit 1
        if [[ -n "${RACE:-}" && ! -e "$db/read-$RACE" ]]; then
            touch "$db/read-$RACE"
            for ((i=0; i<200; i++)); do
                [[ -e "$db/read-1" && -e "$db/read-2" ]] && break
                sleep .02
            done
            echo '[]'
        else
            shopt -s nullglob
            jq -s . "$db"/*.row </dev/null
        fi ;;
    "api repos/"*"/comments -f body="*)
        id=$$
        jq -cn --argjson id "$id" --arg body "${4#body=}" --arg date "$(date -u +%FT%TZ)" \
            '{id:$id,body:$body,user:{login:"jakildev"},created_at:$date}' > "$db/$id.tmp"
        mv "$db/$id.tmp" "$db/$id.row"
        echo post >> "$db/posts" ;;
    "api repos/"*"/issues/comments/"*" -X DELETE") rm -f "$db/${2##*/}.row" ;;
    "api repos/"*"/issues/"*) echo '{"labels":[]}' ;;
    *) exit 99 ;;
esac
GHSTUB
export SHA=aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa
reset_state
printf 'stackable_pr=77\n' > "$FLEET_CLAIMS_DIR/42.meta"
for flags in '--wait-head bbbbbbb' '--wait-head=' '--wait-run=' '--wait-head' '--wait-run' \
             '--wait-run 9 --objection' '--wait-run 9 --wait-head aaaaaaa' '--wait-run 9 --delivered-by 77'; do
    assert_eq "$(decline stack 42 pool-3 --reason x $flags)" 2 "reject $flags"
done
assert_eq "$(RUN_STATUS=completed decline stack 42 pool-3 --reason x --wait-run 9)" 2 "completed run"
assert_eq "$(NO_HEAD=1 decline stack 42 pool-3 --reason x --wait-head aaaaaaa)" 2 "failed read"
assert_eq "$(decline task 42 pool-3 --reason x --wait-head aaaaaaa)" 2 "task has no head"
assert_eq "$(FAIL_THREAD=1 decline stack 42 pool-3 --reason x --wait-head aaaaaaa)" 2 "no blind post"
assert_eq "$(cat "$REL_LOG")" "" "all refused waits retain claim"
[[ ! -f "$WAIT_DB/posts" ]] && ok "no posts" || bad "unexpected post"
assert_eq "$(decline stack 42 pool-3 --reason retry --wait-head=aaaaaaa)" 0 "stack wait"
rows() { cat "$WAIT_DB"/*.row 2>/dev/null || true; }
assert_contains "$(rows)" "$SHA" "full head"
assert_contains "$(rows)" 'stack:engine:42:77' "claim base"
assert_eq "$(decline stack 42 pool-3 --reason again --wait-head aaaaaaa)" 0 "repeat succeeds"
assert_eq "$(cat "$WAIT_DB/posts" 2>/dev/null || true)" post "one post per condition"
assert_eq "$(decline task 42 pool-3 --reason run --wait-run=9)" 0 "queued run"
assert_contains "$(rows)" '[wait-run 9]' "run recorded"
reset_state
export FLEET_ROLE=merger
MERGEABLE=false decline merge 77 pool-3 --reason temporary >/dev/null
assert_contains "$(cat "$GH_LOG")" "temporary" "conflicting stays plain"
rm -f "$WAIT_DB"/*.row "$WAIT_DB/posts"
writers=()
for host in 1 2; do
    RACE=$host FLEET_STATE_DIR="$TMPROOT/host$host" cmd_decline merge 77 pool-3 --reason ready &
    writers+=("$!")
done
for pid in "${writers[@]}"; do
    if wait "$pid"; then ok "writer confirmed"; else bad "writer failed"; fi
done
assert_eq "$(grep -c post "$WAIT_DB/posts" || true)" 2 "both writers posted"
assert_eq "$(rows | grep -c wait-head || true)" 1 "oldest record survives"
for host in 1 2; do
    [[ -f "$TMPROOT/host$host/wait-receipts/merge-engine-77-mac-pool-3.json" ]] \
        && ok "receipt on host $host" || bad "missing receipt on host $host"
done
export SHA=bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb
assert_eq "$(decline merge 77 pool-3 --reason ready)" 0 "new head"
assert_contains "$(rows)" "$SHA" "new condition posted"

fi
summarize "fleet-claim decline tests"
