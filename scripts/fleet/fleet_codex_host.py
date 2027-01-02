"""Host facts the Codex adapter depends on: the CLI it starts and, on native
Windows, the PowerShell shims that let Codex's shell run the fleet's tools."""

import argparse
import ctypes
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
# What those tools source, import or start by path: a change here runs as the
# tool does.
SHARED_CODE = (*TOOL_DIRS, "engine/tools/lib", "engine/tools/py")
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

# Rights in a Windows access list, as the letters its text form (SDDL) uses.
SDDL_RIGHTS = {
    "CC": 0x1, "DC": 0x2, "LC": 0x4, "SW": 0x8, "RP": 0x10, "WP": 0x20, "DT": 0x40,
    "LO": 0x80, "CR": 0x100, "SD": 0x10000, "RC": 0x20000, "WD": 0x40000, "WO": 0x80000,
    "GA": 0x10000000, "GX": 0x20000000, "GW": 0x40000000, "GR": 0x80000000,
    "FA": 0x1F01FF, "FR": 0x120089, "FW": 0x120116, "FX": 0x1200A0}
# Enough to put other bytes at a path: delete or rename it, or take the rights
# to. A folder adds the right to delete what it holds.
REPLACE_RIGHTS = 0x10000 | 0x40000 | 0x80000 | 0x10000000
REPLACE_FOLDER_RIGHTS = REPLACE_RIGHTS | 0x40
# Write and append; on a folder the same bits add a file and add a folder.
WRITE_RIGHTS = 0x2 | 0x4 | 0x40000000
# The system, administrators and the Windows installer service. CREATOR OWNER
# and OWNER RIGHTS stand for the owner, which is checked on its own.
TRUSTED_WRITERS = frozenset((
    "SY", "BA", "LA", "CO", "OW",
    "S-1-5-80-956008885-3418522649-1831038044-1853292631-2271478464"))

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


def startable_codex(environ=None):
    """The CLI this host may start; raises ValueError when there is none.

    On Windows that is a CLI `protected_cli` has judged. Every caller that
    starts the CLI, or hands its path to a shell that does, resolves it here
    or through `codex_argv0`; `codex_executable` alone only finds one.
    """
    found = require_codex(environ)
    return protected_cli(found) if is_windows() else found


def codex_argv0(environ=None):
    """`startable_codex`; off Windows a missing CLI is the bare name, which
    fails as a missing program.

    Windows has no bare-name fallback: it resolves one through the current
    directory ahead of PATH, and a session can write that directory.
    """
    if is_windows():
        return startable_codex(environ)
    return codex_executable(environ) or "codex"


def _windows_library(name):
    return ctypes.WinDLL(name, use_last_error=True)


def _local_free(pointer):
    _windows_library("kernel32").LocalFree(pointer)


def user_sid():
    """The security identifier of the account this process runs as."""
    advapi, kernel = _windows_library("advapi32"), _windows_library("kernel32")
    kernel.GetCurrentProcess.restype = ctypes.c_void_p
    token, token_query, token_user = ctypes.c_void_p(), 0x8, 1
    if not advapi.OpenProcessToken(ctypes.c_void_p(kernel.GetCurrentProcess()), token_query,
                                   ctypes.byref(token)):
        raise ctypes.WinError(ctypes.get_last_error())
    try:
        size = ctypes.c_ulong()
        advapi.GetTokenInformation(token, token_user, None, 0, ctypes.byref(size))
        buffer = ctypes.create_string_buffer(size.value)
        if not advapi.GetTokenInformation(token, token_user, buffer, size, ctypes.byref(size)):
            raise ctypes.WinError(ctypes.get_last_error())
        # TOKEN_USER starts with the pointer to the identifier.
        sid, text = ctypes.c_void_p.from_buffer(buffer), ctypes.c_wchar_p()
        if not advapi.ConvertSidToStringSidW(sid, ctypes.byref(text)):
            raise ctypes.WinError(ctypes.get_last_error())
        try:
            return text.value
        finally:
            _local_free(text)
    finally:
        kernel.CloseHandle(token)


def access_text(path):
    """The owner and access list of a Windows file or folder, as SDDL."""
    advapi = _windows_library("advapi32")
    file_object, owner_and_dacl, revision = 1, 0x1 | 0x4, 1
    descriptor, text = ctypes.c_void_p(), ctypes.c_wchar_p()
    status = advapi.GetNamedSecurityInfoW(
        ctypes.c_wchar_p(str(path)), file_object, owner_and_dacl, None, None, None, None,
        ctypes.byref(descriptor))
    if status:
        raise ctypes.WinError(status)
    try:
        if not advapi.ConvertSecurityDescriptorToStringSecurityDescriptorW(
                descriptor, revision, owner_and_dacl, ctypes.byref(text), None):
            raise ctypes.WinError(ctypes.get_last_error())
        try:
            return text.value
        finally:
            _local_free(text)
    finally:
        _local_free(descriptor)


def _rights(text):
    if text.startswith("0x"):
        return int(text, 16)
    mask = 0
    for index in range(0, len(text), 2):
        # Letters the table lacks are read as every right.
        mask |= SDDL_RIGHTS.get(text[index:index + 2], 0xFFFFFFFF)
    return mask


def foreign_writers(sddl, rights, user):
    """The accounts besides <user> and the system's own that hold any of <rights>.

    Deny entries are not subtracted, so the answer can name an account Windows
    would refuse and never leaves out one it would admit.
    """
    trusted = TRUSTED_WRITERS | {user}
    owner = re.match(r"O:(.+?)(?=[GDS]:|$)", sddl)
    owner = owner[1] if owner else "no owner"
    found = [] if owner in trusted else [owner]
    _head, listed, entries = sddl.partition("D:")
    if not listed or entries.startswith("NO_ACCESS_CONTROL"):
        return [*found, "every account"]
    for kind, flags, held, account in re.findall(
            r"\((\w+);(\w*);(\w*);[\w-]*;[\w-]*;([\w-]+)", entries):
        inherit_only = "IO" in re.findall("..", flags)
        if kind not in ("D", "OD", "XD") and not inherit_only and account not in trusted \
                and _rights(held) & rights:
            found.append(account)
    return list(dict.fromkeys(found))


def protected_cli(executable):
    """<executable> with its links resolved, once no other account can change it.

    Starts nothing: the sandbox probe needs a CLI to run, so the CLI itself is
    judged from the host's access lists. Each folder above it counts, since
    renaming one puts another file at the same path.
    """
    cli = Path(executable).resolve()
    user = user_sid()
    wanted = [(cli, WRITE_RIGHTS | REPLACE_RIGHTS),
              (cli.parent, WRITE_RIGHTS | REPLACE_FOLDER_RIGHTS),
              *((folder, REPLACE_FOLDER_RIGHTS) for folder in cli.parent.parents)]
    for path, rights in wanted:
        accounts = foreign_writers(access_text(path), rights, user)
        if accounts:
            raise ValueError(
                f"the Codex CLI {cli} would run as the fleet user, and another Windows account "
                f"can change {path} ({', '.join(accounts)}); this CLI was not started")
    return str(cli)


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


def shim_bash(env):
    """The Bash the shims of a launch environment name: what `launch_environment`
    resolved, from the PATH behind the shim directory it put first."""
    behind = env["PATH"].split(os.pathsep)[1:]
    return resolve_bash(dict(env, PATH=os.pathsep.join(behind)))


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


def shared_code(root=ROOT):
    """(files, folders) of the code every fleet tool runs from, its suites left out."""
    files, folders = [], []
    for directory in SHARED_CODE:
        top = Path(root) / directory
        folders.append(top)
        for folder, names, entries in os.walk(top):
            names[:] = sorted(name for name in names if Path(folder, name) != top / "tests")
            folders += [Path(folder, name) for name in names]
            files += [Path(folder, name) for name in sorted(entries)]
    return files, folders


def protected_paths(env, executable, root=ROOT):
    """What a Windows session runs as the fleet user, for the sandbox-rights check.

    Windows grants the rights to a file apart from the rights to its folder,
    so every file is named, not its folder alone. `folders` hold those files.
    `parents` hold a folder a launch finds by its place, so a folder added
    beside it, or put in its place, would be the one that runs.

    Every shim starts one Bash, which runs the helper and the tool as the
    fleet user, so that Bash is protected with its folder wherever PATH
    found it.

    <executable> is the Codex CLI this launch starts. It decides which
    commands leave the sandbox and starts them, so it is protected like a
    fleet tool wherever the lookup or `FLEET_CODEX_BIN` found it.
    """
    shims = Path(env["PATH"].split(os.pathsep)[0])
    written = sorted({"fleet-help.ps1", *(shim.name for shim in shims.glob("*.ps1"))})
    bash = Path(shim_bash(env))
    code, folders = shared_code(root)
    cli = Path(executable)
    parents = [shims.parent]
    builds = desktop_builds(env)
    if builds is not None and cli.resolve().parent.parent == builds.resolve():
        # The lookup starts the newest build folder: one added here is next.
        parents.append(builds)
    return {"files": [*(str(shims / name) for name in written), str(bash),
                      *map(str, code), str(cli)],
            "folders": [str(shims), str(bash.parent), *map(str, folders), str(cli.parent)],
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
                        help="print the Codex CLI the adapter would start. Exit 1 and print "
                             "nothing with none installed; exit 2, the reason on stderr, "
                             "with one this host will not start")
    parser.add_argument("--present", action="store_true",
                        help="exit 0 if a Codex CLI is installed, else 1; print no path, so "
                             "no caller can start what this found")
    parser.add_argument("--write-shims", metavar="DIR",
                        help="write the Windows tool shims into DIR and print it")
    args = parser.parse_args(argv)
    if args.write_shims:
        print(write_shims(args.write_shims, resolve_bash()))
        return 0
    if not codex_executable():
        return 1
    if args.present:
        return 0
    try:
        print(startable_codex())
    except (ValueError, OSError) as exc:
        print(f"fleet_codex_host: {exc}", file=sys.stderr)
        return 2
    return 0


if __name__ == "__main__":
    sys.exit(main())
