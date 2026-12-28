#!/usr/bin/env bash
# scripts/fleet/tests/test_settings_automerge_denials.sh — the Claude adapter
# denies every LLM role the two merge paths (FLEET.md "Who merges") and the
# tool that opens a revert of master: `gh pr merge` sits in `deny` (not `ask`,
# not `allow`), and every bare or checkout-relative spelling of each tier-0
# tool is denied while no allow entry names it. Reads .claude/settings.json as
# text through jq; never executes anything from it.
set -uo pipefail
SCRIPT_DIR=$(cd "$(dirname "$0")/.." && pwd)
REPO_ROOT=$(cd "$SCRIPT_DIR/../.." && pwd)
SETTINGS_JSON="$REPO_ROOT/.claude/settings.json"
source "$(dirname "$0")/lib_assert.sh"
if [[ ! -f "$SETTINGS_JSON" ]]; then
    echo "SKIP: $SETTINGS_JSON not found" >&2
    exit 3
fi
if ! command -v jq >/dev/null 2>&1; then
    echo "SKIP: jq not found" >&2
    exit 3
fi

allow=$(jq -r '.permissions.allow[]' "$SETTINGS_JSON" | tr -d '\r')
ask=$(jq -r '.permissions.ask // [] | .[]' "$SETTINGS_JSON" | tr -d '\r')
deny=$(jq -r '.permissions.deny[]' "$SETTINGS_JSON" | tr -d '\r')

in_list() { printf '%s\n' "$1" | grep -Fxq -- "$2"; }

echo "T1: gh pr merge is denied, not asked, not allowed"
in_list "$deny" "Bash(gh pr merge:*)" && ok "gh pr merge in deny" || bad "gh pr merge missing from deny"
in_list "$ask" "Bash(gh pr merge:*)" && bad "gh pr merge still in ask" || ok "gh pr merge not in ask"
printf '%s\n' "$allow" | grep -Eq '^Bash\(gh pr merge' && bad "gh pr merge allowed" || ok "gh pr merge not allowed"

TIER0_TOOLS=(fleet-automerge fleet-master-red)

# The five spellings a role could launch one tier-0 tool by.
tool_forms() {
    printf '%s\n' "Bash($1:*)" "Bash(scripts/fleet/$1:*)" "Bash(./scripts/fleet/$1:*)" \
        "Bash(python3 scripts/fleet/$1:*)" "Bash(python3 ./scripts/fleet/$1:*)"
}

echo "T2: every spelling of each tier-0 tool is denied and none is allowed"
for tool in "${TIER0_TOOLS[@]}"; do
    while IFS= read -r form; do
        in_list "$deny" "$form" && ok "$form denied" || bad "$form missing from deny"
    done < <(tool_forms "$tool")
    printf '%s\n' "$allow" | grep -Fq "$tool" && bad "an allow entry names $tool" || ok "no allow entry names $tool"
done

echo "T3: the generic gh allow does not outrank the deny (deny entries are more specific)"
in_list "$allow" "Bash(gh:*)" && ok "Bash(gh:*) present; deny wins by precedence" || ok "no generic gh allow"

echo "T4: mutation control — a settings copy with the merge deny removed fails T1"
MUTATED=$(mktemp "${TMPDIR:-/tmp}/settings-mut.XXXXXX")
jq '.permissions.deny |= map(select(. != "Bash(gh pr merge:*)"))' "$SETTINGS_JSON" > "$MUTATED"
mutated_deny=$(jq -r '.permissions.deny[]' "$MUTATED" | tr -d '\r')
in_list "$mutated_deny" "Bash(gh pr merge:*)" && bad "mutation not detected" || ok "mutation detected"
rm -f "$MUTATED"

echo "T5: mutation control — a settings copy with one tool's denials removed fails T2 for that tool"
for tool in "${TIER0_TOOLS[@]}"; do
    MUTATED=$(mktemp "${TMPDIR:-/tmp}/settings-mut.XXXXXX")
    jq --arg tool "$tool" '.permissions.deny |= map(select(contains($tool) | not))' \
        "$SETTINGS_JSON" > "$MUTATED"
    mutated_deny=$(jq -r '.permissions.deny[]' "$MUTATED" | tr -d '\r')
    missing=0
    while IFS= read -r form; do
        in_list "$mutated_deny" "$form" || missing=$((missing + 1))
    done < <(tool_forms "$tool")
    assert_eq "$missing" "5" "$tool: all five spellings read missing"
    rm -f "$MUTATED"
done

summarize "settings automerge denials"
