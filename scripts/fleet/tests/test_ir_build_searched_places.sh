#!/usr/bin/env bash
# However a compile is told where to look for a header, a build that writes one
# there after the compile is not recorded, and the next one brings it in
# (engine/tools/py/ir_build_record.py, _Commands). Each way has a source file and a
# directory of its own, so each is judged by its own object. Runs real cmake, make
# and a C compiler.

set -euo pipefail

SCRIPT_DIR=$(cd "$(dirname "$0")/../../.." && pwd)
# shellcheck source=lib_preflight.sh
source "$(dirname "$0")/lib_preflight.sh"
IR_BUILD="$SCRIPT_DIR/engine/tools/bin/ir-build"
IR_BUILD_RECORD="$SCRIPT_DIR/engine/tools/py/ir_build_record.py"

# shellcheck source=lib_hidden_edit_fixture.sh
source "$(dirname "$0")/lib_hidden_edit_fixture.sh"

# They lie outside the source tree and the build directory.
OUTSIDE="$(cd "$(mktemp -d)" && pwd -P)"
trap 'rm -rf "${FIXTURE:?}" "${IR_LOCK_ROOT%/locks}" "${OUTSIDE:?}"' EXIT

rm "$SOURCE"/*.c
echo "/* there */" > "$SOURCE/parked.text"

# find_in <case> <directory> <what sets it> [directive] [lines before it]: a source
# file that holds "yes-<case>" if a header <case>.h is in the directory, or else
# "no-<case>". Only this file is told of the directory, by the CMake text.
find_in() {
    local name="$1" directory="$2" setting="$3" directive="${4:-}" before="${5:-}"
    [[ -n "$directive" ]] || directive="#if __has_include(<$name.h>)"
    printf '%s\n' "$before" "$directive" "#define TEXT \"yes-$name\"" "#else" \
        "#define TEXT \"no-$name\"" "#endif" \
        "const char *ask_$name(void) { return TEXT; }" > "$SOURCE/ask_$name.c"
    SETTINGS+=("${setting//@SOURCE@/ask_$name.c}")
    CASES+=("$name|$directory/$name.h")
}
options() { echo "set_source_files_properties(@SOURCE@ PROPERTIES COMPILE_OPTIONS \"$1\")"; }

SETTINGS=()
CASES=()
find_in property gen/property \
    "set_source_files_properties(@SOURCE@ PROPERTIES INCLUDE_DIRECTORIES \"\${here}/gen/property\")"
find_in spaced "gen/with space" \
    "set_source_files_properties(@SOURCE@ PROPERTIES INCLUDE_DIRECTORIES \"\${here}/gen/with space\")"
find_in flags gen/flags \
    "set_source_files_properties(@SOURCE@ PROPERTIES COMPILE_FLAGS \"-I \${here}/gen/flags\")"
find_in option gen/option "$(options "-isystem;\${here}/gen/option")"
find_in relative gen/relative "$(options "-Igen/relative")"
find_in quoted gen/quoted "$(options "-iquotegen/quoted")" '#if __has_include("quoted.h")'
find_in prefixed gen/prefixed "$(options "-iprefix;\${here}/gen/pre;-iwithprefix;fixed")"
find_in passed gen/passed "$(options "-Wp,-I,\${here}/gen/passed")"
find_in listed gen/listed "$(options "@listed.options")"
find_in defined gen/defined "$(options "@defined.options")" '#if ASKED'
find_in named gen/named "$(options "-Igen/named;-DNAMED=<named.h>")" '#if __has_include(NAMED)'
find_in environment gen/environment ""
find_in computed gen/computed "" '#if __has_include(TEXT_OF(PLACE/LEAF.h))' \
    $'#define TEXT_OF(name) QUOTED(name)\n#define QUOTED(name) #name\n#define LEAF computed
#define PLACE '"$BINARY/gen/computed"
echo "const char *launched(void) { return 0; }" > "$SOURCE/launched.c"
case "$(uname -s)" in
    MINGW*|MSYS*|CYGWIN*) ;;
    *) find_in launched gen/launched "target_sources(launched PRIVATE @SOURCE@)
set_target_properties(launched PROPERTIES C_COMPILER_LAUNCHER \"\${here}/launch.sh\")" ;;
esac
if [[ "$(uname -s)" == Darwin ]]; then
    find_in framework gen/Some.framework/Headers "$(options "-F\${here}/gen")" \
        '#if __has_include(<Some/framework.h>)'
fi
BUILT_CASES=("${CASES[@]}")

# Headers put outside the source tree after the first build, with an old time.
CASES=()
find_in outside outside "$(options "-I$OUTSIDE/outside")"
find_in outside_listed outside_listed "$(options "@outside.options")"
if [[ "$(uname -s)" == Darwin ]]; then
    find_in outside_framework frameworks/Other.framework/Headers "$(options "-F$OUTSIDE/frameworks")" \
        '#if __has_include(<Other/outside_framework.h>)'
fi
OUTSIDE_CASES=("${CASES[@]}")

# Nothing tells these compiles of the directory: one asks for a header that the link
# step writes there, and the other reads one of that name from elsewhere.
CASES=()
find_in elsewhere gen/elsewhere ""
find_in twin gen/elsewhere "$(options "-I\${here}/twins")" '#include <twin.h>
#ifdef FROM_ELSEWHERE'
UNTOLD_CASES=("${CASES[@]}")
find_in added added ""
ALL_CASES=("${BUILT_CASES[@]}" "${OUTSIDE_CASES[@]}" "${CASES[@]}")

{
    echo "#include <stdio.h>"
    for row in "${ALL_CASES[@]}"; do echo "const char *ask_${row%%|*}(void);"; done
    echo "int main(void) {"
    for row in "${ALL_CASES[@]}"; do echo "    puts(ask_${row%%|*}());"; done
    echo "    return 0; }"
} > "$SOURCE/main.c"
{
    cat <<CMAKE_EOF
set(here \${CMAKE_CURRENT_BINARY_DIR})
file(GLOB asks ask_*.c)
list(REMOVE_ITEM asks \${CMAKE_CURRENT_SOURCE_DIR}/ask_launched.c)
file(WRITE \${here}/twins/twin.h "")
file(WRITE \${here}/listed.options "-Igen/listed")
file(WRITE \${here}/defined.options "-Igen/defined '-DASKED=__has_include(<defined.h>)'")
file(WRITE \${here}/outside.options "\"-I$OUTSIDE/outside_listed\"")
file(WRITE \${here}/launch.sh "#!/bin/sh\nexec \"\$@\" -I\${here}/gen/launched\n")
file(CHMOD \${here}/launch.sh PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE)
add_library(launched STATIC launched.c)
add_executable(late main.c \${asks})
CMAKE_EOF
    printf '%s\n' "${SETTINGS[@]}"
    echo "target_link_libraries(late launched)"
    for row in "${BUILT_CASES[@]}" "${UNTOLD_CASES[@]}"; do
        echo "file(MAKE_DIRECTORY \"\${here}/$(dirname "${row#*|}")\")"
        echo "add_custom_command(TARGET late POST_BUILD COMMAND \${CMAKE_COMMAND} -E copy_if_different" \
            "\${CMAKE_CURRENT_SOURCE_DIR}/parked.text \"\${here}/${row#*|}\")"
    done
} > "$SOURCE/CMakeLists.txt"

# The sources whose objects a build may have compiled too early, one a line.
too_early() {
    python3 - "$IR_BUILD_RECORD" "$BUILD" <<'PY_EOF' | tr -d '\r'
import sys
from pathlib import Path

sys.path.insert(0, str(Path(sys.argv[1]).parent))
import ir_build_record

for output in ir_build_record._compiled_too_early(Path(sys.argv[2])):
    print(f"{output.name.partition('.')[0]};")
PY_EOF
}
object_of() { find "$BINARY/CMakeFiles/late.dir" -name "$1.c.o*" ! -name '*.d'; }

rm -r "$BUILD"
export CPATH="$BINARY/gen/environment"
cmake -S "$FIXTURE" -B "$BUILD" -G "$GENERATOR" >"$FIXTURE/configure.log" 2>&1
build zero "a build that writes each header after the compile" --target late
assert_contains "$(verdict)" "no completed build" "it is not recorded"
assert_contains "$(cat "$BUILD_LOG")" "build the target again" "and says what to do"
early="$(too_early)"
held="$("$EXE" | tr -d '\r')"
for row in "${BUILT_CASES[@]}"; do
    assert_contains "$early" "ask_${row%%|*};" "${row%%|*}: compiled before its header"
    assert_contains "$held" "no-${row%%|*}" "${row%%|*}: holds its fallback"
done
for name in ask_elsewhere ask_twin main; do
    assert_absent "$early" "$name;" "$name: not taken for early"
done

untold() { mtime "$(object_of ask_elsewhere)"; mtime "$(object_of ask_twin)"; }
before="$(untold)"
build zero "the next build" --target late
assert_eq "$(verdict)" "current" "the next build is recorded"
held="$("$EXE" | tr -d '\r')"
for row in "${BUILT_CASES[@]}"; do
    assert_contains "$held" "yes-${row%%|*}" "${row%%|*}: the next build finds the header"
done
assert_eq "$(untold)" "$before" "what cannot find a header is not compiled again"
before="$(mtime "$EXE")"
build zero "a third build" --target late
assert_eq "$(mtime "$EXE")" "$before" "a third build has nothing to do"

# install <header>: puts one there as a package manager does, dated when it was made.
install() {
    sleep 1.1
    mkdir -p "$(dirname "$OUTSIDE/$1")"
    cp "$SOURCE/parked.text" "$OUTSIDE/$1"
    touch -t 200101010000 "$OUTSIDE/$1" "$(dirname "$OUTSIDE/$1")"
}
for row in "${OUTSIDE_CASES[@]}"; do
    assert_contains "$held" "no-${row%%|*}" "${row%%|*}: holds its fallback"
    install "${row#*|}"
    build zero "${row%%|*}" --target late
    assert_eq "$(verdict)" "current" "${row%%|*}: the build is recorded"
    assert_contains "$("$EXE" | tr -d '\r')" "yes-${row%%|*}" "${row%%|*}: and finds the header"
done

# No build has listed this directory before its first compile looks there.
sleep 1.1
mkdir "$OUTSIDE/added"
echo "set_source_files_properties(ask_added.c PROPERTIES INCLUDE_DIRECTORIES \"$OUTSIDE/added\")" \
    >> "$SOURCE/CMakeLists.txt"
build zero "a directory that CMake adds during the build" --target late
assert_contains "$("$EXE" | tr -d '\r')" "no-added" "added: holds its fallback"
install added/added.h
build zero "added" --target late
assert_eq "$(verdict)" "current" "added: the build is recorded"
assert_contains "$("$EXE" | tr -d '\r')" "yes-added" "added: and finds the header"

summarize "ir-build searched place tests (real cmake)"
