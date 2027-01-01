"""The reservation that lets one host, once, re-run a cancelled workflow run.

GitHub's re-run call takes no condition, so the limit is a git ref of the engine
repository, `refs/fleet/rerun/<head sha>/<workflow file>`. Git creates a ref
only if it does not exist, so of all the hosts that ask, one succeeds. The ref
points at a blob that says who reserved what. Nothing moves or deletes it: one
reservation allows one call, whatever became of that call.
"""

import base64
import json
import os
import subprocess
import uuid
from typing import NamedTuple

from fleet_gate_reader import GREEN_CONCLUSIONS, Unreadable, gh_api
from fleet_owed_workflows import WORKFLOW_DIR, newest_pull_request_runs

REF_ROOT = "refs/fleet/rerun"
REFS_PER_PAGE = 100
GIT_TIMEOUT_SECONDS = 30


class Reservation(NamedTuple):
    pr: int
    run: int
    host: str
    at: str


class GitError(Exception):
    pass


def ref(sha, workflow):
    return f"{REF_ROOT}/{sha}/{workflow.rsplit('/', 1)[-1]}"


def on_head(slug, sha):
    """By workflow path, each reservation made on a head: a `Reservation`, or the
    `Unreadable` when its ref points at anything else. Every host's count, and so
    do those of a workflow that GitHub lists no check for. Unreadable when GitHub
    does not list them all."""
    prefix = f"{REF_ROOT}/{sha}/"
    rows = gh_api(f"repos/{slug}/git/matching-refs/{prefix.removeprefix('refs/')}"
                  f"?per_page={REFS_PER_PAGE}")
    if not isinstance(rows, list) or len(rows) >= REFS_PER_PAGE:
        raise Unreadable(f"the reservations on head {sha[:9]} are not all listed")
    try:
        oids = {row["ref"].removeprefix(prefix): row["object"]["sha"] for row in rows}
    except (LookupError, TypeError, AttributeError) as exc:
        raise Unreadable(f"the reservations on head {sha[:9]}: {type(exc).__name__}") from exc
    return {f"{WORKFLOW_DIR}/{name}": _reservation(slug, name, oid)
            for name, oid in sorted(oids.items())}


def _reservation(slug, name, oid):
    try:
        row = json.loads(base64.b64decode(gh_api(f"repos/{slug}/git/blobs/{oid}")["content"]))
        return Reservation(int(row["pr"]), int(row["run"]), str(row["host"]), str(row["at"]))
    except Unreadable as exc:
        return exc
    except (LookupError, TypeError, ValueError) as exc:
        return Unreadable(f"{name} is not a reservation: {type(exc).__name__}")


def unanswered(slug, sha, runs):
    """The reservations of `on_head` whose workflow has not passed since, by
    `runs`, the head's runs. A list older than the reservation reads as not
    passed."""
    passed = {path: run["id"] for path, run in newest_pull_request_runs(runs).items()
              if (run.get("conclusion") or "").upper() in GREEN_CONCLUSIONS}
    return {path: held for path, held in on_head(slug, sha).items()
            if isinstance(held, Unreadable) or passed.get(path, 0) < held.run}


def _git(root, *args, payload=None):
    try:
        return subprocess.run(
            ["git", "-C", str(root), *args], input=payload, text=True, capture_output=True,
            check=True, timeout=GIT_TIMEOUT_SECONDS,
            env={**os.environ, "GIT_TERMINAL_PROMPT": "0"}).stdout.strip()
    except subprocess.CalledProcessError as exc:
        last = (exc.stderr or "").strip().splitlines()[-1:] or [f"exit {exc.returncode}"]
        raise GitError(f"git {args[0]}: {last[0]}") from exc
    except (OSError, subprocess.SubprocessError) as exc:
        raise GitError(f"git {args[0]}: {type(exc).__name__}") from exc


def take(root, sha, workflow, reservation):
    """True when this call created the ref through the clone at `root`, False
    when another holds it. Unreadable when neither is known."""
    name = ref(sha, workflow)
    # A push of the blob a ref already points at succeeds, so no two attempts
    # may write the same one.
    body = json.dumps({**reservation._asdict(), "nonce": uuid.uuid4().hex}, sort_keys=True)
    try:
        oid = _git(root, "hash-object", "-w", "--stdin", payload=body + "\n")
    except GitError as exc:
        raise Unreadable(f"no reservation was made: {exc}") from exc
    try:
        # An empty expected value: the ref must not exist.
        _git(root, "push", f"--force-with-lease={name}:", "origin", f"{oid}:{name}")
        return True
    except GitError as pushed:
        # A push that failed here may still have reached the remote.
        try:
            row = _git(root, "ls-remote", "--refs", "origin", name)
        except GitError as exc:
            raise Unreadable(f"the reservation has no answer: {pushed}; {exc}") from exc
        if not row:
            raise Unreadable(f"no reservation was made: {pushed}") from pushed
        return row.split()[0] == oid
