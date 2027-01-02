#!/usr/bin/env python3
"""Host-wide benchmark quiet-window state machine."""

from __future__ import annotations

import argparse
import contextlib
import ctypes
import ctypes.wintypes
import errno
import functools
import json
import math
import operator
import os
import platform
import re
import shutil
import signal
import subprocess
import sys
import tempfile
import time
import uuid
from collections.abc import Callable, Iterator
from pathlib import Path
from typing import IO, TypeVar

try:
    import fcntl
except ImportError:
    fcntl = None
    import msvcrt

T = TypeVar("T")

ROOT = Path(os.environ["IR_LOCK_ROOT"]) / "quiet"
RECORDS = ROOT / "records"
LEASES = ROOT / "leases"
DROPPED = ROOT / "dropped"
DISABLED = ROOT / "disabled"
LEDGER = ROOT / "ledger"
HOLD_LOCK = ROOT / "hold.lock"
# The id and tag of the last lease created on the host, written before the lease.
LAST_LEASE = ROOT / "last-lease.json"
# The record ids of the last holds that began, written before their commands can run.
LAST_HOLD = ROOT / "last-hold.json"
# Stops no process could undo before their lease went or named another runtime.
STOPS = ROOT / "stops"
RUNTIME_FILE = "runtime.json"
RUNTIME_HELD_FILE = "runtime-held.json"
# Not `.json`: no scan for parker rows may read a parker's note as one.
NOTE_SUFFIX = ".running"
ENDED_SUFFIX = ".ended"
# Beside the rows: held for a parker's first row, and to remove another's.
ROWS_LOCK = "rows.lock"
# The report line of a runtime that died while a window had it stopped.
RUNTIME_GONE = "runtime-gone"
# A held runtime is stopped with a signal no process can ignore; native Windows
# has none, and a lease there keeps a runtime that is only sampled.
HOLDS_RUNTIMES = fcntl is not None and hasattr(signal, "SIGSTOP")
REQUIRED_RECORD_FIELDS = frozenset(
    {"pid", "phase", "requested_at", "linger_seconds", "max_seconds"}
)
# What a ledger entry keeps of its record: the stamps that say when it kept the
# dispatcher's gate closed. All are on the now() clock.
LEDGER_FIELDS = (
    "requested_at",
    "draining_at",
    "held_at",
    "barrier_at",
    "released_at",
    "linger_seconds",
    "max_seconds",
    "budget_ends_at",
)
LEDGER_LAYOUTS = (
    frozenset({"requested_at", "linger_seconds", "max_seconds"}),
    frozenset({"disabled_at", "enabled_at"}),
)
# A hung table read freezes covered_through, which reads as an uncovered lease.
MSYS_PS_TIMEOUT_SECONDS = 5.0
REPLACE_ATTEMPTS = 20
REPLACE_BACKOFF_SECONDS = 0.025
LOCK_RETRY_SECONDS = 0.025


def now() -> float:
    return float(os.environ.get("IR_QUIET_NOW", time.time()))


def replace_retrying_sharing_violation(source: str, destination: Path) -> None:
    """os.replace that outlasts a concurrent reader of the destination.

    Windows refuses the replace with ERROR_ACCESS_DENIED while any process
    holds the destination open without FILE_SHARE_DELETE, which Python's
    open() never passes. Readers hold it for microseconds, so a short bounded
    retry always lands; POSIX rename has no such window.
    """
    for attempt in range(REPLACE_ATTEMPTS):
        try:
            os.replace(source, destination)
            return
        except PermissionError:
            if attempt == REPLACE_ATTEMPTS - 1:
                raise
            time.sleep(REPLACE_BACKOFF_SECONDS)


def retrying(action: Callable[[], T]) -> T | None:
    """The answer of `action`, asked again while a file is refused or half read; None in the end."""
    for attempt in range(REPLACE_ATTEMPTS):
        if attempt:
            time.sleep(REPLACE_BACKOFF_SECONDS)
        with contextlib.suppress(OSError, ValueError):
            return action()
    return None


def atomic_json(path: Path, value: dict) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    replace_json(path, value)


def replace_json(path: Path, value: dict) -> None:
    """Write through a temp file beside `path`; creates no directory."""
    fd, temp_name = tempfile.mkstemp(prefix=f".{path.name}.", dir=path.parent)
    try:
        with os.fdopen(fd, "w", encoding="utf-8") as handle:
            json.dump(value, handle, sort_keys=True)
            handle.write("\n")
        replace_retrying_sharing_violation(temp_name, path)
    finally:
        try:
            os.unlink(temp_name)
        except FileNotFoundError:
            pass


def read_present(path: Path) -> dict | None:
    """One read of `path`: None only when nothing is there, OSError or ValueError if unread.

    What it holds may be damaged, so a caller that acts on it takes `read_agreed`.
    """
    try:
        with path.open(encoding="utf-8") as handle:
            value = json.load(handle)
    except (FileNotFoundError, NotADirectoryError):
        return None
    if not isinstance(value, dict):
        raise ValueError(f"{path}: not an object")
    return value


def agreed(read: Callable[[], T], source: Path | str) -> T:
    """The answer of `read` that two calls in a row give, so one wrong answer changes nothing.

    ValueError where no two of four agree. Four cover a wrong second answer, and
    a writer that changes what is read beside it.
    """
    last = read()
    for _ in range(3):
        value, last = last, read()
        if last == value:
            return value
    raise ValueError(f"{source}: no two reads agree")


def read_agreed(path: Path) -> dict | None:
    """As `read_present`, for a value, or an absence, that one damaged read cannot change."""
    return agreed(functools.partial(read_present, path), path)


def read_json(path: Path) -> dict | None:
    """As `read_agreed`; None as well where the file cannot be read."""
    try:
        return read_agreed(path)
    except (OSError, ValueError):
        return None


def absent(path: Path) -> bool:
    """Nothing is at `path`, by two looks in a row; False where that cannot be told."""
    for _ in range(2):
        try:
            os.lstat(path)
        except (FileNotFoundError, NotADirectoryError):
            continue
        except OSError:
            return False
        return False
    return True


def listed(directory: Path) -> list[Path] | None:
    """The entries of `directory`, none when it is not there; None when it cannot be listed."""
    def once() -> list[Path]:
        try:
            return sorted(directory.iterdir())
        except (FileNotFoundError, NotADirectoryError):
            return []

    try:
        return agreed(once, directory)
    except (OSError, ValueError):
        return None


def windows_native_pid(pid: int, owner_token: str = "") -> int:
    match = re.match(r"\s*(\d+)\b", owner_token)
    return int(match.group(1)) if match else pid


def owner_token_root(owner_token: str) -> str:
    """The runtime root of a "<windows-pid> <cygwin-root>" token; may contain spaces."""
    match = re.match(r"\s*\d+\s+(.*\S)", owner_token)
    return match.group(1) if match else ""


def windows_native_alive(pid: int, *, strict: bool = False) -> bool:
    """Whether `pid` still runs.

    One that cannot be read counts as running, or raises OSError with `strict`.
    """
    library = kernel32()
    handle = library.OpenProcess(0x1000, False, pid)
    if not handle:
        # ERROR_INVALID_PARAMETER is the result for a PID that no longer exists.
        error = ctypes.get_last_error()
        if strict and error != 87:
            raise ctypes.WinError(error)
        return error != 87
    try:
        code = ctypes.c_ulong()
        if not library.GetExitCodeProcess(handle, ctypes.byref(code)):
            if strict:
                raise ctypes.WinError(ctypes.get_last_error())
            return True
        return code.value == 259
    finally:
        library.CloseHandle(handle)


def windows_pid_alive(pid: int, owner_token: str = "") -> bool:
    return windows_native_alive(windows_native_pid(pid, owner_token))


def pid_alive(pid: int, owner_token: str = "") -> bool:
    if pid <= 0:
        return False
    if os.name == "nt":
        return windows_pid_alive(pid, owner_token)
    try:
        os.kill(pid, 0)
        return True
    except PermissionError:
        return True
    except ProcessLookupError:
        return False


class ProcBsdInfo(ctypes.Structure):
    _fields_ = [
        ("flags", ctypes.c_uint32),
        ("status", ctypes.c_uint32),
        ("xstatus", ctypes.c_uint32),
        ("pid", ctypes.c_uint32),
        ("ppid", ctypes.c_uint32),
        ("ids", ctypes.c_uint32 * 7),
        ("comm", ctypes.c_char * 16),
        ("name", ctypes.c_char * 32),
        ("process_fields", ctypes.c_uint32 * 6),
        ("start_tvsec", ctypes.c_uint64),
        ("start_tvusec", ctypes.c_uint64),
    ]


class ProcessEntry32W(ctypes.Structure):
    _fields_ = [
        ("dwSize", ctypes.c_uint32),
        ("cntUsage", ctypes.c_uint32),
        ("th32ProcessID", ctypes.c_uint32),
        ("th32DefaultHeapID", ctypes.c_size_t),
        ("th32ModuleID", ctypes.c_uint32),
        ("cntThreads", ctypes.c_uint32),
        ("th32ParentProcessID", ctypes.c_uint32),
        ("pcPriClassBase", ctypes.c_long),
        ("dwFlags", ctypes.c_uint32),
        ("szExeFile", ctypes.c_wchar * 260),
    ]


@functools.lru_cache(maxsize=None)
def kernel32():
    """A private kernel32 handle, so these prototypes never leak into ctypes.windll."""
    library = ctypes.WinDLL("kernel32", use_last_error=True)
    handle = ctypes.wintypes.HANDLE
    library.CreateToolhelp32Snapshot.restype = handle
    library.CreateToolhelp32Snapshot.argtypes = [ctypes.c_uint32, ctypes.c_uint32]
    for name in ("Process32FirstW", "Process32NextW"):
        function = getattr(library, name)
        function.restype = ctypes.wintypes.BOOL
        function.argtypes = [handle, ctypes.POINTER(ProcessEntry32W)]
    library.OpenProcess.restype = handle
    library.OpenProcess.argtypes = [ctypes.c_uint32, ctypes.wintypes.BOOL, ctypes.c_uint32]
    library.GetExitCodeProcess.argtypes = [handle, ctypes.POINTER(ctypes.c_ulong)]
    library.GetExitCodeProcess.restype = ctypes.wintypes.BOOL
    library.GetProcessTimes.restype = ctypes.wintypes.BOOL
    library.GetProcessTimes.argtypes = [handle] + [ctypes.POINTER(ctypes.c_uint64)] * 4
    library.CloseHandle.restype = ctypes.wintypes.BOOL
    library.CloseHandle.argtypes = [handle]
    return library


def win32_parents() -> dict[int, int]:
    library = kernel32()
    snapshot = library.CreateToolhelp32Snapshot(0x2, 0)
    if snapshot in (None, ctypes.c_void_p(-1).value):
        raise ctypes.WinError(ctypes.get_last_error())
    try:
        entry = ProcessEntry32W()
        entry.dwSize = ctypes.sizeof(entry)
        parents = {}
        found = library.Process32FirstW(snapshot, ctypes.byref(entry))
        while found:
            parents[int(entry.th32ProcessID)] = int(entry.th32ParentProcessID)
            found = library.Process32NextW(snapshot, ctypes.byref(entry))
        return parents
    finally:
        library.CloseHandle(snapshot)


def parse_msys_ps(text: str) -> dict[int, tuple[int, int]]:
    """Map MSYS pid -> (MSYS ppid, Windows pid) from a runtime's bare `ps`."""
    rows = {}
    for line in text.splitlines():
        fields = line.split()
        if fields and not fields[0].isdigit():
            fields = fields[1:]
        if len(fields) < 4 or not all(field.isdigit() for field in fields[:4]):
            continue
        pid, ppid, _, winpid = (int(field) for field in fields[:4])
        rows[pid] = (ppid, winpid)
    return rows


def read_msys_table(runtime_root: Path) -> dict[int, tuple[int, int]]:
    """One runtime's process table. Raises when it cannot be read: callers fail closed."""
    result = subprocess.run(
        [str(Path(runtime_root) / "usr" / "bin" / "ps.exe")],
        capture_output=True,
        text=True,
        timeout=MSYS_PS_TIMEOUT_SECONDS,
        check=True,
    )
    return parse_msys_ps(result.stdout)


def merge_msys_parents(
    win32: dict[int, int], tables: list[dict[int, tuple[int, int]]]
) -> dict[int, int]:
    """Win32 creator links, overridden by MSYS parentage wherever the MSYS parent is live.

    An MSYS exec replaces the image with a new Windows process whose creator has
    exited, so the Win32 chain breaks there; the runtime's table still knows the
    logical parent.
    """
    parents = dict(win32)
    for table in tables:
        for ppid, winpid in table.values():
            parent = table.get(ppid)
            if parent is not None and parent[1] != winpid:
                parents[winpid] = parent[1]
    return parents


def process_parents(runtime_roots: tuple[Path, ...] = ()) -> dict[int, int]:
    system = platform.system()
    if system == "Linux":
        parents: dict[int, int] = {}
        for entry in Path("/proc").iterdir():
            if not entry.name.isdigit():
                continue
            try:
                stat = (entry / "stat").read_text(encoding="utf-8")
                tail = stat[stat.rfind(")") + 2 :].split()
                parents[int(entry.name)] = int(tail[1])
            except (FileNotFoundError, ProcessLookupError, ValueError, IndexError):
                continue
        return parents
    if system == "Darwin":
        libproc = ctypes.CDLL("/usr/lib/libproc.dylib")
        count = libproc.proc_listallpids(None, 0)
        pids = (ctypes.c_int * max(count * 2, 1))()
        count = libproc.proc_listallpids(pids, ctypes.sizeof(pids))
        parents = {}
        for pid in pids[:count]:
            info = ProcBsdInfo()
            # Include zombies until their CPU transfers to the reaping parent.
            size = libproc.proc_pidinfo(pid, 3, 1, ctypes.byref(info), ctypes.sizeof(info))
            if size == ctypes.sizeof(info):
                parents[int(info.pid)] = int(info.ppid)
        return parents
    if system == "Windows":
        return merge_msys_parents(
            win32_parents(), [read_msys_table(root) for root in runtime_roots]
        )
    output = subprocess.check_output(
        ["ps", "-A", "-o", "pid=,ppid="], text=True, stderr=subprocess.DEVNULL
    )
    parents = {}
    for line in output.splitlines():
        fields = line.split()
        if len(fields) == 2:
            parents[int(fields[0])] = int(fields[1])
    return parents


class RusageInfoV2(ctypes.Structure):
    _fields_ = [
        ("uuid", ctypes.c_ubyte * 16),
        ("user_time", ctypes.c_uint64),
        ("system_time", ctypes.c_uint64),
        ("pkg_idle_wkups", ctypes.c_uint64),
        ("interrupt_wkups", ctypes.c_uint64),
        ("pageins", ctypes.c_uint64),
        ("wired_size", ctypes.c_uint64),
        ("resident_size", ctypes.c_uint64),
        ("phys_footprint", ctypes.c_uint64),
        ("proc_start_abstime", ctypes.c_uint64),
        ("proc_exit_abstime", ctypes.c_uint64),
        ("child_user_time", ctypes.c_uint64),
        ("child_system_time", ctypes.c_uint64),
        ("child_pkg_idle_wkups", ctypes.c_uint64),
        ("child_interrupt_wkups", ctypes.c_uint64),
        ("child_pageins", ctypes.c_uint64),
        ("child_elapsed_abstime", ctypes.c_uint64),
        ("diskio_bytesread", ctypes.c_uint64),
        ("diskio_byteswritten", ctypes.c_uint64),
    ]


class MachTimebaseInfo(ctypes.Structure):
    _fields_ = [("numer", ctypes.c_uint32), ("denom", ctypes.c_uint32)]


def cpu_time(pid: int) -> float:
    system = platform.system()
    if system == "Linux":
        stat = Path(f"/proc/{pid}/stat").read_text(encoding="utf-8")
        fields = stat[stat.rfind(")") + 2 :].split()
        ticks = sum(int(fields[index]) for index in (11, 12, 13, 14))
        return ticks / os.sysconf("SC_CLK_TCK")
    if system == "Darwin":
        info = RusageInfoV2()
        libproc = ctypes.CDLL("/usr/lib/libproc.dylib")
        result = libproc.proc_pid_rusage(
            pid, 2, ctypes.byref(info)
        )
        if result != 0:
            raise ProcessLookupError(pid)
        absolute = (
            info.user_time
            + info.system_time
            + info.child_user_time
            + info.child_system_time
        )
        timebase = MachTimebaseInfo()
        libsystem = ctypes.CDLL(None)
        if libsystem.mach_timebase_info(ctypes.byref(timebase)) != 0 or timebase.denom == 0:
            raise OSError("mach_timebase_info failed")
        return absolute * timebase.numer / timebase.denom / 1_000_000_000
    # Own user + kernel time only: Windows never folds a reaped child into its parent.
    # A process that cannot be opened or read is reported gone, so a member exiting
    # mid-snapshot is skipped rather than failing the whole sample.
    times = windows_process_times(pid)
    if times is None:
        raise ProcessLookupError(pid)
    return (times[2] + times[3]) / 10_000_000


def windows_process_times(pid: int) -> tuple[int, int, int, int] | None:
    """GetProcessTimes' creation, exit, kernel and user FILETIMEs; None when unreadable."""
    library = kernel32()
    handle = library.OpenProcess(0x1000, False, pid)
    if not handle:
        return None
    try:
        times = [ctypes.c_uint64() for _ in range(4)]
        if not library.GetProcessTimes(handle, *(ctypes.byref(value) for value in times)):
            return None
        return tuple(value.value for value in times)
    finally:
        library.CloseHandle(handle)


def windows_process_start(pid: int) -> int | None:
    times = windows_process_times(pid)
    return times[0] if times else None


def read_start(pid: int, owner_token: str = "") -> int | None:
    """One read of the stamp `process_start` returns; None as well where that read failed."""
    if os.name == "nt":
        return windows_process_start(windows_native_pid(pid, owner_token))
    system = platform.system()
    if system == "Linux":
        try:
            stat = Path(f"/proc/{pid}/stat").read_text(encoding="utf-8")
            fields = stat[stat.rfind(")") + 2 :].split()
            # An ended process keeps its entry, stamp included, until its
            # parent collects it, and a signal sent to it still succeeds.
            # macOS already gives such a process no stamp.
            if fields[0] in ("Z", "X"):
                return None
            return int(fields[19])
        except (OSError, ValueError, IndexError):
            return None
    if system == "Darwin":
        info = ProcBsdInfo()
        libproc = ctypes.CDLL("/usr/lib/libproc.dylib")
        size = libproc.proc_pidinfo(pid, 3, 0, ctypes.byref(info), ctypes.sizeof(info))
        if size != ctypes.sizeof(info):
            return None
        return int(info.start_tvsec) * 1_000_000 + int(info.start_tvusec)
    return None


def process_start(pid: int, owner_token: str = "") -> int | None:
    """An opaque start stamp, comparable only with another from this host.

    None for a process that has ended, and for one that cannot be read:
    `process_gone` tells the two apart. One failed read changes nothing, since
    the answer is one that two reads in a row give, as in `read_agreed`.
    """
    try:
        return agreed(functools.partial(read_start, pid, owner_token), f"pid {pid}")
    except ValueError:
        return None


def own_start() -> int:
    """This process's start stamp; 0 when it cannot be read."""
    return process_start(os.getpid(), str(os.getpid())) or 0


def process_ended(pid: int) -> bool:
    """Whether `pid` names no running process: none, or one that has ended and is not yet collected.

    False for a process this one may not read, as another user's or one outside
    its sandbox: that is not known to have ended.
    """
    if not pid_alive(pid):
        return True
    system = platform.system()
    if os.name != "nt" and system == "Linux":
        try:
            stat = Path(f"/proc/{pid}/stat").read_text(encoding="utf-8")
            return stat[stat.rfind(")") + 2 :].split()[0] in ("Z", "X")
        except FileNotFoundError:
            # Gone since the probe, or an entry hidden from this user.
            return not pid_alive(pid)
        except (OSError, IndexError):
            return False
    if os.name != "nt" and system == "Darwin":
        info = ProcBsdInfo()
        libproc = ctypes.CDLL("/usr/lib/libproc.dylib", use_errno=True)
        ctypes.set_errno(0)
        size = libproc.proc_pidinfo(pid, 3, 0, ctypes.byref(info), ctypes.sizeof(info))
        return size != ctypes.sizeof(info) and ctypes.get_errno() == errno.ESRCH
    return False


def pin_launcher(pid: int, owner_token: str) -> tuple[int, str, int] | None:
    """The launcher pinned to its start stamp; None when it is already gone.

    IncompletePoll where that cannot be told, and where the stamp cannot be read:
    pinned by its pid alone, a launcher is followed to whatever takes that pid.
    The launcher started before this process, so a pid stamped later is a
    recycled one.
    """
    source = f"launcher pid={pid}"
    if not observed_alive(pid, owner_token, source):
        return None
    stamp = process_start(pid, owner_token)
    own = own_start()
    if stamp is None:
        if process_gone(pid, owner_token, source):
            return None
        raise IncompletePoll(f"{source} start time could not be read")
    if not own:
        raise IncompletePoll("this process's own start time could not be read")
    if stamp > own:
        return None
    return pid, owner_token, stamp


def launcher_ended(launcher: tuple[int, str, int]) -> bool | None:
    """Whether the launcher is gone, or its pid another's; None when it cannot be told."""
    pid, owner_token, stamp = launcher
    try:
        return not same_process(pid, owner_token, stamp, f"launcher pid={pid}")
    except IncompletePoll:
        return None


def descendants(root: int, children: dict[int, list[int]]) -> set[int]:
    result = {root}
    pending = [root]
    while pending:
        for child in children.get(pending.pop(), []):
            if child not in result:
                result.add(child)
                pending.append(child)
    return result


def child_lists(parents: dict[int, int]) -> dict[int, list[int]]:
    children: dict[int, list[int]] = {}
    for child, parent in parents.items():
        children.setdefault(parent, []).append(child)
    return children


def cpu_times(pids: set[int]) -> dict[int, float]:
    values = {}
    for pid in pids:
        try:
            values[pid] = cpu_time(pid)
        except (FileNotFoundError, ProcessLookupError, subprocess.SubprocessError):
            continue
    return values


def tree_snapshot(
    holder: int, excluded_roots: set[int], runtime_roots: tuple[Path, ...] = ()
) -> tuple[dict[int, float], dict[int, int]]:
    parents = process_parents(runtime_roots)
    children = child_lists(parents)
    members = descendants(holder, children)
    for root in excluded_roots:
        members.difference_update(descendants(root, children))
    values = cpu_times(members)
    if holder not in values:
        raise ProcessLookupError(holder)
    return values, parents


def settled_snapshot(
    holder: int,
    excluded: set[int],
    runtime_roots: tuple[Path, ...],
    parks: Parks,
) -> tuple[dict[int, float], dict[int, int], dict[int, float]]:
    """Keep the holder and park totals on the same side of a reap."""
    while True:
        values, parents = tree_snapshot(holder, excluded, runtime_roots)
        seen = park_cpu(holder, parents, parks)
        if seen is not None:
            return values, parents, seen


def park_cpu(
    holder: int, parents: dict[int, int], parks: Parks
) -> dict[int, float] | None:
    """A missing process may have handed its CPU to an already-read ancestor."""
    # Windows never folds a child's CPU into its parent.
    if not parks or platform.system() == "Windows":
        return {}
    children = child_lists(parents)
    members = descendants(holder, children)
    seen = {}
    for root in parks.keys() & members:
        pids = descendants(root, children)
        times = cpu_times(pids)
        # A child read before its parent may already be in the parent's
        # total. Retry only on a reap, never for a live but unreadable pid.
        if any(not pid_alive(pid) for pid in pids):
            return None
        seen[root] = sum(times.values())
    return seen


def ended_by_itself(evidence: tuple[Path, ...]) -> bool:
    """A reused pid cannot vouch for the end of a park whose note write failed.

    An older helper can erase the only row before a later parker publishes.
    While a row occupies that path, require the sampled park's own exit record.
    With no row, check for a sweep that moved it to the note.
    """
    *stand_in, last = evidence
    for path in stand_in:
        try:
            if read_agreed(path) is not None:
                ended = read_agreed(last.with_suffix(ENDED_SUFFIX))
                return ended is not None and ended.get("note") == last.name
        except (OSError, ValueError):
            return False
    return absent(last)


def ended_park_cpu(
    parks: Parks,
    seen: dict[int, float],
    before: dict[int, float],
    before_parents: dict[int, int],
    after: dict[int, float],
    after_parents: dict[int, int],
) -> float:
    """The part of a sample's CPU that parks which ended inside it handed to their ancestors.

    An excluded park enters the sum when it is reaped, with all it ever used. A
    park that ended by itself removed its files in `parks` first (`end_evidence`).
    One that was killed left one, and was orphaned with its launcher: nothing of
    it reached the tree, so taking it off would hide real work. The credit is
    capped by what its nearest surviving ancestor gained.
    """
    credit: dict[int, float] = {}
    for root, used in seen.items():
        if root in after_parents or not ended_by_itself(parks[root]):
            continue
        heir = before_parents.get(root, 0)
        while heir and heir not in after:
            heir = before_parents.get(heir, 0)
        credit[heir] = credit.get(heir, 0.0) + used
    return sum(
        min(used, max(0.0, after[heir] - before.get(heir, 0.0)))
        for heir, used in credit.items()
        if heir
    )


# `settled_snapshot`'s totals, parents and park totals.
# The root pid of each excluded park, with its `end_evidence`.
Parks = dict[int, tuple[Path, ...]]
Snapshot = tuple[dict[int, float], dict[int, int], dict[int, float]]


class Trail:
    """What links one sample of a tree to the next."""

    def __init__(self) -> None:
        # The last snapshot of the latest sample; None when that sample failed.
        self.end: Snapshot | None = None
        # The roots that sample left out.
        self.excluded: set[int] = set()
        # CPU seconds the tree used between the two latest samples.
        self.gap_cpu = 0.0


def cpu_used(begin: Snapshot, end: Snapshot, parks: Parks) -> float:
    """CPU seconds the tree used from one snapshot to a later one."""
    before, before_parents, seen = begin
    after, after_parents, _ = end
    if platform.system() != "Windows":
        # A process missing from the table can still have a readable total
        # while its runtime is stopped and cannot reap it.
        after = {**after, **cpu_times(before.keys() - after.keys())}
    used = sum(max(0.0, value - before.get(pid, 0.0)) for pid, value in after.items())
    if platform.system() != "Windows":
        # A child that was visible in the first snapshot and reaped before the
        # second is now included in its live parent's child total. Remove the
        # child's already-observed lifetime so it is not counted twice.
        reaped_seen = sum(
            value
            for pid, value in before.items()
            if pid not in after and before_parents.get(pid) in after
        )
        parked = ended_park_cpu(parks, seen, before, before_parents, after, after_parents)
        used = max(0.0, used - reaped_seen - parked)
    return used


def sample_cores(
    holder: int,
    excluded: set[int],
    duration: float,
    runtime_roots: tuple[Path, ...] = (),
    parks: Parks | None = None,
    trail: Trail | None = None,
) -> tuple[float, float, float]:
    """Cores the holder's tree used over `duration`, and when the sample began and ended.

    `parks` maps the root pid of each excluded park to its `end_evidence`. A root that is
    gone by the end of the sample is removed from it. `trail` receives what the
    tree used since the previous sample that was given it.
    """
    parks = {} if parks is None else parks
    trail = Trail() if trail is None else trail
    previous, trail.end, trail.gap_cpu = trail.end, None, 0.0
    begin = settled_snapshot(holder, excluded, runtime_roots, parks)
    started = time.time()
    if previous:
        # A subtree the last sample left out has no total there to start from.
        values, parents, seen = begin
        children = child_lists(parents)
        joined = set().union(*(descendants(root, children) for root in trail.excluded))
        values = {pid: used for pid, used in values.items() if pid not in joined}
        trail.gap_cpu = cpu_used(previous, (values, parents, seen), parks)
    trail.excluded = set(excluded)
    time.sleep(duration)
    end = settled_snapshot(holder, excluded, runtime_roots, parks)
    finished = time.time()
    used = cpu_used(begin, end, parks)
    for root in [root for root in parks if root not in end[1]]:
        del parks[root]
    trail.end = end
    return used / max(finished - started, 0.001), started, finished


def lease_path(tag: str) -> Path:
    return LEASES / tag


@contextlib.contextmanager
def hold_lock() -> Iterator[None]:
    """Serialize a window's entry to its hold with every stop and continue of a runtime.

    The creation of a lease takes it too: a hold must either cover the lease or
    report it. `cmd_enable` and `budget_spans` take it as well, so the budget a request
    is admitted by is read before the switch goes or after its open time is
    final.

    It is not re-entrant: `lease_rows` takes it, to dispose of a lease and to
    undo a stop, so no caller that holds it may sweep leases or read a budget.
    """
    ROOT.mkdir(parents=True, exist_ok=True)
    with file_lock(HOLD_LOCK):
        yield


@contextlib.contextmanager
def file_lock(path: Path) -> Iterator[None]:
    """Hold `path`, created if need be, against every other holder.

    The kernel drops the lock with its process, so a killed helper leaves none.
    """
    with path.open("a") as handle:
        if fcntl is not None:
            fcntl.flock(handle, fcntl.LOCK_EX)
            yield
            return
        lock_first_byte(handle)
        try:
            yield
        finally:
            # Windows does not say when it drops the lock of a closed file.
            handle.seek(0)
            msvcrt.locking(handle.fileno(), msvcrt.LK_UNLCK, 1)


def lock_first_byte(handle: IO[str]) -> None:
    """Wait until this handle alone has the first byte of its file, on native Windows.

    The byte is locked from the file position, and need not exist. The runtime's
    own blocking mode gives up after ten tries, so the wait is here. A byte that
    another handle has is refused with EACCES; any other error is a fault.
    """
    handle.seek(0)
    while True:
        try:
            msvcrt.locking(handle.fileno(), msvcrt.LK_NBLCK, 1)
            return
        except PermissionError:
            time.sleep(LOCK_RETRY_SECONDS)


def discard_lease(path: Path, meta: dict | None = None) -> None:
    """Continue the lease's stopped runtime, move the lease aside in one step, delete it.

    With `meta`, only while the lease at `path` is still the one it describes.
    The stop is recorded inside the lease, so one disposed of with a stop still
    standing would leave its runtime with nothing that knows to continue it. A
    stop this process cannot undo is kept outside the lease instead; one it can
    neither undo nor keep leaves the lease in place for the next sweep.

    The rename leaves no moment at which a parker's row write can land in a
    half-deleted lease. Windows refuses it while a file inside is held open, so
    the in-place delete covers a rename that never lands.
    """
    dropped = DROPPED / uuid.uuid4().hex
    with hold_lock():
        if meta is not None and read_json(path / "lease.json") != meta:
            return
        if not let_runtime_go(path) and not keep_stop(path):
            return
        try:
            DROPPED.mkdir(parents=True, exist_ok=True)
            replace_retrying_sharing_violation(str(path), dropped)
        except FileNotFoundError:
            return
        except OSError:
            shutil.rmtree(path, ignore_errors=True)
            return
    shutil.rmtree(dropped, ignore_errors=True)


class IncompletePoll(Exception):
    """A missing observation that a fresh poll can recover."""


def admission_entries(directory: Path) -> list[Path]:
    entries = listed(directory)
    if entries is None:
        raise IncompletePoll(f"{directory} could not be listed")
    return entries


def admission_row(path: Path, pid_key: str) -> dict | None:
    try:
        row = read_agreed(path)
        if row is None:
            return None
        if int(row[pid_key]) <= 0:
            raise ValueError("invalid pid")
        if pid_key == "pid":
            int(row.get("start_time", 0))
        if pid_key == "holder_pid" and row.get("tag") != path.parent.name:
            raise ValueError("invalid lease tag")
        return row
    except (OSError, KeyError, TypeError, ValueError) as error:
        raise IncompletePoll(f"{path} could not be read: {error}") from error


def observed_alive(pid: int, token: str, source: Path | str | None) -> bool:
    if source is None:
        return pid_alive(pid, token)
    try:
        if os.name == "nt":
            return windows_native_alive(windows_native_pid(pid, token), strict=True)
        alive = pid_alive(pid, token)
        if alive is None:
            raise IncompletePoll(f"{source} pid={pid} liveness unknown")
        return alive
    except (OSError, OverflowError) as error:
        raise IncompletePoll(f"{source} pid={pid} liveness unknown: {error}") from error


def process_gone(pid: int, token: str, source: Path | str) -> bool:
    """Whether a process without a start stamp has ended; False when it only cannot be read."""
    if os.name == "nt":
        return not observed_alive(pid, token, source)
    return process_ended(pid)


def same_process(pid: int, token: str, stamp: int | None, source: Path | str | None) -> bool:
    """`pid` still runs and has the start stamp `stamp`, where there is one to compare.

    With a `source`, IncompletePoll that names it where that cannot be told.
    """
    if not observed_alive(pid, token, source):
        return False
    if not stamp:
        return True
    actual = process_start(pid, token)
    if actual is None and source is not None and not process_gone(pid, token, source):
        raise IncompletePoll(f"{source} pid={pid} start time could not be read")
    return actual == stamp


def parker_alive(row: dict, *, source: Path | None = None) -> bool:
    """The row's writer is still running: a pid recycled to another process is not."""
    return same_process(
        int(row.get("pid", 0)), str(row.get("owner_token", "")),
        int(row.get("start_time", 0)), source,
    )


def parker_dir(path: Path, meta: dict) -> Path:
    """Where the parkers of the lease `meta` describes keep their rows.

    The lease id is part of the path, so a row published late by a dropped
    lease's parker is never read as a row of the lease that took its tag.
    """
    return path / "parkers" / str(meta.get("id", ""))


def note_path(rows: Path) -> Path:
    """Where this parker says that it has not ended; a later one with the same pid has another."""
    return rows / f"{os.getpid()}-{uuid.uuid4().hex}{NOTE_SUFFIX}"


def write_note(note: Path, launcher_token: str) -> dict:
    """Write the note, and return what the parker's row says of it.

    Only the parker's own end and its launcher remove it, so whoever sweeps the
    row of a killed parker, a helper from another checkout too, leaves the note.
    Where it cannot be written the row stands in for it (`retire_row`).
    """
    try:
        replace_json(note, {"launcher_token": launcher_token})
    except OSError:
        return {"note": note.name, "note_unwritten": True}
    return {"note": note.name}


def end_evidence(rows: Path, row: dict) -> tuple[Path, ...]:
    """The files that tell how the parker of `row` ended: a killed one left one (`ended_by_itself`).

    A parker without a note (an older checkout's) has only its row to tell by.
    A row that stands in for its note becomes that note in one step, so whoever
    looks for the row first and the note second finds one of them.
    """
    published = rows / f"{int(row['pid'])}.json"
    if "note" not in row:
        return (published,)
    note = rows / str(row["note"])
    return (published, note) if row.get("note_unwritten") else (note,)


def retire_row(entry: Path, row: dict) -> None:
    """Take the dead parker's `row` away from `entry`, and leave what says that it was killed."""
    if row.get("note_unwritten"):
        replace_retrying_sharing_violation(str(entry), entry.with_name(str(row["note"])))
    else:
        entry.unlink(missing_ok=True)


def live_parkers(path: Path, meta: dict, *, admission: bool = False) -> list[dict]:
    rows = []
    directory = parker_dir(path, meta)
    entries = admission_entries(directory) if admission else directory.glob("*.json")
    for entry in entries:
        if entry.suffix != ".json":
            continue
        row = admission_row(entry, "pid") if admission else read_json(entry)
        if row and parker_alive(row, source=entry if admission else None):
            rows.append(row)
    return rows


def settle_quiet(record: dict) -> float:
    """The quiet time `record` asks of a lease with no held call.

    A record without one never lets such a lease pass. The field is not in
    REQUIRED_RECORD_FIELDS: a requester on another checkout may not write it,
    and its live window must not be deleted for that.
    """
    return float(record.get("settle_quiet_seconds", math.inf))


def coverage_start(entry: dict) -> float:
    if "held_since" in entry:
        return float(entry["held_since"])
    # Parkers from older checkouts publish only the uninterrupted quiet run.
    if entry.get("state") == "parked":
        return float(entry.get("quiet_since", math.inf))
    return math.inf


def measured_quiet(row: dict) -> float:
    """Seconds of the row's current quiet run that its parker sampled.

    The run ends at the last sample and not now: a parker that stopped sampling
    gains no quiet time.
    """
    return float(row.get("covered_through", 0)) - float(row.get("quiet_since", math.inf))


def lease_state(parkers: list[dict], quiet_seconds: float = math.inf) -> str:
    """`parked` when every live row reads parked and the lease has shown that it waits.

    It shows that with a park that holds one of its calls, or with a session row
    whose quiet run is at least `quiet_seconds`. A shorter run is no proof: a call
    in flight that is idle for one sample would pass the barrier and do its work
    inside the hold.
    """
    waits = any(
        not row.get("session") or measured_quiet(row) >= quiet_seconds for row in parkers
    )
    return "parked" if waits and all(row.get("state") == "parked" for row in parkers) else "busy"


def check_coverage(tag: str, parkers: list[dict]) -> None:
    """IncompletePoll where a live row of the lease `tag` has a coverage stamp that is no time."""
    for row in parkers:
        for key in ("covered_through", "quiet_since"):
            try:
                known = math.isfinite(float(row.get(key, 0)))
            except (TypeError, ValueError, OverflowError):
                known = False
            if not known:
                raise IncompletePoll(f"{tag} parker pid={row['pid']} {key} is not a time")


class Evidence:
    """Which parkers' rows show all CPU used up to `since`, over the polls of one drain."""

    def __init__(self) -> None:
        # Infinite until no other window's hold keeps this one waiting: no row is fresh then.
        self.since = math.inf
        # The last hold that began, of those this window has to wait for.
        self.last_hold: str | None = None
        # The first coverage seen from each session parker that reaches `since`.
        self.reached: dict[int, float] = {}

    def interrupted(self, record_id: str, record: dict) -> bool:
        """Whether the evidence has to start over for the window of `record`; if so, it has.

        It does while another window's hold keeps this one waiting, and once
        more after that hold: its command is collected only after its release,
        which adds all the CPU it used to its session. A hold that began and
        ended since the last look is known by `LAST_HOLD` alone. That is read
        before the records, and a hold writes it after its own record: a hold it
        names already has been in those records.
        """
        last = last_holds().get("any" if stops_runtimes(record) else "stopping")
        held = holding_window(record_id, record) is not None
        over = held or self.since == math.inf or last != self.last_hold
        if over:
            self.since = math.inf if held else now()
            self.reached.clear()
        self.last_hold = last
        return over

    def stale(self, lease: dict) -> list[int]:
        """The pids of the lease's live parkers whose row can lack CPU used before `since`.

        Such a row can read parked while its parker takes the sample that will
        read busy. Each parker is asked: a fresh row of one says nothing of what
        another has yet to publish. A sample is stamped after its counters were
        read, and a session parker judges the time between two samples with the
        later one. So its first row that reaches `since` does not do: the next
        one's sample began after that stamp.
        """
        pids = []
        for row in lease["parkers"]:
            pid, covered = row["pid"], float(row.get("covered_through", 0))
            fresh = covered >= self.since
            if fresh and row.get("session"):
                fresh = covered > self.reached.setdefault(pid, covered)
            if not fresh:
                pids.append(pid)
        return pids


def lease_rows(quiet_seconds: float = math.inf, *, admission: bool = False) -> list[dict]:
    """Every live lease with its rows and its state under `quiet_seconds`.

    The sweep also undoes each stop that outlived its window. Every status
    read, park and barrier on the host sweeps, with the switch on or off, so a
    stopped runtime waits on no one process: its window's owner can be killed,
    and its own session parker can be gone. The rows do not depend on it: a
    reader that cannot take the hold lock, which is opened for writing, leaves
    every stop and every dead holder's lease to one that can.
    """
    rows = []
    if admission:
        paths = admission_entries(LEASES)
    else:
        paths = LEASES.iterdir() if LEASES.exists() else []
    for path in paths:
        file = path / "lease.json"
        meta = admission_row(file, "holder_pid") if admission else read_json(file)
        if not meta:
            continue
        if not observed_alive(
            int(meta.get("holder_pid", 0)), str(meta.get("owner_token", "")),
            file if admission else None,
        ):
            with contextlib.suppress(OSError):
                discard_lease(path, meta)
            continue
        parkers = live_parkers(path, meta, admission=admission)
        if admission:
            check_coverage(path.name, parkers)
        meta["state"] = lease_state(parkers, quiet_seconds)
        meta["parkers"] = parkers
        rows.append(meta)
    release_ended_holds()
    return rows


def phase_starts(row: dict) -> list[float]:
    """When each phase the record has reached began, in order; `released` is not one."""
    held_at = row.get("held_at", row.get("barrier_at"))
    stamps = (row["requested_at"], row.get("draining_at"), held_at)
    return [float(stamp) for stamp in stamps if stamp is not None]


def gate_intervals(row: dict, stamp: float) -> list[tuple[float, float]]:
    """The intervals up to `stamp` in which `row` kept the dispatcher's gate closed.

    Each phase closes it for at most `max_seconds` and a release for the
    linger, none of them past the record's end or its budget's.
    """
    limit = min(
        stamp, float(row.get("ended_at", math.inf)), float(row.get("budget_ends_at", math.inf))
    )
    spans = [(start, start + float(row["max_seconds"])) for start in phase_starts(row)]
    if "released_at" in row:
        released_at = float(row["released_at"])
        spans.append((released_at, released_at + float(row["linger_seconds"])))
    following = [start for start, _ in spans[1:]] + [math.inf]
    clipped = [
        (start, min(end, after, limit)) for (start, end), after in zip(spans, following)
    ]
    return [(start, end) for start, end in clipped if end > start]


def write_ledger(record_id: str, row: dict, ended_at: float | None = None) -> None:
    """Keep what `row` spent after its record is gone; `ended_at` closes the entry.

    A closed entry is final, so a second reader that finds the same dead holder
    adds nothing. A write that fails loses that spending but never the caller:
    every parker and gate read comes through here.
    """
    path = LEDGER / f"{record_id}.json"
    if ended_at is not None and "ended_at" in (read_json(path) or {}):
        return
    entry = {field: row[field] for field in LEDGER_FIELDS if field in row}
    if ended_at is not None:
        entry["ended_at"] = ended_at
    try:
        atomic_json(path, entry)
    except OSError as error:
        print(f"ir-acquire: quiet budget entry not written: {error}", file=sys.stderr)


def retire_record(path: Path) -> bool:
    """Take the record at `path` out of force; False while its `record.json` may still be read.

    A finish reads that file again inside the hold lock and releases stops only
    while it is there. So its removal is what ends a window whose owner has
    ended, and no window is admitted after it until then.
    """
    try:
        (path / "record.json").unlink()
    except FileNotFoundError:
        pass
    except OSError:
        return False
    shutil.rmtree(path, ignore_errors=True)
    return True


def scan_records(owner: str | None = None) -> tuple[list[dict], list[Path]]:
    """Every window's row, and the records that are there and could not be read.

    An unread record may be a window that holds, so a reader that would begin a
    hold or continue a runtime does neither while there is one. A record counts
    as read only by `read_agreed`: one damaged read can lack a field, or show a
    window that has ended, and must not retire a window that holds. A record whose
    owner has ended and that could not be retired is still a row: its window
    holds until the record is gone.
    """
    rows: list[dict] = []
    paths = listed(RECORDS)
    unread = [RECORDS] if paths is None else []
    stamp = now()
    for path in paths or []:
        try:
            row = read_agreed(path / "record.json")
        except (OSError, ValueError):
            unread.append(path)
            continue
        if row is None:
            continue
        if not REQUIRED_RECORD_FIELDS.issubset(row):
            if not retire_record(path):
                unread.append(path)
            continue
        row["path"] = str(path)
        phase = row.get("phase")
        alive = pid_alive(int(row.get("pid", 0)), str(row.get("owner_token", "")))
        if phase != "released" and not alive:
            write_ledger(path.name, row, ended_at=stamp)
            if retire_record(path):
                continue
        phase_started_at = None
        if phase == "waiting":
            phase_started_at = row["requested_at"]
        elif phase == "draining":
            phase_started_at = row.get("draining_at", row["requested_at"])
        elif phase == "held":
            phase_started_at = row.get("held_at", row.get("barrier_at", row["requested_at"]))
        budget_ended = stamp >= float(row.get("budget_ends_at", math.inf))
        if phase_started_at is not None and (
            budget_ended or stamp - float(phase_started_at) >= float(row["max_seconds"])
        ):
            row["state"] = "expired"
        elif phase == "released":
            released = float(row.get("released_at", 0))
            if budget_ended or stamp - released >= float(row["linger_seconds"]):
                write_ledger(path.name, row)
                shutil.rmtree(path, ignore_errors=True)
                continue
            row["state"] = "linger"
        else:
            row["state"] = phase
        if owner and row.get("owner") == owner and row["state"] == "linger":
            continue
        rows.append(row)
    return rows, unread


def record_rows(owner: str | None = None) -> list[dict]:
    return scan_records(owner)[0]


def disabled_row() -> dict | None:
    return read_json(DISABLED)


def switch_off() -> bool | None:
    """Whether the host's switch is off; None when its file is there and cannot be read."""
    try:
        return read_present(DISABLED) is not None
    except (OSError, ValueError):
        return None


def seconds_value(text: str) -> float | None:
    """A configured number of seconds; None when it is not one."""
    try:
        value = float(text)
    except ValueError:
        return None
    return value if math.isfinite(value) and value >= 0 else None


def merge_spans(spans: list[tuple[float, float]]) -> list[tuple[float, float]]:
    merged: list[tuple[float, float]] = []
    for start, end in sorted(spans):
        if merged and start <= merged[-1][1]:
            merged[-1] = (merged[-1][0], max(end, merged[-1][1]))
        else:
            merged.append((start, end))
    return merged


def subtract_spans(
    spans: list[tuple[float, float]], holes: list[tuple[float, float]]
) -> list[tuple[float, float]]:
    for low, high in holes:
        parts = [part for start, end in spans
                 for part in ((start, min(end, low)), (max(start, high), end))]
        spans = [(start, end) for start, end in parts if end > start]
    return spans


def ledger_entries() -> dict[Path, dict]:
    """The entries this helper can read; one of another layout is left alone."""
    readable = {}
    for path in LEDGER.glob("*.json") if LEDGER.exists() else ():
        entry = read_json(path) or {}
        if any(fields.issubset(entry) for fields in LEDGER_LAYOUTS):
            readable[path] = entry
    return readable


def closed_spans(period: float, stamp: float) -> list[tuple[float, float]]:
    """When guarded windows kept the gate closed in the trailing period, merged.

    The switch is read before the entries: `cmd_enable` writes its entry before
    it removes the switch, so a read outside the hold lock sees one of the two.

    Entries are read before records: a record writes its entry after itself and
    its end before it goes, so an entry that is still open on a second read
    after its record is gone was left by a helper that keeps no ledger. It ends
    now. Entries that ended before the period are removed.
    """
    floor = stamp - period
    disabled = disabled_row()
    entries = ledger_entries()
    rows = {Path(row["path"]).name: row for row in record_rows()}
    spans = [span for row in rows.values() for span in gate_intervals(row, stamp)]
    holes = []
    for path, entry in entries.items():
        if path.stem in rows:
            continue
        if "disabled_at" in entry:
            found = [(float(entry["disabled_at"]), float(entry["enabled_at"]))]
            holes += found
        else:
            if "released_at" not in entry and "ended_at" not in entry:
                entry = read_json(path) or entry
            if "released_at" not in entry and "ended_at" not in entry:
                write_ledger(path.stem, entry, ended_at=stamp)
            found = gate_intervals(entry, stamp)
            spans += found
        if all(end <= floor for _, end in found):
            try:
                path.unlink(missing_ok=True)
            except OSError:
                pass
    if disabled:
        holes.append((float(disabled["at"]), math.inf))
    closed = subtract_spans(merge_spans(spans), holes)
    return [(max(start, floor), end) for start, end in closed if end > floor]


def spent_seconds(spans: list[tuple[float, float]]) -> float:
    return sum(end - start for start, end in spans)


def budget_spans(period: float) -> tuple[float, list[tuple[float, float]]]:
    """The time now, and `closed_spans` for the period up to it, for a caller that decides by them.

    Read inside the hold lock: `cmd_enable` writes the switch's open time
    twice, around the removal, and a read between the two would count the open
    time only up to the first.
    """
    with hold_lock():
        stamp = now()
        return stamp, closed_spans(period, stamp)


def frees_in(
    spans: list[tuple[float, float]], budget: float, period: float, stamp: float
) -> int | None:
    """Whole seconds after which some budget is left if no window closes the gate until then.

    None when none ever is: the budget is zero.
    """
    excess = spent_seconds(spans) - budget
    if excess < 0:
        return 0
    for start, end in spans:
        if end - start > excess:
            return max(0, math.floor(start + excess + period - stamp)) + 1
        excess -= end - start
    return None


def print_budget_refusal(
    spans: list[tuple[float, float]], budget: float, period: float, stamp: float
) -> None:
    """One line, which readers of a run log know by its QUIET-BUDGET mark."""
    wait = frees_in(spans, budget, period, stamp)
    frees = "no budget frees: it is 0" if wait is None else f"budget frees in {wait}s"
    print(
        f"ir-acquire: QUIET-BUDGET guarded windows closed dispatch for"
        f" {spent_seconds(spans):.0f}s of {budget:g}s in the last {period:g}s; {frees}",
        file=sys.stderr,
    )


def write_report(path: str, outcome: str, causes: list[str]) -> None:
    Path(path).parent.mkdir(parents=True, exist_ok=True)
    Path(path).write_text("\n".join([outcome, *causes]) + "\n", encoding="utf-8")


BUDGET_CAUSE = "- budget"
# The report line of a finish whose record was swept before it released: its
# owner had ended, and what other processes wrote to the record went with it.
OWNER_GONE_CAUSE = "- owner-gone"
# The report line of a finish that could not read its record. The hold cannot
# be told quiet, and the stops recorded then may be another window's.
RECORD_UNREAD_CAUSE = "- record-unread"
# The report lines of a finish that could not read every event or exempt sample
# written to its window, and of one that left a recorded stop it could not read, or whose
# loss it could not write.
EVENTS_UNREAD_CAUSE = "- events-unread"
STOPS_UNSETTLED_CAUSE = "- stops-unsettled"
# The report line of a finish whose last sweep of the leases failed before it
# had seen every held lease covered.
LEASES_UNREAD_CAUSE = "- leases-unread"
# The report line of a finish that could not mark its record released, and what
# one prints when the report itself could not be written.
RELEASE_UNWRITTEN_CAUSE = "- release-unwritten"
REPORT_UNWRITTEN_CAUSE = "- report-unwritten"
# The report line of a finish that could not read the host's switch, and so
# cannot say the windows were on for the whole hold.
SWITCH_UNREAD_CAUSE = "- switch-unread"
# The host's switch was off at some moment of the hold. A window is told so in
# its events before the switch goes, since nothing else outlasts it.
DISABLED_CAUSE = "- disabled"


def status_payload(owner: str | None) -> dict:
    disabled = disabled_row()
    if disabled:
        return {"state": "disabled", "switch": disabled, "leases": lease_rows(), "guard": "off"}
    records = record_rows(owner)
    in_force = [row for row in records if row["state"] not in {"expired"}]
    selected = min(in_force or records, key=lambda row: row["requested_at"], default=None)
    state = selected["state"] if selected else "off"
    leases = lease_rows() if state in CLOSED_STATES else lease_rows(settle_quiet(selected))
    return {
        "state": state,
        "record": selected,
        "records": records,
        "leases": leases,
        "busy": sum(row["state"] == "busy" for row in leases),
        "parked": sum(row["state"] == "parked" for row in leases),
    }


def write_event(
    record: Path, kind: str, tag: str, detail: str = "", *, uncertain_at: float | None = None
) -> None:
    """Add one line to the report of the window at `record`."""
    events = record / "events"
    name = f"{time.time_ns()}-{uuid.uuid4().hex}.json"
    row = {"kind": kind, "tag": tag, "detail": detail, "at": now()}
    if uncertain_at is not None:
        row["uncertain_at"] = uncertain_at
    # A sweep may already have retired the window. Never recreate it.
    with contextlib.suppress(FileNotFoundError):
        events.mkdir(exist_ok=True)
        replace_json(events / name, row)


def event(kind: str, tag: str, detail: str = "") -> None:
    stamp = now()
    rows, unread = scan_records()
    for record in rows:
        if record.get("phase") == "held":
            write_event(Path(record["path"]), kind, tag, detail)
    for path in unread:
        if path != RECORDS:
            write_event(path, kind, tag, detail, uncertain_at=stamp)


def cmd_lease_create(args: argparse.Namespace) -> int:
    """Publish a lease, and tell every window that holds, as one step against a hold's start.

    `enter_hold` then either finds the lease, or has marked its record held. The
    finish of that hold finds `LAST_LEASE` changed, which is written first: no
    lease is published without it, and the event, which can fail, only adds the
    names of the leases before the last.
    """
    path = lease_path(args.tag)
    discard_lease(path)
    lease_id = uuid.uuid4().hex
    with hold_lock():
        atomic_json(LAST_LEASE, {"id": lease_id, "tag": args.tag})
        atomic_json(
            path / "lease.json",
            {
                "id": lease_id,
                "tag": args.tag,
                "holder_pid": args.pid,
                "owner_token": args.owner_token,
                "created_at": now(),
            },
        )
        with contextlib.suppress(OSError):
            event("lease-created", args.tag)
    if getattr(args, "print_id", False):
        print(lease_id)
    return 0


def cmd_launch(args: argparse.Namespace) -> int:
    path = lease_path(args.tag)
    meta = read_json(path / "lease.json")
    if not meta or meta.get("id") != args.lease_id:
        return 1
    # A separate, write-once file leaves the already running parker bound to
    # immutable lease metadata. A late write cannot date a replacement lease.
    with (path / f"launch-{args.lease_id}").open("x", encoding="utf-8") as handle:
        json.dump({"at": time.time()}, handle)
    return 0


def launch_overlap(path: Path, meta: dict, started: float, finished: float) -> bool:
    if not meta.get("id"):
        return False
    stamp = read_json(path / f"launch-{meta['id']}") or {}
    launch = stamp.get("at")
    return (
        isinstance(launch, float)
        and 0 < launch <= started < finished < math.inf
        and meta["created_at"] <= launch
        and started < launch + 612 and finished > launch + 600
    )


def record_exemption(tag: str, detail: str) -> bool:
    """Only a held window may bridge the sample, including one that just passed its barrier."""
    recorded = False
    for record in record_rows():
        if record.get("phase") == "held":
            path = Path(record["path"]) / "exemptions" / f"{uuid.uuid4().hex}.json"
            atomic_json(path, {"tag": tag, "detail": detail})
            recorded = True
    return recorded


def cmd_lease_drop(args: argparse.Namespace) -> int:
    event("lease-dropped", args.tag)
    discard_lease(lease_path(args.tag))
    return 0


def cmd_lease_runtime(args: argparse.Namespace) -> int:
    """Name the process a held window stops for the lease.

    It is the one whose own work no hook gates: a model runtime takes a turn
    whenever a call it waits on returns. The row carries the lease id, so it is
    never read as the runtime of a lease that took the tag later.
    """
    path = lease_path(args.tag)
    meta = read_json(path / "lease.json")
    # A process with no readable start stamp has ended, and a row without one
    # would match whatever takes its pid.
    start_time = process_start(args.pid)
    if not meta or not HOLDS_RUNTIMES or start_time is None:
        return 0
    row = {"lease": meta.get("id", ""), "pid": args.pid, "start_time": start_time}
    try:
        replace_json(path / RUNTIME_FILE, row)
    except FileNotFoundError:
        pass
    return 0


def runtime_alive(row: dict) -> bool:
    pid = int(row.get("pid", 0))
    return pid_alive(pid) and process_start(pid) == row.get("start_time")


def stops_runtimes(record: dict) -> bool:
    """Whether a hold of `record` stops the other leases' runtimes: the host can, its switch on."""
    return HOLDS_RUNTIMES and record.get("hold_runtimes") != "off"


def process_state(pid: int) -> tuple[int, str]:
    """Parent and state, including unreaped children. Darwin SSTOP and SZOMB are 4 and 5."""
    if platform.system() == "Linux":
        stat = Path(f"/proc/{pid}/stat").read_bytes()
        fields = stat[stat.rfind(b")") + 2:].split()
        return int(fields[1]), fields[0].decode()
    info = ProcBsdInfo()
    libproc = ctypes.CDLL("/usr/lib/libproc.dylib")
    size = libproc.proc_pidinfo(pid, 3, 1, ctypes.byref(info), ctypes.sizeof(info))
    if size != ctypes.sizeof(info) or info.pid != pid:
        raise ProcessLookupError(pid)
    return info.ppid, {4: "T", 5: "Z"}.get(info.status, "R")


def lock_holders() -> dict[str, int]:
    """GPU and perf are acquired after the barrier. Their owners must be free to exit."""
    holders = {}
    for resource in ("gpu", "perf"):
        directory = ROOT.parent / resource / "lock"
        for name in ("owner", "pid"):
            try:
                holders[resource] = int((directory / name).read_text().splitlines()[0])
                break
            except FileNotFoundError:
                continue
            except (OSError, ValueError, IndexError) as error:
                raise IncompletePoll(f"{resource} lock holder unreadable: {error}") from error
    return holders


def stop_process(row: dict, stop: Path, parent: int | None, deadline: float) -> None:
    pid = row["pid"]
    held = read_agreed(stop)
    pending = held and all(held.get(key) == row[key] for key in ("pid", "start_time"))
    if held and not pending and (parent is not None or not keep_stop(stop.parent)):
        raise IncompletePoll(f"{stop} still occupied")
    _, state = process_state(pid)
    if state in ("T", "t"):
        if pending and runtime_alive(row):
            return
        raise IncompletePoll(f"pid={pid} already stopped")
    if not pending:
        atomic_json(stop, row)
    try:
        actual_parent, state = process_state(pid)
        if now() >= deadline:
            raise IncompletePoll(f"pid={pid} stop deadline")
        if ((parent is not None and actual_parent != parent)
                or state in ("T", "t") or not runtime_alive(row)):
            raise IncompletePoll(f"pid={pid} changed before stop")
        os.kill(pid, signal.SIGSTOP)
    except (OSError, IncompletePoll):
        if not pending:
            stop.unlink(missing_ok=True)
        raise
    while process_state(pid)[1] != "T":
        if now() >= deadline or not runtime_alive(row):
            raise IncompletePoll(f"pid={pid} did not stop")
        time.sleep(0.005)


def descendant_stop(row: dict) -> Path:
    return STOPS / f"{row['pid']}-{row['start_time']}.json"


def stop_tree(path: Path, meta: dict, row: dict, record: dict) -> None:
    """Walk one generation at a time. Only a confirmed stop closes the parent's fork race."""
    root = row["pid"]
    deadline = record["stop_deadline"]
    registration = row
    row = {**row, "tag": path.name}
    parents = process_parents()
    if root in lineage(os.getpid(), parents) or root in lineage(record["pid"], parents):
        raise IncompletePoll(f"{path.name} contains the benchmark")
    stop_process(row, path / RUNTIME_HELD_FILE, None, deadline)
    frontier = {root}
    owned = {root: row}

    def children_of_stopped():
        parents = process_parents()
        if not frontier.issubset(parents):
            raise IncompletePoll(f"{path.name} incomplete process table")
        return {pid: parent for pid, parent in parents.items() if parent in frontier}

    while frontier:
        if now() >= deadline:
            raise IncompletePoll(f"{path.name} stop deadline")
        children = child_lists(agreed(children_of_stopped, path))
        excluded = excluded_roots(path, meta, os.getpid(), 0, {}, strict=True)
        following = set()
        for parent in frontier:
            for pid in children.get(parent, []):
                if pid in excluded or process_ended(pid):
                    continue
                stamp = process_start(pid)
                if not stamp and process_ended(pid):
                    continue
                if not stamp or not runtime_alive(owned[parent]):
                    raise IncompletePoll(f"{path.name} uncertain ancestry for pid={pid}")
                child = {**row, "pid": pid, "start_time": stamp}
                stop = descendant_stop(child)
                try:
                    stop_process(child, stop, parent, deadline)
                except (OSError, IncompletePoll):
                    if not process_ended(pid):
                        raise
                    stop.unlink(missing_ok=True)
                    continue
                following.add(pid)
                owned[pid] = child
        frontier = following
    for resource, pid in lock_holders().items():
        if pid in owned:
            raise IncompletePoll(f"{path.name} {resource} lock held by pid={pid}")
    if read_agreed(path / RUNTIME_FILE) != registration:
        raise IncompletePoll(f"{path.name} registration changed")
    for pid, member in owned.items():
        try:
            if process_state(pid)[1] != "T" or not runtime_alive(member):
                raise IncompletePoll(f"{path.name} lost stop pid={pid}")
        except (OSError, IncompletePoll):
            if pid == root or not process_ended(pid):
                raise
            descendant_stop(member).unlink(missing_ok=True)


def stop_runtimes(record: dict, leases: list[Path]) -> None:
    """Under the hold lock, record each stop before signaling it for any sweeper to undo."""
    if not stops_runtimes(record):
        return
    for path in leases:
        meta = admission_row(path / "lease.json", "holder_pid")
        row = admission_row(path / RUNTIME_FILE, "pid")
        if not meta or not row or row.get("lease") != meta.get("id"):
            continue
        if meta.get("tag") == record.get("owner"):
            continue
        if not row.get("start_time"):
            raise IncompletePoll(f"{path.name} missing runtime identity")
        if same_process(row["pid"], "", row["start_time"], path):
            stop_tree(path, meta, row, record)


CONTINUED, GONE, UNDELIVERED = "continued", "gone", "undelivered"


def continue_runtime(held: dict | None) -> str:
    """Continue the runtime of the stop record `held`; the caller has the hold lock.

    GONE when that runtime died while it was stopped, or its pid names another
    process now: its session did not come back from the hold. UNDELIVERED when
    it still runs and this process may not read or signal it, as a reader in a
    sandbox or under another user may not, and when the record itself could not
    be read (None). The stop is then another reader's to undo, and its record
    must stay.
    """
    if held is None:
        return UNDELIVERED
    try:
        pid = int(held["pid"])
    except (KeyError, TypeError, ValueError):
        return GONE
    start_time = process_start(pid)
    if start_time is None:
        return GONE if process_ended(pid) else UNDELIVERED
    if start_time != held.get("start_time"):
        return GONE
    try:
        os.kill(pid, signal.SIGCONT)
    except ProcessLookupError:
        return GONE
    except OSError:
        return UNDELIVERED
    return CONTINUED


def all_stops() -> tuple[list[Path], bool]:
    """Every stop on the host, and whether each place that can hold one was read.

    A stop is in its lease, or kept apart when the lease could not carry it. A
    lease whose stop cannot be told absent is listed as having one.
    """
    leases, kept = listed(LEASES), listed(STOPS)
    stops = [
        lease / RUNTIME_HELD_FILE
        for lease in leases or []
        if not absent(lease / RUNTIME_HELD_FILE)
    ]
    stops += [stop for stop in kept or [] if stop.suffix == ".json"]
    return stops, leases is not None and kept is not None


def recorded_stops() -> list[Path]:
    return all_stops()[0]


def running_stops(stops: list[Path]) -> set[Path]:
    """Those of `stops` whose process is known to run still, stopped.

    Read for every stop a release covers before it continues the first one. A
    session ends its own commands, and a command another, as soon as either
    works again: a process that ends after this read was not lost to the hold.
    """
    running = set()
    for stop in stops:
        with contextlib.suppress(TypeError, ValueError):
            if runtime_alive(read_json(stop) or {}):
                running.add(stop)
    return running


def settle_stop(stop: Path, was_running: bool = False) -> bool:
    """Continue the runtime of the stop recorded at `stop` outside a window's finish.

    The caller has the hold lock. True once the record is gone; False, with the
    record left where it is, when this process could not reach the runtime, or
    could not write its loss or remove the record. A runtime that died while it
    was stopped is written to the window that has not released its hold, whose
    report then names it. The stop record goes last, so a cleanup that is cut
    short leaves the finish one of the two to read. With no such window there is
    no report. `was_running` says the stop was in `running_stops` when this
    release began: a process that has ended since is no loss.
    """
    held = read_json(stop)
    outcome = continue_runtime(held)
    if outcome == UNDELIVERED:
        return absent(stop)
    if outcome == GONE and not was_running:
        tag = str(held.get("tag", "-"))
        rows, unread = scan_records()
        if unread:
            return False
        for row in rows:
            if row["phase"] != "held" or not stops_runtimes(row):
                continue
            try:
                note_loss(Path(row["path"]), tag)
            except OSError:
                return False
    try:
        stop.unlink(missing_ok=True)
    except OSError:
        return False
    return True


def let_runtime_go(path: Path) -> bool:
    """Release this lease's descendants as well as the stop inside the lease."""
    meta = read_json(path / "lease.json")
    own = path / RUNTIME_HELD_FILE
    below = [
        stop
        for stop in (listed(STOPS) or [] if meta else [])
        if stop.suffix == ".json" and (read_json(stop) or {}).get("lease") == meta.get("id")
    ]
    running = running_stops([*below, own])
    for stop in below:
        settle_stop(stop, stop in running)
    return settle_stop(own, own in running)


def keep_stop(path: Path) -> bool:
    """Move the stop of the lease at `path` where every sweep still finds it.

    The caller has the hold lock. False when it could not be moved; it is then
    still in the lease. A stop that cannot be examined is taken to be there: a
    lease removed over one would take its runtime's only record with it.
    """
    stop = path / RUNTIME_HELD_FILE
    if absent(stop):
        return True
    try:
        STOPS.mkdir(parents=True, exist_ok=True)
        os.replace(stop, STOPS / f"{uuid.uuid4().hex}.json")
    except FileNotFoundError:
        return absent(stop)
    except OSError:
        return False
    return True


def release_runtimes(record: dict) -> tuple[list[str], bool]:
    """Continue every stopped runtime at the end of the hold of `record`, which carries its `path`.

    The caller has the hold lock. Returns the tags whose runtime, or a command
    below it, died stopped, and whether every recorded stop was settled. A
    runtime this process may not signal keeps its stop, for the next sweep of a
    reader that can, and counts as settled: it still runs. One whose stop could
    not be read, or whose loss could not be written to the window, does not,
    and neither does one whose stop could not be removed: that stop stays for a
    finish run again. The loss is written before the stop goes, so a finish cut
    short between the two leaves the next one something to read. A window that
    never held, or whose hold stops nothing, has no stop to release: each
    belongs to another window, or to the next sweep.
    """
    lost: list[str] = []
    if record.get("phase") != "held" or not stops_runtimes(record):
        return lost, True
    stops, settled = all_stops()
    running = running_stops(stops)
    for stop in stops:
        held = read_json(stop)
        if held is None:
            settled = settled and absent(stop)
            continue
        outcome = continue_runtime(held)
        if outcome == UNDELIVERED:
            continue
        if outcome == GONE and stop not in running:
            tag = str(held.get("tag", "-"))
            lost.append(tag)
            try:
                note_loss(Path(record["path"]), tag)
            except OSError:
                settled = False
                continue
        try:
            stop.unlink(missing_ok=True)
        except OSError:
            settled = False
    return lost, settled


def release_ended_holds() -> None:
    """Continue every stopped runtime, unless a window that stops runtimes holds.

    A window's owner does this when its command ends; an owner that was killed
    never does. The sweep undoes no stop inside a hold, whichever window or lease
    it came from: its runtime would work under the measurement. A reader that
    cannot take the lock undoes none, and its caller goes on.
    """
    if not recorded_stops():
        return
    with contextlib.suppress(OSError), hold_lock():
        # Read inside the lock: a window marks itself held and stops its
        # runtimes within one hold of it.
        rows, unread = scan_records()
        if disabled_row():
            # The switch lets every runtime go at once, told or not; `cmd_enable`
            # is what refuses to go on where a window could not be told.
            note_switch(rows, unread)
        elif unread or any(row["state"] == "held" and stops_runtimes(row) for row in rows):
            return
        stops = recorded_stops()
        running = running_stops(stops)
        for stop in stops:
            settle_stop(stop, stop in running)
        with contextlib.suppress(OSError):
            STOPS.rmdir()


def excluded_roots(
    path: Path, meta: dict, own_pid: int, measurement_root: int, parks: Parks,
    *, strict: bool = False,
) -> set[int]:
    """The subtrees a sample leaves out; adds the lease's other live parks to `parks`.

    A park already in `parks` stays excluded after its row is gone, until the
    process that held the call has exited too. IncompletePoll where a row cannot
    be read, for a caller that is `strict`: what it leaves out is then unknown.
    """
    roots = {own_pid}
    if measurement_root > 0:
        roots.add(measurement_root)
    for row in live_parkers(path, meta, admission=strict):
        pid = int(row["pid"])
        if pid != own_pid:
            parks[int(row.get("call_root", 0)) or pid] = end_evidence(parker_dir(path, meta), row)
        root = int(row.get("measurement_root", 0))
        if root > 0:
            roots.add(root)
    return roots | set(parks)


def lineage(pid: int, parents: dict[int, int]) -> set[int]:
    """`pid` and every process above it in `parents`."""
    seen: set[int] = set()
    while pid > 0 and pid not in seen:
        seen.add(pid)
        pid = parents.get(pid, 0)
    return seen


def proven_lineage(pid: int, parents: dict[int, int]) -> set[int] | None:
    """`pid` and every process above it; None where `parents` breaks off before a root.

    A root is pid 1, or a process whose parent is 0. A table can lack a row: an
    unprivileged reader gets none for another user's process, and a single read
    can fail. Nothing is known about what is above the gap.
    """
    seen: set[int] = set()
    while pid > 1:
        if pid in seen or pid not in parents:
            return None
        seen.add(pid)
        pid = parents[pid]
    return seen or None


def is_ancestor(pid: int, runtime_roots: tuple[Path, ...]) -> bool:
    try:
        parents = process_parents(runtime_roots)
    except (OSError, ValueError, subprocess.SubprocessError):
        parents = {}
    return pid in lineage(os.getppid(), parents)


def resolve_measurement_root(measurement_root: int, runtime_roots: tuple[Path, ...]) -> int:
    """The root itself when it is this parker's ancestor, else 0 with a warning."""
    if measurement_root <= 0:
        return 0
    if is_ancestor(measurement_root, runtime_roots):
        return measurement_root
    print(
        f"ir-acquire: ignoring non-ancestor IR_QUIET_MEASURE_ROOT={measurement_root}",
        file=sys.stderr,
    )
    return 0


def bind_parker(
    path: Path, meta: dict, read: Callable[[Path], dict | None] = read_json
) -> Path | None:
    """The row directory of the lease `meta` describes, created; None when that lease is gone.

    With a `read` that raises, a lease that cannot be read raises instead.

    Reading `meta` again after the directory exists proves which lease holds it.
    The directory goes away with its lease and no writer recreates it, so a row
    write after a drop has nowhere to land.
    """
    rows = parker_dir(path, meta)
    try:
        rows.parent.mkdir(exist_ok=True)
        rows.mkdir(exist_ok=True)
    except FileNotFoundError:
        return None
    return rows if read(path / "lease.json") == meta else None


def write_parker(path: Path, state: dict) -> bool:
    """Whether the row was written. A failed write leaves the last one; the parker keeps sampling.

    The row is advisory to the holder's barrier, and coverage only accepts a
    row whose covered_through reaches the release, so a lagging row can cost a
    measurement but never certify one. Exiting would fail the queued run. A
    missing directory means the lease is gone, which the parker's loop handles.
    """
    try:
        replace_json(path, state)
        return True
    except FileNotFoundError:
        pass
    except OSError as error:
        print(f"ir-acquire: parker row write failed, parker continues: {error}", file=sys.stderr)
    return False


class OwnRow:
    """The row and the note of this parker.

    A dead parker with the same pid may have left its row at the same path. That
    row stays there until this one's replaces it, in one step: a parker of an
    older checkout tells by it alone that the earlier one was killed.
    """

    def __init__(self, path: Path, note: Path) -> None:
        self.path = path
        self.note = note
        self.published = False
        self.note_unwritten = False

    def write(self, state: dict) -> None:
        """Write the row, under the rows' lock until one write has succeeded.

        Until then the file is another's: a `drop_row` may be about to remove
        it, and it may be all that says that one was killed, so its note is
        written first. Where the lock cannot be had, that row not be read or
        that note not be written, the next write tries again.
        """
        if self.published:
            write_parker(self.path, state)
            return
        rows_lock = self.path.with_name(ROWS_LOCK)
        with contextlib.suppress(OSError, ValueError), file_lock(rows_lock):
            earlier = read_agreed(self.path) or {}
            if earlier.get("note_unwritten"):
                replace_json(self.path.with_name(str(earlier["note"])), earlier)
            self.note_unwritten = bool(state.get("note_unwritten"))
            self.published = write_parker(self.path, state)

    def drop(self) -> None:
        """Remove what this parker published, as its end by itself.

        The note goes last, and whatever became of the row: left behind, it says
        for the rest of the lease that this parker was killed. The row of an
        earlier parker stays. A signal can end this one between the write of its
        row and `published`, so the file itself is asked whose it is.
        A fallback row becomes proof of a normal end even if the pid is reused.
        """
        def finish_row() -> None:
            if not self.published and (read_agreed(self.path) or {}).get("note") != self.note.name:
                return
            if self.note_unwritten:
                os.replace(self.path, self.note.with_suffix(ENDED_SUFFIX))
            else:
                self.path.unlink(missing_ok=True)

        retrying(finish_row)
        retrying(functools.partial(self.note.unlink, missing_ok=True))


def end_on_launcher_signal(own: OwnRow) -> None:
    """Let SIGTERM, with which a launcher ends its parker, be an end by itself.

    The launcher's own `park-drop` may be an older checkout's, which knows no
    note. A parker whose launcher is gone keeps its files: its CPU reaches no tree.
    The handler exits at once, so it holds at any point of the parker's own end too.
    """
    launcher = os.getppid()

    def end(signum: int, _frame: object) -> None:
        if os.getppid() == launcher:
            own.drop()
        os._exit(128 + signum)

    signal.signal(signal.SIGTERM, end)


# `park --deadline` reached its deadline with the window still open; the
# waiter's queue bound has run out (concurrency_helpers.sh
# _ir_quiet_defer_nonbenchmark).
PARK_DEADLINE = 3

# How often a `park --follow-call` parker looks for another session's window
# while none is open.
FOLLOW_CALL_POLL_SECONDS = 0.25

# The same for a `park --session` parker, which every dispatch runs for its
# whole length.
SESSION_POLL_SECONDS = 1.0

# How many polls in a row a session parker may fail inside a hold and still
# vouch for it. A longer fault leaves the hold uncovered.
BRIDGED_POLLS = 1

# What a read that a later poll can recover raises, or the use of a value from
# a damaged file.
UNREAD_ERRORS = (OSError, ValueError, TypeError, KeyError, OverflowError, IncompletePoll)

CLOSED_STATES = frozenset({"off", "expired", "disabled"})

# The form `cmd_lease_create` gives an id.
LEASE_ID = re.compile(r"[0-9a-f]{32}")


def open_windows(tag: str) -> list[dict]:
    """The windows in force for the session parker of `tag`; none with the switch off.

    Raises where a window's record cannot be read. A switch that cannot be read
    counts as on, so sampling goes on. It reads no lease: the parker reads its
    own, and nothing here depends on another.
    """
    entries = listed(RECORDS)
    if entries is None:
        raise IncompletePoll(f"{RECORDS} could not be listed")
    if not entries:
        return []
    if switch_off():
        return []
    records, unread = scan_records(tag)
    if unread:
        raise IncompletePoll(f"{unread} could not be read")
    return [row for row in records if row["state"] != "expired"]


def settle_rule(records: list[dict]) -> tuple[float, float]:
    """The sample length and the CPU threshold that satisfy every window in `records`."""
    return (
        min(float(row["settle_sample_seconds"]) for row in records),
        min(float(row["settle_cpu"]) for row in records),
    )


def retry_unread(
    ended: Callable[[], bool | None], attempt: Callable[[], T | None]
) -> T | None:
    """What `attempt` returns once it can be read; None once `ended` is true."""
    while not ended():
        try:
            return attempt()
        except UNREAD_ERRORS:
            time.sleep(SESSION_POLL_SECONDS)
    return None


def read_session_lease(file: Path, bound: dict | None = None) -> dict | None:
    """The lease in `file`; None only when it is gone.

    OSError or ValueError for one that cannot be read or is damaged, so that
    neither passes for a replaced lease. So does one that carries the id of
    `bound` and differs from it. An absence, or a lease other than `bound`, that
    a second read does not confirm raises as well: damage can leave an id that
    has the right form.
    """
    meta = read_present(file)
    if (meta is None or meta != bound) and read_present(file) != meta:
        raise ValueError(f"{file}: two reads differ")
    if meta is None:
        return None
    if not (
        isinstance(meta.get("id"), str) and LEASE_ID.fullmatch(meta["id"])
        and meta.get("tag") == file.parent.name
        and isinstance(meta.get("owner_token"), str)
        and type(meta.get("holder_pid")) is int and meta["holder_pid"] > 0
        and type(meta.get("created_at")) in (int, float)
    ):
        raise ValueError(f"{file}: not a whole lease")
    if bound and meta["id"] == bound["id"] and meta != bound:
        raise ValueError(f"{file}: differs from the lease of the same id")
    return meta


def session_lease(path: Path, seen: dict | None = None) -> dict | None:
    """The lease a parker binds to; None when the lease of its dispatch is gone.

    The dispatch exports the id of its lease beside its tag, so a start that
    outlasts the lease does not bind to the one that took the tag. Without that
    id, `seen`, the lease an earlier read of the same start found, tells them apart.
    """
    meta = read_session_lease(path / "lease.json", seen)
    if seen and meta != seen:
        return None
    own = os.environ.get("FLEET_QUIET_LEASE_ID", "")
    if meta and own and os.environ.get("IR_QUIET_OWNER") == path.name and meta["id"] != own:
        return None
    return meta


def pin_start(
    path: Path, pid: int, owner_token: str
) -> tuple[tuple[int, str, int], dict] | None:
    """The launcher and the lease of a parker, once both can be read; None once either is over.

    Each turn asks after both, so one that cannot be read never hides the end of
    the other.
    """
    launcher = meta = None
    while True:
        unread = False
        try:
            if launcher is None:
                launcher = pin_launcher(pid, owner_token)
                if launcher is None:
                    return None
            elif launcher_ended(launcher):
                return None
        except UNREAD_ERRORS:
            unread = True
        try:
            meta = session_lease(path, meta)
            if meta is None:
                return None
        except UNREAD_ERRORS:
            unread = True
        if not unread:
            return launcher, meta
        time.sleep(SESSION_POLL_SECONDS)


def windows_held(records: list[dict]) -> set[str]:
    return {str(row.get("path")) for row in records if row.get("phase") == "held"}


def noteless_parker_may_run(rows: Path) -> bool:
    """Whether a parker without a note may still run: one of an older checkout, or one unread."""
    for entry in rows.glob("*.json"):
        row = read_json(entry)
        try:
            if row is None or ("note" not in row and parker_alive(row, source=entry)):
                return True
        except UNREAD_ERRORS:
            return True
    return False


def drop_row(entry: Path, ours: Callable[[dict], bool]) -> None:
    """Retire the row at `entry` if it is one of `ours`.

    A later parker with the same pid has the same file. It publishes its first
    row under the lock, so what is removed here is the row that was read.
    """
    with file_lock(entry.with_name(ROWS_LOCK)):
        row = read_agreed(entry)
        if row is not None and ours(row):
            retire_row(entry, row)


def drop_launched(rows: Path, launcher_token: str) -> None:
    """Remove the row and the note of the parker that the launcher with this token ended.

    The launcher collected that parker, so its CPU did reach the tree. A note
    left behind would say that it did not, so a refusal is tried again. The
    notes go second: a row may just have become one.
    """
    def launched(row: dict) -> bool:
        return row.get("launcher_token") == launcher_token

    def drop_note(note: Path) -> None:
        row = read_agreed(note) or {}
        if not launched(row):
            return
        if row.get("note_unwritten"):
            os.replace(note, note.with_suffix(ENDED_SUFFIX))
        else:
            note.unlink(missing_ok=True)

    for entry in rows.glob("*.json"):
        retrying(functools.partial(drop_row, entry, launched))
    for note in rows.glob(f"*{NOTE_SUFFIX}"):
        retrying(functools.partial(drop_note, note))


def drop_rows(path: Path, meta: dict, launcher_token: str = "") -> None:
    """Remove the lease's rows whose writer is known gone, and what the launcher's own parker left.

    The note of a killed parker stays as long as the lease, and tells every
    sample that it was killed. A parker of an older checkout tells that by the
    row instead: a dead row stays while such a parker may run, and for good
    where it has no note.
    """
    rows = parker_dir(path, meta)
    if launcher_token:
        drop_launched(rows, launcher_token)
    dead = {}
    for entry in rows.glob("*.json"):
        row = read_json(entry)
        with contextlib.suppress(*UNREAD_ERRORS):
            if row and "note" in row and not parker_alive(row, source=entry):
                dead[entry] = row
    # Asked after the deaths are known: a parker that tracked one of the dead
    # wrote its own row while that one lived, so this look finds it unless that
    # write was refused.
    if dead and not noteless_parker_may_run(rows):
        for entry, row in dead.items():
            with contextlib.suppress(OSError, ValueError):
                drop_row(entry, functools.partial(operator.eq, row))


def cmd_park(args: argparse.Namespace) -> int:
    """Hold until the window closes, writing what the lease's process tree does meanwhile.

    `--follow-call` and `--session` outlive a closed window and end with their
    launcher. A session row belongs to the dispatch, not to a call it holds.

    A session parker outlives a read that fails: only a lease that is gone or
    replaced, or its launcher's end, ends it. A launcher that cannot be read has
    not ended, and is a failed poll of its own. A poll that fails publishes busy
    and leaves the coverage at the last good sample. Inside a hold its retry
    interval is sampled like any other. The hold stays covered when that and the
    next poll's sample are quiet. After more than `BRIDGED_POLLS` failures in a
    row it does not.

    Inside a hold the time between a session parker's samples is always judged as
    a sample of its own, so no read can hide work, whether or not it reports
    that it failed.
    """
    path = lease_path(args.tag)
    session = getattr(args, "session", False)
    follow_call = session or getattr(args, "follow_call", False)
    launcher = None
    if follow_call:
        if args.launcher_pid <= 0:
            print("ir-acquire: park --follow-call/--session needs --launcher-pid", file=sys.stderr)
            return 2
        pinned = pin_start(path, args.launcher_pid, args.launcher_owner_token)
        if pinned is None:
            return 0
        launcher, meta = pinned
    else:
        meta = read_json(path / "lease.json")
        if not meta:
            return 0
    launcher_over = functools.partial(launcher_ended, launcher) if launcher else lambda: False
    measurement_root = args.measurement_root
    runtime_roots: tuple[Path, ...] = ()
    if os.name == "nt":
        measurement_root = windows_native_pid(measurement_root, args.measurement_root_token)
        named = (owner_token_root(str(meta.get("owner_token", ""))), args.runtime_root)
        runtime_roots = tuple({Path(root) for root in named if root})
    measurement_root = resolve_measurement_root(measurement_root, runtime_roots)
    call_root = getattr(args, "call_root", 0)
    # Windows folds no reaped child into its parent, and the caller's pid there
    # is not a native one.
    if os.name == "nt" or call_root <= 0 or not is_ancestor(call_root, runtime_roots):
        call_root = 0
    state = {
        "pid": os.getpid(),
        "owner_token": str(os.getpid()) if os.name == "nt" else "",
        "state": "busy",
        "quiet_since": now(),
        "covered_through": now(),
        "measurement_root": measurement_root,
        "launcher_token": args.launcher_token,
        "session": session,
        "call_root": call_root,
        "start_time": own_start(),
    }
    read_lease = functools.partial(read_session_lease, bound=meta) if session else read_json
    if session:
        rows = retry_unread(launcher_over, lambda: bind_parker(path, meta, read_lease))
    else:
        rows = bind_parker(path, meta)
    if rows is None:
        return 0
    own = OwnRow(rows / f"{os.getpid()}.json", note_path(rows))
    parks: Parks = {}
    trail = Trail()
    failed = 0
    sample = threshold = sampled_through = 0.0
    windows: set[str] = set()
    excluded: set[int] = set()
    try:
        state.update(write_note(own.note, args.launcher_token))
        if args.launcher_token:
            end_on_launcher_signal(own)
        own.write(state)
        while True:
            # A SIGKILLed launcher never runs the cleanup that kills this parker.
            over = launcher_over()
            if over:
                return 0
            retried = failed
            # A row without a stamp vouches for whatever takes its pid.
            state["start_time"] = state["start_time"] or own_start()
            try:
                if read_lease(path / "lease.json") != meta:
                    return 0
                if session:
                    if over is None:
                        raise IncompletePoll("the launcher could not be read")
                    records = open_windows(args.tag)
                    closed = not records
                    if records:
                        sample, threshold = settle_rule(records)
                        excluded = excluded_roots(
                            path, meta, os.getpid(), measurement_root, parks, strict=True
                        )
                else:
                    payload = status_payload(args.tag)
                    closed = payload["state"] in CLOSED_STATES
                failed = 0
            except UNREAD_ERRORS:
                if not session:
                    raise
                failed += 1
                closed = False
            # Its poll sweeps no lease, and a stop can outlive the last record.
            if session:
                with contextlib.suppress(*UNREAD_ERRORS):
                    release_ended_holds()
            if failed:
                if failed > BRIDGED_POLLS:
                    state.pop("held_since", None)
                state["state"] = "busy"
                state["quiet_since"] = now()
                own.write(state)
                if "held_since" not in state:
                    time.sleep(SESSION_POLL_SECONDS)
                    continue
            if args.deadline and time.time() >= args.deadline and (follow_call or not closed):
                return PARK_DEADLINE
            if follow_call and closed:
                state.pop("held_since", None)
                if state["state"] != "busy":
                    state["state"] = "busy"
                    state["quiet_since"] = now()
                    state["covered_through"] = now()
                    own.write(state)
                time.sleep(SESSION_POLL_SECONDS if session else FOLLOW_CALL_POLL_SECONDS)
                continue
            if closed:
                state.pop("held_since", None)
                state["state"] = "busy"
                state["quiet_since"] = now()
                state["covered_through"] = now()
                own.write(state)
                hold = os.environ.get("IR_QUIET_TEST_UNPARK_HOLD", "")
                if hold:
                    try:
                        time.sleep(float(hold))
                    except ValueError:
                        entered = Path(hold)
                        release = Path(f"{hold}.release")
                        entered.write_text("busy\n", encoding="utf-8")
                        while not release.exists():
                            time.sleep(0.01)
                payload = status_payload(args.tag)
                if payload["state"] in CLOSED_STATES:
                    return 0
                continue
            if not session:
                records = [row for row in payload.get("records", []) if row["state"] != "expired"]
                sample, threshold = settle_rule(records)
            if not failed:
                # A window that the last good poll did not see was not sampled
                # by its own settings since.
                if retried and not windows_held(records) <= windows:
                    state.pop("held_since", None)
                windows = {str(row.get("path")) for row in records}
            measured = True
            try:
                cores, started, finished = sample_cores(
                    windows_native_pid(
                        int(meta["holder_pid"]), str(meta.get("owner_token", ""))
                    )
                    if os.name == "nt"
                    else int(meta["holder_pid"]),
                    excluded | set(parks)
                    if session
                    else excluded_roots(path, meta, os.getpid(), measurement_root, parks),
                    sample,
                    runtime_roots,
                    parks=parks,
                    trail=trail,
                )
            except (OSError, ValueError, subprocess.SubprocessError):
                measured = False
                cores, started, finished = threshold, time.time(), time.time()
            intervals = [(cores, started, finished)]
            if session and "held_since" in state:
                # A failed read may not outlast one sample.
                if (failed or retried) and started - sampled_through > sample:
                    state.pop("held_since")
                intervals.insert(0, (trail.gap_cpu / max(sample, 0.001), sampled_through, started))
            sampled_through = finished
            busy = [interval for interval in intervals if not interval[0] < threshold]
            for used, begun, ended in busy:
                # Settling always restarts. Only hold coverage may bridge a spike.
                exempt = (
                    measured and math.isfinite(used)
                    # The launch excuses no longer stretch than a sample.
                    and ended - begun <= max(sample, finished - started)
                    and launch_overlap(path, meta, begun, ended)
                )
                detail = f"{used:.3f} {begun:.6f}-{ended:.6f}"
                exempted = False
                try:
                    exempted = exempt and record_exemption(args.tag, detail)
                    if not exempted:
                        event("busy", args.tag, detail)
                except UNREAD_ERRORS:
                    # The lease then reads uncovered, which names it as well.
                    if not session:
                        raise
                if not exempted:
                    state.pop("held_since", None)
            if busy:
                state["state"] = "busy"
                state["quiet_since"] = finished
            elif not failed:
                if state["state"] != "parked":
                    state["quiet_since"] = started
                state["state"] = "parked"
                state.setdefault("held_since", started)
            if not failed:
                state["covered_through"] = finished
            own.write(state)
            if session:
                with contextlib.suppress(*UNREAD_ERRORS):
                    drop_rows(path, meta)
    finally:
        # A session with no parker is uncovered; it is not left stopped as well.
        if session:
            with hold_lock():
                if read_json(path / "lease.json") == meta:
                    let_runtime_go(path)
        own.drop()


def cmd_park_drop(args: argparse.Namespace) -> int:
    """Remove what a killed parker could not: its launcher's row and note, and other dead rows.

    The launcher token matches a parker that is still dying, which the liveness
    sweep would keep. An empty token matches nothing, since every parker outside a
    benchmark carries an empty one.
    """
    path = lease_path(args.tag)
    drop_rows(path, read_json(path / "lease.json") or {}, args.launcher_token)
    return 0


def cmd_status(args: argparse.Namespace) -> int:
    """`guard` is what an unflagged benchmark from the caller's environment gets.

    The switch forces it off. The exit code tracks only the window, so a bad
    configured value is reported, never turned into a status failure. The budget
    fields are what guarded windows spent in the trailing period and what is left.
    """
    payload = status_payload(args.owner)
    payload.setdefault("guard", args.guard)
    budget_text = ""
    if args.budget is not None:
        budget, period = seconds_value(args.budget), seconds_value(args.budget_period)
        spent = left = None
        if budget is not None and period is not None:
            # Outside the hold lock, which is opened for writing: a status
            # read needs no write access to the lock root.
            spent = spent_seconds(closed_spans(period, now()))
            left = max(0.0, budget - spent)
        payload.update(
            budget_seconds=budget,
            budget_period_seconds=period,
            budget_spent_seconds=spent,
            budget_left_seconds=left,
        )
        budget_text = (
            " budget=invalid"
            if spent is None
            else f" budget_spent={math.ceil(spent)}s budget_left={math.floor(left)}s"
        )
    if args.json:
        print(json.dumps(payload, sort_keys=True))
    else:
        record = payload.get("record") or {}
        detail = ""
        if record:
            age = int(now() - float(record["requested_at"]))
            detail = f" pid={record.get('pid')} owner={record.get('owner') or '-'} age={age}s"
        switch = payload.get("switch") or {}
        if switch:
            detail = f" reason={switch.get('reason', '-')} age={int(now() - float(switch['at']))}s"
        busy = payload.get("busy", 0)
        parked = payload.get("parked", 0)
        print(f"{payload['state']}{detail} busy={busy} parked={parked} guard={payload['guard']}"
              f"{budget_text}")
    return 0 if payload["state"] in {"waiting", "draining", "held", "linger"} else 1


def cmd_disable(args: argparse.Namespace) -> int:
    ROOT.mkdir(parents=True, exist_ok=True)
    atomic_json(DISABLED, {"pid": os.getpid(), "at": now(), "reason": args.reason or "operator"})
    return 0


def credit_open_time(entry: Path, disabled: dict) -> None:
    """Write at `entry` that the gate was open from the switch's start until now."""
    try:
        atomic_json(entry, {"disabled_at": disabled["at"], "enabled_at": now()})
    except OSError as error:
        print(f"ir-acquire: quiet budget entry not written: {error}", file=sys.stderr)


def cmd_enable(_: argparse.Namespace) -> int:
    """Put the switch back on; 1, with the switch left off, where a holding window was not told.

    The gate was open under the switch, so that time is taken out of what
    windows spent. A hold the switch was off in is not a quiet one, and its
    window learns that from its events alone once the switch is on again.
    """
    try:
        # A window begins its hold, and a sweep lets runtimes go, inside this
        # lock: no window holds under the switch between the telling and the
        # removal without having been told.
        with hold_lock():
            if switch_off() is False:
                return 0
            rows, unread = scan_records()
            if not note_switch(rows, unread):
                print(
                    "ir-acquire: quiet switch left off: a window that holds could not be told",
                    file=sys.stderr,
                )
                return 1
            # The gate is open until the switch is removed, so the open time
            # ends there: the wait for the lock, the telling and the entry's own
            # write are part of it. The entry is written twice. Before the
            # removal, so that an enable cut short between the two leaves the
            # time up to here credited; left behind by a removal that fails, it
            # adds nothing while the switch is off. And after it, with the moment
            # the switch went. `budget_spans` reads inside this lock, so no
            # budget is counted between the two.
            disabled = disabled_row()
            entry = None
            if disabled and (ledger_entries() or rows):
                entry = LEDGER / f"switch-{uuid.uuid4().hex}.json"
                credit_open_time(entry, disabled)
            DISABLED.unlink(missing_ok=True)
            if entry:
                credit_open_time(entry, disabled)
    except OSError as error:
        print(f"ir-acquire: quiet switch left off: {error}", file=sys.stderr)
        return 1
    return 0


def cmd_record_create(args: argparse.Namespace) -> int:
    """Admit a guarded call and raise its window, or refuse it before it raises one.

    Only a requester that holds a lease is held to the budget. Its record
    carries the time the budget runs out, fixed here: read again during the
    window, budget that frees would put an expired record back in force after
    its parkers had left.
    """
    if disabled_row():
        print("disabled")
        return 0
    limits = {}
    settle = {} if args.settle_quiet is None else {"settle_quiet_seconds": args.settle_quiet}
    if args.hold_runtimes is not None:
        settle["hold_runtimes"] = args.hold_runtimes
    if args.budget is not None:
        budget, period = seconds_value(args.budget), seconds_value(args.budget_period)
        if budget is None or period is None:
            print(
                "ir-acquire: [quiet] budget_seconds and budget_period_seconds must be"
                f" seconds, got '{args.budget}' and '{args.budget_period}'",
                file=sys.stderr,
            )
            return 2
        try:
            file = lease_path(args.owner) / "lease.json"
            meta = admission_row(file, "holder_pid") if args.owner else None
            leased = meta and observed_alive(
                int(meta["holder_pid"]), str(meta.get("owner_token", "")), file
            )
        except IncompletePoll as error:
            if switch_off():
                print("disabled")
                return 0
            print(f"ir-acquire: QUIET-REFUSED {error}", file=sys.stderr)
            if args.report and Path(args.report).parent.is_dir():
                write_report(args.report, "REFUSED", [])
            return 75
        if leased:
            stamp, spans = budget_spans(period)
            left = budget - spent_seconds(spans)
            if left <= 0:
                # The wait for the lock can outlast the read above.
                if switch_off():
                    print("disabled")
                    return 0
                print_budget_refusal(spans, budget, period, stamp)
                if args.report and Path(args.report).parent.is_dir():
                    write_report(args.report, "REFUSED", [BUDGET_CAUSE])
                return 75
            limits = {
                "budget_ends_at": stamp + left,
                "budget_seconds": budget,
                "budget_period_seconds": period,
            }
    record_id = f"{os.getpid()}-{time.time_ns()}"
    path = RECORDS / record_id
    path.mkdir(parents=True, exist_ok=False)
    (path / "events").mkdir()
    record = {
        "id": record_id,
        "pid": args.pid,
        "owner_token": args.owner_token,
        "owner": args.owner,
        "phase": "waiting",
        "requested_at": now(),
        "linger_seconds": args.linger,
        "max_seconds": args.maximum,
        "drain_seconds": args.drain,
        "settle_cpu": args.settle_cpu,
        "settle_sample_seconds": args.settle_sample,
        **settle,
        **limits,
    }
    atomic_json(path / "record.json", record)
    write_ledger(record_id, record)
    print(record_id)
    return 0


class InvalidRecord(OSError):
    """A barrier read failure, distinct from a failed write or stop."""


def barrier_record(record_id: str) -> dict:
    path = RECORDS / record_id / "record.json"
    try:
        row = read_agreed(path)
        if not row or not REQUIRED_RECORD_FIELDS.issubset(row):
            raise ValueError("missing record or fields")
        if int(row["pid"]) <= 0 or row["phase"] not in ("waiting", "draining"):
            raise ValueError("invalid owner or phase")
        fields = [
            "requested_at", "linger_seconds", "drain_seconds", "max_seconds",
            "settle_sample_seconds", "settle_cpu",
        ]
        if "budget_ends_at" in row:
            fields.extend(("budget_ends_at", "budget_period_seconds", "budget_seconds"))
        if "settle_quiet_seconds" in row:
            fields.append("settle_quiet_seconds")
        for key in fields:
            if not math.isfinite(float(row[key])):
                raise ValueError(key)
        return row
    except (OSError, KeyError, TypeError, ValueError, OverflowError) as error:
        raise InvalidRecord(f"{path} could not be read: {error}") from error


def update_record(record_id: str, *, admission: bool = False, **values: object) -> dict:
    """Write `values` to the record and its ledger entry; returns the record.

    Admission reads raise InvalidRecord. Cleanup distinguishes a missing
    record (FileNotFoundError) from one whose read failed and must be retried.
    """
    path = RECORDS / record_id / "record.json"
    record = barrier_record(record_id) if admission else read_agreed(path)
    if not record:
        raise FileNotFoundError(record_id)
    record.update(values)
    atomic_json(path, record)
    write_ledger(record_id, record)
    return record


def budget_ended(record: dict) -> bool:
    return now() >= float(record.get("budget_ends_at", math.inf))


def refuse_unless_off(causes: list[str]) -> int:
    """The barrier's exit code where it begins no hold: 77 with the switch off, else 75 and why.

    Under the switch the command runs unguarded, so nothing is refused. Finding
    the causes sweeps the leases and can wait for the hold lock, so the caller
    finds them first and the switch is read here, after the last of them.
    """
    off = switch_off()
    if off:
        return 77
    for cause in ["the quiet switch could not be read"] * (off is None) + causes:
        print(f"ir-acquire: QUIET-REFUSED {cause}", file=sys.stderr)
    return 75


def refuse_ended_budget(record: dict, causes: list[str] | None = None) -> int:
    """`refuse_unless_off` for a window whose budget has ended, with the budget's own line."""
    period = float(record["budget_period_seconds"])
    stamp, spans = budget_spans(period)
    code = refuse_unless_off(causes or [])
    if code == 75:
        print_budget_refusal(spans, float(record["budget_seconds"]), period, stamp)
    return code


def holding_window(record_id: str, own: dict) -> str | None:
    """What keeps the window of `own` from its hold, as its refusal reads; None when nothing does.

    Another window that has not released its hold, where one of the two stops
    runtimes. One past its cap counts too: its command still runs, and its
    session's runtime must not be stopped under it. So does one whose owner has
    ended while its record could not be retired. Two holds that stop nothing
    overlap: two benchmarks with a CPU slot each reach the barrier together and
    queue for the exclusive locks after it. A record that could not be read
    counts as a window that stops runtimes, on a host where one can.
    """
    rows, unread = scan_records()
    if RECORDS / record_id in unread:
        raise InvalidRecord(f"window record {record_id} could not be read")
    for row in rows:
        if row["phase"] != "held" or Path(row["path"]).name == record_id:
            continue
        if stops_runtimes(own) or stops_runtimes(row):
            return f"window pid={row['pid']} owner={row.get('owner') or '-'} still holds"
    if unread and HOLDS_RUNTIMES:
        return f"window record {unread[0].name} could not be read"
    return None


def requester_stops(record: dict) -> list[Path]:
    """The stops an earlier window left on the runtime of the session that asked for `record`.

    One is in the session's lease, or under `quiet/stops/` with the lease's tag
    once that lease was disposed of: a command the runtime had already started
    keeps the tag. A kept stop whose tag a later lease has taken is left out
    only when the requester's whole line of parents is known and the stop names
    none of them. Where that cannot be proven, or the stop itself cannot be
    read, it counts: a hold that begins with its own runtime stopped waits on
    it. None where the kept stops cannot be listed.
    """
    owner = record.get("owner")
    if not owner:
        return []
    lease = lease_path(str(owner))
    stops = [] if absent(lease / RUNTIME_HELD_FILE) else [lease / RUNTIME_HELD_FILE]
    kept = listed(STOPS)
    if kept is None:
        return None
    later = (read_json(lease / "lease.json") or {}).get("id")
    above = requester_lineage(record) if kept and later is not None else None
    for stop in kept:
        if stop.suffix != ".json":
            continue
        held = read_json(stop)
        if held is not None:
            if held.get("tag") != owner:
                continue
            if above is not None and held.get("lease") != later and held.get("pid") not in above:
                continue
        stops.append(stop)
    return stops


def requester_lineage(record: dict) -> set[int] | None:
    """The process that asked for `record` and every one above it; None where that is not proven."""
    try:
        return proven_lineage(int(record.get("pid", 0)), process_parents())
    except (OSError, ValueError, TypeError, subprocess.SubprocessError):
        return None


class SwitchedOff(Exception):
    """The quiet switch was read off while a hold was beginning."""


def no_hold_under(off: bool | None) -> bool:
    """False for a switch that could not be read; raises `SwitchedOff` for one read off."""
    if off:
        raise SwitchedOff
    return False


def unswept_lease(paths: list[Path], swept: list[dict]) -> bool:
    """Whether a live lease among `paths` is none of `swept`, by its id: its tag can be reused.

    IncompletePoll where one cannot be told.
    """
    known = {(row["tag"], row.get("id")) for row in swept}
    for path in paths:
        file = path / "lease.json"
        meta = admission_row(file, "holder_pid")
        if meta is None or (meta["tag"], meta.get("id")) in known:
            continue
        if observed_alive(int(meta["holder_pid"]), str(meta.get("owner_token", "")), file):
            return True
    return False


def last_lease() -> dict | None:
    """What `LAST_LEASE` says; None before the first lease. IncompletePoll where it is unread."""
    try:
        return read_agreed(LAST_LEASE)
    except (OSError, ValueError) as error:
        raise IncompletePoll(f"{LAST_LEASE} could not be read: {error}") from error


def last_holds() -> dict:
    """What `LAST_HOLD` says; empty before the first hold. IncompletePoll where it is unread.

    `any` is the record id of the last hold that began, `stopping` of the last
    that stops runtimes.
    """
    try:
        return read_agreed(LAST_HOLD) or {}
    except (OSError, ValueError) as error:
        raise IncompletePoll(f"{LAST_HOLD} could not be read: {error}") from error


def enter_hold(
    record_id: str, swept: list[dict], deadline: float = math.inf,
    evidence: Evidence | None = None,
) -> bool:
    """Mark the record held and stop the leases' runtimes, before `deadline` and with the switch on.

    `swept` has the rows of the leases the caller found parked. A lease created
    since that sweep is in no snapshot and got no event, so the hold does not
    begin over it: False, and the caller sweeps again. So it is where `evidence`,
    what that sweep was judged by, was interrupted by another window's hold.

    An unreadable record raises `InvalidRecord`, and leases that cannot be listed
    or read `IncompletePoll`. False while `holding_window` names a cause or the
    requester's own runtime is stopped and this process cannot continue it: its
    benchmark writes to that runtime, and would wait on it inside the hold. False
    as well once `deadline` has passed and while the switch cannot be read:
    `cmd_barrier` then ends by its own checks. A switch read off raises
    `SwitchedOff`, since a False would have the caller ask again, and a later
    answer can differ: the caller ends disabled, whatever the deadline.

    The hold begins at `held_at`, the stamp taken after every read that can
    refuse it; that stamp is what `deadline` bounds. The switch takes no lock,
    so it is read three times: before the stamp, once the record reads held,
    and after the last stop. A switch that went off before the second read
    stops no runtime, and one that went off before the third has every stop
    undone; the record then stays held with nothing stopped, for the caller's
    refusal to retire. Off after the third, it is a switch turned off inside a
    hold.
    """
    # Read before the lock wait: a lease that works during the wait is then
    # uncovered at the release.
    barrier_at = time.time()
    with hold_lock():
        record = barrier_record(record_id)
        if (evidence.interrupted(record_id, record) if evidence
                else holding_window(record_id, record)):
            return False
        own = requester_stops(record)
        if own is None or not all([settle_stop(stop) for stop in own]):
            return False
        leases = admission_entries(LEASES)
        if unswept_lease(leases, swept):
            return False
        if stops_runtimes(record) and leases:
            holders = lock_holders()
            if holders:
                parents = process_parents()
                for path in leases:
                    runtime = admission_row(path / RUNTIME_FILE, "pid")
                    for resource, pid in holders.items():
                        if runtime and runtime["pid"] in lineage(pid, parents):
                            raise IncompletePoll(f"{path.name} {resource} lock held by pid={pid}")
        last = last_lease()
        holds = last_holds()
        # The wait for this lock and the reads inside it can outlast what the
        # caller checked before them, so both are read again, the time last.
        off = switch_off()
        if off is not False:
            return no_hold_under(off)
        held_at = now()
        if held_at >= deadline:
            return False
        # The record reads held before any runtime stops: a session parker lets
        # a stopped runtime go when its window is not held.
        held = update_record(
            record_id, admission=True, phase="held", barrier_at=barrier_at,
            held_at=held_at, snapshot=[row["tag"] for row in swept], last_lease=last,
        )
        off = switch_off()
        if off is not False:
            return no_hold_under(off)
        try:
            stop_deadline = min(deadline, held_at + float(held["max_seconds"]))
            stop_runtimes({**held, "stop_deadline": stop_deadline}, leases)
            # After the record reads held, and before the command can run.
            began = ("any", "stopping") if stops_runtimes(held) else ("any",)
            atomic_json(LAST_HOLD, {**holds, **dict.fromkeys(began, record_id)})
        except (OSError, ValueError, IndexError, IncompletePoll) as error:
            path = RECORDS / record_id
            lost, settled = release_runtimes({**held, "path": str(path)})
            if (isinstance(error, IncompletePoll) and settled and not lost
                    and all_stops() == ([], True)):
                # A provisional hold must not extend the original drain or budget.
                try:
                    replace_json(path / "record.json", record)
                except OSError as failure:
                    raise InvalidRecord(f"could not resume drain: {failure}") from failure
                write_ledger(record_id, record)
                raise
            raise InvalidRecord(f"runtime protection failed: {error}") from error
        off = switch_off()
        if off is not False or (stops_runtimes(held) and now() >= stop_deadline):
            release_runtimes({**held, "path": str(RECORDS / record_id)})
            return no_hold_under(off)
    return True


def refusal_causes(record_id: str, record: dict, evidence: Evidence) -> list[str]:
    """What still keeps the window of `record` from its hold, a line for each."""
    causes = []
    try:
        leases = lease_rows(settle_quiet(record), admission=True)
    except IncompletePoll as error:
        return [str(error)]
    for row in leases:
        # Under another window's hold no row is fresh, and that hold is the cause.
        stale = evidence.stale(row) if evidence.since < math.inf else []
        if row["state"] != "parked" or stale:
            age = int(now() - float(row["created_at"]))
            cause = f"{row['tag']} pid={row['holder_pid']} state={row['state']} age={age}s"
            if stale:
                pids = ",".join(map(str, stale))
                cause += f" no fresh sample from parker pid={pids}"
            causes.append(cause)
    holder = holding_window(record_id, record)
    if holder:
        causes.append(holder)
    own = requester_stops(record)
    if own is None:
        causes.append(f"{record['owner']} stops kept outside the leases could not be listed")
    elif own:
        causes.append(
            f"{record['owner']} runtime still stopped by an earlier window, and not continued"
            " from here"
        )
    return causes


def cmd_barrier(args: argparse.Namespace) -> int:
    """Hold the window of `args.record`: 0 once it holds, 75 refused, 77 with the switch off."""
    try:
        return drain_window(args.record)
    except InvalidRecord as error:
        return refuse_unless_off([str(error)])


def drain_window(record_id: str) -> int:
    record = barrier_record(record_id)
    if budget_ended(record):
        return refuse_ended_budget(record)
    draining_at = now()
    record = update_record(record_id, admission=True, phase="draining", draining_at=draining_at)
    deadline = min(
        draining_at + min(float(record["drain_seconds"]), float(record["max_seconds"])),
        float(record.get("budget_ends_at", math.inf)),
    )
    evidence = Evidence()
    incomplete = None
    while now() < deadline:
        if disabled_row():
            return 77
        try:
            # Before the sweep, so that a row is asked for what the end of a hold added.
            # No hold begins on this look, so an unread record of its own is read again;
            # the check inside the lock refuses on one.
            try:
                evidence.interrupted(record_id, record)
            except InvalidRecord as error:
                raise IncompletePoll(str(error)) from error
            leases = lease_rows(settle_quiet(record), admission=True)
            incomplete = None
            # Every lease is asked, so that each parker's first fresh row is noted.
            stale = [pid for row in leases for pid in evidence.stale(row)]
            quiet = not stale and all(row["state"] == "parked" for row in leases)
            if quiet and enter_hold(record_id, leases, deadline, evidence):
                return 0
        except IncompletePoll as error:
            incomplete = str(error)
        except SwitchedOff:
            return 77
        time.sleep(0.1)
    causes = [incomplete] if incomplete else refusal_causes(record_id, record, evidence)
    if budget_ended(record):
        return refuse_ended_budget(record, causes)
    return refuse_unless_off(causes)


def uncovered_leases(record: dict, released_at: float) -> list[str]:
    """Wait for each held lease's sample past the release; returns a line per lease without one.

    A sweep that fails is tried again until the wait ends, since a later one
    that reads is the whole evidence. When the last one failed, that is a line
    too. It sweeps leases, so its caller does not have the hold lock.
    """
    deadline = time.time() + 2 * float(record["settle_sample_seconds"]) + 1
    snapshot = set(record.get("snapshot", []))
    incomplete, unread = list(snapshot), False
    while time.time() < deadline:
        try:
            by_tag = {row["tag"]: row for row in lease_rows()}
        except OSError:
            unread = True
            time.sleep(0.1)
            continue
        incomplete, unread = [], False
        for tag in snapshot:
            row = by_tag.get(tag)
            parkers = row.get("parkers", []) if row else []
            covered = any(
                coverage_start(entry) <= float(record["barrier_at"])
                and float(entry.get("covered_through", 0)) >= released_at
                for entry in parkers
            )
            if not covered:
                incomplete.append(tag)
        if not incomplete:
            break
        time.sleep(0.1)
    return [f"{tag} uncovered" for tag in incomplete] + [LEASES_UNREAD_CAUSE] * unread


def read_entries(directory: Path) -> tuple[list[dict], bool]:
    """The rows written to `directory`, in order, and whether every one was read."""
    entries = listed(directory)
    rows, complete = [], entries is not None
    for entry in entries or []:
        if entry.suffix != ".json":
            continue
        try:
            row = read_agreed(entry)
        except (OSError, ValueError):
            complete = False
            continue
        if row is not None:
            rows.append(row)
    return rows, complete


def window_events(record: Path) -> tuple[list[str], bool]:
    """The report lines written to the window at `record`, and whether every one was read."""
    rows, complete = read_entries(record / "events")
    if any("uncertain_at" in row for row in rows):
        window, _ = own_record(record)
        if window is None:
            complete = False
        else:
            held_at = float(window.get("held_at", math.inf))
            rows = [row for row in rows if row.get("uncertain_at", math.inf) >= held_at]
    lines = [
        f"{row.get('tag', '-')} {row.get('kind')} {row.get('detail', '')}".strip() for row in rows
    ]
    return lines, complete


def window_exemptions(record: Path) -> tuple[list[str], bool]:
    """As `window_events`, for the busy samples the window's hold let pass."""
    rows, complete = read_entries(record / "exemptions")
    return [f"{row.get('tag', '-')} exempt {row.get('detail', '')}" for row in rows], complete


def reported_events(record: Path) -> list[str]:
    return window_events(record)[0]


def note_loss(window: Path, tag: str) -> None:
    """Write to the window at `window`, once, that the runtime of `tag` died stopped.

    A cleanup cut short after this write leaves the stop for the next reader,
    which must not write the loss again.
    """
    if f"{tag} {RUNTIME_GONE}" not in reported_events(window):
        write_event(window, RUNTIME_GONE, tag)


def note_switch(rows: list[dict], unread: list[Path]) -> bool:
    """Tell every window that holds, once, that the switch is off; False where one was not told.

    Calls run and stopped runtimes are let go while the switch is off, and the
    switch itself is gone once it is on again. A record that cannot be read may
    be a window that holds, so it is told as well. The caller has the hold lock:
    a window begins its hold inside it.
    """
    told = RECORDS not in unread
    windows = [Path(row["path"]) for row in rows if row.get("phase") == "held"]
    for window in windows + [path for path in unread if path != RECORDS]:
        try:
            if DISABLED_CAUSE not in reported_events(window):
                write_event(window, "disabled", "-")
        except OSError:
            told = False
    return told


def own_record(path: Path) -> tuple[dict | None, str]:
    """The record of the window at `path` for its own finish; else None and the cause to report."""
    try:
        return read_agreed(path / "record.json"), OWNER_GONE_CAUSE
    except (OSError, ValueError):
        return None, RECORD_UNREAD_CAUSE


def untold_lease(record: dict, lines: list[str]) -> list[str]:
    """The report line of a lease created inside the hold of `record` that `lines` does not name.

    The caller has the hold lock, which a creation takes too. A record without
    the field was held by another checkout's barrier: there is nothing to compare.
    """
    if "last_lease" not in record:
        return []
    try:
        last = last_lease()
    except IncompletePoll:
        return [LEASES_UNREAD_CAUSE]
    if last == record["last_lease"]:
        return []
    line = f"{(last or {}).get('tag', '-')} lease-created"
    return [] if line in lines else [line]


def close_hold(record: dict, released_at: float) -> tuple[list[str], bool]:
    """Release the window's runtimes; returns every cause its hold did not stay quiet.

    And whether the hold is closed. It is not where the record could not be
    read inside the lock, or a recorded stop was left unsettled: the record
    then has to stay held, for a finish run again or the sweep after the
    owner's end to settle what this one could not. No step that fails escapes:
    each is a cause, so the finish always has a report to write. A failed sweep
    of the leases does not keep the runtimes stopped, which the release below
    settles by its own reads.
    """
    # Read before the events as well as after them: a switch put back on between
    # the two reads has told this window in its events before it went.
    switch = [switch_off()]
    failures = uncovered_leases(record, released_at)
    path = Path(record["path"])
    lost: list[str] = []
    closed = False
    try:
        # Another process that lets a runtime go moves the loss from the stop
        # record to an event, so both are read inside one hold of the lock. The
        # events come first: a runtime works again as soon as it is released.
        with hold_lock():
            lines, complete = window_events(path)
            failures.extend(dict.fromkeys(lines))
            if not complete:
                failures.append(EVENTS_UNREAD_CAUSE)
            # The wait for coverage ran outside the lock. An owner that ended
            # during it has had its record swept, with the events written to it,
            # and the stops recorded now may be a later window's.
            current, cause = own_record(path)
            if current is None:
                failures.append(cause)
            else:
                failures.extend(
                    line for line in untold_lease(current, lines) if line not in failures
                )
                lost, closed = release_runtimes({**current, "path": str(path)})
                if not closed:
                    failures.append(STOPS_UNSETTLED_CAUSE)
    except OSError:
        failures.append(STOPS_UNSETTLED_CAUSE)
    gone = [f"{tag} {RUNTIME_GONE}" for tag in dict.fromkeys(lost)]
    failures.extend(line for line in gone if line not in failures)
    if released_at - float(record["barrier_at"]) >= float(record["max_seconds"]):
        failures.append("- cap")
    switch.append(switch_off())
    if None in switch:
        failures.append(SWITCH_UNREAD_CAUSE)
    if True in switch and DISABLED_CAUSE not in failures:
        failures.append(DISABLED_CAUSE)
    return failures, closed


def cmd_finish(args: argparse.Namespace) -> int:
    """Close the hold of a command that ran, and report whether it stayed quiet.

    A finish that has no record to read, or cannot read it, reports a breach
    and releases nothing: the record stays as it is, and its stops wait for a
    finish run again or for the sweep that follows the owner's end. The record
    reads released only once its hold was closed.
    """
    path = RECORDS / args.record
    record, cause = own_record(path)
    closed = False
    if record is None:
        failures = [cause]
    else:
        record["path"] = str(path)
        released_at = time.time()
        over_budget = budget_ended(record)
        failures, closed = close_hold(record, released_at)
        if over_budget:
            failures.append(BUDGET_CAUSE)
    # Read before the release: a released record can be swept at once.
    exemptions, complete = window_exemptions(path)
    if not complete and EVENTS_UNREAD_CAUSE not in failures:
        failures.append(EVENTS_UNREAD_CAUSE)
    if closed:
        try:
            update_record(args.record, phase="released", released_at=now())
        except FileNotFoundError:
            pass
        except (OSError, ValueError):
            failures.append(RELEASE_UNWRITTEN_CAUSE)
    if args.report:
        try:
            write_report(
                args.report, "BREACH" if failures else "GUARDED", failures + exemptions
            )
        except OSError:
            failures.append(REPORT_UNWRITTEN_CAUSE)
    for failure in failures:
        print(f"ir-acquire: QUIET-BREACH {failure}", file=sys.stderr)
    if args.command_exit != 0:
        return args.command_exit
    return 76 if failures else 0


def cmd_refuse(args: argparse.Namespace) -> int:
    """End a record whose command never ran.

    A refusal creates no directory for its report: the caller's own output
    directory would then exist before the retry that creates it. A record that
    cannot be read, or whose hold left a recorded stop unsettled, stays where
    it is: its window may hold, and the sweep after its owner's end settles it.
    """
    path = RECORDS / args.record
    record, cause = own_record(path)
    if args.report and Path(args.report).parent.is_dir():
        write_report(
            args.report, "REFUSED", [BUDGET_CAUSE] if record and budget_ended(record) else []
        )
    ended = record is not None or cause == OWNER_GONE_CAUSE
    if record:
        write_ledger(args.record, record, ended_at=now())
        with hold_lock():
            # Read again inside the lock: a record swept since may have been
            # followed by a window whose stops these now are.
            current, cause = own_record(path)
            if current is None:
                ended = cause == OWNER_GONE_CAUSE
            else:
                ended = release_runtimes({**current, "path": str(path)})[1]
    if ended:
        retire_record(path)
    return 0


def parser() -> argparse.ArgumentParser:
    result = argparse.ArgumentParser()
    sub = result.add_subparsers(dest="command", required=True)
    lease_create = sub.add_parser("lease-create")
    lease_create.add_argument("tag")
    lease_create.add_argument("--pid", type=int, required=True)
    lease_create.add_argument("--owner-token", default="")
    lease_create.add_argument("--print-id", action="store_true")
    launch = sub.add_parser("launch")
    launch.add_argument("tag")
    launch.add_argument("lease_id")
    launch.set_defaults(func=cmd_launch)
    lease_create.set_defaults(func=cmd_lease_create)
    lease_drop = sub.add_parser("lease-drop")
    lease_drop.add_argument("tag")
    lease_drop.set_defaults(func=cmd_lease_drop)
    lease_runtime = sub.add_parser("lease-runtime")
    lease_runtime.add_argument("tag")
    lease_runtime.add_argument("--pid", type=int, required=True,
                               help="the process a held window stops and then continues")
    lease_runtime.set_defaults(func=cmd_lease_runtime)
    park = sub.add_parser("park")
    park.add_argument("tag")
    park.add_argument("--measurement-root", type=int, default=0)
    park.add_argument("--measurement-root-token", default="")
    park.add_argument("--runtime-root", default="")
    park.add_argument("--launcher-token", default="")
    park.add_argument("--follow-call", action="store_true",
                      help="outlive a closed window until the launcher's call ends or it dies")
    park.add_argument("--session", action="store_true",
                      help="as --follow-call, for the whole dispatch: the row holds no call")
    park.add_argument("--call-root", type=int, default=0,
                      help="the ancestor that exits with this park, left out of samples with it")
    park.add_argument("--launcher-pid", type=int, default=0,
                      help="with --follow-call/--session: the process whose death ends the parker")
    park.add_argument("--launcher-owner-token", default="")
    park.add_argument("--deadline", type=float, default=0.0,
                      help="epoch seconds; exit 3 if the window is still open then")
    park.set_defaults(func=cmd_park)
    park_drop = sub.add_parser("park-drop")
    park_drop.add_argument("tag")
    park_drop.add_argument("--launcher-token", default="")
    park_drop.set_defaults(func=cmd_park_drop)
    status = sub.add_parser("status")
    status.add_argument("--owner")
    status.add_argument("--json", action="store_true")
    status.add_argument("--guard", choices=("on", "off", "invalid"), default="off")
    status.add_argument("--budget")
    status.add_argument("--budget-period", default="")
    status.set_defaults(func=cmd_status)
    disable = sub.add_parser("disable")
    disable.add_argument("reason", nargs="?")
    disable.set_defaults(func=cmd_disable)
    enable = sub.add_parser("enable")
    enable.set_defaults(func=cmd_enable)
    create = sub.add_parser("record-create")
    create.add_argument("--pid", type=int, required=True)
    create.add_argument("--owner-token", default="")
    create.add_argument("--owner", default="")
    create.add_argument("--linger", type=float, required=True)
    create.add_argument("--maximum", type=float, required=True)
    create.add_argument("--drain", type=float, required=True)
    create.add_argument("--settle-cpu", type=float, required=True)
    create.add_argument("--settle-sample", type=float, required=True)
    create.add_argument("--settle-quiet", type=float,
                        help="seconds of quiet that pass a lease with no held call")
    create.add_argument("--hold-runtimes", choices=("on", "off"),
                        help="whether the hold stops each lease's registered runtime")
    create.add_argument("--budget", help="seconds of closed dispatch per --budget-period")
    create.add_argument("--budget-period", default="")
    create.add_argument("--report", help="where a budget refusal is written")
    create.set_defaults(func=cmd_record_create)
    barrier = sub.add_parser("barrier")
    barrier.add_argument("record")
    barrier.set_defaults(func=cmd_barrier)
    finish = sub.add_parser("finish")
    finish.add_argument("record")
    finish.add_argument("command_exit", type=int)
    finish.add_argument("--report")
    finish.set_defaults(func=cmd_finish)
    refuse = sub.add_parser("refuse")
    refuse.add_argument("record")
    refuse.add_argument("--report")
    refuse.set_defaults(func=cmd_refuse)
    return result


def main() -> int:
    ROOT.mkdir(parents=True, exist_ok=True)
    RECORDS.mkdir(exist_ok=True)
    LEASES.mkdir(exist_ok=True)
    args = parser().parse_args()
    return args.func(args)


if __name__ == "__main__":
    raise SystemExit(main())
