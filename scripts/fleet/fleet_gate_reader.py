#!/usr/bin/env python3
"""Read pull-request workflow gates and classify stale failed runs."""

import argparse
import base64
import datetime
import fnmatch
import json
import os
import re
import subprocess
from typing import NamedTuple
from urllib.parse import quote

import fleet_checks_aggregate
import fleet_github
import fleet_merge_class
import fleet_not_started
import fleet_owed_workflows as owed_workflows
from fleet_launch_admission import REBASE_SKIP_LABEL_RE

FAILED = {"failure", "timed_out", "startup_failure"}
# The rollup conclusions the auto-merge lane takes as green.
GREEN_CONCLUSIONS = ("SUCCESS", "SKIPPED")
RUN_URL_RE = re.compile(r"/actions/runs/(\d+)(?:/|$)")
PR_FILTER_KEYS = {"paths", "paths-ignore", "branches", "branches-ignore"}
DEFAULT_PR_TYPES = owed_workflows.DEFAULT_PR_TYPES
WORKFLOW_DIR = owed_workflows.WORKFLOW_DIR
SUITES_ANNOTATION_TITLE = "fleet-tests failed suites"
UNITEMIZED = "?"
# run_all.sh's identity for a suite that changed the checkout. The runner stops
# there, so its list says nothing about the suites after it.
SUITE_LIST_CUT_SHORT = "host-worktree-mutation"
# run_all.sh's identity for a suite that failed `--check-reads` alone. No
# reading on this host runs that check, so none can vouch for such a suite.
UNDECLARED_READ = "undeclared-read-"
# run_all.sh in a job log, whose lines lead with a time: its closing count of
# passed suites, and its line for each one.
PASSED_TALLY_RE = re.compile(
    r"^\S+ run_all\.sh: \d+ suite\(s\) .*?\b(\d+) passed\b", re.MULTILINE)
PASSED_SUITE_RE = re.compile(r"^\S+ PASS  (\S+)", re.MULTILINE)
SUITE_TOKEN_RE = re.compile(r"[A-Za-z0-9][\w.-]*(?:@[\w?.-]*)?")
MASTER_WALK_LIMIT = 20
# Master commits searched on each side of a base for its graded neighbours: one
# full page of a commit listing.
NEIGHBOUR_COMMITS = 100
# GitHub serves at most 1000 rows of a run listing filtered by date.
RUN_LISTING_PAGES = 10
# How long after a commit lands on master a run that belongs to it, or a
# pull-request run that still merged into its parent, can be created.
RUN_LAG_SECONDS = 3600
# The provenance check fleet_restack_carry.py writes on a patch-equal restacked
# head. Its external id is CARRY_PREFIX + the old head's full sha.
CARRY_CHECK = "restack-carry"
CARRY_PREFIX = "restack-carry:"
ACTIONS_APP_ID = 15368
# The child at position p from a stack's bottom is restacked p-1 times before
# its turn, and the long gates rarely finish on the heads in between. Two reads
# per hop, taken only while a gate still lacks a reading.
CARRY_HOPS = 16
# How GitHub records a base change: an edit, and its own retarget of a native
# stack's child.
BASE_CHANGE_EVENTS = {"base_ref_changed", "automatic_base_change_succeeded"}
FULL_SHA_RE = re.compile(r"^[0-9a-f]{40}$")
CLAIM_PREFIXES = (
    "fleet:claim-",
    "fleet:amending-",
    "fleet:resolving-",
    "fleet:reviewing-",
)


class Unreadable(Exception):
    pass


class Gone(Unreadable):
    """GitHub answered that it no longer has the data; asking again cannot help."""


def gh_api(path):
    """Return JSON from a REST path; a 404 is None."""
    try:
        run = fleet_github.run(
            ["api", path], capture_output=True, text=True, timeout=60
        )
    except (OSError, subprocess.TimeoutExpired) as exc:
        raise Unreadable(f"gh api {path.split('?')[0]}: {exc}") from exc
    if run.returncode != 0:
        if "HTTP 404" in run.stderr:
            return None
        last = run.stderr.strip().splitlines()[-1:] or [f"exit {run.returncode}"]
        raise Unreadable(f"gh api {path.split('?')[0]}: {last[0]}")
    try:
        return json.loads(run.stdout)
    except ValueError as exc:
        raise Unreadable(f"gh api {path.split('?')[0]}: not JSON") from exc


def gh_api_text(path):
    """Return text from a REST path; Gone when GitHub no longer has it."""
    try:
        run = fleet_github.run(
            ["api", path], capture_output=True, text=True, timeout=60
        )
    except (OSError, subprocess.TimeoutExpired) as exc:
        raise Unreadable(f"gh api {path.split('?')[0]}: {exc}") from exc
    if run.returncode != 0:
        last = run.stderr.strip().splitlines()[-1:] or [f"exit {run.returncode}"]
        gone = re.search(r"HTTP (?:404|410)\b", run.stderr)
        raise (Gone if gone else Unreadable)(f"gh api {path.split('?')[0]}: {last[0]}")
    return run.stdout


def gh_api_list(path, key=None, per_page=100, max_pages=3, total=None):
    """Read a complete REST list, failing closed on a truncated tail. `total`,
    GitHub's own count of the items, proves a full last page complete."""
    items = []
    separator = "&" if "?" in path else "?"
    for page in range(1, max_pages + 1):
        query = f"{separator}per_page={per_page}"
        if page > 1:
            query += f"&page={page}"
        body = gh_api(path + query)
        page_items = ((body or {}).get(key) if key else body) or []
        items.extend(page_items)
        if len(page_items) < per_page:
            return items
    if len(items) == total:
        return items
    raise Unreadable(f"gh api {path}: more than {per_page * max_pages} items")


def _workflow_path(run):
    return (run.get("path") or "").split("@", 1)[0]


def run_order(run):
    return run.get("created_at") or "", run.get("id") or 0


def _with_lag(stamp):
    """A GitHub timestamp moved RUN_LAG_SECONDS later."""
    form = "%Y-%m-%dT%H:%M:%SZ"
    moved = datetime.datetime.strptime(stamp, form) + datetime.timedelta(seconds=RUN_LAG_SECONDS)
    return moved.strftime(form)


def _flow_items(value):
    return re.findall(r"[A-Za-z_][\w-]*", value)


def _block(lines, start):
    indent = len(lines[start]) - len(lines[start].lstrip())
    end = start + 1
    while end < len(lines) and (
        not lines[end].strip()
        or len(lines[end]) - len(lines[end].lstrip()) > indent
    ):
        end += 1
    return lines[start + 1 : end], end


def _mapping(lines):
    body = [line for line in lines if line.strip()]
    if not body:
        return {}
    if body[0].lstrip().startswith("- "):
        return None
    indent = min(len(line) - len(line.lstrip()) for line in body)
    keys = {}
    index = 0
    while index < len(lines):
        line = lines[index]
        if line.strip() and len(line) - len(line.lstrip()) == indent:
            key, _, value = line.strip().partition(":")
            children, index = _block(lines, index)
            keys[key.strip().strip("'\"")] = (value.strip(), children)
        else:
            index += 1
    return keys


def pr_gate(text):
    """Whether a workflow's pull_request trigger fires on every head push."""
    lines = [re.sub(r"(^|\s)#.*", "", line).rstrip() for line in text.splitlines()]
    at = next(
        (
            index
            for index, line in enumerate(lines)
            if re.match(r"""^["']?on["']?\s*:""", line)
        ),
        None,
    )
    if at is None:
        return False
    inline = lines[at].split(":", 1)[1].strip()
    if inline:
        return "pull_request" in _flow_items(inline)
    block, _ = _block(lines, at)
    events = _mapping(block)
    if events is None:
        return "pull_request" in [
            line.strip()[2:].strip().strip("'\"")
            for line in block
            if line.strip().startswith("- ")
        ]
    if "pull_request" not in events:
        return False
    value, children = events["pull_request"]
    if value.startswith("{"):
        filters = {
            key.strip(): item
            for key, _, item in (
                part.partition(":")
                for part in re.split(r",\s*(?![^\[]*\])", value.strip("{}"))
            )
        }
    elif value and value not in ("~", "null"):
        return False
    else:
        filters = {
            key: item if item else " ".join(child.strip() for child in nested)
            for key, (item, nested) in (_mapping(children) or {}).items()
        }
    if PR_FILTER_KEYS & set(filters):
        return False
    return "types" not in filters or DEFAULT_PR_TYPES <= set(
        _flow_items(filters["types"])
    )


def _event_path_filter(text, event):
    """The event's (`paths` or `paths-ignore`, patterns), or None."""
    lines = [re.sub(r"(^|\s)#.*", "", line).rstrip() for line in text.splitlines()]
    at = next(
        (
            index
            for index, line in enumerate(lines)
            if re.match(r"""^["']?on["']?\s*:""", line)
        ),
        None,
    )
    if at is None or lines[at].split(":", 1)[1].strip():
        return None
    events = _mapping(_block(lines, at)[0]) or {}
    if event not in events:
        return None
    value, children = events[event]
    if value and value not in ("~", "null"):
        return None
    filters = _mapping(children) or {}
    for key in ("paths", "paths-ignore"):
        if key not in filters:
            continue
        inline, nested = filters[key]
        if inline.startswith("["):
            patterns = [
                item.strip().strip("'\"")
                for item in inline.strip("[]").split(",")
                if item.strip().strip("'\"")
            ]
        else:
            patterns = [
                line.strip()[2:].strip().strip("'\"")
                for line in nested
                if line.strip().startswith("- ")
            ]
        return (key, patterns) if patterns else None
    return None


def _selected_by_paths(path, patterns):
    selected = False
    for pattern in patterns:
        negative = pattern.startswith("!")
        candidate = pattern[1:] if negative else pattern
        if fnmatch.fnmatchcase(path, candidate):
            selected = not negative
    return selected


# --- The checks of one head, as GitHub's rollup lists them -------------------------

def is_all_checks(item, state):
    return (isinstance(item, dict) and item.get("__typename") == "StatusContext"
            and item.get("context") == fleet_checks_aggregate.CONTEXT
            and item.get("state") == state)


def check_block_reason(rollup):
    """Why the rollup is short of green, or None. A pending `all-checks` status
    is no reason here: the auto-merge lane computes that verdict itself."""
    if not isinstance(rollup, list) or not rollup:
        return "no checks on the head"
    for item in fleet_merge_class.drop_superseded_cancelled(rollup, GREEN_CONCLUSIONS):
        if not isinstance(item, dict):
            return "unreadable check entry"
        if is_all_checks(item, "PENDING"):
            continue
        kind = item.get("__typename")
        name = item.get("name") or item.get("context") or "?"
        if kind == "StatusContext" and item.get("context") == "trial-merge":
            continue
        if kind == "CheckRun":
            if item.get("status") != "COMPLETED" or item.get("conclusion") not in GREEN_CONCLUSIONS:
                return (f"check {name} is {item.get('status') or '?'}/"
                        f"{item.get('conclusion') or '?'}")
        elif kind == "StatusContext":
            if item.get("state") != "SUCCESS":
                return f"status {name} is {item.get('state') or '?'}"
        else:
            return f"check {name} has unknown type {kind!r}"
    return None


def _check_cancelled(item):
    return (isinstance(item, dict) and item.get("__typename") == "CheckRun"
            and item.get("status") == "COMPLETED" and item.get("conclusion") == "CANCELLED")


def cancelled_checks(rollup):
    """The cancelled check runs of a rollup that no later green run replaced."""
    return [item for item in fleet_merge_class.drop_superseded_cancelled(
        rollup, GREEN_CONCLUSIONS) if _check_cancelled(item)]


def _check_unfinished(item):
    if not isinstance(item, dict):
        return False
    if item.get("__typename") == "StatusContext":
        return item.get("state") in ("PENDING", "EXPECTED")
    return item.get("__typename") == "CheckRun" and item.get("status") != "COMPLETED"


def _run_of_check(item, runs):
    """The run a rollup entry's own URL names, of `runs` by id, or None."""
    found = RUN_URL_RE.search((item.get("detailsUrl") if isinstance(item, dict) else None) or "")
    return runs.get(int(found[1])) if found else None


class CancelledRun(NamedTuple):
    """What a cancelled check of one workflow asks for on a head."""
    path: str
    state: str
    run: dict  # the workflow's newest pull_request run, or the run the check names


# The states of a `CancelledRun`.
RERUN = "rerun"            # the first attempt of a required check: a re-run answers it
UNFINISHED = "unfinished"  # a run of the workflow is queued or running
AGAIN = "again"            # cancelled on a later attempt
FOREIGN = "foreign"        # of another pull request, or of none that can be named
BY_HAND = "by-hand"        # not a required check, or not of the newest pull_request run


class CancelledRuns(NamedTuple):
    rows: tuple     # one CancelledRun per workflow, in the order of their paths
    blocked: str    # why a re-run of every `RERUN` row would not turn the head green, or ""
    waiting: str    # the check or the run on the head that has not finished, or ""


class GateReader:
    """One repository's workflow and master-run readings."""

    def __init__(self, slug):
        self.slug = slug
        self.branch = None
        self.gates = None
        self.workflow_texts = {}
        self.deferred = None
        self.head_runs = {}
        self.pull_files = {}
        self.master = {}
        self.master_listings = {}
        self.master_by_sha = {}
        self.jobs = {}
        self.run_checkouts = {}
        self.run_pulls = {}
        self.around = {}
        self.created_listings = {}
        self.parents = {}
        self.commits = {}
        self.push_filters = {}
        self.suites = {}
        self.passed = {}
        self.malformed_suites = set()
        self.started = {}
        self.unread_starts = set()
        self.not_started = {}
        self.owed = {}
        self.required = None

    def load(self):
        if self.gates is not None:
            return
        self.load_branch()
        listing = gh_api(
            f"repos/{self.slug}/contents/{WORKFLOW_DIR}?ref={self.branch}"
        ) or []
        gates = []
        for entry in listing:
            if entry.get("type") != "file" or not entry["name"].endswith(
                (".yml", ".yaml")
            ):
                continue
            blob = gh_api(
                f"repos/{self.slug}/contents/{entry['path']}?ref={self.branch}"
            )
            if blob is None:
                raise Unreadable(f"{entry['path']} vanished mid-read")
            text = base64.b64decode(blob["content"]).decode("utf-8", "replace")
            self.workflow_texts[entry["path"]] = text
            if pr_gate(text):
                gates.append(entry["path"])
        self.gates = sorted(gates)

    def load_branch(self):
        if self.branch is not None:
            return
        info = gh_api(f"repos/{self.slug}")
        if info is None:
            raise Unreadable(f"repos/{self.slug} not found")
        self.branch = info["default_branch"]

    def completed_master_runs(self, path):
        if path not in self.master_listings:
            name = path.rsplit("/", 1)[-1]
            runs = gh_api(
                f"repos/{self.slug}/actions/workflows/{name}/runs"
                f"?branch={self.branch}&status=completed"
                f"&per_page={MASTER_WALK_LIMIT}"
            )
            self.master_listings[path] = (
                (runs or {}).get("workflow_runs") or []
            )[:MASTER_WALK_LIMIT]
        return self.master_listings[path]

    def run_jobs(self, run_id):
        if run_id not in self.jobs:
            self.jobs[run_id] = gh_api_list(
                f"repos/{self.slug}/actions/runs/{run_id}/jobs", key="jobs"
            )
        return self.jobs[run_id]

    def master_run(self, path, skip_cancelled=False):
        """Master's newest completed run that did its work, or None. A
        cancelled run is returned as it is unless `skip_cancelled`."""
        key = (path, skip_cancelled)
        if key not in self.master:
            graded = None
            for run in self.completed_master_runs(path):
                if skip_cancelled and run.get("conclusion") == "cancelled":
                    continue
                if run.get("conclusion") != "success":
                    graded = run
                    break
                jobs = self.run_jobs(run["id"])
                if not any(job.get("conclusion") == "skipped" for job in jobs):
                    graded = run
                    break
            self.master[key] = graded
        return self.master[key]

    def run_checkout(self, run):
        """What a pull-request run's checkout merged: `{"head", "base", "pull"}`
        with `pull` None when the log does not name it, or None when no log
        still names the merge. Unreadable when a log that could name it was not
        served."""
        run_id = run["id"]
        if run_id not in self.run_checkouts:
            found = unserved = None
            jobs = self.run_jobs(run_id)
            for job in jobs:
                try:
                    text = gh_api_text(
                        f"repos/{self.slug}/actions/jobs/{job['id']}/logs"
                    )
                except Gone:
                    continue
                except Unreadable as exc:
                    unserved = exc
                    continue
                pull = re.search(r"\brefs/(?:remotes/)?pull/(\d+)/merge\b", text)
                if pull:
                    self.run_pulls[run_id] = int(pull.group(1))
                match = re.search(
                    r"\bMerge ([0-9a-f]{7,40}) into ([0-9a-f]{40})\b", text
                )
                if match:
                    found = {"head": match.group(1), "base": match.group(2),
                             "pull": self.run_pulls.get(run_id)}
                    break
            if found is None and unserved is not None:
                raise unserved
            self.run_checkouts[run_id] = found
        return self.run_checkouts[run_id]

    def run_base(self, run):
        """The master commit a pull-request run's checkout merged into, or None
        when no log still names it. Unreadable as `run_checkout` is."""
        checkout = self.run_checkout(run)
        return checkout["base"] if checkout else None

    def master_run_at(self, path, sha):
        """The newest run of `path` on one master commit, including unfinished runs."""
        key = (path, sha)
        if key not in self.master_by_sha:
            name = path.rsplit("/", 1)[-1]
            body = gh_api(
                f"repos/{self.slug}/actions/workflows/{name}/runs"
                f"?branch={self.branch}&head_sha={sha}&per_page=100"
            )
            runs = (body or {}).get("workflow_runs") or []
            self.master_by_sha[key] = max(runs, key=run_order, default=None)
        return self.master_by_sha[key]

    def newest_master_runs(self, path):
        """`{sha: its newest run}` of `path` on master, unfinished ones included,
        from one listing: every run in it has the state of the same moment. A
        commit older than the listing is not in it."""
        name = path.rsplit("/", 1)[-1]
        body = gh_api(
            f"repos/{self.slug}/actions/workflows/{name}/runs?branch={self.branch}&per_page=100")
        runs = sorted((body or {}).get("workflow_runs") or [], key=run_order)
        return {run["head_sha"]: run for run in runs}

    def newest_run(self, path):
        """The newest run of `path` on any branch, or None."""
        name = path.rsplit("/", 1)[-1]
        body = gh_api(f"repos/{self.slug}/actions/workflows/{name}/runs?per_page=1")
        return next(iter((body or {}).get("workflow_runs") or []), None)

    def run_grade(self, run):
        """Green, red, skipped, or None when a master run has no grade."""
        if not run or run.get("status") != "completed":
            return None
        conclusion = run.get("conclusion")
        if conclusion in FAILED:
            return "red" if self.known_started(run) else None
        if conclusion != "success":
            return None
        jobs = self.run_jobs(run["id"])
        if any(job.get("conclusion") == "skipped" for job in jobs):
            return "skipped"
        return "green"

    def commit(self, sha):
        if sha not in self.commits:
            body = gh_api(
                f"repos/{self.slug}/commits/{sha}?per_page=100&page=1"
            ) or {}
            files = list(body.get("files") or [])
            page = 2
            while len(files) == 100 * (page - 1) and page <= 30:
                tail = gh_api(
                    f"repos/{self.slug}/commits/{sha}?per_page=100&page={page}"
                ) or {}
                batch = tail.get("files") or []
                files.extend(batch)
                if len(batch) < 100:
                    break
                page += 1
            if page > 30 and len(files) == 3000:
                raise Unreadable(f"commit {sha} changes more than 3000 files")
            self.commits[sha] = {**body, "files": files}
        return self.commits[sha]

    def first_parent(self, sha):
        if sha not in self.parents:
            parents = self.commit(sha).get("parents") or []
            self.parents[sha] = parents[0].get("sha") if parents else None
        return self.parents[sha]

    def push_filter(self, path):
        if path not in self.push_filters:
            self.load_branch()
            blob = gh_api(f"repos/{self.slug}/contents/{path}?ref={self.branch}")
            if not blob or not blob.get("content"):
                self.push_filters[path] = None
            else:
                text = base64.b64decode(blob["content"]).decode("utf-8", "replace")
                self.push_filters[path] = _event_path_filter(text, "push")
        return self.push_filters[path]

    def commit_skips_workflow(self, path, sha):
        filtering = self.push_filter(path)
        files = self.commit(sha).get("files") or []
        names = [row.get("filename") for row in files if row.get("filename")]
        if (not filtering or not names or filtering[0] != "paths"
                or any(row.get("status") == "renamed" for row in files)):
            return False
        return not any(_selected_by_paths(name, filtering[1]) for name in names)

    def reading_at(self, path, base):
        """The graded run on `base`, or on the ancestor whose reading carries
        forward to it unchanged; None when neither exists."""
        self.load_branch()
        sha = base
        for _step in range(MASTER_WALK_LIMIT):
            run = self.master_run_at(path, sha)
            grade = self.run_grade(run)
            if grade in {"green", "red"}:
                return run
            if grade != "skipped" and not (
                run is None and self.commit_skips_workflow(path, sha)
            ):
                return None
            sha = self.first_parent(sha)
            if not sha:
                return None
        return None

    def base_reading(self, path, base):
        """Return (`read`, run), (`none`, None), or (`unread`, None) for `base`.

        The run may be the first graded one on a later commit, and then it is
        red. `reading_at` answers for `base` alone."""
        run = self.reading_at(path, base)
        if run is not None:
            return "read", run

        if not self.completed_master_runs(path):
            return "none", None
        comparison = gh_api(f"repos/{self.slug}/compare/{base}...{self.branch}")
        if not comparison or comparison.get("status") not in {"ahead", "identical"}:
            return "unread", None
        commits = comparison.get("commits") or []
        if comparison.get("total_commits", len(commits)) != len(commits):
            return "unread", None
        for commit in commits:
            candidate = commit.get("sha")
            if not candidate:
                return "unread", None
            run = self.master_run_at(path, candidate)
            grade = self.run_grade(run)
            if grade in {None, "skipped"}:
                continue
            if grade == "red":
                return "read", run
            return "unread", None
        return "unread", None

    def runs_created(self, path, query, start, end):
        """The runs of `path` matching `query` created from `start` to `end`."""
        key = (path, query, start, end)
        if key not in self.created_listings:
            name = path.rsplit("/", 1)[-1]
            self.created_listings[key] = gh_api_list(
                f"repos/{self.slug}/actions/workflows/{name}/runs"
                f"?{query}&created={start}..{end}",
                key="workflow_runs",
                max_pages=RUN_LISTING_PAGES,
            )
        return self.created_listings[key]

    def master_around(self, path, base):
        """`(before, after)`: up to NEIGHBOUR_COMMITS master commits on each side
        of `base`, nearest first, as `{"sha", "at", "run"}` with the newest run of
        `path` on that commit or None. None when `base` is not on master."""
        key = (path, base)
        if key not in self.around:
            self.load_branch()
            page = f"per_page={NEIGHBOUR_COMMITS}"
            ahead = gh_api(f"repos/{self.slug}/compare/{base}...{self.branch}?{page}")
            if not ahead or ahead.get("status") not in {"ahead", "identical"}:
                self.around[key] = None
                return None
            later = ahead.get("commits") or []
            upto = gh_api(f"repos/{self.slug}/commits?sha={base}&{page}") or []
            sides = [
                [{"sha": row["sha"], "at": row["commit"]["committer"]["date"]} for row in side]
                for side in (upto[1:], later)
            ]
            rows = sides[0] + sides[1]
            newest = {}
            if rows:
                cut = ahead.get("total_commits", len(later)) > len(later)
                stamps = [row["at"] for row in rows]
                for run in self.runs_created(
                    path,
                    f"branch={self.branch}",
                    min(stamps),
                    _with_lag(max(stamps)) if cut else "*",
                ):
                    sha = run.get("head_sha")
                    if sha not in newest or run_order(run) > run_order(newest[sha]):
                        newest[sha] = run
            for row in rows:
                row["run"] = newest.get(row["sha"])
            self.around[key] = tuple(sides)
        return self.around[key]

    def nearest_graded(self, commits):
        """`(index, grade)` of the first of `commits` whose run is green or red,
        or None."""
        for index, row in enumerate(commits):
            grade = row["run"] and self.run_grade(row["run"])
            if grade in {"green", "red"}:
                return index, grade
        return None

    def other_runs(self, path, run, start, end):
        """`(failed, unfinished)`: the runs of `path` other pull requests had
        while master moved from the commit of `start` to the commit of `end`.
        A branch's own runs and those of a child stacked on it are left out,
        and so is a failure GitHub never started. `failed` reaches past `end`
        by the lag of a merge commit; its bases are for the caller to check."""
        branch = run.get("head_branch")
        failed, unfinished = [], []
        for other in self.runs_created(
            path, "event=pull_request", start, _with_lag(end)
        ):
            bases = {
                (pull.get("base") or {}).get("ref")
                for pull in other.get("pull_requests") or []
            }
            if other.get("head_branch") == branch or branch in bases:
                continue
            if other.get("status") != "completed":
                on_master = not bases or self.branch in bases
                if on_master and (other.get("created_at") or "") <= end:
                    unfinished.append(other)
            elif other.get("conclusion") in FAILED and self.known_started(other):
                failed.append(other)
        return failed, unfinished

    def pull_name(self, run):
        """`#<number>` of the pull request a run tested, else its branch."""
        numbers = [pull["number"] for pull in run.get("pull_requests") or []]
        number = numbers[0] if numbers else self.run_pulls.get(run["id"])
        return f"#{number}" if number else f"`{run.get('head_branch') or run['id']}`"

    def master_conclusion(self, path):
        run = self.master_run(path)
        if run and self.never_started(run):
            return "not started"
        return run["conclusion"] if run else "none"

    def job_annotations(self, job_id):
        return gh_api_list(f"repos/{self.slug}/check-runs/{job_id}/annotations")

    def never_started(self, run):
        if run["conclusion"] != "failure":
            return False
        run_id = run["id"]
        if run_id not in self.started:
            try:
                jobs = self.run_jobs(run_id)
                text = fleet_not_started.run_not_started_text(jobs, self.job_annotations)
            except Unreadable:
                text = None
                self.unread_starts.add(run_id)
            self.started[run_id] = text
            if text is not None:
                self.not_started[run_id] = (run.get("created_at") or "", text)
        return self.started[run_id] is not None

    def known_started(self, run):
        """Whether a failed run started. `never_started` reads a request that
        failed as a started run; here it is Unreadable."""
        if self.never_started(run):
            return False
        if run["id"] in self.unread_starts:
            raise Unreadable(f"whether run {run['id']} started could not be read")
        return True

    def not_starting_since(self):
        if not self.not_started:
            return None
        run_id = min(self.not_started, key=lambda item: (self.not_started[item][0], item))
        return self.not_started[run_id]

    def failed_suites(self, run_id):
        if run_id in self.suites:
            return self.suites[run_id]
        found = None
        jobs = self.run_jobs(run_id)
        for job in jobs:
            annotations = gh_api_list(
                f"repos/{self.slug}/check-runs/{job['id']}/annotations"
            )
            for annotation in annotations:
                if annotation.get("title") != SUITES_ANNOTATION_TITLE:
                    continue
                found = found or set()
                tokens = (annotation.get("message") or "").split()
                if not tokens or not all(map(SUITE_TOKEN_RE.fullmatch, tokens)):
                    self.malformed_suites.add(run_id)
                for token in tokens:
                    suite, _, identity = token.partition("@")
                    found.add((suite, identity or UNITEMIZED))
        self.suites[run_id] = found
        return found

    def passed_suites(self, run_id):
        """The suites a run's log says passed; none when no log gives them all.
        A run succeeds with suites that were skipped or that its tree does not
        have, and annotates only failed ones."""
        if run_id not in self.passed:
            found = set()
            for job in self.run_jobs(run_id):
                try:
                    text = gh_api_text(f"repos/{self.slug}/actions/jobs/{job['id']}/logs")
                except Gone:
                    continue
                tally = PASSED_TALLY_RE.findall(text)
                names = PASSED_SUITE_RE.findall(text)
                if len(tally) == 1 and int(tally[0]) == len(names):
                    found.update(names)
            self.passed[run_id] = found
        return self.passed[run_id]

    def own_failures(self, head_run, master_run):
        head = self.failed_suites(head_run["id"])
        master = self.failed_suites(master_run["id"])
        if head is None or master is None:
            return None
        return {
            suite
            for suite, identity in head
            if identity == UNITEMIZED or (suite, identity) not in master
        }

    def listed_suites(self, run_id):
        """The run's failed suites as `(name, identity)` pairs, or None without
        a well-formed list, which is never evidence that no suite failed."""
        found = self.failed_suites(run_id)
        return found if found and run_id not in self.malformed_suites else None

    def suite_split(self, head_run, master_run):
        """`(shared, head_only)`: the head run's failed suites as sorted
        `<suite>@<identity>` tokens, split by whether master's run fails a suite
        of the same name. None when either run has no `listed_suites`."""
        head = self.listed_suites(head_run["id"])
        master = self.listed_suites(master_run["id"])
        if head is None or master is None:
            return None
        master_names = {suite for suite, _ in master}
        shared, head_only = [], []
        for suite, identity in sorted(head):
            (shared if suite in master_names else head_only).append(f"{suite}@{identity}")
        return shared, head_only

    def all_runs(self, sha):
        if sha not in self.head_runs:
            self.head_runs[sha] = gh_api_list(
                f"repos/{self.slug}/actions/runs?head_sha={sha}", key="workflow_runs"
            )
        return self.head_runs[sha]

    def required_checks(self):
        """The names of the checks GitHub requires on master, asked for once: a
        failed read is the answer for the rest of the run too."""
        if self.required is None:
            try:
                record = gh_api(f"repos/{self.slug}/branches/{owed_workflows.TRUNK}")
                if record is None:
                    raise Unreadable(f"{self.slug} has no branch {owed_workflows.TRUNK}")
                rules = (record.get("protection") or {}).get("required_status_checks") or {}
                self.required = frozenset(rules.get("contexts") or ())
            except Unreadable as exc:
                self.required = exc
        if isinstance(self.required, Unreadable):
            raise self.required
        return self.required

    def is_run_of(self, run, number):
        """Whether `run` can only have been started by pull request `number`."""
        try:
            owner = run["head_repository"]["full_name"].split("/")[0]
            head = quote(f"{owner}:{run['head_branch']}", safe="")
            pulls = gh_api_list(f"repos/{self.slug}/pulls?state=all&head={head}")
            return fleet_checks_aggregate.pull_of_run(pulls, run) == number
        except (LookupError, TypeError, ValueError, AttributeError) as exc:
            raise Unreadable(f"the pull request of run {run.get('id')}: "
                             f"{type(exc).__name__}: {exc}") from exc

    def cancelled_runs(self, number, sha, rollup):
        """The `CancelledRuns` of pull request `number`'s head `sha`, whose
        checks are `rollup`. A cancelled check that a later green run replaced
        is not one. An unfinished run is waited for whatever its workflow, since
        the rollup does not show a run before its first job. The merge lane and
        the digest both read a head here, so they agree on which one a re-run
        cures."""
        entries = fleet_merge_class.drop_superseded_cancelled(rollup, GREEN_CONCLUSIONS)
        rest = [item for item in entries if not _check_cancelled(item)]
        finished = [item for item in rest if not _check_unfinished(item)]
        unfinished = [item for item in rest if _check_unfinished(item)]
        runs = {run["id"]: run for run in self.all_runs(sha)}
        cited = {}
        for item in cancelled_checks(rollup):
            run = _run_of_check(item, runs)
            if run is None:
                raise Unreadable(f"cancelled check {item.get('name')} names no listed run "
                                 f"on head {sha[:9]}")
            names, named = cited.setdefault(_workflow_path(run), (set(), []))
            names.add(item.get("name"))
            named.append(run)
        rows = tuple(self._cancelled_run(number, sha, path, *cited[path])
                     for path in sorted(cited))
        blocked = (check_block_reason(finished) if finished else None) or next(
            (f"{row.path} needs a re-run by hand" for row in rows
             if row.state not in (RERUN, UNFINISHED)), "")
        waiting = (check_block_reason(unfinished) if unfinished else None) or next(
            (f"{_workflow_path(run)} has an unfinished run" for run in runs.values()
             if run.get("status") != "completed"), "")
        return CancelledRuns(rows, blocked, waiting)

    def cancelled_run(self, number, sha, rollup, path):
        """The `CancelledRun` of one workflow on the head, or None. Nothing of
        another workflow is part of the answer, whether or not it can be read."""
        runs = {run["id"]: run for run in self.all_runs(sha)}
        entries = [(item, _run_of_check(item, runs)) for item in rollup if isinstance(item, dict)]
        own = [(item, run) for item, run in entries if run and _workflow_path(run) == path]
        jobs = {item.get("name") for item, _ in own}
        if any(run is None and item.get("name") in jobs for item, run in entries):
            raise Unreadable(f"a check of {path} names no listed run on head {sha[:9]}")
        cancelled = cancelled_checks(rollup)
        cited = [(item.get("name"), run) for item, run in own if item in cancelled]
        if not cited:
            return None
        names, named = zip(*cited)
        return self._cancelled_run(number, sha, path, set(names), named)

    def _cancelled_run(self, number, sha, path, names, named):
        own = [run for run in self.all_runs(sha) if _workflow_path(run) == path]
        newest = max((run for run in own if run.get("event") == "pull_request"),
                     key=run_order, default=None)
        if any(run.get("status") != "completed" for run in own):
            return CancelledRun(path, UNFINISHED, newest or max(named, key=run_order))
        current = newest is not None and newest.get("conclusion") == "cancelled"
        run = newest if current else max(named, key=run_order)
        if not self.is_run_of(run, number):
            return CancelledRun(path, FOREIGN, run)
        if not current:
            return CancelledRun(path, BY_HAND, run)
        if newest.get("run_attempt") != 1:
            return CancelledRun(path, AGAIN, newest)
        if not names <= self.required_checks():
            return CancelledRun(path, BY_HAND, newest)
        return CancelledRun(path, RERUN, newest)

    def owed_gates(self, sha):
        if sha not in self.owed:
            self.load()
            try:
                owed = fleet_checks_aggregate.owed_always_run_workflows(
                    gh_api,
                    self.slug,
                    self.all_runs(sha),
                    {path: path for path in self.gates},
                    self.branch,
                )
            except fleet_checks_aggregate.ApiError as exc:
                raise Unreadable(str(exc)) from exc
            self.owed[sha] = set(owed)
        return self.owed[sha]

    def in_flight(self, sha):
        return any(run.get("status") in {"queued", "in_progress"}
                   for run in self.all_runs(sha))

    def file_rows(self, number):
        """`(GitHub's changed-file rows, its count of them)`, asked for once:
        a failed read is the answer for the rest of the run too."""
        if number not in self.pull_files:
            try:
                pull = gh_api(f"repos/{self.slug}/pulls/{number}")
                count = (pull or {}).get("changed_files")
                rows = gh_api_list(f"repos/{self.slug}/pulls/{number}/files",
                                   max_pages=owed_workflows.MAX_FILE_PAGES, total=count)
                self.pull_files[number] = rows, count
            except Unreadable as exc:
                self.pull_files[number] = exc
        answer = self.pull_files[number]
        if isinstance(answer, Unreadable):
            raise answer
        return answer

    def changed_files(self, number):
        """`(files, GitHub's count of them)`."""
        rows, count = self.file_rows(number)
        return [row["filename"] for row in rows], count

    def touched_paths(self, number):
        """Every changed file's path, and the old path of each renamed one.
        Unreadable when GitHub's list is not the whole change."""
        rows, count = self.file_rows(number)
        if not rows or len(rows) != count:
            raise Unreadable(f"GitHub listed {len(rows)} of "
                             f"{'?' if count is None else count} changed files")
        return [path for row in rows
                for path in (row["filename"], row.get("previous_filename")) if path]

    def deferred_workflows(self):
        """OwedError when a workflow file cannot be read for the answer."""
        self.load()
        if self.deferred is None:
            self.deferred = owed_workflows.deferred_workflows(self.workflow_texts)
        return self.deferred

    def deferred_unbuilt(self, sha):
        """The deferred workflows with no build on `sha`: no pull_request run,
        or a newest one that concluded skipped."""
        deferred = self.deferred_workflows()
        built = owed_workflows.builds(self.all_runs(sha)) if deferred else {}
        return {path: row for path, row in deferred.items() if path not in built}

    def admitted(self, pr, deferred):
        """`{path: name}`: which of `deferred` the PR's changed files admit,
        whatever its base. OwedError when GitHub's file list is incomplete."""
        if not deferred:
            return {}
        files, count = self.changed_files(pr["number"])
        return owed_workflows.owed(deferred, owed_workflows.TRUNK, files, count)

    def lints_last_started(self, sha):
        """When the newest pull_request run of an always-run workflow started on
        `sha`, "" with none. Only a workflow on GitHub's default event types
        counts: one that lists `edited` is started by the base change itself."""
        newest = owed_workflows.newest_pull_request_runs(self.all_runs(sha))
        return max(
            (newest[path].get("created_at") or "" for path in self.gates
             if path in newest
             and owed_workflows.pull_request_types(self.workflow_texts[path]) == DEFAULT_PR_TYPES),
            default="",
        )

    def latest_runs(self, sha):
        latest = {}
        for run in self.all_runs(sha):
            if run.get("status") != "completed" or run.get("conclusion") == "cancelled":
                continue
            path = run.get("path", "").split("@", 1)[0]
            if path not in latest or (run["created_at"], run["id"]) > (
                latest[path]["created_at"],
                latest[path]["id"],
            ):
                latest[path] = run
        return latest

    def readings(self, sha):
        """`latest_runs`, with each deferred workflow read from its build
        alone: the newest pull_request run, and no reading when that run was
        skipped, was cancelled or has not completed. A dispatched run of a
        deferred workflow may do other work than the pull request's."""
        latest = self.latest_runs(sha)
        deferred = self.deferred_workflows()
        if not deferred:
            return latest
        readings = {path: run for path, run in latest.items() if path not in deferred}
        for path, run in owed_workflows.builds(self.all_runs(sha)).items():
            if (path in deferred and run.get("status") == "completed"
                    and run.get("conclusion") != "cancelled"):
                readings[path] = run
        return readings

    def carry_source(self, sha):
        """The head a trusted restack-carry check on `sha` names, or None.

        Trusted means GitHub Actions created it (the app branch protection
        requires checks from; nothing outside this repository's workflows can
        write as that app), it passed, and its external id names a full sha
        other than `sha`. The newest such check wins."""
        body = (
            gh_api(
                f"repos/{self.slug}/commits/{sha}/check-runs"
                f"?check_name={CARRY_CHECK}&filter=all&per_page=100"
            )
            or {}
        )
        trusted = [
            run
            for run in body.get("check_runs") or []
            if run.get("name") == CARRY_CHECK
            and (run.get("app") or {}).get("id") == ACTIONS_APP_ID
            and run.get("status") == "completed"
            and run.get("conclusion") == "success"
        ]
        if not trusted:
            return None
        external = max(trusted, key=lambda run: run["id"]).get("external_id") or ""
        source = (
            external[len(CARRY_PREFIX):] if external.startswith(CARRY_PREFIX) else ""
        )
        return source if FULL_SHA_RE.match(source) and source != sha else None

    def unfinished(self, sha):
        """Workflows with a run on `sha` that has not completed. Path-filtered
        workflows count: GitHub reports UNSTABLE for them too. The re-review
        run does not, because `fleet-decisions` holds on it separately."""
        return {
            run.get("path", "").split("@", 1)[0]
            for run in self.all_runs(sha)
            if run.get("status") != "completed"
            and fleet_merge_class.rereview_state(
                run.get("name"), run.get("status"), run.get("conclusion")
            )
            is None
        }

    def carry_missing(self, sha, latest):
        """Fill `latest`'s missing workflows from the head a restack-carry check
        names, following up to CARRY_HOPS checks back; `{path: source sha}` for
        each filled path. A workflow with a completed run on `sha` is never
        replaced, so a fresh reading always supersedes a carried one."""
        carried = {}
        seen = {sha}
        source = sha
        wanted = self.unfinished(sha).union(self.owed_gates(sha))
        for _ in range(CARRY_HOPS):
            if all(path in latest for path in wanted):
                break
            source = self.carry_source(source)
            if source is None or source in seen:
                break
            seen.add(source)
            for path, run in self.readings(source).items():
                if path not in latest:
                    latest[path] = run
                    carried[path] = source
        return carried

    def observe(self, sha):
        self.load()
        for path in self.gates:
            master = self.master_run(path)
            if master is not None:
                self.never_started(master)
        for run in self.latest_runs(sha).values():
            self.never_started(run)

    @staticmethod
    def missing_run_line(sha, path):
        """`unread_gate_line` for a gate with no unfinished run, which
        `fleet-decisions` replaces where it knows more."""
        return f"{path} has no completed run on head {sha[:9]} — Update branch to trigger it"

    def unread_gate_line(self, sha, path):
        """The `awaiting` line for a gate with no reading for `sha`."""
        short = sha[:9]
        pending = [
            run
            for run in self.all_runs(sha)
            if run.get("status") != "completed"
            and run.get("path", "").split("@", 1)[0] == path
        ]
        if not pending:
            return self.missing_run_line(sha, path)
        newest = max(pending, key=lambda run: (run["created_at"], run["id"]))
        state = "running" if newest.get("status") == "in_progress" else "queued"
        return (
            f"{path} is {state} on head {short} (run created {newest['created_at']}) "
            "— nothing to trigger"
        )

    def holds(self, sha):
        """`(holds, notes, awaiting, head_not_started, carried)` for head `sha`.
        `awaiting` is the no-completed-run holds, kept apart because they are
        moot once the repo shows its jobs never start; `head_not_started` says
        a failed head run was one of those; `carried` is `{path: source sha}`
        for each reading a restack-carry chain filled."""
        self.load()
        latest = self.readings(sha)
        short = sha[:9]
        carried = self.carry_missing(sha, latest)
        owed = self.owed_gates(sha)
        awaiting = [
            self.unread_gate_line(sha, path)
            for path in sorted(owed)
            if path not in latest
        ]
        for path in owed:
            if path not in latest:
                master = self.master_run(path)
                if master is not None:
                    self.never_started(master)
        holds = []
        notes = [
            f"{len(paths)} workflow reading(s) carried from {source[:9]}: a "
            f"restack-carry check on head {short} proves its patch equals that head's"
            for source, paths in carried_by_source(carried)
        ]
        if carried:
            # A carry note accounts for UNSTABLE, so a running workflow that
            # no head in the chain finished needs a hold of its own.
            holds += [
                f"{path} is still running on head {short} and no carried head "
                "finished it — nothing to trigger"
                for path in sorted(self.unfinished(sha) - set(latest) - owed)
            ]
        head_not_started = False
        for path, run in sorted(latest.items()):
            on = f"head {short}" + (
                f" (carried from {carried[path][:9]})" if path in carried else ""
            )
            master = self.master_run(path)
            master_failed = (
                master is not None
                and master.get("conclusion") in FAILED
                and not self.never_started(master)
            )
            if run["conclusion"] in FAILED:
                if self.never_started(run):
                    head_not_started = True
                    continue
                line = (
                    f"{path} failed on {on} "
                    f"(master: {self.master_conclusion(path)})"
                )
                own = self.own_failures(run, master) if master_failed else None
                if own is not None and not own:
                    notes.append(
                        f"{path} failed on {on} with the same failures as "
                        "master — inherited, not this PR's to fix"
                    )
                    continue
                if own:
                    line += (
                        f" — {len(own)} suite(s) not failing this way on master: "
                        f"{' '.join(sorted(own))}"
                    )
                holds.append(line)
            elif master_failed and (master.get("created_at") or "") > (
                run.get("created_at") or ""
            ):
                holds.append(
                    f"{path} passed on {on} at {run.get('created_at')}, but "
                    f"master's later run ({master.get('created_at')}) failed — "
                    "Update branch to re-run before merging"
                )
        return holds, notes, awaiting, head_not_started, carried

    def stale_failures(self, sha):
        """Return stale run descriptions, or an exclusion reason."""
        self.load_branch()
        if self.in_flight(sha):
            return [], "head has an in-flight run"
        return self.stale_runs(self.latest_runs(sha))

    def stale_runs(self, latest):
        """Compare just the selected effective runs, independent of approval."""
        stale = []
        inherited = False
        for path, run in sorted(latest.items()):
            if run.get("conclusion") not in FAILED:
                continue
            if self.never_started(run):
                return [], f"{path} did not start"
            master = self.master_run(path, skip_cancelled=True)
            if (
                master is None
                or self.never_started(master)
                or (master.get("created_at") or "") <= (run.get("created_at") or "")
            ):
                return [], f"{path} is not stale"
            if master.get("conclusion") == "success":
                stale.append({"path": path, "suites": []})
                continue
            differing = self.own_failures(run, master)
            if differing is None:
                return [], f"{path} is red on master without comparable suites"
            if not differing:
                inherited = True
                continue
            master_names = {
                suite for suite, _ in (self.failed_suites(master["id"]) or set())
            }
            if differing & master_names:
                return [], f"{path} still fails a suite that also fails on master"
            stale.append({"path": path, "suites": sorted(differing)})
        if not stale:
            if inherited:
                return [], "head has only inherited failures"
            return [], "head has no failed run"
        return stale, ""


class HostedSuites:
    """What master's hosted suite run on exactly one commit says of its suites,
    read once. An answer is never carried from another commit. Unreadable when
    GitHub gives none."""

    PATH = f"{WORKFLOW_DIR}/{fleet_merge_class.SUITE_WORKFLOW}"

    def __init__(self, slug, commit):
        self.commit = commit
        self.reader = GateReader(slug)
        self.failing = None
        self.seen = None
        self.mark = None

    def _run(self):
        self.reader.load_branch()
        return self.reader.master_run_at(self.PATH, self.commit)

    def _failing(self):
        """A failed run is read again after its jobs and its list, so that its
        state is the last thing read: a rerun can start in between."""
        run = self._run()
        self.seen = self._state(run)
        if not run or run.get("status") != "completed" or run.get("conclusion") not in FAILED:
            return {}
        failing = {} if not self.reader.known_started(run) else {
            suite: f"hosted run {run['id']}"
            for suite, identity in self.reader.listed_suites(run["id"]) or ()
            if identity != SUITE_LIST_CUT_SHORT and not identity.startswith(UNDECLARED_READ)
        }
        self.reader.master_by_sha.clear()
        if self._state(self._run()) != self.seen:
            raise Unreadable(f"hosted run {run['id']} changed while its suites were read")
        return failing

    @staticmethod
    def _state(run):
        return run and [run.get(key) for key in ("id", "run_attempt", "status", "conclusion")]

    @staticmethod
    def _answer(read):
        try:
            return read()
        except (LookupError, TypeError, ValueError, AttributeError) as exc:
            raise Unreadable(f"hosted suite run: {type(exc).__name__}: {exc}") from exc

    def fails(self, suite):
        """`hosted run <id>` when that completed red run says the suite failed,
        else None. A suite it names only for an undeclared read or a changed
        checkout did not fail."""
        if self.failing is None:
            self.failing = self._answer(self._failing)
        return self.failing.get(suite)

    @classmethod
    def check_together(cls, answered):
        """Unreadable unless what each of `answered` said still holds at one
        moment. Each has read the runs of its own commit only, so the first can
        change while the last is read, or while the caller reads something else;
        one listing then has to show them all."""
        if not answered:
            return
        reader = answered[0].reader
        if len(answered) == 1:
            reader.master_by_sha.clear()
            newest = {answered[0].commit: cls._answer(answered[0]._run)}
        else:
            newest = cls._answer(lambda: reader.newest_master_runs(cls.PATH))
        for hosted in answered:
            if cls._state(newest.get(hosted.commit)) != hosted.seen:
                raise Unreadable(f"the hosted run on {hosted.commit[:9]} changed during the last "
                                 "reads, or is no longer among the newest")

    def asked(self):
        """Whether an answer was taken from the hosted run."""
        return self.failing is not None

    def run_node(self):
        """The GraphQL id of the run an answer was taken from, or None. That run is
        read again, after the workflow's newest run on any branch: `confirm_unchanged`
        needs a run that is older than the read."""
        if not self.asked():
            return None
        self.mark = self._answer(lambda: self.reader.newest_run(self.PATH))
        self.check_together([self])
        run = self._answer(self._run)
        return run and self._answer(lambda: run["node_id"])

    def confirm_unchanged(self, shown, newest):
        """Unreadable unless GitHub's GraphQL answer shows the run that was read:
        `shown` is that run's node, and `newest` the page of the workflow's newest
        runs. GitHub lists the runs of all branches together there, so the page has to
        reach back past the run that `run_node` marked: only then does it have every
        run since. The two APIs name an unfinished run's state differently, so one that
        was unfinished only has to be so still."""
        run = self._answer(self._run)

        def covered():
            rows, mark = newest["nodes"], self.mark
            return ((not mark or any(row["databaseId"] == mark["id"] for row in rows))
                    and (not newest["pageInfo"]["hasNextPage"]
                         or rows[-1]["createdAt"] < mark["created_at"]))

        def same():
            if any(suite["commit"]["oid"] == self.commit
                   and (suite["branch"] or {}).get("name") == self.reader.branch
                   and (row["createdAt"], row["databaseId"]) > run_order(run or {})
                   for row in newest["nodes"] for suite in [row["checkSuite"]]):
                return False
            if not run:
                return True
            suite = shown["checkSuite"]
            if run["status"] != "completed":
                return shown["databaseId"] == run["id"] and suite["status"] != "COMPLETED"
            return ([shown["databaseId"], shown["updatedAt"], suite["status"],
                     suite["conclusion"]]
                    == [run["id"], run["updated_at"], "COMPLETED", run["conclusion"].upper()])

        if not self._answer(covered):
            raise Unreadable("GitHub's last answer does not list every newer hosted run")
        if not self._answer(same):
            raise Unreadable(f"the hosted run on {self.commit[:9]} changed during the last reads")

    def unfinished(self):
        """Whether the commit has a run that has not completed yet."""
        run = self._answer(self._run)
        return run is not None and run.get("status") != "completed"


def carried_by_source(carried):
    """`[(source sha, [paths])]` in first-carried order."""
    groups = {}
    for path, source in carried.items():
        groups.setdefault(source, []).append(path)
    return list(groups.items())


def label_names(pr):
    labels = pr.get("labels") or []
    return {
        label if isinstance(label, str) else label.get("name", "") for label in labels
    }


def check_run_unfinished(check):
    """Whether a rollup row is an unfinished CheckRun, not a StatusContext."""
    kind = check.get("__typename")
    if kind == "StatusContext" or (kind is None and "status" not in check):
        return False
    return str(check.get("status") or "").upper() not in {"", "COMPLETED"}


def _check_failed(check):
    value = str(check.get("conclusion") or check.get("state") or "").lower()
    return value in FAILED | {"error"}


def stranded_eligible_shape(pr, open_prs):
    """Return the exclusion for a PR tier-0 must not close and reopen."""
    labels = label_names(pr)
    if pr.get("baseRefName") != "master":
        return "base is not master"
    if pr.get("mergeable") != "MERGEABLE":
        return "not mergeable"
    if any(label.startswith(CLAIM_PREFIXES) for label in labels):
        return "claim label"
    if any(REBASE_SKIP_LABEL_RE.search(label) for label in labels):
        return "skip label"
    head = pr.get("headRefName")
    if any(
        child.get("number") != pr.get("number")
        and child.get("baseRefName") == head
        for child in open_prs
    ):
        return "open child"
    return ""


def stranded_state(reader, pr):
    """Classify a head whose retarget may have missed pull_request workflows:
    every workflow that runs on each push, or the deferred ones it owes.

    The result's ``state`` is ``repairable`` only before the first reopen for
    the newest base change. ``reopened`` preserves the same evidence for the
    digest when workflows still did not start after a repair.
    """
    sha = pr.get("headRefOid")
    if not sha:
        raise Unreadable("PR has no head sha")
    reader.load()
    runs = reader.all_runs(sha)
    run_paths = {
        run.get("path", "").split("@", 1)[0]
        for run in runs
    }
    missing = [path for path in sorted(reader.owed_gates(sha)) if path not in run_paths]
    if not missing:
        return unbuilt_state(reader, pr)
    if any(run.get("status") != "completed" for run in runs):
        return {"state": "no", "reason": "head has an in-flight run", "missing": missing}
    if any(run.get("conclusion") in FAILED for run in runs):
        return {"state": "no", "reason": "head has a failed run", "missing": missing}
    if any(_check_failed(check) for check in pr.get("statusCheckRollup") or []):
        return {"state": "no", "reason": "head has a failed check", "missing": missing}
    if any(check_run_unfinished(check) for check in pr.get("statusCheckRollup") or []):
        return {"state": "no", "reason": "head has an in-flight check run", "missing": missing}

    events = gh_api_list(f"repos/{reader.slug}/issues/{pr['number']}/events")
    base_changes = [
        event.get("created_at", "")
        for event in events
        if event.get("event") == "base_ref_changed" and event.get("created_at")
    ]
    head_pushes = [
        event.get("created_at", "")
        for event in events
        if event.get("event") == "head_ref_force_pushed"
        and event.get("commit_id") == sha
        and event.get("created_at")
    ]
    if not base_changes or not head_pushes:
        return {"state": "no", "reason": "event evidence incomplete", "missing": missing}
    base_changed_at = max(base_changes)
    pushed_at = max(head_pushes)
    if base_changed_at <= pushed_at:
        return {"state": "no", "reason": "head push is newer than base change", "missing": missing}
    reopened = [
        event.get("created_at", "")
        for event in events
        if event.get("event") == "reopened"
        and event.get("created_at", "") > base_changed_at
    ]
    return {
        "state": "reopened" if reopened else "repairable",
        "reason": "reopened after base change" if reopened else "",
        "missing": missing,
        "base_changed_at": base_changed_at,
        "pushed_at": pushed_at,
        "reopened_at": max(reopened) if reopened else "",
    }


def unbuilt_state(reader, pr):
    """``stranded_state`` for a head on which every always-run workflow ran:
    whether it was pushed while the PR was stacked and still owes a deferred
    workflow. The changed files are read last, for a head the cheaper answers
    leave open."""
    sha = pr["headRefOid"]

    def no(reason, missing=()):
        return {"state": "no", "reason": reason, "missing": sorted(missing)}

    if pr.get("baseRefName") != owed_workflows.TRUNK:
        return no("every gate has a run")
    try:
        absent = reader.deferred_unbuilt(sha)
        if not absent:
            return no("every gate has a run")
        runs = reader.all_runs(sha)
        if any(run.get("conclusion") in FAILED for run in runs):
            return no("head has a failed run")
        rollup = pr.get("statusCheckRollup") or []
        if any(_check_failed(check) for check in rollup):
            return no("head has a failed check")
        events = gh_api_list(f"repos/{reader.slug}/issues/{pr['number']}/events", max_pages=10)
        base_changed_at = max((event.get("created_at") or "" for event in events
                               if event.get("event") in BASE_CHANGE_EVENTS), default="")
        if not base_changed_at:
            return no("no base change on record")
        reopened_at = max((event.get("created_at") or "" for event in events
                           if event.get("event") == "reopened"), default="")
        reopened = reopened_at > base_changed_at
        started_at = reader.lints_last_started(sha)
        if not reopened and not "" < started_at < base_changed_at:
            return no("base change is not newer than the head's lints")
        owed = reader.admitted(pr, absent)
    except owed_workflows.OwedError as exc:
        return no(f"owed workflows not computed: {exc}")
    if not owed:
        return no("every owed workflow has a run")
    if not reopened:
        if any(run.get("status") != "completed" for run in runs):
            return no("head has an in-flight run", owed)
        if any(check_run_unfinished(check) for check in rollup):
            return no("head has an in-flight check run", owed)
    return {
        "state": "reopened" if reopened else "repairable",
        "reason": "reopened after base change" if reopened else "",
        "missing": sorted(owed),
        "base_changed_at": base_changed_at,
        "pushed_at": started_at,
        "reopened_at": reopened_at if reopened else "",
    }


def eligible_shape(pr, open_prs):
    labels = label_names(pr)
    if "fleet:approved" not in labels:
        return "not approved"
    if pr.get("baseRefName") != "master":
        return "base is not master"
    if pr.get("mergeable") != "MERGEABLE":
        return "not mergeable"
    if any(label.startswith(CLAIM_PREFIXES) for label in labels):
        return "claim label"
    if any(REBASE_SKIP_LABEL_RE.search(label) for label in labels):
        return "skip label"
    head = pr.get("headRefName")
    if any(
        child.get("number") != pr.get("number")
        and child.get("baseRefName") == head
        for child in open_prs
    ):
        return "open child"
    return ""


def classify_pr(reader, pr, open_prs, check_compare=True):
    reason = eligible_shape(pr, open_prs)
    if reason:
        return {"eligible": False, "reason": reason, "stale": []}
    if check_compare:
        comparison = gh_api(
            f"repos/{reader.slug}/compare/master...{pr['headRefName']}"
        )
        if comparison is None or comparison.get("status") is None:
            raise Unreadable("compare result missing")
        commits = comparison.get("commits", [])
        if comparison.get("total_commits", len(commits)) != len(commits):
            raise Unreadable("compare result truncated")
        if any(
            commit.get("parents") and len(commit["parents"]) > 1
            for commit in commits
        ):
            return {"eligible": False, "reason": "merge commit in range", "stale": []}
    stale, reason = reader.stale_failures(pr["headRefOid"])
    return {"eligible": bool(stale), "reason": reason, "stale": stale}


def _live_prs(slug):
    fields = (
        "number,createdAt,headRefName,headRefOid,baseRefName,mergeable,labels,"
        "statusCheckRollup"
    )
    census = gh_api_list(f"repos/{slug}/pulls?state=open")
    expected = {pr["number"] for pr in census}
    try:
        result = fleet_github.run(
            [
                "pr", "list", "--repo", slug, "--state", "open",
                "--json", fields, "--limit", str(max(1, len(expected))),
            ],
            capture_output=True,
            text=True,
            timeout=60,
        )
    except (OSError, subprocess.TimeoutExpired) as exc:
        raise Unreadable(f"gh pr list: {exc}") from exc
    if result.returncode != 0:
        last = result.stderr.strip().splitlines()[-1:] or [f"exit {result.returncode}"]
        raise Unreadable(f"gh pr list: {last[0]}")
    try:
        prs = json.loads(result.stdout)
    except ValueError as exc:
        raise Unreadable("gh pr list: not JSON") from exc
    if {pr.get("number") for pr in prs} != expected:
        raise Unreadable("gh pr list did not match the complete open-PR census")
    return prs


def classify_repo(slug):
    reader = GateReader(slug)
    prs = _live_prs(slug)
    rows = []
    for pr in sorted(prs, key=lambda row: (row.get("createdAt", ""), row["number"])):
        rollup = pr.get("statusCheckRollup")
        if rollup is not None and not any(
            str(check.get("conclusion") or check.get("state") or "").lower()
            in FAILED | {"error"}
            for check in rollup
        ):
            verdict = {
                "eligible": False,
                "reason": "head has no failed check",
                "stale": [],
            }
            rows.append({**pr, **verdict})
            continue
        try:
            verdict = classify_pr(reader, pr, prs)
        except (Unreadable, KeyError, TypeError, ValueError) as exc:
            verdict = {"eligible": False, "reason": f"unreadable: {exc}", "stale": []}
        rows.append({**pr, **verdict})
    return rows


def classify_stranded_repo(slug):
    reader = GateReader(slug)
    prs = _live_prs(slug)
    rows = []
    for pr in sorted(prs, key=lambda row: (row.get("createdAt", ""), row["number"])):
        reason = stranded_eligible_shape(pr, prs)
        if reason:
            rows.append({**pr, "state": "no", "reason": reason, "missing": []})
            continue
        try:
            verdict = stranded_state(reader, pr)
        except (Unreadable, KeyError, TypeError, ValueError) as exc:
            verdict = {
                "state": "unreadable",
                "reason": f"unreadable: {exc}",
                "missing": [],
            }
        rows.append({**pr, **verdict})
    return rows


def shape_repo(slug):
    """Every open PR with why tier-0 may not rebase it, "" when it may."""
    prs = _live_prs(slug)
    return [
        {
            "number": pr["number"],
            "headRefName": pr.get("headRefName"),
            "headRefOid": pr.get("headRefOid"),
            "reason": eligible_shape(pr, prs),
        }
        for pr in prs
    ]


def run_state(slug, sha):
    """`unfinished`, `finished`, or `none` for a head no run has started on."""
    reader = GateReader(slug)
    if reader.unfinished(sha):
        return "unfinished"
    return "finished" if reader.all_runs(sha) else "none"


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument(
        "command", choices=("classify", "stranded", "shape", "run-state", "skip-regex")
    )
    parser.add_argument("--repo")
    parser.add_argument("--sha")
    parser.add_argument("--eligible-only", action="store_true")
    args = parser.parse_args()
    if args.command == "skip-regex":
        print(REBASE_SKIP_LABEL_RE.pattern)
        return
    if not args.repo:
        parser.error(f"{args.command} requires --repo")
    if args.command == "run-state":
        if not args.sha:
            parser.error("run-state requires --sha")
        try:
            print(run_state(args.repo, args.sha))
        except Unreadable as exc:
            raise SystemExit(str(exc)) from exc
        return
    readers = {
        "classify": classify_repo,
        "stranded": classify_stranded_repo,
        "shape": shape_repo,
    }
    rows = readers[args.command](args.repo)
    if args.eligible_only:
        rows = [
            row for row in rows
            if row.get("eligible") or row.get("state") == "repairable"
        ]
    json.dump(rows, os.sys.stdout, separators=(",", ":"))
    os.sys.stdout.write("\n")


if __name__ == "__main__":
    main()
