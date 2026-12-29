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

summarize "fleet-clean temp-only resume limit tests"
