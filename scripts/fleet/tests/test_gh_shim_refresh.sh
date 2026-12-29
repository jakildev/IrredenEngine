#!/usr/bin/env bash
# Tests for scripts/fleet/gh — the fleet shim that re-mints a stale `ghs_`
# installation token per call and exec's the real gh.
#
# fleet-gh-token and the "real" gh are PATH stubs: the real-gh stub prints the
# GH_TOKEN it sees (or "<unset>"), its argv, and the PATH it was handed, so each
# case asserts what the real binary would have authenticated with.
#
# Covers: stale ghs_ refreshed; operator PAT untouched; empty/unset GH_TOKEN left
# alone even when a token is mintable (keychain-auth callers stay on the user
# pool); empty or failing mint keeps the incoming token; FLEET_GH_SHIM=0 bypass;
# no recursion when the shim dir is first on PATH (direct, symlink-installed,
# and trailing-slash spellings); argv/PATH/exit code pass-through; the
# accounting launcher ahead of the shim on PATH is never taken for the real gh
# (exported and sibling spellings); a dispatched session of either runtime
# neither sets nor removes human:hold or human:baseline-raise, through the shim,
# the Python launcher or the REST fallback, while the owner's shell and other
# labels are untouched.

set -euo pipefail

SCRIPT_DIR=$(cd "$(dirname "$0")/.." && pwd)
source "$(dirname "$0")/lib_preflight.sh"
SHIM="$SCRIPT_DIR/gh"
[[ -x "$SHIM" ]] || { echo "SKIP: gh shim not found at $SHIM" >&2; exit 3; }

source "$(dirname "$0")/lib_assert.sh"

TMPROOT=$(mktemp -d)
cleanup() { [[ -n "$TMPROOT" && -d "$TMPROOT" ]] && rm -rf "$TMPROOT"; }
trap cleanup EXIT

STUBS="$TMPROOT/stubs"      # fleet-gh-token stub
REAL="$TMPROOT/real"        # the "real" gh
INSTALLED="$TMPROOT/home/bin"  # where install.sh would symlink the shim
mkdir -p "$STUBS" "$REAL" "$INSTALLED"

# Mint stub: prints $GHT_STUB_OUT, exits $GHT_STUB_RC, counts calls.
cat > "$STUBS/fleet-gh-token" <<'SH'
#!/usr/bin/env bash
echo x >> "$GHT_STUB_CALLS"
[[ -n "${GHT_STUB_OUT:-}" ]] && printf '%s\n' "$GHT_STUB_OUT"
exit "${GHT_STUB_RC:-0}"
SH
cat > "$REAL/gh" <<'SH'
#!/usr/bin/env bash
echo x >> "$GH_REAL_CALLS"
echo "token=${GH_TOKEN-<unset>}"
echo "argv=$*"
echo "path=$PATH"
if [[ -n "${GH_REAL_STDIN:-}" ]]; then echo "stdin=$(cat)"; fi
exit "${GH_REAL_RC:-0}"
SH
chmod +x "$STUBS/fleet-gh-token" "$REAL/gh"
ln -s "$SHIM" "$INSTALLED/gh"

export GHT_STUB_CALLS="$TMPROOT/ght.calls"
export GH_REAL_CALLS="$TMPROOT/real.calls"
: > "$GHT_STUB_CALLS"; : > "$GH_REAL_CALLS"
base_path="/usr/bin:/bin"

# A fleet pane exports the live accounting environment; none of it may reach
# the shim under test.
ACCT_SCRUB=(-u FLEET_GH_ACCOUNTING -u FLEET_GH_REAL -u FLEET_GH_LAUNCHER -u FLEET_GH_PYTHON
            -u FLEET_GH_EVENT_ROOT -u FLEET_GH_ACTOR -u FLEET_GH_LAUNCH_DEPTH)

# run_shim <shim-dir-spelling> [VAR=val ...] -- <gh args> : runs the shim as
# `gh` resolved through PATH = <shim dir>:$STUBS:$REAL:base, with exactly the
# given env additions on top of a scrubbed GH_TOKEN/FLEET_GH_SHIM.
run_shim() {
    local shimdir="$1"; shift
    local -a envs=()
    while [[ "$1" != "--" ]]; do envs+=("$1"); shift; done
    shift
    env -u GH_TOKEN -u FLEET_GH_SHIM "${ACCT_SCRUB[@]}" ${envs[@]+"${envs[@]}"} \
        PATH="$shimdir:$STUBS:$REAL:$base_path" gh "$@"
}

token_seen() { sed -n 's/^token=//p' <<<"$1"; }

echo "T1: stale ghs_ token is replaced by the freshly minted one"
out=$(run_shim "$INSTALLED" GH_TOKEN=ghs_old GHT_STUB_OUT=ghs_new -- api user)
assert_eq "$(token_seen "$out")" "ghs_new" "real gh sees ghs_new, not ghs_old"
assert_contains "$out" "argv=api user" "argv passed through verbatim"

echo "T2: an operator PAT is never overridden"
for pat in ghp_operator github_pat_abc; do
    out=$(run_shim "$INSTALLED" GH_TOKEN="$pat" GHT_STUB_OUT=ghs_new -- api user)
    assert_eq "$(token_seen "$out")" "$pat" "$pat passes through untouched"
done

echo "T3: empty/unset GH_TOKEN stays keychain auth even with a mintable token"
out=$(run_shim "$INSTALLED" GHT_STUB_OUT=ghs_new -- api user)
assert_eq "$(token_seen "$out")" "<unset>" "unset GH_TOKEN stays unset"
out=$(run_shim "$INSTALLED" GH_TOKEN= GHT_STUB_OUT=ghs_new -- api user)
assert_eq "$(token_seen "$out")" "" "empty GH_TOKEN stays empty (not replaced)"

echo "T4: an empty or failing mint keeps the incoming token (never writes empty)"
out=$(run_shim "$INSTALLED" GH_TOKEN=ghs_old -- api user)
assert_eq "$(token_seen "$out")" "ghs_old" "mint prints nothing -> ghs_old kept"
out=$(run_shim "$INSTALLED" GH_TOKEN=ghs_old GHT_STUB_OUT=ghs_new GHT_STUB_RC=1 -- api user)
assert_eq "$(token_seen "$out")" "ghs_new" "mint prints then exits 1 -> printed value used"
out=$(run_shim "$INSTALLED" GH_TOKEN=ghs_old GHT_STUB_RC=1 -- api user)
assert_eq "$(token_seen "$out")" "ghs_old" "mint fails silently -> ghs_old kept"

echo "T5: FLEET_GH_SHIM=0 bypasses the refresh"
: > "$GHT_STUB_CALLS"
out=$(run_shim "$INSTALLED" GH_TOKEN=ghs_old GHT_STUB_OUT=ghs_new FLEET_GH_SHIM=0 -- api user)
assert_eq "$(token_seen "$out")" "ghs_old" "bypass leaves ghs_old"
assert_eq "$(wc -l < "$GHT_STUB_CALLS" | tr -d ' ')" "0" "bypass never calls fleet-gh-token"

echo "T6: no recursion — real gh runs exactly once, whichever way the shim is reached"
for spelling in "$INSTALLED" "$INSTALLED/"; do
    : > "$GH_REAL_CALLS"
    out=$(run_shim "$spelling" GH_TOKEN=ghs_old GHT_STUB_OUT=ghs_new -- version)
    assert_eq "$(wc -l < "$GH_REAL_CALLS" | tr -d ' ')" "1" "real gh ran once via PATH entry '$spelling'"
    assert_eq "$(token_seen "$out")" "ghs_new" "refresh applied via PATH entry '$spelling'"
done

# Run straight from scripts/fleet/ (no ~/bin symlink): the real gh is found, the
# shim skips itself. The mint stub leads PATH — scripts/fleet/ holds the real
# fleet-gh-token and must never be ahead of it.
: > "$GH_REAL_CALLS"
out=$(env -u GH_TOKEN GH_TOKEN=ghs_old GHT_STUB_OUT=ghs_new PATH="$STUBS:$REAL:$base_path" "$SHIM" version)
assert_eq "$(wc -l < "$GH_REAL_CALLS" | tr -d ' ')" "1" "real gh ran once when the shim is run by repo path"
assert_eq "$(token_seen "$out")" "ghs_new" "refresh applied when the shim is run by repo path"

echo "T7: PATH is passed through unchanged; exit code preserved"
out=$(run_shim "$INSTALLED" GH_TOKEN=ghs_old GHT_STUB_OUT=ghs_new -- version)
assert_contains "$out" "path=$INSTALLED:$STUBS:$REAL:$base_path" "real gh sees the caller's full PATH"
rc=0
run_shim "$INSTALLED" GH_TOKEN=ghp_x GH_REAL_RC=7 -- version >/dev/null || rc=$?
assert_eq "$rc" "7" "real gh's exit code is preserved"

echo "T8: no real gh on PATH -> exit 127 with a diagnostic, no loop"
# A tool-only PATH: /usr/bin holds a real gh on GitHub's Linux runners, so
# base_path cannot stand in for "no gh anywhere". Link just what the shim runs.
TOOLS="$TMPROOT/tools"
mkdir -p "$TOOLS"
for tool in bash realpath python3 tr; do
    tool_path=$(command -v "$tool" || true)
    [[ -n "$tool_path" ]] && ln -s "$tool_path" "$TOOLS/$tool"
done
rc=0
err=$(env -u GH_TOKEN PATH="$INSTALLED:$TOOLS" gh version 2>&1 >/dev/null) || rc=$?
assert_eq "$rc" "127" "missing real gh exits 127"
assert_contains "$err" "no real gh found" "diagnostic names the problem"

echo "T9: the accounting launcher ahead of the shim on PATH is never the real gh"
# The daemon shape: fleet-up prepends gh-accounting-bin/ to PATH and pins this
# shim as the gh the launcher exec's, so the shim is entered by path with the
# launcher as the first `gh` it can see. A launcher stand-in records any call.
FAKE_LAUNCHER_DIR="$TMPROOT/launcher"
mkdir -p "$FAKE_LAUNCHER_DIR"
cat > "$FAKE_LAUNCHER_DIR/gh" <<'SH'
#!/usr/bin/env bash
echo x >> "$GH_LAUNCHER_CALLS"
exit 99
SH
chmod +x "$FAKE_LAUNCHER_DIR/gh"
export GH_LAUNCHER_CALLS="$TMPROOT/launcher.calls"
: > "$GH_LAUNCHER_CALLS"; : > "$GH_REAL_CALLS"
rc=0
out=$(env -u GH_TOKEN -u FLEET_GH_SHIM "${ACCT_SCRUB[@]}" \
        FLEET_GH_LAUNCHER="$FAKE_LAUNCHER_DIR/gh" \
        PATH="$FAKE_LAUNCHER_DIR:$INSTALLED:$STUBS:$REAL:$base_path" \
        "$INSTALLED/gh" pr list) || rc=$?
assert_eq "$rc" "0" "the call succeeds with the exported launcher first on PATH"
assert_contains "$out" "argv=pr list" "the real gh answered"
assert_eq "$(wc -l < "$GH_REAL_CALLS" | tr -d ' ')" "1" "real gh ran exactly once"
assert_eq "$(wc -l < "$GH_LAUNCHER_CALLS" | tr -d ' ')" "0" "the exported launcher was never chosen"

# No FLEET_GH_LAUNCHER at all: the launcher is still recognised as the shim's
# own gh-accounting-bin/ sibling. Were it chosen, the launcher would hand the
# call back to the shim it finds next on PATH, so the run is bounded: the
# failure this guards is a call that never returns.
REPO_LAUNCHER_DIR="$SCRIPT_DIR/gh-accounting-bin"
BOUND_PYTHON="$(command -v python3 || true)"
if [[ -f "$REPO_LAUNCHER_DIR/gh" && -n "$BOUND_PYTHON" ]]; then
    : > "$GH_REAL_CALLS"
    rc=0
    out=$("$BOUND_PYTHON" "$SCRIPT_DIR/timeout-shim.py" 30 \
            env -u GH_TOKEN -u FLEET_GH_SHIM "${ACCT_SCRUB[@]}" \
            PATH="$REPO_LAUNCHER_DIR:$INSTALLED:$STUBS:$REAL:$base_path" \
            "$INSTALLED/gh" pr list 2>&1) || rc=$?
    assert_eq "$rc" "0" "the call succeeds with the repo launcher first on PATH"
    assert_contains "$out" "argv=pr list" "the real gh answered past the sibling launcher"
    assert_eq "$(wc -l < "$GH_REAL_CALLS" | tr -d ' ')" "1" "real gh ran exactly once"
else
    bad "gh-accounting-bin/gh or python3 is missing; the sibling arm is unexercised"
fi

echo "T10: a dispatched session does not write the owner's human:hold or human:baseline-raise label"
# Every call goes through four launchers: the shim, the shim with accounting on
# (a live pane, where it hands the call to the accounting launcher first),
# `fleet_github.py launch` (what the exported gh function runs), and the REST
# fallback. The real gh is
# the stub above, so a call that reaches it is a write that got through.
GUARD_PY=$(command -v python3)
GUARD_DIR="$TMPROOT/guard"
mkdir -p "$GUARD_DIR"
printf '{"labels":["human:hold"]}' > "$GUARD_DIR/add.json"
printf '{"labels":["fleet:has-nits"]}' > "$GUARD_DIR/other.json"
printf '{"body":"text about human:hold"}' > "$GUARD_DIR/body.json"
printf '{"query":"mutation($a:ID!){addLabelsToLabelable(input:{labelableId:$a,labelIds:[\\"L1\\"]}){clientMutationId}}"}' > "$GUARD_DIR/graphql.json"
printf 'human:hold' > "$GUARD_DIR/label.txt"
RAISE=human:baseline-raise
printf '{"labels":["%s"]}' "$RAISE" > "$GUARD_DIR/add-raise.json"
GQL_REMOVE='query=mutation{removeLabelsFromLabelable(input:{labelableId:"x",labelIds:["L1"]}){clientMutationId}}'
GQL_READ='query=query{repository(owner:"o",name:"r"){labels(first:9){nodes{name}}}}'

# guard_run <launcher> <runtime|owner> <stdin-file|-> -- <gh args>: sets RC,
# ERR and REACHED (how many times the real gh ran).
guard_run() {
    local how="$1" who="$2" input="$3"; shift 4
    local -a launch_env=(env -u GH_TOKEN -u FLEET_GH_SHIM -u FLEET_DISPATCH_ID -u FLEET_RUNTIME "${ACCT_SCRUB[@]}"
                         HOME="$TMPROOT/home" PATH="$REAL:$STUBS:$base_path")
    [[ "$who" == owner ]] || launch_env+=(FLEET_DISPATCH_ID=fixture FLEET_RUNTIME="$who")
    [[ "$input" == - ]] && input=/dev/null
    local -a cmd
    case "$how" in
        shell)    cmd=("$SHIM") ;;
        accounted)
            launch_env+=(FLEET_GH_ACCOUNTING=1 FLEET_GH_LAUNCHER="$SCRIPT_DIR/gh-accounting-bin/gh"
                         FLEET_GH_REAL="$SHIM" FLEET_GH_PYTHON="$GUARD_PY" FLEET_GH_EVENT_ROOT="$GUARD_DIR/events")
            cmd=("$SHIM") ;;
        python)   cmd=("$GUARD_PY" "$SCRIPT_DIR/fleet_github.py" launch) ;;
        fallback) cmd=("$GUARD_PY" "$SCRIPT_DIR/fleet_gh_fallback.py" rest --) ;;
    esac
    : > "$GH_REAL_CALLS"
    RC=0
    ERR=$("${launch_env[@]}" "${cmd[@]}" "$@" 2>&1 >/dev/null < "$input") || RC=$?
    REACHED=$(wc -l < "$GH_REAL_CALLS" | tr -d ' ')
}

# refused <input> <what> -- <gh args>: refused before the real gh starts, by
# every launcher and for both runtimes, naming the hold to use instead.
refused() {
    local input="$1" what="$2" how who failed=""; shift 3
    for how in shell accounted python fallback; do
        for who in claude codex; do
            guard_run "$how" "$who" "$input" -- "$@"
            [[ "$RC" != 0 && "$REACHED" == 0 && "$ERR" == *"fleet-merge-hold set"* ]] \
                || failed+=" $how/$who(rc=$RC reached=$REACHED err=${ERR:0:120})"
        done
    done
    assert_eq "$failed" "" "refused: $what"
}
# allowed <input> <what> -- <gh args>: reaches the real gh for both runtimes.
allowed() {
    local input="$1" what="$2" how who failed=""; shift 3
    for how in shell accounted python; do
        for who in claude codex; do
            guard_run "$how" "$who" "$input" -- "$@"
            [[ "$RC" == 0 && "$REACHED" == 1 ]] \
                || failed+=" $how/$who(rc=$RC reached=$REACHED err=${ERR:0:120})"
        done
    done
    assert_eq "$failed" "" "allowed: $what"
}
R=(--repo o/r)
I=repos/o/r/issues/5
refused - "add"                          -- pr edit 5 "${R[@]}" --add-label human:hold
refused - "remove"                       -- issue edit 5 "${R[@]}" --remove-label human:hold
refused - "equals form"                  -- issue edit 5 "${R[@]}" --add-label=human:hold
refused - "a CSV list"                   -- pr edit 5 "${R[@]}" --add-label "fleet:wip,human:hold"
refused - "a quoted CSV list, any case"  -- pr edit 5 "${R[@]}" --add-label 'fleet:wip,"Human:Hold"'
refused - "a repeated flag"              -- pr edit 5 "${R[@]}" --remove-label fleet:wip --remove-label human:hold
refused - "one edit that removes an unrelated label and adds the owner's" \
                                         -- issue edit 5 "${R[@]}" --remove-label fleet:wip --add-label human:hold
refused - "a new issue"                  -- issue create "${R[@]}" --title t --body b --label human:hold
refused - "a new pull request, short flag" -- pr create "${R[@]}" --title t --body b -lhuman:hold
refused - "a flag before the subcommand" -- "${R[@]}" pr edit 5 --add-label human:hold
refused - "deleting the label"           -- label delete human:hold "${R[@]}" --yes
refused - "renaming the label"           -- label edit human:hold "${R[@]}" --name other
refused - "a REST delete"                -- api -X DELETE "$I/labels/human:hold"
refused - "an encoded REST delete"       -- api --method=DELETE "$I/labels/human%3Ahold"
refused - "a twice-encoded REST delete by full URL" \
                                         -- api -XDELETE "https://api.github.com/$I/labels/human%253Ahold"
refused - "a REST delete of the label itself" -- api -X DELETE repos/o/r/labels/human%3Ahold
refused - "a REST rename onto the label" -- api -X PATCH repos/o/r/labels/other -f new_name=human:hold
refused - "a REST add by field"          -- api "$I/labels" -f 'labels[]=human:hold'
refused - "a REST add by field file"     -- api "$I/labels" -F "labels[]=@$GUARD_DIR/label.txt"
refused - "a REST add by input file"     -- api -X POST "$I/labels" --input "$GUARD_DIR/add.json"
refused "$GUARD_DIR/add.json" "a REST add by stdin" -- api -X POST "$I/labels" --input -
refused "$GUARD_DIR/add.json" "a REST issue create by stdin" -- api repos/o/r/issues --input=-
refused - "a bulk replace"               -- api -X PUT "$I/labels" --input "$GUARD_DIR/other.json"
refused - "clearing every label"         -- api -X DELETE "$I/labels"
refused - "an issue edit that replaces the label set" -- api -X PATCH "$I" --input "$GUARD_DIR/other.json"
refused - "a payload that cannot be read" -- api -X POST "$I/labels" --input "$GUARD_DIR/absent.json"
refused - "a GraphQL label mutation by id" -- api graphql --input "$GUARD_DIR/graphql.json"
refused - "a GraphQL label mutation by query field" \
    -- api graphql -f "$GQL_REMOVE"
for url in https://api.github.com/graphql HTTPS://API.GITHUB.COM/graphql/ "https://api.github.com/graphql?a=1#b" \
           https://api.github.com//%67raphql https://ghe.example/api/graphql /graphql "graphql?a=1"; do
    refused - "a GraphQL label mutation by query field to $url" -- api "$url" -f "$GQL_REMOVE"
    refused - "a GraphQL label mutation by input file to $url"  -- api "$url" --input "$GUARD_DIR/graphql.json"
done
refused "$GUARD_DIR/graphql.json" "a GraphQL label mutation by stdin to a full URL" \
    -- api https://api.github.com/graphql --input -

# The owner's permit for a baseline raise lets a merge through as the hold
# keeps one back, so each way of naming a label refuses it too.
refused - "add of the baseline permit"    -- pr edit 5 "${R[@]}" --add-label "$RAISE"
refused - "remove of the baseline permit" -- issue edit 5 "${R[@]}" --remove-label "$RAISE"
refused - "the baseline permit in a quoted CSV list, any case" \
                                         -- pr edit 5 "${R[@]}" --add-label 'fleet:wip,"Human:Baseline-Raise"'
refused - "deleting the baseline permit"  -- label delete "$RAISE" "${R[@]}" --yes
refused - "renaming the baseline permit"  -- label edit "$RAISE" "${R[@]}" --name other
refused - "a REST delete of the baseline permit" -- api -X DELETE "$I/labels/human%3Abaseline-raise"
refused - "a REST rename onto the baseline permit" -- api -X PATCH repos/o/r/labels/other -f "new_name=$RAISE"
refused - "a REST add of the baseline permit by input file" \
                                         -- api -X POST "$I/labels" --input "$GUARD_DIR/add-raise.json"

allowed - "an unrelated label"           -- pr edit 5 "${R[@]}" --add-label fleet:has-nits --remove-label fleet:wip
allowed - "a label that only starts like the baseline permit" \
                                         -- pr edit 5 "${R[@]}" --add-label human:baseline-raise-later
allowed - "a read filtered by the baseline permit" -- pr list "${R[@]}" --label "$RAISE"
allowed - "text that names the label"    -- pr edit 5 "${R[@]}" --body "waits for human:hold"
allowed - "a read filtered by the label" -- pr list "${R[@]}" --label human:hold
allowed - "a REST read of the labels"    -- api "$I/labels"
allowed - "a REST search naming it"      -- api "repos/o/r/issues?labels=human:hold"
allowed - "an unrelated REST delete"     -- api -X DELETE "$I/labels/fleet%3Awip"
allowed - "an unrelated REST add"        -- api -X POST "$I/labels" --input "$GUARD_DIR/other.json"
allowed "$GUARD_DIR/other.json" "an unrelated REST add by stdin" -- api -X POST "$I/labels" --input -
allowed - "an issue body edit"           -- api -X PATCH "$I" --input "$GUARD_DIR/body.json"
allowed - "a GraphQL query of labels"    -- api graphql -f "$GQL_READ"
allowed - "a GraphQL query of labels by full URL" -- api https://api.github.com/graphql -f "$GQL_READ"
allowed - "creating the catalog entry"   -- label create human:hold "${R[@]}" --color ededed

for how in shell accounted python; do
    failed=""
    guard_run "$how" owner - -- pr edit 5 "${R[@]}" --add-label human:hold
    [[ "$RC/$REACHED" == 0/1 ]] || failed+=" add"
    guard_run "$how" owner - -- pr edit 5 "${R[@]}" --add-label "$RAISE"
    [[ "$RC/$REACHED" == 0/1 ]] || failed+=" add-permit"
    guard_run "$how" owner - -- api -X DELETE "$I/labels/human%3Ahold"
    [[ "$RC/$REACHED" == 0/1 ]] || failed+=" delete"
    guard_run "$how" owner - -- api -X PUT "$I/labels" --input "$GUARD_DIR/other.json"
    [[ "$RC/$REACHED" == 0/1 ]] || failed+=" replace"
    assert_eq "$failed" "" "the owner's own $how sets, removes and replaces the label"
done
guard_run fallback claude - -- issue edit 5 "${R[@]}" --add-label fleet:has-nits
assert_absent "$ERR" "fleet-merge-hold" "the REST fallback refuses no unrelated label"
[[ "$REACHED" -gt 0 ]] && ok "the REST fallback goes on to GitHub for an unrelated label" \
    || bad "the REST fallback goes on to GitHub for an unrelated label"

# The check reads a payload before gh does; gh must still get all of it.
for cmd in "$SHIM" "$SCRIPT_DIR/fleet_github.py"; do
    launch=("$cmd"); [[ "$cmd" == *.py ]] && launch=("$GUARD_PY" "$cmd" launch)
    out=$(env -u GH_TOKEN "${ACCT_SCRUB[@]}" FLEET_DISPATCH_ID=fixture GH_REAL_STDIN=1 HOME="$TMPROOT/home" \
            PATH="$REAL:$STUBS:$base_path" "${launch[@]}" api -X POST "$I/labels" --input - < "$GUARD_DIR/other.json")
    assert_contains "$out" "stdin=$(cat "$GUARD_DIR/other.json")" "${cmd##*/}: gh receives the whole stdin payload"
done

summarize "gh shim tests"
