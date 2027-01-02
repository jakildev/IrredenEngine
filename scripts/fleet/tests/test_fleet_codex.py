"""Codex transport tests use synthetic events and never launch a paid model.

No case writes the fleet user's own shim home: a case that computes it fails
before anything is written.
"""

import ast
import contextlib
import ctypes
import errno
import io
import json
import os
import re
import shlex
import shutil
import stat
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
import fleet_codex_host as host
import fleet_codex_models as models
import fleet_codex_policy as policy
import fleet_codex_probes as probes
import fleet_codex_usage as usage
from fake_display import FakeDisplay

BASH = "C:/msys64/usr/bin/bash.exe"
# No drive letter: PATH is split at the host's own separator.
SHIMS = "/fleet home/codex-shims/0123456789abcdef"
REAL_SHIM_HOME = Path(os.path.expanduser("~")) / host.SHIM_HOME


def setUpModule():
    real = host.shim_directory

    def guarded(bash, root=host.ROOT, environ=None):
        directory = real(bash, root, environ)
        if directory.parent == REAL_SHIM_HOME:
            raise AssertionError(f"a case reached the fleet user's own shim home: {directory}")
        return directory

    guard = patch.object(host, "shim_directory", guarded)
    guard.start()
    unittest.addModuleCleanup(guard.stop)


def launch_host(windows=False, codex_cli="codex"):
    """Pin what codex.run reads from the host, so a case is the same on every OS.

    No shim is written and no Bash is looked up: the launch environment is a
    copy which, on a host pinned to Windows, leads PATH with SHIMS.
    """
    def launch_environment(environ):
        env = dict(environ)
        if windows:
            env["PATH"] = SHIMS + os.pathsep + env.get("PATH", "")
        return env

    stack = contextlib.ExitStack()
    stack.enter_context(patch.object(codex, "is_windows", return_value=windows))
    stack.enter_context(patch.object(codex, "require_codex", return_value=codex_cli))
    stack.enter_context(patch.object(codex, "check_cli",
                                     side_effect=lambda executable, _roots: executable))
    stack.enter_context(patch.object(codex, "launch_environment",
                                     side_effect=launch_environment))
    stack.enter_context(patch.object(codex, "resolve_bash", return_value=BASH))
    stack.enter_context(patch.object(host, "resolve_bash", return_value=BASH))
    return stack


def path_with_bash(shims, folder):
    """A launch PATH: <shims> first and, behind it, a Bash in <folder>."""
    folder.mkdir(parents=True, exist_ok=True)
    # Both spellings, so the lookup finds one whatever the host's rules.
    for name in ("bash", "bash.exe"):
        (folder / name).write_bytes(b"")
        (folder / name).chmod(0o755)
    return os.pathsep.join([str(shims), str(folder)])


def set_access_list(path, entries):
    """Give the Windows <path> exactly the access <entries> grant, written as
    SDDL, and nothing it would inherit."""
    advapi = ctypes.WinDLL("advapi32", use_last_error=True)
    parse = advapi.ConvertStringSecurityDescriptorToSecurityDescriptorW
    parse.argtypes = (ctypes.c_wchar_p, ctypes.c_uint32, ctypes.POINTER(ctypes.c_void_p),
                      ctypes.c_void_p)
    list_of = advapi.GetSecurityDescriptorDacl
    list_of.argtypes = (ctypes.c_void_p, ctypes.POINTER(ctypes.c_int),
                        ctypes.POINTER(ctypes.c_void_p), ctypes.POINTER(ctypes.c_int))
    write = advapi.SetNamedSecurityInfoW
    write.restype = ctypes.c_uint32
    write.argtypes = (ctypes.c_wchar_p, ctypes.c_int, ctypes.c_uint32, ctypes.c_void_p,
                      ctypes.c_void_p, ctypes.c_void_p, ctypes.c_void_p)
    descriptor, access = ctypes.c_void_p(), ctypes.c_void_p()
    present, defaulted = ctypes.c_int(), ctypes.c_int()
    if not parse("D:P" + entries, 1, ctypes.byref(descriptor), None):
        raise ctypes.WinError(ctypes.get_last_error())
    try:
        if not list_of(descriptor, ctypes.byref(present), ctypes.byref(access),
                       ctypes.byref(defaulted)):
            raise ctypes.WinError(ctypes.get_last_error())
        file_object, the_list_uninherited = 1, 0x4 | 0x80000000
        status = write(str(path), file_object, the_list_uninherited, None, None, access, None)
        if status:
            raise ctypes.WinError(status)
    finally:
        ctypes.WinDLL("kernel32").LocalFree(descriptor)


@contextlib.contextmanager
def access_list(path, entries):
    """The Windows <path> under exactly <entries> for the block; it inherits
    again afterwards. <path> keeps its owner's right to rewrite the list."""
    set_access_list(path, entries)
    try:
        yield
    finally:
        subprocess.run(["icacls", str(path), "/reset"], check=True, capture_output=True,
                       timeout=30)


@contextlib.contextmanager
def held_without_sharing(path):
    """A handle on the Windows <path> that shares it with no other opener."""
    kernel = ctypes.WinDLL("kernel32", use_last_error=True)
    kernel.CreateFileW.restype = ctypes.c_void_p
    kernel.CreateFileW.argtypes = (
        ctypes.c_wchar_p, ctypes.c_uint32, ctypes.c_uint32, ctypes.c_void_p, ctypes.c_uint32,
        ctypes.c_uint32, ctypes.c_void_p)
    kernel.CloseHandle.argtypes = (ctypes.c_void_p,)
    read, share_nothing, existing = 0x80000000, 0, 3
    handle = kernel.CreateFileW(str(path), read, share_nothing, None, existing, 0, None)
    if handle in (None, ctypes.c_void_p(-1).value):
        raise ctypes.WinError(ctypes.get_last_error())
    try:
        yield
    finally:
        kernel.CloseHandle(handle)


def parsed_rules(text):
    """[(pattern, decision)] for every rule of a generated policy."""
    parsed = []
    for line in text.splitlines()[1:]:
        match = re.fullmatch(r'prefix_rule\(pattern=(\[.*\]), decision="([a-z]+)"\)', line)
        if not match:
            raise AssertionError(f"not a rule line: {line!r}")
        parsed.append((json.loads(match[1]), match[2]))
    return parsed


def decision(parsed, command):
    """What the rule text decides for <command>.

    A rule applies when each element of its pattern, one token or a list of
    alternatives, matches the command's token at that position. Forbidden
    beats allow; None means no rule applies and the command stays sandboxed.
    """
    found = {verdict for pattern, verdict in parsed
             if len(pattern) <= len(command)
             and all(token in element if isinstance(element, list) else token == element
                     for element, token in zip(pattern, command))}
    return "forbidden" if "forbidden" in found else "allow" if found else None


def worktree_files(pattern, root):
    """The path, relative to the worktree, of each pattern element that spells
    a file of the worktree <root>: a relative path with a directory part, or
    an absolute path below <root>."""
    named = []
    for element in pattern:
        for token in element if isinstance(element, list) else [element]:
            path = Path(token)
            if root in path.parents:
                named.append(path.relative_to(root).as_posix())
            elif not path.anchor and not token.startswith("-") and len(path.parts) > 1:
                named.append(path.as_posix())
    return named


# (macos, windows): the three hosts a policy is generated for.
HOSTS = {"windows": (False, True), "macos": (True, False), "neither": (False, False)}


class Transport(unittest.TestCase):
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
                with launch_host(), patch.dict(codex.os.environ, env, clear=True), \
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
                    launch_host(), \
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
        # The roots are real directories: the probe creates each one it is given.
        with tempfile.TemporaryDirectory() as temp:
            work = Path(temp) / "work"
            roots = [str(work), str(Path(temp) / "git with spaces")]
            with patch.object(doctor.subprocess, "run",
                              return_value=Mock(stdout='[{"ok":true}]', returncode=0)) as run:
                doctor.probe(work, roots, "checked-codex")
            argv = run.call_args.args[0]
            self.assertEqual(argv[:2], ["checked-codex", "sandbox"])
            self.assertEqual(run.call_args.kwargs["cwd"], work)
            self.assertIn("sandbox_workspace_write.writable_roots=" + json.dumps(roots), argv)
            for result in (Mock(stdout="", stderr="sandbox unavailable", returncode=71),
                           Mock(stdout='[{"ok":false,"reason":"permission denied"}]',
                                returncode=1)):
                with patch.object(doctor.subprocess, "run", return_value=result):
                    with self.assertRaises(ValueError):
                        doctor.probe(work, [str(work)], "codex")

    def test_probe_creates_a_missing_root_before_the_sandbox_runs(self):
        with tempfile.TemporaryDirectory() as temp:
            present = Path(temp) / "present"
            present.mkdir()
            (present / "keep").write_text("kept")
            missing = Path(temp) / "state/nested/root"
            existed = []

            def sandbox(argv, **_kwargs):
                existed.append(missing.is_dir())
                return Mock(stdout='[{"ok":true},{"ok":true}]', returncode=0)

            with patch.object(doctor.subprocess, "run", side_effect=sandbox):
                checks = doctor.probe(Path(temp), [str(present), str(missing)], "codex")
            self.assertEqual(existed, [True])
            self.assertEqual(checks, [{"ok": True}, {"ok": True}])
            self.assertEqual((present / "keep").read_text(), "kept")

    # What a sound host hands the shell probe: nothing inside a writable root.
    PROTECTED = {"files": ["/fleet home/shims/fleet-help.ps1",
                           "/checkout/scripts/fleet/fleet-codex-shim-exec",
                           "/app/build/codex.exe"],
                 "folders": ["/fleet home/shims", "/checkout/scripts/fleet",
                             "/checkout/engine/tools/bin", "/app/build"],
                 "parents": ["/fleet home"]}
    INDEX = b"fleet-help\r\n  fleet-build  build a target\r\n"

    @staticmethod
    def probe_answer(allowed=(), undecided=(), refused=12, protected=PROTECTED, **judged):
        """What the protection probe prints. On a sound host: every right
        refused, and every file and folder of <protected> asked about."""
        counts = {"files": len(protected["files"]),
                  "folders": len({*protected["folders"], *protected["parents"]})}
        return json.dumps({**counts, **judged, "allowed": list(allowed),
                           "undecided": list(undecided), "refused": refused})

    def shell_probe(self, shell=(0, INDEX, b""), protect=None, roots=None, protected=None):
        """(what probe_shell returns or raises, the sandbox calls it made).

        <protect> is the protection probe's (exit, stdout, stderr), a sound
        host's by default, and <shell> the PowerShell run's; neither is
        started for real.
        """
        protected = protected or self.PROTECTED
        protect = protect or (0, self.probe_answer(protected=protected), "")
        answers = [Mock(returncode=protect[0], stdout=protect[1], stderr=protect[2]),
                   Mock(returncode=shell[0], stdout=shell[1], stderr=shell[2])]
        with patch.object(doctor.subprocess, "run", side_effect=answers) as run:
            try:
                outcome = doctor.probe_shell(Path("/work"), roots or ["/work", "/state dir"],
                                             {"PATH": "shims-first"}, protected,
                                             "C:/app/codex.exe")
            except ValueError as exc:
                outcome = exc
        return outcome, run.call_args_list

    def test_shell_probe_runs_one_fleet_tool_through_powershell_in_the_sandbox(self):
        outcome, calls = self.shell_probe()
        self.assertEqual(outcome, {"tool": "fleet-help", "ok": True,
                                   "protected": self.PROTECTED["folders"],
                                   "files_judged": 3, "folders_judged": 5,
                                   "rights_refused": 12})
        sandbox = ["C:/app/codex.exe", "sandbox",
                   "-c", 'sandbox_mode="workspace-write"',
                   "-c", "sandbox_workspace_write.network_access=true",
                   "-c", 'sandbox_workspace_write.writable_roots=["/work", "/state dir"]', "--"]
        self.assertEqual([call.args[0] for call in calls], [
            [*sandbox, sys.executable, "-c", doctor.PROTECTED_PROBE],
            [*sandbox, "powershell.exe", "-Command", "fleet-help"]])
        # The paths go in on standard input: no command line grows with them.
        self.assertEqual(calls[0].kwargs["input"], doctor.protected_listing(self.PROTECTED))
        self.assertNotIn("input", calls[1].kwargs)
        for call in calls:
            self.assertEqual(call.kwargs["cwd"], Path("/work"))
            self.assertEqual(call.kwargs["env"], {"PATH": "shims-first"})
            self.assertTrue(call.kwargs["timeout"])
        outcome, _calls = self.shell_probe(shell=(0, b"\xff\xfe fleet-build\n", b""))
        self.assertEqual(outcome["ok"], True)

    def test_shell_probe_rejects_a_failure_and_a_success_that_printed_no_tool(self):
        for name, result, detail in (
                ("non-zero exit", (1, b"", b"running scripts is disabled on this system"),
                 r"\(exit 1\): running scripts is disabled"),
                ("non-zero exit with the index", (1, b"fleet-build\n", b""),
                 r"\(exit 1\): fleet-build"),
                ("nothing started", (0, b"", b""), r"\(exit 0\): no output"),
                ("another program answered", (0, b"usage: help [topic]\n", b""),
                 r"\(exit 0\): usage: help")):
            with self.subTest(name):
                outcome, calls = self.shell_probe(shell=result)
                self.assertIsInstance(outcome, ValueError)
                self.assertRegex(str(outcome), "PowerShell could not run fleet-help in the "
                                               "Codex sandbox " + detail)
                self.assertEqual(len(calls), 2)

    def test_shell_probe_refuses_a_protected_path_in_a_writable_root_before_any_run(self):
        with tempfile.TemporaryDirectory() as temp:
            base = Path(temp).resolve()
            writable, outside = base / "writable", base / "outside"
            (writable / "state").mkdir(parents=True)
            sound = {"files": [str(outside / "shims/fleet-help.ps1")],
                     "folders": [str(outside / "shims")], "parents": [str(outside)]}
            roots = [str(base / "other root"), str(writable)]
            for key in sound:
                for name, path in (("below the root", writable / "state/codex-shims"),
                                   ("the root itself", writable)):
                    with self.subTest(key=key, path=name):
                        protected = dict(sound, **{key: [*sound[key], str(path)]})
                        outcome, calls = self.shell_probe(roots=roots, protected=protected)
                        self.assertIsInstance(outcome, ValueError)
                        self.assertEqual(
                            str(outcome), f"{path} runs as the fleet user and is inside "
                                          f"the sandbox-writable root {writable}")
                        self.assertEqual(calls, [])
            # A neighbour whose name only starts like the root's is outside it.
            neighbour = dict(sound, folders=[str(base / "writable-2")])
            outcome, calls = self.shell_probe(roots=roots, protected=neighbour)
            self.assertEqual((outcome["ok"], len(calls)), (True, 2))

    @unittest.skipUnless(os.name == "nt", "a Windows path names one folder in either case")
    def test_shell_probe_finds_a_writable_root_in_another_case_or_separator(self):
        with tempfile.TemporaryDirectory() as temp:
            writable = Path(temp).resolve() / "Writable Root"
            writable.mkdir()
            protected = dict(self.PROTECTED, folders=[str(writable / "shims")])
            for roots in ([str(writable).swapcase()], [str(writable).replace("/", "\\")]):
                with self.subTest(roots=roots):
                    outcome, calls = self.shell_probe(roots=roots, protected=protected)
                    self.assertIsInstance(outcome, ValueError)
                    self.assertIn("is inside the sandbox-writable root", str(outcome))
                    self.assertEqual(calls, [])

    def test_shell_probe_refuses_a_host_whose_sandbox_can_change_what_runs(self):
        stop = "the Codex sandbox can change what runs as the fleet user: "
        answer = self.probe_answer
        for name, protect, message in (
                ("one right", (0, answer(["add a file to C:/fleet/shims"]), ""),
                 stop + "add a file to C:/fleet/shims"),
                ("two rights",
                 (0, answer(["take ownership of C:/f/fleet-help.ps1", "delete or rename C:/f"]),
                  ""),
                 stop + "take ownership of C:/f/fleet-help.ps1; delete or rename C:/f"),
                ("a right and a failed exit", (1, answer(["add a file to C:/fleet/shims"]), "x"),
                 stop + "add a file to C:/fleet/shims"),
                ("a right beside an undecided check",
                 (0, answer(["write C:/f/a"], ["C:/f/b (Windows status 0xC0000043)"]), ""),
                 stop + "write C:/f/a"),
                ("a failed exit alone", (1, answer(), "sandbox setup failed"),
                 stop + "sandbox setup failed"),
                ("no answer", (0, "", "sandbox unavailable"),
                 "Codex sandbox protection probe could not run: sandbox unavailable"),
                ("an answer that is not JSON", (0, "Traceback (most recent call last):", "boom"),
                 "Codex sandbox protection probe could not run: boom"),
                ("a bare list, which names no refusals", (0, "[]", "old probe"),
                 "Codex sandbox protection probe could not run: old probe"),
                ("an answer with a part missing", (0, '{"allowed": [], "refused": 3}', "short"),
                 "Codex sandbox protection probe could not run: short"),
                ("an answer that counts nothing it asked about",
                 (0, '{"allowed": [], "undecided": [], "refused": 12}', "uncounted"),
                 "Codex sandbox protection probe could not run: uncounted")):
            with self.subTest(name):
                outcome, calls = self.shell_probe(protect=protect)
                self.assertIsInstance(outcome, ValueError)
                self.assertEqual(str(outcome), message)
                # PowerShell is not started on a host that failed the check.
                self.assertEqual(len(calls), 1)

    def test_shell_probe_takes_only_a_refusal_for_protection(self):
        undecided = ("the Codex sandbox was not refused everything that changes what runs as "
                     "the fleet user; Windows did not decide: ")
        answer = self.probe_answer
        for name, protect, message in (
                ("a file another process holds",
                 (0, answer(undecided=["C:/f/fleet-help (Windows status 0xC0000043)"]), ""),
                 undecided + "C:/f/fleet-help (Windows status 0xC0000043)"),
                ("a path that is gone, beside refusals",
                 (0, answer(undecided=["C:/f/a (Windows status 0xC0000034)",
                                       "C:/f (Windows status 0xC0000034)"], refused=40), ""),
                 undecided + "C:/f/a (Windows status 0xC0000034); "
                             "C:/f (Windows status 0xC0000034)"),
                ("nothing asked", (0, answer(refused=0), ""),
                 "Codex sandbox protection probe checked nothing")):
            with self.subTest(name):
                outcome, calls = self.shell_probe(protect=protect)
                self.assertIsInstance(outcome, ValueError)
                self.assertEqual(str(outcome), message)
                self.assertEqual(len(calls), 1)

    def test_shell_probe_refuses_an_answer_that_judged_fewer_paths_than_it_listed(self):
        answer = self.probe_answer
        for name, judged, message in (
                ("one file short", {"files": 2}, "judged 2 of 3 files and 5 of 5 folders"),
                ("one folder short", {"folders": 4}, "judged 3 of 3 files and 4 of 5 folders"),
                ("no path judged, and a refusal counted", {"files": 0, "folders": 0},
                 "judged 0 of 3 files and 0 of 5 folders")):
            with self.subTest(name):
                outcome, calls = self.shell_probe(protect=(0, answer(**judged), ""))
                self.assertIsInstance(outcome, ValueError)
                self.assertEqual(str(outcome), "Codex sandbox protection probe " + message)
                self.assertEqual(len(calls), 1)
        # A folder the launcher names twice is one folder to judge.
        twice = dict(self.PROTECTED,
                     parents=[*self.PROTECTED["parents"], self.PROTECTED["folders"][0]])
        outcome, calls = self.shell_probe(protect=(0, answer(), ""), protected=twice)
        self.assertEqual((outcome["files_judged"], outcome["folders_judged"], len(calls)),
                         (3, 5, 2))

    def test_shell_probe_names_the_first_findings_of_an_open_host(self):
        rights = [f"write C:/f/tool-{index}" for index in range(doctor.REPORTED_FINDINGS + 30)]
        outcome, _calls = self.shell_probe(protect=(0, self.probe_answer(rights), ""))
        self.assertEqual(
            str(outcome), "the Codex sandbox can change what runs as the fleet user: "
            + "; ".join(rights[:doctor.REPORTED_FINDINGS]) + "; and 30 more")
        outcome, _calls = self.shell_probe(
            protect=(0, self.probe_answer(rights[:doctor.REPORTED_FINDINGS]), ""))
        self.assertTrue(str(outcome).endswith(rights[doctor.REPORTED_FINDINGS - 1]))

    def test_shell_probe_refuses_a_cli_override_below_a_writable_root(self):
        # FLEET_CODEX_BIN may name any file, and a session can write its worktree.
        with tempfile.TemporaryDirectory() as temp:
            base = Path(temp).resolve()
            writable, outside = base / "worktree", base / "outside"
            env = {"PATH": path_with_bash(outside / "shims", outside / "msys/usr/bin")}
            for name, override in (("in a folder of the root", writable / "tools/codex.exe"),
                                   ("in the root itself", writable / "codex.exe")):
                with self.subTest(name):
                    override.parent.mkdir(parents=True, exist_ok=True)
                    override.write_bytes(b"")
                    chosen = host.codex_executable({"FLEET_CODEX_BIN": str(override)})
                    self.assertEqual(chosen, str(override))
                    protected = host.protected_paths(env, chosen, outside / "checkout")
                    outcome, calls = self.shell_probe(roots=[str(writable)],
                                                      protected=protected)
                    self.assertIsInstance(outcome, ValueError)
                    self.assertEqual(
                        str(outcome), f"{override} runs as the fleet user and is inside "
                                      f"the sandbox-writable root {writable}")
                    self.assertEqual(calls, [])
            # The same override outside every root reaches the sandbox probe.
            sound = outside / "cli/codex.exe"
            sound.parent.mkdir(parents=True)
            sound.write_bytes(b"")
            protected = host.protected_paths(env, str(sound), outside / "checkout")
            outcome, calls = self.shell_probe(roots=[str(writable)], protected=protected)
            self.assertEqual((outcome["ok"], len(calls)), (True, 2))

    def test_shell_probe_refuses_a_bash_below_a_writable_root(self):
        # PATH decides which Bash every shim starts, and a session can write
        # its worktree.
        with tempfile.TemporaryDirectory() as temp:
            base = Path(temp).resolve()
            writable, outside = base / "worktree", base / "outside"
            cli = outside / "cli/codex.exe"
            cli.parent.mkdir(parents=True)
            cli.write_bytes(b"")

            def listed(folder):
                """(the protected set of a launch whose Bash is in <folder>,
                that Bash as the set names it)."""
                env = {"PATH": path_with_bash(outside / "shims", folder)}
                protected = host.protected_paths(env, str(cli), outside / "checkout")
                bash = [path for path in protected["files"] if Path(path).parent == folder]
                self.assertEqual(len(bash), 1, protected["files"])
                self.assertIn(str(folder), protected["folders"])
                return protected, bash[0]

            for name, folder in (("in a folder of the root", writable / "tools/bin"),
                                 ("in the root itself", writable)):
                with self.subTest(name):
                    protected, bash = listed(folder)
                    outcome, calls = self.shell_probe(roots=[str(writable)],
                                                      protected=protected)
                    self.assertIsInstance(outcome, ValueError)
                    self.assertEqual(
                        str(outcome), f"{bash} runs as the fleet user and is inside "
                                      f"the sandbox-writable root {writable}")
                    self.assertEqual(calls, [])
            # A Bash outside every root reaches the sandbox probe.
            protected, _bash = listed(outside / "msys/usr/bin")
            outcome, calls = self.shell_probe(roots=[str(writable)], protected=protected)
            self.assertEqual((outcome["ok"], len(calls)), (True, 2))

    @unittest.skipUnless(os.name == "nt", "asks a Windows filesystem for each right")
    def test_a_cli_override_this_user_can_change_is_named_and_left_as_it_was(self):
        # Run as a plain child, the probe is granted everything here, as a
        # sandbox account would be on a host that left the override open.
        with tempfile.TemporaryDirectory() as temp:
            base = Path(temp).resolve()
            override = base / "cli/codex.exe"
            override.parent.mkdir()
            override.write_bytes(b"cli")
            os.utime(override, ns=(1_600_000_000 * 10**9,) * 2)
            listed = host.protected_paths(
                {"PATH": path_with_bash(base / "absent/shims", base / "msys")},
                host.codex_executable({"FLEET_CODEX_BIN": str(override)}), base / "absent")
            # What the lookup adds for a CLI: the last file and the last folder.
            protected = {"files": listed["files"][-1:], "folders": listed["folders"][-1:],
                         "parents": []}
            self.assertEqual(protected["files"] + protected["folders"],
                             [str(override), str(override.parent)])
            before = self.tree(base), host.access_text(override), host.access_text(override.parent)
            answer = self.protected_probe(**protected)
            held = [f"{wording} {override}" for wording in self.FILE_WORDING.values()] \
                + [f"{wording} {override.parent}" for wording in self.FOLDER_WORDING.values()]
            self.assertEqual(answer["allowed"][:len(held)], held)
            self.assertEqual(
                (self.tree(base), host.access_text(override), host.access_text(override.parent)),
                before)
            self.assertEqual(override.stat().st_mtime_ns, 1_600_000_000 * 10**9)
            outcome, calls = self.shell_probe(
                protect=(0, json.dumps(dict(answer, files=1, folders=1)), ""),
                protected=protected)
            self.assertIsInstance(outcome, ValueError)
            self.assertTrue(str(outcome).startswith(
                "the Codex sandbox can change what runs as the fleet user: "
                f"write {override}; append to {override}; "), str(outcome))
            self.assertEqual(len(calls), 1)

    def refused_launch(self, override, *flags, access=None):
        """(exit status, stderr, every program started, the cooldown record) of
        one Windows run of the adapter with FLEET_CODEX_BIN=<override>.

        The CLI check is the real one. <access> maps a path to the access list
        the host reads there; every other path is the fleet user's alone.
        """
        worktree, state = self.base / ".claude/worktrees/pool-1", self.base / "state"
        commands = worktree / ".claude/commands"
        commands.mkdir(parents=True, exist_ok=True)
        (commands / "role-worker.md").write_text("role\n")
        listed = {Path(path): sddl for path, sddl in (access or {}).items()}
        started, errors = [], io.StringIO()

        def start(argv, *_args, **_kwargs):
            started.append(argv)
            raise OSError("a case started a program")

        with patch.object(codex, "is_windows", return_value=True), \
                patch.object(codex, "launch_environment", side_effect=dict), \
                patch.object(codex, "resolve_bash", return_value=BASH), \
                patch.object(codex.Path, "cwd", return_value=worktree), \
                patch.object(codex, "writable_roots", return_value=[str(worktree), str(state)]), \
                patch.object(codex, "probe_display", return_value=None), \
                patch.object(host, "user_sid", return_value="S-1-5-21-1-1001"), \
                patch.object(host, "access_text", side_effect=lambda path: listed.get(
                    Path(path), "O:S-1-5-21-1-1001D:(A;;FA;;;S-1-5-21-1-1001)")), \
                patch.object(subprocess, "run", side_effect=start), \
                patch.object(subprocess, "call", side_effect=start), \
                patch.object(subprocess, "Popen", side_effect=start), \
                patch.dict(os.environ, {"FLEET_STATE_DIR": str(state), "HOME": str(self.base),
                                        "FLEET_DISPATCH_TARGET": "task:engine:901",
                                        "FLEET_CODEX_BIN": str(override)}, clear=True), \
                contextlib.redirect_stderr(errors):
            status = codex.main(["--role", "worker", *flags])
        cooldown = state / "runtime-cooldown/codex.json"
        record = json.loads(cooldown.read_text()) if cooldown.is_file() else None
        return status, errors.getvalue(), started, record

    def test_no_entry_point_starts_a_cli_the_sandbox_could_have_changed(self):
        with tempfile.TemporaryDirectory() as temp:
            self.base = Path(temp).resolve()
            inside = self.base / ".claude/worktrees/pool-1/tools/codex.exe"
            outside = self.base / "cli/codex.exe"
            for cli in (inside, outside):
                cli.parent.mkdir(parents=True)
                cli.write_bytes(b"")
            open_to_all = ("O:S-1-5-21-1-1001D:(A;;FA;;;S-1-5-21-1-1001)"
                           "(A;;0x1301bf;;;S-1-5-21-1-1002)")
            refusals = (
                ("inside a writable root", inside, {}, "is inside the sandbox-writable root"),
                ("a file others can write", outside, {outside: open_to_all},
                 f"can change {outside} (S-1-5-21-1-1002)"),
                ("a folder others can write", outside, {outside.parent: open_to_all},
                 f"can change {outside.parent} (S-1-5-21-1-1002)"),
                # No bare name is started in place of a CLI that was not found.
                ("no CLI where the override points", self.base / "absent/codex.exe", {},
                 "codex CLI is not installed"))
            for flags, status, cools in (((), 2, True), (("--doctor",), 1, False),
                                         (("--check",), 1, False), (("--interactive",), 1, False)):
                for name, cli, access, reason in refusals:
                    with self.subTest(name, flags=flags):
                        got, errors, started, record = self.refused_launch(
                            cli, *flags, access=access)
                        self.assertEqual((got, started), (status, []), errors)
                        self.assertIn(reason, errors)
                        self.assertEqual(record is not None, cools)
                        if cools:
                            self.assertEqual(record["kind"], "shell")
                            self.assertIn(reason, record["reason"])
                            (self.base / "state/runtime-cooldown/codex.json").unlink()
                # The harness would see a start: the same CLI, sound, is started.
                with self.subTest("a sound CLI", flags=flags):
                    _status, _errors, started, _record = self.refused_launch(outside, *flags)
                    self.assertEqual(started[0][0], str(outside))
                    shutil.rmtree(self.base / "state/runtime-cooldown", ignore_errors=True)

    def test_the_usage_catalog_and_qualification_callers_start_only_a_judged_cli(self):
        with tempfile.TemporaryDirectory() as temp:
            base = Path(temp).resolve()
            cli = base / "cli/codex.exe"
            cli.parent.mkdir()
            cli.write_bytes(b"")
            sound = "O:S-1-5-21-1-1001D:(A;;FA;;;S-1-5-21-1-1001)"
            open_to_all = sound + "(A;;0x1301bf;;;S-1-5-21-1-1002)"
            callers = (
                ("usage", lambda environ: usage._request(1)),
                ("catalog", lambda environ: models._codex(["debug", "models"], environ)),
                ("qualification", lambda environ: probes.launch(["git", "status"],
                                                                base / "worker.rules")))

            def started_by(call, override, access):
                """(what <call> raised, every program it started) on a Windows host."""
                started = []

                def start(argv, *_args, **_kwargs):
                    started.append(argv)
                    raise OSError("a case started a program")

                environ = {"FLEET_CODEX_BIN": str(override), "PATH": str(base / "empty")}
                with patch.object(host, "is_windows", return_value=True), \
                        patch.object(host, "user_sid", return_value="S-1-5-21-1-1001"), \
                        patch.object(host, "access_text", return_value=access), \
                        patch.object(subprocess, "run", side_effect=start), \
                        patch.object(subprocess, "Popen", side_effect=start), \
                        patch.dict(os.environ, environ, clear=True):
                    try:
                        call(environ)
                    except (ValueError, OSError) as exc:
                        return exc, started
                return None, started

            for name, call in callers:
                for case, override, access, reason in (
                        ("no CLI found", base / "absent/codex.exe", sound,
                         "codex CLI is not installed"),
                        ("a CLI another account can change", cli, open_to_all,
                         "this CLI was not started")):
                    with self.subTest(name, case=case):
                        raised, started = started_by(call, override, access)
                        self.assertIsInstance(raised, ValueError)
                        self.assertIn(reason, str(raised))
                        self.assertEqual(started, [])
                # The harness would see a start: the same CLI, sound, is started.
                with self.subTest(name, case="a sound CLI"):
                    raised, started = started_by(call, cli, sound)
                    self.assertEqual((str(raised), started[0][0]),
                                     ("a case started a program", str(cli)))
                    self.assertEqual(len(started), 1)

    def test_every_check_and_the_launch_use_the_path_the_cli_check_returned(self):
        # The check resolves links; a later run of the unresolved name would
        # start whatever the link names by then.
        for flags in ((), ("--doctor",)):
            with self.subTest(flags=flags), tempfile.TemporaryDirectory() as temp:
                root = Path(temp).resolve()
                worktree = root / ".claude/worktrees/pool-1"
                launched = Mock(stdout=iter(['{"type":"turn.completed"}\n']),
                                wait=Mock(return_value=0), poll=Mock(return_value=0))
                with launch_host(windows=True, codex_cli="link/codex.exe"), \
                        patch.object(codex, "check_cli", return_value="real/codex.exe") as cli, \
                        patch.object(codex.Path, "cwd", return_value=worktree), \
                        patch.object(codex, "writable_roots", return_value=["root"]), \
                        patch.object(codex, "prepare"), \
                        patch.object(codex, "prompt", return_value="task"), \
                        patch.object(codex, "check", return_value=1) as check, \
                        patch.object(codex, "probe", return_value=[]) as probe, \
                        patch.object(codex, "probe_display", return_value=None), \
                        patch.object(codex, "probe_shell", return_value={}) as shell, \
                        patch.object(codex.subprocess, "Popen", return_value=launched) as popen, \
                        patch.dict(os.environ, {"FLEET_STATE_DIR": str(root / "state"),
                                                "FLEET_DISPATCH_TARGET": "task:engine:901"},
                                   clear=True), \
                        contextlib.redirect_stdout(io.StringIO()):
                    self.assertEqual(codex.main(["--role", "worker", *flags]), 0)
                cli.assert_called_once_with("link/codex.exe", ["root"])
                self.assertEqual(probe.call_args.args[-1], "real/codex.exe")
                self.assertEqual(shell.call_args.args[-1], "real/codex.exe")
                self.assertEqual(shell.call_args.args[3]["files"][-1],
                                 str(Path("real/codex.exe")))
                if flags:
                    self.assertEqual(check.call_args.args[-1], "real/codex.exe")
                else:
                    self.assertEqual(popen.call_args.args[0][0], "real/codex.exe")

    # The rights the protection probe asks for, by the words it reports them in.
    FILE_WORDING = {0x2: "write", 0x4: "append to", 0x100: "change the attributes of",
                    0x10000: "delete or rename", 0x40000: "change the access list of",
                    0x80000: "take ownership of"}
    ABOVE_WORDING = {0x40: "delete what is in", 0x10000: "delete or rename",
                     0x40000: "change the access list of", 0x80000: "take ownership of"}
    FOLDER_WORDING = {0x2: "add a file to", 0x4: "add a folder to", **ABOVE_WORDING}
    DENIED, SHARING, MISSING = 0xC0000022, 0xC0000043, 0xC0000034

    def protected_probe(self, **targets):
        """What PROTECTED_PROBE prints, run as a plain child with no sandbox."""
        targets = {key: [str(path) for path in targets.get(key, ())]
                   for key in ("files", "folders", "parents")}
        result = subprocess.run([sys.executable, "-c", doctor.PROTECTED_PROBE],
                                input=doctor.protected_listing(targets),
                                capture_output=True, text=True, timeout=30)
        self.assertEqual(result.returncode, 0, result.stderr)
        return self.judged(json.loads(result.stdout), targets)

    def judged(self, answer, targets):
        """<answer> without its two counts, once they are what <targets>
        listed: the probe asked about every file and folder it was given."""
        self.assertEqual({kind: answer.pop(kind) for kind in ("files", "folders")},
                         {"files": len(targets["files"]),
                          "folders": len({*targets["folders"], *targets["parents"]})})
        return answer

    @staticmethod
    def tree(root):
        return {path.relative_to(root).as_posix(): path.read_bytes() if path.is_file() else None
                for path in sorted(root.rglob("*"))}

    def answered_probe(self, targets, statuses=None, unnamed=()):
        """(PROTECTED_PROBE's answer, every open it asked for, how many handles
        it closed) on any host, over a stand-in for the system library.

        <statuses> maps (path, right) to what Windows answers that open; every
        other open is refused. A path in <unnamed> gets no native name.
        """
        targets = {key: [str(path) for path in targets.get(key, ())]
                   for key in ("files", "folders", "parents")}
        statuses = {(str(path), right): status
                    for (path, right), status in (statuses or {}).items()}
        named, opens, closed = [], [], []

        def native_name(path, _name, _part, _relative):
            named.append(path)
            return 0 if path in unnamed else 1

        def open_file(_handle, right, _attributes, _outcome, share, options):
            opens.append((named[-1], right, share, options))
            return statuses.get((named[-1], right), self.DENIED)

        library = SimpleNamespace(
            RtlDosPathNameToNtPathName_U=Mock(side_effect=native_name),
            RtlFreeUnicodeString=Mock(), NtOpenFile=Mock(side_effect=open_file),
            NtClose=Mock(side_effect=closed.append))
        out = io.StringIO()
        with patch.object(ctypes, "WinDLL", return_value=library, create=True) as loaded, \
                patch.object(sys, "argv", ["-c"]), \
                patch.object(sys, "stdin", io.StringIO(doctor.protected_listing(targets))), \
                contextlib.redirect_stdout(out):
            exec(doctor.PROTECTED_PROBE, {"__name__": "probe"})
        loaded.assert_called_once_with("ntdll")
        # Each native name Windows allocated is freed, granted open or not.
        self.assertEqual(library.RtlFreeUnicodeString.call_count, len(opens))
        return self.judged(json.loads(out.getvalue()), targets), opens, len(closed)

    TOOLS = "/checkout/scripts/fleet"

    def test_protected_probe_asks_for_one_right_in_each_open(self):
        files = [os.path.join(self.TOOLS, name) for name in ("fleet-claim", "fleet-help")]
        answer, opens, closed = self.answered_probe(
            {"files": files, "folders": [self.TOOLS], "parents": ["/fleet home"]})
        self.assertEqual(answer, {"allowed": [], "undecided": [], "refused": len(opens)})
        self.assertEqual(closed, 0)
        expected = {path: sorted(self.FILE_WORDING) for path in files}
        expected.update({path: sorted(self.FOLDER_WORDING)
                         for path in (self.TOOLS, "/fleet home")})
        # Each folder above a protected one, once, up to the root.
        expected.update({path: sorted(self.ABOVE_WORDING)
                         for path in ("/checkout/scripts", "/checkout", "/")})
        asked = {}
        for path, right, share, options in opens:
            asked.setdefault(path, []).append(right)
            self.assertEqual(bin(right).count("1"), 1, f"{path}: {right:#x} is not one right")
            # Sharing with every other opener and waiting on nothing: neither
            # adds a right to the request.
            self.assertEqual((share, options), (0x7, 0))
        self.assertEqual({path: sorted(rights) for path, rights in asked.items()}, expected)

    def test_protected_probe_names_each_right_the_sandbox_holds(self):
        tool = os.path.join(self.TOOLS, "fleet-claim")
        targets = {"files": [tool], "folders": [self.TOOLS]}
        cases = [(tool, right, wording) for right, wording in self.FILE_WORDING.items()] \
            + [(self.TOOLS, right, wording) for right, wording in self.FOLDER_WORDING.items()] \
            + [(path, right, wording) for path in ("/checkout/scripts", "/checkout", "/")
               for right, wording in self.ABOVE_WORDING.items()]
        self.assertEqual(len(cases), 6 + 6 + 3 * 4)
        for path, right, wording in cases:
            with self.subTest(path=path, right=hex(right)):
                answer, opens, closed = self.answered_probe(targets, {(path, right): 0})
                # One right held names that right alone: no other is implied.
                self.assertEqual(answer, {"allowed": [f"{wording} {path}"], "undecided": [],
                                          "refused": len(opens) - 1})
                self.assertEqual(closed, 1)

    def test_protected_probe_keeps_an_undecided_check_apart_from_a_refusal(self):
        held, gone = (os.path.join(self.TOOLS, name) for name in ("fleet-claim", "fleet-help"))
        statuses = {(held, 0x2): self.SHARING, (held, 0x4): self.SHARING,
                    (self.TOOLS, 0x10000): self.MISSING}
        statuses.update({(gone, right): self.MISSING for right in self.FILE_WORDING})
        answer, opens, closed = self.answered_probe(
            {"files": [held, gone], "folders": [self.TOOLS]}, statuses)
        # A path is named once for each status, whatever the right.
        self.assertEqual(answer, {
            "allowed": [],
            "undecided": [f"{held} (Windows status 0xC0000043)",
                          f"{gone} (Windows status 0xC0000034)",
                          f"{self.TOOLS} (Windows status 0xC0000034)"],
            "refused": len(opens) - len(statuses)})
        self.assertEqual(closed, 0)
        # An undecided right hides no other: one the sandbox holds is still named.
        statuses[(held, 0x80000)] = 0
        answer, _opens, closed = self.answered_probe(
            {"files": [held, gone], "folders": [self.TOOLS]}, statuses)
        self.assertEqual(answer["allowed"], [f"take ownership of {held}"])
        self.assertEqual((len(answer["undecided"]), closed), (3, 1))

    def test_protected_probe_reports_a_path_windows_gives_no_native_name(self):
        tool = os.path.join(self.TOOLS, "fleet-claim")
        answer, opens, _closed = self.answered_probe({"files": [tool]}, unnamed={tool})
        self.assertEqual(answer, {"allowed": [], "undecided":
                                  [f"{tool} (Windows status 0xFFFFFFFF)"], "refused": 0})
        self.assertEqual(opens, [])

    def test_protected_probe_counts_a_folder_whose_files_all_hold_a_right(self):
        files = [os.path.join(self.TOOLS, name) for name in ("a", "b", "c")]
        answer, _opens, closed = self.answered_probe(
            {"files": files}, {(path, right): 0 for path in files for right in (0x2, 0x10000)})
        self.assertEqual(answer["allowed"], [f"write all 3 files of {self.TOOLS}",
                                             f"delete or rename all 3 files of {self.TOOLS}"])
        self.assertEqual((answer["refused"], closed), (12, 6))
        answer, _opens, _closed = self.answered_probe(
            {"files": files}, {(path, 0x2): 0 for path in files[:2]})
        self.assertEqual(answer["allowed"], [f"write {path}" for path in files[:2]])
        # A folder whose files are all undecided is no folder of held rights.
        answer, _opens, _closed = self.answered_probe(
            {"files": files}, {(path, 0x2): self.MISSING for path in files})
        self.assertEqual(answer["allowed"], [])
        self.assertEqual(len(answer["undecided"]), 3)

    # A folder this user reads and lists, and no more: it adds nothing, and
    # deletes nothing it holds.
    READ_ONLY = "(A;;0x1200a9;;;{user})"
    # The owner's entry. With it the owner holds what the list grants and no
    # more; without it Windows lets an owner rewrite the list whatever it says.
    OWNER = "(A;;0x100080;;;OW)"

    @unittest.skipUnless(os.name == "nt", "asks a Windows filesystem for each right")
    def test_windows_answers_each_right_of_a_file_apart(self):
        user = host.user_sid()
        with tempfile.TemporaryDirectory() as temp:
            folder = Path(temp).resolve() / "tools"
            folder.mkdir()
            tool = folder / "fleet-claim"
            for right, wording in (*self.FILE_WORDING.items(), (0, None)):
                with self.subTest(right=hex(right)):
                    tool.write_bytes(b"tool")
                    granted = f"(A;;{right:#x};;;{user})" if right else ""
                    set_access_list(tool, granted + self.OWNER)
                    try:
                        with access_list(folder, self.READ_ONLY.format(user=user)):
                            answer = self.protected_probe(files=[tool])
                    finally:
                        tool.unlink()
                    self.assertEqual(answer, {
                        "allowed": [f"{wording} {tool}"] if right else [], "undecided": [],
                        "refused": 5 if right else 6})

    @unittest.skipUnless(os.name == "nt", "asks a Windows filesystem for each right")
    def test_windows_answers_each_right_of_a_folder_apart(self):
        user = host.user_sid()
        with tempfile.TemporaryDirectory() as temp:
            checkout = Path(temp).resolve() / "checkout"
            tools = checkout / "tools"
            checkout.mkdir()
            for right, wording in (*self.FOLDER_WORDING.items(), (0, None)):
                with self.subTest(right=hex(right)):
                    tools.mkdir()
                    granted = f"(A;;{right:#x};;;{user})" if right else ""
                    set_access_list(tools, granted + self.OWNER)
                    try:
                        with access_list(checkout, self.READ_ONLY.format(user=user)):
                            answer = self.protected_probe(folders=[tools])
                    finally:
                        tools.rmdir()
                    # The folders above are this user's own, and are named too.
                    about = [line for line in answer["allowed"] if line.endswith(f" {tools}")]
                    self.assertEqual(about, [f"{wording} {tools}"] if right else [])
                    self.assertEqual(answer["undecided"], [])

    @unittest.skipUnless(os.name == "nt", "asks a Windows filesystem for each right")
    def test_windows_counts_a_delete_the_folder_grants(self):
        # The file's own list grants nothing: its folder lets this user delete
        # what it holds, which a reading of the file's list alone would miss.
        with tempfile.TemporaryDirectory() as temp:
            tool = Path(temp).resolve() / "fleet-claim"
            tool.write_bytes(b"tool")
            set_access_list(tool, self.OWNER)
            answer = self.protected_probe(files=[tool])
            self.assertEqual(answer, {"allowed": [f"delete or rename {tool}"], "undecided": [],
                                      "refused": 5})

    @unittest.skipUnless(os.name == "nt", "asks a Windows filesystem for each right")
    def test_a_read_only_attribute_is_not_taken_for_protection(self):
        with tempfile.TemporaryDirectory() as temp:
            tool = Path(temp).resolve() / "fleet-claim"
            tool.write_bytes(b"tool")
            tool.chmod(stat.S_IREAD)
            try:
                answer = self.protected_probe(files=[tool])
            finally:
                tool.chmod(stat.S_IREAD | stat.S_IWRITE)
            # Windows refuses the write itself, and grants the right that
            # clears the attribute.
            self.assertNotIn(f"write {tool}", answer["allowed"])
            self.assertIn(f"change the attributes of {tool}", answer["allowed"])
            self.assertEqual(answer["undecided"], [])

    @unittest.skipUnless(os.name == "nt", "asks a Windows filesystem for each right")
    def test_a_file_another_process_holds_is_undecided_where_the_right_is_held(self):
        user = host.user_sid()
        with tempfile.TemporaryDirectory() as temp:
            folder = Path(temp).resolve() / "tools"
            folder.mkdir()
            tool = folder / "fleet-claim"
            tool.write_bytes(b"tool")
            with held_without_sharing(tool):
                # Windows cannot grant a write beside this holder, and says so
                # with a status of its own, not with a refusal.
                answer = self.protected_probe(files=[tool])
                self.assertEqual(answer["undecided"], [f"{tool} (Windows status 0xC0000043)"])
                self.assertEqual(answer["allowed"], [
                    f"{wording} {tool}" for wording in (
                        "change the attributes of", "change the access list of",
                        "take ownership of")])
                self.assertEqual(answer["refused"], 0)
                # The same holder does not turn a refusal into an undecided
                # check: Windows refuses a right before it looks at sharing.
                set_access_list(tool, self.OWNER)
                with access_list(folder, self.READ_ONLY.format(user=user)):
                    answer = self.protected_probe(files=[tool])
                self.assertEqual(answer, {"allowed": [], "undecided": [], "refused": 6})

    @unittest.skipUnless(os.name == "nt", "asks a Windows filesystem for each right")
    def test_a_path_that_is_gone_is_undecided(self):
        with tempfile.TemporaryDirectory() as temp:
            base = Path(temp).resolve()
            gone = [base / "absent", base / "no folder"]
            answer = self.protected_probe(files=gone[:1], folders=gone[1:])
            self.assertEqual(answer["undecided"],
                             [f"{path} (Windows status 0xC0000034)" for path in gone])
            self.assertEqual([line for line in answer["allowed"]
                              if line.endswith(tuple(map(str, gone)))], [])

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
                    launch_host(), \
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

    def printed_launch(self, windows, **environ):
        """(the argv --print-launch prints for a worker, that worker's bare prompt)
        on a host pinned to <windows>."""
        target = "task:engine:123"
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp).resolve()
            worktree = root / ".claude/worktrees/pool-1"
            commands = worktree / ".claude/commands"
            commands.mkdir(parents=True)
            (commands / "role-worker.md").write_text("role\n")
            env = {"FLEET_STATE_DIR": str(root / "state"), "FLEET_DISPATCH_TARGET": target,
                   "HOME": str(root), **environ}
            out = io.StringIO()
            with launch_host(windows=windows), patch.dict(codex.os.environ, env, clear=True), \
                    patch.object(codex.Path, "cwd", return_value=worktree), \
                    patch.object(codex, "writable_roots", return_value=[]), \
                    contextlib.redirect_stdout(out):
                self.assertEqual(codex.main(["--role", "worker", "--print-launch"]), 0)
            return (json.loads(out.getvalue()),
                    codex.prompt("worker", "live", target, "gpt-6.3-astra", "xhigh", worktree))

    def test_windows_launch_prompt_ends_with_the_shell_guidance(self):
        argv, plain = self.printed_launch(windows=True)
        self.assertEqual(argv[-1], plain + codex.WINDOWS_SHELL_GUIDANCE)
        # Printing a launch resolves no CLI: the argv keeps the bare name.
        self.assertEqual(argv[:2], ["codex", "exec"])
        argv, plain = self.printed_launch(windows=False)
        self.assertEqual(argv[-1], plain)
        self.assertNotIn("PowerShell", argv[-1])
        argv, plain = self.printed_launch(windows=True, IR_QUIET_OWNER="pool-1",
                                          IR_LOCK_ROOT="/locks")
        self.assertEqual(argv[-1],
                         plain + codex.WINDOWS_SHELL_GUIDANCE + codex.QUIET_WAIT_GUIDANCE)

    def test_shell_guidance_names_the_status_line_the_shims_print(self):
        self.assertIn("`[exit status N]`", codex.WINDOWS_SHELL_GUIDANCE)
        self.assertIn('"[exit status $status]"', host.SHIM)

    def run_on_host(self, role="sonnet-reviewer", windows=False, shell=None, **environ):
        """One non-interactive codex.run on a pinned host. Returns its exit
        status, the Popen mock, the probe_shell mock and the cooldown record."""
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp).resolve()
            self.worktree = root / ".claude/worktrees/pool-1"
            self.state = root / "state"
            args = SimpleNamespace(prepare=False, check=False, doctor=False, role=role,
                                   model="gpt-5.6-sol", effort="high", mode="live",
                                   resume="", interactive=False, print_launch=False)

            def launch(*_args, **_kwargs):
                return Mock(stdout=iter(['{"type":"turn.completed"}\n']),
                            wait=Mock(return_value=0), poll=Mock(return_value=0))

            with launch_host(windows=windows, codex_cli="C:/app/codex.exe"), \
                    patch.object(codex.Path, "cwd", return_value=self.worktree), \
                    patch.object(codex, "writable_roots", return_value=[str(self.worktree)]), \
                    patch.object(codex, "prepare"), \
                    patch.object(codex, "prompt", return_value="task"), \
                    patch.object(codex, "probe"), patch.object(codex, "probe_display"), \
                    patch.object(codex, "probe_shell", side_effect=shell) as probe_shell, \
                    patch.object(codex.subprocess, "Popen", side_effect=launch) as popen, \
                    patch.object(codex.sys, "stderr", io.StringIO()), \
                    patch.dict(codex.os.environ,
                               {"FLEET_STATE_DIR": str(self.state),
                                "FLEET_DISPATCH_TARGET": "task:engine:901", **environ},
                               clear=True):
                status = codex.run(args)
            cooldown = self.state / "runtime-cooldown/codex.json"
            record = json.loads(cooldown.read_text()) if cooldown.is_file() else None
            return status, popen, probe_shell, record

    def test_run_starts_the_resolved_cli_with_the_launch_environment(self):
        status, popen, _shell, record = self.run_on_host(
            CODEX_API_KEY="billed", OPENAI_API_KEY="billed", KEPT="value")
        self.assertEqual((status, record), (0, None))
        self.assertEqual(popen.call_args.args[0][:2], ["C:/app/codex.exe", "exec"])
        env = popen.call_args.kwargs["env"]
        self.assertEqual({key: env.get(key) for key in (
            "FLEET_RUNTIME", "FLEET_ROLE", "FLEET_ASSIGNED_WORKTREE", "KEPT",
            "CODEX_API_KEY", "OPENAI_API_KEY")}, {
                "FLEET_RUNTIME": "codex", "FLEET_ROLE": "sonnet-reviewer",
                "FLEET_ASSIGNED_WORKTREE": str(self.worktree), "KEPT": "value",
                "CODEX_API_KEY": None, "OPENAI_API_KEY": None})

    def test_run_gives_the_model_session_no_standard_input(self):
        # `codex exec` reads a piped standard input to its end before it starts.
        for windows in (False, True):
            with self.subTest(windows=windows):
                status, popen, _shell, _record = self.run_on_host(windows=windows)
                self.assertEqual(status, 0)
                self.assertIs(popen.call_args.kwargs["stdin"], codex.subprocess.DEVNULL)

    def test_windows_preflight_runs_the_shell_probe_in_the_launch_environment(self):
        status, popen, shell, record = self.run_on_host(windows=True)
        self.assertEqual((status, record), (0, None))
        shell.assert_called_once()
        worktree, roots, env, protected, checked = shell.call_args.args
        self.assertEqual((worktree, roots), (self.worktree, [str(self.worktree)]))
        self.assertIs(env, popen.call_args.kwargs["env"])
        # The CLI the check protects is the one the launch starts.
        started = popen.call_args.args[0][0]
        self.assertEqual(checked, started)
        with patch.object(host, "resolve_bash", return_value=BASH):
            self.assertEqual(protected, host.protected_paths(env, started))
        self.assertEqual(Path(protected["folders"][0]), Path(SHIMS))
        # The Bash every shim starts is in the set with its folder.
        self.assertIn(str(Path(BASH)), protected["files"])
        self.assertIn(str(Path(BASH).parent), protected["folders"])
        self.assertEqual((Path(protected["files"][-1]), Path(protected["folders"][-1])),
                         (Path(started), Path(started).parent))
        _status, popen, shell, _record = self.run_on_host(windows=False)
        shell.assert_not_called()
        self.assertTrue(popen.called)

    def test_a_failed_shell_probe_cools_the_provider_without_launching_a_model(self):
        status, popen, _shell, record = self.run_on_host(
            windows=True, shell=ValueError("PowerShell could not run fleet-help"))
        self.assertEqual(status, 2)
        popen.assert_not_called()
        self.assertEqual(record["kind"], "shell")
        self.assertIn("PowerShell could not run fleet-help", record["reason"])
        self.assertEqual(record["worktree"], str(self.worktree))

    def test_run_without_a_startable_cli_prepares_and_launches_nothing(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp).resolve()
            worktree = root / ".claude/worktrees/pool-1"
            stub = root / "codex-stub"
            stub.write_text("")
            args = SimpleNamespace(prepare=False, check=False, doctor=False, role="worker",
                                   model="gpt-5.6-sol", effort="high", mode="live",
                                   resume="", interactive=True, print_launch=False)

            def started(override):
                env = {"FLEET_STATE_DIR": str(root / "state"),
                       "FLEET_DISPATCH_TARGET": "task:engine:901",
                       "FLEET_CODEX_BIN": str(override)}
                with patch.object(codex, "is_windows", return_value=False), \
                        patch.object(codex, "launch_environment", side_effect=dict), \
                        patch.object(codex.Path, "cwd", return_value=worktree), \
                        patch.object(codex, "writable_roots", return_value=[str(worktree)]), \
                        patch.object(codex, "prepare") as prepare, \
                        patch.object(codex, "prompt", return_value="task"), \
                        patch.object(codex.subprocess, "call", return_value=0) as call, \
                        patch.dict(codex.os.environ, env, clear=True):
                    try:
                        outcome = codex.run(args)
                    except ValueError as exc:
                        outcome = exc
                return outcome, prepare, call

            outcome, prepare, call = started(root / "absent")
            self.assertIsInstance(outcome, ValueError)
            self.assertRegex(str(outcome), "^codex CLI is not installed")
            prepare.assert_not_called()
            call.assert_not_called()
            outcome, prepare, call = started(stub)
            self.assertEqual(outcome, 0)
            prepare.assert_called_once()
            self.assertEqual(call.call_args.args[0][0], str(stub))

    def test_doctor_reports_the_shell_probe_on_windows_alone(self):
        for windows in (True, False):
            with self.subTest(windows=windows), tempfile.TemporaryDirectory() as temp:
                root = Path(temp).resolve()
                worktree = root / ".claude/worktrees/pool-1"
                args = SimpleNamespace(prepare=False, check=False, doctor=True, role="worker",
                                       model="gpt-5.6-sol", effort="high", mode="live",
                                       resume="", interactive=False, print_launch=False)
                out = io.StringIO()
                answer = {"tool": "fleet-help", "ok": True, "protected": [SHIMS]}
                with launch_host(windows=windows, codex_cli="C:/app/codex.exe"), \
                        patch.object(codex.Path, "cwd", return_value=worktree), \
                        patch.object(codex, "writable_roots", return_value=[str(worktree)]), \
                        patch.object(codex, "prepare", return_value=Path("fleet.rules")), \
                        patch.object(codex, "check", return_value=7), \
                        patch.object(codex, "probe", return_value=[{"ok": True}]), \
                        patch.object(codex, "probe_display", return_value=None), \
                        patch.object(codex, "probe_shell", return_value=answer) as shell, \
                        patch.dict(codex.os.environ,
                                   {"FLEET_STATE_DIR": str(root / "state"), "KEPT": "value"},
                                   clear=True), \
                        contextlib.redirect_stdout(out):
                    self.assertEqual(codex.run(args), 0)
                report = json.loads(out.getvalue())
                self.assertEqual((report["policy_checks"], report["sandbox_writes"]),
                                 (7, [{"ok": True}]))
                if windows:
                    self.assertEqual(report["shell"], answer)
                    _worktree, _roots, env, protected, checked = shell.call_args.args
                    self.assertEqual(checked, "C:/app/codex.exe")
                    self.assertEqual(shell.call_args.args[:2], (worktree, [str(worktree)]))
                    self.assertEqual(env["KEPT"], "value")
                    with patch.object(host, "resolve_bash", return_value=BASH):
                        self.assertEqual(protected,
                                         host.protected_paths(env, "C:/app/codex.exe"))
                    self.assertEqual(Path(protected["folders"][0]), Path(SHIMS))
                    self.assertEqual(Path(protected["files"][-1]), Path("C:/app/codex.exe"))
                    self.assertEqual(Path(protected["folders"][-1]), Path("C:/app"))
                else:
                    self.assertNotIn("shell", report)
                    shell.assert_not_called()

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
                    launch_host(), \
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
                    launch_host(), \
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
            # A prefix rule cannot tell a REST read from a write, so no host forbids
            # these `gh api` forms. They stay unmatched where the sandbox is the fleet
            # user's own account. The Windows sandbox account has no GitHub login, so
            # `gh api` is allowed whole there.
            for windows, rest in ((False, None), (True, "allow")):
                path = root / f"windows-{windows}.rules"
                path.write_text(policy.rules(root, "worker", macos=False, windows=windows))
                for cmd in commands:
                    with self.subTest(windows=windows, cmd=cmd):
                        result = subprocess.run(
                            ["codex", "execpolicy", "check", "--rules", str(path), "--",
                             *cmd], check=True, capture_output=True, text=True, timeout=15)
                        expected = rest if cmd[:2] == ["gh", "api"] else "forbidden"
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
        # What the policy runs outside the sandbox is a driver that is there.
        worktree = Path("/work/.claude/worktrees/pool-1")
        for host_name, (macos, windows) in HOSTS.items():
            routed = {name for route in policy.worktree_routes(worktree, macos=macos,
                                                               windows=windows)
                      for name in worktree_files(route, worktree)}
            with self.subTest(host=host_name):
                self.assertTrue(routed)
                self.assertLessEqual(routed, drivers - set(policy.HOSTED_ONLY))
                for script in sorted(routed):
                    self.assertTrue((codex.ROOT / script).is_file(), script)

    def test_probe_matrix_uses_the_outer_driver_policy(self):
        import fleet_codex_probes as probes

        commands = dict(probes.commands("out"))
        rules = policy.rules(Path("/work"), "worker", macos=True, windows=False)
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
        rules = policy.rules(root, "worker", macos=True, windows=False)
        other_hosts = policy.rules(root, "worker", macos=False, windows=False)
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

    @staticmethod
    def rule_line(pattern, verdict="allow"):
        return f'prefix_rule(pattern={json.dumps(pattern)}, decision="{verdict}")'

    def test_windows_takes_the_leases_the_display_drivers_and_its_own_gh_rules(self):
        root = Path("/work")
        lines = {name: policy.rules(root, "worker", macos=macos, windows=windows).splitlines()
                 for name, (macos, windows) in HOSTS.items()}
        for pattern in policy.WINDOWS_GH:
            with self.subTest(pattern=pattern):
                self.assertIn(self.rule_line(pattern), lines["windows"])
                for name in ("macos", "neither"):
                    self.assertNotIn(self.rule_line(pattern), lines[name])
        # The lease rules name fleet-run alone: no Metal probe runs under one here.
        leases = [line for line in lines["windows"] if 'pattern=["ir-acquire"' in line]
        self.assertEqual(leases, [self.rule_line([*lease, "fleet-run"])
                                  for lease in policy.LEASES])
        self.assertEqual(len(policy.LEASES), 3)
        self.assertEqual([line for line in lines["neither"] if 'pattern=["ir-acquire"' in line],
                         [])
        for script in policy.MAC_DISPLAY_VALIDATORS:
            runners = (["python3"],) if script.endswith(".py") else (["bash"], [])
            for path in (script, str(root / script)):
                for runner in runners:
                    with self.subTest(script=script, path=path, runner=runner):
                        self.assertIn(self.rule_line([*runner, path]), lines["windows"])
                        self.assertIn(self.rule_line([*runner, path]), lines["macos"])
            self.assertFalse([line for line in lines["neither"] if script in line], script)
        for script in policy.METAL_VALIDATORS:
            self.assertFalse([line for line in lines["windows"] if script in line], script)
            self.assertTrue([line for line in lines["macos"] if script in line], script)
        # What Windows adds is additions: every rule of a host that is neither stays.
        self.assertLessEqual(set(lines["neither"]), set(lines["windows"]))
        added = [line for line in lines["windows"] if line not in lines["neither"]]
        self.assertTrue(added)
        self.assertEqual([line for line in added if 'decision="allow"' not in line], [])

    def test_forbidden_rules_still_win_on_windows(self):
        root = Path("/work")
        for role in ("worker", "merger", *policy.REVIEW_ROLES):
            with self.subTest(role=role):
                text = policy.rules(root, role, macos=False, windows=True)
                lines = text.splitlines()
                self.assertIn(self.rule_line(["gh", "pr", "merge"], "forbidden"), lines)
                self.assertIn(self.rule_line(["gh", ["pr", "issue"], "view", ["--comments", "-c"]],
                                             "forbidden"), lines)
                parsed = parsed_rules(text)
                for command, verdict in (
                        (["gh", "pr", "merge", "123", "--squash"], "forbidden"),
                        (["gh", "pr", "view", "--comments", "123"], "forbidden"),
                        (["gh", "issue", "view", "-c", "123"], "forbidden"),
                        (["gh", "pr", "comment", "123", "--body-file", "note.md"], "allow"),
                        # A checkout goes through the detached wrapper on every host.
                        (["gh", "pr", "checkout", "123"], None),
                        (["fleet-pr-checkout-detached", "123"], "allow"),
                        (["gh", "issue", "create", "--title", "t"], "allow"),
                        (["gh", "issue", "close", "123"], "allow"),
                        (["gh", "api", "repos/o/r/pulls/1"], "allow"),
                        (["gh", "stack", "view"], "allow"),
                        (["gh", "repo", "view", "o/r"], "allow"),
                        (["gh", "repo", "delete", "o/r"], None),
                        (["gh", "extension", "install", "o/r"], None),
                        (["gh", "auth", "token"], None),
                        (["gh", "pr", "create", "--fill"],
                         "forbidden" if role in policy.REVIEW_ROLES else "allow"),
                        (["sudo", "gh", "api"], "forbidden")):
                    self.assertEqual(decision(parsed, command), verdict, command)

    def test_the_rule_text_decides_every_case_the_doctor_checks(self):
        # check() puts its table to the Codex CLI; here the rule text answers it.
        def answered(argv, **_kwargs):
            self.assertEqual(argv[:4], ["codex-stub", "execpolicy", "check", "--rules"])
            self.assertEqual(argv[5], "--")
            verdict = decision(parsed_rules(Path(argv[4]).read_text()), argv[6:])
            return Mock(stdout=json.dumps({"decision": verdict} if verdict else {}))

        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp).resolve()
            for role in ("worker", "merger", *policy.REVIEW_ROLES):
                with self.subTest(role=role), \
                        patch.object(policy.subprocess, "run", side_effect=answered) as run:
                    count = policy.check(policy.prepare(root, role), role, "codex-stub")
                    self.assertTrue(count)
                    self.assertEqual(run.call_count, count)

    def test_the_declared_routes_are_every_worktree_file_a_rule_allows(self):
        root = Path("/work/.claude/worktrees/pool-1")
        for host_name, (macos, windows) in HOSTS.items():
            routes = policy.worktree_routes(root, macos=macos, windows=windows)
            for role in ("worker", "merger", "sonnet-reviewer"):
                with self.subTest(host=host_name, role=role):
                    parsed = parsed_rules(policy.rules(root, role, macos=macos, windows=windows))
                    allowed = [pattern for pattern, verdict in parsed
                               if verdict == "allow" and worktree_files(pattern, root)]
                    self.assertEqual(sorted(map(json.dumps, allowed)),
                                     sorted(map(json.dumps, routes)))
                    # The worktree itself is named only as the checkout git works in.
                    self.assertEqual(
                        [pattern[:3] for pattern, verdict in parsed
                         if verdict == "allow" and str(root) in pattern],
                        [["git", "-C", str(root)]] * 2)
            with self.subTest(host=host_name):
                self.assertTrue(routes)
                for route in routes:
                    # One file a route, and it is the last thing the pattern names.
                    self.assertEqual(len(worktree_files(route, root)), 1, route)
                    self.assertEqual(worktree_files(route[-1:], root),
                                     worktree_files(route, root), route)

    def test_both_path_spellings_of_a_driver_decide_alike_on_windows(self):
        root = Path("/work/.claude/worktrees/pool-1")
        parsed = parsed_rules(policy.rules(root, "worker", macos=False, windows=True))
        # The drivers under scripts/dev/ carry no extension.
        extensionless = [script for script in policy.MAC_DISPLAY_VALIDATORS
                         if not Path(script).suffix]
        self.assertTrue(extensionless)
        for script, family, runners in (
                ("scripts/render-verify.py", policy.DISPLAY_VALIDATORS, (["python3"],)),
                ("scripts/perf/rotation_controls.py", policy.MAC_DISPLAY_VALIDATORS,
                 (["python3"],)),
                ("scripts/perf/perf_grid_matrix.sh", policy.DISPLAY_VALIDATORS, (["bash"], [])),
                *((script, policy.MAC_DISPLAY_VALIDATORS, (["bash"], []))
                  for script in extensionless)):
            self.assertIn(script, family)
            for path in (script, str(root / script)):
                for runner in runners:
                    with self.subTest(path=path, runner=runner):
                        self.assertEqual(decision(parsed, [*runner, path]), "allow")
                        self.assertEqual(decision(parsed, [*runner, path, "--help"]), "allow")
            # Another runner, or a spelling that is not declared, has no rule.
            other = "bash" if script.endswith(".py") else "python3"
            for command in ([other, script], [*runners[0], "./" + script],
                            [*runners[0], script.replace("/", "\\")],
                            [*runners[0], str(root.parent / "pool-2" / script)]):
                with self.subTest(command=command):
                    self.assertIsNone(decision(parsed, command))

    def test_the_validation_route_is_allowed_where_a_host_lease_exists(self):
        root = Path("/work/.claude/worktrees/pool-1")
        leased = ["ir-acquire", "gpu", "--", "fleet-run", "IRShapeDebug", "--auto-screenshot", "10"]
        for host_name, (macos, windows) in HOSTS.items():
            parsed = parsed_rules(policy.rules(root, "worker", macos=macos, windows=windows))
            with self.subTest(host=host_name):
                for command in (
                        ["python3", "scripts/render-verify.py", "--target", "IRShapeDebug"],
                        ["fleet-jobs", "start", "render-verify", "--", "--target", "IRShapeDebug"],
                        ["fleet-run", "IRShapeDebug", "--auto-screenshot", "10"],
                        ["fleet-build", "--target", "IRShapeDebug"]):
                    self.assertEqual(decision(parsed, command), "allow", command)
                self.assertEqual(decision(parsed, leased),
                                 None if host_name == "neither" else "allow")

    def test_nothing_else_in_the_worktree_runs_outside_the_sandbox(self):
        root = Path("/work/.claude/worktrees/pool-1")
        parsed = parsed_rules(policy.rules(root, "worker", macos=False, windows=True))
        for command in (
                ["python3", "scripts/lint_comment_refs.py"],
                ["python3", "scripts/fleet/tests/test_fleet_codex.py"],
                ["bash", "scripts/fleet/tests/run_all.sh"],
                ["python3", "scripts/perf/ci_gate.py", "build"],
                ["python3", "-c", "print(1)"],
                ["bash", "-c", "x"],
                ["ir-acquire", "gpu", "--", "python3", "other.py"],
                ["ir-acquire", "gpu", "--", "python3", "scripts/perf/sun_hierarchy_probe.py"],
                ["ir-acquire", "gpu", "--", "python3", "scripts/render-verify.py"],
                ["ir-acquire", "gpu", "--", "bash", "-c", "x"],
                ["fleet-jobs", "start", "build", "--", "--target", "X"],
                ["powershell.exe", "-Command", "fleet-run IRShapeDebug"],
                [str(root / "scripts/fleet/fleet-help")],
                ["scripts/fleet/fleet-help"]):
            with self.subTest(command=command):
                self.assertIsNone(decision(parsed, command))
        self.assertIn("scripts/perf/ci_gate.py", policy.HOSTED_ONLY)
        self.assertIn("scripts/perf/sun_hierarchy_probe.py", policy.METAL_VALIDATORS)

    def test_no_rule_allows_a_bare_interpreter_or_a_directory(self):
        root = Path("/work/.claude/worktrees/pool-1")
        programs = ("python3", "python", "py", "bash", "sh", "zsh", "env", "powershell.exe",
                    "powershell", "pwsh", "cmd.exe", "cmd", "node", "perl", "luajit")
        for host_name, (macos, windows) in HOSTS.items():
            for role in ("worker", "merger", *policy.REVIEW_ROLES):
                parsed = parsed_rules(policy.rules(root, role, macos=macos, windows=windows))
                allowed = [pattern for pattern, verdict in parsed if verdict == "allow"]
                with self.subTest(host=host_name, role=role):
                    for program in programs:
                        self.assertIsNone(decision(parsed, [program]), program)
                        self.assertIsNone(decision(parsed, [program, "-c", "x"]), program)
                    for pattern in allowed:
                        # An interpreter is always followed by the one file it may run.
                        if pattern[0] in programs:
                            self.assertEqual(len(worktree_files(pattern[1:2], root)), 1, pattern)
                        for name in worktree_files(pattern, root):
                            self.assertTrue((codex.ROOT / name).is_file(), name)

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
                        launch_host(), \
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

    def posix_hook(self, **environ):
        """The hook command of a POSIX host, whatever host runs the suite."""
        with patch.object(codex, "os", SimpleNamespace(name="posix", environ=environ)), \
                patch.object(codex, "resolve_bash",
                             side_effect=AssertionError("a POSIX hook looks up no Bash")):
            return codex.quiet_hook_command()

    def windows_hook(self, **environ):
        """The hook command of a native Windows host, whatever host runs the suite."""
        with patch.object(codex, "os", SimpleNamespace(name="nt", environ=environ)), \
                patch.object(codex.sys, "executable", "C:/Program Files/Python/python3.exe"), \
                patch.object(codex, "resolve_bash", return_value=BASH):
            return codex.quiet_hook_command()

    def powershell_assignments(self, command):
        """name -> value of each `$env:NAME = '...';` a hook command opens with, in order."""
        found = re.findall(r"\$env:(\w+) = '((?:[^']|'')*)'; ", command)
        return {name: value.replace("''", "'") for name, value in found}

    def test_posix_hook_is_one_bash_command_line(self):
        command = self.posix_hook(IR_QUIET_OWNER="pool 1", IR_LOCK_ROOT="/locks with spaces")
        path = ":".join([codex.posix_path(codex.ROOT / "engine/tools/bin"),
                         codex.posix_path(codex.ROOT / "scripts/fleet"), "/usr/bin", "/bin"])
        hook = str(codex.ROOT / "scripts/fleet/fleet-quiet-wait")
        self.assertEqual(
            command,
            "IR_QUIET_OWNER='pool 1' IR_LOCK_ROOT='/locks with spaces' "
            f"PATH={shlex.quote(path)} {shlex.quote(hook)} --park-seconds 540")
        self.assertNotIn("$env:", command)
        self.assertEqual(self.posix_hook(),
                         f"IR_QUIET_OWNER='' IR_LOCK_ROOT='' PATH={shlex.quote(path)} "
                         f"{shlex.quote(hook)} --park-seconds 540")

    def test_windows_hook_path_keeps_a_python_directory_with_spaces(self):
        command = self.windows_hook(IR_QUIET_OWNER="pool 1", IR_LOCK_ROOT="C:/locks with spaces")
        assignments = self.powershell_assignments(command)
        self.assertEqual(list(assignments),
                         ["IR_QUIET_OWNER", "IR_LOCK_ROOT", "PATH", "PATHEXT"])
        self.assertEqual(assignments["IR_QUIET_OWNER"], "pool 1")
        self.assertEqual(assignments["IR_LOCK_ROOT"], "C:/locks with spaces")
        self.assertEqual(assignments["PATH"].split(";"), [
            str(codex.ROOT / "engine/tools/bin"), str(codex.ROOT / "scripts/fleet"),
            str(Path("C:/Program Files/Python")), str(Path(BASH).parent)])
        # Without PATHEXT PowerShell starts Bash detached and the hook gates nothing.
        self.assertEqual(assignments["PATHEXT"], host.WINDOWS_PATHEXT)
        # PowerShell reads neither `NAME=value command` nor an extensionless
        # script, so Bash is started by path on the POSIX spelling of the hook.
        hook = codex.posix_path(codex.ROOT / "scripts/fleet/fleet-quiet-wait")
        self.assertTrue(command.endswith(
            f"; & '{BASH}' {codex.powershell_literal(hook)} --park-seconds 540"), command)
        self.assertTrue(command.startswith("$env:IR_QUIET_OWNER = 'pool 1'; "), command)
        for name in ("IR_QUIET_OWNER", "IR_LOCK_ROOT", "PATH", "PATHEXT"):
            self.assertNotRegex(command, rf"(?<![:\w]){name}=")

    def test_windows_hook_doubles_an_apostrophe(self):
        command = self.windows_hook(IR_QUIET_OWNER="pool's 1", IR_LOCK_ROOT="C:/it's/locks")
        self.assertIn("$env:IR_QUIET_OWNER = 'pool''s 1'; ", command)
        self.assertIn("$env:IR_LOCK_ROOT = 'C:/it''s/locks'; ", command)
        assignments = self.powershell_assignments(command)
        self.assertEqual((assignments["IR_QUIET_OWNER"], assignments["IR_LOCK_ROOT"]),
                         ("pool's 1", "C:/it's/locks"))

    def test_windows_hook_survives_the_config_override(self):
        environ = {"IR_QUIET_OWNER": "pool's 1", "IR_LOCK_ROOT": "C:\\locks with spaces"}
        with patch.object(codex, "os", SimpleNamespace(name="nt", environ=environ)), \
                patch.object(codex, "resolve_bash", return_value=BASH):
            args = codex.command("gpt-6-astra", "xhigh", "/work", ["/work"], "task")
            expected = codex.quiet_hook_command()
        overrides = [args[i + 1] for i, flag in enumerate(args) if flag == "-c"]
        hook = tomllib.loads("\n".join(overrides))["hooks"]["PreToolUse"][0]["hooks"][0]
        self.assertEqual(hook["command"], expected)
        self.assertIn("$env:IR_LOCK_ROOT = 'C:\\locks with spaces'; ", hook["command"])
        self.assertEqual(hook["timeout"], 600)
        self.assertLessEqual(int(hook["command"].rsplit(" --park-seconds ", 1)[1]),
                             hook["timeout"] - 60)

    @unittest.skipUnless(os.name == "nt", "the PowerShell hook runs on native Windows alone")
    def test_windows_hook_starts_the_bash_hook_through_powershell(self):
        system = Path(os.environ["SystemRoot"]) / "System32"
        powershell = system / "WindowsPowerShell/v1.0/powershell.exe"
        if not powershell.is_file() or not shutil.which("bash"):
            self.skipTest("needs Windows PowerShell and a Bash on PATH")
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp).resolve() / "checkout root"
            hook = root / "scripts/fleet/fleet-quiet-wait"
            tool = root / "engine/tools/bin/ir-acquire"
            for path, body in ((tool, b"echo acquired\n"), (hook, (
                    b"printf '%s\\n' \"owner=$IR_QUIET_OWNER\" \"locks=$IR_LOCK_ROOT\" "
                    b"\"arguments=$*\" \"tool=$(ir-acquire)\"\n"))):
                path.parent.mkdir(parents=True)
                path.write_bytes(b"#!/usr/bin/env bash\n" + body)
            locks = str(root / "lock root")
            with patch.object(codex, "ROOT", root), patch.dict(
                    os.environ, {"IR_QUIET_OWNER": "pool's 1", "IR_LOCK_ROOT": locks}):
                command = codex.quiet_hook_command()
            # Nothing the hook needs is inherited: the command sets it all.
            environ = {key: value for key, value in os.environ.items()
                       if key.upper() not in ("IR_QUIET_OWNER", "IR_LOCK_ROOT", "PATHEXT")}
            environ["PATH"] = os.pathsep.join([str(system), str(powershell.parent)])
            done = subprocess.run([str(powershell), "-NoProfile", "-Command", command],
                                  capture_output=True, env=environ, cwd=temp, timeout=120,
                                  stdin=subprocess.DEVNULL)
        self.assertEqual((done.returncode, done.stderr), (0, b""))
        self.assertEqual(done.stdout.decode().replace("\r", "").splitlines(),
                         ["owner=pool's 1", f"locks={locks}", "arguments=--park-seconds 540",
                          "tool=acquired"])

    def test_quiet_wait_guidance_on_launch_and_resume(self):
        task = codex.prompt("worker", "live", "task:engine:123", "gpt-6.3-astra", "medium")
        env = {"IR_QUIET_OWNER": "pool-1", "IR_LOCK_ROOT": "/locks"}
        for resume, flags in (("", ["-C", "/work"]), ("abc", ["resume", "abc"])):
            with self.subTest(resume=resume), patch.dict(codex.os.environ, env, clear=True), \
                    patch.object(codex, "resolve_bash", return_value=BASH):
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
        posix = SimpleNamespace(name="posix", environ=env)
        with patch.object(codex, "os", posix), patch.object(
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
                        launch_host(), \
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
                with launch_host(), patch.object(codex.Path, "cwd", return_value=worktree), \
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
