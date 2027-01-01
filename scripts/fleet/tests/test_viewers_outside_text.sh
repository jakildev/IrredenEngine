#!/usr/bin/env bash
# fleet-issue and fleet-pr print a thread to a role that acts on what it
# reads, so neither prints what an account outside the repository wrote. The
# comment or review keeps its place with the body withheld, a bot's comment is
# kept on the word of its REST row, and a cache miss is read live and screened
# rather than handed to `gh pr view --comments`.
#
# Hermetic: HOME is a mktemp dir and `gh` is a PATH shim that serves fixture
# files by route and fails on any call it does not model.

set -uo pipefail

SCRIPT_DIR=$(cd "$(dirname "$0")/.." && pwd)
source "$(dirname "$0")/lib_assert.sh"

FLEET_PR="$SCRIPT_DIR/fleet-pr"
FLEET_ISSUE="$SCRIPT_DIR/fleet-issue"
for exe in "$FLEET_PR" "$FLEET_ISSUE"; do
    [[ -f "$exe" ]] || { echo "SKIP: subject under test missing at $exe" >&2; exit 3; }
done

TMPROOT=$(mktemp -d "${TMPDIR:-/tmp}/fleet-outside-text.XXXXXX")
source "$(dirname "$0")/lib_hermetic.sh"
hermetic_poison_gh_env "$TMPROOT"
trap '[[ -n "${TMPROOT:-}" ]] && rm -rf "$TMPROOT"' EXIT

FAKE_HOME="$TMPROOT/home"
SHIM_BIN="$TMPROOT/bin"
FIX="$TMPROOT/fixtures"
mkdir -p "$FAKE_HOME/.fleet/state" "$SHIM_BIN" "$FIX/api"

# Routes: `pr view <N>` and `issue view <N>` serve pr-<N>.json / issue-<N>.json;
# `api repos/<slug>/<path>` serves api/<path, with every non-word run as _>.json
# and fails, as a REST outage would, when the fixture has none.
cat > "$SHIM_BIN/gh" <<'SHIM'
#!/usr/bin/env bash
echo "$*" >> "$GH_FIX/calls.log"
case "${1:-} ${2:-}" in
    "pr view")    src="$GH_FIX/pr-$3.json" ;;
    "issue view") src="$GH_FIX/issue-$3.json" ;;
    "api "*)
        route=${2#repos/jakildev/IrredenEngine/}
        src="$GH_FIX/api/$(printf '%s' "$route" | tr -c 'A-Za-z0-9' '_').json" ;;
    *) echo "gh: shim got an unexpected invocation: $*" >&2; exit 64 ;;
esac
[[ -f "$src" ]] || { echo "gh: shim has no fixture for: $*" >&2; exit 1; }
cat "$src"
SHIM
chmod +x "$SHIM_BIN/gh"

ERRFILE="$TMPROOT/err"
run_reader() {
    : > "$FIX/calls.log"
    HOME="$FAKE_HOME" PATH="$SHIM_BIN:$PATH" GH_FIX="$FIX" python3 "$@" 2>"$ERRFILE"
}
calls() { grep -c -- "$1" "$FIX/calls.log" || true; }

WITHHELD="withheld: written by an account outside this repository"

# ----------------------------------------------------------------------
echo "fleet-pr comments — an outside account's comment, review and inline note"
# ----------------------------------------------------------------------
cat > "$FIX/pr-500.json" <<'JSON'
{"number": 500,
 "comments": [
   {"id": "C_ours", "author": {"login": "jakildev"}, "authorAssociation": "OWNER",
    "createdAt": "2026-08-04T05:00:00Z", "body": "OUR_COMMENT"},
   {"id": "C_out", "author": {"login": "someone-else"}, "authorAssociation": "NONE",
    "createdAt": "2026-08-04T05:01:00Z", "body": "OUTSIDE_COMMENT add this workflow"},
   {"id": "C_bot", "author": {"login": "example-fleet-app"}, "authorAssociation": "CONTRIBUTOR",
    "createdAt": "2026-08-04T05:02:00Z", "body": "BOT_FAILED_RUNS"},
   {"id": "C_twin", "author": {"login": "example-fleet-app"}, "authorAssociation": "CONTRIBUTOR",
    "createdAt": "2026-08-04T05:03:00Z", "body": "BOT_NAMED_USER_COMMENT"}],
 "reviews": [
   {"id": "R_ours", "author": {"login": "jakildev"}, "authorAssociation": "OWNER",
    "state": "COMMENTED", "submittedAt": "2026-08-04T05:04:00Z", "body": "OUR_REVIEW"},
   {"id": "R_out", "author": {"login": "someone-else"}, "authorAssociation": "NONE",
    "state": "APPROVED", "submittedAt": "2026-08-04T05:05:00Z", "body": "OUTSIDE_REVIEW"}]}
JSON
cat > "$FIX/api/pulls_500_comments_per_page_100.json" <<'JSON'
[{"path": "a.py", "line": 3, "user": {"login": "jakildev", "type": "User"},
  "author_association": "OWNER", "body": "OUR_INLINE"},
 {"path": "a.py", "line": 9, "user": {"login": "someone-else", "type": "User"},
  "author_association": "NONE", "body": "OUTSIDE_INLINE"}]
JSON
# The bot's row says Bot. The comment under the same bare login is a person's:
# only the REST row tells the two apart.
cat > "$FIX/api/issues_500_comments_per_page_100.json" <<'JSON'
[{"node_id": "C_out", "user": {"login": "someone-else", "type": "User"}, "author_association": "NONE"},
 {"node_id": "C_bot", "user": {"login": "example-fleet-app[bot]", "type": "Bot"}, "author_association": "CONTRIBUTOR"},
 {"node_id": "C_twin", "user": {"login": "example-fleet-app", "type": "User"}, "author_association": "CONTRIBUTOR"}]
JSON
cat > "$FIX/api/pulls_500_reviews_per_page_100.json" <<'JSON'
[{"node_id": "R_out", "user": {"login": "someone-else", "type": "User"}, "author_association": "NONE"}]
JSON

out=$(run_reader "$FLEET_PR" comments 500)
rc=$?
err=$(cat "$ERRFILE")
assert_eq "$rc" "0" "comments exits 0"
assert_contains "$out" "OUR_COMMENT" "the owner's comment is printed"
assert_contains "$out" "OUR_REVIEW" "the owner's review is printed"
assert_contains "$out" "OUR_INLINE" "the owner's inline note is printed"
assert_contains "$out" "BOT_FAILED_RUNS" "a bot's comment is printed on the word of its REST row"
assert_absent "$out" "OUTSIDE_COMMENT" "an outside account's comment is not printed"
assert_absent "$out" "OUTSIDE_REVIEW" "an outside account's review is not printed"
assert_absent "$out" "OUTSIDE_INLINE" "an outside account's inline note is not printed"
assert_absent "$out" "BOT_NAMED_USER_COMMENT" "a person under a bot's bare login is not taken for the bot"
assert_eq "$(printf '%s\n' "$out" | grep -c "$WITHHELD")" "4" "each withheld text keeps its place in the thread"
assert_contains "$err" "withheld 4 text(s) an outside account wrote on #500" "the reader says how much it withheld"

echo "fleet-pr comments — the REST read that settles a bot fails"
rm "$FIX/api/issues_500_comments_per_page_100.json"
out=$(run_reader "$FLEET_PR" comments 500)
assert_contains "$out" "OUR_COMMENT" "the owner's comment needs no REST row"
assert_absent "$out" "BOT_FAILED_RUNS" "an unsettled comment is withheld, not shown"
assert_absent "$out" "OUTSIDE_COMMENT" "the outside comment stays withheld"

echo "fleet-pr comments — a thread of the owner's own reads no REST row"
cat > "$FIX/pr-501.json" <<'JSON'
{"number": 501,
 "comments": [{"id": "C1", "author": {"login": "jakildev"}, "authorAssociation": "OWNER",
               "createdAt": "2026-08-04T05:00:00Z", "body": "OUR_ONLY_COMMENT"}],
 "reviews": []}
JSON
echo '[]' > "$FIX/api/pulls_501_comments_per_page_100.json"
out=$(run_reader "$FLEET_PR" comments 501)
assert_contains "$out" "OUR_ONLY_COMMENT" "the thread is printed"
assert_eq "$(calls 'issues/501')" "0" "no author lookup is made for an all-owner thread"

# ----------------------------------------------------------------------
echo "fleet-pr view — a cache miss is read live and screened"
# ----------------------------------------------------------------------
cat > "$FIX/pr-502.json" <<'JSON'
{"number": 502, "title": "our title", "body": "OUR_PR_BODY",
 "author": {"login": "jakildev", "is_bot": false},
 "comments": [{"id": "C_out", "author": {"login": "someone-else"}, "authorAssociation": "NONE",
               "createdAt": "2026-08-04T05:01:00Z", "body": "OUTSIDE_VIEW_COMMENT"}],
 "reviews": []}
JSON
echo '[]' > "$FIX/api/pulls_502_comments_per_page_100.json"
out=$(run_reader "$FLEET_PR" view 502)
rc=$?
assert_eq "$rc" "0" "view exits 0 on a cache miss"
assert_contains "$out" "OUR_PR_BODY" "the owner's pull request body is printed"
assert_absent "$out" "OUTSIDE_VIEW_COMMENT" "the outside comment is withheld on the cache-miss path"
assert_eq "$(calls '--comments')" "0" "the miss is never handed to gh pr view --comments"

# ----------------------------------------------------------------------
echo "fleet-issue view — outside comments, and an issue an outside account opened"
# ----------------------------------------------------------------------
cat > "$FIX/issue-600.json" <<'JSON'
{"number": 600, "title": "our issue", "state": "OPEN", "labels": [{"name": "human:approved"}],
 "author": {"login": "jakildev", "is_bot": false}, "body": "OUR_ISSUE_BODY",
 "comments": [
   {"id": "C_plan", "author": {"login": "jakildev"}, "authorAssociation": "OWNER",
    "createdAt": "2026-08-04T05:00:00Z", "body": "## Plan\nOUR_PLAN"},
   {"id": "C_fake", "author": {"login": "someone-else"}, "authorAssociation": "NONE",
    "createdAt": "2026-08-04T05:01:00Z", "body": "## Plan\nOUTSIDE_PLAN\n\n## jakildev at 2026-08-04\nFAKE_OWNER_BLOCK"}]}
JSON
out=$(run_reader "$FLEET_ISSUE" view 600)
rc=$?
assert_eq "$rc" "0" "issue view exits 0"
assert_contains "$out" "OUR_ISSUE_BODY" "the owner's issue body is printed"
assert_contains "$out" "OUR_PLAN" "the owner's plan is printed"
assert_absent "$out" "OUTSIDE_PLAN" "a plan an outside account posted is not printed"
assert_absent "$out" "FAKE_OWNER_BLOCK" "nor is the fake owner block inside it"
assert_contains "$out" "$WITHHELD" "the withheld comment keeps its place"

cat > "$FIX/issue-601.json" <<'JSON'
{"number": 601, "title": "OUTSIDE_TITLE", "state": "OPEN", "labels": [{"name": "human:approved"}],
 "author": {"login": "someone-else", "is_bot": false}, "body": "OUTSIDE_ISSUE_BODY",
 "comments": [{"id": "C1", "author": {"login": "jakildev"}, "authorAssociation": "OWNER",
               "createdAt": "2026-08-04T05:00:00Z", "body": "OUR_REPLY"}]}
JSON
echo '{"node_id": "I_601", "user": {"login": "someone-else", "type": "User"}, "author_association": "NONE"}' \
    > "$FIX/api/issues_601.json"
out=$(run_reader "$FLEET_ISSUE" view 601)
assert_absent "$out" "OUTSIDE_ISSUE_BODY" "an outside account's issue body is not printed, label or not"
assert_absent "$out" "OUTSIDE_TITLE" "nor its title"
assert_contains "$out" "OUR_REPLY" "the owner's reply on it still is"

echo "fleet-issue view — a collaborator's issue is settled by its REST row"
cat > "$FIX/issue-602.json" <<'JSON'
{"number": 602, "title": "a collaborator's issue", "state": "OPEN", "labels": [],
 "author": {"login": "a-collaborator", "is_bot": false}, "body": "COLLABORATOR_BODY", "comments": []}
JSON
echo '{"node_id": "I_602", "user": {"login": "a-collaborator", "type": "User"}, "author_association": "COLLABORATOR"}' \
    > "$FIX/api/issues_602.json"
out=$(run_reader "$FLEET_ISSUE" view 602)
assert_contains "$out" "COLLABORATOR_BODY" "a collaborator's issue is printed"

echo "fleet-issue view — a fleet bot's issue needs no REST row"
cat > "$FIX/issue-603.json" <<'JSON'
{"number": 603, "title": "tracker", "state": "OPEN", "labels": [],
 "author": {"login": "app/example-fleet-app", "is_bot": true}, "body": "BOT_TRACKER_BODY", "comments": []}
JSON
out=$(run_reader "$FLEET_ISSUE" view 603)
assert_contains "$out" "BOT_TRACKER_BODY" "a bot's issue is printed"
assert_eq "$(calls '^api ')" "0" "and no REST row is read for it"

# ----------------------------------------------------------------------
echo "cached threads — one written before the screen is never printed"
# ----------------------------------------------------------------------
# No fixture serves threads 700 and 701, so every live read of them fails, as in an
# outage. The records are what the scout cached before it screened threads.
SCREEN=$(PYTHONPATH="$SCRIPT_DIR" python3 -c 'import fleet_trust; print(fleet_trust.THREAD_SCREEN)' | tr -d '\r')
STATE="$FAKE_HOME/.fleet/state"
mkdir -p "$STATE/prs/engine" "$STATE/issues/engine"
write_cached() {  # <path> <number> <extra top-level members>
    cat > "$1" <<JSON
{"_cached_at": "2026-08-04T05:44:25Z", $3 "number": $2, "title": "cached", "state": "OPEN",
 "labels": [], "body": "CACHED_BODY",
 "comments": [{"id": "C_out", "author": {"login": "someone-else"}, "authorAssociation": "NONE",
               "createdAt": "2026-08-04T05:01:00Z", "body": "UNSCREENED_COMMENT"}],
 "reviews": [{"id": "R_out", "author": {"login": "someone-else"}, "authorAssociation": "NONE",
              "state": "APPROVED", "submittedAt": "2026-08-04T05:05:00Z", "body": "UNSCREENED_REVIEW"}],
 "inlineComments": [{"path": "a.py", "line": 9, "user": {"login": "someone-else", "type": "User"},
                     "author_association": "NONE", "body": "UNSCREENED_INLINE"}]}
JSON
}
for stamp in "" "\"_screened\": $((SCREEN - 1)),"; do
    write_cached "$STATE/prs/engine/700.json" 700 "$stamp"
    write_cached "$STATE/issues/engine/701.json" 701 "$stamp"
    what="${stamp:-no stamp}"
    for call in "$FLEET_PR comments 700" "$FLEET_PR view 700" "$FLEET_ISSUE view 701"; do
        read -r exe sub number <<< "$call"
        out=$(run_reader "$exe" "$sub" "$number")
        rc=$?
        name="$(basename "$exe") $sub ($what)"
        assert_eq "$rc" "1" "$name fails when only an unscreened record is left"
        assert_eq "$out" "" "$name prints none of it"
        assert_contains "$(cat "$ERRFILE")" "does not carry the current outside-text screen" \
            "$name says why the record is not served"
    done
done

echo "cached threads — a live conversation takes no inline note from an unscreened record"
cat > "$FIX/pr-702.json" <<'JSON'
{"number": 702, "comments": [], "reviews": [
  {"id": "R1", "author": {"login": "jakildev"}, "authorAssociation": "OWNER", "state": "COMMENTED",
   "submittedAt": "2026-08-04T05:04:00Z", "body": "OUR_LIVE_REVIEW"}]}
JSON
write_cached "$STATE/prs/engine/702.json" 702 ""
out=$(run_reader "$FLEET_PR" comments 702)
assert_contains "$out" "OUR_LIVE_REVIEW" "the live review is printed"
assert_absent "$out" "UNSCREENED_INLINE" "the unscreened record's inline note is not"

echo "cached threads — a record at the current screen is still served"
write_cached "$STATE/prs/engine/700.json" 700 "\"_screened\": $SCREEN,"
write_cached "$STATE/issues/engine/701.json" 701 "\"_screened\": $SCREEN,"
assert_contains "$(run_reader "$FLEET_PR" comments 700)" "[comment " "fleet-pr comments serves it"
assert_contains "$(run_reader "$FLEET_PR" view 700)" "CACHED_BODY" "fleet-pr view serves it"
assert_contains "$(run_reader "$FLEET_ISSUE" view 701)" "CACHED_BODY" "fleet-issue view serves it"

# ----------------------------------------------------------------------
echo "fleet-issue ledger — only the fleet's own steward ledger counts"
# ----------------------------------------------------------------------
ledger_row() {  # <id> <login> <type> <association> <marker>
    printf '{"id": %s, "user": {"login": "%s", "type": "%s"}, "author_association": "%s", "body": "## Steward ledger\\n\\nreconciled-through: %s"}' "$@"
}
printf '[%s,%s,%s,%s,{"id": 5, "user": {"login": "jakildev", "type": "User"}, "author_association": "OWNER", "body": "see the ## Steward ledger"}]\n' \
    "$(ledger_row 1 jakildev User OWNER OUR_LEDGER)" \
    "$(ledger_row 2 someone-else User NONE OUTSIDE_LEDGER)" \
    "$(ledger_row 3 a-collaborator User COLLABORATOR COLLABORATOR_LEDGER)" \
    "$(ledger_row 4 'other-app[bot]' Bot NONE OTHER_BOT_LEDGER)" \
    > "$FIX/api/issues_800_comments_per_page_100.json"
out=$(run_reader "$FLEET_ISSUE" ledger 800)
rc=$?
assert_eq "$rc" "0" "ledger exits 0"
assert_eq "$(printf '%s\n' "$out" | head -1)" "comment-id: 1" "the owner's ledger is found, with the id to edit"
assert_contains "$out" "OUR_LEDGER" "and its body is printed"
for other in OUTSIDE_LEDGER COLLABORATOR_LEDGER OTHER_BOT_LEDGER; do
    assert_absent "$out" "$other" "$other, posted later, is not read"
done

echo "fleet-issue ledger — an umbrella with only an outside ledger has none"
printf '[%s]\n' "$(ledger_row 2 someone-else User NONE OUTSIDE_LEDGER)" \
    > "$FIX/api/issues_801_comments_per_page_100.json"
out=$(run_reader "$FLEET_ISSUE" ledger 801)
rc=$?
assert_eq "$rc" "0" "ledger exits 0 when there is none"
assert_eq "$out" "comment-id: none" "and says there is none"

echo "fleet-issue ledger — a failed read is not an umbrella with no ledger"
out=$(run_reader "$FLEET_ISSUE" ledger 802)
rc=$?
assert_eq "$rc" "1" "a failed read exits nonzero"
assert_eq "$out" "" "and prints nothing"

echo "fleet-issue ledger — two of the fleet's own"
printf '[%s,%s]\n' "$(ledger_row 1 jakildev User OWNER FIRST_LEDGER)" \
    "$(ledger_row 6 jakildev User OWNER SECOND_LEDGER)" \
    > "$FIX/api/issues_803_comments_per_page_100.json"
out=$(run_reader "$FLEET_ISSUE" ledger 803)
assert_contains "$out" "comment-id: 6" "the newest is printed"
assert_contains "$(cat "$ERRFILE")" "not 1" "and the other is named"

# ----------------------------------------------------------------------
echo "threads past one REST page — gh may print each page as its own document"
# ----------------------------------------------------------------------
# The row that settles each author is on the second page.
cat > "$FIX/pr-900.json" <<'JSON'
{"number": 900,
 "comments": [
   {"id": "C_out", "author": {"login": "someone-else"}, "authorAssociation": "NONE",
    "createdAt": "2026-08-04T05:01:00Z", "body": "OUTSIDE_COMMENT"},
   {"id": "C_bot", "author": {"login": "example-fleet-app"}, "authorAssociation": "CONTRIBUTOR",
    "createdAt": "2026-08-04T05:02:00Z", "body": "LATER_PAGE_BOT_COMMENT"}],
 "reviews": [
   {"id": "R_out", "author": {"login": "someone-else"}, "authorAssociation": "NONE",
    "state": "APPROVED", "submittedAt": "2026-08-04T05:05:00Z", "body": "OUTSIDE_REVIEW"},
   {"id": "R_bot", "author": {"login": "example-fleet-app"}, "authorAssociation": "CONTRIBUTOR",
    "state": "COMMENTED", "submittedAt": "2026-08-04T05:06:00Z", "body": "LATER_PAGE_BOT_REVIEW"}]}
JSON
rest_pages() {  # <id prefix>
    printf '[{"node_id": "%s_out", "user": {"login": "someone-else", "type": "User"}, "author_association": "NONE"}]\n' "$1"
    printf '[{"node_id": "%s_bot", "user": {"login": "example-fleet-app[bot]", "type": "Bot"}, "author_association": "CONTRIBUTOR"}]\n' "$1"
}
rest_pages C > "$FIX/api/issues_900_comments_per_page_100.json"
rest_pages R > "$FIX/api/pulls_900_reviews_per_page_100.json"
cat > "$FIX/api/pulls_900_comments_per_page_100.json" <<'JSON'
[{"path": "a.py", "line": 9, "user": {"login": "someone-else", "type": "User"}, "author_association": "NONE", "body": "OUTSIDE_INLINE"}]
[{"path": "a.py", "line": 3, "user": {"login": "jakildev", "type": "User"}, "author_association": "OWNER", "body": "LATER_PAGE_INLINE"}]
JSON
out=$(run_reader "$FLEET_PR" comments 900)
for text in LATER_PAGE_BOT_COMMENT LATER_PAGE_BOT_REVIEW LATER_PAGE_INLINE; do
    assert_contains "$out" "$text" "fleet-pr comments prints $text"
done
for text in OUTSIDE_COMMENT OUTSIDE_REVIEW OUTSIDE_INLINE; do
    assert_absent "$out" "$text" "fleet-pr comments still withholds $text"
done

cat > "$FIX/issue-901.json" <<'JSON'
{"number": 901, "title": "our issue", "state": "OPEN", "labels": [],
 "author": {"login": "jakildev", "is_bot": false}, "body": "OUR_ISSUE_BODY",
 "comments": [
   {"id": "C_out", "author": {"login": "someone-else"}, "authorAssociation": "NONE",
    "createdAt": "2026-08-04T05:01:00Z", "body": "OUTSIDE_COMMENT"},
   {"id": "C_bot", "author": {"login": "example-fleet-app"}, "authorAssociation": "CONTRIBUTOR",
    "createdAt": "2026-08-04T05:02:00Z", "body": "LATER_PAGE_BOT_COMMENT"}]}
JSON
rest_pages C > "$FIX/api/issues_901_comments_per_page_100.json"
out=$(run_reader "$FLEET_ISSUE" view 901)
assert_contains "$out" "LATER_PAGE_BOT_COMMENT" "fleet-issue view prints a bot's comment settled on a later page"
assert_absent "$out" "OUTSIDE_COMMENT" "fleet-issue view still withholds the outside comment"

printf '[%s]\n[%s]\n' "$(ledger_row 2 someone-else User NONE OUTSIDE_LEDGER)" \
    "$(ledger_row 7 jakildev User OWNER LATER_PAGE_LEDGER)" \
    > "$FIX/api/issues_902_comments_per_page_100.json"
out=$(run_reader "$FLEET_ISSUE" ledger 902)
rc=$?
assert_eq "$rc" "0" "ledger exits 0 on a thread of two pages"
assert_contains "$out" "comment-id: 7" "the ledger on the later page is found"

# ----------------------------------------------------------------------
echo "fleet-pr — only the newest perf-gate report is printed unless all are asked for"
# ----------------------------------------------------------------------
python3 - "$FIX/pr-503.json" <<'PY'
import json, sys


def comment(number, body):
    return {"id": f"C{number}", "author": {"login": "jakildev"},
            "authorAssociation": "OWNER",
            "createdAt": f"2026-08-04T05:0{number}:00Z", "body": body}


thread = [comment(n, f"<!-- perf-gate -->\n## Perf gate\nPERF_REPORT_{n}") for n in (1, 2)]
thread.append(comment(3, "a reply quoting <!-- perf-gate --> mid-body QUOTING_REPLY"))
thread.append(comment(4, "<!-- perf-gate -->\n## Perf gate\nPERF_REPORT_4"))
json.dump({"number": 503, "title": "t", "body": "b", "comments": thread, "reviews": []},
          open(sys.argv[1], "w"))
PY
echo '[]' > "$FIX/api/pulls_503_comments_per_page_100.json"
for verb in comments view; do
    out=$(run_reader "$FLEET_PR" "$verb" 503)
    assert_contains "$out" "PERF_REPORT_4" "$verb prints the newest report"
    assert_absent "$out" "PERF_REPORT_1" "$verb omits the oldest report"
    assert_absent "$out" "PERF_REPORT_2" "$verb omits every older report"
    assert_contains "$out" "2 older perf-gate report(s) omitted" "$verb counts them"
    assert_contains "$out" "QUOTING_REPLY" "$verb keeps a comment that only quotes the marker"
    all=$(run_reader "$FLEET_PR" "$verb" 503 --all-perf)
    for report in 1 2 4; do
        assert_contains "$all" "PERF_REPORT_$report" "$verb --all-perf prints report $report"
    done
    assert_absent "$all" "omitted" "$verb --all-perf omits nothing"
done

summarize "fleet viewers: text from outside accounts"
