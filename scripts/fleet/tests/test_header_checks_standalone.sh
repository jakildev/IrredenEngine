#!/usr/bin/env bash
# Positive control for cmake/run_header_checks_standalone.cmake.
#
# A green header-check run proves nothing on its own: the executor could be
# scanning zero files, or matching nothing, and would look identical. These
# tests drive it against a fixture tree that contains a known violation and
# assert it FAILS, then assert the clean tree passes.
#
# Fixture-based rather than run against the real repo, so the suite stays
# hermetic and never writes into engine/.
#
# Covers:
#   - a mutable namespace-scope global in a header  → exit 1, names the file
#   - `constexpr` / `const` constants               → exit 0 (not state)
#   - the same global under a render-backend path   → exit 1 (scope)
#   - a clean fixture tree                          → exit 0, and both Metal
#     checks ran (1 kernel scanned, _body fragment excluded as an entry point
#     but still read through the wrapper's include chain)
#   - unresolved <irreden/...> includes             → exit 1, file + line named
#   - an unbalanced [ before an unresolved include  → exit 1 (not skipped)
#   - a baselined unresolved include                → exit 0
#   - a stale include-resolution baseline entry     → exit 1, entry named
#   - an include-resolution scan with no files      → exit 1 (scope guard)
#   - each hand-written pi spelling                 → exit 1, file + line named
#   - the same spellings under engine/math/         → exit 0 (their home)
#   - a division wrapped at its operator            → exit 1, either side
#   - a division split over three lines             → exit 1, last line named
#   - a division in a backslash-spliced #define     → exit 1, last line named
#   - pi spellings in comments, strings and multiline
#     raw strings, coarse literals, and code after
#     a spliced directive ends                      → exit 0
#   - a pi literal after a raw string closes        → exit 1
#   - a pi scan with no files                       → exit 1 (scope guard)
#   - GLSL reserved declarations and parameters     → exit 1, word + line named
#   - a reserved declaration with a Metal twin      → exit 1, twin path named
#   - GLSL comment/member/qualifier/superstring uses → exit 0
#   - a tree with no GLSL source                    → exit 1 (scope guard)
#   - a component missing its save decision         → exit 1, names its header
#   - a decided component missing from the tuple    → exit 1, names the type
#   - a missing save-inventory anchor               → exit 1 (anchor guard)
#   - an unregistered Metal compute kernel          → exit 1, names the kernel
#   - a generated kernel absent from the registry   → exit 1, names the kernel
#   - a registered generated kernel                 → exit 0, counted as a kernel
#   - a non-compute generated program               → exit 0, not a kernel
#   - a tree with no generated-program manifest     → exit 1 (anchor guard)
#   - a line- or block-commented registry entry     → exit 1, names the kernel
#     (a commented-out entry never reaches the compiled binary, so it must
#     read as absent, not present — both comment forms)
#   - a MULTI-LINE block-commented registry entry    → exit 1 (the registry's
#     real entries are multi-line `if` conditions, so disabling one wraps
#     several lines, not one — a same-line-only strip false-cleans this shape)
#   - a registry entry inside a preprocessor #if    → exit 1, names the kernel
#     (a source-text scan can't evaluate which branch the build
#     takes, so it must read as absent, not present, same as a comment)
#   - a registry entry inside #ifdef/#ifndef        → exit 1, same reasoning
#     (pins the #ifdef/#ifndef spellings the doc comments claim are
#     symmetric with #if — #if 0 was the only spelling covered until now)
#   - a registry with no bare "}" terminator line   → exit 1 (EOF guard, not
#     a silent scan past the function into unrelated string literals)
#   - a scratch consumer absent from the list       → exit 1, names the kernel
#   - a non-atomic decl at the scratch slot         → exit 0 (a params UBO
#     shape must NOT be flagged — negative control)
#   - a line- or block-commented list entry         → exit 1 (the runtime stops
#     binding for it, so it must read as absent, not present — both comment
#     forms)
#   - a MULTI-LINE block-commented list entry        → exit 1 (disabling a run
#     of consecutive entries is the natural reason to reach for a block
#     comment here, and that spans lines)
#   - a list entry inside a preprocessor #if        → exit 1, names the kernel
#     (same reasoning as the registry-side arm)
#   - a #if literal inside a comment, followed by   → exit 0, entry recognized
#     a real uncommented list entry                   (the conditional check
#     must run AFTER the comment-strip, or a commented-out #if starves
#     conditional_depth and every entry after it reads as absent)
#   - a hand-wrapped scratch declaration            → exit 1 (the qualifier test
#     reads the declaration window, not the attribute's line)
#   - an atomic neighbour on the slot's line        → exit 0 (that qualifier
#     belongs to the preceding parameter — negative control)
#   - a listed kernel that declares no scratch      → exit 1 (reverse drift:
#     the sticky bind would clobber its slot)
#   - a scratch list with no bare "}" terminator    → exit 1 (EOF guard)
#   - an unresolvable `#include "…"`                → exit 1 (a dropped include
#     would shrink a consumer's scanned source into a false clean)
#   - no slot-attributed declaration anywhere       → exit 1 (the matcher broke;
#     the slot is aliased and always has consumers)
#   - an unreadable scratch-slot constant           → exit 1 (anchor guard)
#   - a new cross-domain prefab include under prefabs common/ → exit 1, names
#     file and include; a raised baselined count or a stale entry → exit 1; a
#     lowered count, a same-domain include, or a render path that exists only
#     under engine/render/include → exit 0; an empty scope or a duplicate
#     baseline path → exit 1
#   - a consumer-list entry whose component gained  → exit 0, notice names it;
#     a consumer or was deleted                       UPDATE_RATCHET_BASELINES
#     deletes its line and no other byte
#   - a consumer-list entry not on its own line    → exit 1, names it
#   - tightening each line-list baseline            → outgrown rows go, the
#     comment lines stay, an emptied list ends without a blank line
#   - a consumerless component with no entry        → exit 1, outgrown entries
#     beside it or not
#   - a missing PROJECT_ROOT                        → exit 1 (usage guard)
#   - a tracked test .cpp absent from the          → exit 1, names the path
#     IrredenEngineTest list                          (a commented-out entry reads as absent)
#   - a source listed twice, or an entry for a      → exit 0 (the fp-contract
#     file that is not on disk                         variants; a missing file is the build's job)
#   - a tree with no test sources, or no            → exit 1 (zero-coverage guard)
#     IrredenEngineTest block
#   - `inline void *g_x = ...;`                     → exit 1 (the old
#     undocumented `void` reject exempted this mutable pointer)
#   - `inline void f() {}`                          → exit 0 (already caught
#     by the function-declaration guard; the `void` reject was redundant)
#   - a wrapped declaration terminator              → exit 1 (the
#     formatter-defeat case the repo's own 100-col clang-format produces)
#   - `inline const T *const p`                     → exit 0 (both ends const
#     is a program constant, and the arm pins that the header entered the scan
#     rather than passing by skipping the candidate gate)
#   - `inline const T *p` / `inline T *const p`     → exit 1 (single-sided
#     const is still unowned mutable state — the `g_activeShots` shape)
#   - a wrapped declaration whose head line carries a trailing comment with
#     a paren in it                                 → exit 1 (the comment's
#     `(` must not read as a function-declaration guard hit)
#   - a non-inline namespace-scope `const std::vector` → exit 1, file named
#   - `inline const std::vector` and a const-container function declaration
#                                                    → exit 0
#   - a wrapped const container                     → exit 1
#   - an indented const container local             → exit 0
#
#   - the function-static checker run directly      → exit 0, reports its scan
#     with a supplied quality-file list
#
#   - more than 10 `//`-only lines in a .hpp        → exit 1, names the path
#   - more than 10 `#`-only lines in a CMakeLists   → exit 1, names the path
#   - exactly 10 comment-only lines                 → exit 0 (threshold)
#   - a baselined comment-only file                 → exit 0
#   - a baseline entry whose file is deleted        → exit 1 (stale)
#   - a baseline entry whose file is live again     → exit 1 (stale)
#   - a missing baseline file                       → exit 1 (fails closed)
#   - comment lines beside one live line, or a block comment → exit 0
#   - a file-scope `using namespace IR...` / `using IR...::name` in a header
#     → exit 1, names the file; the same inside a function or namespace body,
#     or in a comment → exit 0; one more in a baselined file, or a baseline
#     entry above the count or for a missing file → exit 1
#
# Plus one section that asserts what the shim RUNS rather than what it finds:
# every cmake/run_*check*.cmake other than the shim itself must be
# directly include()d by it, since the shim is the only path CI executes. The
# population comes from the glob, never from the shim's includes or
# make_fixture's copy list, and header-checks.yml's paths: filters must
# match a checker filename that does not exist yet, so a new checker triggers
# the job that runs the census.

set -uo pipefail

SCRIPT_DIR=$(cd "$(dirname "$0")/../../.." && pwd)
CHECKER="$SCRIPT_DIR/cmake/run_header_checks_standalone.cmake"

source "$(dirname "$0")/lib_assert.sh"

if [[ ! -f "$CHECKER" ]]; then
    echo "test setup: checker not found at $CHECKER" >&2
    exit 1
fi
if ! command -v cmake >/dev/null 2>&1; then
    echo "test setup: cmake not on PATH" >&2
    exit 1
fi

TMPROOT=$(mktemp -d)
trap 'rm -rf "$TMPROOT"' EXIT

rewrite_function_static_baselines() {
    local root="$1" sanctioned="${2:-}" baseline="${3:-}"
    local checker="$root/cmake/run_header_function_static_check.cmake"
    awk -v sanctioned="$sanctioned" -v baseline="$baseline" '
        function emit(value, count, entries, i) {
            if (value == "") return
            count = split(value, entries, "|")
            for (i = 1; i <= count; ++i) print "    \"" entries[i] "\""
        }
        /^set\(function_static_sanctioned$/ {
            print
            emit(sanctioned)
            skipping = 1
            next
        }
        /^set\(function_static_baseline$/ {
            print
            emit(baseline)
            skipping = 1
            next
        }
        skipping && /^\)$/ {
            print
            skipping = 0
            next
        }
        !skipping { print }
    ' "$checker" > "$checker.tmp"
    mv "$checker.tmp" "$checker"
}

# Both Metal checks parse metal_pipeline.cpp, so the pipeline fixture is
# parameterized: $2 is the space-separated kernel list for
# threadgroupSizeForFunctionName, $3 the list for
# functionUsesImageAtomicScratch. Arms that inject a new kernel must register
# it in the former — otherwise the registry check FATALs first and the
# arm silently tests that checker instead of the one it names.
#
# $4 (optional) is a list of scratch entries emitted LINE-COMMENTED OUT (//) —
# the way a developer disables one, rather than deleting it. bindComputeResources
# binds off the live list, so those names must read as absent. $5 is the same
# but BLOCK-COMMENTED (/* ... */) — the sibling comment form. $6
# and $7 are the registry-side twins: kernel names whose
# threadgroupSizeForFunctionName entry is emitted commented out, line-style and
# block-style respectively.
write_pipeline_cpp() {
    local root="$1" registry_names="$2" scratch_names="$3" commented_names="${4:-}" \
          commented_names_block="${5:-}" registry_commented_names="${6:-}" \
          registry_commented_names_block="${7:-}" name
    local out="$root/engine/render/src/metal/metal_pipeline.cpp"
    {
        echo 'namespace IRRender {'
        echo 'namespace {'
        echo
        echo 'MTL::Size threadgroupSizeForFunctionName(const std::string &functionName) {'
        for name in $registry_names; do
            echo "    if (functionName == \"$name\") {"
            echo '        return MTL::Size(16, 16, 1);'
            echo '    }'
        done
        for name in $registry_commented_names; do
            echo "    // if (functionName == \"$name\") { return MTL::Size(16, 16, 1); }"
        done
        for name in $registry_commented_names_block; do
            echo "    /* if (functionName == \"$name\") { return MTL::Size(16, 16, 1); } */"
        done
        echo '    return MTL::Size(1, 1, 1);'
        echo '}'
        echo
        echo 'bool functionUsesImageAtomicScratch(const std::string &functionName) {'
        echo '    return false'
        for name in $scratch_names; do
            echo "           || functionName == \"$name\""
        done
        for name in $commented_names; do
            echo "        // || functionName == \"$name\""
        done
        for name in $commented_names_block; do
            echo "        /* || functionName == \"$name\" */"
        done
        echo '        ;'
        echo '}'
        echo
        echo '}  // namespace'
        echo '}  // namespace IRRender'
    } > "$out"
}

write_save_inventory() {
    local root="$1"
    shift
    local component
    {
        echo '#pragma once'
        for component in "$@"; do
            echo "IR_SAVE_OPT_OUT(IRComponents::$component)"
        done
        echo 'using AllEngineComponents = std::tuple<'
        local separator=''
        for component in "$@"; do
            echo "    ${separator}IRComponents::$component"
            separator=','
        done
        echo '>;'
    } > "$root/engine/world/include/irreden/world/save_component_inventory.hpp"
}

write_consumer_allowlist() {
    local root="$1"
    shift
    local component
    {
        echo 'set(IR_SAVE_INVENTORY_CONSUMER_ALLOWLIST'
        for component in "$@"; do
            echo "    \"$component|Fixture public API retained without a consumer\""
        done
        echo ')'
    } > "$root/cmake/save_inventory_consumer_allowlist.cmake"
}

# The checker only needs cmake/ to identify a tree as the repo root, plus one
# of the globbed source roots to have headers in it. Both Metal checks ride the
# same entry point, so the fixture also carries one registered kernel, one
# _body include-fragment, and the two registry functions shaped like the real
# metal_pipeline.cpp ones. The scratch declaration lives in the _body fragment
# on purpose: the fragment is excluded as a scan *entry point* (which the
# registry check's count pins) yet must still be read through the wrapper's
# include chain (which the scratch check's consumer count pins), and only
# splitting them across the two files tests both properties at once.
write_using_baseline() {
    local root="$1" entry
    shift
    {
        echo 'set(header_using_directive_baseline'
        for entry in "$@"; do
            echo "    \"$entry\""
        done
        echo ')'
    } > "$root/cmake/header_using_directive_baseline.cmake"
}

make_fixture() {
    local root="$1"
    mkdir -p "$root/cmake" "$root/engine/include/irreden" \
             "$root/engine/src" \
             "$root/engine/world/include/irreden/world" \
             "$root/engine/render/src/shaders/metal" \
             "$root/engine/render/src/metal" \
             "$root/engine/render/include/irreden/render/metal"
    cp "$SCRIPT_DIR/cmake/ir_quality_tools.cmake" \
       "$SCRIPT_DIR/cmake/run_header_convention_checks.cmake" \
       "$SCRIPT_DIR/cmake/run_metal_kernel_registry_check.cmake" \
       "$SCRIPT_DIR/cmake/run_metal_scratch_consumer_check.cmake" \
       "$SCRIPT_DIR/cmake/run_save_inventory_population_check.cmake" \
       "$SCRIPT_DIR/cmake/save_inventory_consumer_allowlist.cmake" \
       "$SCRIPT_DIR/cmake/run_glsl_reserved_word_check.cmake" \
       "$SCRIPT_DIR/cmake/run_include_resolution_check.cmake" \
       "$SCRIPT_DIR/cmake/run_header_function_static_check.cmake" \
       "$SCRIPT_DIR/cmake/run_test_source_list_check.cmake" \
       "$SCRIPT_DIR/cmake/run_commented_file_check.cmake" \
       "$SCRIPT_DIR/cmake/run_common_cross_domain_include_check.cmake" \
       "$SCRIPT_DIR/cmake/run_header_using_directive_check.cmake" \
       "$CHECKER" "$root/cmake/"
    printf '# fixture baseline\n' > "$root/cmake/commented_file_baseline.txt"
    : > "$root/cmake/include_resolution_baseline.txt"
    write_using_baseline "$root"
    rewrite_function_static_baselines "$root"
    mkdir -p "$root/test/math"
    : > "$root/test/math/a_test.cpp"
    : > "$root/test/math/b_test.cpp"
    cat > "$root/test/$TEST_LIST_FILE" <<'EOF2'
add_executable(IrredenEngineTest
  math/a_test.cpp
  math/b_test.cpp
  math/b_test.cpp # listed twice, like the fp-contract variants
)
add_executable(OtherTest
  math/other_test.cpp
)
EOF2
    mkdir -p "$root/engine/prefabs/irreden/common" \
             "$root/engine/prefabs/irreden/render" \
             "$root/engine/prefabs/irreden/voxel"
    printf '#pragma once\n' > "$root/engine/prefabs/irreden/render/fixture_a.hpp"
    printf '#pragma once\n' > "$root/engine/prefabs/irreden/voxel/fixture_b.hpp"
    cat > "$root/cmake/common_cross_domain_include_baseline.txt" <<'EOF2'
# fixture baseline
engine/prefabs/irreden/common/baselined.hpp 2
EOF2
    cat > "$root/engine/prefabs/irreden/common/baselined.hpp" <<'EOF2'
#pragma once
#include <irreden/render/fixture_a.hpp>
#include <irreden/voxel/fixture_b.hpp>
#include <irreden/common/same_domain.hpp>
EOF2
    cat > "$root/engine/prefabs/irreden/common/same_domain.hpp" <<'EOF2'
#pragma once
// #include <irreden/render/fixture_a.hpp>
EOF2
    cat > "$root/engine/include/irreden/clean.hpp" <<'EOF'
#pragma once
#include <irreden/clean.tpp>
// #include <irreden/commented_out.hpp>
namespace IRFixture {
constexpr int kCleanConstant = 1;
const char *const kCleanName = "clean";
}
EOF
    cat > "$root/engine/include/irreden/clean.tpp" <<'EOF'
#pragma once
EOF
    cp "$SCRIPT_DIR/cmake/run_pi_conversion_check.cmake" "$root/cmake/"
    cat > "$root/engine/include/irreden/components_fixture.hpp" <<'EOF'
#pragma once
#include <irreden/clean.hpp>
namespace IRComponents {
struct C_FixtureSaved {};
struct C_FixtureSkipped {};
// struct C_LineCommented {};
/* struct C_BlockCommented {}; */
}
EOF
    write_save_inventory "$root" C_FixtureSaved C_FixtureSkipped
    write_consumer_allowlist "$root" C_FixtureSkipped
    cat > "$root/engine/src/components_fixture.cpp" <<'EOF'
void consume(IRComponents::C_FixtureSaved &) {}
EOF
    cat > "$root/engine/render/include/irreden/render/metal/metal_runtime.hpp" <<'EOF'
#pragma once
namespace IRRender {
constexpr std::uint32_t kMetalImageAtomicScratchSlot = 16;
}
EOF
    cat > "$root/engine/render/src/shaders/metal/c_fixture_kernel.metal" <<'EOF'
// fixture kernel
#include "c_fixture_kernel_body.metal"
EOF
    cat > "$root/engine/render/src/shaders/metal/c_fixture_kernel_body.metal" <<'EOF'
// fixture include-fragment
kernel void IR_FIXTURE_KERNEL_NAME(
    device atomic_int* distanceScratch [[buffer(16)]],
    uint3 gid [[thread_position_in_grid]]
) {}
EOF
    cat > "$root/engine/render/src/shaders/c_fixture_kernel.glsl" <<'EOF'
void main() {
    uint activeBits = 0u;
}
EOF
    echo '{"programs": []}' > "$root/engine/render/src/shaders/generated_metal.json"
    write_pipeline_cpp "$root" "c_fixture_kernel" "c_fixture_kernel"
    git init -q "$root"
}

# The fixture's own IrredenEngineTest list. Named by variable because the suite
# only ever writes it into temp trees, never reads the live file, so it is not
# a subject the workflow's paths: filters need to cover.
TEST_LIST_FILE=CMakeLists.txt

run_checker() {
    local root="$1"
    git -C "$root" add -A
    cmake -DPROJECT_ROOT="$root" -P "$root/cmake/run_header_checks_standalone.cmake" 2>&1
}

run_include_checker() {
    local root="$1"
    cmake -DPROJECT_ROOT="$root" -P "$root/cmake/run_include_resolution_check.cmake" 2>&1
}

run_function_static_checker() {
    local root="$1"
    local file_list="$root/function-static-files.cmake"
    printf 'set(QUALITY_FILES\n    "%s/engine/include/irreden/function_static.hpp"\n)\n' \
        "$root" > "$file_list"
    cmake -DPROJECT_ROOT="$root" -DQUALITY_FILE_LIST="$file_list" \
        -P "$root/cmake/run_header_function_static_check.cmake" 2>&1
}

make_function_static_fixture() {
    local root="$1" contents="$2" sanctioned="${3:-}" baseline="${4:-}"
    make_fixture "$root"
    printf '%s\n' "$contents" > "$root/engine/include/irreden/function_static.hpp"
    rewrite_function_static_baselines "$root" "$sanctioned" "$baseline"
}

# --- clean tree passes ------------------------------------------------------
CLEAN="$TMPROOT/clean"
make_fixture "$CLEAN"
clean_out=$(run_checker "$CLEAN")
clean_rc=$?
assert_eq "0" "$clean_rc" "clean fixture exits 0"
assert_contains "$clean_out" "Header convention checks scanned" \
    "clean run reports what it scanned"
assert_contains "$clean_out" "Include resolution check scanned" \
    "clean run reports include-resolution coverage"
assert_contains "$clean_out" "5 irreden include(s), resolved 5" \
    "clean run resolves tracked tpp files and ignores commented includes"

# A run that scans nothing would also exit 0 — pin that it saw the fixture.
assert_absent "$clean_out" "scanned 0 header file(s)" \
    "clean run actually scanned headers"

# The Metal kernel registry check must ride the same CI entry point (a checker
# wired only to the header-checks/lint targets never runs in CI), and the count
# pins the _body include-fragment exclusion.
assert_contains "$clean_out" "Metal kernel registry check scanned 1 compute kernel(s)" \
    "metal registry check runs on the CI path and excludes _body fragments"

# Same for the scratch-consumer check. The "(1 declare" half is the
# load-bearing one: the fixture's scratch declaration lives ONLY in the _body
# fragment, so a count of 1 can only come from resolving the wrapper's
# #include chain. A checker that read entry-point files alone would report 0
# here and still exit 0, since the fixture list would then agree with an empty
# expected set.
assert_contains "$clean_out" "Metal scratch-consumer check scanned 1 compute kernel(s)" \
    "metal scratch-consumer check runs on the CI path"
assert_contains "$clean_out" "(1 declare the image-atomic scratch at buffer slot 16)" \
    "scratch check resolves the wrapper -> _body include chain"
assert_contains "$clean_out" "Save inventory population check scanned 2 component name(s)" \
    "save inventory check scans live declarations and ignores comments"
assert_contains "$clean_out" "consumer census found 1 with tracked consumers and 1 in the consumerless baseline" \
    "save inventory consumer census reports non-zero positive controls"
assert_contains "$clean_out" "GLSL reserved-word check scanned 1 shader file(s)" \
    "GLSL reserved-word check runs and accepts a superstring near-miss"
assert_contains "$clean_out" "Header using-directive check scanned" \
    "using-directive check runs on the CI path and reports its coverage"
assert_absent "$clean_out" "scanned 0 engine header(s)" \
    "using-directive check actually scanned the fixture headers"

# --- file-scope using directives ratchet ------------------------------------
USING_JOIN="$TMPROOT/using-join"
make_fixture "$USING_JOIN"
printf '#pragma once\nusing namespace IRMath;\n' \
    > "$USING_JOIN/engine/include/irreden/using_leak.hpp"
using_join_out=$(run_checker "$USING_JOIN")
using_join_rc=$?
assert_eq "1" "$using_join_rc" "a new file-scope using namespace IR... makes the checker exit 1"
assert_contains "$using_join_out" "using_leak.hpp" "using-directive failure names the file"
assert_contains "$using_join_out" "not baselined" "using-directive failure says the file may not join"

USING_NAME="$TMPROOT/using-name"
make_fixture "$USING_NAME"
printf '#pragma once\nusing IRMath::vec2;\n' \
    > "$USING_NAME/engine/include/irreden/using_name.hpp"
using_name_out=$(run_checker "$USING_NAME")
using_name_rc=$?
assert_eq "1" "$using_name_rc" "a file-scope using IR...::name makes the checker exit 1"
assert_contains "$using_name_out" "using_name.hpp" "using IR...::name failure names the file"

USING_FUNC="$TMPROOT/using-function"
make_fixture "$USING_FUNC"
printf '#pragma once\ninline void f() {\n    using namespace IRMath;\n}\n' \
    > "$USING_FUNC/engine/include/irreden/using_func.hpp"
using_func_out=$(run_checker "$USING_FUNC")
using_func_rc=$?
assert_eq "0" "$using_func_rc" "a using namespace IR... inside a function body exits 0"
assert_contains "$using_func_out" "0 baselined file(s), 0 directive(s)" \
    "function-body directive is not counted"
assert_absent "$using_func_out" "scanned 0 engine header(s)" \
    "function-body arm scanned the header"

USING_NS="$TMPROOT/using-namespace-body"
make_fixture "$USING_NS"
printf '#pragma once\nnamespace IRFixture {\nusing namespace IRMath;\n}\n' \
    > "$USING_NS/engine/include/irreden/using_ns.hpp"
using_ns_out=$(run_checker "$USING_NS")
using_ns_rc=$?
assert_eq "0" "$using_ns_rc" "a using namespace IR... inside a namespace body exits 0"
assert_contains "$using_ns_out" "0 baselined file(s), 0 directive(s)" \
    "namespace-body directive is not counted"

USING_COMMENT="$TMPROOT/using-commented"
make_fixture "$USING_COMMENT"
printf '#pragma once\n// using namespace IRMath;\n/* using IRMath::vec2;\n*/\n' \
    > "$USING_COMMENT/engine/include/irreden/using_comment.hpp"
using_comment_out=$(run_checker "$USING_COMMENT")
using_comment_rc=$?
assert_eq "0" "$using_comment_rc" "a commented-out using directive exits 0"

USING_BASELINED="$TMPROOT/using-baselined"
make_fixture "$USING_BASELINED"
printf '#pragma once\nusing namespace IRMath;\n' \
    > "$USING_BASELINED/engine/include/irreden/using_old.hpp"
write_using_baseline "$USING_BASELINED" "engine/include/irreden/using_old.hpp=1"
using_baselined_out=$(run_checker "$USING_BASELINED")
using_baselined_rc=$?
assert_eq "0" "$using_baselined_rc" "a baselined file at its recorded count exits 0"
assert_contains "$using_baselined_out" "1 baselined file(s), 1 directive(s)" \
    "baselined arm counted the directive"

USING_RAISED="$TMPROOT/using-raised"
make_fixture "$USING_RAISED"
printf '#pragma once\nusing namespace IRMath;\nusing namespace IRRender;\n' \
    > "$USING_RAISED/engine/include/irreden/using_old.hpp"
write_using_baseline "$USING_RAISED" "engine/include/irreden/using_old.hpp=1"
using_raised_out=$(run_checker "$USING_RAISED")
using_raised_rc=$?
assert_eq "1" "$using_raised_rc" "one more directive in a baselined file exits 1"
assert_contains "$using_raised_out" "using_old.hpp" "raised-count failure names the file"
assert_contains "$using_raised_out" "baseline allows 1" "raised-count failure names the baseline count"

USING_STALE_COUNT="$TMPROOT/using-stale-count"
make_fixture "$USING_STALE_COUNT"
printf '#pragma once\nusing namespace IRMath;\n' \
    > "$USING_STALE_COUNT/engine/include/irreden/using_old.hpp"
write_using_baseline "$USING_STALE_COUNT" "engine/include/irreden/using_old.hpp=2"
using_stale_count_out=$(run_checker "$USING_STALE_COUNT")
using_stale_count_rc=$?
assert_eq "0" "$using_stale_count_rc" "a baseline entry above the file's count exits 0"
assert_contains "$using_stale_count_out" "stale baseline entry" "stale-count notice says stale"

USING_STALE_FILE="$TMPROOT/using-stale-file"
make_fixture "$USING_STALE_FILE"
write_using_baseline "$USING_STALE_FILE" "engine/include/irreden/using_gone.hpp=1"
using_stale_file_out=$(run_checker "$USING_STALE_FILE")
using_stale_file_rc=$?
assert_eq "0" "$using_stale_file_rc" "a baseline entry for a missing file exits 0"
assert_contains "$using_stale_file_out" "using_gone.hpp" "stale-file notice names the entry"

assert_contains "$clean_out" "Test source list check compared 2 test source file(s)" \
    "test source list check runs on the CI path and counts what it compared"

# --- a test source missing from the IrredenEngineTest list -------------------
TEST_UNLISTED="$TMPROOT/test-unlisted"
make_fixture "$TEST_UNLISTED"
: > "$TEST_UNLISTED/test/math/x_test.cpp"
test_unlisted_out=$(run_checker "$TEST_UNLISTED")
test_unlisted_rc=$?
assert_eq "1" "$test_unlisted_rc" "an unlisted test source makes the checker exit 1"
assert_contains "$test_unlisted_out" "test/math/x_test.cpp" \
    "unlisted-source failure names the file"
assert_absent "$test_unlisted_out" "test/math/a_test.cpp" \
    "the listed sources are not named"

# A source named only by another target's block is still unlisted.
TEST_OTHER_TARGET="$TMPROOT/test-other-target"
make_fixture "$TEST_OTHER_TARGET"
: > "$TEST_OTHER_TARGET/test/math/other_test.cpp"
test_other_target_out=$(run_checker "$TEST_OTHER_TARGET")
assert_eq "1" "$?" "a source listed only under another target makes the checker exit 1"
assert_contains "$test_other_target_out" "test/math/other_test.cpp" \
    "other-target failure names the file"

# A commented-out entry never reaches the build, so it must read as absent.
TEST_COMMENTED="$TMPROOT/test-commented"
make_fixture "$TEST_COMMENTED"
printf '%s\n' 'add_executable(IrredenEngineTest' '  math/a_test.cpp' \
    '  # math/b_test.cpp' ')' > "$TEST_COMMENTED/test/$TEST_LIST_FILE"
test_commented_out=$(run_checker "$TEST_COMMENTED")
assert_eq "1" "$?" "a commented-out test entry makes the checker exit 1"
assert_contains "$test_commented_out" "test/math/b_test.cpp" \
    "commented-out failure names the file"

# A listed entry with no file on disk is the build's failure, not this check's.
TEST_PHANTOM="$TMPROOT/test-phantom"
make_fixture "$TEST_PHANTOM"
printf '%s\n' 'add_executable(IrredenEngineTest' '  math/a_test.cpp' \
    '  math/b_test.cpp' '  math/ghost_test.cpp' ')' > "$TEST_PHANTOM/test/$TEST_LIST_FILE"
test_phantom_out=$(run_checker "$TEST_PHANTOM")
assert_eq "0" "$?" "a listed entry with no file on disk does not fail this check"

# Zero coverage must fail loudly, not pass clean.
TEST_NO_SOURCES="$TMPROOT/test-no-sources"
make_fixture "$TEST_NO_SOURCES"
rm -f "$TEST_NO_SOURCES"/test/math/*.cpp
test_no_sources_out=$(run_checker "$TEST_NO_SOURCES")
assert_eq "1" "$?" "a tree with no test sources makes the checker exit 1"
assert_contains "$test_no_sources_out" "collected 0 test/**/*.cpp" \
    "no-sources failure says nothing was compared"

TEST_NO_BLOCK="$TMPROOT/test-no-block"
make_fixture "$TEST_NO_BLOCK"
echo 'add_executable(OtherTest math/other_test.cpp)' > "$TEST_NO_BLOCK/test/$TEST_LIST_FILE"
test_no_block_out=$(run_checker "$TEST_NO_BLOCK")
assert_eq "1" "$?" "a tree with no IrredenEngineTest block makes the checker exit 1"
assert_contains "$test_no_block_out" "no add_executable(IrredenEngineTest" \
    "no-block failure says no source list was parsed"

# --- unresolved irreden includes are ratcheted -----------------------------
INCLUDE_UNRESOLVED="$TMPROOT/include-unresolved"
make_fixture "$INCLUDE_UNRESOLVED"
echo '#include <irreden/nonexistent.hpp>' \
    >> "$INCLUDE_UNRESOLVED/engine/include/irreden/components_fixture.hpp"
include_unresolved_out=$(run_checker "$INCLUDE_UNRESOLVED")
include_unresolved_rc=$?
assert_eq "1" "$include_unresolved_rc" "new unresolved include exits 1"
assert_contains "$include_unresolved_out" "components_fixture.hpp:" \
    "unresolved include failure names its file and line"
assert_contains "$include_unresolved_out" "irreden/nonexistent.hpp" \
    "unresolved include failure names the include"

INCLUDE_AFTER_UNBALANCED_BRACKET="$TMPROOT/include-after-unbalanced-bracket"
make_fixture "$INCLUDE_AFTER_UNBALANCED_BRACKET"
cat > "$INCLUDE_AFTER_UNBALANCED_BRACKET/engine/include/irreden/blind_spot.hpp" <<'EOF'
int values[
#include <irreden/nonexistent.hpp>
int tail[2];
EOF
include_after_bracket_out=$(run_checker "$INCLUDE_AFTER_UNBALANCED_BRACKET")
include_after_bracket_rc=$?
assert_eq "1" "$include_after_bracket_rc" \
    "unresolved include after an unbalanced bracket exits 1"
assert_contains "$include_after_bracket_out" "blind_spot.hpp:2" \
    "unbalanced bracket does not hide the unresolved include"
assert_contains "$include_after_bracket_out" "irreden/nonexistent.hpp" \
    "unbalanced-bracket failure names the include"

INCLUDE_BASELINED="$TMPROOT/include-baselined"
make_fixture "$INCLUDE_BASELINED"
echo '#include <irreden/nonexistent.hpp>' \
    >> "$INCLUDE_BASELINED/engine/include/irreden/components_fixture.hpp"
echo 'engine/include/irreden/components_fixture.hpp:irreden/nonexistent.hpp' \
    > "$INCLUDE_BASELINED/cmake/include_resolution_baseline.txt"
include_baselined_out=$(run_checker "$INCLUDE_BASELINED")
include_baselined_rc=$?
assert_eq "0" "$include_baselined_rc" "baselined unresolved include exits 0"
assert_contains "$include_baselined_out" "1 unresolved include(s) baselined" \
    "baselined run reports its ratchet population"

INCLUDE_STALE="$TMPROOT/include-stale"
make_fixture "$INCLUDE_STALE"
echo 'engine/include/irreden/components_fixture.hpp:irreden/nonexistent.hpp' \
    > "$INCLUDE_STALE/cmake/include_resolution_baseline.txt"
include_stale_out=$(run_checker "$INCLUDE_STALE")
include_stale_rc=$?
assert_eq "0" "$include_stale_rc" "stale include baseline exits 0"
assert_contains "$include_stale_out" "Stale include-resolution baseline" \
    "stale include baseline explains the notice"
assert_contains "$include_stale_out" \
    "engine/include/irreden/components_fixture.hpp:irreden/nonexistent.hpp" \
    "stale include baseline names the line to delete"

INCLUDE_EMPTY="$TMPROOT/include-empty"
mkdir -p "$INCLUDE_EMPTY/cmake"
cp "$SCRIPT_DIR/cmake/ir_quality_tools.cmake" \
   "$SCRIPT_DIR/cmake/run_include_resolution_check.cmake" \
   "$INCLUDE_EMPTY/cmake/"
include_empty_out=$(run_include_checker "$INCLUDE_EMPTY")
include_empty_rc=$?
assert_eq "1" "$include_empty_rc" "zero-file include scan exits 1"
assert_contains "$include_empty_out" "scanned 0 files" \
    "zero-file include scan reports its empty scope"

assert_contains "$clean_out" "Commented-out-file check scanned" \
    "commented-out-file check runs on the CI path"
assert_contains "$clean_out" "0 fully commented, 0 baselined" \
    "clean fixture has no fully commented file"

# --- whole-file commented-out source ----------------------------------------
write_comment_lines() {
    local file="$1" marker="$2" count="$3" i
    mkdir -p "$(dirname "$file")"
    : > "$file"
    for ((i = 1; i <= count; i++)); do
        echo "$marker commented line $i" >> "$file"
    done
}

COMMENTED_CPP="$TMPROOT/commented-cpp"
make_fixture "$COMMENTED_CPP"
write_comment_lines "$COMMENTED_CPP/engine/include/irreden/dead.hpp" "//" 11
commented_cpp_out=$(run_checker "$COMMENTED_CPP")
commented_cpp_rc=$?
assert_eq "1" "$commented_cpp_rc" "11 //-only lines make the checker exit 1"
assert_contains "$commented_cpp_out" "engine/include/irreden/dead.hpp" \
    "commented-out C++ failure names the path"

COMMENTED_CMAKE="$TMPROOT/commented-cmake"
make_fixture "$COMMENTED_CMAKE"
write_comment_lines "$COMMENTED_CMAKE/fixture_tree/CMakeLists.txt" "#" 11
commented_cmake_out=$(run_checker "$COMMENTED_CMAKE")
commented_cmake_rc=$?
assert_eq "1" "$commented_cmake_rc" "11 #-only CMake lines make the checker exit 1"
assert_contains "$commented_cmake_out" "fixture_tree/CMakeLists.txt" \
    "commented-out CMake failure names the path"

COMMENTED_TEN="$TMPROOT/commented-ten"
make_fixture "$COMMENTED_TEN"
write_comment_lines "$COMMENTED_TEN/engine/include/irreden/ten.hpp" "//" 10
commented_ten_out=$(run_checker "$COMMENTED_TEN")
commented_ten_rc=$?
assert_eq "0" "$commented_ten_rc" "10 comment-only lines stay under the threshold"
assert_contains "$commented_ten_out" "0 fully commented" \
    "a 10-line comment file is not counted as an offender"

COMMENTED_LIVE="$TMPROOT/commented-live"
make_fixture "$COMMENTED_LIVE"
write_comment_lines "$COMMENTED_LIVE/engine/include/irreden/one_live.hpp" "//" 12
echo '#pragma once' >> "$COMMENTED_LIVE/engine/include/irreden/one_live.hpp"
{
    echo '/* block'
    for i in 1 2 3 4 5 6 7 8 9 10 11; do echo "// line $i"; done
    echo '*/'
} > "$COMMENTED_LIVE/engine/include/irreden/block.hpp"
commented_live_out=$(run_checker "$COMMENTED_LIVE")
commented_live_rc=$?
assert_eq "0" "$commented_live_rc" \
    "a live line or a block comment keeps a file out of the check"

COMMENTED_BASELINED="$TMPROOT/commented-baselined"
make_fixture "$COMMENTED_BASELINED"
write_comment_lines "$COMMENTED_BASELINED/engine/include/irreden/dead.hpp" "//" 11
echo 'engine/include/irreden/dead.hpp' \
    >> "$COMMENTED_BASELINED/cmake/commented_file_baseline.txt"
commented_baselined_out=$(run_checker "$COMMENTED_BASELINED")
commented_baselined_rc=$?
assert_eq "0" "$commented_baselined_rc" "a baselined offender exits 0"
assert_contains "$commented_baselined_out" "1 fully commented, 1 baselined" \
    "baselined offender is counted"

COMMENTED_STALE_GONE="$TMPROOT/commented-stale-gone"
make_fixture "$COMMENTED_STALE_GONE"
echo 'engine/include/irreden/gone.hpp' \
    >> "$COMMENTED_STALE_GONE/cmake/commented_file_baseline.txt"
commented_stale_gone_out=$(run_checker "$COMMENTED_STALE_GONE")
commented_stale_gone_rc=$?
assert_eq "0" "$commented_stale_gone_rc" "a baseline entry for a deleted file exits 0"
assert_contains "$commented_stale_gone_out" "engine/include/irreden/gone.hpp" \
    "stale deleted entry is named"
assert_contains "$commented_stale_gone_out" "stale baseline entry" \
    "stale deleted entry is called stale"

COMMENTED_STALE_LIVE="$TMPROOT/commented-stale-live"
make_fixture "$COMMENTED_STALE_LIVE"
echo 'engine/include/irreden/clean.hpp' \
    >> "$COMMENTED_STALE_LIVE/cmake/commented_file_baseline.txt"
commented_stale_live_out=$(run_checker "$COMMENTED_STALE_LIVE")
commented_stale_live_rc=$?
assert_eq "0" "$commented_stale_live_rc" "a baseline entry for a live file exits 0"
assert_contains "$commented_stale_live_out" "entirely comments" \
    "stale live entry explains itself"

COMMENTED_NO_BASELINE="$TMPROOT/commented-no-baseline"
make_fixture "$COMMENTED_NO_BASELINE"
rm "$COMMENTED_NO_BASELINE/cmake/commented_file_baseline.txt"
commented_no_baseline_out=$(run_checker "$COMMENTED_NO_BASELINE")
commented_no_baseline_rc=$?
assert_eq "1" "$commented_no_baseline_rc" "a missing baseline file exits 1"
assert_contains "$commented_no_baseline_out" "baseline not found" \
    "missing baseline explains itself"

assert_contains "$clean_out" "Common cross-domain include check scanned 2 file(s)" \
    "common cross-domain include check runs on the CI path and reports coverage"
assert_contains "$clean_out" "2 cross-domain prefab include(s) in 1 baselined file(s)" \
    "common check counts only real cross-domain includes, not common/ or commented ones"

# --- common/ must not gain a cross-domain prefab include --------------------
COMMON_NEW="$TMPROOT/common-new-offender"
make_fixture "$COMMON_NEW"
cat > "$COMMON_NEW/engine/prefabs/irreden/common/newcomer.hpp" <<'EOF'
#pragma once
#include <irreden/render/fixture_a.hpp>
EOF
common_new_out=$(run_checker "$COMMON_NEW")
common_new_rc=$?
assert_eq "1" "$common_new_rc" "a new cross-domain include in common/ makes the checker exit 1"
assert_contains "$common_new_out" "newcomer.hpp" "new-offender failure names the file"
assert_contains "$common_new_out" "not in the baseline" "new-offender failure says it is new"
assert_contains "$common_new_out" "irreden/render/fixture_a.hpp" "new-offender failure names the include"

COMMON_RAISED="$TMPROOT/common-raised-count"
make_fixture "$COMMON_RAISED"
mkdir -p "$COMMON_RAISED/engine/prefabs/irreden/audio"
printf '#pragma once\n' > "$COMMON_RAISED/engine/prefabs/irreden/audio/fixture_e.hpp"
echo '#include <irreden/audio/fixture_e.hpp>' \
    >> "$COMMON_RAISED/engine/prefabs/irreden/common/baselined.hpp"
common_raised_out=$(run_checker "$COMMON_RAISED")
common_raised_rc=$?
assert_eq "1" "$common_raised_rc" "a raised count in a baselined file makes the checker exit 1"
assert_contains "$common_raised_out" "baselined.hpp: 3" "raised-count failure names the file and count"
assert_contains "$common_raised_out" "baseline allows 2" "raised-count failure names the baseline"

COMMON_LOWERED="$TMPROOT/common-lowered-count"
make_fixture "$COMMON_LOWERED"
sed -i.bak '/fixture_b.hpp/d' "$COMMON_LOWERED/engine/prefabs/irreden/common/baselined.hpp"
rm -f "$COMMON_LOWERED/engine/prefabs/irreden/common/baselined.hpp.bak"
common_lowered_out=$(run_checker "$COMMON_LOWERED")
common_lowered_rc=$?
assert_eq "0" "$common_lowered_rc" "a lowered count in a baselined file still exits 0"

# <irreden/render/...> also spells engine-module headers; only a path that
# exists under engine/prefabs/irreden/<domain>/ is a prefab-domain edge.
COMMON_ENGINE_ONLY="$TMPROOT/common-engine-module-include"
make_fixture "$COMMON_ENGINE_ONLY"
printf '#pragma once\n' \
    > "$COMMON_ENGINE_ONLY/engine/render/include/irreden/render/engine_only.hpp"
echo '#include <irreden/render/engine_only.hpp>' \
    >> "$COMMON_ENGINE_ONLY/engine/prefabs/irreden/common/same_domain.hpp"
common_engine_only_out=$(run_checker "$COMMON_ENGINE_ONLY")
common_engine_only_rc=$?
assert_eq "0" "$common_engine_only_rc" \
    "a common/ include of a render path that exists only under engine/render/include exits 0"
assert_contains "$common_engine_only_out" \
    "2 cross-domain prefab include(s) in 1 baselined file(s); 1 include(s) outside engine/prefabs not counted" \
    "the engine-module include is seen and not counted"

COMMON_STALE="$TMPROOT/common-stale-entry"
make_fixture "$COMMON_STALE"
cat > "$COMMON_STALE/engine/prefabs/irreden/common/baselined.hpp" <<'EOF'
#pragma once
#include <irreden/common/same_domain.hpp>
EOF
common_stale_out=$(run_checker "$COMMON_STALE")
common_stale_rc=$?
assert_eq "0" "$common_stale_rc" "a baseline entry whose file no longer offends exits 0"
assert_contains "$common_stale_out" "stale baseline entry" "stale notice says stale"
assert_contains "$common_stale_out" "baselined.hpp" "stale notice names the entry"

# A second entry for one path would overwrite the first entry's count while
# both still pass the stale-entry pass, so the allowance changes silently.
COMMON_DUPLICATE="$TMPROOT/common-duplicate-entry"
make_fixture "$COMMON_DUPLICATE"
echo 'engine/prefabs/irreden/common/baselined.hpp 5' \
    >> "$COMMON_DUPLICATE/cmake/common_cross_domain_include_baseline.txt"
common_duplicate_out=$(run_checker "$COMMON_DUPLICATE")
common_duplicate_rc=$?
assert_eq "1" "$common_duplicate_rc" "a duplicate baseline path makes the checker exit 1"
assert_contains "$common_duplicate_out" "duplicate baseline entry" \
    "duplicate-entry failure says duplicate"
assert_contains "$common_duplicate_out" "common/baselined.hpp" \
    "duplicate-entry failure names the path"

COMMON_EMPTY="$TMPROOT/common-empty-scope"
make_fixture "$COMMON_EMPTY"
rm -f "$COMMON_EMPTY"/engine/prefabs/irreden/common/*.hpp
common_empty_out=$(run_checker "$COMMON_EMPTY")
common_empty_rc=$?
assert_eq "1" "$common_empty_rc" "a common/ scope with 0 files exits 1 (scope guard)"
assert_contains "$common_empty_out" "scanned 0 files" "empty-scope failure says it scanned nothing"

# --- tightening a line-list baseline keeps its comment lines, byte for byte --
# Each fixture list starts with one live row and one outgrown row. The live row
# stays in the first pass and leaves in the second, once its offender is gone.
assert_baseline_bytes() {
    local file="$1" expected="$2" label="$3"
    if printf '%s' "$expected" | cmp -s - "$file"; then
        ok "$label"
    else
        bad "$label"
        od -c "$file" | tail -8
    fi
}

LIST_HEADER='# first line; with [brackets], "quotes" and a $sign
# second line
'
check_list_tightening() {
    local name="$1" check="$2" baseline="$3" live_row="$4" stale_row="$5" remove_offender="$6"
    local root="$TMPROOT/tighten-$name"
    make_fixture "$root"
    write_comment_lines "$root/engine/include/irreden/dead.hpp" "//" 11
    echo '#include <irreden/nonexistent.hpp>' > "$root/engine/include/irreden/unresolved.hpp"
    printf '%s%s\n%s\n' "$LIST_HEADER" "$stale_row" "$live_row" > "$root/cmake/$baseline"
    git -C "$root" add -A
    cmake -DPROJECT_ROOT="$root" -DUPDATE_RATCHET_BASELINES=ON \
        -P "$root/cmake/$check" >/dev/null 2>&1
    assert_eq "0" "$?" "tightening $baseline exits 0"
    assert_baseline_bytes "$root/cmake/$baseline" "$LIST_HEADER$live_row"$'\n' \
        "tightening $baseline drops the outgrown row and nothing else"
    "$remove_offender" "$root"
    git -C "$root" add -A
    cmake -DPROJECT_ROOT="$root" -DUPDATE_RATCHET_BASELINES=ON \
        -P "$root/cmake/$check" >/dev/null 2>&1
    assert_eq "0" "$?" "emptying $baseline exits 0"
    assert_baseline_bytes "$root/cmake/$baseline" "$LIST_HEADER" \
        "an emptied $baseline is its comment lines, with no blank line after them"
}
remove_dead_file() { rm "$1/engine/include/irreden/dead.hpp"; }
remove_unresolved_include() { rm "$1/engine/include/irreden/unresolved.hpp"; }
remove_common_offender() { rm "$1/engine/prefabs/irreden/common/baselined.hpp"; }
check_list_tightening commented run_commented_file_check.cmake commented_file_baseline.txt \
    'engine/include/irreden/dead.hpp' 'engine/include/irreden/gone.hpp' remove_dead_file
check_list_tightening include run_include_resolution_check.cmake include_resolution_baseline.txt \
    'engine/include/irreden/unresolved.hpp:irreden/nonexistent.hpp' \
    'engine/include/irreden/gone.hpp:irreden/nonexistent.hpp' remove_unresolved_include
check_list_tightening common run_common_cross_domain_include_check.cmake \
    common_cross_domain_include_baseline.txt \
    'engine/prefabs/irreden/common/baselined.hpp 2' \
    'engine/prefabs/irreden/common/gone.hpp 1' remove_common_offender

# --- an undeclared component needs an explicit save decision ----------------
SAVE_MISSING_DECISION="$TMPROOT/save-missing-decision"
make_fixture "$SAVE_MISSING_DECISION"
echo 'struct C_FixtureOrphan {};' \
    >> "$SAVE_MISSING_DECISION/engine/include/irreden/components_fixture.hpp"
save_missing_decision_out=$(run_checker "$SAVE_MISSING_DECISION")
save_missing_decision_rc=$?
assert_eq "1" "$save_missing_decision_rc" \
    "component missing its save decision makes the checker exit 1"
assert_contains "$save_missing_decision_out" "C_FixtureOrphan" \
    "missing-decision failure names the component"
assert_contains "$save_missing_decision_out" "components_fixture.hpp" \
    "missing-decision failure names the declaring header"
assert_contains "$save_missing_decision_out" "missing decision" \
    "missing-decision failure explains the inventory omission"

# --- a decision without a tuple entry stays incomplete ----------------------
SAVE_MISSING_TUPLE="$TMPROOT/save-missing-tuple"
make_fixture "$SAVE_MISSING_TUPLE"
echo 'struct C_FixtureOrphan {};' \
    >> "$SAVE_MISSING_TUPLE/engine/include/irreden/components_fixture.hpp"
echo 'IR_SAVE_OPT_IN(IRComponents::C_FixtureOrphan, 1)' \
    >> "$SAVE_MISSING_TUPLE/engine/world/include/irreden/world/save_component_inventory.hpp"
save_missing_tuple_out=$(run_checker "$SAVE_MISSING_TUPLE")
save_missing_tuple_rc=$?
assert_eq "1" "$save_missing_tuple_rc" \
    "decided component missing its tuple entry makes the checker exit 1"
assert_contains "$save_missing_tuple_out" "C_FixtureOrphan" \
    "missing-tuple failure names the component"
assert_contains "$save_missing_tuple_out" "missing tuple entry" \
    "missing-tuple failure explains the incomplete inventory"
assert_absent "$save_missing_tuple_out" "missing decision" \
    "the decision-only fixture reaches the tuple-specific failure"

# --- a missing inventory anchor fails closed --------------------------------
SAVE_MISSING_ANCHOR="$TMPROOT/save-missing-anchor"
make_fixture "$SAVE_MISSING_ANCHOR"
rm "$SAVE_MISSING_ANCHOR/engine/world/include/irreden/world/save_component_inventory.hpp"
save_missing_anchor_out=$(run_checker "$SAVE_MISSING_ANCHOR")
save_missing_anchor_rc=$?
assert_eq "1" "$save_missing_anchor_rc" "missing save inventory exits 1"
assert_contains "$save_missing_anchor_out" "not found" \
    "missing save inventory anchor explains itself"

# --- inventory-only references are not consumers ---------------------------
SAVE_INVENTORY_ONLY="$TMPROOT/save-inventory-only"
make_fixture "$SAVE_INVENTORY_ONLY"
echo 'struct C_InventoryOnly {};' \
    >> "$SAVE_INVENTORY_ONLY/engine/include/irreden/components_fixture.hpp"
write_save_inventory "$SAVE_INVENTORY_ONLY" \
    C_FixtureSaved C_FixtureSkipped C_InventoryOnly
cat > "$SAVE_INVENTORY_ONLY/engine/src/comment_only.cpp" <<'EOF'
// C_InventoryOnly is not a consumer in a C++ comment.
/* C_InventoryOnly is not a consumer in a block comment either. */
EOF
cat > "$SAVE_INVENTORY_ONLY/engine/src/comment_only.lua" <<'EOF'
-- C_InventoryOnly is not a consumer in a Lua comment.
--[[ C_InventoryOnly is not a consumer in a Lua block comment either. ]]
EOF
save_inventory_only_out=$(run_checker "$SAVE_INVENTORY_ONLY")
save_inventory_only_rc=$?
assert_eq "1" "$save_inventory_only_rc" \
    "component referenced only by the inventory exits 1"
assert_contains "$save_inventory_only_out" "C_InventoryOnly: no tracked C++ or Lua consumer" \
    "inventory-only failure names the consumerless component"

# --- generated Lua and serializer surfaces are excluded --------------------
SAVE_EXCLUDED_SURFACES="$TMPROOT/save-excluded-surfaces"
make_fixture "$SAVE_EXCLUDED_SURFACES"
echo 'struct C_ExcludedSurfaces {};' \
    >> "$SAVE_EXCLUDED_SURFACES/engine/include/irreden/components_fixture.hpp"
write_save_inventory "$SAVE_EXCLUDED_SURFACES" \
    C_FixtureSaved C_FixtureSkipped C_ExcludedSurfaces
cat > "$SAVE_EXCLUDED_SURFACES/engine/include/irreden/generated_lua.hpp" <<'EOF'
void bind(IRComponents::C_ExcludedSurfaces &);
EOF
cat > "$SAVE_EXCLUDED_SURFACES/engine/include/irreden/save_serializers_fixture.hpp" <<'EOF'
void save(IRComponents::C_ExcludedSurfaces &);
EOF
save_excluded_surfaces_out=$(run_checker "$SAVE_EXCLUDED_SURFACES")
save_excluded_surfaces_rc=$?
assert_eq "1" "$save_excluded_surfaces_rc" \
    "component used only by generated Lua and serializer surfaces exits 1"
assert_contains "$save_excluded_surfaces_out" "C_ExcludedSurfaces: no tracked C++ or Lua consumer" \
    "excluded-surface failure names the consumerless component"

# --- declaration whitespace does not become consumer evidence ---------------
SAVE_ALLMAN_DECLARATION="$TMPROOT/save-allman-declaration"
make_fixture "$SAVE_ALLMAN_DECLARATION"
cat >> "$SAVE_ALLMAN_DECLARATION/engine/include/irreden/components_fixture.hpp" <<'EOF'
struct C_AllmanDeclaration
{
};
EOF
write_save_inventory "$SAVE_ALLMAN_DECLARATION" \
    C_FixtureSaved C_FixtureSkipped C_AllmanDeclaration
save_allman_declaration_out=$(run_checker "$SAVE_ALLMAN_DECLARATION")
save_allman_declaration_rc=$?
assert_eq "1" "$save_allman_declaration_rc" \
    "component with its opening brace on the next line exits 1"
assert_contains "$save_allman_declaration_out" \
    "C_AllmanDeclaration: no tracked C++ or Lua consumer" \
    "next-line declaration failure names the consumerless component"

# --- template specializations remain part of the declaration surface --------
SAVE_TEMPLATE_SPECIALIZATION="$TMPROOT/save-template-specialization"
make_fixture "$SAVE_TEMPLATE_SPECIALIZATION"
cat >> "$SAVE_TEMPLATE_SPECIALIZATION/engine/include/irreden/components_fixture.hpp" <<'EOF'
template <typename T>
struct C_TemplateSpecialization {};
template <>
struct C_TemplateSpecialization<int> {};
EOF
write_save_inventory "$SAVE_TEMPLATE_SPECIALIZATION" \
    C_FixtureSaved C_FixtureSkipped C_TemplateSpecialization
save_template_specialization_out=$(run_checker "$SAVE_TEMPLATE_SPECIALIZATION")
save_template_specialization_rc=$?
assert_eq "1" "$save_template_specialization_rc" \
    "component mentioned only by its template specialization exits 1"
assert_contains "$save_template_specialization_out" \
    "C_TemplateSpecialization: no tracked C++ or Lua consumer" \
    "template-specialization failure names the consumerless component"

# --- out-of-line special-member definitions are declaration surfaces --------
SAVE_OUT_OF_LINE_SPECIAL_MEMBERS="$TMPROOT/save-out-of-line-special-members"
make_fixture "$SAVE_OUT_OF_LINE_SPECIAL_MEMBERS"
cat >> "$SAVE_OUT_OF_LINE_SPECIAL_MEMBERS/engine/include/irreden/components_fixture.hpp" <<'EOF'
struct C_OutOfLineSpecialMembers {
    C_OutOfLineSpecialMembers();
    ~C_OutOfLineSpecialMembers();
};
EOF
cat >> "$SAVE_OUT_OF_LINE_SPECIAL_MEMBERS/engine/src/components_fixture.cpp" <<'EOF'
IRComponents::C_OutOfLineSpecialMembers::C_OutOfLineSpecialMembers() = default;
IRComponents::C_OutOfLineSpecialMembers::~C_OutOfLineSpecialMembers() = default;
EOF
write_save_inventory "$SAVE_OUT_OF_LINE_SPECIAL_MEMBERS" \
    C_FixtureSaved C_FixtureSkipped C_OutOfLineSpecialMembers
save_out_of_line_special_members_out=$(run_checker "$SAVE_OUT_OF_LINE_SPECIAL_MEMBERS")
save_out_of_line_special_members_rc=$?
assert_eq "1" "$save_out_of_line_special_members_rc" \
    "component mentioned only by out-of-line special members exits 1"
assert_contains "$save_out_of_line_special_members_out" \
    "C_OutOfLineSpecialMembers: no tracked C++ or Lua consumer" \
    "out-of-line special-member failure names the consumerless component"

# --- a later same-header use survives declaration stripping ----------------
SAVE_SAME_HEADER_USE="$TMPROOT/save-same-header-use"
make_fixture "$SAVE_SAME_HEADER_USE"
cat >> "$SAVE_SAME_HEADER_USE/engine/include/irreden/components_fixture.hpp" <<'EOF'
struct C_SameHeaderUse;
struct C_SameHeaderUse {
    C_SameHeaderUse() = default;
};
inline void consumeSameHeader(C_SameHeaderUse &) {}
EOF
write_save_inventory "$SAVE_SAME_HEADER_USE" \
    C_FixtureSaved C_FixtureSkipped C_SameHeaderUse
save_same_header_use_out=$(run_checker "$SAVE_SAME_HEADER_USE")
save_same_header_use_rc=$?
assert_eq "0" "$save_same_header_use_rc" \
    "component used later in its declaring header exits 0"

# --- a reasoned baseline admits a current consumerless component ------------
SAVE_ALLOWLISTED="$TMPROOT/save-allowlisted"
make_fixture "$SAVE_ALLOWLISTED"
echo 'struct C_Allowlisted {};' \
    >> "$SAVE_ALLOWLISTED/engine/include/irreden/components_fixture.hpp"
write_save_inventory "$SAVE_ALLOWLISTED" \
    C_FixtureSaved C_FixtureSkipped C_Allowlisted
write_consumer_allowlist "$SAVE_ALLOWLISTED" C_FixtureSkipped C_Allowlisted
save_allowlisted_out=$(run_checker "$SAVE_ALLOWLISTED")
save_allowlisted_rc=$?
assert_eq "0" "$save_allowlisted_rc" \
    "reasoned baseline entry for a consumerless component exits 0"

# --- an entry the code has outgrown is a notice, not a failure ---------------
tighten_consumer_list() {
    git -C "$1" add -A
    cmake -DPROJECT_ROOT="$1" -DUPDATE_RATCHET_BASELINES=ON \
        -P "$1/cmake/run_save_inventory_population_check.cmake" 2>&1
}

SAVE_STALE_CONSUMER="$TMPROOT/save-stale-consumer"
make_fixture "$SAVE_STALE_CONSUMER"
echo 'void consumeSkipped(IRComponents::C_FixtureSkipped &);' \
    >> "$SAVE_STALE_CONSUMER/engine/src/components_fixture.cpp"
save_stale_consumer_out=$(run_checker "$SAVE_STALE_CONSUMER")
save_stale_consumer_rc=$?
assert_eq "0" "$save_stale_consumer_rc" \
    "baseline entry whose component gains a consumer exits 0"
assert_contains "$save_stale_consumer_out" \
    "C_FixtureSkipped: stale consumerless baseline entry; component now has a consumer" \
    "stale-consumer notice names the component and says a consumer appeared"

SAVE_STALE_DELETED="$TMPROOT/save-stale-deleted"
make_fixture "$SAVE_STALE_DELETED"
sed -i.bak '/C_FixtureSkipped/d' \
    "$SAVE_STALE_DELETED/engine/include/irreden/components_fixture.hpp"
rm "$SAVE_STALE_DELETED/engine/include/irreden/components_fixture.hpp.bak"
write_save_inventory "$SAVE_STALE_DELETED" C_FixtureSaved
save_stale_deleted_out=$(run_checker "$SAVE_STALE_DELETED")
save_stale_deleted_rc=$?
assert_eq "0" "$save_stale_deleted_rc" \
    "baseline entry whose component is deleted exits 0"
assert_contains "$save_stale_deleted_out" \
    "C_FixtureSkipped: stale consumerless baseline entry; component was deleted" \
    "stale-deletion notice names the component and says it was deleted"

# An outgrown entry does not hide a component that lost its consumer.
SAVE_STALE_AND_NEW="$TMPROOT/save-stale-and-new"
make_fixture "$SAVE_STALE_AND_NEW"
echo 'void consumeSkipped(IRComponents::C_FixtureSkipped &);' \
    > "$SAVE_STALE_AND_NEW/engine/src/components_fixture.cpp"
save_stale_and_new_list=$(cat "$SAVE_STALE_AND_NEW/cmake/save_inventory_consumer_allowlist.cmake")
save_stale_and_new_out=$(run_checker "$SAVE_STALE_AND_NEW")
save_stale_and_new_rc=$?
assert_eq "1" "$save_stale_and_new_rc" \
    "an unlisted consumerless component beside an outgrown entry exits 1"
assert_contains "$save_stale_and_new_out" "C_FixtureSaved: no tracked C++ or Lua consumer" \
    "the unlisted component is named beside an outgrown entry"
tighten_consumer_list "$SAVE_STALE_AND_NEW" >/dev/null
assert_eq "1" "$?" "tightening a failing tree exits 1"
assert_eq "$save_stale_and_new_list" \
    "$(cat "$SAVE_STALE_AND_NEW/cmake/save_inventory_consumer_allowlist.cmake")" \
    "tightening a failing tree leaves the list alone"

# Two adjacent outgrown entries go; every other byte stays.
SAVE_TIGHTEN="$TMPROOT/save-tighten"
make_fixture "$SAVE_TIGHTEN"
echo 'struct C_Kept {};' >> "$SAVE_TIGHTEN/engine/include/irreden/components_fixture.hpp"
write_save_inventory "$SAVE_TIGHTEN" C_FixtureSaved C_FixtureSkipped C_Kept
echo 'void consumeSkipped(IRComponents::C_FixtureSkipped &);' \
    >> "$SAVE_TIGHTEN/engine/src/components_fixture.cpp"
write_tighten_list() {
    {
        echo '# header; with [brackets], "quotes" and a $sign'
        echo 'set(IR_SAVE_INVENTORY_CONSUMER_ALLOWLIST'
        for row in "$@"; do echo "$row"; done
        echo ')'
        printf '# no newline at the end'
    } > "$SAVE_TIGHTEN/cmake/save_inventory_consumer_allowlist.cmake"
}
KEPT_ROW='    "C_Kept|Kept (see C_FixtureSkipped)" # kept; "C_Deleted|gone"'
write_tighten_list "$KEPT_ROW"
cp "$SAVE_TIGHTEN/cmake/save_inventory_consumer_allowlist.cmake" "$TMPROOT/tighten-expected"
write_tighten_list '    "C_Deleted|gone"' \
    '    "C_FixtureSkipped|has a consumer" # inline; [reason] with a "quote"' "$KEPT_ROW"
tighten_consumer_list "$SAVE_TIGHTEN" >/dev/null
assert_eq "0" "$?" "tightening an improved tree exits 0"
if cmp -s "$TMPROOT/tighten-expected" \
    "$SAVE_TIGHTEN/cmake/save_inventory_consumer_allowlist.cmake"; then
    ok "tightening deletes the outgrown lines and nothing else"
else
    bad "tightening deletes the outgrown lines and nothing else"
fi

# The last entry can go too: the emptied list still parses.
echo 'void consumeKept(IRComponents::C_Kept &);' \
    >> "$SAVE_TIGHTEN/engine/src/components_fixture.cpp"
tighten_consumer_list "$SAVE_TIGHTEN" >/dev/null
assert_absent "$(cat "$SAVE_TIGHTEN/cmake/save_inventory_consumer_allowlist.cmake")" \
    '"C_Kept|' "tightening deletes the last entry"
save_emptied_out=$(run_checker "$SAVE_TIGHTEN")
assert_eq "0" "$?" "an emptied consumer list still passes"
assert_contains "$save_emptied_out" "and 0 in the consumerless baseline" \
    "an emptied consumer list is still read"

SAVE_SHARED_LINE="$TMPROOT/save-shared-line"
make_fixture "$SAVE_SHARED_LINE"
echo 'set(IR_SAVE_INVENTORY_CONSUMER_ALLOWLIST "C_FixtureSkipped|kept" "C_Deleted|gone")' \
    > "$SAVE_SHARED_LINE/cmake/save_inventory_consumer_allowlist.cmake"
save_shared_line_out=$(run_checker "$SAVE_SHARED_LINE")
assert_eq "1" "$?" "an entry that shares its line fails the check, before it can land"
assert_contains "$save_shared_line_out" "entry for C_FixtureSkipped is not a" \
    "the shared-line failure names the component"

SAVE_NO_LIST="$TMPROOT/save-no-list"
make_fixture "$SAVE_NO_LIST"
echo '# set(IR_SAVE_INVENTORY_CONSUMER_ALLOWLIST)' \
    > "$SAVE_NO_LIST/cmake/save_inventory_consumer_allowlist.cmake"
save_no_list_out=$(run_checker "$SAVE_NO_LIST")
assert_eq "1" "$?" "a consumer list file that sets no list exits 1"
assert_contains "$save_no_list_out" "must set" "the missing list explains itself"

# --- malformed, duplicate, and reasonless baselines fail closed ------------
SAVE_DUPLICATE_BASELINE="$TMPROOT/save-duplicate-baseline"
make_fixture "$SAVE_DUPLICATE_BASELINE"
write_consumer_allowlist "$SAVE_DUPLICATE_BASELINE" \
    C_FixtureSkipped C_FixtureSkipped
save_duplicate_baseline_out=$(run_checker "$SAVE_DUPLICATE_BASELINE")
save_duplicate_baseline_rc=$?
assert_eq "1" "$save_duplicate_baseline_rc" "duplicate baseline entry exits 1"
assert_contains "$save_duplicate_baseline_out" "duplicate baseline entry for" \
    "duplicate baseline failure explains itself"
assert_contains "$save_duplicate_baseline_out" "C_FixtureSkipped" \
    "duplicate baseline failure names the component"

SAVE_REASONLESS_BASELINE="$TMPROOT/save-reasonless-baseline"
make_fixture "$SAVE_REASONLESS_BASELINE"
cat > "$SAVE_REASONLESS_BASELINE/cmake/save_inventory_consumer_allowlist.cmake" <<'EOF'
set(IR_SAVE_INVENTORY_CONSUMER_ALLOWLIST "C_FixtureSkipped|")
EOF
save_reasonless_baseline_out=$(run_checker "$SAVE_REASONLESS_BASELINE")
save_reasonless_baseline_rc=$?
assert_eq "1" "$save_reasonless_baseline_rc" "reasonless baseline entry exits 1"
assert_contains "$save_reasonless_baseline_out" "malformed or reasonless baseline entry" \
    "reasonless baseline failure explains itself"

SAVE_MALFORMED_BASELINE="$TMPROOT/save-malformed-baseline"
make_fixture "$SAVE_MALFORMED_BASELINE"
cat > "$SAVE_MALFORMED_BASELINE/cmake/save_inventory_consumer_allowlist.cmake" <<'EOF'
set(IR_SAVE_INVENTORY_CONSUMER_ALLOWLIST "not-a-component")
EOF
save_malformed_baseline_out=$(run_checker "$SAVE_MALFORMED_BASELINE")
save_malformed_baseline_rc=$?
assert_eq "1" "$save_malformed_baseline_rc" "malformed baseline entry exits 1"
assert_contains "$save_malformed_baseline_out" "malformed or reasonless baseline entry" \
    "malformed baseline failure explains itself"

# --- an unregistered Metal kernel fails -------------------------------------
METAL_DIRTY="$TMPROOT/metal-dirty"
make_fixture "$METAL_DIRTY"
echo '// unregistered fixture kernel' \
    > "$METAL_DIRTY/engine/render/src/shaders/metal/c_unregistered_kernel.metal"
metal_out=$(run_checker "$METAL_DIRTY")
metal_rc=$?
assert_eq "1" "$metal_rc" "unregistered Metal kernel makes the checker exit 1"
assert_contains "$metal_out" "c_unregistered_kernel" \
    "failure names the unregistered kernel"
assert_absent "$metal_out" "c_fixture_kernel" \
    "registered kernel is not flagged as missing"

# --- a generated kernel has no Metal file, and still needs a registry entry --
# $2... are the names of the manifest's generated programs: Metal programs with
# no file under metal/, which the registry check must still require.
write_generated_manifest() {
    local root="$1" name rows=""
    shift
    for name in "$@"; do
        rows="${rows:+$rows, }{\"name\": \"$name\", \"stages\": [{\"glsl\": \"$name.glsl\", \"args\": []}]}"
    done
    echo "{\"programs\": [$rows]}" > "$root/engine/render/src/shaders/generated_metal.json"
}

GENERATED_DIRTY="$TMPROOT/generated-dirty"
make_fixture "$GENERATED_DIRTY"
write_generated_manifest "$GENERATED_DIRTY" "c_generated_kernel"
generated_out=$(run_checker "$GENERATED_DIRTY")
generated_rc=$?
assert_eq "1" "$generated_rc" "unregistered generated kernel makes the checker exit 1"
assert_contains "$generated_out" "c_generated_kernel" \
    "failure names the unregistered generated kernel"

GENERATED_CLEAN="$TMPROOT/generated-clean"
make_fixture "$GENERATED_CLEAN"
write_generated_manifest "$GENERATED_CLEAN" "c_generated_kernel" "fixture_raster"
write_pipeline_cpp "$GENERATED_CLEAN" "c_fixture_kernel c_generated_kernel" "c_fixture_kernel"
generated_clean_out=$(run_checker "$GENERATED_CLEAN")
generated_clean_rc=$?
assert_eq "0" "$generated_clean_rc" "registered generated kernel exits 0"
assert_contains "$generated_clean_out" "Metal kernel registry check scanned 2 compute kernel(s)" \
    "the generated kernel is counted and the generated raster program is not"

GENERATED_NO_MANIFEST="$TMPROOT/generated-no-manifest"
make_fixture "$GENERATED_NO_MANIFEST"
rm "$GENERATED_NO_MANIFEST/engine/render/src/shaders/generated_metal.json"
no_manifest_out=$(run_checker "$GENERATED_NO_MANIFEST")
no_manifest_rc=$?
assert_eq "1" "$no_manifest_rc" "a missing generated-program manifest exits 1"
assert_contains "$no_manifest_out" "generated_metal.json" \
    "the missing manifest is named"

# --- a line-commented (//) registry entry reads as absent, not present -------
# A kernel absent from threadgroupSizeForFunctionName silently falls through to
# the MTL::Size(1, 1, 1) fallback -- no assert, no log, no build error -- so a
# commented-out entry must fail exactly like an omitted one.
REGISTRY_COMMENTED="$TMPROOT/registry-commented"
make_fixture "$REGISTRY_COMMENTED"
echo '// registry-commented fixture kernel' \
    > "$REGISTRY_COMMENTED/engine/render/src/shaders/metal/c_registry_commented.metal"
write_pipeline_cpp "$REGISTRY_COMMENTED" "c_fixture_kernel" "c_fixture_kernel" "" "" \
    "c_registry_commented"
registry_commented_out=$(run_checker "$REGISTRY_COMMENTED")
registry_commented_rc=$?
assert_eq "1" "$registry_commented_rc" "line-commented-out registry entry exits 1"
assert_contains "$registry_commented_out" "c_registry_commented" \
    "failure names the kernel whose registry entry was commented out"
assert_contains "$registry_commented_out" "no entry in" \
    "a commented-out registry entry is reported as absent, not present"

# --- hand-written pi conversions fail outside engine/math -------------------
# One planted spelling per arm, on line 2 of its own file.
run_pi_checker() {
    local root="$1"
    cmake -DPROJECT_ROOT="$root" -P "$root/cmake/run_pi_conversion_check.cmake" 2>&1
}

pi_scan_count() {
    printf '%s\n' "$1" | sed -n 's/.*Pi-conversion check scanned \([0-9][0-9]*\) first-party.*/\1/p'
}
PI_CLEAN_COUNT=$(pi_scan_count "$clean_out")
if [[ "${PI_CLEAN_COUNT:-0}" -gt 0 ]]; then
    ok "pi-conversion check runs on the CI path and reports its coverage"
else
    bad "pi-conversion check runs on the CI path and reports its coverage"
fi

PI_SPELLINGS=(
    'float a = d * IRMath::kPi / 180.0f;'
    'float a = d * (kPi / 180);'
    'float a = r * 180.f / IRMath::kPi;'
    'float a = 180 / kPi;'
    'float a = std::numbers::pi_v<float>;'
    'double a = std::numbers::pi;'
    'float a = static_cast<float>(M_PI);'
    'float a = M_PI_2;'
    'float a = M_PI_4;'
    'constexpr float kDegreesPerRadian = 57.2958f;'
    'float a = 3.14159265f;'
    'float a = 6.28318530718f;'
    'float a = -1.57079633f;'
    'float a = 1.5708000f;'
    'float a = 0.785398163f;'
    'float a = .785398f;'
    'float a = x; /* note */ float b = 3.141593f; // tail'
    'const char *s = "/*"; float a = 3.14159f;'
)
PI_DIRTY="$TMPROOT/pi-dirty"
make_fixture "$PI_DIRTY"
for spelling in "${PI_SPELLINGS[@]}"; do
    printf '#pragma once\n%s\n' "$spelling" \
        > "$PI_DIRTY/engine/include/irreden/pi_fixture.hpp"
    pi_out=$(run_pi_checker "$PI_DIRTY")
    pi_rc=$?
    assert_eq "1" "$pi_rc" "pi spelling exits 1: $spelling"
    assert_contains "$pi_out" "engine/include/irreden/pi_fixture.hpp:2:" \
        "pi failure names its file and line: $spelling"
done

PI_MATH_HOME="$TMPROOT/pi-math-home"
make_fixture "$PI_MATH_HOME"
mkdir -p "$PI_MATH_HOME/engine/math/include/irreden"
printf '%s\n' "${PI_SPELLINGS[@]}" \
    > "$PI_MATH_HOME/engine/math/include/irreden/pi_fixture.hpp"
pi_home_out=$(run_checker "$PI_MATH_HOME")
pi_home_rc=$?
assert_eq "0" "$pi_home_rc" "the same spellings inside engine/math exit 0"
assert_eq "$PI_CLEAN_COUNT" "$(pi_scan_count "$pi_home_out")" \
    "engine/math is outside the pi scan"

# The CI entry point must fail too, and creations are in scope.
PI_CREATION="$TMPROOT/pi-creation"
make_fixture "$PI_CREATION"
mkdir -p "$PI_CREATION/creations/demo"
printf 'float a = 3.14159265f;\n' > "$PI_CREATION/creations/demo/main.mm"
pi_creation_out=$(run_checker "$PI_CREATION")
pi_creation_rc=$?
assert_eq "1" "$pi_creation_rc" "standalone checker fails on a creation's pi literal"
assert_contains "$pi_creation_out" "creations/demo/main.mm:1:" \
    "creation failure names its file and line"

# clang-format can wrap a division on either side of the operator.
PI_WRAPPED="$TMPROOT/pi-wrapped"
make_fixture "$PI_WRAPPED"
cat > "$PI_WRAPPED/engine/include/irreden/pi_fixture.hpp" <<'EOF'
float a = d * IRMath::kPi /
          180.0f;
float b = r * 180.0f
          / IRMath::kPi;
EOF
pi_wrapped_out=$(run_pi_checker "$PI_WRAPPED")
pi_wrapped_rc=$?
assert_eq "1" "$pi_wrapped_rc" "wrapped divisions exit 1"
assert_contains "$pi_wrapped_out" "pi_fixture.hpp:2:" "trailing-operator wrap is reported"
assert_contains "$pi_wrapped_out" "pi_fixture.hpp:4:" "leading-operator wrap is reported"

PI_SPLIT="$TMPROOT/pi-split"
make_fixture "$PI_SPLIT"
cat > "$PI_SPLIT/engine/include/irreden/pi_fixture.hpp" <<'EOF'
float a = d * IRMath::kPi
          /
          180.0f;
EOF
pi_split_out=$(run_pi_checker "$PI_SPLIT")
pi_split_rc=$?
assert_eq "1" "$pi_split_rc" "a division split over three lines exits 1"
assert_contains "$pi_split_out" "pi_fixture.hpp:3:" \
    "a three-line division is reported where it completes"

PI_MACRO="$TMPROOT/pi-macro"
make_fixture "$PI_MACRO"
cat > "$PI_MACRO/engine/include/irreden/pi_fixture.hpp" <<'EOF'
#define TO_RADIANS(x) ((x) * IRMath::kPi \
    / \
    180.0f)
float a = TO_RADIANS(d);
EOF
pi_macro_out=$(run_pi_checker "$PI_MACRO")
pi_macro_rc=$?
assert_eq "1" "$pi_macro_rc" "a division in a spliced macro exits 1"
assert_contains "$pi_macro_out" "pi_fixture.hpp:3:" \
    "a spliced macro division is reported where it completes"

PI_RAW_TAIL="$TMPROOT/pi-raw-tail"
make_fixture "$PI_RAW_TAIL"
cat > "$PI_RAW_TAIL/engine/include/irreden/pi_fixture.hpp" <<'EOF'
const char *help = R"doc(
  turns by 3.14159265 ")" here
)doc"; float a = 3.14159265f;
EOF
pi_raw_tail_out=$(run_pi_checker "$PI_RAW_TAIL")
pi_raw_tail_rc=$?
assert_eq "1" "$pi_raw_tail_rc" "code after a closed raw string is scanned"
assert_contains "$pi_raw_tail_out" "pi_fixture.hpp:3:" \
    "a literal after a raw string's terminator is reported"
assert_absent "$pi_raw_tail_out" "pi_fixture.hpp:2:" \
    "raw string contents are not reported"

PI_QUIET="$TMPROOT/pi-quiet"
make_fixture "$PI_QUIET"
cat > "$PI_QUIET/engine/include/irreden/pi_fixture.hpp" <<'EOF'
// float a = 3.14159265f;
/* float a = d * kPi / 180.0f;
   std::numbers::pi_v<float> */
const char *s = "kPi / 180 is 3.14159265";
float yaw = 0.7854f;
float a = 13.14159f;
float half = IRMath::kPi / 2.0f;
float turn = IRMath::radians(180.0f) + kPi * 1800.0f;
float spin = kPi;
float rate = 180.0f / turns;
const char *help = R"(
  kPi / 180 is 3.14159265
)";
const char *more = u8R"x(std::numbers::pi_v)" 6.2831853)x";
#define SPIN IRMath::kPi \
    // spliced comment ends the directive
/ 180.0f;
EOF
pi_quiet_out=$(run_pi_checker "$PI_QUIET")
pi_quiet_rc=$?
assert_eq "0" "$pi_quiet_rc" "comments, strings, and near-misses exit 0"

PI_EMPTY="$TMPROOT/pi-empty"
mkdir -p "$PI_EMPTY/cmake"
cp "$SCRIPT_DIR/cmake/ir_quality_tools.cmake" \
   "$SCRIPT_DIR/cmake/run_pi_conversion_check.cmake" \
   "$PI_EMPTY/cmake/"
pi_empty_out=$(run_pi_checker "$PI_EMPTY")
pi_empty_rc=$?
assert_eq "1" "$pi_empty_rc" "zero-file pi scan exits 1"
assert_contains "$pi_empty_out" "scanned 0 files" "zero-file pi scan reports its empty scope"

# --- a block-commented (/* */) registry entry reads as absent, not present ---
REGISTRY_COMMENTED_BLOCK="$TMPROOT/registry-commented-block"
make_fixture "$REGISTRY_COMMENTED_BLOCK"
echo '// registry-commented-block fixture kernel' \
    > "$REGISTRY_COMMENTED_BLOCK/engine/render/src/shaders/metal/c_registry_commented_block.metal"
write_pipeline_cpp "$REGISTRY_COMMENTED_BLOCK" "c_fixture_kernel" "c_fixture_kernel" "" "" "" \
    "c_registry_commented_block"
registry_commented_block_out=$(run_checker "$REGISTRY_COMMENTED_BLOCK")
registry_commented_block_rc=$?
assert_eq "1" "$registry_commented_block_rc" "block-commented-out registry entry exits 1"
assert_contains "$registry_commented_block_out" "c_registry_commented_block" \
    "failure names the kernel whose registry entry was block-commented out"
assert_contains "$registry_commented_block_out" "no entry in" \
    "a block-commented registry entry is reported as absent, not present"

# --- a MULTI-LINE block-commented registry entry reads as absent -------------
# The real registry's entries are multi-line `if` conditions
# (metal_pipeline.cpp), so disabling one wraps the block comment across
# several lines -- the shape write_pipeline_cpp's per-name single-line echo
# can't express, hence the direct fixture write. A same-line-only strip reads
# every interior line as still live.
REGISTRY_COMMENTED_BLOCK_MULTILINE="$TMPROOT/registry-commented-block-multiline"
make_fixture "$REGISTRY_COMMENTED_BLOCK_MULTILINE"
echo '// registry-commented-block-multiline fixture kernel' \
    > "$REGISTRY_COMMENTED_BLOCK_MULTILINE/engine/render/src/shaders/metal/c_registry_commented_multiline.metal"
cat > "$REGISTRY_COMMENTED_BLOCK_MULTILINE/engine/render/src/metal/metal_pipeline.cpp" <<'EOF'
namespace IRRender {
namespace {

MTL::Size threadgroupSizeForFunctionName(const std::string &functionName) {
    if (functionName == "c_fixture_kernel") {
        return MTL::Size(16, 16, 1);
    }
    /* if (functionName == "c_registry_commented_multiline") {
        return MTL::Size(16, 16, 1);
    } */
    return MTL::Size(1, 1, 1);
}

bool functionUsesImageAtomicScratch(const std::string &functionName) {
    return false
           || functionName == "c_fixture_kernel"
        ;
}

}  // namespace
}  // namespace IRRender
EOF
registry_commented_block_multiline_out=$(run_checker "$REGISTRY_COMMENTED_BLOCK_MULTILINE")
registry_commented_block_multiline_rc=$?
assert_eq "1" "$registry_commented_block_multiline_rc" \
    "multi-line block-commented-out registry entry exits 1"
assert_contains "$registry_commented_block_multiline_out" "c_registry_commented_multiline" \
    "failure names the kernel whose registry entry was multi-line block-commented out"
assert_contains "$registry_commented_block_multiline_out" "no entry in" \
    "a multi-line block-commented registry entry is reported as absent, not present"

# --- a registry entry inside a preprocessor conditional reads as absent -----
# threadgroupSizeForFunctionName is scanned as source text with no
# preprocessor, so it cannot evaluate which #if/#ifdef/#ifndef branch the
# build takes -- an entry that exists only inside one may never reach the
# compiled binary. It must fail exactly like an omitted entry, the same
# "read as absent" contract established for comments. Direct
# fixture write, not write_pipeline_cpp, since that helper has no conditional
# shape.
REGISTRY_CONDITIONAL="$TMPROOT/registry-conditional"
make_fixture "$REGISTRY_CONDITIONAL"
echo '// registry-conditional fixture kernel' \
    > "$REGISTRY_CONDITIONAL/engine/render/src/shaders/metal/c_registry_conditional.metal"
cat > "$REGISTRY_CONDITIONAL/engine/render/src/metal/metal_pipeline.cpp" <<'EOF'
namespace IRRender {
namespace {

MTL::Size threadgroupSizeForFunctionName(const std::string &functionName) {
    if (functionName == "c_fixture_kernel") {
        return MTL::Size(16, 16, 1);
    }
#if 0
    if (functionName == "c_registry_conditional") {
        return MTL::Size(16, 16, 1);
    }
#endif
    return MTL::Size(1, 1, 1);
}

bool functionUsesImageAtomicScratch(const std::string &functionName) {
    return false
           || functionName == "c_fixture_kernel"
        ;
}

}  // namespace
}  // namespace IRRender
EOF
registry_conditional_out=$(run_checker "$REGISTRY_CONDITIONAL")
registry_conditional_rc=$?
assert_eq "1" "$registry_conditional_rc" \
    "registry entry inside a preprocessor conditional exits 1"
assert_contains "$registry_conditional_out" "c_registry_conditional" \
    "failure names the kernel whose registry entry is inside a conditional"
assert_contains "$registry_conditional_out" "no entry in" \
    "a conditional registry entry is reported as absent, not present"

# --- the same reads as absent under #ifdef/#ifndef, not just #if -----------
# Both .cmake checkers' doc comments claim symmetry across all three
# preprocessor-conditional spellings (#if/#ifdef/#ifndef); this pins the
# #ifdef spelling on the registry checker. The underlying regex is
# `^[ \t]*#[ \t]*(if|ifdef|ifndef)([ \t(]|$)`, shared verbatim by the
# scratch-consumer checker, so one arm covers both.
REGISTRY_CONDITIONAL_IFDEF="$TMPROOT/registry-conditional-ifdef"
make_fixture "$REGISTRY_CONDITIONAL_IFDEF"
echo '// registry-conditional-ifdef fixture kernel' \
    > "$REGISTRY_CONDITIONAL_IFDEF/engine/render/src/shaders/metal/c_registry_conditional_ifdef.metal"
cat > "$REGISTRY_CONDITIONAL_IFDEF/engine/render/src/metal/metal_pipeline.cpp" <<'EOF'
namespace IRRender {
namespace {

MTL::Size threadgroupSizeForFunctionName(const std::string &functionName) {
    if (functionName == "c_fixture_kernel") {
        return MTL::Size(16, 16, 1);
    }
#ifdef IR_OLD_METAL_PATH
    if (functionName == "c_registry_conditional_ifdef") {
        return MTL::Size(16, 16, 1);
    }
#endif
    return MTL::Size(1, 1, 1);
}

bool functionUsesImageAtomicScratch(const std::string &functionName) {
    return false
           || functionName == "c_fixture_kernel"
        ;
}

}  // namespace
}  // namespace IRRender
EOF
registry_conditional_ifdef_out=$(run_checker "$REGISTRY_CONDITIONAL_IFDEF")
registry_conditional_ifdef_rc=$?
assert_eq "1" "$registry_conditional_ifdef_rc" \
    "registry entry inside an #ifdef conditional exits 1"
assert_contains "$registry_conditional_ifdef_out" "c_registry_conditional_ifdef" \
    "failure names the kernel whose registry entry is inside an #ifdef"
assert_contains "$registry_conditional_ifdef_out" "no entry in" \
    "an #ifdef-guarded registry entry is reported as absent, not present"


# --- a registry without its bare "}" terminator fails, not false-cleans ------
# The function-body scan ends on a line that is exactly "}"; if the function
# is ever indented (namespace style change, moved into a block), the scan
# would run to EOF sweeping up unrelated string literals — which can mask a
# truly unregistered kernel. The EOF guard must turn that into a hard fail.
INDENTED="$TMPROOT/indented"
make_fixture "$INDENTED"
cat > "$INDENTED/engine/render/src/metal/metal_pipeline.cpp" <<'EOF'
namespace IRRender {
    MTL::Size threadgroupSizeForFunctionName(const std::string &functionName) {
        if (functionName == "c_fixture_kernel") {
            return MTL::Size(16, 16, 1);
        }
        return MTL::Size(1, 1, 1);
    }
}  // namespace IRRender
EOF
indent_out=$(run_checker "$INDENTED")
indent_rc=$?
assert_eq "1" "$indent_rc" "indented registry (no bare \"}\" line) exits 1"
assert_contains "$indent_out" "closing-brace terminator" \
    "EOF-without-terminator failure explains itself"

# --- a scratch consumer missing from the list fails --------------------------
# Registered in threadgroupSizeForFunctionName so the registry check passes
# and this arm actually reaches the scratch-consumer one.
SCRATCH_MISSING="$TMPROOT/scratch-missing"
make_fixture "$SCRATCH_MISSING"
cat > "$SCRATCH_MISSING/engine/render/src/shaders/metal/c_fixture_consumer.metal" <<'EOF'
kernel void c_fixture_consumer(
    device atomic_int* distanceScratch [[buffer(16)]],
    uint3 gid [[thread_position_in_grid]]
) {}
EOF
write_pipeline_cpp "$SCRATCH_MISSING" \
    "c_fixture_kernel c_fixture_consumer" "c_fixture_kernel"
scratch_missing_out=$(run_checker "$SCRATCH_MISSING")
scratch_missing_rc=$?
assert_eq "1" "$scratch_missing_rc" "unlisted scratch consumer makes the checker exit 1"
assert_contains "$scratch_missing_out" "c_fixture_consumer" \
    "failure names the unlisted scratch consumer"
assert_contains "$scratch_missing_out" "absent from functionUsesImageAtomicScratch" \
    "failure explains which direction drifted"

# --- NEGATIVE CONTROL: a non-atomic declaration at the scratch slot ----------
# c_revoxelize_detached's real shape — slot 16 as a params UBO, deliberately
# NOT on the list. It must not be flagged, and the check must have
# actually seen it: the kernel count rises to 2 while the consumer count stays
# at 1. Without both halves this arm would also pass against a checker that
# skipped the file entirely.
SLOT_ALIAS="$TMPROOT/slot-alias"
make_fixture "$SLOT_ALIAS"
cat > "$SLOT_ALIAS/engine/render/src/shaders/metal/c_fixture_alias.metal" <<'EOF'
struct FixtureParams { int a; };
kernel void c_fixture_alias(
    constant FixtureParams& params [[buffer(16)]],
    uint3 gid [[thread_position_in_grid]]
) {}
EOF
write_pipeline_cpp "$SLOT_ALIAS" \
    "c_fixture_kernel c_fixture_alias" "c_fixture_kernel"
alias_out=$(run_checker "$SLOT_ALIAS")
alias_rc=$?
assert_eq "0" "$alias_rc" "non-atomic decl at the scratch slot is not flagged"
assert_contains "$alias_out" "Metal scratch-consumer check scanned 2 compute kernel(s)" \
    "the alias kernel was actually scanned, not skipped"
assert_contains "$alias_out" "(1 declare the image-atomic scratch at buffer slot 16)" \
    "the alias kernel is not counted as a scratch consumer"

# --- a commented-out list entry reads as absent, not present -----------------
# bindComputeResources binds off the live list, so commenting an entry out stops
# the bind exactly as deleting it would. A scan that harvests quoted names from
# the raw line reads the entry as present and passes green while the consumer's
# imageAtomicMin writes land nowhere — the forward direction, reached by two
# slashes.
SCRATCH_COMMENTED="$TMPROOT/scratch-commented"
make_fixture "$SCRATCH_COMMENTED"
write_pipeline_cpp "$SCRATCH_COMMENTED" "c_fixture_kernel" "" "c_fixture_kernel"
scratch_commented_out=$(run_checker "$SCRATCH_COMMENTED")
scratch_commented_rc=$?
assert_eq "1" "$scratch_commented_rc" "commented-out scratch list entry exits 1"
assert_contains "$scratch_commented_out" "c_fixture_kernel" \
    "failure names the consumer whose entry was commented out"
assert_contains "$scratch_commented_out" "absent from functionUsesImageAtomicScratch" \
    "a commented-out entry is reported as absent, not present"

# --- a block-commented (/* */) list entry reads as absent, not present -------
# The line-comment form above is one shape; this is the other comment shape
# a developer reaches for to disable an entry.
SCRATCH_COMMENTED_BLOCK="$TMPROOT/scratch-commented-block"
make_fixture "$SCRATCH_COMMENTED_BLOCK"
write_pipeline_cpp "$SCRATCH_COMMENTED_BLOCK" "c_fixture_kernel" "" "" "c_fixture_kernel"
scratch_commented_block_out=$(run_checker "$SCRATCH_COMMENTED_BLOCK")
scratch_commented_block_rc=$?
assert_eq "1" "$scratch_commented_block_rc" "block-commented-out scratch list entry exits 1"
assert_contains "$scratch_commented_block_out" "c_fixture_kernel" \
    "failure names the consumer whose entry was block-commented out"
assert_contains "$scratch_commented_block_out" "absent from functionUsesImageAtomicScratch" \
    "a block-commented entry is reported as absent, not present"

# --- a MULTI-LINE block-commented list entry reads as absent -----------------
# Disabling a run of consecutive entries at once is the natural reason to
# reach for a block comment in this list, and that spans lines -- the shape
# write_pipeline_cpp's per-name single-line echo can't express, hence the
# direct fixture write.
SCRATCH_COMMENTED_BLOCK_MULTILINE="$TMPROOT/scratch-commented-block-multiline"
make_fixture "$SCRATCH_COMMENTED_BLOCK_MULTILINE"
cat > "$SCRATCH_COMMENTED_BLOCK_MULTILINE/engine/render/src/shaders/metal/c_scratch_commented_multiline.metal" <<'EOF'
kernel void c_scratch_commented_multiline(
    device atomic_int* distanceScratch [[buffer(16)]],
    uint3 gid [[thread_position_in_grid]]
) {}
EOF
cat > "$SCRATCH_COMMENTED_BLOCK_MULTILINE/engine/render/src/metal/metal_pipeline.cpp" <<'EOF'
namespace IRRender {
namespace {

MTL::Size threadgroupSizeForFunctionName(const std::string &functionName) {
    if (functionName == "c_fixture_kernel") {
        return MTL::Size(16, 16, 1);
    }
    if (functionName == "c_scratch_commented_multiline") {
        return MTL::Size(16, 16, 1);
    }
    return MTL::Size(1, 1, 1);
}

bool functionUsesImageAtomicScratch(const std::string &functionName) {
    return false
           || functionName == "c_fixture_kernel"
        /*
        || functionName == "c_scratch_commented_multiline"
        */
        ;
}

}  // namespace
}  // namespace IRRender
EOF
scratch_commented_block_multiline_out=$(run_checker "$SCRATCH_COMMENTED_BLOCK_MULTILINE")
scratch_commented_block_multiline_rc=$?
assert_eq "1" "$scratch_commented_block_multiline_rc" \
    "multi-line block-commented-out scratch list entry exits 1"
assert_contains "$scratch_commented_block_multiline_out" "c_scratch_commented_multiline" \
    "failure names the consumer whose entry was multi-line block-commented out"
assert_contains "$scratch_commented_block_multiline_out" "absent from functionUsesImageAtomicScratch" \
    "a multi-line block-commented entry is reported as absent, not present"

# --- a scratch list entry inside a preprocessor conditional reads as absent --
# Same reasoning as the registry-side arm above: functionUsesImage-
# AtomicScratch is scanned as source text with no preprocessor, so an entry
# that exists only inside #if/#ifdef/#ifndef must fail exactly like an
# omitted entry. The kernel itself declares the scratch (so it would
# otherwise be a genuine expected consumer) and is registered unconditionally
# in threadgroupSizeForFunctionName -- only its list entry is conditional.
# Direct fixture write, not write_pipeline_cpp, since that helper has no
# conditional shape.
SCRATCH_CONDITIONAL="$TMPROOT/scratch-conditional"
make_fixture "$SCRATCH_CONDITIONAL"
cat > "$SCRATCH_CONDITIONAL/engine/render/src/shaders/metal/c_scratch_conditional.metal" <<'EOF'
kernel void c_scratch_conditional(
    device atomic_int* distanceScratch [[buffer(16)]],
    uint3 gid [[thread_position_in_grid]]
) {}
EOF
cat > "$SCRATCH_CONDITIONAL/engine/render/src/metal/metal_pipeline.cpp" <<'EOF'
namespace IRRender {
namespace {

MTL::Size threadgroupSizeForFunctionName(const std::string &functionName) {
    if (functionName == "c_fixture_kernel") {
        return MTL::Size(16, 16, 1);
    }
    if (functionName == "c_scratch_conditional") {
        return MTL::Size(16, 16, 1);
    }
    return MTL::Size(1, 1, 1);
}

bool functionUsesImageAtomicScratch(const std::string &functionName) {
    return false
           || functionName == "c_fixture_kernel"
#if 0
           || functionName == "c_scratch_conditional"
#endif
        ;
}

}  // namespace
}  // namespace IRRender
EOF
scratch_conditional_out=$(run_checker "$SCRATCH_CONDITIONAL")
scratch_conditional_rc=$?
assert_eq "1" "$scratch_conditional_rc" \
    "scratch list entry inside a preprocessor conditional exits 1"
assert_contains "$scratch_conditional_out" "c_scratch_conditional" \
    "failure names the consumer whose list entry is inside a conditional"
assert_contains "$scratch_conditional_out" "absent from functionUsesImageAtomicScratch" \
    "a conditional list entry is reported as absent, not present"

# --- a #if literal inside a comment must not starve a later real entry -------
# The conditional check must run AFTER the comment-strip: a #if-shaped line
# sitting inside a /* */ comment must not be misread as a live preprocessor
# directive, or conditional_depth stays elevated past the comment's own
# "*/" line — that line never reaches the #endif branch either while
# conditional_depth is still up, so in_block_comment never closes and
# conditional_depth stays stuck above zero for the rest of the function
# body, silently dropping every subsequent real, uncommented,
# non-conditional entry. c_scratch_after_comment_conditional is a genuine
# consumer (declares the atomic scratch, registered unconditionally) whose
# list entry sits right after such a comment -- it must be recognized, not
# read as absent.
SCRATCH_AFTER_COMMENT_CONDITIONAL="$TMPROOT/scratch-after-comment-conditional"
make_fixture "$SCRATCH_AFTER_COMMENT_CONDITIONAL"
cat > "$SCRATCH_AFTER_COMMENT_CONDITIONAL/engine/render/src/shaders/metal/c_scratch_after_comment_conditional.metal" <<'EOF'
kernel void c_scratch_after_comment_conditional(
    device atomic_int* distanceScratch [[buffer(16)]],
    uint3 gid [[thread_position_in_grid]]
) {}
EOF
cat > "$SCRATCH_AFTER_COMMENT_CONDITIONAL/engine/render/src/metal/metal_pipeline.cpp" <<'EOF'
namespace IRRender {
namespace {

MTL::Size threadgroupSizeForFunctionName(const std::string &functionName) {
    if (functionName == "c_fixture_kernel") {
        return MTL::Size(16, 16, 1);
    }
    if (functionName == "c_scratch_after_comment_conditional") {
        return MTL::Size(16, 16, 1);
    }
    return MTL::Size(1, 1, 1);
}

bool functionUsesImageAtomicScratch(const std::string &functionName) {
    return false
           || functionName == "c_fixture_kernel"
        /*
        #if OLD_APPROACH_NOTE
        */
        || functionName == "c_scratch_after_comment_conditional"
        ;
}

}  // namespace
}  // namespace IRRender
EOF
scratch_after_comment_conditional_out=$(run_checker "$SCRATCH_AFTER_COMMENT_CONDITIONAL")
scratch_after_comment_conditional_rc=$?
assert_eq "0" "$scratch_after_comment_conditional_rc" \
    "a #if literal inside a comment does not starve a later real list entry"
assert_contains "$scratch_after_comment_conditional_out" \
    "Metal scratch-consumer check scanned 2 compute kernel(s)" \
    "the post-comment kernel was actually scanned, not skipped"
assert_absent "$scratch_after_comment_conditional_out" \
    "absent from functionUsesImageAtomicScratch" \
    "the entry after the comment is recognized, not read as absent"

# --- a hand-wrapped scratch declaration is still caught ----------------------
# The qualifier test reads the parameter's declaration window, not the physical
# line the slot attribute sits on. A line-scoped test reads this kernel as
# declaring no scratch and exits 0 — the same false clean as an omission, on a
# kernel that does declare it, reached by a line break alone. Only hand
# authoring produces the wrap: .metal is not in irreden_collect_quality_files'
# extension list, so no formatter can introduce or remove it.
SCRATCH_WRAPPED="$TMPROOT/scratch-wrapped"
make_fixture "$SCRATCH_WRAPPED"
cat > "$SCRATCH_WRAPPED/engine/render/src/shaders/metal/c_fixture_wrapped.metal" <<'EOF'
kernel void c_fixture_wrapped(
    device atomic_int*
        distanceScratch [[buffer(16)]],
    uint3 gid [[thread_position_in_grid]]
) {}
EOF
write_pipeline_cpp "$SCRATCH_WRAPPED" \
    "c_fixture_kernel c_fixture_wrapped" "c_fixture_kernel"
scratch_wrapped_out=$(run_checker "$SCRATCH_WRAPPED")
scratch_wrapped_rc=$?
assert_eq "1" "$scratch_wrapped_rc" "wrapped scratch declaration makes the checker exit 1"
assert_contains "$scratch_wrapped_out" "c_fixture_wrapped" \
    "failure names the kernel whose declaration wrapped"
assert_contains "$scratch_wrapped_out" "(2 declare the image-atomic scratch at buffer slot 16)" \
    "the wrapped declaration is counted, not read as absent"

# --- NEGATIVE CONTROL: an atomic neighbour sharing the slot line -------------
# The declaration window's other half. A line-scoped qualifier test sees the
# atomic_int belonging to the PRECEDING parameter and reads this kernel as a
# consumer — a false positive against a kernel whose slot-16 parameter is a
# plain params UBO. The counts pin that it was scanned and correctly
# excluded, not skipped.
SLOT_NEIGHBOUR="$TMPROOT/slot-neighbour"
make_fixture "$SLOT_NEIGHBOUR"
cat > "$SLOT_NEIGHBOUR/engine/render/src/shaders/metal/c_fixture_neighbour.metal" <<'EOF'
struct FixtureParams { int a; };
kernel void c_fixture_neighbour(
    device atomic_int* other [[buffer(3)]], constant FixtureParams& params [[buffer(16)]],
    uint3 gid [[thread_position_in_grid]]
) {}
EOF
write_pipeline_cpp "$SLOT_NEIGHBOUR" \
    "c_fixture_kernel c_fixture_neighbour" "c_fixture_kernel"
neighbour_out=$(run_checker "$SLOT_NEIGHBOUR")
neighbour_rc=$?
assert_eq "0" "$neighbour_rc" "an atomic neighbour on the slot line is not a consumer"
assert_contains "$neighbour_out" "Metal scratch-consumer check scanned 2 compute kernel(s)" \
    "the neighbour kernel was actually scanned, not skipped"
assert_contains "$neighbour_out" "(1 declare the image-atomic scratch at buffer slot 16)" \
    "an atomic at a different slot is not counted as a scratch declaration"

# --- reverse drift: a listed kernel that declares no scratch fails -----------
# A name on the list that does not declare the scratch gets the sticky
# scratch bound over whatever it does declare at that slot.
SCRATCH_STALE="$TMPROOT/scratch-stale"
make_fixture "$SCRATCH_STALE"
echo 'kernel void c_fixture_plain(uint3 gid [[thread_position_in_grid]]) {}' \
    > "$SCRATCH_STALE/engine/render/src/shaders/metal/c_fixture_plain.metal"
write_pipeline_cpp "$SCRATCH_STALE" \
    "c_fixture_kernel c_fixture_plain" "c_fixture_kernel c_fixture_plain"
scratch_stale_out=$(run_checker "$SCRATCH_STALE")
scratch_stale_rc=$?
assert_eq "1" "$scratch_stale_rc" "listed non-consumer makes the checker exit 1"
assert_contains "$scratch_stale_out" "c_fixture_plain" \
    "failure names the stale list entry"
assert_contains "$scratch_stale_out" "#1619" \
    "failure cites the regression the reverse direction reproduces"
assert_absent "$scratch_stale_out" "absent from functionUsesImageAtomicScratch" \
    "reverse drift is not reported as the forward direction"

# --- a scratch list without its bare "}" terminator fails --------------------
# Same EOF guard as the registry check's: a scan that ran past the terminator
# would sweep up unrelated quoted strings and could read a genuinely absent
# consumer as present.
SCRATCH_INDENTED="$TMPROOT/scratch-indented"
make_fixture "$SCRATCH_INDENTED"
cat > "$SCRATCH_INDENTED/engine/render/src/metal/metal_pipeline.cpp" <<'EOF'
namespace IRRender {
namespace {

MTL::Size threadgroupSizeForFunctionName(const std::string &functionName) {
    if (functionName == "c_fixture_kernel") {
        return MTL::Size(16, 16, 1);
    }
    return MTL::Size(1, 1, 1);
}

}  // namespace

namespace detail {
    bool functionUsesImageAtomicScratch(const std::string &functionName) {
        return functionName == "c_fixture_kernel";
    }
}  // namespace detail
}  // namespace IRRender
EOF
scratch_indent_out=$(run_checker "$SCRATCH_INDENTED")
scratch_indent_rc=$?
assert_eq "1" "$scratch_indent_rc" "indented scratch list (no bare \"}\" line) exits 1"
assert_contains "$scratch_indent_out" "signature but hit EOF before its closing-brace terminator" \
    "scratch-list EOF-without-terminator failure explains itself"
# Both Metal checks carry that wording, so pin which one fired — the registry
# function is well-formed in this fixture and must have passed.
assert_contains "$scratch_indent_out" "run_metal_scratch_consumer_check.cmake" \
    "the scratch check is what rejected the indented list"
assert_contains "$scratch_indent_out" "Metal kernel registry check scanned" \
    "the registry check still passed on the same fixture"

# --- an unresolvable #include fails, rather than shrinking the scanned source -
# Dropping an include silently would make a real consumer read as "declares no
# scratch" — a false clean in the direction this check exists to close.
BAD_INCLUDE="$TMPROOT/bad-include"
make_fixture "$BAD_INCLUDE"
cat > "$BAD_INCLUDE/engine/render/src/shaders/metal/c_fixture_kernel.metal" <<'EOF'
// fixture kernel
#include "c_fixture_kernel_missing_body.metal"
EOF
bad_include_out=$(run_checker "$BAD_INCLUDE")
bad_include_rc=$?
assert_eq "1" "$bad_include_rc" "unresolvable #include exits 1"
assert_contains "$bad_include_out" "could not resolve #include" \
    "unresolvable-include failure explains itself"
assert_contains "$bad_include_out" "c_fixture_kernel_missing_body.metal" \
    "failure names the include it could not resolve"

# --- a tree where nothing matches the slot attribute fails -------------------
# The slot is aliased and always has consumers, so zero matches means the
# attribute spelling drifted, not that the slot went unused. Without this the
# forward direction would read clean on an expected set the matcher can no
# longer populate.
NO_SLOT="$TMPROOT/no-slot"
make_fixture "$NO_SLOT"
cat > "$NO_SLOT/engine/render/src/shaders/metal/c_fixture_kernel_body.metal" <<'EOF'
// fixture include-fragment with no slot-attributed parameter
kernel void IR_FIXTURE_KERNEL_NAME(uint3 gid [[thread_position_in_grid]]) {}
EOF
no_slot_out=$(run_checker "$NO_SLOT")
no_slot_rc=$?
assert_eq "1" "$no_slot_rc" "a tree with no slot-attributed declaration exits 1"
assert_contains "$no_slot_out" "found no [[buffer(16)]] declaration anywhere" \
    "empty-matcher failure explains itself rather than reporting a clean scan"
assert_contains "$no_slot_out" "spelling changed" \
    "empty-matcher failure names the likely cause"

# --- an unreadable scratch-slot constant fails ------------------------------
# The check parses the slot number out of kMetalImageAtomicScratchSlot rather
# than hardcoding it; a rename must be loud, not silently scanned against a
# stale literal.
SLOT_RENAMED="$TMPROOT/slot-renamed"
make_fixture "$SLOT_RENAMED"
cat > "$SLOT_RENAMED/engine/render/include/irreden/render/metal/metal_runtime.hpp" <<'EOF'
#pragma once
namespace IRRender {
constexpr std::uint32_t kMetalScratchSlotRenamed = 16;
}
EOF
slot_out=$(run_checker "$SLOT_RENAMED")
slot_rc=$?
assert_eq "1" "$slot_rc" "unreadable scratch-slot constant exits 1"
assert_contains "$slot_out" "could not read kMetalImageAtomicScratchSlot" \
    "slot-constant anchor failure explains itself"

# --- a banned mutable global fails ------------------------------------------
DIRTY="$TMPROOT/dirty"
make_fixture "$DIRTY"
cat > "$DIRTY/engine/include/irreden/violation.hpp" <<'EOF'
#pragma once
namespace IRFixture {
inline int g_mutableGlobal = 0;
}
EOF
dirty_out=$(run_checker "$DIRTY")
dirty_rc=$?
assert_eq "1" "$dirty_rc" "header global makes the checker exit 1"
assert_contains "$dirty_out" "violation.hpp" "failure names the offending file"
assert_contains "$dirty_out" "g_mutableGlobal" "failure names the declaration"

# The clean fixture's constants must not be what tripped it.
assert_absent "$dirty_out" "clean.hpp" "constexpr/const constants stay allowed"

# --- block-commented globals are dead, while live controls still flag -------
GLOBAL_COMMENTED_SAME_LINE="$TMPROOT/global-commented-same-line"
make_fixture "$GLOBAL_COMMENTED_SAME_LINE"
cat > "$GLOBAL_COMMENTED_SAME_LINE/engine/include/irreden/global_comment_same_line.hpp" <<'EOF'
#pragma once
namespace IRFixture {
/* inline int g_sameLineCommented = 0; */ inline int g_sameLineLive = 0;
}
EOF
global_same_line_out=$(run_checker "$GLOBAL_COMMENTED_SAME_LINE")
global_same_line_rc=$?
assert_eq "1" "$global_same_line_rc" \
    "same-line block-comment fixture retains its live global control"
assert_contains "$global_same_line_out" "g_sameLineLive" \
    "same-line fixture flags the live declaration"
assert_absent "$global_same_line_out" "g_sameLineCommented" \
    "same-line block-commented global is ignored"

GLOBAL_COMMENTED_MULTILINE="$TMPROOT/global-commented-multiline"
make_fixture "$GLOBAL_COMMENTED_MULTILINE"
cat > "$GLOBAL_COMMENTED_MULTILINE/engine/include/irreden/global_comment_multiline.hpp" <<'EOF'
#pragma once
namespace IRFixture {
/*
inline int g_multilineCommented = 0;
*/ inline int g_multilineLive = 0;
}
EOF
global_multiline_out=$(run_checker "$GLOBAL_COMMENTED_MULTILINE")
global_multiline_rc=$?
assert_eq "1" "$global_multiline_rc" \
    "multi-line block-comment fixture retains its live global control"
assert_contains "$global_multiline_out" "g_multilineLive" \
    "multi-line fixture flags the live declaration"
assert_absent "$global_multiline_out" "g_multilineCommented" \
    "multi-line block-commented global is ignored"

# --- block-commented anonymous namespaces are dead, while live still flags --
ANONYMOUS_COMMENTED="$TMPROOT/anonymous-commented"
make_fixture "$ANONYMOUS_COMMENTED"
cat > "$ANONYMOUS_COMMENTED/engine/include/irreden/anonymous_live.hpp" <<'EOF'
#pragma once
namespace {
constexpr int kLiveAnonymous = 1;
}
EOF
cat > "$ANONYMOUS_COMMENTED/engine/include/irreden/anonymous_same_line.hpp" <<'EOF'
#pragma once
/* namespace { constexpr int kCommentedAnonymous = 1; } */
EOF
cat > "$ANONYMOUS_COMMENTED/engine/include/irreden/anonymous_multiline.hpp" <<'EOF'
#pragma once
/*
namespace {
constexpr int kCommentedAnonymous = 1;
}
*/
EOF
anonymous_commented_out=$(run_checker "$ANONYMOUS_COMMENTED")
anonymous_commented_rc=$?
assert_eq "1" "$anonymous_commented_rc" \
    "anonymous-namespace comment fixture retains its live control"
assert_contains "$anonymous_commented_out" "anonymous_live.hpp" \
    "live anonymous namespace is still flagged"
assert_absent "$anonymous_commented_out" "anonymous_same_line.hpp" \
    "same-line block-commented anonymous namespace is ignored"
assert_absent "$anonymous_commented_out" "anonymous_multiline.hpp" \
    "multi-line block-commented anonymous namespace is ignored"

# --- the same global under a render-backend path fails -----------------------
# The style tools reject engine/render/**/gl_wrap/ and
# engine/render/**/metal/ — clang-format rewrites the generated GL wrapper and
# clang-tidy trips on metal-cpp idioms. That is a STYLE exemption, so the
# correctness gate must not inherit it: irreden_collect_quality_files takes
# INCLUDE_RENDER_BACKENDS to keep those 9 first-party headers in scope.
#
# This entry point is the only one CI runs, so the file set it collects IS the
# merge gate. The arms above cannot pin that: they put their violation under
# engine/include/, which the narrow and wide scopes both already reach. Hence a
# fixture under each rejected path — these arms go red if the shim ever drops
# INCLUDE_RENDER_BACKENDS.
BACKEND="$TMPROOT/backend"
make_fixture "$BACKEND"
mkdir -p "$BACKEND/engine/render/include/irreden/render/metal" \
         "$BACKEND/engine/render/include/irreden/render/gl_wrap"
cat > "$BACKEND/engine/render/include/irreden/render/metal/metal_probe.hpp" <<'EOF'
#pragma once
namespace IRFixture {
inline int g_metalBackendGlobal = 0;
}
EOF
cat > "$BACKEND/engine/render/include/irreden/render/gl_wrap/gl_probe.h" <<'EOF'
#pragma once
namespace IRFixture {
inline int g_glWrapBackendGlobal = 0;
}
EOF
backend_out=$(run_checker "$BACKEND")
backend_rc=$?
assert_eq "1" "$backend_rc" "header global under a render-backend path exits 1"
assert_contains "$backend_out" "metal_probe.hpp" "failure names the metal header"
assert_contains "$backend_out" "g_metalBackendGlobal" "failure names the metal declaration"
assert_contains "$backend_out" "gl_probe.h" "failure names the gl_wrap header"
assert_contains "$backend_out" "g_glWrapBackendGlobal" "failure names the gl_wrap declaration"

# --- a void-pointer global fails ----------------------------------
# The old undocumented `void` reject exempted this mutable, unowned pointer.
VOIDPTR="$TMPROOT/voidptr"
make_fixture "$VOIDPTR"
cat > "$VOIDPTR/engine/include/irreden/voidptr.hpp" <<'EOF'
#pragma once
namespace IRFixture {
inline void *g_metalDevice = nullptr;
}
EOF
voidptr_out=$(run_checker "$VOIDPTR")
voidptr_rc=$?
assert_eq "1" "$voidptr_rc" "void-pointer header global makes the checker exit 1"
assert_contains "$voidptr_out" "g_metalDevice" \
    "failure names the void-pointer declaration"

# --- a void function still passes (the deleted `void` reject was redundant
# for this case — the function-declaration guard already catches it) -------
VOIDFN="$TMPROOT/voidfn"
make_fixture "$VOIDFN"
cat > "$VOIDFN/engine/include/irreden/voidfn.hpp" <<'EOF'
#pragma once
namespace IRFixture {
inline void doThing() {}
}
EOF
voidfn_out=$(run_checker "$VOIDFN")
voidfn_rc=$?
assert_eq "0" "$voidfn_rc" "void function still passes without the void reject"

# --- a declaration whose terminator wraps onto a continuation line fails ---
# The formatter-defeat case: the repo's own 100-col clang-format wraps a
# long `inline` declaration exactly like this.
WRAPPED="$TMPROOT/wrapped"
make_fixture "$WRAPPED"
cat > "$WRAPPED/engine/include/irreden/wrapped.hpp" <<'EOF'
#pragma once
#include <unordered_map>
namespace IRFixture {
inline std::unordered_map<int, int>
    g_wrappedRegistry;
}
EOF
wrapped_out=$(run_checker "$WRAPPED")
wrapped_rc=$?
assert_eq "1" "$wrapped_rc" "wrapped-declaration header global makes the checker exit 1"
assert_contains "$wrapped_out" "g_wrappedRegistry" \
    "failure names the wrapped declaration"

# --- a both-ends-const pointer is a program constant and stays exempt -------
REALCONST="$TMPROOT/realconst"
make_fixture "$REALCONST"
cat > "$REALCONST/engine/include/irreden/realconst.hpp" <<'EOF'
#pragma once
namespace IRFixture {
inline const char *const g_realConstName = "ok";
}
EOF
realconst_out=$(run_checker "$REALCONST")
realconst_rc=$?
assert_eq "0" "$realconst_rc" "both-ends-const pointer stays exempt"

# A header the scan never reached exits 0 too, so the count is what makes the
# exemption a measurement, not just an exit code: the clean fixture scans 8
# (the two general headers, the inventory anchor, the render-backend
# metal_runtime.hpp, and the four prefab headers of the common/ ratchet
# fixture), so this fixture must scan 9. Both numbers are measured
# against make_fixture — re-measure them if it grows a header, rather than
# assuming the delta.
assert_contains "$realconst_out" "scanned 9 header file(s)" \
    "the exempt header entered the scan rather than skipping the candidate gate"

# --- single-sided const on a pointer is still a banned global ---------------
# Both halves live in one header so the two failures prove the scan read this
# file — which is what makes the third assertion (the both-ends form is NOT
# named) evidence about the reject chain rather than about a skipped file.
# This is a shape a hand-grep-based review can miss, and
# .claude/rules/cpp-globals.md calls it out by name.
HALFCONST="$TMPROOT/halfconst"
make_fixture "$HALFCONST"
cat > "$HALFCONST/engine/include/irreden/halfconst.hpp" <<'EOF'
#pragma once
namespace IRFixture {
inline const char *const g_bothEndsConst = "ok";
inline const char *g_pointeeConstOnly = "reseatable";
inline char *const g_handleConstOnly = nullptr;
}
EOF
halfconst_out=$(run_checker "$HALFCONST")
halfconst_rc=$?
assert_eq "1" "$halfconst_rc" "single-sided-const pointer globals exit 1"
assert_contains "$halfconst_out" "g_pointeeConstOnly" \
    "leading const alone leaves a reseatable pointer, still flagged"
assert_contains "$halfconst_out" "g_handleConstOnly" \
    "trailing const alone freezes the handle, not the data, still flagged"
assert_absent "$halfconst_out" "g_bothEndsConst" \
    "both-ends-const in that same scanned header is exempt"

# --- a paren inside a trailing comment on a wrapped head line still flags ---
# The join buffer used to carry the raw head line verbatim, so a `(` inside
# `// registry (id -> slot)` on the head of a wrapped declaration satisfied
# the function-declaration guard and the global silently exempted itself.
# Comments are now stripped before either the terminator test or the guard
# see it.
PARENCOMMENT="$TMPROOT/parencomment"
make_fixture "$PARENCOMMENT"
cat > "$PARENCOMMENT/engine/include/irreden/parencomment.hpp" <<'EOF'
#pragma once
#include <unordered_map>
namespace IRFixture {
inline std::unordered_map<int, int>  // registry (id -> slot)
    g_parenCommentRegistry;
}
EOF
parencomment_out=$(run_checker "$PARENCOMMENT")
parencomment_rc=$?
assert_eq "1" "$parencomment_rc" \
    "a paren inside a wrapped head line's trailing comment does not exempt the global"
assert_contains "$parencomment_out" "g_parenCommentRegistry" \
    "failure names the paren-comment-wrapped declaration"

# --- const std containers need one program-wide definition -----------------
CONST_CONTAINER="$TMPROOT/const-container"
make_fixture "$CONST_CONTAINER"
cat > "$CONST_CONTAINER/engine/include/irreden/const_container.hpp" <<'EOF'
#pragma once
#include <vector>
namespace IRFixture {
const std::vector<int> kX = {1};
}
EOF
const_container_out=$(run_checker "$CONST_CONTAINER")
const_container_rc=$?
assert_eq "1" "$const_container_rc" "non-inline const std container exits 1"
assert_contains "$const_container_out" "const_container.hpp" \
    "const-container failure names its header"
assert_contains "$const_container_out" "kX" \
    "const-container failure names its declaration"

CONST_CONTAINER_INLINE="$TMPROOT/const-container-inline"
make_fixture "$CONST_CONTAINER_INLINE"
cat > "$CONST_CONTAINER_INLINE/engine/include/irreden/const_container_inline.hpp" <<'EOF'
#pragma once
#include <vector>
namespace IRFixture {
inline const std::vector<int> kX = {1};
}
EOF
const_container_inline_out=$(run_checker "$CONST_CONTAINER_INLINE")
const_container_inline_rc=$?
assert_eq "0" "$const_container_inline_rc" "inline const std container stays allowed"
assert_contains "$const_container_inline_out" "scanned 9 header file(s)" \
    "inline const container header entered the scan"

CONST_CONTAINER_FUNCTION="$TMPROOT/const-container-function"
make_fixture "$CONST_CONTAINER_FUNCTION"
cat > "$CONST_CONTAINER_FUNCTION/engine/include/irreden/const_container_function.hpp" <<'EOF'
#pragma once
#include <string>
namespace IRFixture {
const std::string &f();
}
EOF
const_container_function_out=$(run_checker "$CONST_CONTAINER_FUNCTION")
const_container_function_rc=$?
assert_eq "0" "$const_container_function_rc" \
    "const std container function declaration stays allowed"

CONST_CONTAINER_WRAPPED="$TMPROOT/const-container-wrapped"
make_fixture "$CONST_CONTAINER_WRAPPED"
cat > "$CONST_CONTAINER_WRAPPED/engine/include/irreden/const_container_wrapped.hpp" <<'EOF'
#pragma once
#include <vector>
namespace IRFixture {
const std::vector<int>
    kWrapped = {1};
}
EOF
const_container_wrapped_out=$(run_checker "$CONST_CONTAINER_WRAPPED")
const_container_wrapped_rc=$?
assert_eq "1" "$const_container_wrapped_rc" "wrapped const std container exits 1"
assert_contains "$const_container_wrapped_out" "kWrapped" \
    "wrapped const-container failure names its declaration"

CONST_CONTAINER_LOCAL="$TMPROOT/const-container-local"
make_fixture "$CONST_CONTAINER_LOCAL"
cat > "$CONST_CONTAINER_LOCAL/engine/include/irreden/const_container_local.hpp" <<'EOF'
#pragma once
#include <vector>
namespace IRFixture {
inline void f() {
    const std::vector<int> local = {1};
}
}
EOF
const_container_local_out=$(run_checker "$CONST_CONTAINER_LOCAL")
const_container_local_rc=$?
assert_eq "0" "$const_container_local_rc" "indented const std container local stays allowed"

# --- mutable function-local statics are a site-keyed ratchet ----------------
FUNCTION_STATIC_DIRECT="$TMPROOT/function-static-direct"
make_function_static_fixture "$FUNCTION_STATIC_DIRECT" \
    'inline int &f() { static int x; return x; }' \
    "engine/include/irreden/function_static.hpp:f:x"
function_static_direct_out=$(run_function_static_checker "$FUNCTION_STATIC_DIRECT")
function_static_direct_rc=$?
assert_eq "0" "$function_static_direct_rc" \
    "direct function-static checker invocation exits 0"
assert_contains "$function_static_direct_out" "Header function-static check scanned" \
    "direct function-static checker reports its scan"

FUNCTION_STATIC_DIRTY="$TMPROOT/function-static-dirty"
make_function_static_fixture "$FUNCTION_STATIC_DIRTY" \
    'inline int &f() { static int x; return x; }'
function_static_dirty_out=$(run_checker "$FUNCTION_STATIC_DIRTY")
function_static_dirty_rc=$?
assert_eq "1" "$function_static_dirty_rc" "mutable function-local static exits 1"
assert_contains "$function_static_dirty_out" \
    "engine/include/irreden/function_static.hpp:f:x" \
    "function-local-static failure names the file, scope, and variable"

FUNCTION_STATIC_EXEMPT="$TMPROOT/function-static-exempt"
make_function_static_fixture "$FUNCTION_STATIC_EXEMPT" \
    $'inline void f() {\n    static constexpr int a = 1;\n    static const int b = 2;\n    static thread_local char buffer[8];\n}'
function_static_exempt_out=$(run_checker "$FUNCTION_STATIC_EXEMPT")
function_static_exempt_rc=$?
assert_eq "0" "$function_static_exempt_rc" \
    "constexpr, const-value, and thread-local function statics stay exempt"

FUNCTION_STATIC_POINTER="$TMPROOT/function-static-pointer"
make_function_static_fixture "$FUNCTION_STATIC_POINTER" \
    'inline void f() { static const int *p = nullptr; }'
function_static_pointer_out=$(run_checker "$FUNCTION_STATIC_POINTER")
function_static_pointer_rc=$?
assert_eq "1" "$function_static_pointer_rc" \
    "a reseatable pointer to const data remains mutable"
assert_contains "$function_static_pointer_out" ":f:p" \
    "the single-sided-const pointer failure names its site key"

FUNCTION_STATIC_MEMBER="$TMPROOT/function-static-member"
make_function_static_fixture "$FUNCTION_STATIC_MEMBER" \
    'class Holder { static int n; };'
function_static_member_out=$(run_checker "$FUNCTION_STATIC_MEMBER")
function_static_member_rc=$?
assert_eq "0" "$function_static_member_rc" "a static data member is not function-local"

FUNCTION_STATIC_SYSTEM="$TMPROOT/function-static-system"
make_fixture "$FUNCTION_STATIC_SYSTEM"
cat > "$FUNCTION_STATIC_SYSTEM/engine/include/irreden/system_foo.hpp" <<'EOF'
inline int &f() { static int x; return x; }
EOF
function_static_system_out=$(run_checker "$FUNCTION_STATIC_SYSTEM")
function_static_system_rc=$?
assert_eq "0" "$function_static_system_rc" \
    "system_*.hpp remains owned by the systems rule"

FUNCTION_STATIC_BASELINED="$TMPROOT/function-static-baselined"
make_function_static_fixture "$FUNCTION_STATIC_BASELINED" \
    'inline int &f() { static int x; return x; }' "" \
    "engine/include/irreden/function_static.hpp:f:x"
function_static_baselined_out=$(run_checker "$FUNCTION_STATIC_BASELINED")
function_static_baselined_rc=$?
assert_eq "0" "$function_static_baselined_rc" "a matching deviation entry is consumed"

FUNCTION_STATIC_STALE="$TMPROOT/function-static-stale"
make_function_static_fixture "$FUNCTION_STATIC_STALE" \
    'inline int f() { return 1; }' "" \
    "engine/include/irreden/function_static.hpp:f:x"
function_static_stale_out=$(run_checker "$FUNCTION_STATIC_STALE")
function_static_stale_rc=$?
assert_eq "1" "$function_static_stale_rc" "an unconsumed function-static entry exits 1"
assert_contains "$function_static_stale_out" ":f:x: stale baseline entry" \
    "stale failure names the full site key"

FUNCTION_STATIC_MULTISET="$TMPROOT/function-static-multiset"
make_function_static_fixture "$FUNCTION_STATIC_MULTISET" \
    'inline void f() { if (true) { static int x; } else { static int x; } }' "" \
    "engine/include/irreden/function_static.hpp:f:x"
function_static_multiset_out=$(run_checker "$FUNCTION_STATIC_MULTISET")
function_static_multiset_rc=$?
assert_eq "1" "$function_static_multiset_rc" \
    "two same-key sites consume two entries, not one set member"
assert_contains "$function_static_multiset_out" ":f:x: new mutable" \
    "the unmatched duplicate is reported as new"

FUNCTION_STATIC_SWAP="$TMPROOT/function-static-swap"
make_function_static_fixture "$FUNCTION_STATIC_SWAP" \
    $'inline void f() { static int x; }\ninline void h() { static int x; }' "" \
    "engine/include/irreden/function_static.hpp:f:x|engine/include/irreden/function_static.hpp:g:x"
function_static_swap_out=$(run_checker "$FUNCTION_STATIC_SWAP")
function_static_swap_rc=$?
assert_eq "1" "$function_static_swap_rc" \
    "a same-name replacement in another scope fails the deviation ratchet"
assert_contains "$function_static_swap_out" ":g:x: stale baseline entry" \
    "same-name replacement reports the removed scope as stale"
assert_contains "$function_static_swap_out" ":h:x: new mutable" \
    "same-name replacement reports the new scope"

FUNCTION_STATIC_SANCTIONED_SWAP="$TMPROOT/function-static-sanctioned-swap"
make_function_static_fixture "$FUNCTION_STATIC_SANCTIONED_SWAP" \
    $'inline void f() { static int x; }\ninline void h() { static int x; }' \
    "engine/include/irreden/function_static.hpp:f:x|engine/include/irreden/function_static.hpp:g:x"
function_static_sanctioned_swap_out=$(run_checker "$FUNCTION_STATIC_SANCTIONED_SWAP")
function_static_sanctioned_swap_rc=$?
assert_eq "1" "$function_static_sanctioned_swap_rc" \
    "a same-name replacement cannot inherit a sanctioned exemption"
assert_contains "$function_static_sanctioned_swap_out" ":g:x: stale baseline entry" \
    "sanctioned swap reports its stale scope"
assert_contains "$function_static_sanctioned_swap_out" ":h:x: new mutable" \
    "sanctioned swap reports its new scope"

FUNCTION_STATIC_LAMBDAS="$TMPROOT/function-static-lambdas"
make_function_static_fixture "$FUNCTION_STATIC_LAMBDAS" \
    'inline void bind() { api["a"] = [](){ static int n; }; api["b"] = [](){ static int n; }; }' \
    "" \
    "engine/include/irreden/function_static.hpp:bind::a:n|engine/include/irreden/function_static.hpp:bind::b:n"
function_static_lambdas_out=$(run_checker "$FUNCTION_STATIC_LAMBDAS")
function_static_lambdas_rc=$?
assert_eq "0" "$function_static_lambdas_rc" \
    "lambda labels retain distinct subscript keys from unstripped text"

FUNCTION_STATIC_INITIALIZER_BRACES="$TMPROOT/function-static-initializer-braces"
make_function_static_fixture "$FUNCTION_STATIC_INITIALIZER_BRACES" \
    $'inline void f() {\n    static bool registered = []() { return true; }();\n    static Foo value = make(Opts{1});\n}'
function_static_initializer_braces_out=$(run_checker "$FUNCTION_STATIC_INITIALIZER_BRACES")
function_static_initializer_braces_rc=$?
assert_eq "1" "$function_static_initializer_braces_rc" \
    "lambda and call initializer braces do not hide mutable statics"
assert_contains "$function_static_initializer_braces_out" ":f:registered" \
    "lambda-initialized static is reported"
assert_contains "$function_static_initializer_braces_out" ":f:value" \
    "call-and-list-initialized static is reported"

FUNCTION_STATIC_TEMPLATE="$TMPROOT/function-static-template"
make_function_static_fixture "$FUNCTION_STATIC_TEMPLATE" \
    $'template <typename K, class V> inline V &f() { static V hidden; return hidden; }\ninline void g(struct tm *value) { static int alsoHidden; }'
function_static_template_out=$(run_checker "$FUNCTION_STATIC_TEMPLATE")
function_static_template_rc=$?
assert_eq "1" "$function_static_template_rc" \
    "template parameters and struct parameters do not turn functions into types"
assert_contains "$function_static_template_out" ":f:hidden" \
    "template function static is reported"
assert_contains "$function_static_template_out" ":g:alsoHidden" \
    "function with a struct parameter keeps its body scope"

FUNCTION_STATIC_CONSTRUCTOR="$TMPROOT/function-static-constructor"
make_function_static_fixture "$FUNCTION_STATIC_CONSTRUCTOR" \
    'struct S { int a; int b; S() : a{0}, b{1} { static int hidden; } };'
function_static_constructor_out=$(run_checker "$FUNCTION_STATIC_CONSTRUCTOR")
function_static_constructor_rc=$?
assert_eq "1" "$function_static_constructor_rc" \
    "constructor member initializer braces do not hide the function body"
assert_contains "$function_static_constructor_out" ":S::S:hidden" \
    "constructor static keeps its class and function scope labels"

FUNCTION_STATIC_TEMPLATE_BASE_CONSTRUCTOR="$TMPROOT/function-static-template-base-constructor"
make_function_static_fixture "$FUNCTION_STATIC_TEMPLATE_BASE_CONSTRUCTOR" \
    'struct S : Base<int> { S() : Base<int>{0} { static int hidden; } };'
function_static_template_base_constructor_out=$(run_checker "$FUNCTION_STATIC_TEMPLATE_BASE_CONSTRUCTOR")
function_static_template_base_constructor_rc=$?
assert_eq "1" "$function_static_template_base_constructor_rc" \
    "templated base constructor initializers do not hide the function body"
assert_contains "$function_static_template_base_constructor_out" ":S::S:hidden" \
    "templated base constructor static keeps its constructor label"

FUNCTION_STATIC_MIXED_CONSTRUCTOR="$TMPROOT/function-static-mixed-constructor"
make_function_static_fixture "$FUNCTION_STATIC_MIXED_CONSTRUCTOR" \
    'struct S { int a; int b; S() : a{0}, b(1) { static int hidden; } };'
function_static_mixed_constructor_out=$(run_checker "$FUNCTION_STATIC_MIXED_CONSTRUCTOR")
function_static_mixed_constructor_rc=$?
assert_eq "1" "$function_static_mixed_constructor_rc" \
    "mixed braced and parenthesized constructor initializers preserve the body"
assert_contains "$function_static_mixed_constructor_out" ":S::S:hidden" \
    "mixed constructor static keeps its constructor label"

FUNCTION_STATIC_DIGIT_SEPARATOR="$TMPROOT/function-static-digit-separator"
make_function_static_fixture "$FUNCTION_STATIC_DIGIT_SEPARATOR" \
    $'inline void f() { int a = 48\'000; static int hidden; int b = 1\'000; }'
function_static_digit_separator_out=$(run_checker "$FUNCTION_STATIC_DIGIT_SEPARATOR")
function_static_digit_separator_rc=$?
assert_eq "1" "$function_static_digit_separator_rc" \
    "digit separators do not start character literals"
assert_contains "$function_static_digit_separator_out" ":f:hidden" \
    "static after a digit separator is reported"
assert_absent "$function_static_digit_separator_out" "brace-scope parser desynchronized" \
    "digit separators leave the scope parser synchronized"

FUNCTION_STATIC_PREFIXED_CHAR="$TMPROOT/function-static-prefixed-char"
make_function_static_fixture "$FUNCTION_STATIC_PREFIXED_CHAR" \
    $'inline constexpr char32_t kA = U\'A\';\ninline void f() { static int hidden; }'
function_static_prefixed_char_out=$(run_checker "$FUNCTION_STATIC_PREFIXED_CHAR")
function_static_prefixed_char_rc=$?
assert_eq "1" "$function_static_prefixed_char_rc" \
    "prefixed character literals do not consume following function bodies"
assert_contains "$function_static_prefixed_char_out" ":f:hidden" \
    "static after a prefixed character literal is reported"
assert_absent "$function_static_prefixed_char_out" "brace-scope parser desynchronized" \
    "prefixed character literals leave the scope parser synchronized"

FUNCTION_STATIC_ALIGNED_TYPE="$TMPROOT/function-static-aligned-type"
make_function_static_fixture "$FUNCTION_STATIC_ALIGNED_TYPE" \
    'struct alignas(16) Slot { static inline int probeCount_ = 0; };'
function_static_aligned_type_out=$(run_checker "$FUNCTION_STATIC_ALIGNED_TYPE")
function_static_aligned_type_rc=$?
assert_eq "0" "$function_static_aligned_type_rc" \
    "alignas type declarations do not turn static data members into locals"

FUNCTION_STATIC_TYPE_BASE_EXPRESSION="$TMPROOT/function-static-type-base-expression"
make_function_static_fixture "$FUNCTION_STATIC_TYPE_BASE_EXPRESSION" \
    'struct Slot : Base<sizeof(int)> { static inline int probeCount_ = 0; };'
function_static_type_base_expression_out=$(run_checker "$FUNCTION_STATIC_TYPE_BASE_EXPRESSION")
function_static_type_base_expression_rc=$?
assert_eq "0" "$function_static_type_base_expression_rc" \
    "base-clause expressions do not turn static data members into locals"

FUNCTION_STATIC_NESTED_TYPE="$TMPROOT/function-static-nested-type"
make_function_static_fixture "$FUNCTION_STATIC_NESTED_TYPE" \
    'class Outer { public: struct Slot { static inline int n_ = 0; void f() { static int hidden; } }; };'
function_static_nested_type_out=$(run_checker "$FUNCTION_STATIC_NESTED_TYPE")
function_static_nested_type_rc=$?
assert_eq "1" "$function_static_nested_type_rc" \
    "access specifiers do not turn nested types into function bodies"
assert_contains "$function_static_nested_type_out" ":Outer::Slot::f:hidden" \
    "nested type labels remain in the mutable-static site key"
assert_absent "$function_static_nested_type_out" ":Outer:n_" \
    "nested static data members remain outside function-local scope"

FUNCTION_STATIC_DIRECTIVES="$TMPROOT/function-static-directives"
make_function_static_fixture "$FUNCTION_STATIC_DIRECTIVES" \
    $'#pragma once\n#include <vector>\nnamespace A { static int parse(const char *s); }\ninline void f() {\n#if defined(X) \\\n+    || defined(Y)\n    static const int y = 1;\n#endif\n    static int hidden;\n}'
function_static_directives_out=$(run_checker "$FUNCTION_STATIC_DIRECTIVES")
function_static_directives_rc=$?
assert_eq "1" "$function_static_directives_rc" \
    "preprocessor directives and continuations stay out of declaration heads"
assert_contains "$function_static_directives_out" ":f:hidden" \
    "live static after directives is reported"
assert_absent "$function_static_directives_out" ":parse" \
    "namespace-scope function declaration is not misreported"
assert_absent "$function_static_directives_out" ":defined" \
    "conditional tokens do not become variable or scope names"

FUNCTION_STATIC_ATTRIBUTES="$TMPROOT/function-static-attributes"
make_function_static_fixture "$FUNCTION_STATIC_ATTRIBUTES" \
    $'[[nodiscard]] inline int &f() { static int x; return x; }\n[[nodiscard]] inline int &g() { static int x; return x; }' "" \
    "engine/include/irreden/function_static.hpp:f:x|engine/include/irreden/function_static.hpp:g:x"
function_static_attributes_out=$(run_checker "$FUNCTION_STATIC_ATTRIBUTES")
function_static_attributes_rc=$?
assert_eq "0" "$function_static_attributes_rc" \
    "attributes do not collapse distinct functions into a lambda scope"

FUNCTION_STATIC_VARIABLE_NAMES="$TMPROOT/function-static-variable-names"
make_function_static_fixture "$FUNCTION_STATIC_VARIABLE_NAMES" \
    $'inline void f() { static char buf[kSize]; static std::function<void()> cb; }' "" \
    "engine/include/irreden/function_static.hpp:f:buf|engine/include/irreden/function_static.hpp:f:cb"
function_static_variable_names_out=$(run_checker "$FUNCTION_STATIC_VARIABLE_NAMES")
function_static_variable_names_rc=$?
assert_eq "0" "$function_static_variable_names_rc" \
    "array bounds and function template arguments do not replace variable names"

FUNCTION_STATIC_LITERALS="$TMPROOT/function-static-literals"
make_function_static_fixture "$FUNCTION_STATIC_LITERALS" \
    $'inline void f() { char close = \'}\'; const char *open = "{"; const char *raw = R"tag({})tag"; static int x; }'
function_static_literals_out=$(run_checker "$FUNCTION_STATIC_LITERALS")
function_static_literals_rc=$?
assert_eq "1" "$function_static_literals_rc" \
    "braces in char, string, and raw-string literals do not desynchronize scope"
assert_contains "$function_static_literals_out" ":f:x" \
    "the static after brace-bearing literals keeps its function label"
assert_absent "$function_static_literals_out" "brace-scope parser desynchronized" \
    "brace-bearing literals stay invisible to the scope stack"

FUNCTION_STATIC_UNBALANCED="$TMPROOT/function-static-unbalanced"
make_function_static_fixture "$FUNCTION_STATIC_UNBALANCED" \
    'inline void f() { static const int x = 1;'
function_static_unbalanced_out=$(run_checker "$FUNCTION_STATIC_UNBALANCED")
function_static_unbalanced_rc=$?
assert_eq "1" "$function_static_unbalanced_rc" "an unbalanced header fails closed"
assert_contains "$function_static_unbalanced_out" "brace-scope parser desynchronized" \
    "desync failure names the parser invariant"

# --- GLSL reserved declarations fail ---------------------------------------
GLSL_DIRTY="$TMPROOT/glsl-dirty"
make_fixture "$GLSL_DIRTY"
cat > "$GLSL_DIRTY/engine/render/src/shaders/no_twin.glsl" <<'EOF'
uint expandIndex(uint c, uint active, uint pLo) {
    float half;
    return c;
}
EOF
glsl_dirty_out=$(run_checker "$GLSL_DIRTY")
glsl_dirty_rc=$?
assert_eq "1" "$glsl_dirty_rc" "reserved GLSL declarations exit 1"
assert_contains "$glsl_dirty_out" "no_twin.glsl:1" \
    "function-parameter failure names its line"
assert_contains "$glsl_dirty_out" "reserved GLSL word 'active' used" \
    "function-parameter failure names the reserved word"
assert_contains "$glsl_dirty_out" "reserved GLSL word 'half' used as" \
    "local-declaration failure names the reserved word"
assert_absent "$glsl_dirty_out" ".metal" \
    "a shader without a Metal twin emits no twin guidance"

# --- a GLSL violation with a Metal twin names both files -------------------
GLSL_TWIN="$TMPROOT/glsl-twin"
make_fixture "$GLSL_TWIN"
cat > "$GLSL_TWIN/engine/render/src/shaders/ir_twin_violation.glsl" <<'EOF'
void main() {
    float active;
}
EOF
cat > "$GLSL_TWIN/engine/render/src/shaders/metal/ir_twin_violation.metal" <<'EOF'
inline float twinViolation() { return 0.0; }
EOF
glsl_twin_out=$(run_checker "$GLSL_TWIN")
glsl_twin_rc=$?
assert_eq "1" "$glsl_twin_rc" "reserved GLSL declaration with a twin exits 1"
assert_contains "$glsl_twin_out" "metal/ir_twin_violation.metal" \
    "failure names the Metal twin that must be renamed"

# --- comments, directives, members, qualifiers, and superstrings pass ------
GLSL_EXEMPT="$TMPROOT/glsl-exempt"
make_fixture "$GLSL_EXEMPT"
cat > "$GLSL_EXEMPT/engine/render/src/shaders/c_fixture_kernel.glsl" <<'EOF'
// float active;
// 128³ samples — float active;
/*
float half;
*/
#define DECLARE(input) input
void main() {
    Example s;
    s.active = 1.0;
    uint activeBits = 0u;
    uint input0 = 0u;
}
layout(packed) buffer Fixture { uint value; } fixture;
EOF
glsl_exempt_out=$(run_checker "$GLSL_EXEMPT")
glsl_exempt_rc=$?
assert_eq "0" "$glsl_exempt_rc" \
    "comments, directives, member access, qualifiers, and superstrings stay exempt"
assert_contains "$glsl_exempt_out" "GLSL reserved-word check scanned 1 shader file(s)" \
    "exemption fixture entered the GLSL scan"

# --- a tree with no GLSL cannot report a vacuous clean ----------------------
GLSL_EMPTY="$TMPROOT/glsl-empty"
make_fixture "$GLSL_EMPTY"
rm "$GLSL_EMPTY/engine/render/src/shaders/c_fixture_kernel.glsl"
glsl_empty_out=$(run_checker "$GLSL_EMPTY")
glsl_empty_rc=$?
assert_eq "1" "$glsl_empty_rc" "zero GLSL files exits 1"
assert_contains "$glsl_empty_out" "collected 0 shader file(s)" \
    "zero-population failure explains the broken scope"

# --- usage guard ------------------------------------------------------------
noroot_out=$(cmake -P "$CHECKER" 2>&1)
noroot_rc=$?
assert_eq "1" "$noroot_rc" "missing PROJECT_ROOT exits 1"
assert_contains "$noroot_out" "PROJECT_ROOT is required" \
    "missing PROJECT_ROOT explains itself"


# ===========================================================================
# Checker include-set census
# ===========================================================================
#
# Everything above drives the shim and asserts what it FINDS. This section
# asserts what it RUNS. The shim is the only path CI executes — quality.yml,
# the `lint` target's sole route, is retired — so a checker wired only
# into `irreden_add_quality_targets` (a `-P` invocation, no shim `include()`)
# ships CI-inert while its rule doc still claims "enforced".
#
# The population is derived from a cmake/run_*check*.cmake glob, never from the
# shim's own includes and never from make_fixture's copy list: a domain computed
# from the thing under test is invisible to both a green run and its positive
# control. The glob IS the domain, so a checker named outside it stays
# invisible — that is the accepted tradeoff, not a defect.

# checker_includes <cmake-file> — one line per include() call, printing that
# call's first argument (the file include() actually loads). The whole file is
# joined first so a wrapped `include(\n  "...")` still reads as one call, which
# is what keeps the guard from being defeated by reformatting: a matcher that
# reads one line at a time misses a wrapped call, here in the wiring dimension.
#
# This is a LEXER over CMake command invocations, not a regex over stripped
# text, because the two questions it has to answer are one question: "where
# does a comment start" and "where does a command start" are both answered by
# knowing which argument you are inside. Strip-then-match cannot know that, so
# it needs a new special case per comment-adjacent grammar rule and is never
# done. Every clause below is a false-signal guard whose direction is named:
#
#   - COMMENTS, both CMake forms, in CMake lexical order. At a `#` outside any
#     argument, a following `[=*[` opens a BRACKET comment through the matching
#     `]=*]`, anything else is a line comment to the newline. Order is
#     load-bearing both ways: line-comments-first makes a `#[[` opener vanish
#     and a CI-inert include read as live (false CLEAN); brackets-first lets a
#     `#[[` written inside a line comment swallow the live include()s after it
#     (false RED). One control each, below.
#   - QUOTED and BRACKET ARGUMENTS, where `#` is an ordinary character. cmake
#     4.3.1 executes `include("…/run_alpha#tag_check.cmake")`, `include([[…#…]])`
#     and an escaped `\#` in an unquoted argument; a lexer that opens a comment
#     at those `#`s drops the rest of the line and reports a correctly-wired
#     checker as CI-inert (false RED). Same state, opposite direction: an
#     include() spelled INSIDE a quoted or bracket argument — `message(STATUS
#     "… include(\"…/run_beta_check.cmake\")")` — is data, and cmake does NOT
#     execute it, so counting it would silently satisfy the census with wiring
#     that does not exist (false CLEAN). Tracking argument state is what answers
#     both; neither direction is reachable from the other design.
#   - COMMAND NAME, matched case-insensitively (CMake rule) and only as a whole
#     identifier. A case-sensitive match reports a shim spelling `INCLUDE(...)`
#     — which CMake executes — as unwired (false RED); a boundary-less match
#     lets `my_include(...)` — which it does not — satisfy the census (false
#     CLEAN).
#
# An unterminated bracket comment, quote, or argument list is a file CMake
# rejects outright, so nothing after that point runs and the scan stops there.
#
# Still NOT interpreted, by design (see census_missing_includes): if()
# conditionality, and a path assembled through a variable rather than spelled.
checker_includes() {
    awk '
        function is_id(ch) { return ch != "" && ch ~ /[A-Za-z0-9_]/ }
        function is_ws(ch) { return ch == " " || ch == "\t" || ch == "\r" || ch == "\n" }

        # bracket_open(p) — 1 when p starts a `[=*[` opener, setting BEQ to its
        # run of "=" so the caller can build the matching closer. Any number of
        # "=" is legal, and the count has to match, so the delimiter is carried
        # rather than assumed.
        function bracket_open(p,   r) {
            if (substr(BUF, p, 1) != "[") return 0
            r = p + 1
            BEQ = ""
            while (substr(BUF, r, 1) == "=") { BEQ = BEQ "="; r++ }
            return substr(BUF, r, 1) == "["
        }

        # skip_comment(p) — p indexes a "#" known to be outside any argument.
        # Returns the index past the comment, or 0 when unterminated.
        function skip_comment(p,   r, q, closer) {
            if (bracket_open(p + 1)) {
                closer = "]" BEQ "]"
                r = p + 1 + length(BEQ) + 2
                q = index(substr(BUF, r), closer)
                if (q == 0) return 0
                return r + q - 1 + length(closer)
            }
            q = index(substr(BUF, p), "\n")
            if (q == 0) return 0
            return p + q
        }

        # read_quoted(p) — p indexes the opening quote. Sets VAL to the value
        # with escapes resolved; returns the index past the closing quote, or 0.
        # A backslash escapes the next character, so an escaped quote does not
        # close the argument and an escaped newline is a line continuation.
        function read_quoted(p,   ch, out) {
            out = ""
            p++
            while (p <= NBUF) {
                ch = substr(BUF, p, 1)
                if (ch == "\\") {
                    ch = substr(BUF, p + 1, 1)
                    if (ch != "\n") out = out ch
                    p += 2
                    continue
                }
                if (ch == "\"") { VAL = out; return p + 1 }
                out = out ch
                p++
            }
            return 0
        }

        # read_unquoted(p) — an unquoted argument ends at whitespace, a paren, a
        # quote, or an unescaped "#" (which starts a comment, exactly as CMake
        # reads it). Escapes are resolved, so `\#` stays part of the value.
        function read_unquoted(p,   ch, out) {
            out = ""
            while (p <= NBUF) {
                ch = substr(BUF, p, 1)
                if (ch == "\\") {
                    ch = substr(BUF, p + 1, 1)
                    if (ch != "\n") out = out ch
                    p += 2
                    continue
                }
                if (is_ws(ch)) break
                if (ch == "(" || ch == ")" || ch == "\"" || ch == "#") break
                out = out ch
                p++
            }
            VAL = out
            return p
        }

        # read_args(p, name) — p indexes just past a command open paren. Walks
        # to the matching close, and for include() prints the FIRST argument:
        # that is the file loaded, and the rest of the signature (OPTIONAL,
        # RESULT_VARIABLE ...) is not a path. Nested parens are tracked because
        # a command like if(NOT (A AND B)) carries them inside its own list.
        # Returns the index past the close paren, or 0 when it never closes.
        function read_args(p, name,   depth, ch, first, got, start, q, closer) {
            depth = 1
            got = 0
            first = ""
            while (p <= NBUF) {
                ch = substr(BUF, p, 1)
                if (ch == "#") { p = skip_comment(p); if (p == 0) return 0; continue }
                if (is_ws(ch)) { p++; continue }
                if (ch == "(") { depth++; p++; continue }
                if (ch == ")") {
                    depth--
                    p++
                    if (depth == 0) {
                        if (name == "include" && got && first != "") print first
                        return p
                    }
                    continue
                }
                VAL = ""
                if (ch == "\"") {
                    p = read_quoted(p)
                    if (p == 0) return 0
                } else if (bracket_open(p)) {
                    closer = "]" BEQ "]"
                    start = p + length(BEQ) + 2
                    q = index(substr(BUF, start), closer)
                    if (q == 0) return 0
                    VAL = substr(BUF, start, q - 1)
                    p = start + q - 1 + length(closer)
                } else {
                    p = read_unquoted(p)
                }
                if (!got) { first = VAL; got = 1 }
            }
            return 0
        }

        { buf = buf $0 "\n" }
        END {
            BUF = buf
            NBUF = length(BUF)
            i = 1
            while (i <= NBUF) {
                ch = substr(BUF, i, 1)
                if (ch == "#") { i = skip_comment(i); if (i == 0) break; continue }
                if (ch ~ /[A-Za-z_]/) {
                    # A whole identifier, consumed from its first character, is
                    # what makes the name boundary structural instead of a regex
                    # anchor: my_include is read as one name and compared as one.
                    j = i
                    while (j <= NBUF && is_id(substr(BUF, j, 1))) j++
                    nm = tolower(substr(BUF, i, j - i))
                    k = j
                    while (k <= NBUF) {
                        ch = substr(BUF, k, 1)
                        if (ch == "#") { k = skip_comment(k); if (k == 0) { k = 0; break }; continue }
                        if (is_ws(ch)) { k++; continue }
                        break
                    }
                    if (k == 0) break
                    if (substr(BUF, k, 1) == "(") {
                        i = read_args(k + 1, nm)
                        if (i == 0) break
                        continue
                    }
                    i = j
                    continue
                }
                i++
            }
        }
    ' "$1"
}

# census_population <root> — the basename of every checker the glob finds
# under <root>/cmake, excluding the shim itself. The exclusion is a literal
# one-liner on purpose: a second standalone shim is expected, and the day a
# checker belongs to THAT shim this guard would otherwise demand its include
# in the wrong one. A one-line exclusion is trivial to extend; a derived one
# is not.
census_population() {
    local root="$1" f base
    for f in "$root"/cmake/run_*check*.cmake; do
        [[ -f "$f" ]] || continue
        base=$(basename "$f")
        [[ "$base" == "run_header_checks_standalone.cmake" ]] && continue
        echo "$base"
    done
}

# census_is_vacuous <root> — true when the glob finds no checker besides the
# shim. That shape makes the include-set assertion pass while checking
# nothing, so it has to read as a failure rather than a clean run.
census_is_vacuous() {
    [[ -z "$(census_population "$1")" ]]
}

# census_missing_includes <root> — one line per checker in the population that
# the shim does not directly include(). Empty output means the include set is
# complete.
#
# An include-set guard, not a CMake interpreter: it does not evaluate whether
# an include sits inside a false if() branch. Every shim include today is
# unconditional and side-effecting (no define-then-call indirection), so
# include() presence is a sound proxy for "this checker runs in CI"; the day
# one becomes conditional, that proxy — not this matcher — is what changed.
#
# Matching is on the include argument's BASENAME, at the path boundary — never
# on the ${PROJECT_ROOT} literal the shim happens to spell today. The sibling
# call site in ir_quality_tools.cmake spells the same files
# -P "${PROJECT_SOURCE_DIR}/cmake/<name>", and a shim refactor to
# ${CMAKE_CURRENT_LIST_DIR} is legitimate; pinning the root literal would turn
# this guard red on a correctly-wired checker — the mirror image of the
# formatter-defeatable false negative the header executor's own guard avoids.
# The boundary anchor is also what keeps a longer lookalike name
# (run_x_check_v2.cmake) from satisfying run_x_check.cmake.
census_missing_includes() {
    local root="$1"
    # Separate statement on purpose: bash expands every word of a `local`
    # command before any of its assignments take effect, so `local root="$1"
    # shim="$root/..."` reads the CALLER's root, not this one.
    local shim="$root/cmake/run_header_checks_standalone.cmake"
    local -a included=()
    local arg checker base found
    if [[ ! -f "$shim" ]]; then
        echo "MISSING-SHIM:$shim"
        return 0
    fi
    while IFS= read -r arg; do
        [[ -n "$arg" ]] && included+=("${arg##*/}")
    done < <(checker_includes "$shim")
    while IFS= read -r checker; do
        [[ -n "$checker" ]] || continue
        found=0
        for base in ${included[@]+"${included[@]}"}; do
            [[ "$base" == "$checker" ]] && { found=1; break; }
        done
        [[ "$found" -eq 0 ]] && echo "$checker"
    done < <(census_population "$root")
    return 0
}

# assert_census_clean <root> <msg> — the failure branch names the orphans,
# since "which checker is CI-inert" is the whole answer this arm exists to give.
assert_census_clean() {
    local root="$1" msg="$2" missing
    missing=$(census_missing_includes "$root")
    if [[ -z "$missing" ]]; then
        ok "$msg"
    else
        bad "$msg"
        echo "        present in cmake/ but never include()d by the shim —"
        echo "        these run only via the header-checks/lint targets, which have no CI path:"
        printf '%s\n' "$missing" | sed 's/^/          | /'
    fi
}

# make_census_fixture <root> — a hermetic copy of the REAL checker population
# plus the real shim. Copied by glob, not by name list, so a checker added to
# the tree is carried here without editing any fixture-copy list.
make_census_fixture() {
    local root="$1"
    mkdir -p "$root/cmake"
    cp "$SCRIPT_DIR"/cmake/run_*check*.cmake "$root/cmake/"
}

# make_synthetic_census_fixture <root> <shim-body> — two stand-in checkers and
# a shim whose include set the arm dictates. The matcher-semantics arms use
# this rather than mutating a copy of the real shim: the property under test is
# how an include is SPELLED, and a synthetic shim states each spelling outright
# instead of reaching it through a sed rewrite.
make_synthetic_census_fixture() {
    local root="$1" shim_body="$2"
    mkdir -p "$root/cmake"
    : > "$root/cmake/run_alpha_check.cmake"
    : > "$root/cmake/run_beta_check.cmake"
    printf '%s\n' "$shim_body" > "$root/cmake/run_header_checks_standalone.cmake"
}

# --- the source tree's own include set is complete --------------------------
# The guard arm, and the only one that reads the live repo. Every mutation arm
# below works on a temp copy — nothing in this suite writes into cmake/.
census_count=0
while IFS= read -r _census_entry; do
    [[ -n "$_census_entry" ]] && census_count=$((census_count + 1))
done < <(census_population "$SCRIPT_DIR")

if census_is_vacuous "$SCRIPT_DIR"; then
    bad "cmake/run_*check*.cmake finds no checker besides the shim — the glob broke, and the census below would pass vacuously"
else
    ok "census domain is non-empty: $census_count checker(s) besides the shim"
fi
assert_census_clean "$SCRIPT_DIR" \
    "every cmake/run_*check*.cmake is include()d by run_header_checks_standalone.cmake"

# --- a hermetic copy of that same population is clean too -------------------
# Pins that the census reads its <root> argument rather than the repo root it
# was first written against; every arm below depends on that.
CENSUS_CLEAN="$TMPROOT/census-clean"
make_census_fixture "$CENSUS_CLEAN"
assert_census_clean "$CENSUS_CLEAN" "a temp copy of the real cmake/ censuses clean"

# --- a checker born without a shim include is named -------------------------
# The discriminating control. Deleting an existing include is the other
# mutation, but ~39 of the scratch-behaviour arms above fire on it first — this
# shape fires nothing else, so it is the one that proves THIS arm works.
CENSUS_ORPHAN="$TMPROOT/census-orphan"
make_census_fixture "$CENSUS_ORPHAN"
cat > "$CENSUS_ORPHAN/cmake/run_fixture_orphan_check.cmake" <<'EOF'
message(FATAL_ERROR "FIXTURE_ORPHAN_PROBE fired")
EOF
orphan_missing=$(census_missing_includes "$CENSUS_ORPHAN")
assert_contains "$orphan_missing" "run_fixture_orphan_check.cmake" \
    "a checker added to cmake/ with no shim include is named by the census"
assert_absent "$orphan_missing" "run_metal_scratch_consumer_check.cmake" \
    "correctly-wired checkers are not swept up with it"
rm "$CENSUS_ORPHAN/cmake/run_fixture_orphan_check.cmake"
assert_census_clean "$CENSUS_ORPHAN" "removing the injected checker restores a clean census"

# --- a root with no shim at all is reported, not silently clean -------------
CENSUS_NOSHIM="$TMPROOT/census-noshim"
mkdir -p "$CENSUS_NOSHIM/cmake"
cp "$SCRIPT_DIR/cmake/run_metal_kernel_registry_check.cmake" "$CENSUS_NOSHIM/cmake/"
assert_contains "$(census_missing_includes "$CENSUS_NOSHIM")" "MISSING-SHIM" \
    "a checker population with no shim beside it reads as unwired, not as clean"

# --- an empty population reads as vacuous, not as clean ---------------------
CENSUS_EMPTY="$TMPROOT/census-empty"
mkdir -p "$CENSUS_EMPTY/cmake"
cp "$CHECKER" "$CENSUS_EMPTY/cmake/"
if census_is_vacuous "$CENSUS_EMPTY"; then
    ok "a cmake/ holding only the shim is detected as an empty population"
else
    bad "a cmake/ holding only the shim was not detected as an empty population"
fi
assert_eq "" "$(census_missing_includes "$CENSUS_EMPTY")" \
    "the include-set assertion alone would have called that tree clean"

# --- a commented-out include reads as absent --------------------------------
# Same contract the registry-side guard holds: a disabled wiring line never
# reaches the executed path, so it must not satisfy the guard.
CENSUS_COMMENTED="$TMPROOT/census-commented"
make_synthetic_census_fixture "$CENSUS_COMMENTED" 'include("${PROJECT_ROOT}/cmake/run_alpha_check.cmake")
# include("${PROJECT_ROOT}/cmake/run_beta_check.cmake")'
commented_missing=$(census_missing_includes "$CENSUS_COMMENTED")
assert_contains "$commented_missing" "run_beta_check.cmake" \
    "a commented-out include does not satisfy the census"
assert_absent "$commented_missing" "run_alpha_check.cmake" \
    "the live include in the same shim still satisfies it"

# --- a bracket-commented include reads as absent too ------------------------
# CMake's other comment form. `#[[ ... ]]` comments out everything through the
# matching close, across lines, so an include inside one never runs and must
# not satisfy the census either. Measured against cmake 4.3.1: this fixture
# runs alpha and not beta.
CENSUS_BRACKET="$TMPROOT/census-bracket"
make_synthetic_census_fixture "$CENSUS_BRACKET" 'include("${PROJECT_ROOT}/cmake/run_alpha_check.cmake")
#[[
include("${PROJECT_ROOT}/cmake/run_beta_check.cmake")
]]'
bracket_missing=$(census_missing_includes "$CENSUS_BRACKET")
assert_contains "$bracket_missing" "run_beta_check.cmake" \
    "an include inside a #[[ ]] bracket comment does not satisfy the census"
assert_absent "$bracket_missing" "run_alpha_check.cmake" \
    "the live include outside the bracket comment still satisfies it"

# --- the =-delimited bracket form is stripped as well -----------------------
# `#[==[ ... ]==]` is the same comment with a longer delimiter, and any number
# of `=` is legal. A matcher taught only the bare `#[[` spelling leaves this
# one's include reading as live — the same false pass one delimiter over.
CENSUS_BRACKET_EQ="$TMPROOT/census-bracket-eq"
make_synthetic_census_fixture "$CENSUS_BRACKET_EQ" '#[==[
include("${PROJECT_ROOT}/cmake/run_beta_check.cmake")
]==]
include("${PROJECT_ROOT}/cmake/run_alpha_check.cmake")'
bracket_eq_missing=$(census_missing_includes "$CENSUS_BRACKET_EQ")
assert_contains "$bracket_eq_missing" "run_beta_check.cmake" \
    "an include inside a #[==[ ]==] bracket comment does not satisfy the census"
assert_absent "$bracket_eq_missing" "run_alpha_check.cmake" \
    "the include after the bracket comment closes is still read"

# --- a `#[[` inside a LINE comment is not a bracket opener ------------------
# The opposite-direction control, and the one that discriminates between
# stripping the two forms in CMake's order and stripping brackets first: a
# matcher that scans for `#[[` before resolving line comments opens a bracket
# here, runs it to the `]]` two lines down, and reports the correctly-wired
# alpha as CI-inert. cmake 4.3.1 runs both includes in this fixture.
CENSUS_BRACKET_INLINE="$TMPROOT/census-bracket-inline"
make_synthetic_census_fixture "$CENSUS_BRACKET_INLINE" '# a note mentioning #[[ as prose
include("${PROJECT_ROOT}/cmake/run_alpha_check.cmake")
# ]] closes the note, not a comment block
include("${PROJECT_ROOT}/cmake/run_beta_check.cmake")'
assert_census_clean "$CENSUS_BRACKET_INLINE" \
    "a #[[ inside a line comment does not open a bracket comment"

# --- command names are case-insensitive, as CMake's are ---------------------
# cmake 4.3.1 executes `INCLUDE(...)` and `Include(...)` exactly as it does the
# lowercase spelling, so a case-sensitive matcher reports a correctly-wired
# checker as CI-inert — the false-POSITIVE direction, which turns the gate red
# on a shim nobody broke.
CENSUS_CASE="$TMPROOT/census-case"
make_synthetic_census_fixture "$CENSUS_CASE" 'INCLUDE("${PROJECT_ROOT}/cmake/run_alpha_check.cmake")
Include("${PROJECT_ROOT}/cmake/run_beta_check.cmake")'
assert_census_clean "$CENSUS_CASE" \
    "INCLUDE() and Include() satisfy the census, as CMake executes them"

# --- but only at a command-name boundary ------------------------------------
# The other direction, and the reason the case fix is anchored rather than a
# bare tolower(): `my_include(...)` is a different command (CMake rejects it
# outright unless something defines it), so a census it satisfies is clean
# about wiring the shim never routes through include().
CENSUS_NAMEBOUND="$TMPROOT/census-namebound"
make_synthetic_census_fixture "$CENSUS_NAMEBOUND" 'include("${PROJECT_ROOT}/cmake/run_alpha_check.cmake")
my_include("${PROJECT_ROOT}/cmake/run_beta_check.cmake")'
namebound_missing=$(census_missing_includes "$CENSUS_NAMEBOUND")
assert_contains "$namebound_missing" "run_beta_check.cmake" \
    "a command whose name merely ends in include() does not satisfy the census"
assert_absent "$namebound_missing" "run_alpha_check.cmake" \
    "the real include() in the same shim still satisfies it"

# --- a `#` inside a QUOTED argument is not a comment -------------------------
# cmake 4.3.1 runs both includes in this fixture: inside a quoted argument `#`
# is an ordinary character, so the checker filename carrying one is loaded. A
# lexer that opens a line comment there drops the rest of the line, the
# include() never closes, and the census calls a correctly-wired checker
# CI-inert — the false-RED direction, the gate going red on a shim nobody broke.
CENSUS_QUOTED_HASH="$TMPROOT/census-quoted-hash"
make_synthetic_census_fixture "$CENSUS_QUOTED_HASH" 'include("${PROJECT_ROOT}/cmake/run_alpha#tag_check.cmake")
include("${PROJECT_ROOT}/cmake/run_beta_check.cmake")'
: > "$CENSUS_QUOTED_HASH/cmake/run_alpha#tag_check.cmake"
rm -f "$CENSUS_QUOTED_HASH/cmake/run_alpha_check.cmake"
assert_census_clean "$CENSUS_QUOTED_HASH" \
    "a # inside a quoted include() argument does not read as a comment"

# --- nor inside a BRACKET argument ------------------------------------------
# The other argument form where `#` is literal; cmake runs this include too.
# The path is spelled literally rather than through ${PROJECT_ROOT} because a
# bracket argument suppresses variable expansion — `include([[${PROJECT_ROOT}/…]])`
# looks for a file named with the braces intact and errors out. That is a real
# CMake rule, not a census limit, and it fails LOUDLY (include() on a missing
# file is a hard error), so the census is not the thing that has to catch it;
# using the variable here would have made this arm assert a spelling no shim
# can use. Basename matching is what makes the literal root harmless.
CENSUS_BRACKET_ARG="$TMPROOT/census-bracket-arg"
make_synthetic_census_fixture "$CENSUS_BRACKET_ARG" 'include([[/opt/checks/run_alpha#tag_check.cmake]])
include("${PROJECT_ROOT}/cmake/run_beta_check.cmake")'
: > "$CENSUS_BRACKET_ARG/cmake/run_alpha#tag_check.cmake"
rm -f "$CENSUS_BRACKET_ARG/cmake/run_alpha_check.cmake"
assert_census_clean "$CENSUS_BRACKET_ARG" \
    "a # inside a [[ ]] bracket include() argument does not read as a comment"

# --- nor an ESCAPED `#` in an unquoted argument ------------------------------
# The third spelling CMake accepts, and the one with no delimiter to key on:
# the backslash is the whole signal, so a lexer that resolves escapes only
# inside quotes still truncates here.
CENSUS_ESCAPED_HASH="$TMPROOT/census-escaped-hash"
make_synthetic_census_fixture "$CENSUS_ESCAPED_HASH" 'include(${PROJECT_ROOT}/cmake/run_alpha\#tag_check.cmake)
include("${PROJECT_ROOT}/cmake/run_beta_check.cmake")'
: > "$CENSUS_ESCAPED_HASH/cmake/run_alpha#tag_check.cmake"
rm -f "$CENSUS_ESCAPED_HASH/cmake/run_alpha_check.cmake"
assert_census_clean "$CENSUS_ESCAPED_HASH" \
    "an escaped \\# in an unquoted include() argument does not read as a comment"

# --- a quoted `#[[` does not open a bracket comment either -------------------
# Worse than losing a line: mis-read as an opener it runs to the next `]]` —
# which may be nowhere — and swallows every include() after it. Pairs with the
# line-comment version of the same control above; that one proves the ORDER of
# the two comment forms, this one proves comments are not recognized inside an
# argument at all.
CENSUS_QUOTED_OPENER="$TMPROOT/census-quoted-opener"
make_synthetic_census_fixture "$CENSUS_QUOTED_OPENER" 'message(STATUS "the docs mention #[[ inline")
include("${PROJECT_ROOT}/cmake/run_alpha_check.cmake")
include("${PROJECT_ROOT}/cmake/run_beta_check.cmake")'
assert_census_clean "$CENSUS_QUOTED_OPENER" \
    "a #[[ inside a quoted argument does not open a bracket comment"

# --- a multi-line quoted argument keeps its `#` literal ----------------------
# CMake quoted arguments span newlines, so the closing quote can be lines away
# and "to the end of the line" is not a bound on the argument. Measured: cmake
# runs both includes here.
CENSUS_MULTILINE_QUOTE="$TMPROOT/census-multiline-quote"
make_synthetic_census_fixture "$CENSUS_MULTILINE_QUOTE" 'message(STATUS "line one # not a comment
line two")
include("${PROJECT_ROOT}/cmake/run_alpha_check.cmake")
include("${PROJECT_ROOT}/cmake/run_beta_check.cmake")'
assert_census_clean "$CENSUS_MULTILINE_QUOTE" \
    "a # inside a multi-line quoted argument does not read as a comment"

# --- an escaped quote does not close its argument ---------------------------
# The state that makes the two arms above discriminating: get the escape wrong
# and the argument ends early, putting the rest of a message() back at top
# level where its text is scanned for commands.
CENSUS_ESCAPED_QUOTE="$TMPROOT/census-escaped-quote"
make_synthetic_census_fixture "$CENSUS_ESCAPED_QUOTE" 'message(STATUS "an escaped \" quote # still inside")
include("${PROJECT_ROOT}/cmake/run_alpha_check.cmake")
include("${PROJECT_ROOT}/cmake/run_beta_check.cmake")'
assert_census_clean "$CENSUS_ESCAPED_QUOTE" \
    "an escaped quote does not close its argument"

# --- an include() spelled inside a quoted argument is data, not wiring -------
# The false-CLEAN direction of the same argument-state tracking, and the one
# the guard exists to catch: cmake does NOT load beta here — the text is a
# message() payload. A matcher that counts it reports the shim as fully wired
# while that checker never runs in CI.
# The inner call is spelled with an UNQUOTED path on purpose: with escaped
# quotes around it, a matcher that counted the call would still emit a value
# carrying a stray `"` and miss the basename — so the arm would pass without
# the property it names ever being exercised. Measured: cmake prints this text
# and does not load beta.
CENSUS_QUOTED_CALL="$TMPROOT/census-quoted-call"
make_synthetic_census_fixture "$CENSUS_QUOTED_CALL" 'include("${PROJECT_ROOT}/cmake/run_alpha_check.cmake")
message(STATUS "sample: include(${PROJECT_ROOT}/cmake/run_beta_check.cmake)")'
quoted_call_missing=$(census_missing_includes "$CENSUS_QUOTED_CALL")
assert_contains "$quoted_call_missing" "run_beta_check.cmake" \
    "an include() inside a quoted argument does not satisfy the census"
assert_absent "$quoted_call_missing" "run_alpha_check.cmake" \
    "the real include() beside it still satisfies the census"

# --- nor one inside a bracket argument --------------------------------------
# Same direction, the other argument form — and the one where no escaping hides
# the call, so a lexer that skips quotes but not brackets still counts it.
CENSUS_BRACKET_CALL="$TMPROOT/census-bracket-call"
make_synthetic_census_fixture "$CENSUS_BRACKET_CALL" 'include("${PROJECT_ROOT}/cmake/run_alpha_check.cmake")
message(STATUS [[sample: include("${PROJECT_ROOT}/cmake/run_beta_check.cmake")]])'
bracket_call_missing=$(census_missing_includes "$CENSUS_BRACKET_CALL")
assert_contains "$bracket_call_missing" "run_beta_check.cmake" \
    "an include() inside a bracket argument does not satisfy the census"
assert_absent "$bracket_call_missing" "run_alpha_check.cmake" \
    "the real include() beside it still satisfies the census"

# --- only the FIRST include() argument is the file --------------------------
# include(<file> [OPTIONAL] [RESULT_VARIABLE <var>]) — the trailing keywords are
# not paths, and a matcher that pools every argument would let a RESULT_VARIABLE
# named after a checker clear it. Here alpha is genuinely loaded and beta only
# names a variable; cmake loads alpha alone.
CENSUS_FIRST_ARG="$TMPROOT/census-first-arg"
make_synthetic_census_fixture "$CENSUS_FIRST_ARG" 'include("${PROJECT_ROOT}/cmake/run_alpha_check.cmake" OPTIONAL RESULT_VARIABLE run_beta_check.cmake)'
first_arg_missing=$(census_missing_includes "$CENSUS_FIRST_ARG")
assert_contains "$first_arg_missing" "run_beta_check.cmake" \
    "a trailing include() keyword argument does not satisfy the census"
assert_absent "$first_arg_missing" "run_alpha_check.cmake" \
    "the first argument of that same include() still satisfies it"

# --- a comment INSIDE an argument list is still a comment -------------------
# The complement of the arms above: comments are recognized between arguments,
# just not inside one. cmake accepts this and loads both checkers.
CENSUS_ARGLIST_COMMENT="$TMPROOT/census-arglist-comment"
make_synthetic_census_fixture "$CENSUS_ARGLIST_COMMENT" 'include( # which checker, and why
    "${PROJECT_ROOT}/cmake/run_alpha_check.cmake")
include("${PROJECT_ROOT}/cmake/run_beta_check.cmake")'
assert_census_clean "$CENSUS_ARGLIST_COMMENT" \
    "a comment between include() arguments is still stripped"

# --- a nested paren does not end the argument list --------------------------
# if(NOT (A AND B)) is ordinary CMake, and a depth-blind scan returns to top
# level at the inner close paren — putting the REST of that same argument list
# where top level reads it. The rest here is a quoted `#[[`, which at top level
# opens a bracket comment that never closes, so the scan stops and BOTH live
# includes below vanish. A plain nested paren is NOT enough to show this, so do
# not simplify the fixture to one: the scan re-synchronizes at the next command
# and the census comes out clean with or without depth tracking. cmake 4.3.1
# runs both includes here. Both sit OUTSIDE the conditional on purpose: the property
# is scan synchronization, not what the census does with a conditional include
# (it does not evaluate one, and census_missing_includes says so).
CENSUS_NESTED_PAREN="$TMPROOT/census-nested-paren"
make_synthetic_census_fixture "$CENSUS_NESTED_PAREN" 'if(NOT (DEFINED SOME_VAR AND DEFINED SOME_OTHER) AND "doc mentions #[[ here")
endif()
include("${PROJECT_ROOT}/cmake/run_alpha_check.cmake")
include("${PROJECT_ROOT}/cmake/run_beta_check.cmake")'
assert_census_clean "$CENSUS_NESTED_PAREN" \
    "a nested paren in an earlier command does not desynchronize the scan"

# --- prose mentions and lookalike filenames do not satisfy it ---------------
# The real shim's header comment names all three of its checkers, so a
# substring search over the file is a guaranteed false pass.
CENSUS_LOOKALIKE="$TMPROOT/census-lookalike"
make_synthetic_census_fixture "$CENSUS_LOOKALIKE" '# Delegates to run_alpha_check.cmake and run_beta_check.cmake.
include("${PROJECT_ROOT}/cmake/run_alpha_check.cmake")
include("${PROJECT_ROOT}/cmake/run_beta_check_v2.cmake")'
lookalike_missing=$(census_missing_includes "$CENSUS_LOOKALIKE")
assert_contains "$lookalike_missing" "run_beta_check.cmake" \
    "a prose mention plus a longer lookalike include does not satisfy the census"
assert_absent "$lookalike_missing" "run_alpha_check.cmake" \
    "the prose mention is not what cleared alpha — its real include is"

# --- an alternate root spelling is still a direct include -------------------
# Guards the mirror-image failure: a false POSITIVE that turns red on a
# correctly-wired checker the day someone refactors the shim's path variable.
CENSUS_ALTROOT="$TMPROOT/census-altroot"
make_synthetic_census_fixture "$CENSUS_ALTROOT" 'include("${CMAKE_CURRENT_LIST_DIR}/run_alpha_check.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/run_beta_check.cmake")'
assert_census_clean "$CENSUS_ALTROOT" \
    "\${CMAKE_CURRENT_LIST_DIR} spelling still reads as a direct include"

# --- an include wrapped across lines is still a direct include --------------
# No cmake formatter is configured in-tree today, so this is insurance rather
# than a live hazard — but it is the exact shape that made the header executor
# formatter-defeatable, one artifact over.
CENSUS_WRAPPED="$TMPROOT/census-wrapped"
make_synthetic_census_fixture "$CENSUS_WRAPPED" 'include("${PROJECT_ROOT}/cmake/run_alpha_check.cmake")
include(
    "${PROJECT_ROOT}/cmake/run_beta_check.cmake")'
assert_census_clean "$CENSUS_WRAPPED" \
    "an include() wrapped across lines still reads as a direct include"

# --- header-checks.yml keeps the census reachable ---------------------------
# The census reads cmake/ and never .github/workflows/, so a paths: block that
# stops admitting new checkers, or a source extension the save-inventory
# consumer census searches, would leave those files unchecked with nothing red.
HEADER_CHECKS_WORKFLOW="$SCRIPT_DIR/.github/workflows/header-checks.yml"
SYNTHETIC_CHECKER_PATH="cmake/run_zz_synthetic_check.cmake"

# workflow_paths_globs <file> <section> — the paths: entries under the named
# on: sub-block, unquoted. Same awk shape as test_workflow_paths_sync.sh: stop
# at the first line that is not a "      - " item, so a sibling top-level key
# can never be misread as workflow content.
workflow_paths_globs() {
    awk -v section="$2" '
        $0 ~ "^  " section ":" { in_section=1; next }
        in_section && /^  [a-zA-Z_]+:/ { in_section=0 }
        in_section && /^    paths:/ { in_paths=1; next }
        in_section && in_paths && /^      - / {
            line = $0
            sub(/^      - /, "", line)
            gsub(/"/, "", line)
            gsub(/\047/, "", line)
            print line
            next
        }
        in_section && in_paths { in_paths=0 }
    ' "$1"
}

# workflow_covers_path <file> <section> <path> — true when some paths: entry in
# that block, read as a glob, matches the given tracked-tree path.
workflow_covers_path() {
    local file="$1" section="$2" probe_path="$3" entry
    while IFS= read -r entry; do
        [[ -z "$entry" ]] && continue
        # shellcheck disable=SC2053  # glob match is the point
        [[ "$probe_path" == $entry ]] && return 0
    done < <(workflow_paths_globs "$file" "$section")
    return 1
}

# workflow_covers_new_checker <file> <section> — a filter enumerating today's
# checker names matches nothing here; the production checker glob does.
workflow_covers_new_checker() {
    workflow_covers_path "$1" "$2" "$SYNTHETIC_CHECKER_PATH"
}

if [[ ! -f "$HEADER_CHECKS_WORKFLOW" ]]; then
    bad "header-checks.yml not found at $HEADER_CHECKS_WORKFLOW"
else
    for census_section in push pull_request; do
        if workflow_covers_new_checker "$HEADER_CHECKS_WORKFLOW" "$census_section"; then
            ok "header-checks.yml ${census_section}: paths: covers a checker filename that does not exist yet"
        else
            bad "header-checks.yml ${census_section}: paths: matches no new checker name — a checker added to cmake/ would not trigger the job that runs this census"
        fi
    done

    # census_uncovered <file> <section> — each source extension the consumer
    # census searches, under docs/ or assets/, that the block does not admit.
    census_uncovered() {
        local extension tree
        for extension in ${census_extensions[@]+"${census_extensions[@]}"}; do
            for tree in docs assets; do
                workflow_covers_path "$1" "$2" "$tree/census_probe.$extension" \
                    || echo "$tree/census_probe.$extension"
            done
        done
    }

    mapfile -t census_extensions < <(
        awk '/^set\(consumer_source_globs/ { in_list=1 } in_list { print } in_list && /\)/ { exit }' \
            "$SCRIPT_DIR/cmake/run_save_inventory_population_check.cmake" \
            | grep -oE '"\*\.[a-z]+"' | tr -d '"*.')
    if (( ${#census_extensions[@]} > 1 )); then
        ok "the consumer census lists ${#census_extensions[@]} source extensions"
    else
        bad "no extension read from consumer_source_globs — the coverage arms below would pass vacuously"
    fi
    for census_section in push pull_request; do
        assert_eq "$(census_uncovered "$HEADER_CHECKS_WORKFLOW" "$census_section")" "" \
            "header-checks.yml ${census_section}: paths: covers every census extension under docs/ and assets/"
        if workflow_covers_path "$HEADER_CHECKS_WORKFLOW" "$census_section" docs/design/census_probe.md; then
            bad "header-checks.yml ${census_section}: paths: starts the job on markdown no step reads"
        else
            ok "header-checks.yml ${census_section}: paths: leaves out markdown no step reads"
        fi
    done

    # Negative controls: without the entry an arm above rests on, it must fail.
    CENSUS_WORKFLOW_STRIPPED="$TMPROOT/census-workflow-stripped.yml"
    grep -vF "'**.cmake'" "$HEADER_CHECKS_WORKFLOW" > "$CENSUS_WORKFLOW_STRIPPED"
    CENSUS_WORKFLOW_NO_LUA="$TMPROOT/census-workflow-no-lua.yml"
    grep -vF "'**.lua'" "$HEADER_CHECKS_WORKFLOW" > "$CENSUS_WORKFLOW_NO_LUA"
    for census_section in push pull_request; do
        if workflow_covers_new_checker "$CENSUS_WORKFLOW_STRIPPED" "$census_section"; then
            bad "negative control: a header-checks.yml with no **.cmake filter still read as covered — the arm above cannot fail"
        else
            ok "negative control: stripping the **.cmake filter makes the ${census_section} arm fail"
        fi
        assert_eq "$(census_uncovered "$CENSUS_WORKFLOW_NO_LUA" "$census_section" | tr '\n' ' ')" \
            "docs/census_probe.lua assets/census_probe.lua " \
            "negative control: stripping the **.lua filter is reported for ${census_section}"
    done
fi

summarize "run_header_checks_standalone tests"
