#!/usr/bin/env bash
# The limit on resuming an interrupted session: fleet-dispatcher ends the session
# and the protection of its scratch together, or launches nothing in its pane.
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
source "$(dirname "$0")/lib_temp_only_dispatcher.sh"

# run_pane [<command>] — the real wrapper does what was last typed into the pane,
# at the time in $root/now, until it is killed: by its agent, whose arguments are
# then $launch, or by <command> of its waits and checks before that.
mkdir "$root/pane-bin"
git init -q "$root/pool-1"
cat > "$root/pane-bin/date" <<DATE
#!/usr/bin/env bash
[[ "\$*" == +%s ]] && exec cat "$root/now"
exec "$(command -v date)" "\$@"
DATE
for name in fleet-gh-token fleet-runtime; do printf '#!/usr/bin/env bash\nexit 1\n' > "$root/pane-bin/$name"; done
printf '#!/usr/bin/env bash\ncat >/dev/null\n' > "$root/pane-bin/fleet-claude-stream"
# The wrapper does not go on until it holds a lease.
cat > "$root/pane-bin/ir-acquire" <<'STUB'
#!/usr/bin/env bash
[[ "${KILL_AT:-}" != "$1" ]] || { : > "$KILLED"; kill -KILL "$PPID"; }
echo lease
STUB
cat > "$root/pane-bin/fleet-quiet-wait" <<'STUB'
#!/usr/bin/env bash
[[ "${KILL_AT:-}" != quiet-wait ]] || { : > "$KILLED"; kill -KILL "$PPID"; }
STUB
cat > "$root/pane-bin/claude" <<STUB
#!/usr/bin/env bash
printf '%s\n' "\$*" > "$root/agent"
kill -KILL "\$PPID"
STUB
chmod +x "$root/pane-bin"/*
run_pane() {
    local typed
    typed=$(sed -n 's/.* C-u \(.*\) C-m$/\1/p' "$root/sent" | tail -n 1)
    rm -f "$root/agent" "$root/killed"
    (cd "$root/pool-1" && KILL_AT="${1:-}" KILLED="$root/killed" PATH="$root/pane-bin:$root/bin:$SCRIPT_DIR:$PATH" \
        bash -c "$typed") >"$root/wrapper-log" 2>&1
    launch=$(cat "$root/agent" 2>/dev/null)
}

echo "T15: a session resumed after a long interruption"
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
    run_pane
    mkdir "$TS/a-scratch"
    for days in "$wait" "$again"; do
        [[ "$days" != - ]] || continue
        at=$((at + days * day))
        rm -f "$record"
        [[ "$retired" == no ]] || retire "$at" >/dev/null
        dispatch "$at"
        [[ ! -e "$sidecar" ]] || run_pane
    done
    [[ "$resumed" != yes ]] || assert_contains "$launch" "--resume " "$label: the wrapper resumes it"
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

echo "T17: only a resume that starts renews the limit"
# <what becomes of a resume on day 7>
for fate in lock-held not-sent quiet-wait --quiet-launch no-agent recorder-dies; do
    label="T17 a resume on day 7: $fate"
    forget_dispatches
    at=$(date +%s)
    dispatch "$at"
    run_pane
    first=$(id_of "$record")
    rm -f "$root/sent"
    lock="$FLEET_STATE_DIR/dispatch-admission.lock.d"
    case "$fate" in
        lock-held) (source "$SCRIPT_DIR/fleet-common.sh"; fleet_pid_lock_acquire "$lock" "$$") ;;
        not-sent)
            mv "$root/bin/tmux" "$root/tmux"
            printf '#!/usr/bin/env bash\n[[ "$1" != send-keys ]] || exit 1\nexec "%s" "$@"\n' "$root/tmux" > "$root/bin/tmux"
            chmod +x "$root/bin/tmux" ;;
    esac
    dispatch "$((at + 7 * day))"
    out=$(cat "$root/log")
    case "$fate" in
        lock-held|not-sent)
            [[ ! -e "$root/sent" && ! -e "$record" ]] && ok "$label: nothing is launched" || bad "$label: it was launched" ;;
        no-agent)
            mv "$root/pane-bin/claude" "$root/claude"
            printf '#!%s/no-interpreter\n' "$root" > "$root/pane-bin/claude"
            chmod +x "$root/pane-bin/claude"
            run_pane
            mv "$root/claude" "$root/pane-bin/claude"
            assert_contains "$(cat "$root/wrapper-log")" "claude cannot be started" "$label: the wrapper says so"
            [[ ! -e "$root/agent" ]] && ok "$label: no agent runs" || bad "$label: an agent ran" ;;
        recorder-dies)
            # What writes the date is killed once it has, the first time.
            rm -f "$root/died"
            cat > "$root/pane-bin/python3" <<STUB
#!/usr/bin/env bash
[[ "\$*" == *"fleet_dispatch_scratch.py resumed "* && ! -e "$root/died" ]] || exec "$(command -v python3)" "\$@"
"$(command -v python3)" "\$@"
cp "$sidecar" "$root/died"
kill -KILL "\$\$"
STUB
            chmod +x "$root/pane-bin/python3"
            run_pane
            rm "$root/pane-bin/python3"
            # Its cooldown is over by day 9; the dispatcher reads that from the real clock.
            rm "$FLEET_STATE_DIR/rate-limit"/*.throttle.ts
            assert_contains "$(cat "$root/died")" "\"resumed_epoch\": $((at + 7 * day))" "$label: the date was written"
            assert_contains "$(cat "$root/wrapper-log")" "cannot record the resume" "$label: the wrapper says so"
            [[ ! -e "$root/agent" ]] && ok "$label: no agent runs" || bad "$label: an agent ran" ;;
        *)
            run_pane "$fate"
            [[ -e "$root/killed" && ! -e "$root/agent" ]] \
                && ok "$label: it ends before its agent starts" || bad "$label: it was not interrupted there" ;;
    esac
    case "$fate" in
        lock-held)
            assert_contains "$out" "capture-admission-lock-held" "$label: the log says why"
            rm -rf "$lock" ;;
        not-sent)
            assert_contains "$out" "send-keys timeout/failed" "$label: the log says why"
            mv "$root/tmux" "$root/bin/tmux" ;;
    esac
    exists "$sidecar" "$label: the session waits on"
    dispatch "$((at + 9 * day))"
    assert_contains "$(cat "$root/log")" "the interrupted session on pool-1 is too old to resume" "$label: day 9 is over its limit"
    [[ -n "$(id_of "$record")" && "$(id_of "$record")" != "$first" ]] \
        && ok "$label: and launches fresh" || bad "$label: it was resumed on day 9"
done

label="T17 a resume on day 7 whose inventory is lost"
rm -rf "$TS"/* "$TS"/.[!.]*
forget_dispatches
at=$(date +%s)
dispatch "$at"
run_pane
first=$(id_of "$record")
dispatch "$((at + 7 * day))"
run_pane
assert_contains "$launch" "--resume " "$label: it runs"
mkdir "$TS/a-scratch"
rm "$FLEET_STATE_DIR/scratch-inventory/$first.json"
LATER=$((at + 9 * day)) clean --apply
assert_eq "$rc" 3 "$label: a pass is held while it runs"
rm "$record"
# The eight days after the resume, to the last second, then one more.
for since in $((2 * day)) $((8 * day)); do
    retire "$((at + 7 * day + since))"
    exists "$sidecar" "$label: $since s later it can be resumed"
    LATER=$((at + 7 * day + since)) clean --apply
    assert_eq "$rc" 3 "$label: $since s later a pass is held"
    exists "$TS/a-scratch" "$label: $since s later its scratch is there"
done
retire "$((at + 15 * day + 1))" >/dev/null
gone "$sidecar" "$label: after eight days the session ends"
LATER=$((at + 15 * day + 1)) clean --apply
assert_eq "$rc" 0 "$label: and the cleanup goes on"
gone "$TS/a-scratch" "$label: with its scratch"

summarize "fleet-clean temp-only resume limit tests"
