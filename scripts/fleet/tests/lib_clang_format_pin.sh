# Resolves the real clang-format the format suites run their semantic arms
# with, and grades it against requirements-dev.txt through the production
# checker (cmake/ir_clang_format_pin.cmake) — the suites never restate the
# version parse. Sourced, never executed.
#
#     source "$(dirname "$0")/lib_clang_format_pin.sh"
#     if ! resolve_pinned_clang_format "$ENGINE_ROOT"; then
#         echo "SKIP: $CF_SKIP_REASON" >&2
#     fi
#
# The candidate is $CLANG_FORMAT_BIN when set, else the developer virtual
# environment's, else `clang-format` on PATH — the checker's own order, and
# the checker's own places for the environment's formatter: the .exe ones on a
# Windows host only.
# On success CF_BIN holds its absolute path and CLANG_FORMAT_BIN is exported
# to it, so every executor the suite drives selects that same binary over any
# configured fallback. On failure CF_SKIP_REASON says why.

# Spells <path> the way a native-Windows CMake reads and prints it. MSYS
# converts a path it passes as an argument, not one a suite writes into a file
# or compares with CMake's output, so a fixture root goes through this once.
cmake_path() {
    if command -v cygpath >/dev/null 2>&1; then
        cygpath -m "$1"
    else
        printf '%s\n' "$1"
    fi
}

resolve_pinned_clang_format() {
    local root="$1" requested="${CLANG_FORMAT_BIN:-}" out layout
    local layouts=(bin/clang-format)
    case "$(uname -s)" in
        MINGW*|MSYS*|CYGWIN*) layouts+=(bin/clang-format.exe Scripts/clang-format.exe) ;;
    esac
    if [[ -z "$requested" ]]; then
        requested=clang-format
        for layout in "${layouts[@]}"; do
            [[ -n "${HOME:-}" && -e "$HOME/.venvs/irreden-dev/$layout" ]] || continue
            requested="$HOME/.venvs/irreden-dev/$layout"
            break
        done
    fi
    CF_BIN=""
    CF_SKIP_REASON=""
    if ! CF_BIN=$(command -v "$requested" 2>/dev/null); then
        CF_SKIP_REASON="clang-format not available ($requested)"
        return 1
    fi
    if ! out=$(CLANG_FORMAT_BIN="$CF_BIN" \
            cmake -P "$root/cmake/ir_clang_format_pin.cmake" 2>&1); then
        CF_SKIP_REASON="$CF_BIN is not the clang-format requirements-dev.txt pins: $(
            printf '%s' "$out" | tr -s ' \n' ' ' | cut -c1-400)"
        return 1
    fi
    export CLANG_FORMAT_BIN="$CF_BIN"
}
