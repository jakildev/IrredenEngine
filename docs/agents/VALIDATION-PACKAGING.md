# VALIDATION-PACKAGING.md — packaging validators

Part of the [validation index](VALIDATION.md); its rules for citing a
validator apply. Open it for a change to a build tree or archive’s
runtime closure. A row added here also adds its name to this page's line in
the index's area table.

| Validator | Proves | Run | CI |
|---|---|---|---|
| Package clean-box smoke | the unpacked `<target>Package` archive runs to `ir-run: RESULT=CLEAN` with the host's clean-box restrictions applied to the executable only (macOS: `DYLD_*` unset plus a `sandbox-exec` profile denying `/opt/homebrew` and `/usr/local`; Windows: `PATH` = System32 + SystemRoot, in MSYS POSIX form; Linux: `LD_LIBRARY_PATH` unset) | `python3 scripts/package-smoke.py [--target <target>] [--zip FILE]` after `fleet-build --target <target>Package`, from a normal shell on a display host; a pass reads `package-smoke: isolation=applied` (macOS), `ir-run: RESULT=CLEAN`, `package-smoke: RESULT=PASS`; `isolation=skipped` is not clean-box evidence. A Windows loader failure (a DLL missing from the archive) reads as `ir-run: RESULT=CRASH exit=127` with no loader text; `python3 scripts/package-verify.py --check audit` names the missing DLL. Native runs: macOS and Windows; Linux runs in hosted CI only | linux-package.yml runs the Linux arm under Xvfb in a container without FFmpeg; render-harness-tests.yml runs `scripts/tests/test_package_smoke.py`; fleet-tests.yml runs `scripts/fleet/tests/test_ir_run_child_isolation.sh` |
| Windows package closure | the DLL resolver sees the four FFmpeg roots and DLLs reachable only through them; the unzipped `<target>Package` bundle resolves every import from itself or `%SystemRoot%` | `python3 scripts/package-verify.py [--target <target>] [--check probe\|audit]` after `fleet-build --target <target>Package` (native Windows only) | none |
| macOS build tree | built creation executables resolve direct and transitive non-system imports without launching | `python3 scripts/check_macos_dylibs.py --build-dir build` on macOS. Require a positive checked count and zero failures. [Migration and two-pin check](#macos-build-tree) | render-harness-tests.yml runs report fixtures in `scripts/tests/test_check_macos_dylibs.py`. The native Mach-O case runs on macOS only |
| macOS package closure | the Mach-O resolver sees the four FFmpeg roots plus transitive-only dylibs; every non-system edge in the unzipped `<target>Package` resolves through `@loader_path`, no package-manager rpath remains, and every bundled Mach-O has a valid ad-hoc signature | `python3 scripts/package-verify.py [--target <target>] [--check probe\|audit]` after `fleet-build --target <target>Package` (native macOS only); the probe and audit must each report a transitive-only count greater than zero and `RESULT=PASS` | none |
| Linux package closure | the loader (`ldd`, `LD_LIBRARY_PATH` unset) selects every dependency of the unpacked `<target>Package` executable from the bundle, or from the host for a name in `cmake/linux_system_library_allowlist.txt` whose own dependencies are all host names too; the four FFmpeg roots and transitive-only libraries come from the bundle; the executable and every bundled library have `RUNPATH` exactly `$ORIGIN`; every bundled library has a license notice and a recorded source version, and every common license text a notice names is in the bundle | `python3 scripts/package-verify.py [--target <target>] [--check probe\|audit]` after `fleet-build --target <target>Package` (native Linux only, needs `patchelf`); the audit prints archive and extracted bytes, the bundled ELF, notice and referenced-license-text counts, and `audit: RESULT=PASS`. A failure names the library | linux-package.yml builds and audits `IRShapeDebugPackage`, requires the audit to name a deleted `libavcodec`, and smokes the archive in a container without FFmpeg (`scripts/linux-package-clean-box.sh`); it also runs `scripts/tests/test_package_verify.py` with its loader cases |

## macOS build tree

At engine platform catch-up, scan an existing tree once before any aggregate
build. Save the output with the run logs and report stale targets separately
from failures after rebuilding. A clean scan proves current resolution only.
Rebuild each legacy shared creation once to remove its versioned imports.
Expect a full engine rebuild on the first target because static easy_profiler
exports `EASY_PROFILER_STATIC=1`. System frameworks and external FFmpeg remain
dynamic. Package-manager upgrades can still require a rebuild.

To check a fetched version change on macOS, use an empty disposable directory
as `IRREDEN_BUILD_DIR` for both builds.

1. Run `fleet-build --target IRShapeDebug`. Record the executable’s SHA-256
   and mtime and the tag from `git -C "$IRREDEN_BUILD_DIR/_deps/spdlog-src"
   describe --tags --exact-match`.
2. Temporarily change only `IR_PIN_SPDLOG_TAG` in `cmake/ir_dependency_pins.cmake`
   from `v1.15.3` to `v1.16.0`. Run `fleet-build --target IRSceneReset`.
   Confirm the fetched tag changed and restore the pin before any other build.
3. Remove any fetched dylibs under the disposable directory’s `_deps`. Require
   unchanged hash and mtime for the first executable and no fetched library
   in either executable’s `otool -L` output. Run
   `python3 scripts/check_macos_dylibs.py --build-dir "$IRREDEN_BUILD_DIR"`
   and require both paths to pass. Run
   `fleet-run --build-dir "$IRREDEN_BUILD_DIR" IRShapeDebug --auto-screenshot 10`
   and require `RESULT=CLEAN`.
