#!/usr/bin/env bash
# Tests for the dispatcher's completion contract at pane exit
# (fleet_completion.py; docs/agents/FLEET.md § "How a launch ends"):
#
#   --assess-target        `<verdict>\t<updated_at>\t<detail>` for one finished
#                          dispatch, read off the target's issue object and
#                          comments since dispatch (+ open PRs for the kinds
#                          whose label rides a PR — fetched once per pass)
#   --handle-abandoned     the abandonment fold: a first abandon the pane can
#                          resume (a reserved worktree) is a logged retry; any
#                          other abandon is a release + worktree salvage (a
#                          dirty tree to a patch, an unreachable HEAD to a
#                          fleet-salvage/* branch) + handoff + sidecar clear.
#                          The sidecar-backed pin is test_dispatcher_abandon_pin.sh
#   --complete-dispatches  one cleanup pass folding each verdict into the
#                          outcome bookkeeping — `finished` clears the target's
#                          ledgers, `declined` writes the decline memory the
#                          resolver reads, legacy records never touch gh;
#                          a usage-wall exit (the wrap's `<pane>.ts` marker)
#                          is a `quota` verdict read BEFORE the contract —
#                          the grant handed back, the abandon ledger and
#                          empty-exit streak untouched, the claim released
#                          only when the pane did no work (T15–T18)
#   --claim-target         the live target-cap gate used to prove that the
#                          sixth election parks after five noop completions
#
# gh, fleet-claim, tmux and pgrep are PATH stubs (hermetic, per
# scripts/fleet/CLAUDE.md); git runs for real against a scratch repo so the
# salvage is the actual `diff HEAD` + reset the dispatcher would perform.

set -euo pipefail

SCRIPT_DIR=$(cd "$(dirname "$0")/.." && pwd)
# shellcheck source=scripts/fleet/tests/lib_assert.sh
source "$(dirname "$0")/lib_assert.sh"
source "$(dirname "$0")/lib_pending_review.sh"
DISPATCHER="$SCRIPT_DIR/fleet-dispatcher"

TMPROOT=$(mktemp -d)
source "$(dirname "$0")/lib_hermetic.sh"
hermetic_poison_gh_env "$TMPROOT"
trap 'rm -rf "$TMPROOT"' EXIT
export HOME="$TMPROOT/home"
export FLEET_STATE_DIR="$TMPROOT/state"
export FLEET_CONF="$TMPROOT/fleet-up.conf"
export FLEET_ENGINE_ROOT="$TMPROOT/engine"
export FLEET_SESSIONS_DIR="$TMPROOT/sessions"
export FLEET_RESERVATIONS_DIR="$TMPROOT/reservations"
export FLEET_MODEL_FABLE='claude-fable-5[1m]'
export FLEET_MODEL_OPUS='claude-opus-4-8[1m]'
export FLEET_MODEL_SONNET='sonnet'
mkdir -p "$HOME" "$FLEET_STATE_DIR/dispatch" "$FLEET_STATE_DIR/projections" \
    "$FLEET_SESSIONS_DIR" "$FLEET_RESERVATIONS_DIR"
FIX="$TMPROOT/fixtures"; mkdir -p "$FIX"; export FIX
export GH_LOG="$TMPROOT/gh.log" CLAIM_LOG="$TMPROOT/claim.log"

STUB_BIN="$TMPROOT/bin"; mkdir -p "$STUB_BIN"
cat > "$STUB_BIN/gh" <<'EOF'
#!/usr/bin/env bash
printf '%s\n' "$*" >> "$GH_LOG"
[[ -n "${STUB_GH_DOWN:-}" ]] && exit 1
case "$*" in
    *"/timeline?per_page=100"*)
        [[ -z "${STUB_TIMELINE_DOWN:-}" ]] || exit 1
        cat "$FIX/timeline.json"
        ;;
    "api --paginate graphql"*|"api graphql"*) exit 64 ;;
    *"/pulls/"*"/reviews?per_page=100 --paginate")
        [[ -z "${STUB_REVIEWS_DOWN:-}" ]] || exit 1
        cat "$FIX/reviews.json" 2>/dev/null || echo '[]'
        ;;
    *"/issues/42/comments?per_page=100 --paginate")
        [[ -z "${WAIT_FAILURE:-}" ]] || exit 1
        cat "$FIX/wait.json" ;;
    *"/comments?per_page=100 --paginate") echo '[]' ;;
    *"/comments -f since="*) cat "$FIX/comments.json" ;;
    "api repos/"*"/issues/"*) cat "$FIX/issue.json" ;;
    "api repos/"*"/pulls/"*)  [[ -f "$FIX/pull.json" ]] || exit 1; cat "$FIX/pull.json" ;;
    "pr list "*)              cat "$FIX/prs.json" ;;
esac
exit 0
EOF
cat > "$STUB_BIN/fleet-claim" <<'EOF'
#!/usr/bin/env bash
printf '%s\n' "$*" >> "$CLAIM_LOG"
[[ "${1:-}" == host ]] && echo mac
if [[ "${1:-} ${2:-}" == "review-claim 42" && -e "$FIX/racing.json" ]]; then
    mv "$FIX/racing.json" "$FIX/wait.json"
fi
exit 0
EOF
cat > "$STUB_BIN/tmux" <<'EOF'
#!/usr/bin/env bash
sub="$1"; shift
case "$sub" in
    has-session)     exit 0 ;;
    list-panes)      printf '%%1|worker|zsh\n%%2|worker|zsh\n'; exit 0 ;;
    display-message) echo 1; exit 0 ;;
esac
exit 0
EOF
printf '#!/usr/bin/env bash\nexit 1\n' > "$STUB_BIN/pgrep"
chmod +x "$STUB_BIN"/*
export PATH="$STUB_BIN:$PATH"

issue()    { printf '{"labels":[%s],"updated_at":"%s"}\n' "$1" "${2:-2026-09-06T18:30:00Z}" > "$FIX/issue.json"; }
comments() { printf '%s\n' "$1" > "$FIX/comments.json"; }
timeline() { printf '%s\n' "$1" > "$FIX/timeline.json"; }
prs()      { printf '%s\n' "$1" > "$FIX/prs.json"; }
pull()     { printf '%s\n' "$1" > "$FIX/pull.json"; }
issue ''; comments '[]'; timeline '[{"event":"commented","created_at":"2026-09-06T18:00:00Z","user":{"login":"jakildev","type":"User"},"author_association":"OWNER"}]'; prs '[]'
DISPATCHED=$(python3 -c 'import calendar,time;print(calendar.timegm(time.strptime("2026-09-06T17:00:00Z","%Y-%m-%dT%H:%M:%SZ")))')
BY_OWNER='"user":{"login":"jakildev","type":"User"}'
DECLINE_BODY='declined: worker/opus @mac-pool-3 needs a mac host'
CLAIM='{"name":"fleet:claim-mac-pool-3"}'
assess() {  # prints the verdict; the full line lands in $TMPROOT/line
    : > "$GH_LOG"
    "$DISPATCHER" --assess-target "$@" 2>/dev/null | tr -d "\r" > "$TMPROOT/line" || true
    cut -f1 "$TMPROOT/line"
}

echo "T1: verdicts off the target's own state"
assert_eq "$(assess task:engine:42 pool-3 "$DISPATCHED")" "finished" "claim label released -> finished"
timeline '[{"event":"labeled","created_at":"2026-09-06T17:01:00Z","label":{"name":"fleet:reviewing-mac-pool-4"}},{"event":"unlabeled","created_at":"2026-09-06T17:02:00Z","label":{"name":"fleet:reviewing-mac-pool-4"}}]'
assert_eq "$(assess task:engine:42 pool-3 "$DISPATCHED")" "noop" \
    "released claim with only foreign claim-label churn -> noop"
timeline '[{"event":"commented","created_at":"2026-09-06T18:00:00Z","user":{"login":"jakildev","type":"User"},"author_association":"OWNER"}]'
issue "$CLAIM,{\"name\":\"fleet:queued\"}"
assert_eq "$(assess task:engine:42 pool-3 "$DISPATCHED")" "abandoned" "label standing, no PR, no record -> abandoned"
prs '[{"number":50,"headRefName":"claude/42-fix","body":""}]'
assert_eq "$(assess task:engine:42 pool-3 "$DISPATCHED")" "finished" "an open PR on the task's branch -> finished (the label rides it)"
assert_eq "$(assess stack:engine:42:50 pool-3 "$DISPATCHED")" "finished" \
    "an open PR referencing a stacked task remains finished"
prs '[]'
comments "[{$BY_OWNER,\"created_at\":\"2026-09-06T17:26:19Z\",\"body\":\"$DECLINE_BODY\"}]"
assert_eq "$(assess task:engine:42 pool-3 "$DISPATCHED")" "declined" "a declined: comment from this pane since dispatch -> declined"
assert_eq "$(cat "$TMPROOT/line")" "declined	2026-09-06T18:30:00Z	declined this iteration: needs a mac host" \
    "the line carries the issue's updated_at and the reason"
issue "$CLAIM,{\"name\":\"fleet:claim-mac-pool-4\"}"
assert_eq "$(assess task:engine:42 pool-4 "$DISPATCHED")" "abandoned" "another pane's decline is not ours"
issue "$CLAIM"
comments '[]'

echo "T2: the comments fetch is scoped to the dispatch, the label to the lane"
assess task:engine:42 pool-3 "$DISPATCHED" >/dev/null
assert_contains "$(cat "$GH_LOG")" "issues/42/comments -f since=2026-09-06T17:00:00Z -f per_page=100" \
    "comments fetched since the dispatch epoch, one page"
assert_contains "$(cat "$GH_LOG")" "api --paginate repos/jakildev/IrredenEngine/issues/42/timeline?per_page=100" \
    "timeline fetched with explicit page size and pagination"
issue '{"name":"fleet:amending-mac-pool-3"}'
assert_eq "$(assess feedback:engine:50 pool-3 "$DISPATCHED")" "abandoned" "amending label standing -> abandoned"
assert_absent "$(cat "$GH_LOG")" "pr list" "no PR list fetched for a feedback target"
issue "$CLAIM"
assert_eq "$(assess feedback:engine:50 pool-3 "$DISPATCHED")" "finished" "a task label is not the feedback lane's label -> finished"
issue '{"name":"fleet:reviewing-mac-pool-3"}'
assert_eq "$(assess review:game:12 pool-3 "$DISPATCHED")" "abandoned" "review label standing -> abandoned"
assert_contains "$(cat "$GH_LOG")" "repos/jakildev/irreden/issues/12" "game target read off the game repo"
assert_eq "$(assess verdict-replay:engine:4483 pool-3 "$DISPATCHED")" "abandoned" \
    "verdict-replay: the reviewing label standing (no verdict released it) -> abandoned"
issue '{"name":"fleet:needs-opus-recheck"}'
assert_eq "$(assess verdict-replay:engine:4483 pool-3 "$DISPATCHED")" "finished" \
    "verdict-replay: finished only once the verdict's release dropped the reviewing label"
issue '{"name":"fleet:reviewing-mac-pool-3"}'
issue '{"name":"fleet:planning-mac-pool-3"}'
assert_eq "$(assess plan:engine:99 pool-3 "$DISPATCHED")" "abandoned" "planning label standing -> abandoned"
issue ''

echo "T2b: the claimless merge kind is graded off the merger's own marks"
pull '{"state":"open","merged":false,"mergeable":false}'
issue '' "2026-09-06T16:00:00Z"
assert_eq "$(assess merge:engine:77 pool-3 "$DISPATCHED")" "abandoned" "no mark since dispatch on a still-conflicting PR -> abandoned"
assert_contains "$(cat "$GH_LOG")" "api repos/jakildev/IrredenEngine/pulls/77" "the pull object is read for a merge target"
assert_absent "$(cat "$GH_LOG")" "pr list" "no PR list fetched for a merge target"
issue '{"name":"fleet:merger-cooldown"}' "2026-09-06T17:30:00Z"
assert_eq "$(assess merge:engine:77 pool-3 "$DISPATCHED")" "finished" "fleet:merger-cooldown with updated_at after dispatch -> finished"
issue '{"name":"fleet:merger-cooldown"}' "2026-09-06T16:00:00Z"
assert_eq "$(assess merge:engine:77 pool-3 "$DISPATCHED")" "abandoned" "a cooldown older than the dispatch is not this iteration's"
comments "[{$BY_OWNER,\"created_at\":\"2026-09-06T17:20:00Z\",\"body\":\"Merger: rebased onto current master without conflicts. — fleet merger\"}]"
assert_eq "$(assess merge:engine:77 pool-3 "$DISPATCHED")" "finished" "a merger comment since dispatch -> finished"
comments '[]'
pull '{"state":"open","merged":false,"mergeable":true}'
assert_eq "$(assess merge:engine:77 pool-3 "$DISPATCHED")" "finished" "PR now MERGEABLE -> finished"
pull '{"state":"closed","merged":true,"mergeable":null}'
assert_eq "$(assess merge:engine:77 pool-3 "$DISPATCHED")" "finished" "PR merged -> finished"
pull '{"state":"open","merged":false,"mergeable":false}'
comments "[{$BY_OWNER,\"created_at\":\"2026-09-06T17:26:19Z\",\"body\":\"declined: merger/sonnet @mac-pool-3 base branch gone\"}]"
assert_eq "$(assess merge:engine:77 pool-3 "$DISPATCHED")" "declined" "a declined: comment -> declined"
comments '[]'
rm -f "$FIX/pull.json"
assert_eq "$(assess merge:engine:77 pool-3 "$DISPATCHED")" "abandoned" "an unreadable pull object falls back to labels and comments"
issue ''

echo "T3: unknown when gh cannot answer or the target is malformed"
assert_eq "$(assess task:engine:42 pool-3 "$DISPATCHED" 2>/dev/null)" "finished" "sanity: gh up"
assert_eq "$(STUB_GH_DOWN=1 assess task:engine:42 pool-3 "$DISPATCHED")" "unknown" "gh down -> unknown"
assert_eq "$(STUB_TIMELINE_DOWN=1 assess task:engine:42 pool-3 "$DISPATCHED")" "unknown" \
    "unreadable timeline -> unknown"
printf '{' > "$FIX/timeline.json"
assert_eq "$(assess task:engine:42 pool-3 "$DISPATCHED")" "unknown" "truncated timeline JSON -> unknown"
timeline '[{"event":"commented","created_at":"2026-09-06T18:00:00Z","user":{"login":"jakildev","type":"User"},"author_association":"OWNER"}]'
assert_eq "$(assess bogus:engine:42 pool-3 "$DISPATCHED")" "unknown" "unknown kind -> unknown"
assert_eq "$(cat "$GH_LOG")" "" "a malformed target never reaches gh"

# --- Abandonment fold ---------------------------------------------------------
git init -q "$FLEET_ENGINE_ROOT"
git -C "$FLEET_ENGINE_ROOT" -c user.name=t -c user.email=t@t commit -q --allow-empty -m init
printf 'base\n' > "$FLEET_ENGINE_ROOT/tracked.txt"
git -C "$FLEET_ENGINE_ROOT" add tracked.txt
git -C "$FLEET_ENGINE_ROOT" -c user.name=t -c user.email=t@t commit -q -m tracked
WT="$FLEET_ENGINE_ROOT/.claude/worktrees/pool-3"
git -C "$FLEET_ENGINE_ROOT" worktree add -q "$WT" -b claude/42-work >/dev/null 2>&1
printf 'edited\n' > "$WT/tracked.txt"
printf 'new work\n' > "$WT/untracked.txt"
printf '{"session":"abc"}\n' > "$FLEET_SESSIONS_DIR/pool-3.session.json"
handle() { : > "$CLAIM_LOG"; "$DISPATCHER" --handle-abandoned "$@" 2>&1 >/dev/null | tr -d '\r' || true; }

RESERVATION="$FLEET_RESERVATIONS_DIR/pool-3.json"
reserve() { printf '{"task_id":"%s","created_epoch":1}\n' "$1" > "$RESERVATION"; }

echo "T4: a reserved pane's first abandonment is a logged retry — nothing released, nothing touched"
reserve 42
assert_contains "$(handle task:engine:42 pool-3)" "retrying once — the reserved worktree resumes it" "retry logged"
assert_eq "$(cat "$FLEET_STATE_DIR/abandoned/task-engine-42")" "1" "abandonment counter = 1"
assert_eq "$(cat "$CLAIM_LOG")" "" "claim left standing"
[[ -f "$WT/untracked.txt" && -f "$FLEET_SESSIONS_DIR/pool-3.session.json" ]] \
    && ok "worktree and sidecar untouched" || bad "worktree/sidecar touched on the first abandonment"
[[ ! -e "$FLEET_STATE_DIR/abandon-pin/pool-3" ]] \
    && ok "a reservation needs no abandon pin" || bad "a reserved keep wrote a pin"

echo "T5: the second abandonment releases, salvages the worktree, hands off, clears the sidecar"
assert_contains "$(handle task:engine:42 pool-3)" "abandoned twice" "second abandonment logged"
assert_eq "$(cat "$CLAIM_LOG")" "release 42" "task claim released"
patch=$(ls "$FLEET_STATE_DIR"/salvage/task-engine-42-engine-*.patch 2>/dev/null | head -n 1 || true)
[[ -n "$patch" ]] && grep -q '^+edited$' "$patch" && grep -q '^+new work$' "$patch" \
    && ok "salvage patch holds the tracked edit and the untracked file" \
    || bad "salvage patch missing or incomplete: ${patch:-none}"
assert_eq "$(git -C "$WT" status --porcelain | tr -d '\r')" "" "worktree reset clean after salvage"
handoff=$(cat "$FLEET_STATE_DIR/handoff/task-engine-42.md" 2>&1 || true)
assert_contains "$handoff" "# Handoff — task:engine:42" "handoff names the target"
assert_contains "$handoff" "salvage: $FLEET_STATE_DIR/salvage/task-engine-42-engine-" "handoff names the patch"
[[ ! -f "$FLEET_SESSIONS_DIR/pool-3.session.json" ]] \
    && ok "session sidecar cleared" || bad "sidecar left standing"
[[ ! -f "$FLEET_STATE_DIR/abandoned/task-engine-42" ]] \
    && ok "abandonment counter cleared" || bad "counter left after handoff"

echo "T5b: salvage aborts an interrupted rebase before resetting the worktree"
printf 'topic\n' > "$WT/tracked.txt"
git -C "$WT" add tracked.txt
git -C "$WT" -c user.name=t -c user.email=t@t commit -q -m topic
printf 'upstream\n' > "$FLEET_ENGINE_ROOT/tracked.txt"
git -C "$FLEET_ENGINE_ROOT" add tracked.txt
git -C "$FLEET_ENGINE_ROOT" -c user.name=t -c user.email=t@t commit -q -m upstream
git -C "$WT" rebase master >/dev/null 2>&1 || true
rebase_dir=$(git -C "$WT" rev-parse --git-path rebase-merge)
[[ -d "$rebase_dir" ]] && ok "fixture has an interrupted rebase" \
    || bad "fixture did not enter rebase state"
printf 'resolved work in progress\n' > "$WT/tracked.txt"
printf 'rebase scratch\n' > "$WT/rebase-untracked.txt"
handle conflict:engine:55 pool-3 >/dev/null
[[ ! -d "$rebase_dir" ]] && ok "salvage aborts the interrupted rebase" \
    || bad "salvage left rebase state behind"
patch=$(ls "$FLEET_STATE_DIR"/salvage/conflict-engine-55-engine-*.patch 2>/dev/null | head -n 1 || true)
[[ -n "$patch" ]] && grep -q '^+resolved work in progress$' "$patch" \
    && grep -q '^+rebase scratch$' "$patch" \
    && ok "rebase salvage patch holds the resolution edit and untracked file" \
    || bad "rebase salvage patch missing or incomplete: ${patch:-none}"

echo "T6: marker-vouched lane claims release on their first abandonment"
while IFS='|' read -r target expected_release; do
    printf '{"session":"dead"}\n' > "$FLEET_SESSIONS_DIR/pool-3.session.json"
    out=$(handle "$target" pool-3)
    assert_contains "$out" "abandoned on first exit (marker-vouched lane claim) by pool-3 — claim released" \
        "$target logs immediate release"
    assert_eq "$(cat "$CLAIM_LOG")" "$expected_release" "$target routes to its release arm"
    key=${target//:/-}
    [[ ! -f "$FLEET_STATE_DIR/abandoned/$key" ]] \
        && ok "$target leaves no abandon counter" || bad "$target left an abandon counter"
    [[ ! -f "$FLEET_SESSIONS_DIR/pool-3.session.json" ]] \
        && ok "$target clears the dead sidecar" || bad "$target left the dead sidecar"
done <<'EOF'
review:engine:50|review-release 50 pool-3
planreview:engine:51|review-release 51 pool-3
smoke:engine:52|review-release 52 pool-3
verdict-replay:engine:55|review-release 55 pool-3
conflict:engine:53|resolving-release 53 pool-3
plan:engine:54|planning-release 54 pool-3
EOF

echo "T6b: an unreserved feedback abandon with no resumable session releases at once, through its own lane"
rm -f "$RESERVATION"
out=$(handle feedback:game:7 pool-3)
assert_contains "$out" "abandoned on first exit (no resumable session) by pool-3 — claim released" \
    "the first abandon releases"
assert_eq "$(cat "$CLAIM_LOG")" "--repo game amending-release 7 pool-3" "amending-release under --repo game"
assert_contains "$(cat "$FLEET_STATE_DIR/handoff/feedback-game-7.md")" "salvage: none" \
    "a clean worktree hands off with no patch"
[[ ! -f "$FLEET_STATE_DIR/abandoned/feedback-game-7" ]] \
    && ok "no abandon counter left behind" || bad "abandon counter left after the release"

echo "T6c: a dead amend's commits on a detached HEAD are kept on a named branch and handed off"
git -C "$WT" checkout -q --detach
printf 'amend wip\n' > "$WT/amend.txt"
git -C "$WT" add amend.txt
git -C "$WT" -c user.name=t -c user.email=t@t commit -q -m 'amend wip'
orphan_sha=$(git -C "$WT" rev-parse HEAD)
unreached() { git -C "$WT" rev-list --count HEAD --not --branches --remotes | tr -d '\r'; }
assert_eq "$(unreached)" "1" "fixture: HEAD carries a commit no branch or remote reaches"
printf '{"session_id":"S-OTHER","role":"worker","target":"feedback:engine:4012"}\n' \
    > "$FLEET_SESSIONS_DIR/pool-3.session.json"
: > "$CLAIM_LOG"
"$DISPATCHER" --handle-abandoned feedback:engine:3763 pool-3 worker >/dev/null 2>&1 || true
assert_eq "$(cat "$CLAIM_LOG")" "amending-release 3763 pool-3" "a sidecar for another target cannot resume it: released"
handoff=$(cat "$FLEET_STATE_DIR/handoff/feedback-engine-3763.md" 2>&1 || true)
assert_contains "$handoff" "abandoned on first exit (no resumable session)" "handoff names the reason"
assert_contains "$handoff" "- commits (engine): fleet-salvage/feedback-engine-3763-" "handoff names the salvage branch"
assert_contains "$handoff" "at $orphan_sha (" "handoff names the salvaged sha"
assert_eq "$(unreached)" "0" "the salvage branch makes the commit reachable"
assert_eq "$(git -C "$WT" for-each-ref --format='%(objectname)' 'refs/heads/fleet-salvage/' | tr -d '\r')" \
    "$orphan_sha" "the fleet-salvage branch points at the dead HEAD"
[[ ! -f "$FLEET_SESSIONS_DIR/pool-3.session.json" && ! -f "$FLEET_STATE_DIR/abandoned/feedback-engine-3763" ]] \
    && ok "sidecar and abandon counter cleared" || bad "sidecar or counter left after the release"
git -C "$WT" checkout -q claude/42-work

echo "T6d: a pane holding an untracked nested repository salvages and comes out clean"
printf 'edit beside a probe\n' > "$WT/tracked.txt"
printf '\x00\x01\xff\xfe\x00scratch\x00' > "$WT/scratch.bin"
git init -q "$WT/.probe"
mkdir -p "$WT/.probe/sub"
printf 'probe file\n' > "$WT/.probe/sub/f.txt"
out=$(handle review:engine:60 pool-3)
patch=$(ls "$FLEET_STATE_DIR"/salvage/review-engine-60-engine-*.patch 2>/dev/null | head -n 1 || true)
[[ -n "$patch" ]] && grep -q '^+edit beside a probe$' "$patch" \
    && ok "the patch is written despite the nested repository" \
    || bad "salvage patch missing or incomplete: ${patch:-none}"
[[ -n "$patch" ]] && grep -q 'GIT binary patch' "$patch" \
    && ok "the patch carries the untracked binary file" || bad "the binary file is not in the patch"
nested="${patch%.patch}.nested/.probe"
assert_eq "$(cat "$nested/sub/f.txt" 2>&1 || true)" "probe file" "the nested repository moved beside the patch"
[[ -d "$nested/.git" ]] && ok "the nested repository keeps its own .git" || bad "the nested .git was lost"
assert_eq "$(git -C "$WT" status --porcelain | tr -d '\r')" "" "worktree clean after the salvage"
assert_contains "$out" "$nested" "the log names the moved repository"
assert_contains "$(cat "$FLEET_STATE_DIR/handoff/review-engine-60.md")" "$nested" "the handoff names the moved repository"

echo "T6e: a patch that cannot be written is reported, and the worktree and its index are left as they were"
printf 'edit that cannot be captured\n' > "$WT/tracked.txt"
printf 'untracked that cannot be captured\n' > "$WT/loose.txt"
git init -q "$WT/.probe"
mkdir -p "$WT/.probe/sub"
printf 'probe file\n' > "$WT/.probe/sub/f.txt"
pane_before=$(git -C "$WT" status --porcelain=v2 --untracked-files=all | tr -d '\r')
mv "$FLEET_STATE_DIR/salvage" "$TMPROOT/salvage.kept"
: > "$FLEET_STATE_DIR/salvage"
out=$(handle review:engine:61 pool-3)
rm -f "$FLEET_STATE_DIR/salvage"
mv "$TMPROOT/salvage.kept" "$FLEET_STATE_DIR/salvage"
assert_contains "$out" "capture FAILED, left dirty: $WT" "the log names the worktree that was not salvaged"
assert_absent "$out" "nothing dirty" "a failed capture does not read as a clean pane"
assert_contains "$(cat "$FLEET_STATE_DIR/handoff/review-engine-61.md")" \
    "not salvaged, left as it was (the capture failed): $WT" "the handoff names it"
assert_eq "$(cat "$WT/tracked.txt")" "edit that cannot be captured" "the uncaptured edit is still on disk"
assert_eq "$(cat "$WT/.probe/sub/f.txt" 2>&1 || true)" "probe file" "the nested repository is still in the pane"
assert_eq "$(git -C "$WT" status --porcelain=v2 --untracked-files=all | tr -d '\r')" "$pane_before" \
    "status reads as it did before the capture: nothing staged, nothing dropped"
[[ -z "$(ls "$FLEET_STATE_DIR"/salvage/review-engine-61-* 2>/dev/null || true)" ]] \
    && ok "nothing was moved to the salvage directory" || bad "a failed capture left salvage behind"
git -C "$WT" checkout -q -- tracked.txt
rm -rf "$WT/loose.txt" "$WT/.probe"

echo "T6f: a capture that fails with the salvage directory writable moves nothing out of the pane"
# A pass-through git that fails only the capture diff, on PATH for this one
# call: the patch destination is writable, so only the ordering keeps the
# nested repository in the pane.
REAL_GIT=$(command -v git)
mkdir -p "$TMPROOT/diff-down"
printf '#!/usr/bin/env bash\n[[ " $* " == *" diff --binary HEAD "* ]] && exit 128\nexec "%s" "$@"\n' "$REAL_GIT" \
    > "$TMPROOT/diff-down/git"
chmod +x "$TMPROOT/diff-down/git"
printf 'edit under a failing diff\n' > "$WT/tracked.txt"
printf 'loose file\n' > "$WT/loose.txt"
git init -q "$WT/.probe"
mkdir -p "$WT/.probe/sub"
printf 'probe file\n' > "$WT/.probe/sub/f.txt"
pane_before=$(git -C "$WT" status --porcelain=v2 --untracked-files=all | tr -d '\r')
out=$(PATH="$TMPROOT/diff-down:$PATH" handle review:engine:62 pool-3)
assert_contains "$out" "capture FAILED, left dirty: $WT" "the failed capture is logged"
assert_eq "$(cat "$WT/.probe/sub/f.txt" 2>&1 || true)" "probe file" "the nested repository is still in the pane"
assert_eq "$(git -C "$WT" status --porcelain=v2 --untracked-files=all | tr -d '\r')" "$pane_before" \
    "status reads as it did before the capture"
[[ -z "$(ls -d "$FLEET_STATE_DIR"/salvage/review-engine-62-* 2>/dev/null || true)" ]] \
    && ok "no patch and no nested directory were left in salvage" || bad "a failed capture left salvage behind"
git -C "$WT" checkout -q -- tracked.txt
rm -rf "$WT/loose.txt" "$WT/.probe"

echo "T6g: a nested repository that cannot move fails the capture and puts back the ones that did"
# A pass-through mv that refuses only the second repository's move into the
# salvage directory: the patch is already on disk and the first repository
# has already moved, so only the rollback keeps the pane as it was.
REAL_MV=$(command -v mv)
mkdir -p "$TMPROOT/mv-down"
printf '#!/usr/bin/env bash\n[[ "${@: -1}" == *.nested/.probe2 ]] && exit 1\nexec "%s" "$@"\n' "$REAL_MV" \
    > "$TMPROOT/mv-down/mv"
chmod +x "$TMPROOT/mv-down/mv"
printf 'edit beside two probes\n' > "$WT/tracked.txt"
printf 'loose file\n' > "$WT/loose.txt"
for probe in .probe .probe2; do
    git init -q "$WT/$probe"
    mkdir -p "$WT/$probe/sub"
    printf '%s file\n' "$probe" > "$WT/$probe/sub/f.txt"
done
pane_before=$(git -C "$WT" status --porcelain=v2 --untracked-files=all | tr -d '\r')
out=$(PATH="$TMPROOT/mv-down:$PATH" handle review:engine:63 pool-3)
assert_contains "$out" "capture FAILED, left dirty: $WT" "the failed move is logged as a failed capture"
assert_absent "$out" "nothing dirty" "a failed move does not read as a clean pane"
assert_contains "$(cat "$FLEET_STATE_DIR/handoff/review-engine-63.md")" \
    "not salvaged, left as it was (the capture failed): $WT" "the handoff names the worktree"
assert_eq "$(cat "$WT/.probe/sub/f.txt" 2>&1 || true)" ".probe file" "the repository that moved is back in the pane"
[[ -d "$WT/.probe/.git" ]] && ok "the returned repository keeps its own .git" || bad "the returned .git was lost"
assert_eq "$(cat "$WT/.probe2/sub/f.txt" 2>&1 || true)" ".probe2 file" "the repository that could not move is still in the pane"
assert_eq "$(cat "$WT/tracked.txt")" "edit beside two probes" "the tracked edit was not reset"
assert_eq "$(git -C "$WT" status --porcelain=v2 --untracked-files=all | tr -d '\r')" "$pane_before" \
    "status reads as it did before the capture"
[[ -z "$(ls -d "$FLEET_STATE_DIR"/salvage/review-engine-63-* 2>/dev/null || true)" ]] \
    && ok "no patch and no nested directory were left in salvage" || bad "a failed move left salvage behind"
git -C "$WT" checkout -q -- tracked.txt
rm -rf "$WT/loose.txt" "$WT/.probe" "$WT/.probe2"

# --- The cleanup pass -----------------------------------------------------------
record() {  # $1 = pane  $2 = target  $3 = optional pid  $4 = optional epoch  $5 = shadow PR  $6 = runtime
    local extra="" pid_extra="" shadow_extra="" runtime_extra="" dispatched_epoch="${4:-$DISPATCHED}"
    [[ -n "$2" ]] && extra=$(printf ',"target":"%s","agent":"pool-3"' "$2")
    [[ -n "${3:-}" ]] && pid_extra=$(printf ',"wrapper_pid":%s' "$3")
    [[ -n "${5:-}" ]] && shadow_extra=$(printf ',"shadow_merged_pr":%s' "$5")
    [[ -n "${6:-}" ]] && runtime_extra=$(printf ',"runtime":"%s"' "$6")
    printf '{"role":"worker","pane":"%%%s","class":"opus","dispatched_at":"x","dispatched_epoch":%s,"claim_marker":1%s%s%s%s}\n' \
        "$1" "$dispatched_epoch" "$pid_extra" "$extra" "$shadow_extra" "$runtime_extra" > "$FLEET_STATE_DIR/dispatch/pane-$1.json"
}
complete() { : > "$GH_LOG"; "$DISPATCHER" --complete-dispatches 2>&1 >/dev/null | tr -d '\r' || true; }
COUNTS_DIR="$FLEET_STATE_DIR/target-dispatch-counts"

echo "T7: finished clears the target's ledgers and counts as productive"
mkdir -p "$COUNTS_DIR" "$FLEET_STATE_DIR/abandoned"
printf '3' > "$COUNTS_DIR/task-engine-42"; printf '1' > "$FLEET_STATE_DIR/abandoned/task-engine-42"
record 1 task:engine:42
out=$(complete)
assert_contains "$out" "outcome=yes, target=task:engine:42, verdict=finished" "logged outcome=yes verdict=finished"
[[ ! -f "$COUNTS_DIR/task-engine-42" && ! -f "$FLEET_STATE_DIR/abandoned/task-engine-42" ]] \
    && ok "dispatch counter and abandonment counter cleared" || bad "a ledger survived the finish"
[[ ! -f "$FLEET_STATE_DIR/dispatch/pane-1.json" ]] && ok "record consumed" || bad "record left"

echo "T7b: a review pane's own unpublished review is handed to a verdict-replay"
HEAD40=$(printf 'a%.0s' {1..40})
journal() { pending_review_json "$2" "$1" > "$FIX/reviews.json"; }  # journal <agent> <head>
REVIEWING='{"name":"fleet:reviewing-mac-pool-3"}'
pull "{\"head\":{\"sha\":\"$HEAD40\"},\"labels\":[]}"
issue "$REVIEWING"; journal pool-3 "$HEAD40"
assert_eq "$(assess review:engine:60 pool-3 "$DISPATCHED")" "handoff" "own current-head journal -> handoff"
assert_eq "$(assess verdict-replay:engine:60 pool-3 "$DISPATCHED")" "abandoned" \
    "a replay that left it standing is judged as any other exit"
assert_eq "$(STUB_REVIEWS_DOWN=1 assess review:engine:60 pool-3 "$DISPATCHED")" "abandoned" \
    "unreadable reviews -> the ordinary verdict"
journal pool-4 "$HEAD40"
assert_eq "$(assess review:engine:60 pool-3 "$DISPATCHED")" "abandoned" "another pane's journal is not ours"
journal pool-3 "$(printf 'b%.0s' {1..40})"
assert_eq "$(assess review:engine:60 pool-3 "$DISPATCHED")" "abandoned" "an old head's journal hands nothing off"
journal pool-3 "$HEAD40"
for key in review-engine-60 verdict-replay-engine-60 review-engine-61; do printf 2 > "$COUNTS_DIR/$key"; done
rm -f "$FLEET_STATE_DIR/triggers/sonnet-reviewer"; : > "$CLAIM_LOG"
echo '{}' > "$FLEET_SESSIONS_DIR/pool-3.session.json"
record 1 review:engine:60
out=$(complete)
assert_contains "$out" "outcome=yes, target=review:engine:60, verdict=handoff" "logged outcome=yes verdict=handoff"
assert_contains "$(cat "$CLAIM_LOG")" "review-release 60 pool-3" "the claim is released"
assert_absent "$(cat "$CLAIM_LOG")" "--require-verdict" "with the plain release"
[[ -f "$FLEET_STATE_DIR/triggers/sonnet-reviewer" ]] && ok "the replay lane is re-armed" || bad "no re-arm"
[[ ! -f "$COUNTS_DIR/review-engine-60" ]] && ok "the review target's ledger is cleared" || bad "ledger kept"
assert_eq "$(cat "$COUNTS_DIR/verdict-replay-engine-60")/$(cat "$COUNTS_DIR/review-engine-61")" "2/2" \
    "no other target's ledger is touched"
[[ ! -e "$FLEET_SESSIONS_DIR/pool-3.session.json" ]] && ok "the session is not resumed" || bad "session kept"
rm -f "$FIX/reviews.json" "$FIX/pull.json" "$COUNTS_DIR"/*-engine-6*; issue ''

echo "T8: declined is an empty exit that writes the decline memory; the dispatch counter stands"
printf '3' > "$COUNTS_DIR/task-engine-42"
comments "[{$BY_OWNER,\"created_at\":\"2026-09-06T17:26:19Z\",\"body\":\"$DECLINE_BODY\"}]"
record 1 task:engine:42 "" "" 900 codex
out=$(complete)
comments '[]'
assert_contains "$out" "outcome=no, target=task:engine:42, verdict=declined" "logged outcome=no verdict=declined"
assert_eq "$(cat "$COUNTS_DIR/task-engine-42")" "3" "dispatch counter kept"
assert_eq "$(sed -n 1p "$FLEET_STATE_DIR/declined/task-engine-42")" "2026-09-06T18:30:00Z" \
    "decline memory line 1 = the issue's post-release updated_at"
assert_eq "$(sed -n 2p "$FLEET_STATE_DIR/declined/task-engine-42")" "declined this iteration: needs a mac host" \
    "decline memory line 2 = the detail"
assert_eq "$(sed -n 3p "$FLEET_STATE_DIR/declined/task-engine-42")" "worker" \
    "decline memory line 3 = the declining role (the memory is role-scoped)"
assert_eq "$(sed -n 4p "$FLEET_STATE_DIR/declined/task-engine-42")" "shadow_merged_pr=900" \
    "decline memory line 4 = the dispatch-snapshotted shadow PR"
assert_eq "$(sed -n 5p "$FLEET_STATE_DIR/declined/task-engine-42")" "runtime=codex" \
    "decline memory records the dispatch runtime after positional shadow metadata"
declined_py=$(FLEET_STATE_DIR="$FLEET_STATE_DIR" python3 -c "
import sys; sys.path.insert(0, sys.argv[1])
import fleet_task_class as f
print(f._declined('task', {'repo': 'engine', 'issue': '#42', 'updatedAt': '2026-09-06T18:30:00Z'}, 'worker'),
      f._declined('task', {'repo': 'engine', 'issue': '#42', 'updatedAt': '2026-09-06T18:30:00Z'}, 'sonnet-reviewer'))
" "$SCRIPT_DIR" 2>/dev/null | tr -d '\r' || true)
assert_eq "$declined_py" "True False" "the resolver reads that memory for the declining role only"

touch -t 202001010000 "$FLEET_STATE_DIR/declined/task-engine-42"
record 1 task:engine:42
complete >/dev/null
assert_eq "$(sed -n 4p "$FLEET_STATE_DIR/declined/task-engine-42")" "shadow_merged_pr=900" \
    "a post-TTL decline with no fresh shadow preserves exact-target evidence"

echo "T8: only an issue objection snapshots the full thread"
printf '%s\n' '{"title":"Title","body":null,"labels":[{"name":"fleet:queued"}],"updated_at":"2026-09-06T18:30:00Z"}' > "$FIX/issue.json"
cat > "$FIX/wait.json" <<'EOF'
[{"node_id":"a","author_association":"OWNER","created_at":"2026-09-06T16:00:00Z","body":"first\r\nline"}]
[{"node_id":"b","author_association":"NONE","created_at":"2026-09-06T17:30:00Z","body":"outside"},
 {"node_id":"c","author_association":"MEMBER","created_at":"2026-09-06T18:30:01Z","body":"later"},
 {"node_id":"d","user":{"type":"Bot"},"created_at":"2026-09-06T18:30:00Z","body":"second page"}]
EOF
complete_decline() {
    comments "[{$BY_OWNER,\"created_at\":\"2026-09-06T17:26:19Z\",\"body\":\"declined: worker/opus @mac-pool-3 $2\"}]"
    record 1 "$1:engine:42" "" "" 900 codex
    complete >/dev/null
}
memory="$FLEET_STATE_DIR/declined/plan-engine-42"
complete_decline plan 'temporary reason'
assert_eq "$(sed -n 2p "$memory")" "declined this iteration: temporary reason" "temporary decline recorded"
assert_absent "$(cat "$GH_LOG")" "comments?per_page" "temporary decline skips the full thread"
assert_absent "$(cat "$memory")" "issue_digest=" "temporary decline has no digest"
complete_decline plan '[objection] reason'
assert_eq "$(grep -cF 'issues/42/comments?per_page=100 --paginate' "$GH_LOG")" 1 "one paginated thread read"
assert_contains "$(sed -n 6p "$memory")" "issue_digest=" "digest follows shadow and runtime"
python3 - "$SCRIPT_DIR" <<'PYTEST' && ok "screened thread matches until the later answer" || bad "snapshot mismatch"
import json, os, sys
from pathlib import Path
sys.path.insert(0, sys.argv[1])
import fleet_decline, fleet_trust
path = Path(os.environ['FLEET_STATE_DIR']) / 'issues/engine/42.json'
path.parent.mkdir(parents=True, exist_ok=True)
issue = dict(number=42, updatedAt='2026-09-06T18:31:00Z', title='Title', body='',
             labels=['fleet:queued', 'fleet:planning-linux-pool-1'],
             comments=[dict(id='a', body='first\nline'), dict(id='d', body='second page')])
fleet_trust.mark_screened(issue)
for expected in (True, False):
    path.write_text(json.dumps(issue), encoding='utf-8')
    if bool(fleet_decline.metadata('plan', issue, 'worker')) != expected:
        sys.exit(1)
    issue['comments'].append(dict(id='c', body='later'))
PYTEST
WAIT_FAILURE=1 complete_decline plan '[objection] reason'
assert_contains "$(cat "$memory")" "[objection] reason" "failed thread still records objection"
assert_absent "$(cat "$memory")" "issue_digest=" "failed thread drops digest"
for kind in task feedback; do
    if [[ "$kind" == task ]]; then marker='[delivered-by #77]'; else marker='[objection]'; fi
    complete_decline "$kind" "$marker reason"
    memory="$FLEET_STATE_DIR/declined/$kind-engine-42"
    assert_contains "$(cat "$memory")" "$marker reason" "$kind recorded"
    assert_absent "$(cat "$memory")" "issue_digest=" "$kind $marker has no digest"
    assert_absent "$(cat "$GH_LOG")" "comments?per_page" "$kind $marker skips the full thread"
done
issue ''; comments '[]'

echo "T8a: a Codex device failure returns the last grant and the next election goes to Claude"
for reason in "RESULT=NO-DISPLAY exit=69" "RuntimeError: No Metal device" "missing Metal device"; do
    printf '5' > "$COUNTS_DIR/task-engine-42"
    comments "[{$BY_OWNER,\"created_at\":\"2026-09-06T17:26:19Z\",\"body\":\"declined: worker/opus @mac-pool-3 $reason\"}]"
    record 1 task:engine:42 "" "" "" codex
    FLEET_RUNTIMES=claude,codex complete >/dev/null
    assert_eq "$(cat "$COUNTS_DIR/task-engine-42")" "4" "$reason: below the park threshold"
    route=$(python3 -c "
import sys; sys.path.insert(0, sys.argv[1])
import fleet_runtime as runtime, fleet_task_class as tasks
env = {'FLEET_RUNTIMES': 'claude,codex', 'FLEET_WORKER_RUNTIME': 'balanced'}
row = {'issue': '#42', 'updatedAt': '2026-09-06T18:30:00Z'}
print(tasks._declined('task', row, 'worker', env=env),
      runtime.route({'tasks_open': [row]}, 'task:engine:42', 'worker', 'opus',
                    'opus', 'high', env, claude_gate='closed')[0])
" "$SCRIPT_DIR" | tr -d '\r')
    assert_eq "$route" "False claude" "$reason: eligible for Claude even across a gate hold"
done
record 1 task:engine:42 "" "" "" codex
FLEET_RUNTIMES=codex complete >/dev/null
assert_absent "$(cat "$FLEET_STATE_DIR/declined/task-engine-42")" "device=unavailable" \
    "a Codex-only host keeps the temporary decline"
assert_eq "$(cat "$COUNTS_DIR/task-engine-42")" "4" "no handback without Claude"
comments '[]'

echo "T8b: noop keeps the target counter; later progress clears it"
NOOP_STREAK="$FLEET_STATE_DIR/empty-streak/worker__opus"
rm -f "$NOOP_STREAK" "$COUNTS_DIR/review-engine-42"
issue ''
comments '[]'
timeline '[{"event":"labeled","created_at":"2026-09-06T17:01:00Z","label":{"name":"fleet:reviewing-mac-pool-3"}},{"event":"unlabeled","created_at":"2026-09-06T17:02:00Z","label":{"name":"fleet:reviewing-mac-pool-3"}}]'
printf '1' > "$COUNTS_DIR/review-engine-42"
record 1 review:engine:42
out=$(complete)
assert_contains "$out" "outcome=no, target=review:engine:42, verdict=noop" \
    "noop is logged as non-productive"
assert_eq "$(cat "$COUNTS_DIR/review-engine-42")" "1" "noop keeps the dispatch counter"
timeline '[{"event":"reviewed","submitted_at":"2026-09-06T18:00:00Z","user":{"login":"jakildev","type":"User"},"author_association":"OWNER"}]'
printf '2' > "$COUNTS_DIR/review-engine-42"
record 1 review:engine:42
out=$(complete)
assert_contains "$out" "outcome=yes, target=review:engine:42, verdict=finished" \
    "review progress is productive"
[[ ! -f "$COUNTS_DIR/review-engine-42" ]] \
    && ok "progress clears the dispatch counter" || bad "progress left the dispatch counter"

echo "T8c: five temporary declines park task, feedback, and review targets with the last reason"
timeline '[{"event":"commented","created_at":"2026-09-06T18:00:00Z","user":{"login":"jakildev","type":"User"},"author_association":"OWNER"}]'
for target_kind in task feedback review; do
    target="$target_kind:engine:42"
    counter="$COUNTS_DIR/${target//:/-}"
    memory="$FLEET_STATE_DIR/declined/${target//:/-}"
    rm -f "$NOOP_STREAK" "$counter" "$memory"
    for n in 1 2 3 4 5; do
        printf '%s' "$n" > "$counter"
        comments "[{$BY_OWNER,\"created_at\":\"2026-09-06T17:26:19Z\",\"body\":\"declined: worker/opus @mac-pool-3 last $target_kind decline\"}]"
        record 1 "$target"
        complete >/dev/null
        assert_contains "$(sed -n 2p "$memory")" "last $target_kind decline" \
            "$target_kind completion $n writes decline memory"
    done
    assert_eq "$(cat "$counter")" "5" "five $target_kind declines leave the target counter at five"
    assert_contains "$(sed -n 2p "$memory")" "last $target_kind decline" \
        "$target_kind memory carries the last reason"
    : > "$GH_LOG"
    assert_eq "$(FLEET_TARGET_DISPATCH_CAP=5 "$DISPATCHER" --claim-target "$target" pool-3)" \
        "dispatch cap reached; parked" "the sixth $target_kind election parks"
    assert_contains "$(cat "$GH_LOG")" "labels --method POST -f labels[]=fleet:needs-human" \
        "$target_kind breaker adds fleet:needs-human"
    assert_contains "$(cat "$GH_LOG")" "Last decline: last $target_kind decline." \
        "$target_kind breaker quotes the last decline reason"
    [[ ! -f "$counter" ]] \
        && ok "$target_kind parking clears the target counter" \
        || bad "$target_kind parking left the target counter"
done
comments '[]'

echo "T9: abandoned folds through the abandonment counter"
rm -f "$FLEET_STATE_DIR/abandoned/task-engine-42"
issue "$CLAIM"
reserve 42
record 1 task:engine:42
out=$(complete)
assert_contains "$out" "retrying once" "first abandonment logged as a retry"
assert_contains "$out" "verdict=abandoned" "verdict logged"
assert_eq "$(cat "$FLEET_STATE_DIR/abandoned/task-engine-42")" "1" "abandonment counter = 1"
rm -f "$RESERVATION"

echo "T10: two task panes exiting in one pass share one PR-list fetch"
record 1 task:engine:42
record 2 task:engine:43
out=$(complete)
assert_eq "$(grep -c '^pr list' "$GH_LOG")" "1" "one gh pr list for two task completions"
assert_eq "$(grep -c '^api repos/jakildev/IrredenEngine/issues/4[23]$' "$GH_LOG")" "2" "each target's own issue fetched"
issue ''

echo "T11: legacy records never consult gh"
record 1 ""
out=$(complete)
assert_eq "$(cat "$GH_LOG")" "" "no target -> no gh call"
assert_absent "$out" "verdict=" "no verdict logged"

echo "T12: a live recorded wrapper PID keeps a shell-reported pane occupied without pgrep"
rm -f "$FLEET_STATE_DIR/empty-streak/worker__opus"
record 1 "" "$$" "$(date +%s)"
out=$(complete)
assert_eq "$out" "" "live wrapper: cleanup emits no completion"
[[ -f "$FLEET_STATE_DIR/dispatch/pane-1.json" ]] \
    && ok "live wrapper: dispatch record retained" || bad "live wrapper: dispatch record consumed"
[[ ! -f "$FLEET_STATE_DIR/empty-streak/worker__opus" ]] \
    && ok "live wrapper: empty-exit streak untouched" || bad "live wrapper: empty-exit streak bumped"

echo "T13: a stale record cannot pin a pane when its PID has been recycled"
record 1 "" "$$"
out=$(complete)
assert_contains "$out" "dispatch for worker on %1 completed" "stale live PID: completion logged"
[[ ! -f "$FLEET_STATE_DIR/dispatch/pane-1.json" ]] \
    && ok "stale live PID: dispatch record consumed" || bad "stale live PID: dispatch record retained"

echo "T14: a dead recorded wrapper PID still completes normally"
record 1 "" "99999999"
out=$(complete)
assert_contains "$out" "dispatch for worker on %1 completed" "dead wrapper: completion logged"
[[ ! -f "$FLEET_STATE_DIR/dispatch/pane-1.json" ]] \
    && ok "dead wrapper: dispatch record consumed" || bad "dead wrapper: dispatch record retained"

# --- Usage-wall exits ------------------------------------------------------------
# The wrap stamps $FLEET_STATE_DIR/rate-limit/<pane>.ts when the stream flagged
# a rejected rate_limit_event. Before that marker existed the same exit read
# `abandoned` through the contract (the 2026-09-11 fold: two 1-second
# launches into the session wall released the claim and wrote a handoff).
RL_DIR="$FLEET_STATE_DIR/rate-limit"; mkdir -p "$RL_DIR"
STREAK="$FLEET_STATE_DIR/empty-streak/worker__opus"
quota_marker() {
    local suffix=""
    [[ "${2:-claude}" == codex ]] && suffix=".codex"
    date +%s > "$RL_DIR/pane-$1${suffix}.ts"
}

echo "T15: a wall exit mid-task hands the grant back and keeps claim + session"
issue "$CLAIM"                                   # label standing: the contract would say abandoned
printf '3' > "$COUNTS_DIR/task-engine-42"
rm -f "$FLEET_STATE_DIR/abandoned/task-engine-42" "$STREAK"
printf '{"session":"abc"}\n' > "$FLEET_SESSIONS_DIR/pool-3.session.json"
printf 'mid-task edit\n' > "$WT/tracked.txt"      # pool-3 is on claude/42-work with a tracked edit
record 1 task:engine:42; : > "$CLAIM_LOG"; quota_marker 1
out=$(complete)
assert_contains "$out" "target=task:engine:42, verdict=quota" "verdict=quota logged"
assert_contains "$out" "usage limit hit by pool-3 mid-task — claim and session kept" "mid-task arm logged"
assert_contains "$out" "resumes when the Claude gate reopens" "a Claude session waits on the Claude gate"
assert_absent "$out" "outcome=" "neither productive nor empty"
assert_absent "$out" "abandoned" "never read through the contract as abandoned"
assert_eq "$(cat "$GH_LOG")" "" "the contract's gh reads are skipped"
assert_eq "$(cat "$CLAIM_LOG")" "" "claim left standing"
assert_eq "$(cat "$COUNTS_DIR/task-engine-42")" "2" "the pre-launch grant is handed back (3 -> 2)"
[[ ! -f "$FLEET_STATE_DIR/abandoned/task-engine-42" ]] && ok "abandon ledger untouched" || bad "abandon ledger bumped"
[[ -f "$FLEET_SESSIONS_DIR/pool-3.session.json" ]] && ok "session sidecar kept for the resume" || bad "sidecar cleared"
[[ ! -f "$STREAK" ]] && ok "empty-exit streak untouched" || bad "empty-exit streak bumped by a provider failure"
[[ ! -f "$FLEET_STATE_DIR/dispatch/pane-1.json" ]] && ok "record consumed" || bad "record left"
git -C "$WT" checkout -q -- tracked.txt

echo "T15b: a Codex wall marker keeps mid-task work and returns its grant"
printf '2' > "$COUNTS_DIR/task-engine-42"
printf '{"session":"codex-abc"}\n' > "$FLEET_SESSIONS_DIR/pool-3.session.json"
printf 'mid-task Codex edit\n' > "$WT/tracked.txt"
record 1 task:engine:42 "" "" "" codex; : > "$CLAIM_LOG"; quota_marker 1 codex
out=$(complete)
assert_contains "$out" "target=task:engine:42, verdict=quota" "Codex marker gives verdict=quota"
assert_contains "$out" "usage limit hit by pool-3 mid-task — claim and session kept" "Codex mid-task claim kept"
assert_contains "$out" "resumes when the Codex gate reopens" "a Codex session waits on the Codex gate"
assert_eq "$(cat "$CLAIM_LOG")" "" "Codex mid-task claim left standing"
assert_eq "$(cat "$COUNTS_DIR/task-engine-42")" "1" "Codex pre-launch grant handed back"
[[ -f "$FLEET_SESSIONS_DIR/pool-3.session.json" ]] && ok "Codex session sidecar kept" || bad "Codex sidecar cleared"
git -C "$WT" checkout -q -- tracked.txt
rm -f "$RL_DIR/pane-1.codex.ts"

echo "T16: a wall exit before any work releases the claim so another provider can take it"
git -C "$WT" checkout -q -b claude/pool-3-scratch      # idle: scratch branch, clean tree
printf '1' > "$COUNTS_DIR/task-engine-42"
record 1 task:engine:42; : > "$CLAIM_LOG"; quota_marker 1
out=$(complete)
assert_contains "$out" "usage limit hit by pool-3 before any work — claim released" "idle arm logged"
assert_contains "$out" "when the Claude gate reopens" "an idle Claude wall names the Claude gate"
assert_eq "$(cat "$CLAIM_LOG")" "release 42" "task claim released (lock, label, reservation)"
[[ ! -f "$COUNTS_DIR/task-engine-42" ]] && ok "a lone grant is cleared outright" || bad "dispatch counter left at $(cat "$COUNTS_DIR/task-engine-42")"
[[ ! -f "$FLEET_SESSIONS_DIR/pool-3.session.json" ]] && ok "sidecar cleared — next launch goes fresh" || bad "sidecar left"
[[ ! -f "$STREAK" ]] && ok "empty-exit streak untouched" || bad "empty-exit streak bumped"

echo "T16b: a Codex wall before work releases the claim and returns its grant"
printf '1' > "$COUNTS_DIR/task-engine-42"
record 1 task:engine:42 "" "" "" codex; : > "$CLAIM_LOG"; quota_marker 1 codex
out=$(complete)
assert_contains "$out" "target=task:engine:42, verdict=quota" "idle Codex marker gives verdict=quota"
assert_contains "$out" "usage limit hit by pool-3 before any work — claim released" "idle Codex claim released"
assert_contains "$out" "when the Codex gate reopens" "an idle Codex wall names the Codex gate"
assert_eq "$(cat "$CLAIM_LOG")" "release 42" "idle Codex task claim released"
[[ ! -f "$COUNTS_DIR/task-engine-42" ]] && ok "idle Codex grant cleared" || bad "idle Codex dispatch counter left"
rm -f "$RL_DIR/pane-1.codex.ts"

echo "T17: a marker older than the dispatch is not this dispatch's verdict"
printf '%s' "$(( DISPATCHED - 60 ))" > "$RL_DIR/pane-1.ts"
record 1 task:engine:42; : > "$CLAIM_LOG"
out=$(complete)
assert_contains "$out" "verdict=abandoned" "the contract runs (label standing -> abandoned)"
assert_absent "$out" "verdict=quota" "stale marker ignored"
rm -f "$FLEET_STATE_DIR/abandoned/task-engine-42" "$RL_DIR/pane-1.ts"

echo "T18: a target-less wall exit skips the streak fold and logs the verdict"
rm -f "$STREAK"
printf '{"role":"worker","pane":"%%1","class":"opus","dispatched_at":"x","dispatched_epoch":%s,"claim_marker":1}\n' \
    "$DISPATCHED" > "$FLEET_STATE_DIR/dispatch/pane-1.json"
quota_marker 1
out=$(complete)
assert_contains "$out" "dispatch for worker on %1 completed (pane returned to shell, verdict=quota)" "verdict=quota, no outcome"
[[ ! -f "$STREAK" ]] && ok "empty-exit streak untouched" || bad "empty-exit streak bumped"
rm -f "$RL_DIR/pane-1.ts"
issue ''

# --- Clean-pane refusals -----------------------------------------------------------
# The wrap writes launch-gate/<worktree> = `<refused|passed> <pid> <epoch>
# [<reason>]` only from a gate that ran. A fresh `refused` is a pane event:
# the grant goes back, the claim is released, the pane is salvaged and its
# consecutive refusals counted; at the limit the pane is parked behind a
# standing alert, which only a fresh `passed` clears.
export FLEET_ALERTS_DIR="$TMPROOT/alerts"
GATE_DIR="$FLEET_STATE_DIR/launch-gate"; mkdir -p "$GATE_DIR"
REFUSALS="$FLEET_STATE_DIR/pane-refusals/pool-3"
ALERT="$FLEET_ALERTS_DIR/dispatch-pane-refused-pool-3"
WPID=4242
FRESH=$(( DISPATCHED + 5 ))
gate() { printf '%s %s %s%s\n' "$1" "$2" "$3" "${4:+ $4}" > "$GATE_DIR/pool-3"; }  # verdict pid epoch [reason]
record_pane() {  # a target-less record naming the pane's worktree; $1 = wrapper pid
    printf '{"role":"worker","pane":"%%1","class":"opus","dispatched_at":"x","dispatched_epoch":%s,"wrapper_pid":%s,"claim_marker":1,"agent":"pool-3"}\n' \
        "$DISPATCHED" "${1:-$WPID}" > "$FLEET_STATE_DIR/dispatch/pane-1.json"
}
refuse() { record_pane; gate refused "$WPID" "$FRESH" "$1"; complete; }  # $1 = reason

echo "T19: a refused launch hands the grant back, releases the claim, and is not an abandon"
issue "$CLAIM"                                   # label standing: the contract would say abandoned
printf '3' > "$COUNTS_DIR/task-engine-42"
rm -f "$FLEET_STATE_DIR/abandoned/task-engine-42" "$STREAK" "$FLEET_STATE_DIR/handoff/task-engine-42.md" \
    "$FLEET_STATE_DIR/triggers/worker" "$FLEET_STATE_DIR"/salvage/refused-pool-3-*.patch
printf '{"session":"abc"}\n' > "$FLEET_SESSIONS_DIR/pool-3.session.json"
printf 'stray\n' > "$WT/tracked.txt"
record 1 task:engine:42 "$WPID"; : > "$CLAIM_LOG"
gate refused "$WPID" "$FRESH" "could not reset to claude/pool-3-scratch"
out=$(complete)
assert_contains "$out" "target=task:engine:42, verdict=refused" "verdict=refused logged"
assert_contains "$out" "launch refused on pool-3 (could not reset to claude/pool-3-scratch)" "the wrapper's reason logged"
assert_absent "$out" "outcome=" "neither productive nor empty"
assert_absent "$out" "abandoned" "never read through the contract as abandoned"
assert_eq "$(cat "$GH_LOG")" "" "the contract's gh reads are skipped"
assert_eq "$(cat "$CLAIM_LOG")" "release 42" "claim released for another pane"
assert_eq "$(cat "$COUNTS_DIR/task-engine-42")" "2" "the pre-launch grant is handed back (3 -> 2)"
[[ ! -f "$FLEET_STATE_DIR/abandoned/task-engine-42" ]] && ok "abandon ledger untouched" || bad "abandon ledger bumped"
[[ ! -f "$STREAK" ]] && ok "empty-exit streak untouched" || bad "empty-exit streak bumped by a pane refusal"
[[ ! -f "$FLEET_STATE_DIR/handoff/task-engine-42.md" ]] && ok "no target handoff" || bad "a target handoff was written"
[[ ! -f "$FLEET_SESSIONS_DIR/pool-3.session.json" ]] && ok "sidecar cleared" || bad "sidecar left"
[[ -f "$FLEET_STATE_DIR/triggers/worker" ]] && ok "role trigger re-armed" || bad "role trigger not re-armed"
[[ ! -e "$GATE_DIR/pool-3" ]] && ok "gate verdict consumed" || bad "gate verdict left"
patch=$(ls "$FLEET_STATE_DIR"/salvage/refused-pool-3-engine-*.patch 2>/dev/null | head -n 1 || true)
[[ -n "$patch" ]] && grep -q '^+stray$' "$patch" && ok "the pane is salvaged to a patch" || bad "salvage patch missing: ${patch:-none}"
assert_eq "$(git -C "$WT" status --porcelain | tr -d '\r')" "" "worktree reset clean after salvage"
assert_eq "$(sed -n 1p "$REFUSALS")" "1" "one refusal counted against the pane"
[[ ! -e "$ALERT" ]] && ok "no alert below the limit" || bad "alert written at refusal 1"

echo "T20: a lone grant is removed; refusal 2 still writes no alert"
printf '1' > "$COUNTS_DIR/task-engine-42"
record 1 task:engine:42 "$WPID"; : > "$CLAIM_LOG"
gate refused "$WPID" "$FRESH" "git status failed"
out=$(complete)
[[ ! -f "$COUNTS_DIR/task-engine-42" ]] && ok "count 1 -> file removed" || bad "dispatch counter left at $(cat "$COUNTS_DIR/task-engine-42")"
assert_eq "$(sed -n 1p "$REFUSALS")" "2" "a changed reason does not reset the count"
[[ ! -e "$ALERT" ]] && ok "no alert at refusal 2" || bad "alert written at refusal 2"

echo "T21: a stale or foreign-pid refusal is not this dispatch's verdict"
for row in "stale|$WPID|$(( DISPATCHED - 60 ))" "foreign pid|4243|$FRESH"; do
    IFS='|' read -r what pid epoch <<< "$row"
    printf '3' > "$COUNTS_DIR/task-engine-42"
    record 1 task:engine:42 "$WPID"; : > "$CLAIM_LOG"
    gate refused "$pid" "$epoch" "git status failed"
    out=$(complete)
    assert_contains "$out" "verdict=abandoned" "$what: the contract runs (label standing -> abandoned)"
    assert_absent "$out" "verdict=refused" "$what: not folded as a refusal"
    [[ ! -e "$GATE_DIR/pool-3" ]] && ok "$what: verdict consumed anyway" || bad "$what: verdict left"
    assert_eq "$(sed -n 1p "$REFUSALS")" "2" "$what: the pane count is untouched"
    rm -f "$FLEET_STATE_DIR/abandoned/task-engine-42" "$FLEET_STATE_DIR/handoff/task-engine-42.md"
done
issue ''

echo "T22: refusal N parks the pane behind one loud line and a standing alert"
rm -f "$STREAK"
out=$(refuse "tracked modifications survived the reset")
assert_contains "$out" "dispatch for worker on %1 completed (pane returned to shell, verdict=refused)" \
    "a target-less refusal folds as refused"
assert_eq "$(sed -n 1p "$REFUSALS")" "3" "refusal 3 counted"
assert_contains "$out" "PANE PARKED: pool-3 refused 3 consecutive launches" "loud line at the limit"
alert=$(cat "$ALERT" 2>/dev/null || true)
assert_contains "$alert" "pane=pool-3" "alert names the pane"
assert_contains "$alert" "error=tracked modifications survived the reset" "alert carries the latest reason"
assert_contains "$alert" "refusals=3" "alert carries the count"
assert_contains "$alert" "remedy=fix the worktree, then rm $REFUSALS" "alert names the count file to delete"
assert_eq "$(wc -l < "$ALERT" | tr -d ' ')" "1" "alert is one line"
[[ ! -f "$STREAK" ]] && ok "empty-exit streak untouched" || bad "empty-exit streak bumped"
out=$(refuse "git status failed")
assert_absent "$out" "PANE PARKED" "a later refusal logs no second loud line"
assert_contains "$(cat "$ALERT")" "refusals=4" "the alert is rewritten"

echo "T23: a completion without a fresh passed verdict leaves the park standing"
for row in "no verdict||" "stale passed|$WPID|$(( DISPATCHED - 60 ))" "foreign-pid passed|4243|$FRESH"; do
    IFS='|' read -r what pid epoch <<< "$row"
    record_pane
    [[ -n "$pid" ]] && gate passed "$pid" "$epoch"
    complete >/dev/null
    assert_eq "$(sed -n 1p "$REFUSALS" 2>/dev/null)" "4" "$what: count stands"
    [[ -f "$ALERT" ]] && ok "$what: alert stands" || bad "$what: alert cleared"
done
rm -f "$STREAK"

echo "T24: a fresh passed verdict clears the count and the alert"
record_pane; gate passed "$WPID" "$FRESH"
complete >/dev/null
[[ ! -e "$REFUSALS" && ! -e "$ALERT" ]] && ok "count and alert cleared" || bad "count or alert survived a passed launch"
[[ ! -e "$GATE_DIR/pool-3" ]] && ok "passed verdict consumed" || bad "passed verdict left"

echo "T25: a usage wall after a passed gate is quota, and still clears the park"
refuse "git status failed" >/dev/null; refuse "git status failed" >/dev/null; refuse "git status failed" >/dev/null
[[ -f "$ALERT" ]] && ok "fixture: the pane is parked" || bad "fixture: no alert after three refusals"
record_pane; gate passed "$WPID" "$FRESH"; quota_marker 1
out=$(complete)
assert_contains "$out" "verdict=quota" "the wall is the verdict"
[[ ! -e "$REFUSALS" && ! -e "$ALERT" ]] && ok "count and alert cleared" || bad "count or alert survived"
rm -f "$RL_DIR/pane-1.ts"

echo "T26: a usage wall outranks a refused verdict"
record_pane; gate refused "$WPID" "$FRESH" "git status failed"; quota_marker 1
out=$(complete)
assert_contains "$out" "verdict=quota" "the wall is the verdict"
[[ ! -e "$REFUSALS" ]] && ok "no refusal counted" || bad "a refusal was counted under a usage wall"
rm -f "$RL_DIR/pane-1.ts"

rm -f "$COUNTS_DIR/review-engine-42"
echo "[]" > "$FIX/wait.json"
jq -cn --arg date "$(date -u +%FT%TZ)" '[{id:1,user:{login:"jakildev"},created_at:$date,body:"declined: sonnet-reviewer/sonnet @mac-pool-2 [wait-head aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa] hold\nfleet-wait [\"review:engine:42\",[]]"}]' > "$FIX/racing.json"
echo '{"state":"open","labels":[{"name":"fleet:reviewing-mac-pool-3"}],"head":{"sha":"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"}}' > "$FIX/pull.json"
echo '{"candidate_prs":[{"number":42},{"number":43}]}' > "$FLEET_STATE_DIR/projections/sonnet-reviewer.json"
: > "$CLAIM_LOG"
assign_review() { "$DISPATCHER" --assign sonnet-reviewer pool-3 2>/dev/null; }
assert_eq "$(assign_review)" "target=review:engine:43" "under-claim wait skips to next target"
assert_contains "$(cat "$CLAIM_LOG")" "review-release 42 pool-3" "wait released the acquired claim"
: > "$CLAIM_LOG"
assert_eq "$(WAIT_FAILURE=1 assign_review)" "target=" "unreadable thread halts walk"
assert_contains "$(cat "$CLAIM_LOG")" "review-release 42 pool-3" "read failure releases claim"
[[ ! -e "$COUNTS_DIR/review-engine-42" ]] && ok "no charge on either skip" || bad "charged skip"
echo '{"state":"open","labels":[{"name":"fleet:reviewing-mac-pool-3"}],"head":{"sha":"bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb"}}' > "$FIX/pull.json"
assert_eq "$(assign_review)" "target=review:engine:42" "moved head immediately offered"

echo "T27: a wait skip lasts exactly one projection generation"
export FLEET_STATE_DIR="$TMPROOT/wait-state"
mkdir -p "$FLEET_STATE_DIR"/{triggers,projections,dispatch}
echo '{"candidate_prs":[{"number":42}]}' > "$FLEET_STATE_DIR/projections/sonnet-reviewer.json"
mv "$FIX/pull.json" "$FIX/moved.json"
pull '{"state":"open","labels":[{"name":"fleet:reviewing-mac-pool-3"}],"head":{"sha":"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"}}'
: > "$CLAIM_LOG"
cat > "$STUB_BIN/tmux" <<'EOF'
#!/usr/bin/env bash
case "$*" in
    list-panes*) printf '%%1|pool|zsh\n' ;;
    *pane_current_path*) echo "$FLEET_ENGINE_ROOT/.claude/worktrees/pool-3" ;;
    *pane_pid*) echo 1 ;;
esac
EOF
cat > "$FIX/tick" <<'EOF'
#!/usr/bin/env bash
set -eu
echo "tick $1" >> "$CLAIM_LOG"
: > "$FLEET_STATE_DIR/triggers/sonnet-reviewer"
case "$1" in
    2) mv "$FIX/moved.json" "$FIX/pull.json" ;;
    3)
        # A fresh scout publication can have identical contents.
        slice="$FLEET_STATE_DIR/projections/sonnet-reviewer.json"
        cp "$slice" "$slice.next"
        mv "$slice.next" "$slice" ;;
esac
EOF
chmod +x "$FIX/tick"
FLEET_DISPATCHER_TEST_TICK_HOOK="$FIX/tick" "$DISPATCHER" --dispatch-role sonnet-reviewer 3
assert_eq "$(grep -E '^(tick |review-(claim|release) 42 )' "$CLAIM_LOG")" \
    $'tick 1\nreview-claim 42 pool-3\nreview-release 42 pool-3\ntick 2\ntick 3\nreview-claim 42 pool-3' \
    "same slice skips the claim and the replacement retries immediately"
assert_eq "$(jq -r .target "$FLEET_STATE_DIR/dispatch/pane-1.json" | tr -d '\r')" \
    "review:engine:42" "first fresh slice launches the waiting review"

summarize "fleet-dispatcher completion-contract tests"
