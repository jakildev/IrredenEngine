#!/usr/bin/env bash
# However a link line leads to an object or a library, new content in that file is
# refused by the check and brought in by the next build, although make knows nothing
# of it (engine/tools/py/ir_build_record.py, _Link). Each way has a program of its
# own, so each is judged by its own link. Runs real cmake, make and a C compiler.

set -euo pipefail

SCRIPT_DIR=$(cd "$(dirname "$0")/../../.." && pwd)
# shellcheck source=lib_preflight.sh
source "$(dirname "$0")/lib_preflight.sh"
IR_BUILD="$SCRIPT_DIR/engine/tools/bin/ir-build"
IR_BUILD_RECORD="$SCRIPT_DIR/engine/tools/py/ir_build_record.py"

# shellcheck source=lib_hidden_edit_fixture.sh
source "$(dirname "$0")/lib_hidden_edit_fixture.sh"

# It lies outside the source tree and the build directory.
OUTSIDE="$(cd "$(mktemp -d)" && pwd -P)"
trap 'rm -rf "${FIXTURE:?}" "${IR_LOCK_ROOT%/locks}" "${OUTSIDE:?}"' EXIT

echo '#include <stdio.h>
const char *word(void);
int main(void) { puts(word()); return 0; }' > "$SOURCE/main.c"
echo 'const char *word(void) { return "first"; }' > "$SOURCE/other.c"
echo 'int unused;' > "$SOURCE/unused.c"
echo 'int common;' > "$SOURCE/common.c"
for word in first second; do
    echo "const char *word(void) { return \"$word\"; }" > "$OUTSIDE/$word.c"
    "$COMPILER" -c "$OUTSIDE/$word.c" -o "$OUTSIDE/$word.o"
    rm -f "$OUTSIDE/$word.a"
    ar qc "$OUTSIDE/$word.a" "$OUTSIDE/$word.o"
    ranlib "$OUTSIDE/$word.a"
done

# put <first|second> <file>: an object, or an archive of one, that holds the word.
put() {
    mkdir -p "$(dirname "$2")"
    case "$2" in
        *.o) cp "$OUTSIDE/$1.o" "$2" ;;
        *) cp "$OUTSIDE/$1.a" "$2" ;;
    esac
}

# link_with <case> <file> <what leads to it>: a program that gets its word from the
# file. Only its own link is told of the file, by the CMake text.
OUTSIDE_CASES=()
INSIDE_CASES=()
SETTINGS=()
link_with() {
    put first "$2"
    SETTINGS+=("add_executable(link_$1 main.c)" "add_dependencies(late link_$1)" "${3//@/link_$1}")
    case "$2" in
        "$BUILD"/*) INSIDE_CASES+=("$1|$2") ;;
        *) OUTSIDE_CASES+=("$1|$2") ;;
    esac
}
options() { echo "target_link_options(@ PRIVATE \"$1\")"; }
listed() { echo "$2" > "$SOURCE/$1.options"; }

rm -r "$BUILD"
listed blank ""
listed response "\"$OUTSIDE/response/in.o\""
listed outer "&$SOURCE/inner.options"
sed -i.bak 's/&/@/' "$SOURCE/outer.options"
listed inner "\"$OUTSIDE/nested/with space.o\""
listed archive "$OUTSIDE/archive/libin.a"
listed searched "-L$OUTSIDE/searched -lsearched"
listed wrapped "$OUTSIDE/wrapped/in.o"
listed built "built/in.o"
HERE='${CMAKE_CURRENT_SOURCE_DIR}'
printf '%s\n' "-Wl,-rpath,\"/one" "-o $BINARY/rewritten.o" "/two\"" "$BINARY/rewritten.o" \
    > "$SOURCE/rewritten.options"
AT="target_link_options(@ PRIVATE"
link_with plain "$OUTSIDE/plain/in.o" "$(options "$OUTSIDE/plain/in.o")"
link_with response "$OUTSIDE/response/in.o" "$AT \"\${at}$HERE/response.options\")"
link_with nested "$OUTSIDE/nested/with space.o" "$AT \"\${at}$HERE/outer.options\")"
printf '%1200000s"%s"\n' "" "$OUTSIDE/large/in.o" > "$SOURCE/large.options"
link_with large "$OUTSIDE/large/in.o" "$AT \"\${at}$HERE/large.options\")"
echo "$OUTSIDE/\\esc\\aped/in\\.o" > "$SOURCE/escaped.options"
link_with escaped "$OUTSIDE/escaped/in.o" "$AT \"\${at}$HERE/escaped.options\")"
# Text that begins as a program does.
echo "int seed;" > "$OUTSIDE/seed.c"
"$COMPILER" -c "$OUTSIDE/seed.c" -o "$SOURCE/MZseed.o"
printf 'MZseed.o %s -g\0' "$OUTSIDE/seeded/in.o" > "$SOURCE/seeded.options"
link_with seeded "$OUTSIDE/seeded/in.o" "$AT \"\${at}$HERE/seeded.options\")"
link_with archive "$OUTSIDE/archive/libin.a" "$AT \"\${at}$HERE/archive.options\")"
link_with searched "$OUTSIDE/searched/libsearched.a" "$AT \"\${at}$HERE/searched.options\")"
link_with passed "$OUTSIDE/passed/in.o" "$(options "-Wl,$OUTSIDE/passed/in.o")"
link_with divided "$OUTSIDE/one=two/in.o" "$(options "-Wl,$OUTSIDE/one=two/in.o,$HERE/MZseed.o")"
link_with wrapped "$OUTSIDE/wrapped/in.o" "$AT \"-Wl,\${at}$HERE/wrapped.options\")"
# Words that only look as if they gave the object as a file to write: part of a quoted
# word of several lines, and the value of another option.
printf '%s\n' "-Wl,-rpath,\"/one" "-o $OUTSIDE/quoted/in.o" "/two\"" "$OUTSIDE/quoted/in.o" \
    > "$SOURCE/quoted.options"
link_with quoted "$OUTSIDE/quoted/in.o" "$AT \"\${at}$HERE/quoted.options\")"
link_with valued "$OUTSIDE/valued/in.o" "$(options "-Wl,-rpath,-Map,$OUTSIDE/valued/in.o")"
# A file that the link does write, in every build and maybe after the program.
case "$(uname -s)" in Darwin) MAP=-map ;; *) MAP=-Map ;; esac
link_with mapped "$OUTSIDE/mapped/in.o" \
    "$(options "-Wl,$MAP,$OUTSIDE/mapped/link.map;$OUTSIDE/mapped/in.o")"
listed charted "-Wl,$MAP,creations/late/charted.map $OUTSIDE/charted/in.o"
link_with charted "$OUTSIDE/charted/in.o" "$AT \"\${at}$HERE/charted.options\")"
link_with library "$OUTSIDE/library/liblibrary.a" \
    "target_link_directories(@ PRIVATE \"$OUTSIDE/library\")
target_link_libraries(@ library)"
link_with apart "$OUTSIDE/apart/libapart.a" "$(options "SHELL:-L $OUTSIDE/apart -l apart")"
link_with joined "$OUTSIDE/joined/libjoined.a" "$(options "-Wl,-L$OUTSIDE/joined,-ljoined")"
link_with environment "$OUTSIDE/environment/libenvironment.a" "$(options "-lenvironment")"
link_with member "$OUTSIDE/member/in.o" "add_library(member STATIC unused.c)
set_target_properties(member PROPERTIES STATIC_LIBRARY_OPTIONS \"$OUTSIDE/member/in.o\")
target_link_libraries(@ member)"
case "$(uname -s)" in
    MINGW*|MSYS*|CYGWIN*) ;;
    *)
        # This blank is a character of a name to everything that reads it.
        blank=$'\xc2\xa0'
        echo "-g $OUTSIDE/no${blank}break\"/in.o\" -g" > "$SOURCE/unbroken.options"
        link_with unbroken "$OUTSIDE/no${blank}break/in.o" "$AT \"\${at}$HERE/unbroken.options\")"
        link_with unbroken_line "$OUTSIDE/line${blank}break/in.o" \
            "$(options "$OUTSIDE/line${blank}break/in.o")" ;;
esac
if [[ "$(uname -s)" == Darwin ]]; then
    printf '%s\n' MZseed.o "$OUTSIDE/seeded list/in.o" > "$SOURCE/seeded.text"
    link_with seeded_list "$OUTSIDE/seeded list/in.o" "$(options "-Wl,-filelist,$HERE/seeded.text")"
    printf '%s\n' "# it's a comment" "$OUTSIDE/configured/in.o" > "$SOURCE/configured.options"
    link_with configured "$OUTSIDE/configured/in.o" "$(options "--config=$HERE/configured.options")"
    echo "$OUTSIDE/file list/in.o" > "$SOURCE/files.text"
    link_with file_list "$OUTSIDE/file list/in.o" "$(options "-Wl,-filelist,$HERE/files.text")"
    # GCC does not read this encoding.
    printf '%s' "\"$OUTSIDE/wide/in.o\"" | iconv -f UTF-8 -t UTF-16 > "$SOURCE/wide.options"
    link_with wide "$OUTSIDE/wide/in.o" "$AT \"\${at}$HERE/wide.options\")"
    link_with framework "$OUTSIDE/Some.framework/Some" "$(options "SHELL:-F$OUTSIDE -framework Some")"
elif [[ "$(uname -s)" == Linux ]]; then
    printf -- '-g\f%s\f-g\n' "$OUTSIDE/fed/in.o" > "$SOURCE/fed.options"
    link_with fed "$OUTSIDE/fed/in.o" "$AT \"\${at}$HERE/fed.options\")"
    echo "/* it's a comment */ INPUT(MZseed.o $OUTSIDE/noted/in.o)" > "$SOURCE/noted.text"
    link_with noted "$OUTSIDE/noted/in.o" "$(options "$HERE/noted.text")"
    echo "INPUT($OUTSIDE/script/in.o)" > "$SOURCE/script.text"
    link_with script "$OUTSIDE/script/in.o" "$(options "$HERE/script.text")"
fi
# The check leaves what lies in the build directory to the next build.
link_with built "$BINARY/built/in.o" "$AT \"\${at}$BINARY/built.options\")"
link_with built_library "$BINARY/libs/libbuilt.a" "$(options "-L$BINARY/libs;-lbuilt")"

{
    echo 'set(at "@")'
    # A GNU linker takes from an archive only what something before it has asked for.
    echo 'if(NOT APPLE)'
    echo '  add_link_options(-Wl,-u,word)'
    echo 'endif()'
    echo 'file(COPY ${CMAKE_CURRENT_SOURCE_DIR}/built.options DESTINATION ${CMAKE_CURRENT_BINARY_DIR})'
    echo 'file(COPY ${CMAKE_CURRENT_SOURCE_DIR}/MZseed.o DESTINATION ${CMAKE_CURRENT_BINARY_DIR})'
    echo 'add_executable(late main.c)'
    echo 'target_link_options(late PRIVATE "${at}${CMAKE_CURRENT_SOURCE_DIR}/blank.options")'
    echo 'add_library(beside OBJECT other.c)'
    echo 'target_link_options(late PRIVATE $<TARGET_OBJECTS:beside>)'
    echo 'add_dependencies(late beside)'
    echo 'add_library(common STATIC common.c)'
    echo 'target_link_libraries(late common)'
    echo 'add_executable(aside main.c other.c)'
    echo 'target_link_libraries(aside common)'
    echo 'add_executable(rewritten main.c)'
    echo "target_link_options(rewritten PRIVATE \"\${at}$HERE/rewritten.options\")"
    for step in "PRE_LINK first" "POST_BUILD second"; do
        echo "add_custom_command(TARGET rewritten ${step% *} COMMAND \${CMAKE_COMMAND} -E copy" \
            "\"$OUTSIDE/${step#* }.o\" \"$BINARY/rewritten.o\")"
    done
    printf '%s\n' "${SETTINGS[@]}"
} > "$SOURCE/CMakeLists.txt"

holds() { "$BINARY/link_$1" | tr -d '\r'; }
# Without the program whose object has a space in its path: a GNU linker lists that
# path unquoted, so make looks for a file that is not there and links in every build.
links() {
    local row
    for row in "${OUTSIDE_CASES[@]}" "${INSIDE_CASES[@]}"; do
        [[ "$row" == *" "* ]] || mtime "$BINARY/link_${row%%|*}"
    done
}

export LIBRARY_PATH="$OUTSIDE/environment"
cmake -S "$FIXTURE" -B "$BUILD" -G "$GENERATOR" >"$FIXTURE/configure.log" 2>&1 ||
    { cat "$FIXTURE/configure.log"; exit 1; }
build zero "first build" --target late
[[ -f "$BINARY/late" || -f "$BINARY/late.exe" ]] || { cat "$BUILD_LOG"; exit 1; }
assert_eq "$(verdict)" "current" "the first build is recorded"
before="$(links)"
build zero "a build with nothing to do" --target late
assert_eq "$(links)" "$before" "and the next one links nothing"
assert_eq "$(verdict)" "current" "and is recorded"

# newer <file>: what the check says while the file has a later time.
newer() {
    python3 - "$1" "$IR_BUILD_RECORD" "$BUILD" <<'PY_EOF' | tr -d '\r'
import os
import subprocess
import sys

path, module, build_dir = sys.argv[1:]
info = os.stat(path)
os.utime(path)
print(subprocess.run([sys.executable, module, "check", "--build-dir", build_dir, "late"],
                     capture_output=True, text=True).stderr)
os.utime(path, ns=(info.st_atime_ns, info.st_mtime_ns))
PY_EOF
}
for row in "${OUTSIDE_CASES[@]}"; do
    assert_eq "$(holds "${row%%|*}")" "first" "${row%%|*}: links the first file"
    assert_contains "$(newer "${row#*|}")" "${row#*|}" "${row%%|*}: a newer file is refused by name"
done

sleep 1.1
for row in "${OUTSIDE_CASES[@]}" "${INSIDE_CASES[@]}"; do put second "${row#*|}"; done
build zero "every file replaced" --target late
assert_eq "$(verdict)" "current" "every file replaced: the build is recorded"
for row in "${OUTSIDE_CASES[@]}" "${INSIDE_CASES[@]}"; do
    assert_eq "$(holds "${row%%|*}")" "second" "${row%%|*}: the next build links the new file"
done

# An archive that a search now finds first, dated when it was made.
sleep 1.1
echo "target_link_directories(link_library BEFORE PRIVATE \"$OUTSIDE/earlier\")" >> "$SOURCE/CMakeLists.txt"
mkdir "$OUTSIDE/earlier"
build zero "an earlier directory without the library" --target late
assert_eq "$(holds library)" "second" "an earlier directory without the library changes nothing"
sleep 1.1
put first "$OUTSIDE/earlier/liblibrary.a"
touch -t 200101010000 "$OUTSIDE/earlier/liblibrary.a" "$OUTSIDE/earlier"
build zero "a library found first" --target late
assert_eq "$(verdict)" "current" "a library found first: the build is recorded"
assert_eq "$(holds library)" "first" "a library found first: is linked"

# Make compiles this object, but does not know that the program holds it.
sleep 1.1
echo 'const char *word(void) { return "second"; }' > "$SOURCE/other.c"
before="$(links)"
build zero "an object of another target" --target late
if [[ "$("$EXE" | tr -d '\r')" != second ]]; then
    assert_contains "$(verdict)" "no completed build" "a program without the new object is not recorded"
    assert_contains "$(cat "$BUILD_LOG")" "build the target again" "and the build says what to do"
fi
build zero "an object of another target, again" --target late
assert_eq "$(verdict)" "current" "the next build is recorded"
assert_eq "$("$EXE" | tr -d '\r')" "second" "and holds the new object"
assert_eq "$(links)" "$before" "and links no other program again"

# Make itself links this program again when it is next asked for it.
build zero "a program that shares a library" --target aside
sleep 1.1
echo 'int common = 1;' > "$SOURCE/common.c"
build zero "only the other program that has the library" --target late
assert_eq "$(verdict)" "current" "a program left for make to link does not hold up the record"

record_of() { [[ -f "$BUILD/.ir-build/records/$1.json" ]] && echo yes || echo no; }
assert_eq "$(record_of late)" "yes" "the record file is where this suite looks"
build zero "an object that the build writes before the link and after it" --target rewritten
assert_eq "$("$BINARY/rewritten" | tr -d '\r')" "first" "the program has the earlier one"
assert_eq "$(record_of rewritten)" "no" "and is not recorded"

summarize "ir-build link input tests (real cmake)"
