# VALIDATION-BUILD.md — build and toolchain validators

Part of the [validation index](VALIDATION.md); its rules for citing a
validator apply. Open it for a change to the build configuration, compiler
flags, presets, toolchains, or dependency pins. A row added here also adds its
name to this page's line in the index's area table.

| Validator | Proves | Run | CI |
|---|---|---|---|
| Build | the touched target compiles on this host's preset | `fleet-build --target <target>` (`ir-build` canonical; see BUILD.md) | perf-gate.yml builds the perf demos; editor-build.yml compiles and links the editors with gcc 13 when editor code changes, stacked pull requests included |
| macOS build tree | direct and transitive imports of built creations resolve without launching | `python3 scripts/check_macos_dylibs.py --build-dir build` on macOS. Require a positive count and zero failures. [Migration and two-pin check](VALIDATION-PACKAGING.md#macos-build-tree) | render-harness-tests.yml runs report fixtures. Native Mach-O case on macOS only |
| Sanitizer tests | no memory error or undefined behaviour that AddressSanitizer or UndefinedBehaviorSanitizer reports in the unit tests; two canary cases prove that both fire | on macOS or Linux: `fleet-build --sanitize --target IrredenEngineTest`, then `python3 scripts/sanitizer_tests.py`; cite its `SANITIZER RESULT:` line. [Reproduce one finding](../../test/CLAUDE.md#sanitizer-build) | sanitizer-tests.yml, on a change to an input of the test executable |
| C++ portability | no gcc-13-only C++ feature (matrix §4a) | `python3 scripts/lint_cpp_portability.py [--against <ref>]` | base-ratchets.yml |
| Dependency pins | FetchContent pins are immutable and match their dependency pages | `python3 scripts/lint_dependency_pins.py` | dependency-pins.yml, on any CMake file or dependency page |
