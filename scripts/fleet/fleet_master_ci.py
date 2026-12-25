#!/usr/bin/env python3
"""GitHub-backed incident tracking for workflows that are red on master."""

from __future__ import annotations

import json
import os
import re
import subprocess
import tempfile
import time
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
RUN_MARKER_RE = re.compile(
    r"<!-- fleet-master-ci run=(\d+) conclusion=(red|green) -->"
)
HOST_MARKER_RE = re.compile(
    r"<!-- fleet-master-ci host=([0-9a-fA-F]{7,64}) conclusion=(red|green) -->"
)
WORKFLOW_MARKER_RE = re.compile(r"<!-- fleet-master-ci workflow=([^ ]+) -->")
COMMIT_RE = re.compile(r"commit `([0-9a-fA-F]{7,64})`")
FAILED_SUITES_RE = re.compile(r"^Failed suites: (.+)$", re.MULTILINE)
CULPRIT_MARKER_RE = re.compile(r"<!-- fleet-master-red culprit=([0-9a-f]{7,64}|none) -->")
SUITES_ANNOTATION_TITLE = "fleet-tests failed suites"
GH_TIMEOUT = 30
LOCK_WAIT_SECONDS = 10


class MasterCiError(RuntimeError):
    """A read or write miss that must leave the master-CI lane due."""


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
                raise MasterCiError(
                    f"master-ci tracker lock for {self.path.stem} is held"
                )
            time.sleep(0.05)

    def __exit__(self, *_args):
        if self.handle is not None:
            _unlock_advisory(self.handle)
            self.handle.close()
            self.handle = None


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


def _run(args: list[str]) -> subprocess.CompletedProcess:
    try:
        result = fleet_github.run(
            args, capture_output=True, text=True, timeout=GH_TIMEOUT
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
        "failed_jobs": [str(job.get("name") or "unknown") for job in failed],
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


def _host_evidence(workflow: str, reading: dict, conclusion: str) -> str:
    commit = str(reading["commit"])
    marker = _host_marker(commit, conclusion)
    if conclusion == "green":
        return (
            f"{marker}\n\nMaster is green at commit `{commit}` from a fleet-host reading.\n"
        )
    suites = [str(name) for name in reading.get("failed_suites") or []]
    return "\n".join(
        [
            marker,
            "",
            f"`{workflow}` is red on master at commit `{commit}` from a fleet-host reading.",
            f"Failed suites: {', '.join(f'`{name}`' for name in suites) or '(none reported)'}",
        ]
    ) + "\n"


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


def _merge_label(merge: dict) -> str:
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
            f"**Culprit:** {_merge_label(culprit)}",
            "",
            f"- Red on that merge: {red}",
            f"- Green on its first parent: {green}",
        ]
    else:
        lines.append(f"The culprit is not isolated yet: {result['reason']}")
    base = result["base"]
    after = (f"after the last green reading, {_merge_label(base)}" if base
             else "with no green reading found before them")
    lines += ["", f"Candidates, {after}:", ""]
    lines += [f"- {_merge_label(merge)}" for merge in result["candidates"]]
    return "\n".join(lines) + "\n"


def _public_text(body: str, git_root: Path) -> None:
    findings = fleet_public_text.find_public_text(
        body, "engine", git_root=git_root
    )
    if findings:
        detail = ", ".join(fleet_public_text.format_finding(row) for row in findings)
        raise MasterCiError(f"public-text gate rejected tracker text: {detail}")


def _send_body(args: list[str], body: str, git_root: Path) -> subprocess.CompletedProcess:
    _public_text(body, git_root)
    path = None
    try:
        with tempfile.NamedTemporaryFile(
            mode="w", encoding="utf-8", suffix=".md", delete=False
        ) as handle:
            handle.write(body)
            path = handle.name
        return _run([*args, "--body-file", path])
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


def _events(issue: dict, comments: list[dict]) -> list[tuple[int, str]]:
    events = []
    texts = [str(issue.get("body") or "")]
    texts.extend(str(comment.get("body") or "") for comment in comments
                 if fleet_trust.from_fleet(comment))
    for text in texts:
        events.extend((int(run_id), conclusion)
                      for run_id, conclusion in RUN_MARKER_RE.findall(text))
    return events


def _event_rows(issue: dict, comments: list[dict]) -> list[dict]:
    rows = []
    texts = [str(issue.get("body") or "")]
    texts.extend(
        str(comment.get("body") or "")
        for comment in comments
        if fleet_trust.from_fleet(comment)
    )
    for text in texts:
        commit_match = COMMIT_RE.search(text)
        commit = commit_match.group(1) if commit_match else None
        suites_match = FAILED_SUITES_RE.search(text)
        suites = re.findall(r"`([^`]+)`", suites_match.group(1)) if suites_match else []
        rows.extend(
            {"source": "run", "id": int(run_id), "conclusion": conclusion,
             "commit": commit, "failed_suites": suites}
            for run_id, conclusion in RUN_MARKER_RE.findall(text)
        )
        rows.extend(
            {"source": "host", "id": host, "conclusion": conclusion,
             "commit": host, "failed_suites": suites}
            for host, conclusion in HOST_MARKER_RE.findall(text)
        )
    return rows


def read_incident(issue: dict) -> tuple[list[dict], list[dict]]:
    """An incident's comments, and the evidence events recorded on it in order."""
    comments = _comments(int(issue["number"]))
    return comments, _event_rows(issue, comments)


def describe_latest_event(issue: dict, comments: list[dict]) -> str:
    rows = _event_rows(issue, comments)
    if not rows:
        return "unreadable: no lane event marker"
    event = rows[-1]
    return f"{event['conclusion']} {event['source']} {event['id']}"


def _create_tracker(workflow: str, run: dict, details: dict, git_root: Path) -> int:
    result = _send_body([
        "issue", "create", "--repo", ENGINE_REPO,
        "--title", f"master red: {workflow}",
        "--label", TRACKER_LABEL,
        "--label", "fleet:agent-approved",
        "--label", "fleet:no-plan",
    ], _tracker_body(workflow, run, details), git_root)
    url = (result.stdout or "").strip().rstrip("/")
    try:
        return int(url.rsplit("/", 1)[1])
    except (IndexError, ValueError) as exc:
        raise MasterCiError(f"issue create returned no issue number: {url!r}") from exc


def _create_host_tracker(workflow: str, reading: dict, git_root: Path) -> int:
    result = _send_body([
        "issue", "create", "--repo", ENGINE_REPO,
        "--title", f"master red: {workflow}",
        "--label", TRACKER_LABEL,
        "--label", "fleet:agent-approved",
        "--label", "fleet:no-plan",
    ], _host_tracker_body(workflow, reading), git_root)
    url = (result.stdout or "").strip().rstrip("/")
    try:
        return int(url.rsplit("/", 1)[1])
    except (IndexError, ValueError) as exc:
        raise MasterCiError(f"issue create returned no issue number: {url!r}") from exc


def _comment(number: int, body: str, git_root: Path) -> None:
    _send_body([
        "issue", "comment", str(number), "--repo", ENGINE_REPO,
    ], body, git_root)


def post_public_comment(number: int, body: str, git_root: Path) -> None:
    """Post engine issue/PR text after the public-repository gate passes."""
    _comment(number, body, git_root)


def _plain(text) -> str:
    return str(text or "").replace("\r", "").strip()


def culprit_comment(comments: list[dict]) -> dict | None:
    """The comment that carries the culprit section, or None."""
    return next(
        (row for row in comments if fleet_trust.from_fleet(row)
         and CULPRIT_MARKER_RE.search(str(row.get("body") or ""))),
        None,
    )


def put_culprit_section(number: int, existing: dict | None, body: str, git_root: Path) -> bool:
    """Post the section, or edit it in place. False when it already reads so."""
    if existing is None:
        _comment(number, body, git_root)
        return True
    if _plain(existing.get("body")) == _plain(body):
        return False
    _public_text(body, git_root)
    with tempfile.TemporaryDirectory() as folder:
        path = Path(folder) / "body.md"
        path.write_text(body, encoding="utf-8")
        _run([
            "api", "--method", "PATCH",
            f"repos/{ENGINE_REPO}/issues/comments/{int(existing['id'])}",
            "-F", f"body=@{path}",
        ])
    return True


def _compare_status(base: str, head: str) -> str:
    payload = _json(["api", f"repos/{ENGINE_REPO}/compare/{base}...{head}"])
    status = payload.get("status") if isinstance(payload, dict) else None
    if status not in {"ahead", "behind", "diverged", "identical"}:
        raise MasterCiError(f"commit comparison returned invalid status: {status!r}")
    return status


def suite_names(values) -> set[str]:
    """Suite names alone: hosted evidence adds a failure identity, a host reading none."""
    return {str(value).rsplit("@", 1)[0] for value in values or []}


def _repeats_red_evidence(open_rows: list[dict], failed_suites) -> bool:
    """Whether the incident's newest evidence is already red on these suites.
    A red after a recorded green is news, whatever it fails."""
    return bool(open_rows) and open_rows[-1]["conclusion"] == "red" and (
        suite_names(open_rows[-1]["failed_suites"]) == suite_names(failed_suites)
    )


def _host_read_red(workflow: str, commit: str) -> bool:
    """Whether this host read the commit red. A red that repeats the incident's
    evidence is not commented there, so the incident alone cannot answer."""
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
    logger=None,
) -> TrackerUpdate:
    trackers = _trackers(workflow)
    open_trackers = [issue for issue in trackers if issue.get("state") == "open"]
    closed_trackers = [issue for issue in trackers if issue.get("state") == "closed"]
    open_events = []
    open_rows = []
    open_tracker = open_trackers[0] if open_trackers else None
    if len(open_trackers) > 1 and logger:
        logger(
            f"master-ci: {workflow} has {len(open_trackers)} open trackers; "
            f"using oldest #{open_tracker['number']}"
        )
    if open_tracker:
        comments = _comments(int(open_tracker["number"]))
        open_events = _events(open_tracker, comments)
        open_rows = _event_rows(open_tracker, comments)
    closed_events = []
    closed_rows = []
    for issue in closed_trackers:
        comments = _comments(int(issue["number"]))
        closed_events.extend(_events(issue, comments))
        closed_rows.extend(_event_rows(issue, comments))

    run_id = int(run["databaseId"])
    if run_id in {event[0] for event in closed_events}:
        return TrackerUpdate(int(open_tracker["number"]) if open_tracker else None, False)
    host_rows = [row for row in [*closed_rows, *open_rows] if row["source"] == "host"]
    if host_rows:
        newest_host = host_rows[-1]
        host_commit = str(newest_host["commit"])
        run_commit = str(run.get("headSha") or "")
        status = _compare_status(host_commit, run_commit) if run_commit else None
        if status == "behind" or (
            status == "identical"
            and conclusion == "green"
            and newest_host["conclusion"] == "red"
        ):
            return TrackerUpdate(
                int(open_tracker["number"]) if open_tracker else None,
                False,
                stale=True,
            )
    if conclusion == "green" and _host_read_red(workflow, str(run.get("headSha") or "")):
        return TrackerUpdate(
            int(open_tracker["number"]) if open_tracker else None, False, stale=True
        )
    if conclusion == "red":
        if open_tracker is None:
            return TrackerUpdate(_create_tracker(workflow, run, details, git_root), True)
        number = int(open_tracker["number"])
        if (run_id not in {event[0] for event in open_events}
                and not _repeats_red_evidence(open_rows, details.get("failed_suites"))):
            _comment(number, _evidence(workflow, run, details, "red"), git_root)
            return TrackerUpdate(number, True)
        return TrackerUpdate(number, False)
    if conclusion == "green" and open_tracker and open_rows:
        number = int(open_tracker["number"])
        if open_rows[-1]["conclusion"] == "red":
            _comment(number, _evidence(workflow, run, details, "green"), git_root)
            return TrackerUpdate(number, True)
        return TrackerUpdate(number, False)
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
    with _TrackerLock(workflow, state_dir or _state_dir(), lock_wait_seconds):
        return _upsert_tracker_unlocked(
            workflow, run, details, conclusion, git_root, logger=logger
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
    logger=None,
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
    open_rows = []
    named_only = bool(reading.get("named_only"))
    for issue in open_trackers[:1] if named_only else trackers:
        comments = _comments(int(issue["number"]))
        rows = _event_rows(issue, comments)
        all_rows.extend(rows)
        if issue.get("state") == "open" and open_tracker is issue:
            open_rows = rows
    commit = str(reading["commit"])
    told = [row for row in all_rows if row["source"] == "host" and row["id"] == commit]
    if named_only:
        has = {name for row in told if row["conclusion"] == "red" for name in row["failed_suites"]}
        lacks = [name for name in reading["failed_suites"] if name not in has]
        reading = dict(reading, suites=lacks, failed_suites=lacks)
    if told and not (named_only and lacks):
        return TrackerUpdate(
            int(open_tracker["number"]) if open_tracker else None,
            False,
            stale=True,
        )
    verdict = str(reading["verdict"])
    if verdict == "red":
        if open_tracker is None:
            return TrackerUpdate(_create_host_tracker(workflow, reading, git_root), True)
        number = int(open_tracker["number"])
        if _repeats_red_evidence(open_rows, reading.get("failed_suites")):
            return TrackerUpdate(number, False)
        _comment(number, _host_evidence(workflow, reading, "red"), git_root)
        return TrackerUpdate(number, True)
    if verdict != "green" or open_tracker is None:
        return TrackerUpdate(int(open_tracker["number"]) if open_tracker else None, False)
    red_rows = [row for row in open_rows if row["conclusion"] == "red"]
    if not red_rows:
        return TrackerUpdate(int(open_tracker["number"]), False)
    latest_red = red_rows[-1]
    if latest_red.get("commit"):
        status = _compare_status(str(latest_red["commit"]), commit)
        if status not in {"ahead", "identical"}:
            return TrackerUpdate(int(open_tracker["number"]), False, stale=True)
    required = suite_names(latest_red.get("failed_suites"))
    covered = suite_names(reading.get("suites"))
    if not required or not required.issubset(covered):
        return TrackerUpdate(int(open_tracker["number"]), False, stale=True)
    if open_rows and open_rows[-1]["conclusion"] == "green":
        return TrackerUpdate(int(open_tracker["number"]), False)
    number = int(open_tracker["number"])
    _comment(number, _host_evidence(workflow, reading, "green"), git_root)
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
) -> TrackerUpdate:
    """Apply a host reading and keep the shared master-red alert in step. A
    commit's reading is applied once, whichever incident has it. A `named_only`
    one, which read just the suites it lists, is held against the open incident
    alone: it adds those that incident lacks on the commit, or opens one."""
    with _TrackerLock(workflow, state_dir or _state_dir(), lock_wait_seconds):
        update = _upsert_host_unlocked(workflow, reading, git_root, logger=logger)
        path = alert_path(alerts_dir, workflow)
        if reading.get("verdict") == "red" and update.issue is not None:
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
