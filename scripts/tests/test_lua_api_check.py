"""Hermetic tests for lua_api_check.py. A stub `lua-language-server` on PATH
models the pinned tool's command line, report format and the two diagnostics:
an undefined global, and an undefined field on a table that carries a class.
"""
import hashlib
import importlib.util
import io
import json
import os
import platform
import stat
import subprocess
import sys
import tarfile
import tempfile
import unittest
from contextlib import redirect_stderr, redirect_stdout
from pathlib import Path
from unittest.mock import patch

SCRIPTS = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location("lua_api_check", SCRIPTS / "lua_api_check.py")
checker = importlib.util.module_from_spec(spec)
sys.modules[spec.name] = checker
spec.loader.exec_module(checker)

STUB = r"""#!{python}
import json, os, re, sys
from pathlib import Path
from urllib.parse import quote

KNOWN = {{"check", "check_format", "check_out_path", "checklevel", "configpath", "logpath",
         "metapath"}}
if sys.argv[1:] == ["--version"]:
    print(os.environ.get("STUB_VERSION", "1.2.3"))
    sys.exit(0)
flags = dict(re.fullmatch(r"--(\w+)=(.+)", arg).groups() for arg in sys.argv[1:])
assert set(flags) == KNOWN and flags["check_format"] == "json", flags
mode = os.environ.get("STUB_MODE")
if mode == "no-report":
    print("cannot start")
    sys.exit(1)
if mode == "aborted":
    print("stack traceback")
    Path(flags["check_out_path"]).write_text("[]")
    sys.exit(0)

config = json.loads(Path(flags["configpath"]).read_text())
assert config["runtime.version"] == "LuaJIT"
codes = {{code for code, when in config["diagnostics.neededFileStatus"].items() if when == "Any!"}}
workspace = Path(flags["check"]).resolve()
sources = sorted(workspace.rglob("*.lua"))
library = [path for root in config["workspace.library"] for path in Path(root).rglob("*.lua")]
text = "\n".join(path.read_text() for path in [*library, *sources])
defined = set(re.findall(r"^function ([\w.]+)\(", text, re.M))
defined |= set(re.findall(r"^([\w.]+) = ", text, re.M))
classes = set(re.findall(r"^---@class (\S+)", text, re.M))
if mode == "second-read-aborted" and not classes:
    Path(flags["check_out_path"]).write_text("[]")
    sys.exit(0)
report = {{}}
for path in sources:
    aliases = dict(re.findall(r"local (\w+) = (\w+)$", path.read_text(), re.M))
    for number, line in enumerate(path.read_text().split("\n")):
        for match in re.finditer(r"\b(IR\w+|luaApiCheckCanary|own|alias)\b(?:\.(\w+))?", line):
            owner, field = match.groups()
            if owner in ("own", "alias") and not field:
                continue
            owner = aliases.get(owner, owner)
            if field and f"{{owner}}.{{field}}" in defined or line[: match.start()].endswith("."):
                continue
            if owner == "own":
                code, group = "undefined-field", 2
            elif owner not in defined:
                code, group = "undefined-global", 1
            elif field and owner in classes:
                code, group = "undefined-field", 2
            else:
                continue
            column = [len(line[:at].encode("utf-16-le")) // 2 for at in match.span(group)]
            if code in codes:
                report.setdefault("file://" + quote(str(path)), []).append({{
                    "code": code, "message": "stub", "severity": 2,
                    "range": {{"start": {{"line": number, "character": column[0]}},
                              "end": {{"line": number, "character": column[1]}}}}}})
    report.setdefault("file://" + quote(str(path)), []).append({{
        "code": "unused-local", "range": {{}}}})
Path(flags["check_out_path"]).write_text(json.dumps(report))
sys.exit(1)
"""

DEFINITIONS = "---@meta\n\n---@class IREntity\nIREntity = {}\n\nfunction IREntity.create(...) end\n"
GOOD = "local entity = IREntity.create()\n"


class LuaApiCheckTest(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.temp = Path(temporary.name)
        self.repo = self.temp / "repo"
        self.bin = self.temp / "bin"
        self.bin.mkdir()
        self.stub = self.bin / checker.TOOL
        self.stub.write_text(STUB.format(python=sys.executable), encoding="utf-8")
        self.stub.chmod(self.stub.stat().st_mode | stat.S_IXUSR)
        environment = patch.dict(
            os.environ, {"PATH": f"{self.bin}{os.pathsep}{os.environ.get('PATH', '')}"}
        )
        environment.start()
        self.addCleanup(environment.stop)

        self.write(f"{checker.DEFINITIONS_REL}/IREntity.lua", DEFINITIONS)
        self.write(checker.PIN_REL, json.dumps({"version": "1.2.3", "platforms": {}}))
        self.baseline({})
        self.write("creations/demos/alpha/main.lua", GOOD)
        self.write("creations/launcher/main.lua", GOOD)
        self.write("assets/prefabs/flower.prefab.lua", GOOD)
        self.git("init", "-q")
        self.track()

    def git(self, *args):
        subprocess.run(["git", "-C", str(self.repo), *args], check=True, capture_output=True)

    def track(self):
        self.git("add", "-A")

    def write(self, rel, text):
        path = self.repo / rel
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(text, encoding="utf-8")

    def baseline(self, data):
        self.write(checker.BASELINE_REL, json.dumps(data))

    def read_baseline(self):
        return json.loads((self.repo / checker.BASELINE_REL).read_text(encoding="utf-8"))

    def run_check(self, *args):
        out, err = io.StringIO(), io.StringIO()
        with redirect_stdout(out), redirect_stderr(err):
            code = checker.main(["--repo-root", str(self.repo), *args])
        return code, out.getvalue(), err.getvalue()

    def without_tool(self):
        return patch.object(checker.shutil, "which", return_value=None)

    def test_clean_tree_passes_and_prints_its_coverage(self):
        code, out, err = self.run_check()
        self.assertEqual(code, 0, out + err)
        self.assertIn("3 file(s) in 3 check root(s), 0 finding(s), 0 baselined", out)

    def test_findings_outside_the_baseline_fail_with_file_and_line(self):
        self.write("creations/demos/alpha/main.lua", "\nIREntity.creat()\nIREntiy.create()\n")
        code, out, _ = self.run_check()
        self.assertEqual(code, 1)
        self.assertIn("creations/demos/alpha/main.lua:2: undefined-field:IREntity.creat\n", out)
        self.assertIn("creations/demos/alpha/main.lua:3: undefined-global:IREntiy\n", out)
        self.assertIn("lua_definitions/", out)

    def test_a_local_alias_of_an_api_table_is_checked(self):
        self.write(
            "creations/demos/alpha/main.lua", "local alias = IREntity\nalias.creat()\n"
        )
        code, out, _ = self.run_check()
        self.assertEqual(code, 1)
        self.assertIn("creations/demos/alpha/main.lua:2: undefined-field:alias.creat\n", out)

    def test_a_field_of_a_value_outside_the_api_is_not_a_finding(self):
        self.write(
            "creations/demos/alpha/main.lua", "local own = IREntity.create()\nprint(own.ok)\n"
        )
        code, out, _ = self.run_check()
        self.assertEqual(code, 0, out)

    def test_column_after_a_surrogate_pair_names_the_expression(self):
        self.write("creations/demos/alpha/main.lua", 'print("\U0001f3b5", IREntity.creat())\n')
        code, out, _ = self.run_check()
        self.assertEqual(code, 1)
        self.assertIn("undefined-field:IREntity.creat\n", out)

    def test_baselined_finding_passes_in_its_own_root_only(self):
        token = "undefined-global:IROwn"
        self.write("creations/demos/alpha/main.lua", "IROwn.call()\n")
        self.baseline({"creations/demos/alpha": [token]})
        code, out, _ = self.run_check()
        self.assertEqual(code, 0, out)
        self.assertIn("0 finding(s), 1 baselined", out)
        self.baseline({"creations/launcher": [token]})
        code, out, _ = self.run_check()
        self.assertEqual(code, 1)
        self.assertIn(f"notice: stale baseline token {token} under creations/launcher", out)

    def test_stale_token_passes_with_a_notice(self):
        self.baseline({"creations/demos/gone": ["undefined-global:IROld"]})
        code, out, _ = self.run_check()
        self.assertEqual(code, 0)
        self.assertIn("notice: stale baseline token undefined-global:IROld", out)

    def test_a_global_of_one_creation_does_not_hide_a_misspelling_in_another(self):
        self.write("creations/demos/beta/main.lua", "IRTypo = {}\n")
        self.write("creations/demos/alpha/main.lua", "IRTypo.call()\n")
        self.track()
        code, out, _ = self.run_check()
        self.assertEqual(code, 1)
        self.assertIn("creations/demos/alpha/main.lua:1: undefined-global:IRTypo\n", out)

    def test_untracked_files_are_not_read(self):
        self.write("creations/demos/alpha/build/copy.lua", "IRTypo.call()\n")
        code, out, _ = self.run_check()
        self.assertEqual(code, 0, out)
        self.assertIn("3 file(s)", out)

    def test_definitions_of_a_creation_join_its_library(self):
        self.write("creations/demos/alpha/main.lua", "IROwn.call()\n")
        self.write(
            "creations/demos/alpha/lua_definitions/IROwn.lua",
            "---@meta\n---@class IROwn\nIROwn = {}\nfunction IROwn.call(...) end\n",
        )
        self.track()
        code, out, _ = self.run_check()
        self.assertEqual(code, 0, out)
        self.write("creations/demos/alpha/main.lua", "IROwn.cal()\n")
        code, out, _ = self.run_check()
        self.assertEqual(code, 1)
        self.assertIn("creations/demos/alpha/main.lua:1: undefined-field:IROwn.cal\n", out)

    def test_one_root_is_checked_alone(self):
        self.write("creations/demos/alpha/main.lua", "IRTypo.call()\n")
        self.baseline({"creations/launcher": ["undefined-global:IROld"]})
        code, out, _ = self.run_check("--root", str(self.repo / "creations/launcher"))
        self.assertEqual(code, 0, out)
        self.assertIn("1 file(s) in 1 check root(s)", out)
        code, out, _ = self.run_check("--root", str(self.repo / "creations/demos/alpha"))
        self.assertEqual(code, 1)
        self.assertNotIn("stale", out)

    def test_zero_files_is_not_a_pass(self):
        code, _, err = self.run_check("--root", str(self.repo / "docs"))
        self.assertEqual(code, 2)
        self.assertIn("no tracked Lua file", err)
        self.git("rm", "-rqf", "creations", "assets")
        self.assertEqual(self.run_check()[0], 2)

    def test_missing_tool_and_other_version_are_not_a_pass(self):
        with self.without_tool():
            code, _, err = self.run_check()
        self.assertEqual(code, 2)
        self.assertIn("not on PATH", err)
        with patch.dict(os.environ, {"STUB_VERSION": "1.2.4"}):
            code, _, err = self.run_check()
        self.assertEqual(code, 2)
        self.assertIn("'1.2.4'", err)

    def test_a_run_that_did_not_read_the_workspace_is_not_a_pass(self):
        for mode, message in (("aborted", "canary"), ("no-report", "cannot start")):
            with self.subTest(mode=mode), patch.dict(os.environ, {"STUB_MODE": mode}):
                code, _, err = self.run_check()
                self.assertEqual(code, 2)
                self.assertIn(message, err)

    def test_an_aborted_second_read_is_not_a_pass(self):
        self.write("creations/demos/alpha/main.lua", "IREntity.creat()\n")
        with patch.dict(os.environ, {"STUB_MODE": "second-read-aborted"}):
            code, _, err = self.run_check()
        self.assertEqual(code, 2)
        self.assertIn("creations/demos/alpha", err)
        self.assertIn("canary", err)

    def test_definitions_without_classes_are_not_a_pass(self):
        self.write(
            f"{checker.DEFINITIONS_REL}/IREntity.lua",
            DEFINITIONS.replace("---@class IREntity\n", ""),
        )
        code, _, err = self.run_check()
        self.assertEqual(code, 2)
        self.assertIn("undefined-field:IREntity.luaApiCheckCanary", err)

    def test_update_baseline_only_removes(self):
        self.write("creations/demos/alpha/main.lua", "IRNew.call()\nIROwn.call()\n")
        self.baseline(
            {
                "creations/demos/alpha": ["undefined-global:IROld", "undefined-global:IROwn"],
                "creations/demos/gone": ["undefined-global:IROld"],
            }
        )
        code, out, _ = self.run_check("--update-baseline")
        self.assertEqual(code, 1)
        self.assertIn("2 stale token(s) removed", out)
        self.assertEqual(
            self.read_baseline(), {"creations/demos/alpha": ["undefined-global:IROwn"]}
        )

    def test_update_baseline_without_the_pinned_tool_writes_nothing(self):
        self.baseline({"creations/demos/gone": ["undefined-global:IROld"]})
        before = (self.repo / checker.BASELINE_REL).read_bytes()
        with self.without_tool():
            self.assertEqual(self.run_check("--update-baseline")[0], 0)
        with patch.dict(os.environ, {"STUB_VERSION": "1.2.4"}):
            self.assertEqual(self.run_check("--update-baseline")[0], 0)
        self.assertEqual((self.repo / checker.BASELINE_REL).read_bytes(), before)

    def pin_archive(self, digest=None):
        archive = self.temp / "tool.tar.gz"
        with tarfile.open(archive, "w:gz") as packed:
            packed.add(self.stub, f"bin/{checker.TOOL}")
        key = f"{platform.system()}-{platform.machine()}".lower()
        asset = {
            "url": archive.as_uri(),
            "sha256": digest or hashlib.sha256(archive.read_bytes()).hexdigest(),
        }
        self.write(checker.PIN_REL, json.dumps({"version": "1.2.3", "platforms": {key: asset}}))

    def test_fetch_unpacks_a_verified_archive(self):
        self.pin_archive()
        destination = self.temp / "fetched"
        code, out, err = self.run_check("--fetch", str(destination))
        self.assertEqual(code, 0, err)
        self.assertEqual(out.strip(), str(destination / "bin"))
        self.assertTrue(os.access(destination / "bin" / checker.TOOL, os.X_OK))
        code, _, err = self.run_check("--fetch", str(destination))
        self.assertEqual(code, 2)
        self.assertIn("not empty", err)

    def test_fetch_refuses_another_digest_and_an_unpinned_platform(self):
        destination = self.temp / "fetched"
        self.pin_archive(digest="0" * 64)
        code, _, err = self.run_check("--fetch", str(destination))
        self.assertEqual(code, 2)
        self.assertIn("SHA-256", err)
        self.assertFalse(destination.exists())
        self.write(checker.PIN_REL, json.dumps({"version": "1.2.3", "platforms": {}}))
        self.assertEqual(self.run_check("--fetch", str(destination))[0], 2)


class CommittedPin(unittest.TestCase):
    def test_every_archive_is_the_pinned_version_with_a_digest(self):
        pin = checker.load_pin(checker.REPO)
        self.assertIn("linux-x86_64", pin["platforms"])
        for key, asset in pin["platforms"].items():
            with self.subTest(platform=key):
                self.assertIn(f"/{pin['version']}/", asset["url"])
                self.assertRegex(asset["sha256"], r"^[0-9a-f]{64}$")


if __name__ == "__main__":
    unittest.main()
