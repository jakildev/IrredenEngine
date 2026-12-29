#!/usr/bin/env bash
# Tests for fleet-triage-sweep (the architect-managed triage sweep).
#
# Hermetic: `gh` is a PATH stub serving fixtures, exiting 99 on any
# unexpected invocation (fails closed — no live GitHub). FLEET_HOME points
# at a temp dir so the prior-verdict annotation and the audit log never
# touch the real ~/.fleet.
#
# Covers:
#   - list: untriaged predicate picks exactly the label-less issues; an
#     issue with any fleet:/human: label never appears; oldest-first order
#   - list: a re-surfaced issue is annotated with its prior verdict
#   - apply: refuses (non-zero, no gh write) without human_confirmed
#   - apply: refuses when no entry is confirmed
#   - apply: refuses a confirmed entry whose labels are outside the allowlist
#   - apply --dry-run: emits the expected `gh issue edit --add-label` set,
#     no `gh issue close`, and reports the race-guard issue as skipped
#   - apply: recommend-close is reported as a ready-to-run line, never run
#   - apply: a confirmed recommend-close with no labels is reported, not
#     rejected; a confirmed approve with no labels still refuses
#   - apply: a label-less close that gained a state label since staging, or
#     is no longer open, is skipped with no ready-to-run close line
#   - apply: a graduated-class entry (class + complete bar) stamps
#     fleet:agent-approved plus the model label; an incomplete bar, a
#     direction entry or a verdict other than exactly recommend-approve
#     refuses the whole apply with no gh write; a park entry
#     stages human:owned; an owner-only entry posts its question before
#     needs-human; the audit line carries empty fields without shifting
#   - apply: labels_at_staging narrows the race guard to labels gained beyond
#     the staged set
#   - stamp: a complete graduated comment posts and stamps; direction and an
#     incomplete bar recommend; an issue already carrying any fleet:/human:
#     label is skipped with no write; a prior `## Triage` comment is retriaged
#     after its state label is removed; a state label
#     or a close that lands between the first read and the label write stops
#     the label and audit writes; a closed issue is skipped with no write; a
#     live view or re-read without its list or state refuses;
#     --dry-run writes nothing; --comment-file required
#   - --repo is required; dual-spelling (--repo= empty) rejected

set -uo pipefail

SCRIPT_DIR=$(cd "$(dirname "$0")/.." && pwd)
source "$(dirname "$0")/lib_preflight.sh"
SWEEP="$SCRIPT_DIR/fleet-triage-sweep"
source "$(dirname "$0")/lib_assert.sh"

if [[ ! -x "$SWEEP" ]]; then
    echo "test setup: fleet-triage-sweep not found at $SWEEP" >&2
    exit 1
fi

TMP=$(mktemp -d "${TMPDIR:-/tmp}/test-triage-sweep.XXXXXX")
trap 'rm -rf "$TMP"' EXIT

# --- fixtures ---------------------------------------------------------------
#
# issue 301 untriaged, oldest. issue 302 untriaged, newer, and carries a prior verdict.
# issue 303 has a human: label, issue 304 a fleet: label — both must stay invisible.
# issue 305 models the race: the staging file has it as untriaged, but live it now
# carries human:owned, so `list` correctly omits it and `apply` skips it.
# Untriaged set is therefore {301, 302}.

cat > "$TMP/issues.json" << 'EOF'
[
  {"number": 302, "author": {"login": "jakildev", "is_bot": false}, "title": "idea: newer untriaged", "url": "u2",
   "createdAt": "2026-02-01T00:00:00Z", "labels": []},
  {"number": 301, "author": {"login": "jakildev", "is_bot": false}, "title": "idea: oldest untriaged", "url": "u1",
   "createdAt": "2026-01-01T00:00:00Z", "labels": []},
  {"number": 303, "author": {"login": "jakildev", "is_bot": false}, "title": "task: already approved", "url": "u3",
   "createdAt": "2026-01-15T00:00:00Z", "labels": [{"name": "human:approved"}]},
  {"number": 304, "author": {"login": "jakildev", "is_bot": false}, "title": "task: already queued", "url": "u4",
   "createdAt": "2026-01-20T00:00:00Z", "labels": [{"name": "fleet:queued"}]},
  {"number": 305, "author": {"login": "jakildev", "is_bot": false}, "title": "idea: raced", "url": "u5",
   "createdAt": "2026-03-01T00:00:00Z", "labels": [{"name": "human:owned"}]}
]
EOF

mkdir -p "$TMP/bin"
cat > "$TMP/bin/gh" << EOF
#!/usr/bin/env bash
fixtures="$TMP"
EOF
cat >> "$TMP/bin/gh" << 'EOF'
repo=""
fields=""
body_file=""
prev=""
for arg in "$@"; do
    [[ "$prev" == "--repo" ]] && repo="$arg"
    [[ "$prev" == "--json" ]] && fields="$arg"
    [[ "$prev" == "--body-file" ]] && body_file="$arg"
    prev="$arg"
done
case "$1 $2 $repo" in
    api\ repos/jakildev/IrredenEngine/issues/*/comments\?per_page=100\ )
        number="${2%/comments*}"
        if [[ -f "$fixtures/post-${number##*/}" ]]; then
            python3 -c 'import json,sys; print(json.dumps([{"body":open(sys.argv[1]).read(),"user":{"login":"jakildev"},"html_url":"https://example.invalid/c"}]))' "$fixtures/post-${number##*/}"
        else
            echo '[]'
        fi
        ;;
    "api repos/jakildev/IrredenEngine/issues?state=open&per_page=100 ")
        python3 - "$fixtures/issues.json" <<'PY'
import json, sys
rows = json.load(open(sys.argv[1], encoding="utf-8"))
for row in rows:
    author = row.get("author") or {}
    login = author.get("login", "")
    row["user"] = {"login": login, "type": "Bot" if author.get("is_bot") else "User"}
    row["author_association"] = "OWNER" if login == "jakildev" else "COLLABORATOR" if login == "trusted-member" else "NONE"
print(json.dumps(rows))
PY
        ;;
    api\ repos/jakildev/IrredenEngine/issues/[0-9]*\ )
        number="${2##*/}"
        python3 - "$fixtures/view-$number.json" <<'PY'
import json, sys
row = json.load(open(sys.argv[1], encoding="utf-8"))
author = row.get("author") or {}
login = author.get("login", "")
print(json.dumps({"number": row.get("number"),
                  "user": {"login": login, "type": "Bot" if author.get("is_bot") else "User"},
                  "author_association": "OWNER" if login == "jakildev" else "COLLABORATOR" if login == "trusted-member" else "NONE"}))
PY
        ;;
    "issue list jakildev/IrredenEngine") cat "$fixtures/issues.json" ;;
    "issue edit jakildev/IrredenEngine")
        echo "$*" >> "$fixtures/gh-writes.log"
        echo "edit $3" >> "$fixtures/gh-actions.log"
        ;;
    "issue close jakildev/IrredenEngine")
        echo "$*" >> "$fixtures/gh-closes.log" ;;
    # Like gh, the view emits only the --json fields asked for.
    # Read <n> of an issue serves view-<N>-read<n>.json when the fixture has one.
    "issue view jakildev/IrredenEngine")
        reads=$(( $(cat "$fixtures/view-$3.reads" 2>/dev/null || echo 0) + 1 ))
        echo "$reads" > "$fixtures/view-$3.reads"
        src="$fixtures/view-$3.json"
        [[ -f "$fixtures/view-$3-read$reads.json" ]] && src="$fixtures/view-$3-read$reads.json"
        python3 -c '
import json, sys
with open(sys.argv[1], encoding="utf-8") as f:
    view = json.load(f)
print(json.dumps({k: view[k] for k in sys.argv[2].split(",") if k in view}))
' "$src" "$fields" ;;
    "issue comment jakildev/IrredenEngine")
        cp "$body_file" "$fixtures/post-$3"
        echo "$*" >> "$fixtures/gh-comments.log"
        echo "comment $3" >> "$fixtures/gh-actions.log"
        [[ -n "$body_file" ]] && cat "$body_file" >> "$fixtures/gh-comment-bodies.log"
        ;;
    *) echo "gh stub: unexpected invocation: $*" >&2; exit 99 ;;
esac
EOF
chmod +x "$TMP/bin/gh"

mkdir -p "$TMP/fleet-home/triage"

run_sweep() {
    PATH="$TMP/bin:$PATH" FLEET_HOME="$TMP/fleet-home" \
        "$SWEEP" "$@" > "$TMP/out.txt" 2> "$TMP/err.txt"
    echo $?
}

# --- list -------------------------------------------------------------------

status=$(run_sweep list --repo engine)
out=$(cat "$TMP/out.txt")

assert_eq "$status" "0" "list exits 0"
assert_contains "$out" "2 untriaged issue(s)" "untriaged count excludes every labeled issue"
assert_contains "$out" "#301" "label-less issue listed"
assert_contains "$out" "#302" "second label-less issue listed"
assert_absent  "$out" "#303" "human:-labeled issue never appears"
assert_absent  "$out" "#304" "fleet:-labeled issue never appears"

# oldest-first: issue 301 (2026-01-01) must precede issue 302 (2026-02-01)
order=$(grep -o '#30[0-9]' "$TMP/out.txt" | head -2 | tr '\n' ' ')
assert_eq "$order" "#301 #302 " "list is oldest-first"

# --- list: prior-verdict annotation -----------------------------------------

cat > "$TMP/fleet-home/triage/engine-sweep-2026-01-05.json" << 'EOF'
{
  "repo": "jakildev/IrredenEngine",
  "generated_at": "2026-01-05T00:00:00Z",
  "human_confirmed": true,
  "entries": [
    {"number": 302, "title": "idea: newer untriaged", "verdict": "park",
     "labels": ["human:owned"], "basis": "b", "confirmed": false}
  ]
}
EOF

status=$(run_sweep list --repo engine)
out=$(cat "$TMP/out.txt")
assert_eq "$status" "0" "list with prior staging exits 0"
assert_contains "$out" "prior verdict: park" "re-surfaced issue annotated with prior verdict"
assert_contains "$out" "re-surfaced" "re-surfaced marker rendered"

# --- apply: unconfirmed file refused ----------------------------------------

: > "$TMP/gh-writes.log"
cat > "$TMP/unconfirmed.json" << 'EOF'
{
  "repo": "jakildev/IrredenEngine",
  "generated_at": "2026-07-30T00:00:00Z",
  "human_confirmed": false,
  "entries": [
    {"number": 301, "verdict": "recommend-approve",
     "labels": ["human:approved", "fleet:sonnet"], "confirmed": true}
  ]
}
EOF

status=$(run_sweep apply --repo engine "$TMP/unconfirmed.json")
err=$(cat "$TMP/err.txt")
assert_eq "$status" "1" "apply without human_confirmed exits non-zero"
assert_contains "$err" "human_confirmed" "refusal names the missing marker"
assert_eq "$(wc -l < "$TMP/gh-writes.log" | tr -d ' ')" "0" "unconfirmed apply issues no gh write"

# --- apply: confirmed at top level but no entry confirmed -------------------

cat > "$TMP/none-confirmed.json" << 'EOF'
{
  "repo": "jakildev/IrredenEngine",
  "human_confirmed": true,
  "entries": [
    {"number": 301, "verdict": "park", "labels": ["human:owned"], "confirmed": false}
  ]
}
EOF

status=$(run_sweep apply --repo engine "$TMP/none-confirmed.json")
err=$(cat "$TMP/err.txt")
assert_eq "$status" "1" "apply with no confirmed entry exits non-zero"
assert_contains "$err" "no entry is marked confirmed" "refusal names the empty confirmed set"
assert_eq "$(wc -l < "$TMP/gh-writes.log" | tr -d ' ')" "0" "still no gh write"

# --- apply: label outside the allowlist refused -----------------------------

cat > "$TMP/bad-label.json" << 'EOF'
{
  "repo": "jakildev/IrredenEngine",
  "human_confirmed": true,
  "entries": [
    {"number": 301, "verdict": "recommend-approve",
     "labels": ["human:approved", "fleet:queued"], "confirmed": true}
  ]
}
EOF

status=$(run_sweep apply --repo engine "$TMP/bad-label.json")
out=$(cat "$TMP/out.txt")
err=$(cat "$TMP/err.txt")
assert_eq "$status" "1" "apply refuses a scout-owned label"
assert_contains "$out" "outside the apply allowlist" "rejection names the allowlist"
assert_contains "$out" "fleet:queued" "rejection names the offending label"
assert_contains "$err" "refusing" "refusal reaches stderr"
assert_eq "$(wc -l < "$TMP/gh-writes.log" | tr -d ' ')" "0" "allowlist violation issues no gh write"

# --- apply --dry-run: expected command set, race guard, no close ------------

cat > "$TMP/confirmed.json" << 'EOF'
{
  "repo": "jakildev/IrredenEngine",
  "human_confirmed": true,
  "entries": [
    {"number": 301, "verdict": "recommend-approve",
     "labels": ["human:approved", "fleet:sonnet"], "confirmed": true},
    {"number": 305, "verdict": "recommend-approve",
     "labels": ["human:approved", "fleet:opus"], "confirmed": true},
    {"number": 302, "verdict": "recommend-close",
     "labels": ["human:owned"], "confirmed": true}
  ]
}
EOF

: > "$TMP/gh-closes.log"
status=$(run_sweep apply --repo engine "$TMP/confirmed.json" --dry-run)
out=$(cat "$TMP/out.txt")

assert_eq "$status" "0" "confirmed dry-run exits 0"
assert_contains "$out" "would run: gh issue edit 301 --repo jakildev/IrredenEngine --add-label human:approved --add-label fleet:sonnet" \
    "dry-run emits the exact add-label command for the clean entry"
assert_contains "$out" "skipped   #305" "race-guard issue reported skipped"
assert_contains "$out" "gained human:owned since staging" "skip reason names the label gained since staging"
assert_absent  "$out" "would run: gh issue edit 305" "raced issue is not in the command set"
assert_contains "$out" "2 issue(s) would be labeled, 0 closed" "dry-run summary counts only appliable entries"
assert_absent  "$out" "gh issue close 305" "no close line for a non-close verdict"
assert_contains "$out" "gh issue close 302" "recommend-close reported as a ready-to-run line"
assert_eq "$(wc -l < "$TMP/gh-writes.log" | tr -d ' ')" "0" "dry-run issues no gh write"
assert_eq "$(wc -l < "$TMP/gh-closes.log" | tr -d ' ')" "0" "sweep never calls gh issue close"

# --- apply --dry-run: a confirmed close stages no labels ---------------------
# The close is the human's act, so the entry carries nothing for apply to
# write; it must still be reported, and must not refuse the entries beside it.

cat > "$TMP/close-no-labels.json" << 'EOF'
{
  "repo": "jakildev/IrredenEngine",
  "human_confirmed": true,
  "confirmed_by": "in-session 2026-11-05",
  "entries": [
    {"number": 302, "verdict": "recommend-approve",
     "labels": ["human:approved", "fleet:opus"], "confirmed": true},
    {"number": 301, "verdict": "recommend-close", "labels": [], "confirmed": true}
  ]
}
EOF

: > "$TMP/gh-closes.log"
status=$(run_sweep apply --repo engine "$TMP/close-no-labels.json" --dry-run)
out=$(cat "$TMP/out.txt")

assert_eq "$status" "0" "a confirmed label-less close does not refuse the apply"
assert_absent  "$out" "rejected" "a confirmed label-less close is not a rejection"
assert_contains "$out" "would run: gh issue edit 302 --repo jakildev/IrredenEngine --add-label human:approved --add-label fleet:opus" \
    "the approve entry beside it still plans its labels"
assert_contains "$out" "1 issue(s) would be labeled, 0 closed" "the close entry is not counted as a label write"
assert_contains "$out" "gh issue close 301" "the label-less close is reported as a ready-to-run line"
assert_eq "$(wc -l < "$TMP/gh-closes.log" | tr -d ' ')" "0" "sweep never calls gh issue close"

# A label-less close still passes the live-state guard: 305 gained
# human:owned since staging and 399 is no longer open.
cat > "$TMP/close-raced.json" << 'EOF'
{
  "repo": "jakildev/IrredenEngine",
  "human_confirmed": true,
  "entries": [
    {"number": 301, "verdict": "recommend-close", "labels": [], "confirmed": true},
    {"number": 305, "verdict": "recommend-close", "labels": [], "confirmed": true},
    {"number": 399, "verdict": "recommend-close", "labels": [], "confirmed": true}
  ]
}
EOF

: > "$TMP/gh-closes.log"
status=$(run_sweep apply --repo engine "$TMP/close-raced.json" --dry-run)
out=$(cat "$TMP/out.txt")

assert_eq "$status" "0" "a raced label-less close does not refuse the apply"
assert_contains "$out" "skipped   #305: gained human:owned since staging" \
    "a label-less close that gained a state label is skipped"
assert_contains "$out" "skipped   #399: no longer open" "a label-less close on a closed issue is skipped"
assert_absent  "$out" "gh issue close 305" "no ready-to-run close for the raced issue"
assert_absent  "$out" "gh issue close 399" "no ready-to-run close for the closed issue"
assert_contains "$out" "gh issue close 301" "the clean label-less close is still reported"
assert_eq "$(wc -l < "$TMP/gh-closes.log" | tr -d ' ')" "0" "sweep never calls gh issue close"

cat > "$TMP/approve-no-labels.json" << 'EOF'
{
  "repo": "jakildev/IrredenEngine",
  "human_confirmed": true,
  "entries": [
    {"number": 301, "verdict": "recommend-approve", "labels": [], "confirmed": true}
  ]
}
EOF

status=$(run_sweep apply --repo engine "$TMP/approve-no-labels.json" --dry-run)
out=$(cat "$TMP/out.txt")

assert_eq "$status" "1" "a confirmed approve with no labels refuses"
assert_contains "$out" "(no labels staged)" "the rejection names the empty label set"

# --- apply --dry-run touches no filesystem state ----------------------------
# A read-only path must not create ~/.fleet/triage/ as a side effect.

mkdir -p "$TMP/pristine-home"
PATH="$TMP/bin:$PATH" FLEET_HOME="$TMP/pristine-home" \
    "$SWEEP" apply --repo engine "$TMP/confirmed.json" --dry-run > /dev/null 2>&1
if [[ -e "$TMP/pristine-home/triage" ]]; then
    bad "dry-run creates no ~/.fleet/triage state dir"
else
    ok "dry-run creates no ~/.fleet/triage state dir"
fi

# --- apply (live): writes labels, logs audit, still never closes ------------

status=$(run_sweep apply --repo engine "$TMP/confirmed.json")
out=$(cat "$TMP/out.txt")
writes=$(cat "$TMP/gh-writes.log")

assert_eq "$status" "0" "confirmed apply exits 0"
assert_contains "$writes" "issue edit 301 --repo jakildev/IrredenEngine --add-label human:approved --add-label fleet:sonnet" \
    "apply writes the staged label set"
assert_absent  "$writes" "issue edit 305" "race-guarded issue never written"
assert_contains "$out" "2 issue(s) labeled, 0 closed" "apply summary"
assert_eq "$(wc -l < "$TMP/gh-closes.log" | tr -d ' ')" "0" "apply never calls gh issue close"
assert_contains "$(cat "$TMP/fleet-home/triage/log.jsonl")" '"issue":301' "audit log records the applied issue"
assert_contains "$(cat "$TMP/fleet-home/triage/log.jsonl")" '"labels":["human:approved", "fleet:sonnet"]' \
    "audit log stores labels as a JSON array, not a CLI-flag string"
if python3 -c '
import json, sys
with open(sys.argv[1], encoding="utf-8") as f:
    for line in f:
        entry = json.loads(line)
        assert isinstance(entry["labels"], list), entry
' "$TMP/fleet-home/triage/log.jsonl" 2>/dev/null; then
    ok "every audit-log line parses as JSON with a list-valued labels field"
else
    bad "every audit-log line parses as JSON with a list-valued labels field"
fi

# --- apply: a graduated-class entry stamps fleet:agent-approved -------------

cat > "$TMP/graduated.json" << 'EOF'
{
  "repo": "jakildev/IrredenEngine",
  "human_confirmed": true,
  "entries": [
    {"number": 301, "verdict": "recommend-approve", "class": "rebless",
     "bar": {"measurement": "14/14 rows match, max delta 0 on macos-debug",
             "host": "macos", "confinement": "one framebuffer pixel (criterion 2)"},
     "labels": ["fleet:agent-approved", "fleet:sonnet"], "confirmed": true},
    {"number": 302, "verdict": "park", "basis": "owned by the open PR #999",
     "labels": ["human:owned"], "confirmed": true}
  ]
}
EOF
: > "$TMP/gh-writes.log"
status=$(run_sweep apply --repo engine "$TMP/graduated.json")
writes=$(cat "$TMP/gh-writes.log")
assert_eq "$status" "0" "graduated apply exits 0"
assert_contains "$writes" "issue edit 301 --repo jakildev/IrredenEngine --add-label fleet:agent-approved --add-label fleet:sonnet" \
    "a complete rebless entry stamps fleet:agent-approved plus the model label"
assert_contains "$writes" "issue edit 302 --repo jakildev/IrredenEngine --add-label human:owned" \
    "a park entry naming its owner stamps human:owned"
assert_contains "$(tail -2 "$TMP/fleet-home/triage/log.jsonl")" '"class":"rebless"' "audit log records the class"
assert_contains "$(tail -2 "$TMP/fleet-home/triage/log.jsonl")" '"mode":"apply"' "audit log records the mode"
assert_contains "$(tail -1 "$TMP/fleet-home/triage/log.jsonl")" '"ts":"20' "audit log records a timestamp"
assert_contains "$(tail -1 "$TMP/fleet-home/triage/log.jsonl")" '"verdict":"park"' \
    "an empty class does not shift the verdict audit field"
assert_absent "$(tail -1 "$TMP/fleet-home/triage/log.jsonl")" '"class":' \
    "an empty class stays absent from the audit line"

cat > "$TMP/owner-question-apply.json" << 'EOF'
{
  "repo": "jakildev/IrredenEngine",
  "human_confirmed": true,
  "entries": [
    {"number": 301, "verdict": "recommend-approve", "class": "product-call",
     "question": "Should this capability become part of the product?",
     "options": ["Keep it private.", "Add it to the product."],
     "recommendation": "Keep it private until a caller is approved.",
     "basis": "The requested behavior is a product choice.",
     "labels": ["fleet:needs-human"], "confirmed": true}
  ]
}
EOF
: > "$TMP/gh-writes.log"; : > "$TMP/gh-comments.log"; : > "$TMP/gh-comment-bodies.log"; : > "$TMP/gh-actions.log"
status=$(run_sweep apply --repo engine "$TMP/owner-question-apply.json")
assert_eq "$status" "0" "owner-only apply exits 0"
assert_contains "$(cat "$TMP/gh-comments.log")" "issue comment 301" \
    "owner-only apply posts the staged question"
assert_contains "$(cat "$TMP/gh-comment-bodies.log")" "**Question:** Should this capability become part of the product?" \
    "owner-only apply renders the question into the comment"
assert_contains "$(cat "$TMP/gh-writes.log")" "issue edit 301 --repo jakildev/IrredenEngine --add-label fleet:needs-human" \
    "owner-only apply labels the issue after posting the question"
assert_eq "$(cat "$TMP/gh-actions.log")" $'comment 301\nedit 301' \
    "owner-only apply posts the question before its state label"

cat > "$TMP/incomplete.json" << 'EOF'
{
  "repo": "jakildev/IrredenEngine",
  "human_confirmed": true,
  "entries": [
    {"number": 301, "verdict": "recommend-approve", "class": "docs-capture",
     "bar": {"ruling": "https://example.invalid/issues/1#issuecomment-2"},
     "labels": ["fleet:agent-approved", "fleet:sonnet"], "confirmed": true}
  ]
}
EOF
: > "$TMP/gh-writes.log"
status=$(run_sweep apply --repo engine "$TMP/incomplete.json")
out=$(cat "$TMP/out.txt")
err=$(cat "$TMP/err.txt")
assert_eq "$status" "1" "apply refuses a graduated entry with an incomplete bar"
assert_contains "$out" "missing grep" "refusal names the missing bar key"
assert_contains "$err" "refusing" "bar refusal reaches stderr"
assert_eq "$(wc -l < "$TMP/gh-writes.log" | tr -d ' ')" "0" "incomplete bar issues no gh write"

cat > "$TMP/direction.json" << 'EOF'
{
  "repo": "jakildev/IrredenEngine",
  "human_confirmed": true,
  "entries": [
    {"number": 301, "verdict": "recommend-approve", "class": "direction",
     "labels": ["fleet:agent-approved", "fleet:opus"], "confirmed": true}
  ]
}
EOF
status=$(run_sweep apply --repo engine "$TMP/direction.json")
out=$(cat "$TMP/out.txt")
assert_eq "$status" "1" "apply refuses fleet:agent-approved on a direction entry"
assert_contains "$out" "recommend-only" "refusal says direction stays recommend-only"
assert_eq "$(wc -l < "$TMP/gh-writes.log" | tr -d ' ')" "0" "direction entry issues no gh write"

cat > "$TMP/suffixed-verdict.json" << 'EOF'
{
  "repo": "jakildev/IrredenEngine",
  "human_confirmed": true,
  "entries": [
    {"number": 301, "verdict": "recommend-approve-extra", "class": "rebless",
     "bar": {"measurement": "14/14 rows match, max delta 0 on macos-debug",
             "host": "macos", "confinement": "one framebuffer pixel (criterion 2)"},
     "labels": ["fleet:agent-approved", "fleet:sonnet"], "confirmed": true}
  ]
}
EOF
status=$(run_sweep apply --repo engine "$TMP/suffixed-verdict.json")
out=$(cat "$TMP/out.txt")
assert_eq "$status" "1" "apply refuses fleet:agent-approved on a suffixed verdict"
assert_contains "$out" "needs verdict exactly recommend-approve" "refusal names the exact verdict"
assert_eq "$(wc -l < "$TMP/gh-writes.log" | tr -d ' ')" "0" "suffixed verdict issues no gh write"

# A verification-run promises no plan, and ingest queues a plan-less issue
# only on an opt-out label: the stamp writes fleet:no-plan, and only it does.
VERIFY_BAR='"bar": {"criteria": "render-verify --target IRPerfGrid exits 0", "host": "windows", "no_plan": "fleet:no-plan"}'
cat > "$TMP/verification.json" << EOF
{
  "repo": "jakildev/IrredenEngine",
  "human_confirmed": true,
  "entries": [
    {"number": 301, "verdict": "recommend-approve", "class": "verification-run", $VERIFY_BAR,
     "labels": ["fleet:agent-approved", "fleet:sonnet", "fleet:no-plan"], "confirmed": true}
  ]
}
EOF
: > "$TMP/gh-writes.log"
status=$(run_sweep apply --repo engine "$TMP/verification.json")
writes=$(cat "$TMP/gh-writes.log")
assert_eq "$status" "0" "verification-run apply exits 0"
assert_eq "$writes" "issue edit 301 --repo jakildev/IrredenEngine --add-label fleet:agent-approved --add-label fleet:sonnet --add-label fleet:no-plan" \
    "a complete verification-run entry stamps approval, the model label and fleet:no-plan"
assert_contains "$(tail -1 "$TMP/fleet-home/triage/log.jsonl")" '"labels":["fleet:agent-approved", "fleet:sonnet", "fleet:no-plan"]' \
    "the audit line records fleet:no-plan"

for case in \
    'verification-run|"fleet:agent-approved", "fleet:sonnet"|also writes fleet:no-plan' \
    'rebless|"fleet:agent-approved", "fleet:sonnet", "fleet:no-plan"|fleet:no-plan rides only' \
    'verification-run|"human:approved", "fleet:no-plan"|fleet:no-plan rides only'; do
    IFS='|' read -r cls staged reason <<< "$case"
    bar="$VERIFY_BAR"
    [[ "$cls" == rebless ]] && bar='"bar": {"measurement": "14/14 rows match", "host": "macos", "confinement": "one framebuffer pixel"}'
    cat > "$TMP/no-plan-misuse.json" << EOF
{
  "repo": "jakildev/IrredenEngine",
  "human_confirmed": true,
  "entries": [
    {"number": 301, "verdict": "recommend-approve", "class": "$cls", $bar,
     "labels": [$staged], "confirmed": true}
  ]
}
EOF
    : > "$TMP/gh-writes.log"
    status=$(run_sweep apply --repo engine "$TMP/no-plan-misuse.json")
    out=$(cat "$TMP/out.txt")
    assert_eq "$status" "1" "apply refuses $cls staging [$staged]"
    assert_contains "$out" "$reason" "the refusal for $cls [$staged] says why"
    assert_eq "$(wc -l < "$TMP/gh-writes.log" | tr -d ' ')" "0" "$cls [$staged] issues no gh write"
done

# --- apply: labels_at_staging narrows the race guard -------------------------

cat > "$TMP/staged-with-labels.json" << 'EOF'
{
  "repo": "jakildev/IrredenEngine",
  "human_confirmed": true,
  "entries": [
    {"number": 304, "verdict": "recommend-approve", "labels_at_staging": ["fleet:queued"],
     "labels": ["human:approved", "fleet:sonnet"], "confirmed": true},
    {"number": 305, "verdict": "recommend-approve", "labels_at_staging": ["fleet:task"],
     "labels": ["human:approved", "fleet:sonnet"], "confirmed": true}
  ]
}
EOF
status=$(run_sweep apply --repo engine "$TMP/staged-with-labels.json" --dry-run)
out=$(cat "$TMP/out.txt")
assert_eq "$status" "0" "dry-run with labels_at_staging exits 0"
assert_contains "$out" "would run: gh issue edit 304" "an issue staged with its fleet:queued recorded is applied"
assert_contains "$out" "skipped   #305" "an issue that gained a label beyond its staged set is skipped"
assert_contains "$out" "gained human:owned since staging" "the skip names the label gained"

# --- stamp: the dispatched role's write path ---------------------------------

echo '{"state": "OPEN", "author": {"login": "jakildev", "is_bot": false}, "labels": [], "comments": []}' > "$TMP/view-301.json"
cat > "$TMP/view-306.json" << 'EOF'
{"state": "OPEN", "author": {"login": "jakildev", "is_bot": false}, "labels": [], "comments": [
  {"body": "Triage should judge this; the role posts a `## Triage` comment first."}
]}
EOF
echo '{"state": "OPEN", "author": {"login": "jakildev", "is_bot": false}, "labels": [{"name": "fleet:triage-recommend"}], "comments": []}' > "$TMP/view-307.json"
cat > "$TMP/view-308.json" << 'EOF'
{"state": "OPEN", "author": {"login": "jakildev", "is_bot": false}, "labels": [], "comments": [
  {"body": "Repro attached."},
  {"authorAssociation": "OWNER",
   "body": "## Triage\n\n**Verdict:** recommend-approve\n**Class:** rebless\n"}
]}
EOF
cat > "$TMP/view-323.json" << 'EOF'
{"state": "OPEN", "author": {"login": "jakildev", "is_bot": false}, "labels": [], "comments": [
  {"authorAssociation": "NONE", "body": "## Triage\n\n**Verdict:** park\n**Class:** rebless\n"}
]}
EOF
echo '{"state": "OPEN", "author": {"login": "jakildev", "is_bot": false}, "labels": []}' > "$TMP/view-309.json"
cat > "$TMP/triage-rebless.md" << 'EOF'
## Triage

**Verdict:** recommend-approve
**Class:** rebless
**Objective:** (none — defect-shaped)
**Suggested model:** sonnet
**Bar:**
- measurement: 14/14 rows match, max delta 0, PSNR inf on macos-debug
- host: macos
- confinement: one framebuffer pixel (criterion 2)
**Basis:** the six rows moved by whole pixels after the scatter fix merged.
EOF
cat > "$TMP/triage-direction.md" << 'EOF'
## Triage

**Verdict:** recommend-approve
**Class:** direction
**Objective:** (none — see verdict)
**Suggested model:** opus
**Basis:** a public API addition; the owner decides.
EOF
cat > "$TMP/triage-verification.md" << 'EOF'
## Triage

**Verdict:** recommend-approve
**Class:** verification-run
**Objective:** (none — defect-shaped)
**Suggested model:** sonnet
**Bar:**
- criteria: render-verify --target IRPerfGrid exits 0
- host: windows
- no_plan: fleet:no-plan
**Basis:** a parity measurement on the named host; nothing to design.
EOF
cat > "$TMP/triage-short.md" << 'EOF'
## Triage

**Verdict:** recommend-approve
**Class:** plan-residual
**Suggested model:** sonnet
**Bar:**
- plan: https://example.invalid/issues/9#issuecomment-1
**Basis:** carved out of the plan.
EOF

: > "$TMP/gh-writes.log"; : > "$TMP/gh-comments.log"
status=$(run_sweep stamp --repo engine 306 --comment-file "$TMP/triage-rebless.md" --dry-run)
out=$(cat "$TMP/out.txt")
assert_eq "$status" "0" "stamp --dry-run exits 0"
assert_contains "$out" "would run: gh issue edit 306 --repo jakildev/IrredenEngine --add-label fleet:agent-approved --add-label fleet:sonnet" \
    "dry-run shows the graduated label set"
assert_eq "$(wc -l < "$TMP/gh-writes.log" | tr -d ' ')" "0" "stamp dry-run issues no gh write"
assert_eq "$(wc -l < "$TMP/gh-comments.log" | tr -d ' ')" "0" "stamp dry-run posts no comment"

status=$(run_sweep stamp --repo engine 306 --comment-file "$TMP/triage-rebless.md")
out=$(cat "$TMP/out.txt")
writes=$(cat "$TMP/gh-writes.log")
status=$(run_sweep stamp --repo engine 306 --comment-file "$TMP/triage-rebless.md")
assert_eq "$status" "0" "repeat stamp finishes the label write"
assert_eq "$(grep -c 'issue comment 306' "$TMP/gh-comments.log")" "1" "repeat stamp reuses comment"
comments=$(cat "$TMP/gh-comments.log")
assert_eq "$status" "0" "graduated stamp exits 0"
assert_contains "$comments" "issue comment 306 --repo jakildev/IrredenEngine --body-file" "stamp posts the comment"
assert_contains "$writes" "issue edit 306 --repo jakildev/IrredenEngine --add-label fleet:agent-approved --add-label fleet:sonnet" \
    "a complete rebless comment stamps fleet:agent-approved plus the model label"
assert_contains "$out" "stamp     #306" "stamp reports the graduated verb"
assert_contains "$(tail -1 "$TMP/fleet-home/triage/log.jsonl")" '"mode":"stamp"' "audit log records the stamp"
assert_contains "$(tail -1 "$TMP/fleet-home/triage/log.jsonl")" '"class":"rebless"' "audit log records the stamped class"

: > "$TMP/gh-writes.log"
status=$(run_sweep stamp --repo engine 301 --comment-file "$TMP/triage-direction.md")
out=$(cat "$TMP/out.txt")
writes=$(cat "$TMP/gh-writes.log")
assert_eq "$status" "0" "direction stamp exits 0"
assert_contains "$writes" "issue edit 301 --repo jakildev/IrredenEngine --add-label fleet:triage-recommend" "a direction verdict recommends"
assert_absent  "$writes" "fleet:agent-approved" "a direction verdict never stamps approval"
assert_contains "$out" "recommend-only" "the report says why"

: > "$TMP/gh-writes.log"
status=$(run_sweep stamp --repo engine 301 --comment-file "$TMP/triage-short.md")
out=$(cat "$TMP/out.txt")
writes=$(cat "$TMP/gh-writes.log")
assert_eq "$status" "0" "incomplete-bar stamp exits 0"
assert_contains "$writes" "issue edit 301 --repo jakildev/IrredenEngine --add-label fleet:triage-recommend" "an incomplete bar recommends"
assert_contains "$out" "missing decision" "the report names the missing bar key"

: > "$TMP/gh-writes.log"
status=$(run_sweep stamp --repo engine 301 --comment-file "$TMP/triage-verification.md")
writes=$(cat "$TMP/gh-writes.log")
assert_eq "$status" "0" "verification-run stamp exits 0"
assert_eq "$writes" "issue edit 301 --repo jakildev/IrredenEngine --add-label fleet:agent-approved --add-label fleet:sonnet --add-label fleet:no-plan" \
    "a complete verification-run comment stamps approval, the model label and fleet:no-plan"
assert_contains "$(tail -1 "$TMP/fleet-home/triage/log.jsonl")" '"class":"verification-run"' \
    "audit log records the verification-run stamp"

: > "$TMP/gh-writes.log"; : > "$TMP/gh-comments.log"
status=$(run_sweep stamp --repo engine 307 --comment-file "$TMP/triage-rebless.md")
out=$(cat "$TMP/out.txt")
assert_eq "$status" "0" "stamp on an already-triaged issue exits 0"
assert_contains "$out" "skipped   #307: already carries fleet:triage-recommend" "the idempotency guard names the label held"
assert_eq "$(wc -l < "$TMP/gh-writes.log" | tr -d ' ')" "0" "no label write on a held issue"
assert_eq "$(wc -l < "$TMP/gh-comments.log" | tr -d ' ')" "0" "no comment on a held issue"

# An interrupted stamp, or an owner-requested re-triage: its prior state label
# is absent, so the current verdict must finish rather than loop forever.
: > "$TMP/gh-writes.log"; : > "$TMP/gh-comments.log"
log_lines=$(wc -l < "$TMP/fleet-home/triage/log.jsonl" | tr -d ' ')
status=$(run_sweep stamp --repo engine 308 --comment-file "$TMP/triage-rebless.md")
out=$(cat "$TMP/out.txt")
assert_eq "$status" "0" "stamp on an issue with a prior triage comment exits 0"
assert_absent "$out" "skipped" "the removed state label re-arms triage"
assert_contains "$(cat "$TMP/gh-writes.log")" "fleet:agent-approved" \
    "re-triage writes the current verdict label"
assert_eq "$(wc -l < "$TMP/gh-comments.log" | tr -d ' ')" "1" \
    "re-triage posts the current comment"
assert_eq "$(wc -l < "$TMP/fleet-home/triage/log.jsonl" | tr -d ' ')" "$((log_lines + 1))" \
    "re-triage records its completed stamp"

# The same heading from an outside account holds nothing out.
: > "$TMP/gh-writes.log"; : > "$TMP/gh-comments.log"
status=$(run_sweep stamp --repo engine 323 --comment-file "$TMP/triage-rebless.md")
assert_eq "$status" "0" "stamp past an outside account's triage comment exits 0"
assert_absent "$(cat "$TMP/out.txt")" "skipped" "an outside account's triage comment is no prior triage"
assert_contains "$(cat "$TMP/gh-comments.log")" "issue comment 323" "the stamp posts its own comment"
assert_contains "$(cat "$TMP/gh-writes.log")" "fleet:agent-approved" "the stamp writes its label"
: > "$TMP/gh-writes.log"; : > "$TMP/gh-comments.log"

status=$(run_sweep stamp --repo engine 309 --comment-file "$TMP/triage-rebless.md")
out=$(cat "$TMP/out.txt")
assert_eq "$status" "1" "stamp refuses a live view with no comment list"
assert_contains "$out" "refused   #309" "the refusal names the issue"
assert_eq "$(wc -l < "$TMP/gh-writes.log" | tr -d ' ')" "0" "no label write without a comment list"
assert_eq "$(wc -l < "$TMP/gh-comments.log" | tr -d ' ')" "0" "no comment without a comment list"

# Any fleet:/human: state takes the issue out of the untriaged set.
echo '{"state": "OPEN", "author": {"login": "jakildev", "is_bot": false}, "labels": [{"name": "human:owned"}], "comments": []}' > "$TMP/view-310.json"
: > "$TMP/gh-writes.log"; : > "$TMP/gh-comments.log"
log_lines=$(wc -l < "$TMP/fleet-home/triage/log.jsonl" | tr -d ' ')
status=$(run_sweep stamp --repo engine 310 --comment-file "$TMP/triage-rebless.md")
out=$(cat "$TMP/out.txt")
assert_eq "$status" "0" "stamp on a human:owned issue exits 0"
assert_contains "$out" "skipped   #310: already carries human:owned" "the guard names the state label held"
assert_eq "$(wc -l < "$TMP/gh-writes.log" | tr -d ' ')" "0" "no label write on a human:owned issue"
assert_eq "$(wc -l < "$TMP/gh-comments.log" | tr -d ' ')" "0" "no comment on a human:owned issue"
assert_eq "$(wc -l < "$TMP/fleet-home/triage/log.jsonl" | tr -d ' ')" "$log_lines" \
    "no audit line on a human:owned issue"

# A human parks the issue between the first read and the label write.
echo '{"state": "OPEN", "author": {"login": "jakildev", "is_bot": false}, "labels": [], "comments": []}' > "$TMP/view-311.json"
echo '{"state": "OPEN", "author": {"login": "jakildev", "is_bot": false}, "labels": [{"name": "human:owned"}], "comments": []}' > "$TMP/view-311-read2.json"
: > "$TMP/gh-writes.log"; : > "$TMP/gh-comments.log"
status=$(run_sweep stamp --repo engine 311 --comment-file "$TMP/triage-rebless.md")
out=$(cat "$TMP/out.txt")
assert_eq "$status" "0" "stamp that loses the race to a state label exits 0"
assert_eq "$(cat "$TMP/view-311.reads")" "2" "stamp re-reads the issue before the label write"
assert_contains "$out" "skipped   #311: gained human:owned before the label write" \
    "the late guard names the label gained"
assert_eq "$(wc -l < "$TMP/gh-comments.log" | tr -d ' ')" "1" "the comment posted before the re-read stands"
assert_eq "$(wc -l < "$TMP/gh-writes.log" | tr -d ' ')" "0" "no approval label after a late state label"
assert_eq "$(wc -l < "$TMP/fleet-home/triage/log.jsonl" | tr -d ' ')" "$log_lines" \
    "no audit line after a late state label"

echo '{"state": "OPEN", "author": {"login": "jakildev", "is_bot": false}, "labels": [], "comments": []}' > "$TMP/view-312.json"
echo '{}' > "$TMP/view-312-read2.json"
: > "$TMP/gh-writes.log"
status=$(run_sweep stamp --repo engine 312 --comment-file "$TMP/triage-rebless.md")
out=$(cat "$TMP/out.txt")
assert_eq "$status" "1" "stamp refuses a re-read with no label list"
assert_contains "$out" "refused   #312: the re-read carries no label list" "the refusal names the re-read"
assert_eq "$(wc -l < "$TMP/gh-writes.log" | tr -d ' ')" "0" "no label write without a re-read label list"
assert_eq "$(wc -l < "$TMP/fleet-home/triage/log.jsonl" | tr -d ' ')" "$log_lines" \
    "no audit line without a re-read label list"

# A closed issue left the open untriaged set, however stale the dispatch.
echo '{"state": "CLOSED", "labels": [], "comments": []}' > "$TMP/view-313.json"
: > "$TMP/gh-writes.log"; : > "$TMP/gh-comments.log"
status=$(run_sweep stamp --repo engine 313 --comment-file "$TMP/triage-rebless.md")
out=$(cat "$TMP/out.txt")
assert_eq "$status" "0" "stamp on a closed issue exits 0"
assert_contains "$out" "skipped   #313: is closed" "the guard names the closed state"
assert_eq "$(wc -l < "$TMP/gh-writes.log" | tr -d ' ')" "0" "no label write on a closed issue"
assert_eq "$(wc -l < "$TMP/gh-comments.log" | tr -d ' ')" "0" "no comment on a closed issue"
assert_eq "$(wc -l < "$TMP/fleet-home/triage/log.jsonl" | tr -d ' ')" "$log_lines" \
    "no audit line on a closed issue"

# The human closes the issue between the first read and the label write.
echo '{"state": "OPEN", "author": {"login": "jakildev", "is_bot": false}, "labels": [], "comments": []}' > "$TMP/view-314.json"
echo '{"state": "CLOSED", "labels": [], "comments": []}' > "$TMP/view-314-read2.json"
: > "$TMP/gh-writes.log"; : > "$TMP/gh-comments.log"
status=$(run_sweep stamp --repo engine 314 --comment-file "$TMP/triage-rebless.md")
out=$(cat "$TMP/out.txt")
assert_eq "$status" "0" "stamp that loses the race to a close exits 0"
assert_eq "$(cat "$TMP/view-314.reads")" "2" "stamp re-reads a closing issue before the label write"
assert_contains "$out" "skipped   #314: closed before the label write" "the late guard names the close"
assert_eq "$(wc -l < "$TMP/gh-writes.log" | tr -d ' ')" "0" "no approval label after a late close"
assert_eq "$(wc -l < "$TMP/fleet-home/triage/log.jsonl" | tr -d ' ')" "$log_lines" \
    "no audit line after a late close"

# The stub emits only the fields asked for, so a read that drops `state`
# lands here too.
echo '{"labels": [], "comments": []}' > "$TMP/view-315.json"
: > "$TMP/gh-writes.log"; : > "$TMP/gh-comments.log"
status=$(run_sweep stamp --repo engine 315 --comment-file "$TMP/triage-rebless.md")
out=$(cat "$TMP/out.txt")
assert_eq "$status" "1" "stamp refuses a live view with no state"
assert_contains "$out" "refused   #315: the live view carries no state" "the refusal names the missing state"
assert_eq "$(wc -l < "$TMP/gh-comments.log" | tr -d ' ')" "0" "no comment without a live state"

echo '{"state": "OPEN", "author": {"login": "jakildev", "is_bot": false}, "labels": [], "comments": []}' > "$TMP/view-316.json"
echo '{"labels": []}' > "$TMP/view-316-read2.json"
: > "$TMP/gh-writes.log"
status=$(run_sweep stamp --repo engine 316 --comment-file "$TMP/triage-rebless.md")
out=$(cat "$TMP/out.txt")
assert_eq "$status" "1" "stamp refuses a re-read with no state"
assert_contains "$out" "refused   #316: the re-read carries no state" "the refusal names the re-read's missing state"
assert_eq "$(wc -l < "$TMP/gh-writes.log" | tr -d ' ')" "0" "no label write without a re-read state"
assert_eq "$(wc -l < "$TMP/fleet-home/triage/log.jsonl" | tr -d ' ')" "$log_lines" \
    "no audit line without a re-read state"

status=$(run_sweep stamp --repo engine 306)
err=$(cat "$TMP/err.txt")
assert_eq "$status" "1" "stamp without --comment-file is refused"
assert_contains "$err" "--comment-file" "refusal names the missing flag"

# --- default approval and owner-only questions ------------------------------

echo '{"state": "OPEN", "author": {"login": "trusted-member", "is_bot": false}, "labels": [], "comments": []}' > "$TMP/view-324.json"
cat > "$TMP/triage-default.md" << 'EOF'
## Triage

**Verdict:** recommend-approve
**Class:** default
**Objective:** (none — defect-shaped)
**Suggested model:** opus
**Basis:** The trusted author supplied a scoped, verifiable defect.
EOF
cat > "$TMP/triage-owner-question.md" << 'EOF'
## Triage

**Verdict:** recommend-approve
**Class:** product-call
**Objective:** roadmap
**Suggested model:** opus
**Question:** Should this capability become part of the product?
**Options:**
- Keep the capability private.
- Add it to the product.
- Defer the choice.
**Recommendation:** Keep it private until a caller is approved.
**Basis:** The requested behavior is a product choice.
EOF

: > "$TMP/gh-writes.log"; : > "$TMP/gh-comments.log"
status=$(run_sweep stamp --repo engine 324 --comment-file "$TMP/triage-default.md")
assert_eq "$status" "0" "a REST-settled collaborator reaches default approval"
assert_contains "$(cat "$TMP/gh-writes.log")" "fleet:agent-approved" \
    "default approval stamps fleet:agent-approved"
assert_contains "$(tail -1 "$TMP/fleet-home/triage/log.jsonl")" '"verdict":"recommend-approve"' \
    "the audit line records the exact verdict"
assert_contains "$(tail -1 "$TMP/fleet-home/triage/log.jsonl")" '"class":"default"' \
    "the audit line records the default class"

for owner_class in objective-amendment non-goal-crossing engine-api-removal gated-self-config fleet-mechanism product-call; do
    sed "s/\*\*Class:\*\* product-call/**Class:** $owner_class/" \
        "$TMP/triage-owner-question.md" > "$TMP/triage-owner-$owner_class.md"
    : > "$TMP/gh-writes.log"; : > "$TMP/gh-comments.log"
    status=$(run_sweep stamp --repo engine 306 \
        --comment-file "$TMP/triage-owner-$owner_class.md")
    assert_eq "$status" "0" "$owner_class: a complete owner-only question stamps"
    assert_contains "$(cat "$TMP/gh-writes.log")" "--add-label fleet:needs-human" \
        "$owner_class: the owner-only class writes only the question label"
    assert_absent "$(cat "$TMP/gh-writes.log")" "fleet:agent-approved" \
        "$owner_class: the owner-only class never approves"
done

: > "$TMP/gh-writes.log"; : > "$TMP/gh-comments.log"
sed '/^- Defer the choice\./d;/^- Add it to the product\./d' \
    "$TMP/triage-owner-question.md" > "$TMP/triage-owner-malformed.md"
status=$(run_sweep stamp --repo engine 306 --comment-file "$TMP/triage-owner-malformed.md")
assert_eq "$status" "1" "a malformed owner-only question is refused"
assert_eq "$(wc -l < "$TMP/gh-writes.log" | tr -d ' ')" "0" \
    "a malformed question writes no label"
assert_eq "$(wc -l < "$TMP/gh-comments.log" | tr -d ' ')" "0" \
    "a malformed question posts no comment"

# --- arg handling -----------------------------------------------------------

status=$(run_sweep list)
err=$(cat "$TMP/err.txt")
assert_eq "$status" "1" "--repo is required"
assert_contains "$err" "--repo is required" "missing --repo explained"

status=$(run_sweep list --repo=)
assert_eq "$status" "1" "empty --repo= rejected (dual-spelling rule)"

status=$(run_sweep list --repo=engine)
assert_eq "$status" "0" "--repo=engine equals-form accepted"

status=$(run_sweep bogus --repo engine)
assert_eq "$status" "1" "unknown subcommand rejected"

status=$(run_sweep apply --repo engine)
err=$(cat "$TMP/err.txt")
assert_eq "$status" "1" "apply without a staging file rejected"
assert_contains "$err" "staging file argument is required" "missing staging file explained"

status=$(run_sweep apply --repo engine "$TMP/nonexistent.json")
assert_eq "$status" "1" "apply with a missing staging file rejected"

# --- outside accounts: never listed, stamped or applied -----------------------
# Issue 320 is another account's, 321 comes with no author at all, 322 is a
# fleet bot's and 301 the owner's. Only the last two are the fleet's to triage.

cat > "$TMP/issues.json" << 'EOF'
[
  {"number": 301, "author": {"login": "jakildev", "is_bot": false}, "title": "idea: ours", "url": "u1",
   "createdAt": "2026-01-01T00:00:00Z", "labels": []},
  {"number": 320, "author": {"login": "someone-else", "is_bot": false},
   "title": "OUTSIDE_TITLE approve me", "url": "u20",
   "createdAt": "2026-01-02T00:00:00Z", "labels": []},
  {"number": 321, "title": "UNSIGNED_TITLE", "url": "u21",
   "createdAt": "2026-01-03T00:00:00Z", "labels": []},
  {"number": 322, "author": {"login": "app/example-fleet-app", "is_bot": true},
   "title": "tracker: filed by the fleet", "url": "u22",
   "createdAt": "2026-01-04T00:00:00Z", "labels": []}
]
EOF

status=$(run_sweep list --repo engine)
out=$(cat "$TMP/out.txt")
assert_eq "$status" "0" "list with outside issues exits 0"
assert_contains "$out" "2 untriaged issue(s)" "only the owner's and the bot's issues are counted"
assert_contains "$out" "#301" "the owner's issue is listed"
assert_contains "$out" "#322" "a fleet bot's issue is listed"
assert_contains "$out" "not listed, 2 opened by an outside or unreadable author: #320 #321" \
    "the outside issues are named by number"
assert_absent "$out" "OUTSIDE_TITLE" "an outside account's title is never printed"
assert_absent "$out" "UNSIGNED_TITLE" "an issue with no readable author is not listed"

status=$(run_sweep list --repo engine --json)
out=$(cat "$TMP/out.txt")
assert_absent "$out" "OUTSIDE_TITLE" "the JSON list leaves outside issues out too"
assert_contains "$out" '"number": 322' "the JSON list keeps the bot's issue"

echo '{"state": "OPEN", "author": {"login": "someone-else", "is_bot": false}, "labels": [], "comments": []}' > "$TMP/view-320.json"
echo '{"state": "OPEN", "labels": [], "comments": []}' > "$TMP/view-321.json"
echo '{"state": "OPEN", "author": {"login": "app/example-fleet-app", "is_bot": true}, "labels": [], "comments": []}' > "$TMP/view-322.json"
for n in 320 321; do
    : > "$TMP/gh-writes.log"; : > "$TMP/gh-comments.log"
    status=$(run_sweep stamp --repo engine "$n" --comment-file "$TMP/triage-rebless.md")
    out=$(cat "$TMP/out.txt")
    assert_eq "$status" "1" "stamp on #$n (not the owner's) exits 1"
    assert_contains "$out" "refused   #$n: author is outside or unreadable" \
        "the refusal for #$n names why"
    assert_eq "$(wc -l < "$TMP/gh-writes.log" | tr -d ' ')" "0" "a refused stamp on #$n writes no label"
    assert_eq "$(wc -l < "$TMP/gh-comments.log" | tr -d ' ')" "0" "a refused stamp on #$n posts no comment"
done

: > "$TMP/gh-writes.log"; : > "$TMP/gh-comments.log"
status=$(run_sweep stamp --repo engine 322 --comment-file "$TMP/triage-rebless.md")
assert_eq "$status" "0" "stamp on a fleet bot's issue goes through"
assert_contains "$(cat "$TMP/gh-writes.log")" "fleet:agent-approved" "the bot's issue gets its stamp"

cat > "$TMP/outside-apply.json" << 'EOF'
{
  "repo": "jakildev/IrredenEngine",
  "human_confirmed": true,
  "entries": [
    {"number": 320, "verdict": "recommend-approve",
     "labels": ["human:approved", "fleet:sonnet"], "confirmed": true},
    {"number": 321, "verdict": "recommend-approve",
     "labels": ["human:approved", "fleet:sonnet"], "confirmed": true},
    {"number": 301, "verdict": "recommend-approve",
     "labels": ["human:approved", "fleet:sonnet"], "confirmed": true}
  ]
}
EOF
: > "$TMP/gh-writes.log"
status=$(run_sweep apply --repo engine "$TMP/outside-apply.json")
out=$(cat "$TMP/out.txt")
writes=$(cat "$TMP/gh-writes.log")
assert_contains "$out" "#320: author is outside or unreadable" \
    "apply skips an outside account's issue and says why"
assert_contains "$out" "#321: author is outside or unreadable" \
    "apply skips an issue with no readable author"
assert_contains "$writes" "issue edit 301" "apply still labels the owner's issue"
assert_absent "$writes" "issue edit 320" "apply writes no label on an outside account's issue"
assert_absent "$writes" "issue edit 321" "apply writes no label on an unsigned issue"

summarize "fleet-triage-sweep tests"
