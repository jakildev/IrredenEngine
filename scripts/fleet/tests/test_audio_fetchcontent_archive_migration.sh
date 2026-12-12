#!/usr/bin/env bash
# Tests the RtAudio / RtMidi FetchContent declarations in
# engine/audio/CMakeLists.txt and the migration every existing build directory
# takes onto them.
#
#   1. Production wiring: both libraries are hash-checked archives of full
#      upstream commits, kept out of `all`, with no branch checkout, no
#      UPDATE_DISCONNECTED, no in-place patch helper and no patch files left;
#      RtAudio's uninstall-target name is forced into the cache before its
#      population.
#   2. Migration: a throwaway consumer project is configured with the old
#      declaration shape (a branch checkout under UPDATE_DISCONNECTED) against
#      a local bare repository, the populated checkout is dirtied the way the
#      patch helper left it, and the SAME build directory is reconfigured
#      after swapping in production's own RtAudio declaration (only its URL
#      and hash are pointed at a local archive). The reconfigure must succeed,
#      populate the archive payload and remove every trace of the dirty
#      checkout.
#
# The consumer declares `cmake_minimum_required(VERSION 3.28)`, the root
# project's minimum, so CMP0168 stays unset and FetchContent populates through
# the `_deps/<name>-subbuild` ExternalProject path that existing build
# directories use; a 3.30+ minimum would test direct population instead.

set -uo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
source "$SCRIPT_DIR/lib_assert.sh"

REPO_ROOT="$(cd "$SCRIPT_DIR/../../.." && pwd)"
AUDIO_CMAKE="$REPO_ROOT/engine/audio/CMakeLists.txt"
PIN_MANIFEST="$REPO_ROOT/cmake/ir_dependency_pins.cmake"
ROOT_CMAKE="$REPO_ROOT/CMakeLists.txt"
FUNCTIONS_CMAKE="$REPO_ROOT/cmake/ir_functions.cmake"
PATCH_DIR="$REPO_ROOT/engine/audio/patches"

if [[ ! -f "$AUDIO_CMAKE" ]]; then
    echo "SKIP: subject not found: $AUDIO_CMAKE" >&2
    exit 3
fi

RTAUDIO_COMMIT=8dff74cc3f4056f1c147aec85fc95272a1792486
RTAUDIO_SHA256=e5f77928e1890e7523fa771e90619079de362428550e1f145e057273c29d9baf
RTMIDI_COMMIT=00d855f31fbaeb196da2c0a3507d92f0d6051efb
RTMIDI_SHA256=62f627ff79a19e1acc9717045a48f6d8f525ce5313c10cfc0896b464e4f5a17b

# declare_block <file> <name> — the `FetchContent_Declare(` block whose first
# argument line is <name>, through its closing `)` line.
declare_block() {
    awk -v name="$2" '
        /^FetchContent_Declare\($/ { pending = $0; next }
        pending != "" {
            if ($1 == name) { inblock = 1; print pending }
            pending = ""
        }
        inblock { print; if ($0 ~ /^\)$/) exit }
    ' "$1"
}

# first_line_of <file> <fixed-string> — 1-based line number, or 0.
first_line_of() {
    local n
    n=$(grep -nF -- "$2" "$1" | head -1 | cut -d: -f1)
    echo "${n:-0}"
}

echo "== production declarations =="
audio_text=$(cat "$AUDIO_CMAKE")

check_archive_pin() {
    local name="$1" url_var="$2" hash_var="$3" commit="$4" sha="$5" block
    block=$(declare_block "$AUDIO_CMAKE" "$name")
    if [[ -z "$block" ]]; then
        bad "$name: no FetchContent_Declare block found"
        return
    fi
    assert_contains "$block" 'URL ${'"$url_var"'}' \
        "$name: declaration reads its archive URL from the pin manifest"
    assert_contains "$block" 'URL_HASH ${'"$hash_var"'}' \
        "$name: declaration reads its archive hash from the pin manifest"
    assert_contains "$(cat "$PIN_MANIFEST")" \
        "set($url_var https://github.com/thestk/$name/archive/$commit.tar.gz)" \
        "$name: manifest URL names the full pinned commit"
    assert_contains "$(cat "$PIN_MANIFEST")" "set($hash_var SHA256=$sha)" \
        "$name: manifest carries the SHA256 of those exact bytes"
    assert_contains "$block" "EXCLUDE_FROM_ALL" \
        "$name: kept out of the default 'all' build"
    assert_absent "$block" "GIT_" \
        "$name: no git checkout keyword left in the declaration"
}
check_archive_pin rtaudio IR_PIN_RTAUDIO_URL IR_PIN_RTAUDIO_URL_HASH \
    "$RTAUDIO_COMMIT" "$RTAUDIO_SHA256"
check_archive_pin rtmidi IR_PIN_RTMIDI_URL IR_PIN_RTMIDI_URL_HASH \
    "$RTMIDI_COMMIT" "$RTMIDI_SHA256"

assert_absent "$audio_text" "UPDATE_DISCONNECTED" \
    "engine/audio/CMakeLists.txt: no UPDATE_DISCONNECTED declaration"
assert_absent "$audio_text" "GIT_TAG master" \
    "engine/audio/CMakeLists.txt: no branch-name GIT_TAG"
assert_absent "$audio_text" "applyPatchOnce" \
    "engine/audio/CMakeLists.txt: no in-place patch helper call"
assert_absent "$audio_text" "patches/" \
    "engine/audio/CMakeLists.txt: no reference to a local patch file"
if [[ -f "$FUNCTIONS_CMAKE" ]]; then
    assert_absent "$(cat "$FUNCTIONS_CMAKE")" "applyPatchOnce" \
        "cmake/ir_functions.cmake: patch helper definition removed"
fi
assert_absent "$(cat "$ROOT_CMAKE")" "RtAudio and RtMidi are the one exception" \
    "root CMakeLists.txt: pin-policy exception removed"

patch_files=0
if [[ -d "$PATCH_DIR" ]]; then
    patch_files=$(find "$PATCH_DIR" -type f | wc -l | tr -d ' ')
fi
assert_eq "$patch_files" "0" "engine/audio/patches holds no patch files"

uninstall_line=$(first_line_of "$AUDIO_CMAKE" 'set(RTAUDIO_TARGETNAME_UNINSTALL RtAudioUninstall CACHE STRING "" FORCE)')
rtaudio_available_line=$(first_line_of "$AUDIO_CMAKE" 'FetchContent_MakeAvailable(rtaudio)')
if (( uninstall_line > 0 && uninstall_line < rtaudio_available_line )); then
    ok "RTAUDIO_TARGETNAME_UNINSTALL is forced before RtAudio is populated"
else
    bad "RTAUDIO_TARGETNAME_UNINSTALL is forced before RtAudio is populated (set at line $uninstall_line, populated at line $rtaudio_available_line)"
fi

echo "== migration of an existing build directory =="

if ! command -v cmake >/dev/null 2>&1 || ! command -v git >/dev/null 2>&1; then
    echo "  skip: cmake and git are both needed for the migration fixture"
    summarize "audio FetchContent archive migration"
    exit $?
fi
cmake_version=$(cmake --version | awk 'NR == 1 { print $3 }')
if ! printf '%s\n%s\n' "3.28.0" "$cmake_version" | sort -V -C; then
    echo "  skip: cmake $cmake_version is older than the root project's 3.28 minimum"
    summarize "audio FetchContent archive migration"
    exit $?
fi

TMPROOT="$(mktemp -d "${TMPDIR:-/tmp}/audio-archive-migration.XXXXXX")"
cleanup() { rm -rf "$TMPROOT"; }
trap cleanup EXIT

export HOME="$TMPROOT/home"
export GIT_CONFIG_NOSYSTEM=1
export GIT_CONFIG_GLOBAL="$TMPROOT/home/.gitconfig"
mkdir -p "$HOME"
: > "$GIT_CONFIG_GLOBAL"
unset CMAKE_GENERATOR_PLATFORM CMAKE_GENERATOR_TOOLSET

# A native-Windows cmake cannot open an MSYS path; hand it the mixed form.
native_path() {
    if command -v cygpath >/dev/null 2>&1; then cygpath -m "$1"; else printf '%s' "$1"; fi
}

fgit() { git -c user.name=fixture -c user.email=fixture@invalid -c init.defaultBranch=master "$@"; }

WORK="$TMPROOT/upstream-work"
BARE="$TMPROOT/upstream.git"
CONSUMER="$TMPROOT/consumer"
BUILD="$TMPROOT/consumer-build"
mkdir -p "$WORK" "$CONSUMER"

fgit init -q "$WORK"
cat > "$WORK/CMakeLists.txt" <<'EOF'
cmake_minimum_required(VERSION 3.28)
project(fixture_dep NONE)
add_custom_target(fixture_dep_marker)
EOF
printf 'branch\n' > "$WORK/payload.txt"
fgit -C "$WORK" add -A
fgit -C "$WORK" commit -qm "branch tip"
fgit clone -q --bare "$WORK" "$BARE"

write_consumer() {  # write_consumer <declaration text>
    {
        echo 'cmake_minimum_required(VERSION 3.28)'
        echo 'project(fixture_consumer NONE)'
        echo 'include(FetchContent)'
        printf '%s\n' "$1"
        echo 'FetchContent_MakeAvailable(dep)'
        echo 'file(READ "${dep_SOURCE_DIR}/payload.txt" _fixture_payload)'
        echo 'string(STRIP "${_fixture_payload}" _fixture_payload)'
        echo 'message(STATUS "fixture-payload=${_fixture_payload}")'
    } > "$CONSUMER/CMakeLists.txt"
}

configure() {  # configure <log> — configures $CONSUMER into $BUILD
    cmake -S "$CONSUMER" -B "$BUILD" > "$1" 2>&1
}

write_consumer "FetchContent_Declare(
    dep
    GIT_REPOSITORY $(native_path "$BARE")
    GIT_TAG master
    GIT_SHALLOW TRUE
    UPDATE_DISCONNECTED TRUE
)"
configure "$TMPROOT/configure-branch.log"
rc=$?
assert_eq "$rc" "0" "branch declaration configures"
DEP_SRC="$BUILD/_deps/dep-src"
assert_eq "$(tr -d '\r' < "$DEP_SRC/payload.txt" 2>/dev/null)" "branch" \
    "branch declaration populated the branch checkout"
if [[ -d "$BUILD/_deps/dep-subbuild" ]]; then
    ok "population ran through the _deps/dep-subbuild ExternalProject path"
else
    bad "population ran through the _deps/dep-subbuild ExternalProject path"
fi
if [[ -e "$DEP_SRC/.git" ]]; then
    ok "branch population left a git checkout"
else
    bad "branch population left a git checkout"
fi

# Dirty the checkout the way the in-place patch helper did: a tracked edit plus
# an untracked marker directory.
printf '# locally patched\n' >> "$DEP_SRC/CMakeLists.txt"
mkdir -p "$DEP_SRC/irreden"
printf 'Patch applied' > "$DEP_SRC/irreden/fixture_patch_applied.txt"

# Upstream moves on, and the archive pins that later commit.
printf 'pinned\n' > "$WORK/payload.txt"
fgit -C "$WORK" commit -qam "pinned commit"
PINNED=$(fgit -C "$WORK" rev-parse HEAD)
fgit -C "$WORK" push -q "$BARE" master
ARCHIVE="$TMPROOT/dep-$PINNED.tar.gz"
fgit -C "$WORK" archive --format=tar.gz --prefix="dep-$PINNED/" -o "$ARCHIVE" "$PINNED"
ARCHIVE_SHA=$(cmake -E sha256sum "$ARCHIVE" | awk '{ print $1 }')

prod_block=$(declare_block "$AUDIO_CMAKE" rtaudio)
if ! grep -qE '^[[:space:]]+URL_HASH[[:space:]]' <<<"$prod_block" \
    || ! grep -qE '^[[:space:]]+URL[[:space:]]' <<<"$prod_block"; then
    bad "production RtAudio declaration is a URL + URL_HASH archive to migrate onto"
    summarize "audio FetchContent archive migration"
    exit $?
fi
archive_decl=$(awk -v url="$(native_path "$ARCHIVE")" -v sha="$ARCHIVE_SHA" '
    NR == 2 { sub(/rtaudio/, "dep") }
    $1 == "URL" { sub(/URL .*/, "URL " url) }
    $1 == "URL_HASH" { sub(/URL_HASH .*/, "URL_HASH SHA256=" sha) }
    { print }
' <<<"$prod_block")
write_consumer "$archive_decl"
configure "$TMPROOT/configure-archive.log"
rc=$?
assert_eq "$rc" "0" "same build directory reconfigures onto the archive declaration"
if [[ "$rc" -ne 0 ]]; then
    sed 's/^/        /' "$TMPROOT/configure-archive.log" | tail -30
fi
assert_contains "$(cat "$TMPROOT/configure-archive.log")" "fixture-payload=pinned" \
    "reconfigure read the archive payload"
assert_eq "$(tr -d '\r' < "$DEP_SRC/payload.txt" 2>/dev/null)" "pinned" \
    "source directory holds the archived commit"
if [[ -e "$DEP_SRC/irreden/fixture_patch_applied.txt" ]]; then
    bad "untracked patch marker from the dirty checkout was removed"
else
    ok "untracked patch marker from the dirty checkout was removed"
fi
assert_absent "$(cat "$DEP_SRC/CMakeLists.txt" 2>/dev/null)" "# locally patched" \
    "tracked edit from the dirty checkout was replaced"
if [[ -e "$DEP_SRC/.git" ]]; then
    bad "source directory is an extracted archive, not the old checkout"
else
    ok "source directory is an extracted archive, not the old checkout"
fi

summarize "audio FetchContent archive migration"
