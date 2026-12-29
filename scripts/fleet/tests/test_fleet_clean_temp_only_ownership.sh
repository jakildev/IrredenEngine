#!/usr/bin/env bash
# fleet-clean --temp-only: a pass that can no longer tell who owns what stops.
set -uo pipefail

SCRIPT_DIR="$(cd "$(dirname "$0")/.." && pwd)"
source "$(dirname "$0")/lib_preflight.sh"
source "$(dirname "$0")/lib_assert.sh"
CLEAN="$SCRIPT_DIR/fleet-clean"
DISPATCHER="$SCRIPT_DIR/fleet-dispatcher"
HELPER="$SCRIPT_DIR/fleet_dispatch_scratch.py"
for subject in "$CLEAN" "$DISPATCHER"; do
    [[ -f "$subject" ]] || { echo "SKIP: $subject absent" >&2; exit 3; }
done
source "$(dirname "$0")/lib_temp_only.sh"
source "$(dirname "$0")/lib_temp_only_sessions.sh"

echo "T13: ownership evidence lost while the pass deletes"
# st-1 goes, the evidence is lost at st-2, and st-3 must not be judged at all.
claims="$HOME/.fleet/claims"
refill() {
    rm -rf "$TS"/* "$TS"/.[!.]* "$RECORDS" "$claims"
    mkdir "$RECORDS" "$TS/st-1" "$TS/st-2" "$TS/st-3"
    echo mine | tee "$TS/st-2/f" > "$TS/st-3/f"
}
stopped() {
    assert_eq "$rc" "$2" "T13 $1: exit $2"
    gone "$TS/st-1" "T13 $1: what went before it is gone"
    assert_eq "$(cat "$TS/st-3/f" 2>/dev/null)" "mine" "T13 $1: nothing after it is deleted"
    assert_contains "$(tail -n 1 <<<"$out")" "in 1 item(s), then stopped with 2 left: $3" \
        "T13 $1: the last line counts what went and names the reason"
}
back() {
    assert_eq "$(cat "$TS/st-2/f" 2>/dev/null)" "mine" "T13 $1: the item itself stays"
    assert_eq "$(find "$TS" -maxdepth 1 -name '.fleet-clean-aside*')" "" "T13 $1: no aside dir is left"
}
no_inventory='{"role":"worker","pane":"%1","agent":"pool-5"}'
at_hook() {
    printf 'case "$1" in */st-2) %s ;; esac\n' "$1" > "$root/hook.sh"
    FLEET_CLEAN_APPLY_HOOK="$root/hook.sh" clean --apply
}
# at_move <commands> [<commands>] — run them once st-2 is moved, and the second
# ones before it is put back.
at_move() {
    cat > "$root/bin/python3" <<PY
#!/usr/bin/env bash
[[ "\${2:-} \$*" != restore*/st-2* ]] || { ${2:-:}; }
"$real_python" "\$@"
status=\$?
[[ "\${2:-} \$*" != aside*/st-2* ]] || { $1; }
exit \$status
PY
    chmod +x "$root/bin/python3"
    PATH="$root/bin:$PATH" clean --apply
    rm -f "$root/bin/python3"
}

refill
at_hook "rmdir '$RECORDS'; echo x > '$RECORDS'"
stopped "a records dir lost before the check" 3 "busy state unknown: cannot read $RECORDS"
back "a records dir lost before the check"
rm -f "$RECORDS"
refill
at_hook "echo '$no_inventory' > '$RECORDS/pool-5.json'"
stopped "a launch with no inventory" 3 "the running dispatch on pool-5 has no scratch inventory"
back "a launch with no inventory"
refill
at_move "echo x > '$claims'"
stopped "claims lost after the move" 3 "busy state unknown: cannot read $claims"
back "claims lost after the move"
refill
at_move "echo x > '$claims'" "mkdir '$TS/st-2'"
stopped "claims lost and the place taken" 1 "busy state unknown: cannot read $claims; 1 failure(s)"
assert_contains "$out" "FAILED: $TS/st-2 (temp-scratch): " "T13 claims lost and the place taken: the item is reported"
assert_eq "$(cat "$(quarantined 1)/f" 2>/dev/null)" "mine" "T13 claims lost and the place taken: its copy survives"

# Every place inside the pass that can lose the evidence, for each kind of item,
# with the item's own place free and taken. The evidence is back by the next
# item, so only the answer given for this one can stop the pass.
cat > "$root/driver.py" <<'PY'
import os
import sys

sys.path.insert(0, os.path.dirname(sys.argv[1]))
import fleet_dispatch_scratch as subject

verb, lose_at, place = sys.argv[2], os.environ["LOSE_AT"], os.environ["PLACE"]
real = {name: getattr(subject, name) for name in ("check", "move", "restore")}


def lose(target, text):
    with open(target, "w") as f:
        f.write(text)


def check(*args):
    if lose_at == "check":
        lose(os.environ["RECORD"], os.environ["NO_INVENTORY"])
    real["check"](*args)


def move(*args):
    real["move"](*args)
    if lose_at == "move":
        lose(os.environ["RECORD"], os.environ["NO_INVENTORY"])
    if lose_at == "death":
        os._exit(9)


def restore(path, target, clone=None):
    if place == "taken":
        os.mkdir(target)
    real["restore"](path, target, clone)


subject.check, subject.move, subject.restore = check, move, restore
status = subject.main(sys.argv[2:])
if verb == "aside" and lose_at == "look":
    lose(os.environ["CLAIMS"], "x")
sys.exit(status)
PY
cat > "$root/bin/python3" <<PY
#!/usr/bin/env bash
[[ "\${2:-} \$*" == aside*"\$ITEM "* || "\${2:-} \$*" == restore*"\$ITEM"* ]] || exec "$real_python" "\$@"
exec "$real_python" "$root/driver.py" "\$@"
PY
chmod +x "$root/bin/python3"
cat > "$root/hook.sh" <<HOOK
echo "\$1" >> "$root/visited"
[[ "\$1" == "\$ITEM" ]] || rm -f "$RECORDS/pool-5.json" "$claims"
HOOK
# lost <kind> <check|move|look|death> <free|taken> — one pass over three items
# that loses the evidence at the second.
lost() {
    refill
    git -C "$ENGINE" worktree prune
    rm -f "$root/visited"
    item="$TS/st-2"
    case "$1" in
        build)
            cmake_build "$TS/st-2/build"
            "$real_python" -c 'import os, sys; os.utime(sys.argv[1], (int(sys.argv[2]),) * 2)' "$TS/st-2/f" "$LATER"
            item="$TS/st-2/build" ;;
        worktree)
            rm -rf "$TS/st-1" "$TS/st-2"
            git -C "$ENGINE" worktree add -q --detach "$TS/st-1"
            git -C "$ENGINE" worktree add -q --detach "$TS/st-2" ;;
    esac
    label="T13 $1, lost at the $2, place $3"
    ITEM="$item" LOSE_AT="$2" PLACE="$3" RECORD="$RECORDS/pool-5.json" NO_INVENTORY="$no_inventory" \
        CLAIMS="$claims" FLEET_CLEAN_APPLY_HOOK="$root/hook.sh" PATH="$root/bin:$PATH" clean --apply
    gone "$TS/st-1" "$label: what went before it is gone"
}
for kind in entry build worktree; do
    case "$kind" in entry) file=f ;; build) file=CMakeCache.txt ;; worktree) file=.gitignore ;; esac
    for at in check move look; do
        for place in free taken; do
            [[ "$at $place" != "check taken" ]] || continue   # nothing was moved
            lost "$kind" "$at" "$place"
            reason="the running dispatch on pool-5 has no scratch inventory"
            [[ "$at" != look ]] || reason="busy state unknown: cannot read $claims"
            assert_eq "$(tail -n 1 "$root/visited")" "$item" "$label: no later item is visited"
            assert_eq "$(cat "$TS/st-3/f" 2>/dev/null)" "mine" "$label: nor deleted"
            last=$(tail -n 1 <<<"$out")
            assert_contains "$last" "in 1 item(s), then stopped with 2 left: $reason" "$label: the last line says so"
            if [[ "$place" == free ]]; then
                assert_eq "$rc" 3 "$label: exit 3"
                exists "$item/$file" "$label: the item is back"
            else
                assert_eq "$rc" 1 "$label: exit 1"
                assert_contains "$last" "; 1 failure(s)" "$label: with the failure"
                copy=$(quarantined 1)
                assert_contains "$out" "FAILED: $item (" "$label: the item is reported"
                assert_contains "$out" "$reason; " "$label: with the reason it had to go back"
                assert_contains "$out" "its content is at $copy" "$label: and where its copy is"
                exists "$copy/$file" "$label: its copy survives"
                assert_eq "$(ls -A "$item")" "" "$label: so does what took its place"
            fi
        done
    done
    lost "$kind" death free
    assert_eq "$rc" 1 "$label: exit 1"
    exists "$item/$file" "$label: the item is back"
    gone "$TS/st-3" "$label: the pass goes on"
done
[[ "$(git -C "$ENGINE" worktree list)" == *"tmp/st-2 "* ]] && ok "T13 a worktree put back stays registered" \
    || bad "T13 a worktree put back stays registered"
rm -f "$root/bin/python3" "$root/hook.sh"
refill
rm -rf "$TS"/st-*
git -C "$ENGINE" worktree prune
git -C "$ENGINE" worktree add -q --detach "$TS/wt-unknown"
mkdir "$TS/st-3"

# A registry that cannot be read is a failure here, as it is at discovery.
rm -f "$RECORDS/pool-5.json"
cat > "$root/bin/git" <<GIT
#!/usr/bin/env bash
[[ "\$*" != *"worktree list"* || ! -e "$root/no-list" ]] || exit 1
exec "$real_git" "\$@"
GIT
chmod +x "$root/bin/git"
echo ": > '$root/no-list'" > "$root/hook.sh"
PATH="$root/bin:$PATH" FLEET_CLEAN_APPLY_HOOK="$root/hook.sh" clean --apply
rm -f "$root/bin/git" "$root/no-list"
assert_eq "$rc" 1 "T13 a worktree list that fails at the check: exit 1"
exists "$TS/wt-unknown/.gitignore" "T13 and the worktree stays"
gone "$TS/st-3" "T13 and the entry that does not depend on it goes"

# The dispatcher must not read such a pass as a recovery.
echo FLEET_AUTO_CLEAN=1 > "$FLEET_CONF"
echo "$LATER" > "$root/now"
rm -rf "$FLEET_STATE_DIR/auto-clean" "$FLEET_ALERTS_DIR/dispatcher-auto-clean"
printf 'case "$1" in */st-2) echo '"'%s' > '%s'"' ;; esac\n' "$no_inventory" "$RECORDS/pool-5.json" > "$root/hook.sh"
for n in 1 2 3; do
    refill
    FLEET_CLEAN_APPLY_HOOK="$root/hook.sh" tick
    gone "$TS/st-1" "T13 held pass $n removed something"
    assert_contains "$log" "auto clean: held; reclaimed: " "T13 and pass $n is logged as held"
done
assert_contains "$(cat "$FLEET_ALERTS_DIR/dispatcher-auto-clean" 2>/dev/null)" "was held in 3 passes: reclaimed: " \
    "T13 the third raises the alert"
FLEET_CLEAN_APPLY_HOOK="$root/hook.sh" tick
exists "$FLEET_ALERTS_DIR/dispatcher-auto-clean" "T13 the next held pass leaves it up"
refill
tick
gone "$FLEET_ALERTS_DIR/dispatcher-auto-clean" "T13 a whole pass clears it"

summarize "fleet-clean temp-only ownership tests"
