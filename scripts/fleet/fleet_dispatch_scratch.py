"""Which entries of the temp dir a dispatch made that runs or can be resumed.

A session writes wherever it likes under the temp dir, so its scratch cannot be
told by name. Before each launch the dispatcher takes an inventory of the
directory's top-level entries and names it in the dispatch record. What is
there now and was not, or is no longer the same file, appeared since that launch
and is protected as its scratch. Two sessions running at once each protect the
other's: that errs towards keeping.

An inventory is a file under <state>/scratch-inventory, outside the temp dir, and
protects for as long as it exists, whatever names it. A resumed session keeps the
inventory of its first launch, which exists for as long as the session can be
resumed, so a record published at any moment of a cleanup changes nothing the
cleanup goes by. Only `retire` ends the protection, of an inventory nothing names.
A session interrupted for more than RESUME_SECONDS since its last launch gives up
both at once: its sidecar goes first, so no session comes back to scratch that
lost its inventory. Only its sidecar tells when that launch was. A resume is
written there by the process that starts its agent, as the last step before, and
taken back when the agent cannot be started. So one that falls through renews
nothing, and a lost inventory takes no launch time with it.
The dispatcher runs `retire` in the process that also publishes the records, so
that never falls between a resume's look at its sidecar and its record. `retire`
runs only when there is something to clean up after, so the dispatcher also runs
`expire` for a pane before it reads that pane's sidecar.

Verbs (FLEET_STATE_DIR and FLEET_SESSIONS_DIR locate the fleet's state):
  take --root <dir> --now <epoch>
      write an inventory and print its id
  readable --id <id>
      fail when inventory <id> cannot be read
  start --agent <pane's worktree name> --now <epoch> -- <command> [<argument>...]
      note in the sidecar of that pane that its session is launched again, and
      become <command>, its agent. Exit 75 when that cannot be written, and 126 or
      127, as a shell does, when <command> cannot be started; the sidecar then
      gives the time of the launch before
  expire --agent <pane's worktree name> --now <epoch>
      for a pane with no dispatch: end its interrupted session if that can no
      longer be resumed, and print a line that names it; fail when it cannot be
      read or ended
  retire --now <epoch> [--keep-sessions]
      delete the inventories whose protection has ended, and print a line for
      each interrupted session that can no longer be resumed; fail when one
      cannot be ended. --keep-sessions ends none, so their inventories stay too
  protected --root <dir> [--root-id <id>]
      NUL-terminated fields: "known", the id of <dir>, the time of the oldest
      inventory (empty with none), then <entry name>, <what it appeared during>
      for each protected entry; or "unknown" and the reason, with exit status 3
  held --root <dir> --root-id <id>
      nothing, or exit 3 with the reason when <dir> is another directory by now
      or cannot be listed
  aside --root <dir> --root-id <id> --path <path> --cutoff <epoch> --to <path>
        --stamp <file>
      move <path> to <to>, or exit 4 with the reason it must stay. The check
      runs again once it is moved, so a record published before the move is
      always seen. The move hides a change time, so <path> itself is compared
      across it, a file's content included, and watched for writes (not on
      Windows). <file>, which exists, gets the change time of <to> as its
      modification time: after exit 0, <to> itself was written to since this
      verb looked if and only if `find <to> -cnewer <file>` names it. Whatever
      the exit status, what is at <to> afterwards was moved: a caller that got
      anything but 0 undoes that with restore. <to> must be in a dir made in
      <root> for this pass, so that the move fails in any other directory that
      takes the name <root>.
  restore --path <path> --to <path>
      move <path> back to <to> in one step that refuses a <to> that exists,
      whoever made it and when; <path> then stays where it is
For the last two, --worktree-of <clone> names the clone <path> is a registered
worktree of, so that its registration follows the move. --root-id is the id a
caller got for <dir> earlier (fleet_host_disk.directory_id).

Exit status: 0 done, 1 failed, 2 usage, 3 the scratch of some dispatch that runs
or can be resumed is not known (no inventory, an unreadable one, another
directory's, or records or sidecars that cannot be read) or <dir> is not the
directory <id> names, 4 kept.
"""

import argparse
import contextlib
import ctypes
import errno
import hashlib
import json
import os
import re
import select
import shutil
import signal
import stat
import struct
import subprocess
import sys
import time
import uuid
from pathlib import Path
from typing import NamedTuple

from fleet_host_disk import directory_id
from fleet_runtime import atomic_json

ID_RE = re.compile(r"[0-9a-f]{32}")
SIDECAR_SUFFIX = ".session.json"

# How long after its last launch an interrupted session can be resumed and keeps
# its scratch: it may wait out the longest usage window, a week. A sidecar whose
# pane never launches again would otherwise protect every later entry for good.
RESUME_SECONDS = 8 * 86400

# Exit status of a resume that was not started because it could not be dated.
# keep in sync with fleet-dispatch-wrap
RESUME_UNRECORDED = 75


class Unknown(Exception):
    """What the dispatches own in the temp dir cannot be told."""


class Kept(Exception):
    pass


def state_dir():
    return Path(os.environ.get("FLEET_STATE_DIR") or Path.home() / ".fleet" / "state")


def sessions_dir():
    return Path(os.environ.get("FLEET_SESSIONS_DIR") or Path.home() / ".fleet" / "sessions")


def inventory_dir():
    return state_dir() / "scratch-inventory"


def inventory_path(ident):
    return inventory_dir() / f"{ident}.json"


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


def readable(ident):
    path = inventory_path(ident)
    if read_json(path, path.name) is None:
        raise Unknown(f"{path.name} is missing")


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


class Holder(NamedTuple):
    """A dispatch record, or a sidecar a session can be resumed from."""
    ident: str  # of the inventory it names, "" without a valid one
    who: str
    path: Path
    data: dict
    running: bool


def holder_of(who, path, data, running):
    ident = str(data.get("scratch_inventory"))
    return Holder(ident if ID_RE.fullmatch(ident) else "", who, path, data, running)


def interrupted(path):
    """The Holder of sidecar <path>, None when no session can be resumed from it."""
    sidecar = read_json(path, f"session sidecar {path.name}")
    if sidecar is None or not sidecar.get("session_id"):
        return None
    pane = path.name.removesuffix(SIDECAR_SUFFIX)
    return holder_of(f"the interrupted session on {pane}", path, sidecar, False)


def holders():
    found = []
    for path in listed(state_dir() / "dispatch", ".json"):
        record = read_json(path, f"dispatch record {path.name}")
        if record is not None:
            found.append(holder_of(f"the running dispatch on {record.get('agent') or path.stem}",
                                   path, record, True))
    sessions = [interrupted(path) for path in listed(sessions_dir(), SIDECAR_SUFFIX)]
    return found + [holder for holder in sessions if holder]


def inventories(root):
    """(whose, inventory) of each inventory there is.

    What names them is read first: an inventory exists before its record does.
    """
    named = {}
    for holder in holders():
        if not holder.ident:
            raise Unknown(f"{holder.who} has no scratch inventory")
        named.setdefault(holder.ident, holder)
    found = []
    for path in listed(inventory_dir(), ".json"):
        holder = named.get(path.stem)
        who = holder.who if holder else "a dispatch that is starting or has ended"
        what = f"the scratch inventory of {who}"
        inventory = read_json(path, what)
        if inventory is None:
            continue
        named.pop(path.stem, None)
        if inventory.get("root") != same_root(root):
            raise Unknown(f"{what} is of another directory")
        if (type(inventory.get("taken")) is not int
                or not isinstance(inventory.get("entries"), dict)):
            raise Unknown(f"{what} is malformed")
        found.append((who, inventory))
    for holder in named.values():
        # Both may have gone since the holders were read.
        if read_json(holder.path, holder.path.name) is not None:
            raise Unknown(f"the scratch inventory of {holder.who} is missing")
    return found


def protection(root):
    """(time of the oldest inventory or None, entry name -> whose)."""
    found = inventories(root)
    if not found:
        return None, {}
    owners = {}
    for name, identity in entries(root).items():
        for who, inventory in found:
            if inventory["entries"].get(name) != identity:
                owners[name] = who
                break
    return min(inventory["taken"] for _, inventory in found), owners


def top_level(root, path):
    """The name of <root>'s entry that is <path> or holds it."""
    parent = os.path.join(os.path.realpath(os.path.dirname(path)), os.path.basename(path))
    relative = os.path.relpath(parent, os.path.realpath(root))
    name = relative.split(os.sep)[0]
    if name in (os.curdir, os.pardir):
        raise OSError(f"{path} is not inside {root}")
    return name


def check(root, name, identity, cutoff):
    """Raise Kept when an inventory protects anything in entry <name>.

    <identity> is the entry's, passed in because it may be moved by now.
    """
    for who, inventory in inventories(root):
        if inventory["entries"].get(name) != identity:
            raise Kept(f"appeared during {who}")
        if inventory["taken"] < cutoff:
            raise Kept(f"{who} began before this pass's cutoff")


def held_root(root, expected):
    """The id of <root>; Unknown when it is not the <expected> one or cannot be
    listed, because a shell glob silently finds nothing in such a directory."""
    try:
        with os.scandir(root):
            found = directory_id(os.stat(root))
    except OSError as e:
        raise Unknown(f"{root} cannot be read ({type(e).__name__})") from e
    if expected and found != expected:
        raise Unknown(f"{root} is not the directory this pass was started on")
    return found


def lasting(path):
    """What a rename of <path> leaves alone and a write to it does not.

    A write can restore the size and the modification time, so a file's content
    counts too. What is inside a directory keeps its own change time.
    """
    info = os.lstat(path)
    content = None
    if stat.S_ISREG(info.st_mode):
        digest = hashlib.sha256()
        with open(path, "rb") as f:
            while block := f.read(1 << 20):
                digest.update(block)
        content = digest.hexdigest()
    elif stat.S_ISDIR(info.st_mode):
        content = sorted(os.listdir(path))
    return (identify(path), info.st_mode, info.st_uid, info.st_gid, info.st_nlink,
            info.st_size, info.st_mtime_ns, content)


def watch(path):
    """A call that tells whether <path> itself was written to since.

    The kernel reports every kind of write, one to an extended attribute or an
    access list included, and follows the item through a rename, which is none.
    It does not report a write through a memory map, nor, for a directory on
    Linux, a change of what is in it: `lasting` covers both. The answer is always
    False on a host without such a report. The descriptors stay open until this
    process ends.
    """
    try:
        if sys.platform == "darwin":
            fd = os.open(path, os.O_EVTONLY | os.O_SYMLINK | os.O_NONBLOCK)
            queue = select.kqueue()
            writes = (select.KQ_NOTE_WRITE | select.KQ_NOTE_EXTEND | select.KQ_NOTE_ATTRIB
                      | select.KQ_NOTE_LINK | select.KQ_NOTE_DELETE | select.KQ_NOTE_REVOKE)
            queue.control([select.kevent(fd, select.KQ_FILTER_VNODE, select.KQ_EV_ADD, writes)], 0)
            return lambda: bool(queue.control(None, 1, 0))
        if sys.platform.startswith("linux"):
            libc = ctypes.CDLL(None, use_errno=True)
            in_modify, in_attrib, in_delete_self, in_dont_follow = 0x2, 0x4, 0x400, 0x2000000
            events = in_modify | in_attrib | in_delete_self | in_dont_follow
            fd = libc.inotify_init1(os.O_NONBLOCK | os.O_CLOEXEC)
            if fd < 0 or libc.inotify_add_watch(fd, os.fsencode(path), ctypes.c_uint32(events)) < 0:
                code = ctypes.get_errno()
                raise OSError(code, os.strerror(code))
            return lambda: reported_itself(fd)
    except FileNotFoundError:
        raise Kept("it is gone") from None
    except OSError as e:
        raise Kept(f"cannot be watched for writes ({e.strerror})") from e
    return lambda: False


def reported_itself(fd):
    """Whether inotify <fd> holds an event of the watched item itself.

    One of a directory's children carries that child's name.
    """
    header = struct.Struct("iIII")
    while True:
        try:
            events = os.read(fd, 1 << 16)
        except BlockingIOError:
            return False
        at = 0
        while at < len(events):
            *_, name_length = header.unpack_from(events, at)
            if not name_length:
                return True
            at += header.size + name_length


def unwritten(path, cutoff):
    """`lasting` of <path>; Kept when it was written after <cutoff>."""
    try:
        found = lasting(path)
        # Read last: an old change time vouches for all that was read before it.
        info = os.lstat(path)
    except FileNotFoundError:
        raise Kept("it is gone") from None
    except OSError as e:
        raise Kept(f"cannot be read ({type(e).__name__})") from e
    if max(info.st_mtime_ns, info.st_ctime_ns) > cutoff * 10**9:
        raise Kept("written since discovery")
    return found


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


def stamp_changed(path, stamp):
    """Give the file <stamp> the change time of <path> as its modification time,
    and return once a later write to <path> is sure to give a later one.

    A filesystem stamps from a clock that advances in steps: up to 10 ms on
    Linux, whole seconds or two on an old format. Python reads no change time on
    Windows; the present serves there, right after the move that set it.
    """
    changed = time.time_ns() if os.name == "nt" else os.lstat(path).st_ctime_ns
    os.utime(stamp, ns=(changed, changed))
    time.sleep(0.02 if changed % 10**9 else 2)


def aside(root, root_id, path, cutoff, target, stamp, clone=None):
    held_root(root, root_id)
    name = top_level(root, path)
    try:
        identity = identify(os.path.join(root, name))
    except FileNotFoundError:
        raise Kept("it is gone") from None
    check(root, name, identity, cutoff)
    written = watch(path)
    before = unwritten(path, cutoff)
    move(path, target, clone)
    # Not undone here: a failure to undo it would take the place of the reason.
    held_root(root, root_id)
    check(root, name, identity, cutoff)
    try:
        stamp_changed(target, stamp)
        after = lasting(target)
    except OSError as e:
        raise Kept(f"cannot be read ({type(e).__name__})") from e
    # The watch is asked last: it vouches for all that came before, and the
    # change time for what comes after.
    if after != before or written():
        raise Kept("written since discovery")


@contextlib.contextmanager
def resuming(path, now):
    """Date the resume of the session in sidecar <path>; the body starts its agent
    and does nothing else. A body that raises has started none, and the session is
    then as old as it was. If that cannot be written it stays younger, which errs
    towards keeping its scratch. Raises Unknown, and the body does not run, when
    the resume cannot be dated."""
    what = f"session sidecar {path.name}"
    data = read_json(path, what)
    if data is None:
        raise Unknown(f"{what} is missing")
    try:
        before = last_launch(path, data)
        atomic_json(path, {**data, "resumed_epoch": now})
    except OSError as e:
        raise Unknown(f"{what} cannot be written ({type(e).__name__}: {e})") from e
    try:
        yield
    except Exception:
        atomic_json(path, {**data, "resumed_epoch": before})
        raise


def start_agent(path, now, command):
    """Resume the session in sidecar <path> with <command>. Returns an exit status,
    of the agent only on Windows, where a process cannot become another one."""
    try:
        with resuming(path, now):
            program = shutil.which(command[0])
            if program is None:
                raise FileNotFoundError(errno.ENOENT, os.strerror(errno.ENOENT))
            if os.name == "nt":
                agent = subprocess.Popen([program, *command[1:]])
            else:
                # Python ignores these two, and exec would hand that on.
                signal.signal(signal.SIGPIPE, signal.SIG_DFL)
                signal.signal(signal.SIGXFSZ, signal.SIG_DFL)
                os.execv(program, command)
    except Unknown as e:
        print(f"resume not recorded: {e}", file=sys.stderr)
        return RESUME_UNRECORDED
    except OSError as e:
        print(f"{command[0]} cannot be started: {e}", file=sys.stderr)
        return 127 if isinstance(e, FileNotFoundError) else 126
    return agent.wait()


def last_launch(path, data):
    """When the session of sidecar <path>, which holds <data>, was last launched:
    fleet-dispatch-wrap writes the first time, `resuming` the later ones. A sidecar
    without one is as old as its file."""
    times = [when for when in (data.get("created_epoch"), data.get("resumed_epoch"))
             if type(when) is int]
    return max(times) if times else int(path.stat().st_mtime)


def give_up(sidecar, now):
    """End the session of holder <sidecar> if it can no longer be resumed; a line
    that says so, or None. Its inventory protects until `retire` finds it unnamed.
    Raises OSError when it cannot be ended."""
    if now - last_launch(sidecar.path, sidecar.data) <= RESUME_SECONDS:
        return None
    sidecar.path.unlink(missing_ok=True)
    return f"{sidecar.who} is too old to resume: its sidecar is gone, the next launch is fresh"


def cannot_end(sidecar, error):
    return (f"{sidecar.who} may be too old to resume and cannot be ended "
            f"({type(error).__name__}: {error})")


def expire(agent, now):
    """The line of `give_up` for the session of <agent>, or None."""
    try:
        sidecar = interrupted(sessions_dir() / f"{agent}{SIDECAR_SUFFIX}")
    except Unknown as e:
        if isinstance(e.__cause__, OSError):
            raise
        # Nothing resumes from a damaged sidecar, and the launch replaces it.
        return None
    if sidecar is None:
        return None
    try:
        return give_up(sidecar, now)
    except OSError as e:
        raise Unknown(cannot_end(sidecar, e)) from e


def retire(now, keep_sessions=False):
    """Delete what no longer protects; return the lines of the sessions that ended
    and of those that could not be."""
    held = holders()
    panes = {holder.data.get("agent") for holder in held if holder.running}
    kept, expired, failed = set(), [], []
    for holder in held:
        # The wrapper of a launched pane may be writing its sidecar now, and a
        # record that names no pane may be that of any.
        pane = holder.path.name.removesuffix(SIDECAR_SUFFIX)
        ended = None
        if not (keep_sessions or holder.running) and all(panes) and pane not in panes:
            try:
                ended = give_up(holder, now)
            except OSError as e:
                failed.append(cannot_end(holder, e))
        if ended:
            expired.append(ended)
        else:
            kept.add(holder.ident)
    for path in listed(inventory_dir(), ".json"):
        if path.stem not in kept:
            path.unlink(missing_ok=True)
    return expired, failed


def write_fields(*fields):
    sys.stdout.buffer.write(b"".join(os.fsencode(f) + b"\0" for f in fields))


def main(argv):
    parser = argparse.ArgumentParser(description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("verb", choices=("take", "readable", "start", "expire", "retire",
                                         "protected", "held", "aside", "restore"))
    parser.add_argument("--root")
    parser.add_argument("--root-id")
    parser.add_argument("--now", type=int)
    parser.add_argument("--id")
    parser.add_argument("--agent")
    parser.add_argument("--keep-sessions", action="store_true")
    parser.add_argument("--path")
    parser.add_argument("--cutoff", type=int)
    parser.add_argument("--to")
    parser.add_argument("--stamp")
    parser.add_argument("--worktree-of")
    cut = argv.index("--") if "--" in argv else len(argv)
    args, command = parser.parse_args(argv[:cut]), argv[cut + 1:]
    needs = {"take": ("root", "now"), "readable": ("id",),
             "start": ("agent", "now"), "expire": ("agent", "now"),
             "retire": ("now",), "protected": ("root",),
             "held": ("root", "root_id"),
             "aside": ("root", "root_id", "path", "cutoff", "to", "stamp"),
             "restore": ("path", "to")}[args.verb]
    for name in needs:
        if getattr(args, name) in (None, ""):
            parser.error(f"{args.verb} needs --{name.replace('_', '-')}")
    if (args.verb == "start") != bool(command):
        parser.error("start, and no other verb, needs -- <command>")
    if args.id is not None and not ID_RE.fullmatch(args.id):
        parser.error("--id wants 32 hexadecimal digits")
    try:
        if args.verb == "take":
            print(take(args.root, args.now))
        elif args.verb == "readable":
            readable(args.id)
        elif args.verb == "start":
            return start_agent(sessions_dir() / f"{args.agent}{SIDECAR_SUFFIX}", args.now, command)
        elif args.verb == "expire":
            ended = expire(args.agent, args.now)
            if ended:
                print(ended)
        elif args.verb == "retire":
            expired, failed = retire(args.now, args.keep_sessions)
            for line in expired + failed:
                print(line)
            if failed:
                return 1
        elif args.verb == "protected":
            try:
                ident = held_root(args.root, args.root_id)
                start, owners = protection(args.root)
            except Unknown as e:
                write_fields("unknown", str(e))
                return 3
            write_fields("known", ident, "" if start is None else str(start),
                         *(field for row in owners.items() for field in row))
        elif args.verb == "held":
            held_root(args.root, args.root_id)
        elif args.verb == "aside":
            aside(args.root, args.root_id, args.path, args.cutoff, args.to, args.stamp,
                  args.worktree_of)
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
