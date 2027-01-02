# Shared fixture of the ir-launcher suites. Sourced, never executed; the name
# keeps it out of the test_*.sh glob. The suite sources lib_preflight.sh first:
#
#     source "$(dirname "$0")/lib_ir_launcher.sh"
#
# Hermetic. Each row builds a fake checkout (CMakePresets.json, engine/, a
# git repo) holding copies of ir-launcher, ir-build, ir-acquire and the
# helpers, so the script resolves its root to the fixture. Stubs on PATH:
#   cmake   models ir-build's configure (--preset … -B) and build (--build …
#           --target IRLauncher) shapes, fails closed on anything else; a
#           build writes a stub IRLauncher directory, or stages a new
#           scripts/ file and fails when the fixture says so.
#   ir-run  runs the installed stub IRLauncher found by name under
#           --build-dir, from its own directory.
#   mv      passes through, except the step-4 replace of installed/current,
#           which can fail or park on a barrier (fixture files).
#   date    passes through, except the <id> stamp, which can be pinned.
#   osascript  the build notice: stays up until signalled, or exits 0 as a
#           pressed Stop button does.
# The stub IRLauncher logs a timestamp, its pid and argv, and exits with the
# next code from the fixture's codes file. "hold[N]" waits for a release file
# and exits N; "settle[N]" waits until the background update has settled, writes a setting
# and exits N; "build" starts a Build in its own process group, as the real
# launcher does, and holds; "switch[N]" writes the fixture's request file where
# the supervisor reads a branch switch and exits N. A prefix composes with the
# ones after it in that order: settle, build, hold, switch.
# The shipped script reads none of the stubs' configuration.
# A suite ends with assert_no_launcher_left, then summarize.

REPO_ROOT=$(cd "$(dirname "${BASH_SOURCE[0]}")/../../.." && pwd)
SUBJECT="$REPO_ROOT/engine/tools/bin/ir-launcher"
if [[ ! -x "$SUBJECT" ]]; then
    echo "SKIP: $SUBJECT not found or not executable" >&2
    exit 3
fi

# shellcheck source=lib_assert.sh
source "$(dirname "${BASH_SOURCE[0]}")/lib_assert.sh"

TMP=$(mktemp -d "${TMPDIR:-/tmp}/ir-launcher.XXXXXX")
TMP=$(cd "$TMP" && pwd -P)
cleanup() {
    local f p
    for f in "$TMP"/*.fix/pids; do
        [[ -f "$f" ]] || continue
        while IFS= read -r p; do kill "$p" 2>/dev/null || true; done < "$f"
    done
    rm -rf "$TMP"
}
trap cleanup EXIT

export HOME="$TMP/home"
mkdir -p "$HOME"
export IR_LOCK_ROOT="$TMP/locks"
export IR_HOST_TOML="$TMP/no-host.toml"
unset IR_QUIET_OWNER IR_QUIET_ACQUIRE_VERB IRREDEN_BUILD_DIR IR_RUN_WRAPPER \
    IR_ACQUIRE_HOLDER_PID IR_ACQUIRE_HOLDER_WINPID IR_ACQUIRE_HELD_VERB \
    IR_CPU_BUDGET IR_BUILD_JOBS IR_FLEET_WORKERS 2>/dev/null || true

STUB="$TMP/stub-bin"
mkdir -p "$STUB"
REAL_MV=$(command -v mv)
REAL_DATE=$(command -v date)
REAL_UNAME=$(command -v uname)
REAL_GIT=$(command -v git)
export STUB_LAUNCHER_SRC="$TMP/stub-launcher"

cat > "$STUB/cmake" <<'EOF'
#!/usr/bin/env bash
set -u
F="$STUB_FIX"
echo "$(date +%s) $$ cmake $*" >> "$F/events.log"
echo "$*" >> "$F/cmake.log"
case "${1:-}" in
    --preset)
        b=""
        while [[ $# -gt 0 ]]; do
            if [[ "$1" == "-B" ]]; then b="$2"; shift; fi
            shift
        done
        [[ -n "$b" ]] || { echo "stub cmake: configure without -B" >&2; exit 99; }
        mkdir -p "$b"
        echo "# stub cache" > "$b/CMakeCache.txt"
        echo "# stub makefile" > "$b/Makefile"
        exit 0
        ;;
    --build)
        b="$2"; shift 2
        target=""
        while [[ $# -gt 0 ]]; do
            if [[ "$1" == "--target" ]]; then target="$2"; shift; fi
            shift
        done
        [[ "$target" != "cmake_check_build_system" ]] || exit 0
        [[ "$target" == "IRLauncher" ]] || { echo "stub cmake: unmodeled target '$target'" >&2; exit 99; }
        [[ -f "$b/Makefile" ]] || { echo "stub cmake: no build files in $b" >&2; exit 1; }
        if [[ -e "$F/build-hold" ]]; then
            touch "$F/build-up"
            i=0 said=0
            # A held build prints each line the test adds to build-says, once.
            while [[ ! -e "$F/build-release" ]] && (( i < 1200 )); do
                lines=$(wc -l < "$F/build-says" 2>/dev/null || echo 0)
                if (( lines > said )); then
                    sed -n "$(( said + 1 )),${lines}p" "$F/build-says"
                    said=$lines
                fi
                sleep 0.05; i=$(( i + 1 ))
            done
        fi
        n=$(( $(cat "$F/builds" 2>/dev/null || echo 0) + 1 ))
        echo "$n" > "$F/builds"
        out="$b/creations/launcher"
        mkdir -p "$out/scripts" "$out/data" "$out/CMakeFiles"
        if [[ -e "$F/build-fail" ]]; then
            echo "staged-by-build-$n" > "$out/scripts/new_from_failed_build.lua"
            echo "error: stub compile failure" >&2
            exit 1
        fi
        # build-same: a build with nothing to compile leaves its output as it was.
        [[ -e "$F/build-same" ]] || echo "v$n" > "$out/scripts/version"
        echo "data" > "$out/data/x"
        # build-unreadable: an entry no comparison can read.
        [[ ! -e "$F/build-unreadable" ]] || ln -sf "$out/data/nothing-here" "$out/data/dangling"
        echo "obj" > "$out/CMakeFiles/main.o"
        cp "$STUB_LAUNCHER_SRC" "$out/IRLauncher"
        chmod +x "$out/IRLauncher"
        exit 0
        ;;
esac
echo "stub cmake: unmodeled invocation: $*" >&2
exit 99
EOF

cat > "$STUB/ir-run" <<'EOF'
#!/usr/bin/env bash
set -u
F="$STUB_FIX"
echo "$(date +%s) $$ ir-run $*" >> "$F/events.log"
[[ "${1:-}" == "--build-dir" ]] || { echo "stub ir-run: expected --build-dir first" >&2; exit 99; }
dir="$2"; name="$3"; shift 3
# As the real one does, it takes only a file its owner may execute.
[[ -n "$(find "$dir" -name "$name" -perm -u=x -type f)" ]] || { echo "stub ir-run: no $name under $dir" >&2; exit 1; }
cd "$dir" || exit 98
exec "./$name" "$@"
EOF

cat > "$STUB_LAUNCHER_SRC" <<'EOF'
#!/usr/bin/env bash
set -u
F="$STUB_FIX"
echo "$$" >> "$F/pids"
n=$(( $(cat "$F/launches" 2>/dev/null || echo 0) + 1 ))
echo "$n" > "$F/launches"
code=$(sed -n "${n}p" "$F/codes" 2>/dev/null)
code="${code:-0}"
ver=$(cat scripts/version 2>/dev/null || echo none)
irkv=$(cat save_files/launcher.irkv 2>/dev/null || echo none)
session=$(cat save_files/session 2>/dev/null || echo none)
status=$(tr '\n' ' ' < ../../launch-status 2>/dev/null)
echo "$(date +%s) $$ launch n=$n dir=$(basename "$PWD") ver=$ver irkv=$irkv session=$session statusfile=${IR_SUPERVISOR_STATUS:-none} jobs=${IR_BUILD_JOBS:-none} status=[$status] argv=$*" >> "$F/events.log"
# IRArgs exits 2 on an unknown argument. These are the ones every installed
# copy declares, however old.
while [[ $# -gt 0 ]]; do
    case "$1" in
        --supervised) shift ;;
        --window-mode|--update-failed) shift 2 || exit 2 ;;
        *) echo "stub launcher: unknown argument $1" >&2; exit 2 ;;
    esac
done
mkdir -p save_files
[[ -f save_files/launcher.irkv ]] || echo "written-by-$ver" > save_files/launcher.irkv
echo "$(date +%s) $$ env n=$n checkouts=${IR_SUPERVISOR_CHECKOUTS:-none} request=${IR_SUPERVISOR_REQUEST:-none}" >> "$F/events.log"
if [[ "$code" == settle* ]]; then
    i=0
    while grep -qE '^state=(checking|updating)$' ../../launch-status && (( i < 1200 )); do
        sleep 0.05; i=$(( i + 1 ))
    done
    cp ../../launch-status "$F/settled"
    cp ../../checkouts "$F/checkouts-settled-$n" 2>/dev/null
    echo "set-in-launch-$n" > save_files/session
    code="${code#settle}"
    code="${code:-0}"
fi
if [[ "$code" == "build" ]]; then
    set -m
    sleep 300 &
    set +m
    echo "$!" >> "$F/pids"
    echo "$!" > "$F/launcher-build"
    code="hold"
fi
if [[ "$code" == hold* ]]; then
    touch "$F/launcher-up"
    i=0
    while [[ ! -e "$F/launcher-release" ]] && (( i < 1200 )); do sleep 0.05; i=$(( i + 1 )); done
    code="${code#hold}"
    code="${code:-0}"
fi
if [[ "$code" == switch* ]]; then
    cp "$F/request" ../../checkout-request
    code="${code#switch}"
    code="${code:-87}"
fi
echo "$(date +%s) $$ exit n=$n code=$code" >> "$F/events.log"
exit "$code"
EOF

cat > "$STUB/mv" <<EOF
#!/usr/bin/env bash
REAL_MV="$REAL_MV"
EOF
cat >> "$STUB/mv" <<'EOF'
F="${STUB_FIX:-/nonexistent}"
args=("$@")
count=${#args[@]}
src=""
(( count >= 2 )) && src="${args[$(( count - 2 ))]}"
case "$src" in
    */installed/current.tmp|installed/current.tmp)
        echo "$(date +%s) $$ mv-commit" >> "$F/events.log"
        if [[ -e "$F/mv-fail" ]]; then
            echo "mv: stub replace failure" >&2
            exit 1
        fi
        if [[ -e "$F/mv-barrier" ]]; then
            touch "$F/mv-ready"
            i=0
            while [[ ! -e "$F/mv-release" ]] && (( i < 1200 )); do sleep 0.05; i=$(( i + 1 )); done
        fi
        ;;
    */installed/revision.tmp|installed/revision.tmp)
        if [[ -e "$F/mv-revision-fail" ]]; then
            echo "mv: stub replace failure" >&2
            exit 1
        fi
        ;;
esac
exec "$REAL_MV" "$@"
EOF

cat > "$STUB/date" <<EOF
#!/usr/bin/env bash
REAL_DATE="$REAL_DATE"
EOF
cat >> "$STUB/date" <<'EOF'
if [[ "$*" == "-u +%Y%m%dT%H%M%SZ" && -e "${STUB_FIX:-/nonexistent}/date-fixed" ]]; then
    echo "20261018T071500Z"
    exit 0
fi
exec "$REAL_DATE" "$@"
EOF

cat > "$STUB/uname" <<EOF
#!/usr/bin/env bash
REAL_UNAME="$REAL_UNAME"
EOF
cat >> "$STUB/uname" <<'EOF'
if [[ -e "${STUB_FIX:-/nonexistent}/uname-darwin" ]]; then
    echo Darwin
    exit 0
fi
if [[ -e "${STUB_FIX:-/nonexistent}/uname-linux" ]]; then
    echo Linux
    exit 0
fi
exec "$REAL_UNAME" "$@"
EOF

cat > "$STUB/osascript" <<'EOF'
#!/usr/bin/env bash
set -u
F="$STUB_FIX"
echo "$$" >> "$F/pids"
[[ "$*" == *"display dialog"*'buttons {"Stop"}'* ]] || { echo "stub osascript: unmodeled script: $*" >&2; exit 99; }
[[ ! -e "$F/notice-fail" ]] || exit 1
trap 'echo "$(date +%s) $$ notice-closed" >> "$F/events.log"; exit 143' TERM
echo "$(date +%s) $$ notice-open $*" >> "$F/events.log"
touch "$F/notice-up"
i=0
while [[ ! -e "$F/notice-stop" ]] && (( i < 2400 )); do sleep 0.05; i=$(( i + 1 )); done
echo "button returned:Stop"
EOF

cat > "$STUB/sips" <<'EOF'
#!/usr/bin/env bash
set -u
source=""
out=""
while [[ $# -gt 0 ]]; do
    case "$1" in
        --out) out="$2"; shift 2 ;;
        -z) shift 3 ;;
        *) source="$1"; shift ;;
    esac
done
[[ -n "$source" && -n "$out" ]] || exit 99
cp "$source" "$out"
EOF

cat > "$STUB/iconutil" <<'EOF'
#!/usr/bin/env bash
set -u
[[ "${1:-}" == "-c" && "${2:-}" == "icns" && -d "${3:-}" && "${4:-}" == "-o" ]] || exit 99
cp "$3/icon_512x512@2x.png" "$5"
EOF
chmod +x "$STUB"/* "$STUB_LAUNCHER_SRC"
export PATH="$STUB:$PATH"

# On native Windows ir-build runs cmake inside `cmd.exe //c "set PATH=
# $IR_MSYS2_MINGW;%PATH% && cmake …"`, and cmd.exe skips an extensionless
# script, so the stub above is invisible and the real cmake.exe runs. A
# cmake.bat that hands its arguments to the stub, in a directory the shipped
# IR_MSYS2_MINGW seam puts first on cmd.exe's PATH, routes the call back to it.
case "$(uname -s)" in
    MINGW*|MSYS*|CYGWIN*)
        WIN_STUB="$(cygpath -w "$STUB")"
        printf '@echo off\r\n"%s" "%%~dp0cmake" %%*\r\nexit /b %%ERRORLEVEL%%\r\n' \
            "$(cygpath -w "$BASH")" > "$STUB/cmake.bat"
        export IR_MSYS2_MINGW="$WIN_STUB"
        ;;
esac

# --- fixture helpers ----------------------------------------------------------

# new_fixture <name> — a fake checkout at $R with its stub state at $STUB_FIX.
new_fixture() {
    R="$TMP/$1"
    export STUB_FIX="$TMP/$1.fix"
    mkdir -p "$R/engine/tools/bin" "$R/engine/tools/lib" \
        "$R/engine/data/images" "$STUB_FIX"
    cp "$SUBJECT" "$REPO_ROOT/engine/tools/bin/ir-build" "$REPO_ROOT/engine/tools/bin/ir-acquire" \
        "$R/engine/tools/bin/"
    cp "$REPO_ROOT/engine/tools/lib/concurrency_helpers.sh" "$REPO_ROOT/engine/tools/lib/quiet_window.py" \
        "$REPO_ROOT/engine/tools/lib/build_tree.py" \
        "$R/engine/tools/lib/"
    cp "$REPO_ROOT/engine/tools/concurrency.toml" "$R/engine/tools/"
    cp "$REPO_ROOT/engine/data/images/irreden_engine_logo_v6_alpha.png" \
        "$R/engine/data/images/"
    touch "$R/CMakePresets.json"
    git -C "$R" init -q
    rm -rf "$HOME/Applications/Irreden.app"
    : > "$STUB_FIX/events.log"
    : > "$STUB_FIX/cmake.log"
    : > "$STUB_FIX/pids"
    export IR_LOCK_ROOT="$TMP/$1.locks"
    LAUNCHER="$R/engine/tools/bin/ir-launcher"
    INST="$R/build-launcher/installed"
    LAUNCH_LOG="$R/build-launcher/launch.log"
    STATUS="$R/build-launcher/launch-status"
}

set_codes() {
    printf '%s\n' "$@" > "$STUB_FIX/codes"
    echo 0 > "$STUB_FIX/launches"
}

# launch [args…] — runs the fixture's launcher in the foreground; sets RC,
# OUT (stdout+stderr).
launch() {
    RC=0
    OUT=$("$LAUNCHER" "$@" 2>&1) || RC=$?
}

launch_relative() {
    RC=0
    OUT=$(cd "$R" && engine/tools/bin/ir-launcher "$@" 2>&1) || RC=$?
}

current() { cat "$INST/current" 2>/dev/null || echo "<none>"; }
installed_dirs() {
    find "$INST" -mindepth 1 -maxdepth 1 -type d 2>/dev/null | sed 's|.*/||' | LC_ALL=C sort | tr '\n' ' '
}
tree_hash() {
    (cd "$INST" 2>/dev/null && {
        find . | LC_ALL=C sort
        find . -type f | LC_ALL=C sort | while IFS= read -r f; do cksum "$f"; done
    })
}
cmake_calls() { wc -l < "$STUB_FIX/cmake.log" | tr -d ' '; }
builds() { cat "$STUB_FIX/builds" 2>/dev/null || echo 0; }
nth_launch() { grep " launch n=$1 " "$STUB_FIX/events.log" || echo "<no launch $1>"; }

# wait_for <file> <tenths> — 0 once <file> exists.
wait_for() {
    local i
    for (( i = 0; i < $2 * 2; i++ )); do
        [[ -e "$1" ]] && return 0
        sleep 0.05
    done
    return 1
}
# exited_within <pid> <tenths> — 0 once <pid> is gone; kills it otherwise.
exited_within() {
    local i
    for (( i = 0; i < $2 * 2; i++ )); do
        kill -0 "$1" 2>/dev/null || return 0
        sleep 0.05
    done
    kill "$1" 2>/dev/null || true
    return 1
}
dead_pid() {
    sh -c 'exit 0' &
    local p=$!
    wait "$p"
    echo "$p"
}
# helper_call <function> <args…> — runs a lock helper from the fixture's copy.
helper_call() {
    "$BASH" -c 'source "$1" || exit 99; set +e; shift; "$@"' _ \
        "$R/engine/tools/lib/concurrency_helpers.sh" "$@"
}
lock_holder() { helper_call _ir_lock_holder "$R/build-launcher/lock" 2>/dev/null || echo none; }
launch_app() {
    RC=0
    OUT=$("$HOME/Applications/Irreden.app/Contents/MacOS/Irreden" 2>&1) || RC=$?
}
launch_app_bare_path() {
    RC=0
    OUT=$(env -i HOME="$HOME" PATH=/usr/bin:/bin:/usr/sbin:/sbin \
        STUB_FIX="$STUB_FIX" STUB_LAUNCHER_SRC="$STUB_LAUNCHER_SRC" \
        IR_LOCK_ROOT="$IR_LOCK_ROOT" IR_HOST_TOML="$IR_HOST_TOML" \
        "$HOME/Applications/Irreden.app/Contents/MacOS/Irreden" 2>&1) || RC=$?
}
bundle_text_hash() {
    local app="$HOME/Applications/Irreden.app"
    cksum "$app/Contents/MacOS/Irreden" "$app/Contents/Info.plist" \
        "$app/Contents/Resources/irreden-launcher-owner"
}
snapshot_git_state() {
    printf 'branch %s\n' "$(git -C "$R" symbolic-ref --quiet --short HEAD 2>/dev/null || echo '(detached)')"
    printf 'head %s\n' "$(git -C "$R" rev-parse HEAD)"
    printf 'index %s\n' "$(git -C "$R" write-tree)"
    git -C "$R" status --porcelain=v1 --untracked-files=all
    git -C "$R" for-each-ref --format='ref %(refname) %(objectname)' refs/heads
}
setup_remote() {
    echo 'build-launcher/' > "$R/.gitignore"
    git -C "$R" config user.name fixture
    git -C "$R" config user.email fixture@example.invalid
    git -C "$R" symbolic-ref HEAD refs/heads/master
    git -C "$R" add .
    git -C "$R" commit -qm "revision A"
    REMOTE="$TMP/$(basename "$R").remote.git"
    REMOTE_WORK="$TMP/$(basename "$R").remote-work"
    git init -q --bare "$REMOTE"
    git -C "$R" remote add origin "$REMOTE"
    git -C "$R" push -q -u origin master
    git --git-dir="$REMOTE" symbolic-ref HEAD refs/heads/master
    git -C "$R" symbolic-ref refs/remotes/origin/HEAD refs/remotes/origin/master
    git clone -q "$REMOTE" "$REMOTE_WORK"
    git -C "$REMOTE_WORK" config user.name fixture
    git -C "$REMOTE_WORK" config user.email fixture@example.invalid
}
advance_remote() {
    local value="$1"
    printf '%s\n' "$value" > "$REMOTE_WORK/source-revision-fixture"
    git -C "$REMOTE_WORK" add source-revision-fixture
    git -C "$REMOTE_WORK" commit -qm "$value"
    git -C "$REMOTE_WORK" push -q origin master
}

status_field() { sed -n "s/^$2=//p" "$1" 2>/dev/null; }

# start_supervisor — the Dock supervisor in the background, pid in S. Execed
# with SIGINT and SIGTERM at their defaults: a background job of this shell
# ignores SIGINT, and bash cannot trap a signal that was ignored on entry.
start_supervisor() {
    python3 -c 'import os, signal, sys
for name in (signal.SIGINT, signal.SIGTERM):
    signal.signal(name, signal.SIG_DFL)
os.execv(sys.argv[1], sys.argv[1:])' "$LAUNCHER" --app-supervise \
        > "$STUB_FIX/supervisor.out" 2>&1 &
    S=$!
    echo "$S" >> "$STUB_FIX/pids"
}

# hold_slots <count> — another process holds <count> of 14 CPU slots.
hold_slots() {
    export IR_CPU_BUDGET=14
    "$R/engine/tools/bin/ir-acquire" cpu "$1" -- sh -c \
        "touch '$STUB_FIX/slots-held'; while [ ! -e '$STUB_FIX/slots-release' ]; do sleep 0.05; done" &
    HOLDER=$!
    echo "$HOLDER" >> "$STUB_FIX/pids"
    wait_for "$STUB_FIX/slots-held" 100
}
release_slots() {
    touch "$STUB_FIX/slots-release"
    wait "$HOLDER" 2>/dev/null
    unset IR_CPU_BUDGET
}

# descendants <pid> — every live process below <pid>.
descendants() {
    ps -A -o pid= -o ppid= | awk -v root="$1" '
        { parent[$1] = $2 }
        END {
            for (pid in parent) {
                at = pid
                for (hops = 0; at > 1 && at != root && hops < 256; hops++) at = parent[at]
                if (at == root && pid != root) print pid
            }
        }'
}

# wait_until <tenths> <cmd...> — polls <cmd> until it succeeds.
wait_until() {
    local tenths="$1" i
    shift
    for (( i = 0; i < tenths * 2; i++ )); do
        "$@" >/dev/null 2>&1 && return 0
        sleep 0.05
    done
    return 1
}

# dock_fixture <name> — a checkout with a remote, an installed copy at the
# source revision, and no launch recorded yet.
dock_fixture() {
    new_fixture "$1"
    touch "$STUB_FIX/uname-darwin"
    setup_remote
    launch --update
    : > "$STUB_FIX/events.log"
    rm -f "$LAUNCH_LOG" "$STATUS"
}

# add_nested <name> — a checkout of its own at $N under the fixture's
# creations/, on branch main with an origin at $N_REMOTE, and ignored by the
# fixture checkout as a private creation is.
add_nested() {
    N="$R/creations/$1"
    N_REMOTE="$TMP/$(basename "$R").$1.remote.git"
    N_WORK="$TMP/$(basename "$R").$1.remote-work"
    mkdir -p "$N" "$R/.git/info"
    echo 'creations/' >> "$R/.git/info/exclude"
    git -C "$N" init -q
    git -C "$N" config user.name fixture
    git -C "$N" config user.email fixture@example.invalid
    git -C "$N" symbolic-ref HEAD refs/heads/main
    echo "nested A" > "$N/content"
    git -C "$N" add content
    git -C "$N" commit -qm "nested A"
    git init -q --bare "$N_REMOTE"
    git -C "$N" remote add origin "$N_REMOTE"
    git -C "$N" push -q -u origin main
    git --git-dir="$N_REMOTE" symbolic-ref HEAD refs/heads/main
    git clone -q "$N_REMOTE" "$N_WORK"
    git -C "$N_WORK" config user.name fixture
    git -C "$N_WORK" config user.email fixture@example.invalid
}
# advance_nested <branch> <text> — a new commit on origin's <branch>, which
# is created from main when origin has none.
advance_nested() {
    git -C "$N_WORK" fetch -q origin
    if git -C "$N_WORK" show-ref --verify --quiet "refs/remotes/origin/$1"; then
        git -C "$N_WORK" checkout -q -B "$1" "origin/$1"
    else
        git -C "$N_WORK" checkout -q -B "$1" origin/main
    fi
    echo "$2" > "$N_WORK/content"
    git -C "$N_WORK" commit -qam "$2"
    git -C "$N_WORK" push -q origin "$1"
}
nested_head() { git -C "$N" rev-parse HEAD; }
nested_branch() { git -C "$N" symbolic-ref --quiet --short HEAD 2>/dev/null || echo '(detached)'; }
origin_head() { git --git-dir="$N_REMOTE" rev-parse "refs/heads/$1"; }
# Everything a refresh or a switch could change in the nested checkout.
nested_state() {
    printf 'branch %s\n' "$(nested_branch)"
    printf 'head %s\n' "$(nested_head)"
    printf 'index %s\n' "$(git -C "$N" write-tree)"
    git -C "$N" status --porcelain=v1 --untracked-files=all
    git -C "$N" for-each-ref --format='ref %(refname) %(objectname)' refs/heads
    git -C "$N" stash list --format='stash %H'
    (cd "$N" && find . -path ./.git -prune -o -type f -print | LC_ALL=C sort | while IFS= read -r f; do cksum "$f"; done)
}
# checkout_field <file> <key> — the first value of <key> in a checkouts file.
checkout_field() { sed -n "s/^$2=//p" "$1" 2>/dev/null | head -n 1; }
# dock_session <codes…> — one Dock session to its end; sets RC.
dock_session() {
    set_codes "$@"
    rm -f "$STUB_FIX"/checkouts-settled-*
    launch --app-supervise
}
launches() { cat "$STUB_FIX/launches"; }
# settled <n> <key> — a field of the report launch <n> read once it settled.
settled() { checkout_field "$STUB_FIX/checkouts-settled-$1" "$2"; }
# fact <n> <branch> <fact> — what that report says of one option.
fact() {
    awk -v want="option=$2" -v fact="option_$3=" '
        /^option=/ { on = ($0 == want) }
        on && index($0, fact) == 1 { print substr($0, length(fact) + 1) }' "$STUB_FIX/checkouts-settled-$1"
}

# switch_request <text> — what the stub launcher asks the supervisor for.
switch_request() { printf '%b' "$1" > "$STUB_FIX/request"; }
# follow_topic — one window asks for inner's branch `topic`, the next one shows it.
follow_topic() {
    switch_request 'checkout=inner\nbranch=topic\n'
    dock_session settleswitch settle
}
# switch_refused <label> <notice> — the request changes nothing and the next
# window is told why.
switch_refused() {
    local before
    before=$(nested_state)
    dock_session switch settle
    assert_eq "$RC $(launches)" "0 2" "$1: the launcher reopens once"
    assert_eq "$(nested_state)" "$before" "$1: the checkout is byte-identical"
    assert_eq "$(checkout_field "$STUB_FIX/checkouts-settled-2" notice)" "$2" "$1: the next window is told why"
    [[ ! -e "$R/build-launcher/checkout-request" ]] && ok "$1: the request is consumed" \
        || bad "$1: the request file is still there"
}

# --- Dock sessions ------------------------------------------------------------

has_descendant() { # <pid> <pattern> — a live process below <pid> matches.
    local p
    for p in $(descendants "$1"); do
        ps -p "$p" -o command= 2>/dev/null | grep -qE -- "$2" && return 0
    done
    return 1
}
still_alive() { # <pid...> — those that are.
    local p out=""
    for p in "$@"; do kill -0 "$p" 2>/dev/null && out="$out $p"; done
    echo "$out"
}
status_is() { [[ "$(status_field "$STATUS" state)" == "$1" ]]; }
launcher_builds() { grep -c -- "--build .* --target IRLauncher" "$STUB_FIX/cmake.log"; }
supervisor_rc() { # <tenths> — waits for S; sets RC, 999 when it had to be killed.
    if exited_within "$S" "$1"; then RC=0; wait "$S" || RC=$?; else RC=999; fi
}
# A remote that accepts the connection and then says nothing.
hang_remote() {
    git -C "$R" config protocol.ext.allow always
    git -C "$R" remote set-url origin "ext::sleep 299"
}
assert_log_fields() { # <label> <refresh> <update> <outcome>
    local line
    assert_contains "$(head -n 1 "$LAUNCH_LOG")" "Z " "$1: entries carry the time"
    grep -qE "^[0-9T:-]+Z [0-9]+ refresh result=$2 reason=.+" "$LAUNCH_LOG" \
        && ok "$1: the refresh result and reason are logged" || bad "$1: no refresh result=$2"
    line=$(grep -E " decision update=$3 " "$LAUNCH_LOG" | head -n 1)
    [[ "$line" =~ installed=[0-9a-f]{40}\ source=[0-9a-f]{40}\ reason=.+ ]] \
        && ok "$1: the update decision names both revisions and a reason" || bad "$1: decision line: $line"
    grep -qE " outcome state=$4( |\$)" "$LAUNCH_LOG" \
        && ok "$1: the outcome is logged" || bad "$1: no outcome state=$4"
}

# run_dock_rows <function...> — the rows read the process table and need job
# control, which native Windows has neither of; the Dock app is macOS only.
run_dock_rows() {
    local row
    case "$("$REAL_UNAME" -s)" in
        MINGW*|MSYS*|CYGWIN*) echo "Dock sessions: skipped on native Windows"; return 0 ;;
    esac
    for row in "$@"; do "$row"; done
}

# assert_no_launcher_left — no pid a stub logged outlives the suite.
assert_no_launcher_left() {
    local alive="" f p
    echo "T15: no logged pid outlives the script"
    for f in "$TMP"/*.fix/pids; do
        [[ -f "$f" ]] || continue
        while IFS= read -r p; do
            [[ -n "$p" ]] || continue
            kill -0 "$p" 2>/dev/null && alive="$alive [$f: $(ps -p "$p" 2>/dev/null | tail -n 1)]"
        done < "$f"
    done
    assert_eq "$alive" "" "every launcher pid the stubs logged has exited"
}
