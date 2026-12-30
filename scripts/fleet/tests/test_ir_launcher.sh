#!/usr/bin/env bash
# Tests for engine/tools/bin/ir-launcher — the IRLauncher supervisor: first
# use, the update loop, the installed/<id>/ + `current` commit, recovery of
# interrupted states, and the one-writer lock.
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

set -uo pipefail

REPO_ROOT=$(cd "$(dirname "$0")/../../.." && pwd)
# shellcheck source=lib_preflight.sh
source "$(dirname "$0")/lib_preflight.sh"
SUBJECT="$REPO_ROOT/engine/tools/bin/ir-launcher"
if [[ ! -x "$SUBJECT" ]]; then
    echo "SKIP: $SUBJECT not found or not executable" >&2
    exit 3
fi

# shellcheck source=lib_assert.sh
source "$(dirname "$0")/lib_assert.sh"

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
[[ -f "$dir/$name" ]] || { echo "stub ir-run: no $name under $dir" >&2; exit 98; }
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

# --- T0: usage ---------------------------------------------------------------
echo "T0: usage"
new_fixture usage
launch --bogus
assert_eq "$RC" "2" "an unknown option exits 2"
assert_contains "$OUT" "unknown option '--bogus'" "an unknown option names itself"
assert_eq "$(cmake_calls)" "0" "an unknown option builds nothing"

# --- T1: first run -------------------------------------------------------------
echo "T1: first run configures, builds, installs and runs supervised"
new_fixture first
set_codes 0
launch
assert_eq "$RC" "0" "first run exits with the launcher's code"
assert_contains "$(cat "$STUB_FIX/cmake.log")" "--preset " "first run configures with the host preset"
assert_contains "$(cat "$STUB_FIX/cmake.log")" "-B $R/build-launcher" "configure targets build-launcher/"
assert_contains "$(cat "$STUB_FIX/cmake.log")" "--build $R/build-launcher" "the build runs in build-launcher/"
ID1=$(current)
assert_eq "$(installed_dirs)" "$ID1 " "installed/ holds exactly the copy current names"
if [[ -f "$INST/$ID1/IRLauncher" && -f "$INST/$ID1/scripts/version" ]]; then
    ok "the installed copy holds the executable and its staged scripts"
else
    bad "the installed copy is incomplete"
fi
[[ ! -e "$INST/$ID1/CMakeFiles" ]] && ok "CMakeFiles is not installed" || bad "CMakeFiles was installed"
assert_contains "$(cat "$STUB_FIX/events.log")" \
    "ir-run --build-dir build-launcher/installed/$ID1 IRLauncher --window-mode normal --supervised" \
    "the launcher runs from the installed copy through ir-run, supervised"
assert_contains "$(nth_launch 1)" "dir=$ID1 ver=v1" "the installed v1 copy ran"

# --- T2: update ------------------------------------------------------------------
echo "T2: update requested by the launcher"
new_fixture update
set_codes 86 7
launch
assert_eq "$RC" "7" "the script exits with the second launch's code"
EV="$STUB_FIX/events.log"
exit_line=$(grep -n " exit n=1 code=86" "$EV" | head -n 1 | cut -d: -f1)
build2_line=$(grep -n " cmake --build" "$EV" | sed -n 2p | cut -d: -f1)
if [[ -n "$exit_line" && -n "$build2_line" ]] && (( exit_line < build2_line )); then
    ok "the launcher's exit is logged before the update build starts"
else
    bad "the update build did not follow the launcher's exit (exit=$exit_line build=$build2_line)"
fi
ID2=$(current)
assert_contains "$(nth_launch 2)" "dir=$ID2 ver=v2 irkv=written-by-v1" \
    "the second launch runs the new copy with launcher.irkv carried over"
assert_eq "$(installed_dirs)" "$ID2 " "installed/ holds exactly one directory, the one current names"
assert_contains "$(nth_launch 2)" "status=[state=current " "a successful update relaunches with nothing to report"

# --- T3: failed update -------------------------------------------------------------
echo "T3: failed update keeps the live copy byte-identical"
new_fixture failed
set_codes 0 86 0
launch
ID1=$(current)
BEFORE=$(tree_hash)
touch "$STUB_FIX/build-fail"
launch
assert_eq "$RC" "0" "the relaunched copy's exit code ends the loop"
assert_eq "$(tree_hash)" "$BEFORE" "current and the copy it names are byte-identical after the failed build"
assert_contains "$(nth_launch 3)" "dir=$ID1 ver=v1" "the previous copy is relaunched"
assert_contains "$(nth_launch 3)" "status=[state=failed " "the relaunch is told the update failed"
assert_contains "$(nth_launch 3)" "log=build-launcher/update.log" "with the root-relative build log"
assert_contains "$(nth_launch 3)" "--supervised --update-failed build-launcher/update.log" \
    "and in the argument a copy too old for the status file shows"
assert_contains "$(cat "$R/build-launcher/update.log")" "stub compile failure" "the build output lands in update.log"
if ls -d "$INST"/*.staging >/dev/null 2>&1; then bad "a .staging directory remains"; else ok "no .staging directory remains"; fi

# --- T4: commit failure ------------------------------------------------------------
echo "T4: step-4 replace failure"
new_fixture commit
set_codes 0 86 0
launch
ID1=$(current)
BEFORE=$(tree_hash)
touch "$STUB_FIX/mv-fail"
launch
assert_eq "$RC" "0" "a failed commit relaunches and ends with its code"
assert_eq "$(builds)" "2" "the update build ran"
assert_contains "$(nth_launch 3)" "dir=$ID1" "the old <id> runs"
assert_contains "$(nth_launch 3)" "status=[state=failed " "the old <id> is told the update failed"
assert_eq "$(installed_dirs)" "$ID1 " "the new directory is gone after the pass"
assert_eq "$(tree_hash)" "$BEFORE" "installed/ is unchanged by the failed commit"

# --- T5: interrupted swap ----------------------------------------------------------
echo "T5: recovery of interrupted states"
new_fixture interrupted
launch --update
Z=$(current)
assert_eq "$RC" "0" "seed: --update installs a first copy"
mkdir -p "$INST/20200101T000000Z-1.staging/scripts"
echo partial > "$INST/20200101T000000Z-1.staging/scripts/x"
set_codes 0
launch
assert_eq "$(installed_dirs)" "$Z " "(a) a .staging directory is removed; only <z> remains"
assert_contains "$(nth_launch 1)" "dir=$Z" "(a) <z> ran"
cp -R "$INST/$Z" "$INST/20200101T000000Z-2"
set_codes 0
launch
assert_eq "$(installed_dirs)" "$Z " "(b) a complete orphan is removed; only <z> remains"
assert_contains "$(nth_launch 1)" "dir=$Z" "(b) <z> ran"
cp -R "$INST/$Z" "$INST/20200101T000000Z-3"
rm -f "$INST/current"
B0=$(builds)
set_codes 0
launch
NEWC=$(current)
assert_eq "$(builds)" "$(( B0 + 1 ))" "(c) a missing current runs first use"
if [[ "$NEWC" != "<none>" && "$NEWC" != "$Z" && "$NEWC" != "20200101T000000Z-3" && -f "$INST/$NEWC/IRLauncher" ]]; then
    ok "(c) first use writes current naming a complete new copy"
else
    bad "(c) current after first use: $NEWC"
fi
assert_contains "$(nth_launch 1)" "dir=$NEWC" "(c) the new copy ran"
[[ -d "$INST/20200101T000000Z-3" ]] && ok "(c) first use deletes nothing but .staging directories" \
    || bad "(c) first use removed an orphan"

# --- T6: overlapping writers --------------------------------------------------------
echo "T6: overlapping writers"
new_fixture overlap
launch --update
OLD=$(current)
touch "$STUB_FIX/mv-barrier"
"$LAUNCHER" --update > "$TMP/overlap.a.out" 2>&1 &
A=$!
if wait_for "$STUB_FIX/mv-ready" 300; then
    ok "updater A parks on the step-4 barrier"
else
    bad "updater A never reached the step-4 barrier"
fi
assert_eq "$(current)" "$OLD" "while A is parked, current still names the old copy"
HASH0=$(tree_hash)
C0=$(cmake_calls)
"$LAUNCHER" --update > "$TMP/overlap.b.out" 2>&1 &
B=$!
if exited_within "$B" 10; then
    rc=0; wait "$B" || rc=$?
    [[ "$rc" != "0" ]] && ok "a second --update exits non-zero within one second" \
        || bad "a second --update exited 0"
else
    bad "a second --update did not exit within one second"
fi
assert_contains "$(cat "$TMP/overlap.b.out")" "pid $A" "the second --update prints A's pid"
"$LAUNCHER" > "$TMP/overlap.c.out" 2>&1 &
C=$!
if exited_within "$C" 10; then
    rc=0; wait "$C" || rc=$?
    [[ "$rc" != "0" ]] && ok "a plain ir-launcher exits non-zero within one second" \
        || bad "a plain ir-launcher exited 0"
else
    bad "a plain ir-launcher did not exit within one second"
fi
assert_contains "$(cat "$TMP/overlap.c.out")" "pid $A" "the plain ir-launcher prints A's pid"
assert_eq "$(cmake_calls)" "$C0" "neither contender called cmake"
assert_eq "$(tree_hash)" "$HASH0" "installed/ is unchanged by the contenders"
touch "$STUB_FIX/mv-release"
rc=0; wait "$A" || rc=$?
assert_eq "$rc" "0" "updater A completes after the release"
NEWA=$(current)
if [[ "$NEWA" != "$OLD" && -f "$INST/$NEWA/IRLauncher" ]]; then
    ok "current names A's copy, which holds the executable"
else
    bad "current after A: $NEWA"
fi
assert_eq "$(installed_dirs)" "$NEWA " "no other directory remains"
rm -f "$STUB_FIX/mv-barrier" "$STUB_FIX/mv-ready" "$STUB_FIX/mv-release"

# --- T7: running launcher -----------------------------------------------------------
echo "T7: --update while a supervisor's launcher runs"
new_fixture running
launch --update
set_codes hold
"$LAUNCHER" > "$TMP/running.s.out" 2>&1 &
S=$!
wait_for "$STUB_FIX/launcher-up" 300 && ok "the supervised launcher is running" \
    || bad "the supervised launcher never started"
HASH0=$(tree_hash)
"$LAUNCHER" --update > "$TMP/running.u.out" 2>&1 &
U=$!
if exited_within "$U" 10; then
    rc=0; wait "$U" || rc=$?
    [[ "$rc" != "0" ]] && ok "--update refuses while a launcher runs" || bad "--update exited 0 while a launcher ran"
else
    bad "--update did not exit within one second"
fi
assert_contains "$(cat "$TMP/running.u.out")" "pid $S" "--update prints the supervisor's pid"
assert_eq "$(tree_hash)" "$HASH0" "installed/ is unchanged"
touch "$STUB_FIX/launcher-release"
rc=0; wait "$S" || rc=$?
assert_eq "$rc" "0" "the supervisor exits with its launcher's code"
assert_eq "$(lock_holder)" "none" "the supervisor releases the lock on exit"

# --- T8: stale lock -----------------------------------------------------------------
echo "T8: a dead holder's lock is taken over"
new_fixture stale
launch --update
OLD=$(current)
DEAD=$(dead_pid)
helper_call _ir_try_lock "$R/build-launcher/lock" "$DEAD" ""
assert_eq "$(lock_holder)" "$DEAD" "the lock is seeded through the helper with a dead pid"
launch --update
assert_eq "$RC" "0" "--update takes the stale lock over and completes"
[[ "$(current)" != "$OLD" ]] && ok "the update installed a new copy" || bad "current did not move"
assert_eq "$(lock_holder)" "none" "the lock is released after the update"

# --- T9: two stale reclaimers ---------------------------------------------------------
echo "T9: two stale reclaimers, 20 rounds"
new_fixture reclaim
launch --update
touch "$STUB_FIX/mv-barrier"
DEAD=$(dead_pid)
parked=0 loser_refused=0 loser_no_cmake=0 holder_ok=0 winner_ok=0 one_new=0
for (( round = 1; round <= 20; round++ )); do
    rm -f "$STUB_FIX/mv-ready" "$STUB_FIX/mv-release"
    PREV=$(current)
    helper_call _ir_try_lock "$R/build-launcher/lock" "$DEAD" ""
    C0=$(cmake_calls)
    "$LAUNCHER" --update > "$TMP/reclaim.1.out" 2>&1 &
    P1=$!
    "$LAUNCHER" --update > "$TMP/reclaim.2.out" 2>&1 &
    P2=$!
    wait_for "$STUB_FIX/mv-ready" 300 && parked=$(( parked + 1 ))
    winner="" loser=""
    for (( i = 0; i < 200; i++ )); do
        if ! kill -0 "$P1" 2>/dev/null; then loser=$P1; winner=$P2; break; fi
        if ! kill -0 "$P2" 2>/dev/null; then loser=$P2; winner=$P1; break; fi
        sleep 0.05
    done
    if [[ -n "$loser" ]]; then
        rc=0; wait "$loser" || rc=$?
        [[ "$rc" != "0" ]] && loser_refused=$(( loser_refused + 1 ))
        [[ "$(( $(cmake_calls) - C0 ))" == "1" ]] && loser_no_cmake=$(( loser_no_cmake + 1 ))
        [[ "$(lock_holder)" == "$winner" ]] && holder_ok=$(( holder_ok + 1 ))
    fi
    touch "$STUB_FIX/mv-release"
    if [[ -n "$winner" ]]; then
        rc=0; wait "$winner" || rc=$?
        [[ "$rc" == "0" ]] && winner_ok=$(( winner_ok + 1 ))
    else
        wait "$P1" 2>/dev/null; wait "$P2" 2>/dev/null
    fi
    NOW=$(current)
    [[ "$NOW" != "$PREV" && "$(installed_dirs)" == "$NOW " ]] && one_new=$(( one_new + 1 ))
done
rm -f "$STUB_FIX/mv-barrier"
assert_eq "$parked" "20" "every round's winner parks on the step-4 barrier"
assert_eq "$loser_refused" "20" "every round's other run exits non-zero while the winner is parked"
assert_eq "$loser_no_cmake" "20" "the refused run makes zero cmake calls (the winner's build is the only one)"
assert_eq "$holder_ok" "20" "_ir_lock_holder names the parked winner"
assert_eq "$winner_ok" "20" "the winner completes after the release"
assert_eq "$one_new" "20" "exactly one new <id> exists after each round"

# --- T10: unique ids -----------------------------------------------------------------
echo "T10: a fixed stamp still yields unique ids"
new_fixture ids
touch "$STUB_FIX/date-fixed"
launch --update
I1=$(current)
launch --update
I2=$(current)
assert_contains "$I1" "20261018T071500Z-" "the <id> carries the UTC stamp"
[[ "$I1" != "$I2" && "$I2" == 20261018T071500Z-* ]] && ok "two sequential updates produce two different <id>s" \
    || bad "ids collided: $I1 $I2"

# --- T11: pass-through -----------------------------------------------------------------
echo "T11: pass-through"
new_fixture passthrough
launch --update
B0=$(builds)
set_codes 5
launch
assert_eq "$RC" "5" "any other exit code ends the loop with that code"
assert_eq "$(builds)" "$B0" "a pass-through exit builds nothing"
assert_eq "$(grep -c ' launch n=' "$STUB_FIX/events.log")" "1" "a pass-through exit launches once"
touch "$STUB_FIX/build-fail"
launch --update
[[ "$RC" != "0" ]] && ok "--update alone exits non-zero on a failed build" || bad "--update exited 0 on a failed build"
new_fixture firstfail
touch "$STUB_FIX/build-fail"
launch
[[ "$RC" != "0" ]] && ok "a failed first-use build exits non-zero" || bad "a failed first-use build exited 0"
[[ ! -e "$INST/current" ]] && ok "a failed first use writes no current" || bad "a failed first use wrote current"

# --- T12: managed macOS app -------------------------------------------------------------
echo "T12: managed macOS app is stable across source updates"
new_fixture "app path with spaces"
touch "$STUB_FIX/uname-darwin"
setup_remote
launch_relative --install-app
assert_eq "$RC" "0" "relative --install-app succeeds on macOS"
APP="$HOME/Applications/Irreden.app"
if [[ -x "$APP/Contents/MacOS/Irreden" && -f "$APP/Contents/Resources/Irreden.icns" ]]; then
    ok "the installed bundle has an executable and icon"
else
    bad "the installed bundle is incomplete"
fi
assert_contains "$(cat "$APP/Contents/Info.plist")" \
    '<key>CFBundleIdentifier</key><string>dev.jakil.irreden.launcher</string>' \
    "the bundle has the stable identifier"
assert_contains "$(cat "$APP/Contents/MacOS/Irreden")" "$R/engine/tools/bin/ir-launcher" \
    "the wrapper records the absolute spaced checkout path"
HASH1=$(bundle_text_hash)
launch --install-app
assert_eq "$RC" "0" "reinstalling the managed app succeeds"
assert_eq "$(bundle_text_hash)" "$HASH1" "identical inputs reproduce the managed text files"
set_codes 0
launch_app_bare_path
assert_eq "$RC" "0" "the installed app restores build tools under Finder's bare PATH"
OLD=$(current)
advance_remote "revision B"
set_codes settle86 0
B0=$(builds)
launch_app
assert_eq "$RC" "0" "the Dock entry follows a clean default branch update"
assert_eq "$(status_field "$STUB_FIX/settled" state)" "ready" "the open window is told the update is ready"
assert_contains "$(nth_launch 1)" "ver=v1" "the launch opens the installed copy first"
assert_eq "$(( $(builds) - B0 ))" "1" "the update builds once; exit 86 reopens without another build"
NEW=$(current)
[[ "$NEW" != "$OLD" ]] && ok "the source revision change installs a new launcher" \
    || bad "the launcher did not refresh after the source update"
assert_contains "$(nth_launch 2)" "ver=v2 irkv=written-by-v1 session=set-in-launch-1" \
    "the updated launcher keeps the settings, those written while it built included"
assert_eq "$(git -C "$R" rev-parse HEAD)" "$(git --git-dir="$REMOTE" rev-parse master)" \
    "the clean default branch fast-forwards to the remote tip"
assert_eq "$(bundle_text_hash)" "$HASH1" "the app path, identity and managed text survive the update"
launch --uninstall-app
assert_eq "$RC" "0" "--uninstall-app removes the managed app"
[[ ! -e "$APP" ]] && ok "the managed app is removed" || bad "the managed app remains"
[[ -d "$R/build-launcher" && -d "$R/.git" ]] && ok "uninstall retains checkout and launcher state" \
    || bad "uninstall removed retained state"

# --- T13: app safety and fallback -------------------------------------------------------
echo "T13: app ownership, platform, source-preservation and fallback arms"
new_fixture app-guards
mkdir -p "$HOME/Applications/Irreden.app"
echo foreign > "$HOME/Applications/Irreden.app/foreign"
touch "$STUB_FIX/uname-darwin"
launch --install-app
[[ "$RC" != "0" ]] && ok "install refuses a foreign bundle" || bad "install replaced a foreign bundle"
launch --uninstall-app
[[ "$RC" != "0" ]] && ok "uninstall refuses a foreign bundle" || bad "uninstall removed a foreign bundle"
assert_eq "$(cat "$HOME/Applications/Irreden.app/foreign")" "foreign" \
    "foreign bundle bytes remain untouched"
rm -rf "$HOME/Applications/Irreden.app"
rm -f "$STUB_FIX/uname-darwin"
touch "$STUB_FIX/uname-linux"
launch --install-app
[[ "$RC" != "0" ]] && ok "install explicitly refuses non-macOS" || bad "install ran on non-macOS"
launch --uninstall-app
[[ "$RC" != "0" ]] && ok "uninstall explicitly refuses non-macOS" || bad "uninstall ran on non-macOS"

new_fixture app-preserve
touch "$STUB_FIX/uname-darwin"
setup_remote
launch --install-app
set_codes settle
launch_app
BASE_CURRENT=$(current)
advance_remote "dirty remote"
echo local > "$R/untracked-local"
STATE_BEFORE=$(snapshot_git_state)
set_codes settle
launch_app
assert_eq "$(snapshot_git_state)" "$STATE_BEFORE" \
    "untracked work preserves the branch, HEAD, index, worktree and local refs"
assert_eq "$(current)" "$BASE_CURRENT" "untracked work keeps the installed launcher"
rm "$R/untracked-local"
echo local >> "$R/CMakePresets.json"
STATE_BEFORE=$(snapshot_git_state)
set_codes settle
launch_app
assert_eq "$(snapshot_git_state)" "$STATE_BEFORE" \
    "tracked modifications preserve the branch, HEAD, index, worktree and local refs"
assert_eq "$(current)" "$BASE_CURRENT" "tracked modifications keep the installed launcher"
git -C "$R" restore CMakePresets.json
git -C "$R" checkout -qb topic
STATE_BEFORE=$(snapshot_git_state)
set_codes settle
launch_app
assert_eq "$(snapshot_git_state)" "$STATE_BEFORE" \
    "another branch preserves the branch, HEAD, index, worktree and local refs"
git -C "$R" checkout -q master
git -C "$R" checkout -q --detach
STATE_BEFORE=$(snapshot_git_state)
set_codes settle
launch_app
assert_eq "$(snapshot_git_state)" "$STATE_BEFORE" \
    "detached HEAD preserves the branch, HEAD, index, worktree and local refs"
git -C "$R" checkout -q master
set_codes settle
launch_app
UPDATED=$(current)
git -C "$R" config user.name fixture
git -C "$R" config user.email fixture@example.invalid
echo local-divergence > "$R/local-only"
git -C "$R" add local-only
git -C "$R" commit -qm "local divergence"
advance_remote "remote divergence"
STATE_BEFORE=$(snapshot_git_state)
set_codes settle
launch_app
assert_eq "$(snapshot_git_state)" "$STATE_BEFORE" \
    "non-fast-forward history preserves the branch, HEAD, index, worktree and local refs"
assert_eq "$(current)" "$UPDATED" "divergence keeps the previously installed launcher"

new_fixture app-fallback
touch "$STUB_FIX/uname-darwin"
setup_remote
launch --install-app
set_codes settle
launch_app
OLD=$(current)
OLD_HEAD=$(git -C "$R" rev-parse HEAD)
git -C "$R" remote set-url origin "$TMP/missing-remote"
set_codes settle
launch_app
assert_eq "$RC" "0" "an unavailable remote still launches offline"
assert_eq "$(git -C "$R" rev-parse HEAD)" "$OLD_HEAD" "offline launch leaves source unchanged"
assert_eq "$(current)" "$OLD" "offline launch keeps the selected installation"
git -C "$R" remote set-url origin "$REMOTE"
advance_remote "build failure revision"
touch "$STUB_FIX/build-fail"
set_codes settle
launch_app
assert_eq "$RC" "0" "a failed refresh build falls back to the selected launcher"
assert_eq "$(current)" "$OLD" "failed refresh does not select a partial runtime"
assert_eq "$(status_field "$STUB_FIX/settled" state) $(status_field "$STUB_FIX/settled" log)" \
    "failed build-launcher/update.log" "failed refresh exposes the actionable update log"
assert_eq "$(status_field "$STUB_FIX/settled" installed)" "$OLD_HEAD" \
    "failed refresh names the installed revision"

new_fixture app-first-fail
touch "$STUB_FIX/uname-darwin" "$STUB_FIX/build-fail"
setup_remote
launch --install-app
launch_app
[[ "$RC" != "0" ]] && ok "first app launch reports a failed initial build" \
    || bad "first app launch hid the failed initial build"
[[ ! -e "$INST/current" ]] && ok "first-use failure selects no partial runtime" \
    || bad "first-use failure selected a runtime"

# --- T14: Dock sessions -----------------------------------------------------------------
#
# One function per row, each on its own fixture and lock root. They read the
# process table and need job control, which native Windows has neither of; the
# Dock app is macOS only.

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

dock_window_first() {
    echo "T14: the window opens before the build, which waits without holding slots"
    local rc
    dock_fixture window-first
    advance_remote "revision B"
    hold_slots 11
    set_codes hold
    : > "$STUB_FIX/cmake.log"
    start_supervisor
    wait_for "$STUB_FIX/launcher-up" 50 && ok "the launcher starts within 5 s of a launch whose build must wait" \
        || bad "the launcher did not start within 5 s"
    wait_until 150 has_descendant "$S" "ir-acquire cpu 4 " \
        && ok "the background build asks for 4 of 14 slots" || bad "no 4-slot request below the supervisor"
    assert_eq "$(launcher_builds)" "0" "no build ran before the window"
    rc=0
    "$R/engine/tools/bin/ir-acquire" --timeout 5 cpu 2 -- true 2>/dev/null || rc=$?
    assert_eq "$rc" "0" "a two-slot request is granted while the launcher build waits"
    assert_contains "$(nth_launch 1)" "jobs=10 status=[state=checking installed=$(git -C "$R" rev-parse HEAD~1) " \
        "the launcher gets the other 10 slots and a status naming the installed revision"
    release_slots
    wait_until 150 status_is ready && ok "the status reaches ready with the window still open" \
        || bad "status: $(cat "$STATUS")"
    assert_contains "$(cat "$STUB_FIX/cmake.log")" "-j4 --target IRLauncher" "the build runs with the jobs it acquired"
    assert_contains "$(nth_launch 1)" "dir=$(current) " "current still names the open copy"
    touch "$STUB_FIX/launcher-release"
    supervisor_rc 100
    assert_eq "$RC" "0" "a normal quit exits 0"
    assert_eq "$(cat "$INST/$(current)/scripts/version")" "v2" "a normal quit leaves current on the new copy"
    assert_eq "$(grep -c ' launch n=' "$STUB_FIX/events.log")" "1" "a normal quit reopens nothing"
}

dock_hanging_remote() {
    echo "T14: a remote that hangs delays nothing"
    local before
    dock_fixture hanging-remote
    hang_remote
    set_codes hold
    start_supervisor
    wait_for "$STUB_FIX/launcher-up" 50 && ok "the launcher starts within 5 s" || bad "the launcher waited for the remote"
    wait_until 100 has_descendant "$S" "sleep 299" || bad "the fetch is not running"
    before=$(descendants "$S")
    touch "$STUB_FIX/launcher-release"
    supervisor_rc 100
    assert_eq "$RC" "0" "quitting cancels the fetch"
    assert_eq "$(still_alive $before)" "" "nothing of the session outlives the quit"
}

dock_cancel() {
    echo "T14: quitting during the build cancels it"
    local before old
    dock_fixture cancel
    old=$(current)
    advance_remote "revision B"
    touch "$STUB_FIX/build-hold"
    set_codes hold
    start_supervisor
    wait_for "$STUB_FIX/build-up" 150 || bad "the background build never started"
    before=$(descendants "$S")
    touch "$STUB_FIX/launcher-release"
    supervisor_rc 100
    assert_eq "$RC" "0" "the supervisor exits with the launcher's code"
    assert_eq "$(still_alive $before)" "" "the build is gone"
    assert_eq "$(current)" "$old" "current keeps the old copy"
    assert_contains "$(cat "$LAUNCH_LOG")" "outcome state=cancelled" "the cancelled update is logged"
}

dock_update_while_building() {
    echo "T14: Update pressed while the build runs finishes that build"
    dock_fixture update-early
    advance_remote "revision B"
    touch "$STUB_FIX/build-hold"
    set_codes hold86 0
    : > "$STUB_FIX/cmake.log"
    start_supervisor
    wait_for "$STUB_FIX/build-up" 150 || bad "the background build never started"
    touch "$STUB_FIX/launcher-release"
    wait_for "$STUB_FIX/notice-up" 100 && ok "a notice covers the wait" || bad "no notice while the build finishes"
    touch "$STUB_FIX/build-release"
    supervisor_rc 200
    assert_eq "$RC" "0" "the session ends with the reopened copy's code"
    assert_contains "$(nth_launch 2)" "ver=v2" "the new copy reopens"
    assert_eq "$(launcher_builds)" "1" "no second build starts"
}

progress_is() { [[ "$(status_field "$STATUS" percent)" == "$1" ]]; }

dock_build_progress() {
    echo "T14: the status file follows the build"
    dock_fixture progress-old-copy
    advance_remote "revision B"
    touch "$STUB_FIX/build-hold"
    echo "[ 42%] Building CXX object b.o" > "$STUB_FIX/build-says"
    set_codes hold
    start_supervisor
    wait_for "$STUB_FIX/build-up" 150 || bad "the background build never started"
    wait_until 50 status_is updating || bad "the update never started"
    cp "$STATUS" "$STUB_FIX/status-at-start"
    sleep 2.5
    assert_eq "$(cat "$STATUS")" "$(cat "$STUB_FIX/status-at-start")" \
        "a copy that cannot show progress is told none"
    touch "$STUB_FIX/build-release"
    wait_until 200 status_is ready || bad "the old copy's update was never staged"
    touch "$STUB_FIX/launcher-release"
    supervisor_rc 200
    assert_eq "$RC" "0" "the old copy's session ends with the launcher's code"

    dock_fixture progress
    # The line live_shows_progress looks for in the live copy.
    echo 'percent = "", elapsed = ""' > "$INST/$(current)/scripts/update_status.lua"
    advance_remote "revision B"
    touch "$STUB_FIX/build-hold"
    set_codes hold
    start_supervisor
    wait_for "$STUB_FIX/build-up" 150 || bad "the background build never started"
    wait_until 50 status_is updating || bad "the update never started"
    assert_eq "$(status_field "$STATUS" percent)" "" "no percent before the build prints one"
    echo "[1/4] Building CXX object a.o" >> "$STUB_FIX/build-says"
    wait_until 100 progress_is 25 && ok "a ninja step count reads as a percent" \
        || bad "percent after [1/4]: '$(status_field "$STATUS" percent)'"
    echo "[ 42%] Building CXX object b.o" >> "$STUB_FIX/build-says"
    wait_until 100 progress_is 42 && ok "a make percent is read" \
        || bad "percent after [ 42%]: '$(status_field "$STATUS" percent)'"
    assert_eq "$(status_field "$STATUS" state) $(status_field "$STATUS" reason)" \
        "updating the installed copy is behind the source" "the progress keeps the state and the reason"
    [[ "$(status_field "$STATUS" elapsed)" =~ ^[0-9]+$ ]] && ok "the elapsed seconds are written" \
        || bad "elapsed: '$(status_field "$STATUS" elapsed)'"
    echo "[ 30%] Built target c" >> "$STUB_FIX/build-says"
    sleep 2.5
    assert_eq "$(status_field "$STATUS" percent)" "42" "the percent never falls"
    echo "[100%] Linking CXX executable IRLauncher" >> "$STUB_FIX/build-says"
    wait_until 100 progress_is 99 && ok "a build still running stops at 99" \
        || bad "percent after [100%]: '$(status_field "$STATUS" percent)'"
    touch "$STUB_FIX/build-release"
    wait_until 200 status_is ready || bad "the update was never staged"
    assert_eq "$(status_field "$STATUS" percent)|$(status_field "$STATUS" elapsed)" "|" \
        "a staged copy carries no progress"
    touch "$STUB_FIX/launcher-release"
    supervisor_rc 200
    assert_eq "$RC" "0" "the session ends with the launcher's code"
}

dock_same_build() {
    echo "T14: a build that matches the installed copy is no update"
    local id old new again
    dock_fixture same-build
    id=$(current)
    old=$(git -C "$R" rev-parse HEAD)
    advance_remote "revision B"
    touch "$STUB_FIX/build-same"
    set_codes settle
    : > "$STUB_FIX/cmake.log"
    launch --app-supervise
    new=$(git -C "$R" rev-parse HEAD)
    assert_eq "$RC" "0" "the session ends with the launcher's code"
    [[ "$new" != "$old" ]] && ok "the source advanced under the open copy" || bad "the source did not advance"
    assert_eq "$(launcher_builds)" "1" "the new source is built once"
    assert_eq "$(status_field "$STUB_FIX/settled" state)" "current" "the window is told the copy is current"
    assert_eq "$(status_field "$STUB_FIX/settled" installed) $(status_field "$STUB_FIX/settled" source)" \
        "$new $new" "and that it is at the new revision"
    assert_eq "$(current) $(installed_dirs)" "$id $id " "the open copy stays the only copy"
    [[ ! -e "$R/build-launcher/staged" ]] && ok "nothing is left staged" || bad "a staged copy is still named"
    assert_eq "$(cat "$INST/$id/irreden-source-revision")" "$new" "the copy records the source that was built"
    assert_contains "$(cat "$LAUNCH_LOG")" "outcome state=current installed=$new source=$new reason=the build matches the installed copy" \
        "the log says why no update followed the build"
    assert_eq "$(grep -c ' launch n=' "$STUB_FIX/events.log")" "1" "nothing reopens"
    set_codes settle
    launch --app-supervise
    assert_eq "$(launcher_builds)" "1" "the next launch builds nothing"
    assert_eq "$(status_field "$STUB_FIX/settled" state)" "current" "and reads current"

    # An update the user asks for is installed whatever it holds.
    set_codes settle86 0
    launch --app-supervise
    assert_eq "$RC" "0" "a requested update of an unchanged copy ends cleanly"
    again=$(current)
    [[ "$again" != "$id" ]] && ok "a requested update installs its build" || bad "the requested build was dropped"
    assert_eq "$(installed_dirs)" "$again " "and replaces the old copy"

    advance_remote "revision C"
    touch "$STUB_FIX/mv-revision-fail"
    set_codes settle
    : > "$STUB_FIX/cmake.log"
    launch --app-supervise
    assert_eq "$(status_field "$STUB_FIX/settled" state)" "current" "a revision that cannot be written still ends current"
    assert_eq "$(cat "$INST/$again/irreden-source-revision")" "$new" "the copy keeps its old revision"
    [[ ! -e "$INST/revision.tmp" ]] && ok "no half-written revision is left" || bad "revision.tmp was left behind"
    rm -f "$STUB_FIX/mv-revision-fail"
    set_codes settle
    launch --app-supervise
    assert_eq "$(launcher_builds)" "2" "the next launch builds that source again"
    assert_eq "$(cat "$INST/$again/irreden-source-revision")" "$(git -C "$R" rev-parse HEAD)" "and records it"

    rm -f "$STUB_FIX/build-same"
    advance_remote "revision D"
    set_codes settle
    launch --app-supervise
    assert_eq "$(status_field "$STUB_FIX/settled" state)" "ready" "a build that differs is still an update"
    [[ "$(current)" != "$again" ]] && ok "which a normal quit installs" || bad "the differing build was not installed"

    # The first build puts the entry in the installed copy, the second meets it there.
    touch "$STUB_FIX/build-same" "$STUB_FIX/build-unreadable"
    advance_remote "revision E"
    set_codes settle
    launch --app-supervise
    again=$(current)
    [[ -L "$INST/$again/data/dangling" ]] && ok "the installed copy holds an entry that cannot be read" \
        || bad "the fixture's unreadable entry was not installed"
    advance_remote "revision F"
    set_codes settle
    launch --app-supervise
    assert_eq "$(status_field "$STUB_FIX/settled" state)" "ready" \
        "a copy the comparison could not read through is not called the same"
}

dock_broken_copy() {
    echo "T14: a broken installed copy is replaced"
    dock_fixture broken
    advance_remote "revision B"
    set_codes 1 0
    launch --app-supervise
    assert_eq "$RC" "0" "the session ends with the new copy's code"
    assert_contains "$(nth_launch 2)" "ver=v2" "the new copy is installed and opened"
    assert_eq "$(cat "$STUB_FIX/launches")" "2" "it is opened once"
    assert_contains "$(cat "$STUB_FIX/events.log")" "notice-closed" "the notice is gone"

    dock_fixture broken-twice
    advance_remote "revision B"
    set_codes 1 1 0
    launch --app-supervise
    assert_eq "$RC $(cat "$STUB_FIX/launches")" "1 2" "a new copy that fails too ends the session"
}

dock_first_build() {
    echo "T14: the first build shows a notice"
    local open build closed before
    new_fixture first-build
    touch "$STUB_FIX/uname-darwin"
    setup_remote
    set_codes 0
    launch --app-supervise
    assert_eq "$RC" "0" "the first launch builds, installs and opens"
    open=$(grep -n ' notice-open ' "$STUB_FIX/events.log" | head -n 1 | cut -d: -f1)
    build=$(grep -n -- "--build .* --target IRLauncher" "$STUB_FIX/events.log" | head -n 1 | cut -d: -f1)
    closed=$(grep -n ' notice-closed' "$STUB_FIX/events.log" | head -n 1 | cut -d: -f1)
    if [[ -n "$open" && -n "$build" && -n "$closed" ]] && (( open < build && build < closed )); then
        ok "the notice opens before the build and closes after it"
    else
        bad "notice open=$open build=$build closed=$closed"
    fi

    new_fixture first-stop
    touch "$STUB_FIX/uname-darwin" "$STUB_FIX/build-hold"
    setup_remote
    start_supervisor
    wait_for "$STUB_FIX/build-up" 150 || bad "the first build never started"
    wait_for "$STUB_FIX/notice-up" 100 || bad "no notice"
    before=$(descendants "$S")
    touch "$STUB_FIX/notice-stop"
    supervisor_rc 100
    assert_eq "$RC" "0" "Stop ends the launch"
    assert_eq "$(still_alive $before)" "" "Stop ends the build"
    assert_eq "$(current)" "<none>" "a stopped first build installs nothing"

    new_fixture first-no-notice
    touch "$STUB_FIX/uname-darwin" "$STUB_FIX/notice-fail"
    setup_remote
    set_codes 0
    launch --app-supervise
    assert_eq "$RC $(cat "$STUB_FIX/launches")" "0 1" "a notice that cannot be shown does not stop the build"
}

# stop_case <stage> <SIG> <rc>
stop_case() {
    local stage="$1" sig="$2" want="$3" before rc
    dock_fixture "stop-$stage-$sig"
    set_codes hold
    case "$stage" in
        refresh) hang_remote ;;
        lock) advance_remote "revision B"; hold_slots 11 ;;
        build) advance_remote "revision B"; touch "$STUB_FIX/build-hold" ;;
        launcher) set_codes build ;;
    esac
    start_supervisor
    wait_for "$STUB_FIX/launcher-up" 100
    case "$stage" in
        refresh) wait_until 100 has_descendant "$S" "sleep 299" ;;
        lock) wait_until 150 has_descendant "$S" "ir-acquire cpu 4 " ;;
        build) wait_for "$STUB_FIX/build-up" 150 ;;
        launcher) wait_for "$STUB_FIX/launcher-build" 100 && wait_until 150 status_is current ;;
    esac || bad "$sig in $stage: the stage was never reached"
    before=$(descendants "$S")
    kill -"$sig" "$S"
    supervisor_rc 100
    assert_eq "$RC" "$want" "$sig in $stage: the supervisor ends"
    [[ -n "$before" ]] || bad "$sig in $stage: nothing was running"
    assert_eq "$(still_alive $before)" "" "$sig in $stage: no process is left"
    assert_eq "$(lock_holder)" "none" "$sig in $stage: the launcher lock is free"
    rc=0
    IR_CPU_BUDGET=14 "$R/engine/tools/bin/ir-acquire" --timeout 5 \
        cpu "$([[ "$stage" == lock ]] && echo 3 || echo 14)" -- true 2>/dev/null || rc=$?
    assert_eq "$rc" "0" "$sig in $stage: every slot it wanted is free"
    [[ "$stage" != lock ]] || release_slots
}

dock_nothing_survives() {
    echo "T14: a signal ends everything the supervisor started"
    local stage
    for stage in refresh lock build launcher; do
        stop_case "$stage" TERM 143
        stop_case "$stage" INT 130
    done
}

dock_signal_in_merge() {
    echo "T14: a signal never interrupts the fast-forward"
    local i
    dock_fixture merge
    git -C "$R" config filter.slow.clean cat
    git -C "$R" config filter.slow.smudge "sh -c 'sleep 0.1; cat'"
    mkdir -p "$R/.git/info"
    echo '*.slow filter=slow' > "$R/.git/info/attributes"
    for (( i = 0; i < 12; i++ )); do echo "file $i" > "$REMOTE_WORK/f$i.slow"; done
    git -C "$REMOTE_WORK" add .
    advance_remote "slow files"
    set_codes hold
    start_supervisor
    # The second of the twelve files: the tree is part new, part old.
    wait_for "$R/f1.slow" 150 || bad "the fast-forward never started"
    kill -TERM "$S"
    supervisor_rc 150
    assert_eq "$RC" "143" "the supervisor ends"
    assert_eq "$(git -C "$R" status --porcelain)" "" "the checkout is clean"
    assert_eq "$(git -C "$R" rev-parse HEAD)" "$(git --git-dir="$REMOTE" rev-parse master)" \
        "the fast-forward completed"
}

dock_staged_survives() {
    echo "T14: a staged copy outlives an interrupted supervisor"
    local built
    dock_fixture staged
    advance_remote "revision B"
    set_codes hold
    start_supervisor
    wait_until 200 status_is ready || bad "the update was never staged"
    kill -TERM "$S"
    supervisor_rc 100
    built=$(builds)
    set_codes settle
    launch --app-supervise
    assert_contains "$(nth_launch 1)" "ver=v2" "the next launch opens the staged copy"
    assert_eq "$(builds)" "$built" "without another build"
}

dock_log_and_status() {
    echo "T14: every decision is on disk and a stale copy says so"
    local old size
    dock_fixture log-skipped
    old=$(git -C "$R" rev-parse HEAD)
    git -C "$R" commit -q --allow-empty -m "local revision"
    touch "$R/untracked-local"
    set_codes settle
    launch --app-supervise
    assert_contains "$(nth_launch 1)" "statusfile=build-launcher/launch-status" \
        "the launcher is given the status file"
    assert_eq "$(status_field "$STUB_FIX/settled" state) $(status_field "$STUB_FIX/settled" installed)" \
        "skipped $old" "a skipped update names the installed revision"
    assert_eq "$(status_field "$STUB_FIX/settled" reason)" "checkout has local changes" "and the reason"
    assert_log_fields "skipped refresh" skipped no skipped

    dock_fixture log-update
    advance_remote "revision B"
    set_codes settle
    launch --app-supervise
    assert_log_fields "refresh and update" advanced yes installed
    set_codes settle
    launch --app-supervise
    assert_eq "$(status_field "$STUB_FIX/settled" state)" "current" "an up-to-date copy reads current"

    dock_fixture log-failed
    advance_remote "revision B"
    touch "$STUB_FIX/build-fail"
    set_codes settle
    launch --app-supervise
    assert_log_fields "failed update" advanced yes failed

    dock_fixture banner-argument
    set_codes 0
    launch --app-supervise
    assert_absent "$(nth_launch 1)" "--update-failed" "a current copy gets no banner argument"
    git -C "$R" commit -q --allow-empty -m "local revision"
    touch "$R/untracked-local"
    set_codes 0
    launch --app-supervise
    assert_contains "$(nth_launch 1)" "--supervised --update-failed build-launcher/launch.log" \
        "one that is behind gets it, with the launch log"
    touch "$STUB_FIX/build-fail"
    set_codes 86 0
    launch --app-supervise
    assert_contains "$(nth_launch 2)" "--supervised --update-failed build-launcher/update.log" \
        "and after a failed update, with the build log"

    dock_fixture log-bound
    yes "2026-01-01T00:00:00Z 1 note filler" | head -c 300000 > "$LAUNCH_LOG"
    launch --update
    size=$(wc -c < "$LAUNCH_LOG" | tr -d ' ')
    (( size > 100000 && size < 262144 )) && ok "the log is cut, not emptied" || bad "launch.log is $size bytes"
    assert_contains "$(head -n 1 "$LAUNCH_LOG")" "2026-01-01T00:00:00Z 1 note filler" "it starts at a whole line"
    set_codes hold
    start_supervisor
    wait_for "$STUB_FIX/launcher-up" 100
    launch --app-supervise
    assert_eq "$RC" "1" "a second Dock launch is refused"
    assert_contains "$(cat "$LAUNCH_LOG")" "outcome state=refused" "and the refusal is logged"
    touch "$STUB_FIX/launcher-release"
    supervisor_rc 150
}

dock_build_share() {
    echo "T14: the launcher build's share of the CPU budget"
    new_fixture share
    IR_CPU_BUDGET=14 launch --update
    IR_CPU_BUDGET=4 launch --update
    IR_CPU_BUDGET=1 launch --update
    IR_CPU_BUDGET=14 IR_BUILD_JOBS=2 launch --update
    assert_eq "$(sed -n 's/.* -j\([0-9]*\) --target IRLauncher$/\1/p' "$STUB_FIX/cmake.log" | tr '\n' ' ')" \
        "4 2 1 2 " "4 at budget 14, 2 at 4, 1 at 1, and an explicit IR_BUILD_JOBS wins"
    dock_fixture share-window
    set_codes 0
    IR_CPU_BUDGET=14 IR_BUILD_JOBS=2 launch --app-supervise
    assert_contains "$(nth_launch 1)" "jobs=2 " "an explicit IR_BUILD_JOBS reaches a Build in the window"
}

dock_source_moves() {
    echo "T14: a copy is stamped with the revision it was built from"
    local built
    dock_fixture moving
    built=$(git -C "$R" rev-parse HEAD)
    touch "$STUB_FIX/build-hold"
    "$LAUNCHER" --update > "$STUB_FIX/update.out" 2>&1 &
    S=$!
    wait_for "$STUB_FIX/build-up" 150 || bad "the build never started"
    git -C "$R" commit -q --allow-empty -m "moved during the build"
    touch "$STUB_FIX/build-release"
    supervisor_rc 150
    assert_eq "$RC" "0" "the update completes"
    assert_eq "$(cat "$INST/$(current)/irreden-source-revision")" "$built" "the stamp is the revision before the build"

    rm -f "$STUB_FIX/build-hold" "$R/build-launcher/Makefile"
    launch --update
    assert_eq "$RC" "0" "a tree whose configure was cut short is configured again"
}

# --- T16: nested checkouts --------------------------------------------------------------

# nested_skips <label> <reason> — a session leaves the checkout as it was and
# reports why.
nested_skips() {
    local before
    before=$(nested_state)
    dock_session settle
    assert_eq "$RC" "0" "$1: the session ends normally"
    assert_eq "$(nested_state)" "$before" "$1: the checkout is byte-identical"
    assert_eq "$(checkout_field "$STUB_FIX/checkouts-settled-1" state) $(checkout_field "$STUB_FIX/checkouts-settled-1" reason)" \
        "skipped $2" "$1: the window is told it was skipped and why"
    assert_contains "$(grep ' nested checkout=inner ' "$LAUNCH_LOG" | tail -n 1)" \
        "result=skipped branch=$(git -C "$N" symbolic-ref --quiet --short HEAD 2>/dev/null) before=$(nested_head) after=$(nested_head) reason=$2" \
        "$1: the log names the reason and both revisions"
}

nested_refresh() {
    echo "T16: a nested checkout follows the branch it is on"
    local old line
    dock_fixture nested
    add_nested inner
    old=$(nested_head)
    advance_nested main "nested B"
    dock_session settle
    assert_eq "$RC" "0" "the session ends normally"
    assert_eq "$(nested_head)" "$(origin_head main)" "a clean checkout behind origin is fast-forwarded"
    assert_eq "$(cat "$N/content")" "nested B" "its files are origin's"
    line=$(grep ' nested checkout=inner ' "$LAUNCH_LOG" | tail -n 1)
    assert_contains "$line" "result=advanced branch=main before=$old after=$(origin_head main) reason=none" \
        "the log names the checkout, branch and both revisions"
    assert_eq "$(checkout_field "$STUB_FIX/checkouts-settled-1" checkout) $(checkout_field "$STUB_FIX/checkouts-settled-1" state) $(checkout_field "$STUB_FIX/checkouts-settled-1" revision)" \
        "inner advanced $(origin_head main)" "the window is told the checkout advanced, and to what"
    assert_contains "$(grep ' env n=1 ' "$STUB_FIX/events.log")" \
        "checkouts=build-launcher/checkouts request=build-launcher/checkout-request" \
        "the launcher is given the checkouts file and the request file"
    assert_contains "$(cat "$STUB_FIX/checkouts-settled-1")" "option=main" "the branch is offered"

    dock_session settle
    assert_eq "$(checkout_field "$STUB_FIX/checkouts-settled-1" state)" "current" "a checkout at origin's revision reads current"

    git -C "$N" switch -q -c feature
    git -C "$N" push -q -u origin feature
    old=$(nested_head)
    advance_nested feature "nested C"
    dock_session settle
    assert_eq "$(nested_branch) $(nested_head)" "feature $(origin_head feature)" \
        "a branch other than origin's default is followed the same way"
    assert_contains "$(grep ' nested checkout=inner ' "$LAUNCH_LOG" | tail -n 1)" \
        "result=advanced branch=feature before=$old after=$(origin_head feature)" "and logged"
    assert_eq "$(checkout_field "$STUB_FIX/checkouts-settled-1" branch) $(checkout_field "$STUB_FIX/checkouts-settled-1" state)" \
        "feature advanced" "and reported"

    advance_nested feature "nested D"
    echo "edited" >> "$N/content"
    nested_skips "a modified file" "checkout has local changes"
    git -C "$N" checkout -q -- content
    echo "new" > "$N/untracked"
    nested_skips "an untracked file" "checkout has local changes"
    rm -f "$N/untracked"
    git -C "$N" switch -q -c local-only
    nested_skips "a branch origin lacks" "branch is not on origin"
    git -C "$N" switch -q --detach
    nested_skips "a detached HEAD" "checkout is not on a branch"
    git -C "$N" switch -q feature
    git -C "$N" commit -q --allow-empty -m "local work"
    nested_skips "diverged history" "local and remote history are not fast-forward compatible"

    git -C "$N" switch -q main
    git -C "$N" commit -q --allow-empty -m "ahead of origin"
    old=$(nested_state)
    dock_session settle
    assert_eq "$(nested_state)" "$old" "a branch ahead of origin is left alone"
    assert_eq "$(checkout_field "$STUB_FIX/checkouts-settled-1" state) $(checkout_field "$STUB_FIX/checkouts-settled-1" reason)" \
        "current branch has commits origin lacks" "and reads current, with the reason"
}

nested_offline() {
    echo "T16: a nested fetch that fails changes nothing else"
    local before
    dock_fixture nested-offline
    add_nested inner
    git -C "$N" remote set-url origin "$TMP/missing-nested-remote"
    advance_remote "revision B"
    before=$(nested_state)
    dock_session settle
    assert_eq "$RC" "0" "the session ends normally"
    assert_eq "$(nested_state)" "$before" "the checkout is byte-identical"
    assert_eq "$(checkout_field "$STUB_FIX/checkouts-settled-1" state) $(checkout_field "$STUB_FIX/checkouts-settled-1" reason)" \
        "skipped fetch failed; continuing offline" "the window is told the fetch failed"
    assert_log_fields "the engine refresh" advanced yes ready
    assert_eq "$(status_field "$STUB_FIX/settled" state)" "ready" "the launcher's own update still completes"
    assert_eq "$(cat "$INST/$(current)/scripts/version")" "v2" "and is installed at quit"
}

nested_none() {
    echo "T16: a checkout with no nested checkout"
    dock_fixture nested-none
    mkdir -p "$R/creations/plain" "$R/creations/worktree" "$R/.git/info"
    echo "gitdir: elsewhere" > "$R/creations/worktree/.git"
    echo 'creations/' >> "$R/.git/info/exclude"
    dock_session settle
    assert_eq "$RC" "0" "the session ends normally"
    [[ -f "$R/build-launcher/checkouts" && ! -s "$R/build-launcher/checkouts" ]] \
        && ok "the checkouts file is written empty" || bad "checkouts: $(cat "$R/build-launcher/checkouts" 2>&1)"
    assert_absent "$(cat "$LAUNCH_LOG")" " nested checkout=" "a plain directory and a worktree are not nested checkouts"
}

nested_pruned() {
    echo "T16: a branch origin deleted is neither followed nor offered"
    dock_fixture nested-pruned
    add_nested inner
    git -C "$N" switch -q -c gone
    git -C "$N" push -q -u origin gone
    advance_nested gone "gone B"
    advance_nested stale-remote "stale work"
    git -C "$N" fetch -q origin
    assert_eq "$(git -C "$N" rev-parse refs/remotes/origin/gone)" "$(origin_head gone)" \
        "the checkout has fetched the newer tip of the branch it is on"
    git --git-dir="$N_REMOTE" update-ref -d refs/heads/gone
    git --git-dir="$N_REMOTE" update-ref -d refs/heads/stale-remote
    nested_skips "a branch deleted at origin" "branch is not on origin"
    assert_absent "$(cat "$STUB_FIX/checkouts-settled-1")" "option=stale-remote" \
        "a branch only origin had is no longer offered"
    assert_contains "$(cat "$STUB_FIX/checkouts-settled-1")" "option=gone" \
        "the local branch is still offered"
}

nested_same_name_tag() {
    echo "T16: a tag that shares the branch's name changes nothing"
    dock_fixture nested-tag
    add_nested inner
    git -C "$N" tag main
    git -C "$N" tag origin/main
    git -C "$R" tag master
    git -C "$R" tag origin/master
    advance_nested main "nested B"
    # Where a branch read as `heads/main` would lead.
    advance_nested other "another branch"
    git --git-dir="$N_REMOTE" update-ref refs/heads/heads/main "$(origin_head other)"
    advance_nested topic "topic work"
    advance_remote "revision B"
    dock_session settle
    assert_eq "$(nested_head)" "$(origin_head main)" "the checkout is fast-forwarded to origin's branch, not the tag's namesake"
    assert_eq "$(checkout_field "$STUB_FIX/checkouts-settled-1" branch) $(checkout_field "$STUB_FIX/checkouts-settled-1" state)" \
        "main advanced" "the window is told the branch by its own name"
    assert_eq "$(git -C "$R" rev-parse HEAD)" "$(git --git-dir="$REMOTE" rev-parse refs/heads/master)" \
        "the engine checkout is fast-forwarded past its own tags"
    assert_log_fields "the engine refresh" advanced yes ready

    git -C "$N" tag topic main
    switch_request 'checkout=inner\nbranch=topic\n'
    dock_session switch settle
    assert_eq "$(git -C "$N" symbolic-ref HEAD) $(nested_head)" "refs/heads/topic $(origin_head topic)" \
        "a switch creates the branch, not a checkout of the tag"
    switch_request 'checkout=inner\nbranch=main\n'
    dock_session switch settle
    assert_eq "$(git -C "$N" symbolic-ref HEAD) $(nested_head)" "refs/heads/main $(origin_head main)" \
        "and a switch back lands on the branch"
}

nested_options_cap() {
    echo "T16: a request may name only a branch the window offers"
    local i shown
    dock_fixture nested-cap
    add_nested inner
    for i in $(seq 1 25); do
        GIT_COMMITTER_DATE="2001-01-$(printf '%02d' "$i")T00:00:00Z" \
            git -C "$N" commit-tree -m "b$i" "$(git -C "$N" write-tree)" > "$STUB_FIX/oid"
        git -C "$N" branch "b$i" "$(cat "$STUB_FIX/oid")"
    done
    switch_request 'checkout=inner\nbranch=b2\n'
    switch_refused "a real branch past the offered ones" "refused a branch switch: inner does not offer that branch"
    shown=$(grep '^option=' "$STUB_FIX/checkouts-settled-2")
    assert_eq "$(printf '%s\n' "$shown" | wc -l | tr -d ' ') $(printf '%s\n' "$shown" | sed -n '1p;$p' | tr '\n' ' ')" \
        "24 option=main option=b3 " "24 are offered, the current one first and the oldest left out"
    switch_request 'checkout=inner\nbranch=b3\n'
    dock_session switch settle
    assert_eq "$(nested_branch)" "b3" "the last one offered can be switched to"
}

# track_upstream <branch> — origin's <branch>, created from main when origin
# has none, starts tracking local.cfg.
track_upstream() {
    git -C "$N_WORK" fetch -q origin
    if git -C "$N_WORK" show-ref --verify --quiet "refs/remotes/origin/$1"; then
        git -C "$N_WORK" checkout -q -B "$1" "origin/$1"
    else
        git -C "$N_WORK" checkout -q -B "$1" origin/main
    fi
    echo "theirs" > "$N_WORK/local.cfg"
    git -C "$N_WORK" add local.cfg
    git -C "$N_WORK" commit -qm "track local.cfg"
    git -C "$N_WORK" push -q origin "$1"
}

nested_ignored() {
    echo "T16: an ignored local file survives a refresh and a switch"
    local before
    dock_fixture nested-ignored
    add_nested inner
    mkdir -p "$N/.git/info"
    echo 'local.cfg' >> "$N/.git/info/exclude"
    echo "mine" > "$N/local.cfg"
    assert_eq "$(git -C "$N" status --porcelain --untracked-files=normal)" "" \
        "git status does not show the ignored file"

    track_upstream tracked
    git -C "$N" fetch -q origin
    before=$(nested_state)
    switch_request 'checkout=inner\nbranch=tracked\n'
    dock_session switch settle
    assert_eq "$RC $(launches)" "0 2" "a switch onto a branch that tracks the file reopens the launcher once"
    assert_eq "$(nested_state)" "$before" "the switch leaves the file, the index, HEAD and the branches as they were"
    assert_eq "$(cat "$N/local.cfg")" "mine" "the ignored file keeps its content"
    assert_contains "$(checkout_field "$STUB_FIX/checkouts-settled-2" notice)" \
        "could not switch inner to tracked (git exit 1)" "the next window is told the switch failed"

    track_upstream main
    nested_skips "an ignored file origin now tracks" "fast-forward failed"
    assert_eq "$(cat "$N/local.cfg")" "mine" "the ignored file keeps its content"

    rm -f "$N/local.cfg"
    dock_session settle
    assert_eq "$(nested_head) $(cat "$N/local.cfg")" "$(origin_head main) theirs" \
        "with the file gone the same refresh advances"
}

# switch_request <text> — what the stub launcher asks the supervisor for.
switch_request() { printf '%b' "$1" > "$STUB_FIX/request"; }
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

nested_switch() {
    echo "T16: the launcher switches a nested checkout's branch"
    local before
    dock_fixture nested-switch
    add_nested inner
    advance_nested feature "feature work"
    git -C "$N" fetch -q origin
    git -C "$N" branch -q --track feature origin/feature
    advance_nested remote-only "remote work"

    switch_request 'checkout=inner\nbranch=feature\n'
    dock_session switch settle
    assert_eq "$RC $(launches)" "0 2" "a switch reopens the launcher once and ends with its code"
    assert_eq "$(nested_branch) $(cat "$N/content")" "feature feature work" "the checkout is on the branch asked for"
    assert_eq "$(checkout_field "$STUB_FIX/checkouts-settled-2" notice)" "switched inner to feature" \
        "the next window is told the switch happened"
    assert_eq "$(checkout_field "$STUB_FIX/checkouts-settled-2" branch)" "feature" "and reads the new branch"
    assert_contains "$(cat "$LAUNCH_LOG")" " switch switched inner to feature" "the switch is logged"
    assert_absent "$(nth_launch 2)" "--update-failed" "the reopened launcher shows no failure"
    dock_session settle
    assert_eq "$(checkout_field "$STUB_FIX/checkouts-settled-1" notice)" "" "the outcome is shown by one session only"

    switch_request 'checkout=inner\nbranch=remote-only\n'
    dock_session settleswitch settle
    assert_eq "$(nested_branch) $(nested_head)" "remote-only $(origin_head remote-only)" \
        "a branch only origin has is checked out"
    assert_eq "$(git -C "$N" rev-parse --abbrev-ref 'remote-only@{upstream}')" "origin/remote-only" \
        "as a local branch that tracks it"

    switch_request 'checkout=ghost\nbranch=main\n'
    switch_refused "an undiscovered checkout" "refused a branch switch: the request names no nested checkout"
    switch_request 'checkout=../creations/inner\nbranch=main\n'
    switch_refused "a path for a name" "refused a branch switch: the request names no nested checkout"
    switch_request 'checkout=inner\nbranch=nowhere\n'
    switch_refused "an unlisted branch" "refused a branch switch: inner does not offer that branch"
    switch_request 'checkout=inner\nbranch=--orphan\n'
    switch_refused "an option for a branch" "refused a branch switch: inner does not offer that branch"
    switch_request 'checkout=inner\nbranch=remote-only\n'
    switch_refused "the branch it is on" "inner is already on remote-only"
    switch_request 'checkout=inner\n'
    switch_refused "a request with one line" "ignored a branch switch request that could not be read"
    switch_request 'checkout=inner\nbranch=main\nbranch=feature\n'
    switch_refused "a request with three lines" "ignored a branch switch request that could not be read"
    switch_request 'checkout=inner\nbranch=main\n\n'
    switch_refused "a blank third line" "ignored a branch switch request that could not be read"
    switch_request 'checkout=inner\nbranch=main\n\nbranch=feature\n'
    switch_refused "lines after a blank third line" "ignored a branch switch request that could not be read"
    switch_request 'checkout=inner\nbranch=main\nx'
    switch_refused "an unterminated third line" "ignored a branch switch request that could not be read"
    switch_request 'checkout=inner\nbranch=main\n\0000'
    switch_refused "a NUL byte after the second line" "ignored a branch switch request that could not be read"
    switch_request 'checkout=inner\nbranch=ma\0000in\n'
    switch_refused "a NUL byte inside a name" "ignored a branch switch request that could not be read"
    switch_request 'checkout=inner\nbranch=main'
    switch_refused "an unterminated second line" "ignored a branch switch request that could not be read"
    switch_request 'branch=main\ncheckout=inner\n'
    switch_refused "the two lines swapped" "ignored a branch switch request that could not be read"
    switch_request "checkout=inner\\nbranch=$(printf 'x%.0s' $(seq 1 1100))\\n"
    switch_refused "an oversized request" "ignored a branch switch request that could not be read"
    echo "new" > "$N/untracked"
    switch_request 'checkout=inner\nbranch=main\n'
    switch_refused "a checkout with local changes" \
        "refused to switch inner to main: the checkout has local changes"
    rm -f "$N/untracked"

    before=$(nested_state)
    dock_session 87
    assert_eq "$RC $(launches)" "87 1" "exit 87 with no request is an ordinary failed exit"
    assert_eq "$(nested_state)" "$before" "and switches nothing"

    advance_nested main "main moved"
    switch_request 'checkout=inner\nbranch=main\n'
    set_codes switch 0
    rm -f "$STUB_FIX/uname-darwin"
    launch
    assert_eq "$RC $(launches)" "0 2" "a terminal launch honours a switch"
    assert_eq "$(nested_branch) $(cat "$N/content")" "main nested A" "and does not fetch or fast-forward"
    assert_eq "$(checkout_field "$R/build-launcher/checkouts" state) $(checkout_field "$R/build-launcher/checkouts" reason)" \
        "unknown not checked: a terminal launch does not fetch" "which the window is told"
}

# slow_nested — origin's main gains twelve files that take 0.1 s each to
# check out in $N.
slow_nested() {
    local i
    git -C "$N" config filter.slow.clean cat
    git -C "$N" config filter.slow.smudge "sh -c 'sleep 0.1; cat'"
    mkdir -p "$N/.git/info"
    echo '*.slow filter=slow' > "$N/.git/info/attributes"
    git -C "$N_WORK" fetch -q origin
    git -C "$N_WORK" checkout -q -B main origin/main
    for (( i = 0; i < 12; i++ )); do echo "file $i" > "$N_WORK/f$i.slow"; done
    git -C "$N_WORK" add .
    git -C "$N_WORK" commit -qm "slow files"
    git -C "$N_WORK" push -q origin main
}

nested_signal_in_merge() {
    echo "T16: neither a signal nor a switch interrupts a nested fast-forward"
    dock_fixture nested-merge
    add_nested inner
    slow_nested
    set_codes hold
    start_supervisor
    # The second of the twelve files: the tree is part new, part old.
    wait_for "$N/f1.slow" 150 || bad "the nested fast-forward never started"
    kill -TERM "$S"
    supervisor_rc 150
    assert_eq "$RC" "143" "signal: the supervisor ends"
    assert_eq "$(git -C "$N" status --porcelain)" "" "signal: the checkout is clean"
    assert_eq "$(nested_branch) $(nested_head)" "main $(origin_head main)" "signal: the fast-forward completed"

    dock_fixture nested-merge-switch
    add_nested inner
    advance_nested feature "feature work"
    git -C "$N" fetch -q origin
    slow_nested
    switch_request 'checkout=inner\nbranch=feature\n'
    set_codes holdswitch settle
    start_supervisor
    wait_for "$N/f1.slow" 150 || bad "the nested fast-forward never started"
    touch "$STUB_FIX/launcher-release"
    supervisor_rc 300
    assert_eq "$RC $(launches)" "0 2" "switch: the launcher reopens once"
    assert_eq "$(git -C "$N" rev-parse refs/heads/main)" "$(origin_head main)" "switch: the fast-forward completed first"
    assert_eq "$(nested_branch) $(nested_head) $(git -C "$N" status --porcelain)" "feature $(origin_head feature) " \
        "switch: then the checkout moved to the branch, clean"
}

nested_switch_while_updating() {
    echo "T16: a switch while the launcher updates"
    local before old built
    dock_fixture nested-switch-build
    add_nested inner
    advance_nested feature "feature work"
    old=$(current)
    advance_remote "revision B"
    touch "$STUB_FIX/build-hold"
    switch_request 'checkout=inner\nbranch=feature\n'
    set_codes holdswitch settle
    start_supervisor
    wait_for "$STUB_FIX/build-up" 150 || bad "the background build never started"
    before=$(descendants "$S")
    # The held build keeps waiting; the reopened launcher's does not.
    rm -f "$STUB_FIX/build-hold"
    touch "$STUB_FIX/launcher-release"
    supervisor_rc 300
    assert_eq "$RC $(launches)" "0 2" "during the build: the launcher reopens once"
    assert_eq "$(still_alive $before)" "" "during the build: the build is gone"
    assert_contains "$(cat "$LAUNCH_LOG")" "outcome state=cancelled reason=a branch switch was requested" \
        "during the build: the cancelled update is logged"
    assert_contains "$(nth_launch 2)" "dir=$old " "during the build: the reopened launcher is the old copy"
    assert_eq "$(nested_branch)" "feature" "during the build: the checkout is on the branch"
    assert_eq "$(cat "$INST/$(current)/scripts/version")" "v2" "during the build: the reopened session updates the launcher"

    dock_fixture nested-switch-staged
    add_nested inner
    advance_nested feature "feature work"
    advance_remote "revision B"
    switch_request 'checkout=inner\nbranch=feature\n'
    set_codes holdswitch settle
    start_supervisor
    wait_until 200 status_is ready || bad "the update was never staged"
    built=$(builds)
    touch "$STUB_FIX/launcher-release"
    supervisor_rc 300
    assert_eq "$RC $(launches)" "0 2" "with a staged copy: the launcher reopens once"
    assert_contains "$(nth_launch 2)" "ver=v2" "with a staged copy: the reopened launcher is the new copy"
    assert_eq "$(builds)" "$built" "with a staged copy: nothing is built again"
    assert_eq "$(nested_branch)" "feature" "with a staged copy: the checkout is on the branch"
}

# engine_on_topic — the fixture checkout on a branch that is not origin's
# default, behind origin's copy of it, with a second local branch `feature`:
# git let loose in it has both a fast-forward and a switch to make.
engine_on_topic() {
    git -C "$R" branch -q feature
    git -C "$R" switch -q -c topic
    git -C "$R" push -q origin topic
    git -C "$REMOTE_WORK" fetch -q origin
    git -C "$REMOTE_WORK" checkout -q -B topic origin/topic
    echo "topic moved" > "$REMOTE_WORK/topic-file"
    git -C "$REMOTE_WORK" add topic-file
    git -C "$REMOTE_WORK" commit -qm "topic moved"
    git -C "$REMOTE_WORK" push -q origin topic
    git -C "$R" fetch -q origin
}

# engine_untouched <before> <label> — <before> is an earlier snapshot_git_state.
engine_untouched() {
    assert_eq "$(snapshot_git_state)" "$1" "$2: the engine checkout keeps its branch, HEAD, index and files"
}

nested_incomplete() {
    echo "T16: an incomplete nested repository never stands for the engine checkout"
    local before name
    dock_fixture nested-incomplete
    add_nested inner
    engine_on_topic
    mkdir -p "$R/creations/empty/.git"
    git init -q "$R/creations/headless"
    rm -f "$R/creations/headless/.git/HEAD"
    git init -q "$R/creations/elsewhere"
    git -C "$R/creations/elsewhere" config core.worktree "$R"
    git init -q "$R/creations/borrowed"
    echo "$R/.git" > "$R/creations/borrowed/.git/commondir"
    assert_eq "$(git -C "$R/creations/empty" symbolic-ref HEAD)" "refs/heads/topic" \
        "left to itself, git in an empty repository finds the engine checkout"
    before=$(snapshot_git_state)
    dock_session settle
    assert_eq "$RC" "0" "the session ends normally"
    engine_untouched "$before" "a refresh"
    assert_eq "$(grep '^checkout=' "$STUB_FIX/checkouts-settled-1" | tr '\n' ' ')" "checkout=inner " \
        "only the checkout with a repository of its own is listed"
    for name in empty headless elsewhere borrowed; do
        switch_request "checkout=$name\\nbranch=feature\\n"
        dock_session switch settle
        assert_eq "$RC $(launches)" "0 2" "$name: the launcher reopens once"
        engine_untouched "$before" "$name: a switch"
        assert_eq "$(checkout_field "$STUB_FIX/checkouts-settled-2" notice)" \
            "refused a branch switch: the request names no nested checkout" "$name: the next window is told why"
    done
}

# hollow_at <git command> — empties inner's `.git` just before the supervisor
# runs that command in it; restore_inner puts it back.
hollow_at() { echo "$1" > "$STUB_FIX/hollow-at"; }
restore_inner() {
    rm -f "$STUB_FIX/hollow-at"
    [[ -d "$STUB_FIX/inner.git" ]] || { bad "$1: inner's repository was never emptied"; return 0; }
    rm -rf "$N/.git"
    mv "$STUB_FIX/inner.git" "$N/.git"
}

nested_repository_lost() {
    echo "T16: a nested repository lost before git runs in it changes nothing"
    local before inner
    dock_fixture nested-lost
    add_nested inner
    engine_on_topic
    advance_nested topic "nested topic"
    advance_nested feature "nested feature"
    git -C "$N" fetch -q origin
    git -C "$N" switch -q -c topic --track origin/main
    git -C "$N" branch -q feature
    { printf '#!/usr/bin/env bash\nREAL_GIT="%s"\n' "$REAL_GIT"; cat <<'EOS'; } > "$STUB/git"
F="$STUB_FIX"
if [[ -e "$F/hollow-at" && ! -e "$F/inner.git" && " $* " == *" creations/inner "* &&
        " $* " == *" $(cat "$F/hollow-at") "* ]]; then
    mv creations/inner/.git "$F/inner.git"
    mkdir creations/inner/.git
fi
exec "$REAL_GIT" "$@"
EOS
    chmod +x "$STUB/git"
    before=$(snapshot_git_state)
    inner=$(nested_state)

    hollow_at merge
    dock_session settle
    restore_inner "fast-forward"
    assert_eq "$RC" "0" "fast-forward: the session ends normally"
    engine_untouched "$before" "fast-forward"
    assert_eq "$(nested_state)" "$inner" "fast-forward: the nested checkout is byte-identical"
    assert_contains "$(grep ' nested checkout=inner ' "$LAUNCH_LOG" | tail -n 1)" \
        "result=skipped" "fast-forward: the log says it was skipped"

    # On a branch origin lacks, so the refresh makes no change of its own.
    git -C "$N" switch -q -c parked
    inner=$(nested_state)
    hollow_at switch
    switch_request 'checkout=inner\nbranch=feature\n'
    dock_session switch settle
    restore_inner "switch"
    assert_eq "$RC $(launches)" "0 2" "switch: the launcher reopens once"
    engine_untouched "$before" "switch"
    assert_eq "$(nested_state)" "$inner" "switch: the nested checkout is byte-identical"
    assert_contains "$(checkout_field "$STUB_FIX/checkouts-settled-2" notice)" \
        "could not switch inner to feature" "switch: the next window is told it failed"
    rm -f "$STUB/git"
}

case "$("$REAL_UNAME" -s)" in
    MINGW*|MSYS*|CYGWIN*) echo "T14: skipped on native Windows" ;;
    *)
        dock_window_first
        dock_hanging_remote
        dock_cancel
        dock_update_while_building
        dock_build_progress
        dock_same_build
        dock_broken_copy
        dock_first_build
        dock_nothing_survives
        dock_signal_in_merge
        dock_staged_survives
        dock_log_and_status
        dock_build_share
        dock_source_moves
        nested_refresh
        nested_offline
        nested_none
        nested_pruned
        nested_same_name_tag
        nested_options_cap
        nested_ignored
        nested_switch
        nested_signal_in_merge
        nested_switch_while_updating
        nested_incomplete
        nested_repository_lost
        ;;
esac

# --- T15: no leftovers ------------------------------------------------------------------
echo "T15: no logged pid outlives the script"
alive=""
for f in "$TMP"/*.fix/pids; do
    [[ -f "$f" ]] || continue
    while IFS= read -r p; do
        [[ -n "$p" ]] || continue
        kill -0 "$p" 2>/dev/null && alive="$alive [$f: $(ps -p "$p" 2>/dev/null | tail -n 1)]"
    done < "$f"
done
assert_eq "$alive" "" "every launcher pid the stubs logged has exited"

summarize "ir-launcher tests"
