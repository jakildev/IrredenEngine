#!/usr/bin/env python3
"""GitHub-backed incident tracking for workflows that are red on master."""

from __future__ import annotations

import json
import os
import re
import subprocess
import tempfile
import time
import uuid
from pathlib import Path

if os.name == "nt":
    import msvcrt
else:
    import fcntl

import fleet_github
import fleet_master_reading
import fleet_public_text
import fleet_trust
from fleet_merge_class import SUITE_WORKFLOW

ENGINE_REPO = "jakildev/IrredenEngine"
TRACKER_LABEL = "fleet:master-red"
ALERT_PREFIX = "scout-master-ci-"
EVENT_MARKER_RE = re.compile(
    r"<!-- fleet-master-ci (?:run=(?P<run>\d+)(?: commit=(?P<commit>[0-9a-fA-F]{7,64}))?"
    r"|host=(?P<host>[0-9a-fA-F]{7,64})) conclusion=(?P<conclusion>red|green)"
    r"(?: repeats=(?P<repeats>[^ ]*))? -->"
)
WRITER_MARKER_RE = re.compile(r"<!-- fleet-master-ci writer=([0-9a-f]+) -->")
WRITER_ID_RE = re.compile(r"[0-9a-f]{12}")
WORKFLOW_MARKER_RE = re.compile(r"<!-- fleet-master-ci workflow=([^ ]+) -->")
COMMIT_RE = re.compile(r"commit `([0-9a-fA-F]{7,64})`")
SUITES_RE = {
    "red": re.compile(r"^Failed suites: (.+)$", re.MULTILINE),
    "green": re.compile(r"^Failed suites that pass: (.+)$", re.MULTILINE),
}
OWN_SUITES_RE = re.compile(r"^Failed suites in this host's own reading: (.+)$", re.MULTILINE)
CULPRIT_MARKER_RE = re.compile(r"<!-- fleet-master-red culprit=([0-9a-f]{7,64}|none) -->")
CULPRIT_WRITER_RE = re.compile(r"<!-- fleet-master-red writer=([0-9a-f]+) -->")
SUITES_ANNOTATION_TITLE = "fleet-tests failed suites"
# Where a red stands against the evidence on an incident.
STANDS = "stands"
SETTLED = "settled"
UNTOLD = "untold"
GH_TIMEOUT = 30
LOCK_WAIT_SECONDS = 10


class MasterCiError(RuntimeError):
    """A read or write miss that must leave the master-CI lane due."""


class LockHeld(MasterCiError):
    """Another process on this host has the lock."""


class TrackerUpdate:
    __slots__ = ("issue", "applied", "stale")

    def __init__(self, issue: int | None, applied: bool, stale: bool = False):
        self.issue = issue
        self.applied = applied
        self.stale = stale


def _fleet_root() -> Path:
    return Path(os.environ.get("HOME") or Path.home()) / ".fleet"


def _state_dir() -> Path:
    return Path(os.environ.get("FLEET_STATE_DIR") or _fleet_root() / "state")


def writer_id(state_dir: Path) -> str:
    """This host's name on the posts it makes. Random, because a tracker is
    public and two hosts can share a platform; kept beside the tracker locks,
    because one id must mean one lock."""
    path = Path(state_dir) / "master-ci-locks" / "writer"

    def saved() -> str:
        try:
            text = path.read_text(encoding="utf-8").strip()
        except OSError:
            return ""
        return text if WRITER_ID_RE.fullmatch(text) else ""

    known = saved()
    if known:
        return known
    with _TrackerLock("writer-id", state_dir, LOCK_WAIT_SECONDS):
        if not saved():
            _write_alert(path, uuid.uuid4().hex[:12] + "\n")
        return saved()


def _try_advisory_lock(handle) -> bool:
    try:
        if os.name == "nt":
            handle.seek(0)
            msvcrt.locking(handle.fileno(), msvcrt.LK_NBLCK, 1)
        else:
            fcntl.flock(handle.fileno(), fcntl.LOCK_EX | fcntl.LOCK_NB)
    except OSError:
        return False
    return True


def _unlock_advisory(handle) -> None:
    if os.name == "nt":
        handle.seek(0)
        msvcrt.locking(handle.fileno(), msvcrt.LK_UNLCK, 1)
    else:
        fcntl.flock(handle.fileno(), fcntl.LOCK_UN)


class _TrackerLock:
    def __init__(self, workflow: str, state_dir: Path, wait_seconds: float):
        key = re.sub(r"[^A-Za-z0-9_.-]", "_", workflow)
        self.path = Path(state_dir) / "master-ci-locks" / f"{key}.lock"
        self.wait_seconds = wait_seconds
        self.handle = None

    def __enter__(self):
        deadline = time.monotonic() + self.wait_seconds
        self.path.parent.mkdir(parents=True, exist_ok=True)
        self.handle = self.path.open("a+b", buffering=0)
        if self.path.stat().st_size == 0:
            self.handle.write(b"\0")
        while True:
            if _try_advisory_lock(self.handle):
                return self
            if time.monotonic() >= deadline:
                self.handle.close()
                self.handle = None
                raise LockHeld(
                    f"master-ci tracker lock for {self.path.stem} is held"
                )
            time.sleep(0.05)

    def __exit__(self, *_args):
        if self.handle is not None:
            _unlock_advisory(self.handle)
            self.handle.close()
            self.handle = None


def tool_lock(tool: str, state_dir: Path, wait_seconds: float = 0) -> _TrackerLock:
    """One run of `tool` on this host at a time. Raises LockHeld after `wait_seconds`."""
    return _TrackerLock(tool, state_dir, wait_seconds)


def alert_path(alerts_dir: Path, workflow: str) -> Path:
    return Path(alerts_dir) / f"{ALERT_PREFIX}{workflow}"


def render_alert(workflow: str, run: dict, issue: int) -> str:
    def field(key: str) -> str:
        return str(run.get(key) or "unknown").replace("\n", " ")

    return (
        f"master CI red: {workflow}\n"
        f"workflow={workflow}\n"
        f"run={field('databaseId')}\n"
        f"sha={field('headSha')}\n"
        f"created_at={field('createdAt')}\n"
        f"url={field('url')}\n"
        f"issue={issue}\n"
    )


def parse_alert(text: str) -> dict:
    lines = text.splitlines()
    if not lines or not lines[0].startswith("master CI red: "):
        raise ValueError("missing master-CI alert header")
    fields = {}
    for line in lines[1:]:
        key, separator, value = line.partition("=")
        if separator:
            fields[key] = value
    workflow = fields.get("workflow")
    if not workflow:
        raise ValueError("missing workflow")
    issue = fields.get("issue")
    if issue:
        try:
            fields["issue"] = int(issue)
        except ValueError as exc:
            raise ValueError("invalid issue") from exc
    else:
        fields["issue"] = None
    return fields


def _write_alert(path: Path, payload: str) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    handle = tempfile.NamedTemporaryFile(
        mode="w", encoding="utf-8", dir=path.parent, delete=False
    )
    try:
        with handle:
            handle.write(payload)
        os.replace(handle.name, path)
    finally:
        try:
            os.unlink(handle.name)
        except OSError:
            pass


def read_alerts(alerts_dir: Path) -> dict[str, dict]:
    alerts = {}
    try:
        paths = Path(alerts_dir).glob(f"{ALERT_PREFIX}*")
        for path in paths:
            payload = parse_alert(path.read_text(encoding="utf-8"))
            alerts[payload["workflow"]] = payload
    except (OSError, UnicodeDecodeError, ValueError):
        return {}
    return alerts


def alerted_issues(alerts_dir: Path) -> set[int] | None:
    """Tracker numbers the standing alerts name, or None when the set is
    unknown: the directory or an alert cannot be read, or an alert names no
    tracker. Unlike `read_alerts`, an empty result means master is green."""
    issues = set()
    try:
        names = os.listdir(alerts_dir)
    except FileNotFoundError:
        return issues
    except OSError:
        return None
    for name in names:
        if not name.startswith(ALERT_PREFIX):
            continue
        try:
            payload = parse_alert((Path(alerts_dir) / name).read_text(encoding="utf-8"))
        except (OSError, UnicodeDecodeError, ValueError):
            return None
        if not payload["issue"]:
            return None
        issues.add(payload["issue"])
    return issues


def _run(args: list[str], env: dict | None = None) -> subprocess.CompletedProcess:
    try:
        result = fleet_github.run(
            args, env=env, capture_output=True, text=True, timeout=GH_TIMEOUT
        )
    except (OSError, subprocess.SubprocessError, ValueError) as exc:
        raise MasterCiError(f"gh {' '.join(args[:2])}: {type(exc).__name__}: {exc}") from exc
    if result.returncode != 0:
        detail = (result.stderr or "").strip()[:300]
        raise MasterCiError(f"gh {' '.join(args[:2])}: exit {result.returncode}: {detail}")
    return result


def _json(args: list[str]):
    result = _run(args)
    try:
        return json.loads(result.stdout)
    except (TypeError, ValueError) as exc:
        raise MasterCiError(f"gh {' '.join(args[:2])}: unreadable JSON: {exc}") from exc


def _rest_list(endpoint: str, key: str | None = None) -> list[dict]:
    pages = _json(["api", "--paginate", "--slurp", endpoint])
    if not isinstance(pages, list):
        raise MasterCiError(f"{endpoint}: unexpected REST page shape")
    rows = []
    for page in pages:
        if key is None:
            values = page
        elif isinstance(page, dict):
            values = page.get(key)
        else:
            values = None
        if not isinstance(values, list) or any(not isinstance(row, dict) for row in values):
            raise MasterCiError(f"{endpoint}: unexpected REST row shape")
        rows.extend(values)
    return rows


# The job of ratchet-tree.yml, whose steps are each named for the ratchet they
# run. The runner's own steps and Checkout start with a capital letter.
RATCHET_JOB = "ratchet-tree"
RATCHET_STEP_RE = re.compile(r"[a-z][a-z0-9-]*")


def _failed_names(job: dict) -> list[str]:
    """What a failed job is called in an incident: the red ratchets of the
    ratchet job, and otherwise the job's own name."""
    name = str(job.get("name") or "unknown")
    if name != RATCHET_JOB:
        return [name]
    failed = [
        str(step.get("name") or "") for step in job.get("steps") or []
        if step.get("conclusion") == "failure"
    ]
    return [step for step in failed if RATCHET_STEP_RE.fullmatch(step)] or [name]


def failed_run_details(run_id: int) -> dict:
    jobs = _rest_list(
        f"repos/{ENGINE_REPO}/actions/runs/{run_id}/jobs?per_page=100", "jobs"
    )
    failed = [job for job in jobs if job.get("conclusion") == "failure"]
    suites = []
    for job in failed:
        job_id = job.get("id")
        if not isinstance(job_id, int):
            raise MasterCiError("failed job is missing its id")
        annotations = _rest_list(
            f"repos/{ENGINE_REPO}/check-runs/{job_id}/annotations?per_page=100"
        )
        for annotation in annotations:
            if annotation.get("title") == SUITES_ANNOTATION_TITLE:
                suites.extend(str(annotation.get("message") or "").split())
    return {
        "failed_jobs": [name for job in failed for name in _failed_names(job)],
        "failed_suites": suites,
        "has_skipped_job": any(job.get("conclusion") == "skipped" for job in jobs),
    }


def _workflow_marker(workflow: str) -> str:
    return f"<!-- fleet-master-ci workflow={workflow} -->"


def incident_workflow(issue: dict) -> str | None:
    """The workflow a red-master incident is for, or None when its body does
    not carry exactly one workflow marker. Whose body it is, the caller judges."""
    names = set(WORKFLOW_MARKER_RE.findall(str(issue.get("body") or "")))
    return names.pop() if len(names) == 1 else None


def _run_marker(run: dict, conclusion: str) -> str:
    return f"<!-- fleet-master-ci run={int(run['databaseId'])} conclusion={conclusion} -->"


def _host_marker(commit: str, conclusion: str) -> str:
    return f"<!-- fleet-master-ci host={commit} conclusion={conclusion} -->"


def _repeat_marker(source: str, conclusion: str, suites) -> str:
    """A reading that repeats the evidence, as a marker on a post about another
    commit: it names its own commit, and the suites it failed. A host green
    names the failed suites it answers."""
    return (f"<!-- fleet-master-ci {source} conclusion={conclusion} "
            f"repeats={','.join(sorted(suite_names(suites)))} -->")


def _evidence(workflow: str, run: dict, details: dict, conclusion: str) -> str:
    sha = str(run.get("headSha") or "unknown")
    url = str(run.get("url") or "unknown")
    marker = _run_marker(run, conclusion)
    if conclusion == "green":
        return f"{marker}\n\nMaster is green at commit `{sha}`. Run: {url}\n"
    jobs = details.get("failed_jobs") or []
    suites = details.get("failed_suites") or []
    lines = [
        marker,
        "",
        f"`{workflow}` is red on master at commit `{sha}`.",
        f"Run: {url}",
        f"Failed jobs: {', '.join(f'`{name}`' for name in jobs) if jobs else '(none reported)'}",
    ]
    if suites:
        lines.append(f"Failed suites: {', '.join(f'`{suite}`' for suite in suites)}")
    else:
        lines.append("Failed suites: no suite annotation was reported.")
    return "\n".join(lines) + "\n"


def _host_evidence(workflow: str, reading: dict, conclusion: str, answers=()) -> str:
    """A host reading as a post. A green names the failed suites it `answers`. A
    red whose `failed_suites` count other hosts' readings of the commit names the
    `own_suites` of this one apart."""
    commit = str(reading["commit"])
    marker = _host_marker(commit, conclusion)
    if conclusion == "green":
        return (
            f"{marker}\n\nMaster is green at commit `{commit}` from a fleet-host reading.\n"
            f"Failed suites that pass: {', '.join(f'`{name}`' for name in sorted(answers))}\n"
        )
    suites = [str(name) for name in reading.get("failed_suites") or []]
    lines = [
        marker,
        "",
        f"`{workflow}` is red on master at commit `{commit}` from a fleet-host reading.",
        f"Failed suites: {', '.join(f'`{name}`' for name in suites) or '(none reported)'}",
    ]
    own = suite_names(reading.get("own_suites", suites))
    if own != suite_names(suites):
        lines.append("Failed suites in this host's own reading: "
                     + ", ".join(f"`{name}`" for name in sorted(own)))
    return "\n".join(lines) + "\n"


def suite_split_lines(shared: list[str], head_only: list[str]) -> list[str]:
    """Nested list items naming a head run's failed suites by whether master
    fails them too."""
    def row(title: str, suites: list[str]) -> str:
        return f"  - {title}: {', '.join(f'`{suite}`' for suite in suites) or 'none'}"

    return [row("Also red on master", shared), row("Red only on this head", head_only)]


def _tracker_body(workflow: str, run: dict, details: dict) -> str:
    return "\n".join([
        _workflow_marker(workflow),
        _evidence(workflow, run, details, "red").rstrip(),
        "",
        "## Resolution",
        "",
        "Fix the named failure in a pull request carrying `Closes #<this issue>`.",
        "A later green run is evidence, not resolution; only that pull request "
        "closes this incident.",
        "",
        "**Area:** master workflow " + workflow,
        "**Model:** opus",
        "",
    ])


def _host_tracker_body(workflow: str, reading: dict) -> str:
    return "\n".join([
        _workflow_marker(workflow),
        _host_evidence(workflow, reading, "red").rstrip(),
        "",
        "## Resolution",
        "",
        "Fix the named failure in a pull request carrying `Closes #<this issue>`.",
        "A later green reading is evidence, not resolution; only that pull request "
        "closes this incident.",
        "",
        "**Area:** master workflow " + workflow,
        "**Model:** opus",
        "",
    ])


def merge_label(merge: dict) -> str:
    """One merge as text. The title is a code span: a title can hold a mention."""
    title = str(merge.get("title") or "").replace("`", "'")
    number = f"#{merge['pr']} " if merge.get("pr") else ""
    return f"{number}`{title}` ({merge['sha']})"


def culprit_section(result: dict) -> str:
    """The comment fleet-master-red owns on an incident.

    `result` holds `base` (the last green merge, or None), `candidates` (oldest
    first), `culprit` (one of them, or None), `evidence` (the red and the green
    reading that name it, as text) and `reason` (why none is named).
    """
    culprit = result["culprit"]
    lines = [
        f"<!-- fleet-master-red culprit={culprit['sha'] if culprit else 'none'} -->",
        "## The merge that broke master",
        "",
    ]
    if culprit:
        red, green = result["evidence"]
        lines += [
            f"**Culprit:** {merge_label(culprit)}",
            "",
            f"- Red on that merge: {red}",
            f"- Green on its first parent: {green}",
        ]
    else:
        lines += [
            f"The culprit is not isolated yet: {result['reason']}",
            "",
            "Another comment that names a culprit replaces this one.",
        ]
    base = result["base"]
    after = (f"after the last green reading, {merge_label(base)}" if base
             else "with no green reading found before them")
    lines += ["", f"Candidates, {after}:", ""]
    lines += [f"- {merge_label(merge)}" for merge in result["candidates"]]
    return "\n".join(lines) + "\n"


def culprit_readings(post: dict | None) -> list[str]:
    """Both readings from a named section, in the order the writer emits them."""
    if not post or not post["culprit"]:
        return []
    lines = post["body"].splitlines()
    red = [line for line in lines if line.startswith("- Red on that merge: ")]
    green = [line for line in lines if line.startswith("- Green on its first parent: ")]
    return red + green if len(red) == len(green) == 1 else []


def _public_text(body: str, git_root: Path) -> None:
    findings = fleet_public_text.find_public_text(
        body, "engine", git_root=git_root
    )
    if findings:
        detail = ", ".join(fleet_public_text.format_finding(row) for row in findings)
        raise MasterCiError(f"public-text gate rejected tracker text: {detail}")


def _send_body(args: list[str], body: str, git_root: Path,
               env: dict | None = None) -> subprocess.CompletedProcess:
    _public_text(body, git_root)
    path = None
    try:
        with tempfile.NamedTemporaryFile(
            mode="w", encoding="utf-8", suffix=".md", delete=False
        ) as handle:
            handle.write(body)
            path = handle.name
        return _run([*args, "--body-file", path], env)
    finally:
        if path:
            try:
                os.unlink(path)
            except OSError:
                pass


def _trackers(workflow: str) -> list[dict]:
    endpoint = (
        f"repos/{ENGINE_REPO}/issues?state=all&labels={TRACKER_LABEL}"
        "&per_page=100&sort=created&direction=asc"
    )
    marker = _workflow_marker(workflow)
    return [
        issue for issue in _rest_list(endpoint)
        if "pull_request" not in issue and fleet_trust.opened_by_fleet(issue)
        and marker in str(issue.get("body") or "")
    ]


def open_incidents() -> list[dict]:
    """Every open incident the fleet opened: `issue` (its REST row) and `workflow`."""
    rows = _rest_list(
        f"repos/{ENGINE_REPO}/issues?state=open&labels={TRACKER_LABEL}"
        "&per_page=100&sort=created&direction=asc"
    )
    found = []
    for issue in rows:
        workflow = incident_workflow(issue)
        if workflow and "pull_request" not in issue and fleet_trust.opened_by_fleet(issue):
            found.append({"issue": issue, "workflow": workflow})
    return found


def _comments(number: int) -> list[dict]:
    return _rest_list(
        f"repos/{ENGINE_REPO}/issues/{number}/comments?per_page=100"
    )


def _posts(issue: dict, comments: list[dict]) -> list[dict]:
    """The incident and each fleet comment on it, in order."""
    return [issue, *(row for row in comments if fleet_trust.from_fleet(row))]


def _post_events(row: dict) -> list[dict]:
    """The evidence events one post records, in the order it records them. A
    `repeat` says nothing new, and its place among the posts means nothing.
    `failed_suites` are the ones a red failed, or the ones a green answers. A host
    red can count other hosts' failures there; `own_suites` are the ones its
    writer read as failed, and None on a repeat, which does not tell them apart."""
    text = str(row.get("body") or "")
    named = COMMIT_RE.search(text)
    writer = WRITER_MARKER_RE.search(text)
    suites = {
        conclusion: re.findall(r"`([^`]+)`", " ".join(line.findall(text)[:1]))
        for conclusion, line in SUITES_RE.items()
    }
    own = [name for line in OWN_SUITES_RE.findall(text)[:1]
           for name in re.findall(r"`([^`]+)`", line)] or suites["red"]
    return [
        {"source": "host" if marker["host"] else "run",
         "id": marker["host"] or int(marker["run"]),
         "conclusion": marker["conclusion"],
         "commit": marker["host"] or marker["commit"] or (named.group(1) if named else None),
         "failed_suites": suites[marker["conclusion"]] if marker["repeats"] is None
         else [name for name in marker["repeats"].split(",") if name],
         "own_suites": own if marker["repeats"] is None
         and marker["conclusion"] == "red" else None,
         "repeat": marker["repeats"] is not None,
         "marker": marker[0],
         "writer": writer[1] if writer else None,
         "post": row.get("id") or row.get("number")}
        for marker in EVENT_MARKER_RE.finditer(text)
    ]


def _event_rows(issue: dict, comments: list[dict]) -> list[dict]:
    return [event for row in _posts(issue, comments) for event in _post_events(row)]


def _news(rows: list[dict]) -> list[dict]:
    """The events in the order they were told; the last one is the standing evidence."""
    return [row for row in rows if not row["repeat"]]


def _reads_red(rows: list[dict]) -> bool:
    """Whether the standing evidence says that master is red."""
    return any(row["conclusion"] == "red" for row in _news(rows)[-1:])


def _newest_commits(rows: list[dict]) -> list[dict]:
    """The events that can hold the newest commit among `rows`: each one told,
    and the last repeat of each source and conclusion on each post. One
    writer's repeats are in commit order; those of two writers are not ordered
    against each other, and a told event can be on an older commit than the one
    before it."""
    told = {(row["commit"], row["conclusion"]): row for row in _news(rows)}
    repeats = {(row["post"], row["source"], row["conclusion"]): row
               for row in rows if row["repeat"]}
    return [*told.values(), *repeats.values()]


def _run_ids(rows: list[dict]) -> set[int]:
    return {row["id"] for row in rows if row["source"] == "run"}


def read_incident(issue: dict) -> tuple[list[dict], list[dict]]:
    """An incident's comments, and the evidence events recorded on it in order."""
    comments = _comments(int(issue["number"]))
    return comments, _event_rows(issue, comments)


def describe_latest_event(issue: dict, comments: list[dict]) -> str:
    rows = _news(_event_rows(issue, comments))
    if not rows:
        return "unreadable: no lane event marker"
    event = rows[-1]
    return f"{event['conclusion']} {event['source']} {event['id']}"


def _signed(body: str, writer: str) -> str:
    return f"{body.rstrip()}\n\n<!-- fleet-master-ci writer={writer} -->\n"


def _create_tracker(
    workflow: str, run: dict, details: dict, git_root: Path, writer: str
) -> int:
    result = _send_body([
        "issue", "create", "--repo", ENGINE_REPO,
        "--title", f"master red: {workflow}",
        "--label", TRACKER_LABEL,
        "--label", "fleet:agent-approved",
        "--label", "fleet:no-plan",
    ], _signed(_tracker_body(workflow, run, details), writer), git_root)
    url = (result.stdout or "").strip().rstrip("/")
    try:
        return int(url.rsplit("/", 1)[1])
    except (IndexError, ValueError) as exc:
        raise MasterCiError(f"issue create returned no issue number: {url!r}") from exc


def _create_host_tracker(workflow: str, reading: dict, git_root: Path, writer: str) -> int:
    result = _send_body([
        "issue", "create", "--repo", ENGINE_REPO,
        "--title", f"master red: {workflow}",
        "--label", TRACKER_LABEL,
        "--label", "fleet:agent-approved",
        "--label", "fleet:no-plan",
    ], _signed(_host_tracker_body(workflow, reading), writer), git_root)
    url = (result.stdout or "").strip().rstrip("/")
    try:
        return int(url.rsplit("/", 1)[1])
    except (IndexError, ValueError) as exc:
        raise MasterCiError(f"issue create returned no issue number: {url!r}") from exc


def _comment(number: int, body: str, git_root: Path) -> None:
    args = fleet_github.comment_args("issue", str(number), "--repo", ENGINE_REPO)
    _send_body(args, body, git_root)


def post_public_comment(number: int, body: str, git_root: Path) -> None:
    """Post engine issue/PR text after the public-repository gate passes."""
    _comment(number, body, git_root)


def _edit_post(row: dict, body: str, git_root: Path) -> None:
    """Replace the body of an incident or of one of its comments, by its REST row."""
    leaf = row["number"] if "number" in row else f"comments/{int(row['id'])}"
    _public_text(body, git_root)
    with tempfile.TemporaryDirectory() as folder:
        file = Path(folder) / "body.md"
        file.write_text(body, encoding="utf-8")
        _run(["api", "--method", "PATCH", f"repos/{ENGINE_REPO}/issues/{leaf}",
              "-F", f"body=@{file}"])


def _plain(text) -> str:
    return str(text or "").replace("\r", "").strip()


def _culprit_posts(comments: list[dict]) -> list[dict]:
    """The comments that carry a culprit section, the standing one first: one
    that names a culprit before one that does not, then the oldest. The marker
    opens a section; a comment that quotes one further down is not the tool's."""
    posts = []
    for row in comments:
        text = str(row.get("body") or "")
        marker = CULPRIT_MARKER_RE.match(text)
        if marker and fleet_trust.from_fleet(row):
            writer = CULPRIT_WRITER_RE.search(text)
            posts.append({
                "id": int(row["id"]), "body": text,
                "culprit": None if marker[1] == "none" else marker[1],
                "writer": writer[1] if writer else None,
            })
    return sorted(posts, key=lambda post: (post["culprit"] is None, post["id"]))


def standing_culprit_post(comments: list[dict]) -> dict | None:
    """The section that stands, or None. It only reads: a call to GitHub here
    would let the section change before the caller acts on it."""
    return next(iter(_culprit_posts(comments)), None)


def delete_spare_sections(comments: list[dict], writer: str) -> None:
    """Delete the sections of `writer` that do not stand. `comments` is out of
    date afterwards: read the thread again before a write that rests on it.

    A named section leaves only behind an older named one, so the oldest named
    one is never deleted, whatever the hosts read of each other."""
    for post in _culprit_posts(comments)[1:]:
        if post["writer"] == writer:
            _run(["api", "--method", "DELETE",
                  f"repos/{ENGINE_REPO}/issues/comments/{post['id']}"])


def put_culprit_section(
    number: int, body: str, git_root: Path, writer: str, confirm=lambda: None
) -> bool:
    """Publish the section, as `writer`. False when nothing is to be written.
    `confirm` is as in `apply_host_reading`.

    GitHub has no conditional edit or delete, so a section is edited and deleted
    only by its writer: anyone else would act on a body that may have changed
    since it was read. A host adds its own beside another's only to name a
    culprit where none is named; the other host then removes the one it wrote.
    The thread is read here, because a search can take minutes, and again after
    the write, because another host can write at the same time. Spare sections
    are deleted last, so nothing comes between that first read and the write
    but `confirm`."""
    body = f"{body.rstrip()}\n\n<!-- fleet-master-red writer={writer} -->\n"
    comments = _comments(number)
    standing = standing_culprit_post(comments)
    own = standing is not None and standing["writer"] == writer
    if own:
        settled = _plain(standing["body"]) == _plain(body)
    else:
        settled = standing is not None and (
            standing["culprit"] is not None or CULPRIT_MARKER_RE.match(body)[1] == "none")
    if settled:
        delete_spare_sections(comments, writer)
        return False
    confirm()
    if own:
        _edit_post(standing, body, git_root)
    else:
        _comment(number, body, git_root)
    delete_spare_sections(_comments(number), writer)
    return True


def _record_repeat(
    issue: dict, comments: list[dict], commit: str, marker: str, git_root: Path, writer: str,
    confirm=lambda: None,
) -> list[dict]:
    """Add a repeated reading of `commit` to this writer's own newest post on
    the incident, so every host reads which commits and runs were read. An edit
    replaces a whole body, so a post has one writer; a writer with none here
    makes one. `confirm` is as in `apply_host_reading`. Returns the incident's
    events after the write, because another host can write meanwhile."""
    number = int(issue["number"])
    own = [post for post in _posts(issue, comments)
           if writer in WRITER_MARKER_RE.findall(str(post.get("body") or ""))]
    if own:
        body = str(own[-1]["body"]).rstrip()
        kind = EVENT_MARKER_RE.fullmatch(marker)
        earlier = [row for row in _post_events(own[-1])
                   if row["repeat"] and row["conclusion"] == kind["conclusion"]
                   and row["source"] == ("host" if kind["host"] else "run")]
        later = None
        for row in reversed(earlier):
            if _compare_status(str(row["commit"]), commit) != "behind":
                break
            later = row["marker"]
        body = (body.replace(later, f"{marker}\n\n{later}", 1) if later
                else f"{body}\n\n{marker}")
        confirm()
        _edit_post(own[-1], f"{body}\n", git_root)
    else:
        confirm()
        _comment(number, _signed(
            f"{marker}\n\nThis fleet host records here its readings that repeat what "
            "this incident already says.", writer), git_root)
    return _event_rows(issue, _comments(number))


def _about(rows: list[dict], conclusion: str, suite: str | None) -> list[dict]:
    """The reds or greens among `rows` that say something of `suite` (None: of
    a run that names no suite) and can be their writer's newest that does. A
    hosted green answers every suite."""
    found = {}
    for row in rows:
        names = suite_names(row["failed_suites"]) or {None}
        if row["conclusion"] == conclusion and row["commit"] and (
            suite in names or (conclusion == "green" and row["source"] == "run")
        ):
            found[row["post"], row["source"], row["repeat"]] = row
    return list(found.values())


def _answered(rows: list[dict], commit: str, suites, green: bool = False) -> bool:
    """Whether the greens recorded among `rows` answer a red on `commit` that
    failed `suites`, or, for `green`, say as much as a green there that answers
    `suites` (none: all of them). Each suite needs one on a later commit, or on
    the same one: a hosted green does not answer a red on its own commit."""
    status = {}

    def answers(row: dict) -> bool:
        other = str(row["commit"])
        if other not in status:
            status[other] = _compare_status(commit, other)
        return status[other] == "ahead" or (
            status[other] == "identical" and (green or row["source"] == "host"))

    return all(any(answers(row) for row in reversed(_about(rows, "green", suite)))
               for suite in sorted(suite_names(suites)) or [None])


def _standing_of_red(rows: list[dict], event_id, commit: str, suites) -> str:
    """Where a red on `commit` stands among `rows`, recorded there or not:
    SETTLED when a green answers it, whatever was told since; STANDS while the
    newest evidence, or a comment of its own since the last green one, says red
    on each of its suites; else UNTOLD. A repeat's marker does not prove that:
    another writer's comment can come before it, or its writer can stop between
    the edit and the comment."""
    if _answered(rows, commit, suites):
        return SETTLED
    news = _news(rows)
    told = []
    for row in reversed(news):
        if row["conclusion"] == "green":
            break
        if row is news[-1] or row["id"] == event_id:
            told.append(suite_names(row["failed_suites"]) or {None})
    asked = suite_names(suites) or {None}
    return STANDS if asked <= set().union(*told) else UNTOLD


def _open_suites(rows: list[dict], read: set[str]) -> tuple[set[str], bool]:
    """What a host green that read `read` is held to: the suites of it that any
    red among `rows` failed, and whether some other red has no answer yet. The
    newest red alone does not say what fails: one told before it can fail
    another suite, and a repeat has no comment."""
    failed = set().union(*(suite_names(row["failed_suites"]) or {None}
                           for row in rows if row["conclusion"] == "red"))
    return failed & read, any(
        not _answered(rows, str(red["commit"]), [suite] if suite else ())
        for suite in sorted(failed - read, key=str)
        for red in _about(rows, "red", suite))


def _compare_status(base: str, head: str) -> str:
    payload = _json(["api", f"repos/{ENGINE_REPO}/compare/{base}...{head}"])
    status = payload.get("status") if isinstance(payload, dict) else None
    if status not in {"ahead", "behind", "diverged", "identical"}:
        raise MasterCiError(f"commit comparison returned invalid status: {status!r}")
    return status


def suite_names(values) -> set[str]:
    """Suite names alone: hosted evidence adds a failure identity, a host reading none."""
    return {str(value).rsplit("@", 1)[0] for value in values or []}


def _suites_read(reading: dict) -> set[str]:
    """The suites a host reading says passed or failed. Its tier can hold one
    that was skipped, which it says nothing about."""
    passed = reading.get("passed_suites")
    if passed is None:
        return suite_names(reading.get("suites"))
    return suite_names(passed) | suite_names(reading.get("failed_suites"))


def _repeats_red_evidence(news: list[dict], failed_suites, read=None) -> bool:
    """Whether the incident's newest evidence is already red on these suites.
    A red after a recorded green is news, whatever it fails. `read` lists the
    suites of a partial reading: it says nothing about a failure outside them."""
    if not news or news[-1]["conclusion"] != "red":
        return False
    told = suite_names(news[-1]["failed_suites"])
    if read is not None:
        told &= suite_names(read)
    return told == suite_names(failed_suites)


def _host_read_red(workflow: str, commit: str) -> bool:
    """Whether this host read the commit red. The reading is stored before it is
    delivered, so until then the incident does not have it."""
    if workflow != SUITE_WORKFLOW:
        return False
    record = fleet_master_reading.read_commit_record(_fleet_root(), ENGINE_REPO, commit)
    return bool(record) and record.get("verdict") == "red"


def _upsert_tracker_unlocked(
    workflow: str,
    run: dict,
    details: dict,
    conclusion: str,
    git_root: Path,
    writer: str,
    logger=None,
) -> TrackerUpdate:
    trackers = _trackers(workflow)
    open_trackers = [issue for issue in trackers if issue.get("state") == "open"]
    closed_trackers = [issue for issue in trackers if issue.get("state") == "closed"]
    open_comments = []
    open_rows = []
    open_tracker = open_trackers[0] if open_trackers else None
    if len(open_trackers) > 1 and logger:
        logger(
            f"master-ci: {workflow} has {len(open_trackers)} open trackers; "
            f"using oldest #{open_tracker['number']}"
        )
    if open_tracker:
        open_comments = _comments(int(open_tracker["number"]))
        open_rows = _event_rows(open_tracker, open_comments)
    closed_rows = []
    host_rows = []
    for issue in closed_trackers:
        rows = _event_rows(issue, _comments(int(issue["number"])))
        closed_rows.extend(rows)
        host_rows = [row for row in rows if row["source"] == "host"] or host_rows
    host_rows = [row for row in open_rows if row["source"] == "host"] or host_rows

    run_id = int(run["databaseId"])
    if run_id in _run_ids(closed_rows):
        return TrackerUpdate(int(open_tracker["number"]) if open_tracker else None, False)
    run_commit = str(run.get("headSha") or "")
    for host in _newest_commits(host_rows) if run_commit else ():
        status = _compare_status(str(host["commit"]), run_commit)
        if status == "behind" or (
            status == "identical"
            and conclusion == "green"
            and host["conclusion"] == "red"
        ):
            return TrackerUpdate(
                int(open_tracker["number"]) if open_tracker else None,
                False,
                stale=True,
            )
    if conclusion == "green" and _host_read_red(workflow, run_commit):
        return TrackerUpdate(
            int(open_tracker["number"]) if open_tracker else None, False, stale=True
        )
    if conclusion == "red":
        if open_tracker is None:
            return TrackerUpdate(_create_tracker(workflow, run, details, git_root, writer), True)
        number = int(open_tracker["number"])
        suites = details.get("failed_suites")
        standing = _standing_of_red(open_rows, run_id, run_commit, suites)
        if standing == STANDS and run_id not in _run_ids(open_rows):
            standing = UNTOLD
            if _repeats_red_evidence(_news(open_rows), suites):
                standing = _standing_of_red(_record_repeat(
                    open_tracker, open_comments, run_commit,
                    _repeat_marker(f"run={run_id} commit={run_commit}", "red", suites),
                    git_root, writer), run_id, run_commit, suites)
        if standing != UNTOLD:
            return TrackerUpdate(number, False, stale=standing == SETTLED)
        _comment(number, _signed(_evidence(workflow, run, details, "red"), writer), git_root)
        return TrackerUpdate(number, True)
    if conclusion == "green" and open_tracker and _news(open_rows):
        number = int(open_tracker["number"])
        if _reads_red(open_rows):
            _comment(number, _signed(
                _evidence(workflow, run, details, "green"), writer), git_root)
            return TrackerUpdate(number, True)
        if not run_commit or _answered(open_rows, run_commit, None, green=True):
            return TrackerUpdate(number, False)
        if not _reads_red(_record_repeat(
                open_tracker, open_comments, run_commit,
                _repeat_marker(f"run={run_id} commit={run_commit}", "green", ()),
                git_root, writer)):
            return TrackerUpdate(number, False)
        # A red was told during the write, so the green is held to it.
        return _upsert_tracker_unlocked(
            workflow, run, details, conclusion, git_root, writer, logger)
    return TrackerUpdate(int(open_tracker["number"]) if open_tracker else None, False)


def upsert_tracker_result(
    workflow: str,
    run: dict,
    details: dict,
    conclusion: str,
    git_root: Path,
    logger=None,
    *,
    state_dir: Path | None = None,
    lock_wait_seconds: float = LOCK_WAIT_SECONDS,
) -> TrackerUpdate:
    """Create or advance a hosted-run tracker under the shared mutation lock."""
    state_dir = state_dir or _state_dir()
    with _TrackerLock(workflow, state_dir, lock_wait_seconds):
        return _upsert_tracker_unlocked(
            workflow, run, details, conclusion, git_root, writer_id(state_dir),
            logger=logger,
        )


def upsert_tracker(
    workflow: str,
    run: dict,
    details: dict,
    conclusion: str,
    git_root: Path,
    logger=None,
    *,
    state_dir: Path | None = None,
    lock_wait_seconds: float = LOCK_WAIT_SECONDS,
    return_update: bool = False,
) -> int | None | TrackerUpdate:
    """Create or advance the workflow tracker and return its open issue number."""
    update = upsert_tracker_result(
        workflow,
        run,
        details,
        conclusion,
        git_root,
        logger,
        state_dir=state_dir,
        lock_wait_seconds=lock_wait_seconds,
    )
    return update if return_update else update.issue


def _upsert_host_unlocked(
    workflow: str,
    reading: dict,
    git_root: Path,
    writer: str,
    logger=None,
    confirm=lambda: None,
) -> TrackerUpdate:
    trackers = _trackers(workflow)
    open_trackers = [issue for issue in trackers if issue.get("state") == "open"]
    open_tracker = open_trackers[0] if open_trackers else None
    if len(open_trackers) > 1 and logger:
        logger(
            f"master-ci: {workflow} has {len(open_trackers)} open trackers; "
            f"using oldest #{open_tracker['number']}"
        )
    all_rows = []
    open_comments = []
    open_rows = []
    named_only = bool(reading.get("named_only"))
    for issue in open_trackers[:1] if named_only else trackers:
        comments = _comments(int(issue["number"]))
        rows = _event_rows(issue, comments)
        all_rows.extend(rows)
        if issue.get("state") == "open" and open_tracker is issue:
            open_comments, open_rows = comments, rows
    commit = str(reading["commit"])
    verdict = str(reading["verdict"])

    def on_this_commit(rows: list[dict]) -> list[dict]:
        return [row for row in rows if row["source"] == "host" and row["id"] == commit]

    def red_suites(rows: list[dict]) -> set[str]:
        return {name for row in rows if row["conclusion"] == "red"
                for name in suite_names(row["failed_suites"])}

    told = on_this_commit(all_rows)
    has = red_suites(told)
    lacks = [name for name in reading.get("failed_suites") or [] if name not in has]
    recorded = bool(told) and not (named_only and lacks)
    if recorded:
        number = int(open_tracker["number"]) if open_tracker else None
        here = on_this_commit(open_rows)
        if verdict != "red":
            if not here or any(row["conclusion"] == "red" for row in told):
                return TrackerUpdate(number, False, stale=True)
        elif not here:
            return TrackerUpdate(number, False)
        else:
            reading = dict(
                reading, own_suites=reading["failed_suites"],
                failed_suites=sorted(has.union(reading["failed_suites"])))
    elif named_only:
        reading = dict(reading, suites=lacks, failed_suites=lacks)
    if verdict == "red":
        if open_tracker is None:
            confirm()
            return TrackerUpdate(_create_host_tracker(workflow, reading, git_root, writer), True)
        number = int(open_tracker["number"])
        suites = reading.get("failed_suites")
        standing = _standing_of_red(open_rows, commit, commit, suites)
        # Another host can have told a reading of other suites on this commit.
        if standing == STANDS and not (
                recorded and suite_names(suites) <= red_suites(on_this_commit(open_rows))):
            standing = UNTOLD
            if _repeats_red_evidence(_news(open_rows), suites, _suites_read(reading)):
                standing = _standing_of_red(_record_repeat(
                    open_tracker, open_comments, commit,
                    _repeat_marker(f"host={commit}", "red", suites), git_root, writer, confirm),
                    commit, commit, suites)
        if standing != UNTOLD:
            return TrackerUpdate(number, False, stale=standing == SETTLED)
        confirm()
        _comment(number, _signed(_host_evidence(workflow, reading, "red"), writer), git_root)
        return TrackerUpdate(number, True)
    if verdict != "green" or open_tracker is None:
        return TrackerUpdate(int(open_tracker["number"]) if open_tracker else None, False)
    red_rows = [row for row in open_rows if row["conclusion"] == "red"]
    if not _news(red_rows):
        return TrackerUpdate(int(open_tracker["number"]), False)
    for red in _newest_commits(red_rows):
        if red["commit"] and _compare_status(str(red["commit"]), commit) not in {
            "ahead", "identical"
        }:
            return TrackerUpdate(int(open_tracker["number"]), False, stale=True)
    required, unanswered = _open_suites(open_rows, _suites_read(reading))
    if not required or unanswered:
        return TrackerUpdate(int(open_tracker["number"]), False, stale=True)
    number = int(open_tracker["number"])
    if not _reads_red(open_rows):
        if _answered(open_rows, commit, required, green=True):
            return TrackerUpdate(number, False)
        if not _reads_red(_record_repeat(
                open_tracker, open_comments, commit,
                _repeat_marker(f"host={commit}", "green", required), git_root, writer, confirm)):
            return TrackerUpdate(number, False)
        # A red was told during the write, so the green is held to it.
        return _upsert_host_unlocked(workflow, reading, git_root, writer, logger, confirm)
    confirm()
    _comment(number, _signed(
        _host_evidence(workflow, reading, "green", required), writer), git_root)
    return TrackerUpdate(number, True)


def apply_host_reading(
    workflow: str,
    reading: dict,
    git_root: Path,
    alerts_dir: Path,
    logger=None,
    *,
    state_dir: Path | None = None,
    lock_wait_seconds: float = LOCK_WAIT_SECONDS,
    confirm=lambda: None,
) -> TrackerUpdate:
    """Apply a host reading and keep the shared master-red alert in step. A
    commit's reading is applied once, whichever incident has it. A `named_only`
    one, which read just the suites it lists, is held against the open incident
    alone: it adds those that incident lacks on the commit, or opens one.

    `confirm()` is called right before each write to the incident, after the
    reads that lead to it. It raises when the reading no longer holds, which
    stops the write and is the caller's to handle."""
    state_dir = state_dir or _state_dir()
    with _TrackerLock(workflow, state_dir, lock_wait_seconds):
        update = _upsert_host_unlocked(
            workflow, reading, git_root, writer_id(state_dir), logger=logger,
            confirm=confirm)
        path = alert_path(alerts_dir, workflow)
        if reading.get("verdict") == "red" and update.issue is not None and not update.stale:
            run = {
                "databaseId": f"host:{reading['commit']}",
                "headSha": reading["commit"],
                "createdAt": reading.get("attempted_at"),
                "url": f"https://github.com/{ENGINE_REPO}/commit/{reading['commit']}",
            }
            _write_alert(path, render_alert(workflow, run, update.issue))
        elif reading.get("verdict") == "green" and not update.stale:
            try:
                path.unlink()
            except OSError:
                pass
        return update
