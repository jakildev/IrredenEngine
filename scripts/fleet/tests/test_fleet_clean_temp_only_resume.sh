#!/usr/bin/env bash
# fleet-clean --temp-only: a dispatch that resumes during a pass, or after a long
# interruption, keeps its scratch.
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

echo "T14: a dispatch resumes during the pass"
# Every place of a pass at which the resume can publish its record: before it, as
# it asks who owns what and once it has the answer, before an item, as the helper
# starts on one and once it returned, at the last look's last check, and as the
# deletion starts. The first item to get there would be the session's own, if the
# pass took any of those for one. "unnamed": nothing names the inventory yet.
cat > "$root/resume.sh" <<RESUME
resume() {
    [[ "\$RESUME_AT" != "\$1" || -e "$RECORDS/pool-2.json" ]] || cp "$root/pool-2.json" "$RECORDS/pool-2.json"
}
RESUME
cat > "$root/bin/python3" <<PY
#!/usr/bin/env bash
source "$root/resume.sh"
[[ "\${2:-}" != @(protected|aside) ]] || resume "\$2-start"
"$real_python" "\$@"
status=\$?
[[ "\${2:-}" != @(protected|aside) ]] || resume "\$2-end"
exit "\$status"
PY
cat > "$root/bin/find" <<FIND
#!/usr/bin/env bash
source "$root/resume.sh"
[[ "\$*" != *fleet-clean-aside*" -maxdepth 0 "* ]] || resume last-check
exec "$(command -v find)" "\$@"
FIND
for name in git mv; do
    cat > "$root/bin/$name" <<CMD
#!/usr/bin/env bash
source "$root/resume.sh"
[[ "\$*" != *"worktree remove"* && "\$*" != *.judged ]] || resume deletion
exec "$(command -v "$name")" "\$@"
CMD
done
chmod +x "$root/bin"/*
echo "source '$root/resume.sh'; resume item" > "$root/hook.sh"
for named in sidecar unnamed; do
    for at in before protected-start protected-end item aside-start aside-end last-check deletion; do
        label="T14 $named, resumed at: $at"
        rm -rf "$TS"/* "$TS"/.[!.]*
        git -C "$ENGINE" worktree prune
        forget_dispatches
        mkdir "$TS/shared" "$TS/z-peer"
        git -C "$ENGINE" worktree add -q --detach "$TS/z-wt"
        sleep 1
        began pool-2 "$(date +%s)"
        sleep 1
        mkdir "$TS/a-scratch"
        echo mine > "$TS/a-scratch/f"
        git -C "$ENGINE" worktree add -q --detach "$TS/a-wt"
        cmake_build "$TS/shared/build"
        interrupted pool-2
        [[ "$named" == sidecar ]] || rm -f "$FLEET_SESSIONS_DIR/pool-2.session.json"
        [[ "$at" != before ]] || cp "$root/pool-2.json" "$RECORDS/pool-2.json"
        RESUME_AT="$at" FLEET_CLEAN_APPLY_HOOK="$root/hook.sh" PATH="$root/bin:$PATH" clean --apply
        exists "$RECORDS/pool-2.json" "$label: it was"
        assert_eq "$rc" 0 "$label: exit 0"
        assert_eq "$(cat "$TS/a-scratch/f" 2>/dev/null)" "mine" "$label: its scratch stays"
        exists "$TS/a-wt/.gitignore" "$label: so does its worktree"
        exists "$TS/shared/build/CMakeCache.txt" "$label: and its build in an older dir"
        gone "$TS/z-peer" "$label: an older entry goes"
        gone "$TS/z-wt" "$label: so does an older worktree"
    done
done
rm -f "$root/bin"/* "$root/hook.sh"

echo "T15: a session resumed after a long interruption"
# The real dispatcher launches into a stub pane. The clock it reads is $root/now,
# and a quiet window of the host would hold the launches.
export IR_LOCK_ROOT="$root/locks"
cat > "$root/bin/tmux" <<'TMUX'
#!/usr/bin/env bash
case "$1" in
  list-panes) printf '%%1|pool|zsh\n' ;;
  display-message)
    if [[ "$*" == *pane_current_path* ]]; then echo /fake/.claude/worktrees/pool-1
    elif [[ "$*" == *pane_pid* ]]; then echo 1; fi ;;
esac
exit 0
TMUX
for name in gh fleet-claim pgrep; do printf '#!/usr/bin/env bash\nexit 1\n' > "$root/bin/$name"; done
chmod +x "$root/bin"/*
echo '{"clones": [99999999999, 99999999999], "temp": [99999999999, 99999999999]}' > "$root/disk"
sidecar="$FLEET_SESSIONS_DIR/pool-1.session.json"
record="$RECORDS/pane-1.json"
dispatch() {
    rm -f "$record"
    echo "$1" > "$root/now"
    mkdir -p "$FLEET_STATE_DIR/triggers" "$FLEET_STATE_DIR/projections"
    : > "$FLEET_STATE_DIR/triggers/epic-steward"
    PATH="$root/bin:$PATH" FLEET_DISPATCH_MIN_GAP_SECONDS=0 FLEET_LOAD_CORES=14 FLEET_LOAD_AVG=0 \
        FLEET_LOAD_AWAKE="$1" FLEET_CONCURRENCY_EPIC_STEWARD=3 FLEET_RUNTIMES=claude \
        FLEET_RESERVATIONS_DIR="$root/reservations" BOOT_FANOUT_WINDOW_SECONDS=0 \
        "$DISPATCHER" --dispatch-role epic-steward 1 >"$root/log" 2>&1
}
day=86400
# <days until the resume> <days from then to a second one, or -> <does a cleanup
# or another dispatch's end retire old sessions before each> <does the last resume
# the session>
while read -r wait again retired resumed; do
    label="T15 resumed after $wait and $again days, old sessions retired before: $retired"
    rm -rf "$TS"/* "$TS"/.[!.]*
    forget_dispatches
    mkdir "$TS/z-peer"
    sleep 1
    at=$(date +%s)
    dispatch "$at"
    first=$(id_of "$record")
    printf '{"session_id":"s","role":"epic-steward","runtime":"claude","scratch_inventory":"%s","created_epoch":%s}\n' \
        "$first" "$at" > "$sidecar"
    mkdir "$TS/a-scratch"
    for days in "$wait" "$again"; do
        [[ "$days" != - ]] || continue
        at=$((at + days * day))
        rm -f "$record"
        [[ "$retired" == no ]] || retire "$at" >/dev/null
        dispatch "$at"
    done
    [[ "$resumed$retired" != nono ]] \
        || assert_contains "$(cat "$root/log")" "the interrupted session on pool-1 is too old to resume" "$label: the log says why"
    assert_eq "$([[ -e "$sidecar" ]] && echo yes || echo no)" "$resumed" "$label: the session is there"
    LATER=$((at + 2 * day)) clean --apply
    assert_eq "$rc" 0 "$label: the pass exits 0"
    gone "$TS/z-peer" "$label: an older entry goes"
    if [[ "$resumed" == yes ]]; then
        assert_eq "$(id_of "$record")" "$first" "$label: the record names its first inventory"
        exists "$TS/a-scratch" "$label: its scratch stays"
    else
        [[ -n "$(id_of "$record")" && "$(id_of "$record")" != "$first" ]] \
            && ok "$label: a fresh launch has its own inventory" || bad "$label: no new inventory"
        # The first inventory protects until something retires it.
        [[ "$retired" == yes ]] || { retire "$at" >/dev/null; LATER=$((at + 2 * day)) clean --apply; }
        gone "$TS/a-scratch" "$label: what no session owns goes"
    fi
done <<'CASES'
8 - yes yes
9 - yes no
7 7 yes yes
7 9 yes no
8 - no yes
9 - no no
7 7 no yes
7 9 no no
CASES
rm -f "$root/bin"/*

summarize "fleet-clean temp-only resume tests"
