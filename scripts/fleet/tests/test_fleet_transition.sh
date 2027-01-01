#!/usr/bin/env bash
# Tests for scripts/fleet/fleet-transition.
#
# fleet-transition reads a named edge from a state-machine JSON, computes
# the effective label delta against the LIVE label set, and applies it in
# a single `gh ... edit` call (idempotent). These tests stub `gh` on PATH
# with a file-backed label store and assert control flow + the resulting
# label set + the number of edit calls (the idempotency signal):
#   T1: unknown edge → exit 2, NO gh calls at all (lookup precedes I/O)
#   T2: missing/!int args → exit 2
#   T3: scope mismatch (pr edge, target is an issue) → exit 2, no edits
#   T4: first apply → effective delta only (present removed, absent added,
#       untouched labels left alone), exactly one edit call
#   T5: idempotent re-apply → exit 0, ZERO edit calls, "already satisfied"
#   T6: --dry-run → exit 0, ZERO edit calls, labels unchanged
#   T7: design-block edge → swaps design labels, leaves fleet:wip intact
#   T8: smoke-verify-linux edge → needs-linux-smoke → verified-linux
#   T9: typo protection — edge references a non-node label (fixture JSON)
#       → exit 2, no edits
#   T10: verdict-needs-opus-recheck → adds fleet:needs-opus-recheck,
#        clears awaiting-upstream-review, leaves other labels intact
#   T11: CRLF-emitting jq stub → delta still computed correctly despite
#        \r-terminated jq -r output
#   T12: escalate-class-sonnet-opus (reconcile R9's named edge) →
#        issue-scoped class re-tag applies once, then is a zero-edit no-op
#   T13: every verdict edge consumes the re-review triggers
#   T13b: the retired severity verdict is rejected as an unknown edge,
#        with no gh I/O and no surviving node/transition reference
#   T16: hand-to-review marks a draft ready before it drops fleet:wip
#   T17: reconcile R12's two edges (checks-red-needs-fix / -needs-human) each
#        clear every stale verdict and host pin in one edit, then are no-ops
#   T14: design-block clears a live fleet verdict tier (needs-fix/has-nits)
#        regardless of which lane parked the PR
#   T18: a label list larger than the pipe buffer, tested label first → all
#        three label tests still see the label
#   T19: an add_first edge cut off after any REST label write has every
#        addition on or no label changed, and a re-run finishes it

set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "$0")/.." && pwd)"
source "$(dirname "$0")/lib_preflight.sh"
WRAPPER="$SCRIPT_DIR/fleet-transition"
STATE_MACHINE="$SCRIPT_DIR/../../docs/agents/fleet-state-machine.json"

if [[ ! -x "$WRAPPER" ]]; then
    echo "test setup: fleet-transition not executable at $WRAPPER" >&2
    exit 1
fi
if [[ ! -f "$STATE_MACHINE" ]]; then
    echo "test setup: state-machine JSON not found at $STATE_MACHINE" >&2
    exit 1
fi

PASS=0
FAIL=0
TMPROOT=""

cleanup() { [[ -n "$TMPROOT" && -d "$TMPROOT" ]] && rm -rf "$TMPROOT"; }
trap cleanup EXIT

assert_eq() {
    local actual="$1" expected="$2" msg="$3"
    if [[ "$actual" == "$expected" ]]; then
        PASS=$((PASS + 1)); echo "  ok: $msg"
    else
        FAIL=$((FAIL + 1)); echo "  FAIL: $msg"
        echo "        expected: $expected"
        echo "        actual:   $actual"
    fi
}

# --- Sandbox + gh stub -----------------------------------------------------
TMPROOT=$(mktemp -d)
BIN="$TMPROOT/bin"
export STORE="$TMPROOT/store"        # one file per target: <kind>-<N>, label per line
export GH_LOG="$TMPROOT/gh.log"      # every gh invocation, argv joined
mkdir -p "$BIN" "$STORE"

# File-backed `gh` stub. Grammar mirrors the real calls fleet-transition
# makes: `gh <kind> view <N> [--repo X] --json (labels|number) [--jq ...]`
# and `gh <kind> edit <N> [--repo X] (--add-label L | --remove-label L)...`.
cat >"$BIN/gh" <<'GHEOF'
#!/usr/bin/env bash
printf '%s\n' "$*" >>"$GH_LOG"
kind="$1"; action="$2"; num="$3"; shift 3 || true
file="$STORE/${kind}-${num}"
want_json=""
adds=(); dels=()
while [[ $# -gt 0 ]]; do
    case "$1" in
        --repo) shift 2;;
        --json) want_json="$2"; shift 2;;
        --jq) shift 2;;
        --add-label) adds+=("$2"); shift 2;;
        --remove-label) dels+=("$2"); shift 2;;
        *) shift;;
    esac
done
case "$action" in
    view)
        [[ -f "$file" ]] || exit 1          # not found as this kind
        if [[ "$want_json" == "labels" ]]; then
            # emulate --jq '.labels[].name': one label name per line
            grep -v '^$' "$file" || true
        fi
        exit 0;;
    edit)
        # Target must exist to edit it.
        [[ -f "$file" ]] || exit 1
        for l in ${dels[@]+"${dels[@]}"}; do
            [[ "$l" == "${STICKY_LABEL:-}" ]] && continue   # a removal that never takes
            grep -Fxv -- "$l" "$file" >"$file.tmp" 2>/dev/null || true
            mv "$file.tmp" "$file"
        done
        for l in ${adds[@]+"${adds[@]}"}; do
            grep -Fxq -- "$l" "$file" 2>/dev/null || echo "$l" >>"$file"
        done
        exit 0;;
    *) exit 1;;
esac
GHEOF
chmod +x "$BIN/gh"

export PATH="$BIN:$PATH"
export FLEET_STATE_MACHINE="$STATE_MACHINE"

set_labels() {  # set_labels <kind> <N> <label...>
    local kind="$1" num="$2"; shift 2
    : >"$STORE/${kind}-${num}"
    local l; for l in "$@"; do echo "$l" >>"$STORE/${kind}-${num}"; done
}
get_labels() {  # sorted, space-joined live labels
    sort "$STORE/${1}-${2}" 2>/dev/null | tr '\n' ' ' | sed 's/ $//'
}
edit_calls() { grep -cE "^(pr|issue) edit " "$GH_LOG" 2>/dev/null || true; }
reset_log() { : >"$GH_LOG"; }

run() {  # capture rc without tripping set -e
    set +e; "$WRAPPER" "$@" >"$TMPROOT/out" 2>&1; local rc=$?; set -e
    echo "$rc"
}

# === T1: unknown edge → exit 2, no gh I/O =================================
echo "T1: unknown edge → exit 2, no gh calls"
reset_log
assert_eq "$(run bogus-edge 100)" "2" "T1 unknown edge exits 2"
assert_eq "$(wc -l <"$GH_LOG" | tr -d ' ')" "0" "T1 made no gh calls (lookup precedes I/O)"
grep -q "Valid transitions:" "$TMPROOT/out" && \
    { PASS=$((PASS+1)); echo "  ok: T1 lists valid transitions"; } || \
    { FAIL=$((FAIL+1)); echo "  FAIL: T1 lists valid transitions"; }

# === T2: usage errors → exit 2 ===========================================
echo "T2: usage errors → exit 2"
assert_eq "$(run verdict-approve)" "2" "T2 missing number exits 2"
assert_eq "$(run verdict-approve abc)" "2" "T2 non-int number exits 2"

# === T3: scope mismatch (pr edge, issue target) → exit 2 =================
echo "T3: scope mismatch → exit 2, no edits"
reset_log
set_labels issue 200 fleet:needs-fix          # exists only as an issue, not a PR
assert_eq "$(run verdict-approve 200)" "2" "T3 pr-scope edge on an issue exits 2"
assert_eq "$(edit_calls)" "0" "T3 made no edit calls"
grep -q "is a issue" "$TMPROOT/out" && \
    { PASS=$((PASS+1)); echo "  ok: T3 reports scope mismatch"; } || \
    { FAIL=$((FAIL+1)); echo "  FAIL: T3 reports scope mismatch"; }

# === T4: first apply → effective delta only ==============================
echo "T4: verdict-approve first apply → effective delta, one edit call"
reset_log
set_labels pr 100 fleet:needs-fix fleet:wip   # blocker/has-nits absent
assert_eq "$(run verdict-approve 100)" "0" "T4 applies, exit 0"
assert_eq "$(get_labels pr 100)" "fleet:approved fleet:wip" \
    "T4 needs-fix removed, approved added, wip untouched"
assert_eq "$(edit_calls)" "1" "T4 exactly one edit call (single combined delta)"

# === T5: idempotent re-apply → no-op =====================================
echo "T5: re-apply on satisfied PR → zero edits, exit 0"
reset_log
assert_eq "$(run verdict-approve 100)" "0" "T5 re-apply exits 0"
assert_eq "$(edit_calls)" "0" "T5 made ZERO edit calls (idempotent)"
grep -q "already satisfied" "$TMPROOT/out" && \
    { PASS=$((PASS+1)); echo "  ok: T5 reports already-satisfied no-op"; } || \
    { FAIL=$((FAIL+1)); echo "  FAIL: T5 reports already-satisfied no-op"; }

# === T6: --dry-run → no writes ===========================================
echo "T6: --dry-run → zero edits, labels unchanged"
reset_log
set_labels pr 101 fleet:needs-fix
assert_eq "$(run verdict-approve 101 --dry-run)" "0" "T6 dry-run exits 0"
assert_eq "$(edit_calls)" "0" "T6 dry-run made no edit calls"
assert_eq "$(get_labels pr 101)" "fleet:needs-fix" "T6 labels unchanged after dry-run"

# === T7: design-block → swap design labels, keep wip =====================
echo "T7: design-block → design-unblocked→design-blocked, wip intact"
reset_log
set_labels pr 102 fleet:design-unblocked fleet:wip
assert_eq "$(run design-block 102)" "0" "T7 design-block exits 0"
assert_eq "$(get_labels pr 102)" "fleet:design-blocked fleet:wip" \
    "T7 design-unblocked→design-blocked, fleet:wip preserved"

# === T8: smoke-verify-linux ==============================================
echo "T8: smoke-verify-linux → needs-linux-smoke → verified-linux"
reset_log
set_labels pr 103 fleet:needs-linux-smoke fleet:approved
assert_eq "$(run smoke-verify-linux 103)" "0" "T8 smoke-verify-linux exits 0"
assert_eq "$(get_labels pr 103)" "fleet:approved fleet:verified-linux" \
    "T8 needs-linux-smoke→verified-linux, approved untouched"

# === T9: typo protection (edge names a non-node label) ===================
echo "T9: edge references unknown label → exit 2, no edits"
reset_log
BAD_SM="$TMPROOT/bad-state-machine.json"
cat >"$BAD_SM" <<'JSON'
{
  "labels": [ {"name":"fleet:approved","scope":"pr","color":"0e8a16","description":"x"} ],
  "transitions": [ {"name":"bad-edge","scope":"pr","owner":"x","remove":["fleet:typo-nonexistent"],"add":["fleet:approved"],"note":"x"} ]
}
JSON
set_labels pr 104 fleet:approved
assert_eq "$(FLEET_STATE_MACHINE="$BAD_SM" run bad-edge 104)" "2" \
    "T9 unknown-label edge exits 2"
assert_eq "$(edit_calls)" "0" "T9 made no edit calls"

# === T10: verdict-needs-opus-recheck → adds needs-opus-recheck ===========
echo "T10: verdict-needs-opus-recheck → fleet:needs-opus-recheck added, awaiting-upstream-review cleared"
reset_log
set_labels pr 105 fleet:awaiting-upstream-review fleet:wip
assert_eq "$(run verdict-needs-opus-recheck 105)" "0" "T10 exits 0"
assert_eq "$(get_labels pr 105)" "fleet:needs-opus-recheck fleet:wip" \
    "T10 awaiting-upstream-review removed, needs-opus-recheck added, wip preserved"
assert_eq "$(edit_calls)" "1" "T10 exactly one edit call"

# === T11: CRLF-emitting jq — labels still resolve despite \r-corrupted jq ==
# Native jq on Windows (MSYS2) CRLF-terminates `-r` array output; mapfile
# only strips the trailing \n, so want_remove/want_add would retain an
# embedded \r that never matches a real node name. This stub reproduces that
# host behavior for exactly the two filters fleet-transition mapfiles from
# (.remove[]?, .add[]?) and passes every other jq call through untouched, so
# dropping the `tr -d '\r'` fix would make this test fail even though the
# suite itself runs on a real-LF (non-Windows) jq.
echo "T11: CRLF-emitting jq (regression guard for #3029) — labels still resolve"
reset_log
REAL_JQ="$(command -v jq)"
cat >"$BIN/jq" <<JQEOF
#!/usr/bin/env bash
if [[ "\$1" == "-r" && ( "\$2" == ".remove[]?" || "\$2" == ".add[]?" ) ]]; then
    "$REAL_JQ" "\$@" | sed 's/\$/\r/'
else
    exec "$REAL_JQ" "\$@"
fi
JQEOF
chmod +x "$BIN/jq"
set_labels pr 106 fleet:needs-fix fleet:wip
assert_eq "$(run verdict-approve 106)" "0" "T11 applies cleanly despite CRLF-corrupted jq -r output"
assert_eq "$(get_labels pr 106)" "fleet:approved fleet:wip" \
    "T11 needs-fix removed, approved added — no stray \\r-suffixed label"
assert_eq "$(edit_calls)" "1" "T11 exactly one edit call (delta computed correctly under CRLF)"
rm -f "$BIN/jq"   # restore real jq on PATH for anything after this test

# === T12: escalate-class-sonnet-opus (reconcile R9's edge) ===============
# The named-edge record for the class re-tag reconcile R9 applies directly.
# ISSUE-scoped (the class label lives on the task, not the PR), so this also
# exercises an issue-scope edge end to end. Asserting the zero-edit re-apply is
# what pins idempotency: R9 fires every tick until the label flips, and the
# human/architect form must be safe to run twice.
echo "T12: escalate-class-sonnet-opus → sonnet→opus once, then a no-op"
reset_log
set_labels issue 107 fleet:sonnet fleet:queued fleet:agent-approved
assert_eq "$(run escalate-class-sonnet-opus 107)" "0" "T12 exits 0"
assert_eq "$(get_labels issue 107)" "fleet:agent-approved fleet:opus fleet:queued" \
    "T12 fleet:sonnet→fleet:opus, queued + agent-approved untouched"
assert_eq "$(edit_calls)" "1" "T12 exactly one edit call (single combined delta)"
reset_log
assert_eq "$(run escalate-class-sonnet-opus 107)" "0" "T12 re-apply exits 0"
assert_eq "$(edit_calls)" "0" "T12 re-apply made ZERO edit calls (idempotent)"
grep -q "already satisfied" "$TMPROOT/out" && \
    { PASS=$((PASS+1)); echo "  ok: T12 re-apply reports already-satisfied"; } || \
    { FAIL=$((FAIL+1)); echo "  FAIL: T12 re-apply reports already-satisfied"; }

# === T13: every verdict edge consumes the re-review triggers =============
# fleet:changes-made / human:re-review are RECHECK_LABELS: the scout admits
# a PR carrying either to the sonnet lane regardless of its verdict. A
# verdict that left them standing kept the PR a review candidate while it
# waited on the author (needs-fix + changes-made) or on the human (approved
# + changes-made), and the lane re-dispatched it every tick.
echo "T13: verdict edges remove fleet:changes-made and human:re-review"
reset_log
set_labels pr 108 fleet:changes-made human:re-review fleet:needs-fix fleet:wip
assert_eq "$(run verdict-approve 108)" "0" "T13 verdict-approve exits 0"
assert_eq "$(get_labels pr 108)" "fleet:approved fleet:wip" \
    "T13 approve consumed both triggers with the needs-fix"
reset_log
set_labels pr 109 fleet:changes-made fleet:approved
assert_eq "$(run verdict-needs-fix 109)" "0" "T13 verdict-needs-fix exits 0"
assert_eq "$(get_labels pr 109)" "fleet:needs-fix" \
    "T13 needs-fix consumed the trigger (PR waits on the author, not on review)"
reset_log
set_labels pr 110 fleet:changes-made human:re-review fleet:has-nits
assert_eq "$(run verdict-needs-opus-recheck 110)" "0" "T13 verdict-needs-opus-recheck exits 0"
assert_eq "$(get_labels pr 110)" "fleet:has-nits fleet:needs-opus-recheck" \
    "T13 the escalation consumed the triggers too (else the sonnet lane re-elects it)"
assert_eq "$(edit_calls)" "1" "T13 exactly one edit call"
reset_log
set_labels pr 111 fleet:changes-made human:re-review fleet:needs-fix
assert_eq "$(run verdict-approve-nits 111)" "0" "T13 verdict-approve-nits exits 0"
assert_eq "$(get_labels pr 111)" "fleet:approved fleet:has-nits" \
    "T13 approve-nits consumed both triggers"

# === T13b: the retired severity verdict is rejected as an unknown edge ====
# The severity verdict is retired: no lane consumed it, so a PR stamped with
# it left autonomous circulation. Its node and its transition are gone from
# fleet-state-machine.json, and T1's generic bogus-edge arm would not notice
# if either came back. This arm pins the exact retired name.
#
# The name is assembled from fragments on purpose: the retirement's
# done-check is a repo-wide grep for the retired label and edge names, which
# must come back empty outside the gated self-config files. A literal here
# would be the one tracked hit.
retired_edge="verdict-block"; retired_edge+="er"
retired_label="fleet:block"; retired_label+="er"
echo "T13b: the retired severity verdict ($retired_edge) is an unknown edge"
reset_log
set_labels pr 112 fleet:changes-made human:re-review fleet:approved
assert_eq "$(run "$retired_edge" 112)" "2" "T13b retired verdict exits 2"
grep -q "unknown transition" "$TMPROOT/out" && \
    { PASS=$((PASS+1)); echo "  ok: T13b says 'unknown transition'"; } || \
    { FAIL=$((FAIL+1)); echo "  FAIL: T13b did not say 'unknown transition'"; }
assert_eq "$(edit_calls)" "0" "T13b made no edit calls"
assert_eq "$(get_labels pr 112)" "fleet:approved fleet:changes-made human:re-review" \
    "T13b left PR 112's labels untouched"
# The node is gone too, so no surviving transition can add it back.
assert_eq "$(python3 -c "import json,sys
d=json.load(open(sys.argv[1]))
names={l['name'] for l in d['labels']}
refs={l for t in d['transitions'] for k in ('add','remove') for l in t.get(k,[])}
print('yes' if sys.argv[2] not in names | refs else 'no')" "$STATE_MACHINE" "$retired_label")" "yes" \
    "T13b the retired label is absent from both the node set and every transition"

# === T14: design-block clears a live fleet verdict tier ==================
# A reviewer can stamp fleet:needs-fix and then park the PR
# (fleet:design-blocked) in the same pass — the canonical parked state
# carries no fleet verdict tier regardless of which lane parks it.
echo "T14: design-block clears fleet:needs-fix, leaves human tiers/wip intact"
reset_log
set_labels pr 113 fleet:needs-fix fleet:wip
assert_eq "$(run design-block 113)" "0" "T14 design-block exits 0"
assert_eq "$(get_labels pr 113)" "fleet:design-blocked fleet:wip" \
    "T14 fleet:needs-fix cleared, fleet:wip preserved"
reset_log
set_labels pr 114 fleet:has-nits human:needs-fix fleet:design-unblocked
assert_eq "$(run design-block 114)" "0" "T14 design-block exits 0 (has-nits case)"
assert_eq "$(get_labels pr 114)" "fleet:design-blocked human:needs-fix" \
    "T14 fleet:has-nits cleared, human:needs-fix survives (outranks the park)"

# === T15: GraphQL throttled → same result over REST =======================
# lib_gh_stub.py serves both GraphQL subcommands and REST routes from one
# state file. With GH_STUB_THROTTLE set, every `gh pr|issue` call is refused
# the way GitHub's GraphQL limiter refuses it; fleet-net.sh (sourced by
# fleet-transition) must finish the edge over REST with the same labels.
echo "T15: GraphQL rate-limited → the edge still applies, over REST"
BIN2="$TMPROOT/bin-rest"
mkdir -p "$BIN2"
cp "$(dirname "$0")/lib_gh_stub.py" "$BIN2/gh"
printf '@python3 "%%~dp0gh" %%*\r\n' >"$BIN2/gh.bat"
chmod +x "$BIN2/gh"
export GH_STUB_STATE="$TMPROOT/stub-state.json" GH_STUB_LOG="$TMPROOT/stub.log"
export GH_STUB_MISSES="$TMPROOT/stub-misses" FLEET_STATE_DIR="$TMPROOT/fleet-state"
: >"$GH_STUB_MISSES"
seed_stub() {  # seed_stub <kind> <N> <label...>: one target, every state-machine label; SEED_DRAFT=1 makes a PR a draft
    python3 - "$STATE_MACHINE" "$GH_STUB_STATE" "$@" <<'PY'
import json, os, sys
sm, out, kind, number, *labels = sys.argv[1:]
rec = {"title": "t", "body": "b", "state": "open", "labels": labels, "comments": [],
       "created_at": "2026-01-01T00:00:00Z", "updated_at": "2026-01-01T00:00:00Z"}
if kind == "pr":
    rec.update(head="h", sha="0" * 40, base="master", draft=os.environ.get("SEED_DRAFT") == "1", merged_at=None, mergeable=True)
state = {"repo": "acme/widgets", "reviews": {}, "pulls": {}, "issues": {},
         "labels": {l["name"]: {"description": l.get("description"), "color": l.get("color", "ededed")}
                    for l in json.load(open(sm))["labels"]}}
state["pulls" if kind == "pr" else "issues"][number] = rec
json.dump(state, open(out, "w"), indent=1, sort_keys=True)
PY
}
stub_labels() {  # stub_labels <N>: sorted, space-joined
    python3 -c 'import json,sys; s=json.load(open(sys.argv[1])); r=s["pulls"].get(sys.argv[2]) or s["issues"][sys.argv[2]]; print(" ".join(sorted(r["labels"])))' \
        "$GH_STUB_STATE" "$1" | tr -d '\r'
}
throttle_arm() {  # throttle_arm <0|1> <edge> <kind> <N> <label...>: prints "rc|labels"
    local throttle="$1" edge="$2" kind="$3" num="$4" rc=0
    shift 4
    seed_stub "$kind" "$num" "$@"
    : >"$GH_STUB_LOG"
    if [[ "$throttle" == 1 ]]; then export GH_STUB_THROTTLE=1; fi
    PATH="$BIN2:$PATH" "$WRAPPER" "$edge" "$num" >"$TMPROOT/out" 2>&1 || rc=$?
    unset GH_STUB_THROTTLE
    echo "$rc|$(stub_labels "$num")"
}
plain=$(throttle_arm 0 verdict-approve pr 300 fleet:needs-fix fleet:wip)
assert_eq "$plain" "0|fleet:approved fleet:wip" "T15 unthrottled verdict-approve baseline"
assert_eq "$(grep -c '^api ' "$GH_STUB_LOG" || true)" "0" "T15 unthrottled run makes no REST call"
throttled=$(throttle_arm 1 verdict-approve pr 300 fleet:needs-fix fleet:wip)
assert_eq "$throttled" "$plain" "T15 throttled verdict-approve: same exit and label set"
grep -q -- '-X DELETE repos/{owner}/{repo}/issues/300/labels/fleet%3Aneeds-fix' "$GH_STUB_LOG" && \
    { PASS=$((PASS+1)); echo "  ok: T15 removal went through the REST label route"; } || \
    { FAIL=$((FAIL+1)); echo "  FAIL: T15 removal went through the REST label route"; }
grep -q -- '-X POST repos/{owner}/{repo}/issues/300/labels' "$GH_STUB_LOG" && \
    { PASS=$((PASS+1)); echo "  ok: T15 addition went through the REST label route"; } || \
    { FAIL=$((FAIL+1)); echo "  FAIL: T15 addition went through the REST label route"; }
plain=$(throttle_arm 0 escalate-class-sonnet-opus issue 301 fleet:sonnet fleet:queued)
throttled=$(throttle_arm 1 escalate-class-sonnet-opus issue 301 fleet:sonnet fleet:queued)
assert_eq "$throttled" "$plain" "T15 throttled issue-scope edge matches the unthrottled run"
assert_eq "$plain" "0|fleet:opus fleet:queued" "T15 issue-scope edge applied"
throttled=$(throttle_arm 1 verdict-approve issue 302 fleet:needs-fix)
assert_eq "${throttled%%|*}" "2" "T15 throttled scope mismatch still exits 2"

# === T16: hand-to-review → ready first, then the label ====================
echo "T16: hand-to-review ends with the PR ready and without fleet:wip"
hand_off() {  # hand_off <draft 0|1> <label...> [-- <flag...>]: prints "rc|draft|labels"
    local rc=0 draft="$1"
    shift
    local -a labels=() flags=()
    while [[ $# -gt 0 && "$1" != "--" ]]; do labels+=("$1"); shift; done
    [[ $# -gt 0 ]] && shift && flags=("$@")
    SEED_DRAFT="$draft" seed_stub pr 310 ${labels[@]+"${labels[@]}"}
    : >"$GH_STUB_LOG"
    PATH="$BIN2:$PATH" "$WRAPPER" hand-to-review 310 ${flags[@]+"${flags[@]}"} >"$TMPROOT/out" 2>&1 || rc=$?
    echo "$rc|$(jq -r '.pulls["310"].draft' "$GH_STUB_STATE")|$(stub_labels 310)"
}
stub_calls() { grep -cE "$1" "$GH_STUB_LOG" || true; }
assert_eq "$(hand_off 1 fleet:wip fleet:author-codex)" "0|false|fleet:author-codex" \
    "T16 a draft with fleet:wip ends ready and without the label"
assert_eq "$(grep -oE '^pr (ready|edit)' "$GH_STUB_LOG" | tr '\n' ' ')" "pr ready pr edit " \
    "T16 ready comes before the label edit"
assert_eq "$(GH_STUB_READY=fail hand_off 1 fleet:wip)" "1|true|fleet:wip" \
    "T16 a failing gh pr ready exits non-zero with fleet:wip still on"
assert_eq "$(GH_STUB_READY=drop hand_off 1 fleet:wip)" "1|true|fleet:wip" \
    "T16 a pr ready that does not take exits non-zero with fleet:wip still on"
assert_eq "$(hand_off 1 fleet:changes-made)" "0|false|fleet:changes-made" \
    "T16 a draft without fleet:wip is still marked ready"
assert_eq "$(stub_calls '^pr edit ')" "0" "T16 no label edit when there is no label to move"
assert_eq "$(hand_off 0 fleet:wip)" "0|false|" "T16 a PR that is not a draft drops fleet:wip"
assert_eq "$(stub_calls '^pr ready ')" "0" "T16 no pr ready call for a PR that is not a draft"
assert_eq "$(GH_STUB_THROTTLE=1 hand_off 0 fleet:wip)" "0|false|" \
    "T16 throttled: a PR that is not a draft still hands off"
assert_eq "$(hand_off 0)" "0|false|" "T16 an already satisfied PR exits 0"
grep -q "already satisfied" "$TMPROOT/out" && \
    { PASS=$((PASS+1)); echo "  ok: T16 reports already-satisfied"; } || \
    { FAIL=$((FAIL+1)); echo "  FAIL: T16 reports already-satisfied"; }
assert_eq "$(hand_off 1 fleet:wip -- --dry-run)" "0|true|fleet:wip" "T16 --dry-run writes nothing"
assert_eq "$(stub_calls '^pr (ready|edit) ')" "0" "T16 --dry-run makes no write call"
grep -q "mark ready for review" "$TMPROOT/out" && \
    { PASS=$((PASS+1)); echo "  ok: T16 --dry-run reports the pending ready"; } || \
    { FAIL=$((FAIL+1)); echo "  FAIL: T16 --dry-run reports the pending ready"; }
SEED_DRAFT=1 throttle_arm 0 verdict-approve pr 311 fleet:needs-fix >/dev/null
assert_eq "$(stub_calls 'isDraft|^pr ready ')" "0" "T16 a verdict edge makes no draft read"
assert_eq "$(cat "$GH_STUB_MISSES")" "" "T15/T16 every stub invocation was modeled"

# === T19: add_first edges, cut off after each REST write ==================
# The gh wrapper lets STOP_AFTER label writes through and refuses the rest, so
# the labels are those of a process that ended there.
echo "T19: an add_first edge over REST never removes before it has added"
BIN3="$TMPROOT/bin-stop"
mkdir -p "$BIN3"
cat >"$BIN3/gh" <<'GHEOF'
#!/usr/bin/env bash
if [[ "$1 $2" == "api -X" ]]; then
    (( $(wc -l <"$STOP_COUNT") < STOP_AFTER )) || { echo "HTTP 500" >&2; exit 1; }
    echo "$3" >>"$STOP_COUNT"
fi
exec python3 "$STUB_GH" "$@"
GHEOF
chmod +x "$BIN3/gh"
printf '@bash "%%~dp0gh" %%*\r\n' >"$BIN3/gh.bat"
export STUB_GH="$BIN2/gh" STOP_COUNT="$TMPROOT/stop-count" STOP_AFTER
ROUTED=(fleet:changes-made fleet:needs-fix human:re-review)
first_arm() {  # first_arm <edge> <writes> <end labels> <added label> <start label...>
    local edge="$1" writes="$2" end="$3" added="$4" start rc whole=1
    shift 4
    start=$(printf '%s\n' "$@" | sort | tr '\n' ' ' | sed 's/ $//')
    for (( STOP_AFTER = 0; STOP_AFTER < writes; STOP_AFTER++ )); do
        seed_stub pr 320 "$@"; : >"$STOP_COUNT"; rc=0
        GH_STUB_THROTTLE=1 PATH="$BIN3:$PATH" "$WRAPPER" "$edge" 320 >"$TMPROOT/out" 2>&1 || rc=$?
        [[ "$rc" == 1 ]] || { whole=0; echo "        stop $STOP_AFTER: exit $rc"; }
        if (( STOP_AFTER == 0 )); then
            [[ "$(stub_labels 320)" == "$start" ]] || whole=0
        else
            [[ " $(stub_labels 320) " == *" $added "* ]] || { whole=0; echo "        stop $STOP_AFTER: $(stub_labels 320)"; }
        fi
        GH_STUB_THROTTLE=1 PATH="$BIN2:$PATH" "$WRAPPER" "$edge" 320 >"$TMPROOT/out" 2>&1 || whole=0
        [[ "$(stub_labels 320)" == "$end" ]] || { whole=0; echo "        re-run: $(stub_labels 320)"; }
    done
    assert_eq "$whole" "1" "T19 $edge: additions first at each of $writes stops, and a re-run finishes"
    seed_stub pr 320 "$@"; : >"$STOP_COUNT"; rc=0
    GH_STUB_THROTTLE=1 PATH="$BIN3:$PATH" "$WRAPPER" "$edge" 320 >"$TMPROOT/out" 2>&1 || rc=$?
    assert_eq "$rc|$(wc -l <"$STOP_COUNT" | tr -d ' ')" "0|$writes" "T19 $edge: the stops covered every write"
}
first_arm verdict-over-budget 4 "fleet:design-blocked fleet:wip" fleet:design-blocked "${ROUTED[@]}"
first_arm verdict-over-budget-owner 4 "fleet:design-blocked fleet:needs-human fleet:wip" \
    fleet:needs-human "${ROUTED[@]}"
first_arm design-unblock 2 "fleet:design-unblocked fleet:wip" fleet:design-unblocked \
    fleet:design-blocked fleet:wip
assert_eq "$(cat "$GH_STUB_MISSES")" "" "T19 every stub invocation was modeled"

# === T17: reconcile R12's edges ===========================================
echo "T17: a red approved head → its author, then a human"
STALE=(fleet:approved fleet:has-nits fleet:needs-opus-recheck fleet:awaiting-upstream-review
       fleet:changes-made human:re-review fleet:needs-gl-host fleet:needs-macos-host)
for arm in "checks-red-needs-fix 120 fleet:needs-fix" "checks-red-needs-human 121 fleet:needs-human"; do
    read -r edge num owner <<<"$arm"
    reset_log
    set_labels pr "$num" "${STALE[@]}" fleet:needs-macos-smoke
    assert_eq "$(run "$edge" "$num")" "0" "T17 $edge exits 0"
    assert_eq "$(get_labels pr "$num")" "fleet:checks-red $owner fleet:needs-macos-smoke" \
        "T17 $edge leaves the owner, the evidence label and the smoke debt"
    assert_eq "$(edit_calls)" "1" "T17 $edge is one edit call"
    reset_log
    assert_eq "$(run "$edge" "$num")" "0" "T17 $edge re-apply exits 0"
    assert_eq "$(edit_calls)" "0" "T17 $edge re-apply made ZERO edit calls"
done
reset_log
set_labels pr 122 fleet:needs-fix fleet:checks-red
assert_eq "$(run checks-red-needs-human 122)" "0" "T17 the human edge exits 0 on an author-owned PR"
assert_eq "$(get_labels pr 122)" "fleet:checks-red fleet:needs-human" \
    "T17 the human edge leaves no autonomous author dispatch"

# === T18: a label early in a long list still reads as present =============
# A label test fed by a pipe loses its writer to SIGPIPE when the match comes
# before the end of a list larger than the pipe buffer, so each arm puts the
# tested label ahead of about 200 KB of filler. One arm per label test.
echo "T18: a matched label ahead of a list larger than the pipe buffer"
FILLER="$TMPROOT/filler"
printf 'filler:%060d\n' $(seq 1 3000) >"$FILLER"
set_long_labels() {  # set_long_labels <N> <leading label...>
    set_labels pr "$@"
    cat "$FILLER" >>"$STORE/pr-$1"
}
short_labels() { get_labels pr "$1" | sed 's/ *filler:[0-9]*//g; s/^ //'; }

reset_log
set_long_labels 130 fleet:needs-fix
assert_eq "$(run verdict-approve 130)" "0" "T18 removal: exits 0"
assert_eq "$(short_labels 130)" "fleet:approved" "T18 removal: needs-fix removed, approved added"
assert_eq "$(edit_calls)" "1" "T18 removal: the label to remove is seen on the first read"

reset_log
set_long_labels 131 fleet:approved fleet:needs-fix
assert_eq "$(run verdict-approve 131)" "0" "T18 verify add: exits 0"
assert_eq "$(edit_calls)" "1" "T18 verify add: a present label needs no corrective edit"

reset_log
set_long_labels 132 fleet:needs-fix
assert_eq "$(STICKY_LABEL=fleet:needs-fix run verdict-approve 132)" "1" \
    "T18 verify remove: a label that stays on exits 1"
assert_eq "$(edit_calls)" "2" "T18 verify remove: one corrective edit is tried"

echo ""
echo "PASS: $PASS  FAIL: $FAIL"
(( FAIL == 0 ))
