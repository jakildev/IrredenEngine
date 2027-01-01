#!/usr/bin/env bash
# ir-build changes no file outside its build directory, and does not record a
# build when an output there may be stale (engine/tools/py/ir_build_record.py,
# OutsideOutput). Runs real cmake, make and a C compiler.

set -euo pipefail

SCRIPT_DIR=$(cd "$(dirname "$0")/../../.." && pwd)
# shellcheck source=lib_preflight.sh
source "$(dirname "$0")/lib_preflight.sh"
IR_BUILD="$SCRIPT_DIR/engine/tools/bin/ir-build"
IR_BUILD_RECORD="$SCRIPT_DIR/engine/tools/py/ir_build_record.py"

for subject in "$IR_BUILD" "$IR_BUILD_RECORD"; do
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
SOURCE="$FIXTURE/creations/outer"
BUILD="$FIXTURE/build"
BINARY="$BUILD/creations/outer"
AWAY="$FIXTURE/away"
BUILD_LOG="$FIXTURE/build.log"
mkdir -p "$SOURCE" "$AWAY" "$BINARY"
ln -s "$AWAY" "$BINARY/away"
cat > "$FIXTURE/CMakeLists.txt" <<'CMAKE_EOF'
cmake_minimum_required(VERSION 3.20)
project(probe C)
file(WRITE "${CMAKE_BINARY_DIR}/other.c" "int main(void) { return 0; }\n")
add_executable(other "${CMAKE_BINARY_DIR}/other.c")
add_subdirectory(creations/outer)
CMAKE_EOF
cat > "$SOURCE/CMakeLists.txt" <<'CMAKE_EOF'
set(plain_made ${CMAKE_CURRENT_SOURCE_DIR}/made.c)
set(linked_made ${CMAKE_CURRENT_BINARY_DIR}/away/made.c)
foreach(name plain linked)
    set(text ${CMAKE_CURRENT_SOURCE_DIR}/${name}.text)
    add_custom_command(OUTPUT ${${name}_made} DEPENDS ${text} COMMAND ${CMAKE_COMMAND}
        -D "IN=${text}" -D OUT=${${name}_made} -P ${CMAKE_CURRENT_SOURCE_DIR}/embed.cmake)
    add_executable(${name} main.c ${${name}_made})
endforeach()
CMAKE_EOF
cat > "$SOURCE/embed.cmake" <<'CMAKE_EOF'
file(READ "${IN}" text)
string(STRIP "${text}" text)
file(WRITE "${OUT}" "const char *const note = \"${text}\";\n")
CMAKE_EOF
cat > "$SOURCE/main.c" <<'C_EOF'
#include <stdio.h>
extern const char *const note;
int main(void) { puts(note); return 0; }
C_EOF
echo "first" > "$SOURCE/plain.text"
echo "first" > "$SOURCE/linked.text"

rc=0
cmake -S "$FIXTURE" -B "$BUILD" -G "$GENERATOR" >"$FIXTURE/configure.log" 2>&1 || rc=$?
assert_eq "$rc" "0" "fixture configures"

# build <label> <target...>
build() {
    local label="$1" status=0
    shift
    (cd "$FIXTURE" && "$IR_BUILD" --target "$@") >"$BUILD_LOG" 2>&1 || status=$?
    assert_eq "$status" "0" "$label: ir-build exit status"
}

verdict() {
    python3 "$IR_BUILD_RECORD" check --build-dir "$BUILD" "$1" 2>&1 | tr -d '\r' || true
}

# The check needs a target of a creation, which `other` is not.
recorded() {
    if [[ -f "$BUILD/.ir-build/records/$1.json" ]]; then echo yes; else echo no; fi
}

mtime() {
    python3 -c 'import os,sys; print(os.stat(sys.argv[1]).st_mtime_ns)' "$1" | tr -d '\r'
}

# The time the record dates an output with to have it remade.
MADE_OLD_NS="$(python3 -c 'import sys; sys.path.insert(0, sys.argv[1])
import ir_build_record; print(ir_build_record._OLDEST_NS)' "$(dirname "$IR_BUILD_RECORD")" | tr -d '\r')"

# build_twice <label> <target>: the first build writes the outside output,
# which also counts as an input, so only the second can be accepted.
build_twice() {
    build "$1" "$2"
    build "$1, again" "$2"
    assert_contains "$(verdict "$2")" "$2: current" "$1: accepted"
}

# expect_untouched <label> <target> <text>: with $OUTPUT possibly stale, a build
# changes no output's time and is not recorded, whichever target it names. The
# advice it prints then brings <target> up to date.
expect_untouched() {
    local before
    before="$(mtime "$OUTPUT") $(mtime "$OBJECT")"
    build "$1" other
    assert_eq "$(mtime "$OUTPUT") $(mtime "$OBJECT")" "$before" "$1: no output is changed"
    assert_contains "$(cat "$BUILD_LOG")" "delete each and build the target twice: $NAMED" \
        "$1: the output is named"
    assert_eq "$(recorded other)" "no" "$1: that build is not recorded"
    build "$1, the target" "$2"
    assert_contains "$(verdict "$2")" "$2: stale" "$1: nor is one of the target"
    rm "$OUTPUT"
    build_twice "$1, deleted" "$2"
    assert_eq "$("$BINARY/$2" | tr -d '\r')" "$3" "$1: the target holds the edit"
}

build "first build" plain linked
OBJECT="$BINARY/CMakeFiles/plain.dir/main.c.o"
[[ -f "$OBJECT" ]] || OBJECT="${OBJECT}bj"

while IFS='|' read -r target OUTPUT NAMED; do
    # MSYS makes a copy where the host allows no links.
    [[ "$target" != linked || -L "$BINARY/away" ]] || continue
    build_twice "$target" "$target"

    python3 -c 'import os, sys, time; os.utime(sys.argv[1], (time.time() + 9000,) * 2)' "$OUTPUT"
    expect_untouched "$target, dated in the future" "$target" first

    # make takes an input written at the same moment as the output for older.
    python3 - "$SOURCE/$target.text" "$OUTPUT" <<'PY_EOF'
import os
import sys

path, output = sys.argv[1:]
with open(path, "w", encoding="utf-8") as stream:
    stream.write("second")
os.utime(output)
written = os.stat(output).st_mtime_ns
os.utime(path, ns=(written, written))
PY_EOF
    expect_untouched "$target, a hidden edit" "$target" second
done <<ROWS_EOF
plain|$SOURCE/made.c|$SOURCE/made.c
linked|$AWAY/made.c|$BINARY/away/made.c
ROWS_EOF

# Without `settled` nothing shows what any output was made from.
rm "$BUILD/.ir-build/settled"
OUTPUT="$SOURCE/made.c"
NAMED="$OUTPUT"
if [[ -L "$BINARY/away" ]]; then
    before="$(mtime "$OBJECT")"
    build "no settled, both outputs" other
    assert_eq "$(mtime "$OBJECT")" "$before" "no settled, both outputs: no output is changed"
    assert_contains "$(cat "$BUILD_LOG")" "$BINARY/away/made.c" \
        "no settled, both outputs: the linked one is named too"
    rm "$AWAY/made.c"
fi
expect_untouched "no settled" plain second

# A hard link outside the build directory shares its times with the output.
EXE="$BINARY/plain"
[[ -f "$EXE" ]] || EXE="$EXE.exe"

# share <file>: gives it a second name in $ALIASES, or fails where links are copies.
share() {
    ln "$1" "$ALIASES/$(basename "$1")"
    [[ "$1" -ef "$ALIASES/$(basename "$1")" ]]
}

# expect_aliases_kept <label> <command...>: once the command has put the outputs
# in doubt, a build of something else is recorded and changes no other name of
# them. The next one brings the target up to date.
expect_aliases_kept() {
    local label="$1" name before
    shift
    ALIASES="$(mktemp -d "$FIXTURE/aliases.XXXXXX")"
    share "$OBJECT" && share "$EXE" || { echo "  note: no hard links here, $label not run"; return 0; }
    "$@"
    before="$(for name in "$ALIASES"/*; do mtime "$name"; done)"
    build "$label" other
    assert_eq "$(for name in "$ALIASES"/*; do mtime "$name"; done)" "$before" \
        "$label: the other names keep their times"
    assert_eq "$(recorded other)" "yes" "$label: that build is recorded"
    assert_eq "$(mtime "$OBJECT")" "$MADE_OLD_NS" "$label: the output itself is made old"
    assert_eq "$("$EXE" | tr -d '\r')" "second" "$label: the program still runs"
    build "$label, the target" plain
    assert_contains "$(verdict plain)" "plain: current" "$label: the target is accepted"
    assert_eq "$("$EXE" | tr -d '\r')" "$PRINTED" "$label: and holds the edit"
}

date_ahead() { python3 -c 'import os, sys, time
for path in sys.argv[1:]: os.utime(path, (time.time() + 9000,) * 2)' "$@"; }

hide_main_edit() {
    python3 - "$SOURCE/main.c" "$OBJECT" <<'PY_EOF'
import os
import sys

path, output = sys.argv[1:]
with open(path, encoding="utf-8") as stream:
    text = stream.read()
with open(path, "w", encoding="utf-8") as stream:
    stream.write(text.replace("puts(note);", 'puts("third");'))
os.utime(output)
written = os.stat(output).st_mtime_ns
os.utime(path, ns=(written, written))
PY_EOF
}

# The rule outside the build directory would keep any of these from being recorded.
rm -f "$BUILD/.ir-build/settled"
sed -i.bak 's|^set(plain_made .*|set(plain_made ${CMAKE_CURRENT_BINARY_DIR}/made_here.c)|
s|^set(linked_made .*|set(linked_made ${CMAKE_CURRENT_BINARY_DIR}/made_there.c)|' "$SOURCE/CMakeLists.txt"
rm "$SOURCE/CMakeLists.txt.bak" "$SOURCE/made.c"
rm -f "$AWAY/made.c"
build "outputs inside" plain
# What a build interrupted while it copied a read-only output leaves. Windows
# does not let such a file be deleted.
UNSHARED="$BUILD/.ir-build/unshared"
[[ "$GENERATOR" == MinGW* ]] || install -m 444 /dev/null "$UNSHARED"
PRINTED=second
expect_aliases_kept "hard links, no settled" rm "$BUILD/.ir-build/settled"
expect_aliases_kept "hard links, dated in the future" date_ahead "$OBJECT" "$EXE"
PRINTED=third
expect_aliases_kept "hard links, a hidden edit" hide_main_edit
assert_eq "$([[ -e "$UNSHARED" ]] && echo left || echo gone)" "gone" "hard links: no copy is left over"

summarize "ir-build outside output tests (real cmake)"
