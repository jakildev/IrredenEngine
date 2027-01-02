"""The fleet's one way to launch the GitHub CLI, per-attempt accounting, and
the reader for paginated output (`load_pages`).

Every fleet Python caller builds its `gh` argv here (`argv()` / `run()`),
and every shell caller reaches the same resolver through the
`gh-accounting-bin/gh` launcher. Resolution is fixed:

  1. An explicit per-tool override (`FLEET_STALLED_SWEEP_GH_BIN`, ...) wins
     and is executed unchanged, never counted.
  2. Otherwise the first `gh` on the caller's PATH (PATHEXT-aware on native
     Windows, where an extensionless shim is invisible).
  3. With accounting enabled, that candidate is counted only when it is the
     accounting launcher or the same file as the real CLI fleet-up pinned;
     the pinned CLI is then what runs. Any other candidate is a hermetic or
     user stub: executed unchanged, never counted.

Accounting records command attempts, not API points: one metadata-only
event per counted attempt (UTC time, actor, runtime, route, access, identity,
agent, paginated). `identity` is the GitHub quota it runs on (`user` or `app`),
`agent` the basename of the assigned worktree or `none`, and `paginated` marks
`gh api --paginate`. An attempt is no measure of requests: the event is written
before the launch, one command may make many requests, and gh reports its pages
only through GH_DEBUG, which prints response bodies. An event
never carries argv, repository, issue, URL, body, token, or output. Events
are one file each, written to a hidden temp name and renamed into
`<event-root>/<YYYYMMDDTHH>/`, so concurrent writers share no file and a
reader never sees a torn event. `attempts <quota-sample>` prints one line: what
the limiter counted in the sample's window beside what this host recorded in it.

Environment (set by fleet-up; absent = accounting off):
  FLEET_GH_ACCOUNTING   "1" enables counting
  FLEET_GH_REAL         absolute path of the real gh (Windows mixed form, with .exe)
  FLEET_GH_LAUNCHER     absolute path of gh-accounting-bin/gh
  FLEET_GH_PYTHON       interpreter the shell launcher runs this module under
  FLEET_GH_EVENT_ROOT   event directory
  FLEET_GH_ACTOR        explicit actor (scout, dispatcher); else FLEET_ROLE

Launcher-internal (set by `launch` and by a counted POSIX `argv()`, never by
fleet-up):
  FLEET_GH_LAUNCH_DEPTH launcher passes one call has already made; `launch`
                        refuses at MAX_LAUNCH_DEPTH instead of looping, and
                        the token shim (scripts/fleet/gh) hands only a call
                        without it to the launcher
"""

import datetime as dt
import json
import math
import os
import random
import re
import shutil
import subprocess
import sys
import tempfile
import time
from pathlib import Path
from urllib.parse import quote

import fleet_gh_fallback
import fleet_label_guard
from fleet_github_identity import current_identity, reset_epoch

ENV_ENABLED = "FLEET_GH_ACCOUNTING"
ENV_REAL = "FLEET_GH_REAL"
ENV_LAUNCHER = "FLEET_GH_LAUNCHER"
ENV_PYTHON = "FLEET_GH_PYTHON"
ENV_EVENT_ROOT = "FLEET_GH_EVENT_ROOT"
ENV_ACTOR = "FLEET_GH_ACTOR"
# Not an ENV_* name: those are what fleet-up hands a pane or a daemon, and
# nothing is ever launched with a depth.
LAUNCH_DEPTH_VAR = "FLEET_GH_LAUNCH_DEPTH"
ACCOUNTING_ENV = (ENV_ENABLED, ENV_REAL, ENV_LAUNCHER, ENV_PYTHON, ENV_EVENT_ROOT, ENV_ACTOR,
                  LAUNCH_DEPTH_VAR)
# The launcher delegates to whatever gh fleet-up pinned. When that is itself a
# wrapper that finds the launcher first on PATH, the two exec each other until
# the caller's timeout. A legitimate nested call (gh -> git -> credential
# helper -> gh) is two or three passes deep.
MAX_LAUNCH_DEPTH = 8

# One owner/name, as a REST path takes it.
_SLUG_RE = re.compile(r"[A-Za-z0-9][\w.-]*/[A-Za-z0-9][\w.-]*")

LAUNCHER_PATH = Path(__file__).resolve().parent / "gh-accounting-bin" / "gh"
RETENTION_HOURS = 48
HOUR_FORMAT = "%Y%m%dT%H"
PRUNE_ONE_IN = 256

BUCKETS = ("graphql_read", "graphql_write", "graphql_api", "rest", "other")

# `gh pr|issue <verb>`: GraphQL-backed commands, split by whether they mutate.
GRAPHQL_READ_VERBS = frozenset({"view", "list", "status", "diff", "checks", "checkout"})
GRAPHQL_WRITE_VERBS = frozenset({
    "create", "edit", "comment", "close", "reopen", "merge", "ready", "review", "lock",
    "unlock", "delete", "transfer", "pin", "unpin", "develop", "revert", "update-branch",
})
# `gh run|workflow|cache <verb>`: REST-backed commands, split the same way.
REST_VERBS = {
    "run": (frozenset({"view", "list", "watch", "download"}),
            frozenset({"cancel", "rerun", "delete"})),
    "workflow": (frozenset({"view", "list"}), frozenset({"run", "enable", "disable"})),
    "cache": (frozenset({"list"}), frozenset({"delete"})),
}
# `/search` has a quota of its own, apart from the core pool `rest` stands for.
_SEARCH_ENDPOINT_RE = re.compile(r"(?:https?://[^/]+/(?:api/v3/)?)?/*search/")
# `gh api` flags that consume the next argument; the endpoint is the first
# token that is neither a flag nor such a value.
API_VALUE_FLAGS = frozenset({
    "-X", "--method", "-H", "--header", "-f", "--raw-field", "-F", "--field", "--input",
    "-q", "--jq", "-t", "--template", "--hostname", "--cache", "-p", "--preview",
})
API_BODY_FLAGS = frozenset({"-f", "--raw-field", "-F", "--field", "--input"})

# The length of GitHub's core quota window; a sample carries only its end.
CORE_WINDOW_SECONDS = 3600

_warned = set()


class Resolution:
    """The argv prefix to launch, whether it is counted, and whether a gh was found."""

    __slots__ = ("argv", "accounted", "found")

    def __init__(self, argv, accounted, found):
        self.argv, self.accounted, self.found = argv, accounted, found


def _warn_once(key, message):
    if key not in _warned:
        _warned.add(key)
        print(f"fleet_github: {message}", file=sys.stderr)


def _same_file(a, b):
    """True/False, or None when either side cannot be stat'd."""
    try:
        return os.path.samefile(a, b)
    except OSError:
        return None


def _launch_argv(path):
    """The argv prefix for a resolved `gh` path.

    Native Windows CreateProcess routes a `.bat` through cmd.exe, which
    re-parses the whole argv (`&per_page=100` splits into two commands). The
    one `.bat` safe to bypass is a hermetic twin beside an extensionless
    Python sibling of the same name: run the sibling through the interpreter.
    """
    if os.name == "nt" and path.lower().endswith(".bat"):
        sibling = path[: -len(".bat")]
        try:
            with open(sibling, "r", encoding="utf-8") as f:
                first_line = f.readline()
        except OSError:
            first_line = ""
        if first_line.startswith("#!") and "python" in first_line:
            return [sys.executable, sibling]
    return [path]


def _path_candidates(env):
    """Each `gh` on env's PATH, in order (PATHEXT-aware via shutil.which)."""
    for entry in (env.get("PATH") or "").split(os.pathsep):
        if entry:
            hit = shutil.which("gh", path=entry)
            if hit:
                yield hit


def resolve(override_var=None, env=None, skip_launcher=False):
    """Resolve the `gh` to launch under the fixed precedence (module docstring).

    `skip_launcher` is the launcher's own view: when accounting does not claim
    the call, its own PATH entry is not a delegation target, so a disabled
    launcher never re-executes itself.
    """
    env = os.environ if env is None else env
    if override_var and env.get(override_var):
        return Resolution(_launch_argv(env[override_var]), False, True)
    candidates = _path_candidates(env)
    candidate = next(candidates, None)
    launcher = env.get(ENV_LAUNCHER) or str(LAUNCHER_PATH)

    def is_launcher(path):
        return bool(_same_file(path, launcher) or _same_file(path, LAUNCHER_PATH))

    enabled = env.get(ENV_ENABLED) == "1"
    real = env.get(ENV_REAL) or ""
    if enabled and candidate:
        if not real:
            _warn_once("no-real", f"{ENV_ENABLED}=1 but {ENV_REAL} is unset; "
                                  "GitHub CLI calls are not being counted")
        elif is_launcher(candidate):
            return Resolution(_launch_argv(real), True, True)
        else:
            same_real = _same_file(candidate, real)
            if same_real:
                return Resolution(_launch_argv(real), True, True)
            if same_real is None:
                _warn_once("stat:" + real,
                           f"cannot compare {candidate} with the pinned {ENV_REAL}={real} "
                           "(unreadable); this call runs uncounted")
    if skip_launcher:
        while candidate is not None and is_launcher(candidate):
            candidate = next(candidates, None)
    if candidate is None:
        return Resolution(["gh"], False, False)
    return Resolution(_launch_argv(candidate), False, True)


# --- Classification -----------------------------------------------------------

def _api_tokens(args):
    """(flag, value) for each flag of a `gh api` argv tail, with None for a
    value it does not take or have, and (None, token) for each positional."""
    rest = iter(args)
    for tok in rest:
        name, eq, value = tok.partition("=")
        if not tok.startswith("-"):
            yield None, tok
        elif name in API_VALUE_FLAGS and not eq:
            yield name, next(rest, "")
        else:
            yield name, value if eq else None


def _api_endpoint_and_access(args):
    endpoint, method, has_body, query_mutates = None, None, False, False
    for name, value in _api_tokens(args):
        if name is None:
            endpoint = value if endpoint is None else endpoint
        elif name in ("-X", "--method"):
            method = value.upper()
        elif name in API_BODY_FLAGS:
            has_body = True
            if value.startswith("query=") and "mutation" in value:
                query_mutates = True
    if endpoint == "graphql":
        return "graphql_api", "write" if query_mutates else "read"
    if endpoint and _SEARCH_ENDPOINT_RE.match(endpoint):
        return "other", "unknown"
    if method is None:
        method = "POST" if has_body else "GET"
    return "rest", "read" if method in ("GET", "HEAD") else "write"


def classify(args):
    """(route, access) for one `gh` argv tail; the argv itself is never kept."""
    if not args:
        return "other", "unknown"
    head = args[0]
    if head in ("pr", "issue"):
        verb = args[1] if len(args) > 1 else ""
        if verb in GRAPHQL_READ_VERBS:
            return "graphql", "read"
        if verb in GRAPHQL_WRITE_VERBS:
            return "graphql", "write"
        return "other", "unknown"
    if head == "api":
        return _api_endpoint_and_access(args[1:])
    if head in REST_VERBS:
        verb = args[1] if len(args) > 1 else ""
        for verbs, access in zip(REST_VERBS[head], ("read", "write")):
            if verb in verbs:
                return "rest", access
    return "other", "unknown"


def paginates(args):
    """Whether one `gh` argv tail asks `gh api` for every page."""
    return args[:1] == ["api"] and any(
        name == "--paginate" and (value is None or value.lower() not in ("false", "f", "0"))
        for name, value in _api_tokens(args[1:]))


def bucket(route, access):
    if route == "graphql":
        return {"read": "graphql_read", "write": "graphql_write"}.get(access, "other")
    return route if route in ("graphql_api", "rest") else "other"


# --- Events -------------------------------------------------------------------

def actor_of(env):
    return env.get(ENV_ACTOR) or env.get("FLEET_ROLE") or "unknown"


def agent_of(env):
    return os.path.basename((env.get("FLEET_ASSIGNED_WORKTREE") or "").rstrip("/\\")) or "none"


def record(args, env=None, now=None):
    """Write one event for a counted attempt. Never raises: a failed write is
    reported once on stderr and the command still runs."""
    env = os.environ if env is None else env
    root = env.get(ENV_EVENT_ROOT)
    if not root:
        _warn_once("no-root", f"{ENV_ENABLED}=1 but {ENV_EVENT_ROOT} is unset; not counted")
        return None
    ts = time.time() if now is None else now
    args = list(args)
    route, access = classify(args)
    event = {
        "ts": dt.datetime.fromtimestamp(ts, dt.timezone.utc).strftime("%Y-%m-%dT%H:%M:%S.%fZ"),
        "actor": actor_of(env),
        "runtime": env.get("FLEET_RUNTIME") or "none",
        "route": route,
        "access": access,
        "identity": current_identity(env),
        "agent": agent_of(env),
        "paginated": paginates(args),
    }
    hour_dir = Path(root) / time.strftime(HOUR_FORMAT, time.gmtime(ts))
    name = f"{int(ts * 1000)}-{os.getpid()}-{random.getrandbits(32):08x}.json"
    tmp = hour_dir / f".{name}.tmp"
    try:
        hour_dir.mkdir(parents=True, exist_ok=True)
        with open(tmp, "w", encoding="utf-8", newline="\n") as fh:
            json.dump(event, fh, sort_keys=True)
            fh.write("\n")
        os.replace(tmp, hour_dir / name)
    except OSError as exc:
        _warn_once("write", f"cannot write an accounting event under {root}: {exc}")
        try:
            tmp.unlink()
        except OSError:
            pass
        return None
    if random.randrange(PRUNE_ONE_IN) == 0:
        prune(root, ts)
    return hour_dir / name


def _hour_start(name):
    try:
        return dt.datetime.strptime(name, HOUR_FORMAT).replace(tzinfo=dt.timezone.utc).timestamp()
    except ValueError:
        return None


def prune(root, now=None, retention_hours=RETENTION_HOURS):
    """Remove hour directories that ended more than `retention_hours` ago.
    Only whole, closed hours go; the current hour and unparseable names stay."""
    now = time.time() if now is None else now
    cutoff = now - retention_hours * 3600
    removed = []
    try:
        entries = list(Path(root).iterdir())
    except OSError:
        return removed
    for entry in entries:
        start = _hour_start(entry.name)
        if start is None or not entry.is_dir() or start + 3600 > cutoff:
            continue
        shutil.rmtree(entry, ignore_errors=True)
        removed.append(entry.name)
    return removed


def iter_events(root, since, until, strict=False):
    """Complete events with since <= ts < until (aware datetimes). Hidden temp
    files, non-JSON, and malformed events are skipped. `strict` raises the
    OSError of a read that would leave events out: any failure on the root, and
    below it all but an entry that is gone or an hour that is no directory."""
    lo, hi = since.timestamp(), until.timestamp()
    try:
        entries = sorted(Path(root).iterdir())
    except OSError:
        if strict:
            raise
        return
    for entry in entries:
        start = _hour_start(entry.name)
        if start is None or start + 3600 <= lo or start >= hi:
            continue
        # A concurrent writer's prune() can remove the shard at any point here.
        try:
            paths = sorted(entry.iterdir())
        except (FileNotFoundError, NotADirectoryError):
            continue
        except OSError:
            if strict:
                raise
            continue
        for path in paths:
            if path.name.startswith(".") or not path.name.endswith(".json"):
                continue
            try:
                event = json.loads(path.read_text(encoding="utf-8"))
                ts = dt.datetime.fromisoformat(event["ts"].replace("Z", "+00:00")).timestamp()
            except (FileNotFoundError, ValueError, KeyError, TypeError, AttributeError):
                continue
            except OSError:
                if strict:
                    raise
                continue
            if lo <= ts < hi:
                yield event


def summarize(events):
    """Per-actor bucket counts; every row's `total` is the sum of its buckets."""
    rows = {}
    for event in events:
        actor = str(event.get("actor") or "unknown")
        row = rows.setdefault(actor, {b: 0 for b in BUCKETS})
        row[bucket(event.get("route"), event.get("access"))] += 1
    for row in rows.values():
        row["total"] = sum(row[b] for b in BUCKETS)
    return rows


def _number(value):
    """`value` when it is a finite number, else None."""
    return value if type(value) in (int, float) and math.isfinite(value) else None


def _utc(epoch):
    return dt.datetime.fromtimestamp(epoch, dt.timezone.utc)


def _core_attempts(event_root, identity, since, until):
    """What this host recorded on one identity's core quota, as text."""
    no_accounting = "this host has no gh accounting"
    if not event_root:
        return no_accounting
    try:
        events = list(iter_events(event_root, since, until, strict=True))
    except (FileNotFoundError, NotADirectoryError):
        return no_accounting
    except OSError as exc:
        return f"the gh command attempts are unavailable (unreadable accounting: {exc.strerror})"
    total = paging = unidentified = 0
    by_source = {}
    for event in events:
        if bucket(event.get("route"), event.get("access")) != "rest":
            continue
        if event.get("identity") not in ("user", "app"):
            unidentified += 1
            continue
        if event["identity"] != identity:
            continue
        total += 1
        paging += event.get("paginated") is True
        agent = event.get("agent") or "none"
        source = f"worktree {agent}" if agent != "none" else f"actor {event.get('actor')}"
        by_source[source] = by_source.get(source, 0) + 1
    text = (f"this host recorded {total} gh command attempts "
            "(one attempt can be zero, one or many requests)")
    if total:
        source, most = min(by_source.items(), key=lambda item: (-item[1], item[0]))
        text += f", {paging} of them paging, most from {source} ({most})"
    if unidentified:
        text += f"; {unidentified} more carry no identity"
    return text


def describe_core_window(sample, event_root):
    """One line on a core quota sample: the requests the limiter counted in its
    window, and the command attempts recorded here between that window's start
    and the sample. The two are different units and are never compared."""
    if not isinstance(sample, dict) or sample.get("rateLimitType") != "github_core" \
            or sample.get("identity") not in ("user", "app"):
        return "the reading that closed the gate is unavailable"
    limit, remaining = _number(sample.get("limit")), _number(sample.get("remaining"))
    counted = ("the limiter's request count is unavailable" if limit is None or remaining is None
               else f"the limiter counted {int(limit - remaining)} of {int(limit)} requests")
    reset = _number(reset_epoch(sample.get("resetsAt")))
    observed = _number(sample.get("observed_at"))
    if reset is None or observed is None or reset - CORE_WINDOW_SECONDS >= observed:
        return f"{counted}; the gh command attempts are unavailable (no usable window)"
    since, until = _utc(reset - CORE_WINDOW_SECONDS), _utc(observed)
    attempts = _core_attempts(event_root, sample["identity"], since, until)
    return f"{since:%Y-%m-%dT%H:%M:%SZ} to {until:%Y-%m-%dT%H:%M:%SZ}: {counted}; {attempts}"


# --- Launch helpers -------------------------------------------------------------

def argv(args, override_var=None, env=None, *, stdin=None):
    """The full argv for `gh <args>`, counting the attempt when accounted.
    `stdin` is the payload the caller will feed the call, if any. Raises
    LabelRefused, an OSError, for a call `fleet_label_guard` refuses."""
    args = list(args)
    fleet_label_guard.require(args, stdin, env)
    res = resolve(override_var, env)
    if not res.accounted:
        return res.argv + args
    record(args, env)
    if os.name != "nt":
        # The POSIX pin is the token shim, which hands an unmarked call to the
        # launcher for counting; this one is counted already. `env` exec's gh
        # in place, so no extra process outlives the launch.
        return ["/usr/bin/env", f"{LAUNCH_DEPTH_VAR}=1", *res.argv, *args]
    return res.argv + args


def comment_args(kind, *args):
    return [kind, "comment", *args]


def run(args, override_var=None, env=None, *, once=False, before_launch=None, **kwargs):
    """`subprocess.run` of `gh <args>` through the resolver. `env`, when given,
    is the child's whole environment. `before_launch()` is called with the
    command resolved and counted, so nothing but the launch follows it; what it
    raises keeps the command from starting. A comment may take several launches
    and accepts none."""
    if args[:2] in (["issue", "comment"], ["pr", "comment"]):
        if before_launch is not None:
            raise ValueError("before_launch: a comment is not one launch")
        return fleet_gh_fallback.post_comment(args, override_var, env, once=once, **kwargs)
    command = argv(args, override_var, env, stdin=kwargs.get("input"))
    if before_launch is not None:
        before_launch()
    return subprocess.run(command, env=env, **kwargs)


# --- The merge-hold tool's label write -------------------------------------------

def write_hold_label(repo, number, label, on, **kwargs):
    """Put `label` on one pull request, or take it off, for `fleet_merge_hold`,
    which has checked that the caller may. Returns the CompletedProcess.

    `fleet_label_guard` refuses this write to a dispatched session wherever it
    arrives as a `gh` argv, so for one the call is built and started here, past
    the guard. It covers one hold's own label on one pull request and raises
    LabelRefused for anything else. Whoever is not dispatched meets no guard,
    and may take off a label that names no record too."""
    path = f"repos/{repo}/issues/{number}/labels"
    args = (["api", "-X", "POST", path, "-f", f"labels[]={label}"] if on
            else ["api", "-X", "DELETE", f"{path}/{quote(label, safe='')}"])
    if not fleet_label_guard.dispatched():
        return run(args, **kwargs)
    if not (_SLUG_RE.fullmatch(repo) and type(number) is int and number > 0
            and fleet_label_guard.RECORD_LABEL.fullmatch(label)):
        raise fleet_label_guard.LabelRefused(
            f"{label!r} on {repo}#{number} is not one hold's label on one pull request")
    return _run_unguarded(args, **kwargs)


def _run_unguarded(args, **kwargs):
    """`run` for a call `write_hold_label` built: the same resolution and one
    event, then the CLI itself. The token shim would ask the guard again, so it
    is passed over and its choice of token is made here."""
    env = dict(os.environ)
    res = resolve(env=env)
    prefix = res.argv
    if _is_fleet_wrapper(prefix[0]):
        cli = next((path for path in _path_candidates(env) if not _is_fleet_wrapper(path)), None)
        if cli is None:
            raise FileNotFoundError("no gh on PATH behind the fleet's own")
        prefix = _launch_argv(cli)
    if res.accounted:
        record(args, env)
        env[LAUNCH_DEPTH_VAR] = "1"
    if not _drop_tokens_of_user(env):
        _refresh_app_token(env, kwargs.get("timeout"))
    return subprocess.run([*prefix, *args], env=env, **kwargs)


def _is_fleet_wrapper(path):
    """Whether a `gh` is the token shim or the accounting launcher, of this
    clone or of another."""
    here = Path(os.path.realpath(path)).parent
    fleet_dir = here.parent if here.name == LAUNCHER_PATH.parent.name else here
    return (fleet_dir / Path(__file__).name).is_file()


def _drop_tokens_of_user(env):
    """The token shim's user-identity arm: whether `env` selects that identity,
    whose credentials are gh's own and no inherited token."""
    if env.get("FLEET_GH_IDENTITY") != "user":
        return False
    env.pop("GH_TOKEN", None)
    env.pop("GITHUB_TOKEN", None)
    return True


def _refresh_app_token(env, timeout=None):
    """The token shim's other arm: a fresh installation token in place of the
    inherited one, which stays when none can be minted."""
    if env.get("FLEET_GH_SHIM") == "0" or not env.get("GH_TOKEN", "").startswith("ghs_"):
        return
    try:
        fresh = subprocess.run(["fleet-gh-token"], stdin=subprocess.DEVNULL,
                               stdout=subprocess.PIPE, stderr=subprocess.DEVNULL,
                               encoding="utf-8", timeout=timeout).stdout.strip()
    except (OSError, subprocess.SubprocessError):
        return
    if fresh:
        env["GH_TOKEN"] = fresh


def load_pages(text):
    """The JSON a `gh api --paginate` read printed. gh either merges an
    endpoint's array pages into one document or prints one document per page,
    depending on its version; both come back as the one flat list. A lone
    document is returned as it is. Raises ValueError on anything else."""
    decoder = json.JSONDecoder()
    docs, pos = [], 0
    text = text.strip()
    while pos < len(text):
        doc, pos = decoder.raw_decode(text, pos)
        docs.append(doc)
        while pos < len(text) and text[pos].isspace():
            pos += 1
    if len(docs) == 1:
        return docs[0]
    if not docs or not all(isinstance(doc, list) for doc in docs):
        raise ValueError(f"expected one JSON document or array pages, got {len(docs)} documents")
    return [row for page in docs for row in page]


def rest_reader(slug, *, bounded_read=None):
    """`read(path)`: `repos/<slug>/<path>`, every page, as parsed JSON. None
    when the read fails, unless bounded_read supplies its own failure policy."""
    def read(path):
        args = ["api", f"repos/{slug}/{path}", "--paginate"]
        if bounded_read is not None:
            return bounded_read(args, load_pages, github=True)
        result = run(args,
                     capture_output=True, text=True, encoding="utf-8")
        if result.returncode != 0:
            return None
        try:
            return load_pages(result.stdout)
        except ValueError:
            return None
    return read


def _launch_depth(env):
    try:
        return max(0, int(env.get(LAUNCH_DEPTH_VAR) or 0))
    except ValueError:
        return 0


def launch(args, env=None):
    """The shell launcher: resolve, count, run with inherited stdio, return the
    child's status. A missing gh is bash's own 127; a call that has already
    passed through the launcher MAX_LAUNCH_DEPTH times is refused with 126."""
    env = os.environ if env is None else env
    depth = _launch_depth(env)
    if depth >= MAX_LAUNCH_DEPTH:
        print(f"gh: the fleet launcher was re-entered {depth} times for one call: the gh "
              f"it delegates to ({env.get(ENV_REAL) or 'first on PATH'}) leads back to "
              "the launcher; refusing to loop", file=sys.stderr)
        return 126
    stdin = None
    if fleet_label_guard.dispatched(env) and fleet_label_guard.wants_stdin(args):
        stdin = tempfile.TemporaryFile()
        shutil.copyfileobj(sys.stdin.buffer, stdin)
        stdin.seek(0)
    refused = fleet_label_guard.refusal(args, stdin.read() if stdin else None, env)
    if refused:
        print(refused, file=sys.stderr)
        return 1
    if stdin:
        stdin.seek(0)
    res = resolve(env=env, skip_launcher=True)
    if not res.found:
        print("gh: command not found", file=sys.stderr)
        return 127
    if res.accounted:
        record(args, env)
    full = res.argv + list(args)
    child_env = {**env, LAUNCH_DEPTH_VAR: str(depth + 1)}
    # Applied here too: on native Windows the pin is gh.exe itself, so a pane's
    # shell call never reaches the shim.
    _drop_tokens_of_user(child_env)
    if os.name != "nt":
        sys.stdout.flush()
        if stdin:
            os.dup2(stdin.fileno(), 0)
        try:
            os.execve(full[0], full, child_env)
        except OSError as exc:
            print(f"gh: {exc}", file=sys.stderr)
            return 126
    # Native Windows has no exec: os.exec* spawns and returns to the caller at
    # once, so the parent's status would stand in for the child's. Run the
    # child on the inherited handles and hand its exact status back.
    try:
        return subprocess.run(full, env=child_env, stdin=stdin).returncode
    except OSError as exc:
        print(f"gh: {exc}", file=sys.stderr)
        return 126


def main(argv_in):
    if len(argv_in) >= 2 and argv_in[1] == "launch":
        return launch(argv_in[2:])
    if len(argv_in) == 3 and argv_in[1] == "attempts":
        try:
            sample = json.loads(argv_in[2])
        except ValueError:
            sample = None
        print(describe_core_window(sample, os.environ.get(ENV_EVENT_ROOT)))
        return 0
    print("usage: fleet_github.py launch <gh args...>\n"
          "       fleet_github.py attempts <core quota sample, as JSON>", file=sys.stderr)
    return 2


if __name__ == "__main__":
    sys.exit(main(sys.argv))
