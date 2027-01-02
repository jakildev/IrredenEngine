#!/usr/bin/env python3
"""The part of run_all.sh's process ownership that bash cannot do itself.

    suite_anchor.py lead <program> [argument ...]
    suite_anchor.py marked <name>
    suite_anchor.py table
    suite_anchor.py session <program> [argument ...]
    suite_anchor.py members <group-file>
    suite_anchor.py resample
    suite_anchor.py join <job> <pid> <holder pid>
    suite_anchor.py holds [job ...]
    suite_anchor.py rows <files> [job ...]
    suite_anchor.py settle <files> [job ...]
    suite_anchor.py end <pid,...> <job> [job ...]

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

The last five (native Windows) take Windows pids and named job objects. A
process cannot leave its job, and what it starts is in the job too.
`join` creates <job>, refusing a name that exists, and puts <pid> in it. The
name lasts while <holder pid> runs, for that process is given a handle.
`holds` prints the processes in the jobs, one `pid start` a line. When one of
them has ended since the jobs were listed, it lists them again, for that one can
have started another. This and `rows` and `settle` fail when no list is found
whose processes all still run, or when they cannot tell.
`rows` reads <files>.before, which `holds` printed before MSYS `ps -e` printed
<files>.table. It prints the MSYS pids in the table that are in a job, and writes
a row for each process of a job that MSYS does not know to <files>.native. The
MSYS pids it cannot place go to <files>.unsettled, and what the jobs hold now to
<files>.now. A process that joined a job after <files>.before and has no line in
the table gets a row in <files>.late: the reading cannot say what it is, only
that the jobs are not empty.
`settle` places those from <files>.again, lines `pid windows-pid` that were read
after the last <files>.now had become <files>.before. It writes the same files,
but no native rows, and keeps the late ones that still run.
`end` ends those of the processes that are in one of the jobs.
"""

import contextlib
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


JOB_QUERY = 0x0004
PROCESS_TERMINATE = 0x0001
PROCESS_VM_READ = 0x0010
PROCESS_DUP_HANDLE = 0x0040
PROCESS_SET_QUOTA = 0x0100
PROCESS_QUERY = 0x0400
PROCESS_QUERY_LIMITED = 0x1000
JOB_PROCESS_ID_LIST = 3
DUPLICATE_SAME_ACCESS = 2
SNAPSHOT_PROCESSES = 2
STILL_ACTIVE = 259
ERROR_INVALID_PARAMETER = 87
ERROR_MORE_DATA = 234
ERROR_ALREADY_EXISTS = 183
# Seconds from 1601, where Windows counts from, to 1970.
WINDOWS_EPOCH = 11644473600
# How many pids the first query of a job has room for.
FIRST_ROOM = 256
# How often the jobs are listed until every process in the list can be read and
# still runs, and the seconds between. A process that is ending can refuse for a
# moment, and stays in the list for some milliseconds.
LOOKS = 20
LOOK_INTERVAL = 0.05
MSYS_RUNTIMES = {"msys-2.0.dll", "cygwin1.dll"}


class ProcessEntry(ctypes.Structure):
    # PROCESSENTRY32W
    _fields_ = [("size", ctypes.c_uint32), ("usage", ctypes.c_uint32), ("pid", ctypes.c_uint32),
                ("heap", ctypes.c_size_t), ("module", ctypes.c_uint32),
                ("threads", ctypes.c_uint32), ("parent", ctypes.c_uint32),
                ("priority", ctypes.c_int32), ("flags", ctypes.c_uint32),
                ("program", ctypes.c_wchar * 260)]


def windows():
    """kernel32, with the types that keep a 64-bit handle whole."""
    library = ctypes.WinDLL("kernel32", use_last_error=True)
    handle, number, flag, text = (ctypes.c_void_p, ctypes.c_uint32, ctypes.c_int,
                                  ctypes.c_wchar_p)
    for name, result, *arguments in (
            ("CreateJobObjectW", handle, handle, text),
            ("OpenJobObjectW", handle, number, flag, text),
            ("AssignProcessToJobObject", flag, handle, handle),
            ("IsProcessInJob", flag, handle, handle, handle),
            ("QueryInformationJobObject", flag, handle, flag, handle, number, handle),
            ("GetCurrentProcess", handle),
            ("OpenProcess", handle, number, flag, number),
            ("TerminateProcess", flag, handle, number),
            ("GetExitCodeProcess", flag, handle, handle),
            ("GetProcessTimes", flag, handle, handle, handle, handle, handle),
            ("QueryFullProcessImageNameW", flag, handle, number, text, handle),
            ("K32EnumProcessModules", flag, handle, handle, number, handle),
            ("K32GetModuleBaseNameW", number, handle, handle, text, number),
            ("DuplicateHandle", flag, handle, handle, handle, handle, number, flag, number),
            ("CreateToolhelp32Snapshot", handle, number, number),
            ("Process32FirstW", flag, handle, handle),
            ("Process32NextW", flag, handle, handle),
            ("CloseHandle", flag, handle)):
        function = getattr(library, name)
        function.restype, function.argtypes = result, arguments
    return library


@contextlib.contextmanager
def closing(library, handle):
    try:
        yield handle
    finally:
        if handle:
            library.CloseHandle(handle)


def process(library, access, pid):
    return closing(library, library.OpenProcess(access, False, pid))


def job_named(library, name):
    job = library.OpenJobObjectW(JOB_QUERY, False, name)
    if not job:
        raise ctypes.WinError(ctypes.get_last_error())
    return closing(library, job)


def join(name, pid, holder):
    library = windows()

    def refuse(step):
        print(f"cannot {step} job object {name}: {ctypes.WinError(ctypes.get_last_error())}",
              file=sys.stderr)
        return 1

    with closing(library, library.CreateJobObjectW(None, name)) as job:
        if not job or ctypes.get_last_error() == ERROR_ALREADY_EXISTS:
            return refuse("create")
        with process(library, PROCESS_DUP_HANDLE, holder) as keeper:
            kept = ctypes.c_void_p()
            if not keeper or not library.DuplicateHandle(
                    library.GetCurrentProcess(), job, keeper, ctypes.byref(kept), 0, False,
                    DUPLICATE_SAME_ACCESS):
                return refuse("hand over")
        with process(library, PROCESS_SET_QUOTA | PROCESS_TERMINATE, pid) as joining:
            if not joining or not library.AssignProcessToJobObject(job, joining):
                return refuse("join")
    return 0


def pids_in(library, job):
    room = FIRST_ROOM
    while True:
        # Two 32-bit counts, of the processes in the job and of those listed.
        buffer = (ctypes.c_size_t * (1 + room))()
        if library.QueryInformationJobObject(job, JOB_PROCESS_ID_LIST, buffer,
                                             ctypes.sizeof(buffer), None):
            listed = ctypes.cast(buffer, ctypes.POINTER(ctypes.c_uint32))[1]
            return buffer[1:1 + listed]
        if ctypes.get_last_error() != ERROR_MORE_DATA:
            raise ctypes.WinError(ctypes.get_last_error())
        room *= 2


def started(library, pid):
    """When process pid started, in Windows' 100 ns, or None when it has ended.

    Raises OSError when neither can be read.
    """
    with process(library, PROCESS_QUERY_LIMITED, pid) as handle:
        code, times = ctypes.c_uint32(), [ctypes.c_uint64() for _ in range(4)]
        if not handle and ctypes.get_last_error() == ERROR_INVALID_PARAMETER:
            return None
        if handle and library.GetExitCodeProcess(handle, ctypes.byref(code)):
            if code.value != STILL_ACTIVE:
                return None
            if library.GetProcessTimes(handle, *map(ctypes.byref, times)):
                return times[0].value
        raise ctypes.WinError(ctypes.get_last_error())


def held(library, names):
    """{pid: start} of the running processes in the jobs, without this one.

    An MSYS process that became a native program stays, under its old Windows
    pid, to wait for that program. This one has such a parent, also left out.
    """
    for look in range(LOOKS):
        if look:
            time.sleep(LOOK_INTERVAL)
        pids = set()
        for name in names:
            with job_named(library, name) as job:
                pids.update(pids_in(library, job))
        try:
            starts = {pid: started(library, pid) for pid in pids - {os.getpid(), os.getppid()}}
        except OSError as error:
            failure = error
            continue
        if None not in starts.values():
            return starts
        # What it started after the jobs were listed is not in this list.
        failure = OSError("a process in the jobs ended during every look at them")
    raise failure


def write_held(processes, stream):
    for pid, start in processes.items():
        print(pid, start, file=stream)


def read_held(files):
    with open(f"{files}.before") as stream:
        return {int(pid): int(start) for pid, start in map(str.split, stream)}


def holds(names):
    write_held(held(windows(), names), sys.stdout)
    return 0


def place(pairs, files, before, now):
    """Prints the MSYS pids that are certainly in a job.

    Returns the processes of now that neither before nor pairs account for.

    pairs are (MSYS pid, Windows pid), read after before and ahead of now.
    Windows gives a pid to another process, but not while the first one runs: a
    pid with one start time on both sides was that process in between too. On one
    side only, the MSYS process can be a stranger that got the number, or one of
    the suite's that became another program.
    """
    certain = {pid for pid, image in pairs if image in now and before.get(image) == now[image]}
    touched = {pid for pid, image in pairs if image in before or image in now}
    for pid in sorted(certain):
        print(pid)
    with open(f"{files}.unsettled", "w", newline="\n") as stream:
        for pid in sorted(touched - certain):
            print(pid, file=stream)
    with open(f"{files}.now", "w", newline="\n") as stream:
        write_held(now, stream)
    images = {image for _, image in pairs}
    return {pid: start for pid, start in now.items()
            if before.get(pid) != start and pid not in images}


def settle(files, names):
    library = windows()
    before, now = read_held(files), held(library, names)
    with open(f"{files}.again") as stream:
        late = place([tuple(map(int, line.split())) for line in stream], files, before, now)
    with open(f"{files}.late") as stream:
        for line in stream:
            pid, start = map(int, line.split("\t")[1].lstrip("w").split("/"))
            if now.get(pid) == start:
                late[pid] = start
    write_rows(library, late, parents(library) if late else {}, f"{files}.late")
    return 0


def parents(library):
    found, entry = {}, ProcessEntry(size=ctypes.sizeof(ProcessEntry))
    with closing(library, library.CreateToolhelp32Snapshot(SNAPSHOT_PROCESSES, 0)) as snapshot:
        more = library.Process32FirstW(snapshot, ctypes.byref(entry))
        while more:
            found[entry.pid] = entry.parent
            more = library.Process32NextW(snapshot, ctypes.byref(entry))
    return found


def runs_msys(library, pid):
    with process(library, PROCESS_QUERY | PROCESS_VM_READ, pid) as handle:
        modules, needed = (ctypes.c_void_p * 256)(), ctypes.c_uint32()
        if not handle or not library.K32EnumProcessModules(
                handle, modules, ctypes.sizeof(modules), ctypes.byref(needed)):
            return False
        name = ctypes.create_unicode_buffer(260)
        return any(library.K32GetModuleBaseNameW(handle, module, name, len(name))
                   and name.value.lower() in MSYS_RUNTIMES
                   for module in modules if module)


def program_of(library, pid):
    with process(library, PROCESS_QUERY_LIMITED, pid) as handle:
        path, size = ctypes.create_unicode_buffer(32768), ctypes.c_uint32(32768)
        if not handle or not library.QueryFullProcessImageNameW(handle, 0, path,
                                                                ctypes.byref(size)):
            return "(program unknown)"
        return "".join(letter if " " <= letter <= "~" else "?" for letter in path.value)


def write_rows(library, processes, parent_of, path):
    with open(path, "w", newline="\n") as stream:
        for pid, start in sorted(processes.items(), key=lambda item: item[1]):
            age = elapsed(time.time() + WINDOWS_EPOCH - start / 10**7)
            print(f"w{pid}\tw{pid}/{start}\t{pid:7} {parent_of.get(pid, 0):7} {age:>11}  "
                  f"{program_of(library, pid)} (Windows pids)", file=stream)


def rows(files, names):
    library = windows()
    before, now = read_held(files), held(library, names)
    pairs = []
    with open(f"{files}.table", errors="replace") as stream:
        for line in stream:
            # A state letter can come before the pid.
            fields = line.lstrip("SIO ").split(None, 4)
            if len(fields) < 4 or not (fields[0].isdigit() and fields[3].isdigit()):
                continue
            pairs.append((int(fields[0]), int(fields[3])))
    late = place(pairs, files, before, now)
    known = {image for _, image in pairs}
    # In the job on both sides of the table: had MSYS known it, it had a row.
    native = {pid: start for pid, start in now.items()
              if before.get(pid) == start and pid not in known}
    parent_of = parents(library) if native or late else {}
    # The row of an MSYS process that waits for the program it became has the
    # Windows pid of the program.
    waiting = {parent_of.get(pid) for pid in known}
    native = {pid: start for pid, start in native.items()
              if not (pid in waiting and runs_msys(library, pid))}
    write_rows(library, native, parent_of, f"{files}.native")
    write_rows(library, late, parent_of, f"{files}.late")
    return 0


def end(pids, names):
    library = windows()
    with contextlib.ExitStack() as stack:
        jobs = [stack.enter_context(job_named(library, name)) for name in names]
        for pid in pids:
            with process(library, PROCESS_TERMINATE | PROCESS_QUERY_LIMITED, pid) as handle:
                inside = ctypes.c_int()
                # A pid can pass to another process while this handle cannot.
                if handle and any(library.IsProcessInJob(handle, job, ctypes.byref(inside))
                                  and inside.value for job in jobs):
                    library.TerminateProcess(handle, 1)
    return 0


def job_command(argv):
    # Bash and awk read these lines, and would keep a carriage return.
    sys.stdout.reconfigure(newline="\n")
    if argv[:1] == ["join"] and len(argv) == 4:
        return join(argv[1], int(argv[2]), int(argv[3]))
    if argv[:1] == ["holds"]:
        return holds(argv[1:])
    if argv[:1] == ["rows"] and len(argv) >= 2:
        return rows(argv[1], argv[2:])
    if argv[:1] == ["settle"] and len(argv) >= 2:
        return settle(argv[1], argv[2:])
    if argv[:1] == ["end"] and len(argv) >= 3:
        return end([int(pid) for pid in argv[1].split(",")], argv[2:])
    return None


def main(argv):
    if sys.platform == "win32":
        status = job_command(argv)
        if status is not None:
            return status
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
