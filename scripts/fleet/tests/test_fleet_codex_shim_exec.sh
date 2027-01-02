#!/usr/bin/env bash
# fleet-codex-shim-exec <tool> runs <tool> with the argument vector a
# PowerShell shim left in FLEET_SHIM_ARGV: base64 of NUL-terminated UTF-8
# arguments. The helper is plain Bash, so T1-T5 run on every host; T6 sends an
# argument table through a generated shim from Windows PowerShell and runs on
# native Windows alone.
#
# The stub tool records what it received with builtins alone, one NUL-terminated
# field per item (the count, then each argument), so a newline or an empty
# argument is as visible as any other.

set -uo pipefail

SCRIPT_DIR=$(cd "$(dirname "$0")/.." && pwd)
source "$(dirname "$0")/lib_preflight.sh"
source "$(dirname "$0")/lib_assert.sh"

HELPER="$SCRIPT_DIR/fleet-codex-shim-exec"
if [[ ! -f "$HELPER" ]]; then
    echo "SKIP: $HELPER missing" >&2
    exit 3
fi

TMPROOT=$(mktemp -d "${TMPDIR:-/tmp}/codex-shim-exec.XXXXXX")
trap 'rm -rf -- "$TMPROOT"' EXIT

TOOL="$TMPROOT/echo-tool"
export ECHO_LOG="$TMPROOT/received" ECHO_SEEN="$TMPROOT/variable"
cat > "$TOOL" <<'EOF'
#!/usr/bin/env bash
{ printf '%s\0' "$#" "$@"; } >> "$ECHO_LOG"
printf '%s' "${FLEET_SHIM_ARGV-unset}" > "$ECHO_SEEN"
echo "tool stdout"
echo "tool stderr" >&2
exit "${ECHO_EXIT:-0}"
EOF
chmod +x "$TOOL"

# A directory with names a stray glob would pick up.
CWD="$TMPROOT/cwd"
mkdir "$CWD"
: > "$CWD/one.hpp"
: > "$CWD/two.h"
cd "$CWD"

hex() { od -An -v -tx1 | tr -d ' \n'; }
encode() { base64 | tr -d '\r\n'; }

# run_helper <value|-> [<helper-arg>...] — sets RC, OUT and ERR. `-` leaves
# the variable unset; the helper's arguments default to the stub tool.
# HELPER_PATH, when set, is the PATH the helper alone runs with.
run_helper() {
    local value="$1"
    shift
    (( $# > 0 )) || set -- "$TOOL"
    rm -f "$ECHO_LOG" "$ECHO_SEEN"
    RC=0
    if [[ "$value" == "-" ]]; then
        OUT=$(unset FLEET_SHIM_ARGV; bash "$HELPER" "$@" 2> "$TMPROOT/stderr") || RC=$?
    else
        OUT=$(PATH="${HELPER_PATH:-$PATH}" FLEET_SHIM_ARGV="$value" \
            bash "$HELPER" "$@" 2> "$TMPROOT/stderr") || RC=$?
    fi
    ERR=$(cat "$TMPROOT/stderr")
}

# expect_arguments <label> <value|-> [<argument>...] — the tool must have
# received exactly the arguments listed.
expect_arguments() {
    local label="$1" value="$2" want got=""
    shift 2
    want=$(printf '%s\0' "$#" "$@" | hex)
    run_helper "$value"
    [[ ! -f "$ECHO_LOG" ]] || got=$(hex < "$ECHO_LOG")
    assert_eq "$got" "$want" "$label"
}

assert_not_started() {
    if [[ -e "$ECHO_LOG" ]]; then bad "$1"; else ok "$1"; fi
}

echo "T1: no vector means no arguments"
expect_arguments "an unset variable starts the tool with no arguments" -
assert_eq "$RC" 0 "  and the tool's exit status is returned"
expect_arguments "an empty variable starts the tool with no arguments" ""

echo "T2: each NUL-terminated item is one argument"
expect_arguments "two arguments, one with a space" \
    "$(printf 'a\0b c\0' | encode)" a "b c"
assert_eq "$OUT" "tool stdout" "the tool's stdout is the helper's"
assert_eq "$ERR" "tool stderr" "the tool's stderr is the helper's"
assert_eq "$(cat "$ECHO_SEEN")" "unset" "the tool does not inherit the variable"

awkward=(
    ""
    "two words here"
    $'line one\nline two'
    $'trailing newline\n'
    $'caf\xc3\xa9 \xe2\x80\x94 ok'
    '*'
    '*.{hpp,h}'
    '?ne.hpp'
    '-n'
    '--'
    '--repo=game'
    '$HOME'
    '$(id)'
    '`id`'
    '@me'
    "it's"
    'say "hi"'
    'C:\Users\x y\f.txt'
    'trail\'
    '100% %PATH% a^b x!y'
    'repos/x/y?a=1&b=2'
    'state,labels'
)
expect_arguments "empty, spaced, multi-line, non-ASCII, glob and shell-syntax arguments arrive as written" \
    "$(printf '%s\0' "${awkward[@]}" | encode)" "${awkward[@]}"

assert_eq "$ERR" "tool stderr" "  and the helper adds nothing to stderr"

# Text that a second round of unescaping, word splitting or option parsing
# would change on the way from the vector to the tool.
literal=(
    '\x41'
    '\n'
    '\'
    '\\'
    '%s %d %%'
    '%'
    $'tab\there'
    $'\t'
    $'\n'
    $'\n\n'
    $'cr\rhere'
    ' '
    '  padded  '
    '-e'
    '-E'
    '-v'
    '-'
    '*'
    '#not a comment'
    '~'
)
expect_arguments "escape-shaped, format-shaped, blank and option-shaped text arrives as written" \
    "$(printf '%s\0' "${literal[@]}" | encode)" "${literal[@]}"
assert_eq "$ERR" "tool stderr" "  and the helper adds nothing to stderr"
# Bytes 10 03 read as hex hold a `00` that is not a byte: the split is per byte.
expect_arguments "a zero digit pair across two bytes does not split an argument" \
    "$(printf 'p\x10\x03q\0' | encode)" $'p\x10\x03q'

echo "T2b: an empty argument is an argument wherever it stands"
expect_arguments "a lone empty argument is one argument" "$(printf '\0' | encode)" ""
expect_arguments "three empty arguments are three arguments" "$(printf '\0\0\0' | encode)" "" "" ""
expect_arguments "a leading empty argument is kept" "$(printf '\0a\0' | encode)" "" a
expect_arguments "an empty argument between two others is kept" \
    "$(printf 'a\0\0b\0' | encode)" a "" b
expect_arguments "a trailing empty argument is kept" "$(printf 'a\0\0' | encode)" a ""
expect_arguments "three trailing empty arguments are kept" \
    "$(printf 'a\0\0\0\0' | encode)" a "" "" ""
expect_arguments "empty arguments at both ends and in the middle are kept" \
    "$(printf '\0\0a\0\0b\0\0\0' | encode)" "" "" a "" b "" ""
expect_arguments "an empty argument after one that ends in a newline is kept" \
    "$(printf 'a\n\0\0' | encode)" $'a\n' ""

echo "T2c: the last item needs no terminator"
expect_arguments "an unterminated last item still arrives" "$(printf 'a\0b' | encode)" a b
expect_arguments "an unterminated only item still arrives" "$(printf 'solo' | encode)" solo

echo "T2d: a long item arrives whole"
# 20000 bytes whose content differs along their length, between two others.
long=$(seq 1 6000 | tr -d '\n' | head -c 20000)
assert_eq "${#long}" 20000 "the long item is 20000 bytes"
printf '%s\0' 3 before "$long" after > "$TMPROOT/want"
run_helper "$(printf '%s\0' before "$long" after | encode)"
assert_eq "$RC" 0 "the helper runs the tool for a 20000-byte item"
if [[ -f "$ECHO_LOG" ]] && cmp -s "$TMPROOT/want" "$ECHO_LOG"; then
    ok "a 20000-byte item and its neighbours arrive byte for byte"
else
    bad "a 20000-byte item and its neighbours arrive byte for byte"
fi

echo "T2e: an od that pads its last line with blanks adds nothing"
PADDED="$TMPROOT/padded"
mkdir "$PADDED"
REAL_OD=$(command -v od)
# Sixteen bytes to a line in wide columns, the last line filled out with
# blanks: the layout of a hexdump-based `od`, whatever this host's own prints.
cat > "$PADDED/od" <<EOF
#!/usr/bin/env bash
{ "$REAL_OD" "\$@" | tr -d ' \n'; echo; } | fold -w 32 \\
    | sed -e 's/../  &/g' -e 's/^/         /' -e '\$s/\$/                    /'
EOF
chmod +x "$PADDED/od"
assert_eq "$(printf 'ab' | "$PADDED/od" -An -v -tx1 | tr ' ' '_')" \
    "___________61__62____________________" "the stand-in pads as described"
assert_eq "$(seq 1 20 | "$PADDED/od" -An -v -tx1 | wc -l | tr -d ' ')" 4 \
    "  and breaks a longer dump into lines"
HELPER_PATH="$PADDED:$PATH" expect_arguments "a terminated vector gains no argument" \
    "$(printf 'a\0b c\0' | encode)" a "b c"
assert_eq "$ERR" "tool stderr" "  and the helper adds nothing to stderr"
HELPER_PATH="$PADDED:$PATH" expect_arguments "trailing empty arguments are still counted" \
    "$(printf 'a\0\0\0' | encode)" a "" ""
HELPER_PATH="$PADDED:$PATH" expect_arguments "an unterminated last item gains no text" \
    "$(printf 'a\0b' | encode)" a b

echo "T3: the tool's exit status is the helper's"
ECHO_EXIT=7 run_helper "$(printf 'a\0' | encode)"
assert_eq "$RC" 7 "a tool that exits 7 makes the helper exit 7"
run_helper - "$TMPROOT/no-such-tool"
assert_eq "$RC" 127 "a tool that is not there is exit 127"

echo "T4: a wrong argument count is a usage error"
run_helper "$(printf 'a\0' | encode)" "$TOOL" extra
assert_eq "$RC" 2 "two arguments exit 2"
assert_contains "$ERR" "usage: fleet-codex-shim-exec <tool>" "  with the usage line on stderr"
assert_eq "$OUT" "" "  and nothing on stdout"
assert_not_started "  and the tool is not started"
RC=0
ERR=$(bash "$HELPER" 2>&1 >/dev/null) || RC=$?
assert_eq "$RC" 2 "no argument exits 2"
assert_contains "$ERR" "usage: fleet-codex-shim-exec <tool>" "  with the usage line on stderr"

echo "T5: a value that is not base64 never starts the tool"
for value in '!!!not base64!!!' 'YQBi*AAA' 'YQ=a' 'YQB'; do
    run_helper "$value"
    assert_eq "$RC" 2 "'$value' exits 2"
    assert_contains "$ERR" "FLEET_SHIM_ARGV is not base64" "  '$value' is named as the cause"
    assert_not_started "  '$value' does not start the tool"
done

echo "T6: on native Windows the arguments cross a generated shim from PowerShell"
POWERSHELL=$(command -v powershell.exe 2>/dev/null || true)
case "$(uname -s)" in
    MINGW*|MSYS*|CYGWIN*) ;;
    *) POWERSHELL="" ;;
esac
if [[ -z "$POWERSHELL" ]]; then
    echo "  (no Windows PowerShell on this host: the shim half runs on native Windows)"
else
    SHIM_ROOT="$TMPROOT/root"
    mkdir -p "$SHIM_ROOT/scripts/fleet" "$SHIM_ROOT/engine/tools/bin"
    cp "$HELPER" "$SHIM_ROOT/scripts/fleet/fleet-codex-shim-exec"
    cp "$TOOL" "$SHIM_ROOT/scripts/fleet/fleet-echo-tool"
    python3 -c 'import sys
sys.path.insert(0, sys.argv[1])
import fleet_codex_host as host
host.write_shims(sys.argv[2], host.resolve_bash(), sys.argv[3])' \
        "$SCRIPT_DIR" "$TMPROOT/shims" "$SHIM_ROOT"

    # One `powershell.exe -Command <text>` per call, as Codex issues a command.
    # The text reaches PowerShell as typed: no path rewriting on the way.
    from_powershell() {
        RC=0
        rm -f "$ECHO_LOG"
        OUT=$(PATH="$TMPROOT/shims:$PATH" MSYS2_ARG_CONV_EXCL='*' MSYS_NO_PATHCONV=1 \
            PSExecutionPolicyPreference=Bypass \
            "$POWERSHELL" -NoProfile -Command "$1" 2> "$TMPROOT/stderr" < /dev/null) || RC=$?
        OUT=${OUT//$'\r'/}
        ERR=$(tr -d '\r' < "$TMPROOT/stderr")
    }

    # Each row: the PowerShell command line, then the arguments Bash must get.
    want=""
    script=""
    row() {
        script+="$1"$'\n'
        shift
        want+=$(printf '%s\0' "$#" "$@" | hex)
    }
    row "fleet-echo-tool claim 7133 pool-3" claim 7133 pool-3
    row "fleet-echo-tool"
    row "fleet-echo-tool --title 'two words here' '' after" --title "two words here" "" after
    row "fleet-echo-tool --json state,labels" --json state,labels
    row "fleet-echo-tool start build -- --target IRShapeDebug" start build -- --target IRShapeDebug
    row "fleet-echo-tool '*.{hpp,h}' '*' '\$HOME' '@me' 'it''s'" '*.{hpp,h}' '*' '$HOME' '@me' "it's"
    row "fleet-echo-tool 'C:\\Users\\x y\\f.txt' 'a&b' '100%'" 'C:\Users\x y\f.txt' 'a&b' '100%'
    row "fleet-echo-tool 007 1.10 1234e56" 007 1.10 1234e56
    row "fleet-echo-tool ''" ""
    row "fleet-echo-tool '' '' ''" "" "" ""
    row "fleet-echo-tool '' a" "" a
    row "fleet-echo-tool a '' b" a "" b
    row "fleet-echo-tool a ''" a ""
    row "fleet-echo-tool a '' '' ''" a "" "" ""
    row "fleet-echo-tool '' -- ''" "" -- ""
    from_powershell "$script"
    assert_eq "$RC" 0 "the argument table runs to the end"
    got=""
    [[ ! -f "$ECHO_LOG" ]] || got=$(hex < "$ECHO_LOG")
    assert_eq "$got" "$want" "every PowerShell command line reaches Bash with its arguments as typed"
    assert_absent "$ERR" "exit status" "  and no status line is printed for a tool that exits 0"

    ECHO_EXIT=7 from_powershell 'fleet-echo-tool a; exit $LASTEXITCODE'
    assert_eq "$RC" 7 "the tool's exit status is the shim's"
    assert_contains "$ERR" "[exit status 7]" "  and a status above 1 is printed for a caller that cannot read it"
    assert_contains "$OUT" "tool stdout" "  and the tool's stdout is the shim's"
fi

summarize "fleet-codex-shim-exec tests"
