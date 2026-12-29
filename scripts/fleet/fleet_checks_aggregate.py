#!/usr/bin/env python3
"""Set the `all-checks` commit status: one verdict over every other check on a head.

Called by `.github/workflows/all-checks.yml` after any other workflow run
completes, and by hand through that workflow's manual dispatch:

    fleet_checks_aggregate.py --repo OWNER/NAME --sha <40-hex> [--root DIR] [--target-url URL]

The verdict, read on the newest check run per check name:

  failure  any concluded failure, timed_out, startup_failure or action_required
  pending  otherwise, any check queued or running, a newest run that was
           cancelled or went stale, an always-run workflow with no run on the
           head yet, or a workflow the head owes with no build there (a run
           of it that concluded skipped is none)
  success  otherwise; skipped and neutral are green

An always-run workflow is one whose pull_request trigger fires on every head
push: no paths / branches filter and no types list narrower than GitHub's
default. The set is derived from the workflow files under `--root` (the
default branch's checkout). A missing always-run workflow counts only if it
was already always-run at the head's earliest pull_request run. Without such
a run the full set counts. A path-filtered workflow that never started on
a head is not counted, with one exception: a workflow whose trigger is limited
to pull requests aimed at master, on a head an open pull request aimed at master
owes it for (`fleet_owed_workflows`). An owed set that cannot be computed is
`pending`. A workflow run with no check run of its own (a startup failure, or
one still queued) is judged by its own status.

One cancelled newest run is not waited for: that of `pr-closes-lint.yml`, when
`settled_runs` can show that an older green run answered for it. The lint reads
the pull request's title and body live, so a green lint job that started after
the event behind the cancelled run read what that event left. The status covers
every open pull request at the head, so each of them must be the one linted. A
pull request can still open or reopen there once the status is green, so that
success carries `ONE_PULL_NOTE`, and `passes_every_pull` is false for it.

`fleet-automerge` applies the same verdict, through `head_runs`, `settled_runs`
and `verdict`, to a head whose posted status is still pending or a success for one pull
request.

The status is written only when it differs from the current one, and a run
that starts from `success` writes `pending` before reading the checks, so a run
that dies part-way can never leave a stale `success` behind. Any API failure
exits 1 with no verdict written.

Never reads or runs pull request code: the workflow calling this has a write
token even for a pull request from a fork, so the only inputs are the API and
the default branch's workflow files.
"""

import argparse
import base64
import json
import re
import subprocess
import sys
from pathlib import Path
from typing import NamedTuple
from urllib.parse import quote

import fleet_github
import fleet_owed_workflows as owed_workflows
from fleet_owed_workflows import (
    DEFAULT_PR_TYPES,
    WORKFLOW_DIR,
    WORKFLOW_SUFFIXES,
    workflow_name,
    workflow_triggers,  # noqa: F401  (read by fleet-state-scout through this module)
)

CONTEXT = "all-checks"
OWN_WORKFLOW = f"{WORKFLOW_DIR}/all-checks.yml"

FAILED = {"failure", "timed_out", "startup_failure", "action_required"}
GREEN = {"success", "skipped", "neutral"}

LINT_WORKFLOW = f"{WORKFLOW_DIR}/pr-closes-lint.yml"
LINT_JOB = "closes-lint"
LINT_TOOL_DIR = "scripts/fleet"
LINT_TOOL = f"{LINT_TOOL_DIR}/fleet-pr-closes-lint"
BASE_CHANGES = {"base_ref_changed", "automatic_base_change_succeeded"}
# The fetch line of a pull-request job's checkout: the merge commit, in full.
MERGE_FETCH_RE = re.compile(r"\+([0-9a-f]{40}):refs/remotes/pull/(\d+)/merge\b")
# GitHub lists no more files than this in one comparison, and does not say so.
COMPARE_FILES_LIMIT = 300

# pull_request filters that keep a workflow off some head pushes. A `types`
# list is a filter only when it drops one of GitHub's defaults.
PR_FILTER_KEYS = {"paths", "paths-ignore", "branches", "branches-ignore"}

PER_PAGE = 100
MAX_PAGES = 10
DESCRIPTION_LIMIT = 140
API_TIMEOUT_SECONDS = 60
SHA_RE = re.compile(r"^[0-9a-f]{40}$")
EVERY_PULL_SUCCESS_RE = re.compile(r"\d+ checks? passed")
ONE_PULL_NOTE = "; PR Closes Lint read one pull request only"
TIME_RE = re.compile(r"\d{4}-\d\d-\d\dT\d\d:\d\d:\d\dZ")


class ApiError(Exception):
    pass


class GhApi:
    """REST through the fleet's gh resolver."""

    def get(self, path):
        try:
            return json.loads(self._call(["api", path]) or "null")
        except ValueError as e:
            raise ApiError(f"gh api {path.split('?')[0]}: not JSON") from e

    def get_text(self, path):
        return self._call(["api", path])

    def post(self, path, fields):
        args = ["api", "--method", "POST", path]
        for key, value in fields.items():
            args += ["-f", f"{key}={value}"]
        self._call(args)

    @staticmethod
    def _call(args):
        try:
            run = fleet_github.run(args, capture_output=True, text=True,
                                   timeout=API_TIMEOUT_SECONDS)
        except (OSError, subprocess.TimeoutExpired) as e:
            raise ApiError(f"gh {' '.join(args[:4])}: {e}") from e
        if run.returncode != 0:
            last = run.stderr.strip().splitlines()[-1:] or [f"exit {run.returncode}"]
            raise ApiError(f"gh {' '.join(args[:4])}: {last[0]}")
        return run.stdout


def list_all(api, path, key=None, max_pages=MAX_PAGES):
    """Every item of the paged REST list at `path`, found under `key` or, with
    none, a bare array. A list still full at `max_pages` is an error: its tail
    was never read."""
    items = []
    sep = "&" if "?" in path else "?"
    for page in range(1, max_pages + 1):
        body = api.get(f"{path}{sep}per_page={PER_PAGE}&page={page}")
        if key:
            rows = body.get(key) if isinstance(body, dict) else None
        else:
            rows = body
        if not isinstance(rows, list):
            raise ApiError(f"{path.split('?')[0]}: no `{key or 'array'}` list in the response")
        items.extend(rows)
        if len(rows) < PER_PAGE:
            return items
    raise ApiError(f"{path.split('?')[0]}: more than {PER_PAGE * max_pages} items")


# ----------------------------------------------------------------------
# Always-run workflows, from the workflow files
# ----------------------------------------------------------------------
def runs_on_every_pr(text):
    """True when the workflow's pull_request trigger fires on every head push:
    the trigger may carry filter keys."""
    try:
        filters = owed_workflows.pull_request_filters(text)
    except owed_workflows.OwedError:
        return False
    if filters is None or PR_FILTER_KEYS & set(filters):
        return False
    return DEFAULT_PR_TYPES <= owed_workflows.pull_request_types(text)


def workflow_files(root):
    directory = Path(root) / WORKFLOW_DIR
    return sorted(p for p in directory.iterdir() if p.suffix in WORKFLOW_SUFFIXES)


def workflow_texts(root):
    """`{repo-relative path: text}` of the workflow files under `root`."""
    return {f"{WORKFLOW_DIR}/{path.name}": path.read_text(encoding="utf-8")
            for path in workflow_files(root)}


def always_run_workflows(root):
    """`{repo-relative path: name}` of every other workflow that runs on every
    pull request head."""
    return {path: workflow_name(text) or path for path, text in workflow_texts(root).items()
            if path != OWN_WORKFLOW and runs_on_every_pr(text)}


def owed_always_run_workflows(get, repo, workflow_runs, always_run, branch="master"):
    """The tip's always-run workflows that this head owes.

    A missing workflow is owed only when it was already always-run on the
    default branch at the head's earliest pull-request run. Existing runs are
    never removed from the verdict, and absent history fails closed.
    """
    run_paths = {_workflow_path(run) for run in workflow_runs}
    missing = set(always_run) - run_paths
    if not missing:
        return always_run
    first_run = min(
        (
            run["created_at"]
            for run in workflow_runs
            if run.get("event") == "pull_request" and run.get("created_at")
        ),
        default=None,
    )
    if first_run is None:
        return always_run

    encoded_branch = quote(branch, safe="")
    encoded_time = quote(first_run, safe="")
    commits = get(
        f"repos/{repo}/commits?sha={encoded_branch}&until={encoded_time}&per_page=1"
    )
    if not isinstance(commits, list) or not commits:
        raise ApiError("master commit at the head's first pull-request run is unreadable")
    commit = commits[0].get("sha") if isinstance(commits[0], dict) else None
    if not isinstance(commit, str) or not SHA_RE.fullmatch(commit):
        raise ApiError("invalid historical master commit sha")

    listing = get(f"repos/{repo}/contents/{WORKFLOW_DIR}?ref={commit}")
    if not isinstance(listing, list) or not listing:
        raise ApiError(f"workflow file listing at {commit[:9]} is unreadable or empty")
    entries = set()
    for entry in listing:
        if (not isinstance(entry, dict) or not isinstance(entry.get("path"), str)
                or not entry["path"].startswith(f"{WORKFLOW_DIR}/") or not entry.get("type")):
            raise ApiError(f"malformed workflow listing at {commit[:9]}")
        if entry["type"] == "file":
            entries.add(entry["path"])
    if not entries:
        raise ApiError(f"no workflow files listed at {commit[:9]}")
    owed = dict(always_run)
    for path in sorted(missing):
        if path not in entries:
            owed.pop(path, None)
            continue
        blob = get(f"repos/{repo}/contents/{path}?ref={commit}")
        if not isinstance(blob, dict) or blob.get("encoding") != "base64":
            raise ApiError(f"workflow file {path} at {commit[:9]} is unreadable")
        try:
            content = blob["content"]
            if not isinstance(content, str) or not content.strip():
                raise ValueError("empty workflow")
            text = base64.b64decode("".join(content.split()), validate=True).decode("utf-8")
        except (KeyError, TypeError, ValueError, UnicodeDecodeError) as exc:
            raise ApiError(f"workflow file {path} at {commit[:9]} is unreadable") from exc
        if not runs_on_every_pr(text):
            owed.pop(path, None)
    return owed


# ----------------------------------------------------------------------
# Verdict
# ----------------------------------------------------------------------
def _describe(prefix, names):
    """`prefix: a, b, c`, cut to the status description limit with a count of
    what was left out."""
    names = sorted(set(names))
    for shown in range(len(names), 0, -1):
        text = f"{prefix}: {', '.join(names[:shown])}"
        if shown < len(names):
            text += f", +{len(names) - shown} more"
        if len(text) <= DESCRIPTION_LIMIT:
            return text
    return f"{prefix}: {len(names)} checks"[:DESCRIPTION_LIMIT]


def _workflow_path(run):
    return (run.get("path") or "").split("@", 1)[0]


def _newest(items, key):
    newest = {}
    for item in items:
        k = key(item)
        if k not in newest or item["id"] > newest[k]["id"]:
            newest[k] = item
    return newest


def _reading(status, conclusion):
    """`failure`, `pending` or `success` for one run."""
    if status != "completed":
        return "pending"
    if conclusion in FAILED:
        return "failure"
    if conclusion in GREEN:
        return "success"
    return "pending"


def verdict(check_runs, workflow_runs, always_run, statuses=None, owed=None):
    """`(state, description)` for one head. `owed` is the `{path: name}` of the
    deferred workflows it owes."""
    own_suites = {r.get("check_suite_id") for r in workflow_runs
                  if _workflow_path(r) == OWN_WORKFLOW}
    workflow_runs = [r for r in workflow_runs if _workflow_path(r) != OWN_WORKFLOW]
    check_runs = [c for c in check_runs
                  if (c.get("check_suite") or {}).get("id") not in own_suites]

    checks = _newest(check_runs, key=lambda c: c["name"])
    suites_with_checks = {(c.get("check_suite") or {}).get("id") for c in checks.values()}
    runs = _newest(workflow_runs, key=_workflow_path)

    readings = {"failure": [], "pending": []}
    if statuses is not None:
        baseline = next(
            (row for row in statuses if row.get("context") == "baseline-edits"), None
        )
        if baseline is None:
            readings["pending"].append("baseline-edits")
        elif baseline.get("state", "").lower() == "failure":
            readings["failure"].append("baseline-edits")
        elif baseline.get("state", "").lower() != "success":
            readings["pending"].append("baseline-edits")
    for name, check in checks.items():
        reading = _reading(check.get("status"), check.get("conclusion"))
        if reading != "success":
            readings[reading].append(name)
    for run in runs.values():
        if run.get("check_suite_id") in suites_with_checks:
            continue
        reading = _reading(run.get("status"), run.get("conclusion"))
        if reading != "success":
            readings[reading].append(run.get("name") or _workflow_path(run))

    if readings["failure"]:
        return "failure", _describe("failed", readings["failure"])
    missing = [name for path, name in always_run.items() if path not in runs]
    built = owed_workflows.builds(workflow_runs)
    missing += [name for path, name in (owed or {}).items() if path not in built]
    if readings["pending"] or missing:
        parts = []
        if readings["pending"]:
            parts.append(_describe("waiting on", readings["pending"]))
        if missing:
            parts.append(_describe("not reported", missing))
        return "pending", "; ".join(parts)[:DESCRIPTION_LIMIT]
    return "success", f"{len(checks)} check{'' if len(checks) == 1 else 's'} passed"


# ----------------------------------------------------------------------
# A cancelled lint run that an older green run answers for
# ----------------------------------------------------------------------
class LintTwin(NamedTuple):
    green: dict       # the lint run whose job passed
    job: int          # the id of that job, which is its check run's
    cancelled: tuple  # every newer lint run on the head, all cancelled


def _time(row, key):
    """`row[key]`, a UTC timestamp. Its fixed form orders as text."""
    value = row[key]
    if not TIME_RE.fullmatch(value):
        raise ValueError(f"{key} {value!r} is not a UTC timestamp")
    return value


def lint_twin(sha, check_runs, workflow_runs):
    """The `LintTwin` of a head whose newest lint run was cancelled, or None.
    The green job must have started after each cancelled run was created. Its
    finish proves nothing: it may have read the pull request before the edit."""
    runs = sorted((r for r in workflow_runs if _workflow_path(r) == LINT_WORKFLOW),
                  key=lambda r: r["id"])
    if not runs or runs[-1].get("conclusion") != "cancelled":
        return None
    check = _newest(check_runs, key=lambda c: c["name"]).get(LINT_JOB) or {}
    suite = (check.get("check_suite") or {}).get("id")
    green = next((r for r in runs if suite and r.get("check_suite_id") == suite), None)
    if green is None:
        return None
    cancelled = tuple(r for r in runs if r["id"] > green["id"])
    readings = [(row.get("status"), row.get("conclusion")) for row in (check, green)]
    if (readings != [("completed", "success")] * 2
            or any((r.get("status"), r.get("conclusion")) != ("completed", "cancelled")
                   for r in cancelled)
            or any(r.get("event") != "pull_request" or r.get("head_sha") != sha
                   for r in (green, *cancelled))):
        return None
    try:
        started = _time(check, "started_at")
        if not all(_time(r, "created_at") < started for r in (green, *cancelled)):
            return None
    except (LookupError, TypeError, ValueError):
        return None
    return LintTwin(green, check["id"], cancelled)


def _pull_of_run(pulls, run):
    """The number of the one pull request whose event can have started `run`,
    among every pull request there has been from its branch; None when several
    can, or none."""
    source = (run["head_repository"]["full_name"], run["head_branch"])
    created = _time(run, "created_at")
    numbers = {pull["number"] for pull in pulls
               if (pull["head"]["repo"]["full_name"], pull["head"]["ref"]) == source
               and _time(pull, "created_at") <= created
               and (pull["closed_at"] is None or _time(pull, "closed_at") >= created)}
    named = {pull["number"] for pull in run.get("pull_requests") or ()}
    if len(numbers) != 1 or (named and named != numbers):
        return None
    return numbers.pop()


def can_change_lint(path):
    """True when a change at `path` could change what a lint run executes: the
    workflow, the tool, or anything in the tool's directory it could import or
    launch. Python looks there before the standard library, so a file that did
    not exist before counts as much as a module the tool names. A name that is
    no identifier (`fleet-claim`) cannot be imported, and `tests` never is."""
    if path in (LINT_WORKFLOW, LINT_TOOL):
        return True
    if not path.startswith(f"{LINT_TOOL_DIR}/"):
        return False
    name, _, inside = path[len(LINT_TOOL_DIR) + 1:].partition("/")
    return name != "tests" if inside else name.split(".")[0].isidentifier()


def _ran_masters_lint(api, repo, sha, job, number):
    """True when lint job `job` checked out pull request `number`'s merge of
    `sha` into a commit of master, and that merge changed nothing the lint could
    load. The pull request's current file list cannot show this: a change leaves
    the list once master has it too."""
    log = api.get_text(f"repos/{repo}/actions/jobs/{job}/logs")
    fetched = set(MERGE_FETCH_RE.findall(log))
    if len(fetched) != 1:
        return False
    merge, pull = fetched.pop()
    parents = [row["sha"] for row in api.get(f"repos/{repo}/git/commits/{merge}")["parents"]]
    if int(pull) != number or len(parents) != 2 or parents[1] != sha:
        return False
    base = parents[0]
    # The second page of a comparison carries no files, which are not needed.
    onto = api.get(f"repos/{repo}/compare/{base}...{owed_workflows.TRUNK}?per_page=1&page=2")
    if onto["status"] not in ("ahead", "identical"):
        return False
    files = api.get(f"repos/{repo}/compare/{base}...{merge}")["files"]
    changed = [row["filename"] for row in files]
    changed += [row["previous_filename"] for row in files if row.get("previous_filename")]
    return len(files) < COMPARE_FILES_LIMIT and not any(map(can_change_lint, changed))


def _read_live_by_one_pull(api, repo, sha, twin, number):
    """True when the twin's runs are all of one pull request, the one the
    verdict is for, and the green one ran master's lint, which reads the title
    and body live. `number` is that pull request; None stands for every open one
    at `sha`."""
    owner = twin.green["head_repository"]["full_name"].split("/")[0]
    head = quote(f"{owner}:{twin.green['head_branch']}", safe="")
    pulls = list_all(api, f"repos/{repo}/pulls?state=all&head={head}")
    linted = {_pull_of_run(pulls, run) for run in (twin.green, *twin.cancelled)}
    if len(linted) != 1 or None in linted:
        return False
    judged = {number} if number is not None else {
        pull["number"] for pull in list_all(api, f"repos/{repo}/pulls?state=open")
        if pull["head"]["sha"] == sha}
    if judged - linted:
        return False
    number = linted.pop()
    pull = api.get(f"repos/{repo}/pulls/{number}")
    if pull["head"]["sha"] != sha or pull["base"]["ref"] != owed_workflows.TRUNK:
        return False
    events = list_all(api, f"repos/{repo}/issues/{number}/events")
    if any(event["event"] in BASE_CHANGES
           and _time(event, "created_at") >= _time(twin.green, "created_at")
           for event in events):
        return False
    return _ran_masters_lint(api, repo, sha, twin.job, number)


def settled_runs(api, repo, sha, check_runs, workflow_runs, always_run, statuses, owed=None,
                 number=None):
    """`workflow_runs` for `verdict`, without the cancelled lint runs an older
    green one answers for. `number` is the pull request the verdict is for; None
    makes it every open one at `sha`, as a commit status is. Anything short of
    proof leaves the runs in, so the head stays pending. The proof takes seven
    reads or more, made only when the head would pass with it. An unreadable
    answer raises ApiError."""
    twin = lint_twin(sha, check_runs, workflow_runs)
    if twin is None:
        return workflow_runs
    kept = [run for run in workflow_runs if run not in twin.cancelled]
    if verdict(check_runs, kept, always_run, statuses, owed)[0] != "success":
        return workflow_runs
    try:
        proved = _read_live_by_one_pull(api, repo, sha, twin, number)
    except (LookupError, TypeError, ValueError, AttributeError) as e:
        raise ApiError(f"cancelled lint run: {type(e).__name__}: {e}") from e
    return kept if proved else workflow_runs


# ----------------------------------------------------------------------
# Status read and write
# ----------------------------------------------------------------------
def commit_statuses(api, repo, sha):
    return list_all(api, f"repos/{repo}/commits/{sha}/status", "statuses")


def current_status(api, repo, sha, statuses=None):
    """`(state, description)` of this head's `all-checks` status, or None."""
    for status in commit_statuses(api, repo, sha) if statuses is None else statuses:
        if status.get("context") == CONTEXT:
            return status.get("state"), status.get("description") or ""
    return None


def passes_every_pull(current):
    """True when `current`, a `(state, description)` or None, is a success for
    any pull request at the head. A success in other words than `verdict`'s own
    is not: one with `ONE_PULL_NOTE` rests on the lint of one pull request."""
    return (current is not None and current[0] == "success"
            and EVERY_PULL_SUCCESS_RE.fullmatch(current[1]) is not None)


def head_workflow_runs(api, repo, sha):
    return list_all(api, f"repos/{repo}/actions/runs?head_sha={sha}", "workflow_runs")


def head_runs(api, repo, sha):
    """`(check runs, workflow runs)` of one head, as `verdict` takes them."""
    check_runs = list_all(api, f"repos/{repo}/commits/{sha}/check-runs?filter=latest",
                          "check_runs")
    return check_runs, head_workflow_runs(api, repo, sha)


def owed_on_head(api, repo, sha, deferred):
    """`{path: name}` of the deferred workflows commit `sha` owes: what its open
    pull requests aimed at master owe. The listing also names pull requests that
    merely contain the commit, a stacked child among them. Raises OwedError on
    any unreadable input."""
    owed = {}
    try:
        for pull in list_all(api, f"repos/{repo}/commits/{sha}/pulls"):
            if (pull["state"] != "open" or pull["head"]["sha"] != sha
                    or pull["base"]["ref"] != owed_workflows.TRUNK):
                continue
            path = f"repos/{repo}/pulls/{pull['number']}"
            count = api.get(path)["changed_files"]
            files = [row["filename"] for row in list_all(
                api, f"{path}/files", max_pages=owed_workflows.MAX_FILE_PAGES)]
            owed.update(owed_workflows.owed(deferred, pull["base"]["ref"], files, count))
    except (ApiError, LookupError, TypeError) as e:
        raise owed_workflows.OwedError(f"{type(e).__name__}: {e}") from e
    return owed


def write_status(api, repo, sha, state, description, target_url):
    fields = {"state": state, "context": CONTEXT, "description": description}
    if target_url:
        fields["target_url"] = target_url
    api.post(f"repos/{repo}/statuses/{sha}", fields)


def reconcile(api, repo, sha, root, target_url=None):
    """Compute and post the verdict for `sha`. Returns the posted-or-kept
    `(state, description)`."""
    statuses = commit_statuses(api, repo, sha)
    current = current_status(api, repo, sha, statuses)
    if current and current[0] == "success":
        current = ("pending", "recomputing")
        write_status(api, repo, sha, *current, target_url)
    check_runs, workflow_runs = head_runs(api, repo, sha)
    always_run = owed_always_run_workflows(
        api.get, repo, workflow_runs, always_run_workflows(root)
    )
    one_pull = False
    try:
        settled = settled_runs(api, repo, sha, check_runs, workflow_runs, always_run, statuses)
        one_pull = len(settled) < len(workflow_runs)
        workflow_runs = settled
        computed = verdict(check_runs, workflow_runs, always_run, statuses)
    except ApiError as e:
        computed = ("pending", f"cancelled lint run not settled: {e}"[:DESCRIPTION_LIMIT])
    # Only a head that would pass is asked what it owes: this runs once per
    # completed workflow, and the answer takes three reads or more.
    if computed[0] == "success":
        try:
            deferred = owed_workflows.deferred_workflows(workflow_texts(root))
            if set(deferred) - set(owed_workflows.builds(workflow_runs)):
                owed = owed_on_head(api, repo, sha, deferred)
                computed = verdict(check_runs, workflow_runs, always_run, statuses, owed)
        except owed_workflows.OwedError as e:
            computed = ("pending", f"owed workflows not computed: {e}"[:DESCRIPTION_LIMIT])
    if one_pull and computed[0] == "success":
        computed = ("success", computed[1] + ONE_PULL_NOTE)
    if computed != current:
        write_status(api, repo, sha, *computed, target_url)
    return computed


def main(argv=None, api=None):
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--repo", required=True, help="OWNER/NAME")
    parser.add_argument("--sha", required=True, help="the head commit, 40 hex digits")
    parser.add_argument("--root", default=".",
                        help="checkout of the default branch (workflow files are read here)")
    parser.add_argument("--target-url", default="", help="link the status points at")
    args = parser.parse_args(argv)
    if not SHA_RE.match(args.sha):
        parser.error(f"--sha must be 40 lowercase hex digits, got {args.sha!r}")
    if not re.match(r"^[\w.-]+/[\w.-]+$", args.repo):
        parser.error(f"--repo must be OWNER/NAME, got {args.repo!r}")
    if not (Path(args.root) / WORKFLOW_DIR).is_dir():
        parser.error(f"no {WORKFLOW_DIR} under --root {args.root}")
    try:
        state, description = reconcile(api or GhApi(), args.repo, args.sha, args.root,
                                       args.target_url)
    except ApiError as e:
        print(f"{CONTEXT}: {e}; no verdict written", file=sys.stderr)
        return 1
    print(f"{CONTEXT} {args.sha[:12]}: {state} — {description}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
