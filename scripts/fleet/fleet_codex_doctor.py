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


# Run inside the Windows sandbox, under its token, over what a session runs as
# the fleet user. It writes nothing: it asks Windows to open each path for one
# right and closes whatever is granted.
#
# Windows grants the rights that change a path apart from each other, so each
# is asked for in an open of its own: writing without reading, deleting or
# renaming, rewriting the access list, taking ownership. The open is the
# native one, because `CreateFileW` adds the rights to wait on and to read
# attributes to every request, and a refusal of those would pass for a refusal
# of the right under test.
#
# Only "access denied" is a protected right. A granted open is a right the
# sandbox holds; any other status (a path that is gone, a file another process
# holds) decides nothing, and is reported as undecided, never as a pass.
#
# The paths arrive on standard input, which nothing the sandbox can write
# carries, so the command line is the same length however many files a
# checkout holds. The answer counts the files and folders that were asked
# about, for the launcher to hold against what it listed.
PROTECTED_PROBE = '''
import ctypes, json, os, sys
targets = json.load(sys.stdin)
ntdll = ctypes.WinDLL("ntdll")
GRANTED, DENIED, NO_NT_NAME = 0, 0xC0000022, -1
SHARE_EVERYTHING, CASE_INSENSITIVE = 0x7, 0x40
# A read-only attribute refuses a write whatever the access list says, and the
# right to change attributes clears it.
FILE = ((0x2, "write"), (0x4, "append to"), (0x100, "change the attributes of"),
        (0x10000, "delete or rename"), (0x40000, "change the access list of"),
        (0x80000, "take ownership of"))
# A folder above a protected one: renaming it, or the folder it holds, puts
# another tree at the same path.
ABOVE = ((0x40, "delete what is in"), (0x10000, "delete or rename"),
         (0x40000, "change the access list of"), (0x80000, "take ownership of"))
FOLDER = ((0x2, "add a file to"), (0x4, "add a folder to"), *ABOVE)


class Text(ctypes.Structure):
    _fields_ = [("length", ctypes.c_ushort), ("capacity", ctypes.c_ushort),
                ("buffer", ctypes.c_void_p)]


class Attributes(ctypes.Structure):
    _fields_ = [("size", ctypes.c_ulong), ("root", ctypes.c_void_p),
                ("name", ctypes.POINTER(Text)), ("flags", ctypes.c_ulong),
                ("security", ctypes.c_void_p), ("quality", ctypes.c_void_p)]


class Outcome(ctypes.Structure):
    _fields_ = [("status", ctypes.c_void_p), ("information", ctypes.c_void_p)]


ntdll.RtlDosPathNameToNtPathName_U.restype = ctypes.c_ubyte
ntdll.RtlDosPathNameToNtPathName_U.argtypes = (
    ctypes.c_wchar_p, ctypes.POINTER(Text), ctypes.c_void_p, ctypes.c_void_p)
ntdll.RtlFreeUnicodeString.restype = None
ntdll.RtlFreeUnicodeString.argtypes = (ctypes.POINTER(Text),)
ntdll.NtOpenFile.restype = ctypes.c_uint32
ntdll.NtOpenFile.argtypes = (
    ctypes.POINTER(ctypes.c_void_p), ctypes.c_uint32, ctypes.POINTER(Attributes),
    ctypes.POINTER(Outcome), ctypes.c_uint32, ctypes.c_uint32)
ntdll.NtClose.argtypes = (ctypes.c_void_p,)


def status_of(path, right):
    """What Windows answers an open of <path> for <right> and nothing else."""
    name = Text()
    if not ntdll.RtlDosPathNameToNtPathName_U(path, ctypes.byref(name), None, None):
        return NO_NT_NAME
    try:
        handle = ctypes.c_void_p()
        attributes = Attributes(ctypes.sizeof(Attributes), None, ctypes.pointer(name),
                                CASE_INSENSITIVE, None, None)
        status = ntdll.NtOpenFile(ctypes.byref(handle), right, ctypes.byref(attributes),
                                  ctypes.byref(Outcome()), SHARE_EVERYTHING, 0)
    finally:
        ntdll.RtlFreeUnicodeString(ctypes.byref(name))
    if status == GRANTED:
        ntdll.NtClose(handle)
    return status


allowed, undecided, refused, judged = [], [], 0, {"files": 0, "folders": 0}


def judge(wording, subject, status):
    global refused
    if status == GRANTED:
        allowed.append(wording + " " + subject)
    elif status == DENIED:
        refused += 1
    else:
        line = "%s (Windows status 0x%08X)" % (subject, status & 0xFFFFFFFF)
        if line not in undecided:
            undecided.append(line)


for folder, names in targets["files"]:
    paths = [os.path.join(folder, name) for name in names]
    for right, wording in FILE:
        statuses = [status_of(path, right) for path in paths]
        if len(paths) > 1 and set(statuses) == {GRANTED}:
            judge(wording, "all %d files of %s" % (len(paths), folder), GRANTED)
        else:
            for path, status in zip(paths, statuses):
                judge(wording, path, status)
    judged["files"] += len(paths)
folders = list(dict.fromkeys(targets["folders"] + targets["parents"]))
above = []
for path in folders:
    while os.path.dirname(path) != path:
        path = os.path.dirname(path)
        above.append(path)
for path in folders:
    for right, wording in FOLDER:
        judge(wording, path, status_of(path, right))
    judged["folders"] += 1
for path in dict.fromkeys(above):
    if path not in folders:
        for right, wording in ABOVE:
            judge(wording, path, status_of(path, right))
print(json.dumps(dict(judged, allowed=allowed, undecided=undecided, refused=refused)))
'''


REPORTED_FINDINGS = 12


def _listed(findings):
    """The findings as one line; a host open throughout names hundreds."""
    shown = "; ".join(findings[:REPORTED_FINDINGS])
    more = len(findings) - REPORTED_FINDINGS
    return shown + (f"; and {more} more" if more > 0 else "")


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


def protected_listing(protected):
    """PROTECTED_PROBE's standard input: the files grouped by folder, so a
    folder whose files all hold a right is reported in one line."""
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
    argv = _sandbox(codex, roots, [sys.executable, "-c", PROTECTED_PROBE])
    result = subprocess.run(argv, cwd=worktree, env=env, input=protected_listing(protected),
                            capture_output=True, text=True, timeout=60)
    try:
        answer = json.loads(result.stdout)
        allowed, undecided = list(answer["allowed"]), list(answer["undecided"])
        refused = int(answer["refused"])
        judged = {"files": int(answer["files"]), "folders": int(answer["folders"])}
    except (ValueError, TypeError, KeyError) as exc:
        raise ValueError(
            "Codex sandbox protection probe could not run: " + result.stderr[-2000:]) from exc
    if result.returncode or allowed:
        raise ValueError("the Codex sandbox can change what runs as the fleet user: "
                         + (_listed(allowed) or result.stderr[-2000:]))
    if undecided:
        raise ValueError("the Codex sandbox was not refused everything that changes what runs "
                         "as the fleet user; Windows did not decide: " + _listed(undecided))
    listed = {"files": len(protected["files"]),
              "folders": len({*protected["folders"], *protected["parents"]})}
    if any(judged[kind] < listed[kind] for kind in listed):
        raise ValueError(
            "Codex sandbox protection probe judged {} of {} files and {} of {} folders".format(
                judged["files"], listed["files"], judged["folders"], listed["folders"]))
    if not refused:
        raise ValueError("Codex sandbox protection probe checked nothing")
    argv = _sandbox(codex, roots, ["powershell.exe", "-Command", SHELL_PROBE_TOOL])
    result = subprocess.run(argv, cwd=worktree, env=env, capture_output=True, timeout=120)
    output = result.stdout.decode("utf-8", "replace")
    if result.returncode or SHELL_PROBE_MARK not in output:
        detail = (result.stderr.decode("utf-8", "replace") or output).strip()[-2000:]
        raise ValueError(
            f"PowerShell could not run {SHELL_PROBE_TOOL} in the Codex sandbox "
            f"(exit {result.returncode}): {detail or 'no output'}")
    return {"tool": SHELL_PROBE_TOOL, "ok": True, "protected": protected["folders"],
            "files_judged": judged["files"], "folders_judged": judged["folders"],
            "rights_refused": refused}
