# Ninja on macOS: the trial

`macos-debug-ninja` builds the engine with Ninja in `build-ninja/`, beside the
Makefile tree in `build/`. It is an extra preset: `fleet-build` still configures
`macos-debug` by itself, and no verifier trusts a Ninja tree without building it.
How to use one: [`engine/tools/README.md`](../../engine/tools/README.md#ninja-trees).

Build times and the verdict:
[`docs/perf/build-time.md`](../perf/build-time.md#ninja-on-macos).

## Module scanning is off

CMake scans each C++23 source for modules under Ninja when it knows the
compiler's scanner. The root `CMakeLists.txt` sets `CMAKE_CXX_SCAN_FOR_MODULES`
to `OFF` for every generator, because no source uses modules.

Lines naming `dyndep`, the scanning rule, in the generated build file:

| Tree | Compiler | Switch `OFF` | Switch removed |
|---|---|---|---|
| This repository | Apple clang 21 | 0 | 0 |
| A C++23 project of one source | Apple clang 21 | 0 | 0 |
| The same project | Homebrew clang 22.1.1 | 0 | 1 |

So the switch changes nothing for Apple clang today. It matters for a Ninja tree
configured with LLVM's clang.

## What assumed a Makefile generator

Each command ran on the macOS authoring host with CMake 4.3.1 and Ninja 1.13.2.
`N` is a configured Ninja tree.

| # | Assumption | Command | Reading in a Ninja tree | Action |
|---|---|---|---|---|
| 1 | `ir-build` asks a failed tree for `cmake_check_build_system` | `fleet-build --target IrredenEngineTest` with an error planted in `test/render/utf8_test.cpp` | Before: an extra `unknown target 'cmake_check_build_system'` after the compiler's error. Now: exit 1, the compiler's error, no such line | Fixed: only Makefile trees are asked |
| 2 | `ir-build` picks the preset from the host | `ir_build_preset debug` | `macos-debug`. A Ninja tree is reached through `IRREDEN_BUILD_DIR` | Kept |
| 3 | The build record reads makefiles | `ir_build_record.py check --build-dir N IRShapeDebug` after a build | Exit 1: `its generator is Ninja; only Makefile trees can be checked` | The message names the generator; the records are not ported |
| 4 | `build_input_census.py` reads makefiles | `python3 scripts/perf/build_input_census.py`, with `build` linked to `N` | Exits with `No such file or directory: 'build/CMakeFiles/Makefile2'` | Recorded |
| 5 | `fleet-run-targets --plan` parses the Makefile form of `--target help` | `fleet-run-targets --build-dir N --plan` | Exit 1: `could not read CMake target list`. Ninja prints `<name>: phony`, not `... <name>` | Recorded |
| 6 | Four fleet suites generate Makefile trees | `run_all.sh --only test_ir_build` | They name their generator, so they pass whatever the presets say. `test_ir_build_ninja_tree.sh` covers Ninja | New suite |
| 7 | LuaJIT is built by calling `make` by name | `grep "make BUILDMODE" N/build.ninja` | The same command as in the Makefile tree, without `-j`. It builds, one file at a time, in both | Kept, by design |
| 8 | `BUILD.md` says to look for `[xx%] Building CXX object` | the build log | Ninja prints `[n/total] Building CXX object`, and prints no such line when nothing compiled | Recorded |

Found during the trial:

| # | Assumption | Command | Reading in a Ninja tree | Action |
|---|---|---|---|---|
| 9 | `lint_creation_manifests.py --build-dir` parses the same target list | `python3 scripts/lint_creation_manifests.py --build-dir N` | Every roster name reads `is no target in the configured build`, for the reason in row 5 | Recorded; CI runs it on a Makefile tree |
| 10 | `ir_build_record.py begin` makes stale outputs old before each build | `ir_build_record.py begin --build-dir N` | Exit 0 and a start time. It finds no makefile rule, so it changes no output | None. The edits it guards against are those a Makefile tree can miss; the trial did not test them in a Ninja tree |
| 11 | After an interrupted build, `build_tree.py` deletes the archives CMake lists for cleaning | `find N -name cmake_clean_target.cmake` | 0 files, so it deletes nothing. A build stopped at step 258 of 701 finished on the next call, and its tests pass | Harmless: Ninja runs a command again unless its log says it finished |
| 12 | A target added since the last configure needs `ir-build`'s retry | `test_ir_build_ninja_tree.sh`, T4 and T5 | Built in one call with no retry; the Makefile control needs the retry | None |

## If the records are ever ported

The record layer needs three things from a tree: the inputs of each output, the
files its recipes copy, and the files CMake read. A Ninja tree has all three in
other places: `ninja -t deps` and `ninja -t inputs` for the first, the `COMMAND`
lines of `build.ninja` for the second, and the `build.ninja:` rule for the third.
