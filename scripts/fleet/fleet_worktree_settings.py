"""Generate each fleet worktree's `.claude/settings.local.json`.

Worktrees are separate projects to Claude Code, so the allow list, the hooks and
the environment have to be written into each one. fleet-up runs this at start,
and fleet-dispatcher runs it again when this file changes on origin/master; both
go through `fleet_write_worktree_settings` in fleet-common.sh.

Standard library only, and no import of another fleet module: the dispatcher
takes this file's blob id as the identity of everything written here, so a value
from a second file would change without a refresh. It also runs that blob from
standard input, so nothing here may use `__file__`.

Usage: fleet_worktree_settings.py <engine-root> <game-root> [<tool-shell>]

<tool-shell> is the shell for a session's Bash tool; empty leaves the harness's
own choice. Prints the absolute path of each worktree whose file changed, one per
line. A worktree that cannot be written is named on stderr, the others are still
written, and the exit status is 1. Two saves that disagree on one value are named
on stderr as well, on a line that starts with `conflict: `.
"""

import contextlib
import ctypes
import errno
import hashlib
import json
import os
import re
import signal
import sys
import time

POOL_WORKTREES = tuple(f"pool-{n}" for n in range(1, 10))
ENGINE_WORKTREES = (
    "opus-architect", *POOL_WORKTREES, "queue-manager", "queue-manager-ingest",
)
CAMPAIGN_PREFIX = "campaign-"

# How often, and how far apart, a file that does not parse is read again before
# it counts as malformed. A live session may be writing it in place.
PARSE_ATTEMPTS = 5
PARSE_RETRY_SECONDS = 0.1

# How often a file is merged, the pass that finds nothing left to write included,
# before the worktree counts as one that cannot be written.
MERGE_ATTEMPTS = 5

# How often, and how far apart, a file that is open elsewhere is looked at again
# before its writer counts as one that will not finish soon.
CLOSE_ATTEMPTS = 5
CLOSE_RETRY_SECONDS = 0.1

# The environment entry that numbers each version written here. A program that
# saves the file writes the entry back, so every save names the version it was
# made from, however long ago that one was read.
VERSION_ENTRY = "FLEET_SETTINGS_VERSION"

# The other environment entries that are set here, whatever a save holds.
OWNED_ENTRIES = {"FLEET_ASSIGNED_WORKTREE", "CLAUDE_CODE_SHELL"}

# How many versions the record keeps. What a save made from an older one removed
# cannot be told, so such a save removes nothing.
VERSIONS_KEPT = 10

# Beside the settings file, under its name with a leading dot: the record of the
# latest versions and of an unfinished exchange, the file being exchanged, and that
# file's name once the exchange has displaced the old settings on Windows.
RECORD_SUFFIX = ".refresh"
TEMPORARY_PREFIX = ".fleet-"
TEMPORARY_SUFFIX = ".tmp"
DISPLACED_SUFFIX = ".displaced"

# Beside it too, followed by a digest: two saves that disagree on one value. Only a
# person deletes such a file.
CONFLICT_SUFFIX = ".conflict-"

# The permission bits that let anyone but the owner at a file.
SHARED_BITS = 0o077

# The allows every fleet agent needs beyond the user-level
# ~/.claude/settings.json entries. A rule deleted here stays in every existing
# file, where it reads as a person's grant, unless SUPERSEDED_ALLOWS names it.
BASELINE_ALLOWS = [
    # The bare tool name allows every path. `Edit(*)` is a narrower rule:
    # Claude Code scopes it to the working directories and warns about it at
    # startup.
    "Edit",
    "Bash(grep:*)",
    "Bash(find:*)",
    "Bash(head:*)",
    "Bash(tail:*)",
    "Bash(wc:*)",
    "Bash(diff:*)",
    "Bash(mkdir:*)",
    "Bash(cp:*)",
    "Bash(mv:*)",
    "Bash(chmod:*)",
    "Bash(touch:*)",   # heartbeat updates (witness reads file mtime)
    "Bash(sort:*)",
    "Bash(uniq:*)",
    "Bash(tr:*)",
    "Bash(cut:*)",
    "Bash(sed:*)",
    "Bash(awk:*)",
    "Bash(xargs:*)",
    "Bash(tee:*)",
    "Bash(python3:*)",
    "Bash(file:*)",
    "Bash(stat:*)",
    "Bash(realpath:*)",
    "Bash(basename:*)",
    "Bash(dirname:*)",
    "Bash(fleet-claim:*)",
    "Bash(fleet-build:*)",
    "Bash(fleet-run:*)",
    "Bash(fleet-run-targets:*)",
    "Bash(fleet-help:*)",
    "Bash(fleet-heartbeat:*)",
    # Read wrappers and post-iteration helpers. A headless session has nobody to
    # answer a permission prompt, so each tool the roles run needs a rule.
    "Bash(fleet-issue:*)",
    "Bash(fleet-pr:*)",
    "Bash(fleet-pr-clear-feedback-labels:*)",
    "Bash(fleet-iteration-summary:*)",
    "Bash(fleet-worktree-busy-branches:*)",
    "Bash(fleet-labels:*)",
    # Role-protocol wrappers. Native Windows has no Bash-tool sandbox to approve
    # them, so a missing rule there is a denial in the middle of a protocol. A
    # prefix rule matches on word boundaries: `Bash(fleet-pr:*)` does not cover
    # `fleet-pr-claim-feedback`, and each hyphenated tool needs its own entry.
    "Bash(fleet-pr-claim-feedback:*)",
    "Bash(fleet-pr-amend-push:*)",
    "Bash(fleet-pr-checkout-detached:*)",
    "Bash(fleet-transition:*)",
    "Bash(fleet-review-verdict:*)",
    "Bash(fleet-queue-list:*)",
    "Bash(fleet-assert-worktree:*)",
    "Bash(fleet-validate-stack:*)",
    "Bash(fleet-plan-lint:*)",
    "Bash(fleet-decisions:*)",
    "Bash(fleet-epic-status:*)",
    "Bash(fleet-nit-close-for-pr:*)",
    "Bash(fleet-gate-status:*)",
    "Bash(fleet-debug:*)",
    "Bash(fleet-edit:*)",
    "Bash(fleet-feedback:*)",
    # The LuaJIT resolver for headless Lua validators on a host with no
    # `luajit` on PATH.
    "Bash(fleet-luajit:*)",
    # Read-only env introspection: role docs print startup context from
    # FLEET_* vars, but a `$VAR` expansion inside any command can never
    # prefix-match an allowlist rule, so on sandbox-less hosts the idiom
    # must be `printenv NAME` (literal argv, matchable) instead of
    # `echo $NAME`.
    "Bash(printenv:*)",
    # The GitHub CLI: every role manages labels and posts reviews with it.
    "Bash(gh:*)",
    # Env-var-prefixed git for non-interactive rebase. `Bash(git:*)`
    # in the user-level allowlist matches commands STARTING with `git`,
    # so a `GIT_EDITOR=true git ...` prefix doesn't match. Add an
    # explicit entry so `git rebase --continue` works without a prompt.
    "Bash(GIT_EDITOR=true git:*)",
    # Temp-dir lifecycle for agents that need isolated scratch space
    # (e.g. testing fleet-claim with FLEET_CLAIMS_DIR=/tmp/fleet-...).
    # The `rm -rf` pattern is intentionally narrowed to the `/tmp/fleet-`
    # prefix — covers `mktemp -d -t fleet-...` outputs without giving
    # blanket rm rights. Convention: fleet-owned temp dirs MUST live
    # under `/tmp/fleet-<purpose>.<suffix>` so this allowlist works.
    "Bash(mktemp:*)",
    "Bash(rm -rf /tmp/fleet-:*)",
]

# Allow rules the fleet once wrote and no longer does. One found in an existing
# file is the fleet's own entry, not a user grant, so it is not carried forward.
SUPERSEDED_ALLOWS = {"Edit(*)"}

# Keeps an architect's session sidecar on the pane's live conversation: /clear
# starts a new session id, and the next start would otherwise resume the old one.
# The hook does nothing without FLEET_SESSION_FILE, which only the architect
# launchers export. The `command -v` guard covers a host whose ~/bin has no link
# to the tool yet.
SESSION_TRACK_CMD = (
    "command -v fleet-session-track >/dev/null 2>&1"
    " && fleet-session-track || true"
)

# The bound stays at least 60 s below the timeout registered with the hook: a
# hook that reaches its timeout is killed and its call runs.
QUIET_WAIT_CMD = (
    "command -v fleet-quiet-wait >/dev/null 2>&1"
    " && fleet-quiet-wait --park-seconds 900 || true"
)

# A hook group whose command holds one of these is the fleet's own, so a stale
# variant is replaced rather than kept as a person's. Keep the old name of a
# renamed hook script here: without it, every existing file keeps running the old
# hook beside the new one.
FLEET_HOOK_MARKERS = (
    "fleet-session-track",
    "fleet-guard-worktree-edit",
    "fleet-guard-bash",
    "fleet-quiet-wait",
)


def _guard_command(engine_root, script):
    path = f"{engine_root}/scripts/fleet/{script}"
    return f'[ -x "{path}" ] && "{path}" || true'


def _as_dict(value):
    return value if isinstance(value, dict) else {}


def _as_list(value):
    return value if isinstance(value, list) else []


def _allows(existing_allow):
    # Inline `python3 -c` grants are one session's one-liners; the baseline's
    # "Bash(python3:*)" covers every python3 use.
    return BASELINE_ALLOWS + [
        rule for rule in existing_allow
        if isinstance(rule, str)
        and rule not in BASELINE_ALLOWS
        and rule not in SUPERSEDED_ALLOWS
        and "python3 -c" not in rule
    ]


def _is_fleet_hook_group(group):
    return any(
        isinstance(hook, dict)
        and any(marker in str(hook.get("command", "")) for marker in FLEET_HOOK_MARKERS)
        for hook in _as_list(group.get("hooks"))
    )


def _hooks(existing_hooks, engine_root):
    # The guards run from the engine clone by absolute path: a game-side worktree
    # has no scripts/fleet of its own, and a ~/bin symlink can lag an install. The
    # wrapper fails open on a missing script, because a hook must never wedge the
    # fleet. An engine session also gets the edit guard from the checked-in project
    # settings; two identical verdicts are harmless.
    guard_cmd = _guard_command(engine_root, "fleet-guard-worktree-edit")
    bash_guard_cmd = _guard_command(engine_root, "fleet-guard-bash")
    hooks = {
        "SessionStart": [
            {"hooks": [{"type": "command", "command": SESSION_TRACK_CMD}]}
        ],
        "PreToolUse": [
            {
                "matcher": "*",
                "hooks": [
                    {
                        "type": "command",
                        "command": QUIET_WAIT_CMD,
                        "timeout": 1500,
                    }
                ],
            },
            {
                "matcher": "Edit|Write|MultiEdit",
                "hooks": [{"type": "command", "command": guard_cmd}],
            },
            {
                "matcher": "Bash",
                "hooks": [{"type": "command", "command": bash_guard_cmd}],
            },
        ],
    }
    for event, groups in existing_hooks.items():
        for group in _as_list(groups):
            if isinstance(group, dict) and not _is_fleet_hook_group(group):
                hooks.setdefault(event, []).append(group)
    return hooks


def _env(existing_env, worktree, tool_shell, version):
    # FLEET_ASSIGNED_WORKTREE is the worktree identity the guards trust.
    # CLAUDE_CODE_SHELL is the harness's setting for the Bash tool's shell alone;
    # SHELL would reach every child program too.
    env = dict(existing_env)
    env["FLEET_ASSIGNED_WORKTREE"] = worktree
    env.pop("CLAUDE_CODE_SHELL", None)
    if tool_shell:
        env["CLAUDE_CODE_SHELL"] = tool_shell
    env[VERSION_ENTRY] = version
    return env


def _additional_directories(repo_root):
    # The worktree itself is in scope without an entry. Beside it:
    #   - repo_root: the main clone, so reading its sources or build tree does
    #     not prompt.
    #   - ~/.fleet: heartbeats, claims, logs, summaries. Every role writes there.
    #   - /tmp: scratch directories.
    #   - /private/tmp: what /tmp resolves to on macOS. A redirect is resolved
    #     before the permission check sees it, so /tmp alone does not cover it.
    #   - C:/msys64/tmp: the MSYS /tmp on native Windows, where the harness also
    #     keeps its session scratchpad.
    # An entry for another platform is inert. The scratch allowlist in
    # fleet-guard-worktree-edit mirrors this list; extend both together.
    home = os.path.expanduser("~")
    return [repo_root, f"{home}/.fleet", "/tmp", "/private/tmp", "C:/msys64/tmp"]


def render(existing, repo_root, worktree, engine_root, tool_shell, version):
    """The settings for one worktree as `version`, given the parsed existing file.

    A person's allow, deny and ask rules, hooks and environment entries carry
    over. Any other key is dropped: keeping one such as `disableAllHooks` would
    let a session turn the guards off for good.
    """
    existing_permissions = _as_dict(existing.get("permissions"))
    permissions = {
        "additionalDirectories": _additional_directories(repo_root),
        "allow": _allows(_as_list(existing_permissions.get("allow"))),
        "defaultMode": "auto",
    }
    for key in ("deny", "ask"):
        if isinstance(existing_permissions.get(key), list):
            permissions[key] = existing_permissions[key]
    settings = {
        "permissions": permissions,
        "env": _env(_as_dict(existing.get("env")), worktree, tool_shell, version),
        "hooks": _hooks(_as_dict(existing.get("hooks")), engine_root),
    }
    return settings


def _text(settings):
    return json.dumps(settings, indent=2) + "\n"


def _read_existing(settings_file):
    """(bytes, parsed settings, permission bits for others) of one and the same file.

    Bytes None without a file, settings None where malformed. The bits are read after
    the bytes, because a writer may restrict the file before it writes.
    """
    for attempt in range(PARSE_ATTEMPTS):
        if attempt:
            time.sleep(PARSE_RETRY_SECONDS)
        try:
            with open(settings_file, "rb") as f:
                raw = f.read()
                shared = os.fstat(f.fileno()).st_mode & SHARED_BITS
        except FileNotFoundError:
            return None, {}, SHARED_BITS
        try:
            settings = json.loads(raw)
        except ValueError:
            continue
        return raw, settings if isinstance(settings, dict) else None, shared
    return raw, None, shared


def _rename_with_flag(source, target, darwin_flag, linux_flag):
    """Rename in one step with a flag that `os.rename` cannot pass. Not for Windows."""
    libc = ctypes.CDLL(None, use_errno=True)
    names = os.fsencode(source), os.fsencode(target)
    try:
        if sys.platform == "darwin":
            failed = libc.renamex_np(*names, ctypes.c_uint(darwin_flag))
        else:
            at_fdcwd = -100
            failed = libc.renameat2(
                at_fdcwd, names[0], at_fdcwd, names[1], ctypes.c_uint(linux_flag)
            )
    except AttributeError:
        raise OSError(errno.ENOSYS, "no such rename on this system", target) from None
    if failed:
        code = ctypes.get_errno()
        raise OSError(code, os.strerror(code), target)


def _move_to_new(temporary, path):
    """Rename to a name that is free; FileExistsError when a save created it first."""
    if sys.platform == "win32":
        os.rename(temporary, path)
        return
    rename_excl, rename_noreplace = 4, 1
    _rename_with_flag(temporary, path, rename_excl, rename_noreplace)


def _exchange(temporary, path):
    """Swap two existing files in one step, so the file displaced from `path` is kept.

    It is then at `temporary`, or on Windows at that name plus DISPLACED_SUFFIX.
    OSError where the system cannot do that. There is no fallback to a plain
    rename, because a rename deletes whatever was saved just before it.
    """
    if sys.platform == "win32":
        displaced = f"{temporary}{DISPLACED_SUFFIX}"
        kernel32 = ctypes.WinDLL("kernel32", use_last_error=True)
        replaced = kernel32.ReplaceFileW(
            ctypes.c_wchar_p(path), ctypes.c_wchar_p(temporary),
            ctypes.c_wchar_p(displaced), 0, None, None,
        )
        if not replaced:
            error = ctypes.WinError(ctypes.get_last_error())
            # One of its failures moves the old file away and puts none in its place.
            if os.path.exists(displaced):
                with contextlib.suppress(OSError):
                    os.rename(displaced, path)
            raise error
        return
    rename_swap, rename_exchange = 2, 2
    _rename_with_flag(temporary, path, rename_swap, rename_exchange)


def _read_bytes(path):
    with open(path, "rb") as f:
        return f.read()


def _beside(path, name):
    return os.path.join(os.path.dirname(path), f".{os.path.basename(path)}{name}")


def _delete_temporaries(path, keep=None):
    """Delete the temporary files of `path` except `keep` and its displaced form.

    Only a name that `_new_temporary` made, whole, with or without one of the suffixes
    used here: an editor's unfinished save and a person's backup can stand beside
    `path` under names that begin the same way.
    """
    own = re.compile(
        re.escape(_beside(path, TEMPORARY_PREFIX))
        + "[0-9]+-[0-9]+" + re.escape(TEMPORARY_SUFFIX)
        + f"({re.escape(DISPLACED_SUFFIX)}|{re.escape(RECORD_SUFFIX)})?"
    )
    folder = os.path.dirname(path)
    for name in (os.path.join(folder, entry) for entry in os.listdir(folder)):
        if own.fullmatch(name) and (keep is None or not name.startswith(keep)):
            with contextlib.suppress(OSError):
                os.unlink(name)


def _has_open_writer(path):
    """Whether a process holds `path` open and could still write to it.

    Off Linux a reader counts too, because those systems report any open handle;
    macOS reports only the processes this user may inspect. OSError where the
    system cannot tell.
    """
    if sys.platform == "win32":
        generic_read, open_existing, sharing_violation = 0x80000000, 3, 32
        kernel32 = ctypes.WinDLL("kernel32", use_last_error=True)
        kernel32.CreateFileW.restype = ctypes.c_void_p
        # Sharing nothing, the open fails while any other handle exists.
        handle = kernel32.CreateFileW(
            ctypes.c_wchar_p(path), generic_read, 0, None, open_existing, 0, None
        )
        if handle == ctypes.c_void_p(-1).value:
            if ctypes.get_last_error() == sharing_violation:
                return True
            raise ctypes.WinError(ctypes.get_last_error())
        kernel32.CloseHandle(ctypes.c_void_p(handle))
        return False
    if sys.platform == "darwin":
        all_pids, exclude_event_only = 1, 2
        libproc = ctypes.CDLL("/usr/lib/libproc.dylib", use_errno=True)
        pids = (ctypes.c_int * 16)()
        found = libproc.proc_listpidspath(
            all_pids, 0, os.fsencode(path), exclude_event_only, pids, ctypes.sizeof(pids)
        )
        if found < 0:
            code = ctypes.get_errno()
            raise OSError(code, os.strerror(code), path)
        return found > 0
    import fcntl  # absent on Windows
    # The kernel refuses a read lease while the file is open for writing. A writer
    # that arrives during the lease waits for its release and signals the holder,
    # which would end this process.
    previous = signal.signal(signal.SIGIO, signal.SIG_IGN)
    try:
        with open(path, "rb") as f:
            try:
                fcntl.fcntl(f, fcntl.F_SETLEASE, fcntl.F_RDLCK)
            except BlockingIOError:
                return True
            fcntl.fcntl(f, fcntl.F_SETLEASE, fcntl.F_UNLCK)
            return False
    finally:
        signal.signal(signal.SIGIO, previous)


def _wait_until_closed(path):
    """False when `path` still has an open writer after the last attempt."""
    for attempt in range(CLOSE_ATTEMPTS):
        if attempt:
            time.sleep(CLOSE_RETRY_SECONDS)
        if not _has_open_writer(path):
            return True
    return False


def _write_new(path, text, mode=0o600):
    """Create `path` with `mode`, less the umask. FileExistsError where it exists.

    Every file written here can hold environment values that the settings file keeps
    private, so by default only its owner may read it, from the first byte on.
    """
    flags = os.O_WRONLY | os.O_CREAT | os.O_EXCL | getattr(os, "O_BINARY", 0)
    with open(os.open(path, flags, mode), "wb") as f:
        f.write(text.encode())


def _limit_mode(path, shared):
    """Close `path` to everyone but its owner if it gives them more than `shared`.

    It then gives them nothing, not just what `shared` allows: another process can
    replace or restrict the file after its mode is read, and only a mode that gives
    others nothing cannot undo that.
    """
    with contextlib.suppress(FileNotFoundError):
        mode = os.stat(path).st_mode & 0o777
        if mode & SHARED_BITS & ~shared:
            os.chmod(path, mode & ~SHARED_BITS)


def _replace_file(target, text, draft):
    """Write `target` in one step, by way of the file `draft`. Only its owner can read it."""
    try:
        _write_new(draft, text)
        os.replace(draft, target)
    except OSError:
        with contextlib.suppress(OSError):
            os.unlink(draft)
        raise


def _new_temporary(path):
    # The time as well, because an old file can carry a process id in use again.
    return _beside(
        path, f"{TEMPORARY_PREFIX}{os.getpid()}-{time.time_ns()}{TEMPORARY_SUFFIX}"
    )


def _publish(path, settings, versions, live, shared, pending, create):
    """Exchange the file at `path` for `settings`.

    `versions`, `live` and `shared` are what `_merge_saves` found, and `pending` says
    whether `settings` holds a save that the live file does not. The record is written
    first, in one step that also retires the previous one: from then on its newest
    version carries the saves that one still held. The exchange decides what the
    record means, and nothing here looks at the displaced file: `_merge_saves` does,
    in this run or in a later one.

    OSError when no exchange took place; FileExistsError or FileNotFoundError when
    the file appeared or went away since it was read. Others get no permission that
    is not in `shared`, whatever the file at `path` gives them by now. Within that, an
    old file keeps its mode and a new one gets the umask's.
    """
    temporary = _new_temporary(path)
    version, content = _split_version(settings)
    try:
        # The record last: a file that no record names holds no save.
        _write_new(temporary, _text(settings), 0o600 | (shared & 0o066 if create else 0))
        record = {
            "temporary": os.path.basename(temporary),
            "inode": os.stat(temporary).st_ino,
            "live": live,
            "shared": shared,
            "versions": {**versions, version: content},
        }
        _replace_file(
            _beside(path, RECORD_SUFFIX), json.dumps(record),
            f"{temporary}{RECORD_SUFFIX}",
        )
    except OSError:
        # Not on an interrupt: the record may name the file by then.
        with contextlib.suppress(OSError):
            os.unlink(temporary)
        raise
    _delete_temporaries(path, keep=temporary)
    try:
        if create:
            _move_to_new(temporary, path)
        else:
            mode = os.stat(path).st_mode & 0o777
            os.chmod(temporary, mode & (shared | ~SHARED_BITS))
            _exchange(temporary, path)
    except OSError:
        if not pending and not os.path.exists(f"{temporary}{DISPLACED_SUFFIX}"):
            with contextlib.suppress(OSError):
                _settle(path, versions, live, shared)
        raise


def _settle(path, versions, live, shared):
    """End the exchange: `live` is the live file and no other file holds a save."""
    record = _read_record(path)
    if record is not None and (
        record["temporary"] is not None or record["shared"] != shared
    ):
        if versions:
            record = {
                "temporary": None,
                "live": live,
                "shared": shared,
                "versions": dict(list(versions.items())[-VERSIONS_KEPT:]),
            }
            _replace_file(
                _beside(path, RECORD_SUFFIX), json.dumps(record),
                f"{_new_temporary(path)}{RECORD_SUFFIX}",
            )
        else:
            # Only the file from before the first refresh, which is still the live one.
            os.unlink(_beside(path, RECORD_SUFFIX))
    _delete_temporaries(path)


def _read_record(path):
    record_file = _beside(path, RECORD_SUFFIX)
    try:
        return json.loads(_read_bytes(record_file))
    except FileNotFoundError:
        return None
    except ValueError:
        raise OSError(errno.EINVAL, "malformed", record_file) from None


def _split_version(settings):
    """(the number of the version `settings` was made from, "" for none; the rest)."""
    env = _as_dict(settings.get("env"))
    if VERSION_ENTRY not in env:
        return "", settings
    rest = {key: value for key, value in env.items() if key != VERSION_ENTRY}
    return str(env[VERSION_ENTRY]), {**settings, "env": rest}


def _common(settings, other):
    """What both hold. A value that differs is the one in `settings`."""
    result = {}
    for key, value in settings.items():
        if key not in other:
            continue
        seen = other[key]
        if isinstance(value, dict) and isinstance(seen, dict):
            value = _common(value, seen)
        elif isinstance(value, list) and isinstance(seen, list):
            value = [item for item in value if item in seen]
        result[key] = value
    return result


def _keep_conflict(path, settings, start, saved):
    """Keep `settings` and `saved` beside `path` where they disagree on a value.

    They do where each holds another value of one environment entry than `start`:
    a file cannot show whether the writer of `saved` replaced the other value or
    never saw it. The rest of a person's settings are lists, whose entries are
    merged one by one. The name comes from the content, so a run that repeats the
    merge of an interrupted one reports nothing twice.
    """
    replaced, was, now = (
        {
            key: value for key, value in _as_dict(content.get("env")).items()
            if key not in OWNED_ENTRIES
        }
        for content in (settings, start, saved)
    )
    if not any(
        was.get(key) != now.get(key) != value != was.get(key)
        for key, value in replaced.items()
    ):
        return
    text = _text({"replaced": settings, "saved": saved})
    digest = hashlib.sha256(text.encode()).hexdigest()[:12]
    conflict = _beside(path, f"{CONFLICT_SUFFIX}{digest}")
    if not os.path.exists(conflict):
        _replace_file(conflict, text, _new_temporary(path))
        print(f"conflict: two saves disagree on a value, both are in {conflict}", file=sys.stderr)


def _apply_save(path, settings, saved, known, versions):
    """`settings` with what the writer of `saved` changed.

    `known` is what the file was last seen to hold before that save. The number in
    `saved` names the version its writer loaded, but not whether that was before or
    after another save under the same number. So `versions` has, for each number,
    what every content seen under it held, and `saved` is compared with that: an
    entry it lacks was removed only where its writer must have seen it. Without a
    number, or with one that is no longer kept, nothing is certain: every value it holds
    counts as its writer's, and what it lacks stays. An empty object clears what the
    file held. Where it replaces a value that another save set, both saves are also
    kept beside `path`.
    """
    number, saved = _split_version(saved)
    start = versions.get(number, {})
    if number in versions:
        versions[number] = _common(start, saved)
    if not saved or saved == known:
        start = known
    _keep_conflict(path, settings, start, saved)
    return _apply_edit(settings, start, saved)


def _merge_saves(path, live, shared):
    """(versions by number, live number and content, all saves merged, shared, exchanged).

    `live` is the parsed live file, None where it is malformed. That is no save, so
    it then counts as unchanged. `shared` is what its mode gives to others. It is
    returned less what any other file merged here withheld from them, now or in an
    earlier run: a value stays as private as the most private file it can have come
    from, so these permissions only ever shrink. `exchanged` is whether the record's
    exchange took place. The versions are those `_apply_save` compares with, the newest
    last. The record's `live` is what the last run read from the live file.

    With a record, saves can be in three places, oldest first: those the newest
    version carries, those in the displaced file, and those made in the live file
    since. Each is the difference from what its writer started with, and a later one
    wins.

    OSError while a writer still has the displaced file open, because its save is
    not complete. No program knows that file by its new name, so none opens it
    again: once it is closed its bytes are final.
    """
    record = _read_record(path)
    if record is None:
        number, live = _split_version(live or {})
        # What else was in the file under that number is not known.
        return {}, (number, live), live, shared, False
    versions = record["versions"]
    shared &= record["shared"]
    known = tuple(record["live"])
    merged = known[1]
    exchanged = False
    if record["temporary"] is not None:
        newest = list(versions)[-1]
        merged = versions.pop(newest)
        temporary = os.path.join(os.path.dirname(path), record["temporary"])
        displaced = f"{temporary}{DISPLACED_SUFFIX}"
        has_displaced_name = os.path.exists(displaced)
        # Which file it is, never what it holds: a save can give the displaced file
        # the very bytes that were published.
        unpublished = (
            os.path.exists(temporary) and os.stat(temporary).st_ino == record["inode"]
        )
        exchanged = has_displaced_name or not unpublished
        if not has_displaced_name:
            displaced = temporary
        before = known
        if not unpublished:
            known = newest, merged
        elif has_displaced_name:
            # Windows moved the old file away and then failed, so a live file is one
            # that somebody created from nothing.
            known = "", {}
        # Absent where the live file was created: that displaces nothing.
        if exchanged and os.path.exists(displaced):
            # A mode restricted right before the exchange covers what is live already,
            # and so does not wait for the writer.
            _limit_mode(path, os.stat(displaced).st_mode)
            if not _wait_until_closed(displaced):
                raise OSError(errno.EBUSY, "still open in another process", displaced)
            _, saved, displaced_shared = _read_existing(displaced)
            shared &= displaced_shared
            if saved is not None:
                # `versions` lacks the newest here: the writer of this file cannot
                # have read the version that displaced it.
                merged = _apply_save(path, merged, saved, before[1], versions)
        if not unpublished:
            versions[newest] = known[1]
    if live is None:
        number, live = known
    else:
        merged = _apply_save(path, merged, live, known[1], versions)
        number, live = _split_version(live)
    return versions, (number, live), merged, shared, exchanged


def _apply_edit(settings, start, edited):
    """`settings` with the changes that turned `start` into `edited`.

    Where `settings` holds another value than `start`, the edit wins.
    """
    if settings == start:
        return edited
    result = dict(settings)
    for key in {**start, **edited}:
        was, now, other = start.get(key), edited.get(key), settings.get(key)
        if now == was:
            continue
        kinds = {type(value) for value in (was, now, other) if value is not None}
        if kinds == {dict}:
            result[key] = _apply_edit(_as_dict(other), _as_dict(was), _as_dict(now))
        elif kinds == {list}:
            was, now, other = _as_list(was), _as_list(now), _as_list(other)
            result[key] = [item for item in other if item in now or item not in was]
            result[key] += [item for item in now if item not in was and item not in other]
        else:
            result[key] = now
        if edited.get(key) is None and not result[key]:
            del result[key]
    return result


def refresh(settings_file, repo_root, worktree, engine_root, tool_shell):
    """Bring one settings file up to date. True when its bytes changed.

    A session or an editor saves without a lock this could take. So each pass
    publishes by an exchange that keeps the old file, and the next pass merges what
    was saved in it. The run ends on the pass that finds nothing left to write.
    An interrupted run is continued the same way, and its rewrite is reported then.

    OSError when the file is saved on every pass or stays open in another process.
    Saves that are not in the live file yet are then kept beside it for the next run.
    """
    os.makedirs(os.path.dirname(settings_file), exist_ok=True)
    changed = False
    for _ in range(MERGE_ATTEMPTS):
        raw, parsed, shared = _read_existing(settings_file)
        versions, live, merged, shared, exchanged = _merge_saves(
            settings_file, parsed, shared
        )
        _limit_mode(settings_file, shared)
        changed = changed or exchanged
        number, content = live
        inputs = repo_root, worktree, engine_root, tool_shell, number
        settings = render(merged, *inputs)
        # Entries saved since the number was given get a new one even where the bytes
        # are right, or a later removal of them could not be told from a stale save.
        if (
            number == next(reversed(versions), None)
            and _text(settings).encode() == raw
            and render(versions[number], *inputs) == settings
        ):
            _settle(settings_file, versions, live, shared)
            return changed
        numbers = [int(known) for known in (number, *versions) if known.isdecimal()]
        settings["env"][VERSION_ENTRY] = str(max(numbers, default=0) + 1)
        try:
            if raw is not None and not _wait_until_closed(settings_file):
                raise OSError(errno.EBUSY, "still open in another process", settings_file)
            _publish(
                settings_file, settings, versions, live, shared,
                pending=merged != content, create=raw is None,
            )
        except (FileExistsError, FileNotFoundError):
            continue
    raise OSError(f"{settings_file} was saved during each of {MERGE_ATTEMPTS} merges")


def fleet_worktrees(engine_root, game_root):
    """(worktree, the clone its sessions may read) for each fleet worktree present."""
    engine_parent = f"{engine_root}/.claude/worktrees"
    game_parent = f"{game_root}/.claude/worktrees"
    campaigns = []
    if os.path.isdir(engine_parent):
        campaigns = sorted(
            name for name in os.listdir(engine_parent) if name.startswith(CAMPAIGN_PREFIX)
        )
    candidates = [
        (f"{engine_parent}/{name}", engine_root)
        for name in (*ENGINE_WORKTREES, *campaigns)
    ]
    candidates.append((f"{game_parent}/game-architect", game_root))
    # A pool session enters its game twin for a game task and still needs the
    # engine clone's helper scripts and instructions.
    candidates += [(f"{game_parent}/{name}", engine_root) for name in POOL_WORKTREES]
    return [(path, root) for path, root in candidates if os.path.isdir(path)]


@contextlib.contextmanager
def _only_run(engine_root):
    """Held while the files are written. OSError when another run holds it.

    A second run would take the first one's temporary files for leftovers. The
    system drops the lock when its holder ends.
    """
    lock = f"{engine_root}/.claude/.worktree-settings.lock"
    os.makedirs(os.path.dirname(lock), exist_ok=True)
    with open(lock, "ab") as f:
        try:
            if sys.platform == "win32":
                import msvcrt
                f.seek(0)
                msvcrt.locking(f.fileno(), msvcrt.LK_NBLCK, 1)
            else:
                import fcntl
                fcntl.flock(f, fcntl.LOCK_EX | fcntl.LOCK_NB)
        except OSError as error:
            raise OSError(error.errno, "another run holds the lock", lock) from error
        yield


def main(argv):
    if len(argv) not in (2, 3):
        print(
            "usage: fleet_worktree_settings.py <engine-root> <game-root> [<tool-shell>]",
            file=sys.stderr,
        )
        return 2
    engine_root, game_root = argv[:2]
    tool_shell = argv[2] if len(argv) == 3 else ""
    try:
        with _only_run(engine_root):
            return _refresh_all(engine_root, game_root, tool_shell)
    except OSError as error:
        print(f"worktree settings: {error}", file=sys.stderr)
        return 1


def _refresh_all(engine_root, game_root, tool_shell):
    status = 0
    for worktree, repo_root in fleet_worktrees(engine_root, game_root):
        settings_file = f"{worktree}/.claude/settings.local.json"
        try:
            if refresh(settings_file, repo_root, worktree, engine_root, tool_shell):
                print(worktree)
        except OSError as error:
            print(f"{worktree}: {error}", file=sys.stderr)
            status = 1
    return status


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
