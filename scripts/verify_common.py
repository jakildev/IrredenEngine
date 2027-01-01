#!/usr/bin/env python3
"""Shared helpers for the cull/render/gui/light verify-harness family.

``cull-verify.py``, ``render-verify.py``, ``gui-verify.py``,
``light-verify.py``, and ``author-entity.py`` all import from this module for
process-run wrappers, worktree/backend detection, executable discovery, the
``GUI-ASSERT`` log parser (``gui-verify`` + ``author-entity``), and pixel-diff
comparison against ``render-compare.py``. render-verify.py's ``_run_capture``
(an ``--auto-screenshot`` demo-capture runner) and ``_compare_shot`` are
domain-specific and stay local to that file.

Assumes this file lives at ``<repo>/scripts/verify_common.py``, alongside the
harnesses that import it (they run as ``__main__`` from this directory, so
``import verify_common`` resolves via ``sys.path[0]``).
"""

from __future__ import annotations

import atexit
import json
import os
import platform
import re
import shlex
import shutil
import struct
import subprocess
import sys
from collections.abc import Callable
from pathlib import Path
from typing import Any

from fleet import fleet_display_session
from fleet.fleet_codex_doctor import display_counts

SCRIPT_DIR = Path(__file__).resolve().parent
sys.path.insert(0, str(SCRIPT_DIR.parent / "engine" / "tools" / "py"))

import ir_build_record  # noqa: E402

RENDER_COMPARE = SCRIPT_DIR / "render-compare.py"

# One GUI-ASSERT line emitted by IRPrefab::GuiTest::evaluate() under
# --auto-screenshot:
#   GUI-ASSERT shot=<N> label=<lbl> kind=<K> target=<eid> name=<tag>
#             result=PASS|FAIL actual=<val>
# Shared by every harness that reads the harness's assertion log
# (gui-verify.py, author-entity.py) so the pattern lives in one place.
GUI_ASSERT_RE = re.compile(
    r"GUI-ASSERT\s+"
    r"shot=(\S+)\s+"
    r"label=(\S+)\s+"
    r"kind=(\S+)\s+"
    r"target=(\S+)\s+"
    r"name=(\S+)\s+"
    r"result=(PASS|FAIL)\s+"
    r"actual=(.*)"
)

# One line emitted when a GUI-test shot reaches its evaluation frame, including
# shots whose assertion table is intentionally empty.
GUI_ASSERT_COVERAGE_RE = re.compile(r"GUI-ASSERT-COVERAGE\s+shot=(\d+)\b")

# One line emitted when a GUI-test shot starts. The denominator announces the
# complete table even when a later shot exits before producing an assertion.
GUI_TEST_SHOT_RE = re.compile(r"GuiTest\s+(\d+)/(\d+):")

# The GUI layout audit (IRPrefab::GuiAudit::logReport), armed by a creation's
# --gui-layout-check: one line per finding, then one summary per capture frame,
# logged with a count of 0 too:
#   GUI-LAYOUT <kind> <idA> <idB> <x> <y> <w> <h> shot=<i> label=<shot>
#   GUI-LAYOUT-SUMMARY <n> shot=<i> label=<shot>
GUI_LAYOUT_CHECK_FLAG = "--gui-layout-check"
GUI_LAYOUT_RE = re.compile(
    r"GUI-LAYOUT\s+"
    r"(\S+)\s+(\d+)\s+(\d+)\s+"
    r"(-?\d+)\s+(-?\d+)\s+(\d+)\s+(\d+)\s+"
    r"shot=(\d+)\s+label=(\S*)"
)
GUI_LAYOUT_SUMMARY_RE = re.compile(r"GUI-LAYOUT-SUMMARY\s+(\d+)\s+shot=(\d+)\b")

# Full-frame captures are ``screenshot_<6-digit-index>.png``. ROI crop files
# share that prefix but append ``_<shotLabel>__crop_<crop>.png`` and land in the
# same directory (see VideoManager::writePendingRoiCrops). A bare
# ``screenshot_*.png`` glob matches both, and since ``.`` < ``_`` the crops sort
# *between* full frames — so a first-N slice of that glob picks 128x128 crops as
# full shots, and any positional shot->label/reference mapping silently shifts.
# Match the index-only form so crops never enter a full-frame index mapping.
# Crops are still compared where a harness wants them, but by *constructing* the
# filename from the full frame (render-verify.py's crop gate), never by globbing.
FULL_FRAME_RE = re.compile(r"screenshot_\d+\.png")

# The one-line verdict ir-run prints for every self-terminating run
# (``engine/tools/bin/ir-run`` ``ir_report_result``): CLEAN, CRASH,
# ALIVE-TIMEOUT, TERM-IGNORED, LOCK-FAILED, HOST-CLOSED, or NO-DISPLAY.
# HOST-CLOSED shares CRASH's non-zero exit status, so only this token tells
# them apart. ALIVE-TIMEOUT and TERM-IGNORED are both watchdog stops: the run
# never reached its end, and TERM-IGNORED also ignored the watchdog's TERM.
RUN_RESULT_RE = re.compile(r"ir-run: RESULT=([A-Z][A-Z-]*)")

# Windows' hang handling closed a Not Responding window: host interference,
# neither a pass nor a demo failure — re-run (docs/agents/FLEET.md
# §"Clean-exit policy").
HOST_CLOSED = "HOST-CLOSED"
NO_DISPLAY = "NO-DISPLAY"
ALIVE_TIMEOUT = "ALIVE-TIMEOUT"
TERM_IGNORED = "TERM-IGNORED"
WATCHDOG_STOPS = (ALIVE_TIMEOUT, TERM_IGNORED)
# ir-acquire never granted the run its lock inside the queue bound: the exe
# never ran, so the pass has no verdict.
LOCK_FAILED = "LOCK-FAILED"
EXIT_ENV_FAIL = 69


def report_no_display(prefix: str) -> None:
    """Report the host state that prevents a display-backed verifier from running."""
    counts = _display_counts()
    suffix = ""
    if counts is not None:
        online, awake, screens = counts
        suffix = f" (CoreGraphics online={online} awake={awake} NSScreen={screens})"
    print(
        f"{prefix}ENV-FAIL: Discovered 0 display monitors "
        "(the host session has no WindowServer connection; sign in or wake the Aqua session)"
        f"{suffix}"
    )


def _display_counts() -> tuple[int, int, int] | None:
    if platform.system() != "Darwin":
        return None
    try:
        return display_counts()
    except (OSError, subprocess.SubprocessError, ValueError):
        return None


def display_preflight(prefix: str) -> int | None:
    """Wake and hold the macOS display for this verifier, or stop it before launch.

    The hold lasts until this process exits, and its holder pid reaches every
    fleet-run child through ``HOLDER_ENV`` so they reuse it. A probe that
    cannot run leaves the launch to ir-run's zero-monitor backstop.
    """
    hold = fleet_display_session.hold_display(os.getpid())
    if hold.blocks_launch:
        hold.release()
        for line in hold.lines[:-1]:
            print(f"{prefix}{line}")
        print(f"{prefix}ENV-FAIL: {hold.failure}")
        return EXIT_ENV_FAIL
    for line in hold.lines:
        print(f"{prefix}{line}")
    if hold.holder_pid is not None:
        os.environ[fleet_display_session.HOLDER_ENV] = str(hold.holder_pid)
        atexit.register(hold.release)
    return None


def run_result(output: str) -> str | None:
    """The last ``ir-run: RESULT=<token>`` token in ``output``, or ``None``."""
    found = RUN_RESULT_RE.findall(output)
    return found[-1] if found else None


def collect_full_frames(shots_dir: Path) -> list[Path]:
    """Full-frame captures in ``shots_dir``, index-ordered, crops excluded.

    The single crop-exclusion point for the verify-harness family — see
    ``FULL_FRAME_RE`` for why a bare glob is wrong. Harnesses that need a count
    expectation layer it on top of this list rather than re-deriving the
    filter; a second private copy is how the guard goes missing from a sibling.
    """
    return sorted(p for p in shots_dir.glob("screenshot_*.png")
                  if FULL_FRAME_RE.fullmatch(p.name))


def resolve_bash() -> str:
    """Full path to a POSIX-capable bash.

    Bare ``"bash"`` resolves fine via PATH on Linux/macOS. On Windows,
    ``CreateProcess``'s own PATH search can land on the WSL launcher stub in
    System32 instead of Git/MSYS bash — its filesystem namespace can't open
    a native Windows path. ``shutil.which`` walks the same PATH
    order Python trusts and lands on the right one.
    """
    if platform.system() != "Windows":
        return "bash"
    return shutil.which("bash") or r"C:\Program Files\Git\bin\bash.exe"


def platform_launch_argv(cmd: list[str]) -> list[str]:
    """Rewrite an argv list so Windows's ``CreateProcess`` can launch it.

    ``fleet-run`` / ``fleet-build`` are extensionless bash scripts on PATH;
    native-Windows Python resolves an argv[0] with no extension only via an
    implicit ``.exe`` append, so a bare ``subprocess.Popen(["fleet-run", ...])``
    dies ``FileNotFoundError: [WinError 2]`` before the demo even starts.
    Routing the same command line through bash sidesteps that. A no-op
    everywhere else.
    """
    if platform.system() != "Windows":
        return cmd
    return [resolve_bash(), "-lc", " ".join(shlex.quote(c) for c in cmd)]


def resolve_fleet_run() -> str:
    """This checkout's ``scripts/fleet/fleet-run``, or ``$FLEET_RUN``.

    Not the ``fleet-run`` on PATH: that one belongs to whichever clone
    install.sh linked, and its ir-run rejects an option this checkout added
    with exit 2. POSIX form, so ``platform_launch_argv``'s ``bash -lc`` reads
    it on native Windows. Raises ``FileNotFoundError`` when the wrapper is
    missing.
    """
    wrapper = Path(os.environ.get("FLEET_RUN") or SCRIPT_DIR / "fleet" / "fleet-run")
    if not wrapper.is_file():
        raise FileNotFoundError(f"no fleet-run wrapper at {wrapper}")
    return wrapper.as_posix()


def resolve_fleet_build() -> str:
    """This checkout's ``scripts/fleet/fleet-build``, or ``$FLEET_BUILD``.

    An installed ``fleet-build`` from an older clone writes no build record, so
    a run that built through it would be refused as stale.
    """
    wrapper = Path(os.environ.get("FLEET_BUILD") or SCRIPT_DIR / "fleet" / "fleet-build")
    if not wrapper.is_file():
        raise FileNotFoundError(f"no fleet-build wrapper at {wrapper}")
    return wrapper.as_posix()


def resolve_build_dir(explicit: str | None, worktree: Path) -> Path:
    """The absolute build directory a verifier builds, launches and grades.

    ``--build-dir``, then ``$IRREDEN_BUILD_DIR`` (which ir-build and ir-run
    also follow), then ``<worktree>/build``.
    """
    selected = explicit or os.environ.get("IRREDEN_BUILD_DIR") or worktree / "build"
    return Path(selected).resolve()


def build_targets(targets: list[str], worktree: Path, build_dir: Path) -> None:
    """Build ``targets`` into ``build_dir`` through this checkout's wrapper.

    In one build, because each build drops the records of the one before it.
    """
    run([resolve_fleet_build(), "--target", *dict.fromkeys(targets)], cwd=worktree,
        env={**os.environ, "IRREDEN_BUILD_DIR": str(build_dir.resolve())})


class StaleBuildExit(SystemExit):
    """A target is not a current build; the message names the rebuild command.

    The command names every one of ``targets``: a build of one drops the
    records of the rest.
    """

    def __init__(self, build_dir: Path, targets: list[str],
                 stale: ir_build_record.StaleBuild) -> None:
        newer = f"\n  changed: {stale.newer}" if stale.newer else ""
        super().__init__(
            f"STALE-BUILD: {stale.target} in {build_dir}: {stale.reason}{newer}\n"
            f"  rebuild: IRREDEN_BUILD_DIR={shlex.quote(str(build_dir))} "
            f"{shlex.quote(resolve_fleet_build())} --target {' '.join(targets)}")


def require_fresh_builds(build_dir: Path, targets: list[str]) -> Callable[[], None]:
    """Stop unless every target's executable matches the tree it was built from.

    That tree is the one ``build_dir`` was configured from, which need not be
    the caller's checkout. Raises ``StaleBuildExit``.

    Nothing keeps a build out afterwards, so the caller calls the returned
    function after each launch, before it reads the exit status, grades or
    stores anything. It raises too if a build has started since this check.
    """
    targets = list(dict.fromkeys(targets))

    def exit_if_stale(check: Callable[[], Any]) -> Any:
        try:
            return check()
        except ir_build_record.StaleBuild as stale:
            raise StaleBuildExit(build_dir, targets, stale) from None

    proof = exit_if_stale(lambda: ir_build_record.prove(build_dir, targets))
    return lambda: exit_if_stale(proof.confirm)


def differs_within_tolerance(result: dict[str, Any] | None) -> bool:
    """True for a passing reference comparison that is not identical.

    ``match_pct`` counts pixels past a per-pixel tolerance, so it reads 100 for
    a small change; only ``max_delta`` separates it from an identical image.
    """
    return bool(result and result.get("pass") and result.get("max_delta", 0) > 0)


def report_differences(prefix: str, names: list[str], list_names: bool) -> None:
    """Print how many passing comparisons differ, and which with ``list_names``."""
    hint = "" if list_names or not names else " (--list-differences names them)"
    print(f"{prefix}{len(names)} passing image comparison(s) differ from their "
          f"reference{hint}")
    if list_names:
        for name in names:
            print(f"  ~ {name}")


def select_package_zip(build_dir: Path, target: str, host_platform: str,
                       zip_path: Path | None) -> Path:
    """``zip_path``, else the one ``<target>-<host_platform>-*.zip`` in ``build_dir``.

    ``irreden_package_target`` names its archive ``<target>-<platform>-<arch>.zip``.
    Raises ``ValueError`` when no single archive matches or the file is missing.
    """
    if zip_path is None:
        zips = sorted(build_dir.glob(f"{target}-{host_platform}-*.zip"))
        if len(zips) != 1:
            raise ValueError(
                f"expected one {target}-{host_platform}-*.zip in {build_dir}, "
                f"found {[path.name for path in zips]}; build {target}Package "
                f"or pass --zip")
        zip_path = zips[0]
    if not zip_path.is_file():
        raise ValueError(f"no package at {zip_path}")
    return zip_path


def png_dimensions(path: Path) -> tuple[int, int]:
    """Read (width, height) from a PNG's IHDR chunk without decoding pixels.

    IHDR is always the first chunk, so this is a fixed 24-byte header peek —
    far cheaper than a full ``render-compare.read_png`` decode when the only
    thing needed is the frame size. Used by render-verify.py's structural-gate
    ``roi_at`` scaling; pivot-verify.py's ``_output_scale_factor`` implements
    the same peek independently rather than importing this (unconsolidated
    sibling, not yet migrated).
    """
    with open(path, "rb") as f:
        header = f.read(24)
    if header[:8] != b"\x89PNG\r\n\x1a\n" or header[12:16] != b"IHDR":
        raise ValueError(f"{path}: not a PNG or missing IHDR")
    width, height = struct.unpack(">II", header[16:24])
    return width, height


def run(cmd: list[str], cwd: Path | None = None, check: bool = True,
        env: dict[str, str] | None = None, timeout: int | None = None) -> int:
    print("+ " + " ".join(cmd), flush=True)
    proc = subprocess.run(platform_launch_argv(cmd), cwd=str(cwd) if cwd else None,
                          env=env, timeout=timeout)
    if check and proc.returncode != 0:
        raise SystemExit(f"command failed ({proc.returncode}): {' '.join(cmd)}")
    return proc.returncode


def run_capture(cmd: list[str], cwd: Path | None = None,
                 timeout: int | None = None) -> tuple[int, str]:
    print("+ " + " ".join(cmd), flush=True)
    # errors="replace": the child's stdout can carry non-UTF-8 bytes that
    # aren't ours to sanitize — e.g. the engine logs system audio/MIDI device
    # names verbatim, and a device named "Robert's iPhone" emits a Mac-Roman
    # 0xd5 apostrophe. Strict decoding (the text=True default) raises
    # UnicodeDecodeError mid-stream and aborts the whole verify run. The
    # harnesses only ever grep for ASCII markers (GUI-ASSERT / PASS / FAIL /
    # screenshot paths), so replacing an undecodable byte with U+FFFD is loss-
    # free for our purposes.
    proc = subprocess.Popen(
        platform_launch_argv(cmd), cwd=str(cwd) if cwd else None,
        stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
        text=True, encoding="utf-8", errors="replace",
    )
    lines: list[str] = []
    if proc.stdout is None:
        raise RuntimeError("stdout unavailable (Popen stdout=PIPE failed)")
    for line in proc.stdout:
        print(line, end="", flush=True)
        lines.append(line)
    proc.wait(timeout=timeout)
    return proc.returncode, "".join(lines)


def parse_gui_asserts(output: str) -> list[dict[str, str]]:
    """Extract every GUI-ASSERT line from a captured run into dict rows."""
    rows: list[dict[str, str]] = []
    for m in GUI_ASSERT_RE.finditer(output):
        shot, label, kind, target, name, result, actual = m.groups()
        rows.append(dict(shot=shot, label=label, kind=kind, target=target,
                         name=name, result=result, actual=actual.strip()))
    return rows


def announced_shot_count(output: str) -> int:
    """The shot-table size the ``GuiTest i/N:`` lines announce; 0 with none."""
    return max((int(total) for _, total in GUI_TEST_SHOT_RE.findall(output)), default=0)


def missing_gui_assert_shots(output: str,
                             assertions: list[dict[str, str]]) -> list[int]:
    """Zero-based shot indices that never reached assertion evaluation."""
    shot_count = announced_shot_count(output)
    if not shot_count:
        return []
    covered_shots = {int(row["shot"]) for row in assertions
                     if row["shot"].isdigit()}
    covered_shots.update(int(m.group(1))
                         for m in GUI_ASSERT_COVERAGE_RE.finditer(output))
    return sorted(set(range(shot_count)) - covered_shots)


def print_assert_table(assertions: list[dict[str, str]]) -> None:
    """Print the aligned pass/fail table both GUI harnesses render."""
    widths = dict(shot=6, label=30, kind=14, name=26, result=8)
    header = (f"{'shot':<{widths['shot']}} {'label':<{widths['label']}} "
              f"{'kind':<{widths['kind']}} {'name':<{widths['name']}} "
              f"{'result':<{widths['result']}} actual")
    print(header)
    print("-" * (sum(widths.values()) + 4 + 30))
    for a in assertions:
        print(
            f"{a['shot']:<{widths['shot']}} {a['label']:<{widths['label']}} "
            f"{a['kind']:<{widths['kind']}} {a['name']:<{widths['name']}} "
            f"{a['result']:<{widths['result']}} {a['actual']}"
        )


def report_gui_asserts(output: str, prefix: str = "",
                       timeout: int | None = None) -> tuple[list[dict[str, str]],
                                                             bool,
                                                             list[dict[str, str]],
                                                             list[int]]:
    """Parse a captured run, print the pass/fail table + summary, and return
    ``(assertions, hung, failures, missing_shots)``.

    Shared by every GUI harness (gui-verify, author-entity) so the
    parse → table → count → failure-list flow lives in one place. Each caller
    keeps its own policy for the empty-assertion case. ``timeout``, when passed,
    is the caller's ``--timeout`` value in seconds, echoed into the hung message
    for diagnosis."""
    hung = any(f"RESULT={stop}" in output for stop in WATCHDOG_STOPS)
    if hung:
        at = f" at --timeout {timeout}s" if timeout is not None else ""
        print(f"{prefix}run hung: watchdog killed it{at} before the shot table completed")
    assertions = parse_gui_asserts(output)
    missing_shots = missing_gui_assert_shots(output, assertions)
    print()
    if not assertions:
        if missing_shots:
            missing = ", ".join(map(str, missing_shots))
            print(f"{prefix}shots with zero GUI-ASSERT lines: {missing}")
        return assertions, hung, [], missing_shots
    print_assert_table(assertions)
    failures = [a for a in assertions if a["result"] == "FAIL"]
    print(f"\n{prefix}{len(assertions) - len(failures)}/{len(assertions)} assertions passed")
    if failures:
        print("\nFailing assertions:")
        for a in failures:
            print(f"  shot={a['shot']} name={a['name']} kind={a['kind']} actual={a['actual']}")
    if missing_shots:
        missing = ", ".join(map(str, missing_shots))
        print(f"\n{prefix}shots with zero GUI-ASSERT lines: {missing}")
    return assertions, hung, failures, missing_shots


# An IREngine.handOff child logs into its parent's output between these lines.
HAND_OFF_RE = re.compile(
    r"IREngine\.handOff: suspending for .*?(?:IREngine\.handOff: resumed|\Z)", re.DOTALL)


def parse_gui_layout(output: str) -> tuple[list[dict[str, str]], dict[int, int]]:
    """Extract the layout audit's finding rows and its per-shot summary counts."""
    findings = [
        dict(kind=kind, a=a, b=b, x=x, y=y, w=w, h=h, shot=shot, label=label)
        for kind, a, b, x, y, w, h, shot, label in GUI_LAYOUT_RE.findall(output)
    ]
    summaries = {int(shot): int(count)
                 for count, shot in GUI_LAYOUT_SUMMARY_RE.findall(output)}
    return findings, summaries


def report_gui_layout(output: str, prefix: str = "",
                      allow_findings: bool = False) -> bool:
    """Print the layout audit's findings and return True when the run fails it.

    Fails when no shot logged a summary, when a shot announced by ``GuiTest
    i/N:`` logged none (it never reached the audit), and, unless
    ``allow_findings``, when any summary counts a finding. Shots of a target
    the run hands off to are not part of the audit."""
    output = HAND_OFF_RE.sub("", output)
    findings, summaries = parse_gui_layout(output)
    missing = sorted(set(range(announced_shot_count(output))) - set(summaries))
    print()
    for row in findings:
        print(f"{prefix}GUI-LAYOUT shot={row['shot']} label={row['label']} {row['kind']} "
              f"{row['a']} {row['b']} at ({row['x']},{row['y']}) {row['w']}x{row['h']}")
    total = sum(summaries.values())
    print(f"{prefix}{total} layout finding(s) over {len(summaries)} shot(s)")
    if not summaries:
        print(f"{prefix}{GUI_LAYOUT_CHECK_FLAG} requested but no GUI-LAYOUT-SUMMARY line "
              "was logged (does the target wire the check?)")
        return True
    if missing:
        print(f"{prefix}shots with no GUI-LAYOUT-SUMMARY line: "
              f"{', '.join(map(str, missing))}")
        return True
    if total and not allow_findings:
        print(f"{prefix}layout findings fail the run (use --allow-layout-findings to report "
              "them only)")
        return True
    return False


def detect_worktree_root(start: Path) -> Path:
    proc = subprocess.run(["git", "-C", str(start), "rev-parse", "--show-toplevel"],
                          capture_output=True, text=True, check=True)
    return Path(proc.stdout.strip())


_PRESET_BY_SYSTEM = {
    "darwin": "macos-debug",
    "linux": "linux-debug",
    "windows": "windows-debug",
}

# Every preset detect_backend can name for a supported host. Any other return
# value is the unknown-OS fallback, which owns no reference set.
KNOWN_PRESETS = tuple(_PRESET_BY_SYSTEM.values())


def detect_backend(build_dir: Path) -> str:
    """Return the preset name for the host, e.g. 'macos-debug'.

    Derived from ``platform.system()`` — matches the convention used by the
    ``backend-parity`` skill (``uname -s``). This assumes the harness runs
    on the same host that built the tree under ``build_dir``; we also
    require ``build/CMakeCache.txt`` to exist so we fail loudly if no
    configure has run.
    """
    cache = build_dir / "CMakeCache.txt"
    if not cache.exists():
        raise SystemExit(
            f"no CMakeCache.txt at {cache} — run `cmake --preset <name>` first"
        )
    system = platform.system().lower()
    return _PRESET_BY_SYSTEM.get(system, f"{system}-debug")


def find_exe(build_dir: Path, target_name: str, demo_name: str) -> Path:
    """Locate the demo's executable in its CMake output dir.

    Scoped to ``build/creations/demos/<demo>/`` first so we don't
    accidentally pick up a build-intermediate copy from elsewhere in
    the tree. Falls back to the full ``build/`` walk if that subtree
    is absent (e.g. editor creations under a different layout). The tree's
    top-level ``package/`` is skipped: a build of the target does not refresh
    the copy staged there.
    """
    package_dir = build_dir / ir_build_record.PACKAGE_DIR
    search_roots = [
        build_dir / "creations" / "demos" / demo_name,
        build_dir,
    ]
    names = (target_name, f"{target_name}.exe")
    for root in search_roots:
        if not root.exists():
            continue
        for name in names:
            candidates = [p for p in root.rglob(name)
                          if p.is_file() and os.access(p, os.X_OK)
                          and not p.is_relative_to(package_dir)]
            if candidates:
                candidates.sort(key=lambda p: len(p.parts))
                return candidates[0]
    raise SystemExit(f"could not find executable {target_name} under {build_dir}")


def compare(actual: Path, reference: Path, diff_out: Path | None,
            thresholds: dict[str, Any] | None = None,
            classify: bool = False) -> dict[str, Any]:
    thresholds = thresholds or {}
    cmd = [
        sys.executable, str(RENDER_COMPARE),
        str(actual), str(reference),
        "--json",
        "--per-pixel-tol", str(thresholds.get("per_pixel_tol", 8)),
        "--threshold-match-pct", str(thresholds.get("match_pct", 99.9)),
        "--threshold-max-delta", str(thresholds.get("max_delta", 64)),
        "--threshold-psnr", str(thresholds.get("psnr_db", 35.0)),
    ]
    if diff_out:
        cmd.extend(["--diff-out", str(diff_out)])
    if classify:
        cmd.append("--classify")
    proc = subprocess.run(cmd, capture_output=True, text=True)
    if proc.returncode == 2:
        raise SystemExit(f"render-compare errored: {proc.stderr}")
    try:
        return json.loads(proc.stdout)
    except json.JSONDecodeError as e:
        raise SystemExit(f"render-compare returned non-JSON: {proc.stdout!r} ({e})")


def run_pass(cmd: list[str], cwd: Path, shots_dir: Path,
             timeout: int | None = None) -> tuple[int, str, list[Path]]:
    """Clear ``shots_dir``, run ``cmd``, and collect the resulting full frames.

    The returned list is ``collect_full_frames(shots_dir)`` — ROI crops are
    excluded, so callers may index it positionally against a shot table.

    Callers that run multiple passes against the same ``shots_dir`` (e.g.
    light-verify's domain-matrix / boundary-sweep / hover-sweep flags) must
    route any per-pass diff output to a directory that is a *sibling* of
    ``shots_dir``, not nested under it — this function ``rmtree``s
    ``shots_dir`` on every call, which would silently wipe a previous pass's
    diff images if they lived underneath it.
    """
    if shots_dir.exists():
        shutil.rmtree(shots_dir)
    shots_dir.mkdir(parents=True, exist_ok=True)
    rc, output = run_capture(cmd, cwd=cwd, timeout=timeout)
    return rc, output, collect_full_frames(shots_dir)
