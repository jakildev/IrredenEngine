#!/usr/bin/env bash
# fleet-nit-close-for-pr closes a nit issue once the pull request it names has
# merged, and only when the repository's owner or a bot opened that issue.
#
# Hermetic: `gh` is a PATH stub that serves one issue list, reports one pull
# request open and every other merged, and logs each write.

set -uo pipefail

SCRIPT_DIR=$(cd "$(dirname "$0")/.." && pwd)
source "$(dirname "$0")/lib_preflight.sh"
NIT_CLOSE="$SCRIPT_DIR/fleet-nit-close-for-pr"
source "$(dirname "$0")/lib_assert.sh"

TMP=$(mktemp -d "${TMPDIR:-/tmp}/test-fleet-nit-close.XXXXXX")
source "$(dirname "$0")/lib_hermetic.sh"
hermetic_poison_gh_env "$TMP"
trap 'rm -rf "$TMP"' EXIT

mkdir -p "$TMP/bin"
cat > "$TMP/bin/gh" <<'EOF'
#!/usr/bin/env python3
import json, os, sys

args = sys.argv[1:]
if args[:2] == ["issue", "list"]:
    fields = args[args.index("--json") + 1].split(",")
    rows = json.loads(os.environ["NIT_ISSUES"])
    print(json.dumps([{k: v for k, v in row.items() if k in fields} for row in rows]))
elif args[:2] == ["pr", "view"]:
    print("OPEN" if args[2] == "901" else "MERGED")
elif args[0] == "api" and "/comments?per_page=100" in args[1]:
    path = os.environ["WRITE_LOG"] + args[1].split("/")[4]
    print(open(path).read() if os.path.exists(path) else "[]")
elif args[:2] in (["issue", "comment"], ["issue", "close"]):
    if args[1] == "comment":
        with open(os.environ["WRITE_LOG"] + args[2], "w") as f:
            json.dump([{"body": args[args.index("--body")+1], "user": {"login": "jakildev"},
                        "html_url": "https://example.invalid/comment"}], f)
    with open(os.environ["WRITE_LOG"], "a", encoding="utf-8", newline="\n") as f:
        f.write(" ".join(args) + "\n")
else:
    sys.stderr.write(f"unexpected gh call: {' '.join(args)}\n")
    sys.exit(99)
EOF
printf '@echo off\r\npython3 "%%~dp0gh" %%*\r\n' > "$TMP/bin/gh.bat"
chmod +x "$TMP/bin/gh"
export PATH="$TMP/bin:$PATH"
export WRITE_LOG="$TMP/writes.log"

OWNER='{"login":"jakildev","is_bot":false}'
BOT='{"login":"app/fleet","is_bot":true}'
OUTSIDER='{"login":"stranger","is_bot":false}'

nit() {  # <number> <pr> [<author json>]
    printf '{"number":%s,"body":"**Nit of PR:** #%s\\n\\ntext"%s}' "$1" "$2" "${3:+,\"author\":$3}"
}

run_close() {  # <issues json> [<flag>...]
    export NIT_ISSUES="$1"
    shift
    : > "$WRITE_LOG"
    OUT=$("$NIT_CLOSE" "$@" 2>"$TMP/stderr")
    RC=$?
    ERR=$(<"$TMP/stderr")
    WRITES=$(<"$WRITE_LOG")
}

run_close "[$(nit 10 900 "$OWNER"),$(nit 11 900 "$BOT"),$(nit 12 901 "$OWNER")]"
assert_eq "$RC" "0" "a run that closes issues exits 0"
assert_contains "$WRITES" "issue close 10 " "the owner's nit issue is closed when its PR merged"
assert_contains "$WRITES" "issue close 11 " "a bot's nit issue is closed when its PR merged"
assert_absent "$WRITES" "12" "a nit issue whose PR is open is left alone"
assert_contains "$WRITES" "(per \`fleet:nit-of-pr\` → PR cross-reference)" "the comment names the label"
assert_eq "$ERR" "" "a run with only trusted issues says nothing on stderr"

run_close "[$(nit 10 900 "$OWNER")]"
assert_absent "$WRITES" "issue comment" "landed comment is reused on a repeated close"
assert_contains "$WRITES" "issue close 10 " "the interrupted close completes"

run_close "[$(nit 20 900 "$OUTSIDER"),$(nit 21 900),$(nit 22 900 "$OWNER")]"
assert_eq "$RC" "0" "a refused issue does not fail the run"
assert_absent "$WRITES" "issue comment 20 " "an outside account's issue gets no comment"
assert_absent "$WRITES" "issue close 20 " "an outside account's labeled issue is not closed"
assert_absent "$WRITES" "issue close 21 " "an issue with no readable author is not closed"
assert_contains "$WRITES" "issue close 22 " "the owner's issue behind them is still closed"
assert_contains "$ERR" "#20 left open" "the refused issue is named on stderr"
assert_absent "$OUT" "#20" "the audit lines on stdout name only closed issues"

run_close "[$(nit 30 900 "$OWNER"),$(nit 31 900 "$OUTSIDER")]" --dry-run
assert_eq "$WRITES" "" "--dry-run writes nothing"
assert_contains "$OUT" "would close issue #30" "--dry-run names what it would close"
assert_absent "$OUT" "#31" "--dry-run does not offer an outside account's issue"

summarize "fleet-nit-close-for-pr"
