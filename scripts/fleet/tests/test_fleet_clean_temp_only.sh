#!/usr/bin/env bash
# fleet-clean --temp-only: which temp entries go, and the running dispatches'
# scratch it keeps.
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
sidecar="$FLEET_SESSIONS_DIR/pool-3.session.json"
echo '{"session_id":"s","role":"worker"}' > "$sidecar"
refuses "an interrupted session with no inventory" "the interrupted session on pool-3 has no scratch inventory"
echo '{"session_id":"s' > "$sidecar"
refuses "a half-written sidecar" "is unreadable"
before=$(ls "$FLEET_STATE_DIR/scratch-inventory")
retire >/dev/null
assert_eq "$? $(ls "$FLEET_STATE_DIR/scratch-inventory")" "3 $before" "T4 retire refuses on it too, and retires nothing"
rm -f "$sidecar"
rmdir "$FLEET_SESSIONS_DIR"
echo x > "$FLEET_SESSIONS_DIR"
refuses "a sidecar dir that cannot be listed" "is unreadable"
rm -f "$FLEET_SESSIONS_DIR"
mkdir "$FLEET_SESSIONS_DIR"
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
retire >/dev/null
assert_eq "$?" 3 "T4 retire refuses too"
assert_eq "$(ls "$FLEET_STATE_DIR/scratch-inventory")" "$before" "T4 and retires nothing"
rm -f "$RECORDS"
mkdir "$TS/fleet-pool-4"
echo x > "$HOME/.fleet/claims"
refuses "claims that cannot be listed" "busy state unknown: cannot read $HOME/.fleet/claims"
exists "$TS/fleet-pool-4" "T4 a pane's scratch dir stays too"
rm -f "$HOME/.fleet/claims"
clean --apply
exists "$TS/stale-4" "T4 an inventory protects without a record, until it is retired"
retire
clean --apply
assert_eq "$rc" 0 "T4 no records dir means no dispatch: exit 0"
gone "$TS/stale-4" "T4 and the stale entry goes"
gone "$TS/fleet-pool-4" "T4 and the idle pane's scratch dir"
mv "$root/records" "$RECORDS"

echo "T5: changes between discovery and deletion"
ended pool-9
mkdir "$TS/race-swap" "$TS/race-launch" "$TS/race-plain"
began pool-7 "$((NOW - 10))"
# The launch is unknown until the pass runs: its inventory is not there either.
mv "$RECORDS/pool-7.json" "$root/pool-7.json"
inventory="$FLEET_STATE_DIR/scratch-inventory/$(id_of "$root/pool-7.json").json"
mv "$inventory" "$root/inventory-7.json"
launch="cp '$root/inventory-7.json' '$inventory'; cp '$root/pool-7.json' '$RECORDS/pool-7.json'"
python3 - "$root/inventory-7.json" <<'PY'
import json, pathlib, sys
path = pathlib.Path(sys.argv[1])
data = json.loads(path.read_text())
del data["entries"]["race-launch"]
data["taken"] = 4102444800
path.write_text(json.dumps(data))
PY
cat > "$root/hook.sh" <<HOOK
case "\$1" in
    */race-swap) mv "$TS/race-swap" "$root/keep/"; mkdir "$TS/race-swap" ;;
    */race-launch) $launch ;;
esac
HOOK
FLEET_CLEAN_APPLY_HOOK="$root/hook.sh" clean --apply
assert_eq "$rc" 0 "T5 skips are not failures"
exists "$TS/race-swap" "T5 an entry replaced after discovery stays"
assert_contains "$out" "race-swap (changed since discovery: replaced since discovery)" "T5 and says why"
exists "$TS/race-launch" "T5 an entry of a launch published after discovery stays"
assert_contains "$out" "race-launch (changed since discovery: appeared during the running dispatch on pool-7)" "T5 and says why"
gone "$TS/race-plain" "T5 the untouched entry goes"
ended pool-7

# A launch published between the move and the check after it: the wrapped git
# that moves a worktree publishes the record.
git -C "$ENGINE" worktree add -q --detach "$TS/race-move"
clean
cat > "$root/bin/git" <<GIT
#!/usr/bin/env bash
"$real_git" "\$@"
status=\$?
[[ "\$*" == *"worktree move"*race-move*fleet-clean-aside* ]] && { $launch; }
exit \$status
GIT
chmod +x "$root/bin/git"
PATH="$root/bin:$PATH" clean --apply
exists "$RECORDS/pool-7.json" "T5 the launch was published during the move"
exists "$TS/race-move/.gitignore" "T5 a move a launch overtook is undone"
assert_contains "$(git -C "$ENGINE" worktree list)" "tmp/race-move " "T5 and the worktree is registered where it was"
ended pool-7

echo "T6: inventories are retired with their last reference"
rm -f "$FLEET_STATE_DIR"/scratch-inventory/*.json
began pool-1 "$NOW"; began pool-2 "$NOW"; began pool-3 "$NOW"
first=$(id_of "$RECORDS/pool-1.json") second=$(id_of "$RECORDS/pool-2.json") third=$(id_of "$RECORDS/pool-3.json")
interrupted pool-2
ended pool-3
exists "$FLEET_STATE_DIR/scratch-inventory/$first.json" "T6 a running dispatch's inventory stays"
exists "$FLEET_STATE_DIR/scratch-inventory/$second.json" "T6 an interrupted session's inventory stays for its resume"
gone "$FLEET_STATE_DIR/scratch-inventory/$third.json" "T6 one nothing names goes"
mode=$(stat -c %a "$FLEET_STATE_DIR/scratch-inventory/$first.json" 2>/dev/null \
    || stat -f %Lp "$FLEET_STATE_DIR/scratch-inventory/$first.json")
case "${OSTYPE:-}" in
    msys*|cygwin*) ;;
    *) assert_eq "$mode" 600 "T6 an inventory is private" ;;
esac
mkdir "$TS/by-pool-2"
clean --apply
exists "$TS/by-pool-2" "T6 the scratch of an interrupted session stays"
sidecar="$FLEET_SESSIONS_DIR/pool-2.session.json"
second="$FLEET_STATE_DIR/scratch-inventory/$second.json"
retire "$((NOW + 8 * 86400))"
exists "$second" "T6 its inventory stays for eight days"
exists "$sidecar" "T6 and it can be resumed as long"
mv "$RECORDS/pool-1.json" "$root/pool-1.json"
for agent in pool-2 ""; do
    printf '{"role":"worker","pane":"%%1","agent":"%s","scratch_inventory":"%s"}\n' "$agent" "$first" \
        > "$RECORDS/pool-1.json"
    retire "$((NOW + 9 * 86400))"
    exists "$second" "T6 it stays while a launch on '$agent' may be writing the sidecar"
    exists "$sidecar" "T6 and so does the sidecar"
done
mv "$root/pool-1.json" "$RECORDS/pool-1.json"
assert_eq "$(retire "$((NOW + 8 * 86400 + 1))" | tr -d '\r')" \
    "the interrupted session on pool-2 is too old to resume: its sidecar is gone, the next launch is fresh" \
    "T6 after that the session is named as given up"
gone "$second" "T6 its inventory goes"
gone "$sidecar" "T6 and no launch can resume it"
exists "$FLEET_STATE_DIR/scratch-inventory/$first.json" "T6 a running dispatch's stays at any age"
ended pool-1
clean --apply
assert_eq "$rc" 0 "T6 and holds no pass"
gone "$TS/by-pool-2" "T6 its scratch goes"
# A session whose inventory was lost: every pass is held until it is given up.
printf '{"session_id":"s","role":"worker","scratch_inventory":"%032d","created_epoch":%s}\n' 7 "$NOW" > "$sidecar"
mkdir "$TS/unknown-owner"
retire "$((NOW + 8 * 86400))"
clean --apply
assert_eq "$rc" 3 "T6 a resumable session whose inventory is missing holds the pass"
assert_contains "$out" "the scratch inventory of the interrupted session on pool-2 is missing" "T6 and is named"
exists "$TS/unknown-owner" "T6 and nothing is deleted"
retire "$((NOW + 8 * 86400 + 1))" >/dev/null
clean --apply
assert_eq "$rc" 0 "T6 it is given up by the time of its launch"
gone "$TS/unknown-owner" "T6 and the cleanup goes on"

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
rm -rf "$TS"/* "$TS"/.[!.]*
forget_dispatches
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

summarize "fleet-clean temp-only tests"
