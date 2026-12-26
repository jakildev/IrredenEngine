#!/usr/bin/env python3
"""Which deferred workflows a pull request head owes, and which of them it paid.

A workflow is deferred when its `pull_request` trigger starts only for a pull
request aimed at the trunk: a `branches` filter that lists the trunk and nothing
else. A pull request stacked by its base alone does not start it. GitHub starts
it on a native stack member as if the member were aimed at the stack's base, so
every job of a deferred workflow also carries `JOB_CONDITION`, and that run
concludes `skipped` with no job run. A head with no build of a deferred
workflow is then one of two things: the `paths:` filter did not match, or the
head was pushed while the pull request was stacked. `owed` tells them apart.

  owed    base is the trunk, and the workflow's `paths:` list admits one of the
          changed files (a deferred workflow with no list is admitted by any)
  built   the newest `pull_request` run of the workflow on that head did not
          conclude `skipped` (`builds`); every reader treats a head without
          one as a head with no run
  paid    built, and that run completed with `success`; `unpaid` names every
          owed workflow short of that

The inputs are the trunk's own workflow files, never the pull request's. The
trigger parser here is also the one `fleet_checks_aggregate` reads with.

Every input this module cannot answer from raises `OwedError`: a trigger or
pattern it does not model, a deferred workflow with a job that lacks the
condition, a changed-file list shorter than the pull request's own count. A
caller treats that as owed, never as "owes nothing".
"""

import functools
import re
from typing import NamedTuple, Optional

TRUNK = "master"
WORKFLOW_DIR = ".github/workflows"
WORKFLOW_SUFFIXES = (".yml", ".yaml")
DEFAULT_PR_TYPES = {"opened", "synchronize", "reopened"}
# The trigger keys `deferred` can evaluate. Another key on a deferred workflow
# narrows it in a way `owed` would not see.
MODELLED_KEYS = {"branches", "paths"}
# GitHub's listing of a pull request's files stops here, 100 to a page.
MAX_FILE_PAGES = 30
# The whole `if:` of every job of a deferred workflow. It reads the pull
# request's own base, where the trigger's `branches` filter reads the base of
# the stack a native member belongs to.
JOB_CONDITION = ("github.event_name != 'pull_request' || "
                 f"github.event.pull_request.base.ref == '{TRUNK}'")


class OwedError(ValueError):
    """The owed set cannot be computed."""


class Deferred(NamedTuple):
    name: str
    paths: Optional[tuple]  # None: no `paths:` filter, so any change admits it


# ----------------------------------------------------------------------
# Triggers, from a workflow file's text
# ----------------------------------------------------------------------
def strip_comments(text):
    return [re.sub(r"(^|\s)#.*", "", line).rstrip() for line in text.splitlines()]


def flow_items(value):
    """The words of a flow sequence or scalar: `[a, 'b']` or `a`."""
    return re.findall(r"[A-Za-z_][\w-]*", value)


def _block(lines, start):
    """The lines after `lines[start]` indented deeper than it, and the index
    past them. Blank lines ride along."""
    indent = len(lines[start]) - len(lines[start].lstrip())
    end = start + 1
    while end < len(lines) and (not lines[end].strip()
                                or len(lines[end]) - len(lines[end].lstrip()) > indent):
        end += 1
    return lines[start + 1:end], end


def _mapping(lines):
    """`{key: (inline value, child lines)}` for the shallowest keys of a block,
    or None when the block is a sequence."""
    body = [line for line in lines if line.strip()]
    if not body:
        return {}
    if body[0].lstrip().startswith("- "):
        return None
    indent = min(len(line) - len(line.lstrip()) for line in body)
    keys, i = {}, 0
    while i < len(lines):
        line = lines[i]
        if line.strip() and len(line) - len(line.lstrip()) == indent:
            key, _, value = line.strip().partition(":")
            children, i = _block(lines, i)
            keys[key.strip().strip("'\"")] = (value.strip(), children)
        else:
            i += 1
    return keys


def workflow_triggers(text):
    """`{event: (inline value, child lines)}` for a workflow's `on:`, empty when
    it has none. Parsed without a YAML library: `on:` has a scalar, a list, and
    a mapping form, and only the mapping's entries carry anything."""
    lines = strip_comments(text)
    at = next((i for i, line in enumerate(lines)
               if re.match(r"""^["']?on["']?\s*:""", line)), None)
    if at is None:
        return {}
    inline = lines[at].split(":", 1)[1].strip()
    if inline:
        return {event: ("", []) for event in flow_items(inline)}
    block, _ = _block(lines, at)
    events = _mapping(block)
    if events is None:
        return {line.strip()[2:].strip().strip("'\""): ("", [])
                for line in block if line.strip().startswith("- ")}
    return events


def pull_request_filters(text):
    """`{key: (inline value, child lines)}` under a workflow's `pull_request`
    trigger, or None when it has no such trigger. Raises OwedError on a trigger
    value that is neither empty nor a mapping."""
    events = workflow_triggers(text)
    if "pull_request" not in events:
        return None
    value, children = events["pull_request"]
    if value.startswith("{"):
        parts = re.split(r",\s*(?![^\[]*\])", value.strip("{}"))
        return {key.strip(): (item.strip(), [])
                for key, _, item in (part.partition(":") for part in parts) if key.strip()}
    if value and value not in ("~", "null"):
        raise OwedError(f"pull_request trigger {value!r} is not modelled")
    return _mapping(children) or {}


def pull_request_types(text):
    """The event types a workflow's `pull_request` trigger starts on."""
    filters = pull_request_filters(text) or {}
    if "types" not in filters:
        return set(DEFAULT_PR_TYPES)
    value, children = filters["types"]
    return set(flow_items(value or " ".join(line.strip() for line in children)))


def workflow_name(text):
    """The top-level `name:` of a workflow file, or None."""
    for line in strip_comments(text):
        match = re.match(r"^name\s*:\s*(.+)$", line)
        if match:
            return match.group(1).strip().strip("'\"")
    return None


def job_conditions(text):
    """`{job id: the value of its `if:`, or None}` for a workflow's jobs."""
    lines = strip_comments(text)
    at = next((i for i, line in enumerate(lines) if re.match(r"^jobs\s*:", line)), None)
    if at is None:
        return {}
    jobs = _mapping(_block(lines, at)[0]) or {}
    return {job: (_mapping(children) or {}).get("if", (None, []))[0]
            for job, (_, children) in jobs.items()}


_ENTRY = r"""'[^']*'|"[^"\\]*"|[^\s,'"\[\]{}&*!|>%@`][^,'"\[\]{}]*"""


def _entries(value, children):
    """The strings of a filter list, in order: a block sequence, a flow
    sequence, or one scalar."""
    if not value:
        items = [line.strip() for line in children if line.strip()]
        if not items or not all(item.startswith("- ") for item in items):
            raise OwedError("a filter list is empty or is not a sequence")
        items = [item[2:].strip() for item in items]
    elif any(line.strip() for line in children):
        raise OwedError(f"filter list {value!r} has an inline value and children")
    elif value.startswith("["):
        if not re.fullmatch(rf"\[\s*(?:{_ENTRY})\s*(?:,\s*(?:{_ENTRY})\s*)*,?\s*\]", value):
            raise OwedError(f"filter list {value!r} is not modelled")
        items = [item.strip() for item in re.findall(_ENTRY, value[1:-1])]
    else:
        items = [value]
    for item in items:
        if not re.fullmatch(_ENTRY, item):
            raise OwedError(f"filter entry {item!r} is not modelled")
    return tuple(item[1:-1] if item[0] in "'\"" else item for item in items)


# ----------------------------------------------------------------------
# Path filters
# https://docs.github.com/en/actions/reference/workflows-and-actions/workflow-syntax#filter-pattern-cheat-sheet
# ----------------------------------------------------------------------
@functools.lru_cache(maxsize=None)
def _pattern_regex(pattern):
    regex = ""
    for token in re.findall(r"\*\*/|\*\*|\*|[^*]", pattern):
        if token in "?+[]!":
            raise OwedError(f"{pattern!r}: {token!r} is not modelled here")
        regex += {"**/": "(?:.*/)?", "**": ".*", "*": "[^/]*"}.get(token) or re.escape(token)
    return re.compile(regex)


def pattern_matches(pattern, path):
    """One positive filter pattern against a whole repo-relative path."""
    return _pattern_regex(pattern).fullmatch(path) is not None


def admits(patterns, path):
    """Whether an ordered `paths:` list admits `path`: the last pattern that
    matches decides."""
    admitted = False
    for pattern in patterns:
        negated = pattern.startswith("!")
        if pattern_matches(pattern[negated:], path):
            admitted = not negated
    return admitted


def starts(patterns, changed):
    return any(admits(patterns, path) for path in changed)


# ----------------------------------------------------------------------
# Deferred, owed, paid
# ----------------------------------------------------------------------
def deferred_workflows(texts):
    """`{path: Deferred}` of the deferred workflows among `{path: file text}`."""
    found = {}
    for path, text in sorted(texts.items()):
        try:
            filters = pull_request_filters(text)
            if not filters or "branches" not in filters:
                continue
            if _entries(*filters["branches"]) != (TRUNK,):
                continue
            unmodelled = sorted(set(filters) - MODELLED_KEYS)
            if unmodelled:
                raise OwedError(f"pull_request key {unmodelled[0]!r} is not modelled")
            paths = _entries(*filters["paths"]) if "paths" in filters else None
            conditions = job_conditions(text)
            if not conditions:
                raise OwedError("no job found to carry the base condition")
            bare = sorted(job for job, value in conditions.items() if value != JOB_CONDITION)
            if bare:
                raise OwedError(f"job {bare[0]!r} lacks `if: {JOB_CONDITION}`")
        except OwedError as exc:
            raise OwedError(f"{path}: {exc}") from exc
        found[path] = Deferred(workflow_name(text) or path, paths)
    return found


def owed(deferred, base, changed, count):
    """`{path: name}` of the deferred workflows a pull request aimed at `base`
    owes. `changed` is its changed files and `count` GitHub's own number of
    them."""
    if base != TRUNK or not deferred:
        return {}
    changed = list(changed)
    if not isinstance(count, int) or count != len(changed):
        raise OwedError(f"changed-file count {count} != listed {len(changed)}")
    return {path: workflow.name for path, workflow in deferred.items()
            if (bool(changed) if workflow.paths is None else starts(workflow.paths, changed))}


def newest_pull_request_runs(workflow_runs):
    """`{path: run}`: the newest run per workflow among one head's runs that a
    `pull_request` event started. A dispatched or pushed run may do other work
    than the pull request's, so it is no reading of the head."""
    newest = {}
    for run in workflow_runs:
        if run.get("event") != "pull_request":
            continue
        path = (run.get("path") or "").split("@", 1)[0]
        if path not in newest or run["id"] > newest[path]["id"]:
            newest[path] = run
    return newest


def builds(workflow_runs):
    """`{path: run}`: the build each workflow has among one head's runs, read
    for a deferred workflow only. It is the newest `pull_request` run, unless
    that run concluded `skipped`: no job ran, so the head has no build, exactly
    as with no run. The newest run alone decides, so an older run of any
    conclusion under a skipped one is no build either."""
    return {path: run for path, run in newest_pull_request_runs(workflow_runs).items()
            if run.get("conclusion") != "skipped"}


def unpaid(owed_set, workflow_runs):
    """`{path: reading}` for each owed workflow with no passing build on the
    head `workflow_runs` were read from. A neutral run built nothing."""
    newest = newest_pull_request_runs(workflow_runs)
    built = builds(workflow_runs)
    readings = {}
    for path in owed_set:
        run = built.get(path)
        if run is None:
            readings[path] = ("newest pull_request run was skipped" if path in newest
                              else "no pull_request run")
        elif run.get("status") != "completed" or run.get("conclusion") != "success":
            readings[path] = f"{run.get('status') or '?'}/{run.get('conclusion') or '?'}"
    return readings
