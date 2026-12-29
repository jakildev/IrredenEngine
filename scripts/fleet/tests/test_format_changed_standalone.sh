#!/usr/bin/env bash
# Positive control for cmake/run_clang_format_changed_standalone.cmake.
#
# The shim is what gives the changed-lines formatter a CI path: the executor it
# wraps hard-requires QUALITY_FILE_LIST, a configure-time artifact, and the
# shim is what supplies it without a configure.
# .github/workflows/format-check.yml is its only caller.
#
# A green format gate looks identical whether it scanned the PR's diff, the
# wrong diff, or nothing at all, so each of those failure modes — invisible in
# a passing run — gets an arm:
#
#   - the shim runs with no configure at all and collects a non-empty list
#   - it collects the NARROW list (no INCLUDE_RENDER_BACKENDS), so the gate
#     never rewrites the generated GL wrapper or the Metal backend, which are
#     excluded from formatting on purpose (.claude/rules/cpp-globals.md
#     §Detection/Scope lists this call among the legitimate bare ones)
#   - FORMAT_DIFF_BASE wins over the @{upstream} probe rather than losing to
#     it, and moves BOTH the file set and the line ranges — parameterizing
#     only the three-dot file-list range yields a gate that picks the right
#     files and the wrong lines
#   - an unresolvable FORMAT_DIFF_BASE is fatal, not a silent "nothing to
#     format" pass, which would be a gate that goes green by looking at
#     nothing
#   - a clang-format whose version differs from requirements-dev.txt is
#     refused before anything is formatted or written, even when nothing
#     changed. The CLANG_FORMAT_BIN environment override, then the developer
#     virtual environment under $HOME, outrank the -D path in both directions;
#     a formatter other than CI's disagrees with the gate while looking green
#
#   - the developer virtual environment's formatter is found under each of
#     its three layouts on a Windows host, and only under bin/clang-format on
#     any other; and the remedy a host prints is one it can run: a Windows
#     environment holds clang-format.exe, under Scripts/ when the python.org
#     interpreter made it
#
# The version arms drive stub binaries against a fixture-local pin, so they
# need only CMake and Git. CMake cannot launch a bash stub on native Windows,
# where the remedy arm and a copy of the real formatter stand in. The arms
# that check real formatting skip, named, unless the selected clang-format
# matches the pin.
#
# Fixture-based like test_header_checks_standalone.sh, so the suite stays
# hermetic and never formats anything in engine/.
# Line scoping itself is the sibling suite's subject
# (test_format_changed_line_scoping.sh); this one is about the entry point.

set -uo pipefail

SCRIPT_DIR=$(cd "$(dirname "$0")/../../.." && pwd)
SHIM="$SCRIPT_DIR/cmake/run_clang_format_changed_standalone.cmake"
STYLE_FILE="$SCRIPT_DIR/.clang-format"

# shellcheck source=lib_assert.sh
source "$(dirname "$0")/lib_assert.sh"

if [[ ! -f "$SHIM" ]]; then
    echo "SKIP: shim under test not found at $SHIM" >&2
    exit 3  # skip status — run_all.sh must not count this as a pass
fi
for tool in cmake git; do
    if ! command -v "$tool" >/dev/null 2>&1; then
        echo "SKIP: $tool not available" >&2
        exit 0
    fi
done

# shellcheck source=lib_clang_format_pin.sh
source "$(dirname "$0")/lib_clang_format_pin.sh"

TMPROOT=$(mktemp -d)
trap 'rm -rf "$TMPROOT"' EXIT

# The checker looks for a virtual environment under $HOME, so every arm runs
# with a home that has none unless the arm installs a stub there. Only the
# search for a real formatter uses the caller's.
REAL_HOME="${HOME:-}"
export HOME="$TMPROOT/home"
mkdir -p "$HOME"
unset FORMAT_DIFF_BASE

# A misformatted line, distinctive enough to grep for before and after.
BAD_B='int  b( int x ){return x   +2;}'
BAD_C='int  c( int x ){return x   +3;}'

# The shim identifies a tree as the repo root by cmake/ir_quality_tools.cmake,
# then globs the same four search roots the real collector does. All of cmake/
# is copied so the fixture carries whatever the shim includes.
#
# make_fixture <root> [<pin line>] — the pin defaults to the real
# requirements-dev.txt; the version arms pass a fixture-local one.
make_fixture() {
    local root="$1" pin="${2:-}"
    mkdir -p "$root/cmake" "$root/engine/include/irreden" \
             "$root/engine/render/include/irreden/render/gl_wrap"
    cp "$SCRIPT_DIR"/cmake/*.cmake "$root/cmake/"
    cp "$STYLE_FILE" "$root/.clang-format"
    if [[ -n "$pin" ]]; then
        printf '%s\n' "$pin" > "$root/requirements-dev.txt"
    elif [[ -f "$SCRIPT_DIR/requirements-dev.txt" ]]; then
        cp "$SCRIPT_DIR/requirements-dev.txt" "$root/requirements-dev.txt"
    fi
    printf '#pragma once\nint a(int x) { return x + 1; }\n// MARKER\n' \
        > "$root/engine/include/irreden/plain.hpp"
    printf '#pragma once\nint a(int x) { return x + 1; }\n// MARKER\n' \
        > "$root/engine/render/include/irreden/render/gl_wrap/wrapped.hpp"
    git -C "$root" init -q .
    git -C "$root" config user.email t@example.com
    git -C "$root" config user.name test
    git -C "$root" add -A
    git -C "$root" commit -qm init
    git -C "$root" update-ref refs/remotes/origin/master HEAD
}

# A clang-format stand-in: answers --version with <version> and logs any
# other invocation to <log>, so "nothing was formatted" is an empty log.
make_stub() {
    local path="$1" version="$2" log="$3"
    {
        echo '#!/usr/bin/env bash'
        echo 'if [[ "$1" == --version ]]; then'
        echo "    echo 'Fixture clang-format version $version (stub)'"
        echo '    exit 0'
        echo 'fi'
        echo "printf '%s\\n' \"\$*\" >> '$log'"
    } > "$path"
    chmod +x "$path"
}

# run_stub_shim <root> <env CLANG_FORMAT_BIN> <-DCLANG_FORMAT_BIN> [-D args...].
# An empty environment value is no override as far as the checker is concerned.
run_stub_shim() {
    local root="$1" env_bin="$2" d_bin="$3"; shift 3
    CLANG_FORMAT_BIN="$env_bin" cmake -DPROJECT_ROOT="$root" \
          -DCLANG_FORMAT_BIN="$d_bin" "$@" \
          -P "$root/cmake/run_clang_format_changed_standalone.cmake" 2>&1
}

# assert_never_ran <log> <msg>
assert_never_ran() {
    if [[ ! -s "$1" ]]; then
        ok "$2"
    else
        bad "$2 (it ran: $(tr '\n' ' ' < "$1"))"
    fi
}

# assert_failed <rc> <msg>
assert_failed() {
    if [[ "$1" -ne 0 ]]; then
        ok "$2"
    else
        bad "$2 (exited 0)"
    fi
}

edit_plain() {
    printf '#pragma once\nint a(int x) { return x + 1; }\n%s\n' "$BAD_B" \
        > "$1/engine/include/irreden/plain.hpp"
}

FIXTURE_PIN_VERSION=99.0.0
WRONG_VERSION=98.7.6

echo "T0: a clang-format that does not match requirements-dev.txt is refused"
case "$(uname -s)" in
    MINGW*|MSYS*|CYGWIN*)
        # CMake launches the formatter through CreateProcess, which cannot run
        # an extensionless bash stub.
        echo "SKIP: T0 version arms — CMake cannot launch a bash stub on native Windows" >&2

        echo " T0w: no formatter anywhere names the install a Windows host can run"
        REPO="$TMPROOT/t0w"; mkdir -p "$REPO"
        make_fixture "$REPO" "clang-format==$FIXTURE_PIN_VERSION"
        edit_plain "$REPO"
        OUT=$(run_stub_shim "$REPO" "" "clang-format-NOTFOUND")
        assert_failed "$?" "exits non-zero"
        assert_contains "$OUT" "clang-format not found" "says what is missing"
        INSTALL=$(printf '%s\n' "$OUT" | grep -F -- '-m venv')
        assert_contains "$INSTALL" \
            'py -3 -m venv --clear "$HOME/.venvs/irreden-dev" && "$HOME/.venvs/irreden-dev/Scripts/python.exe" -m pip install -r "' \
            "one line rebuilds the environment with the python.org interpreter and installs into it"
        assert_contains "$INSTALL" 'requirements-dev.txt"' "from the pin file"
        assert_absent "$OUT" "python3 -m venv" "the MSYS2 interpreter is not offered"
        assert_contains "$(printf '%s' "$OUT" | tr -s ' \n' ' ')" \
            "without it, install Python from python.org first" \
            "a host with no launcher is told what to install"
        assert_eq "$(git -C "$REPO" status --porcelain)" \
            " M engine/include/irreden/plain.hpp" "the tree is left as it was"
        ;;
    *)
        STUBS="$TMPROOT/stubs"; mkdir -p "$STUBS"
        RIGHT="$STUBS/clang-format-right"; RIGHT_LOG="$STUBS/right.log"
        WRONG="$STUBS/clang-format-wrong"; WRONG_LOG="$STUBS/wrong.log"
        make_stub "$RIGHT" "$FIXTURE_PIN_VERSION" "$RIGHT_LOG"
        make_stub "$WRONG" "$WRONG_VERSION" "$WRONG_LOG"
        PIN="clang-format==$FIXTURE_PIN_VERSION"

        echo " T0a: wrong version, with a changed line to format"
        REPO="$TMPROOT/t0a"; mkdir -p "$REPO"; make_fixture "$REPO" "$PIN"
        edit_plain "$REPO"
        rm -f "$RIGHT_LOG" "$WRONG_LOG"
        OUT=$(run_stub_shim "$REPO" "" "$WRONG")
        assert_failed "$?" "exits non-zero on a formatter the pin does not name"
        assert_contains "$OUT" "pins $FIXTURE_PIN_VERSION" "names the pinned version"
        assert_contains "$OUT" "reports $WRONG_VERSION" "names the reported version"
        assert_contains "$OUT" "$WRONG" "names the selected executable"
        assert_never_ran "$WRONG_LOG" "the refused formatter is never asked to format"
        assert_eq "$(git -C "$REPO" status --porcelain)" \
            " M engine/include/irreden/plain.hpp" \
            "the tree is left as it was (no file list written into it)"

        echo " T0b: wrong version with nothing changed — the no-op exit is not a pass"
        REPO="$TMPROOT/t0b"; mkdir -p "$REPO"; make_fixture "$REPO" "$PIN"
        OUT=$(run_stub_shim "$REPO" "" "$WRONG")
        assert_failed "$?" "an empty diff still fails on the wrong formatter"
        assert_contains "$OUT" "reports $WRONG_VERSION" "and names the version it refused"

        echo " T0c: the environment override outranks a wrong -D path"
        REPO="$TMPROOT/t0c"; mkdir -p "$REPO"; make_fixture "$REPO" "$PIN"
        edit_plain "$REPO"
        rm -f "$RIGHT_LOG" "$WRONG_LOG"
        OUT=$(run_stub_shim "$REPO" "$RIGHT" "$WRONG")
        assert_eq "$?" "0" "a matching CLANG_FORMAT_BIN passes over a mismatching -D path"
        assert_contains "$(cat "$RIGHT_LOG" 2>/dev/null)" "plain.hpp" \
            "the environment's formatter is the one that formats"
        assert_never_ran "$WRONG_LOG" "the -D formatter is not used"

        echo " T0d: a wrong environment override fails rather than falling back"
        REPO="$TMPROOT/t0d"; mkdir -p "$REPO"; make_fixture "$REPO" "$PIN"
        edit_plain "$REPO"
        rm -f "$RIGHT_LOG" "$WRONG_LOG"
        OUT=$(run_stub_shim "$REPO" "$WRONG" "$RIGHT")
        assert_failed "$?" "a mismatching CLANG_FORMAT_BIN fails over a matching -D path"
        assert_contains "$OUT" "CLANG_FORMAT_BIN environment variable" \
            "the diagnostic names the override as the source"
        assert_never_ran "$RIGHT_LOG" "the -D formatter is not a fallback"
        assert_never_ran "$WRONG_LOG" "the refused override never formats"

        VENV_LOG="$STUBS/venv.log"
        # install_venv_stub <home> <version> [<layout>]
        install_venv_stub() {
            local stub="$1/.venvs/irreden-dev/${3:-bin/clang-format}"
            mkdir -p "$(dirname "$stub")"
            make_stub "$stub" "$2" "$VENV_LOG"
        }
        GOOD_HOME="$TMPROOT/home good"
        install_venv_stub "$GOOD_HOME" "$FIXTURE_PIN_VERSION"
        STALE_HOME="$TMPROOT/home stale"
        install_venv_stub "$STALE_HOME" "$WRONG_VERSION"

        echo " T0e: the virtual environment's formatter outranks a wrong -D path"
        REPO="$TMPROOT/t0e"; mkdir -p "$REPO"; make_fixture "$REPO" "$PIN"
        edit_plain "$REPO"
        rm -f "$RIGHT_LOG" "$WRONG_LOG" "$VENV_LOG"
        OUT=$(HOME="$GOOD_HOME" run_stub_shim "$REPO" "" "$WRONG")
        assert_eq "$?" "0" "passes with no override and a mismatching -D path"
        assert_contains "$OUT" "$GOOD_HOME/.venvs/irreden-dev/bin/clang-format" \
            "names the virtual environment's formatter"
        assert_contains "$(cat "$VENV_LOG" 2>/dev/null)" "plain.hpp" \
            "the virtual environment's formatter is the one that formats"
        assert_never_ran "$WRONG_LOG" "the -D formatter is not used"

        echo " T0f: a stale virtual environment fails rather than falling back"
        REPO="$TMPROOT/t0f"; mkdir -p "$REPO"; make_fixture "$REPO" "$PIN"
        edit_plain "$REPO"
        rm -f "$RIGHT_LOG" "$WRONG_LOG" "$VENV_LOG"
        OUT=$(HOME="$STALE_HOME" run_stub_shim "$REPO" "" "$RIGHT")
        assert_failed "$?" "a mismatching virtual environment fails over a matching -D path"
        assert_contains "$(printf '%s' "$OUT" | tr -s ' \n' ' ')" \
            "(developer virtual environment)" \
            "the diagnostic names the virtual environment as the source"
        assert_never_ran "$RIGHT_LOG" "the -D formatter is not a fallback"
        assert_never_ran "$VENV_LOG" "the refused formatter never formats"

        echo " T0g: the environment override outranks the virtual environment"
        REPO="$TMPROOT/t0g"; mkdir -p "$REPO"; make_fixture "$REPO" "$PIN"
        edit_plain "$REPO"
        rm -f "$RIGHT_LOG" "$WRONG_LOG" "$VENV_LOG"
        OUT=$(HOME="$STALE_HOME" run_stub_shim "$REPO" "$RIGHT" "$WRONG")
        assert_eq "$?" "0" "a matching override passes over a stale virtual environment"
        assert_contains "$(cat "$RIGHT_LOG" 2>/dev/null)" "plain.hpp" \
            "the override's formatter is the one that formats"
        OUT=$(HOME="$GOOD_HOME" run_stub_shim "$REPO" "$WRONG" "$RIGHT")
        assert_failed "$?" "a wrong override is not masked by a matching virtual environment"
        assert_contains "$(printf '%s' "$OUT" | tr -s ' \n' ' ')" \
            "CLANG_FORMAT_BIN is set and outranks that install; unset it." \
            "the remedy says the override has to go"
        assert_never_ran "$VENV_LOG" "the virtual environment's formatter never formats"

        # CMake defines this variable on a Windows host and leaves it unset
        # elsewhere, so passing it runs the Windows arm against the stubs.
        AS_WINDOWS=-DCMAKE_HOST_WIN32=1

        echo " T0j: a Windows host finds the virtual environment's formatter under each layout"
        for layout in bin/clang-format bin/clang-format.exe Scripts/clang-format.exe; do
            LAYOUT_HOME="$TMPROOT/home ${layout//\//-}"
            install_venv_stub "$LAYOUT_HOME" "$FIXTURE_PIN_VERSION" "$layout"
            REPO="$TMPROOT/t0j-${layout//\//-}"; mkdir -p "$REPO"; make_fixture "$REPO" "$PIN"
            edit_plain "$REPO"
            rm -f "$WRONG_LOG" "$VENV_LOG"
            OUT=$(HOME="$LAYOUT_HOME" run_stub_shim "$REPO" "" "$WRONG" "$AS_WINDOWS")
            assert_eq "$?" "0" "$layout: passes with no override and a mismatching -D path"
            assert_contains "$OUT" \
                "$LAYOUT_HOME/.venvs/irreden-dev/$layout (developer virtual environment)" \
                "$layout: named as the virtual environment's formatter"
            assert_contains "$(cat "$VENV_LOG" 2>/dev/null)" "plain.hpp" \
                "$layout: it is the one that formats"
            assert_never_ran "$WRONG_LOG" "$layout: the -D formatter is not used"
        done

        echo " T0k: the first layout present is the only one considered"
        BOTH_HOME="$TMPROOT/home both"
        install_venv_stub "$BOTH_HOME" "$WRONG_VERSION" bin/clang-format
        install_venv_stub "$BOTH_HOME" "$FIXTURE_PIN_VERSION" Scripts/clang-format.exe
        REPO="$TMPROOT/t0k"; mkdir -p "$REPO"; make_fixture "$REPO" "$PIN"
        edit_plain "$REPO"
        rm -f "$VENV_LOG"
        OUT=$(HOME="$BOTH_HOME" run_stub_shim "$REPO" "" "$RIGHT" "$AS_WINDOWS")
        assert_failed "$?" "a stale bin/clang-format fails over a matching Scripts/clang-format.exe"
        assert_contains "$(printf '%s' "$OUT" | tr -s ' \n' ' ')" \
            "$BOTH_HOME/.venvs/irreden-dev/bin/clang-format (developer virtual environment)" \
            "the diagnostic names the first layout"
        assert_never_ran "$VENV_LOG" "neither environment formatter formats"

        echo " T0l: a home path that contains a colon is one path, not a list"
        COLON_HOME="$TMPROOT/home:colon"
        install_venv_stub "$COLON_HOME" "$FIXTURE_PIN_VERSION"
        REPO="$TMPROOT/t0l"; mkdir -p "$REPO"; make_fixture "$REPO" "$PIN"
        edit_plain "$REPO"
        rm -f "$WRONG_LOG" "$VENV_LOG"
        OUT=$(HOME="$COLON_HOME" run_stub_shim "$REPO" "" "$WRONG")
        assert_eq "$?" "0" "passes with no override and a mismatching -D path"
        assert_contains "$(cat "$VENV_LOG" 2>/dev/null)" "plain.hpp" \
            "the virtual environment's formatter is the one that formats"
        assert_never_ran "$WRONG_LOG" "the -D formatter is not used"

        echo " T0m: any other host passes over the Windows layouts"
        SHARED_HOME="$TMPROOT/home shared"
        install_venv_stub "$SHARED_HOME" "$WRONG_VERSION" bin/clang-format.exe
        install_venv_stub "$SHARED_HOME" "$WRONG_VERSION" Scripts/clang-format.exe
        REPO="$TMPROOT/t0m"; mkdir -p "$REPO"; make_fixture "$REPO" "$PIN"
        edit_plain "$REPO"
        rm -f "$RIGHT_LOG" "$VENV_LOG"
        OUT=$(HOME="$SHARED_HOME" run_stub_shim "$REPO" "" "$RIGHT")
        assert_eq "$?" "0" "a matching -D path passes beside stale Windows launchers"
        assert_contains "$(cat "$RIGHT_LOG" 2>/dev/null)" "plain.hpp" \
            "the -D formatter is the one that formats"
        assert_never_ran "$VENV_LOG" "the Windows launchers are never asked to format"
        OUT=$(HOME="$SHARED_HOME" run_stub_shim "$REPO" "" "$RIGHT" "$AS_WINDOWS")
        assert_failed "$?" "control: a Windows host refuses the same home"
        ln -s "$RIGHT" "$STUBS/clang-format"
        OUT=$(HOME="$SHARED_HOME" CLANG_FORMAT_BIN="" PATH="$STUBS:$PATH"
            resolve_pinned_clang_format "$REPO"
            printf '%s\n' "${CF_BIN:-none}")
        assert_eq "$OUT" "$STUBS/clang-format" \
            "the suites' own resolver passes over them too, to the formatter on PATH"

        echo " T0h: with no virtual environment the -D path is used"
        REPO="$TMPROOT/t0h"; mkdir -p "$REPO"; make_fixture "$REPO" "$PIN"
        edit_plain "$REPO"
        rm -f "$RIGHT_LOG"
        OUT=$(run_stub_shim "$REPO" "" "$RIGHT")
        assert_eq "$?" "0" "a matching -D path passes"
        assert_contains "$(cat "$RIGHT_LOG" 2>/dev/null)" "plain.hpp" \
            "the -D formatter is the one that formats"

        echo " T0i: no formatter anywhere names the one command that installs it"
        REPO="$TMPROOT/t0i"; mkdir -p "$REPO"; make_fixture "$REPO" "$PIN"
        edit_plain "$REPO"
        OUT=$(run_stub_shim "$REPO" "" "clang-format-NOTFOUND")
        assert_failed "$?" "exits non-zero"
        assert_contains "$OUT" "clang-format not found" "says what is missing"
        INSTALL=$(printf '%s\n' "$OUT" | grep -F 'python3 -m venv')
        assert_contains "$INSTALL" \
            'python3 -m venv "$HOME/.venvs/irreden-dev" && "$HOME/.venvs/irreden-dev/bin/python" -m pip install -r "' \
            "one line creates the virtual environment and installs into it"
        assert_contains "$INSTALL" 'requirements-dev.txt"' "from the pin file"
        assert_absent "$OUT" "CLANG_FORMAT_BIN" "and no override is asked for"
        assert_eq "$(git -C "$REPO" status --porcelain)" \
            " M engine/include/irreden/plain.hpp" "the tree is left as it was"
        ;;
esac

echo ""
if ! HOME="$REAL_HOME" resolve_pinned_clang_format "$SCRIPT_DIR"; then
    echo "SKIP: T1-T4 need the pinned clang-format — $CF_SKIP_REASON" >&2
    summarize "changed-lines clang-format standalone entry point"
    exit
fi

# run_shim <root> [extra -D args...]
run_shim() {
    local root="$1"; shift
    cmake -DPROJECT_ROOT="$root" \
          -DCLANG_FORMAT_BIN="$CF_BIN" \
          "$@" \
          -P "$root/cmake/run_clang_format_changed_standalone.cmake" 2>&1
}

echo "T1: the shim runs in script mode — no configure, no compiler — and collects files"
REPO="$TMPROOT/t1"; mkdir -p "$REPO"; make_fixture "$REPO"
# Touch a line so there is something to do; the point of this arm is the
# entry point, not the edit.
printf '#pragma once\nint a(int x) { return x + 1; }\n// MARKER edited\n' \
    > "$REPO/engine/include/irreden/plain.hpp"
OUT=$(run_shim "$REPO")
RC=$?
assert_eq "$RC" "0" "shim exits 0 with no CMake configure anywhere"
assert_absent "$OUT" "QUALITY_FILE_LIST is required" \
    "the shim supplies the configure-time file list the executor demands"
assert_contains "$OUT" "file(s) on the quality list" \
    "reports how many files it collected (a green run proves it looked)"
COLLECTED=$(printf '%s' "$OUT" | sed -n 's/.*standalone): \([0-9]*\) file(s).*/\1/p')
if [[ -n "$COLLECTED" && "$COLLECTED" -gt 0 ]]; then
    ok "collected a non-empty quality list ($COLLECTED file(s))"
else
    bad "collected list is empty or unreadable (got '${COLLECTED:-<none>}')"
fi

echo ""
echo "T2: the collected list is NARROW — the gate never rewrites the GL wrapper"
# Both files carry the identical misformatted edit. The plain one is the
# positive control: without it, "gl_wrap untouched" would also be the reading
# if the shim formatted nothing at all.
REPO="$TMPROOT/t2"; mkdir -p "$REPO"; make_fixture "$REPO"
for f in "$REPO/engine/include/irreden/plain.hpp" \
         "$REPO/engine/render/include/irreden/render/gl_wrap/wrapped.hpp"; do
    printf '#pragma once\nint a(int x) { return x + 1; }\n%s\n' "$BAD_B" > "$f"
done
run_shim "$REPO" >/dev/null
assert_absent "$(cat "$REPO/engine/include/irreden/plain.hpp")" "$BAD_B" \
    "control: a normal engine header's changed line IS reformatted"
assert_contains \
    "$(cat "$REPO/engine/render/include/irreden/render/gl_wrap/wrapped.hpp")" \
    "$BAD_B" \
    "gl_wrap/ is left alone — bare collect, no INCLUDE_RENDER_BACKENDS"

echo ""
echo "T3: FORMAT_DIFF_BASE beats the @{upstream} probe and moves the LINE range"
# Two commits, each adding a separately misformatted line to the same file.
# With the base at commit B only C's line is in range; with the derived base
# (origin/master, at the init commit) both are. Same file either way, so a
# parameterization that reached only the three-dot file-list range would be
# indistinguishable here — the assertion is which LINES survive.
REPO="$TMPROOT/t3"; mkdir -p "$REPO"; make_fixture "$REPO"
TARGET="$REPO/engine/include/irreden/plain.hpp"
printf '#pragma once\nint a(int x) { return x + 1; }\n%s\n' "$BAD_B" > "$TARGET"
git -C "$REPO" commit -qam "B: add a misformatted line"
B_SHA=$(git -C "$REPO" rev-parse HEAD)
printf '#pragma once\nint a(int x) { return x + 1; }\n%s\n%s\n' "$BAD_B" "$BAD_C" > "$TARGET"
git -C "$REPO" commit -qam "C: add another misformatted line"
# An upstream that resolves to the init commit, so the probe has a real answer
# to give — the override has to be tested BEFORE it, not after.
git -C "$REPO" branch -q up refs/remotes/origin/master
git -C "$REPO" branch -q --set-upstream-to=up >/dev/null 2>&1
UPSTREAM_OK=$(git -C "$REPO" rev-parse --abbrev-ref '@{upstream}' 2>/dev/null || true)
assert_eq "$UPSTREAM_OK" "up" "fixture really does carry an upstream to be ignored"

OUT=$(run_shim "$REPO" -DFORMAT_DIFF_BASE="$B_SHA")
BODY=$(cat "$TARGET")
assert_contains "$OUT" "vs $B_SHA (override" "runs against the supplied base, and says so"
assert_absent "$BODY" "$BAD_C" "the line changed since the supplied base IS formatted"
assert_contains "$BODY" "$BAD_B" \
    "the line changed BEFORE the supplied base is left alone (line range moved too)"

echo ""
echo "T3b: control — the same tree with the default base formats both lines"
REPO="$TMPROOT/t3b"; mkdir -p "$REPO"; make_fixture "$REPO"
TARGET="$REPO/engine/include/irreden/plain.hpp"
printf '#pragma once\nint a(int x) { return x + 1; }\n%s\n' "$BAD_B" > "$TARGET"
git -C "$REPO" commit -qam "B: add a misformatted line"
printf '#pragma once\nint a(int x) { return x + 1; }\n%s\n%s\n' "$BAD_B" "$BAD_C" > "$TARGET"
git -C "$REPO" commit -qam "C: add another misformatted line"
OUT=$(run_shim "$REPO")
BODY=$(cat "$TARGET")
assert_contains "$OUT" "vs origin/master (default" "reports the default base"
assert_absent "$BODY" "$BAD_B" "without the override both lines are in range (B formatted)"
assert_absent "$BODY" "$BAD_C" "without the override both lines are in range (C formatted)"

echo ""
echo "T4: an unresolvable FORMAT_DIFF_BASE is fatal, not a silent clean pass"
REPO="$TMPROOT/t4"; mkdir -p "$REPO"; make_fixture "$REPO"
TARGET="$REPO/engine/include/irreden/plain.hpp"
printf '#pragma once\nint a(int x) { return x + 1; }\n%s\n' "$BAD_B" > "$TARGET"
OUT=$(run_shim "$REPO" -DFORMAT_DIFF_BASE=0000000000000000000000000000000000000000)
RC=$?
assert_contains "$OUT" "FORMAT_DIFF_BASE does not resolve" \
    "names the unresolvable base"
if [[ "$RC" -ne 0 ]]; then
    ok "exits non-zero (a bad base cannot read as 'nothing to format')"
else
    bad "exited 0 on an unresolvable base — the gate would go green having looked at nothing"
fi
assert_contains "$(cat "$TARGET")" "$BAD_B" "and formats nothing on the way out"

case "$(uname -s)" in
    MINGW*|MSYS*|CYGWIN*)
        echo ""
        echo "T5: a Windows virtual environment's formatter is found by its .exe name"
        for layout in bin/clang-format.exe Scripts/clang-format.exe; do
            WIN_HOME="$TMPROOT/home ${layout//\//-}"
            mkdir -p "$(dirname "$WIN_HOME/.venvs/irreden-dev/$layout")"
            cp "$CF_BIN" "$WIN_HOME/.venvs/irreden-dev/$layout"
            OUT=$(HOME="$WIN_HOME" CLANG_FORMAT_BIN="" \
                cmake -P "$SCRIPT_DIR/cmake/ir_clang_format_pin.cmake" 2>&1)
            assert_eq "$?" "0" "$layout: the checker passes with no override"
            assert_contains "$(printf '%s' "$OUT" | tr -s ' \n' ' ')" \
                "/.venvs/irreden-dev/$layout (developer virtual environment) matches the pin" \
                "$layout: named as the virtual environment's formatter"
        done
        ;;
esac

summarize "changed-lines clang-format standalone entry point"
