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
default branch's checkout), so a path-filtered workflow that never started on
a head is not counted, with one exception: a workflow whose trigger is limited
to pull requests aimed at master, on a head an open pull request aimed at master
owes it for (`fleet_owed_workflows`). An owed set that cannot be computed is
`pending`. A workflow run with no check run of its own (a startup failure, or
one still queued) is judged by its own status.

`fleet-automerge` applies the same verdict, through `head_runs` and `verdict`,
to a head whose posted status is still pending.

The status is written only when it differs from the current one, and a run
that starts from `success` writes `pending` before reading the checks, so a run
that dies part-way can never leave a stale `success` behind. Any API failure
exits 1 with no verdict written.

Never reads or runs pull request code: the workflow calling this has a write
token even for a pull request from a fork, so the only inputs are the API and
the default branch's workflow files.
"""

import argparse
import json
import re
import subprocess
import sys
from pathlib import Path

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

# pull_request filters that keep a workflow off some head pushes. A `types`
# list is a filter only when it drops one of GitHub's defaults.
PR_FILTER_KEYS = {"paths", "paths-ignore", "branches", "branches-ignore"}

PER_PAGE = 100
MAX_PAGES = 10
DESCRIPTION_LIMIT = 140
API_TIMEOUT_SECONDS = 60
SHA_RE = re.compile(r"^[0-9a-f]{40}$")


class ApiError(Exception):
    pass


class GhApi:
    """REST through the fleet's gh resolver."""

    def get(self, path):
        try:
            return json.loads(self._call(["api", path]) or "null")
        except ValueError as e:
            raise ApiError(f"gh api {path.split('?')[0]}: not JSON") from e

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
    always_run = always_run_workflows(root)
    computed = verdict(check_runs, workflow_runs, always_run, statuses)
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
