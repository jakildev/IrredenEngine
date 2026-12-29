#!/usr/bin/env bash
# The unattended temp cleanup: fleet-clean --temp-only, the running dispatches'
# scratch it keeps, and the dispatcher's schedule for it.
#
# No fixture can set a change time back, so everything old is made first and the
# subject's clock is pinned two days past that moment. A dispatch is a record
# under the state dir plus the inventory the real helper takes; `began` sets
# the start the inventory carries.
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

root=$(cd "$(mktemp -d)" && pwd -P)
trap 'rm -rf "$root"; [[ -z "${holder:-}" ]] || kill "$holder" 2>/dev/null' EXIT
export HOME="$root/home" FLEET_ENGINE_ROOT="$root/src/IrredenEngine"
export FLEET_STATE_DIR="$root/state" FLEET_ALERTS_DIR="$root/alerts" FLEET_CONF="$root/conf"
export FLEET_SESSIONS_DIR="$root/sessions"
export FLEET_DISPATCHER_NOW_FILE="$root/now"
export GIT_AUTHOR_NAME=test GIT_AUTHOR_EMAIL=test@test GIT_COMMITTER_NAME=test GIT_COMMITTER_EMAIL=test@test
export GIT_CONFIG_NOSYSTEM=1
unset FLEET_GAME_ROOT FLEET_CLAIMS_DIR FLEET_RESERVATIONS_DIR FLEET_HEARTBEATS_DIR FLEET_CLEAN_TEMP_ROOT \
    FLEET_AUTO_CLEAN FLEET_AUTO_CLEAN_DAYS
ENGINE="$FLEET_ENGINE_ROOT"
TS="$root/agents/tmp"
RECORDS="$FLEET_STATE_DIR/dispatch"
mkdir -p "$HOME/.fleet" "$RECORDS" "$FLEET_SESSIONS_DIR" "$ENGINE" "$TS"
touch "$FLEET_CONF"

git init -q --bare -b master "$root/origin.git"
git clone -q "$root/origin.git" "$ENGINE" 2>/dev/null
printf 'build*/\n.claude/worktrees/\n' > "$ENGINE/.gitignore"
git -C "$ENGINE" add .gitignore
git -C "$ENGINE" -c commit.gpgsign=false commit -q -m init
git -C "$ENGINE" push -q origin master

exists() { [[ -e "$1" ]] && ok "$2" || { bad "$2"; printf '%s\n' "$out" | sed 's/^/        /'; }; }
gone() { [[ ! -e "$1" ]] && ok "$2" || { bad "$2"; printf '%s\n' "$out" | sed 's/^/        /'; }; }
cmake_build() { mkdir -p "$1"; echo cache > "$1/CMakeCache.txt"; }

# began <agent> <epoch> — a running dispatch whose inventory is what the temp
# dir holds now.
began() {
    local id
    id=$(python3 "$HELPER" take --root "$TS" --now "$2" | tr -d '\r')
    printf '{"role":"worker","pane":"%%1","agent":"%s","scratch_inventory":"%s"}\n' "$1" "$id" \
        > "$RECORDS/$1.json"
}
ended() { rm -f "$RECORDS/$1.json"; }
clean() {
    FLEET_CLEAN_NOW="$LATER" bash "$CLEAN" --temp-only --temp-scratch "$TS" --days "${DAYS:-1}" "$@" >"$root/out" 2>&1
    rc=$?
    out=$(tr -d '\r' < "$root/out")
}

NOW=$(date +%s)
LATER=$((NOW + 2 * 86400))

# --- What existed before any dispatch ------------------------------------------
mkdir -p "$TS/old-peer" "$TS/shared"
echo x > "$TS/old-peer/f"
cmake_build "$TS/fleet-pool-9/build"
cmake_build "$TS/shared/session/build"
cmake_build "$ENGINE/build-other"
mkdir -p "$HOME/.fleet/husk"
cmake_build "$HOME/.fleet/husk/build"
git -C "$ENGINE" worktree add -q --detach "$TS/wt-old"
git -C "$ENGINE" worktree add -q --detach "$root/leak"
cmake_build "$root/leak/build"

echo "T1: scope and age"
DAYS=3 clean
assert_absent "$out" "temp-scratch  " "T1 the age is the caller's: nothing is 3 days old"
clean
assert_contains "$out" "$TS/old-peer  (untouched 1d+)" "T1 at one day the same entry is reclaimable"
assert_contains "$out" "$TS/wt-old  (registered in" "T1 a stale registered worktree in the temp dir is reclaimable"
assert_absent "$out" "build-other" "T1 the clone's own builds are not looked at"
assert_absent "$out" "husk" "T1 ~/.fleet is not looked at"
assert_absent "$out" "$root/leak" "T1 a worktree outside the temp dir is not looked at"
assert_absent "$out" "prune" "T1 no worktree registry is pruned"

echo "T2: a running dispatch's scratch"
sleep 1
began pool-9 "$(date +%s)"
sleep 1
cmake_build "$TS/p6-anything/deep/build"
echo x > "$TS/p6-anything/f"
git -C "$ENGINE" worktree add -q --detach "$TS/wt-during"
cmake_build "$TS/fleet-pool-9/build-late"
cmake_build "$TS/shared/session/build-late"
clean
assert_eq "$rc" 0 "T2 the dry run exits 0"
assert_contains "$out" "$TS/p6-anything  (appeared during the running dispatch on pool-9)" "T2 the mark names the pane"
clean --apply
assert_eq "$rc" 0 "T2 apply exits 0"
gone "$TS/old-peer" "T2 an equally stale entry older than the dispatch goes"
gone "$TS/wt-old" "T2 a stale worktree older than the dispatch goes"
assert_absent "$(git -C "$ENGINE" worktree list)" "wt-old" "T2 and its registration with it"
exists "$TS/p6-anything/deep/build/CMakeCache.txt" "T2 the running dispatch's entry and its nested build stay"
exists "$TS/wt-during/.gitignore" "T2 a worktree the running dispatch made stays"
exists "$TS/fleet-pool-9/build-late/CMakeCache.txt" "T2 its build in the pane's older scratch dir stays"
exists "$TS/shared/session/build-late/CMakeCache.txt" "T2 its build in an older shared dir stays"
gone "$TS/shared/session/build" "T2 a build in the shared dir from before the dispatch goes"
exists "$ENGINE/build-other/CMakeCache.txt" "T2 apply leaves the clone's builds alone"
exists "$HOME/.fleet/husk/build/CMakeCache.txt" "T2 apply leaves ~/.fleet alone"
exists "$root/leak/build/CMakeCache.txt" "T2 apply leaves other worktrees alone"
assert_eq "$(find "$TS" -name '.fleet-clean-aside*')" "" "T2 no aside dir is left"

echo "T3: the mark, not the age"
mkdir -p "$TS/replaced"
sleep 1
began pool-8 "$((NOW + 1))"
mkdir "$TS/by-pool-8" "$root/keep"
mv "$TS/replaced" "$root/keep/"
mkdir "$TS/replaced"
sed -i.bak "s/\"taken\": [0-9]*/\"taken\": $((LATER - 60))/" "$FLEET_STATE_DIR"/scratch-inventory/*.json
rm -f "$FLEET_STATE_DIR"/scratch-inventory/*.bak
clean --apply
exists "$TS/by-pool-8" "T3 an entry past the age stays while its dispatch runs"
exists "$TS/p6-anything/f" "T3 with two dispatches running each one's scratch stays"
exists "$TS/replaced" "T3 an entry replaced since the inventory counts as new"
gone "$TS/shared" "T3 the entry both inventories know goes"
ended pool-8
clean --apply
assert_eq "$rc" 0 "T3 apply after one dispatch ended exits 0"
exists "$TS/p6-anything/f" "T3 the other dispatch's scratch still stays"

echo "T4: unknown ownership deletes nothing"
mkdir "$TS/stale-4"
refuses() {
    clean --apply
    assert_eq "$rc" 3 "T4 $1: exit 3"
    assert_contains "$out" "$2" "T4 $1: the reason is named"
    exists "$TS/stale-4" "T4 $1: nothing is deleted"
}
cp "$RECORDS/pool-9.json" "$root/good.json"
echo '{"role":"worker","pane":"%1","agent":"pool-9"}' > "$RECORDS/pool-9.json"
refuses "a record with no inventory" "has no scratch inventory"
echo '{"role":"wor' > "$RECORDS/pool-9.json"
refuses "a half-written record" "is unreadable"
cp "$root/good.json" "$RECORDS/pool-9.json"
mkdir "$root/away"
mv "$FLEET_STATE_DIR"/scratch-inventory/*.json "$root/away/"
refuses "a missing inventory" "is missing"
for f in "$root/away"/*.json; do echo '[' > "$FLEET_STATE_DIR/scratch-inventory/${f##*/}"; done
refuses "an unreadable inventory" "is unreadable"
for f in "$root/away"/*.json; do
    sed 's/"root": "[^"]*"/"root": "\/elsewhere"/' "$f" > "$FLEET_STATE_DIR/scratch-inventory/${f##*/}"
done
refuses "an inventory of another dir" "is of another directory"
cp "$root/away"/*.json "$FLEET_STATE_DIR/scratch-inventory/"
# The record is good again, so only the listing can refuse.
chmod 000 "$RECORDS"
if ls "$RECORDS" >/dev/null 2>&1; then
    echo "  note: permissions do not bind here; the unreadable dir is only the case below"
else
    refuses "a records dir that cannot be read" "is unreadable"
fi
chmod 755 "$RECORDS"
mv "$RECORDS" "$root/records"
echo x > "$RECORDS"
refuses "a records dir that cannot be listed" "is unreadable"
before=$(ls "$FLEET_STATE_DIR/scratch-inventory")
python3 "$HELPER" retire >/dev/null
assert_eq "$?" 3 "T4 retire refuses too"
assert_eq "$(ls "$FLEET_STATE_DIR/scratch-inventory")" "$before" "T4 and retires nothing"
rm -f "$RECORDS"
mkdir "$TS/fleet-pool-4"
echo x > "$HOME/.fleet/claims"
refuses "claims that cannot be listed" "busy state unknown: cannot read $HOME/.fleet/claims"
exists "$TS/fleet-pool-4" "T4 a pane's scratch dir stays too"
rm -f "$HOME/.fleet/claims"
clean --apply
assert_eq "$rc" 0 "T4 no records dir means no dispatch: exit 0"
gone "$TS/stale-4" "T4 and the stale entry goes"
gone "$TS/fleet-pool-4" "T4 and the idle pane's scratch dir"
mv "$root/records" "$RECORDS"

echo "T5: changes between discovery and deletion"
ended pool-9
mkdir "$TS/race-swap" "$TS/race-launch" "$TS/race-plain"
began pool-7 "$((NOW - 10))"
mv "$RECORDS/pool-7.json" "$root/pool-7.json"
python3 - "$root/pool-7.json" "$FLEET_STATE_DIR/scratch-inventory" <<'PY'
import json, pathlib, sys
record = json.loads(pathlib.Path(sys.argv[1]).read_text())
path = pathlib.Path(sys.argv[2]) / (record["scratch_inventory"] + ".json")
data = json.loads(path.read_text())
del data["entries"]["race-launch"]
data["taken"] = 4102444800
path.write_text(json.dumps(data))
PY
cat > "$root/hook.sh" <<HOOK
case "\$1" in
    */race-swap) mv "$TS/race-swap" "$root/keep/"; mkdir "$TS/race-swap" ;;
    */race-launch) cp "$root/pool-7.json" "$RECORDS/pool-7.json" ;;
esac
HOOK
FLEET_CLEAN_APPLY_HOOK="$root/hook.sh" clean --apply
assert_eq "$rc" 0 "T5 skips are not failures"
exists "$TS/race-swap" "T5 an entry replaced after discovery stays"
assert_contains "$out" "race-swap (changed since discovery: replaced since discovery)" "T5 and says why"
exists "$TS/race-launch" "T5 an entry of a resume published after discovery stays"
assert_contains "$out" "race-launch (changed since discovery: appeared during the running dispatch on pool-7)" "T5 and says why"
gone "$TS/race-plain" "T5 the untouched entry goes"
rm -f "$RECORDS/pool-7.json"

# A launch published between the move and the check after it: the wrapped git
# that moves a worktree publishes the record.
git -C "$ENGINE" worktree add -q --detach "$TS/race-move"
python3 - "$root/pool-7.json" "$FLEET_STATE_DIR/scratch-inventory" <<'PY'
import json, pathlib, sys
record = json.loads(pathlib.Path(sys.argv[1]).read_text())
path = pathlib.Path(sys.argv[2]) / (record["scratch_inventory"] + ".json")
data = json.loads(path.read_text())
data["entries"].pop("race-move", None)
path.write_text(json.dumps(data))
PY
clean
mkdir "$root/bin"
real_git=$(command -v git)
cat > "$root/bin/git" <<GIT
#!/usr/bin/env bash
"$real_git" "\$@"
status=\$?
[[ "\$*" == *"worktree move"*race-move*fleet-clean-aside* ]] && cp "$root/pool-7.json" "$RECORDS/pool-7.json"
exit \$status
GIT
chmod +x "$root/bin/git"
PATH="$root/bin:$PATH" clean --apply
exists "$RECORDS/pool-7.json" "T5 the launch was published during the move"
exists "$TS/race-move/.gitignore" "T5 a move a launch overtook is undone"
assert_contains "$(git -C "$ENGINE" worktree list)" "tmp/race-move " "T5 and the worktree is registered where it was"
rm -f "$RECORDS/pool-7.json"

echo "T6: inventories are retired with their last reference"
rm -f "$FLEET_STATE_DIR"/scratch-inventory/*.json
began pool-1 "$NOW"; began pool-2 "$NOW"; began pool-3 "$NOW"
id_of() { sed -n 's/.*"scratch_inventory":"\([^"]*\)".*/\1/p' "$1"; }
first=$(id_of "$RECORDS/pool-1.json") second=$(id_of "$RECORDS/pool-2.json") third=$(id_of "$RECORDS/pool-3.json")
printf '{"session_id":"s","scratch_inventory":"%s"}\n' "$second" > "$FLEET_SESSIONS_DIR/pool-2.session.json"
ended pool-2
ended pool-3
python3 "$HELPER" retire
exists "$FLEET_STATE_DIR/scratch-inventory/$first.json" "T6 a running dispatch's inventory stays"
exists "$FLEET_STATE_DIR/scratch-inventory/$second.json" "T6 an interrupted session's inventory stays for its resume"
gone "$FLEET_STATE_DIR/scratch-inventory/$third.json" "T6 one nothing names goes"
mode=$(stat -c %a "$FLEET_STATE_DIR/scratch-inventory/$first.json" 2>/dev/null \
    || stat -f %Lp "$FLEET_STATE_DIR/scratch-inventory/$first.json")
case "${OSTYPE:-}" in
    msys*|cygwin*) ;;
    *) assert_eq "$mode" 600 "T6 an inventory is private" ;;
esac
ended pool-1
rm -f "$FLEET_SESSIONS_DIR/pool-2.session.json"

echo "T7: the dispatcher's schedule"
export FLEET_DISK_TEMP_ROOT="$TS"
# Every pass runs with both volumes under the floor.
export FLEET_DISK_READINGS_FILE="$root/disk"
echo '{"clones": [1, 100], "temp": [1, 100]}' > "$root/disk"
tick() { log=$("$DISPATCHER" --auto-clean-tick "$@" 2>&1 | tr -d '\r'); out="$log"; }
passes() { grep -c 'auto clean: reclaimed' <<<"$log"; }
assert_contains "$("$DISPATCHER" --gate-status disk 2>/dev/null)" "closed:" "T7 the disk gate is closed throughout"
stale() { rm -rf "$TS/due"; mkdir "$TS/due"; }
stale
echo "$LATER" > "$root/now"
tick
exists "$TS/due" "T7 off by default: nothing is removed"
assert_eq "$log" "" "T7 off by default: nothing is logged"
echo FLEET_AUTO_CLEAN=1 > "$FLEET_CONF"
echo "$((NOW + 3600))" > "$root/now"
tick
exists "$TS/due" "T7 an entry younger than the default day stays"
assert_eq "$(passes)" 1 "T7 the first tick of a process runs a pass"
echo "$LATER" > "$root/now"
cat > "$root/tick-hook" <<HOOK
#!/usr/bin/env bash
case "\$1" in
    3) echo "$((LATER + 3599))" > "$root/now" ;;
    4) echo "$((LATER + 3600))" > "$root/now" ;;
esac
HOOK
chmod +x "$root/tick-hook"
FLEET_DISPATCHER_TEST_TICK_HOOK="$root/tick-hook" tick 3
gone "$TS/due" "T7 a due pass removes the stale entry under a closed disk gate"
assert_eq "$(passes)" 1 "T7 no second pass within the hour"
echo "$LATER" > "$root/now"
FLEET_DISPATCHER_TEST_TICK_HOOK="$root/tick-hook" tick 4
assert_eq "$(passes)" 2 "T7 the next pass is due at the hour"
stale
echo "$LATER" > "$root/now"
printf 'FLEET_AUTO_CLEAN=1\nFLEET_AUTO_CLEAN_DAYS=3\n' > "$FLEET_CONF"
tick
exists "$TS/due" "T7 the configured age moves the boundary"
echo FLEET_AUTO_CLEAN=1 > "$FLEET_CONF"
echo dry-run > "$FLEET_STATE_DIR/dispatch-mode"
tick
exists "$TS/due" "T7 a dry-run fleet never cleans"
rm -f "$FLEET_STATE_DIR/dispatch-mode"
sleep 300 &
holder=$!
(source "$SCRIPT_DIR/fleet-common.sh"; fleet_pid_lock_acquire "$FLEET_STATE_DIR/auto-clean/lock.d" "$holder")
tick
exists "$TS/due" "T7 a pass does not overlap a running one"
assert_contains "$log" "previous pass is still running" "T7 and says so"
kill "$holder" 2>/dev/null; wait "$holder" 2>/dev/null; holder=""
echo '{"role":"worker","pane":"%1","agent":"pool-5"}' > "$RECORDS/pool-5.json"
tick
exists "$TS/due" "T7 a dispatch with no inventory holds the pass"
assert_contains "$log" "auto clean: held; " "T7 and the log says so"
tick
gone "$FLEET_ALERTS_DIR/dispatcher-auto-clean" "T7 two held passes raise no alert"
tick
assert_contains "$(cat "$FLEET_ALERTS_DIR/dispatcher-auto-clean" 2>/dev/null)" "was held in 3 passes" "T7 the third one does"
assert_contains "$log" "WARNING: auto clean was held in 3 passes" "T7 and warns"
tick
assert_absent "$log" "WARNING" "T7 the fourth warns no more"
ended pool-5
printf 'FLEET_AUTO_CLEAN=1\nFLEET_AUTO_CLEAN_DAYS=soon\n' > "$FLEET_CONF"
tick
assert_contains "$log" "WARNING: auto clean failed (exit 2)" "T7 a refused age is a reported failure"
exists "$FLEET_ALERTS_DIR/dispatcher-auto-clean" "T7 with an alert"
echo FLEET_AUTO_CLEAN=1 > "$FLEET_CONF"
tick
gone "$TS/due" "T7 the pass runs again once the age is right"
gone "$FLEET_ALERTS_DIR/dispatcher-auto-clean" "T7 and clears the alert"
(unset FLEET_DISK_TEMP_ROOT; "$DISPATCHER" --auto-clean-tick >/dev/null 2>&1)
assert_eq "$?" 2 "T7 the test hook refuses the live temp dir"
# The switch is off in every refusal case, so a hook that does not refuse
# deletes nothing in the live dir.
: > "$FLEET_CONF"
ln -s /tmp "$root/tmp-alias"
for named in /tmp /tmp/ "$root/tmp-alias" "$root/absent/tmp"; do
    FLEET_DISK_TEMP_ROOT="$named" "$DISPATCHER" --auto-clean-tick >/dev/null 2>&1
    assert_eq "$?" 2 "T7 the test hook refuses $named"
done
mkdir -p "$root/conf-only/tmp"
for assign in "" "export "; do
    echo "${assign}FLEET_DISK_TEMP_ROOT='$root/conf-only/tmp'" > "$FLEET_CONF"
    (unset FLEET_DISK_TEMP_ROOT; "$DISPATCHER" --auto-clean-tick >/dev/null 2>&1)
    assert_eq "$?" 2 "T7 ${assign}FLEET_DISK_TEMP_ROOT in the conf alone does not satisfy the test hook"
done
# With both set, the directory that was checked is the one that is cleaned.
mkdir "$root/conf-only/tmp/due"
stale
printf "FLEET_AUTO_CLEAN=1\nFLEET_DISK_TEMP_ROOT='%s'\n" "$root/conf-only/tmp" > "$FLEET_CONF"
tick
gone "$TS/due" "T7 the environment's temp dir is cleaned"
exists "$root/conf-only/tmp/due" "T7 and the one in the conf is not"
echo FLEET_AUTO_CLEAN=1 > "$FLEET_CONF"
# Another directory takes the name of the checked one: before the pass, between
# its first look at the directory and its search for items ("snapshot"), before
# its first deletion, as the first move starts, or right after it. Both hold the
# same names, so only the directory itself tells them apart; for "bare" the
# other one, behind a link, has none of them.
cat > "$root/swap" <<SWAP
#!/usr/bin/env bash
[[ ! -e "$root/one/was" ]] || exit 0
mv "$root/one/tmp" "$root/one/was"
if [[ "\$SWAP_FOR" != dir ]]; then ln -s "$root/two/tmp" "$root/one/tmp"; else mv "$root/two/tmp" "$root/one/tmp"; fi
SWAP
cat > "$root/swap-tick" <<HOOK
#!/usr/bin/env bash
[[ "\$SWAP_AT" != pass ]] || "$root/swap"
HOOK
echo "[[ \"\$SWAP_AT\" != deletion ]] || '$root/swap'" > "$root/swap-apply"
chmod +x "$root/swap" "$root/swap-tick"
cat > "$root/swap.py" <<'PY'
import os, runpy, subprocess, sys
rename, swap = os.rename, sys.argv[1]
def moving(path, target):
    if os.environ["SWAP_AT"] == "move":
        subprocess.run([swap], check=True)
    rename(path, target)
    if os.environ["SWAP_AT"] == "moved":
        subprocess.run([swap], check=True)
if sys.argv[3] == "aside":
    os.rename = moving
del sys.argv[:2]
sys.path.insert(0, os.path.dirname(sys.argv[0]))
runpy.run_path(sys.argv[0], run_name="__main__")
PY
mkdir -p "$root/swap-bin"
cat > "$root/swap-bin/python3" <<PY
#!/usr/bin/env bash
if [[ "\${2:-}" == protected && "\$SWAP_AT" == snapshot ]]; then
    "$(command -v python3)" "\$@"
    rc=\$?
    "$root/swap"
    exit "\$rc"
fi
[[ "\${2:-}" == aside ]] || exec "$(command -v python3)" "\$@"
exec "$(command -v python3)" "$root/swap.py" "$root/swap" "\$@"
PY
chmod +x "$root/swap-bin/python3"
swap_roots() {
    local d
    rm -rf "$root/one" "$root/two" "$FLEET_STATE_DIR/auto-clean"
    for d in one two; do
        mkdir -p "$root/$d/tmp/due-1" "$root/$d/tmp/due-2"
        echo "$d" > "$root/$d/tmp/due-1/f"
        echo "$d" > "$root/$d/tmp/due-2/f"
    done
    [[ "$1" != bare ]] || mv "$root/two/tmp"/due-* "$root/two/"
}
for at in none pass snapshot deletion move moved; do
    for for_ in link dir bare; do
        label="T7 a $for_ takes the temp dir's name, at: $at"
        swap_roots "$for_"
        FLEET_DISK_TEMP_ROOT="$root/one/tmp" SWAP_AT="$at" SWAP_FOR="$for_" PATH="$root/swap-bin:$PATH" \
            FLEET_DISPATCHER_TEST_TICK_HOOK="$root/swap-tick" FLEET_CLEAN_APPLY_HOOK="$root/swap-apply" tick
        two=$(find "$root/one" "$root/two" -type f -name f -exec grep -lx two {} + | wc -l | tr -d ' ')
        one=$(find "$root/one" -type f -name f -exec grep -lx one {} + | wc -l | tr -d ' ')
        assert_eq "$two" 2 "$label: the other directory keeps everything"
        if [[ "$at" == none ]]; then
            assert_eq "$one" 0 "$label: nothing did, so the checked one is cleaned"
            continue
        fi
        assert_eq "$one" 2 "$label: so does the checked one"
        assert_contains "$(cat "$FLEET_STATE_DIR/auto-clean/last.log")" \
            "$root/one/tmp is not the directory this pass was started on" "$label: the pass says why it stopped"
        assert_absent "$log" "auto clean: reclaimed" "$label: and is no success"
    done
done
for for_ in link bare; do
    swap_roots "$for_"
    SWAP_AT=snapshot SWAP_FOR="$for_" PATH="$root/swap-bin:$PATH" TS="$root/one/tmp" clean
    assert_eq "$rc" 3 "T7 a dry run whose temp dir became another ($for_): exit 3"
    assert_absent "$out" "total: " "T7 and it reports no total ($for_)"
done
# A temp dir that cannot be listed looks empty to a glob. Root can list any.
swap_roots link
chmod 300 "$root/one/tmp"
if ! ls "$root/one/tmp" >/dev/null 2>&1; then
    FLEET_DISK_TEMP_ROOT="$root/one/tmp" tick
    assert_contains "$log" "auto clean: held; " "T7 a temp dir that cannot be listed holds the pass"
    chmod 700 "$root/one/tmp"
    # An alert is up; the directory becomes unlistable after the first look.
    mkdir -p "$FLEET_ALERTS_DIR"
    echo held > "$FLEET_ALERTS_DIR/dispatcher-auto-clean"
    printf '#!/usr/bin/env bash\nchmod 300 "%s"\n' "$root/one/tmp" > "$root/swap"
    FLEET_DISK_TEMP_ROOT="$root/one/tmp" SWAP_AT=snapshot PATH="$root/swap-bin:$PATH" tick
    assert_contains "$log" "auto clean: held; reclaimed: 0K in 0 item(s)" "T7 so does one that stops being listable"
    exists "$FLEET_ALERTS_DIR/dispatcher-auto-clean" "T7 and an earlier alert stays up"
fi
chmod 700 "$root/one/tmp"
rm -rf "$root/one" "$root/two" "$root/swap-bin" "$FLEET_ALERTS_DIR/dispatcher-auto-clean"

echo "T8: a write between the last look and the move"
# The dispatch knows every entry, so only what it writes can keep one. The
# wrapped python3 makes the write as the move starts.
rm -rf "$FLEET_STATE_DIR"/scratch-inventory "$RECORDS"/*.json
cmake_build "$TS/late/session/build"
cmake_build "$TS/late-entry"
echo x > "$TS/late-file"
git -C "$ENGINE" worktree add -q --detach "$TS/late-wt"
cmake_build "$TS/late-wt/build"
mkdir "$TS/fleet-pool-3" "$TS/late-idle"
echo keep > "$TS/late/session/keep"
sleep 1
began pool-6 "$(date +%s)"
sleep 1
echo now > "$TS/late/session/keep"
real_python=$(command -v python3)
cat > "$root/bin/python3" <<PY
#!/usr/bin/env bash
if [[ "\$2" == aside ]]; then
    path=""
    for ((n = 1; n < \$#; n++)); do
        [[ "\${!n}" != --path ]] || { n=\$((n + 1)); path="\${!n}"; }
    done
    case "\$path" in
        */session/build | */late-entry) echo late >> "\$path/CMakeCache.txt" ;;
        */late-wt) echo late >> "\$path/build/CMakeCache.txt" ;;
        */late-file) echo late >> "\$path" ;;
        */fleet-pool-3) echo '{}' > "$HOME/.fleet/reservations/pool-3.json" ;;
    esac
fi
exec "$real_python" "\$@"
PY
chmod +x "$root/bin/python3"
mkdir -p "$HOME/.fleet/reservations"
PATH="$root/bin:$PATH" clean --apply
assert_eq "$rc" 0 "T8 skips are not failures"
for f in late/session/build/CMakeCache.txt late-entry/CMakeCache.txt late-file late-wt/build/CMakeCache.txt; do
    assert_contains "$(cat "$TS/$f" 2>/dev/null)" "late" "T8 the write in $f is still there"
done
for f in late/session/build late-entry late-file late-wt; do
    assert_contains "$out" "$TS/$f (changed since discovery: written since discovery)" "T8 $f was put back, and says why"
done
assert_contains "$(git -C "$ENGINE" worktree list)" "tmp/late-wt " "T8 the worktree is registered where it was"
exists "$TS/fleet-pool-3" "T8 the scratch dir of a pane that turned busy is put back"
assert_contains "$out" "fleet-pool-3 (changed since discovery: busy: reserved)" "T8 and says why"
gone "$TS/late-idle" "T8 the entry nobody wrote to goes"
assert_eq "$(find "$TS" -name '.fleet-clean-aside*')" "" "T8 no aside dir is left"
rm -f "$root/bin/python3" "$HOME/.fleet/reservations/pool-3.json"
ended pool-6

# A write that restores the modification time, or is to an attribute or the
# access list, shows in the change time alone, and the move sets that. "start" writes before the helper looks at the item,
# "move" after its last look, as the rename begins.
cat > "$root/hidden.py" <<'PY'
import os, runpy, subprocess, sys
rename, run = os.rename, subprocess.run
def write(path):
    kind = os.path.basename(path)
    if kind == "build":
        kind = "attr-build" if "attr-nest" in path else "less"
    before = os.lstat(path)
    if kind == "copy":
        run(["cp", "-p", os.environ["COPY_FROM"], path], check=True)
    elif kind == "append":
        with open(path, "a") as f:
            f.write("late\n")
        os.utime(path, ns=(before.st_atime_ns, before.st_mtime_ns))
    elif kind == "less":
        os.unlink(os.path.join(path, "extra"))
        os.utime(path, ns=(before.st_atime_ns, before.st_mtime_ns))
    elif kind in ("mode", "wt-mode"):
        os.chmod(path, 0o700)
    elif kind == "same":
        with open(path, "r+") as f:
            f.write("old\n")
        os.utime(path, ns=(before.st_atime_ns, before.st_mtime_ns))
    elif kind.startswith("attr-"):
        if hasattr(os, "setxattr"):
            os.setxattr(path, "user.late", b"late", follow_symlinks=False)
        else:
            run(["xattr", "-s", "-w", "user.late", "late", path], check=True)
    elif kind.startswith("acl-"):
        run(["chmod", "+a", "everyone allow read", path], check=True)
    if kind in ("copy", "append", "less", "same") or kind.startswith(("attr-", "acl-")):
        assert os.lstat(path).st_mtime_ns == before.st_mtime_ns, path
def renamed(path, target):
    write(path)
    rename(path, target)
def launched(argv, **options):
    if "move" in argv:
        write(argv[-2])
    return run(argv, **options)
if sys.argv[2] == "aside":
    if os.environ["WRITE_AT"] == "move":
        os.rename, subprocess.run = renamed, launched
    else:
        write(sys.argv[sys.argv.index("--path") + 1])
del sys.argv[0]
sys.path.insert(0, os.path.dirname(sys.argv[0]))
runpy.run_path(sys.argv[0], run_name="__main__")
PY
cat > "$root/bin/python3" <<PY
#!/usr/bin/env bash
[[ "\${2:-}" == aside ]] || exec "$real_python" "\$@"
exec "$real_python" "$root/hidden.py" "\$@"
PY
chmod +x "$root/bin/python3"
attribute() {
    if [[ "$OSTYPE" == darwin* ]]; then xattr -p user.late "$1" 2>/dev/null; return; fi
    "$real_python" -c 'import os, sys; print(os.getxattr(sys.argv[1], "user.late").decode())' "$1" 2>/dev/null
}
hidden=(same)
case "$OSTYPE" in
    darwin*) hidden+=(attr-file attr-dir attr-link attr-nest/build attr-wt acl-file acl-dir) ;;
    linux*)
        # Not every filesystem takes user attributes; a symbolic link never does.
        if "$real_python" -c 'import os, sys; os.setxattr(sys.argv[1], "user.late", b"x")' "$TS" 2>/dev/null; then
            hidden+=(attr-file attr-dir attr-nest/build attr-wt)
        fi ;;
    *) hidden=() ;;   # nothing there reports such a write
esac
for at in start move; do
    rm -rf "$TS"/* "$TS"/.[!.]* "$RECORDS"/*.json
    git -C "$ENGINE" worktree prune
    echo old > "$TS/copy"
    echo new > "$root/copy-from"
    touch -r "$TS/copy" "$root/copy-from"
    touch -r "$root/copy-from" "$TS/copy"   # one precision for both
    echo old > "$TS/append"
    echo old > "$TS/idle-file"
    for f in less mode idle-dir nest/build; do
        cmake_build "$TS/$f"
        echo x > "$TS/$f/extra"
        chmod 755 "$TS/$f"
    done
    git -C "$ENGINE" worktree add -q --detach "$TS/wt-mode"
    git -C "$ENGINE" worktree add -q --detach "$TS/wt-idle"
    chmod 755 "$TS/wt-mode"
    ln -s "$root/copy-from" "$TS/idle-link"
    for f in ${hidden[@]+"${hidden[@]}"}; do
        case "$f" in
            same | *-file) echo old > "$TS/$f" ;;
            *-link) ln -s "$root/copy-from" "$TS/$f" ;;
            *-wt) git -C "$ENGINE" worktree add -q --detach "$TS/$f" ;;
            *) cmake_build "$TS/$f" ;;
        esac
    done
    sleep 1
    began pool-6 "$(date +%s)"
    sleep 1
    echo now > "$TS/nest/keep"   # so that only the build in it is stale
    [[ ! -d "$TS/attr-nest" ]] || echo now > "$TS/attr-nest/keep"
    WRITE_AT="$at" COPY_FROM="$root/copy-from" PATH="$root/bin:$PATH" clean --apply
    label="T8 a hidden write at the $at"
    assert_eq "$rc" 0 "$label: exit 0"
    assert_eq "$(cat "$TS/copy" 2>/dev/null)" "new" "$label: a time-preserving copy over a file survives"
    assert_contains "$(cat "$TS/append" 2>/dev/null)" "late" "$label: so does an append"
    for f in copy append less mode nest/build wt-mode ${hidden[@]+"${hidden[@]}"}; do
        exists "$TS/$f" "$label: $f stays"
        assert_contains "$out" "$TS/$f (changed since discovery: written since discovery)" "$label: $f says why"
        [[ "$f" != attr-* || "$f" == attr-link ]] \
            || assert_eq "$(attribute "$TS/$f")" "late" "$label: $f still has its attribute"
    done
    assert_contains "$(git -C "$ENGINE" worktree list)" "tmp/wt-mode " "$label: the worktree is registered where it was"
    for f in idle-file idle-dir idle-link wt-idle; do gone "$TS/$f" "$label: $f, which nobody wrote to, goes"; done
    assert_eq "$(find "$TS" -name '.fleet-clean-aside*')" "" "$label: no aside dir is left"
done
rm -f "$root/bin/python3"
ended pool-6
rm -rf "$TS"/* "$TS"/.[!.]*
git -C "$ENGINE" worktree prune
mkdir "$TS/a-vanishes" "$TS/b-stale"
echo "rm -rf '$TS/a-vanishes'" > "$root/vanish.sh"
FLEET_CLEAN_APPLY_HOOK="$root/vanish.sh" clean --apply
assert_eq "$rc" 0 "T8 an entry its owner deletes first is no failure"
gone "$TS/b-stale" "T8 and the pass goes on to the next"

echo "T9: a registered worktree's own age"
git -C "$ENGINE" worktree add -q --detach "$TS/wt-stale"
git -C "$ENGINE" worktree add -q --detach "$TS/wt-fresh"
"$real_python" -c 'import os, sys; os.utime(sys.argv[1], (int(sys.argv[2]),) * 2)' "$TS/wt-fresh/.gitignore" "$LATER"
clean --apply
assert_eq "$rc" 0 "T9 apply with no dispatch running exits 0"
gone "$TS/wt-stale" "T9 a clean worktree untouched for the age goes"
exists "$TS/wt-fresh/.gitignore" "T9 one a session touched within it stays"
assert_contains "$(git -C "$ENGINE" worktree list)" "tmp/wt-fresh " "T9 and stays registered"
assert_absent "$(git -C "$ENGINE" worktree list)" "tmp/wt-stale " "T9 the other's registration goes with it"

echo "T10: the place of an item is taken before it is put back"
# The wrapped python3 writes to an item as its move starts, or to the top-level
# file once it is moved, so that it is put back, and gives its path a new owner
# before the restore. There lexists
# answers "absent", as it does for a path that appears right after the look.
rm -rf "$TS"/* "$TS"/.[!.]*
quarantined() { find "$TS" -path "*/.fleet-clean-aside.*/$1" -print 2>/dev/null; }
cmake_build "$TS/took/session/build"
echo keep > "$TS/took/session/keep"
echo old > "$TS/took-file"
mkdir "$TS/took-empty"
echo old > "$TS/took-empty/f"
git -C "$ENGINE" worktree add -q --detach "$TS/took-wt"
cmake_build "$TS/took-wt/build"
sleep 1
began pool-6 "$(date +%s)"
sleep 1
echo now > "$TS/took/session/keep"
cat > "$root/bin/python3" <<PY
#!/usr/bin/env bash
verb="\${2:-}" path="" to=""
[[ "\$verb" == aside || "\$verb" == restore ]] || exec "$real_python" "\$@"
for ((n = 1; n < \$#; n++)); do
    next=\$((n + 1))
    case "\${!n}" in --path) path="\${!next}" ;; --to) to="\${!next}" ;; esac
done
if [[ "\$verb" == aside ]]; then
    case "\$path" in
        */session/build) echo late >> "\$path/CMakeCache.txt" ;;
        */took-file)
            "$real_python" "\$@"
            status=\$?
            echo late >> "\$to"
            exit \$status ;;
        */took-empty) echo late >> "\$path/f" ;;
        */took-wt) echo late >> "\$path/build/CMakeCache.txt" ;;
    esac
    exec "$real_python" "\$@"
fi
case "\$to" in
    */took-file) echo new > "\$to" ;;
    */took-empty) mkdir "\$to" ;;
    *) mkdir "\$to"; echo new > "\$to/f" ;;
esac
exec "$real_python" -c 'import os, runpy, sys
os.path.lexists = lambda path: False
del sys.argv[0]
sys.path.insert(0, os.path.dirname(sys.argv[0]))
runpy.run_path(sys.argv[0], run_name="__main__")' "\$@"
PY
chmod +x "$root/bin/python3"
PATH="$root/bin:$PATH" clean --apply
assert_eq "$rc" 1 "T10 an item that cannot go back is a failure"
assert_eq "$(cat "$TS/took-file" 2>/dev/null)" "new" "T10 the new file is untouched"
assert_eq "$(ls -A "$TS/took-empty" 2>/dev/null)" "" "T10 the new empty dir is untouched"
assert_eq "$(cat "$TS/took/session/build/f" 2>/dev/null)" "new" "T10 the new build dir is untouched"
assert_eq "$(ls "$TS/took-wt" 2>/dev/null)" "f" "T10 the worktree is not put inside the new dir"
held=$(find "$TS" -maxdepth 1 -name '.fleet-clean-aside*')
assert_eq "$(find "$held" -mindepth 1 -maxdepth 1 | wc -l | tr -d ' ')" 4 "T10 all four moved copies survive"
assert_eq "$(find "$held" -type f -exec grep -l late {} + | wc -l | tr -d ' ')" 4 "T10 each with its late write"
for f in took-file took-empty took/session/build took-wt; do
    assert_contains "$out" "could not be moved back to $TS/$f (" "T10 $f is reported"
done
assert_contains "$out" "its content is at $held/" "T10 with the place of its copy"
rm -f "$root/bin/python3"
ended pool-6
before=$(find "$held" | sort)
LATER=$((LATER + 30 * 86400)) clean --apply
assert_eq "$rc" 1 "T10 a later pass still fails"
assert_contains "$out" "$held  (holds what an earlier pass moved aside" "T10 and names the dir"
assert_eq "$(find "$held" | sort)" "$before" "T10 and leaves everything in it, a build and a worktree included"
LATER=$((LATER + 30 * 86400)) clean
assert_eq "$rc" 0 "T10 a dry run only reports it"
git -C "$ENGINE" worktree list --porcelain | sed -n 's/^worktree //p' | grep fleet-clean-aside \
    | while IFS= read -r f; do git -C "$ENGINE" worktree remove --force "$f"; done
rm -rf "$held"
clean --apply
assert_eq "$rc" 0 "T10 the next pass succeeds once a person removed it"

echo "T11: a pass that died, and a deletion that failed"
rm -rf "$TS"/* "$TS"/.[!.]*
echo mine > "$TS/killed"
cat > "$root/bin/python3" <<PY
#!/usr/bin/env bash
"$real_python" "\$@"
status=\$?
[[ "\${2:-}" != aside ]] || kill -9 "\$(cat "$root/pass")"
exit \$status
PY
chmod +x "$root/bin/python3"
echo "echo \$PPID > '$root/pass'" > "$root/hook.sh"
PATH="$root/bin:$PATH" FLEET_CLEAN_APPLY_HOOK="$root/hook.sh" clean --apply
rm -f "$root/bin/python3"
assert_eq "$rc" 137 "T11 the pass was killed"
gone "$TS/killed" "T11 the pass died with the item moved aside"
clean --apply
assert_eq "$rc" 1 "T11 the next pass fails"
assert_eq "$(cat "$(quarantined 0)" 2>/dev/null)" "mine" "T11 and keeps what the dead one moved"
rm -rf "$TS"/.[!.]*
echo x > "$TS/undeleted"
real_rm=$(command -v rm)
cat > "$root/bin/rm" <<RM
#!/usr/bin/env bash
[[ "\$*" != *fleet-clean-aside* ]] || exit 1
exec "$real_rm" "\$@"
RM
chmod +x "$root/bin/rm"
PATH="$root/bin:$PATH" clean --apply
"$real_rm" -f "$root/bin/rm"
assert_eq "$rc" 1 "T11 a failed deletion is a failure"
exists "$(quarantined 0.judged)" "T11 what it left is marked as judged"
clean --apply
assert_eq "$rc" 0 "T11 the next pass succeeds"
assert_eq "$(find "$TS" -mindepth 1)" "" "T11 and removes it"

echo "T12: every check runs again on the moved item"
# Each item turns ineligible through something its own files' ages do not show,
# or not alone. The wrapped python3 changes the -before ones as their move
# starts and the -after ones once they are moved, where they are by then.
rm -rf "$TS"/* "$TS"/.[!.]* "$RECORDS"/*.json
head=$(git -C "$ENGINE" rev-parse HEAD)
blob=$(git -C "$ENGINE" rev-parse HEAD:.gitignore)
for w in before after idle; do
    git -C "$ENGINE" worktree add -q --detach "$TS/wt-commit-$w"
    git -C "$ENGINE" worktree add -q -b "b-$w" "$TS/wt-branch-$w" 2>/dev/null
    git -C "$ENGINE" branch -q "only-$w" "$(git -C "$ENGINE" commit-tree -p "$head" -m "$w" "$head^{tree}")"
    git -C "$ENGINE" worktree add -q --detach "$TS/wt-ref-$w" "only-$w"
    for f in clone-commit repo-track repo-ignore; do git clone -q "$root/origin.git" "$TS/$f-$w"; done
    cmake_build "$TS/repo-track-$w/build"
    cmake_build "$TS/repo-ignore-$w/build"
done
git -C "$ENGINE" worktree add -q --detach "$TS/wt-lock-after"
sleep 1
began pool-6 "$(date +%s)"
sleep 1
for f in "$TS"/repo-*; do echo now > "$f/keep"; done   # so that only the builds are stale
cat > "$root/bin/python3" <<PY
#!/usr/bin/env bash
[[ "\${2:-}" == aside ]] || exec "$real_python" "\$@"
for ((n = 1; n < \$#; n++)); do
    next=\$((n + 1))
    case "\${!n}" in --path) path="\${!next}" ;; --to) to="\${!next}" ;; esac
done
# Each commit has its own message: equal ones made in one second are one object,
# and a branch would hold the detached one.
change() {
    case "\$path" in
        */wt-commit-* | */wt-branch-* | */clone-commit-*)
            git -C "\$1" -c commit.gpgsign=false commit -q --allow-empty -m "mine \${path##*/}" ;;
        */wt-ref-*) git -C "$ENGINE" branch -q -D "only-\${path##*-}" ;;
        */wt-lock-*) git -C "$ENGINE" worktree lock "\$1" ;;
        */repo-track-*) git -C "\${path%/*}" update-index --add --cacheinfo "100644,$blob,build/f" ;;
        */repo-ignore-*) : > "\${path%/*}/.gitignore" ;;
    esac >&2
}
[[ "\$path" != *-before* ]] || change "\$path"
"$real_python" "\$@"
status=\$?
[[ "\$path" != *-after* ]] || change "\$to"
exit \$status
PY
chmod +x "$root/bin/python3"
PATH="$root/bin:$PATH" clean --apply
rm -f "$root/bin/python3"
assert_eq "$rc" 0 "T12 skips are not failures"
trees=$(git -C "$ENGINE" worktree list)
stays() {
    exists "$TS/$1" "T12 $1 is back in its place"
    assert_contains "$out" "skipped: $TS/$1 (changed since discovery: $2" "T12 $1 says why"
    [[ "$1" != wt-* ]] || assert_contains "$trees" "tmp/$1 " "T12 $1 is registered there"
}
for w in before after; do
    stays "wt-commit-$w" "HEAD "
    stays "wt-branch-$w" "written since discovery"
    stays "wt-ref-$w" "HEAD "
    stays "clone-commit-$w" "checkout "
    stays "repo-track-$w/build" "git tracks files in it"
    stays "repo-ignore-$w/build" "not git-ignored"
    for f in wt-commit wt-branch clone-commit; do
        assert_eq "$(git -C "$TS/$f-$w" log -1 --format=%s 2>/dev/null)" "mine $f-$w" "T12 the commit in $f-$w is its HEAD"
    done
done
stays wt-lock-after "locked"
for f in wt-commit-idle wt-branch-idle wt-ref-idle clone-commit-idle repo-track-idle/build repo-ignore-idle/build; do
    gone "$TS/$f" "T12 $f, which nothing changed, goes"
done
assert_eq "$(find "$TS" -maxdepth 1 -name '.fleet-clean-aside*')" "" "T12 no aside dir is left"
clean
assert_absent "$out" "temp-worktree " "T12 a worktree committed to since the dispatch began is not offered again"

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
stopped "a launch with no inventory" 3 "the dispatch on pool-5 has no scratch inventory"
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
            reason="the dispatch on pool-5 has no scratch inventory"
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

summarize "fleet-clean temp-only tests"
