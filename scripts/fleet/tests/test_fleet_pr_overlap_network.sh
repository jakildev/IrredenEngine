#!/usr/bin/env bash
set -uo pipefail

SCRIPT_DIR=$(cd "$(dirname "$0")/.." && pwd)
source "$(dirname "$0")/lib_preflight.sh"
SUBJECT="$SCRIPT_DIR/fleet-pr-overlap"
if [[ ! -x "$SUBJECT" ]]; then
    echo "SKIP: subject under test missing at $SUBJECT" >&2
    exit 3
fi
source "$(dirname "$0")/lib_assert.sh"

source "$(dirname "$0")/lib_pr_overlap.sh"

branch_from stack master
edit_line src/y.txt 4 stack
commit_all stack
g push -q origin stack
branch_from ours stack
edit_line src/z.txt 6 ours
commit_all ours
client=$WORK
WORK="$TMP/publisher"
git clone -q "$ORIGIN" "$WORK"
g config user.email sandbox@example.invalid
g config user.name sandbox
for n in 21 22 23; do
    branch_from "other$n" master
    if [[ "$n" == 21 ]]; then
        edit_line src/y.txt 4 "other$n"
        path=src/y.txt
    else
        edit_line src/z.txt 20 "other$n"
        path=src/z.txt
    fi
    commit_all "other$n"
    publish_pr "$n" "other$n"
    pr_json "$TMP/$n" "$(pr_row "$n" "other$n" master false - "$path")"
done
WORK=$client

# Intercept argv in Python because native Windows skips extensionless git stubs.
export REAL_SUBJECT=$SUBJECT
SUBJECT="$TMP/probe"
cat > "$SUBJECT" <<'PY'
#!/usr/bin/env python3
import os, runpy, subprocess, sys
from pathlib import Path

scope = runpy.run_path(os.environ["REAL_SUBJECT"])
root = Path(os.environ["GH_STUB_DIR"])
mode = os.environ.get("MODE", "")
original = subprocess.Popen
count = 0

def launch(args, *a, **kw):
    global count
    fetch = args[:2] == ["git", "fetch"]
    if mode == "barrier" and fetch and args[-1].startswith("refs/pull/"):
        args = [sys.executable, str(root / "barrier.py"), *args]
    if mode == "stack" and args[:2] == ["git", "ls-remote"]:
        if count == 1:
            subprocess.check_call(["git", "push", "-q", "origin", "HEAD:stack"])
        count += 1
    if ((mode.startswith("fetch") and fetch)
            or (mode.startswith("gh") and "list" in args)
            or (mode == "rest" and "repos/example/sandbox/issues/71" in args)
            or (mode == "remote" and "ls-remote" in args)):
        count += 1
        with (root / "attempts").open("a") as log:
            print(count, file=log)
        if mode in ("rest", "gh-hang"):
            args = [sys.executable, "-c", "import time; time.sleep(4)"]
        elif mode == "gh-invalid" and count == 1:
            args = [sys.executable, "-c", "print('invalid')"]
        elif count == 1 or mode.endswith("twice") or mode == "remote":
            args = [sys.executable, "-c", "import sys; sys.exit('connection reset')"]
    return original(args, *a, **kw)

subprocess.Popen = launch
if mode == "sleep":
    if "network_read" not in scope:
        sys.exit("no elapsed clock seam")
    ticks = iter([0, 90, 100, 190])
    try:
        scope["network_read"]([sys.executable, "-c", "import time; time.sleep(4)"],
                              str, clock=lambda: next(ticks))
    except scope["OverlapError"] as exc:
        print(exc, file=sys.stderr)
        sys.exit(2)
    sys.exit(0)
if mode in ("gh-hang", "rest"):
    scope["main"].__globals__["NET_TIMEOUT"] = 0.75
sys.exit(scope["main"]())
PY
chmod +x "$SUBJECT"
cat > "$GH_STUB_DIR/barrier.py" <<'PY'
import subprocess, sys, time
from pathlib import Path
subprocess.check_call(sys.argv[1:])
root = Path(__file__).parent
number = sys.argv[-1].split("/")[2]
(root / number).touch()
for _ in range(200):
    if all((root / n).exists() for n in ("21", "22")):
        sys.exit(0)
    time.sleep(0.05)
sys.exit("fetch barrier timed out")
PY
parallel_run() {
    local output
    output=$(cd "$WORK" && MODE=barrier GH_STUB_DIR="$GH_STUB_DIR" \
        "$SUBJECT" --base "$1" --pr-json "$TMP/$2" 2> "$TMP/err$2")
    printf '%s\n%s\n' "$?" "$output" > "$TMP/result$2"
}
parallel_run master 21 &
first=$!
parallel_run stack 22 &
second=$!
wait "$first" "$second"
assert_eq "$(cat "$TMP/result21")" $'3\n#21 src/y.txt conflicts\nVERDICT: block' "master run grades its own head"
assert_eq "$(cat "$TMP/result22")" $'1\n#22 src/z.txt clean\nVERDICT: overlap' "stack run grades its own head"
if [[ -f "$GH_STUB_DIR/21" && -f "$GH_STUB_DIR/22" ]]; then ok "both fetches reached barrier"; else bad "both fetches reached barrier"; fi
if [[ -e "$WORK/.git/FETCH_HEAD" ]]; then bad "no FETCH_HEAD"; else ok "no FETCH_HEAD"; fi

for mode in fetch-twice fetch-once gh-twice gh-once gh-invalid remote gh-hang rest sleep; do
    reset_stub
    rm -f "$GH_STUB_DIR/attempts"
    cp "$TMP/23" "$GH_STUB_DIR/prs.json"
    pr_json "$GH_STUB_DIR/issues.json" "$(ISSUE_ROW_AUTHOR=visitor issue_row 71 OPEN)"
    printf 'Closes #71\n' > "$TMP/body"
    echo '{"71":"NONE"}' > "$GH_STUB_DIR/rest-issues.json"
    start=$SECONDS
    MODE=$mode run_tool --body-file "$TMP/body"
    duration=$((SECONDS - start))
    case "$mode" in
        *-once|gh-invalid)
            assert_rc 1 "$mode recovers"
            assert_contains "$OUT" "VERDICT: overlap" "$mode gives a verdict"
            ;;
        *)
            assert_rc 2 "$mode is ungraded"
            assert_absent "$OUT" "VERDICT:" "$mode no verdict"
            case "$mode" in
                fetch-twice) call="git fetch" ;;
                gh-twice|gh-hang) call="pr list" ;;
                remote) call="git ls-remote" ;;
                rest) call="api repos/$SLUG/issues/71" ;;
                sleep) call="timed out" ;;
            esac
            assert_contains "$ERR" "$call" "$mode names the failed read"
            if [[ "$mode" != sleep ]]; then
                assert_eq "$(tail -1 "$GH_STUB_DIR/attempts")" 2 "$mode retries only once"
            fi
            ;;
    esac
    case "$mode" in
        gh-hang|rest|sleep)
            assert_contains "$ERR" "timed out" "$mode times out"
            if ((duration < 4)); then ok "$mode bounded"; else bad "$mode bounded"; fi ;;
    esac
done

reset_stub
pr_json "$GH_STUB_DIR/prs.json"
MODE=stack run_tool --base stack
assert_rc 0 "stack tip without a parent advances to HEAD"
assert_eq "$(cat "$GH_STUB_DIR/calls")" 3 "actual stack tip triggers regrade without a parent"

summarize
