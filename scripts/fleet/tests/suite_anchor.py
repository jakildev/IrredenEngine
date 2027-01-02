#!/usr/bin/env python3
"""The part of run_all.sh's process ownership that bash cannot do itself.

    suite_anchor.py lead <program> [argument ...]
    suite_anchor.py marked <name>
    suite_anchor.py own <directory> <program> [argument ...]
    suite_anchor.py owned [record ...]
    suite_anchor.py stray
    suite_anchor.py abandon <directory> ...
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

`own` (macOS) keeps this pid, becomes its own responsible process and runs
<program> below it, in its process group. Every process below names it as
responsible for life, however it detaches, unless it is started as its own
responsible process in turn. <directory>/owner then records this pid with its
start time. When it cannot be shown that this pid alone is meant, <program> does
not start: <directory>/output says why, and <directory>/drained that there is
nothing to end. It exits with the status of <program>.

`owned` (macOS) reads pids on stdin and prints those that name the process of a
record as responsible. It fails when that cannot be told: the process of a
record is gone, unless the `closing` file beside the record says that its suite
is over, or a lookup fails.

`stray` starts a process that leaves this one's group and outlives it, and
prints its pid. `abandon` ends the group of every <directory> whose leader still
runs although the process that `own` made its owner is gone.

`table` (macOS) prints the running processes as `ps -axww -o
pid=,ppid=,pgid=,stat=,etime=,lstart=,command=` does, for a sandbox that refuses
to start ps. It fails when it cannot read a process that still exists.
"""

import ctypes
import errno
import os
import signal
import subprocess
import sys
import time

PR_SET_CHILD_SUBREAPER = 36
POSIX_SPAWN_SETEXEC = 0x0040
CS_OPS_STATUS = 0
CS_PLATFORM_BINARY = 0x04000000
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


def info_of(libc, pid, flavor, kind):
    """(the filled structure, 0), or (None, the error) for a pid without one."""
    info = kind()
    size = ctypes.sizeof(info)
    ctypes.set_errno(0)
    read = libc.proc_pidinfo(pid, flavor, ctypes.c_uint64(WITH_ZOMBIES), ctypes.byref(info), size)
    return (info, 0) if read == size else (None, ctypes.get_errno())


def all_pids(libc):
    room = libc.proc_listallpids(None, 0) * 2
    pids = (ctypes.c_int * max(room, 1))()
    count = libc.proc_listallpids(pids, ctypes.sizeof(pids))
    return pids[:max(count, 0)]


def system_library():
    return ctypes.CDLL("/usr/lib/libSystem.B.dylib", use_errno=True)


def identity_of(libc, pid):
    """pid with its start time, or None when no process of this user has it."""
    info, _ = info_of(libc, pid, PROC_PIDTBSDINFO, FullInfo)
    return info and f"{pid}/{info.start_tvsec}.{info.start_tvusec:06}"


def responsible_for(libc, pid):
    """The pid that pid names as responsible, or None when pid has ended or is
    another user's. Raises OSError when that cannot be told."""
    ctypes.set_errno(0)
    named = libc.responsibility_get_pid_responsible_for_pid(pid)
    if named > 0:
        return named
    error = ctypes.get_errno()
    if error in (errno.ESRCH, errno.EPERM):
        return None
    raise OSError(error, f"the responsible process of {pid} cannot be read")


def still_owns(libc, pid, identity):
    """Whether pid is the process of identity, runs, and is its own responsible
    process. One that has ended and was not awaited keeps its start time only."""
    return identity_of(libc, pid) == identity and responsible_for(libc, pid) == pid


def is_platform_binary(libc, pid):
    """Whether pid runs a program that is part of macOS."""
    flags = ctypes.c_uint32()
    if libc.csops(pid, CS_OPS_STATUS, ctypes.byref(flags), ctypes.c_size_t(4)):
        raise OSError(ctypes.get_errno(), f"the code signature of pid {pid} cannot be read")
    return bool(flags.value & CS_PLATFORM_BINARY)


def claimants(libc, root):
    """The processes other than root that name it as responsible."""
    pids = all_pids(libc)
    if root not in pids:
        raise OSError("the process list is incomplete")
    return [pid for pid in pids if pid != root and responsible_for(libc, pid) == root]


def own(directory, argv):
    if sys.platform != "darwin":
        return 1
    try:
        if os.getpgrp() != os.getpid():
            os.setpgid(0, 0)
        libc, attributes = system_library(), ctypes.c_void_p()
        command = [os.fsencode(word) for word in
                   (sys.executable, "-B", os.path.abspath(sys.argv[0]), "owner", directory, *argv)]
        environment = [name + b"=" + value for name, value in os.environb.items()]
        # With SETEXEC the call replaces this program and keeps its pid, which
        # the caller waits for and signals. It returns only when it has failed.
        error = (libc.posix_spawnattr_init(ctypes.byref(attributes))
                 or libc.posix_spawnattr_setflags(ctypes.byref(attributes),
                                                  ctypes.c_short(POSIX_SPAWN_SETEXEC))
                 or libc.responsibility_spawnattrs_setdisclaim(ctypes.byref(attributes), 1)
                 or libc.posix_spawn(None, command[0], None, ctypes.byref(attributes),
                                     (ctypes.c_char_p * (len(command) + 1))(*command),
                                     (ctypes.c_char_p * (len(environment) + 1))(*environment)))
        raise OSError(error, os.strerror(error))
    except (OSError, AttributeError) as problem:
        return refuse(directory, problem)


def refuse(directory, problem):
    with open(os.path.join(directory, "output"), "a") as output:
        print(f"the suite was not started: it has no process anchor: {problem}", file=output)
    with open(os.path.join(directory, "drained"), "w"):
        pass
    return 1


def publish(directory, identity):
    record = os.path.join(directory, "owner")
    with open(f"{record}.new", "w") as stream:
        print(identity, file=stream)
    os.replace(f"{record}.new", record)


def owner(directory, argv):
    libc, me = system_library(), os.getpid()
    try:
        if responsible_for(libc, me) != me:
            raise OSError("this process is not its own responsible process")
        # Below such an owner any program that is not part of macOS names itself.
        if is_platform_binary(libc, me):
            raise OSError(f"{sys.executable} is part of macOS")
        # A process can name a pid that has passed on. Twice, for one that ends
        # while the processes are listed can have started another.
        for _ in range(2):
            if others := claimants(libc, me):
                raise OSError(f"process {others[0]} already names pid {me} as responsible")
        identity = identity_of(libc, me)
        if identity is None:
            raise OSError(f"the start time of pid {me} cannot be read")
        publish(directory, identity)
        # A signal to the group is for the leader and its suite. Caught, not
        # ignored: an ignored signal stays ignored in the program started here.
        for number in (signal.SIGHUP, signal.SIGINT, signal.SIGQUIT, signal.SIGTERM,
                       signal.SIGUSR1, signal.SIGUSR2, signal.SIGALRM):
            if signal.getsignal(number) != signal.SIG_IGN:
                signal.signal(number, lambda *_: None)
        # Python ignores these two, and the program would inherit that.
        leader = os.posix_spawnp(argv[0], argv, os.environ,
                                 setsigdef=(signal.SIGPIPE, signal.SIGXFSZ))
    except OSError as problem:
        return refuse(directory, problem)
    status = os.waitstatus_to_exitcode(os.waitpid(leader, 0)[1])
    return status if status >= 0 else 128 - status


def owned(records):
    if sys.platform != "darwin":
        return 1
    libc, roots = system_library(), {}
    try:
        for record in records:
            try:
                with open(record) as stream:
                    identity = stream.read().strip()
                pid = int(identity.partition("/")[0])
                if not still_owns(libc, pid, identity):
                    raise OSError(f"{identity} is gone")
                roots[pid] = identity
            except OSError:
                if not os.path.exists(os.path.join(os.path.dirname(record), "closing")):
                    raise
        found = [pid for pid in map(int, sys.stdin.read().split())
                 if pid not in roots and responsible_for(libc, pid) in roots]
        # Once its owner has ended, a process names itself.
        if not all(still_owns(libc, pid, identity) for pid, identity in roots.items()):
            raise OSError("an owner ended during the reading")
    except (OSError, ValueError, AttributeError) as problem:
        print(problem, file=sys.stderr)
        return 1
    for pid in found:
        print(pid)
    return 0


def stray():
    child = subprocess.Popen(["sleep", "30"], start_new_session=True, stdin=subprocess.DEVNULL,
                             stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    print(child.pid)
    return 0


def abandon(directories):
    for directory in directories:
        try:
            with open(os.path.join(directory, "leader")) as stream:
                leader = int(stream.read())
            with open(os.path.join(directory, "owner")) as stream:
                group = int(stream.read().partition("/")[0])
            # A group keeps its number while it has a member.
            if os.getpgid(leader) == group:
                os.killpg(group, signal.SIGKILL)
        except (OSError, ValueError):
            continue
    return 0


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
    libc = system_library()
    buffer = ctypes.create_string_buffer(1 << 20)
    now, seen_self = time.time(), False
    for pid in dict.fromkeys([*all_pids(libc), *known]):
        info, error = info_of(libc, pid, PROC_PIDT_SHORTBSDINFO, ShortInfo)
        full, full_error = info_of(libc, pid, PROC_PIDTBSDINFO, FullInfo)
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
    if argv[:1] == ["own"] and len(argv) > 2:
        return own(argv[1], argv[2:])
    if argv[:1] == ["owner"] and len(argv) > 2:
        return owner(argv[1], argv[2:])
    if argv[:1] == ["owned"]:
        return owned(argv[1:])
    if argv == ["stray"]:
        return stray()
    if argv[:1] == ["abandon"] and len(argv) > 1:
        return abandon(argv[1:])
    if argv == ["table"]:
        return table()
    print(__doc__, file=sys.stderr)
    return 2


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
