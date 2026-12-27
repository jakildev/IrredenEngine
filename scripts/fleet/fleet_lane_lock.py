"""Locks the kernel keeps: one holder at a time, free again when it exits or dies."""

import os
import shutil
import time

if os.name == "nt":
    import msvcrt
else:
    import fcntl


def _try_lock(handle):
    try:
        if os.name == "nt":
            handle.seek(0)
            msvcrt.locking(handle.fileno(), msvcrt.LK_NBLCK, 1)
        else:
            fcntl.flock(handle.fileno(), fcntl.LOCK_EX | fcntl.LOCK_NB)
    except OSError:
        return False
    return True


def _unlock(handle):
    if os.name == "nt":
        handle.seek(0)
        msvcrt.locking(handle.fileno(), msvcrt.LK_UNLCK, 1)
    else:
        fcntl.flock(handle.fileno(), fcntl.LOCK_UN)


class FileLock:
    """An exclusive lock on the file at `path`. The file is never removed: a
    caller that made a new one would lock beside the holder of the old one."""

    def __init__(self, path):
        self.path = path
        self._handle = None

    def acquire(self):
        """Take the lock without waiting. False when another caller has it."""
        self.path.parent.mkdir(parents=True, exist_ok=True)
        handle = self.path.open("a+b", buffering=0)
        try:
            if self.path.stat().st_size == 0:
                handle.write(b"\0")
            if _try_lock(handle):
                self._handle, handle = handle, None
                return True
        finally:
            if handle is not None:
                handle.close()
        return False

    def release(self):
        if self._handle is not None:
            _unlock(self._handle)
            self._handle.close()
            self._handle = None


# A directory holder writes its pid just after it makes the directory.
DIRECTORY_SETTLE_SECONDS = 60
# Windows has no signal-free pid probe here, so the directory's age decides.
DIRECTORY_WINDOWS_SECONDS = 3600


def _directory_held(folder):
    """Whether a live process holds the lane through `folder`. A lane process
    that was started from an image without the kernel lock holds it that way,
    and can outlive the image that starts the next one."""
    try:
        age = time.time() - folder.stat().st_mtime
    except OSError:
        return False
    if os.name == "nt":
        return age < DIRECTORY_WINDOWS_SECONDS
    try:
        os.kill(int((folder / "pid").read_text().strip()), 0)
    except PermissionError:
        return True
    except ProcessLookupError:
        return False
    except (OSError, ValueError):
        return age < DIRECTORY_SETTLE_SECONDS
    return True


class LaneLock:
    """The lock every user of the merge lane's reading clone holds. `held` is
    False when another process has it, by the file or by the directory
    `<path>.d`."""

    def __init__(self, path):
        self._lock = FileLock(path)
        self._directory = path.with_name(path.name + ".d")
        self.held = False

    def __enter__(self):
        self.held = self._lock.acquire()
        if self.held and _directory_held(self._directory):
            self._lock.release()
            self.held = False
        if self.held:
            shutil.rmtree(self._directory, ignore_errors=True)
        return self

    def __exit__(self, *exc):
        self._lock.release()
        self.held = False
