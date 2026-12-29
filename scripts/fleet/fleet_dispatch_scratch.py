"""Which entries of the temp dir a running dispatch made.

A session writes wherever it likes under the temp dir, so its scratch cannot be
told by name. Before each launch the dispatcher takes an inventory of the
directory's top-level entries and names it in the dispatch record. What is
there now and was not, or is no longer the same file, appeared while that
dispatch ran and is protected as its scratch. Two sessions running at once each
protect the other's: that errs towards keeping.

An inventory lives under <state>/scratch-inventory, outside the temp dir, for
as long as a dispatch record or a session sidecar names it. A resumed session
keeps the inventory of its first launch.

Verbs (FLEET_STATE_DIR and FLEET_SESSIONS_DIR locate the fleet's state):
  take --root <dir> --now <epoch>
      write an inventory and print its id
  retire
      delete the inventories nothing names
  protected --root <dir>
      NUL-terminated fields: "known", the start of the oldest running dispatch
      (empty with none), then <entry name>, <agent> for each protected entry;
      or "unknown" and the reason, with exit status 3
  aside --root <dir> --path <path> --cutoff <epoch> --to <path>
      move <path> to <to>, or exit 4 with the reason it must stay. The check
      runs again once it is moved, so a record published before the move is
      always seen. Whatever the exit status, what is at <to> afterwards was
      moved: a caller that got anything but 0 undoes that with restore.
  restore --path <path> --to <path>
      move <path> back to <to> in one step that refuses a <to> that exists,
      whoever made it and when; <path> then stays where it is
For the last two, --worktree-of <clone> names the clone <path> is a registered
worktree of, so that its registration follows the move.

Exit status: 0 done, 1 failed, 2 usage, 3 some running dispatch's scratch is
not known (no inventory, an unreadable one, another directory's, or records
that cannot be listed), 4 kept.
"""

import argparse
import ctypes
import errno
import json
import os
import re
import subprocess
import sys
import uuid
from pathlib import Path

from fleet_runtime import atomic_json

ID_RE = re.compile(r"[0-9a-f]{32}")


class Unknown(Exception):
    """A running dispatch whose scratch cannot be told from the rest."""


class Kept(Exception):
    pass


def state_dir():
    return Path(os.environ.get("FLEET_STATE_DIR") or Path.home() / ".fleet" / "state")


def sessions_dir():
    return Path(os.environ.get("FLEET_SESSIONS_DIR") or Path.home() / ".fleet" / "sessions")


def inventory_path(ident):
    return state_dir() / "scratch-inventory" / f"{ident}.json"


def same_root(root):
    return os.path.normcase(os.path.realpath(root))


def identify(path):
    """[inode, birth time or 0], a link not followed."""
    info = os.lstat(path)
    birth = getattr(info, "st_birthtime_ns", None)
    if birth is None:
        birth = int(getattr(info, "st_birthtime", 0) * 10**9)
    return [info.st_ino, birth]


def entries(root):
    """Top-level name -> identity."""
    found = {}
    with os.scandir(root) as rows:
        for row in rows:
            try:
                found[row.name] = identify(row.path)
            except FileNotFoundError:
                continue
    return found


def take(root, now):
    ident = uuid.uuid4().hex
    atomic_json(inventory_path(ident), {"root": same_root(root), "taken": now,
                                        "entries": entries(root)})
    return ident


def read_json(path, what):
    """The object in <path>, None when the file is gone."""
    try:
        data = json.loads(path.read_text())
    except FileNotFoundError:
        return None
    except (OSError, ValueError) as e:
        raise Unknown(f"{what} is unreadable ({type(e).__name__})") from e
    if not isinstance(data, dict):
        raise Unknown(f"{what} is not an object")
    return data


def listed(directory, suffix):
    """The files of <directory> named *<suffix>, none when it does not exist.

    Path.glob also answers "none" for a directory it cannot read.
    """
    try:
        with os.scandir(directory) as rows:
            return sorted(Path(row.path) for row in rows if row.name.endswith(suffix))
    except FileNotFoundError:
        return []
    except OSError as e:
        raise Unknown(f"{directory} is unreadable ({type(e).__name__})") from e


def running(root):
    """(agent, inventory) of each dispatch record."""
    found = []
    for path in listed(state_dir() / "dispatch", ".json"):
        record = read_json(path, f"dispatch record {path.name}")
        if record is None:
            continue
        agent = str(record.get("agent") or path.stem)
        ident = str(record.get("scratch_inventory") or "")
        if not ID_RE.fullmatch(ident):
            raise Unknown(f"the dispatch on {agent} has no scratch inventory")
        what = f"the scratch inventory of the dispatch on {agent}"
        inventory = read_json(inventory_path(ident), what)
        if inventory is None:
            if read_json(path, f"dispatch record {path.name}") is None:
                continue
            raise Unknown(f"{what} is missing")
        if inventory.get("root") != same_root(root):
            raise Unknown(f"{what} is of another directory")
        if (type(inventory.get("taken")) is not int
                or not isinstance(inventory.get("entries"), dict)):
            raise Unknown(f"{what} is malformed")
        found.append((agent, inventory))
    return found


def protection(root):
    """(start of the oldest running dispatch or None, entry name -> agent)."""
    dispatches = running(root)
    if not dispatches:
        return None, {}
    owners = {}
    for name, identity in entries(root).items():
        for agent, inventory in dispatches:
            if inventory["entries"].get(name) != identity:
                owners[name] = agent
                break
    return min(inventory["taken"] for _, inventory in dispatches), owners


def top_level(root, path):
    """The name of <root>'s entry that is <path> or holds it."""
    parent = os.path.join(os.path.realpath(os.path.dirname(path)), os.path.basename(path))
    relative = os.path.relpath(parent, os.path.realpath(root))
    name = relative.split(os.sep)[0]
    if name in (os.curdir, os.pardir):
        raise OSError(f"{path} is not inside {root}")
    return name


def check(root, name, identity, cutoff):
    """Raise Kept when a running dispatch owns anything in entry <name>.

    <identity> is the entry's, passed in because it may be moved by now.
    """
    for agent, inventory in running(root):
        if inventory["entries"].get(name) != identity:
            raise Kept(f"appeared during the running dispatch on {agent}")
        if inventory["taken"] < cutoff:
            raise Kept(f"the running dispatch on {agent} began before this pass's cutoff")


def move(path, target, clone):
    if clone is None:
        os.rename(path, target)
        return
    done = subprocess.run(["git", "-C", clone, "worktree", "move", path, target],
                          capture_output=True, text=True, check=False)
    if done.returncode:
        raise OSError(f"git worktree move: {done.stderr.strip()}")


def rename_new(path, target):
    """Rename, refusing a <target> that exists in the same step.

    os.rename replaces a file or an empty directory on POSIX, so a look before
    it would leave time for one to appear. It never replaces on Windows.
    """
    if os.name == "nt":
        os.rename(path, target)
        return
    libc = ctypes.CDLL(None, use_errno=True)
    source, new = os.fsencode(path), os.fsencode(target)
    if hasattr(libc, "renamex_np"):
        rename_excl = 4
        failed = libc.renamex_np(source, new, ctypes.c_uint(rename_excl))
    elif hasattr(libc, "renameat2"):
        at_fdcwd, rename_noreplace = -100, 1
        failed = libc.renameat2(at_fdcwd, source, at_fdcwd, new, ctypes.c_uint(rename_noreplace))
    else:
        raise OSError(errno.ENOSYS, "this host has no rename that refuses an existing target")
    if failed:
        code = ctypes.get_errno()
        raise OSError(code, os.strerror(code))


def restore(path, target, clone=None):
    try:
        rename_new(path, target)
    except OSError as e:
        raise OSError(f"could not be moved back to {target} ({e.strerror}); "
                      f"its content is at {path}") from e
    if clone is None:
        return
    # `git worktree move` would put it inside a directory that came to exist.
    done = subprocess.run(["git", "-C", clone, "worktree", "repair", target],
                          capture_output=True, text=True, check=False)
    if done.returncode:
        raise OSError(f"{target} is back, but git worktree repair: {done.stderr.strip()}")


def aside(root, path, cutoff, target, clone=None):
    name = top_level(root, path)
    try:
        identity = identify(os.path.join(root, name))
    except FileNotFoundError:
        raise Kept("it is gone") from None
    check(root, name, identity, cutoff)
    move(path, target, clone)
    # Not undone here: a failure to undo it would take the place of the reason.
    check(root, name, identity, cutoff)


def retire():
    named = set()
    for path in listed(state_dir() / "dispatch", ".json"):
        named.add((read_json(path, path.name) or {}).get("scratch_inventory"))
    for path in listed(sessions_dir(), ".session.json"):
        named.add((read_json(path, path.name) or {}).get("scratch_inventory"))
    for path in listed(state_dir() / "scratch-inventory", ".json"):
        if path.stem not in named:
            path.unlink(missing_ok=True)


def write_fields(*fields):
    sys.stdout.buffer.write(b"".join(os.fsencode(f) + b"\0" for f in fields))


def main(argv):
    parser = argparse.ArgumentParser(description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("verb", choices=("take", "retire", "protected", "aside", "restore"))
    parser.add_argument("--root")
    parser.add_argument("--now", type=int)
    parser.add_argument("--path")
    parser.add_argument("--cutoff", type=int)
    parser.add_argument("--to")
    parser.add_argument("--worktree-of")
    args = parser.parse_args(argv)
    needs = {"take": ("root", "now"), "retire": (), "protected": ("root",),
             "aside": ("root", "path", "cutoff", "to"),
             "restore": ("path", "to")}[args.verb]
    for name in needs:
        if getattr(args, name) in (None, ""):
            parser.error(f"{args.verb} needs --{name}")
    try:
        if args.verb == "take":
            print(take(args.root, args.now))
        elif args.verb == "retire":
            retire()
        elif args.verb == "protected":
            try:
                start, owners = protection(args.root)
            except Unknown as e:
                write_fields("unknown", str(e))
                return 3
            write_fields("known", "" if start is None else str(start),
                         *(field for row in owners.items() for field in row))
        elif args.verb == "aside":
            aside(args.root, args.path, args.cutoff, args.to, args.worktree_of)
        else:
            restore(args.path, args.to, args.worktree_of)
    except Unknown as e:
        print(e)
        return 3
    except Kept as e:
        print(e)
        return 4
    except OSError as e:
        print(f"{type(e).__name__}: {e}")
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
