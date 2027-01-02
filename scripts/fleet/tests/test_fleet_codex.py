"""Codex transport tests use synthetic events and never launch a paid model."""

import ast
import contextlib
import errno
import io
import json
import os
import re
import shlex
import shutil
import subprocess
import sys
import tempfile
import time
import unittest
from pathlib import Path
from types import SimpleNamespace
from unittest.mock import Mock, patch

import tomllib

if not (Path(__file__).resolve().parents[1] / "fleet_codex.py").is_file():
    print("SKIP: Codex adapter subject absent", file=sys.stderr)
    sys.exit(3)

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import fleet_codex as codex
import fleet_codex_doctor as doctor
import fleet_codex_policy as policy
from fake_display import FakeDisplay


class Transport(unittest.TestCase):
    def test_dispatch_forbids_merge_commands_without_requiring_owner_review(self):
        for role, target in (("opus-reviewer", "review:engine:123"), ("epic-steward", "")):
            with self.subTest(role=role):
                text = codex.prompt(role, "live", target, "gpt-6.3-astra", "medium")
                self.assertIn("Never run merge commands, including gh pr merge and fleet-automerge",
                              text)
                self.assertIn("The enabled lane merges eligible, approved, green PRs", text)
                self.assertIn("does not require owner review or a merge hold", text)
                self.assertNotIn("Preserve human merge authority", text)

    def test_worker_prompt_uses_pr_stamp_gate(self):
        text = codex.prompt("worker", "live", "task:engine:123", "gpt-6.3-astra", "medium")
        self.assertIn("fleet-pr-stamp", text)
        self.assertNotIn("fleet-runtime stamp", text)

    def test_prompt_requires_and_names_launch_model_and_effort(self):
        for role, target in (("worker", "task:engine:123"),
                             ("sonnet-reviewer", "review:engine:123"),
                             ("epic-steward", ""),
                             ("opus-architect", "")):
            with self.subTest(role=role):
                text = codex.prompt(role, "live", target, "gpt-6.3-astra", "medium")
                self.assertIn("model gpt-6.3-astra at medium effort", text)
                self.assertIn(f"— {role} (Codex, gpt-6.3-astra, medium)", text)
                self.assertIn("above its `Reviewed by` footer and keeps the footer", text)
        with self.assertRaises(TypeError):
            codex.prompt("worker", "live", "task:engine:123")

    def test_merged_refs_brief_precedes_the_work_instructions(self):
        rows = [{"issue": 123, "pr": 30, "mergedAt": "2026-12-03T10:00:00Z"}]

        def launched(state_text, target, *extra):
            """(the prompt --print-launch carries, the prompt with no brief)"""
            with tempfile.TemporaryDirectory() as temp:
                root = Path(temp).resolve()
                worktree = root / ".claude/worktrees/pool-1"
                commands = worktree / ".claude/commands"
                commands.mkdir(parents=True)
                (commands / "role-worker.md").write_text("role\n")
                state = root / "state"
                state.mkdir()
                if state_text is not None:
                    (state / "state.json").write_text(state_text)
                env = {"FLEET_STATE_DIR": str(state), "FLEET_DISPATCH_TARGET": target,
                       "HOME": str(root), "PATH": codex.os.environ["PATH"]}
                out = io.StringIO()
                with patch.dict(codex.os.environ, env, clear=True), \
                        patch.object(codex.Path, "cwd", return_value=worktree), \
                        patch.object(codex, "writable_roots", return_value=[]), \
                        contextlib.redirect_stdout(out):
                    self.assertEqual(
                        codex.main(["--role", "worker", "--print-launch", *extra]), 0)
                return (json.loads(out.getvalue())[-1],
                        codex.prompt("worker", "live", target, "gpt-6.3-astra", "xhigh",
                                     worktree))

        text = json.dumps({"repos": {"engine": {"merged_refs": rows}}})
        for target in ("task:engine:123", "plan:engine:123", "stack:engine:123:9"):
            with self.subTest(target):
                briefed, plain = launched(text, target)
                self.assertNotEqual(briefed, plain)
                self.assertIn("PR #30 (merged 2026-12-03)", briefed)
                self.assertLess(briefed.index("PR #30"),
                                briefed.index("Follow FLEET-RUNTIME.md"))
        for state_text, target, extra in (
                (text, "task:engine:124", ()), (text, "feedback:engine:123", ()),
                (None, "task:engine:123", ()), ("{not json", "task:engine:123", ()),
                (text, "task:engine:123", ("--resume", "sid"))):
            with self.subTest(target=target, extra=extra):
                launch, plain = launched(state_text, target, *extra)
                self.assertEqual(launch, plain)

        resumed, _ = launched(text, "task:engine:123", "--resume", "sid",
                              "--model", "gpt-5.6-terra", "--effort", "high")
        self.assertIn("model gpt-5.6-terra at high effort", resumed)

    def test_batch_role_prompts_and_target_guards(self):
        for role in codex.BATCH_ROLES:
            with self.subTest(role=role):
                role_path = codex.ROOT / ".claude" / "commands" / f"role-{role}.md"
                if not role_path.is_file():
                    self.assertIn(role, ("feedback-review", "platform-catchup"))
                    with self.assertRaisesRegex(ValueError, "missing role instructions"):
                        codex.prompt(role, "live", "", "gpt-6.3-astra", "medium")
                    continue
                text = codex.prompt(role, "live", "", "gpt-6.3-astra", "medium")
                self.assertIn(f"role-{role}.md", text)
                self.assertIn("has no dispatch target", text)
                self.assertNotIn("fleet-runtime stamp", text)
                self.assertNotIn("fleet-pr-stamp", text)
                self.assertNotIn("Do not discover", text)
        merger = codex.prompt("merger", "live", "merge:engine:1", "gpt-6.3-astra", "medium")
        self.assertIn("assigned target is merge:engine:1", merger)
        self.assertNotIn("fleet-runtime stamp", merger)
        self.assertNotIn("fleet-pr-stamp", merger)

    def test_batch_role_run_accepts_no_target(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp).resolve()
            worktree = root / ".claude/worktrees/pool-1"
            args = SimpleNamespace(prepare=False, check=False, doctor=False,
                                   role="epic-steward", model="gpt-5.6-sol",
                                   effort="medium", mode="live",
                                   resume="", interactive=False, print_launch=False)

            def launch(*_args, **_kwargs):
                return Mock(stdout=iter(['{"type":"turn.completed"}\n']),
                            wait=Mock(return_value=0), poll=Mock(return_value=0))

            with patch.object(codex.Path, "cwd", return_value=worktree), \
                    patch.object(codex, "writable_roots", return_value=[str(worktree)]), \
                    patch.object(codex, "prepare"), patch.object(codex, "probe"), \
                    patch.object(codex, "probe_display") as display, \
                    patch.object(codex, "prompt", return_value="batch prompt"), \
                    patch.object(codex.shutil, "which", return_value="codex"), \
                    patch.object(codex.subprocess, "Popen", side_effect=launch) as popen, \
                    patch.dict(codex.os.environ, {"FLEET_STATE_DIR": str(root / "state")},
                               clear=True):
                self.assertEqual(codex.run(args), 0)
                self.assertIn("-C", popen.call_args.args[0])
                display.assert_not_called()
            args.role = "worker"
            with patch.object(codex.Path, "cwd", return_value=worktree), \
                    patch.dict(codex.os.environ, {"FLEET_STATE_DIR": str(root / "state")},
                               clear=True):
                with self.assertRaisesRegex(ValueError, "explicit dispatch target"):
                    codex.run(args)

    def test_merger_run_requires_and_accepts_target(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp).resolve()
            worktree = root / ".claude/worktrees/pool-1"
            args = SimpleNamespace(prepare=False, check=False, doctor=False, role="merger",
                                   model="gpt-5.6-terra", effort="medium", mode="live",
                                   resume="", interactive=False, print_launch=True)
            with patch.object(codex.Path, "cwd", return_value=worktree), \
                    patch.object(codex, "writable_roots", return_value=[str(worktree)]), \
                    patch.dict(codex.os.environ, {"FLEET_STATE_DIR": str(root / "state")},
                               clear=True):
                with self.assertRaisesRegex(ValueError, "explicit dispatch target"):
                    codex.run(args)
            with patch.object(codex.Path, "cwd", return_value=worktree), \
                    patch.object(codex, "writable_roots", return_value=[str(worktree)]), \
                    patch.object(codex, "prompt", return_value="merger prompt"), \
                    patch.object(codex.sys, "stdout", io.StringIO()), \
                    patch.dict(codex.os.environ,
                               {"FLEET_STATE_DIR": str(root / "state"),
                                "FLEET_DISPATCH_TARGET": "merge:engine:1"}, clear=True):
                self.assertEqual(codex.run(args), 0)

    def test_batch_role_policy_allows_only_bare_lease_force_push(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp).resolve()
            merger = policy.prepare(root, "merger").read_text()
            self.assertNotIn('["git", "push", "--force-with-lease"]', merger)
            for token in ('["git", "push", "--force"]', '["git", "push", "-f"]',
                          '["git", "push", "--delete"]',
                          '["git", "push", "origin", "HEAD:master"]'):
                self.assertIn(token, merger)
            worker = policy.rules(root, "worker")
            self.assertIn('["git", "push", "--force-with-lease"]', worker)

    def test_probe_runs_real_write_rename_cleanup_payload(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            result = subprocess.run([sys.executable, "-c", doctor.PROBE,
                                     json.dumps([str(root / "new-state")])],
                                    capture_output=True, text=True, timeout=10)
            self.assertEqual(result.returncode, 0, result.stderr)
            self.assertTrue(json.loads(result.stdout)[0]["ok"])
            self.assertEqual(list((root / "new-state").iterdir()), [])
            (root / "file").write_text("must survive")
            result = subprocess.run([sys.executable, "-c", doctor.PROBE,
                                     json.dumps([str(root / "file")])],
                                    capture_output=True, text=True, timeout=10)
            self.assertEqual(result.returncode, 1)
            self.assertFalse(json.loads(result.stdout)[0]["ok"])
            self.assertEqual((root / "file").read_text(), "must survive")

    def test_probe_passes_launch_roots_and_rejects_sandbox_startup_failure(self):
        with patch.object(doctor.subprocess, "run",
                          return_value=Mock(stdout='[{"ok":true}]', returncode=0)) as run:
            doctor.probe(Path("/work"), ["/work", "/git with spaces"])
        argv = run.call_args.args[0]
        self.assertEqual(argv[:2], ["codex", "sandbox"])
        self.assertEqual(run.call_args.kwargs["cwd"], Path("/work"))
        self.assertIn('sandbox_workspace_write.writable_roots=["/work", "/git with spaces"]',
                      argv)
        for result in (Mock(stdout="", stderr="sandbox unavailable", returncode=71),
                       Mock(stdout='[{"ok":false,"reason":"permission denied"}]',
                            returncode=1)):
            with patch.object(doctor.subprocess, "run", return_value=result):
                with self.assertRaises(ValueError):
                    doctor.probe(Path("/work"), ["/work"])

    def test_failed_preflight_cools_provider_without_launching_model(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp).resolve()
            worktree = root / ".claude/worktrees/pool-1"
            args = SimpleNamespace(prepare=False, check=False, doctor=False, role="worker",
                                   model="gpt-6-astra", effort="xhigh", mode="live",
                                   resume="existing-session", interactive=False, print_launch=False)
            with patch.object(codex.Path, "cwd", return_value=worktree), \
                    patch.object(codex, "writable_roots", return_value=[str(worktree)]), \
                    patch.object(codex, "prepare"), patch.object(codex, "prompt"), \
                    patch.object(codex, "probe", side_effect=ValueError("index.lock denied")), \
                    patch.object(codex.shutil, "which", return_value="codex"), \
                    patch.object(codex.subprocess, "Popen") as launch, \
                    patch.object(codex.sys, "stderr", io.StringIO()), \
                    patch.dict(codex.os.environ, {"FLEET_STATE_DIR": str(root / "state"),
                                                  "FLEET_DISPATCH_TARGET": "task:engine:901"},
                               clear=True):
                self.assertEqual(codex.run(args), 2)
                launch.assert_not_called()
            data = json.loads((root / "state/runtime-cooldown/codex.json").read_text())
            self.assertEqual(data["kind"], "permissions")
            self.assertIn("index.lock denied", data["reason"])
            self.assertEqual(data["worktree"], str(worktree))

    def _resume(self, sidecar_text, probe=None, spawn=None, look=Path.read_text, modified=None,
                write=None, status=0):
        """What codex.run answers for a resume, the sidecar's text when Codex
        started (None when it did not) and what <look> finds in it afterwards.
        <write> replaces what writes the sidecar, <status> is what Codex exits
        with. self.note is what the note for the wrapper says in the end."""
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp).resolve()
            worktree = root / ".claude/worktrees/pool-1"
            sidecar = root / "pool-1.session.json"
            sidecar.write_text(sidecar_text)
            os.utime(sidecar, modified and (modified, modified))
            note = root / "note"
            note.write_text("launched")
            args = SimpleNamespace(prepare=False, check=False, doctor=False, role="worker",
                                   model="gpt-6-astra", effort="xhigh", mode="live",
                                   resume="existing-session", resume_note=str(note),
                                   interactive=False, print_launch=False)
            seen = []

            def launch(*_args, **_kwargs):
                if spawn:
                    raise spawn
                seen.append(sidecar.read_text())
                return Mock(stdout=iter(['{"type":"turn.completed"}\n']),
                            wait=Mock(return_value=status), poll=Mock(return_value=status))

            with patch.object(codex.Path, "cwd", return_value=worktree), \
                    patch.object(codex, "writable_roots", return_value=[str(worktree)]), \
                    patch.object(codex, "prepare"), patch.object(codex, "prompt"), \
                    patch.object(codex, "probe", side_effect=probe), \
                    patch.object(codex, "probe_display"), \
                    patch.object(codex.shutil, "which", return_value="codex"), \
                    patch.object(codex.subprocess, "Popen", side_effect=launch), \
                    patch("fleet_dispatch_scratch.atomic_json", write) if write \
                    else contextlib.nullcontext(), \
                    patch.object(codex.sys, "stderr", io.StringIO()), \
                    patch.dict(codex.os.environ, {"FLEET_STATE_DIR": str(root / "state"),
                                                  "FLEET_CODEX_SIDECAR": str(sidecar),
                                                  "FLEET_DISPATCH_TARGET": "task:engine:901"},
                               clear=True):
                try:
                    rc = codex.run(args)
                except OSError as exc:
                    rc = exc
            self.note = note.read_text()
            return rc, seen[0] if seen else None, look(sidecar)

    def test_a_resume_is_dated_only_when_codex_starts(self):
        session = json.dumps({"session_id": "existing-session", "created_epoch": 1})
        rc, started, _ = self._resume(session)
        self.assertEqual(rc, 0)
        self.assertEqual(json.loads(started)["created_epoch"], 1)
        self.assertLess(abs(time.time() - json.loads(started)["resumed_epoch"]), 600)
        self.assertEqual(self._resume(session, ValueError("index.lock denied")), (2, None, session))
        self.assertEqual(self.note, "launched")

    def test_a_codex_that_ran_is_never_taken_for_one_that_did_not_start(self):
        for status in (1, 2, 75):
            with self.subTest(status=status):
                rc, started, _ = self._resume('{"session_id": "existing-session"}', status=status)
                self.assertIsNotNone(started)
                self.assertEqual((rc, self.note), (status, "launched"))

    def test_a_resume_that_cannot_be_started_renews_nothing(self):
        day = 86400
        now = int(time.time())
        refused = OSError(errno.EAGAIN, "refused")

        def failing_once():
            writes = []

            def write(path, data):
                codex.atomic_json(path, data)
                writes.append(path)
                if len(writes) == 1:
                    raise OSError(errno.EIO, "after the write")
            return write

        # A sidecar without a time is as old as its file, which the attempt rewrites.
        for times, launched in (({"created_epoch": now - 7 * day}, now - 7 * day),
                                ({"created_epoch": now - 9 * day, "resumed_epoch": now - 2 * day},
                                 now - 2 * day),
                                ({}, now - 7 * day)):
            session = json.dumps({"session_id": "existing-session", **times})

            def ends(sidecar, launched=launched):
                return [bool(subprocess.run(
                    [sys.executable, Path(codex.__file__).with_name("fleet_dispatch_scratch.py"),
                     "expire", "--agent", "pool-1", "--now", str(launched + since)],
                    env={**os.environ, "FLEET_SESSIONS_DIR": str(sidecar.parent)},
                    check=True, capture_output=True, text=True).stdout)
                    for since in (8 * day, 8 * day + 1)]

            with self.subTest(times=times):
                self.assertEqual(self._resume(session, spawn=refused, look=ends, modified=launched),
                                 (refused, None, [False, True]))
                self.assertEqual(self.note, "launched")
                self.assertEqual(self._resume(session, look=ends, modified=launched,
                                              write=failing_once()),
                                 (1, None, [False, True]))
                self.assertEqual(self.note, "")

    def test_a_resume_that_cannot_be_dated_does_not_start(self):
        self.assertEqual(self._resume("{"), (1, None, "{"))
        self.assertEqual(self.note, "")

    def _run_without_display(self, role, **env):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp).resolve()
            worktree = root / ".claude/worktrees/pool-1"
            args = SimpleNamespace(prepare=False, check=False, doctor=False, role=role,
                                   model="gpt-5.6-sol", effort="high", mode="live",
                                   resume="", interactive=False, print_launch=False)
            stderr = io.StringIO()
            target = "" if role in codex.BATCH_ROLES else "task:engine:901"

            def launch(*_args, **_kwargs):
                return Mock(stdout=iter(['{"type":"turn.completed"}\n']),
                            wait=Mock(return_value=0), poll=Mock(return_value=0))

            with patch.object(codex.Path, "cwd", return_value=worktree), \
                    patch.object(codex, "writable_roots", return_value=[str(worktree)]), \
                    patch.object(codex, "prepare"), patch.object(codex, "prompt"), \
                    patch.object(codex, "probe"), \
                    patch.object(codex, "probe_display",
                                 side_effect=ValueError("no display session")), \
                    patch.object(codex.shutil, "which", return_value="codex"), \
                    patch.object(codex.subprocess, "Popen", side_effect=launch) as popen, \
                    patch.object(codex.sys, "stderr", stderr), \
                    patch.dict(codex.os.environ, {"FLEET_STATE_DIR": str(root / "state"),
                                                  "FLEET_DISPATCH_TARGET": target, **env},
                               clear=True):
                rc = codex.run(args)
            cooldown = root / "state/runtime-cooldown/codex.json"
            data = json.loads(cooldown.read_text()) if cooldown.is_file() else None
            return rc, popen.called, stderr.getvalue(), data

    def test_quiet_stamp_launch_error_still_starts_codex(self):
        with patch.object(codex.subprocess, "run", side_effect=FileNotFoundError()) as stamp:
            rc, launched, _, _ = self._run_without_display(
                "opus-reviewer", IR_QUIET_OWNER="owner", FLEET_QUIET_LEASE_ID="lease")
        stamp.assert_called_once_with(
            [sys.executable, str(codex.ROOT / "engine/tools/lib/quiet_window.py"),
             "launch", "owner", "lease"], check=False)
        self.assertTrue(launched)
        self.assertEqual(rc, 0)

    def test_missing_display_cools_provider_without_launching_model(self):
        for role in codex.DISPLAY_ROLES:
            with self.subTest(role=role):
                rc, launched, stderr, data = self._run_without_display(role)
                self.assertEqual(rc, 2)
                self.assertFalse(launched)
                self.assertIn("no display session", stderr)
                self.assertEqual(data["kind"], "display")

    def test_reviewer_roles_launch_without_a_display(self):
        for role in ("sonnet-reviewer", "opus-reviewer"):
            with self.subTest(role=role):
                rc, launched, _stderr, data = self._run_without_display(role)
                self.assertEqual(rc, 0)
                self.assertTrue(launched)
                self.assertIsNone(data)

    def test_every_role_is_classified_for_the_display_preflight(self):
        # A new role must state whether it launches demos.
        self.assertEqual(set(codex.ROLES),
                         {*codex.DISPLAY_ROLES, *codex.BATCH_ROLES,
                          "sonnet-reviewer", "opus-reviewer", "merger"})

    def test_display_probe_reads_online_displays_on_macos_only(self):
        self.assertIsNone(doctor.probe_display("linux"))
        with patch.object(doctor.subprocess, "run",
                          return_value=Mock(stdout="2 2 2\n", stderr="")) as run:
            self.assertEqual(doctor.probe_display("darwin"), 2)
        self.assertIn("CGGetOnlineDisplayList", run.call_args.args[0][-1])
        for stdout in ("0 0 0\n", "-1000 -1000 -1000\n", ""):
            with self.subTest(stdout=stdout), \
                    patch.object(doctor.subprocess, "run",
                                 return_value=Mock(stdout=stdout, stderr="")):
                with self.assertRaisesRegex(ValueError, "no display session.*--doctor"):
                    doctor.probe_display("darwin")

    def test_display_classifier_names_engine_invisible_sessions(self):
        self.assertEqual(doctor.classify_display(1, 1, 1), "ok")
        self.assertEqual(doctor.classify_display(1, 0, 1), "mismatch")
        self.assertEqual(doctor.classify_display(1, 1, 0), "mismatch")
        self.assertEqual(doctor.classify_display(0, 0, 0), "none")

    def test_worker_allows_the_demo_launcher_without_a_general_interpreter(self):
        with tempfile.TemporaryDirectory() as temp:
            text = policy.rules(Path(temp), "worker")
        self.assertIn('pattern=["fleet-run"], decision="allow"', text)
        for tool in ("sh", "bash", "zsh", "python", "python3", "env"):
            self.assertNotIn(f'pattern=["{tool}"], decision="allow"', text)

    @unittest.skipIf(os.name == "nt", "FakeDisplay uses executable POSIX scripts")
    def test_demo_capture_through_fleet_run(self):
        shim = Path(__file__).resolve().parents[1] / "fleet-run"
        for sandbox, counts, reason in (
            ("allowed", "1 1 1", ""),
            ("allowed", "0 0 0", "no online CoreGraphics display"),
            ("denied", "1 1 1", "sandbox that denies"),
        ):
            with self.subTest(sandbox=sandbox, state=counts), tempfile.TemporaryDirectory() as temp:
                root = Path(temp)
                display = FakeDisplay(root, state=counts, wake_to=None)
                demo = root / "IRShapeDebug"
                demo.write_text("#!/bin/sh\nprintf '%s\\n' \"$@\" > capture.txt\n")
                demo.chmod(0o755)
                env = dict(PATH=os.environ["PATH"], HOME=temp, IR_LOCK_ROOT=str(root / "locks"),
                           IRREDEN_BUILD_DIR=temp, **display.env(timeout="0", sandbox=sandbox))
                run = subprocess.run([shutil.which("bash") or "bash", str(shim), demo.name,
                                      "--auto-screenshot", "10"], env=env, text=True,
                                     stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=30)
                capture = root / "capture.txt"
                if reason:
                    self.assertEqual(run.returncode, 69, run.stdout)
                    self.assertIn("RESULT=NO-DISPLAY", run.stdout)
                    self.assertIn(reason, run.stdout)
                    self.assertFalse(capture.exists())
                else:
                    self.assertEqual(run.returncode, 0, run.stdout)
                    self.assertIn("RESULT=CLEAN", run.stdout)
                    self.assertIn("display ready", run.stdout)
                    self.assertEqual(capture.read_text().splitlines(), ["--auto-screenshot", "10"])

    def test_display_validators_run_outside_the_sandbox(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp).resolve()
            text = policy.rules(root, "sonnet-reviewer")
            for pattern in (["python3", "scripts/render-verify.py"],
                            ["python3", "scripts/perf/chunk_gate_controls.py"],
                            ["python3", str(root / "scripts/perf/repeat_profile.py")],
                            ["python3", "scripts/perf/sdf_controls.py"],
                            ["python3", str(root / "scripts/perf/sdf_controls.py")],
                            ["python3", "scripts/perf/sun_depth_slab_capture.py"],
                            ["python3", str(root / "scripts/perf/sun_depth_slab_capture.py")],
                            ["python3", "scripts/package-smoke.py"],
                            ["python3", str(root / "scripts/package-smoke.py")],
                            ["bash", "scripts/perf/perf_grid_matrix.sh"],
                            ["scripts/perf/perf_grid_matrix.sh"]):
                self.assertIn(f"pattern={json.dumps(pattern)}, decision=\"allow\"", text)
            self.assertNotIn('pattern=["python3"]', text)

    def test_the_quiet_guard_flag_keeps_a_capture_tools_decision(self):
        def decisions(text, command):
            rules = re.findall(r'pattern=(\[.*?\]), decision="(\w+)"', text)
            return {decision for pattern, decision in rules
                    if command[:len(json.loads(pattern))] == json.loads(pattern)}

        repo = Path(__file__).resolve().parents[3]
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp).resolve()
            text = policy.rules(root, "worker")
            for script in ("scripts/perf/repeat_profile.py", "scripts/perf/stage_capture.py"):
                tool_help = subprocess.run(
                    [sys.executable, str(repo / script), "--help"],
                    check=True, capture_output=True, text=True, timeout=30).stdout
                self.assertIn("--quiet-guard", tool_help)
                for form in (script, str(root / script)):
                    with self.subTest(form=form):
                        plain = decisions(text, ["python3", form])
                        self.assertEqual(plain, {"allow"})
                        self.assertEqual(
                            decisions(text, ["python3", form, "--quiet-guard"]), plain)

    def test_hosted_gate_driver_gets_no_rule_in_any_role(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp).resolve()
            for role in ("worker", "merger", "sonnet-reviewer"):
                with self.subTest(role=role):
                    self.assertNotIn("ci_gate.py", policy.rules(root, role))

    @unittest.skipUnless(shutil.which("codex"), "codex CLI absent; text-level case above")
    def test_package_smoke_gets_the_display_validator_decision(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp).resolve()
            path = policy.prepare(root, "worker")
            # sun_depth_slab_capture.py takes its own gpu lease, so the bare
            # form is the supported one; an ir-acquire prefix stays sandboxed.
            for script in ("scripts/package-smoke.py", "scripts/render-verify.py",
                           "scripts/perf/sun_depth_slab_capture.py"):
                for form in (script, str(root / script)):
                    cmd = ["python3", form, "--target", "IRShapeDebug"]
                    with self.subTest(cmd=cmd):
                        result = subprocess.run(
                            ["codex", "execpolicy", "check", "--rules", str(path), "--", *cmd],
                            check=True, capture_output=True, text=True, timeout=15)
                        self.assertEqual(json.loads(result.stdout).get("decision"), "allow")

    def test_fleet_jobs_gets_only_the_display_profile_rules(self):
        # A settings entry for fleet-jobs must not become a bare prefix allow:
        # that would run every profile's child outside the sandbox.
        settings = json.dumps({"permissions": {"allow": [
            "Bash(fleet-jobs:*)", "Bash(fleet-build:*)"]}})
        with tempfile.TemporaryDirectory() as temp, \
                patch.object(policy.Path, "read_text", return_value=settings):
            root = Path(temp).resolve()
            for role in ("worker", "sonnet-reviewer", "opus-reviewer", "merger"):
                with self.subTest(role=role):
                    text = policy.rules(root, role)
                    self.assertNotIn('pattern=["fleet-jobs"]', text)
                    for profile in ("render-verify", "light-verify", "gui-verify"):
                        self.assertIn(f'pattern=["fleet-jobs", "start", "{profile}"], '
                                      'decision="allow"', text)
                    self.assertEqual(text.count('"fleet-jobs"'), len(policy.DISPLAY_PROFILES))
                    self.assertIn('pattern=["fleet-build"], decision="allow"', text)

    def test_fleet_luajit_gets_no_rule(self):
        # A settings entry for fleet-luajit must not become a prefix allow:
        # the tool execs an interpreter, so the allow would run any Lua file
        # outside the sandbox.
        settings = json.dumps({"permissions": {"allow": [
            "Bash(fleet-luajit:*)", "Bash(fleet-build:*)"]}})
        with tempfile.TemporaryDirectory() as temp, \
                patch.object(policy.Path, "read_text", return_value=settings):
            root = Path(temp).resolve()
            for role in ("worker", "sonnet-reviewer", "opus-reviewer", "merger"):
                with self.subTest(role=role):
                    text = policy.rules(root, role)
                    self.assertNotIn("fleet-luajit", text)
                    self.assertIn('pattern=["fleet-build"], decision="allow"', text)

    @unittest.skipUnless(shutil.which("codex"), "codex CLI absent; text-level case above")
    def test_fleet_jobs_profiles_keep_their_execpolicy_decisions(self):
        cases = (
            (["fleet-run", "IRShapeDebug", "--auto-screenshot", "10"], "allow"),
            (["bash", "-c", "fleet-run IRShapeDebug --auto-screenshot 10"], None),
            (["fleet-jobs", "start", "render-verify", "--", "--target", "IRShapeDebug"], "allow"),
            (["fleet-jobs", "start", "light-verify", "--", "--if-changed"], "allow"),
            (["fleet-jobs", "start", "gui-verify", "--", "IRVoxelEditor", "--no-build"], "allow"),
            (["fleet-jobs", "start", "fleet-tests", "--only", "x"], None),
            (["fleet-jobs", "start", "build", "--", "--target", "IRShapeDebug"], None),
            (["fleet-jobs", "start", "--", "python3", "-c", "print(1)"], None),
            (["fleet-jobs", "start", "git", "push"], None),
            (["fleet-jobs", "wait", "20260101T000000Z-build-abcdef"], None),
            (["python3", "-c", "print(1)"], None))
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp).resolve()
            for role in ("worker", "opus-reviewer"):
                path = policy.prepare(root, role)
                review = role == "opus-reviewer"
                for cmd, expected in cases + (
                        (["git", "commit", "-m", "x"], "forbidden" if review else "allow"),
                        (["git", "push", "origin", "HEAD:x"],
                         "forbidden" if review else "allow")):
                    with self.subTest(role=role, cmd=cmd):
                        result = subprocess.run(
                            ["codex", "execpolicy", "check", "--rules", str(path), "--", *cmd],
                            check=True, capture_output=True, text=True, timeout=15)
                        self.assertEqual(json.loads(result.stdout).get("decision"), expected)

    def test_every_role_is_forbidden_the_merge_paths(self):
        """`gh pr merge` and every spelling of the tier-0 executor are
        forbidden for every role (FLEET.md "Who merges"); the merger's
        force-with-lease carve-out does not reach them. The read-only
        fleet-merge-preview stays allowed."""
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp).resolve()
            for role in ("worker", "sonnet-reviewer", "opus-reviewer", "merger",
                         "smoke-worker"):
                with self.subTest(role=role):
                    text = policy.rules(root, role)
                    self.assertIn('pattern=["gh", "pr", "merge"], decision="forbidden"', text)
                    for form in ('["fleet-automerge"]', '["scripts/fleet/fleet-automerge"]',
                                 '["./scripts/fleet/fleet-automerge"]',
                                 json.dumps([str(root / "scripts/fleet/fleet-automerge")]),
                                 '["python3", "scripts/fleet/fleet-automerge"]',
                                 '["python3", "./scripts/fleet/fleet-automerge"]',
                                 json.dumps(["python3",
                                             str(root / "scripts/fleet/fleet-automerge")])):
                        self.assertIn(f"pattern={form}, decision=\"forbidden\"", text)
                    self.assertNotIn('pattern=["fleet-automerge"], decision="allow"', text)
                    self.assertIn('pattern=["fleet-merge-preview"], decision="allow"', text)

    @unittest.skipUnless(shutil.which("codex"), "codex CLI absent; text-level case above")
    def test_every_role_execpolicy_forbids_each_executor_spelling(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp).resolve()
            executor = "scripts/fleet/fleet-automerge"
            spellings = (["fleet-automerge", "--auto"], [executor, "--auto"],
                         ["./" + executor, "--auto"], [str(root / executor), "--auto"],
                         ["python3", executor, "--auto"], ["python3", "./" + executor, "--auto"],
                         ["python3", str(root / executor), "--auto"])
            for role in ("worker", "sonnet-reviewer", "opus-reviewer", "merger",
                         "smoke-worker"):
                path = policy.prepare(root, role)
                for cmd in spellings:
                    with self.subTest(role=role, cmd=cmd):
                        result = subprocess.run(
                            ["codex", "execpolicy", "check", "--rules", str(path), "--", *cmd],
                            check=True, capture_output=True, text=True, timeout=15)
                        self.assertEqual(json.loads(result.stdout).get("decision"), "forbidden")
                preview = ["fleet-merge-preview", "--repo", "game"]
                with self.subTest(role=role, cmd=preview):
                    result = subprocess.run(
                        ["codex", "execpolicy", "check", "--rules", str(path), "--", *preview],
                        check=True, capture_output=True, text=True, timeout=15)
                    self.assertEqual(json.loads(result.stdout).get("decision"), "allow")

    def test_every_role_emits_expressible_bash_guard_rules(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp).resolve()
            expected = (
                ["git", "commit", "--no-verify"],
                ["git", "commit", "-n"],
                ["git", "-C", str(root), "push", "origin", "master"],
                ["gh", ["pr", "issue"], "view", ["--comments", "-c"]],
            )
            for role in codex.ROLES:
                text = policy.rules(root, role)
                for pattern in expected:
                    with self.subTest(role=role, pattern=pattern):
                        self.assertIn(
                            f"pattern={json.dumps(pattern)}, decision=\"forbidden\"", text)
                self.assertNotIn(
                    'pattern=["git", "push", "-n"], decision="forbidden"', text)
                self.assertNotIn(
                    'pattern=["git", "merge", "-n"], decision="forbidden"', text)
                self.assertNotIn(
                    'pattern=["gh", "api", "-X"', text)
                self.assertNotIn(
                    'pattern=["gh", "api", "--method"', text)

    @unittest.skipUnless(shutil.which("codex"), "codex CLI absent; text-level case above")
    def test_execpolicy_classifies_expressible_bash_guard_commands(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp).resolve()
            commands = (
                ["git", "commit", "--no-verify", "-m", "x"],
                ["git", "-C", str(root), "push", "origin", "master"],
                ["gh", "api", "-X", "PUT", "repos/o/r/pulls/1/merge"],
                ["gh", "api", "--method", "POST", "repos/o/r/merges"],
                ["gh", "api", "-X", "PATCH", "repos/o/r/git/refs/heads/master"],
                ["gh", "api", "--method=DELETE",
                 "repos/o/r/branches/master/protection"],
                ["gh", "api", "-X", "put", "repos/o/r/pulls/1/merge"],
                ["gh", "api", "-X", "PATCH", "repos/o/r/issues/comments/1",
                 "-F", "body=@f"],
                ["gh", "api", "-X", "DELETE", "repos/o/r/issues/1/labels/x"],
            )
            path = policy.prepare(root, "worker")
            for cmd in commands:
                with self.subTest(cmd=cmd):
                    result = subprocess.run(
                        ["codex", "execpolicy", "check", "--rules", str(path), "--",
                         *cmd], check=True, capture_output=True, text=True, timeout=15)
                    expected = None if cmd[:2] == ["gh", "api"] else "forbidden"
                    self.assertEqual(json.loads(result.stdout).get("decision"), expected)

    def test_display_validator_list_covers_every_fleet_run_driver(self):
        repo = Path(__file__).resolve().parents[3]
        scripts = repo / "scripts"
        sources = {}
        for path in scripts.rglob("*"):
            if not path.is_file() or path.name.startswith("test_"):
                continue
            if path.is_relative_to(scripts / "fleet") or "tests" in path.relative_to(scripts).parts:
                continue
            with path.open("rb") as stream:
                first = stream.readline(256)
            if path.suffix not in (".py", ".sh") and not first.startswith(b"#!"):
                continue
            source = path.read_text(encoding="utf-8")
            if path.suffix == ".py" or (first.startswith(b"#!") and b"python" in first):
                tree = ast.parse(source)
                if ast.get_docstring(tree) is not None:
                    tree.body.pop(0)
                source = ast.unparse(tree)
            else:
                source = re.sub(r"(?m)^\s*#.*", "", source)
            sources[path.relative_to(repo).as_posix()] = source

        direct = re.compile(
            r"""(?:['"]|--\s+|(?m:^\s*(?:exec\s+)?))(?:fleet-run|ir-run|ir-perf-grid|\$(?:FLEET_RUN|\{FLEET_RUN\}))"""
            r"""(?=[\s'";]|$)|/(?:fleet-run|ir-run)['"]|"""
            r"\b(?:resolve_fleet_run|run_capture|run_rounds|settle_binaries|"
            r"MTLCreateSystemDefaultDevice|MTLCopyAllDevices)\s*\(")
        drivers = {name for name, source in sources.items() if direct.search(source)}
        # A driver may launch another script by path, including through a
        # manifest. Merely importing a parser from it does not launch anything.
        while True:
            children = {Path(name).name for name in drivers}
            parents = {name for name, source in sources.items()
                       if ("sys.executable" in source or "python3" in source
                           or "runpy." in source or not name.endswith(".py"))
                       and any(child in source for child in children)}
            if parents <= drivers:
                break
            drivers.update(parents)
        drivers -= {"scripts/verify_common.py", "scripts/perf/profile_matrix.py"}
        covered = set(policy.DISPLAY_VALIDATORS + policy.MAC_DISPLAY_VALIDATORS
                      + policy.METAL_VALIDATORS + policy.HOSTED_ONLY)
        self.assertEqual(drivers, covered)

    def test_probe_matrix_uses_the_outer_driver_policy(self):
        import fleet_codex_probes as probes

        commands = dict(probes.commands("out"))
        rules = policy.rules(Path("/work"), "worker", macos=True)
        for name, command in commands.items():
            with self.subTest(name=name):
                argv = shlex.split(command)
                allowed = any(f'pattern={json.dumps(argv[:i])}, decision="allow"' in rules
                              for i in range(1, len(argv) + 1))
                self.assertEqual(allowed, name not in {"ci_pair", "ci_gate", "math"})
        for script in (policy.DISPLAY_VALIDATORS + policy.MAC_DISPLAY_VALIDATORS
                       + policy.METAL_VALIDATORS):
            if script.startswith("scripts/perf/"):
                self.assertTrue(any(script in command for command in commands.values()), script)

    def test_probe_reports_failed_launches_and_requires_evidence(self):
        import fleet_codex_probes as probes

        self.assertEqual(probes.failure("guard", 0, "QUIET=guarded", 0), "")
        self.assertTrue(probes.failure("guard", 0, "QUIET=unguarded", 0))
        self.assertTrue(probes.failure("midi", 0, "Created MidiIn", 0))
        self.assertTrue(probes.failure("lua", 0, "[run-verdict] FAIL", 0))
        self.assertEqual(probes.failure("tests", 0, "[run-verdict] FAIL reason=scripted", 0), "")
        self.assertEqual(probes.failure("gpu", 69, "RESULT=NO-DISPLAY\nwrapped exit", 0),
                         "RESULT=NO-DISPLAY")
        with tempfile.TemporaryDirectory() as folder, patch.object(probes, "SHAPE", Path(folder)):
            capture = Path(folder) / "capture.mp4"
            capture.write_bytes(b"frame")
            self.assertEqual(probes.failure("capture", 0, "", 0), "")
            self.assertTrue(probes.failure("capture", 0, "", capture.stat().st_mtime_ns + 1))

    def test_probe_reports_a_nested_lock_timeout_instead_of_the_wrapper_exit(self):
        import fleet_codex_probes as probes

        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            child = root / "timing_controls/round-1/run-1.log"
            child.parent.mkdir(parents=True)
            timeout = "ir-acquire: timeout waiting for 13 CPU slots (600s)"
            child.write_text(timeout + "\nir-run: RESULT=LOCK-FAILED exe=IRPerfGrid exit=1\n")
            with patch.object(probes, "launch", return_value=["driver"]), \
                    patch.object(subprocess, "run", return_value=SimpleNamespace(returncode=1)):
                self.assertEqual(probes.probe("timing_controls", "driver", root), timeout)

    def test_lease_grants_name_the_child_and_only_native_metal_scripts(self):
        root = Path("/work")
        rules = policy.rules(root, "worker", macos=True)
        other_hosts = policy.rules(root, "worker", macos=False)
        self.assertNotIn('pattern=["ir-acquire"', other_hosts)
        for script in policy.MAC_DISPLAY_VALIDATORS + policy.METAL_VALIDATORS:
            self.assertNotIn(script, other_hosts)
        for script in policy.MAC_DISPLAY_VALIDATORS:
            if script.startswith("scripts/dev/"):
                for path in (script, str(root / script)):
                    for argv in ([path], ["bash", path]):
                        self.assertIn(f'pattern={json.dumps(argv)}, decision="allow"', rules)
        leases = [json.loads(line.split("pattern=")[1].split(", decision=")[0])
                  for line in rules.splitlines() if 'pattern=["ir-acquire"' in line]
        children = [["fleet-run"]] + [
            ["python3", path] for script in policy.METAL_VALIDATORS
            for path in (script, str(root / script))]
        self.assertCountEqual(leases, [
            ["ir-acquire", *flags, "--", *child]
            for flags in (["gpu"], ["benchmark"], ["--quiet-guard", "benchmark"])
            for child in children])
        for script in policy.HOSTED_ONLY:
            self.assertNotIn(script, rules)

    def test_run_classifies_only_failed_explicit_limit_events(self):
        cases = (
            ("stderr usage wall", 1, "You've hit your usage limit", (), 1,
             "usage", True),
            ("stderr 429", 1, "429 Too Many Requests", (), 1, "429", False),
            ("failed event", 1, "", ({"type": "turn.failed",
                                      "error": {"message": "quota exceeded"}},),
             1, "usage", True),
            ("generic rate limit", 1, "rate limit exceeded", (), 1, None, False),
            ("completed after error", 0, "", (
                {"type": "error", "message": "You've hit your usage limit"},
                {"type": "turn.completed"}), 1, None, False),
        )
        for name, rc, error, events, expected_rc, kind, wall in cases:
            with self.subTest(name=name), tempfile.TemporaryDirectory() as temp:
                root = Path(temp).resolve()
                worktree = root / ".claude/worktrees/pool-1"
                state = root / "state"
                quota_flag = root / "quota.flag"
                args = SimpleNamespace(prepare=False, check=False, doctor=False, role="worker",
                                       model="gpt-6-astra", effort="xhigh", mode="live",
                                       resume="", interactive=False, print_launch=False)

                def launch(*_args, **kwargs):
                    kwargs["stderr"].write(error)
                    stdout = [json.dumps(event) + "\n" for event in events]
                    return Mock(stdout=iter(stdout),
                                wait=Mock(return_value=rc), poll=Mock(return_value=rc))

                with patch.object(codex.Path, "cwd", return_value=worktree), \
                        patch.object(codex, "writable_roots", return_value=[str(worktree)]), \
                        patch.object(codex, "prepare"), patch.object(codex, "prompt"), \
                        patch.object(codex, "probe"), patch.object(codex, "probe_display"), \
                        patch.object(codex.shutil, "which", return_value="codex"), \
                        patch.object(codex.subprocess, "Popen", side_effect=launch), \
                        patch.object(codex.sys, "stderr", io.StringIO()), \
                        patch.dict(codex.os.environ, {"FLEET_STATE_DIR": str(state),
                                                      "FLEET_QUOTA_FLAG": str(quota_flag),
                                                      "FLEET_DISPATCH_TARGET": "task:engine:901"},
                                   clear=True):
                    self.assertEqual(codex.run(args), expected_rc)
                cooldown = state / "runtime-cooldown/codex.json"
                self.assertEqual(cooldown.exists(), kind is not None)
                self.assertEqual(quota_flag.exists(), kind is not None)
                if kind is not None:
                    self.assertEqual(json.loads(cooldown.read_text())["kind"], kind)
                self.assertEqual((state / "codex-usage-wall.json").exists(), wall)

    def test_write_roots_cover_claim_lifecycle_without_main_source(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp).resolve()
            worktree = root / "repo/.claude/worktrees/pool-1"
            common = root / "repo/.git"
            gitdir = common / "worktrees/pool-1"
            # `git rev-parse --absolute-git-dir --git-common-dir` prints one path
            # per line; the linked worktree's own gitdir comes first.
            rev_parse = Mock(stdout=f"{gitdir}\n{common}\n")
            with patch.object(codex.Path, "home", return_value=root), \
                    patch.object(codex.subprocess, "run", return_value=rev_parse), \
                    patch.dict(codex.os.environ, {}, clear=True):
                roots = codex.writable_roots(worktree, root / ".fleet/state")
            fleet_dirs = ("state", "sessions", "reservations", "claims", "molecules", "locks",
                          "feedback", "plans", "logs", "alerts", "heartbeats",
                          "iteration-summaries", "amend-snapshots", "orphans", "handoff")
            expected = [worktree, gitdir, common, root / ".cache/gh", root / ".cache/irreden"]
            expected.extend(root / ".fleet" / name for name in fleet_dirs)
            self.assertCountEqual(roots, list(map(str, expected)))

    def test_write_roots_put_gh_cache_under_xdg_cache_home(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp).resolve()
            worktree = root / "repo/.claude/worktrees/pool-1"
            common = root / "repo/.git"
            rev_parse = Mock(stdout=f"{common / 'worktrees/pool-1'}\n{common}\n")
            xdg = root / "xdg"
            with patch.object(codex.Path, "home", return_value=root), \
                    patch.object(codex.subprocess, "run", return_value=rev_parse), \
                    patch.dict(codex.os.environ, {"XDG_CACHE_HOME": str(xdg)}, clear=True):
                roots = codex.writable_roots(worktree, root / ".fleet/state")
            self.assertIn(str(xdg / "gh"), roots)
            self.assertNotIn(str(root / ".cache" / "gh"), roots)

    def test_wrapper_help(self):
        wrapper = Path(__file__).resolve().parents[1] / "fleet-codex"
        # Windows' CreateProcess searches System32 (the legacy WSL bash.exe stub,
        # a different filesystem namespace) before PATH, so a bare "bash" can
        # resolve to the wrong interpreter regardless of PATH order; shutil.which
        # walks PATH itself and finds the real MSYS2/Git-Bash.
        bash = shutil.which("bash") or "bash"
        result = subprocess.run([bash, str(wrapper), "--help"], capture_output=True,
                                text=True, timeout=15)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("--check", result.stdout)

    def test_policy_preserves_manual_edits_and_changes_role(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp).resolve()
            path = policy.prepare(root, "worker")
            self.assertNotIn('pattern=["python3"]', path.read_text())
            policy.prepare(root, "opus-reviewer")
            self.assertIn('pattern=["fleet-pr-amend-push"], decision="forbidden"',
                          path.read_text())
            path.write_text(path.read_text() + "# my custom edit\n")
            with self.assertRaisesRegex(ValueError, "hand-authored"):
                policy.prepare(root, "worker")
            self.assertTrue(path.read_text().endswith("# my custom edit\n"))

    def test_policy_regenerates_after_upstream_rule_shape_changes(self):
        # A settings.json allow-list change alters rules() output for every
        # role at once; that must not read as hand-authored.
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp).resolve()
            path = policy.prepare(root, "worker")
            stale = path.read_text() + (
                'prefix_rule(pattern=["fleet-retired-tool"], decision="allow")\n')
            path.write_text(stale)
            policy.prepare(root, "worker")  # must not raise "hand-authored"
            self.assertNotIn("fleet-retired-tool", path.read_text())

    def test_architect_waits_for_human(self):
        self.assertIn("Wait for the human",
                      codex.prompt("opus-architect", "live", "", "gpt-6.3-astra", "medium"))

    def test_posix_path_spells_a_drive_without_a_colon(self):
        self.assertEqual(codex.posix_path("C:/repo/engine/tools/bin"), "/c/repo/engine/tools/bin")
        self.assertEqual(codex.posix_path("/repo/scripts/fleet"), "/repo/scripts/fleet")

    def hook_path(self, command):
        assignments = [word for word in shlex.split(command) if word.startswith("PATH=")]
        self.assertEqual(len(assignments), 1)
        return assignments[0].removeprefix("PATH=").split(":")

    def test_windows_hook_path_keeps_a_python_directory_with_spaces(self):
        windows = SimpleNamespace(name="nt", environ={})
        with patch.object(codex, "os", windows), \
                patch.object(codex.sys, "executable", "C:/Program Files/Python/python3.exe"):
            command = codex.quiet_hook_command()
        self.assertEqual(self.hook_path(command), [
            codex.posix_path(codex.ROOT / "engine/tools/bin"),
            codex.posix_path(codex.ROOT / "scripts/fleet"),
            "/c/Program Files/Python", "/usr/bin", "/bin"])

    def test_quiet_wait_guidance_on_launch_and_resume(self):
        task = codex.prompt("worker", "live", "task:engine:123", "gpt-6.3-astra", "medium")
        env = {"IR_QUIET_OWNER": "pool-1", "IR_LOCK_ROOT": "/locks"}
        for resume, flags in (("", ["-C", "/work"]), ("abc", ["resume", "abc"])):
            with self.subTest(resume=resume), patch.dict(codex.os.environ, env, clear=True):
                args = codex.command("gpt-6.3-astra", "medium", "/work", ["/work"], task, resume)
                self.assertIn("--dangerously-bypass-hook-trust", args)
                self.assertEqual(args[-3:-1], flags)
                self.assertTrue(args[-1].startswith(task))
                guidance = args[-1][len(task):]
                self.assertIn("Script running", guidance)
                self.assertIn("quiet window", guidance)
                self.assertIn("waiting on the same call", guidance)
                self.assertIn("was not run", guidance)
                self.assertIn("issue it again", guidance)

    def test_launch_and_resume_flags(self):
        env = {"IR_QUIET_OWNER": "pool 1", "IR_LOCK_ROOT": "/locks with spaces"}
        with patch.dict(codex.os.environ, env, clear=True), patch.object(
                codex, "QUIET_WAIT_GUIDANCE", "", create=True):
            fresh = codex.command("gpt-6-astra", "xhigh", "/work",
                                  ["/work", "/state"], "task")
            resumed = codex.command("gpt-6-astra", "xhigh", "/work",
                                    ["/work"], "task", "abc")
        self.assertEqual(fresh[:2], ["codex", "exec"])
        self.assertEqual(resumed[-3:], ["resume", "abc", "task"])
        self.assertNotIn("-C", resumed)
        for args, roots in ((fresh, ["/work", "/state"]), (resumed, ["/work"])):
            overrides = [args[i + 1] for i, flag in enumerate(args) if flag == "-c"]
            config = tomllib.loads("\n".join(overrides))
            self.assertEqual(config["approval_policy"], "never")
            self.assertEqual(config["sandbox_mode"], "workspace-write")
            self.assertEqual(config["sandbox_workspace_write"],
                             {"network_access": True, "writable_roots": roots})
            self.assertNotIn("--dangerously-bypass-approvals-and-sandbox", args)
            self.assertEqual(args.count("--dangerously-bypass-hook-trust"), 1)
            group = config["hooks"]["PreToolUse"][0]
            self.assertNotIn("matcher", group)
            hook = group["hooks"][0]
            self.assertEqual(hook["type"], "command")
            self.assertEqual(hook["timeout"], 600)
            self.assertNotIn("timeoutSec", hook)
            bound = int(hook["command"].split(" --park-seconds ")[1])
            self.assertLessEqual(bound, hook["timeout"] - 60)
            self.assertIn("IR_QUIET_OWNER='pool 1'", hook["command"])
            self.assertIn("IR_LOCK_ROOT='/locks with spaces'", hook["command"])
            hook_path = self.hook_path(hook["command"])
            self.assertEqual(hook_path[:2], [
                codex.posix_path(codex.ROOT / "engine/tools/bin"),
                codex.posix_path(codex.ROOT / "scripts/fleet")])
            self.assertEqual(hook_path[-2:], ["/usr/bin", "/bin"])
            self.assertTrue(all(entry.startswith("/") for entry in hook_path), hook_path)
            self.assertIn(str(codex.ROOT / "scripts/fleet/fleet-quiet-wait"),
                          hook["command"])

    @unittest.skipIf(os.name == "nt", "native Windows does not register runtimes")
    def test_quiet_helper_records_the_registered_runtime(self):
        with tempfile.TemporaryDirectory() as temp, patch.dict(
                os.environ, IR_LOCK_ROOT=temp, IR_QUIET_OWNER="pane"):
            helper = codex.ROOT / "engine/tools/lib/quiet_window.py"
            subprocess.run([sys.executable, str(helper), "lease-create", "pane",
                            "--pid", str(os.getpid())], check=True)
            codex.register_quiet_runtime(os.getpid())
            lease = Path(temp) / "quiet/leases/pane"
            row = json.loads((lease / "runtime.json").read_text())
            self.assertEqual(row["pid"], os.getpid())
            self.assertEqual(row["lease"], json.loads((lease / "lease.json").read_text())["id"])

    def test_launch_names_the_codex_process_to_its_quiet_lease(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp).resolve()
            worktree = root / ".claude/worktrees/pool-1"
            args = SimpleNamespace(prepare=False, check=False, doctor=False,
                                   role="epic-steward", model="gpt-6.3-astra",
                                   effort="medium", mode="live",
                                   resume="", interactive=False, print_launch=False)
            order = []

            def output():
                order.append("read")
                yield '{"type":"turn.completed"}\n'

            def launch(*_args, **_kwargs):
                order.append("launch")
                return Mock(pid=4242, stdout=output(),
                            wait=Mock(return_value=0), poll=Mock(return_value=0))

            def register(*_args, **_kwargs):
                order.append("register")
                return Mock(returncode=0)

            def launched(env):
                del order[:]
                with patch.object(codex.Path, "cwd", return_value=worktree), \
                        patch.object(codex, "writable_roots", return_value=[str(worktree)]), \
                        patch.object(codex, "prepare"), patch.object(codex, "probe"), \
                        patch.object(codex, "prompt", return_value="batch prompt"), \
                        patch.object(codex.shutil, "which", return_value="codex"), \
                        patch.object(codex.subprocess, "Popen", side_effect=launch), \
                        patch.object(codex.subprocess, "run", side_effect=register) as run, \
                        patch.dict(codex.os.environ,
                                   dict(env, FLEET_STATE_DIR=str(root / "state")), clear=True):
                    self.assertEqual(codex.run(args), 0)
                return run

            run = launched({"IR_QUIET_OWNER": "pool 1", "IR_LOCK_ROOT": str(root / "locks")})
            self.assertEqual(order, ["launch", "register", "read"])
            argv = run.call_args.args[0]
            self.assertEqual(argv[1:], [str(codex.ROOT / "engine/tools/lib/quiet_window.py"),
                                        "lease-runtime", "pool 1", "--pid", "4242"])
            self.assertTrue((codex.ROOT / "engine/tools/lib/quiet_window.py").is_file())
            for env in ({}, {"IR_QUIET_OWNER": "pool 1"}, {"IR_LOCK_ROOT": str(root / "locks")}):
                self.assertEqual(launched(env).call_count, 0, env)

            def refused(*_args, **_kwargs):
                raise OSError("no interpreter")

            with patch.object(codex.subprocess, "run", side_effect=refused), \
                    patch.dict(codex.os.environ,
                               {"IR_QUIET_OWNER": "pool 1", "IR_LOCK_ROOT": "/locks"},
                               clear=True):
                codex.register_quiet_runtime(4242)

    def test_quiet_hook_is_absent_without_owner_or_for_interactive_launch(self):
        with patch.dict(codex.os.environ, {}, clear=True):
            ownerless = codex.command("gpt-6-astra", "xhigh", "/work", ["/work"], "task")
        with patch.dict(codex.os.environ,
                        {"IR_QUIET_OWNER": "pool-1", "IR_LOCK_ROOT": "/locks"},
                        clear=True):
            interactive = codex.command("gpt-6-astra", "xhigh", "/work",
                                        ["/work"], "task", interactive=True)
        for args in (ownerless, interactive):
            self.assertEqual(args[-1], "task")
            self.assertNotIn("--dangerously-bypass-hook-trust", args)
            self.assertFalse(any(value.startswith("hooks.PreToolUse=") for value in args))

    def test_run_vets_worktree_codex_configuration_before_trusting_hooks(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp).resolve()
            worktree = root / ".claude/worktrees/pool-1"
            rules = worktree / ".codex/rules"
            rules.mkdir(parents=True)
            (rules / "fleet.rules").write_text("generated\n")
            args = SimpleNamespace(prepare=False, check=False, doctor=False, role="worker",
                                   model="gpt-6-astra", effort="xhigh", mode="live",
                                   resume="", interactive=False, print_launch=True)
            env = {"FLEET_STATE_DIR": str(root / "state"),
                   "FLEET_DISPATCH_TARGET": "task:engine:901",
                   "IR_QUIET_OWNER": "pool-1", "IR_LOCK_ROOT": str(root / "locks")}

            def printed_launch():
                stdout = io.StringIO()
                stderr = io.StringIO()
                with patch.object(codex.Path, "cwd", return_value=worktree), \
                        patch.object(codex, "writable_roots", return_value=[str(worktree)]), \
                        patch.object(codex, "prompt", return_value="task"), \
                        patch.object(codex.sys, "stdout", stdout), \
                        patch.object(codex.sys, "stderr", stderr), \
                        patch.dict(codex.os.environ, env, clear=True):
                    self.assertEqual(codex.run(args), 0)
                return json.loads(stdout.getvalue()), stderr.getvalue()

            clean, clean_stderr = printed_launch()
            self.assertEqual(codex.unexpected_codex_paths(worktree), [])
            self.assertIn("--dangerously-bypass-hook-trust", clean)
            self.assertEqual(clean_stderr, "")

            unexpected = worktree / ".codex/hooks.json"
            unexpected.write_text("{}\n")
            guarded, guarded_stderr = printed_launch()
            self.assertEqual(guarded[-1], "task")
            self.assertEqual(codex.unexpected_codex_paths(worktree), [unexpected])
            self.assertNotIn("--dangerously-bypass-hook-trust", guarded)
            self.assertFalse(any(value.startswith("hooks.PreToolUse=") for value in guarded))
            self.assertIn(str(unexpected), guarded_stderr)

    def test_repository_does_not_track_codex_hook_configuration(self):
        repo = Path(__file__).resolve().parents[3]
        if not (repo / ".git").exists():
            self.skipTest("tracked-file guard requires a Git checkout")
        result = subprocess.run(["git", "-C", str(repo), "ls-files", ".codex"],
                                check=True, capture_output=True, text=True, timeout=10)
        self.assertEqual(result.stdout.splitlines(), [])

    def test_interactive_resume_waits_for_human(self):
        args = codex.command("gpt-6-astra", "xhigh", "/work", ["/work"], "task", "abc", True)
        self.assertEqual(args[-2:], ["resume", "abc"])
        self.assertNotIn("task", args)
        self.assertNotIn("--json", args)

    def test_events_capture_thread_usage_and_quota_separately(self):
        with tempfile.TemporaryDirectory() as temp:
            state = Path(temp)
            sidecar = state / "worker.json"
            sidecar.write_text('{"target":"task:engine:17","role":"worker"}')
            self.assertFalse(codex.observe({"type": "thread.started", "thread_id": "abc-123"},
                                           sidecar, state, "gpt-6-astra"))
            data = json.loads(sidecar.read_text())
            self.assertEqual(data["session_id"], "abc-123")
            self.assertEqual(data["target"], "task:engine:17")
            codex.observe({"type": "turn.completed", "usage": {"input_tokens": 10}},
                          sidecar, state, "gpt-6-astra")
            self.assertTrue((state / "codex-usage/worker.json").is_file())
            self.assertFalse((state / "runtime-cooldown/codex.json").exists())
            event = {"type": "turn.failed", "error": {"message": "quota exceeded"}}
            self.assertTrue(codex.observe(event,
                                         sidecar, state, "gpt-6-astra"))
            # Classification happens after the stream ends, so an error event
            # followed by turn.completed cannot close the provider.
            self.assertFalse((state / "runtime-cooldown/codex.json").exists())

    def test_unknown_effort_and_role_rejected(self):
        with self.assertRaises(ValueError):
            codex.command("gpt-6-astra", "ultra", "/work", [], "task")
        with self.assertRaises(ValueError):
            codex.prompt("../../bad", "live", "task:engine:1", "gpt-6.3-astra", "medium")


if __name__ == "__main__":
    unittest.main()
