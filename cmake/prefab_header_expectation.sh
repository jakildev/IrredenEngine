#!/usr/bin/env bash

set -uo pipefail

mode="$1"
strict="$2"
dummy_tu="$3"
shift 3
if [[ "${IRREDEN_PREFAB_HEADER_STRICT:-0}" == "1" ]]; then
    strict=1
fi

source_tu=""
for arg in "$@"; do
    # Windows makefiles spell the source path with backslashes; CMake passes
    # $dummy_tu with forward slashes.
    slashed_arg=${arg//\\//}
    if [[ "$slashed_arg" == */prefab-header-compile/*.cpp && "$slashed_arg" != "${dummy_tu//\\//}" ]]; then
        source_tu="$arg"
        break
    fi
done
if [[ -z "$source_tu" ]]; then
    echo "prefab-header expectation wrapper could not identify its source TU" >&2
    exit 2
fi
header=$(head -n 1 "$source_tu")
header=${header#*<}
header=${header%>*}

compiler_output=$(mktemp "${TMPDIR:-/tmp}/prefab-header.XXXXXX")
trap 'rm -f "$compiler_output"' EXIT

"$@" >"$compiler_output" 2>&1
compile_rc=$?

if [[ "$mode" == "pass" && $compile_rc -eq 0 ]]; then
    exit 0
fi
if [[ "$mode" == "fail" && $compile_rc -eq 0 ]]; then
    if [[ "$strict" == "1" ]]; then
        echo "Stale prefab-header baseline entry: engine/prefabs/$header now compiles; delete its line." >&2
        exit 1
    fi
    echo "warning: prefab-header baseline differs on this non-GNU compiler: engine/prefabs/$header now compiles" >&2
    exit 0
fi
if [[ "$mode" == "pass" ]]; then
    if [[ "$strict" == "1" ]]; then
        cat "$compiler_output" >&2
        exit "$compile_rc"
    fi
    echo "warning: prefab-header baseline differs on this non-GNU compiler: engine/prefabs/$header fails" >&2
else
    echo "Prefab baseline confirmed failing: engine/prefabs/$header"
fi

compiler="$1"
shift
replacement_args=()
for arg in "$@"; do
    if [[ "$arg" == "$source_tu" ]]; then
        replacement_args+=("$dummy_tu")
    else
        replacement_args+=("$arg")
    fi
done
"$compiler" "${replacement_args[@]}"
