# Shared local origin and fail-closed GitHub fixtures for overlap checks.
TMP=$(mktemp -d "${TMPDIR:-/tmp}/test-pr-overlap.XXXXXX")
TMP=$(cd "$TMP" && pwd)
trap 'rm -rf "$TMP"' EXIT

ORIGIN="$TMP/origin.git"
WORK="$TMP/work"
SLUG="example/sandbox"
GH_STUB_DIR="$TMP/gh-fixtures"
mkdir -p "$GH_STUB_DIR" "$TMP/bin"

# --- gh stub (fails closed) -------------------------------------------------

cat > "$TMP/bin/gh" << 'EOF'
#!/usr/bin/env python3
import json
import os
import sys

FIX = os.environ["GH_STUB_DIR"]
SLUG = os.environ["GH_STUB_SLUG"]
DEFAULT_LIMIT = 30

# Transcribed from `gh pr list --help` / `gh api --help`: flag -> takes a value.
PR_LIST_FLAGS = {
    "--app": True, "-a": True, "--assignee": True, "-A": True, "--author": True,
    "-B": True, "--base": True, "-d": False, "--draft": False, "-H": True, "--head": True,
    "-q": True, "--jq": True, "--json": True, "-l": True, "--label": True,
    "-L": True, "--limit": True, "-S": True, "--search": True, "-s": True, "--state": True,
    "-t": True, "--template": True, "-w": False, "--web": False, "-R": True, "--repo": True,
}
API_FLAGS = {
    "--cache": True, "-F": True, "--field": True, "-H": True, "--header": True,
    "--hostname": True, "-i": False, "--include": False, "--input": True, "-q": True,
    "--jq": True, "-X": True, "--method": True, "--paginate": False, "-p": True,
    "--preview": True, "-f": True, "--raw-field": True, "--silent": False,
    "--slurp": False, "-t": True, "--template": True, "--verbose": False,
}
# Transcribed from `gh issue view --help`.
ISSUE_VIEW_FLAGS = {
    "-c": False, "--comments": False, "-q": True, "--jq": True, "--json": True,
    "-t": True, "--template": True, "-w": False, "--web": False, "-R": True, "--repo": True,
}
ISSUE_VIEW_JSON_FIELDS = set(
    "assignees author body closed closedAt closedByPullRequestsReferences comments "
    "createdAt id isPinned labels milestone number projectCards projectItems "
    "reactionGroups state stateReason title updatedAt url".split()
)
PR_LIST_JSON_FIELDS = set(
    "additions assignees author autoMergeRequest baseRefName baseRefOid body changedFiles "
    "closed closedAt closingIssuesReferences comments commits createdAt deletions files "
    "fullDatabaseId headRefName headRefOid headRepository headRepositoryOwner id "
    "isCrossRepository isDraft labels latestReviews maintainerCanModify mergeCommit "
    "mergeStateStatus mergeable mergedAt mergedBy milestone number potentialMergeCommit "
    "projectCards projectItems reactionGroups reviewDecision reviewRequests reviews state "
    "statusCheckRollup title updatedAt url".split()
)


def parse(argv, spec, command):
    opts = {}
    positional = []
    i = 0
    while i < len(argv):
        arg = argv[i]
        if arg.startswith("-"):
            name, eq, value = arg.partition("=")
            if name not in spec:
                print(f"unknown flag: {name}\n\nUsage:  gh {command} [flags]", file=sys.stderr)
                sys.exit(1)
            if spec[name]:
                if not eq:
                    i += 1
                    if i >= len(argv):
                        print(f"flag needs an argument: {name}", file=sys.stderr)
                        sys.exit(1)
                    value = argv[i]
                opts.setdefault(name, []).append(value)
            else:
                opts[name] = [True]
        else:
            positional.append(arg)
        i += 1
    return opts, positional


def bump_counter(name="calls"):
    path = os.path.join(FIX, name)
    count = int(open(path).read()) if os.path.exists(path) else 0
    count += 1
    with open(path, "w") as handle:
        handle.write(str(count))
    return count


def fixture_rows(call):
    numbered = os.path.join(FIX, f"prs.{call}.json")
    path = numbered if os.path.exists(numbered) else os.path.join(FIX, "prs.json")
    with open(path) as handle:
        return json.load(handle)


def pr_list(argv):
    opts, positional = parse(argv, PR_LIST_FLAGS, "pr list")
    if positional:
        print(f"gh stub: pr list takes no positional argument: {positional}", file=sys.stderr)
        sys.exit(99)
    repo = (opts.get("--repo") or opts.get("-R") or [None])[-1]
    if repo != SLUG:
        print(f"gh stub: unexpected repo {repo!r}", file=sys.stderr)
        sys.exit(99)
    for fields in opts.get("--json", []):
        for field in fields.split(","):
            if field not in PR_LIST_JSON_FIELDS:
                print(f'Unknown JSON field: "{field}"', file=sys.stderr)
                sys.exit(1)
    limit = int((opts.get("--limit") or opts.get("-L") or [DEFAULT_LIMIT])[-1])
    if limit < 1:
        print("invalid limit: " + str(limit), file=sys.stderr)
        sys.exit(1)
    rows = sorted(fixture_rows(bump_counter()), key=lambda row: -row["number"])
    json.dump(rows[:limit], sys.stdout)


def issue_view(argv):
    opts, positional = parse(argv, ISSUE_VIEW_FLAGS, "issue view")
    if len(positional) != 1 or not positional[0].isdigit():
        print(f"gh stub: issue view takes one issue number: {positional}", file=sys.stderr)
        sys.exit(99)
    repo = (opts.get("--repo") or opts.get("-R") or [None])[-1]
    if repo != SLUG:
        print(f"gh stub: unexpected repo {repo!r}", file=sys.stderr)
        sys.exit(99)
    fields = [f for value in opts.get("--json", []) for f in value.split(",")]
    if not fields or set(opts) - {"--json", "--repo", "-R"}:
        print(f"gh stub: unmodelled issue view shape: {argv}", file=sys.stderr)
        sys.exit(99)
    for field in fields:
        if field not in ISSUE_VIEW_JSON_FIELDS:
            print(f'Unknown JSON field: "{field}"', file=sys.stderr)
            sys.exit(1)
    call = bump_counter("issue-calls")
    numbered = os.path.join(FIX, f"issues.{call}.json")
    path = numbered if os.path.exists(numbered) else os.path.join(FIX, "issues.json")
    if not os.path.exists(path):
        print("gh stub: no issue fixture", file=sys.stderr)
        sys.exit(99)
    with open(path) as handle:
        issues = {str(issue["number"]): issue for issue in json.load(handle)}
    number = positional[0]
    if number not in issues:
        print(
            f"GraphQL: Could not resolve to an issue or pull request with the number of {number}.",
            file=sys.stderr,
        )
        sys.exit(1)
    json.dump({f: issues[number][f] for f in fields if f in issues[number]}, sys.stdout)


def rest_issue(number):
    """`api repos/<slug>/issues/<n> --paginate`: the REST row that carries the
    author association, from rest-issues.json; a number it lacks is a 502."""
    path = os.path.join(FIX, "rest-issues.json")
    known = json.load(open(path)) if os.path.exists(path) else {}
    if number not in known:
        print("gh: Bad Gateway (HTTP 502)", file=sys.stderr)
        sys.exit(1)
    json.dump({"number": int(number), "user": {"login": "someone-else", "type": "User"},
               "author_association": known[number]}, sys.stdout)


def api(argv):
    prefix = f"repos/{SLUG}/issues/"
    if len(argv) == 2 and argv[0].startswith(prefix) and argv[1] == "--paginate" \
            and argv[0][len(prefix):].isdigit():
        rest_issue(argv[0][len(prefix):])
        return
    if not argv or argv[0] != "graphql":
        print(f"gh stub: unexpected invocation: api {argv}", file=sys.stderr)
        sys.exit(99)
    opts, positional = parse(argv[1:], API_FLAGS, "api")
    if positional:
        print(f"gh stub: api graphql takes no positional argument: {positional}", file=sys.stderr)
        sys.exit(99)
    raw = opts.get("-f", []) + opts.get("--raw-field", [])
    query = [value for value in raw if value.startswith("query=")]
    if len(query) != 1 or "totalCount" not in query[0]:
        print(f"gh stub: unmodelled graphql query: {raw}", file=sys.stderr)
        sys.exit(99)
    override = os.path.join(FIX, "totalcount")
    calls = os.path.join(FIX, "calls")
    call = int(open(calls).read()) if os.path.exists(calls) else 1
    total = int(open(override).read()) if os.path.exists(override) else len(fixture_rows(call))
    json.dump({"data": {"repository": {"pullRequests": {"totalCount": total}}}}, sys.stdout)


argv = sys.argv[1:]
if argv[:2] == ["pr", "list"]:
    pr_list(argv[2:])
elif argv[:2] == ["issue", "view"]:
    issue_view(argv[2:])
elif argv[:1] == ["api"]:
    api(argv[1:])
else:
    print(f"gh stub: unexpected invocation: {' '.join(argv)}", file=sys.stderr)
    sys.exit(99)
EOF
chmod +x "$TMP/bin/gh"

# --- sandbox helpers --------------------------------------------------------

g() { git -C "$WORK" "$@"; }
oid() { g rev-parse "$1"; }

# Replace line <n> of <file> (under $WORK) with <text>.
edit_line() {
    local file="$WORK/$1" n="$2" text="$3"
    awk -v n="$n" -v t="$text" 'NR == n { print t; next } { print }' "$file" > "$file.tmp"
    mv "$file.tmp" "$file"
}

write_file() { mkdir -p "$(dirname "$WORK/$1")"; printf '%s\n' "$2" > "$WORK/$1"; }
numbered_file() { seq 1 30 | sed "s/^/$1 line /"; }

branch_from() { g checkout -q -B "$1" "$2"; }
commit_all() { g add -A; g commit -q -m "$1"; }

# Push <branch> to origin as itself and as refs/pull/<N>/head.
publish_pr() {
    local n="$1" branch="$2"
    g push -q origin "refs/heads/$branch:refs/heads/$branch" "refs/heads/$branch:refs/pull/$n/head"
}

# pr_row <N> <headRefName> <baseRefName> <isCrossRepository> <changedFiles|-> <path>...
# headRefOid comes from origin's refs/pull/<N>/head unless PR_ROW_OID is set.
pr_row() {
    local n="$1" head="$2" base="$3" cross="$4" changed="$5"
    shift 5
    local head_oid="${PR_ROW_OID:-$(git -C "$ORIGIN" rev-parse "refs/pull/$n/head")}"
    local body="${PR_ROW_BODY_JSON:-\"\"}"
    local labels="${PR_ROW_LABELS_JSON:-[]}"
    [[ "$changed" == "-" ]] && changed=$#
    local files="" path
    for path in "$@"; do
        files+="${files:+,}{\"path\":\"$path\"}"
    done
    printf '{"number":%s,"title":"pr %s","headRefName":"%s","headRefOid":"%s","baseRefName":"%s","isCrossRepository":%s,"changedFiles":%s,"files":[%s],"body":%s,"labels":%s}' \
        "$n" "$n" "$head" "$head_oid" "$base" "$cross" "$changed" "$files" "$body" "$labels"
}

# pr_json <file> <row>... — writes a JSON array of the given rows.
pr_json() {
    local file="$1"
    shift
    local body="" row
    for row in "$@"; do
        [[ -n "$row" ]] && body+="${body:+,}$row"
    done
    printf '[%s]\n' "$body" > "$file"
}

reset_stub() {
    rm -f "$GH_STUB_DIR"/prs*.json "$GH_STUB_DIR"/issues*.json \
        "$GH_STUB_DIR/calls" "$GH_STUB_DIR/issue-calls" "$GH_STUB_DIR/totalcount" \
        "$GH_STUB_DIR/rest-issues.json"
}

# issue_row <N> <OPEN|CLOSED> [label]... — one `gh issue view` record.
issue_row() {
    local n="$1" state="$2" labels="" label
    shift 2
    for label in "$@"; do
        labels+="${labels:+,}{\"name\":\"$label\"}"
    done
    local body="${ISSUE_ROW_BODY_JSON:-\"\"}"
    printf '{"number":%s,"state":"%s","labels":[%s],"body":%s%s}' \
        "$n" "$state" "$labels" "$body" \
        "${ISSUE_ROW_AUTHOR:+,\"author\":{\"login\":\"$ISSUE_ROW_AUTHOR\",\"is_bot\":false\}}"
}

# stub_fixtures <prs-file> <issues-file> — a fresh stub serving both files to every call.
stub_fixtures() {
    reset_stub
    cp "$1" "$GH_STUB_DIR/prs.json"
    cp "$2" "$GH_STUB_DIR/issues.json"
}

# run_tool [args] — runs the subject inside the sandbox clone; OUT/ERR/RC.
run_tool() {
    OUT=$(cd "$WORK" && PATH="$TMP/bin:$PATH" GH_STUB_DIR="$GH_STUB_DIR" GH_STUB_SLUG="$SLUG" \
        "$SUBJECT" "$@" 2> "$TMP/err.txt")
    RC=$?
    ERR=$(cat "$TMP/err.txt")
}

# run_tool_style <default|diff3|zdiff3> [args] — run_tool under a host merge.conflictStyle.
run_tool_style() {
    local style="$1"
    shift
    if [[ "$style" == "default" ]]; then
        run_tool "$@"
    else
        GIT_CONFIG_COUNT=1 GIT_CONFIG_KEY_0=merge.conflictStyle GIT_CONFIG_VALUE_0="$style" \
            run_tool "$@"
    fi
}

assert_rc() { assert_eq "$RC" "$1" "$2 (rc)"; }
verdict_line() { printf '%s\n' "$OUT" | tail -n 1; }
row_count() { printf '%s\n' "$OUT" | grep -c '^#' || true; }

# --- sandbox -----------------------------------------------------------------

git init -q --bare -b master "$ORIGIN"
git clone -q "$ORIGIN" "$WORK" 2>/dev/null
g config user.email sandbox@example.invalid
g config user.name sandbox
g config remote.origin.url "https://github.com/$SLUG.git"
g config "url.$ORIGIN.insteadOf" "https://github.com/$SLUG.git"

write_file src/y.txt "$(numbered_file y)"
write_file src/z.txt "$(numbered_file z)"
write_file docs/agents/VALIDATION.md "$(numbered_file x)"
commit_all base
g push -q origin HEAD:master
MASTER=$(oid master)
