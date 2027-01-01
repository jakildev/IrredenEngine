"""One writer per Makefile tree, including surviving children of a killed launcher."""

import os
import re
import subprocess
import sys
import time
from pathlib import Path


def lock_tree(path, timeout):
    deadline = time.monotonic() + timeout
    waiting = False

    def wait():
        nonlocal waiting
        if not waiting:
            print(f"ir-build: waiting for another build of {path.parent}", file=sys.stderr)
            waiting = True
        if time.monotonic() >= deadline:
            raise TimeoutError(f"timed out waiting for {path.parent}")
        time.sleep(0.1)

    if os.name != "nt":
        import fcntl

        lock = path.open("a+b")
        while True:
            try:
                fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
                return lock
            except BlockingIOError:
                wait()

    import ctypes
    import msvcrt
    from ctypes import wintypes

    # A zero share mask lasts until the last duplicate handle closes. A
    # byte-range lock would die with the acquiring process.
    create = ctypes.WinDLL("kernel32", use_last_error=True).CreateFileW
    create.argtypes = (wintypes.LPCWSTR, wintypes.DWORD, wintypes.DWORD, wintypes.LPVOID,
                       wintypes.DWORD, wintypes.DWORD, wintypes.HANDLE)
    create.restype = wintypes.HANDLE
    while True:
        handle = create(str(path), 0xC0000000, 0, None, 4, 0x80, None)
        if handle != wintypes.HANDLE(-1).value:
            return os.fdopen(msvcrt.open_osfhandle(handle, os.O_RDONLY), "rb")
        error = ctypes.get_last_error()
        if error != 32:  # ERROR_SHARING_VIOLATION
            raise ctypes.WinError(error)
        wait()


def walk_error(error):
    raise error


def recover(root):
    for directory, _, files in os.walk(root, onerror=walk_error):
        target = Path(directory)
        if target.parent.name != "CMakeFiles" or target.suffix != ".dir":
            continue
        lua = target.name == "luajit_build.dir"
        name = "cmake_clean.cmake" if lua else "cmake_clean_target.cmake"
        if name not in files:
            continue
        metadata = target / name
        if metadata.is_symlink():
            raise ValueError(f"symlinked output list: {metadata}")
        contents = metadata.read_text(encoding="utf-8")
        block = re.match(r'\s*file\(REMOVE_RECURSE((?:\s+"[^"]*")+)\s*\)', contents)
        if not block:
            raise ValueError(f"unrecognized output list: {metadata}")
        for entry in re.findall(r'"([^"]*)"', block[1]):
            output = target.parent.parent / entry
            if output.suffix != ".a" or (lua and output.name != "libluajit.a"):
                continue
            if output.is_symlink():
                raise ValueError(f"unsafe archive path: {output}")
            if not output.resolve().is_relative_to(root):
                if lua:
                    print(f"ir-build: skipping external LuaJIT archive: {output}", file=sys.stderr)
                    continue
                raise ValueError(f"unsafe archive path: {output}")
            output.unlink(missing_ok=True)


def main():
    root = Path(sys.argv[1]).resolve()
    if len(sys.argv) == 2:
        recover(root)
        return 0

    root.mkdir(parents=True, exist_ok=True)
    with lock_tree(root / ".ir-build.lock", int(sys.argv[2])) as lock:
        marker = root / ".ir-build.in-progress"
        if marker.exists():
            recover(root)
        marker.touch()
        # MSYS passes standard handles through to native children. On Unix
        # the open file description carrying flock can use a separate fd.
        inherit = {"stdin": lock} if os.name == "nt" else {"pass_fds": (lock.fileno(),)}
        rc = subprocess.call(sys.argv[3:], **inherit)
        if rc == 0:
            marker.unlink()
        return rc if rc >= 0 else 128 - rc


if __name__ == "__main__":
    try:
        sys.exit(main())
    except (OSError, ValueError) as error:
        sys.exit(f"ir-build: {error}")
