"""Host facts the Codex adapter depends on: the CLI it starts and, on native
Windows, the PowerShell shims that let Codex's shell run the fleet's tools."""

import argparse
import hashlib
import os
import re
import shutil
import sys
import tempfile
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
# PATH order: a name in the first directory shadows the same name in the second.
TOOL_DIRS = ("scripts/fleet", "engine/tools/bin")
SHIM_EXEC = "scripts/fleet/fleet-codex-shim-exec"
ARGV_VARIABLE = "FLEET_SHIM_ARGV"
# Without PATHEXT PowerShell opens an `.exe` as a document: it starts the
# program detached, does not wait for it and reads no exit status. A process
# started without the variable finds it set to `.CPL` by the time a script
# runs, so a shim tests for the `.EXE` entry, not for an empty value.
WINDOWS_PATHEXT = ".COM;.EXE;.BAT;.CMD"
# Windows caps one environment variable at 32767 characters. A shim refuses a
# longer argument vector before it starts anything; this many base64
# characters hold 24000 bytes of arguments, each counted with its terminator.
ARGV_LIMIT = 32000
# A session runs an allowed tool as the fleet user, and every other command as
# the sandbox account. The shims therefore live where that account cannot
# write: under the home directory, outside every writable root.
SHIM_HOME = ".fleet/codex-shims"
# Where the desktop app keeps its CLI builds, below %LOCALAPPDATA%.
DESKTOP_BUILDS = ("OpenAI", "Codex", "bin")
REPLACE_ATTEMPTS = 40
REPLACE_RETRY_SECONDS = 0.05

# Codex runs every command as `powershell.exe -Command <text>`. PowerShell
# resolves an extensionless script on PATH as an application, starts nothing,
# and reports success, so each tool gets a `.ps1` of the same name in a
# directory ahead of it on PATH. The arguments cross in an environment
# variable: a Windows command line is re-parsed by the Bash runtime, which
# globs, expands `@file` and strips quotes. `-Command` reports every failure
# as exit 1, so a status a caller must tell apart is also printed.
#
# PowerShell removes the first bare `--` from a script's arguments, so the shim
# reads its position back from the calling line; an array splat ahead of it
# hides that position and the `--` stays lost. A tool's stderr under a
# PowerShell redirection (`2>&1`, `2>$null`) arrives as error records, which
# `Stop` would make fatal, so the preference is relaxed for the call alone and
# the preset status stands when Bash itself cannot start.
SHIM = """\
$ErrorActionPreference = 'Stop'
$words = [Collections.ArrayList]@($args)
$bare = $false
try {{
    $column = $MyInvocation.OffsetInLine
    $call = [Management.Automation.Language.Parser]::ParseInput(
        $MyInvocation.Line, [ref]$null, [ref]$null).Find({{ param($node)
            $node -is [Management.Automation.Language.CommandAst] -and
            $node.Extent.StartColumnNumber -eq $column }}, $true)
    $index = 0
    foreach ($element in @($call.CommandElements | Select-Object -Skip 1)) {{
        if ($element.Extent.Text -eq '--') {{
            $bare = $true
            if ($index -le $words.Count) {{ $words.Insert($index, '--') }}
            break
        }}
        if ($element -is [Management.Automation.Language.VariableExpressionAst] -and
            $element.Splatted) {{ break }}
        $index += 1
        if ($element -is [Management.Automation.Language.CommandParameterAst] -and
            $null -ne $element.Argument) {{ $index += 1 }}
    }}
}} catch {{ $words = [Collections.ArrayList]@($args) }}
if ($bare) {{
    [Console]::Error.WriteLine("{name}: a bare -- is not supported on this host, and this " +
        "call ran without its fleet rule. The supported form quotes the separator: '--'")
}}
$joined = ''
foreach ($argument in $words) {{
    if ($argument -is [array]) {{ $joined += ($argument -join ',') }}
    else {{ $joined += [string]$argument }}
    $joined += [char]0
}}
$encoded = [Convert]::ToBase64String([Text.Encoding]::UTF8.GetBytes($joined))
if ($encoded.Length -gt {limit}) {{
    [Console]::Error.WriteLine("{name}: the arguments encode to $($encoded.Length) " +
        "characters and a shim carries {limit}; pass long text in a file")
    [Console]::Error.WriteLine('[exit status 2]')
    exit 2
}}
$env:{variable} = $encoded
$global:LASTEXITCODE = 127
$ErrorActionPreference = 'Continue'
if (($env:PATHEXT -split ';') -notcontains '.EXE') {{ $env:PATHEXT = '{pathext};' + $env:PATHEXT }}
& {bash} {helper} {tool}
$status = $LASTEXITCODE
if ($status -gt 1) {{ [Console]::Error.WriteLine("[exit status $status]") }}
exit $status
"""


def is_windows():
    return os.name == "nt"


def desktop_builds(environ):
    """The folder the desktop app's CLI builds sit in, or None with no profile to read."""
    local = environ.get("LOCALAPPDATA")
    return Path(local, *DESKTOP_BUILDS) if local else None


def codex_executable(environ=None, windows=None):
    """Absolute path of a Codex CLI that `subprocess` can start, or None.

    Native Windows starts only a real executable by bare name: the `codex`
    and `codex.cmd` files of an npm install satisfy `shutil.which("codex")`
    and then fail in CreateProcess. The desktop app ships `codex.exe` in a
    directory it renames on every update, so that directory is searched.
    """
    environ = os.environ if environ is None else environ
    windows = is_windows() if windows is None else windows
    override = environ.get("FLEET_CODEX_BIN")
    if override:
        return override if Path(override).is_file() else None
    path = environ.get("PATH")
    if not windows:
        return shutil.which("codex", path=path)
    found = shutil.which("codex.exe", path=path)
    if found:
        return found
    folder = desktop_builds(environ)
    if folder is None:
        return None
    builds = sorted(folder.glob("*/codex.exe"),
                    key=lambda build: build.stat().st_mtime, reverse=True)
    return str(builds[0]) if builds else None


def require_codex(environ=None):
    found = codex_executable(environ)
    if not found:
        raise ValueError("codex CLI is not installed (no startable `codex` on PATH; "
                         "set FLEET_CODEX_BIN to the executable)")
    return found


def codex_argv0(environ=None):
    """The resolved CLI, or the bare name so a missing CLI fails as a missing program."""
    return codex_executable(environ) or "codex"


def posix_path(path):
    """The Bash spelling of an absolute path: a PATH splits at a drive's colon."""
    return re.sub(r"^([A-Za-z]):", lambda drive: f"/{drive[1].lower()}", Path(path).as_posix())


def powershell_literal(text):
    return "'" + str(text).replace("'", "''") + "'"


def fleet_tools(root=ROOT):
    """Name -> path of every extensionless script the fleet puts on PATH."""
    tools = {}
    for directory in TOOL_DIRS:
        for entry in sorted((Path(root) / directory).iterdir()):
            if entry.suffix or entry.name in tools or not entry.is_file() \
                    or entry.name == Path(SHIM_EXEC).name:
                continue
            with entry.open("rb") as handle:
                if handle.read(2) == b"#!":
                    tools[entry.name] = entry
    return tools


def _holds(path, data):
    try:
        return path.read_bytes() == data
    except OSError:
        return False


def _write_if_changed(path, text):
    # A byte-order mark makes Windows PowerShell read the file as UTF-8.
    data = text.encode("utf-8-sig")
    if _holds(path, data):
        return
    with tempfile.NamedTemporaryFile("wb", dir=path.parent, delete=False) as handle:
        handle.write(data)
        temporary = Path(handle.name)
    try:
        # Windows refuses to replace a file that another session's writer, or a
        # shell reading the shim, has open. Sessions starting together write
        # the same bytes, so a file that already holds them is done.
        for _ in range(REPLACE_ATTEMPTS):
            try:
                temporary.replace(path)
                return
            except PermissionError:
                if _holds(path, data):
                    return
                time.sleep(REPLACE_RETRY_SECONDS)
        temporary.replace(path)
    finally:
        temporary.unlink(missing_ok=True)


def write_shims(directory, bash, root=ROOT):
    """Write one `<tool>.ps1` per fleet tool into `directory`; return the directory."""
    directory = Path(directory)
    directory.mkdir(parents=True, exist_ok=True)
    helper = posix_path(Path(root) / SHIM_EXEC)
    wanted = set()
    for name, tool in fleet_tools(root).items():
        wanted.add(name + ".ps1")
        _write_if_changed(directory / (name + ".ps1"), SHIM.format(
            variable=ARGV_VARIABLE, limit=ARGV_LIMIT, name=name,
            pathext=WINDOWS_PATHEXT, bash=powershell_literal(bash),
            helper=powershell_literal(helper), tool=powershell_literal(posix_path(tool))))
    for stale in directory.glob("*.ps1"):
        if stale.name not in wanted:
            stale.unlink(missing_ok=True)
    return directory


def resolve_bash(environ=None):
    """The Bash a PowerShell command line would start, refusing the WSL launcher."""
    environ = os.environ if environ is None else environ
    bash = shutil.which("bash", path=environ.get("PATH"))
    if not bash:
        raise ValueError("no bash on PATH; the fleet's tools are Bash scripts")
    system = Path(environ.get("SystemRoot", r"C:\Windows")) / "System32"
    if Path(bash).resolve().parent == system.resolve():
        raise ValueError(f"bash on PATH is the WSL launcher ({bash}); put the fleet's "
                         "MSYS2 usr/bin ahead of System32")
    return bash


def shim_directory(bash, root=ROOT, environ=None):
    """The shim directory of one tool source.

    A shim names its checkout's tools, so a launch from a second checkout
    writes beside the first one's shims, never over them, and sessions of one
    checkout write the same bytes.
    """
    environ = os.environ if environ is None else environ
    home = Path(environ.get("FLEET_CODEX_SHIM_HOME") or Path.home() / SHIM_HOME)
    source = f"{Path(root).resolve()}\n{bash}".encode()
    return home / hashlib.sha256(source).hexdigest()[:16]


def protected_paths(env, executable, root=ROOT):
    """What a Windows session runs as the fleet user, for the sandbox-write check.

    `files` are opened for writing, `folders` are tried for a new file and
    `parents` for a new directory, which is what replacing a folder takes.

    <executable> is the Codex CLI this launch starts. It decides which
    commands leave the sandbox and starts them, so it is protected like a
    fleet tool wherever the lookup or `FLEET_CODEX_BIN` found it.
    """
    shims = Path(env["PATH"].split(os.pathsep)[0])
    tools = [Path(root) / name for name in TOOL_DIRS]
    cli = Path(executable)
    parents = [shims.parent]
    builds = desktop_builds(env)
    if builds is not None and cli.parent.parent == builds:
        # The lookup starts the newest build folder: one added here is next.
        parents.append(builds)
    return {"files": [str(shims / "fleet-help.ps1"), str(Path(root) / SHIM_EXEC), str(cli)],
            "folders": [str(shims), *map(str, tools), str(cli.parent)],
            "parents": [*map(str, parents)]}


def launch_environment(environ, root=ROOT, windows=None):
    """The environment a Codex session starts with.

    On native Windows the shim directory leads PATH. A login shell
    (`bash -lc`, which the model reaches for) otherwise drops the inherited
    PATH and starts in the home directory.
    """
    env = dict(environ)
    windows = is_windows() if windows is None else windows
    if not windows:
        return env
    bash = resolve_bash(env)
    shims = write_shims(shim_directory(bash, root, env), bash, root)
    env["PATH"] = str(shims) + os.pathsep + env.get("PATH", "")
    env["CHERE_INVOKING"] = "1"
    env["MSYS2_PATH_TYPE"] = "inherit"
    return env


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--executable", action="store_true",
                        help="print the Codex CLI the adapter would start; exit 1 if none")
    parser.add_argument("--write-shims", metavar="DIR",
                        help="write the Windows tool shims into DIR and print it")
    args = parser.parse_args(argv)
    if args.write_shims:
        print(write_shims(args.write_shims, resolve_bash()))
        return 0
    found = codex_executable()
    if not found:
        return 1
    print(found)
    return 0


if __name__ == "__main__":
    sys.exit(main())
