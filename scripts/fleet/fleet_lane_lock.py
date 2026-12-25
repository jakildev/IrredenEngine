"""The state-dir lock every user of the merge lane's reading clone holds."""

import os
import shutil


def pid_alive(pid):
    try:
        os.kill(int(pid), 0)
    except (OSError, ValueError):
        return False
    return True


class LaneLock:
    """A pid-stamped lock directory. `held` is False when a live process has
    it; a dead holder's directory is taken over."""

    def __init__(self, path):
        self.path = path
        self.held = False

    def __enter__(self):
        self.path.parent.mkdir(parents=True, exist_ok=True)
        try:
            self.path.mkdir()
        except FileExistsError:
            holder = ""
            try:
                holder = (self.path / "pid").read_text().strip()
            except OSError:
                pass
            if holder and pid_alive(holder):
                return self
            shutil.rmtree(self.path, ignore_errors=True)
            try:
                self.path.mkdir()
            except FileExistsError:
                return self
        (self.path / "pid").write_text(f"{os.getpid()}\n")
        self.held = True
        return self

    def __exit__(self, *exc):
        if self.held:
            shutil.rmtree(self.path, ignore_errors=True)
