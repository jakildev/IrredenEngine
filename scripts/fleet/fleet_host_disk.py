"""Free space on the volume of the clones and on the one of the fleet's temp dir.

`report` serves fleet-health, `gate` the dispatcher and fleet-gate-status, and
`temp-root` names the directory every other reader of the temp dir must use.
`test-temp-root` prints "<id> <directory>" for a run that must not touch the
live one: the id says which directory was checked, whatever has its name later.

FLEET_DISK_MIN_GIB is the floor in GiB (default 32); 0 disables the hold.
FLEET_ENGINE_ROOT names the main clone (default ~/src/IrredenEngine).
The next two are for tests, and every tool takes them from the environment
alone, whatever fleet-up.conf says:
FLEET_DISK_TEMP_ROOT names the temp dir in place of the shell's /tmp.
FLEET_DISK_READINGS_FILE replaces the volumes' readings in tests: a JSON file
{"clones": [free, total], "temp": null}, in bytes, null for an unreadable one.
"""

import json
import math
import os
import shutil
import subprocess
import sys
from pathlib import Path

GIB = 1 << 30
DEFAULT_FLOOR_GIB = 32


def physical(named):
    """The real directory the fleet's shell calls <named>.

    Under MSYS a native python finds neither /tmp, which is <msys root>/tmp,
    nor /c/...; cygpath knows both.
    """
    cygpath = shutil.which("cygpath")
    if cygpath:
        done = subprocess.run([cygpath, "-am", named], capture_output=True, text=True,
                              timeout=20, check=True)
        named = done.stdout.strip()
    return Path(os.path.realpath(named)).as_posix()


def temp_root():
    return physical(os.environ.get("FLEET_DISK_TEMP_ROOT") or "/tmp")


def directory_id(info):
    """Which directory an os.stat result is of, whatever its name."""
    return f"{info.st_dev}:{info.st_ino}"


def test_temp_root():
    """(id, path) of the temp dir of a test or diagnostic run.

    ValueError for the live one.
    """
    named = os.environ.get("FLEET_DISK_TEMP_ROOT")
    if not named:
        raise ValueError("FLEET_DISK_TEMP_ROOT must name a temp dir, in the environment")
    root = physical(named)
    info = os.stat(root)
    # The same directory can have two real paths: another case, or a mount.
    if os.path.samestat(info, os.stat(physical("/tmp"))):
        raise ValueError(f"FLEET_DISK_TEMP_ROOT names the live temp dir: {named}")
    return directory_id(info), root


def clones_root(named):
    return physical(named or str(Path.home() / "src" / "IrredenEngine"))


def settings():
    """(floor in GiB, the main clone's root) as set, for a reader that has
    sourced fleet-up.conf or takes the environment alone."""
    return os.environ.get("FLEET_DISK_MIN_GIB"), os.environ.get("FLEET_ENGINE_ROOT")


def conf_settings(conf):
    """`settings` for a reader that has not sourced <conf>.

    fleet-dispatcher's precedence: the conf wins for the floor, the environment
    for the root. Bash reads the conf, so a value means what it means there.
    """
    floor, root = settings()
    if not Path(conf).is_file():
        return floor, root
    done = subprocess.run(
        [shutil.which("bash") or "bash", "-c",
         'source "$1" >/dev/null; '
         'printf "%s\\0%s" "${FLEET_DISK_MIN_GIB:-}" "${FLEET_ENGINE_ROOT:-}"', "bash", str(conf)],
        capture_output=True, text=True, timeout=20, check=True)
    floor, conf_root = done.stdout.split("\0")
    return floor, root or conf_root


def floor_bytes(text):
    gib = float(text) if text else DEFAULT_FLOOR_GIB
    if not math.isfinite(gib) or gib < 0:
        raise ValueError(text)
    return int(gib * GIB)


def usage(name, path):
    """(free bytes available to this user, used bytes, total bytes)."""
    pinned = os.environ.get("FLEET_DISK_READINGS_FILE")
    if pinned:
        reading = json.loads(Path(pinned).read_text())[name]
        if reading is None:
            raise OSError("no reading")
        free, total = reading
        return free, total - free, total
    volume = shutil.disk_usage(path)
    return volume.free, volume.used, volume.total


def report(read_settings=settings):
    """One row per volume; a row that could not be read carries `error`."""
    rows = {}
    floor_text = root = unread = None
    try:
        floor_text, root = read_settings()
    except (OSError, ValueError, subprocess.SubprocessError) as e:
        unread = f"cannot read the settings: {type(e).__name__}: {e}"
    for name, locate in (("clones", lambda: clones_root(root)), ("temp", temp_root)):
        row = {"path": None, "free_bytes": None, "total_bytes": None,
               "used_percent": None, "floor_bytes": None, "error": None}
        rows[name] = row
        if unread:
            row["error"] = unread
            continue
        try:
            row["floor_bytes"] = floor_bytes(floor_text)
        except ValueError:
            row["error"] = f"FLEET_DISK_MIN_GIB is not a number of GiB: {floor_text!r}"
            continue
        try:
            row["path"] = locate()
            free, used, total = usage(name, row["path"])
            row.update(free_bytes=free, total_bytes=total,
                       used_percent=round(100 * used / total, 1))
        except (OSError, ValueError, ArithmeticError, LookupError,
                subprocess.SubprocessError) as e:
            row["error"] = f"cannot read the volume: {type(e).__name__}: {e}"
    return rows


def shortfalls(rows):
    """Why launches are held: one line per volume under the floor or unreadable."""
    lines = []
    for name, row in rows.items():
        if row["floor_bytes"] == 0:
            continue
        where = f"{name} volume" + (f" ({row['path']})" if row["path"] else "")
        if row["error"]:
            lines.append(f"{where}: {row['error']}")
        elif row["free_bytes"] < row["floor_bytes"]:
            lines.append(f"{where} has {row['free_bytes'] / GIB:.2f} GiB free, "
                         f"floor {row['floor_bytes'] / GIB:g} GiB")
    return [" ".join(line.split()) for line in lines]


def describe(rows):
    parts = []
    for name, row in rows.items():
        if row["error"]:
            parts.append(f"{name} unreadable")
        else:
            parts.append(f"{name} {row['free_bytes'] / GIB:.1f} GiB free "
                         f"({row['used_percent']:.0f}% used)")
    floors = {row["floor_bytes"] for row in rows.values() if row["floor_bytes"] is not None}
    floor = ", ".join(f"{f / GIB:g} GiB" if f else "off" for f in floors) or "invalid"
    return f"Disk: {'; '.join(parts)}; launch floor {floor}"


if __name__ == "__main__":
    if sys.argv[1:] == ["gate"]:
        causes = shortfalls(report())
        print("closed:" + "; ".join(causes) if causes else "open")
    elif sys.argv[1:] == ["temp-root"]:
        print(temp_root())
    elif sys.argv[1:] == ["test-temp-root"]:
        try:
            print(*test_temp_root())
        except (OSError, ValueError, subprocess.SubprocessError) as e:
            sys.exit(str(e))
    else:
        sys.exit("usage: fleet_host_disk.py gate|temp-root|test-temp-root")
