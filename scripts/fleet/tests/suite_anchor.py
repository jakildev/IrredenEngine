#!/usr/bin/env python3
"""The part of run_all.sh's process ownership that bash cannot do itself.

    suite_anchor.py lead <program> [argument ...]
    suite_anchor.py marked <name>

`lead` (Linux) replaces itself with <program>, which keeps this pid and is a
child subreaper: a process below it whose parent has ended becomes its child.

`marked` (macOS) reads pids on stdin and prints those that run in a sandbox
refusing them the mach service <name>. Every process inherits its sandbox for
life, so a name made up for one suite marks whatever that suite started.
"""

import ctypes
import os
import signal
import sys

PR_SET_CHILD_SUBREAPER = 36
SANDBOX_FILTER_GLOBAL_NAME = 2
SANDBOX_CHECK_NO_REPORT = 0x40000000


def lead(argv):
    if not sys.platform.startswith("linux"):
        return 1
    if ctypes.CDLL(None).prctl(PR_SET_CHILD_SUBREAPER, 1, 0, 0, 0):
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


def main(argv):
    if argv[:1] == ["lead"] and len(argv) > 1:
        return lead(argv[1:])
    if argv[:1] == ["marked"] and len(argv) == 2:
        return marked(argv[1])
    print(__doc__, file=sys.stderr)
    return 2


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
