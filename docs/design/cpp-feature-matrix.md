# Toolchain feature matrix: C++20 and C++23 on the three supported hosts

This page records which C++20 and C++23 language and library features compile
on every toolchain the engine supports: Linux gcc-13, native Windows MSYS2
MinGW GCC, and macOS Apple clang. Measured at `master` e94ff3913 on
2026-12-08, with 114 probe translation units, one per feature.

## 1. Result

**70 of the 115 matrix rows are usable on all three hosts; 43 are blocked,
and 2 compile everywhere but are not portable as written (`CAUTION`).**
11 of the usable rows are already proven, at least in part, by engine code
every host builds. The other 59 rest on probes alone.

Three facts decide almost every cell:

1. **Linux pins `g++-13`** (`CMakePresets.json:46-47`, `:74-75`). Everything
   libstdc++ gained in GCC 14 or later is out, even though the Windows
   host's GCC is newer.
2. **macOS is Apple clang 21.0.0 with its SDK's libc++.** libc++ has not
   implemented a large part of the C++23 range adaptors,
   `std::move_only_function`, `constexpr` `<cmath>`, time zones or parallel
   algorithms.
3. **Only Linux has CI.** 25 blocked rows compile on gcc 13 and fail on
   Apple clang, so no build check catches a pull request that uses one; it
   breaks macOS after merge. Section 4 lists them, and a lint fails a pull
   request that uses a section 4a row.

The features most often reached for, by verdict:

| Usable on all three | Blocked |
|---|---|
| concepts, `<=>`, designated initializers, `consteval`, `constinit`, `using enum` | modules, `import std` |
| `std::span`, `std::bit_cast`, `<bit>`, `std::source_location`, `std::format` | `<print>`, `std::mdspan`, `std::flat_map`, `std::flat_set`, `std::generator` |
| `std::ranges` algorithms, the sixteen C++20 views probed, `views::zip`, `ranges::fold_left`, `ranges::contains` | `views::enumerate`, `chunk`, `slide`, `stride`, `cartesian_product`, `ranges::to` |
| `std::expected` and `std::optional`, monadic operations included | deducing `this`, `std::move_only_function`, `std::out_ptr` |
| multidimensional `operator[]`, `if consteval`, `static operator()`, `[[assume]]` | `constexpr` `<cmath>`, `std::stacktrace`, `std::start_lifetime_as` |
| `std::unreachable`, `std::to_underlying`, `std::byteswap` | |
| `std::jthread`, `stop_token`, atomic `wait`/`notify`, `latch`, `barrier`, semaphores | |

## 2. The toolchain floor

| Host | Preset | What the tree pins or records | What was run |
|---|---|---|---|
| Linux / WSL2 | `linux-debug` | `CMAKE_CXX_COMPILER=g++-13` (`CMakePresets.json:46-47`). CI runs `ubuntu-24.04` and `apt-get install gcc-13 g++-13` (`.github/workflows/engine-tests.yml:35`, `:44`; `perf-gate.yml:58`, `:95`). Ubuntu's `noble-updates` package is `13.3.0-6ubuntu2~24.04.1` (packages.ubuntu.com, read 2026-12-08). libstdc++ 13. | Upstream GCC 13.1 and 13.3 on Compiler Explorer, x86-64 Linux: compiled, linked and run. |
| Windows native | `windows-debug` | No compiler in the preset (`CMakePresets.json:10-21`). MSYS2 mingw64 GCC at `C:\msys64\mingw64\bin\c++.exe` (`docs/agents/BUILD.md`, "Windows-native build"); `mingw-w64-x86_64-toolchain  # gcc/g++ >= 13` (`docs/AGENT_FLEET_SETUP.md:300`). The one version on record is "gcc 15.2 / native Windows" in commit 312e46371 (2026-06-29). MSYS2 is a rolling distribution and ships `16.2.0-7` as of 2026-12-08 (packages.msys2.org). | MinGW-w64 GCC 13.1.0 (compile only), 15.2.0 and 16.2.0 (compiled, linked, run) on Compiler Explorer. These are a proxy, see the evidence classes below. |
| macOS | `macos-debug` | No compiler in the preset (`CMakePresets.json:23-34`), no `CMAKE_OSX_DEPLOYMENT_TARGET` anywhere. `engine/profile/CMakeLists.txt:22` names "Apple clang 21 (clang-2100.x)"; commit 78c65a117 (2026-07-20) names "Apple clang 21.0.0, arm64". | A macOS host (Apple clang 21.0.0, arm64): `Apple clang version 21.0.0 (clang-2100.1.1.101)`, SDK 26.5, libc++ `_LIBCPP_VERSION 210106`, default deployment target 26.5, macOS 27.2.1. Every probe compiled, linked and run. |

- **Standard:** `CMAKE_CXX_STANDARD 23`, required (`CMakeLists.txt:34-35`).
  `CMAKE_CXX_EXTENSIONS` is never set, so CMake passes `-std=gnu++23`; every
  probe used that flag.
- **First-party Debug builds** enable `_GLIBCXX_ASSERTIONS` and `_LIBCPP_HARDENING_MODE=_LIBCPP_HARDENING_MODE_EXTENSIVE` through `IrredenEngineFirstParty`.
- **No warning or dialect flags** in first-party CMake: no `-Werror`,
  `-Wall`, `-fno-exceptions`, `-fno-rtti`.
- **Exceptions to C++23:** vendored enkiTS is forced to C++17
  (`engine/job/third_party/enkiTS/CMakeLists.txt:71`). `.bazelrc`
  (`-std=c++20`, a clang 16 include path) belongs to the unused
  `creations/bazel_test` experiment.
- **No Homebrew gcc on the macOS host.** Homebrew LLVM 22.1.1 is installed;
  no preset uses it. It was run as a reference for where upstream libc++
  stands, nothing more.
- **CI coverage:** every workflow runs on an Ubuntu runner.
  `.github/workflows/python-lint.yml:18-22` says Windows coverage lives in
  the fleet's native host lane, and that lane is a post-merge ledger
  (`docs/agents/FLEET-CROSS-HOST-SMOKE.md`, "Ledger, not a gate").

### GCC 16 (non-gating CI)

`.github/workflows/gcc-16.yml` builds `IrredenEngineTest` in the official
`gcc:16` image every day and runs the unit tests. It reports and never fails,
and no verdict on this page depends on it. First reading, 2027-01-01, on
commit 098173766 merged into `master` 83402c311:

```
g++ (GCC) 16.2.0
GCC16 RESULT: toolchain=pass configure=pass build=pass tests=pass warnings=13
```

5433 tests passed, none failed, and 100 were skipped. The 13 warnings are
distinct first-party positions. The count leaves out 430
`-Wstringop-overflow` lines at one place in libstdc++'s
`bits/stl_construct.h`, reached from the `resize` call in
`C_VoxelPool::markCullChunksPending`.

The `gcc 16.2` readings in the Windows column are by proxy (MinGW-w64 on
Compiler Explorer) and do not come from this job.

### Evidence classes

Each matrix cell says `yes` or `NO`, then how it is known.

| Tag | Meaning | Strength |
|---|---|---|
| `in-tree` | First-party code uses it at the cited path, and that host's own build compiles that code: `engine-tests.yml` builds `IrredenEngineTest` on Linux; the Windows fleet host re-blessed the `windows-debug` references of `IRShapeDebug` and `IRCanvasStress` on 2026-11-18 (commits 00b5da049, 824f7af17), which takes a build and a run there, and it runs `IrredenEngineTest` (issue #5180); on macOS the fleet builds `macos-debug` (commit 78c65a117 records a full build under Apple clang 21.0.0). Every cited line entered the tree before those Windows builds. The engine was not rebuilt for this measurement on any host. | Strongest |
| `probed` | Compiled on a macOS host (Apple clang 21.0.0, arm64) with `-std=gnu++23`. The word in brackets is how far the probe went: `syntax`, `link` or `run` (exit 0 after checking results). | Strong, macOS only |
| `probed-remote` | Same probe on Compiler Explorer with upstream GCC 13.1 and 13.3. Same GCC release as CI's package, not Ubuntu's build of it. | Strong |
| `probed-proxy` | Same probe on Compiler Explorer's MinGW-w64 GCC. These are winlibs builds on the UCRT runtime; the engine's MSYS2 `mingw64` environment uses MSVCRT. Both use the posix thread model at 15.2 and 16.2 (MSYS2's PKGBUILD sets `--enable-threads=posix`, read 2026-12-08). The 13.1 build cannot link on Compiler Explorer, so it is compile-only. | Good for headers and language; weaker for anything that touches the runtime |

No cell rests on documentation or memory alone. Two statements rest on
memory and say so: that Ubuntu 24.04 packages `g++-14` at 14.2 (section 3),
and which rows an older Command Line Tools install would lose (limits
below).

The verdicts are for code every host compiles. The Metal backend is compiled
only by Apple clang and the OpenGL backend only by gcc, so a blocked feature
can compile inside one of them. Using it there splits the dialect by
backend.

The Windows cell reads `yes` only when the probe passes on MinGW 13.1 and
15.2. Where it passes on 15.2 and fails on 13.1 the cell says so, and the
verdict blames Linux, because gcc 13 is the same library on both.

### Limits

- **Windows is the weakest column.** The proxy compilers are a different
  packager's build on a different C runtime. For language features and
  header-only library code that difference does not matter. For the
  concurrency rows (`jthread`, atomic `wait`, `latch`, semaphores) and
  `std::format`, a run on the real MSYS2 host would be firmer. The Windows
  host's installed GCC has not been recorded since June 2026.
- **macOS is one machine.** Nothing pins the Apple clang version. An older
  Command Line Tools install has an older libc++ and would lose rows this
  page calls usable. Which rows is from memory, not probed: `[[assume]]`,
  CTAD for alias templates, `std::atomic_ref`, `ranges::find_last`,
  `ranges::contains_subrange`, `views::join_with` and `std::jthread` are the
  recent ones.
- **Linux was measured on upstream GCC 13.1 and 13.3 on x86-64**, not on
  Ubuntu's package and not on WSL.
- **A probe is small.** A pass means the construct compiles and behaves in a
  few lines, not that every overload works or that it is fast. Probes ran
  unoptimized; the engine adds `-O3`.
- **Usage counts are regex counts.**

## 3. The matrix

Verdict `USABLE` means every toolchain above passed. `BLOCKED: <hosts>`
names the hosts that fail; the bracket says whether GCC 14.2 (what Ubuntu
24.04 offers as `g++-14`; the 14.2 version is from memory, not checked) or
upstream LLVM 22 would change the answer. `CAUTION: <reason>` means every
toolchain passed, but the feature is not portable as written; section 4d
gives the reason for each of the two rows.

### C++20 language

| Feature | Linux gcc-13 | Windows MSYS2 gcc | macOS Apple clang 21 | Verdict | First-party use today |
|---|---|---|---|---|---|
| Concepts: `concept`, `requires` clauses and expressions, abbreviated templates | yes: in-tree, probed-remote (run) | yes: in-tree, probed-proxy (run) | yes: in-tree, probed (run) | USABLE | 31 `concept` definitions / 6 files; 53 requires sites; `<concepts>` library concepts 6 hits / 2 files — engine/system/include/irreden/ir_system.hpp:242; engine/entity/include/irreden/ir_entity.hpp:158 |
| Three-way comparison `operator<=>` (defaulted and hand-written) | yes: probed-remote (run) | yes: probed-proxy (run) | yes: probed (run) | USABLE | 0 |
| Defaulted `operator==` | yes: in-tree, probed-remote (run) | yes: in-tree, probed-proxy (run) | yes: in-tree, probed (run) | USABLE | 20 hits / 14 files — engine/command/include/irreden/command/action_registry.hpp:28 |
| Library `<=>`: containers, `std::compare_three_way`, `lexicographical_compare_three_way`, `std::strong_order` | yes: probed-remote (run) | yes: probed-proxy (run) | yes: probed (run) | USABLE | 0 |
| Designated initializers | yes: in-tree, probed-remote (run) | yes: in-tree, probed-proxy (run) | yes: in-tree, probed (run) | USABLE | about 210 sites, 84 % of them in creations and test — engine/prefabs/irreden/render/per_axis_canvas.hpp:406; creations/demos/shape_debug/main.cpp:5605 |
| `consteval` | yes: probed-remote (run) | yes: probed-proxy (run) | yes: probed (run) | USABLE | 0 first-party (the vendored fmt uses it) |
| `constinit` | yes: probed-remote (run) | yes: probed-proxy (run) | yes: probed (run) | USABLE | 0 |
| `using enum` | yes: probed-remote (syntax) | yes: probed-proxy (syntax) | yes: probed (syntax) | USABLE | 0 — 966 scoped `case X::Y:` labels in 86 files, 132 of them triple-qualified |
| `[[likely]]` / `[[unlikely]]` / `[[no_unique_address]]` / `[[nodiscard("reason")]]` | yes: in-tree, probed-remote (run) | yes: in-tree, probed-proxy (run) | yes: in-tree, probed (run) | USABLE | 1 `[[unlikely]]`; 0 `[[no_unique_address]]`; 60 plain `[[nodiscard]]` — engine/prefabs/irreden/voxel/components/component_voxel_set.hpp:1027 (`[[unlikely]]` only) |
| C++20 lambdas: template parameter lists, pack init-capture, stateless lambdas in `decltype`, `[=, this]` | yes: in-tree, probed-remote (run) | yes: in-tree, probed-proxy (run) | yes: in-tree, probed (run) | USABLE | 1 — test/render/camera_mouse_rotate_reset_test.cpp:100 (template parameter list only) |
| Class-type non-type template parameters (fixed-string NTTP) | yes: probed-remote (run) | yes: probed-proxy (run) | yes: probed (run) | USABLE | 0 |
| Floating-point non-type template parameters | yes: probed-remote (syntax) | yes: probed-proxy (syntax) | yes: probed (syntax) | USABLE | 0 |
| Parenthesized aggregate initialization (`make_unique<Agg>(a, b)`, `emplace_back(a, b)` on aggregates) | yes: probed-remote (run) | yes: probed-proxy (run) | yes: probed (run) | USABLE | not measurable by grep |
| CTAD for aggregates | yes: probed-remote (run) | yes: probed-proxy (run) | yes: probed (run) | USABLE | not measurable by grep |
| CTAD for alias templates | yes: probed-remote (run) | yes: probed-proxy (run) | yes: probed (run) | USABLE | not measurable by grep |
| `constexpr` `new` / `delete` (transient allocation) | yes: probed-remote (syntax) | yes: probed-proxy (syntax) | yes: probed (syntax) | USABLE | 0 |
| `constexpr` virtual functions | yes: probed-remote (syntax) | yes: probed-proxy (syntax) | yes: probed (syntax) | USABLE | 0 |
| `constexpr` `delete` through a base pointer with a `constexpr virtual` destructor | NO: probed-remote, not constant-evaluable (compiler bug) | gcc 15.2 yes (syntax); gcc 13 NO, not constant-evaluable (compiler bug) | yes: probed (syntax) | BLOCKED: Linux (gcc 14.2: yes) | 0 — gcc 13 rejects it: `'virtual constexpr Derived::~Derived()' used before its definition` |
| `constexpr` `std::vector` / `std::string` / algorithms | yes: probed-remote (syntax) | yes: probed-proxy (syntax) | yes: probed (syntax) | USABLE | 0 |
| Coroutines (`co_yield`, `<coroutine>`, hand-written promise type) | yes: probed-remote (run) | yes: probed-proxy (run) | yes: probed (run) | USABLE | 0 |
| Range-for with initializer, bit-field default member initializers, `explicit(bool)`, capturing structured bindings | yes: probed-remote (run) | yes: probed-proxy (run) | yes: probed (run) | USABLE | not measured |
| Named modules (`export module`) | NO: probed-remote, modules not enabled | NO: probed-proxy, modules not enabled; gcc 16.2 NO | NO: probed, modules not enabled | BLOCKED: Linux, Windows, macOS (gcc 14.2: NO; upstream LLVM 22: yes) | 0 — also blocked by the build system: CMake scans modules only under Ninja or Visual Studio generators and only for GCC 14 or newer (cmake-cxxmodules(7), read 2026-12-08); every preset but `macos-debug-ninja` uses a Makefile generator, and the root `CMakeLists.txt` sets `CMAKE_CXX_SCAN_FOR_MODULES` to `OFF` |
| `import std;` | NO: probed-remote, modules not enabled | NO: probed-proxy, modules not enabled; gcc 16.2 NO | NO: probed, modules not enabled | BLOCKED: Linux, Windows, macOS (gcc 14.2: NO; upstream LLVM 22: NO) | 0 |

### C++20 library (and three C++17 stragglers)

| Feature | Linux gcc-13 | Windows MSYS2 gcc | macOS Apple clang 21 | Verdict | First-party use today |
|---|---|---|---|---|---|
| `std::span` | yes: in-tree, probed-remote (run) | yes: in-tree, probed-proxy (run) | yes: in-tree, probed (run) | USABLE | 272 hits / 112 files — engine/asset/include/irreden/asset/chunk_header.hpp:92 |
| `std::bit_cast` and `<bit>` (`popcount`, `countl_zero`, `countr_zero`, `bit_width`, `bit_ceil`, `bit_floor`, `has_single_bit`, `rotl`, `rotr`, `std::endian`) | yes: in-tree, probed-remote (run) | yes: in-tree, probed-proxy (run) | yes: in-tree, probed (run) | USABLE | `bit_cast` 11 hits / 6 files; bit operations 5 hits / 5 files; `std::endian` 0 — engine/asset/src/binary_io.cpp:72 (`bit_cast`); engine/math/include/irreden/ir_math.hpp:548 (`bit_ceil`); engine/world/src/field_chunk_persistence.cpp:128 (`popcount`) |
| `std::source_location` | yes: probed-remote (run) | yes: probed-proxy (run) | yes: probed (run) | USABLE | 0 — `IR_ASSERT` forwards `__FILE__`, `__FUNCTION__`, `__LINE__` at engine/profile/include/irreden/ir_profile.hpp:90 |
| `std::format`: `format`, `format_to`, `vformat`, `formatted_size`, user `std::formatter` | yes: probed-remote (run) | yes: probed-proxy (run) | yes: probed (run) | USABLE | 0 (`fmt::` 22 hits / 5 files; engine logging is spdlog over the pinned fmt 11.2.0) |
| `std::format_string<Args...>` (compile-time-checked wrappers) | yes: probed-remote (run) | yes: probed-proxy (run) | yes: probed (run) | USABLE | 0 — engine log macros call `fmt::runtime`, so format strings are unchecked (engine/profile/CLAUDE.md, Gotchas) |
| `std::format` of `<chrono>` types | yes: probed-remote (run) | yes: probed-proxy (run) | yes: probed (run) | USABLE | 0 |
| `std::ranges` algorithms with projections (`sort`, `find`, `any_of`, `minmax`, `transform`, `remove_if`, ...) | yes: in-tree, probed-remote (run) | yes: in-tree, probed-proxy (run) | yes: in-tree, probed (run) | USABLE | 19 hits / 9 files, against 285 iterator-pair `std::` algorithm calls / 109 files — engine/world/src/command_prefab_dispatch.cpp:65; engine/world/src/tool_spawn.cpp:55 |
| C++20 views: `filter`, `transform`, `take`, `drop`, `iota`, `reverse`, `keys`, `values`, `split`, `join`, `take_while`, `drop_while`, `counted`, `elements`, `common`, `all` | yes: probed-remote (run) | yes: probed-proxy (run) | yes: probed (run) | USABLE | 0 |
| `std::jthread`, `std::stop_token`, `stop_source`, `stop_callback`, `condition_variable_any` with a stop token | yes: probed-remote (run) | yes: probed-proxy (run) | yes: probed (run) | USABLE | 0 (`std::thread` 35 hits / 20 files, 12 of them in engine) |
| `std::atomic` `wait` / `notify_one` / `notify_all`, `atomic_flag::test` | yes: probed-remote (run) | yes: probed-proxy (run) | yes: probed (run) | USABLE | 0 |
| `std::latch`, `std::barrier`, `std::counting_semaphore`, `std::binary_semaphore` | yes: probed-remote (run) | yes: probed-proxy (run) | yes: probed (run) | USABLE | 0 |
| Small utilities: `std::erase` / `erase_if`, `starts_with` / `ends_with`, associative `contains`, `std::numbers`, `std::ssize`, `std::midpoint`, `std::lerp`, `std::to_array`, `std::bind_front`, `make_unique_for_overwrite`, `std::cmp_less` / `std::in_range`, `std::construct_at`, `std::to_address`, `std::shift_left`, `std::is_constant_evaluated`, `std::remove_cvref_t`, `std::type_identity_t`, `std::identity` | yes: in-tree, probed-remote (run) | yes: in-tree, probed-proxy (run) | yes: in-tree, probed (run) | USABLE | `erase`/`erase_if` 11 / 7 files; `starts_with`/`ends_with` 26 / 16; `std::numbers` 3 / 2; `in_range` 9; `remove_cvref_t` 9 / 5; the rest 0 — subset only: engine/command/src/action_registry.cpp:186 (`std::erase`); engine/asset/src/json_reader.cpp:90 (`starts_with`); engine/entity/src/entity_manager.cpp:342 (`contains`); engine/prefabs/irreden/spatial/field_regions.hpp:273 (`std::in_range`); engine/entity/include/irreden/entity/ir_entity_types.hpp:81 (`remove_cvref_t`) |
| Heterogeneous lookup in unordered containers (`string_view` into `unordered_map<std::string, ...>`) | yes: probed-remote (run) | yes: probed-proxy (run) | yes: probed (run) | USABLE | not measured |
| `<chrono>` calendar types and `file_clock::to_sys` | yes: in-tree, probed-remote (run) | yes: in-tree, probed-proxy (run) | yes: in-tree, probed (run) | USABLE | 1 — engine/catalog/src/catalog_detail.hpp:30 (`file_clock::to_sys` only) |
| `std::chrono::clock_cast` | yes: probed-remote (link) | yes: probed-proxy (link) | NO: probed, not in the library | BLOCKED: macOS (upstream LLVM 22: NO) | 0 — the tree already records this: engine/catalog/src/catalog_detail.hpp:29 |
| `<chrono>` time zones (`current_zone`, `zoned_time`, `utc_clock`) | yes: probed-remote (link) | yes: probed-proxy (link) | NO: probed, not in the library | BLOCKED: macOS (upstream LLVM 22: NO) | 0 |
| `std::make_shared<T[]>` / `make_shared_for_overwrite` | yes: probed-remote (run) | yes: probed-proxy (run) | yes: probed (run) | USABLE | 0 |
| `std::atomic<std::shared_ptr<T>>` | yes: probed-remote (run) | yes: probed-proxy (run) | NO: probed, no specialization | BLOCKED: macOS (upstream LLVM 22: NO) | 0 |
| `std::atomic_ref` | yes: probed-remote (run) | yes: probed-proxy (run) | yes: probed (run) | USABLE | 0 |
| `std::atomic<float>::fetch_add` | yes: probed-remote (run) | yes: probed-proxy (run) | yes: probed (run) | USABLE | 0 (`std::atomic<float>` itself is in tree, load/store only) |
| `std::osyncstream` | yes: probed-remote (run) | yes: probed-proxy (run) | NO: probed, not in the library | BLOCKED: macOS (upstream LLVM 22: NO) | 0 |
| `std::is_layout_compatible`, `std::is_pointer_interconvertible_base_of` | yes: probed-remote (syntax) | yes: probed-proxy (syntax) | NO: probed, not in the library | BLOCKED: macOS (upstream LLVM 22: NO) | 0 |
| `std::from_chars` for `float` / `double` | yes: probed-remote (run) | yes: probed-proxy (run) | yes: probed (run) | CAUTION: macOS deployment target (section 4d) | 0 for floats (9 integer `from_chars`/`to_chars` hits / 7 files) — creations/editors/voxel_editor/component_records.hpp:92 uses `strtof` and says libc++ ships none — passes on the macOS host only because the default deployment target is 26.5: libc++ marks it `introduced in macOS 26.0` and `-mmacosx-version-min=15.0` is a hard error (probed) |
| `std::to_chars` for `float` / `double` | yes: probed-remote (run) | yes: probed-proxy (run) | yes: probed (run) | USABLE | 0 for floats |
| Parallel algorithms (`<execution>`, `std::execution::par`) | yes: probed-remote (run) | yes: probed-proxy (run) | NO: probed, not in the library | BLOCKED: macOS (upstream LLVM 22: NO) | 0 |
| `std::pmr` (`monotonic_buffer_resource`, `pmr::vector`) | yes: probed-remote (run) | yes: probed-proxy (run) | yes: probed (run) | USABLE | 0 |
| `std::hardware_destructive_interference_size` | yes: probed-remote (syntax) | yes: probed-proxy (syntax) | yes: probed (syntax) | CAUTION: value and layout differ per host (section 4d) | 0 — 7 literal `alignas(64)` sites in 4 files — compiles everywhere, but the value is 256 on the arm64 macOS host and 64 on gcc x86-64 (probed), so a type aligned with it has a different layout per host |

### C++23 language

| Feature | Linux gcc-13 | Windows MSYS2 gcc | macOS Apple clang 21 | Verdict | First-party use today |
|---|---|---|---|---|---|
| Deducing `this` (explicit object parameter, recursive lambdas) | NO: probed-remote, compiler lacks it | gcc 15.2 yes (run); gcc 13 NO, compiler lacks it | yes: probed (run) | BLOCKED: Linux (gcc 14.2: yes) | 0 |
| Multidimensional `operator[]` | yes: probed-remote (syntax) | yes: probed-proxy (syntax) | yes: probed (syntax) | USABLE | 0 |
| `if consteval` / `if !consteval` | yes: probed-remote (run) | yes: probed-proxy (run) | yes: probed (run) | USABLE | 0 — docs/agents/CODE-CONVENTIONS.md already names it for helpers reachable from both constexpr and runtime |
| `static operator()` and static lambdas | yes: probed-remote (run) | yes: probed-proxy (run) | yes: probed (run) | USABLE | 0 |
| `static operator[]` | yes: probed-remote (syntax) | yes: probed-proxy (syntax) | yes: probed (syntax) | USABLE | 0 |
| `[[assume(expr)]]` | yes: probed-remote (run) | yes: probed-proxy (run) | yes: probed (run) | USABLE | 0 |
| `auto(x)` / `auto{x}` decay-copy | yes: probed-remote (run) | yes: probed-proxy (run) | yes: probed (run) | USABLE | 0 |
| `uz` / `z` literal suffix | yes: probed-remote (run) | yes: probed-proxy (run) | yes: probed (run) | USABLE | 0 |
| `static constexpr` variables inside `constexpr` functions | yes: probed-remote (syntax) | yes: probed-proxy (syntax) | yes: probed (syntax) | USABLE | not measured |
| `<stdfloat>` (`std::float32_t`, `std::float64_t`) | yes: probed-remote (run) | yes: probed-proxy (run) | NO: probed, header missing | BLOCKED: macOS (upstream LLVM 22: NO) | 0 |
| `#elifdef` / `#elifndef` | yes: probed-remote (syntax) | yes: probed-proxy (syntax) | yes: probed (syntax) | USABLE | 0 |
| Lambdas without `()` before `mutable` / `noexcept`; attributes on lambdas | yes: probed-remote (run) | yes: probed-proxy (run) | yes: probed (run) | USABLE | not measured |

### C++23 library

| Feature | Linux gcc-13 | Windows MSYS2 gcc | macOS Apple clang 21 | Verdict | First-party use today |
|---|---|---|---|---|---|
| `std::expected` / `std::unexpected` (construct, `has_value`, `error`, `value_or`, `expected<void, E>`) | yes: in-tree, probed-remote (run) | yes: in-tree, probed-proxy (run) | yes: in-tree, probed (run) | USABLE | 110 hits / 16 files, all in engine — engine/asset/include/irreden/asset/json_reader.hpp:129; engine/include/irreden/ir_engine.hpp:211 |
| `std::expected` monadic operations (`and_then`, `transform`, `or_else`, `transform_error`, `error_or`) | yes: probed-remote (run) | yes: probed-proxy (run) | yes: probed (run) | USABLE | 0 |
| `std::optional` monadic operations (`and_then`, `transform`, `or_else`) | yes: probed-remote (run) | yes: probed-proxy (run) | yes: probed (run) | USABLE | 0 (`std::optional` 525 hits / 160 files) |
| `std::mdspan` | NO: probed-remote, header missing | NO: probed-proxy, header missing; gcc 16.2 yes | yes: probed (run) | BLOCKED: Linux, Windows (gcc 14.2: NO) | 0 |
| `<print>` (`std::print`, `std::println`) | NO: probed-remote, header missing | NO: probed-proxy, does not link; gcc 16.2 NO | yes: probed (run) | BLOCKED: Linux, Windows (gcc 14.2: yes) | 0 — MinGW gcc 15.2 has the header but fails to link `std::__open_terminal` unless `-lstdc++exp` is added |
| `std::flat_map` | NO: probed-remote, header missing | gcc 15.2 yes (run); gcc 13 NO, header missing | yes: probed (run) | BLOCKED: Linux (gcc 14.2: NO) | 0 |
| `std::flat_set` | NO: probed-remote, header missing | gcc 15.2 yes (run); gcc 13 NO, header missing | yes: probed (run) | BLOCKED: Linux (gcc 14.2: NO) | 0 |
| `std::generator` | NO: probed-remote, header missing | gcc 15.2 yes (run); gcc 13 NO, header missing | NO: probed, header missing | BLOCKED: Linux, macOS (gcc 14.2: yes; upstream LLVM 22: NO) | 0 |
| `std::unreachable` | yes: probed-remote (run) | yes: probed-proxy (run) | yes: probed (run) | USABLE | 0 — 25 `IR_ASSERT(false, ...)` sites in 10 files |
| `std::to_underlying` | yes: probed-remote (syntax) | yes: probed-proxy (syntax) | yes: probed (syntax) | USABLE | 0 — about 252 `static_cast<int-type>(Enum::VALUE)` sites in 59 files |
| `std::byteswap` | yes: probed-remote (syntax) | yes: probed-proxy (syntax) | yes: probed (syntax) | USABLE | 0 (and no `__builtin_bswap` either) |
| `std::move_only_function` | yes: probed-remote (run) | yes: probed-proxy (run) | NO: probed, not in the library | BLOCKED: macOS (upstream LLVM 22: NO) | 0 (`std::function` 142 hits / 67 files) |
| `std::out_ptr` / `std::inout_ptr` | NO: probed-remote, not in the library | gcc 15.2 yes (run); gcc 13 NO, not in the library | yes: probed (run) | BLOCKED: Linux (gcc 14.2: yes) | 0 |
| `constexpr` `<cmath>`: `std::abs` / `std::fabs` | yes: probed-remote (syntax) | yes: probed-proxy (syntax) | NO: probed, not constexpr | BLOCKED: macOS (upstream LLVM 22: NO) | 0 |
| `constexpr` `<cmath>`: `floor` / `ceil` / `round` / `trunc` | yes: probed-remote (syntax) | yes: probed-proxy (syntax) | NO: probed, not constexpr | BLOCKED: macOS (upstream LLVM 22: NO) | 0 |
| `constexpr` `<cmath>`: `fmod` | yes: probed-remote (syntax) | yes: probed-proxy (syntax) | NO: probed, not constexpr | BLOCKED: macOS (upstream LLVM 22: NO) | 0 |
| `constexpr` `<cmath>`: `fmin` / `fmax` / `copysign` / `isnan` / `isinf` / `isfinite` / `signbit` | yes: probed-remote (syntax) | yes: probed-proxy (syntax) | NO: probed, not constexpr | BLOCKED: macOS (upstream LLVM 22: NO) | 0 |
| `constexpr` `std::sqrt` (C++26; a GCC builtin extension today) | yes: probed-remote (syntax) | yes: probed-proxy (syntax) | NO: probed, not constexpr | BLOCKED: macOS (upstream LLVM 22: NO) | 0 |
| `constexpr` `std::sin` / `cos` / `pow` / `exp` / `log` (C++26; a GCC builtin extension today) | yes: probed-remote (syntax) | yes: probed-proxy (syntax) | NO: probed, not constexpr | BLOCKED: macOS (upstream LLVM 22: NO) | 0 |
| `std::stacktrace` | NO: probed-remote, does not link | NO: probed-proxy, not in the library; gcc 16.2 NO | NO: probed, header missing | BLOCKED: Linux, Windows, macOS (gcc 14.2: NO; upstream LLVM 22: NO) | 0 — gcc 13 compiles it but needs `-lstdc++_libbacktrace`; MinGW gcc 15.2 does not declare it at all |
| `std::start_lifetime_as` | NO: probed-remote, not in the library | NO: probed-proxy, not in the library; gcc 16.2 yes | NO: probed, not in the library | BLOCKED: Linux, Windows, macOS (gcc 14.2: NO; upstream LLVM 22: NO) | 0 |
| `std::views::enumerate` | yes: probed-remote (run) | yes: probed-proxy (run) | NO: probed, not in the library | BLOCKED: macOS (upstream LLVM 22: NO) | 0 |
| `std::views::zip` | yes: probed-remote (run) | yes: probed-proxy (run) | yes: probed (run) | USABLE | 0 |
| `std::views::zip_transform` | yes: probed-remote (run) | yes: probed-proxy (run) | NO: probed, not in the library | BLOCKED: macOS (upstream LLVM 22: yes) | 0 |
| `std::views::chunk` | yes: probed-remote (run) | yes: probed-proxy (run) | NO: probed, not in the library | BLOCKED: macOS (upstream LLVM 22: NO) | 0 |
| `std::views::chunk_by` | yes: probed-remote (run) | yes: probed-proxy (run) | yes: probed (run) | USABLE | 0 |
| `std::views::slide` | yes: probed-remote (run) | yes: probed-proxy (run) | NO: probed, not in the library | BLOCKED: macOS (upstream LLVM 22: NO) | 0 |
| `std::views::stride` | yes: probed-remote (run) | yes: probed-proxy (run) | NO: probed, not in the library | BLOCKED: macOS (upstream LLVM 22: NO) | 0 |
| `std::views::cartesian_product` | yes: probed-remote (run) | yes: probed-proxy (run) | NO: probed, not in the library | BLOCKED: macOS (upstream LLVM 22: NO) | 0 |
| `std::views::adjacent` / `pairwise` / `pairwise_transform` | yes: probed-remote (run) | yes: probed-proxy (run) | NO: probed, not in the library | BLOCKED: macOS (upstream LLVM 22: yes) | 0 |
| `std::views::join_with` | yes: probed-remote (run) | yes: probed-proxy (run) | yes: probed (run) | USABLE | 0 |
| `std::views::as_const` | yes: probed-remote (run) | yes: probed-proxy (run) | NO: probed, not in the library | BLOCKED: macOS (upstream LLVM 22: NO) | 0 |
| `std::views::as_rvalue` | yes: probed-remote (run) | yes: probed-proxy (run) | yes: probed (run) | USABLE | 0 |
| `std::views::repeat` | yes: probed-remote (run) | yes: probed-proxy (run) | yes: probed (run) | USABLE | 0 |
| `std::ranges::to` | NO: probed-remote, not in the library | gcc 15.2 yes (run); gcc 13 NO, not in the library | yes: probed (run) | BLOCKED: Linux (gcc 14.2: yes) | 0 |
| `std::ranges::fold_left` / `fold_left_with_iter` | yes: probed-remote (run) | yes: probed-proxy (run) | yes: probed (run) | USABLE | 0 |
| `std::ranges::fold_left_first` | yes: probed-remote (run) | yes: probed-proxy (run) | NO: probed, not in the library | BLOCKED: macOS (upstream LLVM 22: NO) | 0 |
| `std::ranges::fold_right` / `fold_right_last` | yes: probed-remote (run) | yes: probed-proxy (run) | NO: probed, not in the library | BLOCKED: macOS (upstream LLVM 22: NO) | 0 |
| `std::ranges::contains` | yes: probed-remote (run) | yes: probed-proxy (run) | yes: probed (run) | USABLE | 0 — 16 `.find(x) != .end()` sites in 10 engine files are the member-`contains` case, already usable since C++20 |
| `std::ranges::contains_subrange` | yes: probed-remote (run) | yes: probed-proxy (run) | yes: probed (run) | USABLE | 0 |
| `std::ranges::starts_with` / `ends_with` | NO: probed-remote, not in the library | NO: probed-proxy, not in the library; gcc 16.2 yes | yes: probed (run) | BLOCKED: Linux, Windows (gcc 14.2: NO) | 0 — the string members `starts_with` / `ends_with` are a different, usable feature |
| `std::ranges::find_last` / `find_last_if` | yes: probed-remote (run) | yes: probed-proxy (run) | yes: probed (run) | USABLE | 0 |
| `std::ranges::iota` (the algorithm) | NO: probed-remote, not in the library | gcc 15.2 yes (run); gcc 13 NO, not in the library | yes: probed (run) | BLOCKED: Linux (gcc 14.2: NO) | 0 |
| `std::ranges::range_adaptor_closure` (user-defined pipeable adaptors) | yes: probed-remote (run) | yes: probed-proxy (run) | yes: probed (run) | USABLE | 0 |
| `std::string::contains` / `std::string_view::contains` | yes: probed-remote (run) | yes: probed-proxy (run) | yes: probed (run) | USABLE | not separable by grep |
| `std::string::resize_and_overwrite` | yes: probed-remote (run) | yes: probed-proxy (run) | yes: probed (run) | USABLE | 0 |
| `std::is_scoped_enum` | yes: probed-remote (syntax) | yes: probed-proxy (syntax) | yes: probed (syntax) | USABLE | 0 |
| `std::invoke_r` | yes: probed-remote (syntax) | yes: probed-proxy (syntax) | yes: probed (syntax) | USABLE | 0 |
| `std::forward_like` | NO: probed-remote, not in the library | gcc 15.2 yes (syntax); gcc 13 NO, not in the library | yes: probed (syntax) | BLOCKED: Linux (gcc 14.2: yes) | 0 |
| `std::bind_back` | NO: probed-remote, not in the library | gcc 15.2 yes (run); gcc 13 NO, not in the library | yes: probed (run) | BLOCKED: Linux (gcc 14.2: yes) | 0 |
| `<spanstream>` | yes: probed-remote (run) | yes: probed-proxy (run) | NO: probed, header missing | BLOCKED: macOS (upstream LLVM 22: NO) | 0 |
| `constexpr` `std::unique_ptr` | yes: probed-remote (syntax) | yes: probed-proxy (syntax) | yes: probed (syntax) | USABLE | 0 |
| `std::format` of ranges and containers | NO: probed-remote, no range formatter | gcc 15.2 yes (run); gcc 13 NO, no range formatter | yes: probed (run) | BLOCKED: Linux (gcc 14.2: NO) | 0 |

## 4. Traps the one CI host cannot see

### 4a. gcc 13 accepts it, Apple clang rejects it (25 rows)

Authored on Linux or Windows, green in CI, red on macOS. The `C++
Portability` check (`scripts/lint_cpp_portability.py`) catches them before
merge. The list it enforces is `scripts/cpp_portability_traps.json`, one
entry per row below with the row's name and its detection patterns; its
suite fails when this list and that file disagree, so a row added or renamed
here is added or renamed there in the same change.

- `std::chrono::clock_cast`
- `<chrono>` time zones (`current_zone`, `zoned_time`, `utc_clock`)
- `std::atomic<std::shared_ptr<T>>`
- `std::osyncstream`
- `std::is_layout_compatible`, `std::is_pointer_interconvertible_base_of`
- Parallel algorithms (`<execution>`, `std::execution::par`)
- `<stdfloat>` (`std::float32_t`, `std::float64_t`)
- `std::move_only_function`
- `constexpr` `<cmath>`: `std::abs` / `std::fabs`
- `constexpr` `<cmath>`: `floor` / `ceil` / `round` / `trunc`
- `constexpr` `<cmath>`: `fmod`
- `constexpr` `<cmath>`: `fmin` / `fmax` / `copysign` / `isnan` / `isinf` /
  `isfinite` / `signbit`
- `constexpr` `std::sqrt` (C++26; a GCC builtin extension today)
- `constexpr` `std::sin` / `cos` / `pow` / `exp` / `log` (C++26; a GCC
  builtin extension today)
- `std::views::enumerate`
- `std::views::zip_transform`
- `std::views::chunk`
- `std::views::slide`
- `std::views::stride`
- `std::views::cartesian_product`
- `std::views::adjacent` / `pairwise` / `pairwise_transform`
- `std::views::as_const`
- `std::ranges::fold_left_first`
- `std::ranges::fold_right` / `fold_right_last`
- `<spanstream>`

`constexpr` `<cmath>` is the sharpest one. `IRMath::floor`, `ceil` and
friends are declared `template <typename T> constexpr auto floor(const T
&value)` over `glm::floor` (`engine/math/include/irreden/ir_math.hpp:443`).
On gcc that wrapper really is constant-evaluable, because GCC folds the
math builtins. On Apple clang it is not. No first-party `constexpr`
variable depends on it today: a sweep for `constexpr` initializers that
call `IRMath::`, `std::` or `glm::` math found only vector constructors and
the integer `size3DtoSize2DIso`. The first `constexpr float k =
IRMath::sqrt(2.0f);` written on Linux will pass CI and fail the macOS
build.

### 4b. Apple clang accepts it, gcc 13 rejects it (13 rows)

Authored on macOS, red in Linux CI. CI catches these, so they cost a round
trip rather than a broken host.

- `constexpr` `delete` through a base pointer with a `constexpr virtual`
  destructor
- Deducing `this` (explicit object parameter, recursive lambdas)
- `std::mdspan` (also fails on MinGW gcc 15.2)
- `<print>` (`std::print`, `std::println`) (also fails on MinGW gcc 15.2)
- `std::flat_map`
- `std::flat_set`
- `std::out_ptr` / `std::inout_ptr`
- `std::ranges::to`
- `std::ranges::starts_with` / `ends_with` (also fails on MinGW gcc 15.2)
- `std::ranges::iota` (the algorithm)
- `std::forward_like`
- `std::bind_back`
- `std::format` of ranges and containers

### 4c. Compiles, then fails to link

- `<print>` on MinGW gcc 15.2 and 16.2: the header is present,
  `std::__open_terminal` is undefined unless `-lstdc++exp` is linked. No
  CMake file in the tree links it.
- `std::stacktrace` on gcc 13.1, 13.3 and 14.2: undefined
  `__glibcxx_backtrace_*` symbols with the default flags. It links and runs
  with `-lstdc++_libbacktrace` on 13.3 and `-lstdc++exp` on 14.2 (both
  probed). MinGW gcc 15.2 and 16.2 do not declare the type at all.

### 4d. Passes everywhere, still not safe (2 `CAUTION` rows)

- `std::from_chars` for `float` / `double`: passes on the macOS host only
  because the default deployment target is 26.5: libc++ marks it
  `introduced in macOS 26.0` and `-mmacosx-version-min=15.0` is a hard
  error (probed)
- `std::hardware_destructive_interference_size`: compiles everywhere, but
  the value is 256 on the arm64 macOS host and 64 on gcc x86-64 (probed),
  so a type aligned with it has a different layout per host

The first one explains a comment already in the tree.
`creations/editors/voxel_editor/component_records.hpp:92` says libc++ ships
no floating-point `from_chars` and uses `strtof`. On the macOS host it
compiles and runs. It is availability-gated, so it depends on the
deployment target, which nothing in the tree sets. `std::format` and
floating-point `std::to_chars` are gated the same way at macOS 13.3, which
is far enough back not to matter.

### 4e. One gcc 13 compiler bug

`delete` of a derived object through a base pointer inside a constant
expression, with a `constexpr virtual` destructor, fails on gcc 13.1 and
13.3 and passes on gcc 14.2, MinGW gcc 15.2 and Apple clang. `constexpr`
`new`/`delete` and `constexpr` virtual calls are each fine on their own.

## 5. Usable everywhere, unused or nearly unused

Site counts are regex heuristics and upper bounds. Each line is a candidate
population, not a recommendation.

| Usable feature | Uses today | Candidate sites | Caution |
|---|---|---|---|
| `using enum` | 0 | 966 scoped `case X::Y:` labels in 86 files; 132 triple-qualified, e.g. `creations/editors/voxel_editor/bake_panel.hpp:68` | |
| `std::ranges` algorithms | 19 | 285 iterator-pair `std::` algorithm calls in 109 files | `std::ranges::min` / `max` / `clamp` fall under the IRMath rule, see below |
| C++20 views and `views::zip` | 0 | 372 `for (i = 0; i < x.size(); ++i)` loops in 165 files | `views::enumerate` is blocked, so index-plus-element loops have no clean replacement |
| `std::to_underlying` | 0 | about 252 enum-constant casts in 59 files, 130 of them in tests | Not a drop-in where the target type is not the underlying type, as in Lua bindings casting to `lua_Integer` |
| `std::unreachable` | 0 | 25 `IR_ASSERT(false, ...)` sites in 10 files, e.g. `engine/entity/src/entity_manager.cpp:397` | `IR_ASSERT` is stripped in release; `std::unreachable` is undefined behaviour when reached. It changes release semantics |
| `std::format_string`-style checked wrappers | 0 | the `IRE_LOG_*` and `IR_ASSERT` macros, which call `fmt::runtime` | `engine/profile/CLAUDE.md` records unchecked format strings shipping three times. The pinned fmt 11.2.0 has the same facility, so this needs no `std::format` |
| `std::source_location` | 0 | 1 macro: `IR_ASSERT` at `engine/profile/include/irreden/ir_profile.hpp:90` | |
| `consteval`, `constinit`, `if consteval` | 0 | `docs/agents/CODE-CONVENTIONS.md` already names `if consteval` for dual constexpr/runtime helpers | |
| `std::jthread`, `stop_token` | 0 | 28 manual `join` / `joinable` sites in 13 files; `std::atomic<bool> m_running` at `engine/audio/include/irreden/audio/midi_clock.hpp:64` | Windows evidence is by proxy only |
| atomic `wait`, `latch`, semaphores | 0 | 53 `sleep_for` / `yield` polling sites in 19 files, 48 of them in tests | Windows evidence is by proxy only |
| member `contains` | 171 | 16 `.find(x) != .end()` sites in 10 engine files, e.g. `engine/asset/include/irreden/asset/key_value_store.hpp:103` | |
| `starts_with` | 26 | 7 `rfind(x, 0) == 0` / `compare(0, ...)` prefix tests in 6 files, e.g. `engine/ir_args.cpp:77` | |
| `std::erase_if` | 11 | 8 erase-remove idioms, all in tests, e.g. `test/common/engine_log_capture.hpp:30` | |
| concepts over detection idioms | 31 definitions | 1 `decltype(std::declval...)` idiom at `engine/entity/include/irreden/entity/i_component_data.hpp:21`; 37 `static_assert(std::is_...)` in 13 files; 0 `enable_if` | |
| monadic `optional` / `expected` | 0 | 705 `.has_value()` hits in 143 files, 434 of them in tests | Loose upper bound |
| `std::format` | 0 | 733 `std::to_string` concatenations in 118 files (435 in creations), 61 `stringstream`, 42 `snprintf` | The engine already links fmt and logs through it. Two formatting libraries is a design call, not a cleanup |

No backlog exists for three features people expect one for: there is no
hand-written `operator<` or `operator!=` to replace with `<=>`, no `memcpy`
scalar pun to replace with `std::bit_cast`, and no `__builtin_bswap`.

**Project rules still apply to usable features.** `.claude/rules/cpp-math.md`
routes `min`, `max`, `clamp`, `abs` and the rest through `IRMath`. Its
detector does not match `std::ranges::min`, `std::lerp`, `std::midpoint` or
`std::numbers::pi_v`, and `std::numbers::pi_v<float>` is already in two
creations (`creations/demos/shape_debug/main.cpp:2376`,
`creations/demos/lua_perf_grid/main_lua.cpp:262`).
`.claude/rules/cpp-ecs.md` bans allocation in ticks, which covers coroutine
frames, `std::function` and `std::format` there whatever the compiler
accepts.

## 6. How to re-measure

Each row of the matrix is one small translation unit per feature, compiled
with `-std=gnu++23` on each host. To re-check a row, compile that one
translation unit on the Linux gcc-13 toolchain, the Windows MSYS2 MinGW GCC
and the macOS Apple clang, and record `yes` or `NO` with how far it went
(`syntax`, `link` or `run`). The deployment-target and compiler-bug rows
(`std::from_chars` for floats, `constexpr` `<cmath>`, the gcc 13 destructor
bug) are only caught by compiling; a name-based search of the tree does not
find them. The portability lint approximates the `constexpr` `<cmath>` rows
by the context instead of the name: a math call inside a `constexpr` or
`constinit` initializer or a `static_assert`. A compiler or SDK upgrade changes this page only where a row's
result changes.
