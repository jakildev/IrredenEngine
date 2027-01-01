#!/usr/bin/env bash
# Tests for the ledgers fleet-decisions renders once: agent-approved stamps,
# issues closed as delivered and auto-merges.
# Runs on test_decisions.sh's fixture.
#
# Covers:
#   - agent-approved stamps: a graduated triage stamp in the audit log renders
#     once under "Agent-approved since last digest", names issue, class, mode
#     and time, skips lines without a timestamp, human:approved lines and the
#     other repo, and never renders again; the per-repo byte-offset cursor
#     survives out-of-order and same-second stamps, leaves a scoped-out
#     repo's stamps unread, waits on an unterminated line and restarts on a
#     replaced log
#   - auto-closed ledger: each issue reconcile R13 closed renders once under
#     its own heading with its PR, reason and residuals; a failed comment is
#     named; a scoped run leaves the other repo's offset unmoved
#   - auto-merged section: touched areas, the by-area roll-up and the
#     fleet-control / instructions call-outs

set -uo pipefail

SCRIPT_DIR=$(cd "$(dirname "$0")/.." && pwd)
source "$(dirname "$0")/lib_preflight.sh"
# shellcheck source=scripts/fleet/tests/test_decisions.sh
source "$(dirname "$0")/test_decisions.sh"

# --- agent-approved stamps: seen once --------------------------------------
# A graduated triage stamp (triage-protocol.md § Graduation) lands in the
# digest once. The seen marker is a per-repo byte offset into the
# append-only log, so stamp order and equal timestamps cannot skip or repeat
# one, and a scoped digest never consumes the other repo's stamps.

mkdir -p "$TMP/fleet-home/triage"
cat > "$TMP/fleet-home/triage/log.jsonl" << 'EOF'
{"repo":"jakildev/IrredenEngine","issue":203,"labels":["fleet:agent-approved","fleet:sonnet"],"ts":"2026-10-17T00:00:00Z","mode":"stamp","class":"default","verdict":"recommend-approve"}
{"repo":"jakildev/IrredenEngine","issue":999,"labels":["fleet:agent-approved","fleet:opus"],"ts":"2026-10-17T00:01:00Z","mode":"apply","class":"docs-capture","verdict":"recommend-approve"}
{"repo":"jakildev/IrredenEngine","issue":204,"labels":["human:approved","fleet:sonnet"],"ts":"2026-10-17T00:02:00Z","mode":"apply"}
{"repo":"jakildev/IrredenEngine","issue":205,"labels":["fleet:agent-approved","fleet:sonnet"]}
{"repo":"jakildev/irreden","issue":7,"labels":["fleet:agent-approved","fleet:sonnet"],"ts":"2026-10-17T00:03:00Z","mode":"stamp","class":"rebless"}
EOF
rm -f "$TMP/fleet-home/triage/.decisions-seen"
status=$(run_decisions --repo=engine)
out=$(cat "$TMP/out.txt")
assert_eq "$status" "0" "digest with agent-approved stamps exits 0"
assert_contains "$out" "## Agent-approved since last digest (2)" "every unseen graduated stamp in scope renders"
assert_contains "$out" "engine issue #203  idea: untriaged thing  [recommend-approve · default via stamp, 2026-10-17T00:00:00Z]" \
    "a default stamp names its issue, verdict, class, mode and time"
assert_contains "$out" "engine issue #999  (not open)" "a stamp on an issue no longer open still renders"
section=$(printf '%s\n' "$out" | awk '/^## Agent-approved since last digest/{p=1; next} /^## /{p=0} p')
assert_absent  "$section" "#204" "a human:approved apply line is not an agent-approved stamp"
assert_absent  "$section" "#205" "a line without a timestamp never renders"
assert_absent  "$section" "#7 " "a game stamp stays out of an engine-only digest"
LOG="$TMP/fleet-home/triage/log.jsonl"
SEEN="$TMP/fleet-home/triage/.decisions-seen"
seen_offset() {
    python3 -c 'import json, sys; print(json.load(open(sys.argv[1])).get(sys.argv[2], "none"))' "$SEEN" "$1"
}
log_size() { wc -c < "$LOG" | tr -d ' '; }
stamp_section() {
    printf '%s\n' "$1" | awk '/^## Agent-approved since last digest/{p=1; next} /^## /{p=0} p'
}
assert_eq "$(seen_offset engine)" "$(log_size)" "the engine cursor advances to the end of the log"
assert_eq "$(seen_offset game)" "none" "an engine-only digest leaves the game cursor unset"

status=$(run_decisions --repo=engine)
out=$(cat "$TMP/out.txt")
assert_eq "$status" "0" "second digest exits 0"
assert_absent "$out" "Agent-approved since last digest" "a stamp already seen never renders again"

# Out of order: the newer stamp is logged first. Both render, in log order.
cat >> "$LOG" << 'EOF'
{"repo":"jakildev/IrredenEngine","issue":206,"labels":["fleet:agent-approved","fleet:sonnet"],"ts":"2026-10-17T00:05:00Z","mode":"stamp","class":"rebless"}
{"repo":"jakildev/IrredenEngine","issue":207,"labels":["fleet:agent-approved","fleet:sonnet"],"ts":"2026-10-17T00:04:00Z","mode":"stamp","class":"rebless"}
EOF
run_decisions --repo=engine > /dev/null
section=$(stamp_section "$(cat "$TMP/out.txt")")
assert_contains "$(cat "$TMP/out.txt")" "## Agent-approved since last digest (2)" "out-of-order stamps both render"
assert_eq "$(printf '%s\n' "$section" | grep -o '#20[67]' | tr '\n' ' ')" "#206 #207 " \
    "stamps render in log order, not timestamp order"

# Same second as the newest seen stamp, and older than it: neither is skipped,
# and neither earlier stamp repeats.
cat >> "$LOG" << 'EOF'
{"repo":"jakildev/IrredenEngine","issue":208,"labels":["fleet:agent-approved","fleet:sonnet"],"ts":"2026-10-17T00:05:00Z","mode":"stamp","class":"rebless"}
{"repo":"jakildev/IrredenEngine","issue":209,"labels":["fleet:agent-approved","fleet:sonnet"],"ts":"2026-10-17T00:04:30Z","mode":"stamp","class":"rebless"}
EOF
run_decisions --repo=engine > /dev/null
section=$(stamp_section "$(cat "$TMP/out.txt")")
assert_contains "$(cat "$TMP/out.txt")" "## Agent-approved since last digest (2)" \
    "a stamp sharing the seen second and an older-stamped one both render"
assert_contains "$section" "#208" "a stamp in the same second as the newest seen one renders"
assert_contains "$section" "#209" "a stamp older than the newest seen one renders"
assert_absent  "$section" "#206" "an out-of-order stamp already seen does not repeat"
assert_absent  "$section" "#207" "an in-order stamp already seen does not repeat"

# The game stamp the engine-only digests passed over is still unread.
GH_STUB_GAME_PRS="$TMP/game-prs.json" GH_STUB_GAME_ISSUES="$TMP/game-issues.json" \
    run_decisions --repo=game > /dev/null
section=$(stamp_section "$(cat "$TMP/out.txt")")
assert_contains "$(cat "$TMP/out.txt")" "## Agent-approved since last digest (1)" \
    "a game digest renders the stamp the engine digests skipped"
assert_contains "$section" "game issue #7 " "the skipped game stamp renders in its own repo's digest"
assert_absent  "$section" "#208" "a game digest renders no engine stamp"
assert_eq "$(seen_offset game)" "$(log_size)" "the game cursor advances to the end of the log"

# A line still being appended (no newline yet) waits for the next digest.
printf '%s' '{"repo":"jakildev/IrredenEngine","issue":210,"labels":["fleet:agent-approved","fleet:sonnet"],"ts":"2026-10-17T00:06:00Z","mode":"stamp","class":"rebless"}' >> "$LOG"
run_decisions --repo=engine > /dev/null
assert_absent "$(cat "$TMP/out.txt")" "Agent-approved since last digest" "an unterminated line does not render"
printf '\n' >> "$LOG"
run_decisions --repo=engine > /dev/null
assert_contains "$(stamp_section "$(cat "$TMP/out.txt")")" "#210" "the line renders once its newline lands"

# A replaced log (shorter than the cursor) is read from its start.
cat > "$LOG" << 'EOF'
{"repo":"jakildev/IrredenEngine","issue":211,"labels":["fleet:agent-approved","fleet:sonnet"],"ts":"2026-10-17T00:07:00Z","mode":"stamp","class":"rebless"}
EOF
run_decisions --repo=engine > /dev/null
assert_contains "$(cat "$TMP/out.txt")" "## Agent-approved since last digest (1)" "a replaced log renders from its start"
assert_contains "$(stamp_section "$(cat "$TMP/out.txt")")" "#211" "the replaced log's stamp renders"

# --- auto-closed ledger: each reconcile R13 close seen once ------------------
# Same seen-marker mechanism as the stamps, over its own log and marker.

mkdir -p "$TMP/fleet-home/reconcile"
CLOSED="$TMP/fleet-home/reconcile/closed-delivered.jsonl"
CLOSED_SEEN="$TMP/fleet-home/reconcile/.decisions-seen"
closed_section() {
    printf '%s\n' "$1" | awk '/^## Auto-closed as delivered since last digest/{p=1; next} /^## /{p=0} p'
}
closed_offset() {
    python3 -c 'import json, sys; print(json.load(open(sys.argv[1])).get(sys.argv[2], "none"))' "$CLOSED_SEEN" "$1"
}
cat > "$CLOSED" << 'EOF'
{"ts":"2026-11-22T12:00:00Z","repo":"jakildev/IrredenEngine","issue":7204,"title":"task: delivered","pr":7900,"merge_sha":"abc","reason":"shipped whole by the PR","residuals":["#7300"],"commented":true,"host":"mac"}
{"ts":"2026-11-22T12:01:00Z","repo":"jakildev/irreden","issue":88,"title":"game task","pr":89,"merge_sha":"def","reason":"shipped","residuals":[],"commented":false,"host":"mac"}
EOF
status=$(run_decisions --repo=engine)
out=$(cat "$TMP/out.txt")
section=$(closed_section "$out")
assert_eq "$status" "0" "digest with an auto-closed issue exits 0"
assert_contains "$out" "## Auto-closed as delivered since last digest (1)" "an auto-close renders under its own heading"
assert_contains "$section" "engine issue #7204  task: delivered  [delivered by PR #7900, 2026-11-22T12:00:00Z]" \
    "the close names its issue, title, PR and time"
assert_contains "$section" "declined: shipped whole by the PR" "the close carries the decline reason"
assert_contains "$section" "decline also names: #7300" "the close carries the residual"
assert_absent "$section" "closing comment failed" "a posted comment prints no warning"
assert_absent "$section" "#88 " "a game close stays out of an engine-only digest"
assert_eq "$(closed_offset engine)" "$(wc -c < "$CLOSED" | tr -d ' ')" "the engine cursor advances to the end of the ledger"
assert_eq "$(closed_offset game)" "none" "an engine-only digest leaves the game offset unmoved"
assert_eq "$(seen_offset engine)" "$(log_size)" "the stamps cursor is its own, unmoved by the closes"

run_decisions --repo=engine > /dev/null
assert_absent "$(cat "$TMP/out.txt")" "Auto-closed as delivered" "a close already seen never renders again"

GH_STUB_GAME_PRS="$TMP/game-prs.json" GH_STUB_GAME_ISSUES="$TMP/game-issues.json" \
    run_decisions --repo=game > /dev/null
section=$(closed_section "$(cat "$TMP/out.txt")")
assert_contains "$section" "game issue #88 " "the close the engine digests skipped renders in its own repo's digest"
assert_contains "$section" "warn: the closing comment failed to post" "a failed comment is named"
assert_absent "$section" "#7204" "a game digest renders no engine close"

# --- auto-merge ledger: rendered from the digest-tick cursor, never moved here --

AM_LEDGER="$TMP/fleet-home/logs/automerge-audit.log"
AM_CURSOR="$TMP/fleet-home/digest/automerge-cursor"
mkdir -p "$(dirname "$AM_LEDGER")" "$(dirname "$AM_CURSOR")"
am_section() {
    printf '%s\n' "$1" | awk '/^## Auto-merged since last digest/{p=1; next} /^## /{p=0} p'
}
cat > "$AM_LEDGER" << 'EOF'
{"ts":"2026-10-20T12:00:00Z","event":"merge","repo":"jakildev/IrredenEngine","pr":301,"class":"rebless","title":"test(macos): re-bless nine refs","provenance":{"review_author":"jakildev"}}
{"ts":"2026-10-20T12:00:01Z","event":"audit-complete","repo":"jakildev/IrredenEngine","pr":301}
{"ts":"2026-10-20T12:30:00Z","event":"merge","repo":"jakildev/irreden","pr":44,"class":"rebless","title":"game re-bless","provenance":{"review_author":"jakildev"}}
{"ts":"2026-10-20T13:00:00Z","event":"rollback","repo":"jakildev/IrredenEngine","pr":301,"revert_pr":305}
EOF
rm -f "$AM_CURSOR"
run_decisions --repo=engine > /dev/null
out=$(cat "$TMP/out.txt")
assert_contains "$out" "## Auto-merged since last digest (2)" "engine merge and rollback render; the other repo's merge does not"
assert_contains "$(am_section "$out")" "engine PR #301  test(macos): re-bless nine refs  [auto-merged class=rebless, approved by jakildev, 2026-10-20T12:00:00Z]" "merge line names PR, title, class, approver, time"
assert_contains "$(am_section "$out")" "engine PR #301  ROLLED BACK by revert PR #305" "rollback line names the revert PR"
assert_absent "$(am_section "$out")" "#44" "a scoped-out repo's merge does not render"
assert_absent "$(am_section "$out")" "audit-complete" "audit bookkeeping events do not render"
[[ -e "$AM_CURSOR" ]] && bad "fleet-decisions wrote the auto-merge cursor (the digest tick owns it)" || ok "fleet-decisions never writes the auto-merge cursor"

run_decisions --repo=engine > /dev/null
assert_contains "$(cat "$TMP/out.txt")" "## Auto-merged since last digest (2)" "with no cursor movement a hand-run digest renders the same events again"

# The digest tick's cursor past the first two lines hides them.
head -2 "$AM_LEDGER" | wc -c | tr -d ' ' > "$AM_CURSOR"
run_decisions --repo=engine > /dev/null
out=$(cat "$TMP/out.txt")
assert_contains "$out" "## Auto-merged since last digest (1)" "events before the cursor are not rendered again"
assert_contains "$(am_section "$out")" "ROLLED BACK" "the event past the cursor renders"

# The tick's pinned end hides a line appended after the pin.
pinned=$(head -3 "$AM_LEDGER" | wc -c | tr -d ' ')
printf '0\n' > "$AM_CURSOR"
PATH="$TMP/bin:$PATH" FLEET_HOME="$TMP/fleet-home" FLEET_AUTOMERGE_LEDGER_END="$pinned" \
    "$FLEET_DECISIONS" --repo=engine > "$TMP/out.txt" 2> "$TMP/err.txt"
out=$(cat "$TMP/out.txt")
assert_contains "$out" "## Auto-merged since last digest (1)" "only events before the pinned end render"
assert_absent "$(am_section "$out")" "ROLLED BACK" "the event appended after the pin waits"

# An off-boundary cursor (replaced ledger) reads from the start.
printf '7\n' > "$AM_CURSOR"
run_decisions --repo=engine > /dev/null
assert_contains "$(cat "$TMP/out.txt")" "## Auto-merged since last digest (2)" "an off-boundary cursor reads the ledger from its start"

rm -f "$AM_LEDGER" "$AM_CURSOR"
run_decisions --repo=engine > /dev/null
assert_absent "$(cat "$TMP/out.txt")" "Auto-merged since last digest" "no ledger, no section"

# --- auto-merged section: what each merge touched --------------------------------

mkdir -p "$(dirname "$AM_LEDGER")" "$(dirname "$AM_CURSOR")"
cat > "$AM_LEDGER" << 'EOF'
{"ts":"2026-10-21T12:00:00Z","event":"merge","repo":"jakildev/IrredenEngine","pr":311,"class":"all","title":"render: trim a pass","provenance":{"review_author":"jakildev"},"files":4,"areas":["engine/render","test"],"flags":[]}
{"ts":"2026-10-21T12:05:00Z","event":"merge","repo":"jakildev/IrredenEngine","pr":312,"class":"all","title":"fleet: tune a lane","provenance":{"review_author":"jakildev"},"files":3,"areas":["scripts/fleet","docs/agents"],"flags":["fleet-control"]}
{"ts":"2026-10-21T12:10:00Z","event":"merge","repo":"jakildev/IrredenEngine","pr":313,"class":"all","title":"render: note a pattern","provenance":{"review_author":"jakildev"},"files":2,"areas":["engine/render"],"flags":["instructions"]}
{"ts":"2026-10-21T12:11:00Z","event":"merge-pending","repo":"jakildev/IrredenEngine","pr":314,"class":"all","title":"stack bottom"}
EOF
rm -f "$AM_CURSOR"
run_decisions --repo=engine > /dev/null
section=$(am_section "$(cat "$TMP/out.txt")")
assert_contains "$(cat "$TMP/out.txt")" "## Auto-merged since last digest (3)" "a merge still in flight is not a merge yet"
assert_contains "$section" "by area: engine/render 2 · scripts/fleet 1" "merges roll up by their largest area"
assert_contains "$section" "touching fleet-control: #312" "a merge into the fleet's own tooling is called out"
assert_contains "$section" "touching instructions: #313" "a merge into an agent-instruction file is called out"
assert_contains "$section" "touched: 4 file(s) in engine/render, test" "each merge names its file count and areas"
assert_contains "$section" "touched: 3 file(s) in scripts/fleet, docs/agents  [fleet-control]" "flags ride on the touched line"
assert_absent "$section" "#314" "the pending request renders nowhere"
rm -f "$AM_LEDGER" "$AM_CURSOR"

assert_codex_unused

summarize "fleet-decisions ledger tests"
