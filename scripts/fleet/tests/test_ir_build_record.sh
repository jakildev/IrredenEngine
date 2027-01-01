#!/usr/bin/env bash
# Tests for the build record ir-build writes (engine/tools/py/ir_build_record.py)
# against real cmake, make and a C compiler. The fixture stages its assets
# through the repo's own irreden_bundle_assets (cmake/ir_functions.cmake), so an
# asset edit is copied without relinking, as it is in a real demo.
#
# Each verdict comes from `ir_build_record.py check`, the same check the
# verifiers make before a --no-build run.

set -euo pipefail

SCRIPT_DIR=$(cd "$(dirname "$0")/../../.." && pwd)
# shellcheck source=lib_preflight.sh
source "$(dirname "$0")/lib_preflight.sh"
IR_BUILD="$SCRIPT_DIR/engine/tools/bin/ir-build"
IR_RUN="$SCRIPT_DIR/engine/tools/bin/ir-run"
IR_BUILD_RECORD="$SCRIPT_DIR/engine/tools/py/ir_build_record.py"

for subject in "$IR_BUILD" "$IR_RUN" "$IR_BUILD_RECORD"; do
    if [[ ! -f "$subject" ]]; then
        echo "SKIP: $subject not found" >&2
        exit 3
    fi
done

case "$(uname -s)" in
    MINGW*|MSYS*|CYGWIN*) GENERATOR="MinGW Makefiles"; BUILD_TOOL="mingw32-make"; COMPILER="gcc" ;;
    *)                    GENERATOR="Unix Makefiles";  BUILD_TOOL="make";         COMPILER="cc" ;;
esac
for tool in cmake "$BUILD_TOOL" "$COMPILER"; do
    if ! command -v "$tool" >/dev/null 2>&1; then
        echo "SKIP: $tool not on PATH" >&2
        exit 3
    fi
done

# Keeps the wrappers' lock files away from the host's live ones.
IR_LOCK_ROOT="$(mktemp -d)/locks"
export IR_LOCK_ROOT
unset IRREDEN_BUILD_DIR MAKEFLAGS GNUMAKEFLAGS

# shellcheck source=lib_assert.sh
source "$(dirname "$0")/lib_assert.sh"

FIXTURE="$(cd "$(mktemp -d)" && pwd -P)"
trap 'rm -rf "${FIXTURE:?}" "${IR_LOCK_ROOT%/locks}"' EXIT

# git-inited so ir_worktree_root resolves here.
git -C "$FIXTURE" init -q
BUILD="$FIXTURE/build"
BUILD_LOG="$FIXTURE/build.log"
SHADER="$FIXTURE/engine/render/src/shaders/a.glsl"
UNUSED_HEADER="$FIXTURE/engine/unused.hpp"
OUTSIDE_ASSET="$FIXTURE/assets/shared/scene.txt"
ENGINE_ASSET="$FIXTURE/assets/payload/item.txt"
HOOK="$FIXTURE/hook.cmake"

mkdir -p "$FIXTURE/engine/render/src/shaders" "$FIXTURE/engine/render/data" \
    "$FIXTURE/engine/data" "$FIXTURE/assets/shared" "$FIXTURE/creations/pair" \
    "$FIXTURE/elsewhere/pack" "$FIXTURE/assets/payload"
echo "one" > "$SHADER"
echo "one" > "$ENGINE_ASSET"
echo "one" > "$OUTSIDE_ASSET"
echo "one" > "$FIXTURE/elsewhere/pack/scene.txt"
ln -s "$FIXTURE/elsewhere/pack" "$FIXTURE/assets/pack"
ln -s "$FIXTURE/elsewhere/pack/scene.txt" "$FIXTURE/assets/single.txt"
: > "$UNUSED_HEADER"
: > "$HOOK"
cat > "$FIXTURE/CMakeLists.txt" <<CMAKE_EOF
cmake_minimum_required(VERSION 3.20)
project(probe C)
include("$SCRIPT_DIR/cmake/ir_functions.cmake")
add_custom_target(hook COMMAND \${CMAKE_COMMAND} -P "$HOOK")
add_subdirectory(engine)
add_subdirectory(creations/pair)
CMAKE_EOF
cat > "$FIXTURE/engine/CMakeLists.txt" <<'CMAKE_EOF'
add_custom_target(engineAssets COMMAND ${CMAKE_COMMAND} -E copy_directory
    ${PROJECT_SOURCE_DIR}/assets/payload ${CMAKE_CURRENT_BINARY_DIR}/payload)
CMAKE_EOF
cat > "$FIXTURE/creations/pair/CMakeLists.txt" <<'CMAKE_EOF'
foreach(name alpha beta)
    add_executable(${name} ${name}.c)
    irreden_bundle_assets(${name} EXTRA_DIRS ${PROJECT_SOURCE_DIR}/assets/shared shared
        ${PROJECT_SOURCE_DIR}/assets/pack pack)
    add_custom_command(TARGET ${name}Assets POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy
        ${PROJECT_SOURCE_DIR}/assets/single.txt ${CMAKE_CURRENT_BINARY_DIR}/single.txt)
    add_dependencies(${name} hook engineAssets)
endforeach()
# They stage into one directory, which two at a time would remove under each other.
add_dependencies(betaAssets alphaAssets)
CMAKE_EOF
PROGRAM='#include <stdio.h>
int main(void) { puts("built copy"); return 0; }'
echo "$PROGRAM" > "$FIXTURE/creations/pair/alpha.c"
echo "$PROGRAM" > "$FIXTURE/creations/pair/beta.c"

rc=0
cmake -S "$FIXTURE" -B "$BUILD" -G "$GENERATOR" >"$FIXTURE/configure.log" 2>&1 || rc=$?
assert_eq "$rc" "0" "fixture configures"

# build <zero|nonzero> <label> <ir-build args...>
build() {
    local expected="$1" label="$2" status=zero
    shift 2
    (cd "$FIXTURE" && "$IR_BUILD" "$@") >"$BUILD_LOG" 2>&1 || status=nonzero
    assert_eq "$status" "$expected" "$label: ir-build exit status"
}

# verdict <target>: "current", or why the check refuses it.
verdict() {
    local out
    if out="$(python3 "$IR_BUILD_RECORD" check --build-dir "$BUILD" "$1" 2>&1 | tr -d '\r')"; then
        echo "current"
    else
        echo "$out"
    fi
}

recorded() {
    if [[ -f "$BUILD/.ir-build/records/$1.json" ]]; then echo yes; else echo no; fi
}

mtime() {
    python3 -c 'import os,sys; print(os.stat(sys.argv[1]).st_mtime_ns)' "$1" | tr -d '\r'
}

echo "T1: a tree without records is refused, and a cohort build records each target"
assert_contains "$(verdict alpha)" "stale" "T1: refused before any build"
build zero T1 --target alpha beta
assert_eq "$(verdict alpha)" "current" "T1: alpha is current"
assert_eq "$(verdict beta)" "current" "T1: beta is current"

ALPHA_EXE="$BUILD/creations/pair/alpha"
[[ -f "$ALPHA_EXE" ]] || ALPHA_EXE="$ALPHA_EXE.exe"
EXE_NAME="$(basename "$ALPHA_EXE")"

# edit_and_rebuild <label> <file>
edit_and_rebuild() {
    local label="$1" file="$2" before
    before="$(mtime "$ALPHA_EXE")"
    echo "// edited" >> "$file"
    assert_contains "$(verdict alpha)" "$(basename "$file")" "$label: the edit is refused by name"
    build zero "$label" --target alpha
    assert_eq "$(verdict alpha)" "current" "$label: a completed build clears it"
    assert_eq "$(mtime "$ALPHA_EXE")" "$before" "$label: the executable was not relinked"
}

echo "T2: edits that do not relink"
edit_and_rebuild "T2 shader" "$SHADER"
assert_eq "$(tail -1 "$BUILD/creations/pair/shaders/a.glsl")" "// edited" \
    "T2 shader: the edit was staged"
edit_and_rebuild "T2 unused header" "$UNUSED_HEADER"
edit_and_rebuild "T2 directory staged from outside the creation" "$OUTSIDE_ASSET"
edit_and_rebuild "T2 directory staged by an engine rule" "$ENGINE_ASSET"
assert_eq "$(tail -1 "$BUILD/engine/payload/item.txt")" "// edited" \
    "T2 directory staged by an engine rule: the edit was staged"

echo "T3: a build of one target does not certify the other"
assert_contains "$(verdict beta)" "stale" "T3: beta still needs its own build"
build zero T3 --target=beta
assert_eq "$(verdict beta)" "current" "T3: beta is current after it"

echo "T4: an edit made while the build runs stays stale"
echo "file(APPEND \"$UNUSED_HEADER\" \"// during\\n\")" > "$HOOK"
build zero T4 --target alpha
assert_contains "$(verdict alpha)" "unused.hpp" "T4: refused after the build that raced it"
: > "$HOOK"
build zero "T4 again" --target alpha
assert_eq "$(verdict alpha)" "current" "T4: the next build clears it"

echo "T5: a failed build certifies nothing, its finished targets included"
echo "broken" > "$FIXTURE/creations/pair/alpha.c"
build nonzero T5 --target alpha beta -- -k
assert_eq "$(recorded alpha) $(recorded beta)" "no no" "T5: no record for either target"
echo "$PROGRAM" > "$FIXTURE/creations/pair/alpha.c"
build zero "T5 rerun" --target beta -- -k
assert_eq "$(recorded alpha) $(recorded beta)" "no yes" "T5: a targeted rerun records its own"
build zero "T5 repaired" --target alpha beta
assert_eq "$(verdict alpha)" "current" "T5: alpha is current once it builds"

echo "T6: native options that can exit 0 without building certify nothing"
for option in -n -i; do
    build zero "T6 $option" --target alpha -- "$option"
    assert_eq "$(recorded alpha)" "no" "T6: no record after $option"
done
export MAKEFLAGS=n
build zero "T6 MAKEFLAGS=n" --target alpha
unset MAKEFLAGS
assert_eq "$(recorded alpha)" "no" "T6: no record under MAKEFLAGS=n"
build zero "T6 plain" --target alpha
assert_eq "$(verdict alpha)" "current" "T6: a plain build records again"

echo "T7: a target with no executable builds as before and is not recorded"
build zero T7 --target help
assert_eq "$(recorded help)" "no" "T7: no record"
assert_absent "$(cat "$BUILD_LOG")" "record" "T7: and nothing said about one"

echo "T8: the packaged copy is skipped by the record, the check and ir-run"
mkdir -p "$BUILD/package/alpha"
printf '#!/bin/sh\necho packaged copy\n' > "$BUILD/package/alpha/$EXE_NAME"
chmod +x "$BUILD/package/alpha/$EXE_NAME"
touch -t 200001010000 "$BUILD/package/alpha/$EXE_NAME"
build zero T8 --target alpha
assert_eq "$(verdict alpha)" "current" "T8: accepted beside an older packaged copy"
for suffix in "" "/"; do
    out="$( (cd "$FIXTURE" && "$IR_RUN" --build-dir "$BUILD$suffix" alpha) 2>&1 || true)"
    assert_contains "$out" "built copy" "T8: ir-run --build-dir build$suffix runs the built one"
    assert_absent "$out" "packaged copy" "T8: and not the packaged one"
done

echo "T9: a target added since the last configure is recorded after the retry"
echo 'add_executable(gamma beta.c)' >> "$FIXTURE/creations/pair/CMakeLists.txt"
build zero T9 --target gamma
assert_eq "$(verdict gamma)" "current" "T9: gamma is current"

echo "T10: any other duplicate is refused"
mkdir -p "$BUILD/bin"
cp "$ALPHA_EXE" "$BUILD/bin/$EXE_NAME"
assert_contains "$(verdict alpha)" "more than one executable" "T10: the check refuses it"
build zero T10 --target alpha
assert_eq "$(recorded alpha)" "no" "T10: and the build does not record it"

rm -f "$BUILD/bin/$EXE_NAME"

# start_blocked_build <log>: starts a build of alpha that waits in its hook,
# and leaves its pid in BLOCKED_PID. `touch $GO` lets it finish.
IN_HOOK="$FIXTURE/in-hook"
GO="$FIXTURE/go"
start_blocked_build() {
    rm -f "$IN_HOOK" "$GO"
    cat > "$HOOK" <<HOOK_EOF
file(WRITE "$IN_HOOK" "")
foreach(i RANGE 300)
    if(EXISTS "$GO")
        return()
    endif()
    execute_process(COMMAND "\${CMAKE_COMMAND}" -E sleep 0.1)
endforeach()
message(FATAL_ERROR "the blocked build was never let go")
HOOK_EOF
    (cd "$FIXTURE" && exec "$IR_BUILD" --target alpha) >"$1" 2>&1 &
    BLOCKED_PID=$!
    wait_until test -e "$IN_HOOK"
}

wait_until() {
    local i
    for (( i = 0; i < 300; i++ )); do
        ! "$@" || return 0
        sleep 0.1
    done
    bad "timed out waiting for: $*"
}

# True once the second build waits its turn, or ended without waiting.
second_is_settled() {
    grep -q "waiting for another build" "$FIXTURE/second.log" || ! kill -0 "$SECOND_PID" 2>/dev/null
}

start_second_build() {
    : > "$FIXTURE/second.log"
    (cd "$FIXTURE" && exec env IRREDEN_BUILD_DIR="$1" "$IR_BUILD" --target alpha) \
        >"$FIXTURE/second.log" 2>&1 &
    SECOND_PID=$!
    wait_until second_is_settled
}

echo "T11: a build that finishes does not certify a later one that fails"
# The same directory by a link and, where the file system ignores case, by a name
# that differs from its own only in case.
ln -s "$BUILD" "$FIXTURE/build-link"
SPELLINGS=("$FIXTURE/build-link/")
[[ ! "$FIXTURE/BUILD" -ef "$BUILD" ]] || SPELLINGS+=("$FIXTURE/BUILD")
for spelling in "${SPELLINGS[@]}"; do
    label="T11 ${spelling#"$FIXTURE/"}"
    : > "$HOOK"
    build zero "$label" --target alpha
    before="$(mtime "$ALPHA_EXE")"
    start_blocked_build "$FIXTURE/first.log"
    cat > "$HOOK" <<HOOK_EOF
file(WRITE "$BUILD/creations/pair/shaders/a.glsl" "half staged")
message(FATAL_ERROR "staging failed")
HOOK_EOF
    start_second_build "$spelling"
    assert_contains "$(cat "$FIXTURE/second.log")" "waiting for another build" \
        "$label: the second build waits"
    touch "$GO"
    first=0; wait "$BLOCKED_PID" || first=$?
    second=0; wait "$SECOND_PID" || second=$?
    assert_eq "$first" "0" "$label: the first build succeeds"
    assert_eq "$(( second != 0 ))" "1" "$label: the second build fails"
    assert_eq "$(mtime "$ALPHA_EXE")" "$before" "$label: neither relinked the executable"
    assert_contains "$(verdict alpha)" "did not finish" "$label: the target is refused"
    : > "$HOOK"
    IRREDEN_BUILD_DIR="$spelling" build zero "$label again" --target alpha
    for checked in "$spelling" "$BUILD"; do
        assert_contains "$(python3 "$IR_BUILD_RECORD" check --build-dir "$checked" alpha 2>&1)" \
            "alpha: current" "$label: built through it, checked as ${checked#"$FIXTURE/"}"
    done
done

echo "T12: a build that outlives its signalled wrapper still keeps others out"
start_blocked_build "$FIXTURE/first.log"
: > "$HOOK"
kill -TERM "$BLOCKED_PID"
start_second_build "$BUILD"
assert_contains "$(cat "$FIXTURE/second.log")" "waiting for another build" "T12: the second waits"
touch "$GO"
first=0; wait "$BLOCKED_PID" || first=$?
second=0; wait "$SECOND_PID" || second=$?
assert_eq "$first $second" "143 0" "T12: exit statuses of the signalled build and the next"
assert_eq "$(verdict alpha)" "current" "T12: the second build's record stands"
start_blocked_build "$FIXTURE/first.log"
mv "$BUILD" "$FIXTURE/build-aside"
start_second_build "$BUILD"
assert_contains "$(cat "$FIXTURE/second.log")" "waiting for another build" \
    "T12: one that finds the directory gone waits too"
kill -TERM "$SECOND_PID" 2>/dev/null || true
wait "$SECOND_PID" || true
[[ ! -d "$BUILD" ]] || rm -rf "$BUILD"
mv "$FIXTURE/build-aside" "$BUILD"
touch "$GO"
wait "$BLOCKED_PID" || true

echo "T13: a failed build of anything else drops the record too"
STAGED_SHADER="$BUILD/creations/pair/shaders/a.glsl"
for args in "" "--target all" "--target beta"; do
    label="T13 '${args:-no target}'"
    : > "$HOOK"
    build zero "$label before" --target alpha
    before="$(mtime "$ALPHA_EXE")"
    cat > "$HOOK" <<HOOK_EOF
file(WRITE "$STAGED_SHADER" "half staged")
message(FATAL_ERROR "staging failed")
HOOK_EOF
    # shellcheck disable=SC2086  # word splitting builds the argument list
    build nonzero "$label" $args
    assert_eq "$(mtime "$ALPHA_EXE")" "$before" "$label: the executable was not relinked"
    assert_contains "$(verdict alpha)" "did not finish" "$label: alpha is refused"
done

echo "T14: a build leaves records of the targets it named and of no other"
: > "$HOOK"
for args in "--target alpha beta" "--target beta" "--target alpha" "--target alpha beta" ""; do
    label="T14 '${args:-no target}'"
    # shellcheck disable=SC2086  # word splitting builds the argument list
    build zero "$label" $args
    for target in alpha beta; do
        expected=no
        [[ "$args" != *"$target"* ]] || expected=yes
        assert_eq "$(recorded "$target")" "$expected" "$label: whether $target is recorded"
    done
done
assert_contains "$(verdict alpha)" "did not name the target" "T14: the refusal says why"

echo "T15: everything copy_directory stages is checked, through links too"
LINKED="$FIXTURE/elsewhere"
mkdir -p "$LINKED/deep" "$FIXTURE/assets/shared/docs"
echo "one" > "$LINKED/deep/scene.txt"
echo "one" > "$FIXTURE/assets/shared/docs/note.md"
echo "one" > "$FIXTURE/assets/shared/.hidden"
ln -s "$LINKED" "$FIXTURE/assets/shared/linked"
build zero T15 --target alpha
assert_eq "$(verdict alpha)" "current" "T15: current after the build"
edit_and_rebuild "T15 document" "$FIXTURE/assets/shared/docs/note.md"
edit_and_rebuild "T15 hidden file" "$FIXTURE/assets/shared/.hidden"
# MSYS makes a copy where the host allows no links.
if [[ -L "$FIXTURE/assets/shared/linked" ]]; then
    edit_and_rebuild "T15 linked directory" "$LINKED/deep/scene.txt"
    assert_eq "$(tail -1 "$BUILD/creations/pair/shared/linked/deep/scene.txt")" "// edited" \
        "T15 linked directory: the edit was staged"

    ln -s "$LINKED/deep/scene.txt" "$FIXTURE/assets/shared/linked.txt"
    mkdir -p "$BUILD/generated"
    echo "generated" > "$BUILD/generated/scene.txt"
    # retarget <link in assets/> <its new target> <the staged copy>
    retarget() {
        local label="T15 $1 retargeted into the build directory"
        build zero "$label: before" --target alpha
        assert_eq "$(verdict alpha)" "current" "$label: current before"
        ln -sfn "$2" "$FIXTURE/assets/$1"
        assert_contains "$(verdict alpha)" "$FIXTURE/assets/$1" "$label: the link is refused by name"
        build zero "$label" --target alpha
        assert_eq "$(verdict alpha)" "current" "$label: a completed build clears it"
        assert_eq "$(cat "$BUILD/creations/pair/$3")" "generated" "$label: the new file was staged"
    }
    retarget shared/linked.txt "$BUILD/generated/scene.txt" shared/linked.txt
    retarget shared/linked "$BUILD/generated" shared/linked/scene.txt
    retarget pack "$BUILD/generated" pack/scene.txt
    retarget single.txt "$BUILD/generated/scene.txt" single.txt
fi

echo "T16: a build that cannot start a record leaves no earlier one behind"
STUBS="$FIXTURE/stubs"
mkdir -p "$STUBS"
export REAL_PYTHON="$(command -v python3)"
cat > "$STUBS/python3" <<'PYTHON_EOF'
#!/usr/bin/env bash
[[ "$1" != */ir_build_record.py ]] || exit 1
exec "$REAL_PYTHON" "$@"
PYTHON_EOF
chmod +x "$STUBS/python3"
build zero "T16 before" --target alpha
assert_eq "$(recorded alpha)" "yes" "T16: recorded before"
PATH="$STUBS:$PATH" build zero T16 --target beta
assert_contains "$(cat "$BUILD_LOG")" "could not start a build record" "T16: the build says so"
assert_eq "$(recorded alpha) $(recorded beta)" "no no" "T16: neither target is certified"

echo "T17: a build that starts while a target is being checked is refused"
: > "$HOOK"
build zero "T17 before" --target alpha beta
# prove_across <hook body>: checks alpha, runs a build of beta with that hook
# between the read of the record and the end of the scan, and prints the result.
prove_across() {
    echo "$1" > "$HOOK"
    python3 - "$(dirname "$IR_BUILD_RECORD")" "$BUILD" "$FIXTURE" "$BASH" "$IR_BUILD" <<'PY_EOF' | tr -d '\r'
import subprocess
import sys
from pathlib import Path

module_dir, build, fixture, bash, ir_build = sys.argv[1:]
sys.path.insert(0, module_dir)
import ir_build_record as record

scan = record._newest


def scan_then_build(paths):
    result = scan(paths)
    ended = subprocess.run([bash, ir_build, "--target", "beta"], cwd=fixture,
                           capture_output=True, check=False)
    print("failed" if ended.returncode else "succeeded", end=" ")
    return result


record._newest = scan_then_build
try:
    record.prove(Path(build).resolve(), ["alpha"])
    print("current")
except record.StaleBuild as stale:
    print(stale)
PY_EOF
}
assert_contains "$(prove_across 'message(FATAL_ERROR "staging failed")')" \
    "failed another build of the directory started" "T17: a build that fails"
: > "$HOOK"
build zero "T17 again" --target alpha
assert_contains "$(prove_across '')" \
    "succeeded another build of the directory started" "T17: a build that succeeds"
assert_contains "$(verdict alpha)" "did not name the target" "T17: and a new check refuses it too"

echo "T18: no character of the build directory's name hides the packaged copy"
for name in 'build[1]' 'b*d' 'b?d' 'build 2' '-build' 'b(1)'; do
    case "$name" in *[*?]*) [[ "$GENERATOR" == Unix* ]] || continue ;; esac
    other="$FIXTURE/$name"
    # The packaged copy is alone at first, so the order find lists entries in
    # cannot hide a search that enters package/.
    for part in package creations; do
        mkdir -p "$other/$part/alpha"
        printf '#!/bin/sh\necho %s copy\n' "$part" > "$other/$part/alpha/$EXE_NAME"
        chmod +x "$other/$part/alpha/$EXE_NAME"
        out="$( (cd "$FIXTURE" && "$IR_RUN" --build-dir "$other" alpha) 2>&1 || true)"
        assert_absent "$out" "package copy" "T18 $name, up to $part: the packaged copy is not run"
    done
    assert_contains "$out" "creations copy" "T18 $name: ir-run runs the built one"
    rm -rf "$other"
done

echo "T19: a file only a rule names is checked, and a build brings its edit in"
cat >> "$FIXTURE/creations/pair/CMakeLists.txt" <<'CMAKE_EOF'
add_custom_command(OUTPUT note.c DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/note.text
    COMMAND ${CMAKE_COMMAND} -D "IN=${CMAKE_CURRENT_SOURCE_DIR}/note.text" -D OUT=note.c
        -P ${CMAKE_CURRENT_SOURCE_DIR}/embed.cmake)
add_executable(delta alpha.c note.c)
# Written by every build, and named by its full path in the build directory.
add_custom_target(stamp COMMAND ${CMAKE_COMMAND} -E touch ${CMAKE_CURRENT_BINARY_DIR}/stamp)
add_custom_command(TARGET stamp POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy
    ${CMAKE_CURRENT_BINARY_DIR}/stamp ${CMAKE_CURRENT_BINARY_DIR}/stamp.copy)
add_dependencies(delta stamp)
set(EMBEDDED "${CMAKE_CURRENT_SOURCE_DIR}/Info #1.plist")
set_property(TARGET delta APPEND PROPERTY LINK_DEPENDS ${EMBEDDED})
if(APPLE)
    target_link_options(delta PRIVATE "LINKER:-sectcreate,__TEXT,__info_plist,${EMBEDDED}")
endif()
CMAKE_EOF
cat > "$FIXTURE/creations/pair/embed.cmake" <<'CMAKE_EOF'
file(READ "${IN}" text)
string(STRIP "${text}" text)
file(WRITE "${OUT}" "const char *const note = \"${text}\";\n")
CMAKE_EOF
echo "first-note" > "$FIXTURE/creations/pair/note.text"
echo "first-plist" > "$FIXTURE/creations/pair/Info #1.plist"
DELTA_EXE="$(dirname "$ALPHA_EXE")/delta${EXE_NAME#alpha}"
build zero T19 --target delta
assert_eq "$(verdict delta)" "current" "T19: current after the build"
for spelling in "${SPELLINGS[@]}"; do
    assert_contains "$(python3 "$IR_BUILD_RECORD" check --build-dir "$spelling" delta 2>&1)" \
        "delta: current" "T19: a file the build writes is no input, checked as ${spelling#"$FIXTURE/"}"
done
# rule_input <file> <new text> <whether the executable holds it>
rule_input() {
    local before
    before="$(mtime "$DELTA_EXE")"
    echo "$2" > "$FIXTURE/creations/pair/$1"
    assert_contains "$(verdict delta)" "$1" "T19 $1: the edit is refused by name"
    build zero "T19 $1" --target delta
    assert_eq "$(verdict delta)" "current" "T19 $1: a completed build clears it"
    [[ "$(mtime "$DELTA_EXE")" != "$before" ]] \
        && ok "T19 $1: the edit relinked the target" || bad "T19 $1: the target was not relinked"
    [[ "$3" == no ]] || assert_eq "$(grep -ac "$2" "$DELTA_EXE")" "1" \
        "T19 $1: the executable holds the edit"
}
rule_input note.text second-note yes
rule_input "Info #1.plist" second-plist "$([[ "$(uname -s)" == Darwin ]] && echo yes || echo no)"

echo "T20: on Windows both spellings of a target count, the launcher's fixed path included"
# Elsewhere ir-run takes its Windows branches from these; Windows has its own.
WINDOWS_STUBS="$FIXTURE/windows-stubs"
WINDOWS_ENV=(PATH="$WINDOWS_STUBS:$PATH" IR_MSYS2_MINGW="$WINDOWS_STUBS" IR_RUN_GL_EXCLUSIVE=0
    IR_RUN_HOST_CLOSE_QUERY=false IR_RUN_HOST_CLOSE_ATTEMPTS=1)
[[ "$GENERATOR" == Unix* ]] || WINDOWS_ENV=()
mkdir -p "$WINDOWS_STUBS"
printf '#!/bin/sh\necho MINGW64_NT-10.0\n' > "$WINDOWS_STUBS/uname"
# Prints the path it is given last, as it is.
printf '#!/bin/sh\nfor last; do :; done\necho "$last"\n' > "$WINDOWS_STUBS/cygpath"
chmod +x "$WINDOWS_STUBS"/*

# windows_choice <dir> <target>: what ir-run launches there, then what the
# record of a build says about the same tree.
windows_choice() {
    local ran
    ran="$( (cd "$FIXTURE" && env "${WINDOWS_ENV[@]}" "$IR_RUN" --build-dir "$1" "$2") 2>&1 \
        | sed -n 's/^launched //p' || true)"
    python3 - "$(dirname "$IR_BUILD_RECORD")" "$1" "$2" "$ran" <<'PY_EOF' | tr -d '\r'
import functools
import sys
from pathlib import Path

module_dir, build, target, ran = sys.argv[1:]
sys.path.insert(0, module_dir)
import ir_build_record as record

record.find_executables = functools.partial(record.find_executables, windows=True)
build_dir = Path(build).resolve()
record.publish(build_dir, record.begin(build_dir), ["--target", target], {})
written = record._record_path(build_dir, target)
certified = "nothing"
if written.is_file():
    certified = record.json.loads(written.read_text())["executable"]["path"]
print(f"ran {ran}, certified {certified}")
PY_EOF
}
# start_choice <target> <file>...: makes a tree of those files, OTHER, and works
# out its windows_choice in the background, six at a time.
CHOICES=0
start_choice() {
    local target="$1" file
    shift
    CHOICES=$(( CHOICES + 1 ))
    OTHER="$FIXTURE/windows-$CHOICES"
    for file in "$@"; do
        mkdir -p "$OTHER/$(dirname "$file")"
        printf '#!/bin/sh\necho "launched %s"\n' "$file" > "$OTHER/$file"
        chmod +x "$OTHER/$file"
    done
    windows_choice "$OTHER" "$target" > "$OTHER.choice" 2>&1 &
    (( CHOICES % 6 )) || wait
}
# next_choice: takes the results in the order the choices were started.
next_choice() {
    TAKEN=$(( TAKEN + 1 ))
    OTHER="$FIXTURE/windows-$TAKEN"
    choice="$(cat "$OTHER.choice")"
}

# both_spellings <function>: calls it with each target and the files of each layout.
both_spellings() {
    local target canonical
    for target in IRLauncher alpha; do
        canonical="creations/launcher/$target.exe"
        "$1" "$target" "$canonical"
        "$1" "$target" "bin/$target"
        "$1" "$target" "bin/$target.exe"
        "$1" "$target" "$canonical" "bin/$target"
        "$1" "$target" "$canonical" "bin/$target.exe"
        "$1" "$target" "bin/$target" "bin/$target.exe"
    done
}
check_spelling() {
    local target="$1" label="T20 ${*:2}"
    next_choice
    if (( $# == 2 )); then
        assert_eq "$choice" "ran $2, certified $2" "$label: the one that runs"
        return
    fi
    assert_contains "$choice" "certified nothing" "$label: not certified"
    [[ "$2" != creations/launcher/IRLauncher.exe ]] \
        || assert_contains "$choice" "ran $2," "$label: ir-run takes the fixed path"
}

# Where the file system ignores case, the launcher's fixed path opens a file
# whose name on disk differs from it in case. A search compares names exactly.
mixed_case() {
    local present beside
    for present in "creations/launcher/IRLauncher.EXE" "creations/launcher/irlauncher.exe" \
        "Creations/launcher/IRLauncher.EXE" "creations/Launcher/IRLauncher.exe" \
        "bin/IRLauncher.EXE"; do
        "$1" IRLauncher "$present"
        for beside in "creations/demos/other/IRLauncher.exe" "bin/IRLauncher"; do
            "$1" IRLauncher "$present" "$beside"
        done
    done
}
check_mixed_case() {
    local present="$2" beside="${3:-}" label="T20 ${*:2}" fixed="creations/launcher/IRLauncher.exe"
    local expected
    next_choice
    if [[ "$OTHER/$fixed" -ef "$OTHER/$present" ]]; then
        assert_contains "$choice" "ran $present," "$label: ir-run takes the fixed path"
        expected="$([[ -n "$beside" ]] && echo nothing || tr '[:upper:]' '[:lower:]' <<<"$fixed")"
        assert_eq "$(tr '[:upper:]' '[:lower:]' <<<"${choice#*, certified }")" "$expected" \
            "$label: only the one that runs is certified"
    elif [[ "$present" == */IRLauncher.exe && -n "$beside" ]]; then
        assert_contains "$choice" "certified nothing" "$label: not certified"
    else
        expected="$beside"
        [[ "$present" != */IRLauncher.exe ]] || expected="$present"
        assert_eq "$choice" "ran $expected, certified ${expected:-nothing}" "$label: the one that runs"
    fi
}
both_spellings start_choice
mixed_case start_choice
wait
TAKEN=0
both_spellings check_spelling
mixed_case check_mixed_case
assert_eq "$TAKEN" "$CHOICES" "T20: every layout was checked"

echo "T21: a build is not recorded once another one has started"
mkdir -p "$FIXTURE/overlap/bin"
printf '#!/bin/sh\n' > "$FIXTURE/overlap/bin/$EXE_NAME"
chmod +x "$FIXTURE/overlap/bin/$EXE_NAME"
overlap() { python3 "$IR_BUILD_RECORD" "$1" --build-dir "$FIXTURE/overlap" "${@:2}" 2>&1 | tr -d '\r'; }
earlier="$(overlap begin)"
later="$(overlap begin)"
assert_contains "$(overlap publish --start-ns "$earlier" -- --target alpha)" "another build" \
    "T21: the earlier build says so"
[[ ! -e "$FIXTURE/overlap/.ir-build/records/alpha.json" ]] \
    && ok "T21: and records nothing" || bad "T21: the earlier build was recorded"
overlap publish --start-ns "$later" -- --target alpha
[[ -f "$FIXTURE/overlap/.ir-build/records/alpha.json" ]] \
    && ok "T21: the later one is recorded" || bad "T21: the later build was not recorded"

echo "T22: a compiler launcher preserves the build record across a source edit"
cat > "$FIXTURE/launch.sh" <<'LAUNCH_EOF'
echo compile >> launched.log
exec "$@"
LAUNCH_EOF
cat >> "$FIXTURE/creations/pair/CMakeLists.txt" <<'CMAKE_EOF'
add_executable(launched launched.c)
set_property(TARGET launched PROPERTY C_COMPILER_LAUNCHER "bash;${PROJECT_SOURCE_DIR}/launch.sh")
CMAKE_EOF
echo "$PROGRAM" > "$FIXTURE/creations/pair/launched.c"
build zero T22 --target launched
assert_eq "$(verdict launched)" "current" "T22: launched target is current"
echo 'int changed;' >> "$FIXTURE/creations/pair/launched.c"
assert_contains "$(verdict launched)" "launched.c" "T22: the source edit is stale"
build zero "T22 again" --target launched
assert_eq "$(verdict launched)" "current" "T22: launched rebuild clears the edit"
assert_eq "$(cat "$BUILD/creations/pair/launched.log")" $'compile\ncompile' \
    "T22: the launcher ran for both compilations"

summarize "ir-build record tests (real cmake)"
