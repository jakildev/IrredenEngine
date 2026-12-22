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

summarize "fleet viewers: text from outside accounts"
