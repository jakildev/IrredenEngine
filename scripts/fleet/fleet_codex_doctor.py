"""Exercise configured Codex sandbox writes without calling a model."""

import json
import os
import subprocess
import sys
from pathlib import Path

from fleet_codex_host import protected_cli

# Run inside the same OS sandbox as the worker. Access checks like os.access
# cannot detect Seatbelt/Landlock restrictions; actual create/delete can.
PROBE = '''
import json, pathlib, sys, tempfile
results = []
for value in json.loads(sys.argv[1]):
    path = pathlib.Path(value)
    try:
        path.mkdir(parents=True, exist_ok=True)
        with tempfile.TemporaryDirectory(prefix="fleet-permission-probe-", dir=path) as temp:
            probe = pathlib.Path(temp) / "write"
            probe.write_text("sandbox write probe")
            probe.rename(probe.with_name("renamed"))
        results.append({"path": value, "ok": True})
    except OSError as exc:
        results.append({"path": value, "ok": False, "reason": str(exc)})
print(json.dumps(results))
sys.exit(int(any(not result["ok"] for result in results)))
'''


DISPLAY_PROBE = '''
import ctypes, ctypes.util
cg = ctypes.CDLL(ctypes.util.find_library("CoreGraphics"))
objc = ctypes.CDLL(ctypes.util.find_library("objc"))
ctypes.CDLL(ctypes.util.find_library("AppKit"))
ids = (ctypes.c_uint32 * 16)()
count = ctypes.c_uint32(0)
err = cg.CGGetOnlineDisplayList(16, ids, ctypes.byref(count))
if err:
    print(-abs(err), -abs(err), -abs(err))
else:
    cg.CGDisplayIsAsleep.argtypes = [ctypes.c_uint32]
    cg.CGDisplayIsAsleep.restype = ctypes.c_bool
    awake = sum(not cg.CGDisplayIsAsleep(ids[index]) for index in range(count.value))
    objc.objc_getClass.argtypes = [ctypes.c_char_p]
    objc.objc_getClass.restype = ctypes.c_void_p
    objc.sel_registerName.argtypes = [ctypes.c_char_p]
    objc.sel_registerName.restype = ctypes.c_void_p
    objc.objc_msgSend.argtypes = [ctypes.c_void_p, ctypes.c_void_p]
    objc.objc_msgSend.restype = ctypes.c_void_p
    screens = objc.objc_msgSend(objc.objc_getClass(b"NSScreen"),
                                objc.sel_registerName(b"screens"))
    objc.objc_msgSend.restype = ctypes.c_ulong
    screen_count = objc.objc_msgSend(screens, objc.sel_registerName(b"count"))
    print(count.value, awake, screen_count)
'''


def classify_display(online, awake, screens):
    if online < 1:
        return "none"
    if awake < 1 or screens < 1:
        return "mismatch"
    return "ok"


def display_counts(platform=sys.platform, timeout=30):
    """Return CoreGraphics, awake, and NSScreen counts on macOS."""
    if platform != "darwin":
        return None
    result = subprocess.run([sys.executable, "-c", DISPLAY_PROBE],
                            capture_output=True, text=True, timeout=timeout)
    try:
        online, awake, screens = (int(value) for value in result.stdout.split())
    except ValueError as exc:
        raise ValueError(
            f"invalid display probe output {result.stdout.strip()!r}; "
            f"{result.stderr.strip()[-500:] or 'no stderr'}") from exc
    return online, awake, screens


def probe_display(platform=sys.platform):
    """Count displays the launcher's session sees; allow-listed render commands inherit it.

    Returns None off macOS. Raises when a demo launched from this session
    could only idle to the fleet-run watchdog.
    """
    if platform != "darwin":
        return None
    try:
        counts = display_counts(platform)
    except ValueError as exc:
        counts = None
        detail = str(exc)
    else:
        detail = "no stderr"
    if counts is None or counts[0] < 1:
        online = None if counts is None else counts[0]
        raise ValueError(
            f"no display session (CoreGraphics online displays: {online}; {detail}). "
            "fleet-run and the display "
            "validators would time out. Start fleet-up from a logged-in GUI (Aqua) "
            "session, not ssh or a LaunchDaemon, then re-run "
            "`fleet-codex --role worker --doctor`.")
    return counts[0]


def _sandbox(codex, roots, command):
    return [codex, "sandbox",
            "-c", 'sandbox_mode="workspace-write"',
            "-c", "sandbox_workspace_write.network_access=true",
            "-c", "sandbox_workspace_write.writable_roots=" + json.dumps(roots),
            "--", *command]


def probe(worktree, roots, codex):
    # The Windows sandbox is a second account: it is granted the roots that
    # exist and cannot create one whose parent it may not write.
    for root in roots:
        Path(root).mkdir(parents=True, exist_ok=True)
    argv = _sandbox(codex, roots, [sys.executable, "-c", PROBE, json.dumps(roots)])
    result = subprocess.run(argv, cwd=worktree, capture_output=True, text=True, timeout=60)
    try:
        checks = json.loads(result.stdout)
    except ValueError as exc:
        raise ValueError("Codex sandbox probe could not run: " + result.stderr[-2000:]) from exc
    failures = [entry for entry in checks if not entry["ok"]]
    if result.returncode or failures:
        raise ValueError("Codex sandbox writes blocked: " + json.dumps(failures))
    return checks


SHELL_PROBE_TOOL = "fleet-help"
# Every row of the index it prints names a tool.
SHELL_PROBE_MARK = "fleet-"


# Run inside the sandbox over what a session runs as the fleet user. Nothing is
# written when the host is sound: each attempt has to be refused. A write that
# succeeds is reported whether or not its probe can be removed afterwards, and
# each run uses its own name, so a probe left behind is never read as a refusal.
PROTECTED_PROBE = '''
import json, os, sys
targets = json.loads(sys.argv[1])
name = ".fleet-write-probe-" + os.urandom(8).hex()
allowed = []
for folder, names in targets["files"]:
    written = []
    for path in [os.path.join(folder, entry) for entry in names]:
        try:
            with open(path, "r+b"):
                pass
            written.append(path)
        except OSError:
            pass
    if len(written) == len(names) > 1:
        allowed.append("write all %d files of %s" % (len(names), folder))
    else:
        allowed += ["write " + path for path in written]
for path in targets["folders"]:
    probe = os.path.join(path, name)
    try:
        with open(probe, "xb"):
            pass
    except OSError:
        continue
    allowed.append("add a file to " + path)
    try:
        os.unlink(probe)
    except OSError:
        pass
for path in targets["parents"]:
    probe = os.path.join(path, name)
    try:
        os.mkdir(probe)
    except OSError:
        continue
    allowed.append("add a folder to " + path)
    try:
        os.rmdir(probe)
    except OSError:
        pass
print(json.dumps(allowed))
'''


def _inside(path, roots):
    path = Path(path).resolve()
    for root in map(Path, roots):
        if path == root or root in path.parents:
            return root
    return None


def check_cli(executable, roots):
    """The path of a CLI a Windows session may start, checked before its first run.

    Every other check here runs the CLI, so this one reads the host instead.
    """
    root = _inside(executable, roots)
    if root is not None:
        raise ValueError(f"{executable} runs as the fleet user and is inside "
                         f"the sandbox-writable root {root}")
    return protected_cli(executable)


def protected_argument(protected):
    """PROTECTED_PROBE's argument. Files are grouped by folder: a command line
    holds 32767 characters, which the full path of every tool would near."""
    files = {}
    for path in protected["files"]:
        files.setdefault(os.path.dirname(path), []).append(os.path.basename(path))
    return json.dumps(dict(protected, files=list(files.items())))


def probe_shell(worktree, roots, env, protected, codex):
    """Run one fleet tool the way a Windows session does: PowerShell, inside the sandbox.

    A host whose script execution policy refuses the tool shims, or whose PATH
    resolves the extensionless script ahead of its shim, starts nothing and
    still reports success, so the check reads the tool's output.

    An allowed command runs its shim and tool as the fleet user, so the
    sandbox account must not be able to change either: `protected` names them.
    """
    for path in (*protected["files"], *protected["folders"], *protected["parents"]):
        root = _inside(path, roots)
        if root is not None:
            raise ValueError(
                f"{path} runs as the fleet user and is inside the sandbox-writable root {root}")
    argv = _sandbox(codex, roots, [sys.executable, "-c", PROTECTED_PROBE,
                                   protected_argument(protected)])
    result = subprocess.run(argv, cwd=worktree, env=env, capture_output=True, text=True,
                            timeout=60)
    try:
        allowed = json.loads(result.stdout)
    except ValueError as exc:
        raise ValueError(
            "Codex sandbox protection probe could not run: " + result.stderr[-2000:]) from exc
    if result.returncode or allowed:
        raise ValueError("the Codex sandbox can change what runs as the fleet user: "
                         + ("; ".join(allowed) or result.stderr[-2000:]))
    argv = _sandbox(codex, roots, ["powershell.exe", "-Command", SHELL_PROBE_TOOL])
    result = subprocess.run(argv, cwd=worktree, env=env, capture_output=True, timeout=120)
    output = result.stdout.decode("utf-8", "replace")
    if result.returncode or SHELL_PROBE_MARK not in output:
        detail = (result.stderr.decode("utf-8", "replace") or output).strip()[-2000:]
        raise ValueError(
            f"PowerShell could not run {SHELL_PROBE_TOOL} in the Codex sandbox "
            f"(exit {result.returncode}): {detail or 'no output'}")
    return {"tool": SHELL_PROBE_TOOL, "ok": True, "protected": protected["folders"]}
