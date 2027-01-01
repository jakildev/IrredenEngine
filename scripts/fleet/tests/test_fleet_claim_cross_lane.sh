#!/usr/bin/env bash
# Cross-lane mutex coverage for the force-pushing worker lanes and reviewers.

set -euo pipefail

SCRIPT_DIR=$(cd "$(dirname "$0")/.." && pwd)
source "$(dirname "$0")/lib_preflight.sh"
source "$(dirname "$0")/lib_assert.sh"
FLEET_CLAIM="$SCRIPT_DIR/fleet-claim"

export CLAIM_RACE_LIB CLAIM_RACE_LABEL_LIB CLAIM_RACE_SUITE_PID=$$
CLAIM_RACE_LIB="$(cd "$(dirname "$0")" && pwd)/lib_claim_race.sh"
CLAIM_RACE_LABEL_LIB="$(cd "$(dirname "$0")" && pwd)/lib_claim_race_labels.sh"
source "$CLAIM_RACE_LIB"
source "$CLAIM_RACE_LABEL_LIB"

TMPROOT=$(mktemp -d "${TMPDIR:-/tmp}/fleet-cross-lane.XXXXXX")
source "$(dirname "$0")/lib_hermetic.sh"
hermetic_poison_gh_env "$TMPROOT"
trap 'rm -rf "$TMPROOT"' EXIT

export FLEET_CLAIMS_DIR="$TMPROOT/claims"
export FLEET_HEARTBEATS_DIR="$TMPROOT/heartbeats"
export FLEET_AMEND_SNAPSHOTS_DIR="$TMPROOT/amend-snapshots"
export FLEET_RESERVATIONS_DIR="$TMPROOT/reservations"
export FLEET_STATE_DIR="$TMPROOT/state"
export FLEET_ORPHANS_DIR="$TMPROOT/orphans"
export FLEET_TEST_HOST=mac
export FLEET_CLAIM_NO_SLEEP=1
export FLEET_CLAIM_ACQUIRE_RETRIES=3
export CLAIM_STATE="$TMPROOT/labels"
export CLAIM_POST_LOG="$TMPROOT/posts"
export CLAIM_RUN="$TMPROOT/run"
export AMEND_LABEL="fleet:amending-mac-poolA"
export REVIEW_LABEL="fleet:reviewing-mac-poolB"
export RESOLVE_LABEL="fleet:resolving-mac-poolB"
mkdir -p "$FLEET_HEARTBEATS_DIR" "$FLEET_CLAIMS_DIR" \
    "$FLEET_RESERVATIONS_DIR" "$CLAIM_STATE" "$TMPROOT/bin"

cat > "$TMPROOT/bin/gh" <<'GH_STUB'
#!/usr/bin/env bash
set -euo pipefail
source "$CLAIM_RACE_LIB"
source "$CLAIM_RACE_LABEL_LIB"

# CLAIM_TARGETS=<dir>: labels are kept per repository and number instead of in
# one set; <dir>/<owner>_<repo>/<n>.fail makes every read of that target fail
# with the file's text, and <n>.keep makes only label removals there fail.
if [[ -n "${CLAIM_TARGETS:-}" ]]; then
    slug="" number=""
    case "${1:-}" in
        issue)
            number="${3:-}"
            for (( i = 4; i <= $#; i++ )); do
                [[ "${!i}" != "--repo" ]] || { j=$((i + 1)); slug="${!j}"; }
            done
            ;;
        api)
            slug="${2#repos/}" number="${2#*/issues/}"
            slug="${slug%%/issues/*}" number="${number%%/*}"
            ;;
    esac
    CLAIM_STATE="$CLAIM_TARGETS/${slug//\//_}/$number"
    mkdir -p "$CLAIM_STATE"
    if [[ -f "$CLAIM_STATE.fail" ]]; then
        cat "$CLAIM_STATE.fail" >&2
        exit 1
    fi
    if [[ -f "$CLAIM_STATE.keep" && " $* " == *" --remove-label "* ]]; then
        echo "gh: Server Error (HTTP 502)" >&2
        exit 1
    fi
fi

emit_labels() {
    race_labels_emit_json "$CLAIM_STATE"
    printf '\n'
}

# The live view adds CLAIM_BASE_LABEL (default fleet:needs-fix, the feedback an
# amend claim needs) to the stored set; empty shows the stored set alone.
emit_issue_labels() {
    local stored base="${CLAIM_BASE_LABEL-fleet:needs-fix}"
    stored=$(emit_labels)
    if [[ -z "$base" ]]; then
        printf '%s\n' "$stored"
        return 0
    fi
    if [[ "$stored" == "[]" ]]; then
        printf '[{"name":"%s"}]\n' "$base"
    else
        printf '[{"name":"%s"},%s\n' "$base" "${stored#\[}"
    fi
}

# CLAIM_VIEW_FAIL="<claimant>:<n|always>[:partial] ...": the claimant's first
# <n> issue views (every view for `always`) fail, alternating a non-zero exit
# with a truncated document, the two shapes of a transient GitHub read
# failure. With `:partial` they instead succeed with a well-formed document
# that omits a requested field, cycling through each of labels, body and
# state. A claimant outside a race schedule is named `solo`.
view_fails_now() {
    local who="${CLAIMANT:-solo}" spec budget mode count=0 counter
    for spec in ${CLAIM_VIEW_FAIL:-}; do
        [[ "${spec%%:*}" == "$who" ]] || continue
        budget="${spec#*:}"
        mode="${budget#*:}"
        [[ "$mode" == "$budget" ]] && mode=""
        budget="${budget%%:*}"
        counter="${CLAIM_STATE}.view-fails-$who"
        [[ -f "$counter" ]] && count=$(cat "$counter")
        [[ "$budget" == always || "$count" -lt "$budget" ]] || return 1
        printf '%s\n' "$((count + 1))" > "$counter"
        if [[ "$mode" == partial ]]; then
            VIEW_FAIL_SHAPE=$((2 + count % 3))
        else
            VIEW_FAIL_SHAPE=$((count % 2))
        fi
        return 0
    done
    return 1
}

# CLAIM_CHANGE_AT="<n>:+<label>" or "<n>:-<label>": the label changes on GitHub
# just before the <n>th gh call is answered. Every call is counted.
# "<n>:run:<script>" runs a second session there instead, uncounted.
if [[ -n "${CLAIM_CALLS:-}" ]]; then
    echo "${1:-} ${2:-}" >> "$CLAIM_CALLS"
    change="${CLAIM_CHANGE_AT:-}"
    if [[ "${change%%:*}" == "$(wc -l < "$CLAIM_CALLS" | tr -d ' ')" ]]; then
        change="${change#*:}"
        case "$change" in
            +*) race_labels_add "$CLAIM_STATE" "${change#+}" ;;
            -*) race_labels_remove "$CLAIM_STATE" "${change#-}" ;;
            run:*) env -u CLAIM_CALLS -u CLAIM_CHANGE_AT "${change#run:}" ;;
        esac
    fi
fi

case "${1:-} ${2:-}" in
    "issue view")
        if view_fails_now; then
            case "$VIEW_FAIL_SHAPE" in
                0)
                    echo "gh stub: HTTP 502 on issue view (${CLAIMANT:-solo})" >&2
                    exit 1
                    ;;
                1) printf '{"state":"OPEN","labels":[' ;;
                2) printf '{"state":"OPEN","body":""}\n' ;;
                3) printf '{"state":"OPEN","labels":[]}\n' ;;
                4) printf '{"labels":[],"body":""}\n' ;;
            esac
            exit 0
        fi
        printf '{"state":"%s","labels":' "${CLAIM_LIVE_STATE:-OPEN}"
        emit_issue_labels
        printf ',"body":""}\n'
        ;;
    "issue edit")
        remove=""
        while [[ $# -gt 0 ]]; do
            if [[ "$1" == "--remove-label" ]]; then
                shift
                remove="${1:-}"
            fi
            shift || true
        done
        race_labels_remove "$CLAIM_STATE" "$remove"
        ;;
    "api "*)
        if [[ "${2:-}" == */events ]]; then
            echo "${CLAIM_ADDED_AT:-}"
            exit 0
        fi
        posted=""
        while [[ $# -gt 0 ]]; do
            case "$1" in
                labels\[\]=*) posted="${1#labels[]=}" ;;
            esac
            shift || true
        done
        if [[ -z "$posted" ]]; then
            printf '['
            emit_labels
            printf ']\n'
            exit 0
        fi

        if [[ -d "$CLAIM_RUN" ]]; then
            race_stage post
            : > "$CLAIM_RUN/arrived-$CLAIMANT"
            race_await gate "$CLAIMANT" || exit 1
            race_stage gated
        fi

        race_labels_add "$CLAIM_STATE" "$posted"
        printf '%s\n' "$posted" >> "$CLAIM_POST_LOG"
        emit_labels
        ;;
    "pr view") echo OPEN ;;
    "label "*|"pr "*) ;;
esac
GH_STUB
chmod +x "$TMPROOT/bin/gh"
export PATH="$TMPROOT/bin:$PATH"

assert_exit() {
    local actual="$1" expected="$2" message="$3"
    if [[ "$actual" -eq "$expected" ]]; then
        ok "$message"
    else
        bad "$message (expected $expected, got $actual)"
    fi
}

set_labels() {
    race_labels_reset "$CLAIM_STATE"
    : > "$CLAIM_POST_LOG"
    rm -f "$CLAIM_STATE".view-fails-*
    local label
    for label in "$@"; do race_labels_add "$CLAIM_STATE" "$label"; done
}

label_count() {
    race_labels_list "$CLAIM_STATE" | awk 'NF { count++ } END { print count + 0 }'
}

labels_flat() {
    race_labels_list "$CLAIM_STATE"
}

assert_foreign_claim_refused() {
    local held_label="$1" command="$2" pr="$3" agent="$4" lane="$5" rc=0
    set_labels "$held_label"
    "$FLEET_CLAIM" "$command" "$pr" "$agent" >/dev/null 2>&1 || rc=$?
    assert_exit "$rc" 1 "foreign $lane refuses $command"
    assert_eq "$(labels_flat)" "$held_label" \
        "$command refusal preserves the exact label set"
    assert_eq "$(wc -l < "$CLAIM_POST_LOG" | tr -d ' ')" "0" \
        "$command refusal sends no POST"
}

echo "T1 fix: review claim refuses a foreign amend without POSTing"
assert_foreign_claim_refused "$AMEND_LABEL" review-claim 4101 poolB amend

echo "T2 control: same suffix may hold both lane labels"
set_labels "$AMEND_LABEL"
rc=0
"$FLEET_CLAIM" review-claim 4102 poolA >/dev/null 2>&1 || rc=$?
assert_exit "$rc" 0 "same-agent excluded lane passes"
assert_eq "$(label_count)" "2" "same-agent lane labels may coexist"

echo "T3 fix: incumbent amend re-acquire is a no-POST success"
set_labels "$AMEND_LABEL" "$REVIEW_LABEL"
rc=0
"$FLEET_CLAIM" amending-claim 4103 poolA >"$TMPROOT/t3.out" 2>&1 || rc=$?
assert_exit "$rc" 0 "incumbent amend keeps the item"
assert_eq "$(wc -l < "$CLAIM_POST_LOG" | tr -d ' ')" "0" "incumbent re-acquire sends no POST"
assert_contains "$(cat "$TMPROOT/t3.out")" "WARN" "damaged coexistence state is visible"
if [[ -f "$FLEET_HEARTBEATS_DIR/poolA" ]]; then
    ok "incumbent amend refreshes its liveness marker"
else
    bad "incumbent amend did not refresh its liveness marker"
fi

echo "T4 control: non-incumbent amend remains refused"
set_labels "$AMEND_LABEL" "$REVIEW_LABEL"
rc=0
"$FLEET_CLAIM" amending-claim 4104 poolC >/dev/null 2>&1 || rc=$?
assert_exit "$rc" 1 "foreign review refuses non-incumbent amend"
assert_eq "$(wc -l < "$CLAIM_POST_LOG" | tr -d ' ')" "0" "non-incumbent refusal sends no POST"

echo "T4b fix: incumbent review re-acquire is also a no-POST success"
set_labels "$AMEND_LABEL" "$REVIEW_LABEL"
rc=0
"$FLEET_CLAIM" review-claim 4105 poolB >"$TMPROOT/t4b.out" 2>&1 || rc=$?
assert_exit "$rc" 0 "incumbent review keeps the item"
assert_eq "$(wc -l < "$CLAIM_POST_LOG" | tr -d ' ')" "0" "review re-acquire sends no POST"
assert_contains "$(cat "$TMPROOT/t4b.out")" "WARN" "review coexistence state is visible"
assert_eq "$(cat "$FLEET_CLAIMS_DIR/_prlabel-reviewing-poolB")" "jakildev/IrredenEngine#4105" "review liveness marker is refreshed"

echo "T4c fix: resolving claim refuses a foreign amend without POSTing"
assert_foreign_claim_refused "$AMEND_LABEL" resolving-claim 4106 poolB amend

echo "T4d fix: amending claim refuses a foreign resolver without POSTing"
assert_foreign_claim_refused "$RESOLVE_LABEL" amending-claim 4107 poolA resolver

echo "T5 fix: pure contender filter covers the symmetric lane union"
set --
FLEET_CLAIM_LIB=1 source "$FLEET_CLAIM"
if declare -F _claim_contenders >/dev/null; then
    contenders=$(_claim_contenders "$AMEND_LABEL" "fleet:amending-" \
        "$AMEND_LABEL" "fleet:amending-mac-poolC" "$REVIEW_LABEL" \
        "fleet:reviewing-mac-poolA" "fleet:resolving-mac-poolD")
    assert_contains "$contenders" "$AMEND_LABEL" "own-prefix label participates"
    assert_contains "$contenders" "fleet:amending-mac-poolC" "same-prefix peer participates"
    assert_contains "$contenders" "$REVIEW_LABEL" "foreign-suffix excluded lane participates"
    assert_absent "$contenders" "fleet:reviewing-mac-poolA" "same-suffix excluded lane is carved out"
    assert_contains "$contenders" "fleet:resolving-mac-poolD" "amender sees foreign resolver as a contender"

    resolving_contenders=$(_claim_contenders "fleet:resolving-mac-poolA" \
        "fleet:resolving-" "fleet:resolving-mac-poolA" \
        "$REVIEW_LABEL" "fleet:reviewing-mac-poolA" \
        "fleet:amending-mac-poolC")
    assert_contains "$resolving_contenders" "$REVIEW_LABEL" "resolver sees foreign reviewer as a contender"
    assert_absent "$resolving_contenders" "fleet:reviewing-mac-poolA" "resolver carves out its own reviewer suffix"
    assert_contains "$resolving_contenders" "fleet:amending-mac-poolC" "resolver sees foreign amender as a contender"
else
    bad "own-prefix label participates (contender filter missing)"
    bad "same-prefix peer participates (contender filter missing)"
    bad "foreign-suffix excluded lane participates (contender filter missing)"
    bad "same-suffix excluded lane is carved out (contender filter missing)"
    bad "amender sees foreign resolver as a contender (contender filter missing)"
    bad "resolver sees foreign reviewer as a contender (contender filter missing)"
    bad "resolver carves out its own reviewer suffix (contender filter missing)"
    bad "resolver sees foreign amender as a contender (contender filter missing)"
fi

echo "T6 fix: exclusion table is symmetric"
claim_exclusions_symmetric() {
    local prefix excluded reverse candidate found
    for prefix in "${!FLEET_CLAIM_EXCLUDES[@]}"; do
        for excluded in ${FLEET_CLAIM_EXCLUDES[$prefix]}; do
            reverse="${FLEET_CLAIM_EXCLUDES[$excluded]:-}"
            found=0
            for candidate in $reverse; do
                [[ "$candidate" == "$prefix" ]] && found=1
            done
            [[ "$found" -eq 1 ]] || return 1
        done
    done
    return 0
}
if ! declare -p FLEET_CLAIM_EXCLUDES >/dev/null 2>&1; then
    bad "shipped lane-exclusion table is symmetric (table missing)"
    bad "deliberately asymmetric table is rejected (table missing)"
else
    if claim_exclusions_symmetric; then
        ok "shipped lane-exclusion table is symmetric"
    else
        bad "shipped lane-exclusion table is asymmetric"
    fi
    saved_review_excludes="${FLEET_CLAIM_EXCLUDES[fleet:reviewing-]}"
    FLEET_CLAIM_EXCLUDES[fleet:reviewing-]=""
    if claim_exclusions_symmetric; then
        bad "deliberately asymmetric table was accepted"
    else
        ok "deliberately asymmetric table is rejected"
    fi
    FLEET_CLAIM_EXCLUDES[fleet:reviewing-]="$saved_review_excludes"
fi

# lane_claim_as <subcommand> <agent>: one lane's claim, run under race_launch.
lane_claim_as() {
    "$FLEET_CLAIM" "$1" 4201 "$2"
}

# race_schedule <amend-first|review-first|together>
#   Launch both lanes, hold each at its POST gate until both arrive, then open
#   the gates in <order>. A broken rendezvous is left in RACE_BROKEN.
race_schedule() {
    local order="$1" first="" second=""
    set_labels
    race_reset
    race_launch amend lane_claim_as amending-claim poolA
    race_launch review lane_claim_as review-claim poolB
    case "$order" in
        amend-first) first=amend second=review ;;
        review-first) first=review second=amend ;;
    esac
    if race_wait_for amend test -e "$CLAIM_RUN/arrived-amend" \
            && race_wait_for review test -e "$CLAIM_RUN/arrived-review"; then
        if [[ -z "$first" ]]; then
            : > "$CLAIM_RUN/gate-amend"
            : > "$CLAIM_RUN/gate-review"
        else
            : > "$CLAIM_RUN/gate-$first"
            race_wait_for "$first" test -s "$CLAIM_POST_LOG" \
                && : > "$CLAIM_RUN/gate-$second"
        fi
    fi
    [[ -z "$RACE_BROKEN" ]] || race_abort
    race_finish
}

run_race() {
    local order="$1" fails_before="$FAIL"
    race_schedule "$order"
    assert_eq "$RACE_BROKEN" "" "$order rendezvous ends on claimant events"
    amend_rc=$(race_rc amend)
    review_rc=$(race_rc review)
    successes=0
    [[ "$amend_rc" == 0 ]] && successes=$((successes + 1))
    [[ "$review_rc" == 0 ]] && successes=$((successes + 1))
    assert_eq "$successes" "1" "$order leaves exactly one successful claimant"
    assert_eq "$(label_count)" "1" "$order leaves exactly one lane label"
    if [[ "$amend_rc" == 0 && "$review_rc" != 0 ]]; then
        assert_eq "$(labels_flat)" "$AMEND_LABEL" "$order leaves the amend winner's label"
    elif [[ "$review_rc" == 0 && "$amend_rc" != 0 ]]; then
        assert_eq "$(labels_flat)" "$REVIEW_LABEL" "$order leaves the review winner's label"
    else
        bad "$order final label belongs to the sole successful claimant"
    fi
    race_report_if_failed "$fails_before" "$order"
    rm -rf "$CLAIM_RUN"
}

echo "T7 fix: independent confirmation resolves every barrier order"
echo "    (each claimant's first live-label snapshot fails, as on hosted CI)"
export CLAIM_VIEW_FAIL="amend:1 review:1"
run_race amend-first
run_race review-first
run_race together
unset CLAIM_VIEW_FAIL

echo "T8: a lane that exits before the POST barrier breaks it with a diagnostic"
saved_race_exit="${CLAIM_RACE_EXIT:-}"
export CLAIM_RACE_EXIT="review:post"
race_schedule together
export CLAIM_RACE_EXIT="$saved_race_exit"
assert_contains "$RACE_BROKEN" "review exited with rc 1 before: test -e $CLAIM_RUN/arrived-review" \
    "the broken barrier names the exited claimant and the event it never reached"
assert_eq "$(race_rc review)" 1 "the forced claimant exits non-zero"
assert_eq "$(race_rc amend)" 1 "the gated peer is released instead of waiting"
assert_contains "$(cat "$CLAIM_RUN/amend.out")" "'gate' barrier aborted: the suite abandoned the schedule" \
    "the gated peer reports why its gate never opened"
report=$(race_report)
assert_contains "$report" "claimant review: rc=1 markers=[]" "the report carries the exited claimant's rc and progress"
assert_contains "$report" "| gh stub: review forced to exit at post" "the report carries the exited claimant's output"
assert_contains "$report" "claimant amend: rc=1 markers=[arrived-amend]" "the report carries the peer's rc and progress"
assert_eq "$(race_live_count)" 0 "no claimant outlives the broken schedule"
rm -rf "$CLAIM_RUN"
if [[ -e "$CLAIM_RUN" ]]; then
    bad "the broken schedule leaves rendezvous state behind"
else
    ok "the broken schedule leaves no rendezvous state behind"
fi

view_attempts() {
    cat "$CLAIM_STATE.view-fails-$1" 2>/dev/null || echo 0
}

echo "T9 fix: every lane re-reads an incomplete live snapshot and then claims"
t9_pr=4301
for t9_lane in review-claim:fleet:reviewing-mac-poolA \
        resolving-claim:fleet:resolving-mac-poolA \
        amending-claim:$AMEND_LABEL pr-claim:fleet:claim-mac-poolA; do
    t9_cmd="${t9_lane%%:*}" t9_label="${t9_lane#*:}"
    set_labels
    rc=0
    CLAIM_VIEW_FAIL="solo:2" "$FLEET_CLAIM" "$t9_cmd" "$t9_pr" poolA \
        >"$TMPROOT/t9.out" 2>&1 || rc=$?
    assert_exit "$rc" 0 "$t9_cmd recovers from a failed and a truncated snapshot"
    assert_eq "$(view_attempts solo)" "2" "$t9_cmd consumed both injected failures"
    assert_eq "$(labels_flat)" "$t9_label" "$t9_cmd leaves exactly its own label"
    assert_eq "$(wc -l < "$CLAIM_POST_LOG" | tr -d ' ')" "1" "$t9_cmd POSTs once"
    "$FLEET_CLAIM" "${t9_cmd%-claim}-release" "$t9_pr" poolA >/dev/null 2>&1 || true
    t9_pr=$((t9_pr + 1))
done

echo "T10 fix: a persistent snapshot failure is bounded and fails closed"
rm -rf "$FLEET_AMEND_SNAPSHOTS_DIR" "$FLEET_CLAIMS_DIR"
mkdir -p "$FLEET_CLAIMS_DIR" "$FLEET_AMEND_SNAPSHOTS_DIR"
t10_pr=4401
for t10_cmd in review-claim resolving-claim amending-claim pr-claim; do
    set_labels
    rc=0
    CLAIM_VIEW_FAIL="solo:always" "$FLEET_CLAIM" "$t10_cmd" "$t10_pr" poolA \
        >"$TMPROOT/t10.out" 2>&1 || rc=$?
    assert_exit "$rc" 1 "$t10_cmd refuses an unreadable target"
    assert_eq "$(view_attempts solo)" "$FLEET_CLAIM_ACQUIRE_RETRIES" \
        "$t10_cmd stops after the bounded attempt budget"
    assert_contains "$(cat "$TMPROOT/t10.out")" \
        "refused on PR#${t10_pr}: live labels unavailable after ${FLEET_CLAIM_ACQUIRE_RETRIES} incomplete fetch attempt(s)" \
        "$t10_cmd names the target and the incomplete fetch"
    assert_contains "$(cat "$TMPROOT/t10.out")" "HTTP 502 on issue view (solo)" \
        "$t10_cmd surfaces the last fetch's own error"
    assert_eq "$(wc -l < "$CLAIM_POST_LOG" | tr -d ' ')" "0" "$t10_cmd sends no POST"
    assert_eq "$(label_count)" "0" "$t10_cmd leaves no label"
    t10_pr=$((t10_pr + 1))
done
t10_leftovers=$(cd "$TMPROOT" && find claims amend-snapshots -mindepth 1 | tr '\n' ' ')
assert_eq "$t10_leftovers" "" "refused claims leave no liveness marker, lock, or amend record"

echo "T11 fix: a racing lane that cannot read the target never reaches its POST"
export CLAIM_VIEW_FAIL="amend:always"
race_schedule together
unset CLAIM_VIEW_FAIL
assert_contains "$RACE_BROKEN" "amend exited with rc 1 before: test -e $CLAIM_RUN/arrived-amend" \
    "the schedule names the unreadable claimant"
assert_eq "$(race_rc amend)" 1 "the unreadable claimant fails closed"
assert_contains "$(cat "$CLAIM_RUN/amend.out")" "live labels unavailable after" \
    "the unreadable claimant reports the incomplete fetch"
assert_eq "$(race_rc review)" 1 "the gated peer is released, not left waiting"
assert_eq "$(wc -l < "$CLAIM_POST_LOG" | tr -d ' ')" "0" "neither lane POSTs"
assert_eq "$(label_count)" "0" "no lane label survives"
assert_eq "$(race_live_count)" 0 "no claimant outlives the schedule"
rm -rf "$CLAIM_RUN"
if [[ -e "$CLAIM_RUN" ]]; then
    bad "the unreadable schedule leaves rendezvous state behind"
else
    ok "the unreadable schedule leaves no rendezvous state behind"
fi

echo "T12 fix: a well-formed snapshot missing a requested field is incomplete"
t12_pr=4501
for t12_lane in review-claim:fleet:reviewing-mac-poolA \
        resolving-claim:fleet:resolving-mac-poolA \
        amending-claim:$AMEND_LABEL pr-claim:fleet:claim-mac-poolA; do
    t12_cmd="${t12_lane%%:*}" t12_label="${t12_lane#*:}"
    set_labels "fleet:reviewing-mac-poolZ"
    rc=0
    CLAIM_VIEW_FAIL="solo:always:partial" "$FLEET_CLAIM" "$t12_cmd" "$t12_pr" poolA \
        >"$TMPROOT/t12.out" 2>&1 || rc=$?
    assert_exit "$rc" 1 "$t12_cmd refuses a snapshot that omits labels, body or state"
    assert_eq "$(view_attempts solo)" "$FLEET_CLAIM_ACQUIRE_RETRIES" \
        "$t12_cmd re-reads a partial snapshot within the bounded budget"
    assert_contains "$(cat "$TMPROOT/t12.out")" \
        "refused on PR#${t12_pr}: live labels unavailable after ${FLEET_CLAIM_ACQUIRE_RETRIES} incomplete fetch attempt(s)" \
        "$t12_cmd names the partial snapshot as an incomplete fetch"
    assert_eq "$(wc -l < "$CLAIM_POST_LOG" | tr -d ' ')" "0" "$t12_cmd sends no POST"
    assert_eq "$(labels_flat)" "fleet:reviewing-mac-poolZ" \
        "$t12_cmd leaves the hidden foreign label as the only label"
    t12_pr=$((t12_pr + 1))

    set_labels
    rc=0
    CLAIM_VIEW_FAIL="solo:2:partial" "$FLEET_CLAIM" "$t12_cmd" "$t12_pr" poolA \
        >"$TMPROOT/t12.out" 2>&1 || rc=$?
    assert_exit "$rc" 0 "$t12_cmd recovers once a complete snapshot arrives"
    assert_eq "$(labels_flat)" "$t12_label" "$t12_cmd then claims its own label"
    "$FLEET_CLAIM" "${t12_cmd%-claim}-release" "$t12_pr" poolA >/dev/null 2>&1 || true
    t12_pr=$((t12_pr + 1))
done

echo "T13 fix: a dispatched review candidate must still be one on the live labels"
export CLAIM_BASE_LABEL=""
# admit <kind:lane> <pr> [live label...]: one dispatched claim by poolB.
admit() {
    local candidate="$1" pr="$2"
    shift 2
    set_labels "$@"
    ADMIT_RC=0
    FLEET_CLAIM_ADMIT="$candidate" "$FLEET_CLAIM" review-claim "$pr" poolB \
        >"$TMPROOT/t13.out" 2>&1 || ADMIT_RC=$?
}
assert_stale() {  # $1 = expected reason text, $2 = case name
    assert_exit "$ADMIT_RC" 1 "$2: refused"
    assert_contains "$(tail -n 1 "$TMPROOT/t13.out")" "$1" "$2: the last line names the reason"
    assert_eq "$(wc -l < "$CLAIM_POST_LOG" | tr -d ' ')" "0" "$2: no POST"
}
assert_admitted() {  # $1 = case name
    assert_exit "$ADMIT_RC" 0 "$1: claimed"
    assert_contains "$(labels_flat)" "$REVIEW_LABEL" "$1: the label is held"
    "$FLEET_CLAIM" review-release "$T13_PR" poolB >/dev/null 2>&1 || true
}
T13_PR=4600
FIRST=review:sonnet-reviewer
RECHECK=review:opus-reviewer
PLAN=planreview:opus-reviewer
for verdict in fleet:approved fleet:needs-fix fleet:has-nits; do
    admit "$FIRST" "$T13_PR" "$verdict"
    assert_stale "refused review #$T13_PR for sonnet-reviewer: live verdict label [$verdict]" \
        "first pass beside $verdict"
    for trigger in human:re-review fleet:changes-made; do
        admit "$FIRST" "$T13_PR" "$verdict" "$trigger"
        assert_admitted "first pass beside $verdict and $trigger"
    done
    admit "$RECHECK" "$T13_PR" "$verdict"
    assert_stale "required label [fleet:needs-opus-recheck] is not live" \
        "recheck beside $verdict alone"
    admit "$RECHECK" "$T13_PR" "$verdict" fleet:needs-opus-recheck
    assert_admitted "recheck owed beside $verdict"
done
admit "$FIRST" "$T13_PR"
assert_admitted "first pass on an unlabelled PR"
admit "$FIRST" "$T13_PR" fleet:needs-opus-recheck
assert_stale "live label [fleet:needs-opus-recheck]" "first pass on an escalated PR"
admit "$RECHECK" "$T13_PR" fleet:needs-opus-recheck
assert_admitted "recheck owed with no verdict"
admit "$FIRST" "$T13_PR" fleet:changes-made fleet:semantic-conflict
assert_stale "live label [fleet:semantic-conflict]" "a skip label outranks a re-review trigger"
export CLAIM_LIVE_STATE=MERGED
admit "$FIRST" "$T13_PR"
unset CLAIM_LIVE_STATE
assert_stale "live state is MERGED" "first pass on a merged PR"
admit "$PLAN" "$T13_PR"
assert_stale "required label [fleet:plan-review] is not live" "plan review after its label left"
admit "$PLAN" "$T13_PR" fleet:plan-review fleet:needs-human
assert_stale "live label [fleet:needs-human]" "plan review of a parked issue"
admit "$PLAN" "$T13_PR" fleet:plan-review
assert_admitted "plan review with its label live"
for verdict in fleet:approved fleet:needs-fix fleet:has-nits; do
    admit "$FIRST" "$T13_PR" "$verdict" "old human:re-review context"
    assert_stale "live verdict label [$verdict] and no re-review label" \
        "a re-review name inside another label, beside $verdict"
done
admit "$RECHECK" "$T13_PR" fleet:needs-fix "old fleet:needs-opus-recheck context"
assert_stale "required label [fleet:needs-opus-recheck] is not live" "an escalation name inside another label"
admit "$PLAN" "$T13_PR" "old fleet:plan-review context"
assert_stale "required label [fleet:plan-review] is not live" "the plan-review name inside another label"
admit "$FIRST" "$T13_PR" "old fleet:gated context" "old $REVIEW_LABEL context"
assert_admitted "a skip label and the caller's own claim named inside other labels"
admit nonsense:lane "$T13_PR"
assert_stale "refused nonsense #$T13_PR" "a candidate with no rules"

echo "T14 control: claims that are not a dispatched review owe no live reason"
admit "" "$T13_PR" fleet:needs-fix
assert_admitted "a smoke, replay or manual claim beside a verdict"
admit "$FIRST" "$T13_PR" fleet:needs-fix "$REVIEW_LABEL"
assert_exit "$ADMIT_RC" 0 "an incumbent keeps its claim after its own verdict"
assert_eq "$(wc -l < "$CLAIM_POST_LOG" | tr -d ' ')" "0" "the incumbent sends no POST"

echo "T15 fix: a candidate settled at any step of the claim is refused if any read could see it"
export CLAIM_CALLS="$TMPROOT/t15.calls"
settle_at() {  # $1 = call, $2 = change, $3... = admit's arguments
    export CLAIM_CHANGE_AT="$1:$2"
    shift 2
    : > "$CLAIM_CALLS"
    admit "$@"
    unset CLAIM_CHANGE_AT
}
settle_at 0 "" "$FIRST" "$T13_PR"
assert_exit "$ADMIT_RC" 0 "undisturbed claim: granted"
T15_CALLS=$(wc -l < "$CLAIM_CALLS" | tr -d ' ')
assert_eq "$T15_CALLS" "4" "undisturbed claim: a view, a POST and two confirming reads"
t15_case() {  # $1 = change, $2 = reason, $3... = admit's arguments
    local change="$1" reason="$2" call
    shift 2
    for (( call = 1; call <= T15_CALLS; call++ )); do
        settle_at "$call" "$change" "$@"
        assert_exit "$ADMIT_RC" 1 "$1 $change before call $call: refused"
        assert_contains "$(tail -n 1 "$TMPROOT/t13.out")" "$reason" "$1 $change before call $call: the last line names the reason"
        assert_absent "$(labels_flat)" "$REVIEW_LABEL" "$1 $change before call $call: no claim is left"
        [[ ! -e "$FLEET_CLAIMS_DIR/_prlabel-reviewing-poolB" ]] \
            && ok "$1 $change before call $call: no liveness marker is left" \
            || bad "$1 $change before call $call: a refused claim left its liveness marker"
    done
    settle_at "$((T15_CALLS + 1))" "$change" "$@"
    assert_exit "$ADMIT_RC" 0 "$1 $change after the last read: granted"
    "$FLEET_CLAIM" review-release "$T13_PR" poolB >/dev/null 2>&1 || true
}
rm -f "$FLEET_CLAIMS_DIR/_prlabel-reviewing-poolB"
t15_case +fleet:needs-fix "live verdict label [fleet:needs-fix]" "$FIRST" "$T13_PR"
t15_case -fleet:changes-made "live verdict label [fleet:approved]" "$FIRST" "$T13_PR" fleet:approved fleet:changes-made
t15_case -fleet:needs-opus-recheck "required label [fleet:needs-opus-recheck] is not live" "$RECHECK" "$T13_PR" fleet:needs-opus-recheck
t15_case -fleet:plan-review "required label [fleet:plan-review] is not live" "$PLAN" "$T13_PR" fleet:plan-review
for (( call = 1; call <= T15_CALLS; call++ )); do
    settle_at "$call" +fleet:needs-fix "" "$T13_PR"
    assert_exit "$ADMIT_RC" 0 "an ungated claim ignores a verdict before call $call"
    settle_at "$call" +fleet:needs-fix "$FIRST" "$T13_PR" "$REVIEW_LABEL"
    assert_exit "$ADMIT_RC" 0 "an incumbent ignores a verdict before call $call"
done
unset CLAIM_BASE_LABEL CLAIM_CALLS

echo "T16 fix: one agent holds one review claim at a time"
export CLAIM_TARGETS="$TMPROOT/targets" CLAIM_BASE_LABEL=""
MARKER="$FLEET_CLAIMS_DIR/_prlabel-reviewing-poolB"
VERDICT_MARKER="$FLEET_CLAIMS_DIR/_review-verdict-poolB"
ENGINE_TARGETS="$CLAIM_TARGETS/jakildev_IrredenEngine"
GAME_TARGETS="$CLAIM_TARGETS/jakildev_irreden"
held_labels() { race_labels_list "$1"; }
fresh_targets() {
    rm -rf "$CLAIM_TARGETS" "$MARKER" "$VERDICT_MARKER"
    : > "$CLAIM_POST_LOG"
}
# second_claim <claim-args...>
second_claim() {
    : > "$CLAIM_POST_LOG"
    SECOND_RC=0
    "$FLEET_CLAIM" "$@" >"$TMPROOT/t16.out" 2>&1 || SECOND_RC=$?
}
assert_refused_keeping_5001() {  # $1 = case name, $2 = the held repository
    assert_exit "$SECOND_RC" 1 "$1: refused"
    assert_eq "$(wc -l < "$CLAIM_POST_LOG" | tr -d ' ')" "0" "$1: no POST"
    assert_eq "$(cat "$MARKER")" "${2:-jakildev/IrredenEngine}#5001" "$1: the first claim keeps its marker"
}

fresh_targets
"$FLEET_CLAIM" review-claim 5001 poolB >/dev/null 2>&1
printf 'jakildev/IrredenEngine#5001\n' > "$VERDICT_MARKER"
second_claim review-claim 5002 poolB
assert_refused_keeping_5001 "a second number"
assert_contains "$(cat "$TMPROOT/t16.out")" "fleet-claim review-release 5001 poolB" \
    "the refusal names the release command"
assert_eq "$(held_labels "$ENGINE_TARGETS/5001")" "$REVIEW_LABEL" "the first label survives"
assert_eq "$(cat "$VERDICT_MARKER" 2>/dev/null)" "jakildev/IrredenEngine#5001" "the first verdict marker survives"

second_claim review-claim 5001 poolB
assert_exit "$SECOND_RC" 0 "the held number is still re-claimed"

echo "T16b: a release of another number leaves the held claim's markers"
printf 'jakildev/IrredenEngine#5001\n' > "$VERDICT_MARKER"
"$FLEET_CLAIM" review-release 5002 poolB >/dev/null 2>&1 || true
assert_eq "$(cat "$MARKER" 2>/dev/null)" "jakildev/IrredenEngine#5001" "the liveness marker stays"
assert_eq "$(cat "$VERDICT_MARKER" 2>/dev/null)" "jakildev/IrredenEngine#5001" "the verdict marker stays"
"$FLEET_CLAIM" review-release 5001 poolB >/dev/null 2>&1
[[ ! -e "$MARKER" && ! -e "$VERDICT_MARKER" ]] \
    && ok "releasing the held number removes both" \
    || bad "releasing the held number left a marker"

echo "T16c: a claim held in the other repository refuses too"
fresh_targets
"$FLEET_CLAIM" --repo game review-claim 5001 poolB >/dev/null 2>&1
second_claim review-claim 5002 poolB
assert_refused_keeping_5001 "a game claim, then an engine one" jakildev/irreden
assert_contains "$(cat "$TMPROOT/t16.out")" "fleet-claim --repo game review-release 5001 poolB" \
    "the refusal names the game release"

echo "T16c2: the same number in the other repository is another target"
for held_ns in engine game; do
    held_repo=jakildev/IrredenEngine held_dir="$ENGINE_TARGETS" other_ns=game
    [[ "$held_ns" == engine ]] || { held_repo=jakildev/irreden held_dir="$GAME_TARGETS" other_ns=engine; }
    fresh_targets
    "$FLEET_CLAIM" --repo "$held_ns" review-claim 5001 poolB >/dev/null 2>&1
    printf '%s#5001\n' "$held_repo" > "$VERDICT_MARKER"
    second_claim --repo "$other_ns" review-claim 5001 poolB
    assert_refused_keeping_5001 "$held_ns #5001, then $other_ns #5001" "$held_repo"
    assert_contains "$(cat "$TMPROOT/t16.out")" "review claim on $held_repo#5001" \
        "$held_ns held: the refusal names its repository"
    second_claim --repo "$other_ns" review-release 5001 poolB --require-verdict
    assert_exit "$SECOND_RC" 5 "$held_ns held: its verdict does not cover $other_ns #5001"
    "$FLEET_CLAIM" --repo "$other_ns" review-release 5001 poolB >/dev/null 2>&1
    assert_eq "$(cat "$MARKER" "$VERDICT_MARKER" 2>/dev/null | tr '\n' ' ')" "$held_repo#5001 $held_repo#5001 " \
        "$held_ns held: releasing $other_ns #5001 leaves both markers"
    second_claim --repo "$held_ns" review-claim 5001 poolB
    assert_exit "$SECOND_RC" 0 "$held_ns held: its own number is still re-claimed"
    printf '5001\n' > "$MARKER"
    second_claim --repo "$other_ns" review-claim 5001 poolB
    assert_exit "$SECOND_RC" 1 "$held_ns held: a marker with no repository refuses $other_ns #5001 too"
    assert_eq "$(held_labels "$held_dir/5001")" "$REVIEW_LABEL" "$held_ns held: its label survives"
done

echo "T16c2b: a marker with no repository belongs to the claim whose label is live"
for held_ns in engine game; do
    held_repo=jakildev/IrredenEngine held_dir="$ENGINE_TARGETS" other_ns=game other_dir="$GAME_TARGETS"
    [[ "$held_ns" == engine ]] || {
        held_repo=jakildev/irreden held_dir="$GAME_TARGETS" other_ns=engine other_dir="$ENGINE_TARGETS"
    }
    bare_markers() {
        printf '5001\n' > "$MARKER"
        printf '5001\n' > "$VERDICT_MARKER"
    }
    assert_bare_markers() {
        assert_eq "$(cat "$MARKER" "$VERDICT_MARKER" 2>/dev/null | tr '\n' ' ')" "5001 5001 " "$1"
    }
    fresh_targets
    "$FLEET_CLAIM" --repo "$held_ns" review-claim 5001 poolB >/dev/null 2>&1
    bare_markers
    second_claim --repo "$other_ns" review-release 5001 poolB --require-verdict
    assert_exit "$SECOND_RC" 5 "$held_ns held: a bare verdict does not cover $other_ns #5001"
    assert_bare_markers "$held_ns held: the refused release leaves both bare markers"
    second_claim --repo "$other_ns" review-release 5001 poolB
    assert_bare_markers "$held_ns held: an unguarded $other_ns release leaves them too"
    second_claim --repo "$other_ns" review-claim 5002 poolB
    assert_exit "$SECOND_RC" 1 "$held_ns held: so a second claim is still refused"
    assert_contains "$(cat "$TMPROOT/t16.out")" "review claim on $held_repo#5001" \
        "$held_ns held: and the refusal names the held claim"

    echo "gh: Server Error (HTTP 502)" > "$held_dir/5001.fail"
    second_claim --repo "$other_ns" review-release 5001 poolB --require-verdict
    assert_exit "$SECOND_RC" 5 "$held_ns unreadable: the guarded $other_ns release is refused"
    assert_contains "$(cat "$TMPROOT/t16.out")" "could not be read" "$held_ns unreadable: and says why"
    second_claim --repo "$other_ns" review-release 5001 poolB
    assert_bare_markers "$held_ns unreadable: the bare markers stay"
    rm -f "$held_dir/5001.fail"

    second_claim --repo "$held_ns" review-release 5001 poolB --require-verdict
    assert_exit "$SECOND_RC" 0 "$held_ns held: its own guarded release succeeds"
    [[ ! -e "$MARKER" && ! -e "$VERDICT_MARKER" ]] \
        && ok "$held_ns held: and removes both bare markers" \
        || bad "$held_ns held: its release left a bare marker"

    fresh_targets
    "$FLEET_CLAIM" --repo "$held_ns" review-claim 5001 poolB >/dev/null 2>&1
    mkdir -p "$other_dir/5001"
    race_labels_add "$other_dir/5001" "$REVIEW_LABEL"
    bare_markers
    second_claim --repo "$held_ns" review-release 5001 poolB --require-verdict
    assert_exit "$SECOND_RC" 5 "both held: a bare verdict proves neither"
    second_claim --repo "$held_ns" review-release 5001 poolB
    assert_exit "$SECOND_RC" 0 "both held: the unguarded $held_ns release succeeds"
    assert_bare_markers "both held: the markers stay for the $other_ns claim"
done

echo "T16c3: a failed release keeps the proof of the claim until the label is off"
fresh_targets
"$FLEET_CLAIM" review-claim 5001 poolB >/dev/null 2>&1
printf 'jakildev/IrredenEngine#5001\n' > "$VERDICT_MARKER"
echo "gh: Server Error (HTTP 502)" > "$ENGINE_TARGETS/5001.fail"
second_claim review-release 5001 poolB --require-verdict
assert_exit "$SECOND_RC" 1 "the release reports its failure"
rm -f "$ENGINE_TARGETS/5001.fail"
assert_eq "$(held_labels "$ENGINE_TARGETS/5001")" "$REVIEW_LABEL" "the label is still live"
second_claim review-claim 5002 poolB
assert_refused_keeping_5001 "a second claim after a failed release"
second_claim review-release 5001 poolB --require-verdict
assert_exit "$SECOND_RC" 0 "the same guarded release succeeds on a retry"
assert_eq "$(held_labels "$ENGINE_TARGETS/5001")" "" "and takes the label off"
[[ ! -e "$MARKER" && ! -e "$VERDICT_MARKER" ]] \
    && ok "and removes both markers" || bad "the retried release left a marker"
second_claim review-claim 5002 poolB
assert_exit "$SECOND_RC" 0 "so the next claim is granted"

echo "T16c4: a failed release takes no later claim on the same target off"
sweep_reviews() {  # $1 = when the label was added and, if long ago, claimed
    [[ "$1" != 2026-01-01* || ! -e "$MARKER" ]] || touch -t 202601010000 "$MARKER"
    CLAIM_ADDED_AT="$1" "$FLEET_CLAIM" cleanup --gh --repo jakildev/IrredenEngine \
        >"$TMPROOT/sweep.out" 2>&1 || true
}
DISPATCH_RECORD="$FLEET_STATE_DIR/dispatch/pane-1.json"
mkdir -p "${DISPATCH_RECORD%/*}" "$FLEET_ORPHANS_DIR"
clear_notes() { rm -f "$FLEET_ORPHANS_DIR"/*.json; }
count_notes() { find "$FLEET_ORPHANS_DIR" -type f | wc -l | tr -d ' '; }
for again in after-retry while-still-held older-queue; do
    fresh_targets
    clear_notes
    "$FLEET_CLAIM" review-claim 5001 poolB >/dev/null 2>&1
    echo "gh: Server Error (HTTP 502)" > "$ENGINE_TARGETS/5001.fail"
    second_claim review-release 5001 poolB
    assert_exit "$SECOND_RC" 1 "$again: the release fails"
    rm -f "$ENGINE_TARGETS/5001.fail"
    assert_eq "$(count_notes)" 1 "$again: the failure is noted for the sweep"
    [[ "$again" == while-still-held ]] || "$FLEET_CLAIM" review-release 5001 poolB >/dev/null 2>&1 || true
    second_claim review-claim 5001 poolB
    assert_exit "$SECOND_RC" 0 "$again: the same target is claimed again"
    [[ "$again" != older-queue ]] || printf \
        '{"repo":"jakildev/IrredenEngine","issue":5001,"label":"%s"}\n' "$REVIEW_LABEL" \
        > "$FLEET_ORPHANS_DIR/older.json"
    printf '{"agent":"poolB","target":"review:engine:5001"}\n' > "$DISPATCH_RECORD"
    sweep_reviews 2026-01-01T00:00:00Z
    assert_contains "$(cat "$TMPROOT/sweep.out")" "owner live: dispatch review:engine:5001" \
        "$again: the sweep finds the owner live"
    assert_eq "$(held_labels "$ENGINE_TARGETS/5001")" "$REVIEW_LABEL" "$again: the new claim survives cleanup"
    assert_eq "$(count_notes)" 1 "$again: one note stays while the label is on"
    second_claim review-claim 5002 poolB
    assert_refused_keeping_5001 "$again: a second target"
    rm -f "$DISPATCH_RECORD"
    sweep_reviews 2026-01-01T00:00:00Z
    assert_eq "$(held_labels "$ENGINE_TARGETS/5001")" "" "$again: with its owner gone the sweep removes it"
    sweep_reviews 2026-01-01T00:00:00Z
    assert_eq "$(count_notes)" 0 "$again: and the next pass drops the note"
done

echo "T16d: a marker whose label is gone is stale"
fresh_targets
printf 'jakildev/IrredenEngine#5001\n' > "$MARKER"
second_claim review-claim 5002 poolB
assert_exit "$SECOND_RC" 0 "the stale marker is overwritten"
assert_eq "$(cat "$MARKER")" "jakildev/IrredenEngine#5002" "and now names the new claim"

echo "T16e: a repository this host cannot see holds nothing; other failed reads refuse"
for unseen in "gh: Not Found (HTTP 404)" "gh: Resource not accessible by integration (HTTP 403)"; do
    fresh_targets
    printf 'jakildev/irreden#5001\n' > "$MARKER"
    mkdir -p "$GAME_TARGETS"
    echo "$unseen" > "$GAME_TARGETS/5001.fail"
    second_claim review-claim 5002 poolB
    assert_exit "$SECOND_RC" 0 "unseen repository ($unseen): claimed"
done
for broken in "gh: Server Error (HTTP 502)" "gh: API rate limit exceeded (HTTP 403)"; do
    fresh_targets
    printf 'jakildev/IrredenEngine#5001\n' > "$MARKER"
    mkdir -p "$ENGINE_TARGETS"
    echo "$broken" > "$ENGINE_TARGETS/5001.fail"
    second_claim review-claim 5002 poolB
    assert_refused_keeping_5001 "unreadable held claim ($broken)"
done
echo "T16f: the sweep reaches a claim on a target no open list holds"
# The stub lists no open PR, as for a merged one a smoke run still claims.
fresh_targets
"$FLEET_CLAIM" review-claim 5001 poolB >/dev/null 2>&1
sweep_reviews "$(date -u +%Y-%m-%dT%H:%M:%SZ)"
assert_eq "$(held_labels "$ENGINE_TARGETS/5001")" "$REVIEW_LABEL" "a claim inside its TTL is kept"
sweep_reviews 2026-01-01T00:00:00Z
assert_eq "$(held_labels "$ENGINE_TARGETS/5001")" "" "a claim past its TTL is removed"
second_claim review-claim 5002 poolB
assert_exit "$SECOND_RC" 0 "so the refusal ends and the agent claims again"
"$FLEET_CLAIM" review-release 5002 poolB >/dev/null 2>&1
"$FLEET_CLAIM" --repo game review-claim 5001 poolB >/dev/null 2>&1
mkdir -p "$ENGINE_TARGETS/5001"
race_labels_add "$ENGINE_TARGETS/5001" "$REVIEW_LABEL"
sweep_reviews 2026-01-01T00:00:00Z
assert_eq "$(held_labels "$ENGINE_TARGETS/5001")" "$REVIEW_LABEL" \
    "a game marker sends the sweep to no engine target"

echo "T16g: the sweep reaches a losing claim that could not take its label off"
WINNER_LABEL="fleet:reviewing-mac-poolA"
lose_5001() {  # a merged PR: in no open list, and the loser writes no marker
    fresh_targets
    clear_notes
    mkdir -p "$ENGINE_TARGETS/5001"
    race_labels_add "$ENGINE_TARGETS/5001" "$WINNER_LABEL"
    printf 'jakildev/IrredenEngine#5001\n' > "$FLEET_CLAIMS_DIR/_prlabel-reviewing-poolA"
    printf '{"agent":"poolA","target":"review:engine:5001"}\n' > "$DISPATCH_RECORD"
    touch "$ENGINE_TARGETS/5001.keep"
    second_claim review-claim 5001 poolB
    assert_exit "$SECOND_RC" 1 "$1: the second claimant loses"
    [[ ! -e "$MARKER" ]] && ok "$1: and has no marker" || bad "$1: the loser wrote a marker"
    assert_contains "$(held_labels "$ENGINE_TARGETS/5001")" "$REVIEW_LABEL" "$1: its label is left on"
}
OLD=2026-01-01T00:00:00Z

lose_5001 "recovery"
rm -f "$ENGINE_TARGETS/5001.keep"
sweep_reviews "$(date -u +%Y-%m-%dT%H:%M:%SZ)"
assert_contains "$(held_labels "$ENGINE_TARGETS/5001")" "$REVIEW_LABEL" "recovery: the grace is honoured"
sweep_reviews "$OLD"
assert_eq "$(held_labels "$ENGINE_TARGETS/5001")" "$WINNER_LABEL" "recovery: only the losing label goes"
sweep_reviews "$OLD"
assert_eq "$(count_notes)" 0 "recovery: the note goes once the label reads gone"

lose_5001 "outage"
for _ in 1 2 3; do sweep_reviews "$OLD"; done
[[ "$(count_notes)" -le 2 ]] && ok "outage: repeated failures do not pile up notes" \
    || bad "outage: $(count_notes) notes after three failed passes"
echo "gh: Server Error (HTTP 502)" > "$ENGINE_TARGETS/5001.fail"
find "$FLEET_ORPHANS_DIR" -type f -exec touch -t 202601010000 {} +
sweep_reviews "$OLD"
[[ "$(count_notes)" -ge 1 ]] && ok "outage: an unreadable target keeps its note, however old" \
    || bad "outage: the note was dropped unread"
rm -f "$ENGINE_TARGETS/5001.fail" "$ENGINE_TARGETS/5001.keep"
sweep_reviews "$OLD"
assert_eq "$(held_labels "$ENGINE_TARGETS/5001")" "$WINNER_LABEL" "outage: the label goes once GitHub is back"

lose_5001 "reacquired"
rm -f "$ENGINE_TARGETS/5001.keep"
printf '{"agent":"poolB","target":"review:engine:5001"}\n' > "$DISPATCH_RECORD"
second_claim review-claim 5001 poolB
assert_exit "$SECOND_RC" 0 "reacquired: the agent takes the label up again"
sweep_reviews "$OLD"
assert_contains "$(held_labels "$ENGINE_TARGETS/5001")" "$REVIEW_LABEL" \
    "reacquired: the old note does not take the live claim off"

lose_5001 "other repository"
rm -f "$ENGINE_TARGETS/5001.keep"
clear_notes
printf '{"repo":"jakildev/irreden","issue":5001,"label":"%s"}\n' "$REVIEW_LABEL" \
    > "$FLEET_ORPHANS_DIR/game.json"
sweep_reviews "$OLD"
assert_contains "$(held_labels "$ENGINE_TARGETS/5001")" "$REVIEW_LABEL" \
    "other repository: its note sends an engine sweep nowhere"
assert_eq "$(count_notes)" 1 "other repository: and waits for that repository's sweep"
clear_notes
rm -f "$DISPATCH_RECORD"

echo "T16h: a claim that succeeds during a sweep keeps its label and still excludes a second target"
export FLEET_CLAIM CLAIM_CALLS="$TMPROOT/t16h.calls" DISPATCH_RECORD MARKER
export H_OUT="$TMPROOT/t16h" CLAIM_ADDED_AT="$OLD"
LABEL_5001="$ENGINE_TARGETS/5001"
cat > "$TMPROOT/reclaim" <<'RECLAIM'
#!/usr/bin/env bash
# poolB's next session claims 5001 while the first session's sweep goes on. The
# sweep's call is held until that claim ended, or waits for the sweep.
(
    [[ "$H_CLAIM" != released ]] || "$FLEET_CLAIM" review-release 5001 poolB || true
    rc=0
    "$FLEET_CLAIM" review-claim 5001 poolB || rc=$?
    if [[ "$H_RECORD" == recorded ]]; then
        printf '{"agent":"poolB","target":"review:engine:5001"}\n' > "$DISPATCH_RECORD"
    fi
    echo "$rc" > "$H_OUT.rc"
) > "$H_OUT.reclaim" 2>&1 &
for (( i = 0; i < 15; i++ )); do
    [[ ! -s "$H_OUT.rc" ]] || exit 0
    sleep 0.1
done
RECLAIM
cat > "$TMPROOT/sweep" <<'SWEEP'
#!/usr/bin/env bash
"$FLEET_CLAIM" cleanup --gh --repo jakildev/IrredenEngine > "$H_OUT.sweep" 2>&1 || true
SWEEP
chmod +x "$TMPROOT/reclaim" "$TMPROOT/sweep"
stale_5001() {  # poolB's label from a session that ended, on a merged PR
    fresh_targets
    clear_notes
    rm -f "$DISPATCH_RECORD" "$H_OUT".*
    mkdir -p "$LABEL_5001"
    race_labels_add "$LABEL_5001" "$REVIEW_LABEL"
    printf 'jakildev/IrredenEngine#5001\n' > "$MARKER"
    touch -t 202601010000 "$MARKER"
    : > "$CLAIM_CALLS"
}
# held_5001 <case>: the claim that succeeded holds 5001 and nothing else does.
held_5001() {
    local labels marker
    labels=$(held_labels "$LABEL_5001")
    marker=$(cat "$MARKER" 2>/dev/null)
    CLAIM_CALLS="" second_claim review-claim 5002 poolB
    [[ "$labels" == "$REVIEW_LABEL" && "$marker" == "jakildev/IrredenEngine#5001" && "$SECOND_RC" -eq 1 ]] \
        && ok "$1" || bad "$1 (labels [$labels], marker [$marker], second claim exit $SECOND_RC)"
}
# during_<first> <next claim> <record or -> <call>: one interleaving, on its own
# fleet state. Each runs in a subshell and prints its results.
during_sweep() {
    export H_CLAIM="$1" H_RECORD="$2"
    stale_5001
    CLAIM_CHANGE_AT="$3:run:$TMPROOT/reclaim" "$TMPROOT/sweep"
    for (( i = 0; i < 600; i++ )); do [[ ! -s "$H_OUT.rc" ]] || break; sleep 0.1; done
    assert_eq "$(cat "$H_OUT.rc" 2>/dev/null)" 0 "$1, $2, sweep call $3: the claim succeeds"
    held_5001 "$1, $2, sweep call $3: and stays held"
}
no_claim_yet() { [[ "$1" == already-held ]] || rm -r "$LABEL_5001" "$MARKER"; }
during_claim() {
    stale_5001
    no_claim_yet "$1"
    CLAIM_CHANGE_AT="$3:run:$TMPROOT/sweep" second_claim review-claim 5001 poolB
    assert_exit "$SECOND_RC" 0 "$1, a sweep before claim call $3: the claim succeeds"
    held_5001 "$1, a sweep before claim call $3: and stays held"
}
own_state() {  # $1 = folder: point every fleet path of this subshell at it
    mkdir -p "$1"/{claims,state/dispatch,orphans,bin}
    export FLEET_CLAIMS_DIR="$1/claims" FLEET_STATE_DIR="$1/state" FLEET_ORPHANS_DIR="$1/orphans" \
        CLAIM_TARGETS="$1/targets" CLAIM_CALLS="$1/calls" CLAIM_POST_LOG="$1/posts" H_OUT="$1/out" \
        MARKER="$1/claims/_prlabel-reviewing-poolB" DISPATCH_RECORD="$1/state/dispatch/pane-1.json"
    VERDICT_MARKER="$1/claims/_review-verdict-poolB"
    LABEL_5001="$CLAIM_TARGETS/jakildev_IrredenEngine/5001"
    cp "$TMPROOT/reclaim" "$TMPROOT/sweep" "$1/bin/"
    TMPROOT="$1/bin"
}
UNDISTURBED=$(
    own_state "$TMPROOT/t16h-calls"
    stale_5001
    "$TMPROOT/sweep"
    [[ -z "$(held_labels "$LABEL_5001")" ]] || echo "label kept"
    grep -q '^issue edit' "$CLAIM_CALLS" || echo "no removal"
    wc -l < "$CLAIM_CALLS" | tr -d ' '
)
SWEEP_CALLS="${UNDISTURBED##*$'\n'}"
[[ "$UNDISTURBED" == "$SWEEP_CALLS" ]] && ok "undisturbed sweep: the stale label goes, in $SWEEP_CALLS calls" \
    || bad "undisturbed sweep: $UNDISTURBED"
INTERLEAVED=() SLOT_PIDS=()
for next in released already-held; do
    for record in recorded unrecorded; do
        for (( call = 1; call <= SWEEP_CALLS; call++ )); do
            INTERLEAVED+=("during_sweep $next $record $call")
        done
    done
done
for next in fresh already-held; do
    stale_5001
    no_claim_yet "$next"
    second_claim review-claim 5001 poolB
    for (( call = $(wc -l < "$CLAIM_CALLS"); call > 0; call-- )); do
        INTERLEAVED+=("during_claim $next - $call")
    done
done
for (( slot = 0; slot < 4; slot++ )); do
    for (( n = slot; n < ${#INTERLEAVED[@]}; n += 4 )); do
        # shellcheck disable=SC2086
        ( own_state "$TMPROOT/t16h-$n"; ${INTERLEAVED[n]} ) > "$TMPROOT/t16h-$n.log" 2>&1 || true
    done &
    SLOT_PIDS[slot]=$!
done
for slot in "${SLOT_PIDS[@]}"; do wait "$slot" || true; done
for (( n = 0; n < ${#INTERLEAVED[@]}; n++ )); do
    kept=$(grep -c '^  ok: ' "$TMPROOT/t16h-$n.log" || true)
    [[ "$kept" == 2 ]] && ok "${INTERLEAVED[n]}: the claim succeeds and stays held" \
        || bad "${INTERLEAVED[n]}: $(grep -v '^  ok: ' "$TMPROOT/t16h-$n.log")"
done

echo "T16i: a rival's forced sweep leaves a review claim that is being changed"
LOCK="$FLEET_STATE_DIR/review-locks/poolB"
for holder in live dead; do
    stale_5001
    mkdir -p "$LOCK"
    # The live holder is this suite itself, the dead one a shell that ended.
    if [[ "$holder" == live ]]; then echo $$; else sh -c 'echo $$'; fi > "$LOCK/pid"
    echo "$holder" > "$LOCK/token"
    CLAIM_CALLS="" second_claim review-claim 5001 poolA
    if [[ "$holder" == live ]]; then
        assert_exit "$SECOND_RC" 1 "live holder: poolA does not take the target"
        assert_eq "$(held_labels "$LABEL_5001")" "$REVIEW_LABEL" "live holder: poolB's label stays"
        CLAIM_CALLS="" FLEET_REVIEW_LOCK_WAIT_SECS=1 second_claim review-release 5001 poolB
        assert_exit "$SECOND_RC" 1 "live holder: a release gives up after its wait"
        assert_contains "$(cat "$TMPROOT/t16.out")" "Retry the same command" "live holder: and says to retry"
        assert_eq "$(held_labels "$LABEL_5001") $(cat "$MARKER")" "$REVIEW_LABEL jakildev/IrredenEngine#5001" \
            "live holder: with label and marker in place"
        rm -r "$LOCK"
    else
        assert_exit "$SECOND_RC" 0 "dead holder: poolA sweeps the stale label and takes the target"
        assert_eq "$(held_labels "$LABEL_5001")" "$WINNER_LABEL" "dead holder: only poolA's label is on"
        "$FLEET_CLAIM" review-release 5001 poolA >/dev/null 2>&1 || true
    fi
done
[[ -z "$(ls "$FLEET_STATE_DIR/review-locks")" ]] && ok "no lock is left behind" \
    || bad "locks left behind: $(ls "$FLEET_STATE_DIR/review-locks")"
clear_notes
unset CLAIM_TARGETS CLAIM_BASE_LABEL CLAIM_CALLS CLAIM_ADDED_AT

summarize "fleet-claim cross-lane mutex"
