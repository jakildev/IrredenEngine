#!/usr/bin/env bash
# The limit on resuming an interrupted session, by dispatch mode and fault: a
# session fleet-dispatcher cannot end gets no launch, and a dry run ends none.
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

echo "T16: what ends an old session, by mode, age and fault"
# Before each launch another pane's dispatch ends, so both checks run: the one for
# finished dispatches and the one of the pane itself.
export FLEET_ALERTS_DIR="$root/alerts" FLEET_DISPATCHER_TEST_TICK_HOOK="$root/ends"
cat > "$root/ends" <<ENDS
#!/usr/bin/env bash
: > "$FLEET_STATE_DIR/triggers/epic-steward"
rm -f "$record"
printf '{"role":"epic-steward","pane":"%%9","agent":"pool-9"}\n' > "$RECORDS/pane-9.json"
ENDS
chmod +x "$root/ends"
trigger="$FLEET_STATE_DIR/triggers/epic-steward"
sent() { [[ -s "$root/sent" ]] && echo sent || echo held; }
there() { [[ -e "$sidecar" ]] && echo there || echo gone; }
break_it() {
    case "$1" in
        fixed-dir) chmod 555 "$FLEET_SESSIONS_DIR" ;;
        unreadable) chmod 000 "$sidecar" ;;
        damaged) echo '{' > "$sidecar" ;;
        no-name) : > "$root/no-name" ;;
    esac
}
mend() { chmod 755 "$FLEET_SESSIONS_DIR"; [[ ! -e "$sidecar" ]] || chmod 644 "$sidecar"; rm -f "$root/no-name"; }
# The host may ignore the permission bits: root does, and so does Windows.
bits=yes
forget_dispatches
chmod 555 "$FLEET_SESSIONS_DIR"
! : 2>/dev/null > "$FLEET_SESSIONS_DIR/probe" || bits=no
chmod 755 "$FLEET_SESSIONS_DIR"
for mode in live review-only dry-run; do
    for days in 8 9; do
        for fault in none fixed-dir unreadable damaged no-name; do
            [[ "$bits" == yes || "$fault" != @(fixed-dir|unreadable) ]] || continue
            # The modes that launch an agent share one path.
            [[ "$mode" != review-only || "$days$fault" == @(9none|9fixed-dir) ]] || continue
            label="T16 $mode, $days days, fault: $fault"
            mend; forget_dispatches; rm -rf "$root/sent" "$FLEET_ALERTS_DIR"
            at=$(date +%s)
            echo "$mode" > "$FLEET_STATE_DIR/dispatch-mode"
            id=$(python3 "$HELPER" take --root "$TS" --now "$at")
            printf '{"session_id":"s","role":"epic-steward","runtime":"claude","scratch_inventory":"%s","created_epoch":%s}\n' \
                "$id" "$at" > "$sidecar"
            break_it "$fault"
            launch=sent after=there
            if [[ "$mode" != dry-run ]]; then
                case "$fault" in
                    fixed-dir) [[ "$days" == 8 ]] || launch=held ;;
                    unreadable|no-name) launch=held ;;
                esac
                [[ "$days$fault" != @(9none|9no-name) ]] || after=gone
            fi
            # Three ticks are what a standing hold needs to raise its alert.
            dispatch "$((at + days * day))" "$([[ "$launch" == held ]] && echo 3 || echo 1)"
            out=$(cat "$root/log")
            assert_eq "$(sent)" "$launch" "$label: the launch"
            assert_eq "$(there)" "$after" "$label: the sidecar"
            [[ "$after" == gone || "$fault" == damaged ]] \
                || exists "$FLEET_STATE_DIR/scratch-inventory/$id.json" "$label: its inventory stays with it"
            [[ "$mode" != dry-run ]] || assert_absent "$out" "too old to resume" "$label: nothing is ended"
            [[ "$launch" == held ]] || continue
            exists "$trigger" "$label: the trigger waits"
            assert_contains "$out" "session-expiry-failed" "$label: the log names the hold"
            exists "$FLEET_ALERTS_DIR/dispatch-gate-epic-steward" "$label: three held ticks raise the alert"
            if [[ "$fault" == fixed-dir ]]; then
                assert_eq "$(grep -c 'pool-1 may be too old to resume and cannot be ended' <<<"$out")" 2 \
                    "$label: each check says why once"
            fi
            mend
            dispatch "$((at + days * day))"
            assert_eq "$(sent)" sent "$label: once it can be checked, the pane launches"
            assert_eq "$(there)" "$([[ "$days" == 8 ]] && echo there || echo gone)" "$label: and the limit decides"
            [[ "$days" == 9 ]] || continue
            [[ -n "$(id_of "$record")" && "$(id_of "$record")" != "$id" ]] \
                && ok "$label: with an inventory of its own" || bad "$label: it was launched as a resume"
        done
    done
done
mend
rm -f "$root/bin"/* "$FLEET_STATE_DIR/dispatch-mode"

summarize "fleet-clean temp-only resume fault tests"
