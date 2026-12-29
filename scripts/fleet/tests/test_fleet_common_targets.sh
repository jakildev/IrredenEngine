#!/usr/bin/env bash
# Tests for fleet-common.sh's dispatch-target grammar: fleet_parse_target,
# fleet_repo_ns, the FLEET_TARGET_CLAIM / FLEET_TARGET_RELEASE tables, and
# fleet_release_assignment. This is the ONE definition of what a well-formed
# `<kind>:<repo>:<N>[:<extra>]` is — fleet-dispatcher (claim), fleet-dispatch-wrap
# (export), and fleet_task_class.py (produce) all read it — so a drift here
# would strand a claim the dispatcher took for a target the wrap then refuses.
#
# Hermetic: fleet-claim is stubbed on PATH and every call logged.

set -uo pipefail

SCRIPT_DIR=$(cd "$(dirname "$0")/.." && pwd)
# shellcheck source=scripts/fleet/tests/lib_assert.sh
source "$(dirname "$0")/lib_assert.sh"

COMMON="$SCRIPT_DIR/fleet-common.sh"
if [[ ! -f "$COMMON" ]]; then
    echo "SKIP: missing $COMMON" >&2
    exit 3
fi
# shellcheck source=/dev/null
source "$COMMON"
if ! declare -F fleet_parse_target >/dev/null; then
    bad "fleet-common.sh defines no fleet_parse_target (pre-target tree)"
    summarize "fleet-common dispatch-target tests"
fi

TMPROOT=$(mktemp -d)
cleanup() { rm -rf "$TMPROOT"; }
trap cleanup EXIT
export FLEET_CLAIM_LOG="$TMPROOT/fleet-claim.log"
mkdir -p "$TMPROOT/bin"
cat > "$TMPROOT/bin/fleet-claim" <<'EOF'
#!/usr/bin/env bash
printf '%s\n' "$*" >> "$FLEET_CLAIM_LOG"
exit 0
EOF
chmod +x "$TMPROOT/bin/fleet-claim"
export PATH="$TMPROOT/bin:$PATH"

parse() { fleet_parse_target "$1" && printf '%s|%s|%s|%s\n' \
    "$FLEET_TARGET_KIND" "$FLEET_TARGET_REPO" "$FLEET_TARGET_NUM" "$FLEET_TARGET_EXTRA"; }

echo "T1: well-formed targets parse into their parts"
assert_eq "$(parse task:engine:1969)" "task|engine|1969|" "task target"
assert_eq "$(parse stack:game:344:397)" "stack|game|344|397" "stack target carries its base PR as extra"
assert_eq "$(parse review:engine:3074)" "review|engine|3074|" "review target"
assert_eq "$(parse planreview:game:605)" "planreview|game|605|" "planreview target"
assert_eq "$(parse verdict-replay:engine:4483)" "verdict-replay|engine|4483|" \
    "verdict-replay target keeps its hyphenated kind, repo and PR"
assert_eq "$(fleet_target_key verdict-replay:game:12)" "verdict-replay-game-12" \
    "verdict-replay key is distinct from the review key of the same PR"
assert_eq "${FLEET_TARGET_CLAIM[verdict-replay]:-}|${FLEET_TARGET_LABEL[verdict-replay]:-}" \
    "review-claim|fleet:reviewing-" "verdict-replay takes the reviewing claim and label"
assert_eq "$(parse merge:engine:3455)" "merge|engine|3455|" "merge target (the claimless kind)"

echo "T2: every kind in the claim table parses, and the two tables agree"
for kind in "${!FLEET_TARGET_CLAIM[@]}"; do
    fleet_parse_target "$kind:engine:1" \
        && ok "kind '$kind' parses" || bad "kind '$kind' refused by the parser"
    [[ -n "${FLEET_TARGET_RELEASE[$kind]+x}" ]] \
        && ok "kind '$kind' has a release arm" || bad "kind '$kind' has no release arm"
done
assert_eq "${#FLEET_TARGET_CLAIM[@]}" "${#FLEET_TARGET_RELEASE[@]}" "claim and release tables are the same size"

# On a pre-fix tree the table is absent; declare it empty so the assertions
# below fail rather than abort on an unbound subscript (positive control).
declare -p FLEET_TARGET_LABEL >/dev/null 2>&1 || declare -A FLEET_TARGET_LABEL=()
echo "T2b: the label table names the prefix each kind's claim arm actually writes"
# fleet_completion.py is handed `<prefix><host>-<agent>` composed from this
# table, so a drift from fleet-claim's own prefixes would read every exit as
# `finished`. Lift each claim arm's prefix from the fleet-claim source.
FLEET_CLAIM_SRC="$SCRIPT_DIR/fleet-claim"
claim_arm_prefix() {  # $1 = claim subcommand -> the `fleet:<x>-` its arm writes
    if [[ "$1" == claim ]]; then
        # cmd_claim composes the task label inline rather than via _cmd_pr_label_claim.
        sed -n '/^cmd_claim()/,/^}/p' "$FLEET_CLAIM_SRC" | grep -o 'fleet:claim-' | head -n 1
    else
        # An arm that runs under a lock keeps its body in _<name>_locked.
        sed -n -e "/^cmd_${1//-/_}()/,/^}/p" -e "/^_${1//-/_}_locked()/,/^}/p" "$FLEET_CLAIM_SRC" | grep -o '"fleet:[a-z]*-"' | head -n 1 | tr -d '"'
    fi
}
for kind in "${!FLEET_TARGET_CLAIM[@]}"; do
    [[ -n "${FLEET_TARGET_LABEL[$kind]+x}" ]] \
        && ok "kind '$kind' has a label prefix" || bad "kind '$kind' has no label prefix"
    if [[ -z "${FLEET_TARGET_CLAIM[$kind]}" ]]; then
        # A claimless kind takes no lock and writes no label: all three arms empty.
        [[ -z "${FLEET_TARGET_RELEASE[$kind]}" && -z "${FLEET_TARGET_LABEL[$kind]}" ]] \
            && ok "claimless kind '$kind' has empty release and label arms" \
            || bad "claimless kind '$kind' must have empty release and label arms"
        continue
    fi
    assert_eq "${FLEET_TARGET_LABEL[$kind]:-}" "$(claim_arm_prefix "${FLEET_TARGET_CLAIM[$kind]}")" \
        "kind '$kind': label prefix matches fleet-claim's ${FLEET_TARGET_CLAIM[$kind]} arm"
done
assert_eq "${FLEET_TARGET_CLAIM[merge]+set}" "set" "merge is a kind"
assert_eq "${FLEET_TARGET_CLAIM[merge]-absent}" "" "merge is claimless"

echo "T2c: first-abandon release is exactly the marker-vouched prefix set"
marker_prefixes=$(sed -n '/^_stamp_label_claim_liveness()/,/^}/p' "$FLEET_CLAIM_SRC" \
    | grep -o 'fleet:\(reviewing\|resolving\|planning\)-' | sort -u)
release_prefixes=""
for kind in "${!FLEET_TARGET_LABEL[@]}"; do
    if fleet_target_releases_on_first_abandon "$kind"; then
        release_prefixes+="${FLEET_TARGET_LABEL[$kind]}"$'\n'
    fi
done
release_prefixes=$(printf '%s' "$release_prefixes" | sort -u)
assert_eq "$release_prefixes" "$marker_prefixes" "predicate prefix set matches liveness-marker arm"
fleet_target_releases_on_first_abandon review \
    && ok "review releases on first abandon" || bad "review retained on first abandon"
fleet_target_releases_on_first_abandon task \
    && bad "task released on first abandon" || ok "task keeps retry-once behavior"

echo "T2d: fleet_target_key and fleet_pane_worktrees"
assert_eq "$(fleet_target_key task:engine:1969)" "task-engine-1969" "target key"
assert_eq "$(fleet_target_key stack:game:344:397)" "stack-game-344-397" "stack key keeps the base"
WT_ROOT=$(mktemp -d)
mkdir -p "$WT_ROOT/.claude/worktrees/pool-3" "$WT_ROOT/creations/game/.claude/worktrees/pool-3" \
    "$WT_ROOT/.claude/worktrees/pool-4"
assert_eq "$(fleet_pane_worktrees pool-3 "$WT_ROOT" | tr '\n' ' ')" \
    "$WT_ROOT/.claude/worktrees/pool-3 $WT_ROOT/creations/game/.claude/worktrees/pool-3 " \
    "engine worktree then its game twin"
assert_eq "$(fleet_pane_worktrees pool-4 "$WT_ROOT" | tr '\n' ' ')" \
    "$WT_ROOT/.claude/worktrees/pool-4 " "engine-only pane lists one"
assert_eq "$(fleet_pane_worktrees pool-9 "$WT_ROOT")" "" "unknown pane lists nothing (exit 0)"
rm -rf "$WT_ROOT"

echo "T3: malformed targets are refused with every part left empty"
for bad_target in "" "bogus:engine:1" "task:other:1" "task:engine:abc" "task:engine:" "task" ":engine:1" "task::1"; do
    if fleet_parse_target "$bad_target"; then
        bad "'$bad_target' accepted"
    else
        [[ -z "$FLEET_TARGET_KIND$FLEET_TARGET_REPO$FLEET_TARGET_NUM$FLEET_TARGET_EXTRA" ]] \
            && ok "'$bad_target' refused, parts cleared" || bad "'$bad_target' refused but parts leaked"
    fi
done

echo "T4: fleet_repo_ns yields the global --repo flag for game only"
fleet_repo_ns game
assert_eq "${FLEET_NS[*]}" "--repo game" "game -> --repo game"
fleet_repo_ns engine
assert_eq "${#FLEET_NS[@]}" "0" "engine -> no flag"
fleet_repo_ns ""
assert_eq "${#FLEET_NS[@]}" "0" "empty -> no flag"

echo "T5: fleet_release_assignment routes each kind to its release arm"
release() { : > "$FLEET_CLAIM_LOG"; fleet_release_assignment "$1" pool-3; cat "$FLEET_CLAIM_LOG"; }
assert_eq "$(release task:engine:10)" "release 10" "task -> plain release (drops lock, label, reservation)"
assert_eq "$(release stack:game:344:397)" "--repo game release 344" "stack -> plain release, game namespaced"
assert_eq "$(release feedback:engine:50)" "amending-release 50 pool-3" "feedback -> amending-release under the agent"
assert_eq "$(release conflict:engine:2417)" "resolving-release 2417 pool-3" "conflict -> resolving-release"
assert_eq "$(release plan:game:7)" "--repo game planning-release 7 pool-3" "plan -> planning-release (#2197)"
assert_eq "$(release review:engine:3074)" "review-release 3074 pool-3" "review -> review-release"
assert_eq "$(release planreview:engine:605)" "review-release 605 pool-3" "planreview -> review-release"
assert_eq "$(release smoke:engine:3087)" "review-release 3087 pool-3" "smoke -> review-release"
assert_eq "$(release verdict-replay:game:12)" "--repo game review-release 12 pool-3" \
    "verdict-replay -> review-release, game namespaced"
assert_eq "$(release merge:engine:3455)" "" "merge -> nothing to release (claimless)"
assert_eq "$(release bogus:engine:1)" "" "a malformed target releases nothing"

summarize "fleet-common dispatch-target tests"
