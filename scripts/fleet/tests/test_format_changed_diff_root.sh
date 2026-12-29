#!/usr/bin/env bash
# Tests for the format-changed diff root and diff base, through the configured
# target.
#
# The subjects are cmake/ir_quality_tools.cmake — irreden_add_quality_targets
# and the _irreden_resolve_format_root helper it calls — and the base resolution
# in cmake/run_clang_format_changed.cmake. Like its sibling
# test_format_changed_line_scoping.sh, the subject lives outside scripts/ but
# is reached exclusively through `fleet-build --target format-changed`, and
# this directory holds the only shell-test harness in the repo.
#
# The property these cases lock: on a downstream-creation build, the tree
# format-changed diffs is the CREATION worktree, not the engine tree that owns
# the CMake project. Such a worktree has no CMake presets of its own, so
# ir-build configures it through the enclosing engine with
# -DIRREDEN_USER_PROJECTS=<worktree> — which makes PROJECT_SOURCE_DIR the
# engine while the tree being worked on is the creation's. Keying the git
# queries on the former diffs a repo nobody edited and reports "no diff vs
# origin/master; nothing to format." at exit 0: a clean answer to the wrong
# question, which is indistinguishable from a genuinely clean tree. That
# equivalence is what T2 pins, and why every zero-result line asserted here
# carries an examined-file count.
#
# These cases configure a throwaway `project(... NONE)` root that calls the
# real irreden_add_quality_targets() and then BUILD the real format-changed
# target, so the -DFORMAT_ROOT= / -DQUALITY_FILE_LIST= wiring is exercised as
# written rather than restated here. A NONE project needs no compiler, so the
# configure is cheap and pulls no dependency graph.

set -uo pipefail

SCRIPT_DIR=$(cd "$(dirname "$0")/../../.." && pwd)
QUALITY_TOOLS="$SCRIPT_DIR/cmake/ir_quality_tools.cmake"
CHANGED_SCRIPT="$SCRIPT_DIR/cmake/run_clang_format_changed.cmake"
STYLE_FILE="$SCRIPT_DIR/.clang-format"

for f in "$QUALITY_TOOLS" "$CHANGED_SCRIPT" "$STYLE_FILE"; do
    if [[ ! -f "$f" ]]; then
        echo "SKIP: subject under test not found at $f" >&2
        exit 3  # skip status — run_all.sh must not count this as a pass
    fi
done
for tool in cmake git; do
    if ! command -v "$tool" >/dev/null 2>&1; then
        echo "SKIP: $tool not available" >&2
        exit 0
    fi
done

# shellcheck source=lib_assert.sh
source "$(dirname "$0")/lib_assert.sh"
# shellcheck source=lib_clang_format_pin.sh
source "$(dirname "$0")/lib_clang_format_pin.sh"

# Every arm builds the real target, which refuses any clang-format but the
# pinned one. The exported CLANG_FORMAT_BIN outranks whatever the probe
# configure finds on PATH.
if ! resolve_pinned_clang_format "$SCRIPT_DIR"; then
    echo "SKIP: $CF_SKIP_REASON" >&2
    exit 0
fi

unset FORMAT_DIFF_BASE

TMPROOT=""
cleanup() { [[ -n "$TMPROOT" && -d "$TMPROOT" ]] && rm -rf "$TMPROOT"; }
trap cleanup EXIT
TMPROOT=$(cmake_path "$(mktemp -d)")

ENGINE="$TMPROOT/engine"
CREATION="$TMPROOT/creation"

# The only gh this suite can reach. It accepts the two requests the resolver
# makes and fails anything else, including a name with a character left
# unencoded: the real gh or GitHub would read some of those as syntax. It logs
# and compares names decoded. A pull request list comes from $GH_STUB/response
# when the requested head is the one in $GH_STUB/head, and is empty otherwise. A
# branch comes from $GH_STUB/base when its name is the one in
# $GH_STUB/base-name, and is not found otherwise.
GH_STUB="$TMPROOT/gh-stub"
mkdir -p "$GH_STUB/bin"
cat > "$GH_STUB/bin/gh" <<'STUB'
#!/usr/bin/env bash
export LC_ALL=C
state="${0%/bin/gh}"
unexpected() {
    printf 'unexpected: %s\n' "$*" >> "$state/log"
    echo "gh stub: unexpected request: $*" >&2
    exit 1
}
[[ $# -eq 6 && "${*:1:5}" == "api --hostname github.com --method GET" ]] || unexpected "$@"
branch_path='repos/fixture/topic/git/ref/heads/'
pulls_path='repos/fixture/topic/pulls?state=open&head='
case "$6" in
    "$branch_path"*) route="$branch_path" ;;
    "$pulls_path"*) route="$pulls_path" ;;
    *) unexpected "$@" ;;
esac
encoded="${6#"$route"}"
[[ "$encoded" != *[!A-Za-z0-9._~/%-]* ]] || unexpected "$@"
name=$(printf '%b' "${encoded//%/\\x}")
printf '%s%s\n' "$route" "$name" >> "$state/log"
if [[ "$route" == "$branch_path" ]]; then
    if [[ "$name" == "$(cat "$state/base-name")" ]]; then
        cat "$state/base"
        exit
    fi
    echo '{"message":"Not Found","status":"404"}'
    echo "gh stub: Not Found (HTTP 404)" >&2
    exit 1
fi
if [[ -f "$state/fail" ]]; then
    echo "gh stub: HTTP 502" >&2
    exit 1
fi
if [[ "$name" == "$(cat "$state/head")" ]]; then
    cat "$state/response"
else
    echo '[]'
fi
STUB
chmod +x "$GH_STUB/bin/gh"
export PATH="$GH_STUB/bin:$PATH"

# Misformatted on purpose: whether a run actually reached a file is then
# visible in the file's own text, not only in the run's own status line.
write_source() {
    cat > "$1" <<'EOF'
#include <vector>
// MARKER
int  a( int x ){return x   +1;}
EOF
}

init_repo() {
    local repo="$1"
    git -C "$repo" init -q .
    git -C "$repo" config user.email t@example.com
    git -C "$repo" config user.name test
    git -C "$repo" add -A
    git -C "$repo" commit -qm init
    git -C "$repo" update-ref refs/remotes/origin/master HEAD
}

# A probe engine root: the real cmake/ directory plus the minimal root
# CMakeLists that the tail of the real one does — include the quality tools,
# call irreden_add_quality_targets(). The real root also add_subdirectory()s
# each user project; that is irrelevant here (format-changed never compiles
# anything) and would demand a real target from the creation.
mkdir -p "$ENGINE/engine"
cp -R "$SCRIPT_DIR/cmake" "$ENGINE/cmake"
cp "$STYLE_FILE" "$ENGINE/.clang-format"
cp "$SCRIPT_DIR/requirements-dev.txt" "$ENGINE/requirements-dev.txt"
write_source "$ENGINE/engine/engine_src.cpp"
cat > "$ENGINE/CMakeLists.txt" <<'EOF'
cmake_minimum_required(VERSION 3.20)
project(FormatRootProbe NONE)
set(IRREDEN_USER_PROJECTS "" CACHE STRING "user projects")
include(${PROJECT_SOURCE_DIR}/cmake/ir_quality_tools.cmake)
irreden_add_quality_targets()
EOF
init_repo "$ENGINE"

# A probe creation worktree: its own git repo, its own top-level layout (no
# engine/ or creations/ subtree — that is what makes the engine's named search
# roots useless against it), and the CMakeLists.txt that marks it a real user
# project.
mkdir -p "$CREATION/src"
printf '# probe creation\n' > "$CREATION/CMakeLists.txt"
# clang-format --style=file searches UPWARD from each file, and a throwaway
# tmpdir has no engine checkout above it to find one in. Without this the
# creation arm would silently format against clang-format's LLVM fallback
# while the engine arm used the repo style — two arms, two styles, and any
# assertion comparing them reads as a defect in the code under test.
cp "$STYLE_FILE" "$CREATION/.clang-format"
write_source "$CREATION/src/creation_src.cpp"
init_repo "$CREATION"

# configure <build-dir> [user-project] — echoes the configure output.
configure() {
    local bdir="$1" user_proj="${2:-}"
    cmake -S "$ENGINE" -B "$bdir" -DIRREDEN_USER_PROJECTS="$user_proj" 2>&1
}

run_target() {
    cmake --build "$1" --target format-changed 2>&1
}

# The edit each case makes: replaces the MARKER comment with a misformatted
# line. The edited line itself has to be misformatted for a reformat to be
# observable at all — format-changed is scoped to CHANGED lines, so editing
# an already-clean line correctly leaves the file's other drift alone
# and would make a "file is now clean" assertion vacuously red.
# The repo style wraps the body, so the edited line becomes several — assert
# on its head rather than the whole reformatted statement.
EDIT_RAW='int  z( int x ){return x   +9;}'
EDIT_FORMATTED='int z(int x) {'

edit_marker() {
    sed -i.bak "s|// MARKER|$EDIT_RAW|" "$1" && rm -f "$1.bak"
}

assert_edit_formatted() {
    assert_contains "$(cat "$1")" "$EDIT_FORMATTED" "$2"
}

assert_edit_untouched() {
    assert_contains "$(cat "$1")" "$EDIT_RAW" "$2"
}

restore() { git -C "$1" checkout -q -- .; }

BUILD_WITH="$TMPROOT/build-creation"
BUILD_ENGINE_ONLY="$TMPROOT/build-engine"

echo "T0: a creation-attached configure announces the creation as the diff root"
CONF=$(configure "$BUILD_WITH" "$CREATION")
assert_contains "$CONF" "format-changed diff root: $CREATION" \
    "configure names the user project as the format-changed diff root"

echo ""
echo "T1: a dirty creation worktree is what format-changed diffs (the defect)"
edit_marker "$CREATION/src/creation_src.cpp"
OUT=$(run_target "$BUILD_WITH")
# An engine-rooted run answers "nothing to format" here while the creation's
# edit stands, so the absence assert is what separates a run that looked at
# the wrong tree from a genuinely clean one.
assert_absent "$OUT" "nothing to format" \
    "does not report the creation's changes as nothing to format"
assert_contains "$OUT" "formatted 1 file(s)" \
    "reports a positive formatted count for the creation's changed file"
assert_contains "$OUT" "matches the pin in $ENGINE/requirements-dev.txt" \
    "the formatter is checked against the ENGINE's pin, not the creation tree"
assert_edit_formatted "$CREATION/src/creation_src.cpp" \
    "the creation's changed line is actually reformatted"
# ...and the rewrite stays line-scoped, as the engine-rooted path always was.
assert_contains "$(cat "$CREATION/src/creation_src.cpp")" 'int  a( int x ){return x   +1;}' \
    "the creation file's untouched drift line is left alone"

echo ""
echo "T2: a clean creation with a dirty ENGINE does not cross-report"
restore "$CREATION"
edit_marker "$ENGINE/engine/engine_src.cpp"
OUT=$(run_target "$BUILD_WITH")
assert_contains "$OUT" "no diff vs" "reports no diff for the clean creation tree"
assert_contains "$OUT" "0 changed file(s) examined" \
    "the clean result states its examined count, so it is not a bare 'clean'"
assert_contains "$OUT" "$CREATION" "the no-diff line names the creation root, not the engine"
assert_edit_untouched "$ENGINE/engine/engine_src.cpp" \
    "the dirty engine file is left untouched by the creation-rooted run"

echo ""
echo "T3: an engine-rooted build still formats the engine (old behavior preserved)"
# The engine file is still dirty from T2 — that is this case's input.
configure "$BUILD_ENGINE_ONLY" >/dev/null
OUT=$(run_target "$BUILD_ENGINE_ONLY")
assert_absent "$OUT" "nothing to format" "engine-rooted run sees the engine's own diff"
assert_edit_formatted "$ENGINE/engine/engine_src.cpp" \
    "the engine's changed line is reformatted"
assert_eq "$(git -C "$CREATION" status --porcelain)" "" \
    "the creation tree (restored in T2) is not disturbed by the engine-rooted run"

case "$(uname -s)" in
    MINGW*|MSYS*|CYGWIN*)
        # CMake launches gh through CreateProcess, which cannot run an
        # extensionless bash stub.
        echo "SKIP: T4+ pull request arms — CMake cannot launch a bash stub on native Windows" >&2
        summarize "format-changed diff root and base"
        exit
        ;;
esac

# A creation worktree with a GitHub origin that also carries what the standalone
# entry point needs, so both routes can run on one tree. The engine above has no
# origin, so a base resolved there would never reach the stub.
TOPIC="$TMPROOT/topic"
TOPIC_SRC="$TOPIC/engine/topic.cpp"
DRIFT_LINE='int  a( int x ){return x   +1;}'
mkdir -p "$TOPIC/engine"
cp -R "$SCRIPT_DIR/cmake" "$TOPIC/cmake"
cp "$STYLE_FILE" "$TOPIC/.clang-format"
cp "$SCRIPT_DIR/requirements-dev.txt" "$TOPIC/requirements-dev.txt"
printf '# probe creation\n' > "$TOPIC/CMakeLists.txt"
write_source "$TOPIC_SRC"
init_repo "$TOPIC"
git -C "$TOPIC" remote add origin git@github.com:fixture/topic.git

commit_all() {
    git -C "$TOPIC" add -A
    git -C "$TOPIC" commit -qm "$1"
}
tip() { git -C "$TOPIC" rev-parse "${1:-HEAD}"; }

git -C "$TOPIC" checkout -q -b parent
write_source "$TOPIC/engine/parent_own.cpp"
commit_all "parent's own work"
git -C "$TOPIC" update-ref refs/remotes/origin/parent HEAD
PARENT_AT_PUSH=$(tip)

git -C "$TOPIC" checkout -q -b topic
edit_marker "$TOPIC_SRC"
commit_all "topic hunk"
git -C "$TOPIC" update-ref refs/remotes/origin/topic HEAD
git -C "$TOPIC" branch -q --set-upstream-to=origin/topic
TOPIC_PUSHED=$(tip)

# pr_json <number> <base-ref> <base-sha> [<head-repo>] — headed by $HEAD_NAME.
HEAD_NAME=topic
json_text() { printf '%s' "${1//\"/\\\"}"; }
pr_json() {
    printf '{"number":%s,"body":"a; b","head":{"ref":"%s","repo":{"full_name":"%s"}},"base":{"ref":"%s","sha":"%s"}}' \
        "$1" "$(json_text "$HEAD_NAME")" "${4:-fixture/topic}" "$(json_text "$2")" "$3"
}
# answer [<pr-json>...] — what GitHub returns for head=fixture:$HEAD_NAME.
answer() {
    local IFS=,
    printf '[%s]\n' "$*" > "$GH_STUB/response"
    printf 'fixture:%s' "$HEAD_NAME" > "$GH_STUB/head"
    rm -f "$GH_STUB/log" "$GH_STUB/fail"
}
# base_at <name> <sha> [<answered-name>] — where GitHub has the base branch now.
base_at() {
    printf '%s' "$1" > "$GH_STUB/base-name"
    printf '{"ref":"refs/heads/%s","object":{"sha":"%s","type":"commit"}}\n' "$(json_text "${3:-$1}")" "$2" \
        > "$GH_STUB/base"
}
lookups() { cat "$GH_STUB/log" 2>/dev/null; }

# Output with CMake's message wrapping undone.
flat() { printf '%s' "$1" | tr -s ' \n' ' '; }

# assert_only_topic_formatted <msg-prefix>
assert_only_topic_formatted() {
    assert_eq "$(git -C "$TOPIC" status --porcelain)" " M engine/topic.cpp" \
        "$1: only the topic file is rewritten"
    assert_edit_formatted "$TOPIC_SRC" "$1: the branch's pushed hunk is formatted"
    assert_contains "$(cat "$TOPIC_SRC")" "$DRIFT_LINE" \
        "$1: the drift beside it is left alone"
}

BUILD_TOPIC="$TMPROOT/build-topic"
configure "$BUILD_TOPIC" "$TOPIC" >/dev/null

echo ""
echo "T4: a pushed branch is diffed against its pull request's base, not itself"
answer "$(pr_json 7 parent "$PARENT_AT_PUSH")"
base_at parent "$PARENT_AT_PUSH"
OUT=$(run_target "$BUILD_TOPIC")
assert_eq "$?" "0" "the target succeeds"
assert_only_topic_formatted "before rebase"
assert_contains "$(flat "$OUT")" \
    "vs parent (base of pull request #7, from ${PARENT_AT_PUSH:0:12})" \
    "the summary names the base and how it was chosen"
restore "$TOPIC"

echo ""
echo "T5: after a rebase onto a base that gained 50 files, only the branch's lines"
git -C "$TOPIC" checkout -q parent
for i in $(seq 1 50); do write_source "$TOPIC/engine/landed_$i.cpp"; done
commit_all "50 files land on the parent"
git -C "$TOPIC" update-ref refs/remotes/origin/parent HEAD
PARENT_NOW=$(tip)
git -C "$TOPIC" checkout -q topic
git -C "$TOPIC" rebase -q origin/parent
assert_eq "$(tip refs/remotes/origin/topic)" "$TOPIC_PUSHED" \
    "control: the rebase is not pushed"
base_at parent "$PARENT_NOW"

echo " T5a: GitHub still reports an older base commit"
answer "$(pr_json 7 parent "$PARENT_AT_PUSH")"
OUT=$(run_target "$BUILD_TOPIC")
assert_only_topic_formatted "stale reported commit"
assert_contains "$(flat "$OUT")" "from ${PARENT_NOW:0:12})" \
    "the fork point is on the base branch as GitHub has it now"
restore "$TOPIC"

echo " T5b: the local base ref is the stale side"
git -C "$TOPIC" update-ref refs/remotes/origin/parent "$PARENT_AT_PUSH"
answer "$(pr_json 7 parent "$PARENT_NOW")"
run_target "$BUILD_TOPIC" >/dev/null
assert_only_topic_formatted "stale base ref"
CONFIGURED_DIFF=$(git -C "$TOPIC" diff)
restore "$TOPIC"
git -C "$TOPIC" update-ref refs/remotes/origin/parent "$PARENT_NOW"

echo " T5c: the standalone entry point, given that commit, rewrites the same hunks"
run_standalone() {
    cmake -DPROJECT_ROOT="$TOPIC" "$@" \
        -P "$TOPIC/cmake/run_clang_format_changed_standalone.cmake" 2>&1
}
rm -f "$GH_STUB/log"
OUT=$(FORMAT_DIFF_BASE=no-such-ref run_standalone -DFORMAT_DIFF_BASE="$PARENT_NOW")
assert_eq "$?" "0" "-D wins over the environment variable"
assert_eq "$(git -C "$TOPIC" diff)" "$CONFIGURED_DIFF" \
    "the two routes produce the same rewrite"
assert_contains "$(flat "$OUT")" "vs $PARENT_NOW (override, from" "reports the override"
assert_eq "$(lookups)" "" "no pull request lookup"
restore "$TOPIC"

echo ""
echo "T6: the environment override reaches the configured target"
answer "$(pr_json 7 parent "$PARENT_AT_PUSH")"
OUT=$(FORMAT_DIFF_BASE=master run_target "$BUILD_TOPIC")
assert_contains "$(flat "$OUT")" "vs master (override, from" "reports the override"
assert_contains "$(git -C "$TOPIC" status --porcelain)" "engine/parent_own.cpp" \
    "the override, not the pull request, sets the range"
assert_eq "$(lookups)" "" "no pull request lookup"
restore "$TOPIC"
OUT=$(FORMAT_DIFF_BASE=HEAD run_target "$BUILD_TOPIC")
assert_contains "$(flat "$OUT")" "no diff vs HEAD (override, from" \
    "a clean run names its base too"

echo ""
echo "T6b: a rewritten parent replaces the one the branch was built on"
TOPIC_ON_OLD_PARENT=$(tip topic)
git -C "$TOPIC" checkout -q --detach master
write_source "$TOPIC/engine/parent_rewritten.cpp"
commit_all "the parent's work, rewritten"
PARENT_REWRITTEN=$(tip)
git -C "$TOPIC" checkout -q topic
base_at parent "$PARENT_REWRITTEN"
PR_FILES=$(git -C "$TOPIC" diff --name-only "$PARENT_REWRITTEN...topic")
assert_contains "$PR_FILES" "engine/parent_own.cpp" \
    "control: the pull request now shows the old parent's files"
# Which local source is stale: origin/parent alone, or the reported commit too.
for reported in "$PARENT_REWRITTEN" "$PARENT_NOW"; do
    answer "$(pr_json 7 parent "$reported")"
    OUT=$(run_target "$BUILD_TOPIC")
    assert_eq "$(git -C "$TOPIC" diff --name-only)" "$PR_FILES" \
        "reported ${reported:0:12}: every file in the pull request is formatted"
    assert_contains "$(flat "$OUT")" "from $(tip master | cut -c1-12))" \
        "reported ${reported:0:12}: measured from the fork off the new parent"
    restore "$TOPIC"
done
git -C "$TOPIC" rebase -q --onto "$PARENT_REWRITTEN" "$PARENT_NOW" topic
run_target "$BUILD_TOPIC" >/dev/null
assert_only_topic_formatted "restacked on the rewritten parent, not yet pushed"
restore "$TOPIC"
git -C "$TOPIC" reset -q --hard "$TOPIC_ON_OLD_PARENT"
base_at parent "$PARENT_NOW"

echo ""
echo "T6c: any valid branch name reaches GitHub and git whole"
# Each name is used as the head and as the base. CMake splits a list at `;`
# unless a `]` precedes it, and gh fills in the braced words. A name with quotes
# gets a decoy: the same name without them, on a commit that hides the topic hunk.
for name in 'feature/a;b' 'stack/{owner}' '{repo}/{branch}' 'a];b' 'a#1%2&x=+y' 'é/$(b)' \
    'a"b' '"a"' "'a'"; do
    HEAD_NAME="$name"
    git -C "$TOPIC" checkout -q -b "$name" topic
    answer "$(pr_json 7 "base/$name" "$PARENT_NOW")"
    base_at "base/$name" "$PARENT_NOW"
    OUT=$(run_target "$BUILD_TOPIC")
    assert_only_topic_formatted "$name"
    assert_contains "$(flat "$OUT")" \
        "vs base/$name (base of pull request #7, from ${PARENT_NOW:0:12})" \
        "$name: the summary keeps the base branch's own name"
    restore "$TOPIC"

    rm -f "$GH_STUB/log"
    git -C "$TOPIC" branch -q "base/$name" "$PARENT_NOW"
    decoy="base/${name//[\"\']/}"
    [[ "$decoy" == "base/$name" ]] || git -C "$TOPIC" branch -q "$decoy" topic
    OUT=$(FORMAT_DIFF_BASE="base/$name" run_target "$BUILD_TOPIC")
    assert_only_topic_formatted "$name as the override"
    assert_contains "$(flat "$OUT")" "vs base/$name (override, from" \
        "$name: reports the override"
    restore "$TOPIC"
    git -C "$TOPIC" checkout -q topic
    git -C "$TOPIC" branch -q -D "$name" "base/$name"
    [[ "$decoy" == "base/$name" ]] || git -C "$TOPIC" branch -q -D "$decoy"
done
HEAD_NAME=topic
answer "$(pr_json 7 parent "$PARENT_NOW")"
base_at parent "$PARENT_NOW"

# assert_refused <msg-prefix> <diagnostic> [VAR=value]
assert_refused() {
    local out rc
    out=$(env "${@:3}" cmake --build "$BUILD_TOPIC" --target format-changed 2>&1)
    rc=$?
    assert_eq "$([[ $rc -ne 0 ]] && echo failed || echo passed)" "failed" \
        "$1: exits non-zero"
    assert_contains "$(flat "$out")" "$2" "$1: says why"
    assert_eq "$(git -C "$TOPIC" status --porcelain)" "" "$1: rewrites nothing"
}

echo ""
echo "T7: a base that cannot be determined stops the run before formatting"
answer "$(pr_json 7 parent "$PARENT_NOW")"
assert_refused "bad override" "FORMAT_DIFF_BASE does not resolve" FORMAT_DIFF_BASE=no-such-ref
: > "$GH_STUB/fail"
assert_refused "failed lookup" "cannot look up the pull request for fixture/topic:topic"
answer "$(pr_json 7 parent "$PARENT_NOW")" "$(pr_json 8 master "$(tip master)")"
assert_refused "two pull requests" "more than one open pull request (#7, #8)"
answer "$(pr_json 7 parent "$PARENT_NOW")"
base_at parent 1111111111111111111111111111111111111111
assert_refused "unfetched base commit" "Run \`git fetch origin parent\`"
base_at parent null
assert_refused "a base with no commit" "GitHub named no commit for the base branch"
base_at parent "$PARENT_NOW" elsewhere
assert_refused "an answer for another branch" "GitHub answered for refs/heads/elsewhere"
base_at elsewhere "$PARENT_NOW"
assert_refused "a deleted base branch" "cannot look up the base branch fixture/topic:parent"
base_at parent "$PARENT_NOW"
printf '{"message":"Not Found"}\n' > "$GH_STUB/response"
assert_refused "a non-list answer" "cannot look up the pull request"

echo ""
echo "T8: a successful empty lookup uses the repository's default branch"
git -C "$TOPIC" checkout -q -b main master
write_source "$TOPIC/engine/main_only.cpp"
commit_all "main is ahead of master"
git -C "$TOPIC" update-ref refs/remotes/origin/main HEAD
git -C "$TOPIC" symbolic-ref refs/remotes/origin/HEAD refs/remotes/origin/main
MAIN_TIP=$(tip)
git -C "$TOPIC" checkout -q -b solo
edit_marker "$TOPIC_SRC"
commit_all "solo hunk"
answer
OUT=$(run_target "$BUILD_TOPIC")
assert_only_topic_formatted "no pull request"
assert_contains "$(flat "$OUT")" "vs origin/main (default, from ${MAIN_TIP:0:12})" \
    "reports the default and its name"
assert_contains "$(lookups)" "head=fixture:solo" "asks for the branch by its own name"
restore "$TOPIC"

echo ""
echo "T9: a fork's branch of the same name is not this branch's pull request"
git -C "$TOPIC" checkout -q topic
answer "$(pr_json 9 parent "$PARENT_NOW" someone/topic)"
OUT=$(run_target "$BUILD_TOPIC")
assert_contains "$(flat "$OUT")" "vs origin/main (default, from" "falls to the default"
restore "$TOPIC"

echo ""
echo "T10: a detached HEAD names no branch, so it says so and takes the default"
git -C "$TOPIC" checkout -q --detach solo
rm -f "$GH_STUB/log"
OUT=$(run_target "$BUILD_TOPIC")
assert_contains "$(flat "$OUT")" "detached HEAD, so no pull request lookup" "says so"
assert_contains "$(flat "$OUT")" "vs origin/main (default, from" "takes the default"
assert_eq "$(lookups)" "" "no pull request lookup"
restore "$TOPIC"

echo ""
echo "T11: every spelling of a GitHub origin is looked up, and no other host is"
git -C "$TOPIC" checkout -q solo
for url in \
    https://github.com/fixture/topic \
    https://x-access-token:t@github.com/fixture/topic.git \
    ssh://git@ssh.github.com:443/fixture/topic.git \
    git@github.com:fixture/topic/; do
    git -C "$TOPIC" remote set-url origin "$url"
    rm -f "$GH_STUB/log"
    run_target "$BUILD_TOPIC" >/dev/null
    assert_contains "$(lookups)" "repos/fixture/topic/pulls" "looked up: $url"
    restore "$TOPIC"
done
for url in git@example.com:fixture/topic.git https://notgithub.com/fixture/topic "$TMPROOT/engine"; do
    git -C "$TOPIC" remote set-url origin "$url"
    rm -f "$GH_STUB/log"
    OUT=$(run_target "$BUILD_TOPIC")
    assert_contains "$(flat "$OUT")" "vs origin/main (default, from" "default for: $url"
    assert_eq "$(lookups)" "" "no lookup for: $url"
    restore "$TOPIC"
done

summarize "format-changed diff root and base"
