#!/usr/bin/env bash
# However a source asks whether a header exists, and wherever the header lies, a
# build that writes it after the compile is not recorded, and the next one brings
# it in (engine/tools/py/ir_build_record.py, _Compiles.asking). Each way has a
# source file of its own, so each is judged by its own object. Runs real cmake,
# make and a C compiler.

set -euo pipefail

SCRIPT_DIR=$(cd "$(dirname "$0")/../../.." && pwd)
# shellcheck source=lib_preflight.sh
source "$(dirname "$0")/lib_preflight.sh"
IR_BUILD="$SCRIPT_DIR/engine/tools/bin/ir-build"
IR_BUILD_RECORD="$SCRIPT_DIR/engine/tools/py/ir_build_record.py"

# shellcheck source=lib_hidden_edit_fixture.sh
source "$(dirname "$0")/lib_hidden_edit_fixture.sh"

rm "$SOURCE"/*.c
mkdir -p "$SOURCE/inc/docs"
echo "/* there */" > "$SOURCE/parked.text"

# ask <case> <header> <directive> [lines before it]: a source file that holds
# "yes-<case>" if the header is there, or else "no-<case>". It does not include the
# header, which would name it a second time.
ask() {
    local name="$1" header="$2" directive="$3" before="${4:-}"
    printf '%s\n' "$before" "$directive" "#define TEXT \"yes-$name\"" "#else" \
        "#define TEXT \"no-$name\"" "#endif" \
        "const char *ask_$name(void) { return TEXT; }" > "$SOURCE/ask_$name.c"
    HEADERS+=("$name|$header")
}

# Headers the link step writes, in directories the compiles search.
HEADERS=()
ask plain plain.h '#if __has_include(<plain.h>)'
ask comment comment.h '# /* optional */ if __has_include(<comment.h>)'
ask first_comment first_comment.h '/* optional */ #if __has_include(<first_comment.h>)'
ask long_comment long_comment.h $'#/* over\n two lines */if __has_include(<long_comment.h>)'
ask inner_comment inner_comment.h '#if __has_include /* a */ ( /* b */ <inner_comment.h> )'
ask digraph digraph.h '%:if __has_include(<digraph.h>)'
ask split split.h $'#if __has_include(<spl\\\nit.h>)'
ask split_space split_space.h $'#if __has_include(<split_\\ \nspace.h>)'
ask handed handed.h '#if HAS(<handed.h>)' '#define HAS(name) __has_include(name)'
ask handed_option handed_option.h '#if HAS(HANDED_OPTION)' '#define HAS(name) __has_include(name)'
ask joined joined.h '#if __has_include /* a */ (WHOLE)' '#define WHOLE <PART_ONE.h>'
ask handed_joined handed_joined.h '#if HAS(WHOLE)' \
    $'#define HAS(name) __has_include(name)\n#define WHOLE <PART_TWO.h>'
ask renamed renamed.h '#if HAS(WHOLE)' $'#define HAS __has_include\n#define WHOLE <PART_THREE.h>'
# No text shows these names, nor that some of them ask. A macro that asks in one
# file counts as one in all, so each case has a name of its own for what it tests.
ask pasted pasted.h '#if PAIR(__has_in,clude)(WHOLE)' \
    $'#define PAIR(a, b) a ## b\n#define PART pasted\n#define WHOLE <PART.h>'
ask pasted_body pasted_body.h '#if ASKED' \
    $'#define PART pasted_body\n#define WHOLE <PART.h>\n#define ASKED __has_ %:%: include(WHOLE)'
ask pasted_macro pasted_macro.h '#if JOIN(PRO,BE)(WHOLE)' \
    $'#define JOIN(a, b) a ## b\n#define PROBE(name) __has_include(name)
#define PART pasted_macro\n#define WHOLE <PART.h>'
ask pasted_option pasted_option.h '#if JOIN(FIRST,SECOND)(WHOLE)' \
    $'#define PASTE(a, b) a ## b\n#define JOIN(a, b) PASTE(a, b)
#define PART pasted_option\n#define WHOLE <PART.h>'
ask leaf leaf.h '#if HAS(<PART.h>)' $'#define HAS(name) __has_include(name)\n#define PART leaf'
ask second second.h '#if EITHER("none.h", WHOLE)' \
    $'#define EITHER(a, b) (__has_include(a) || __has_include(b))
#define PART second\n#define WHOLE <PART.h>'
ask given given.h '#if USE(HAS, WHOLE)' \
    $'#define USE(macro, name) macro(name)\n#define HAS(name) __has_include(name)
#define PART given\n#define WHOLE <PART.h>'
ask opened opened.h '#if __has_include OPEN WHOLE )' \
    $'#define OPEN (\n#define PART opened\n#define WHOLE <PART.h>'
ask option option.h '#if ASKED_BY_OPTION'
ask bare bare '#if __has_include(<bare>)'
ask above ../above/above.h '#if __has_include("../above/above.h")'
# Text that begins as a program does.
ask seeded seeded.h '#if __has_include(<seeded.h>)' 'MZ_NOTHING'
ask whole ../whole/whole.h '#if __has_include(WHOLE_PATH)'
ask cmake_dir ../CMakeFiles/generated/cmake_dir.h '#if __has_include(<cmake_dir.h>)'
ask git_dir ../.git/git_dir.h '#if __has_include(<git_dir.h>)'
case "$(uname -s)" in
    MINGW*|MSYS*|CYGWIN*) ;;
    *)
        ask accent Énorme.h '#if __has_include("Énorme.h")'
        # This blank is a character of a name to everything that reads it.
        blank=$'\xc2\xa0'
        ask unbroken "${blank}unbroken.h" "#if __has_include(<${blank}unbroken.h>)" ;;
esac
case "$(uname -s)" in
    # A file system of a Mac takes both ways to write an accent for one name.
    Darwin) ask composed $'e\xcc\x81tat.h' $'#if __has_include("\xc3\xa9tat.h")' ;;
esac
LATE_CASES=("${HEADERS[@]}")

# Headers added to the source tree after the first build.
HEADERS=()
ask new_comment new_comment.h '# /* optional */ if __has_include(<new_comment.h>)'
ask new_bare new_bare '#if __has_include(<new_bare>)'
ask new_docs docs/new_docs.h '#if __has_include(<docs/new_docs.h>)'
SOURCE_CASES=("${HEADERS[@]}")

# Two files that ask for no header there is, though one names one outside of quotes
# and has a way to ask, and an option gives the other the path of the program.
cat > "$SOURCE/ask_nothing.c" <<'C_EOF'
/* plain.h */
#define HAS(name) __has_include(name)
#define JOIN(a, b) a ## b /* never __has_ and include */
#if defined(__has_include) && HAS("none.h")
#endif // __has_include (as above)
const char *ask_nothing(void) { return "nothing"; }
C_EOF
echo 'const char *ask_path(void) { return PROGRAM; }' > "$SOURCE/ask_path.c"

{
    echo "#include <stdio.h>"
    for row in "${LATE_CASES[@]}" "${SOURCE_CASES[@]}"; do echo "const char *ask_${row%%|*}(void);"; done
    echo "const char *ask_nothing(void); const char *ask_path(void);"
    echo "int main(void) {"
    for row in "${LATE_CASES[@]}" "${SOURCE_CASES[@]}"; do echo "    puts(ask_${row%%|*}());"; done
    echo "    puts(ask_nothing()); puts(ask_path()); return 0; }"
} > "$SOURCE/main.c"
{
    cat <<'CMAKE_EOF'
file(GLOB asks CONFIGURE_DEPENDS ask_*.c)
set(gen ${CMAKE_CURRENT_BINARY_DIR}/gen)
set(own ${CMAKE_CURRENT_BINARY_DIR}/CMakeFiles/generated)
set(git ${CMAKE_CURRENT_BINARY_DIR}/.git)
file(MAKE_DIRECTORY ${gen} ${own} ${git} ${CMAKE_CURRENT_BINARY_DIR}/above
    ${CMAKE_CURRENT_BINARY_DIR}/whole)
# An option that asks counts for every compile of its target.
list(REMOVE_ITEM asks ${CMAKE_CURRENT_SOURCE_DIR}/ask_option.c
    ${CMAKE_CURRENT_SOURCE_DIR}/ask_whole.c ${CMAKE_CURRENT_SOURCE_DIR}/ask_pasted_option.c)
add_library(pieces STATIC ask_pasted_option.c)
target_include_directories(pieces PRIVATE ${gen})
target_compile_definitions(pieces PRIVATE FIRST=__has_in SECOND=clude)
add_library(asked STATIC ask_option.c)
target_include_directories(asked PRIVATE ${gen})
target_compile_options(asked PRIVATE "-DASKED_BY_OPTION=__has_include(<option.h>)")
add_executable(late main.c ${asks})
# No option of this target names the directory: the path is in a definition.
add_library(unsearched STATIC ask_whole.c)
target_compile_definitions(unsearched PRIVATE
    "WHOLE_PATH=\"${CMAKE_CURRENT_BINARY_DIR}/whole/whole.h\"")
target_link_libraries(late asked unsearched pieces)
target_include_directories(late PRIVATE ${gen} ${own} ${git} inc)
target_compile_definitions(late PRIVATE PART_ONE=joined PART_TWO=handed_joined
    PART_THREE=renamed MZ_NOTHING= "HANDED_OPTION=<handed_option.h>")
set_source_files_properties(ask_path.c PROPERTIES COMPILE_DEFINITIONS
    "PROGRAM=\"${CMAKE_CURRENT_BINARY_DIR}/late\"")
CMAKE_EOF
    for row in "${LATE_CASES[@]}"; do
        echo "add_custom_command(TARGET late POST_BUILD COMMAND \${CMAKE_COMMAND} -E copy_if_different" \
            "\${CMAKE_CURRENT_SOURCE_DIR}/parked.text \"\${gen}/${row#*|}\")"
    done
} > "$SOURCE/CMakeLists.txt"

# The sources whose objects a build may have compiled too early, one a line.
too_early() {
    python3 - "$IR_BUILD_RECORD" "$BUILD" <<'PY_EOF' | tr -d '\r'
import sys
from pathlib import Path

sys.path.insert(0, str(Path(sys.argv[1]).parent))
import ir_build_record

for rule, _ in ir_build_record._ran_too_early(Path(sys.argv[2]))[0]:
    print(f"{rule.output.name.partition('.')[0]};")
PY_EOF
}
object_of() { find "$BINARY/CMakeFiles/late.dir" -name "$1.c.o*" ! -name '*.d'; }

rm -r "$BUILD"
cmake -S "$FIXTURE" -B "$BUILD" -G "$GENERATOR" >"$FIXTURE/configure.log" 2>&1
build zero "a build that writes each header after the compile" --target late
assert_contains "$(verdict)" "no completed build" "it is not recorded"
assert_contains "$(cat "$BUILD_LOG")" "build the target again" "and says what to do"
early="$(too_early)"
held="$("$EXE" | tr -d '\r')"
for row in "${LATE_CASES[@]}"; do
    assert_contains "$early" "ask_${row%%|*};" "${row%%|*}: compiled before its header"
    assert_contains "$held" "no-${row%%|*}" "${row%%|*}: holds its fallback"
done
for name in ask_nothing ask_path main; do
    assert_absent "$early" "$name;" "$name: not taken for early"
done

before="$(mtime "$(object_of ask_nothing)") $(mtime "$(object_of ask_path)")"
build zero "the next build" --target late
assert_eq "$(verdict)" "current" "the next build is recorded"
held="$("$EXE" | tr -d '\r')"
for row in "${LATE_CASES[@]}"; do
    assert_contains "$held" "yes-${row%%|*}" "${row%%|*}: the next build finds the header"
done
assert_eq "$(mtime "$(object_of ask_nothing)") $(mtime "$(object_of ask_path)")" "$before" \
    "what asks for nothing is not compiled again"
before="$(mtime "$EXE")"
build zero "a third build" --target late
assert_eq "$(mtime "$EXE")" "$before" "a third build has nothing to do"

sleep 1.1
for row in "${SOURCE_CASES[@]}"; do
    assert_contains "$held" "no-${row%%|*}" "${row%%|*}: holds its fallback"
    cp "$SOURCE/parked.text" "$SOURCE/inc/${row#*|}"
    assert_contains "$(verdict)" "$(basename "${row#*|}")" "${row%%|*}: the new header is named"
    build zero "${row%%|*}" --target late
    assert_eq "$(verdict)" "current" "${row%%|*}: the build is recorded"
    assert_contains "$("$EXE" | tr -d '\r')" "yes-${row%%|*}" "${row%%|*}: and finds the header"
    sleep 1.1
done

summarize "ir-build asked header tests (real cmake)"
