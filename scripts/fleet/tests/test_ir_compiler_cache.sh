#!/usr/bin/env bash
# Exercise the root project's launcher setup on two real compile rules, without
# fetching the engine's dependencies or using the host's compiler cache.
set -euo pipefail

SCRIPT_DIR=$(cd "$(dirname "$0")" && pwd)
source "$SCRIPT_DIR/lib_preflight.sh"
source "$SCRIPT_DIR/lib_assert.sh"
ROOT=$(cd "$SCRIPT_DIR/../../.." && pwd)
if [[ ! -f "$ROOT/CMakeLists.txt" ]]; then
    echo "SKIP: root CMakeLists.txt missing" >&2
    exit 3
fi
case "$(uname -s)" in
    MINGW*|MSYS*|CYGWIN*) echo "Windows defaults to an uncached build"; exit 0 ;;
esac

unset CMAKE_C_COMPILER_LAUNCHER CMAKE_CXX_COMPILER_LAUNCHER
work=$(cd "$(mktemp -d)" && pwd -P)
trap 'rm -rf "$work"' EXIT
mkdir "$work/bin" "$work/empty"
ln -s "$ROOT/cmake" "$work/cmake"
cat > "$work/bin/ccache" <<'EOF'
#!/usr/bin/env bash
echo "$*" >> "$LAUNCH_LOG"
while [[ "$1" == *=* ]]; do shift; done
exec "$@"
EOF
chmod +x "$work/bin/ccache"
export LAUNCH_LOG="$work/calls"
cat > "$work/CMakeLists.txt" <<'EOF'
cmake_minimum_required(VERSION 3.20)
project(cache_probe C CXX)
# Isolate find_program after CMake has found the build tool and compilers.
set(CMAKE_FIND_USE_CMAKE_SYSTEM_PATH FALSE)
set(CMAKE_FIND_USE_CMAKE_ENVIRONMENT_PATH FALSE)
set(CMAKE_FIND_USE_INSTALL_PREFIX FALSE)
set(CMAKE_FIND_USE_CMAKE_PATH FALSE)
set(ENV{PATH} "${PROBE_PATH}")
EOF
# Use the engine's actual startup includes so a disconnected module fails too.
awk '/^project\(/ {start=1; next} /^option\(/ {exit} start' "$ROOT/CMakeLists.txt" >> "$work/CMakeLists.txt"
cat >> "$work/CMakeLists.txt" <<'EOF'
add_library(probe OBJECT a.c b.cpp)
EOF
echo 'int a;' > "$work/a.c"
echo 'int b;' > "$work/b.cpp"

configure() {
    local bin=$1
    shift
    cmake -S "$work" -B "$work/build" -G "Unix Makefiles" -DPROBE_PATH="$work/$bin" "$@"
}
compile() {
    : > "$LAUNCH_LOG"
    cmake --build "$work/build" --clean-first --verbose > "$work/build.log"
    commands=$(cat "$work/build.log")
}

configure bin
compile
assert_eq "$(wc -l < "$LAUNCH_LOG" | tr -d ' ')" 2 "AUTO launches both C and C++"
assert_contains "$commands" "$work/bin/ccache base_dir=$work compiler_check=content" "launcher and key"
assert_contains "$commands" "hard_link=false file_clone=false absolute_paths_in_stderr=true max_size=" "output settings"
assert_contains "$commands" "-ffile-prefix-map=$work=." "debug and macro paths"
assert_contains "$commands" "-fmacro-prefix-map=..=." "relative paths in __FILE__"

configure empty
compile
assert_absent "$commands" "ccache" "AUTO forgets a launcher removed from PATH"
assert_absent "$commands" "-ffile-prefix-map" "no compiler flags without ccache"
if configure empty -DIRREDEN_COMPILER_CACHE=ON > "$work/error" 2>&1; then
    bad "ON succeeded without ccache"
else
    assert_contains "$(cat "$work/error")" "requires ccache" "ON explains the missing program"
fi
configure bin -DIRREDEN_COMPILER_CACHE=ON
compile
assert_contains "$commands" "$work/bin/ccache " "ON launches ccache"
configure bin -DIRREDEN_COMPILER_CACHE=OFF
compile
assert_absent "$commands" "ccache" "OFF removes the launcher"
assert_absent "$commands" "-ffile-prefix-map" "OFF removes the prefix map"

if configure bin -DIRREDEN_COMPILER_CACHE=invalid > "$work/error" 2>&1; then
    bad "invalid cache setting accepted"
else
    assert_contains "$(cat "$work/error")" "must be AUTO, ON or OFF" "invalid setting rejected"
fi

for lang in C CXX; do
    configure bin -DIRREDEN_COMPILER_CACHE=AUTO -U 'CMAKE_*_COMPILER_LAUNCHER' \
        "-DCMAKE_${lang}_COMPILER_LAUNCHER=cmake;-E;env;CALLER=1"
    compile
    assert_contains "$commands" "cmake -E env CALLER=1" "$lang caller launcher preserved"
    assert_absent "$commands" "ccache" "$lang caller owns the launcher choice"
    assert_absent "$commands" "-ffile-prefix-map" "$lang caller owns compiler flags"
done

summarize "compiler cache switch"
