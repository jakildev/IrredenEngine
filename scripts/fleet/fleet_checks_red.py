#!/usr/bin/env python3
"""Reconcile R12: give a master-based PR's own red checks an owner.

Branch protection requires five lint contexts, so GitHub's merge button stays
enabled while any other check on the head is failing, and a check can fail
after the approving review. R12 takes `fleet:approved` off such a PR: the
first failed head goes to the author lane (`fleet:needs-fix`), a later
distinct one to a human (`fleet:needs-human`). Each is a named edge in
docs/agents/fleet-state-machine.json, preceded by one comment naming every
failed check and its run.

That comment's marker is the ledger. It is posted before the verdict moves, so
no head is ever sent back without one, whatever its checks do next. The edge
adds `fleet:checks-red`, so an entry was acted on when that label was added
after it (`was_sent_back`). Such a head is never routed again. An entry that
was not acted on is an interrupted handoff: the next pass moves the verdict,
and until then the head does not count as sent back. Anyone can comment on a
public PR, so a marker counts only in a comment the fleet posted
(`fleet_trust.from_fleet`). `fleet:checks-red` names no owner, and it comes off
when the head moves or has no failed check of its own.

Not its own: a job GitHub never started, a run a later one of the same
workflow replaced, the `all-checks` commit status, which fails whenever any
other check does, and an inherited failure. Required and non-required checks
count alike.

A failure is inherited when the graded run for the master base the head tested
is red and fails every suite the head's run fails, by suite name. One suite
master does not fail makes it the PR's own. Suite names come from the runs'
failed-suite annotations (`GateReader.suite_split`). A base with no graded run
is judged from the graded runs on both sides of it (`neighbour_reading`). When
either way gives no answer the failure is unread: it neither routes the PR, nor
settles it, nor reports it as inherited. Any open PR whose failures are all
inherited from tracked workflows gets one comment per head, tracker set and
suite split instead.

An unread failure is not left without an owner. UNREAD_BOUND_SECONDS after the
newest of a head's unread checks completed, they take the path of its own ones,
with a comment that says why they could not be compared. The bound counts only
for a comparison that finished without an answer. While a request for one fails,
the head waits at any age, because GitHub may still say it is inherited. The
ledger entry says `unread`: such a round sends a later unread head to a human,
and does not count when a later head has a failure of its own.

A stack child is never routed. Its red can come from its parent's branch,
which can lack a fix master already has, and tier-0 replays a child whose
parent merged only while the child carries `fleet:approved`. The same holds
for a head retargeted since its checks failed: they ran on the old base.

A red `baseline-edits` answer waits for the owner, not the author, while an
active merge hold names `human:baseline-raise` as the owner's step and the label
is not on (`owner_baseline_step`). It is then no failure of the head's own; any
other failure still is.

Nothing is routed while the head cannot be judged or already has an owner
(`wait_reason`), or while tier-0 will refresh the branch because every failed
run is stale (`fleet_gate_reader.classify_pr`).

Candidates come from the scout's cached reading. Each one is confirmed by a
live read, and the apply arm re-reads immediately before writing (`confirm`).
An unreadable answer writes nothing.

The master-CI alerts exist only on the host that runs the scout's master-CI
lane, so R12 runs only where that lane's deadline marker is fresh. That lane
watches the engine repo's master alone, so R12 covers engine PRs only: in
another repo an inherited master red would read as the PR's own.

Source of truth: scripts/fleet/fleet_checks_red.py in the engine repo.
"""
import calendar
import hashlib
import json
import os
import re
import subprocess
import sys
import time
from pathlib import Path
from urllib.parse import quote

sys.path.insert(0, str(Path(__file__).resolve().parent))
import fleet_baseline_status  # noqa: E402
import fleet_github  # noqa: E402
import fleet_master_ci  # noqa: E402
import fleet_merge_hold  # noqa: E402
import fleet_review_replay  # noqa: E402
import fleet_review_transaction  # noqa: E402
import fleet_trust  # noqa: E402
from fleet_checks_aggregate import CONTEXT as AGGREGATE_CONTEXT  # noqa: E402
from fleet_gate_reader import (  # noqa: E402
    BASE_CHANGE_EVENTS,
    CLAIM_PREFIXES,
    FAILED,
    REBASE_SKIP_LABEL_RE,
    GateReader,
    Unreadable,
    check_run_unfinished,
    classify_pr,
)

LABEL = "fleet:checks-red"
DEFAULT_BRANCH = "master"
APPROVED = "fleet:approved"
# The label each route's edge adds.
AUTHOR_LABEL = "fleet:needs-fix"
HUMAN_LABEL = "fleet:needs-human"
# Labels beyond tier-0's skip set that already give an approved PR an owner.
OWNED_LABELS = frozenset({"fleet:gated", "fleet:design-proposed", "fleet:awaiting-infra"})

# How long a head's failures may stay unread before they are handed on.
UNREAD_BOUND_SECONDS = 4 * 3600

# Mirrors of fleet-state-scout's rollup sets.
MASTER_CI_ALERT_PREFIX = fleet_master_ci.ALERT_PREFIX
MASTER_CI_MARKER = "master-ci.last-run"
MASTER_CI_INTERVAL_DEFAULT = 15 * 60
# The marker may lag one missed pass and a slow tick before the alerts stop
# describing master.
MASTER_CI_STALE_INTERVALS = 3
CHECK_RUN_RED = frozenset({"FAILURE", "TIMED_OUT", "STARTUP_FAILURE"})
STATUS_CONTEXT_RED = frozenset({"FAILURE", "ERROR"})

ENGINE_SLUG = "jakildev/IrredenEngine"
LIVE_FIELDS = "number,state,headRefOid,headRefName,baseRefName,mergeable,labels,statusCheckRollup"
GH_TIMEOUT = 60

_RUN_URL_RE = re.compile(r"/actions/runs/(\d+)(?:/|$)")
_ROUTE_RE = re.compile(r"<!-- fleet-checks-red (\{.*\}) -->")
_NAME_RE = re.compile(r"""^name:\s*(['"]?)(.+?)\1\s*(?:#.*)?$""")


class Unplaced(Exception):
    """A comparison GitHub answered in full that still does not say whose a
    failure is. `others` names the pull requests that failed it too."""

    def __init__(self, why, base="", others=()):
        super().__init__(why)
        self.base = base
        self.others = list(others)


def clock():
    """Now, in epoch seconds; FLEET_CHECKS_RED_NOW pins it."""
    return float(os.environ.get("FLEET_CHECKS_RED_NOW") or time.time())


def default_workflows_dir():
    return Path(__file__).resolve().parent.parent.parent / ".github" / "workflows"


def alerts_dir():
    return Path(os.environ.get("FLEET_ALERTS_DIR") or (Path.home() / ".fleet" / "alerts"))


def workflow_files_by_name(workflows_dir):
    """{rollup workflowName: workflow file name}. A workflow without a
    top-level `name:` is named by its path, as GitHub names it."""
    out = {}
    try:
        paths = sorted(
            p
            for p in Path(workflows_dir).iterdir()
            if p.is_file() and p.suffix in (".yml", ".yaml")
        )
    except OSError:
        return out
    for path in paths:
        out[f".github/workflows/{path.name}"] = path.name
        try:
            lines = path.read_text(encoding="utf-8").splitlines()
        except (OSError, UnicodeDecodeError):
            continue
        for line in lines:
            match = _NAME_RE.match(line)
            if match:
                out[match.group(2).strip()] = path.name
                break
    return out


def master_red_files():
    """Workflow file names with a standing master-CI alert."""
    try:
        return {
            p.name[len(MASTER_CI_ALERT_PREFIX) :]
            for p in alerts_dir().glob(MASTER_CI_ALERT_PREFIX + "*")
        }
    except OSError:
        return set()


def master_red_issues():
    """Workflow file -> tracker number for readable standing alerts."""
    return {
        workflow: payload["issue"]
        for workflow, payload in fleet_master_ci.read_alerts(alerts_dir()).items()
        if payload.get("issue")
    }


def master_watch_fresh(state_dir, now=None):
    """Whether this host's master-CI lane completed a pass recently enough
    for its alert files to describe master."""
    try:
        interval = int(os.environ.get("FLEET_MASTER_CI_INTERVAL_SECS") or "")
    except ValueError:
        interval = MASTER_CI_INTERVAL_DEFAULT
    if interval < 0:
        interval = MASTER_CI_INTERVAL_DEFAULT
    try:
        last = int((Path(state_dir) / "seen-hashes" / MASTER_CI_MARKER).read_text().strip())
    except (OSError, ValueError):
        return False
    age = (now if now is not None else time.time()) - last
    return age <= MASTER_CI_STALE_INTERVALS * max(interval, 60)


def failed_checks(rollup):
    """[(name, workflowName, completed_at, url)] for each completed red check,
    the `all-checks` aggregate excluded."""
    out = []
    for node in rollup or ():
        if not isinstance(node, dict):
            continue
        if node.get("__typename") == "StatusContext":
            if node.get("state") in STATUS_CONTEXT_RED and node.get("context") != AGGREGATE_CONTEXT:
                out.append(
                    (
                        node.get("context") or "?",
                        None,
                        node.get("startedAt") or node.get("createdAt") or "",
                        node.get("targetUrl") or "",
                    )
                )
        elif node.get("status") == "COMPLETED" and node.get("conclusion") in CHECK_RUN_RED:
            out.append(
                (
                    node.get("name") or "?",
                    node.get("workflowName"),
                    node.get("completedAt") or "",
                    node.get("detailsUrl") or "",
                )
            )
    return out


def checks_running(rollup):
    """Whether a check run on the head is unfinished. A commit status is not
    counted: nothing bounds how long one stays pending."""
    return any(isinstance(node, dict) and check_run_unfinished(node) for node in rollup or ())


def stack_base(pr):
    """The branch a stack child sits on, or "" for a PR based on master."""
    base = pr.get("baseRefName") or DEFAULT_BRANCH
    return "" if base == DEFAULT_BRANCH else base


def wait_reason(labels, mergeable, running, stacked_on=""):
    """Why an approved red head is not judged yet, or "". The scout projects
    this same reading, so the head is looked at again when it changes."""
    if stacked_on:
        return f"it is stacked on {stacked_on}, so the failure can come from that branch"
    if any(label.startswith(CLAIM_PREFIXES) for label in labels):
        return "a claim label is held"
    if any(label in OWNED_LABELS or REBASE_SKIP_LABEL_RE.search(label) for label in labels):
        return "another label already gives it an owner"
    if mergeable != "MERGEABLE":
        return "it is not mergeable"
    if running:
        return "a check on the head is still running"
    return ""


def run_id_of(url):
    """The workflow run id in a check's URL, as a string, or ""."""
    match = _RUN_URL_RE.search(url or "")
    return match.group(1) if match else ""


def fails_suite(reader, neighbour, suite):
    """Whether one graded master run, `(run, grade)`, fails `suite`; None when
    it is red and does not say."""
    run, grade = neighbour
    if grade == "green":
        return False
    listed = reader.listed_suites(run["id"])
    if listed is None or suite is None:
        return None
    return suite in {name for name, _identity in listed}


def doubts_between(reader, path, run, base, tokens, before, after):
    """`({token: why}, [pull request])` for the suites both graded neighbours of
    `base` pass and a run in between makes doubtful. `before` and `after` end at
    those neighbours."""
    between = {base, *(row["sha"] for row in before[:-1] + after[:-1])}
    failed, unfinished = reader.other_runs(path, run, before[-1]["at"], after[-1]["at"])
    doubts, others = {}, set()
    for other in failed:
        listed = reader.listed_suites(other["id"])
        names = None if listed is None else {name for name, _identity in listed}
        hit = [token for token, name in tokens.items()
               if names is None or name is None or name in names]
        # A run whose log no longer names its base may have tested one in between.
        if hit and (reader.run_base(other) or base) in between:
            others.add(reader.pull_name(other))
            doubts.update(dict.fromkeys(
                hit, "both graded master runs around that base pass, but other pull requests "
                     "tested between them failed it"))
    master_runs = [reader.master_run_at(path, base),
                   *(row["run"] for row in before[:-1] + after[:-1])]
    if unfinished or any(row and row.get("status") != "completed" for row in master_runs):
        for token in tokens:
            doubts.setdefault(token, "a run of it between the two graded master runs around "
                                     "that base is unfinished")
    return doubts, sorted(others)


def neighbour_reading(reader, path, run, base):
    """`suite_reading` for a base master has no graded run for.

    Each failed suite is placed by itself, from the nearest graded master run on
    each side of the base. It is inherited when the later run fails it. It is the
    head's own when both runs pass it and nothing between them casts doubt: a
    break that landed and was fixed there leaves both green, and shows only in
    another pull request's run on a base in between, or in a run still
    unfinished. Everything else is unplaced. A head run without a suite list is
    one unnamed suite, which any failed run of the workflow may share."""
    around = reader.master_around(path, base)
    if around is None:
        raise Unplaced("that base is not on master", base)
    before, after = around
    nearest = reader.nearest_graded(after)
    if nearest is None:
        raise Unplaced("master has no graded run of it after that base", base)
    last, grade = nearest
    later = (after[last]["run"], grade)
    tokens = {f"{name}@{identity}": name
              for name, identity in reader.listed_suites(run["id"]) or ()} or {None: None}
    fails = {token: fails_suite(reader, later, name) for token, name in tokens.items()}
    shared = sorted(token for token, failed in fails.items() if failed)
    doubts, others, first = {}, [], None
    for token, failed in fails.items():
        if failed is None:
            doubts[token] = "master's graded run after that base is red and cannot be compared"
    passed = [token for token, failed in fails.items() if failed is False]
    if passed:
        first = reader.nearest_graded(before)
    if passed and first is None:
        doubts.update(dict.fromkeys(passed, "master has no graded run of it before that base"))
    elif passed:
        earlier = (before[first[0]]["run"], first[1])
        for token in passed:
            failed = fails_suite(reader, earlier, tokens[token])
            if failed:
                doubts[token] = "master failed it before that base and passed it after"
            elif failed is None:
                doubts[token] = ("master's graded run before that base is red and cannot be "
                                 "compared")
    own = [token for token in passed if token not in doubts]
    if own:
        found, others = doubts_between(reader, path, run, base, {t: tokens[t] for t in own},
                                       before[:first[0] + 1], after[:last + 1])
        doubts.update(found)
        own = [token for token in own if token not in found]
    if doubts and not own:
        raise Unplaced("; ".join(sorted(set(doubts.values()))), base, others)
    reading = {"master_red": grade == "red", "shared": shared,
               "head_only": sorted(token for token in own if token),
               "base": base, "master_run": later[0]["id"]}
    if own:
        reading["neighbours"] = [before[first[0]]["run"]["id"], later[0]["id"]]
    if doubts:
        reading["unplaced"] = sorted(doubts)
    return reading


def suite_reading(reader, head, run_id):
    """How one failed run on `head` relates to the master base it tested.
    Unplaced when GitHub answered and that does not say."""
    reader.load_branch()
    for path, run in reader.latest_runs(head).items():
        if run["id"] == run_id:
            break
    else:
        return {"master_red": False, "shared": [], "head_only": []}
    base = reader.run_base(run)
    if not base:
        raise Unplaced("its log does not name the master commit it tested")
    master = reader.reading_at(path, base)
    if master is None:
        if reader.completed_master_runs(path):
            return neighbour_reading(reader, path, run, base)
        return {"master_red": None, "shared": [], "head_only": [],
                "base": base, "master_run": None}
    if master.get("conclusion") not in FAILED:
        return {"master_red": False, "shared": [], "head_only": [],
                "base": base, "master_run": master["id"]}
    split = reader.suite_split(run, master)
    if split is None:
        raise Unplaced("master is red at that base too, and one of the two runs does not "
                       "list its failed suites", base)
    return {"master_red": True, "shared": split[0], "head_only": split[1],
            "base": base, "master_run": master["id"]}


def attach_suite_readings(reader, live):
    """Store a `suite_reading` for each failed run of a live read under
    `suiteReadings`, keyed by run id. An unread one is None; `suiteGaps` says
    why for each that GitHub answered, so one it lacks is a failed request."""
    readings, gaps = {}, {}
    for _name, workflow, _completed_at, url in failed_checks(live.get("statusCheckRollup")):
        run_id = run_id_of(url)
        if not workflow or not run_id or run_id in readings:
            continue
        try:
            readings[run_id] = suite_reading(reader, live["headRefOid"], int(run_id))
        except Unplaced as gap:
            readings[run_id] = None
            gaps[run_id] = {"base": gap.base, "why": str(gap), "others": gap.others}
        except (Unreadable, KeyError, TypeError, ValueError):
            readings[run_id] = None
    live["suiteReadings"], live["suiteGaps"] = readings, gaps
    return live


def relation(failure, readings, master_red, by_name):
    """`own`, `inherited` or `unread` for one failed check. Where the readings
    do not say whether master is red, the workflow's master-CI alert does."""
    _name, workflow, _completed_at, url = failure
    if not workflow:
        return "own"
    reading = readings.get(run_id_of(url), {"master_red": None})
    if reading is None:
        return "unread"
    if reading["master_red"] is None:
        return "unread" if by_name.get(workflow) in master_red else "own"
    return "inherited" if reading["master_red"] and not reading["head_only"] else "own"


def unread_gap(live, failure):
    """Why an unread failure has no answer, as `{"base", "why", "others"}`, or
    None when a request for it failed."""
    run_id = run_id_of(failure[3])
    readings = live.get("suiteReadings") or {}
    if run_id in readings and readings[run_id] is None:
        return (live.get("suiteGaps") or {}).get(run_id)
    base = (readings.get(run_id) or {}).get("base") or ""
    why = "master has no completed run of it" if base else "its workflow run is not known"
    return {"base": base, "why": why, "others": []}


def epoch(stamp):
    """A GitHub timestamp in epoch seconds, or None."""
    try:
        return calendar.timegm(time.strptime(stamp, "%Y-%m-%dT%H:%M:%SZ"))
    except (TypeError, ValueError):
        return None


def past_bound(live, unread):
    """Whether a head's unread failures have waited long enough to be handed
    on: every comparison finished, and the newest check is old enough."""
    ends = [epoch(failure[2]) for failure in unread]
    return (bool(unread) and None not in ends
            and all(unread_gap(live, failure) for failure in unread)
            and clock() - max(ends) >= UNREAD_BOUND_SECONDS)


def label_names(obj):
    out = set()
    for label in obj.get("labels") or ():
        out.add(label.get("name", "") if isinstance(label, dict) else str(label))
    return out


def owner_baseline_step(live, labels):
    """Why a current red `baseline-edits` answer is the owner's to clear, or
    "". A hold that could not be read may say so, and nothing is written on it."""
    if (not any(map(fleet_merge_hold.is_hold, labels))
            or fleet_baseline_status.OWNER_LABEL in labels):
        return ""
    holds = live.get("_merge_holds")
    if holds is None:
        return "its merge hold could not be read"
    if any(hold.state == fleet_merge_hold.ACTIVE
           and hold.record["kind"] == fleet_merge_hold.OWNER
           and fleet_merge_hold.names_baseline_step(hold.record["what"]) for hold in holds):
        return f"its merge hold waits for the owner's {fleet_baseline_status.OWNER_LABEL}"
    return ""


def signature(live, master_red, by_name, issue_by_file=None):
    """What a write depends on; the apply arm writes only while it holds.
    `live` carries its suite readings (`attach_suite_readings`). `overdue` is
    the unread failures once they are handed on (`past_bound`)."""
    labels = label_names(live)
    issue_by_file = issue_by_file or {}
    rollup = live.get("statusCheckRollup")
    baseline_reading = None
    if live.get("_baseline_status_checked"):
        rules = live.get("_baseline_rules")
        if rules:
            baseline_reading = fleet_baseline_status.read(
                live.get("_baseline_status"),
                base=live.get("_baseline_base_tip") or DEFAULT_BRANCH,
                labelled=fleet_baseline_status.OWNER_LABEL in labels,
                registry_oid=rules[0],
                check_oid=rules[1],
            )
        else:
            baseline_reading = fleet_baseline_status.Reading(
                "held", "baseline-edits rules are unreadable"
            )
        waits = baseline_reading.state == "red" and owner_baseline_step(live, labels)
        if waits:
            baseline_reading = fleet_baseline_status.Reading("held", waits)
        if baseline_reading.state != "red":
            rollup = [
                node
                for node in (rollup or ())
                if not (
                    isinstance(node, dict)
                    and node.get("__typename") == "StatusContext"
                    and node.get("context") == fleet_baseline_status.CONTEXT
                )
            ]
    failures = failed_checks(rollup)
    readings = live.get("suiteReadings") or {}
    related = {"own": [], "inherited": [], "unread": []}
    for failure in sorted(failures, key=lambda f: (f[0], f[1] or "", *f[2:])):
        related[relation(failure, readings, master_red, by_name)].append(failure)
    tracked = []
    for name, workflow_name, completed_at, url in related["inherited"]:
        workflow = by_name.get(workflow_name)
        issue = issue_by_file.get(workflow)
        if issue:
            tracked.append([name, workflow, issue, completed_at, run_id_of(url)])
    return {"head": live.get("headRefOid") or "",
            "open": (live.get("state") or "OPEN") == "OPEN",
            "approved": APPROVED in labels,
            "labeled": LABEL in labels,
            "stacked_on": stack_base(live),
            "wait": wait_reason(labels, live.get("mergeable"), checks_running(rollup),
                                stack_base(live)),
            "baseline_held": (baseline_reading.reason
                              if baseline_reading and baseline_reading.state == "held" else ""),
            "own": [list(f) for f in related["own"]],
            "unread": [f[0] for f in related["unread"]],
            "overdue": ([list(f) for f in related["unread"]]
                        if past_bound(live, related["unread"]) else []),
            "suites": {run_id: {key: reading[key]
                                for key in ("shared", "head_only", "unplaced") if key in reading}
                       for run_id, reading in readings.items()
                       if reading and (reading["master_red"] or reading["head_only"])},
            "comparisons": {run_id: {key: reading[key]
                                     for key in ("base", "master_run", "neighbours")
                                     if key in reading}
                            for run_id, reading in readings.items()
                            if reading and reading.get("base")},
            "inherited": tracked if failures and len(tracked) == len(failures) else []}


def cached_candidate(record, live_labels=None, master_red=frozenset()):
    """Why a cached PR record is worth a live read, or None. The reconcile
    pass's own PR list supplies fresher labels when it has them. The cache
    carries no per-check names, so the live rollup decides."""
    if fleet_review_replay.transaction_pending(record):
        return None
    labels = live_labels if live_labels is not None else label_names(record)
    red = record.get("checks") == "red" and not record.get("not_started")
    if APPROVED in labels and red:
        return "route"
    if LABEL in labels:
        return "settle" if red else "remove"
    if red and master_red:
        return "inherited"
    return None


def ledger_key(entry):
    """The part of a route's evidence its ledger entry records and a retry is
    matched by. An entry without `comparisons` has no trusted base reading. Why
    an unread failure could not be compared is left out: the answer is reworded
    as master moves, and that is no new evidence."""
    key = {"head": entry.get("head"), "route": entry.get("route"),
           "runs": entry.get("runs"), "suites": entry.get("suites") or {},
           "comparisons": entry.get("comparisons") or {}}
    return {**key, "unread": True} if entry.get("unread") else key


def route_marker(evidence):
    """The ledger entry that opens an evidence comment. `--` would end an HTML
    comment early, so it is written as a JSON escape."""
    entry = json.dumps(ledger_key(evidence), sort_keys=True)
    return "<!-- fleet-checks-red %s -->" % entry.replace("--", "-\\u002d")


def routed_heads(comments):
    """The ledger entries the fleet posted with `route_marker`, oldest first,
    each with the time its comment was posted as `at`. Only a marker that opens
    its comment counts, so a quoted one does not."""
    entries = []
    for row in comments or ():
        if not fleet_trust.from_fleet(row):
            continue
        match = _ROUTE_RE.match(str(row.get("body") or ""))
        if not match:
            continue
        try:
            entry = json.loads(match.group(1))
        except ValueError:
            continue
        if entry.get("head"):
            entries.append({**entry, "at": row.get("created_at") or ""})
    return entries


def was_sent_back(entry, events):
    """Whether the verdict moved after this ledger entry was posted. Only the
    two routing edges add `fleet:checks-red`."""
    return any(
        isinstance(e, dict)
        and e.get("event") == "labeled"
        and (e.get("label") or {}).get("name") == LABEL
        and (e.get("created_at") or "") >= entry["at"]
        for e in events or ()
    )


def approval_listed(events):
    """Whether the events account for the approval an approved PR carries now.
    The list can lag the labels; one that does not show the approval may lack
    the handoff before it too."""
    newest = max(
        (
            e
            for e in events or ()
            if isinstance(e, dict)
            and e.get("event") in ("labeled", "unlabeled")
            and (e.get("label") or {}).get("name") == APPROVED
        ),
        key=lambda e: (e.get("created_at") or "", e["event"] == "labeled"),
        default={},
    )
    return newest.get("event") == "labeled"


def gate_reading(reader, live, open_prs, own):
    """(state, why, runs) for a live red head. `state` is `wait`, `refresh`
    (tier-0 owns it), `excluded` (no failure left that is the PR's own) or
    `route`; `runs` is [[check name, run url]] for the failures that are."""
    head = live["headRefOid"]
    if reader.in_flight(head):
        return "wait", "a workflow run on the head is still in flight", []
    reader.load_branch()
    known = {run["id"] for run in reader.all_runs(head)}
    latest = {run["id"]: run for run in reader.latest_runs(head).values()}
    runs = []
    for name, _workflow, _completed_at, url in own:
        run_id = int(run_id_of(url) or 0)
        if run_id in known and (run_id not in latest or reader.never_started(latest[run_id])):
            continue
        runs.append([name, url])
    if not runs:
        return "excluded", "every failure of its own never started or was replaced", []
    verdict = classify_pr(reader, live, open_prs)
    if verdict["eligible"]:
        return "refresh", "every failed run is stale and tier-0 refreshes the branch", []
    return "route", verdict["reason"], runs


def rebased_at(events):
    """When the PR last changed base, or ""."""
    return max(
        (
            e.get("created_at") or ""
            for e in events or ()
            if isinstance(e, dict) and e.get("event") in BASE_CHANGE_EVENTS
        ),
        default="",
    )


def inherited_marker(sig):
    issues = sorted({row[2] for row in sig.get("inherited") or []})
    split = json.dumps(sig.get("suites") or {}, sort_keys=True).encode()
    return "<!-- fleet-master-ci inherited head=%s issues=%s suites=%s -->" % (
        sig.get("head") or "", ",".join(str(issue) for issue in issues),
        hashlib.sha256(split).hexdigest()[:12]
    )


def inherited_reported(comments, marker):
    return any(fleet_trust.from_fleet(row) and marker in str(row.get("body") or "")
               for row in comments)


def decide(
    record, live, events_reader, comments_reader, gates_reader, master_red, by_name, issue_by_file
):
    """(op, reason, sig, evidence) for one cached candidate after its live
    read; op is None when nothing is written. `events_reader()` and
    `comments_reader()` return None, and `gates_reader(own)` raises
    Unreadable, when GitHub could not be read. `evidence` is what the comment
    of a `route` op says."""
    sig = signature(live, master_red, by_name, issue_by_file)
    cached_head = record.get("headRefOid") or ""
    never_started = bool(record.get("not_started")) and sig["head"] == cached_head
    if (sig["open"] and (sig["own"] or sig["overdue"]) and not never_started
            and (sig["approved"] or sig["labeled"])):
        op, why, evidence = _decide_failed_head(
            sig, live, record, events_reader, comments_reader, gates_reader
        )
        return op, why, sig, evidence
    if sig["labeled"] and sig.get("baseline_held") and not sig["own"]:
        return None, sig["baseline_held"], sig, None
    if sig["labeled"]:
        if not sig["open"]:
            why = "the PR is no longer open"
        elif never_started:
            why = "its failures are jobs GitHub never started"
        elif sig["unread"]:
            return None, unread_reason(sig, live), sig, None
        else:
            why = "head %s has no failed check of its own" % sig["head"][:9]
        return "remove", why, sig, None
    if sig["open"] and sig["inherited"] and not sig["own"]:
        comments = comments_reader()
        if comments is None:
            return None, "its comments could not be read", sig, None
        if inherited_reported(comments, inherited_marker(sig)):
            return None, "", sig, None
        issues = sorted({row[2] for row in sig["inherited"]})
        return "comment", "every failed suite is red on master too; tracker%s %s" % (
            "s" if len(issues) != 1 else "", ", ".join(f"#{issue}" for issue in issues)
        ), sig, None
    if sig["open"] and not sig["own"] and not never_started:
        if sig["unread"]:
            return None, unread_reason(sig, live), sig, None
        if sig["suites"]:
            return None, ("every failed suite is red on master too, and a failed "
                          "workflow has no tracker yet"), sig, None
    return None, "", sig, None


def unread_reason(sig, live):
    gaps = [unread_gap(live, failure)
            for failure in failed_checks(live.get("statusCheckRollup"))
            if failure[0] in sig["unread"]]
    whys = sorted({gap["why"] for gap in gaps if gap})
    if None in gaps:
        whys.append("a request to GitHub failed")
    return ("the suites behind %s could not be read on both the head and master, so "
            "whether the failure is inherited is unknown (%s)"
            % (", ".join(sig["unread"]), "; ".join(whys)))


def _decide_failed_head(sig, live, record, events_reader, comments_reader, gates_reader,
                        *, before_review=False):
    """(op, reason, evidence) for an open head with a failed check of its own,
    or with unread ones past their bound. Before review only own failures qualify."""
    unread = not sig["own"]
    failures = sig["overdue"] if unread else sig["own"]
    if sig["stacked_on"]:
        return None, sig["wait"], None
    comments = comments_reader()
    if comments is None:
        return None, "its comments could not be read", None
    routed = routed_heads(comments)
    recorded = any(entry["head"] == sig["head"] for entry in routed)
    already = "its red head was already routed once; a human decides"
    if not before_review and sig["labeled"] and recorded:
        return None, already if sig["approved"] else "", None
    if sig["approved"] and sig["wait"] and not before_review:
        return None, sig["wait"], None
    if not before_review and sig["labeled"]:
        return "remove", "head %s was never handed off" % sig["head"][:9], None
    events = events_reader()
    if events is None:
        return None, "its timeline could not be read", None
    if (sig["approved"] or not before_review) and routed and not approval_listed(events):
        return None, f"the event that added {APPROVED} is not listed yet", None
    sent_back = [entry for entry in routed
                 if "comparisons" in entry and was_sent_back(entry, events)]
    if any(entry["head"] == sig["head"] for entry in sent_back):
        return "review" if before_review else None, already, None
    if before_review and sig["wait"]:
        return None, sig["wait"], None
    if before_review and sig["labeled"]:
        return None, "waiting for the previous checks-red label to clear", None
    if sig["head"] != (record.get("headRefOid") or ""):
        return None, "the live head differs from the cached read", None
    if sig["stacked_on"] != stack_base(record):
        return None, "the live base differs from the cached read", None
    try:
        state, why, runs = gates_reader(failures)
    except (Unreadable, KeyError, TypeError, ValueError) as exc:
        return None, f"its workflow runs could not be read ({exc})", None
    if state != "route":
        return None, why, None
    if rebased_at(events) >= max(failure[2] for failure in failures):
        return None, "its failed checks ran on the base it was retargeted from", None
    run_ids = {run_id_of(url) for _name, url in runs}
    suites = {run_id: split for run_id, split in sig["suites"].items() if run_id in run_ids}
    comparisons = {run_id: comparison for run_id, comparison in sig["comparisons"].items()
                   if run_id in run_ids}
    rounds = [entry for entry in sent_back if unread or not entry.get("unread")]
    evidence = {"route": "human" if rounds else "author", "head": sig["head"],
                "runs": runs, "suites": suites, "comparisons": comparisons,
                "prior": rounds[-1] if rounds else None}
    why = "head %s failed %s" % (sig["head"][:9], ", ".join(name for name, _url in runs))
    if unread:
        evidence["unread"] = True
        evidence["gaps"] = {run_id_of(failure[3]): unread_gap(live, failure)
                            for failure in failures if run_id_of(failure[3]) in run_ids}
        why += "; not compared with master after %d h: %s" % (
            UNREAD_BOUND_SECONDS // 3600,
            "; ".join(sorted({gap["why"] for gap in evidence["gaps"].values()})))
    head_only = sorted({token.partition("@")[0]
                        for split in suites.values() for token in split["head_only"]})
    if head_only:
        why += "; not red on master: " + ", ".join(head_only)
    return "route", why, evidence


def _gh_json(args):
    try:
        proc = fleet_github.run(args, capture_output=True, text=True, timeout=GH_TIMEOUT)
    except (OSError, ValueError, subprocess.SubprocessError) as e:
        print(
            f"fleet_checks_red: gh {' '.join(args[:2])}: {type(e).__name__}: {e}", file=sys.stderr
        )
        return None
    if proc.returncode != 0:
        return None
    try:
        return json.loads(proc.stdout)
    except ValueError:
        return None


def live_read(repo, number):
    found = _gh_json(["pr", "view", str(number), "--repo", repo, "--json", LIVE_FIELDS])
    if not isinstance(found, dict):
        return None
    if repo != ENGINE_SLUG:
        return found
    found["_baseline_status_checked"] = True
    payload = _gh_json(["api", f"repos/{repo}/commits/{found.get('headRefOid')}/status"])
    found["_baseline_status"] = fleet_baseline_status.latest_status(payload or {})
    rules = []
    for path in fleet_baseline_status.RULE_PATHS:
        row = _gh_json(["api", f"repos/{repo}/contents/{path}?ref={DEFAULT_BRANCH}"])
        if not isinstance(row, dict) or not row.get("sha"):
            rules = []
            break
        rules.append(row["sha"])
    found["_baseline_rules"] = tuple(rules) if rules else None
    base = found.get("baseRefName") or DEFAULT_BRANCH
    if base == DEFAULT_BRANCH:
        found["_baseline_base_tip"] = DEFAULT_BRANCH
    else:
        ref = _gh_json(["api", f"repos/{repo}/git/ref/heads/{quote(base, safe='')}"])
        found["_baseline_base_tip"] = ((ref or {}).get("object") or {}).get("sha")
    try:
        found["_merge_holds"], _ = fleet_merge_hold.fetch_holds(repo, number, label_names(found))
    except (Unreadable, KeyError, TypeError):
        found["_merge_holds"] = None
    return found


def read_events(repo, number):
    """The PR's base changes and its `fleet:checks-red` and `fleet:approved`
    label events, or None."""
    try:
        proc = fleet_github.run(
            [
                "api",
                f"repos/{repo}/issues/{number}/events",
                "--paginate",
                "--jq",
                '.[] | select(.event == "base_ref_changed" or '
                '.event == "automatic_base_change_succeeded" or .label.name == "%s" '
                'or .label.name == "%s") | {event, created_at, label}' % (LABEL, APPROVED),
            ],
            capture_output=True,
            text=True,
            timeout=GH_TIMEOUT,
        )
    except (OSError, ValueError, subprocess.SubprocessError):
        return None
    if proc.returncode != 0:
        return None
    events = []
    for line in proc.stdout.splitlines():
        line = line.strip()
        if not line:
            continue
        try:
            events.append(json.loads(line))
        except ValueError:
            return None
    return events


def read_comments(repo, number):
    found = _gh_json(
        [
            "api",
            f"repos/{repo}/issues/{number}/comments?per_page=100",
            "--paginate",
            "--slurp",
        ]
    )
    if not isinstance(found, list):
        return None
    comments = []
    for page in found:
        if not isinstance(page, list) or any(not isinstance(row, dict) for row in page):
            return None
        comments.extend(page)
    return comments


def master_context(repo):
    """(master_red, by_name, issue_by_file) for `repo`, or None where no master-CI lane
    watches its master and R12 cannot tell an inherited red from its own."""
    if repo != ENGINE_SLUG:
        return None
    return (
        master_red_files(),
        workflow_files_by_name(default_workflows_dir()),
        master_red_issues(),
    )


def confirm(repo, number, sig_json):
    """Exit 0 when the live labels, head and rollup still give `sig_json` and
    no interrupted review transaction stands on the head. The snapshot that
    nominated the PR can predate the transaction, so this reads it live; a
    read that fails refuses."""
    try:
        expected = json.loads(sig_json)
    except ValueError:
        return 2
    context = master_context(repo)
    if context is None:
        return 1
    try:
        if fleet_review_transaction.live_pending(repo, number):
            return 1
    except fleet_review_transaction.Stop:
        return 1
    live = live_read(repo, number)
    if live is None:
        return 1
    attach_suite_readings(GateReader(repo), live)
    return 0 if signature(live, *context) == expected else 1


def _run_link(run_id):
    return f"[{run_id}](https://github.com/{ENGINE_SLUG}/actions/runs/{run_id})"


def _comparison_lines(run_id, entry):
    """What one failed run was compared with, as nested list items."""
    lines = []
    comparison = (entry.get("comparisons") or {}).get(run_id) or {}
    if comparison.get("neighbours"):
        before, after = map(_run_link, comparison["neighbours"])
        lines.append(f"  - Master has no graded run at the base `{comparison['base'][:9]}`. The "
                     f"nearest ones, {before} before it and {after} after it, do not fail "
                     "what is red only on this head")
    split = (entry.get("suites") or {}).get(run_id)
    if split:
        lines += fleet_master_ci.suite_split_lines(split["shared"], split["head_only"])
        if split.get("unplaced"):
            lines.append("  - Could not be compared: %s" % ", ".join(
                f"`{suite}`" for suite in split["unplaced"]))
    gap = (entry.get("gaps") or {}).get(run_id)
    if gap:
        base = f"Tested on the base `{gap['base'][:9]}`. " if gap["base"] else ""
        lines.append(f"  - {base}Not compared: {gap['why']}")
        if gap["others"]:
            lines.append("  - Other pull requests that failed it: %s" % ", ".join(gap["others"]))
    return lines


def _run_lines(entry):
    """One item per failed check, what a run was compared with under the first
    check of that run."""
    lines = []
    seen = set()
    for name, url in entry.get("runs") or []:
        lines.append("- `%s`: %s" % (name.replace("`", "'"), url or "(no run link)"))
        run_id = run_id_of(url)
        if run_id not in seen:
            seen.add(run_id)
            lines += _comparison_lines(run_id, entry)
    return lines


def evidence_body(evidence):
    """The comment one route leaves on the PR, opening with its ledger entry."""
    head = evidence["head"][:9]
    unread = evidence.get("unread")
    failed = (f"The approved head `{head}` has failed checks that could not be compared with "
              f"master within {UNREAD_BOUND_SECONDS // 3600} hours"
              if unread else f"The head `{head}` has failed checks of its own")
    lines = [route_marker(evidence), ""]
    if evidence["route"] == "author":
        lines += [f"{failed}, so this pull request goes back to its author "
                  f"(`{AUTHOR_LABEL}`):", "", *_run_lines(evidence), ""]
        if unread:
            lines += ["Run each failed suite on that base first. If it fails there too, the "
                      "failure is not this pull request's: say so in a comment and hand it "
                      "back. Otherwise fix it here. A later head that cannot be compared "
                      "either goes to a human."]
        else:
            lines += ["Fix them on this pull request. If a failure is expected, say why in a "
                      "comment before handing it back. A later head that fails goes to a human."]
    else:
        after = "" if unread else " for the same reason"
        lines += [f"{failed} after an earlier head was already sent back{after}, so a human "
                  f"decides (`{HUMAN_LABEL}`):", "", *_run_lines(evidence)]
        prior = evidence.get("prior")
        if prior:
            lines += ["", f"The earlier head `{prior['head'][:9]}` failed:", "",
                      *_run_lines(prior)]
        lines += ["", f"To return it to the author, replace `{HUMAN_LABEL}` with "
                  f"`{AUTHOR_LABEL}`. To return it to review, remove `{HUMAN_LABEL}`."]
    return "\n".join([*lines, ""])


def post_evidence(repo, number, evidence_json):
    """Post one route's comment unless the ledger already has it. A retried
    handoff whose failures changed since the entry gets a new one."""
    try:
        evidence = json.loads(evidence_json)
    except ValueError:
        return 2
    if repo != ENGINE_SLUG:
        return 1
    comments = read_comments(repo, number)
    if comments is None:
        return 1
    if any(ledger_key(entry) == ledger_key(evidence) for entry in routed_heads(comments)):
        return 0
    try:
        fleet_master_ci.post_public_comment(
            int(number), evidence_body(evidence), default_workflows_dir().parent.parent
        )
    except fleet_master_ci.MasterCiError as exc:
        print(f"fleet_checks_red: {exc}", file=sys.stderr)
        return 1
    return 0


def inherited_body(sig):
    """The inherited report: each tracked workflow's failed checks and the
    suite split of each of its runs."""
    rows = {}
    for name, workflow, issue, _completed_at, run_id in sig["inherited"]:
        rows.setdefault((issue, workflow, run_id), []).append(name)
    lines = [inherited_marker(sig), "",
             "Every suite that failed on this head is also red on master:", ""]
    for (issue, workflow, run_id), names in sorted(rows.items()):
        lines.append("- `%s`: %s — tracked by #%s" % (
            workflow, ", ".join("`%s`" % name.replace("`", "'") for name in names), issue))
        split = sig["suites"][run_id]
        lines += fleet_master_ci.suite_split_lines(split["shared"], split["head_only"])
    return "\n".join([*lines, "", "These failures are inherited and are not this pull "
                      "request's to fix.", ""])


def comment(repo, number, sig_json):
    """Confirm and post the deduplicated inherited-master failure report."""
    try:
        expected = json.loads(sig_json)
    except ValueError:
        return 2
    context = master_context(repo)
    if context is None:
        return 1
    live = live_read(repo, number)
    if live is None:
        return 1
    attach_suite_readings(GateReader(repo), live)
    sig = signature(live, *context)
    if sig != expected or not sig.get("inherited") or sig.get("own"):
        return 1
    comments = read_comments(repo, number)
    if comments is None:
        return 1
    if inherited_reported(comments, inherited_marker(sig)):
        return 0
    try:
        fleet_master_ci.post_public_comment(
            int(number), inherited_body(sig), default_workflows_dir().parent.parent
        )
    except fleet_master_ci.MasterCiError:
        return 1
    return 0


if __name__ == "__main__":
    if len(sys.argv) == 5 and sys.argv[1] == "confirm":
        sys.exit(confirm(sys.argv[2], sys.argv[3], sys.argv[4]))
    if len(sys.argv) == 5 and sys.argv[1] == "comment":
        sys.exit(comment(sys.argv[2], sys.argv[3], sys.argv[4]))
    if len(sys.argv) == 5 and sys.argv[1] == "evidence":
        sys.exit(post_evidence(sys.argv[2], sys.argv[3], sys.argv[4]))
    print(
        "usage: fleet_checks_red.py confirm|comment <repo> <pr> <signature-json>\n"
        "       fleet_checks_red.py evidence <repo> <pr> <evidence-json>",
        file=sys.stderr,
    )
    sys.exit(2)
