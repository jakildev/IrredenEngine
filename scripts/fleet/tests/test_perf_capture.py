#!/usr/bin/env python3
"""Hermetic acceptance tests for the no-model idle performance-capture lane."""

from __future__ import annotations

import importlib.machinery
import importlib.util
import io
import json
import os
import shutil
import subprocess
import sys
import tempfile
import time
import unittest
from argparse import Namespace
from datetime import datetime
from pathlib import Path
from unittest import mock

ROOT = Path(__file__).resolve().parents[3]
FLEET = ROOT / "scripts" / "fleet"
SUBJECTS = (
    FLEET / "fleet-perf-capture",
    FLEET / "fleet_perf_capture.py",
    FLEET / "fleet_perf_witness.py",
)
missing = [str(path) for path in SUBJECTS if not path.is_file()]
if missing:
    print(f"SKIP: missing subject(s): {', '.join(missing)}", file=sys.stderr)
    raise SystemExit(3)
sys.path.insert(0, str(FLEET))

import fleet_gate_reader  # noqa: E402
import fleet_launch_admission  # noqa: E402
import fleet_perf_capture as capture_module  # noqa: E402
from fleet_perf_capture import (  # noqa: E402
    LABEL,
    RequestError,
    acquisition_layer,
    authorize_revision,
    fetch_reachable_commit,
    idle_ready,
    live_dispatches,
    missing_report_parts,
    parse_request,
    prune_terminal,
    redact_report,
    report_parts,
    substitute_args,
    tool_result_contract,
    validate_ref_selector,
    validate_tool_args,
    within_window,
)
from fleet_perf_witness import main as witness_main  # noqa: E402

RUNNER_LOADER = importlib.machinery.SourceFileLoader(
    "fleet_perf_capture_runner", str(FLEET / "fleet-perf-capture")
)
RUNNER_SPEC = importlib.util.spec_from_loader(RUNNER_LOADER.name, RUNNER_LOADER)
RUNNER = importlib.util.module_from_spec(RUNNER_SPEC)
sys.modules[RUNNER_LOADER.name] = RUNNER
RUNNER_LOADER.exec_module(RUNNER)


def request_data(**updates):
    value = {
        "version": 1,
        "tool": "scripts/perf/repeat_profile.py",
        "checkouts": [
            {
                "name": "head",
                "commit": "a" * 40,
                "ref": "pr-head",
                "build": "release",
                "targets": ["IRShapeDebug"],
            }
        ],
        "args": ["--build-dir", "{head.build}", "--output-placeholder", "safe"],
        "timeout_seconds": 600,
    }
    value.update(updates)
    return value


MILLION_CHECKOUT = {
    "name": "release",
    "commit": "a" * 40,
    "ref": "pr-head",
    "build": "release",
    "targets": ["IRPerfGrid"],
}


def body(value=None):
    return "intro\n```fleet-perf-capture\n" + json.dumps(value or request_data()) + "\n```\n"


def dispatch_record(wrapper_pid):
    return {
        "role": "worker",
        "pane": "pool-3",
        "class": "opus",
        "dispatched_at": "2026-12-19T00:00:00Z",
        "dispatched_epoch": 1,
        "wrapper_pid": wrapper_pid,
        "claim_marker": 1,
    }


def fixed_datetime(instant):
    class FixedDatetime(datetime):
        @classmethod
        def now(cls, tz=None):
            return instant if tz is None else instant.astimezone(tz)

    return FixedDatetime


class RequestParserTests(unittest.TestCase):
    def test_well_formed_block(self):
        request = parse_request(body())
        self.assertEqual(request.checkouts[0].name, "head")
        self.assertEqual(len(request.request_hash), 64)

    def test_malformed_blocks(self):
        cases = [
            body() + body(),
            body(request_data(checkouts=[{"name": "head"}])),
            body({**request_data(), "surprise": True}),
            body(request_data(timeout_seconds="600")),
        ]
        for value in cases:
            with self.subTest(value=value[:40]), self.assertRaises(RequestError):
                parse_request(value)

    def test_untrusted_tool_and_shell_syntax_never_reach_tool(self):
        with self.assertRaises(RequestError):
            parse_request(body(request_data(tool="scripts/perf/ci_gate.py")))
        with self.assertRaises(RequestError):
            parse_request(body(request_data(args=["{head.build}; touch /tmp/pwned"])))
        with self.assertRaises(RequestError):
            parse_request(body(request_data(args=["../../private-input"])))

    def test_the_guard_flag_is_refused_in_every_form_a_parser_accepts(self):
        for argument in ("--quiet-guard", "--quiet-guard=1", "--quiet-g", "--q"):
            with self.subTest(argument=argument), \
                    self.assertRaisesRegex(RequestError, "never raises the quiet guard"):
                parse_request(body(request_data(args=[argument])))
        self.assertEqual(parse_request(body(request_data(args=["--", "--quick"]))).args,
                         ("--", "--quick"))

    def test_body_edit_requires_label_reapplication(self):
        common = dict(
            created_at="2026-12-19T01:00:00Z",
            labels=[LABEL],
        )
        with self.assertRaises(RequestError):
            authorize_revision(
                **common,
                last_edited_at="2026-12-19T03:00:00Z",
                label_applied_at="2026-12-19T02:00:00Z",
            )
        authorize_revision(
            **common,
            last_edited_at="2026-12-19T03:00:00Z",
            label_applied_at="2026-12-19T03:00:01Z",
        )

    def test_ref_selector_grammar_is_shared_with_the_runner(self):
        self.assertEqual(validate_ref_selector("pr", 7, "pr-head"), "refs/pull/7/head")
        self.assertEqual(validate_ref_selector("issue", 1, "master"), "refs/heads/master")
        resolve_pr_base = mock.Mock(return_value="base-9")
        self.assertEqual(
            validate_ref_selector(
                "issue", 1, "pr:9:head", resolve_pr_base=resolve_pr_base
            ),
            "refs/pull/9/head",
        )
        resolve_pr_base.assert_called_once_with(9)
        self.assertEqual(
            validate_ref_selector(
                "issue", 1, "pr:9:base", resolve_pr_base=lambda number: f"base-{number}"
            ),
            "refs/heads/base-9",
        )
        with self.assertRaisesRegex(RequestError, "not an open engine PR"):
            validate_ref_selector(
                "issue",
                1,
                "pr:9:head",
                resolve_pr_base=mock.Mock(
                    side_effect=RequestError("declared PR 9 is not an open engine PR")
                ),
            )
        with self.assertRaises(RequestError):
            validate_ref_selector("issue", 1, "refs/heads/private")

    def test_every_allowlisted_tool_uses_its_native_parser(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            cases = (
                (
                    "scripts/perf/stage_capture.py",
                    [
                        {
                            "name": "base",
                            "commit": "a" * 40,
                            "ref": "pr-base",
                            "build": "release",
                            "targets": ["IRPerfGrid"],
                        },
                        {
                            "name": "head",
                            "commit": "b" * 40,
                            "ref": "pr-head",
                            "build": "release",
                            "targets": ["IRPerfGrid"],
                        },
                    ],
                    [
                        "--base",
                        "{base.checkout}",
                        "--head",
                        "{head.checkout}",
                        "--config",
                        "table",
                        "--target",
                        "IRPerfGrid",
                    ],
                ),
                (
                    "scripts/perf/collider_controls.py",
                    [
                        {
                            "name": "head",
                            "commit": "a" * 40,
                            "ref": "pr-head",
                            "build": "release",
                            "targets": ["IRShapeDebug"],
                        }
                    ],
                    ["--build-dir", "{head.build}", "--repeats", "2"],
                ),
                (
                    "scripts/perf/million_controls.py",
                    [MILLION_CHECKOUT],
                    [
                        "--tree",
                        "{release.build}",
                        "--rounds",
                        "3",
                        "--frames",
                        "300",
                        "--timeout",
                        "120",
                    ],
                ),
                (
                    "scripts/perf/repeat_profile.py",
                    [
                        {
                            "name": "head",
                            "commit": "a" * 40,
                            "ref": "pr-head",
                            "build": "release",
                            "targets": ["IRShapeDebug"],
                        }
                    ],
                    [
                        "--build-dir",
                        "{head.build}",
                        "--target",
                        "IRShapeDebug",
                        "--",
                        "--auto-profile",
                        "10",
                        "--yaw",
                        "0",
                        "--zoom",
                        "4",
                        "--sdf-voxel-scene",
                        "off",
                        "--config-preset",
                        "configs/perf/sdf-off.lua",
                    ],
                ),
            )
            for tool, checkouts, args in cases:
                with self.subTest(tool=tool):
                    request = parse_request(
                        body(request_data(tool=tool, checkouts=checkouts, args=args))
                    )
                    roots = {
                        checkout.name: {
                            "checkout": root / "worktrees" / checkout.name,
                            "build": root / "builds" / checkout.name,
                        }
                        for checkout in request.checkouts
                    }
                    native = validate_tool_args(
                        request, ROOT, substitute_args(request, roots), root / "output"
                    )
                    self.assertTrue(native)

    def test_million_controls_refuses_an_undeclared_or_missing_tree_before_a_build(self):
        rounds = ["--rounds", "3"]
        cases = (
            (["--tree", "build-release", *rounds], "accepted an undeclared path argument", ""),
            (
                ["--tree", "{release.checkout}", *rounds],
                "does not accept checkout placeholders",
                "",
            ),
            (
                ["--tree", "{release.build}", "--rounds", "0"],
                "rejected its arguments",
                "must be positive",
            ),
            (rounds, "rejected its arguments", "required: --tree"),
        )
        candidate = RUNNER.Candidate(
            "pr", 1, body(), "2026-12-19T00:00:00Z", None,
            "2026-12-19T00:00:01Z", (LABEL,), "master"
        )
        for args, refusal, usage in cases:
            with self.subTest(args=args), tempfile.TemporaryDirectory() as temporary:
                root = Path(temporary)
                with mock.patch.object(RUNNER, "build_checkouts") as build, mock.patch.object(
                    RUNNER, "run_tool"
                ) as run, mock.patch("sys.stderr", io.StringIO()) as stderr:
                    with self.assertRaisesRegex(RequestError, refusal):
                        request = parse_request(body(request_data(
                            tool="scripts/perf/million_controls.py",
                            checkouts=[MILLION_CHECKOUT],
                            args=args,
                        )))
                        RUNNER.perform_attempt(
                            "jakildev/IrredenEngine", candidate, request, root,
                            root, 1, root / "active.json", root / "state.json"
                        )
                self.assertIn(usage, stderr.getvalue())
                build.assert_not_called()
                run.assert_not_called()

    def test_each_allowlisted_tool_loads_in_a_fresh_process(self):
        for tool in (
            "scripts/perf/stage_capture.py",
            "scripts/perf/collider_controls.py",
            "scripts/perf/million_controls.py",
            "scripts/perf/repeat_profile.py",
        ):
            with self.subTest(tool=tool):
                program = (
                    "import sys; from pathlib import Path; "
                    f"sys.path.insert(0, {str(FLEET)!r}); "
                    "from fleet_perf_capture import TOOL_REGISTRY, _load_tool; "
                    f"_load_tool(Path({str(ROOT)!r}), TOOL_REGISTRY[{tool!r}])"
                )
                subprocess.run(
                    [sys.executable, "-I", "-c", program],
                    check=True,
                    capture_output=True,
                    text=True,
                )


class ReachabilityTests(unittest.TestCase):
    def run_git(self, root, *args):
        return subprocess.run(
            ["git", "-C", str(root), *args], check=True, capture_output=True, text=True
        ).stdout.strip()

    def test_only_declared_ref_ancestors_are_accepted(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            bare = root / "origin.git"
            work = root / "work"
            subprocess.run(["git", "init", "--bare", str(bare)], check=True, capture_output=True)
            subprocess.run(["git", "init", str(work)], check=True, capture_output=True)
            self.run_git(work, "config", "user.email", "test@example.invalid")
            self.run_git(work, "config", "user.name", "Test")
            (work / "value").write_text("main\n")
            self.run_git(work, "add", "value")
            self.run_git(work, "commit", "-m", "main")
            main_commit = self.run_git(work, "rev-parse", "HEAD")
            self.run_git(work, "branch", "-M", "master")
            self.run_git(work, "remote", "add", "origin", str(bare))
            self.run_git(work, "push", "origin", "master")
            self.run_git(work, "checkout", "--orphan", "private")
            (work / "value").write_text("private\n")
            self.run_git(work, "add", "value")
            self.run_git(work, "commit", "-m", "private")
            private_commit = self.run_git(work, "rev-parse", "HEAD")
            checkout = parse_request(
                body(
                    request_data(
                        checkouts=[
                            {
                                "name": "main",
                                "commit": main_commit,
                                "ref": "master",
                                "build": "debug",
                                "targets": ["IRShapeDebug"],
                            }
                        ],
                        args=["--build-dir", "{main.build}"],
                    )
                )
            ).checkouts[0]
            fetch_reachable_commit(
                work, checkout, item_kind="issue", item_number=1, trusted_ref="refs/heads/master"
            )
            bad = type(checkout)(
                checkout.name, private_commit, checkout.ref, checkout.build, checkout.targets
            )
            with self.assertRaises(RequestError):
                fetch_reachable_commit(
                    work, bad, item_kind="issue", item_number=1, trusted_ref="refs/heads/master"
                )


class StateAndReportTests(unittest.TestCase):
    def setUp(self):
        RUNNER._busy_candidates = []
        RUNNER._busy_candidates_at = None

    def run_git(self, root, *args):
        return subprocess.run(
            ["git", "-C", str(root), *args], check=True, capture_output=True, text=True
        ).stdout.strip()

    def test_idle_window_and_native_acquisition_layers(self):
        now = datetime.fromisoformat("2026-12-19T01:00:00-08:00")
        self.assertTrue(within_window(now, "00:00-07:00", 600))
        self.assertFalse(within_window(now.replace(hour=6, minute=55), "00:00-07:00", 600))
        with self.assertRaises(RequestError):
            within_window(now, "00:99-07:00", 600)
        self.assertFalse(idle_ready(0, 14 * 60, 15 * 60))
        self.assertTrue(idle_ready(0, 15 * 60, 15 * 60))
        self.assertEqual(acquisition_layer("scripts/perf/stage_capture.py"), "tool")
        self.assertEqual(acquisition_layer("scripts/perf/collider_controls.py"), "fleet-run")
        self.assertEqual(acquisition_layer("scripts/perf/million_controls.py"), "fleet-run")
        self.assertEqual(acquisition_layer("scripts/perf/repeat_profile.py"), "fleet-run")

    def test_whole_window_uses_start_boundary_and_accepts_valid_edges(self):
        timezone = datetime.fromisoformat("2026-12-19T01:00:00-08:00").tzinfo
        now = datetime.fromisoformat("2026-12-19T02:00:00-08:00")
        before_start = datetime.fromisoformat("2026-12-19T00:59:00-08:00")
        after_start = datetime.fromisoformat("2026-12-19T01:01:00-08:00")
        self.assertEqual(capture_module.capture_window_minutes("01:00-01:30"), (60, 90))
        self.assertEqual(
            RUNNER.whole_windows_waited(before_start, now, "01:00-01:30"), 1
        )
        self.assertEqual(
            RUNNER.whole_windows_waited(after_start, now, "01:00-01:30"), 0
        )
        self.assertEqual(
            RUNNER.whole_windows_waited(
                datetime(2026, 12, 19, tzinfo=timezone),
                datetime.fromisoformat("2026-12-20T00:00:00-08:00"),
                "00:00-24:00",
            ),
            1,
        )

    def test_wait_reason_logs_on_change_and_hourly_and_clears_empty_status(self):
        with tempfile.TemporaryDirectory() as temporary:
            state = Path(temporary)
            candidate = RUNNER.Candidate(
                "pr", 1, body(), "2026-12-18T00:00:00Z", None,
                "2026-12-18T00:00:01Z", (LABEL,), "master"
            )
            request = RUNNER.read_request(candidate)
            now = datetime.fromisoformat("2026-12-19T01:00:00-08:00")
            output = io.StringIO()
            with mock.patch.object(RUNNER, "utc_now", return_value="2026-12-19T09:00:00Z"), \
                    mock.patch.object(RUNNER.sys, "stderr", output):
                RUNNER.report_waiting_reason(
                    state, [(candidate, request)], now, 100, "00:00-07:00", 900,
                    None, ["dispatch"]
                )
                RUNNER.report_waiting_reason(
                    state, [(candidate, request)], now, 160, "00:00-07:00", 900,
                    None, ["dispatch", "other"]
                )
                RUNNER.report_waiting_reason(
                    state, [(candidate, request)], now, 3700, "00:00-07:00", 900,
                    None, ["dispatch"]
                )
                RUNNER.report_waiting_reason(
                    state, [], now, 3800, "00:00-07:00", 900, None, []
                )
            lines = output.getvalue().splitlines()
            self.assertEqual(len(lines), 2)
            self.assertTrue(all(line.startswith("2026-12-19T09:00:00Z ") for line in lines))
            status = json.loads((state / "perf-capture-status.json").read_text())
            self.assertEqual(status["waiting_count"], 0)
            self.assertEqual(status["whole_window_count"], 0)
            self.assertIsNone(status["reason"])

    def test_busy_ticks_bound_candidate_reads_and_log_the_reason_value(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            state = root / "state"
            dispatch = state / "dispatch"
            dispatch.mkdir(parents=True)
            (dispatch / "pending.json").write_text(json.dumps(dispatch_record(0)))
            candidate = RUNNER.Candidate(
                "pr", 1, body(), "2026-12-19T00:00:00Z", None,
                "2026-12-19T00:00:01Z", (LABEL,), "master"
            )
            environment = {
                "FLEET_CAPTURE_ROOT": str(root / "captures"),
                "FLEET_STATE_DIR": str(state),
                "FLEET_CAPTURE_TEST_PLATFORM": "1",
            }
            output = io.StringIO()
            pinned = datetime.fromisoformat("2026-12-19T01:00:00")
            with mock.patch.dict(os.environ, environment, clear=False), \
                    mock.patch.object(RUNNER, "AdmissionLock") as lock_type, \
                    mock.patch.object(RUNNER, "clear_stale_active", return_value=True), \
                    mock.patch.object(
                        RUNNER, "fetch_candidates", return_value=[candidate]
                    ) as fetch, \
                    mock.patch.object(
                        RUNNER.time, "time", side_effect=[100, 100, 500, 500]
                    ), \
                    mock.patch.object(RUNNER, "datetime", fixed_datetime(pinned)), \
                    mock.patch.object(
                        RUNNER, "utc_now", return_value="2026-12-19T09:00:00Z"
                    ), \
                    mock.patch.object(RUNNER.sys, "stderr", output):
                lock_type.return_value.acquire.return_value = True
                self.assertFalse(RUNNER.tick(Namespace(repo="jakildev/IrredenEngine")))
                self.assertFalse(RUNNER.tick(Namespace(repo="jakildev/IrredenEngine")))
            fetch.assert_called_once_with("jakildev/IrredenEngine")
            self.assertEqual(
                output.getvalue().splitlines(),
                [
                    "2026-12-19T09:00:00Z fleet-perf-capture: waiting requests=1 "
                    "reason=live-dispatches value=1"
                ],
            )

    def test_terminal_request_for_current_label_writes_no_wait_line(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            state = root / "state"
            dispatch = state / "dispatch"
            dispatch.mkdir(parents=True)
            (dispatch / "pending.json").write_text(json.dumps(dispatch_record(0)))
            candidate = RUNNER.Candidate(
                "pr", 1, body(), "2026-12-19T00:00:00Z", None,
                "2026-12-19T00:00:01Z", (LABEL,), "master"
            )
            request = RUNNER.read_request(candidate)
            request_state = (
                root / "captures" / "owed" / "pr-1" / request.request_hash / "state.json"
            )
            request_state.parent.mkdir(parents=True)
            request_state.write_text(json.dumps({
                "attempt": 1,
                "terminal": True,
                "label_applied_at": candidate.label_applied_at,
            }))
            environment = {
                "FLEET_CAPTURE_ROOT": str(root / "captures"),
                "FLEET_STATE_DIR": str(state),
                "FLEET_CAPTURE_TEST_PLATFORM": "1",
            }
            output = io.StringIO()
            with mock.patch.dict(os.environ, environment, clear=False), \
                    mock.patch.object(RUNNER, "AdmissionLock") as lock_type, \
                    mock.patch.object(RUNNER, "clear_stale_active", return_value=True), \
                    mock.patch.object(RUNNER, "fetch_candidates", return_value=[candidate]), \
                    mock.patch.object(RUNNER.time, "time", return_value=100), \
                    mock.patch.object(RUNNER.sys, "stderr", output):
                lock_type.return_value.acquire.return_value = True
                self.assertFalse(RUNNER.tick(Namespace(repo="jakildev/IrredenEngine")))
            self.assertEqual(output.getvalue(), "")
            status = json.loads((state / "perf-capture-status.json").read_text())
            self.assertEqual(status["waiting_count"], 0)

    def test_tick_logs_window_and_idle_reasons(self):
        cases = (
            (
                "outside window",
                datetime.fromisoformat("2026-12-19T12:00:00"),
                None,
                100,
                "reason=outside-window value=00:00-07:00",
            ),
            (
                "idle interval",
                datetime.fromisoformat("2026-12-19T01:00:00"),
                0,
                300,
                "reason=idle-seconds value=300 of 900",
            ),
        )
        for name, pinned, idle_since, now_seconds, expected in cases:
            with self.subTest(name=name), tempfile.TemporaryDirectory() as temporary:
                root = Path(temporary)
                state = root / "state"
                state.mkdir()
                if idle_since is not None:
                    (state / "perf-capture-idle-since").write_text(str(idle_since))
                candidate = RUNNER.Candidate(
                    "pr", 1, body(), "2026-12-19T00:00:00Z", None,
                    "2026-12-19T00:00:01Z", (LABEL,), "master"
                )
                environment = {
                    "FLEET_CAPTURE_ROOT": str(root / "captures"),
                    "FLEET_STATE_DIR": str(state),
                    "FLEET_CAPTURE_IDLE_SECONDS": "900",
                    "FLEET_CAPTURE_TEST_PLATFORM": "1",
                }
                output = io.StringIO()
                with mock.patch.dict(os.environ, environment, clear=False), \
                        mock.patch.object(RUNNER, "AdmissionLock") as lock_type, \
                        mock.patch.object(RUNNER, "clear_stale_active", return_value=True), \
                        mock.patch.object(
                            RUNNER, "fetch_candidates", return_value=[candidate]
                        ), \
                        mock.patch.object(RUNNER.time, "time", return_value=now_seconds), \
                        mock.patch.object(RUNNER, "datetime", fixed_datetime(pinned)), \
                        mock.patch.object(
                            RUNNER, "utc_now", return_value="2026-12-19T09:00:00Z"
                        ), \
                        mock.patch.object(RUNNER.sys, "stderr", output):
                    lock_type.return_value.acquire.return_value = True
                    self.assertFalse(RUNNER.tick(Namespace(repo="jakildev/IrredenEngine")))
                self.assertIn(expected, output.getvalue())

    def test_attempt_tick_has_no_wait_reason_and_records_last_idle_time(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            state = root / "state"
            state.mkdir()
            (state / "perf-capture-idle-since").write_text("0")
            candidate = RUNNER.Candidate(
                "pr", 1, body(), "2026-12-19T00:00:00Z", None,
                "2026-12-19T00:00:01Z", (LABEL,), "master"
            )
            environment = {
                "FLEET_CAPTURE_ROOT": str(root / "captures"),
                "FLEET_STATE_DIR": str(state),
                "FLEET_CAPTURE_IDLE_SECONDS": "900",
                "FLEET_CAPTURE_TEST_PLATFORM": "1",
            }
            output = io.StringIO()
            pinned = datetime.fromisoformat("2026-12-19T01:00:00")
            with mock.patch.dict(os.environ, environment, clear=False), \
                    mock.patch.object(RUNNER, "AdmissionLock") as lock_type, \
                    mock.patch.object(RUNNER, "clear_stale_active", return_value=True), \
                    mock.patch.object(RUNNER, "fetch_candidates", return_value=[candidate]), \
                    mock.patch.object(RUNNER, "process_candidate", return_value=False), \
                    mock.patch.object(RUNNER.time, "time", return_value=900), \
                    mock.patch.object(RUNNER, "datetime", fixed_datetime(pinned)), \
                    mock.patch.object(
                        RUNNER, "utc_now", return_value="2026-12-19T09:00:00Z"
                    ), \
                    mock.patch.object(RUNNER.sys, "stderr", output):
                lock_type.return_value.acquire.return_value = True
                self.assertFalse(RUNNER.tick(Namespace(repo="jakildev/IrredenEngine")))
            self.assertEqual(output.getvalue(), "")
            status = json.loads((state / "perf-capture-status.json").read_text())
            self.assertIsNone(status["reason"])
            self.assertEqual(status["last_idle_at"], "2026-12-19T09:00:00Z")

    def test_tick_preserves_capture_path_for_report_filtered_candidates(self):
        request = parse_request(body())
        cases = (
            ("resume attempt two", body(), {
                "resume_attempt": 2, "terminal": False,
                "label_applied_at": "2026-12-19T00:00:01Z",
            }, request.request_hash),
            ("reapplied terminal", body(), {
                "attempt": 2, "terminal": True,
                "label_applied_at": "2026-12-18T00:00:01Z",
            }, request.request_hash),
            ("invalid request", "not a capture request", None, "invalid"),
        )
        for name, request_body, state_value, request_hash in cases:
            with self.subTest(name=name), tempfile.TemporaryDirectory() as temporary:
                root = Path(temporary)
                state_dir = root / "state"
                state_dir.mkdir()
                (state_dir / "perf-capture-idle-since").write_text("0")
                candidate = RUNNER.Candidate(
                    "pr", 1, request_body, "2026-12-19T00:00:00Z", None,
                    "2026-12-19T00:00:01Z", (LABEL,), "master"
                )
                if state_value is not None:
                    request_state = (
                        root / "captures" / "owed" / "pr-1" / request_hash / "state.json"
                    )
                    request_state.parent.mkdir(parents=True)
                    request_state.write_text(json.dumps(state_value))
                environment = {
                    "FLEET_CAPTURE_ROOT": str(root / "captures"),
                    "FLEET_STATE_DIR": str(state_dir),
                    "FLEET_CAPTURE_IDLE_SECONDS": "0",
                    "FLEET_CAPTURE_TEST_PLATFORM": "1",
                }
                with mock.patch.dict(os.environ, environment, clear=False), \
                        mock.patch.object(RUNNER, "AdmissionLock") as lock_type, \
                        mock.patch.object(RUNNER, "clear_stale_active", return_value=True), \
                        mock.patch.object(RUNNER, "fetch_candidates", return_value=[candidate]), \
                        mock.patch.object(RUNNER, "within_window", return_value=True), \
                        mock.patch.object(RUNNER.time, "time", return_value=1000), \
                        mock.patch.object(
                            RUNNER, "process_candidate", return_value=False
                        ) as process:
                    lock_type.return_value.acquire.return_value = True
                    self.assertFalse(RUNNER.tick(Namespace(repo="jakildev/IrredenEngine")))
                process.assert_called_once_with(
                    "jakildev/IrredenEngine", candidate, root / "captures", state_dir
                )

    def test_tick_writes_zero_status_after_owed_set_empties(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            state_dir = root / "state"
            state_dir.mkdir()
            (state_dir / "perf-capture-status.json").write_text(json.dumps({
                "written_at": "2026-12-19T00:00:00Z",
                "waiting_count": 1,
                "whole_window_count": 1,
                "reason": "live-dispatches",
            }))
            environment = {
                "FLEET_CAPTURE_ROOT": str(root / "captures"),
                "FLEET_STATE_DIR": str(state_dir),
                "FLEET_CAPTURE_TEST_PLATFORM": "1",
            }
            with mock.patch.dict(os.environ, environment, clear=False), \
                    mock.patch.object(RUNNER, "AdmissionLock") as lock_type, \
                    mock.patch.object(RUNNER, "clear_stale_active", return_value=True), \
                    mock.patch.object(RUNNER, "fetch_candidates", return_value=[]):
                lock_type.return_value.acquire.return_value = True
                self.assertFalse(RUNNER.tick(Namespace(repo="jakildev/IrredenEngine")))
            status = json.loads((state_dir / "perf-capture-status.json").read_text())
            self.assertEqual(status["waiting_count"], 0)
            self.assertEqual(status["whole_window_count"], 0)

    def test_real_dispatch_records_and_witness_report_live_overlap(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            dispatch = root / "dispatch"
            dispatch.mkdir()
            (dispatch / "unstamped.json").write_text(json.dumps(dispatch_record(0)))
            (dispatch / "running.json").write_text(json.dumps(dispatch_record(os.getpid())))
            (dispatch / "stale.json").write_text(json.dumps(dispatch_record(99999999)))
            (dispatch / "legacy.json").write_text(json.dumps({"pid": os.getpid()}))
            self.assertEqual(live_dispatches(dispatch), ["running", "unstamped"])

            output = root / "witness.jsonl"
            environment = {
                "FLEET_PERF_WITNESS_FILE": str(output),
                "FLEET_PERF_RUN_ID": "test-run",
                "FLEET_DISPATCH_DIR": str(dispatch),
            }
            with mock.patch.dict(os.environ, environment, clear=False), mock.patch(
                "fleet_perf_witness.cpu_sample",
                return_value={"source": "test", "busy_percent": 0.0, "idle_percent": 100.0},
            ):
                self.assertEqual(witness_main(["--", sys.executable, "-c", "pass"]), 0)
            witness = json.loads(output.read_text())
            self.assertEqual(witness["overlap"], ["running", "unstamped"])

    def test_tick_requires_fresh_idle_interval_after_dispatch_and_capture(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            state = root / "state"
            dispatch = state / "dispatch"
            dispatch.mkdir(parents=True)
            idle_stamp = state / "perf-capture-idle-since"
            idle_stamp.write_text("1")
            record = dispatch / "pending.json"
            record.write_text(json.dumps(dispatch_record(0)))
            candidate = RUNNER.Candidate(
                "pr",
                1,
                body(),
                "2026-12-19T00:00:00Z",
                None,
                "2026-12-19T00:00:01Z",
                (LABEL,),
                "master",
            )
            environment = {
                "FLEET_CAPTURE_ROOT": str(root / "captures"),
                "FLEET_STATE_DIR": str(state),
                "FLEET_CAPTURE_IDLE_SECONDS": "900",
                "FLEET_CAPTURE_TEST_PLATFORM": "1",
            }
            with mock.patch.dict(os.environ, environment, clear=False), mock.patch.object(
                RUNNER, "AdmissionLock"
            ) as lock_type, mock.patch.object(
                RUNNER, "clear_stale_active", return_value=True
            ), mock.patch.object(
                RUNNER, "fetch_candidates", return_value=[candidate]
            ) as fetch, mock.patch.object(
                RUNNER, "within_window", return_value=True
            ), mock.patch.object(
                RUNNER, "process_candidate", return_value=True
            ) as process:
                lock_type.return_value.acquire.return_value = True
                self.assertFalse(RUNNER.tick(Namespace(repo="jakildev/IrredenEngine")))
                self.assertFalse(idle_stamp.exists())
                fetch.assert_called_once_with("jakildev/IrredenEngine")
                status = json.loads((state / "perf-capture-status.json").read_text())
                self.assertEqual(status["reason"], "live-dispatches")
                self.assertEqual(status["reason_value"], "1")

                record.unlink()
                with mock.patch.object(RUNNER.time, "time", return_value=1000):
                    self.assertFalse(RUNNER.tick(Namespace(repo="jakildev/IrredenEngine")))
                self.assertEqual(idle_stamp.read_text(), "1000")
                with mock.patch.object(RUNNER.time, "time", return_value=1839):
                    self.assertFalse(RUNNER.tick(Namespace(repo="jakildev/IrredenEngine")))
                process.assert_not_called()
                with mock.patch.object(RUNNER.time, "time", return_value=1900):
                    self.assertTrue(RUNNER.tick(Namespace(repo="jakildev/IrredenEngine")))
                process.assert_called_once()
                self.assertFalse(idle_stamp.exists())

    def test_redaction_parts_and_terminal_pruning(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            local = root / "checkout"
            report = redact_report(f"report from {local}\n", {local: "{head.checkout}"})
            self.assertNotIn(str(root), report)
            parts = report_parts(
                report * 20,
                request_hash="f" * 64,
                label_event="e" * 16,
                attempt=1,
                host_lines=["- CPU busy 10%"],
                limit=300,
            )
            self.assertGreater(len(parts), 1)
            self.assertTrue(all("fleet-perf-capture:" in part for part in parts))
            self.assertEqual(missing_report_parts(parts, [parts[0]]), parts[1:])
            comment = root / "comment.md"
            comment.write_text(parts[0])
            subprocess.run(
                [
                    sys.executable,
                    str(FLEET / "fleet_public_text.py"),
                    "--target-repo",
                    "jakildev/IrredenEngine",
                    "--text-file",
                    str(comment),
                    "--git-root",
                    str(ROOT),
                ],
                check=True,
                capture_output=True,
                text=True,
            )
            terminal = root / "owed" / "pr-1" / ("f" * 64)
            terminal.mkdir(parents=True)
            (terminal / "state.json").write_text(
                json.dumps(
                    {
                        "terminal": True,
                        "terminal_at": 1,
                    }
                )
            )
            interrupted = root / "owed" / "pr-2" / ("e" * 64)
            interrupted.mkdir(parents=True)
            (interrupted / "state.json").write_text(json.dumps({"terminal": False}))
            prune_terminal(root, now=604802)
            self.assertFalse(terminal.exists())
            self.assertTrue(interrupted.exists())

    def test_rule4_contract_accepts_measured_fail_and_requires_witnesses(self):
        request = parse_request(
            body(
                request_data(
                    tool="scripts/perf/collider_controls.py",
                    args=[
                        "--build-dir",
                        "{head.build}",
                        "--rule4-master-build-dir",
                        "{head.build}",
                    ],
                )
            )
        )
        report_name, statuses = tool_result_contract(request, request.args)
        self.assertEqual(report_name, "rule4.md")
        self.assertEqual(statuses, {0, 2})

        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            state_path = root / "state.json"
            active = root / "active.json"
            active.write_text(
                json.dumps({"pid": os.getpid(), "request_hash": request.request_hash})
            )
            candidate = RUNNER.Candidate(
                "pr", 1, body(), "2026-12-19T00:00:00Z", None,
                "2026-12-19T00:00:01Z", (LABEL,), "master"
            )

            def complete_without_witnesses(*_args, **_kwargs):
                event = RUNNER.label_event_id(candidate.label_applied_at)
                output = root / f"event-{event}" / "attempt-1" / "output"
                output.mkdir(parents=True, exist_ok=True)
                (output / "rule4.md").write_text("measured fail\n")
                return 2

            with mock.patch.object(RUNNER, "build_checkouts"), mock.patch.object(
                RUNNER, "run_tool", side_effect=complete_without_witnesses
            ), self.assertRaisesRegex(RequestError, "no host witness rows"):
                RUNNER.perform_attempt(
                    "jakildev/IrredenEngine", candidate, request, root,
                    root, 1, active, state_path
                )

    def test_report_publication_resumes_parts(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            candidate = RUNNER.Candidate(
                "pr", 1, body(), "2026-12-19T00:00:00Z", None,
                "2026-12-19T00:00:01Z", (LABEL,), "master"
            )
            visible = []
            parts = report_parts(
                "report\n", request_hash="f" * 64, label_event="e" * 16, attempt=1,
                host_lines=["- runs: 1"], limit=200
            )

            def publish(_repo, _candidate, part, _state_dir):
                visible.append(part)

            with mock.patch.object(
                RUNNER, "existing_comments", side_effect=lambda *_args: list(visible)
            ), mock.patch.object(RUNNER, "write_comment", side_effect=publish):
                outcome = RUNNER.publish_report(
                    "jakildev/IrredenEngine", candidate, root, root / "bundle.json",
                    parts=parts, outcome="clean"
                )
            self.assertEqual(outcome, "clean")
            self.assertEqual(visible, parts)

    def test_only_the_fleets_own_comments_are_posted_parts(self):
        def row(text, login, kind="User", app_owner=None):
            app = {"owner": {"login": app_owner}} if app_owner else None
            return {"body": text, "user": {"login": login, "type": kind},
                    "performed_via_github_app": app}

        candidate = RUNNER.Candidate(
            "pr", 1, body(), "2026-12-19T00:00:00Z", None,
            "2026-12-19T00:00:01Z", (LABEL,), "master"
        )
        pages = [[row("ours", "jakildev"), row("copied", "someone-else")],
                 [row("our app's", "fleet[bot]", "Bot", "jakildev"),
                  row("a workflow's", "github-actions[bot]", "Bot", "github")]]
        reply = subprocess.CompletedProcess(["gh"], 0, json.dumps(pages), "")
        with mock.patch.object(RUNNER, "gh", return_value=reply):
            self.assertEqual(RUNNER.existing_comments("jakildev/IrredenEngine", candidate),
                             ["ours", "our app's"])

    def test_reapplied_label_rearms_terminal_state_and_cleanup_retries(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            captures = root / "captures"
            state_dir = root / "state"
            state_dir.mkdir()
            candidate = RUNNER.Candidate(
                "pr", 1, body(), "2026-12-19T00:00:00Z", None,
                "2026-12-19T03:00:01Z", (LABEL,), "master"
            )
            request = parse_request(candidate.body)
            request_state = (
                captures / "owed" / "pr-1" / request.request_hash / "state.json"
            )
            request_state.parent.mkdir(parents=True)
            request_state.write_text(json.dumps({
                "attempt": 1,
                "status": "failed",
                "terminal": True,
                "label_applied_at": "2026-12-19T02:00:01Z",
            }))
            lock = mock.Mock()
            lock.acquire.return_value = True
            delete_error = subprocess.CalledProcessError(1, ["gh"])
            success = subprocess.CompletedProcess(["gh"], 0, "", "")
            with mock.patch.object(RUNNER, "AdmissionLock", return_value=lock), mock.patch.object(
                RUNNER, "fetch_candidates", return_value=[candidate]
            ), mock.patch.object(
                RUNNER, "perform_attempt", return_value="clean"
            ), mock.patch.object(
                RUNNER, "gh", side_effect=[delete_error, success]
            ):
                self.assertTrue(RUNNER.process_candidate(
                    "jakildev/IrredenEngine", candidate, captures, state_dir
                ))
                pending = json.loads(request_state.read_text())
                self.assertEqual(pending["status"], "post-pending")
                self.assertEqual(pending["attempt"], 1)
                self.assertTrue(RUNNER.process_candidate(
                    "jakildev/IrredenEngine", candidate, captures, state_dir
                ))
            finished = json.loads(request_state.read_text())
            self.assertEqual(finished["status"], "clean")
            self.assertTrue(finished["terminal"])

    def test_real_attempt_reruns_for_each_label_event(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            captures = root / "captures"
            state_dir = root / "state"
            state_dir.mkdir()
            first = RUNNER.Candidate(
                "pr", 1, body(), "2026-12-19T00:00:00Z", None,
                "2026-12-19T03:00:01Z", (LABEL,), "master"
            )
            second = RUNNER.Candidate(
                "pr", 1, body(), "2026-12-19T00:00:00Z", None,
                "2026-12-19T04:00:01Z", (LABEL,), "master"
            )
            tool_runs = []
            visible = []
            lock = mock.Mock()
            lock.acquire.return_value = True

            def run_tool(request, _argv, output, witness, *_args):
                output.mkdir(parents=True, exist_ok=False)
                (output / "summary.md").write_text(f"run {len(tool_runs) + 1}\n")
                witness.write_text(json.dumps({
                    "run_id": f"run-{len(tool_runs) + 1}",
                    "cpu": {"busy_percent": 0},
                    "dispatch_before": [],
                    "dispatch_after": [],
                    "overlap": [],
                }) + "\n")
                tool_runs.append(output)
                return 0

            def publish(_repo, _candidate, part, _state_dir):
                visible.append(part)

            with mock.patch.object(RUNNER, "AdmissionLock", return_value=lock), mock.patch.object(
                RUNNER, "reread_candidate", side_effect=lambda _r, candidate, _q: candidate
            ), mock.patch.object(RUNNER, "build_checkouts"), mock.patch.object(
                RUNNER, "validate_tool_args", return_value=[]
            ), mock.patch.object(RUNNER, "run_tool", side_effect=run_tool), mock.patch.object(
                RUNNER, "existing_comments", side_effect=lambda *_args: list(visible)
            ), mock.patch.object(RUNNER, "write_comment", side_effect=publish), mock.patch.object(
                RUNNER, "remove_label"
            ):
                self.assertTrue(RUNNER.process_candidate(
                    "jakildev/IrredenEngine", first, captures, state_dir
                ))
                self.assertTrue(RUNNER.process_candidate(
                    "jakildev/IrredenEngine", second, captures, state_dir
                ))

            self.assertEqual(len(tool_runs), 2)
            self.assertNotEqual(tool_runs[0].parents[1], tool_runs[1].parents[1])
            markers = [part.splitlines()[0] for part in visible]
            self.assertEqual(len(markers), 2)
            self.assertNotEqual(markers[0], markers[1])

    def test_interrupted_attempt_clears_partial_artifacts_before_resume(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            captures = root / "captures"
            state_dir = root / "state"
            state_dir.mkdir()
            candidate = RUNNER.Candidate(
                "pr", 1, body(), "2026-12-19T00:00:00Z", None,
                "2026-12-19T03:00:01Z", (LABEL,), "master"
            )
            request = parse_request(candidate.body)
            request_root = captures / "owed" / "pr-1" / request.request_hash
            state_path = request_root / "state.json"
            state_path.parent.mkdir(parents=True)
            state_path.write_text(json.dumps({
                "attempt": 1,
                "resume_attempt": 1,
                "status": "interrupted",
                "terminal": False,
                "label_applied_at": candidate.label_applied_at,
            }))
            event = RUNNER.label_event_id(candidate.label_applied_at)
            output = request_root / f"event-{event}" / "attempt-1" / "output"
            output.mkdir(parents=True)
            (output / "partial").write_text("stale")
            lock = mock.Mock()
            lock.acquire.return_value = True
            visible = []

            def run_tool(_request, _argv, output_dir, witness, *_args):
                output_dir.mkdir(parents=True, exist_ok=False)
                (output_dir / "summary.md").write_text("resumed\n")
                witness.write_text(json.dumps({
                    "run_id": "resumed", "cpu": {"busy_percent": 0},
                    "dispatch_before": [], "dispatch_after": [], "overlap": [],
                }) + "\n")
                return 0

            with mock.patch.object(RUNNER, "AdmissionLock", return_value=lock), mock.patch.object(
                RUNNER, "reread_candidate", side_effect=lambda _r, item, _q: item
            ), mock.patch.object(RUNNER, "build_checkouts"), mock.patch.object(
                RUNNER, "validate_tool_args", return_value=[]
            ), mock.patch.object(RUNNER, "run_tool", side_effect=run_tool), mock.patch.object(
                RUNNER, "existing_comments", side_effect=lambda *_args: list(visible)
            ), mock.patch.object(
                RUNNER, "write_comment", side_effect=lambda _r, _c, part, _s: visible.append(part)
            ), mock.patch.object(RUNNER, "remove_label"):
                self.assertTrue(RUNNER.process_candidate(
                    "jakildev/IrredenEngine", candidate, captures, state_dir
                ))
            finished = json.loads(state_path.read_text())
            self.assertEqual(finished["status"], "clean")
            self.assertEqual(finished["attempt"], 1)

    def test_unexpected_pipeline_error_posts_diagnostic_and_terminates(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            captures = root / "captures"
            state_dir = root / "state"
            state_dir.mkdir()
            candidate = RUNNER.Candidate(
                "pr", 1, body(), "2026-12-19T00:00:00Z", None,
                "2026-12-19T03:00:01Z", (LABEL,), "master"
            )
            request = parse_request(candidate.body)
            state_path = captures / "owed" / "pr-1" / request.request_hash / "state.json"
            lock = mock.Mock()
            lock.acquire.return_value = True
            diagnostic = mock.Mock()
            with mock.patch.object(RUNNER, "AdmissionLock", return_value=lock), mock.patch.object(
                RUNNER, "reread_candidate", side_effect=lambda _r, item, _q: item
            ), mock.patch.object(
                RUNNER, "perform_attempt", side_effect=RuntimeError("unexpected tool import")
            ), mock.patch.object(RUNNER, "diagnostic_once", diagnostic):
                self.assertTrue(RUNNER.process_candidate(
                    "jakildev/IrredenEngine", candidate, captures, state_dir
                ))
            failed = json.loads(state_path.read_text())
            self.assertEqual(failed["status"], "failed")
            self.assertTrue(failed["terminal"])
            diagnostic.assert_called_once()

    def test_disturbance_retries_once_then_stops(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            captures = root / "captures"
            state_dir = root / "state"
            state_dir.mkdir()
            candidate = RUNNER.Candidate(
                "pr", 1, body(), "2026-12-19T00:00:00Z", None,
                "2026-12-19T03:00:01Z", (LABEL,), "master"
            )
            request = parse_request(candidate.body)
            state_path = captures / "owed" / "pr-1" / request.request_hash / "state.json"
            lock = mock.Mock()
            lock.acquire.return_value = True
            success = subprocess.CompletedProcess(["gh"], 0, "", "")
            with mock.patch.object(RUNNER, "AdmissionLock", return_value=lock), mock.patch.object(
                RUNNER, "fetch_candidates", return_value=[candidate]
            ), mock.patch.object(
                RUNNER, "perform_attempt", side_effect=["disturbed", "clean"]
            ), mock.patch.object(RUNNER, "gh", return_value=success):
                self.assertTrue(RUNNER.process_candidate(
                    "jakildev/IrredenEngine", candidate, captures, state_dir
                ))
                retry = json.loads(state_path.read_text())
                self.assertEqual(retry["status"], "retry")
                self.assertFalse(retry["terminal"])
                self.assertTrue(RUNNER.process_candidate(
                    "jakildev/IrredenEngine", candidate, captures, state_dir
                ))
            clean = json.loads(state_path.read_text())
            self.assertEqual(clean["attempt"], 2)
            self.assertEqual(clean["status"], "clean")

            second = RUNNER.Candidate(
                "pr", 2, body(), "2026-12-19T00:00:00Z", None,
                "2026-12-19T03:00:01Z", (LABEL,), "master"
            )
            second_request = parse_request(second.body)
            second_state = (
                captures / "owed" / "pr-2" / second_request.request_hash / "state.json"
            )
            with mock.patch.object(RUNNER, "AdmissionLock", return_value=lock), mock.patch.object(
                RUNNER, "fetch_candidates", return_value=[second]
            ), mock.patch.object(
                RUNNER, "perform_attempt", side_effect=["disturbed", "disturbed"]
            ):
                self.assertTrue(RUNNER.process_candidate(
                    "jakildev/IrredenEngine", second, captures, state_dir
                ))
                self.assertTrue(RUNNER.process_candidate(
                    "jakildev/IrredenEngine", second, captures, state_dir
                ))
                self.assertFalse(RUNNER.process_candidate(
                    "jakildev/IrredenEngine", second, captures, state_dir
                ))
            stopped = json.loads(second_state.read_text())
            self.assertEqual(stopped["status"], "disturbed")
            self.assertTrue(stopped["terminal"])

    def test_build_checkouts_creates_detached_tree_before_build(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            bare = root / "origin.git"
            repository = root / "repository"
            subprocess.run(["git", "init", "--bare", str(bare)], check=True, capture_output=True)
            subprocess.run(["git", "init", str(repository)], check=True, capture_output=True)
            self.run_git(repository, "config", "user.email", "test@example.invalid")
            self.run_git(repository, "config", "user.name", "Test")
            (repository / "value").write_text("main\n")
            self.run_git(repository, "add", "value")
            self.run_git(repository, "commit", "-m", "main")
            commit = self.run_git(repository, "rev-parse", "HEAD")
            self.run_git(repository, "branch", "-M", "master")
            self.run_git(repository, "remote", "add", "origin", str(bare))
            self.run_git(repository, "push", "origin", "master")
            request = parse_request(body(request_data(checkouts=[{
                "name": "head", "commit": commit, "ref": "master",
                "build": "release", "targets": ["IRShapeDebug"],
            }])))
            candidate = RUNNER.Candidate(
                "issue", 1, body(), "2026-12-19T00:00:00Z", None,
                "2026-12-19T03:00:01Z", (LABEL,), None
            )
            roots = {"head": {
                "checkout": root / "worktrees" / "head",
                "build": root / "builds" / "head",
            }}
            active = root / "active.json"
            state_path = root / "state.json"
            active.write_text(
                json.dumps({"pid": os.getpid(), "request_hash": request.request_hash})
            )
            commands = []

            def record_build(command, **_kwargs):
                commands.append(command)
                return 0

            with mock.patch.object(RUNNER, "ENGINE_ROOT", repository), mock.patch.object(
                RUNNER, "run_attempt_process", side_effect=record_build
            ):
                RUNNER.build_checkouts(
                    request, candidate, "jakildev/IrredenEngine", roots, active, state_path
                )
                self.assertEqual(
                    self.run_git(roots["head"]["checkout"], "rev-parse", "HEAD"), commit
                )
                self.assertEqual(
                    self.run_git(roots["head"]["checkout"], "rev-parse", "--abbrev-ref", "HEAD"),
                    "HEAD",
                )
                self.assertIn("--release", commands[0])
                RUNNER.cleanup_worktrees(roots)

    def test_sigterm_stops_attempt_group_and_marks_resume(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            state_dir = root / "state"
            state_dir.mkdir()
            active = state_dir / "perf-capture-active.json"
            state_path = root / "request-state.json"
            build = root / "build"
            build.mkdir()
            engine_pid = root / "engine.pid"
            executable = build / "IRNested"
            executable.write_text(
                "#!/usr/bin/env bash\n"
                f"echo $$ > {str(engine_pid)!r}\n"
                "trap 'exit 0' TERM INT\n"
                "while :; do sleep 1; done\n"
            )
            executable.chmod(0o755)
            code = f"""
import importlib.machinery, importlib.util, json, os, signal, sys
from pathlib import Path
loader = importlib.machinery.SourceFileLoader('runner_child', {str(FLEET / 'fleet-perf-capture')!r})
spec = importlib.util.spec_from_loader(loader.name, loader)
module = importlib.util.module_from_spec(spec)
sys.modules[loader.name] = module
loader.exec_module(module)
signal.signal(signal.SIGTERM, module.handle_termination)
active = Path({str(active)!r})
state_path = Path({str(state_path)!r})
request_hash = 'f' * 64
module.atomic_json(state_path, {{
    'attempt': 1, 'status': 'running', 'terminal': False,
    'label_applied_at': 'event',
}})
module.atomic_json(active, {{
    'pid': os.getpid(), 'request_hash': request_hash, 'attempt': 1,
    'state_path': str(state_path), 'label_applied_at': 'event',
}})
module.run_attempt_process(
    [{str(ROOT / 'engine/tools/bin/ir-run')!r}, '--build-dir', {str(build)!r},
     '--timeout', '60', 'IRNested'],
    active=active, state_path=state_path, request_hash=request_hash,
    cwd=Path.cwd(), env=os.environ.copy(), timeout=60, check=False,
)
"""
            environment = {**os.environ, "FLEET_STATE_DIR": str(state_dir)}
            runner = subprocess.Popen([sys.executable, "-c", code], env=environment)
            try:
                deadline = time.monotonic() + 10
                while time.monotonic() < deadline:
                    if active.exists() and "process_group" in json.loads(active.read_text()):
                        break
                    time.sleep(0.05)
                else:
                    self.fail("runner did not publish its child process group")
                deadline = time.monotonic() + 10
                while time.monotonic() < deadline and not engine_pid.exists():
                    time.sleep(0.05)
                self.assertTrue(engine_pid.exists())
                runner.terminate()
                runner.wait(timeout=10)
            finally:
                if runner.poll() is None:
                    runner.kill()
                    runner.wait()
            self.assertFalse(active.exists())
            interrupted = json.loads(state_path.read_text())
            self.assertEqual(interrupted["status"], "interrupted")
            self.assertEqual(interrupted["resume_attempt"], 1)
            pid = int(engine_pid.read_text())
            with self.assertRaises(ProcessLookupError):
                os.kill(pid, 0)

    def test_dead_owner_recovery_marks_running_attempt_interrupted(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            request_hash = "f" * 64
            state_path = root / "captures" / "owed" / "pr-1" / request_hash / "state.json"
            state_path.parent.mkdir(parents=True)
            state_path.write_text(json.dumps({
                "attempt": 1,
                "status": "running",
                "terminal": False,
                "label_applied_at": "event",
            }))
            active = root / "active.json"
            active.write_text(json.dumps({
                "pid": 99999999,
                "request_hash": request_hash,
                "attempt": 1,
                "state_path": str(state_path),
                "label_applied_at": "event",
            }))
            self.assertTrue(RUNNER.clear_stale_active(active, root / "captures"))
            self.assertFalse(active.exists())
            interrupted = json.loads(state_path.read_text())
            self.assertEqual(interrupted["status"], "interrupted")
            self.assertEqual(interrupted["resume_attempt"], 1)


class CandidateQueryCase(unittest.TestCase):
    REPO = "example/repo"

    @staticmethod
    def completed(payload):
        return subprocess.CompletedProcess([], 0, stdout=json.dumps(payload), stderr="")

    def candidates(self, pull_nodes, issue_nodes=()):
        page = {"hasNextPage": False, "endCursor": None}
        payload = {"data": {"repository": {
            "issues": {"nodes": list(issue_nodes), "pageInfo": page},
            "pullRequests": {"nodes": pull_nodes, "pageInfo": page},
        }}}

        def fake_gh(args, **_kwargs):
            if args[:2] != ["api", "graphql"]:
                raise AssertionError(f"unmodelled gh call: {args!r}")
            query = next(arg for arg in args if arg.startswith("query="))
            for field, times in (("isCrossRepository", 1), ("authorAssociation", 2),
                                 ("author{__typename login}", 2)):
                if query.count(field) != times:
                    raise AssertionError(f"the candidate query does not ask for {field}")
            return self.completed(payload)

        with mock.patch.object(RUNNER, "gh", side_effect=fake_gh):
            return RUNNER.fetch_candidates(self.REPO)

    @staticmethod
    def pull_node(number, **extra):
        return {
            "number": number,
            "body": "",
            "createdAt": "2026-01-01T00:00:00Z",
            "lastEditedAt": None,
            "authorAssociation": "OWNER",
            "author": {"__typename": "User", "login": "example"},
            "baseRefName": "master",
            "labels": {"nodes": [{"name": LABEL}]},
            "timelineItems": {"nodes": [
                {"createdAt": "2026-01-01T00:00:01Z", "label": {"name": LABEL}},
            ]},
            **extra,
        }


class ForkPullRequestTests(CandidateQueryCase):
    """A fork's commits are never fetched for a capture."""

    def test_only_a_plain_false_reads_as_the_repository_itself(self):
        found = self.candidates([
            self.pull_node(1, isCrossRepository=False),
            self.pull_node(2, isCrossRepository=True),
            self.pull_node(3),
            self.pull_node(4, isCrossRepository=None),
        ])
        self.assertEqual(
            {candidate.number: candidate.from_fork for candidate in found},
            {1: False, 2: True, 3: True, 4: True},
        )

    def test_a_declaring_pr_from_a_fork_has_no_trusted_ref(self):
        fork, own = self.candidates([
            self.pull_node(2, isCrossRepository=True),
            self.pull_node(1, isCrossRepository=False),
        ])
        self.assertEqual((own.number, fork.number), (1, 2))
        for selector in ("pr-head", "pr-base"):
            with self.subTest(selector=selector):
                with self.assertRaisesRegex(RequestError, "head branch in a fork"):
                    RUNNER.trusted_ref(fork, selector, self.REPO)
        self.assertEqual(RUNNER.trusted_ref(own, "pr-head", self.REPO), "refs/pull/1/head")
        self.assertEqual(RUNNER.trusted_ref(own, "pr-base", self.REPO), "refs/heads/master")

    def issue_ref(self, selector, pull):
        issue = RUNNER.Candidate(
            "issue", 5, "", "2026-01-01T00:00:00Z", None, "2026-01-01T00:00:01Z", (LABEL,)
        )

        def fake_gh(args, **_kwargs):
            if args != ["api", f"repos/{self.REPO}/pulls/9"]:
                raise AssertionError(f"unmodelled gh call: {args!r}")
            return self.completed(pull)

        with mock.patch.object(RUNNER, "gh", side_effect=fake_gh):
            return RUNNER.trusted_ref(issue, selector, self.REPO)

    def pull(self, head_repo):
        return {
            "state": "open",
            "base": {"ref": "master", "repo": {"full_name": self.REPO}},
            "head": {"repo": head_repo},
        }

    def test_an_issue_cannot_name_a_fork_pull_request(self):
        heads = (
            {"full_name": "outside/repo"},
            # A deleted fork leaves no head repository at all.
            None,
            {},
        )
        for head_repo in heads:
            for selector in ("pr:9:head", "pr:9:base"):
                with self.subTest(head_repo=head_repo, selector=selector):
                    with self.assertRaisesRegex(RequestError, "PR 9 has its head branch in a fork"):
                        self.issue_ref(selector, self.pull(head_repo))

    def test_an_issue_can_name_a_pull_request_from_the_repository(self):
        pull = self.pull({"full_name": self.REPO})
        self.assertEqual(self.issue_ref("pr:9:head", pull), "refs/pull/9/head")
        self.assertEqual(self.issue_ref("pr:9:base", pull), "refs/heads/master")


class RequestAuthorTests(CandidateQueryCase):
    """The text of a request reaches nothing before its author and its label
    are settled."""

    def setUp(self):
        RUNNER._outside_items_logged.clear()
        self.stderr = io.StringIO()
        patcher = mock.patch.object(sys, "stderr", self.stderr)
        patcher.start()
        self.addCleanup(patcher.stop)

    def test_only_a_trusted_accounts_item_is_a_candidate(self):
        def user(login):
            return {"__typename": "User", "login": login}

        authors = {
            1: ("OWNER", user("a")),
            2: ("MEMBER", user("b")),
            3: ("COLLABORATOR", user("c")),
            4: ("NONE", {"__typename": "Bot", "login": "d"}),
            5: ("NONE", user("outside-five")),
            6: ("CONTRIBUTOR", user("outside-six")),
            7: (None, user("outside-seven")),
            8: ("NONE", None),
        }
        nodes = [
            self.pull_node(number, authorAssociation=association, author=author,
                           isCrossRepository=False, body="OUTSIDE_TEXT")
            for number, (association, author) in authors.items()
        ]
        for _tick in range(2):
            found = self.candidates(nodes, issue_nodes=nodes)
            for kind in ("pr", "issue"):
                self.assertEqual(
                    sorted(item.number for item in found if item.kind == kind), [1, 2, 3, 4])
        lines = self.stderr.getvalue().splitlines()
        self.assertEqual(len(lines), 8, lines)
        self.assertIn("outside-five", self.stderr.getvalue())
        self.assertNotIn("OUTSIDE_TEXT", self.stderr.getvalue())

    def test_a_row_without_the_author_fields_is_no_candidate(self):
        node = self.pull_node(1, isCrossRepository=False)
        del node["author"], node["authorAssociation"]
        self.assertEqual(self.candidates([node]), [])

    def posted(self, text, last_edited_at, first=None):
        """What `process_candidate` posts for a body carrying `text` as its
        tool, or for `first` when that body appears only on the second read."""
        candidate = RUNNER.Candidate(
            "issue", 5, body(request_data(tool=text)), "2026-01-01T00:00:00Z",
            last_edited_at, "2026-01-01T00:00:10Z", (LABEL,),
        )
        comments = []
        with tempfile.TemporaryDirectory() as temporary, mock.patch.object(
            RUNNER, "fetch_candidates", return_value=[candidate]
        ), mock.patch.object(
            RUNNER, "write_comment",
            side_effect=lambda _repo, _item, comment, _state: comments.append(comment),
        ):
            root = Path(temporary)
            self.assertFalse(RUNNER.process_candidate(self.REPO, first or candidate, root, root))
        self.assertEqual(len(comments), 1)
        return comments[0]

    def test_a_body_edited_after_the_label_is_not_quoted(self):
        comment = self.posted("LATE_TEXT", "2026-01-01T00:00:20Z")
        self.assertIn("reapplied after the latest body edit", comment)
        self.assertNotIn("LATE_TEXT", comment)

    def test_a_body_edited_between_the_two_reads_is_not_quoted(self):
        first = RUNNER.Candidate(
            "issue", 5, body(), "2026-01-01T00:00:00Z", None,
            "2026-01-01T00:00:10Z", (LABEL,),
        )
        comment = self.posted("LATE_TEXT", "2026-01-01T00:00:20Z", first=first)
        self.assertIn("reapplied after the latest body edit", comment)
        self.assertNotIn("LATE_TEXT", comment)

    def test_a_labeled_body_still_gets_its_parse_error(self):
        self.assertIn("LABELED_TEXT", self.posted("LABELED_TEXT", None))

    def test_a_body_edited_after_the_label_is_not_parsed(self):
        candidate = RUNNER.Candidate(
            "issue", 5, body(), "2026-01-01T00:00:00Z", "2026-01-01T00:00:20Z",
            "2026-01-01T00:00:10Z", (LABEL,),
        )
        with mock.patch.object(RUNNER, "parse_request") as parse:
            with self.assertRaises(RequestError):
                RUNNER.read_request(candidate)
        parse.assert_not_called()

    def test_a_request_changed_between_the_two_reads_is_refused(self):
        first, second = (
            RUNNER.Candidate("issue", 5, body(request_data(timeout_seconds=seconds)),
                             "2026-01-01T00:00:00Z", None, "2026-01-01T00:00:10Z", (LABEL,))
            for seconds in (600, 601)
        )
        with mock.patch.object(RUNNER, "fetch_candidates", return_value=[second]):
            with self.assertRaisesRegex(RequestError, "changed during the attempt"):
                RUNNER.reread_candidate(self.REPO, first, RUNNER.read_request(first))


class LaneParkMatrixTests(unittest.TestCase):
    def test_every_projection_and_live_gate_names_the_park(self):
        subjects = {
            "task projection": ROOT / "scripts/fleet/fleet-state-scout",
            "claim backstops": ROOT / "scripts/fleet/fleet-claim",
            "merge gate": ROOT / "scripts/fleet/fleet_merge_class.py",
        }
        for name, path in subjects.items():
            with self.subTest(name=name):
                self.assertIn(LABEL, path.read_text())
        scout = subjects["task projection"].read_text()
        for set_name in (
            "_TASK_QUEUE_PARK_LABELS",
            "WORKER_SKIP_LABELS",
            "SEMANTIC_CONFLICT_EXCLUDE_LABELS",
        ):
            start = scout.index(set_name)
            self.assertIn(LABEL, scout[start : start + 3000], set_name)
        self.assertRegex(LABEL, fleet_gate_reader.REBASE_SKIP_LABEL_RE)
        self.assertIn(LABEL, fleet_launch_admission.REVIEW_SKIP_LABELS)
        self.assertIn(LABEL, fleet_launch_admission.MERGER_PROJECTION_SKIP_LABELS)
        self.assertIn(
            "fleet_gate_reader.py\" skip-regex",
            (ROOT / "scripts/fleet/fleet-rebase").read_text(),
        )
        self.assertIn(
            "import fleet_merge_class as mc",
            (ROOT / "scripts/fleet/fleet-automerge").read_text(),
        )
        claim = subjects["claim backstops"].read_text()
        self.assertIn(LABEL, claim[claim.index("_cross_lane_precheck") :])
        self.assertIn("_refuse_if_perf_capture_parked", claim)

    def test_dispatcher_publishes_record_under_shared_lock(self):
        dispatcher = (ROOT / "scripts/fleet/fleet-dispatcher").read_text()
        acquire = dispatcher.index('fleet_pid_lock_acquire "$DISPATCH_ADMISSION_LOCK"')
        active = dispatcher.index('[[ -f "$PERF_CAPTURE_ACTIVE" ]]', acquire)
        publish = dispatcher.index("write_dispatch_record", active)
        release = dispatcher.index('fleet_pid_lock_release "$DISPATCH_ADMISSION_LOCK"', publish)
        self.assertLess(acquire, active)
        self.assertLess(active, publish)
        self.assertLess(publish, release)

        runner = (ROOT / "scripts/fleet/fleet-perf-capture").read_text()
        validate = runner.index("argv = validate_tool_args")
        build = runner.index("build_checkouts(request", validate)
        self.assertLess(validate, build)


class AdmissionLockTests(unittest.TestCase):
    def lock_call(self, lock, function, *args):
        return subprocess.run(
            [
                shutil.which("bash") or "bash",
                "-c",
                'source "$1"\n"$2" "${@:3}"',
                "perf-lock-test",
                str(FLEET / "fleet-common.sh"),
                function,
                str(lock),
                *map(str, args),
            ],
            check=False,
            capture_output=True,
            text=True,
        )

    def test_live_owner_identity_and_dead_owner_recovery(self):
        with tempfile.TemporaryDirectory() as temporary:
            lock = Path(temporary) / "admission.lock.d"
            sleeper = subprocess.Popen([sys.executable, "-c", "import time; time.sleep(10)"])
            try:
                self.assertEqual(
                    self.lock_call(lock, "fleet_pid_lock_acquire", sleeper.pid).returncode, 0
                )
                token = (lock / "token").read_text().strip()
                self.assertNotEqual(
                    self.lock_call(lock, "fleet_pid_lock_acquire", os.getpid()).returncode, 0
                )
                self.assertNotEqual(
                    self.lock_call(lock, "fleet_pid_lock_release", "wrong_identity").returncode,
                    0,
                )
                self.assertTrue(lock.exists())
                self.assertEqual(
                    self.lock_call(lock, "fleet_pid_lock_release", token).returncode, 0
                )
            finally:
                sleeper.terminate()
                sleeper.wait()
            self.assertEqual(self.lock_call(lock, "fleet_pid_lock_acquire", 99999999).returncode, 0)
            stale_token = (lock / "token").read_text().strip()
            self.assertEqual(
                self.lock_call(lock, "fleet_pid_lock_acquire", os.getpid()).returncode, 0
            )
            live_token = (lock / "token").read_text().strip()
            self.assertNotEqual(stale_token, live_token)
            self.assertEqual(
                self.lock_call(lock, "fleet_pid_lock_release", live_token).returncode, 0
            )

    def test_forced_admission_orders_have_one_winner(self):
        with tempfile.TemporaryDirectory() as temporary:
            state = Path(temporary)
            lock = state / "dispatch-admission.lock.d"
            dispatch_dir = state / "dispatch"
            dispatch_dir.mkdir()
            dispatch = dispatch_dir / "dispatch-id.json"
            active = state / "active.json"

            self.assertEqual(
                self.lock_call(lock, "fleet_pid_lock_acquire", os.getpid()).returncode, 0
            )
            token = (lock / "token").read_text().strip()
            dispatch.write_text(json.dumps(dispatch_record(0)))
            self.assertEqual(self.lock_call(lock, "fleet_pid_lock_release", token).returncode, 0)
            self.assertTrue(dispatch.exists())
            self.assertEqual(live_dispatches(dispatch_dir), ["dispatch-id"])
            self.assertFalse(active.exists())

            dispatch.unlink()
            self.assertEqual(
                self.lock_call(lock, "fleet_pid_lock_acquire", os.getpid()).returncode, 0
            )
            token = (lock / "token").read_text().strip()
            active.write_text(json.dumps({"pid": os.getpid()}))
            self.assertEqual(self.lock_call(lock, "fleet_pid_lock_release", token).returncode, 0)
            self.assertTrue(active.exists())
            self.assertFalse(dispatch.exists())

    def test_dispatch_record_first_aborts_runner_before_build(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            captures = root / "captures"
            state_dir = root / "state"
            dispatch_dir = state_dir / "dispatch"
            dispatch_dir.mkdir(parents=True)
            (dispatch_dir / "dispatch-id.json").write_text(
                json.dumps(dispatch_record(0))
            )
            candidate = RUNNER.Candidate(
                "pr", 1, body(), "2026-12-19T00:00:00Z", None,
                "2026-12-19T03:00:01Z", (LABEL,), "master"
            )
            request = parse_request(candidate.body)
            state_path = (
                captures / "owed" / "pr-1" / request.request_hash / "state.json"
            )
            state_path.parent.mkdir(parents=True)
            waiting = {
                "attempt": 0,
                "status": "waiting-idle",
                "terminal": False,
                "label_applied_at": candidate.label_applied_at,
            }
            state_path.write_text(json.dumps(waiting))
            perform = mock.Mock()
            build = mock.Mock()

            with mock.patch.object(
                RUNNER, "reread_candidate", side_effect=lambda _r, item, _q: item
            ), mock.patch.object(RUNNER, "perform_attempt", perform), mock.patch.object(
                RUNNER, "build_checkouts", build
            ):
                self.assertFalse(RUNNER.process_candidate(
                    "jakildev/IrredenEngine", candidate, captures, state_dir
                ))

            perform.assert_not_called()
            build.assert_not_called()
            self.assertFalse((state_dir / "perf-capture-active.json").exists())
            self.assertEqual(json.loads(state_path.read_text()), waiting)
            self.assertFalse((state_dir / "dispatch-admission.lock.d").exists())


if __name__ == "__main__":
    unittest.main()
