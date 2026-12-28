#!/usr/bin/env python3
"""gui-verify — build a creation, run it headless, parse GUI-ASSERT output, report pass/fail.

Parses the per-assertion result log emitted by IRPrefab::GuiTest::evaluate()
when a creation is run with --auto-screenshot. Exits non-zero on any FAIL.

With --gui-layout-check among the target args, also parses the GUI layout
audit's lines and exits non-zero when a shot reports a finding (unless
--allow-layout-findings) or never reports a summary.

With --help-probe among the target args, also exits non-zero when the probe
never logs its completion line.

Usage:
    python3 scripts/gui-verify.py IRVoxelEditor
    python3 scripts/gui-verify.py IRVoxelEditor --warmup-frames 15 --timeout 60
    python3 scripts/gui-verify.py IRVoxelEditor --no-build
    python3 scripts/gui-verify.py IRVoxelEditor -- --gui-session drag_probe
    python3 scripts/gui-verify.py IRVoxelEditor -- --gui-layout-check
"""

from __future__ import annotations

import argparse
import json
import re
import tempfile
from pathlib import Path
from typing import Any

import verify_common

MATRIX_ID_RE = re.compile(r"[A-Za-z0-9_.-]+")
HELP_PROBE_FLAG = "--help-probe"
# Logged by IRPrefab::Presentation::detail::finishProbe().
HELP_PROBE_COMPLETE = "HELP-PROBE-COMPLETE"
# The whole client-log record: an assertion's text can carry the bare marker.
HELP_PROBE_COMPLETE_RE = re.compile(
    rf"^\[[^\]\n]*\] \[ClientLog\] \[info\] {HELP_PROBE_COMPLETE}$", re.MULTILINE
)


def load_matrix(path: Path) -> list[dict[str, Any]]:
    try:
        document = json.loads(path.read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError) as exc:
        raise ValueError(f"cannot read matrix: {exc}") from exc
    if not isinstance(document, dict) or not isinstance(document.get("runs"), list):
        raise ValueError("matrix root must contain a runs array")

    runs = document["runs"]
    seen: dict[str, dict[str, Any]] = {}
    for index, row in enumerate(runs):
        if not isinstance(row, dict):
            raise ValueError(f"runs[{index}] must be an object")
        run_id = row.get("id")
        args = row.get("args")
        if not isinstance(run_id, str) or MATRIX_ID_RE.fullmatch(run_id) is None:
            raise ValueError(f"runs[{index}].id must match {MATRIX_ID_RE.pattern}")
        if run_id in seen:
            raise ValueError(f"duplicate matrix id: {run_id}")
        if not isinstance(args, list) or not all(isinstance(arg, str) for arg in args):
            raise ValueError(f"matrix run {run_id}: args must be an array of strings")
        preferences = row.get("preferences")
        if preferences is not None and (
            not isinstance(preferences, str) or MATRIX_ID_RE.fullmatch(preferences) is None
        ):
            raise ValueError(f"matrix run {run_id}: invalid preferences group")
        predecessor = row.get("predecessor")
        if predecessor is not None:
            if not isinstance(predecessor, str) or predecessor not in seen:
                raise ValueError(
                    f"matrix run {run_id}: predecessor must name an earlier run"
                )
            if preferences is None or seen[predecessor].get("preferences") != preferences:
                raise ValueError(
                    f"matrix run {run_id}: predecessor must share its preferences group"
                )
        seen[run_id] = row
    return runs


def assertion_record(run_id: str, exit_code: int, output: str) -> bytes:
    assertions = [
        {
            key: row[key]
            for key in ("shot", "label", "kind", "name", "result", "actual")
        }
        for row in verify_common.parse_gui_asserts(output)
    ]
    record = {
        "id": run_id,
        "exit_code": exit_code,
        "run_result": verify_common.run_result(output),
        "assertions": assertions,
    }
    return (json.dumps(record, indent=2, ensure_ascii=False) + "\n").encode("utf-8")


def compare_record(expected_path: Path, actual: bytes) -> bool:
    try:
        return expected_path.read_bytes() == actual
    except OSError:
        return False


def run_matrix(args: Any, runs: list[dict[str, Any]]) -> None:
    destination = Path(args.record or args.compare)
    if args.record:
        destination.mkdir(parents=True, exist_ok=True)
    elif not destination.is_dir():
        raise SystemExit(f"[gui-verify] compare directory not found: {destination}")

    mismatches: list[str] = []
    with tempfile.TemporaryDirectory(prefix="gui-verify-matrix-") as scratch:
        scratch_path = Path(scratch)
        for row in runs:
            run_id = row["id"]
            preferences = row.get("preferences", run_id)
            preferences_dir = scratch_path / preferences
            preferences_dir.mkdir(parents=True, exist_ok=True)
            run_cmd = [
                "fleet-run",
                "--env", f"IR_PREFS_DIR={preferences_dir}",
                "--timeout", str(args.timeout),
                args.target,
                "--auto-screenshot", str(args.warmup_frames),
                *row["args"],
            ]
            run_rc, output = verify_common.run_capture(run_cmd)
            run_result = verify_common.run_result(output)
            if run_result == verify_common.NO_DISPLAY:
                verify_common.report_no_display("[gui-verify] ")
                raise SystemExit(verify_common.EXIT_ENV_FAIL)
            if run_result in (
                None,
                verify_common.LOCK_FAILED,
                verify_common.HOST_CLOSED,
            ):
                result_name = run_result or "missing RESULT"
                print(f"[gui-verify] matrix {run_id}: ENV-FAIL ({result_name})")
                raise SystemExit(verify_common.EXIT_ENV_FAIL)

            record = assertion_record(run_id, run_rc, output)
            record_path = destination / f"{run_id}.json"
            if args.record:
                record_path.write_bytes(record)
                print(f"[gui-verify] matrix {run_id}: recorded")
            elif compare_record(record_path, record):
                print(f"[gui-verify] matrix {run_id}: equal")
            else:
                mismatches.append(run_id)
                print(f"[gui-verify] matrix {run_id}: DIFFERENT")

    if mismatches:
        print(
            f"[gui-verify] matrix compare: {len(runs) - len(mismatches)}/{len(runs)} "
            f"runs equal; different: {', '.join(mismatches)}"
        )
        raise SystemExit(1)
    action = "recorded" if args.record else "equal"
    print(f"[gui-verify] matrix {action}: {len(runs)}/{len(runs)} runs")


def argument_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(
        description="Run GUI tests headless and report per-assertion pass/fail."
    )
    parser.add_argument("target", help="CMake / ir-run executable name (e.g. IRVoxelEditor)")
    parser.add_argument(
        "--warmup-frames",
        type=int,
        default=10,
        metavar="N",
        help="Warmup frames passed as --auto-screenshot N (default: 10)",
    )
    parser.add_argument(
        "--no-build",
        action="store_true",
        help="Skip the fleet-build step (assume the binary is already built)",
    )
    parser.add_argument(
        "--timeout",
        type=int,
        default=120,
        metavar="S",
        help="Watchdog timeout in seconds passed to fleet-run (default: 120)",
    )
    parser.add_argument(
        "--allow-no-assertions",
        action="store_true",
        help="Allow a successful run with no GUI-ASSERT lines",
    )
    parser.add_argument(
        "--allow-layout-findings",
        action="store_true",
        help="With -- --gui-layout-check, report layout findings without failing the run",
    )
    parser.add_argument(
        "--matrix",
        type=Path,
        help="JSON session matrix to run with --record or --compare",
    )
    matrix_mode = parser.add_mutually_exclusive_group()
    matrix_mode.add_argument(
        "--record",
        type=Path,
        help="Record each matrix run's assertions and exit code under DIR",
    )
    matrix_mode.add_argument(
        "--compare",
        type=Path,
        help="Run the matrix and compare each result with DIR",
    )
    parser.add_argument(
        "target_args",
        nargs="*",
        metavar="-- TARGET_ARG ...",
        help="Extra args forwarded to the target, after a literal -- separator "
             "(e.g. -- --gui-session drag_probe --scene-size 20 20 20)",
    )
    return parser


def main() -> None:
    parser = argument_parser()
    args = parser.parse_args()

    if bool(args.matrix) != bool(args.record or args.compare):
        parser.error("--matrix requires exactly one of --record or --compare")
    if args.matrix and args.target_args:
        parser.error("target args belong in the matrix when --matrix is used")

    if verify_common.display_preflight("[gui-verify] ") is not None:
        raise SystemExit(verify_common.EXIT_ENV_FAIL)

    if not args.no_build:
        rc = verify_common.run(["fleet-build", "--target", args.target], check=False)
        if rc != 0:
            raise SystemExit(f"[gui-verify] fleet-build failed ({rc})")

    if args.matrix:
        try:
            runs = load_matrix(args.matrix)
        except ValueError as exc:
            parser.error(str(exc))
        run_matrix(args, runs)
        return

    run_cmd = [
        "fleet-run",
        "--timeout", str(args.timeout),
        args.target,
        "--auto-screenshot", str(args.warmup_frames),
    ] + list(args.target_args)
    run_rc, output = verify_common.run_capture(run_cmd)
    if verify_common.run_result(output) == verify_common.NO_DISPLAY:
        verify_common.report_no_display("[gui-verify] ")
        raise SystemExit(verify_common.EXIT_ENV_FAIL)

    # An --auto-screenshot GUI-test run must self-terminate. The fleet-run
    # watchdog reports a process still alive at --timeout as exit 0 ("healthy"
    # for generic smoke), which would mask a hung GUI test as a zero-assertion
    # success — report_gui_asserts surfaces an ALIVE-TIMEOUT or TERM-IGNORED
    # verdict as `hung`, which this harness treats as a failure.
    assertions, hung, failures, missing_shots = verify_common.report_gui_asserts(
        output, "[gui-verify] ", timeout=args.timeout)
    layout_failed = (
        verify_common.GUI_LAYOUT_CHECK_FLAG in args.target_args
        and verify_common.report_gui_layout(
            output, "[gui-verify] ", allow_findings=args.allow_layout_findings)
    )
    probe_incomplete = (
        HELP_PROBE_FLAG in args.target_args
        and HELP_PROBE_COMPLETE_RE.search(output) is None
    )
    if probe_incomplete:
        print(
            f"[gui-verify] help probe ended before its last step "
            f"(no {HELP_PROBE_COMPLETE} line)"
        )

    if not assertions:
        msg = "[gui-verify] no GUI-ASSERT lines found in output"
        if run_rc != 0 or hung or missing_shots or layout_failed or probe_incomplete:
            print(msg)
            raise SystemExit(1)
        if not args.allow_no_assertions:
            print(msg + " (use --allow-no-assertions for an assertion-free target)")
            raise SystemExit(1)
        print(msg + " (allowed by --allow-no-assertions)")
        return

    if (
        failures
        or missing_shots
        or run_rc != 0
        or hung
        or layout_failed
        or probe_incomplete
    ):
        raise SystemExit(1)


if __name__ == "__main__":
    main()
