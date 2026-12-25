#!/usr/bin/env python3
"""Reconcile R12: give an approved master-based PR's own red checks an owner.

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
failed-suite annotations (`GateReader.suite_split`). When both runs are red and
either has no readable list, the failure is unread: it neither routes the PR,
nor settles it, nor reports it as inherited. Any open PR whose failures are all
inherited from tracked workflows gets one comment per head, tracker set and
suite split instead.

A stack child is never routed. Its red can come from its parent's branch,
which can lack a fix master already has, and tier-0 replays a child whose
parent merged only while the child carries `fleet:approved`. The same holds
for a head retargeted since its checks failed: they ran on the old base.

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
import fleet_review_replay  # noqa: E402
import fleet_review_transaction  # noqa: E402
import fleet_trust  # noqa: E402
from fleet_checks_aggregate import CONTEXT as AGGREGATE_CONTEXT  # noqa: E402
from fleet_gate_reader import (  # noqa: E402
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


def suite_reading(reader, head, run_id):
    """How one failed run on `head` relates to the master base it tested."""
    reader.load_branch()
    for path, run in reader.latest_runs(head).items():
        if run["id"] == run_id:
            break
    else:
        return {"master_red": False, "shared": [], "head_only": []}
    base = reader.run_base(run)
    if not base:
        return None
    state, master = reader.base_reading(path, base)
    if state == "unread":
        return None
    if state == "none":
        return {"master_red": None, "shared": [], "head_only": [],
                "base": base, "master_run": None}
    if master.get("conclusion") not in FAILED or reader.never_started(master):
        return {"master_red": False, "shared": [], "head_only": [],
                "base": base, "master_run": master["id"]}
    split = reader.suite_split(run, master)
    if split is None:
        return None
    return {"master_red": True, "shared": split[0], "head_only": split[1],
            "base": base, "master_run": master["id"]}


def attach_suite_readings(reader, live):
    """Store a `suite_reading` for each failed run of a live read under
    `suiteReadings`, keyed by run id. A failed read is None."""
    readings = {}
    for _name, workflow, _completed_at, url in failed_checks(live.get("statusCheckRollup")):
        run_id = run_id_of(url)
        if not workflow or not run_id or run_id in readings:
            continue
        try:
            readings[run_id] = suite_reading(reader, live["headRefOid"], int(run_id))
        except (Unreadable, KeyError, TypeError, ValueError):
            readings[run_id] = None
    live["suiteReadings"] = readings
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


def label_names(obj):
    out = set()
    for label in obj.get("labels") or ():
        out.add(label.get("name", "") if isinstance(label, dict) else str(label))
    return out


def signature(live, master_red, by_name, issue_by_file=None):
    """What a write depends on; the apply arm writes only while it holds.
    `live` carries its suite readings (`attach_suite_readings`)."""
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
            "suites": {run_id: {"shared": reading["shared"], "head_only": reading["head_only"]}
                       for run_id, reading in readings.items()
                       if reading and reading["master_red"]},
            "comparisons": {run_id: {"base": reading["base"],
                                      "master_run": reading["master_run"]}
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
    matched by. An entry without `comparisons` has no trusted base reading."""
    return {"head": entry.get("head"), "route": entry.get("route"),
            "runs": entry.get("runs"), "suites": entry.get("suites") or {},
            "comparisons": entry.get("comparisons") or {}}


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
            if isinstance(e, dict) and e.get("event") == "base_ref_changed"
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
    if sig["open"] and sig["own"] and not never_started and (sig["approved"] or sig["labeled"]):
        op, why, evidence = _decide_failed_head(
            sig, record, events_reader, comments_reader, gates_reader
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
            return None, unread_reason(sig), sig, None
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
            return None, unread_reason(sig), sig, None
        if sig["suites"]:
            return None, ("every failed suite is red on master too, and a failed "
                          "workflow has no tracker yet"), sig, None
    return None, "", sig, None


def unread_reason(sig):
    return ("the suites behind %s could not be read on both the head and master, so "
            "whether the failure is inherited is unknown" % ", ".join(sig["unread"]))


def _decide_failed_head(sig, record, events_reader, comments_reader, gates_reader):
    """(op, reason, evidence) for an open head with a failed check of its own
    on a PR that is approved or labeled."""
    if sig["stacked_on"]:
        return None, sig["wait"], None
    comments = comments_reader()
    if comments is None:
        return None, "its comments could not be read", None
    routed = routed_heads(comments)
    recorded = any(entry["head"] == sig["head"] for entry in routed)
    already = "its red head was already routed once; a human decides"
    if sig["labeled"] and recorded:
        return None, already if sig["approved"] else "", None
    if sig["approved"] and sig["wait"]:
        return None, sig["wait"], None
    if sig["labeled"]:
        return "remove", "head %s was never handed off" % sig["head"][:9], None
    events = events_reader()
    if events is None:
        return None, "its timeline could not be read", None
    if routed and not approval_listed(events):
        return None, f"the event that added {APPROVED} is not listed yet", None
    sent_back = [entry for entry in routed
                 if "comparisons" in entry and was_sent_back(entry, events)]
    if any(entry["head"] == sig["head"] for entry in sent_back):
        return None, already, None
    if sig["head"] != (record.get("headRefOid") or ""):
        return None, "the live head differs from the cached read", None
    if sig["stacked_on"] != stack_base(record):
        return None, "the live base differs from the cached read", None
    try:
        state, why, runs = gates_reader(sig["own"])
    except (Unreadable, KeyError, TypeError, ValueError) as exc:
        return None, f"its workflow runs could not be read ({exc})", None
    if state != "route":
        return None, why, None
    if rebased_at(events) >= max(failure[2] for failure in sig["own"]):
        return None, "its failed checks ran on the base it was retargeted from", None
    run_ids = {run_id_of(url) for _name, url in runs}
    suites = {run_id: split for run_id, split in sig["suites"].items() if run_id in run_ids}
    comparisons = {run_id: comparison for run_id, comparison in sig["comparisons"].items()
                   if run_id in run_ids}
    evidence = {"route": "human" if sent_back else "author", "head": sig["head"],
                "runs": runs, "suites": suites, "comparisons": comparisons,
                "prior": sent_back[-1] if sent_back else None}
    why = "head %s failed %s" % (sig["head"][:9], ", ".join(name for name, _url in runs))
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
                '.[] | select(.event == "base_ref_changed" or .label.name == "%s" '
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


def _run_lines(entry):
    """One item per failed check, a compared run's suite split under the first
    check of that run."""
    lines = []
    suites = dict(entry.get("suites") or {})
    for name, url in entry.get("runs") or []:
        lines.append("- `%s`: %s" % (name.replace("`", "'"), url or "(no run link)"))
        split = suites.pop(run_id_of(url), None)
        if split:
            lines += fleet_master_ci.suite_split_lines(split["shared"], split["head_only"])
    return lines


def evidence_body(evidence):
    """The comment one route leaves on the PR, opening with its ledger entry."""
    head = evidence["head"][:9]
    lines = [route_marker(evidence), ""]
    if evidence["route"] == "author":
        lines += [f"The approved head `{head}` has failed checks of its own, so this pull "
                  f"request goes back to its author (`{AUTHOR_LABEL}`):", "",
                  *_run_lines(evidence), "",
                  "Fix them on this pull request. If a failure is expected, say why in a "
                  "comment before handing it back. A later head that fails goes to a human."]
    else:
        lines += [f"The approved head `{head}` has failed checks of its own after an "
                  "earlier head was already sent back for the same reason, so a human "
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
