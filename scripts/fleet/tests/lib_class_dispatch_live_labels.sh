# The real fleet-claim over a gh stub holding each target's live labels, one per
# line, in $LIVE_LABELS/<N>. $LIVE_WAITS/<N> is its comment thread, and
# $LIVE_LABELS/<N>.wait the labels that replace the live ones as the decline-wait
# check reads them.
REAL_CLAIM_BIN="$TMPROOT/real-claim-bin"; mkdir -p "$REAL_CLAIM_BIN"
export LIVE_LABELS="$TMPROOT/live-labels"; mkdir -p "$LIVE_LABELS"
export LIVE_POSTS="$TMPROOT/live-posts"
export LIVE_WAITS="$TMPROOT/live-waits"; mkdir -p "$LIVE_WAITS"
LIVE_LINTS="$(PYTHONPATH="$SCRIPT_DIR" python3 -c \
    'import fleet_review_checks; print(*sorted(fleet_review_checks.REQUIRED))' | tr -d '\r')"
export LIVE_LINTS
ln -s "$SCRIPT_DIR/fleet-claim" "$REAL_CLAIM_BIN/fleet-claim"
cat > "$REAL_CLAIM_BIN/gh" <<'EOF'
#!/usr/bin/env bash
shopt -s extglob
emit() { awk 'BEGIN { printf "[" } { printf "%s{\"name\":\"%s\"}", (NR > 1 ? "," : ""), $0 } END { printf "]" }' "$LIVE_LABELS/$1"; }
case "${1:-} ${2:-}" in
    "issue view"|"pr view") printf '{"state":"OPEN","body":"","labels":%s}\n' "$(emit "$3")" ;;
    "issue edit")
        [[ "$6" == --remove-label ]] || exit 0
        kept=$(grep -vxF -- "$7" "$LIVE_LABELS/$3" || true)
        printf '%s' "${kept:+$kept$'\n'}" > "$LIVE_LABELS/$3" ;;
    "api repos/"*"/comments?per_page=100")
        n="${2#*/issues/}"; n="${n%%/*}"
        [[ ! -f "$LIVE_LABELS/$n.wait" ]] || mv "$LIVE_LABELS/$n.wait" "$LIVE_LABELS/$n"
        cat "$LIVE_WAITS/$n" 2>/dev/null || echo '[]' ;;
    "api repos/"*"/actions/runs/9") echo '{"status":"in_progress"}' ;;
    "api repos/"*/commits/one/check-runs?per_page=100)
        jq -cn --arg jobs "$LIVE_LINTS" '{check_runs: ($jobs | split(" ") | to_entries | map({id:(.key+1),name:.value,status:"completed",conclusion:"success"}))}' ;;
    "api repos/"*/pulls/+([0-9])|"api repos/"*/issues/+([0-9]))
        n="${2##*/}"
        printf '{"state":"open","draft":false,"mergeable":true,"head":{"sha":"one"},"base":{"ref":"master"},"labels":%s}\n' "$(emit "$n")" ;;
    "api repos/"*)
        n="${2#*/issues/}"; n="${n%%/*}"; posted=""
        for arg in "$@"; do [[ "$arg" == "labels[]="* ]] && posted="${arg#labels\[\]=}"; done
        if [[ -n "$posted" ]]; then
            printf '%s\n' "$posted" >> "$LIVE_LABELS/$n"
            printf '%s %s\n' "$n" "$posted" >> "$LIVE_POSTS"
            emit "$n"
        else
            printf '[%s]\n' "$(emit "$n")"
        fi ;;
esac
EOF
chmod +x "$REAL_CLAIM_BIN/gh"
live() {  # $1 = target, $2... = its labels; one empty string = none
    local target="$1"; shift
    printf '%s' "${1:+$(printf '%s\n' "$@")$'\n'}" > "$LIVE_LABELS/$target"
}
live_tick() {  # $1 = role, $2 = ticks, $3 = first-pass review class
    : > "$LIVE_POSTS"
    tick "$1" "$2" PATH="$REAL_CLAIM_BIN:$PATH" FLEET_CLAIMS_DIR="$TMPROOT/live-claims" \
        FLEET_TEST_HOST=mac FLEET_CLAIM_NO_SLEEP=1 FLEET_RUNTIMES=claude \
        FLEET_REVIEW_FIRST_PASS_CLASS="$3" FLEET_CHECKS_RED_NOW=1001
}
# Stands for the pane's last review session releasing its claim. A claim left
# unreleased refuses the pane's next review claim.
session_over() { rm -f "$TMPROOT/live-claims/_prlabel-reviewing-pool-1"; }
