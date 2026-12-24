# Objective: any fleet host can produce a clean-box-runnable package

**Status:** active

## Outcome
From any of the three supported hosts (Linux/WSL2, native Windows,
macOS), a creation packages into a double-clickable artifact that runs
on a machine with none of the dev toolchain installed.

## Done means
- [x] The macOS bundle walks transitive dependencies: the package helper
  resolves the complete non-system Mach-O closure, rewrites every bundled
  load edge, and validates the result from an extracted archive.
- [x] A per-host package smoke exists: build + clean-box-run of a
  packaged reference demo (`IRShapeDebug` is the wired
  `irreden_package_target` reference) on each of the three hosts; on Linux
  the `linux-package.yml` container run counts.
- [x] The `BUILD.md` "maturing the Linux build is first-class ongoing
  work / expect Linux-only breaks" caveat is retired — Linux build
  breakage is no longer an expected class.
- [ ] `fleet:needs-<host>-smoke` backlogs stay drained as a matter of
  course (platform-catchup is routine, not archaeology).

## Non-goals
Mobile or console targets; installer tooling, notarization, or signing
beyond the existing ad-hoc re-sign; WSL MIDI forwarding (MIDI demos run
from the Windows-native clone by design).

## Current state
Checked against master `f980aa72e` on 2026-12-23; row 2 updated on 2026-12-24.
Rows 1 to 3 verify; row 4 is open.

Three debug presets with release twins (`CMakePresets.json`), bootstrap
scripts for Linux and macOS (`scripts/bootstrap_linux.sh`,
`scripts/bootstrap_macos.sh`; none for Windows), and the native-Windows clone
as the authoritative does-this-actually-ship host. `irreden_package_target`
(`cmake/ir_functions.cmake`) stages the executable with its `data/`,
`shaders/` and `scripts/`, bundles the Windows DLL closure
(`cmake/windows_bundle_dlls.cmake`), the macOS Mach-O closure
(`cmake/macos_bundle_dylibs.cmake`) or the Linux ELF closure
(`cmake/linux_bundle_so.cmake`, FFmpeg included, with license notices), and
zips `<target>-<os>-<arch>.zip`; `IRShapeDebug`, `IRPersistRoundtrip` and
`IRSceneReset` are wired, and the launcher's Package button builds the target.
`scripts/package-verify.py` audits the extracted archive's library closure on
each host. Packaged archives are internal: each bundles GPL and LGPL libraries
without their source or an offer of it, and `BUILD.md` records that none
leaves the project until the owner chooses a release route (PR #6183, closing
#6158).

Row 2: `scripts/package-smoke.py` (#4765, PR #4778) is the automated clean-box
smoke. Its macOS arm is measured (`IRShapeDebug` runs CLEAN under the
Homebrew-denial `sandbox-exec` profile with `DYLD_*` unset; an archive missing
`libglfw.3.dylib` fails with the dyld error) and its Windows arm is measured
(#4774: CLEAN with `PATH` reduced to `System32` + `SystemRoot`; an archive
missing `avcodec-62.dll` exits 127). On Linux, `linux-package.yml` builds
`IRShapeDebugPackage` on every PR that touches the packaging files, audits the
archive, checks that the audit names a deleted `libavcodec`, and runs the
package in an Ubuntu 24.04 container without FFmpeg (PR #6157). On 2026-12-24
the owner accepted that container run as the Linux arm, so row 2 is met. The
native fleet-host run of `package-smoke.py` with its loader-failure control
(#4775) is still open; it adds coverage and no longer gates the row.

Row 3: the Linux "expect breakage" caveat is gone (PR #3260); `BUILD.md` says
a Linux-only break is fixed in a dedicated PR. `engine-tests.yml` builds the
test targets, `IRShapeDebug`, `IRSpriteDemo` and `IRLuaApiDump` on Linux for
every PR that touches engine, creation, test or CMake paths.

Row 4: smoke labels are a post-merge ledger since #4160 (the OpenGL tier mints
`fleet:needs-windows-smoke` only). 56 merged PRs carry an undrained
`fleet:needs-windows-smoke`, the oldest merged 2026-09-21 and the newest
2026-12-19; no merged PR carries `fleet:needs-macos-smoke`; the retired
`fleet:needs-linux-smoke` is still on 54 merged PRs (2026-06-08 to
2026-10-04). Row 4 stays open on the Windows backlog.

## Progress ledger
| Date | Epic / issue | Delta |
|---|---|---|
| 2026-07-20 | — | objective seeded |
| 2026-09-12 | PR #3260 | `BUILD.md` "maturing the Linux build / expect Linux-specific breakage" caveat removed; `engine-tests.yml` builds `linux-debug` demos on every PR. Row 3 verifies. |
| 2026-10-06 | #4160 | smoke labels become a post-merge ledger; `fleet:needs-linux-smoke` retired for minting (the OpenGL tier routes to Windows) |
| 2026-10-12 | #4352 | Windows package bundles the exe's full transitive DLL closure (FFmpeg + codecs + MinGW runtime); a hand-run clean-box launch and `--auto-record` pass with only the system dirs on `PATH`. The automated per-host smoke row stays open. |
| 2026-10-13 | #4333 / PR #4394 | macOS package bundles and ad-hoc signs the complete non-system dylib closure; an extracted-archive audit proves all load edges are bundle-local. The automated per-host smoke row stays open. |
| 2026-10-22 | #4674 | IRLauncher shows Package on targets whose `creation.json` sets `package` (`IRShapeDebug`, `IRPersistRoundtrip`, `IRSceneReset`): it builds `<target>Package` and shows the archive path the catalog finds. It does not run a clean-box smoke, so the per-host smoke row stays open. |
| 2026-10-27 | sweep; #4765 | re-verified against master `ee85797c0`; row 3 ticked; backlog depth measured (windows 36, oldest 2026-09-21; macos 12, oldest 2026-08-21); #4765 filed for the automated package smoke (row 2) |
| 2026-10-27 | #4765 | `scripts/package-smoke.py` automates the clean-box smoke via new `ir-run` child options (`--child-env` / `--child-unset` / `--child-prefix`) that restrict only the packaged executable. macOS arm measured: `IRShapeDebug` runs CLEAN under the Homebrew-denial `sandbox-exec` profile with `DYLD_*` unset; an archive missing `libglfw.3.dylib` fails with the dyld error. The per-host smoke row stays open until the Windows (#4774) and Linux (#4775) arms land. |
| 2026-10-28 | #4774, #4775 | Windows and Linux arms approved for their native runs (`fleet:agent-approved`, plan-residual of #4765; host-pinned) |
| 2026-10-31 | #4774 | Windows arm measured natively: `scripts/package-smoke.py` passes on `IRShapeDebug` (`RESULT=CLEAN`), and an archive missing `avcodec-62.dll` fails (`exit=127`, `RESULT=FAIL`). The harness now passes the clean-box `PATH` in MSYS POSIX form, because the Windows form is split at the drive colons. It also reads `SystemRoot` case-insensitively, because native Python spells it `SYSTEMROOT`. Row 2 stays open for the Linux arm (#4775). |
| 2026-12-19 | #6136 | Linux package bundles the exe's ELF closure (FFmpeg + codecs) with `$ORIGIN` runpaths, license notices and the license texts they name. `linux-package.yml` audits the archive and runs `IRShapeDebug` CLEAN in an Ubuntu 24.04 container without FFmpeg. The per-host smoke row stays open for the fleet-host run and its loader-failure control (#4775). |
| 2026-12-20 | #6158 / PR #6183 | `BUILD.md` records that packaged archives stay internal until the owner chooses a release route for the bundled GPL and LGPL libraries |
| 2026-12-23 | sweep | re-verified against master `f980aa72e`; backlog depth measured: windows 36 → 56 merged PRs (oldest 2026-09-21), macos 12 → 0, the retired linux label still on 54; row 2 stays open for the native Linux run (#4775); no row ticks |
| 2026-12-24 | owner decision | row 2 reworded so the hosted `linux-package.yml` container run counts as the Linux arm, and ticked; macOS and Windows arms were already measured (#4765, #4774); #4775 stays open and no longer gates the row |
