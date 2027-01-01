#!/usr/bin/env python3
"""The part of run_all.sh's process ownership that bash cannot do itself.

    suite_anchor.py lead <program> [argument ...]
    suite_anchor.py marked <name>
    suite_anchor.py table
    suite_anchor.py session <program> [argument ...]
    suite_anchor.py members <group-file>
    suite_anchor.py resample

On POSIX hosts without an anchor, `session` gives the leader its own session.
`members` verifies members of previously owned headless groups against it.
`resample` reads a fresh table independently of the primary enumeration.

`lead` (Linux) replaces itself with <program>, which keeps this pid and is a
child subreaper: a process below it whose parent has ended becomes its child.

`marked` (macOS) reads pids on stdin and prints those that run in a sandbox
refusing them the mach service <name>. Every process inherits its sandbox for
life, so a name made up for one suite marks whatever that suite started.

`table` (macOS) prints the running processes as `ps -axww -o
pid=,ppid=,pgid=,stat=,etime=,lstart=,command=` does, for a sandbox that refuses
to start ps. It fails when it cannot read a process that still exists.
"""

import ctypes
import errno
import os
import signal
import sys
import time

PR_SET_CHILD_SUBREAPER = 36
SANDBOX_FILTER_GLOBAL_NAME = 2
SANDBOX_CHECK_NO_REPORT = 0x40000000


def lead(argv, *, session=False):
    if session:
        os.setsid()
        # Bash ignores both for background jobs launched without job control.
        # A shell that inherits SIG_IGN cannot install its own traps.
        signal.signal(signal.SIGINT, signal.SIG_DFL)
        signal.signal(signal.SIGQUIT, signal.SIG_DFL)
    elif not sys.platform.startswith("linux"):
        return 1
    elif ctypes.CDLL(None).prctl(PR_SET_CHILD_SUBREAPER, 1, 0, 0, 0):
        return 1
    # Python ignores these two, and an ignored signal stays ignored through exec.
    for ignored in (signal.SIGPIPE, signal.SIGXFSZ):
        signal.signal(ignored, signal.SIG_DFL)
    os.execvp(argv[0], argv)


def marked(name):
    if sys.platform != "darwin":
        return 1
    check = ctypes.CDLL("/usr/lib/libSystem.B.dylib").sandbox_check
    # Only the fixed parameters: the rest of the call is variadic.
    check.argtypes = [ctypes.c_int, ctypes.c_char_p, ctypes.c_int]

    def refused(pid, service):
        return check(pid, b"mach-lookup",
                     ctypes.c_int(SANDBOX_FILTER_GLOBAL_NAME | SANDBOX_CHECK_NO_REPORT),
                     ctypes.c_char_p(service.encode())) != 0

    for word in sys.stdin.read().split():
        # A process that has ended, or that may look up nothing, is refused
        # every name; only a marked one is refused this name alone.
        if refused(int(word), name) and not refused(int(word), f"{name}.unmarked"):
            print(word)
    return 0


class ShortInfo(ctypes.Structure):
    # struct proc_bsdshortinfo, which any process may read of any other.
    _fields_ = [("pid", ctypes.c_uint32), ("ppid", ctypes.c_uint32), ("pgid", ctypes.c_uint32),
                ("status", ctypes.c_uint32), ("comm", ctypes.c_char * 16),
                ("flags_and_ids", ctypes.c_uint32 * 8)]


class FullInfo(ctypes.Structure):
    # struct proc_bsdinfo, which is refused for another user's process.
    _fields_ = [("head", ctypes.c_char * 120), ("start_tvsec", ctypes.c_uint64),
                ("start_tvusec", ctypes.c_uint64)]


PROC_PIDTBSDINFO = 3
PROC_PIDT_SHORTBSDINFO = 13
WITH_ZOMBIES = 1
CTL_KERN, KERN_PROCARGS2 = 1, 49
ZOMBIE = 5


def command_of(libc, pid, buffer):
    """The arguments of pid on one line, or "" when they cannot be read."""
    mib = (ctypes.c_int * 3)(CTL_KERN, KERN_PROCARGS2, pid)
    size = ctypes.c_size_t(len(buffer))
    if libc.sysctl(mib, 3, buffer, ctypes.byref(size), None, ctypes.c_size_t(0)) or size.value < 4:
        return ""
    # argc, the program's path, NULs up to a boundary, then the arguments.
    data = ctypes.string_at(buffer, size.value)
    arguments = data[4:].partition(b"\0")[2].lstrip(b"\0").split(b"\0")
    line = b" ".join(arguments[:int.from_bytes(data[:4], sys.byteorder)]).decode(errors="replace")
    return "".join(letter if letter.isprintable() else "?" for letter in line)


def elapsed(seconds):
    minutes, seconds = divmod(max(int(seconds), 0), 60)
    hours, minutes = divmod(minutes, 60)
    days, hours = divmod(hours, 24)
    text = f"{minutes:02}:{seconds:02}"
    if days or hours:
        text = f"{hours:02}:{text}"
    return f"{days:02}-{text}" if days else text


def table(known=()):
    if sys.platform != "darwin":
        return 1
    libc = ctypes.CDLL("/usr/lib/libSystem.B.dylib", use_errno=True)

    def info_of(pid, flavor, kind):
        info = kind()
        size = ctypes.sizeof(info)
        ctypes.set_errno(0)
        read = libc.proc_pidinfo(pid, flavor, ctypes.c_uint64(WITH_ZOMBIES),
                                 ctypes.byref(info), size)
        return (info, 0) if read == size else (None, ctypes.get_errno())

    room = libc.proc_listallpids(None, 0) * 2
    pids = (ctypes.c_int * max(room, 1))()
    count = libc.proc_listallpids(pids, ctypes.sizeof(pids))
    buffer = ctypes.create_string_buffer(1 << 20)
    now, seen_self = time.time(), False
    for pid in dict.fromkeys([*pids[:max(count, 0)], *known]):
        info, error = info_of(pid, PROC_PIDT_SHORTBSDINFO, ShortInfo)
        full, full_error = info_of(pid, PROC_PIDTBSDINFO, FullInfo)
        if errno.ESRCH in (error, full_error):
            continue
        if info is None or (full is None and full_error != errno.EPERM):
            return 1
        seen_self = seen_self or pid == os.getpid()
        started = full.start_tvsec if full else 0
        state = "Z" if info.status == ZOMBIE else "S"
        command = command_of(libc, pid, buffer) or f"({info.comm.decode(errors='replace')})"
        print(pid, info.ppid, info.pgid, state, elapsed(now - started),
              time.strftime("%a %b %e %H:%M:%S %Y", time.localtime(started)), command)
    return 0 if seen_self else 1


def members(groups):
    with open(groups) as stream:
        headed = set(stream.read().split())
    rows = [line.split(None, 3) for line in sys.stdin]
    present = {row[0] for row in rows if row}
    for row in rows:
        if len(row) < 3 or row[2] not in headed or row[2] in present:
            continue
        try:
            pid = int(row[0])
            if os.getpgid(pid) == int(row[2]):
                print(pid, os.getsid(pid))
        except (ProcessLookupError, PermissionError):
            continue
    return 0


def main(argv):
    if argv[:1] == ["session"] and len(argv) > 1:
        return lead(argv[1:], session=True)
    if argv[:1] == ["members"] and len(argv) == 2:
        return members(argv[1])
    if argv == ["resample"]:
        known = {int(line.split("/")[0]) for line in sys.stdin}
        if sys.platform.startswith("linux"):
            os.execlp("ps", "ps", "-eww", "-p", ",".join(map(str, known)), "-o",
                      "pid=,ppid=,pgid=,stat=,etime=,lstart=,command=")
        return table(known)

    if argv[:1] == ["lead"] and len(argv) > 1:
        return lead(argv[1:])
    if argv[:1] == ["marked"] and len(argv) == 2:
        return marked(argv[1])
    if argv == ["table"]:
        return table()
    print(__doc__, file=sys.stderr)
    return 2


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
