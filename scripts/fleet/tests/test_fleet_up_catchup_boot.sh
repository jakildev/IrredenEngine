#!/usr/bin/env bash
# Hermetic truth table for fleet-up's one-shot platform-catchup boot predicate.

set -uo pipefail

SCRIPT_DIR=$(cd "$(dirname "$0")/.." && pwd)
source "$(dirname "$0")/lib_preflight.sh"
FLEET_UP="$SCRIPT_DIR/fleet-up"
SKILL="$SCRIPT_DIR/../../.claude/skills/platform-catchup/SKILL.md"
[[ -f "$FLEET_UP" ]] || { echo "SKIP: fleet-up not found at $FLEET_UP" >&2; exit 3; }
[[ -f "$SKILL" ]] || { echo "SKIP: platform-catchup skill not found at $SKILL" >&2; exit 3; }

# shellcheck source=/dev/null
source "$SCRIPT_DIR/tests/lib_assert.sh"

TMPROOT=""
cleanup() { [[ -n "$TMPROOT" && -d "$TMPROOT" ]] && rm -rf "$TMPROOT"; }
trap cleanup EXIT
TMPROOT=$(mktemp -d)

BLOCK="$TMPROOT/catchup-boot-block.sh"
sed -n '/^# --- platform catchup boot trigger (begin) ---$/,/^# --- platform catchup boot trigger (end) ---$/p' "$FLEET_UP" > "$BLOCK"
[[ -s "$BLOCK" ]] && ok "T0: boot predicate block is delimited" || bad "T0: boot predicate block is delimited"

ENGINE="$TMPROOT/IrredenEngine"
GAME="$ENGINE/creations/game"
mkdir -p "$ENGINE/.claude/commands" "$GAME/.git" "$TMPROOT/home/.fleet/platform-catchup" "$TMPROOT/bin"
: > "$ENGINE/.claude/commands/role-platform-catchup.md"
printf 'engine-head\n' > "$ENGINE/origin-master"
printf 'game-head\n' > "$GAME/origin-master"

cat > "$TMPROOT/bin/git" <<'GITEOF'
#!/usr/bin/env bash
[[ "$1" == "-C" ]] || exit 97
if [[ "$3" == "rev-parse" && "$4" == "origin/master" ]]; then
    cat "$2/origin-master"
elif [[ "$3" == "remote" && "$4" == "get-url" && "$5" == "origin" ]]; then
    if [[ "$2" == "$GAME" ]]; then
        printf 'git@github.com:jakildev/irreden.git\n'
    else
        printf 'git@github.com:jakildev/IrredenEngine.git\n'
    fi
else
    exit 97
fi
GITEOF
chmod +x "$TMPROOT/bin/git"

marker() {
    printf '{"last_verified_commit":"%s"}\n' "$2" > "$TMPROOT/home/.fleet/platform-catchup/$1-test-host.json"
}

run_predicate() {
    local mode="$1" knob="$2" roles="$3"
    rm -f "$TMPROOT/home/.fleet/state/triggers/platform-catchup"
    HOME="$TMPROOT/home" PATH="$TMPROOT/bin:$PATH" MODE="$mode" \
        FLEET_CATCHUP_ON_BOOT="$knob" FLEET_DISPATCH_ROLES="$roles" \
        FLEET_TEST_CATCHUP_HOST_TAG=test-host ENGINE="$ENGINE" GAME="$GAME" \
        "$BASH" "$BLOCK"
}

run_predicate_roles_unset() {
    rm -f "$TMPROOT/home/.fleet/state/triggers/platform-catchup"
    env -u FLEET_DISPATCH_ROLES HOME="$TMPROOT/home" PATH="$TMPROOT/bin:$PATH" \
        MODE=live FLEET_CATCHUP_ON_BOOT=1 FLEET_TEST_CATCHUP_HOST_TAG=test-host \
        ENGINE="$ENGINE" GAME="$GAME" "$BASH" -u "$BLOCK"
}

assert_no_trigger() {
    if [[ ! -f "$TMPROOT/home/.fleet/state/triggers/platform-catchup" ]]; then
        ok "$1"
    else
        bad "$1"
    fi
}

assert_trigger() {
    if [[ -f "$TMPROOT/home/.fleet/state/triggers/platform-catchup" ]]; then
        ok "$1"
    else
        bad "$1"
    fi
}

echo "T1: every mapped repo at origin/master writes no trigger"
marker IrredenEngine engine-head
marker irreden game-head
run_predicate live 1 platform-catchup >/dev/null
assert_no_trigger "matching engine and game markers stay quiet"

if run_predicate_roles_unset >/dev/null; then
    ok "an unset served-role list is safe under set -u"
else
    bad "an unset served-role list is safe under set -u"
fi
assert_no_trigger "an unset served-role list serves catch-up without arming current markers"

echo "T2: one behind or absent marker arms one trigger"
marker irreden old-game-head
run_predicate live 1 platform-catchup >/dev/null
assert_trigger "a behind game marker arms catch-up"
rm -f "$TMPROOT/home/.fleet/platform-catchup/irreden-test-host.json"
run_predicate live 1 platform-catchup >/dev/null
assert_trigger "an absent game marker arms catch-up"
marker irreden game-head
printf '\xff' > "$TMPROOT/home/.fleet/platform-catchup/IrredenEngine-test-host.json"
run_predicate live 1 platform-catchup >/dev/null
assert_trigger "a non-UTF-8 marker is unreadable and arms catch-up"
marker IrredenEngine engine-head

echo "T3: non-live modes never arm"
run_predicate dry-run 1 platform-catchup >/dev/null
assert_no_trigger "dry-run stays quiet"
run_predicate review-only 1 platform-catchup >/dev/null
assert_no_trigger "review-only stays quiet"

echo "T4: owner role doc and served-role gates fail closed"
rm -f "$ENGINE/.claude/commands/role-platform-catchup.md"
out=$(run_predicate live 1 platform-catchup)
assert_no_trigger "missing role doc writes no trigger"
assert_contains "$out" "missing $ENGINE/.claude/commands/role-platform-catchup.md" "missing role doc is reported"
: > "$ENGINE/.claude/commands/role-platform-catchup.md"
run_predicate live 1 worker >/dev/null
assert_no_trigger "an unserved catch-up role writes no trigger"

echo "T5: inline marker contract stays synchronized with the skill"
src=$(<"$BLOCK")
skill=$(<"$SKILL")
assert_contains "$src" 'last_verified_commit' "predicate reads the canonical marker field"
assert_contains "$skill" 'last_verified_commit' "skill retains the marker field mirrored by the predicate"
assert_contains "$src" 'def host_tag():' "host-tag mapping remains in the tested predicate"
assert_contains "$src" 'def origin_master(repo):' "Git-ref read remains in the tested predicate"
assert_contains "$src" 'def marker_name(repo):' "repo slugs still select canonical marker names"
assert_contains "$src" 'windows-x86_64' "predicate carries the Windows marker host tag"
assert_contains "$skill" 'windows-x86_64' "skill retains the Windows marker host tag"
assert_contains "$src" 'macos-arm64' "predicate carries the Apple Silicon marker host tag"
assert_contains "$skill" 'macos-arm64' "skill retains the Apple Silicon marker host tag"
assert_contains "$src" 'linux-x86_64' "predicate carries the Linux marker host tag"
assert_contains "$skill" 'linux-x86_64' "skill retains the Linux marker host tag"

summarize "fleet-up platform-catchup boot predicate"
