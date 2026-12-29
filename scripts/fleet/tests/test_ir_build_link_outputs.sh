#!/usr/bin/env bash
# A file that one link writes and another one reads, where the words of both seem to
# say that they write it: what the one link did proves nothing for the other
# (engine/tools/py/ir_build_record.py, _Commands._is_left). Also a written file whose
# name has a character that divides words elsewhere. Runs real cmake, make and a C
# compiler.

set -euo pipefail

SCRIPT_DIR=$(cd "$(dirname "$0")/../../.." && pwd)
# shellcheck source=lib_preflight.sh
source "$(dirname "$0")/lib_preflight.sh"
IR_BUILD="$SCRIPT_DIR/engine/tools/bin/ir-build"
IR_BUILD_RECORD="$SCRIPT_DIR/engine/tools/py/ir_build_record.py"

# shellcheck source=lib_hidden_edit_fixture.sh
source "$(dirname "$0")/lib_hidden_edit_fixture.sh"

OUTSIDE="$(cd "$(mktemp -d)" && pwd -P)"
trap 'rm -rf "${FIXTURE:?}" "${IR_LOCK_ROOT%/locks}" "${OUTSIDE:?}"' EXIT
MAP_FILE="$OUTSIDE/shared.map"

# In both forms -map or -Map is the value of the option before it, so the file is read.
case "$(uname -s)" in
    Darwin)
        MAP=-map
        embed() { echo "-Wl,-sectcreate,__TEXT,-map,$1"; } ;;
    *)
        MAP=-Map
        embed() { echo "-Wl,-b,binary,-rpath,-Map,$1,-b,default"; } ;;
esac

# writer writes the map. early is linked before it, after and behind are linked later, and
# all three embed it.
rm -r "$BUILD"
echo 'int main(void) { return 0; }' > "$SOURCE/main.c"
echo 'int first_marker(void) { return 1; } int main(void) { return first_marker() - 1; }' \
    > "$SOURCE/writer.c"
cat > "$SOURCE/CMakeLists.txt" <<CMAKE_EOF
add_executable(early main.c)
target_link_options(early PRIVATE "$(embed "$MAP_FILE")")
add_executable(writer writer.c)
target_link_options(writer PRIVATE "-Wl,$MAP,$MAP_FILE")
add_dependencies(writer early)
add_executable(after main.c)
target_link_options(after PRIVATE "$(embed "$MAP_FILE")")
add_dependencies(after writer)
add_executable(behind main.c)
target_link_options(behind PRIVATE "$(embed "$MAP_FILE")")
add_dependencies(behind after)
add_executable(equal main.c)
target_link_options(equal PRIVATE "-Wl,$MAP,$OUTSIDE/link=output.map")
add_executable(comma main.c)
target_link_options(comma PRIVATE "SHELL:-Xlinker $MAP -Xlinker '$OUTSIDE/a,b (c).map'")
add_executable(joined main.c)
target_link_options(joined PRIVATE "-Wl,$MAP,$OUTSIDE/joined[1].map")
add_executable(beside main.c)
target_link_options(beside PRIVATE "$(embed "$OUTSIDE/apart.map")")
CMAKE_EOF
# A program of another creation, linked behind beside. Its file of options is one that not
# every reader takes for the name of a map: a quote is open where a comment seems to start.
APART="$FIXTURE/creations/apart"
mkdir "$APART"
cp "$SOURCE/writer.c" "$APART/writer.c"
printf '"-Wl,-rpath,/one\n# two" "-Wl,%s,%s"\n' "$MAP" "$OUTSIDE/apart.map" > "$APART/apart.options"
cat > "$APART/CMakeLists.txt" <<'CMAKE_EOF'
set(at "@")
add_executable(apart writer.c)
target_link_options(apart PRIVATE "${at}${CMAKE_CURRENT_SOURCE_DIR}/apart.options")
add_dependencies(apart beside)
CMAKE_EOF
echo 'add_subdirectory(creations/apart)' >> "$FIXTURE/CMakeLists.txt"
echo "zeroth_marker" | tee "$MAP_FILE" > "$OUTSIDE/apart.map"
cmake -S "$FIXTURE" -B "$BUILD" -G "$GENERATOR" >"$FIXTURE/configure.log" 2>&1 ||
    { cat "$FIXTURE/configure.log"; exit 1; }

program() { [[ -f "$BINARY/$1" ]] && echo "$BINARY/$1" || echo "$BINARY/$1.exe"; }
marker_in() { grep -aoE '(zeroth|first|second|third)_marker' "$1" | sort -u | tr '\n' ' '; }
check() {
    local out
    if out="$(python3 "$IR_BUILD_RECORD" check --build-dir "$BUILD" "$1" 2>&1 | tr -d '\r')"; then
        echo "current"
    else
        echo "$out"
    fi
}
# holds_or_refused <label> <target> [map]: a target that is taken for current has the map's text.
holds_or_refused() {
    [[ "$(check "$2")" == current ]] || { ok "$1: $2 is refused"; return; }
    assert_eq "$(marker_in "$(program "$2")")" "$(marker_in "${3:-$MAP_FILE}")" \
        "$1: $2 is current and has the map as it is"
}

for name in equal comma joined; do
    build zero "$name: first build" --target "$name"
    assert_eq "$(check "$name")" "current" "$name: the map it wrote is no input"
    before="$(mtime "$(program "$name")")"
    build zero "$name: second build" --target "$name"
    assert_eq "$(mtime "$(program "$name")")" "$before" "$name: and nothing is linked again"
    assert_eq "$(check "$name")" "current" "$name: and it stays current"
done
[[ -f "$OUTSIDE/link=output.map" ]] && ok "the link wrote the whole name" ||
    bad "the link wrote the whole name"

build zero "a map of another creation" --target beside apart
assert_eq "$(marker_in "$OUTSIDE/apart.map")" "first_marker " "a map of another creation: is new"
holds_or_refused "a map of another creation" beside "$OUTSIDE/apart.map"

# settle <label>: builds all four until nothing is left to bring in.
settle() {
    local round target
    for round in 1 2 3; do
        build zero "$1, build $round" --target behind after early writer
        for target in early after behind; do holds_or_refused "$1, build $round" "$target"; done
    done
    for target in early writer after behind; do
        assert_eq "$(check "$target")" "current" "$1: $target ends up current"
    done
}
settle "all in one build"
links() { for target in early writer after behind; do mtime "$(program "$target")"; done; }
before="$(links)"
build zero "nothing to do" --target behind after early writer
assert_eq "$(links)" "$before" "nothing is linked again"

sleep 1.1
sed -i.bak 's/first_marker/second_marker/g' "$SOURCE/writer.c"
build zero "only the program that writes the map" --target writer
assert_contains "$(marker_in "$MAP_FILE")" "second_marker" "the map is new"
for target in early after behind; do
    assert_eq "$(marker_in "$(program "$target")")" "first_marker " "$target: has the old map"
    assert_absent "$(check "$target")" "current" "$target: is refused"
done
build zero "a program that has the map" --target early
assert_eq "$(marker_in "$(program early)")" "second_marker " "early: is linked with the new map"
assert_eq "$(check early)" "current" "early: is current"

sleep 1.1
sed -i.bak 's/second_marker/third_marker/g' "$SOURCE/writer.c"
echo 'int main(void) { return 0; } int more;' > "$SOURCE/main.c"
settle "every program changed"
for target in early after behind; do
    assert_eq "$(marker_in "$(program "$target")")" "third_marker " "$target: has the last map"
done

summarize "ir-build link output tests (real cmake)"
