"""Codex host facts: the CLI the adapter starts and the PowerShell tool shims.

No case starts the Codex CLI: every `codex` here is an empty file. The round
trip through PowerShell runs on native Windows alone and starts stub tools.
No case writes the fleet user's own shim home: each names one in a temporary
directory, and a case that computes the real one fails before it writes.
"""

import contextlib
import io
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
import threading
import unittest
from pathlib import Path
from unittest.mock import Mock, patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import fleet_codex_doctor as doctor
import fleet_codex_host as host

REAL_SHIM_HOME = Path(os.path.expanduser("~")) / host.SHIM_HOME
BOM = b"\xef\xbb\xbf"
SHEBANG = b"#!/usr/bin/env bash\n"
# An hour apart, in nanoseconds: far outside any filesystem's timestamp step.
OLD_NS = 1_600_000_000 * 10**9
NEW_NS = OLD_NS + 3600 * 10**9


def executable(path, data=b""):
    """A file `shutil.which` accepts on every host."""
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(data)
    path.chmod(0o755)
    return path


def reparsed(path):
    """MSYS2's Python joins an `iterdir` child with a backslash, and that
    spelling compares unequal to the same path until it is parsed again."""
    return Path(str(path))


def fake_bash(directory):
    """Both spellings, so the lookup finds one whatever the host's rules."""
    executable(directory / "bash")
    executable(directory / "bash.exe")
    return directory


class ReachedTheRealShimHome(AssertionError):
    pass


def setUpModule():
    real = host.shim_directory

    def guarded(bash, root=host.ROOT, environ=None):
        directory = real(bash, root, environ)
        if directory.parent == REAL_SHIM_HOME:
            raise ReachedTheRealShimHome(str(directory))
        return directory

    guard = patch.object(host, "shim_directory", guarded)
    guard.start()
    unittest.addModuleCleanup(guard.stop)


def shim_texts(directory):
    """name -> text of every file in a shim directory."""
    return {path.name: path.read_text(encoding="utf-8-sig")
            for path in sorted(Path(directory).iterdir())}


class Sandbox(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.temp = Path(temp.name).resolve()

    def tool_root(self, name="root", extra=None):
        """A checkout-shaped root: two tools, the helper, and files that are not
        tools. <extra> names one more tool, which tells two roots apart."""
        root = self.temp / name
        fleet, engine = root / "scripts/fleet", root / "engine/tools/bin"
        if extra:
            executable(fleet / extra, SHEBANG)
        executable(fleet / "fleet-alpha", SHEBANG)
        executable(fleet / "shared", SHEBANG + b"echo fleet\n")
        executable(fleet / Path(host.SHIM_EXEC).name, SHEBANG)
        executable(fleet / "fleet-lib.sh", SHEBANG)
        executable(fleet / "fleet_module.py", b"#!/usr/bin/env python3\n")
        (fleet / "notes").write_bytes(b"no shebang\n")
        (fleet / "empty").write_bytes(b"")
        (fleet / "legacy").mkdir()
        executable(engine / "ir-beta", b"#!/usr/bin/env python3\n")
        executable(engine / "shared", SHEBANG + b"echo engine\n")
        (engine / "table.toml").write_bytes(b"[x]\n")
        return root


class CodexExecutable(Sandbox):
    def setUp(self):
        super().setUp()
        self.empty = self.temp / "empty-path"
        self.empty.mkdir()
        self.local = self.temp / "local-app-data"
        self.builds = self.local / "OpenAI/Codex/bin"
        self.builds.mkdir(parents=True)

    def test_the_host_decides_the_default_mode(self):
        self.assertEqual(host.is_windows(), os.name == "nt")
        build = executable(self.builds / "0a1b/codex.exe")
        environ = {"PATH": str(self.empty), "LOCALAPPDATA": str(self.local)}
        with patch.object(host, "is_windows", return_value=True):
            self.assertEqual(Path(host.codex_executable(environ)), build)
        with patch.object(host, "is_windows", return_value=False):
            self.assertIsNone(host.codex_executable(environ))

    def test_an_override_file_is_the_answer(self):
        stub = executable(self.temp / "stub/codex")
        executable(self.temp / "bin/codex.exe")
        environ = {"FLEET_CODEX_BIN": str(stub), "PATH": str(self.temp / "bin")}
        for windows in (True, False):
            with self.subTest(windows=windows):
                self.assertEqual(host.codex_executable(environ, windows=windows), str(stub))

    def test_a_missing_override_has_no_fallback(self):
        executable(self.temp / "bin/codex")
        executable(self.temp / "bin/codex.exe")
        executable(self.builds / "0a1b/codex.exe")
        for override in (self.temp / "no-such-codex", self.temp / "bin"):
            environ = {"FLEET_CODEX_BIN": str(override), "PATH": str(self.temp / "bin"),
                       "LOCALAPPDATA": str(self.local)}
            for windows in (True, False):
                with self.subTest(override=override.name, windows=windows):
                    self.assertIsNone(host.codex_executable(environ, windows=windows))

    def test_windows_does_not_take_npm_shims_for_the_cli(self):
        shims = self.temp / "npm"
        executable(shims / "codex", SHEBANG)
        executable(shims / "codex.cmd", b"@echo off\r\n")
        # The lookup the adapter must not use: it accepts either file.
        self.assertTrue(shutil.which("codex", path=str(shims)))
        environ = {"PATH": str(shims), "LOCALAPPDATA": str(self.local)}
        self.assertIsNone(host.codex_executable(environ, windows=True))

    def test_windows_finds_an_executable_on_path(self):
        found = executable(self.temp / "bin/codex.exe")
        environ = {"PATH": os.pathsep.join([str(self.empty), str(found.parent)])}
        self.assertEqual(Path(host.codex_executable(environ, windows=True)), found)

    def test_windows_takes_the_newest_app_build(self):
        first = executable(self.builds / "aaaa1111/codex.exe")
        second = executable(self.builds / "bbbb2222/codex.exe")
        (self.builds / "cccc3333").mkdir()
        environ = {"PATH": str(self.empty), "LOCALAPPDATA": str(self.local)}
        for newest, older in ((first, second), (second, first)):
            os.utime(newest, ns=(NEW_NS, NEW_NS))
            os.utime(older, ns=(OLD_NS, OLD_NS))
            with self.subTest(newest=newest.parent.name):
                self.assertEqual(Path(host.codex_executable(environ, windows=True)), newest)

    def test_windows_path_beats_the_app_directory(self):
        on_path = executable(self.temp / "bin/codex.exe")
        executable(self.builds / "aaaa1111/codex.exe")
        environ = {"PATH": str(on_path.parent), "LOCALAPPDATA": str(self.local)}
        self.assertEqual(Path(host.codex_executable(environ, windows=True)), on_path)

    def test_windows_without_an_app_directory_finds_nothing(self):
        executable(self.builds / "aaaa1111/codex.exe")
        for environ in ({"PATH": str(self.empty)},
                        {"PATH": str(self.empty), "LOCALAPPDATA": ""},
                        {"PATH": str(self.empty), "LOCALAPPDATA": str(self.temp / "absent")}):
            with self.subTest(environ=sorted(environ)):
                self.assertIsNone(host.codex_executable(environ, windows=True))

    @unittest.skipIf(os.name == "nt", "Windows shutil.which cannot see an extensionless file")
    def test_posix_finds_an_extensionless_executable(self):
        found = executable(self.temp / "bin/codex")
        executable(self.temp / "other/codex.exe")
        executable(self.builds / "aaaa1111/codex.exe")
        environ = {"PATH": str(found.parent), "LOCALAPPDATA": str(self.local)}
        self.assertEqual(host.codex_executable(environ, windows=False), str(found))
        environ["PATH"] = str(self.temp / "other")
        self.assertIsNone(host.codex_executable(environ, windows=False))

    def test_argv0_is_the_resolved_cli_or_the_bare_name(self):
        stub = executable(self.temp / "stub/codex")
        with patch.object(host, "is_windows", return_value=False):
            self.assertEqual(host.codex_argv0({"FLEET_CODEX_BIN": str(stub)}), str(stub))
            self.assertEqual(host.codex_argv0({"FLEET_CODEX_BIN": str(self.temp / "absent")}),
                             "codex")

    def test_argv0_on_windows_is_a_cli_no_other_account_can_change(self):
        stub = executable(self.temp / "stub/codex.exe")
        environ = {"FLEET_CODEX_BIN": str(stub)}
        with patch.object(host, "is_windows", return_value=True), \
                patch.object(host, "user_sid", return_value="S-1-5-21-1-1001"):
            with patch.object(host, "access_text", return_value="O:SYD:(A;;FA;;;SY)"):
                self.assertEqual(host.codex_argv0(environ), str(stub))
            with patch.object(host, "access_text", return_value="O:SYD:(A;;FA;;;WD)"), \
                    self.assertRaisesRegex(ValueError, "this CLI was not started"):
                host.codex_argv0(environ)
            # Windows would look for a bare name in the current directory first.
            with self.assertRaisesRegex(ValueError, "^codex CLI is not installed"):
                host.codex_argv0({"FLEET_CODEX_BIN": str(self.temp / "absent")})

    def test_the_startable_cli_is_judged_on_windows_alone(self):
        stub = executable(self.temp / "stub/codex.exe")
        environ = {"FLEET_CODEX_BIN": str(stub)}
        missing = {"FLEET_CODEX_BIN": str(self.temp / "absent")}
        for windows in (True, False):
            with self.subTest(windows=windows), \
                    patch.object(host, "is_windows", return_value=windows), \
                    patch.object(host, "user_sid", return_value="S-1-5-21-1-1001"), \
                    patch.object(host, "access_text",
                                 return_value="O:SYD:(A;;FA;;;WD)") as read:
                if windows:
                    with self.assertRaisesRegex(ValueError, "this CLI was not started"):
                        host.startable_codex(environ)
                else:
                    self.assertEqual(host.startable_codex(environ), str(stub))
                    read.assert_not_called()
                with self.assertRaisesRegex(ValueError, "^codex CLI is not installed"):
                    host.startable_codex(missing)

    def test_require_codex_names_a_missing_cli(self):
        stub = executable(self.temp / "stub/codex")
        self.assertEqual(host.require_codex({"FLEET_CODEX_BIN": str(stub)}), str(stub))
        with self.assertRaisesRegex(ValueError, "^codex CLI is not installed"):
            host.require_codex({"FLEET_CODEX_BIN": str(self.temp / "absent")})

    def test_the_process_environment_is_the_default(self):
        stub = executable(self.temp / "stub/codex")
        with patch.dict(os.environ, {"FLEET_CODEX_BIN": str(stub)}), \
                patch.object(host, "is_windows", return_value=False):
            self.assertEqual(host.codex_executable(), str(stub))
            self.assertEqual(host.codex_argv0(), str(stub))
            self.assertEqual(host.require_codex(), str(stub))
        with patch.dict(os.environ, {"FLEET_CODEX_BIN": str(self.temp / "absent")}), \
                patch.object(host, "is_windows", return_value=False):
            self.assertIsNone(host.codex_executable())
            self.assertEqual(host.codex_argv0(), "codex")
            with self.assertRaisesRegex(ValueError, "^codex CLI is not installed"):
                host.require_codex()


class Spellings(unittest.TestCase):
    def test_posix_path_spells_a_drive_without_a_colon(self):
        self.assertEqual(host.posix_path("C:/repo/engine/tools/bin"), "/c/repo/engine/tools/bin")
        self.assertEqual(host.posix_path("Z:/Program Files/Git"), "/z/Program Files/Git")
        self.assertEqual(host.posix_path("/repo/scripts/fleet"), "/repo/scripts/fleet")
        self.assertEqual(host.posix_path(Path("scripts/fleet")), "scripts/fleet")
        if os.name == "nt":
            self.assertEqual(host.posix_path(r"D:\repo\scripts"), "/d/repo/scripts")

    def test_powershell_literal_doubles_an_apostrophe(self):
        self.assertEqual(host.powershell_literal("plain"), "'plain'")
        self.assertEqual(host.powershell_literal("it's"), "'it''s'")
        self.assertEqual(host.powershell_literal("''"), "''''''")
        self.assertEqual(host.powershell_literal(""), "''")
        self.assertEqual(host.powershell_literal('$HOME; "x" `n'), "'$HOME; \"x\" `n'")
        self.assertEqual(host.powershell_literal(Path("tool")), "'tool'")


class FleetTools(Sandbox):
    def test_tools_are_the_extensionless_shebang_scripts(self):
        root = self.tool_root()
        tools = host.fleet_tools(root)
        self.assertEqual(list(tools), ["fleet-alpha", "shared", "ir-beta"])
        self.assertEqual(reparsed(tools["fleet-alpha"]), root / "scripts/fleet/fleet-alpha")
        self.assertEqual(reparsed(tools["ir-beta"]), root / "engine/tools/bin/ir-beta")

    def test_the_first_directory_wins_a_shared_name(self):
        root = self.tool_root()
        self.assertEqual(host.TOOL_DIRS, ("scripts/fleet", "engine/tools/bin"))
        self.assertEqual(reparsed(host.fleet_tools(root)["shared"]),
                         root / "scripts/fleet/shared")

    def test_the_checkout_carries_the_helper_and_the_probe_tool(self):
        tools = host.fleet_tools()
        helper = host.ROOT / host.SHIM_EXEC
        self.assertEqual(helper.read_bytes()[:len(SHEBANG)], SHEBANG)
        self.assertNotIn(helper.name, tools)
        self.assertIn(doctor.SHELL_PROBE_TOOL, tools)
        # The three families the Windows launch prompt calls PowerShell commands.
        self.assertIn("gh", tools)
        for prefix in ("fleet-", "ir-"):
            self.assertTrue(any(name.startswith(prefix) for name in tools), prefix)
        for name, path in tools.items():
            self.assertTrue(path.is_file(), name)


class WriteShims(Sandbox):
    def shim_text(self, path):
        data = path.read_bytes()
        self.assertEqual(data[:3], BOM, path.name)
        return data[3:].decode("utf-8")

    def test_one_shim_per_tool_names_bash_the_helper_and_the_tool(self):
        root = self.tool_root()
        directory = self.temp / "state/nested/codex-shims"
        self.assertEqual(host.write_shims(directory, "C:/msys64/usr/bin/bash.exe", root),
                         directory)
        self.assertEqual(sorted(path.name for path in directory.iterdir()),
                         ["fleet-alpha.ps1", "ir-beta.ps1", "shared.ps1"])
        helper = host.posix_path(root / host.SHIM_EXEC)
        for name, tool in host.fleet_tools(root).items():
            with self.subTest(tool=name):
                text = self.shim_text(directory / f"{name}.ps1")
                self.assertIn(f"& 'C:/msys64/usr/bin/bash.exe' '{helper}' "
                              f"'{host.posix_path(tool)}'\n", text)
                self.assertIn(f"$env:{host.ARGV_VARIABLE} = $encoded\n", text)
                # The refusal is ahead of the assignment and names this tool.
                refusal = text.index(f"if ($encoded.Length -gt {host.ARGV_LIMIT}) {{")
                self.assertLess(refusal, text.index(f"$env:{host.ARGV_VARIABLE} = "))
                self.assertIn(f'WriteLine("{name}: the arguments encode to ', text)
                self.assertIn(f"and a shim carries {host.ARGV_LIMIT}; ", text)
                # Ahead of the call: without PATHEXT PowerShell does not wait for Bash.
                self.assertLess(text.index(f"$env:PATHEXT = '{host.WINDOWS_PATHEXT};'"),
                                text.index("& 'C:/msys64/usr/bin/bash.exe' "))
                self.assertNotIn("\r", text)

    def test_a_path_with_an_apostrophe_stays_one_literal(self):
        root = self.tool_root()
        directory = host.write_shims(self.temp / "shims", "C:/it's here/bash.exe", root)
        self.assertIn("& 'C:/it''s here/bash.exe' '",
                      self.shim_text(directory / "fleet-alpha.ps1"))

    def test_a_stale_shim_is_removed_and_other_files_stay(self):
        root = self.tool_root()
        directory = self.temp / "shims"
        directory.mkdir()
        (directory / "fleet-retired.ps1").write_text("stale")
        (directory / "notes.txt").write_text("kept")
        host.write_shims(directory, "bash", root)
        self.assertEqual(sorted(path.name for path in directory.iterdir()),
                         ["fleet-alpha.ps1", "ir-beta.ps1", "notes.txt", "shared.ps1"])

    def test_an_unchanged_shim_is_not_rewritten(self):
        root = self.tool_root()
        directory = host.write_shims(self.temp / "shims", "bash", root)
        shims = sorted(directory.iterdir())
        before = {path: path.read_bytes() for path in shims}
        for path in shims:
            os.utime(path, ns=(OLD_NS, OLD_NS))
        host.write_shims(directory, "bash", root)
        self.assertEqual(sorted(directory.iterdir()), shims)
        for path in shims:
            with self.subTest(shim=path.name):
                self.assertEqual(path.stat().st_mtime_ns, OLD_NS)
                self.assertEqual(path.read_bytes(), before[path])

    def test_a_changed_shim_is_replaced_without_leftovers(self):
        root = self.tool_root()
        directory = host.write_shims(self.temp / "shims", "bash", root)
        shims = sorted(directory.iterdir())
        for path in shims:
            os.utime(path, ns=(OLD_NS, OLD_NS))
        host.write_shims(directory, "C:/other/bash.exe", root)
        self.assertEqual(sorted(directory.iterdir()), shims)
        for path in shims:
            with self.subTest(shim=path.name):
                self.assertNotEqual(path.stat().st_mtime_ns, OLD_NS)
                self.assertIn("& 'C:/other/bash.exe' ", self.shim_text(path))


    def test_concurrent_writers_leave_whole_identical_shims(self):
        root = self.tool_root()
        expected = host.write_shims(self.temp / "reference", "bash", root)
        directory = self.temp / "shims"
        writers, failures = 8, []
        start = threading.Barrier(writers)

        def write():
            try:
                start.wait(timeout=30)
                for _ in range(5):
                    host.write_shims(directory, "bash", root)
            except Exception as exc:
                failures.append(exc)

        threads = [threading.Thread(target=write) for _ in range(writers)]
        for thread in threads:
            thread.start()
        for thread in threads:
            thread.join(timeout=60)
        self.assertEqual(failures, [])
        self.assertEqual({path.name: path.read_bytes() for path in directory.iterdir()},
                         {path.name: path.read_bytes() for path in expected.iterdir()})


class ResolveBash(Sandbox):
    def setUp(self):
        super().setUp()
        self.good = fake_bash(self.temp / "msys/usr/bin")
        self.system_root = self.temp / "Windows"
        self.launcher = fake_bash(self.system_root / "System32")
        self.empty = self.temp / "empty-path"
        self.empty.mkdir()

    def environ(self, *entries):
        return {"PATH": os.pathsep.join(map(str, entries)), "SystemRoot": str(self.system_root)}

    def test_a_bash_outside_the_system_directory_is_accepted(self):
        for entries in ((self.good,), (self.empty, self.good, self.launcher)):
            with self.subTest(entries=len(entries)):
                found = host.resolve_bash(self.environ(*entries))
                self.assertEqual(Path(found).parent, self.good)

    def test_no_bash_on_path_is_an_error(self):
        with self.assertRaisesRegex(ValueError, "no bash on PATH"):
            host.resolve_bash(self.environ(self.empty))

    def test_the_wsl_launcher_is_refused(self):
        with self.assertRaisesRegex(ValueError, "WSL launcher"):
            host.resolve_bash(self.environ(self.launcher, self.good))

    def test_the_process_environment_is_the_default(self):
        with patch.dict(os.environ, self.environ(self.good)):
            self.assertEqual(Path(host.resolve_bash()).parent, self.good)
        with patch.dict(os.environ, self.environ(self.launcher, self.good)):
            with self.assertRaisesRegex(ValueError, "WSL launcher"):
                host.resolve_bash()

    @unittest.skipUnless(os.name == "nt", "the WSL launcher is a native Windows file")
    def test_the_hosts_own_launcher_is_refused(self):
        system = Path(os.environ["SystemRoot"]) / "System32"
        if not (system / "bash.exe").is_file():
            self.skipTest("this host has no WSL launcher")
        environ = {"PATH": os.pathsep.join([str(system), str(self.good)]),
                   "SystemRoot": os.environ["SystemRoot"].swapcase()}
        with self.assertRaisesRegex(ValueError, "WSL launcher"):
            host.resolve_bash(environ)


class ShimDirectory(Sandbox):
    def setUp(self):
        super().setUp()
        self.home = self.temp / "shim home"
        self.environ = {"FLEET_CODEX_SHIM_HOME": str(self.home)}
        self.one, self.two = self.temp / "one", self.temp / "two"
        for root in (self.one, self.two):
            (root / "scripts").mkdir(parents=True)

    def test_one_directory_per_tool_checkout_and_bash(self):
        one = host.shim_directory("C:/a/bash.exe", self.one, self.environ)
        self.assertEqual(one, host.shim_directory("C:/a/bash.exe", self.one, self.environ))
        self.assertEqual(one.parent, self.home)
        self.assertRegex(one.name, "^[0-9a-f]{16}$")
        others = [host.shim_directory(bash, root, self.environ)
                  for bash, root in (("C:/a/bash.exe", self.two), ("C:/b/bash.exe", self.one),
                                     ("C:/b/bash.exe", self.two))]
        self.assertEqual(len({one, *others}), 4)
        self.assertEqual({path.parent for path in others}, {self.home})

    def test_another_spelling_of_the_checkout_is_the_same_directory(self):
        one = host.shim_directory("bash", self.one, self.environ)
        for spelling in (str(self.one), self.one / "scripts" / "..", str(self.one) + os.sep):
            with self.subTest(spelling=str(spelling)):
                self.assertEqual(host.shim_directory("bash", spelling, self.environ), one)

    def test_the_default_home_is_in_the_users_fleet_directory(self):
        user = self.temp / "user"
        with patch.object(host.Path, "home", return_value=user):
            for environ in ({}, {"FLEET_CODEX_SHIM_HOME": ""}):
                with self.subTest(environ=environ):
                    default = host.shim_directory("bash", self.one, environ)
                    self.assertEqual(default.parent, user / ".fleet" / "codex-shims")
            moved = host.shim_directory("bash", self.one, self.environ)
        self.assertEqual((moved.parent, moved.name), (self.home, default.name))

    def test_the_process_environment_is_the_default(self):
        with patch.dict(os.environ, {"FLEET_CODEX_SHIM_HOME": str(self.temp / "from process")}):
            self.assertEqual(host.shim_directory("bash", self.one).parent,
                             self.temp / "from process")

    def test_naming_a_directory_creates_nothing(self):
        host.shim_directory("bash", self.one, self.environ)
        self.assertFalse(self.home.exists())


class LaunchEnvironment(Sandbox):
    def setUp(self):
        super().setUp()
        self.good = fake_bash(self.temp / "msys/usr/bin")
        self.system_root = self.temp / "Windows"
        self.home = self.temp / "shim home"
        self.environ = {"PATH": os.pathsep.join([str(self.good), str(self.temp / "other")]),
                        "SystemRoot": str(self.system_root), "FLEET_ROLE": "worker",
                        "FLEET_CODEX_SHIM_HOME": str(self.home)}

    def shims(self, root, environ=None):
        environ = environ or self.environ
        return host.shim_directory(host.resolve_bash(environ), root, environ)

    def test_a_posix_host_gets_an_equal_copy_and_no_shims(self):
        before = dict(self.environ)
        env = host.launch_environment(self.environ, self.tool_root(), windows=False)
        self.assertEqual(env, before)
        self.assertIsNot(env, self.environ)
        self.assertEqual(self.environ, before)
        self.assertFalse(self.home.exists())

    def test_windows_leads_path_with_the_shims_and_keeps_a_login_shell_in_place(self):
        before = dict(self.environ)
        root = self.tool_root()
        env = host.launch_environment(self.environ, root, windows=True)
        shims = self.shims(root)
        self.assertEqual(shims.parent, self.home)
        self.assertEqual(env["PATH"], str(shims) + os.pathsep + before["PATH"])
        self.assertEqual(env["CHERE_INVOKING"], "1")
        self.assertEqual(env["MSYS2_PATH_TYPE"], "inherit")
        kept = ("SystemRoot", "FLEET_ROLE", "FLEET_CODEX_SHIM_HOME")
        self.assertEqual({key: env[key] for key in kept}, {key: before[key] for key in kept})
        self.assertEqual(self.environ, before)
        self.assertEqual([path.name for path in self.home.iterdir()], [shims.name])
        texts = shim_texts(shims)
        self.assertEqual(sorted(texts), ["fleet-alpha.ps1", "ir-beta.ps1", "shared.ps1"])
        bash = host.powershell_literal(host.resolve_bash(before))
        self.assertIn(f"& {bash} ", texts["fleet-alpha.ps1"])

    def test_windows_refuses_the_wsl_launcher_before_writing_shims(self):
        launcher = fake_bash(self.system_root / "System32")
        self.environ["PATH"] = os.pathsep.join([str(launcher), str(self.good)])
        with self.assertRaisesRegex(ValueError, "WSL launcher"):
            host.launch_environment(self.environ, self.tool_root(), windows=True)
        self.assertFalse(self.home.exists())

    def test_the_host_decides_the_default_mode(self):
        root = self.tool_root()
        with patch.object(host, "is_windows", return_value=False):
            self.assertEqual(host.launch_environment(self.environ, root), self.environ)
        self.assertFalse(self.home.exists())
        with patch.object(host, "is_windows", return_value=True):
            env = host.launch_environment(self.environ, root)
        self.assertEqual(Path(env["PATH"].split(os.pathsep)[0]), self.shims(root))

    def test_a_launch_that_names_no_home_writes_the_users_fleet_directory(self):
        del self.environ["FLEET_CODEX_SHIM_HOME"]
        user = self.temp / "user"
        root = self.tool_root()
        with patch.object(host.Path, "home", return_value=user):
            env = host.launch_environment(self.environ, root, windows=True)
            shims = self.shims(root)
        self.assertEqual(shims.parent, user / ".fleet" / "codex-shims")
        self.assertEqual(Path(env["PATH"].split(os.pathsep)[0]), shims)
        self.assertEqual(sorted(shim_texts(shims)),
                         ["fleet-alpha.ps1", "ir-beta.ps1", "shared.ps1"])

    def test_the_checkout_is_the_default_tool_source(self):
        env = host.launch_environment(self.environ, windows=True)
        shims = Path(env["PATH"].split(os.pathsep)[0])
        self.assertEqual(shims, self.shims(host.ROOT))
        self.assertEqual(sorted(path.stem for path in shims.iterdir()), sorted(host.fleet_tools()))


class RealShimHome(Sandbox):
    def test_a_case_that_names_no_shim_home_is_stopped_before_it_writes(self):
        def listing():
            if not REAL_SHIM_HOME.is_dir():
                return None
            return sorted(path.name for path in REAL_SHIM_HOME.iterdir())

        before = listing()
        environ = {"PATH": str(fake_bash(self.temp / "msys/usr/bin")),
                   "SystemRoot": str(self.temp / "Windows")}
        with self.assertRaises(ReachedTheRealShimHome):
            host.launch_environment(environ, self.tool_root(), windows=True)
        self.assertEqual(listing(), before)


class OverlappingLaunches(Sandbox):
    """Sessions of two tool checkouts start together on one host."""

    def setUp(self):
        super().setUp()
        good = fake_bash(self.temp / "msys/usr/bin")
        self.home = self.temp / "shim home"
        self.environ = {"PATH": str(good), "SystemRoot": str(self.temp / "Windows"),
                        "FLEET_CODEX_SHIM_HOME": str(self.home)}
        self.roots = {name: self.tool_root(name, extra=f"fleet-only-{name}")
                      for name in ("one", "two")}

    def launch(self, name):
        env = host.launch_environment(self.environ, self.roots[name], windows=True)
        return Path(env["PATH"].split(os.pathsep)[0])

    def assert_own_shims(self, name, directory):
        """Every file is a whole shim for <name>'s tools, naming <name>'s root alone."""
        root = self.roots[name]
        other = self.roots["two" if name == "one" else "one"]
        texts = shim_texts(directory)
        self.assertEqual(sorted(texts), ["fleet-alpha.ps1", f"fleet-only-{name}.ps1",
                                         "ir-beta.ps1", "shared.ps1"])
        helper = host.posix_path(root / host.SHIM_EXEC)
        for tool, path in host.fleet_tools(root).items():
            with self.subTest(root=name, tool=tool):
                text = texts[f"{tool}.ps1"]
                self.assertIn(f" '{helper}' '{host.posix_path(path)}'\n", text)
                self.assertTrue(text.endswith("\nexit $status\n"), text[-80:])
                self.assertNotIn(host.posix_path(other) + "/", text)

    def test_interleaved_launches_keep_one_directory_per_checkout(self):
        directories = {}
        for name in ("one", "two", "one", "two"):
            directory = self.launch(name)
            self.assertEqual(directories.setdefault(name, directory), directory)
        self.assertNotEqual(directories["one"], directories["two"])
        self.assertEqual(sorted(path.name for path in self.home.iterdir()),
                         sorted(path.name for path in directories.values()))
        for name, directory in directories.items():
            self.assert_own_shims(name, directory)

    def test_concurrent_launches_keep_one_directory_per_checkout(self):
        sessions = [name for _ in range(4) for name in ("one", "two")]
        start = threading.Barrier(len(sessions))
        directories, failures = {"one": set(), "two": set()}, []

        def session(name):
            try:
                start.wait(timeout=30)
                for _ in range(5):
                    directories[name].add(self.launch(name))
            except Exception as exc:
                failures.append(exc)

        threads = [threading.Thread(target=session, args=(name,)) for name in sessions]
        for thread in threads:
            thread.start()
        for thread in threads:
            thread.join(timeout=120)
        self.assertEqual(failures, [])
        self.assertEqual([len(found) for found in directories.values()], [1, 1])
        self.assertNotEqual(directories["one"], directories["two"])
        for name, found in directories.items():
            self.assert_own_shims(name, found.pop())

    def test_a_stale_shim_is_removed_from_its_own_directory_alone(self):
        one, two = self.launch("one"), self.launch("two")
        for directory in (one, two):
            (directory / "fleet-retired.ps1").write_text("stale")
        for path in two.iterdir():
            os.utime(path, ns=(OLD_NS, OLD_NS))
        kept = {path.name: path.read_bytes() for path in two.iterdir()}
        self.assertEqual(self.launch("one"), one)
        self.assert_own_shims("one", one)
        self.assertEqual({path.name: path.read_bytes() for path in two.iterdir()}, kept)
        self.assertEqual({path.stat().st_mtime_ns for path in two.iterdir()}, {OLD_NS})
        self.assertEqual(self.launch("two"), two)
        self.assert_own_shims("two", two)


class ProtectedPaths(Sandbox):
    def setUp(self):
        super().setUp()
        self.home = self.temp / "shim home"
        self.environ = {"PATH": str(fake_bash(self.temp / "msys/usr/bin")),
                        "SystemRoot": str(self.temp / "Windows"),
                        "FLEET_CODEX_SHIM_HOME": str(self.home)}

    @staticmethod
    def as_paths(protected):
        return {key: [Path(value) for value in values] for key, values in protected.items()}

    def behind(self, shims, **environ):
        """A launch environment: <shims> leads PATH and the Bash is behind it."""
        return {**self.environ, "PATH": os.pathsep.join([str(shims), self.environ["PATH"]]),
                **environ}

    def test_names_every_shim_every_shared_tool_file_and_their_folders(self):
        root = self.tool_root()
        for name in ("scripts/fleet/__pycache__/fleet_module.pyc", "scripts/fleet/legacy/old.sh",
                     "engine/tools/lib/quiet.py",
                     # `ir-build` starts this by path.
                     "engine/tools/py/ir_build_record.py",
                     # A suite runs from the worktree, inside the sandbox.
                     "scripts/fleet/tests/test_alpha.py", "scripts/fleet/tests/deep/fixture"):
            executable(root / name)
        env = host.launch_environment(self.environ, root, windows=True)
        bash = Path(host.resolve_bash(self.environ))
        shims = host.shim_directory(str(bash), root, self.environ)
        cli = self.temp / "cli folder/codex.exe"
        protected = host.protected_paths(env, str(cli), root)
        fleet, engine = root / "scripts/fleet", root / "engine/tools"
        self.assertEqual(self.as_paths(protected), {
            # Windows grants each file apart from its folder, so each is named:
            # every shim, the Bash each one starts, every tool, and what the
            # tools source, import or start by path.
            "files": [*(shims / f"{name}.ps1" for name in ("fleet-alpha", "fleet-help",
                                                           "ir-beta", "shared")),
                      bash,
                      *(fleet / name for name in (
                          "empty", "fleet-alpha", "fleet-codex-shim-exec", "fleet-lib.sh",
                          "fleet_module.py", "notes", "shared", "__pycache__/fleet_module.pyc",
                          "legacy/old.sh")),
                      *(engine / "bin" / name for name in ("ir-beta", "shared", "table.toml")),
                      engine / "lib/quiet.py", engine / "py/ir_build_record.py", cli],
            "folders": [shims, bash.parent, fleet, fleet / "__pycache__", fleet / "legacy",
                        engine / "bin", engine / "lib", engine / "py", cli.parent],
            "parents": [self.home]})
        for values in protected.values():
            for value in values:
                self.assertIsInstance(value, str)

    def test_the_first_path_entry_is_read_as_the_shim_directory(self):
        # A Bash in the first entry is not the one a shim starts: the launch
        # resolved it before that entry led PATH.
        first = fake_bash(self.temp / "first entry")
        protected = self.as_paths(host.protected_paths(
            self.behind(first), "cli/codex.exe", Path("checkout")))
        self.assertEqual(protected["folders"][0], first)
        self.assertEqual(protected["files"][0].parent, first)
        self.assertEqual(protected["parents"], [first.parent])
        bash = Path(host.resolve_bash(self.environ))
        self.assertEqual((protected["files"][1], protected["folders"][1]), (bash, bash.parent))
        self.assertNotEqual(bash.parent, first)

    def test_a_launch_with_no_bash_behind_the_shims_names_no_set(self):
        with self.assertRaisesRegex(ValueError, "no bash on PATH"):
            host.protected_paths({"PATH": os.pathsep.join(["shims", str(self.temp / "empty")])},
                                 "cli/codex.exe", Path("checkout"))

    SHIM_COMMAND = re.compile(r"^& '((?:[^']|'')*)' '((?:[^']|'')*)' '((?:[^']|'')*)'$", re.M)

    @staticmethod
    def native(path):
        """A path a shim names, in the spelling this host's Python compares."""
        if os.name == "nt":
            path = re.sub(r"^/([a-z])/", lambda drive: f"{drive[1].upper()}:/", path)
        return os.path.normcase(os.path.abspath(path))

    def test_the_set_holds_the_three_paths_every_shim_names(self):
        root = self.tool_root()
        env = host.launch_environment(self.environ, root, windows=True)
        protected = host.protected_paths(env, str(self.temp / "cli folder/codex.exe"), root)
        files = {self.native(path) for path in protected["files"]}
        folders = {self.native(path) for path in protected["folders"]}
        shims = sorted(Path(env["PATH"].split(os.pathsep)[0]).glob("*.ps1"))
        named = set()
        for shim in shims:
            commands = self.SHIM_COMMAND.findall(shim.read_text(encoding="utf-8-sig"))
            self.assertEqual(len(commands), 1, shim)
            for word in commands[0]:
                path = self.native(word.replace("''", "'"))
                named.add(path)
                with self.subTest(shim=shim.name, names=path):
                    self.assertIn(path, files)
                    self.assertIn(os.path.dirname(path), folders)
        # One Bash and one helper for every shim, and a tool for each.
        self.assertEqual(len(named), 2 + len(shims))
        self.assertIn(self.native(host.resolve_bash(self.environ)), named)

    def test_every_path_is_there_after_a_launch_from_the_checkout(self):
        # A missing file or folder would read as one the sandbox cannot write.
        env = host.launch_environment(self.environ, windows=True)
        protected = self.as_paths(host.protected_paths(env, sys.executable))
        for directory in host.SHARED_CODE:
            self.assertIn(host.ROOT / directory, protected["folders"])
        names = {path.name for path in protected["files"]}
        for name in ("fleet-claim", "fleet-claim.ps1", "gh", "gh.ps1", "fleet-common.sh",
                     "fleet_github.py", "ir-acquire", "ir-acquire.ps1", "quiet_window.py",
                     "ir_build_record.py"):
            self.assertIn(name, names)
        tests = host.ROOT / "scripts/fleet/tests"
        self.assertEqual([path for path in protected["files"] + protected["folders"]
                          if path == tests or tests in path.parents], [])
        for path in protected["files"]:
            self.assertTrue(path.is_file(), path)
        for path in protected["folders"] + protected["parents"]:
            self.assertTrue(path.is_dir(), path)

    # Windows takes 32767 characters, and the sandbox starts the command again.
    COMMAND_LINE = 32767 // 2

    def command_lines(self, protected):
        """(every command line the launch's sandbox checks start, as Windows
        receives it; what the protection probe reads on standard input)."""
        roots = [str(self.temp / "worktree root"), str(self.temp / "state dir")]
        judged = {"files": len(protected["files"]),
                  "folders": len({*protected["folders"], *protected["parents"]})}
        answers = [
            Mock(returncode=0, stderr="",
                 stdout=json.dumps([{"path": root, "ok": True} for root in roots])),
            Mock(returncode=0, stderr="",
                 stdout=json.dumps(dict(judged, allowed=[], undecided=[], refused=1))),
            Mock(returncode=0, stderr=b"", stdout=b"fleet-help\n")]
        with patch.object(doctor.subprocess, "run", side_effect=answers) as run:
            doctor.probe(self.temp, roots, "C:/app/codex.exe")
            doctor.probe_shell(self.temp, roots, {}, protected, "C:/app/codex.exe")
        self.assertEqual(len(run.call_args_list), 3)
        return ([subprocess.list2cmdline(call.args[0]) for call in run.call_args_list],
                run.call_args_list[1].kwargs["input"])

    def test_no_command_line_of_the_launch_holds_the_files_of_this_checkout(self):
        shims = self.temp / "a fleet user's home/codex-shims/0123456789abcdef"
        host.write_shims(shims, host.resolve_bash(self.environ))
        protected = host.protected_paths(self.behind(shims), sys.executable)
        self.assertGreater(len(protected["files"]), 200)
        lines, listing = self.command_lines(protected)
        for line in lines:
            self.assertLess(len(line), self.COMMAND_LINE)
            self.assertNotIn("fleet-claim", line)
        # Every file is in what the probe reads instead.
        self.assertEqual(sum(len(names) for _folder, names in json.loads(listing)["files"]),
                         len(protected["files"]))

    def test_twice_the_tool_files_add_nothing_to_a_command_line(self):
        root = self.tool_root()

        def launch_with(tools):
            for index in range(tools):
                executable(root / f"scripts/fleet/fleet-tool-{index:04d}", SHEBANG)
            env = host.launch_environment(self.environ, root, windows=True)
            protected = host.protected_paths(env, str(self.temp / "cli folder/codex.exe"), root)
            return (len(protected["files"]), *self.command_lines(protected))

        few, before, _listing = launch_with(350)
        many, after, listing = launch_with(700)
        # A tool and its shim each: the second launch lists twice the files.
        self.assertGreater(few, 2 * 350)
        self.assertGreater(many, 2 * 700)
        self.assertEqual(after, before)
        for line in after:
            self.assertLess(len(line), self.COMMAND_LINE)
        # That list alone is past what a command line is held to.
        self.assertGreater(len(listing), self.COMMAND_LINE)

    def cli_paths(self, environ, root=None):
        """The protected paths of the CLI the lookup picks under <environ>."""
        chosen = host.codex_executable(environ, windows=True)
        return chosen, self.as_paths(host.protected_paths(
            self.behind("shims", **environ), chosen, root or Path("checkout")))

    def test_an_override_is_protected_with_its_folder(self):
        override = self.temp / "any folder/codex-build.exe"
        override.parent.mkdir()
        override.write_bytes(b"")
        # A desktop install beside it is not what this launch starts.
        build = self.temp / "local/OpenAI/Codex/bin/build-1/codex.exe"
        build.parent.mkdir(parents=True)
        build.write_bytes(b"")
        chosen, protected = self.cli_paths({"FLEET_CODEX_BIN": str(override),
                                            "LOCALAPPDATA": str(self.temp / "local")})
        self.assertEqual(chosen, str(override))
        self.assertEqual(protected["files"][-1], override)
        self.assertEqual(protected["folders"][-1], override.parent)
        self.assertEqual(protected["parents"], [Path(".")])
        for values in protected.values():
            self.assertNotIn(build, values)
            self.assertNotIn(build.parent, values)

    def test_a_desktop_build_is_protected_with_the_folder_the_lookup_reads(self):
        builds = self.temp / "local/OpenAI/Codex/bin"
        build = builds / "build-1/codex.exe"
        build.parent.mkdir(parents=True)
        build.write_bytes(b"")
        chosen, protected = self.cli_paths({"LOCALAPPDATA": str(self.temp / "local")})
        self.assertEqual(chosen, str(build))
        self.assertEqual(protected["files"][-1], build)
        self.assertEqual(protected["folders"][-1], build.parent)
        # A build folder added beside it would be the newest at the next launch.
        self.assertEqual(protected["parents"], [Path("."), builds])

    def test_a_cli_on_path_is_protected_with_its_folder_only(self):
        found = self.temp / "path entry/codex.exe"
        found.parent.mkdir()
        found.write_bytes(b"")
        chosen = host.codex_executable({"PATH": str(found.parent),
                                        "LOCALAPPDATA": str(self.temp / "local")},
                                       windows=True)
        if chosen is None:
            self.skipTest("this host's shutil.which does not take a bare codex.exe")
        protected = self.as_paths(host.protected_paths(
            self.behind("shims", LOCALAPPDATA=str(self.temp / "local")), chosen,
            Path("checkout")))
        self.assertEqual((protected["files"][-1], protected["folders"][-1]),
                         (Path(chosen), Path(chosen).parent))
        self.assertEqual(protected["parents"], [Path(".")])


USER = "S-1-5-21-2048-1001"
SANDBOX = "S-1-5-21-2048-1002"
OWNED = f"O:{USER}D:AI"
# What an ordinary folder of the fleet user's profile reads.
SOUND = OWNED + f"(A;OICIID;FA;;;SY)(A;OICIID;FA;;;BA)(A;OICIID;FA;;;{USER})"


class AccessLists(Sandbox):
    """Who besides the fleet user can change the CLI, read from access lists."""

    def writers(self, sddl, rights=host.WRITE_RIGHTS | host.REPLACE_RIGHTS):
        return host.foreign_writers(sddl, rights, USER)

    def test_a_read_grant_names_nobody(self):
        for name, sddl in (
                ("the fleet user alone", SOUND),
                ("the sandbox group reads and runs", SOUND + f"(A;OICI;0x1200a9;;;{SANDBOX})"),
                ("read and run as letters", SOUND + "(A;;FRFX;;;BU)(A;;GXGR;;;AU)"),
                ("owned by administrators", SOUND.replace(f"O:{USER}", "O:BA")),
                ("owned by the installer service", SOUND.replace(
                    f"O:{USER}", "O:S-1-5-80-956008885-3418522649-1831038044-1853292631-"
                                 "2271478464")),
                ("a group between owner and list", SOUND.replace("D:AI", "G:BUD:PAI")),
                ("a grant for new entries alone", SOUND + "(A;OICIIO;SDGXGWGR;;;AU)"),
                ("a denial", SOUND + f"(D;;FA;;;{SANDBOX})"),
                ("an empty list", OWNED)):
            with self.subTest(name):
                self.assertEqual(self.writers(sddl), [])

    def test_each_right_that_changes_a_file_names_its_holder(self):
        # ZZ is no right Windows writes: an unknown one counts as every right.
        for held in ("0x1301bf", "FA", "FW", "GA", "GW", "0x2", "0x4", "DC", "LC", "SD", "WD",
                     "WO", "FRSD", "ZZ"):
            with self.subTest(held=held):
                self.assertEqual(self.writers(SOUND + f"(A;ID;{held};;;{SANDBOX})"), [SANDBOX])
        # A conditional grant and an object grant count as grants.
        self.assertEqual(self.writers(SOUND + '(XA;;FA;;;WD;(Member_of {SID(BA)}))'), ["WD"])
        self.assertEqual(self.writers(SOUND + f"(OA;;FA;{'0' * 8}-0000;;AU)"), ["AU"])

    def test_a_grant_wins_over_a_denial_and_each_account_is_named_once(self):
        self.assertEqual(
            self.writers(f"O:{SANDBOX}D:(D;;FA;;;AU)(A;;FA;;;AU)(A;;FW;;;AU)(A;;FA;;;{SANDBOX})"),
            [SANDBOX, "AU"])

    def test_a_missing_list_or_owner_is_open(self):
        for sddl in (f"O:{USER}", f"O:{USER}D:NO_ACCESS_CONTROL"):
            with self.subTest(sddl):
                self.assertEqual(self.writers(sddl), ["every account"])
        self.assertEqual(self.writers("D:(A;;FA;;;SY)"), ["no owner"])

    def test_adding_a_folder_beside_an_ancestor_does_not_replace_it(self):
        # The root of a system drive lets every account add a folder.
        drive = "O:BAD:PAI(A;;LC;;;AU)(A;OICIIO;SDGXGWGR;;;AU)(A;OICI;FA;;;SY)"
        self.assertEqual(self.writers(drive, host.REPLACE_FOLDER_RIGHTS), [])
        self.assertEqual(self.writers(drive + "(A;;DT;;;AU)", host.REPLACE_FOLDER_RIGHTS), ["AU"])

    def checked(self, executable, lists=None):
        """protected_cli's answer where <lists> maps a path to its access list."""
        with patch.object(host, "user_sid", return_value=USER), \
                patch.object(host, "access_text",
                             side_effect=lambda path: (lists or {}).get(Path(path), SOUND)):
            return host.protected_cli(executable)

    def test_the_cli_its_folder_and_every_folder_above_are_read(self):
        cli = executable(self.temp / "apps/codex/build/codex.exe")
        self.assertEqual(self.checked(cli), str(cli))
        for path in (cli, *cli.parents):
            with self.subTest(path=path):
                with self.assertRaises(ValueError) as raised:
                    self.checked(cli, lists={path: SOUND + f"(A;;0x1301bf;;;{SANDBOX})"})
                self.assertEqual(
                    str(raised.exception),
                    f"the Codex CLI {cli} would run as the fleet user, and another Windows "
                    f"account can change {path} ({SANDBOX}); this CLI was not started")
        # A new file matters beside the CLI, where it can load one, and no higher.
        adds = SOUND + f"(A;;0x2;;;{SANDBOX})"
        with self.assertRaises(ValueError):
            self.checked(cli, lists={cli.parent: adds})
        self.assertEqual(self.checked(cli, lists={cli.parent.parent: adds}), str(cli))

    def test_an_unreadable_access_list_is_not_a_pass(self):
        cli = executable(self.temp / "codex.exe")
        with patch.object(host, "user_sid", return_value=USER), \
                patch.object(host, "access_text", side_effect=PermissionError("denied")), \
                self.assertRaises(OSError):
            host.protected_cli(cli)

    def test_a_linked_cli_is_judged_and_returned_where_it_is(self):
        real = executable(self.temp / "real/codex.exe")
        link = self.temp / "link"
        try:
            link.symlink_to(real.parent, target_is_directory=True)
        except OSError:
            self.skipTest("this account may not create a symbolic link")
        self.assertEqual(self.checked(link / "codex.exe"), str(real))
        with self.assertRaises(ValueError):
            self.checked(link / "codex.exe", lists={real: SOUND + "(A;;FW;;;WD)"})

    @unittest.skipUnless(os.name == "nt", "reads the access lists of a Windows filesystem")
    def test_the_host_reads_a_grant_on_one_file_apart_from_its_folder(self):
        folder = self.temp / "tools"
        folder.mkdir()
        user = host.user_sid()

        def icacls(path, *changes):
            subprocess.run(["icacls", str(path), *changes], check=True, capture_output=True,
                           timeout=30)

        def writers(path):
            return host.foreign_writers(host.access_text(path),
                                        host.WRITE_RIGHTS | host.REPLACE_FOLDER_RIGHTS, user)

        icacls(folder, "/inheritance:r", "/grant:r", f"*{user}:(OI)(CI)F")
        shut, opened = executable(folder / "fleet-claim"), executable(folder / "fleet-help")
        self.assertEqual([writers(path) for path in (folder, shut, opened)], [[], [], []])
        icacls(opened, "/grant", "*S-1-1-0:(W)")
        self.assertEqual([writers(path) for path in (folder, shut, opened)], [[], [], ["WD"]])


class CommandLine(Sandbox):
    def run_main(self, argv, windows=False, access=SOUND, **environ):
        """(exit status, stdout, stderr) of the command line, on a host whose
        access lists all read <access> when it is pinned to Windows."""
        out, errors = io.StringIO(), io.StringIO()
        with patch.dict(os.environ, environ), \
                patch.object(host, "is_windows", return_value=windows), \
                patch.object(host, "user_sid", return_value=USER), \
                patch.object(host, "access_text", return_value=access), \
                contextlib.redirect_stdout(out), contextlib.redirect_stderr(errors):
            status = host.main(argv)
        return status, out.getvalue(), errors.getvalue()

    def test_executable_prints_the_cli_or_exits_one(self):
        stub = executable(self.temp / "stub/codex")
        self.assertEqual(self.run_main(["--executable"], FLEET_CODEX_BIN=str(stub)),
                         (0, str(stub) + "\n", ""))
        self.assertEqual(self.run_main([], FLEET_CODEX_BIN=str(stub)),
                         (0, str(stub) + "\n", ""))
        self.assertEqual(self.run_main(["--executable"],
                                       FLEET_CODEX_BIN=str(self.temp / "absent")), (1, "", ""))

    def test_executable_on_windows_prints_only_a_cli_nobody_else_can_change(self):
        stub = executable(self.temp / "stub/codex.exe")
        for argv in (["--executable"], []):
            with self.subTest(argv=argv):
                self.assertEqual(
                    self.run_main(argv, windows=True, FLEET_CODEX_BIN=str(stub)),
                    (0, str(stub) + "\n", ""))
                # A shell caller runs what is printed: a refused CLI prints no path.
                status, printed, errors = self.run_main(
                    argv, windows=True, access=SOUND + f"(A;;0x1301bf;;;{SANDBOX})",
                    FLEET_CODEX_BIN=str(stub))
                self.assertEqual((status, printed), (2, ""))
                self.assertRegex(errors, rf"^fleet_codex_host: the Codex CLI .* can change "
                                         rf".* \({SANDBOX}\); this CLI was not started\n$")
                self.assertEqual(
                    self.run_main(argv, windows=True,
                                  FLEET_CODEX_BIN=str(self.temp / "absent")), (1, "", ""))

    def test_an_access_list_that_cannot_be_read_prints_no_cli(self):
        stub = executable(self.temp / "stub/codex.exe")
        with patch.dict(os.environ, {"FLEET_CODEX_BIN": str(stub)}), \
                patch.object(host, "is_windows", return_value=True), \
                patch.object(host, "user_sid", return_value=USER), \
                patch.object(host, "access_text", side_effect=PermissionError("denied")), \
                contextlib.redirect_stdout(io.StringIO()) as out, \
                contextlib.redirect_stderr(io.StringIO()) as errors:
            self.assertEqual(host.main(["--executable"]), 2)
        self.assertEqual(out.getvalue(), "")
        self.assertIn("denied", errors.getvalue())

    def test_present_answers_without_printing_a_path(self):
        stub = executable(self.temp / "stub/codex.exe")
        # Installed is not startable: a CLI the host refuses is still present.
        for windows, access in ((False, SOUND), (True, SOUND),
                                (True, SOUND + f"(A;;0x1301bf;;;{SANDBOX})")):
            with self.subTest(windows=windows, access=access):
                self.assertEqual(self.run_main(["--present"], windows=windows, access=access,
                                               FLEET_CODEX_BIN=str(stub)), (0, "", ""))
                self.assertEqual(
                    self.run_main(["--present"], windows=windows, access=access,
                                  FLEET_CODEX_BIN=str(self.temp / "absent")), (1, "", ""))

    def test_the_script_exit_status_is_what_a_shell_caller_reads(self):
        stub = executable(self.temp / "stub/codex")
        script = Path(host.__file__)

        def answered(flag, override):
            done = subprocess.run(
                [sys.executable, str(script), flag], capture_output=True, text=True,
                timeout=60, env=dict(os.environ, FLEET_CODEX_BIN=str(override)))
            return done.returncode, done.stdout.splitlines(), done.stderr

        self.assertEqual(answered("--present", stub), (0, [], ""))
        self.assertEqual(answered("--present", self.temp / "absent"), (1, [], ""))
        self.assertEqual(answered("--executable", self.temp / "absent"), (1, [], ""))
        status, printed, errors = answered("--executable", stub)
        if os.name == "nt" and status == 2:
            # This host's own access lists decide: a temporary folder another
            # account can change is refused, and nothing is printed to run.
            self.assertEqual(printed, [])
            self.assertIn("this CLI was not started", errors)
        else:
            self.assertEqual((status, printed, errors), (0, [str(stub)], ""))

    def test_write_shims_covers_the_checkout_tools(self):
        good = fake_bash(self.temp / "msys/usr/bin")
        directory = self.temp / "shims"
        status, printed, _errors = self.run_main(
            ["--write-shims", str(directory)], PATH=str(good),
            SystemRoot=str(self.temp / "Windows"))
        self.assertEqual((status, printed), (0, str(directory) + "\n"))
        self.assertEqual(sorted(path.stem for path in directory.glob("*.ps1")),
                         sorted(host.fleet_tools()))
        text = (directory / f"{doctor.SHELL_PROBE_TOOL}.ps1").read_text(encoding="utf-8-sig")
        self.assertIn(host.posix_path(host.ROOT / host.SHIM_EXEC), text)


# Builtins alone: a process costs tenths of a second under the Windows Bash
# runtime. One record per call, every field NUL-terminated: the argument count,
# the arguments, the first line of ./here.txt, the argument variable as seen.
ECHO_TOOL = b"""#!/usr/bin/env bash
here=""
[[ ! -f here.txt ]] || read -r here < here.txt
{ printf '%s\\0' "$#" "$@" "$here" "${FLEET_SHIM_ARGV-unset}"; } >> "$FLEET_ECHO_LOG"
[[ -z "${FLEET_ECHO_STDERR:-}" ]] || echo "on stderr" >&2
echo "ran"
exit "${FLEET_ECHO_EXIT:-0}"
"""

BARE_SEPARATOR_HINT = ("fleet-echo-args: a bare -- is not supported on this host, and this call "
                       "ran without its fleet rule. The supported form quotes the separator: "
                       "'--'\n")

# (name, the PowerShell command text, the argument vector Bash must receive)
FIDELITY = (
    ("plain", "fleet-echo-args claim 7133 pool-3", ["claim", "7133", "pool-3"]),
    ("none", "fleet-echo-args", []),
    ("spaces", "fleet-echo-args --title 'two words here' x", ["--title", "two words here", "x"]),
    ("comma list", "fleet-echo-args --json state,labels", ["--json", "state,labels"]),
    ("embedded double quotes", "fleet-echo-args --jq '.[] | \"\\(.number) \\(.title)\"'",
     ["--jq", '.[] | "\\(.number) \\(.title)"']),
    ("ampersand", "fleet-echo-args 'repos/x/y?a=1&b=2'", ["repos/x/y?a=1&b=2"]),
    ("glob", "fleet-echo-args --glob '*.{hpp,h}' '*'", ["--glob", "*.{hpp,h}", "*"]),
    ("at sign", "fleet-echo-args --author '@me'", ["--author", "@me"]),
    ("percent and caret", "fleet-echo-args '100%' '%PATH%' 'a^b' 'x!y'",
     ["100%", "%PATH%", "a^b", "x!y"]),
    ("empty first", "fleet-echo-args '' after", ["", "after"]),
    ("empty between", "fleet-echo-args a '' b", ["a", "", "b"]),
    ("empty last", "fleet-echo-args a ''", ["a", ""]),
    ("several empty last", "fleet-echo-args a '' '' ''", ["a", "", "", ""]),
    ("one empty alone", "fleet-echo-args ''", [""]),
    ("several empty alone", "fleet-echo-args '' '' ''", ["", "", ""]),
    ("empty in double quotes", 'fleet-echo-args "" a ""', ["", "a", ""]),
    ("empty around a double dash", "fleet-echo-args '' -- ''", ["", "--", ""]),
    ("backslash", "fleet-echo-args 'C:\\Temp\\x y\\f.txt' 'trail\\'",
     ["C:\\Temp\\x y\\f.txt", "trail\\"]),
    ("non-ascii", "fleet-echo-args 'caf\u00e9 \u2014 ok'", ["caf\u00e9 \u2014 ok"]),
    ("dollar and backtick", "fleet-echo-args '$HOME' '$(id)' '`id`'", ["$HOME", "$(id)", "`id`"]),
    ("flags", "fleet-echo-args --repo=game -n --days=5", ["--repo=game", "-n", "--days=5"]),
    ("apostrophe", "fleet-echo-args 'it''s'", ["it's"]),
    ("newline", "fleet-echo-args \"line one`nline two\"", ["line one\nline two"]),
    ("numbers as typed", "fleet-echo-args 007 1.10 0x10 1e5 1234e56",
     ["007", "1.10", "0x10", "1e5", "1234e56"]),
    ("double dash", "fleet-echo-args start build -- --target IRShapeDebug",
     ["start", "build", "--", "--target", "IRShapeDebug"]),
    ("double dash first", "fleet-echo-args -- a", ["--", "a"]),
    ("double dash last", "fleet-echo-args a --", ["a", "--"]),
    ("double dash twice", "fleet-echo-args a -- b -- c", ["a", "--", "b", "--", "c"]),
    ("double dash quoted", "fleet-echo-args a '--' b", ["a", "--", "b"]),
    ("double dash after a comma list", "fleet-echo-args --json state,labels -- x",
     ["--json", "state,labels", "--", "x"]),
    # PowerShell hands a script `-x:y` as two arguments; the position still has to hold.
    ("double dash after a flag split at its colon", "fleet-echo-args -x:y -- b",
     ["-x:", "y", "--", "b"]),
    ("double dash in a later statement", "$null = 1; & fleet-echo-args gpu -- fleet-run X",
     ["gpu", "--", "fleet-run", "X"]),
    ("double dash inside a block", "if ($true) { fleet-echo-args gpu -- fleet-run X }",
     ["gpu", "--", "fleet-run", "X"]),
)


@unittest.skipUnless(os.name == "nt", "the shims are PowerShell scripts for native Windows")
class PowerShellRoundTrip(unittest.TestCase):
    """Each case is one `powershell.exe -Command <text>`, the way Codex runs a command."""

    @classmethod
    def setUpClass(cls):
        bash = shutil.which("bash")
        if not bash:
            raise unittest.SkipTest("no bash on PATH")
        system = Path(os.environ["SystemRoot"]) / "System32"
        cls.powershell = system / "WindowsPowerShell/v1.0/powershell.exe"
        if not cls.powershell.is_file():
            raise unittest.SkipTest("no Windows PowerShell on this host")
        temp = tempfile.TemporaryDirectory()
        cls.addClassCleanup(temp.cleanup)
        cls.temp = Path(temp.name).resolve()
        root = cls.temp / "root"
        executable(root / "scripts/fleet/fleet-echo-args", ECHO_TOOL)
        (root / "engine/tools/bin").mkdir(parents=True)
        shutil.copy(host.ROOT / host.SHIM_EXEC, root / host.SHIM_EXEC)
        cls.cwd = cls.temp / "caller cwd"
        cls.cwd.mkdir()
        (cls.cwd / "here.txt").write_bytes(b"callers-directory\n")
        cls.base_path = os.pathsep.join(map(str, [Path(bash).parent, system,
                                                  cls.powershell.parent]))
        environ = {"PATH": cls.base_path, "SystemRoot": os.environ["SystemRoot"]}
        cls.shims = host.write_shims(cls.temp / "shims", host.resolve_bash(environ), root)
        cls.broken = host.write_shims(cls.temp / "broken", cls.temp / "absent/bash.exe", root)
        # In place of Bash, a program that only leaves a mark: whether a shim
        # started anything at all.
        cls.mark = cls.temp / "started.txt"
        starter = cls.temp / "starter.cmd"
        native = str(cls.mark).replace("/", "\\")
        starter.write_text(f'@echo started> "{native}"\n', encoding="utf-8", newline="\r\n")
        cls.marking = host.write_shims(cls.temp / "marking", str(starter).replace("/", "\\"), root)
        cls.launches = 0
        cls.fidelity = None

    @classmethod
    def call(cls, command, shims=None, without=(), **environ):
        """(process exit status, stdout lines, stderr text, the tool's records)."""
        cls.launches += 1
        log = cls.log = cls.temp / f"calls-{cls.launches}.bin"
        env = {key: value for key, value in os.environ.items()
               if key != host.ARGV_VARIABLE and not key.startswith("FLEET_ECHO_")
               and key.upper() not in without}
        env.update(environ, PATH=str(shims or cls.shims) + os.pathsep + cls.base_path,
                   FLEET_ECHO_LOG=log.as_posix(),
                   # The host's script policy is the launch preflight's subject, not this suite's.
                   PSExecutionPolicyPreference="Bypass")
        done = subprocess.run([str(cls.powershell), "-NoProfile", "-Command", command],
                              capture_output=True, env=env, cwd=cls.cwd, timeout=300,
                              stdin=subprocess.DEVNULL)
        fields = log.read_bytes().split(b"\0")[:-1] if log.is_file() else []
        records = []
        while fields:
            count = int(fields[0])
            arguments, (here, variable) = fields[1:count + 1], fields[count + 1:count + 3]
            records.append(([item.decode("utf-8") for item in arguments],
                            here.decode("utf-8"), variable.decode("utf-8")))
            del fields[:count + 3]
        return (done.returncode,
                done.stdout.decode("utf-8", "replace").replace("\r", "").splitlines(),
                done.stderr.decode("utf-8", "replace").replace("\r", ""), records)

    @classmethod
    def fidelity_run(cls):
        """Every FIDELITY command in one PowerShell process, a line each."""
        if cls.fidelity is None:
            cls.fidelity = cls.call("\n".join(command for _name, command, _want in FIDELITY))
        return cls.fidelity

    def test_arguments_reach_bash_unchanged(self):
        status, lines, stderr, records = self.fidelity_run()
        bare = sum(" -- " in f" {command} " for _name, command, _want in FIDELITY)
        self.assertGreater(bare, 0)
        self.assertEqual((status, stderr), (0, BARE_SEPARATOR_HINT * bare))
        self.assertEqual(lines, ["ran"] * len(FIDELITY))
        self.assertEqual(len(records), len(FIDELITY))
        for (name, _command, want), (arguments, _here, _variable) in zip(FIDELITY, records):
            with self.subTest(name):
                self.assertEqual(arguments, want)

    def test_the_tool_runs_in_the_callers_directory_without_the_argument_variable(self):
        _status, _lines, _stderr, records = self.fidelity_run()
        self.assertEqual({(here, variable) for _arguments, here, variable in records},
                         {("callers-directory", "unset")})

    def test_status_one_passes_through_without_a_trailer(self):
        status, lines, stderr, _records = self.call("fleet-echo-args a", FLEET_ECHO_EXIT="1")
        self.assertEqual((status, lines, stderr), (1, ["ran"], ""))

    def test_a_status_above_one_is_printed_because_powershell_flattens_it(self):
        status, lines, stderr, _records = self.call("fleet-echo-args a", FLEET_ECHO_EXIT="3")
        self.assertEqual((status, lines, stderr), (1, ["ran"], "[exit status 3]\n"))
        status, lines, stderr, _records = self.call("fleet-echo-args a; exit $LASTEXITCODE",
                                                    FLEET_ECHO_EXIT="3")
        self.assertEqual((status, lines, stderr), (3, ["ran"], "[exit status 3]\n"))

    def test_tool_stderr_passes_through_and_a_redirection_keeps_the_status(self):
        status, lines, stderr, records = self.call("\n".join((
            "fleet-echo-args plain; \"plain=$LASTEXITCODE\"",
            "fleet-echo-args discarded 2>$null; \"discarded=$LASTEXITCODE\"",
            "$env:FLEET_ECHO_EXIT = '3'",
            "$text = fleet-echo-args merged 2>&1 | Out-String; \"merged=$LASTEXITCODE\"; $text",
        )), FLEET_ECHO_STDERR="1")
        self.assertEqual(status, 0)
        self.assertEqual([arguments for arguments, _here, _variable in records],
                         [["plain"], ["discarded"], ["merged"]])
        self.assertEqual(lines[:5], ["ran", "plain=0", "ran", "discarded=0", "merged=3"])
        merged = lines[5:]
        self.assertIn("ran", merged)
        self.assertTrue(any("on stderr" in line for line in merged), merged)
        # The first call's line went straight through; the second's was discarded.
        self.assertEqual(stderr, "on stderr\n[exit status 3]\n")

    def test_a_host_without_exe_in_pathext_still_waits_for_the_tool(self):
        # PowerShell itself sets an absent PATHEXT to `.CPL` before a script runs.
        for name, without, environ in (("absent", ("PATHEXT",), {}),
                                       ("no .EXE entry", (), {"PATHEXT": ".PY;.CPL"})):
            with self.subTest(name):
                status, lines, stderr, records = self.call(
                    "fleet-echo-args a -- b; exit $LASTEXITCODE", without=without,
                    FLEET_ECHO_EXIT="3", **environ)
                self.assertEqual((status, lines, stderr),
                                 (3, ["ran"], BARE_SEPARATOR_HINT + "[exit status 3]\n"))
                self.assertEqual([arguments for arguments, _here, _variable in records],
                                 [["a", "--", "b"]])

    def test_only_a_bare_separator_is_told_to_be_quoted(self):
        # Codex drops the rule of a call that types a bare `--`; a quoted one keeps it.
        for text, hint in (("gpu -- fleet-run X", BARE_SEPARATOR_HINT),
                           ("gpu '--' fleet-run X", ""), ('gpu "--" fleet-run X', "")):
            with self.subTest(text):
                status, lines, stderr, records = self.call(f"fleet-echo-args {text}")
                self.assertEqual((status, lines, stderr), (0, ["ran"], hint))
                self.assertEqual([arguments for arguments, _here, _variable in records],
                                 [["gpu", "--", "fleet-run", "X"]])

    def test_a_bash_that_cannot_start_is_a_failure(self):
        status, lines, stderr, records = self.call("fleet-echo-args a", shims=self.broken)
        self.assertEqual((status, lines, records), (1, [], []))
        self.assertTrue(stderr.endswith("[exit status 127]\n"), stderr)

    # One argument of this many bytes fills a shim exactly: with its terminator
    # it encodes to ARGV_LIMIT characters.
    FULL = host.ARGV_LIMIT // 4 * 3 - 1

    @staticmethod
    def encoded_length(arguments):
        size = sum(len(argument.encode("utf-8")) + 1 for argument in arguments)
        return (size + 2) // 3 * 4

    def vectors(self, size):
        """(name, PowerShell argument text, the arguments) whose bytes total <size>."""
        pattern = "0123456789abcdef"
        varied = (pattern * (size // len(pattern) + 1))[:size]
        pair = "\u00e9" * (size // 2) + "x" * (size % 2)
        head = size // 3
        return (
            ("one ASCII argument",
             f"('{pattern}' * {size // len(pattern) + 1}).Substring(0, {size})", [varied]),
            ("one argument of two-byte characters",
             f"('\u00e9' * {size // 2} + 'x' * {size % 2})", [pair]),
            # Two terminators more than the single argument: the text is two bytes shorter.
            ("three arguments, the middle one empty",
             f"('a' * {head}) '' ('c' * {size - 2 - head})",
             ["a" * head, "", "c" * (size - 2 - head)]),
        )

    def test_an_argument_vector_at_the_limit_arrives_whole(self):
        for name, text, want in self.vectors(self.FULL):
            with self.subTest(name):
                self.assertEqual(self.encoded_length(want), host.ARGV_LIMIT)
                status, lines, stderr, records = self.call(f"fleet-echo-args {text}")
                self.assertEqual((status, lines, stderr), (0, ["ran"], ""))
                self.assertEqual(len(records), 1)
                arguments = records[0][0]
                self.assertEqual([len(argument) for argument in arguments],
                                 [len(argument) for argument in want])
                # Not assertEqual: a difference would print 24 KB twice.
                self.assertTrue(arguments == want, "the arguments differ in content")

    def test_an_argument_vector_one_byte_over_the_limit_starts_nothing(self):
        for name, text, want in self.vectors(self.FULL + 1):
            with self.subTest(name):
                encoded = self.encoded_length(want)
                self.assertEqual(encoded, host.ARGV_LIMIT + 4)
                refusal = (f"fleet-echo-args: the arguments encode to {encoded} characters and "
                           f"a shim carries {host.ARGV_LIMIT}; pass long text in a file\n"
                           "[exit status 2]\n")
                status, lines, stderr, records = self.call(f"fleet-echo-args {text}")
                self.assertEqual((status, lines, stderr, records), (1, [], refusal, []))
                self.assertFalse(self.log.exists())
                # A PowerShell caller reads the status itself.
                status, lines, stderr, records = self.call(
                    f"fleet-echo-args {text}; \"read $LASTEXITCODE\"; exit $LASTEXITCODE")
                self.assertEqual((status, lines, stderr, records), (2, ["read 2"], refusal, []))
        # Half as many characters as a shim carries bytes: the encoding is what is measured.
        _name, _text, (pair,) = self.vectors(self.FULL + 1)[1]
        self.assertEqual((len(pair), len(pair.encode("utf-8"))),
                         ((self.FULL + 1) // 2, self.FULL + 1))

    def test_the_refusal_comes_before_bash_is_started(self):
        (_name, fits, _want), = self.vectors(self.FULL)[:1]
        (_name, over, _want), = self.vectors(self.FULL + 1)[:1]
        status, _lines, stderr, _records = self.call(f"fleet-echo-args {over}",
                                                     shims=self.marking)
        self.assertEqual(status, 1)
        self.assertTrue(stderr.endswith("[exit status 2]\n"), stderr)
        self.assertFalse(self.mark.exists())
        # The same shims do start their program for a vector that fits.
        status, _lines, stderr, _records = self.call(f"fleet-echo-args {fits}",
                                                     shims=self.marking)
        self.assertEqual((status, stderr), (0, ""))
        self.assertEqual(self.mark.read_text().strip(), "started")


if __name__ == "__main__":
    unittest.main()
