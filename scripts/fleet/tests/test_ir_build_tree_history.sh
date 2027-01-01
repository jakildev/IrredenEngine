#!/usr/bin/env bash
# An edit hidden from make reaches the executable whatever happened to the tree
# since, and in a tree whose earlier builds are unknown
# (engine/tools/py/ir_build_record.py, begin). Runs real cmake, make and a C
# compiler, and compares what the built program prints with the sources.

set -euo pipefail

SCRIPT_DIR=$(cd "$(dirname "$0")/../../.." && pwd)
# shellcheck source=lib_preflight.sh
source "$(dirname "$0")/lib_preflight.sh"
IR_BUILD="$SCRIPT_DIR/engine/tools/bin/ir-build"
IR_BUILD_RECORD="$SCRIPT_DIR/engine/tools/py/ir_build_record.py"

# shellcheck source=lib_hidden_edit_fixture.sh
source "$(dirname "$0")/lib_hidden_edit_fixture.sh"

round=0
# after <what> <command...>: an edit is hidden, something else happens to the
# tree, and the next build still brings the edit in.
after() {
    local label="a hidden edit, then $1"
    shift
    round=$(( round + 1 ))
    hide_edit "with space/plain header.h" "round$round-first" "$OBJECT" during
    "$@"
    expect_held "$label" "round$round-first"
}
fail_build() {
    build nonzero "broken" --target broken
}
build_other() { build zero "other" --target other; }
STUBS="$FIXTURE/stubs"
mkdir -p "$STUBS"
export REAL_PYTHON="$(command -v python3)"
cat > "$STUBS/python3" <<'PYTHON_EOF'
#!/usr/bin/env bash
[[ "$1" != */ir_build_record.py ]] || exit 1
exec "$REAL_PYTHON" "$@"
PYTHON_EOF
chmod +x "$STUBS/python3"
build_without_record() { PATH="$STUBS:$PATH" build zero "no record" --target other; }
interrupt_begin() {
    python3 - "$(dirname "$IR_BUILD_RECORD")" "$BUILD" <<'PY_EOF' || bad "nothing was interrupted"
import sys
from pathlib import Path

sys.path.insert(0, sys.argv[1])
import ir_build_record as record


def stop(_, outputs, __):
    if list(outputs):
        raise KeyboardInterrupt


record._make_old = stop
try:
    record.begin(Path(sys.argv[2]).resolve())
except KeyboardInterrupt:
    sys.exit(0)
sys.exit(1)
PY_EOF
}
drop_depfile() { rm "$BINARY/$OBJECT.d"; }
after "a failed build" fail_build
after "a build of another target" build_other
after "a build that could not start a record" build_without_record
after "a start that was interrupted" interrupt_begin
after "the list of its headers is lost" drop_depfile

# An edit during a build ir-build did not start.
round=$(( round + 1 ))
echo "// touched" >> "$SOURCE/main.c"
cmake --build "$BUILD" --target late >"$BUILD_LOG" 2>&1 || bad "the raw build failed"
move_edit main.c "round$round-first" "$OBJECT" second
expect_held "an edit during a raw build" "round$round-first"

# An output dated in the future would hide every edit until then.
round=$(( round + 1 ))
sed "s/round[0-9]*-first/round$round-first/" "$SOURCE/main.c" > "$SOURCE/main.new"
cat "$SOURCE/main.new" > "$SOURCE/main.c"
python3 -c 'import os, sys, time; os.utime(sys.argv[1], (time.time() + 9000,) * 2)' \
    "$BINARY/$OBJECT"
expect_held "an object dated in the future" "round$round-first"

# Otherwise an object remade in the second of the last link would not relink.
assert_eq "$(python3 - "$(dirname "$IR_BUILD_RECORD")" "$BUILD" "$EXE" <<'PY_EOF' | tr -d '\r'
import os
import sys
from pathlib import Path

sys.path.insert(0, sys.argv[1])
import ir_build_record as record

os.utime(sys.argv[3])
linked = os.stat(sys.argv[3]).st_mtime_ns
print(record.begin(Path(sys.argv[2]).resolve()) // 10**9 > linked // 10**9)
PY_EOF
)" "True" "a build starts in a later second than the last link"
build zero "after it" --target late

if [[ -L "$SOURCE/file_link.h" ]]; then
    ln -sfn "$SOURCE/link_two.h" "$SOURCE/file_link.h"
    assert_contains "$(verdict)" "file_link.h" "a link moved to an older file: refused by name"
    expect_held "a link moved to an older file" "second-link"

    # As a switch to a branch without the target and back.
    cp "$FIXTURE/CMakeLists.txt" "$FIXTURE/CMakeLists.saved"
    grep -v late "$FIXTURE/CMakeLists.saved" > "$FIXTURE/CMakeLists.txt"
    build zero "the target is gone" --target other
    rm "$SOURCE/headers/value.h"
    rmdir "$SOURCE/headers"
    ln -s "$SOURCE/old" "$SOURCE/headers"
    build zero "the target is still gone" --target other
    cp "$FIXTURE/CMakeLists.saved" "$FIXTURE/CMakeLists.txt"
    expect_held "a directory replaced by a link while the target is gone" "second-value"
fi

# A tree with no usable `settled` was built by something that kept none, so
# nothing says which of its outputs hold their inputs.
forget_state() { rm -rf "$BUILD/.ir-build"; }
damage_settled() { : > "$BUILD/.ir-build/settled"; }
while read -r state when; do
    round=$(( round + 1 ))
    label="$state, edits $when"
    for file in "with space/plain header.h" lib.c note.text beside.txt main.c; do
        touch "$SOURCE/$file"
    done
    build zero "$label: everything written again" --target late
    move_edit "with space/plain header.h" "round$round-first" "$OBJECT" "$when"
    move_edit main.c "round$round-first" "$OBJECT" "$when"
    move_edit lib.c "round$round-first" "$LIB_OBJECT" "$when"
    move_edit note.text "round$round-first" note.c "$when"
    move_edit beside.txt "round$round-first" "$(basename "$EXE")" "$when"
    "$state"
    expect_held "$label" "round$round-first-source"
    for text in plain lib note beside; do
        assert_contains "$(late_holds)" "round$round-first-$text" "$label: $text"
    done
done <<'ROWS_EOF'
forget_state during
damage_settled second
ROWS_EOF
round=$(( round + 1 ))
hide_edit CMakeLists.txt "round$round-first" "../../CMakeFiles/cmake.check_cache" second
forget_state
expect_held "forget_state, CMakeLists.txt" "round$round-first"
if [[ -L "$SOURCE/file_link.h" ]]; then
    touch -t 200101010000 "$SOURCE/link_one.h"
    rm "$SOURCE/file_link.h"
    ln -s "$SOURCE/link_one.h" "$SOURCE/file_link.h"
    forget_state
    expect_held "forget_state, a link moved to an older file" "first-link"
fi

summarize "ir-build tree history tests (real cmake)"
