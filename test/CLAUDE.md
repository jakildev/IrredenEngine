# test/ — the engine's GoogleTest suite

Every test in this tree compiles into a **single** `IrredenEngineTest`
executable that links the whole `IrredenEngine` library plus `gtest_main`.
There is no per-module test target: a test can reach any engine header, and
`gtest_discover_tests` registers each test individually with CTest.
Before editing code here, read [`docs/agents/CODE-CONVENTIONS.md`](../docs/agents/CODE-CONVENTIONS.md).

## New test files must be registered by hand

`test/CMakeLists.txt` lists every source explicitly in the
`add_executable(IrredenEngineTest ...)` block — there is no glob. The
`header-checks` pass `cmake/run_test_source_list_check.cmake` fails, naming the
file, on any `test/**/*.cpp` missing from that list.

Add the file to the list under the group matching its directory.

## Where a test goes

Tests live in `test/<area>/`, where `<area>` mirrors the engine module under
test (`engine/math/` → `test/math/`, `engine/script/` → `test/script/`, and
so on). New engine functionality lands with its tests in the matching
subdirectory — reach for `Glob` to see the current set rather than trusting a
list here.

Creation-level unit tests live in `test/editors/<editor>/` and remain in the
single `IrredenEngineTest` executable.

## Build and run

```bash
fleet-build --target IrredenEngineTest
fleet-run IrredenEngineTest                                  # whole suite
fleet-run IrredenEngineTest --gtest_filter='SystemCadenceTest.*'   # one suite
```

`--gtest_filter` takes a `Suite.Test` glob, so `--gtest_filter='*Cadence*'`
narrows by substring across suites. Prefer a filtered run while iterating —
the full suite links and boots every engine subsystem.

## Standard library assertion failures

In Debug builds, a failed container precondition can abort the process.
libstdc++ prints the failed assertion. Apple libc++ in extensive mode can
raise `SIGTRAP` (exit 133) without a message. On macOS, launch
`lldb -- build/IrredenEngineTest --gtest_filter=Suite.Case`, enter `run`,
then use `bt` to find the first caller outside the standard library.

## Sanitizer build

`sanitizer-tests.yml` runs this suite with AddressSanitizer and
UndefinedBehaviorSanitizer. To reproduce a finding on macOS or Linux (Windows
has no sanitizer build):

```bash
fleet-build --sanitize --target IrredenEngineTest      # build-sanitize/, -O1
python3 scripts/sanitizer_tests.py                     # the whole gating run
ctest --preset macos-sanitize-tests -R Suite.Case      # one case, or linux-
```

Use the `ctest` preset for one case, because it sets the sanitizer options. A
direct run on Linux also reports leaks. The run leaves out the cases in
`cmake/sanitizer_test_baseline.txt`; fix the code rather than adding a row.

## Coverage is per new public surface, not per PR

Author coverage **per new public surface the diff adds**, not per PR. "The PR
has a test" is not the bar: a change that covers one surface while shipping
others bare is expected back with `needs-fix` on the uncovered ones (the
`Tests / build` checklist in `.claude/skills/review-pr/SKILL.md` is where this
is enforced at review). Per surface, that means:

- a new Lua binding → a `test/script/lua_*_test.cpp` exercising the sol2 seam;
- a facility with two registration paths → a test through **each** path;
- other new public surface (`ir_*.hpp` API, component, system, serialized
  format) → a test in the matching `test/<area>/`.

The waiver is human-explicit — someone literally says "no tests". Never infer
it.

**Worked example (#2425, per-system cadence).** The change shipped 13 solid
`SystemManager` tests, and still left two surfaces uncovered: the
`IRSystem.*Cadence*` Lua bindings, and the `kCadence` / `kCadenceOffset`
spec-member detection path on `System<N>`. Both are public, both are how
downstream code actually consumes the feature, and "a new test exists" hid
them. Count surfaces, not tests. (Both gaps were backfilled in #2450 —
`LuaCadenceTest` and the `TEST_CADENCE_SPEC_*` specs; the lesson is that they
had to be backfilled at all.)

## Lua seam tests

The C++ API and the Lua binding are **separate surfaces** — a test that drives
`SystemManager` directly proves nothing about the sol2 seam in front of it.
Cover the binding by driving Lua:

```cpp
class MyLuaTest : public testing::Test {
  protected:
    MyLuaTest() { m_lua.bindLuaDrivenEcs(); }

    IRScript::LuaScript m_lua;          // declared FIRST → destroyed LAST
    IREntity::EntityManager m_entity_manager;
    IRSystem::SystemManager m_system_manager;
};

TEST_F(MyLuaTest, BindingIsReachable) {
    auto result = m_lua.lua().safe_script(R"lua(
        return IRSystem.getSystemCadence(0)
    )lua");
    ASSERT_TRUE(result.valid());
}
```

**Member order is load-bearing.** `LuaScript` must be declared before the
managers so it is destroyed *last*: `sol::function` references captured in
dynamic-system bodies call `lua_unref` during manager teardown, which requires
a still-open `lua_State`. Get the order backwards and you get a crash at
fixture teardown, not at the assertion.

Scripts run inline via `safe_script` — assert on `result.valid()`, since a Lua
error otherwise surfaces as a confusing value rather than a failed test. The
`.lua` files in `test/script/` are **not** the general pattern; they are
codegen fixtures (see below).

## Codegen fixtures

`test/script/*.lua` fixtures feed the build-time codegen path and are wired
through `irreden_lua_codegen(IrredenEngineTest SOURCES ... DEFAULT_MODE
CODEGEN)` blocks in `CMakeLists.txt`. Three constraints there are deliberate:

- **`DEFAULT_MODE CODEGEN` is pinned explicitly**, overriding the
  `IR_LUA_ECS_DEFAULT_MODE` cache variable. These tests exist to verify the
  typed-emission path; if the global flag flipped them to EVAL they would
  silently pass while testing nothing.
- **Fixture paths reach the test through compile definitions**, never a
  relative path. The engine `chdir`s to the executable directory at boot but
  the test binary does not, so a relative fixture path resolves differently
  under CTest than under a direct run.
- **Component names stay distinct across the runs** — the `Codegen*` /
  `Sys*` / `Coexist*` / `LodTier*` prefixes. Registry symbols are namespaced
  per run, but `IRComponents::C_<Name>`, `bindLuaType<C_<Name>>`, and the
  attach factory are keyed on the component name, so a name declared by two
  runs would merge those. Since #2609 that is a `duplicate symbol
  'IRScript::CodegenClaims::C_<Name>_declared_by_more_than_one_codegen_run_in_this_binary'`
  link error naming the offender — rename the fixture component, don't relax
  the prefix convention. Since #3091 that is the error's *only* cause: the
  claim definitions moved out of the generated header into the companion
  `_claims.cpp`, so including one run's header from several TUs is fine.

`script/lua_component_codegen_second_tu.cpp` is the #3091 regression lock — a
second TU including `lua_component_codegen_fixtures.hpp` alongside
`lua_component_codegen_test.cpp`. It exists to be *linked*: pre-#3091 the pair
did not. Don't fold its bodies back into the test file.

See [`engine/script/CLAUDE.md`](../engine/script/CLAUDE.md) for the binding
surface itself and the CODEGEN-vs-EVAL split.
