"""Short engine PR checks shared by scout election and final launch admission."""
import json
import shutil
import subprocess
import sys
from pathlib import Path
from urllib.parse import quote

import fleet_checks_red as red
import fleet_review_transaction
from fleet_gate_reader import FAILED, GateReader, Unreadable, gh_api, gh_api_list
from fleet_launch_admission import RECHECK_LABELS, review_refusal

# Job ids under .github/workflows. A required name no workflow starts on every
# pull request holds each review for the whole bound.
REQUIRED = frozenset({
    "base-ratchets", "closes-lint", "comment-refs", "home-paths", "instruction-size",
    "no-plan-files", "whitespace",
})
# The path-filtered lints, waited for only once they report.
SHORT = REQUIRED | {
    "capture-evidence", "demo-presentation", "dependency-pins", "format-check",
    "glsl-front-end", "header-checks", "python-lint", "rules-sweep", "shader-parity",
}
BOUND = 300
REPO = red.ENGINE_SLUG


def observe(prs, previous, now):
    """A label edit, a rerun and a base change all preserve the head's clock."""
    prior = {p["number"]: p for p in previous if "number" in p}
    for pr in prs:
        if not pr.get("headRefOid"):
            continue
        old = prior.get(pr["number"], {})
        same = old.get("headRefOid") == pr.get("headRefOid")
        pr["review_since"] = old.get("review_since", now) if same else now
        if same and old.get("baseRefName") != pr.get("baseRefName"):
            pr["review_retarget"] = now
        elif same and "review_retarget" in old:
            pr["review_retarget"] = old["review_retarget"]
        if same and old.get("baseRefName") == pr.get("baseRefName") and old.get("short_owned"):
            pr["short_owned"] = old["short_owned"]


def reading(pr, jobs):
    """(unsettled, failed jobs) from the latest check runs, never commit statuses."""
    latest = {}
    for job in jobs or ():
        name = job.get("name")
        if (name not in SHORT or not job.get("id")
                or (job.get("app") or {}).get("slug", "github-actions") != "github-actions"):
            continue
        if pr.get("review_retarget") and (
                red.epoch(job.get("started_at")) or 0) < pr["review_retarget"]:
            continue
        if name not in latest or job["id"] > latest[name]["id"]:
            latest[name] = job
    pending = not REQUIRED.issubset(latest)
    failures = []
    for job in latest.values():
        result = job.get("conclusion")
        if job.get("status") != "completed":
            pending = True
        elif result in FAILED:
            failures.append(job)
        elif result not in {"success", "neutral", "skipped"}:
            pending = True
    return pending, sorted(failures, key=lambda j: j["id"])


def live_jobs(pr):
    return gh_api_list(f"repos/{REPO}/commits/{pr['headRefOid']}/check-runs", key="check_runs")


def current(pr, lane, holder=None):
    live = gh_api(f"repos/{REPO}/pulls/{pr['number']}")
    if (not live or live["state"] != "open" or live["draft"]
            or live["head"]["sha"] != pr["headRefOid"]
            or live["base"]["ref"] != pr["baseRefName"]
            or live.get("mergeable") is False):
        return False
    labels = {row["name"] for row in live["labels"]}
    if holder:
        if holder not in labels:
            return False
        labels.remove(holder)
    if (review_refusal(labels, lane) or labels != set(pr["labels"])
            or any(s.startswith(("fleet:reviewing-", "fleet:resolving-")) for s in labels)):
        return False
    if "fleet:awaiting-upstream-review" in labels:
        base = quote(pr["baseRefName"], safe="")
        parents = gh_api_list(f"repos/{REPO}/pulls?state=open&head=jakildev:{base}")
        if any(not red.label_names(parent) & {"fleet:approved", "human:approved"}
               for parent in parents):
            return False
    return live.get("mergeable") is True


def launch(pr, lane, holder):
    try:
        try:
            pending, failures = reading(pr, live_jobs(pr))
        except Unreadable:
            pending, failures = True, []
        if pending and red.clock() - pr["review_since"] < BOUND:
            return False
        if failures and [j["id"] for j in failures] != pr.get("short_cleared"):
            return False
        return bool(current(pr, lane, holder))
    except (Unreadable, KeyError, TypeError, ValueError):
        return False


def own_checks(reader, pr, failures, events):
    """Only a current, started run on the tested base can establish ownership."""
    head = pr["headRefOid"]
    reader.load_branch()
    newest = {}
    for run in reader.all_runs(head):
        if run.get("event") != "pull_request":
            continue
        path = run["path"].split("@")[0]
        if path not in newest or (run["created_at"], run["id"]) > (
                newest[path]["created_at"], newest[path]["id"]):
            newest[path] = run
    runs = {r["id"]: (path, r) for path, r in newest.items()}
    nodes = []
    uncertain = False
    for job in failures:
        url = job.get("html_url") or ""
        run_id = int(red.run_id_of(url) or 0)
        path, run = runs.get(run_id, (None, None))
        if (not run or run["status"] != "completed" or run["conclusion"] not in FAILED
                or run["created_at"] <= red.rebased_at(events)
                or not reader.known_started(run)
                or not any(j["id"] == job["id"] and j.get("steps")
                           and j.get("conclusion") in FAILED for j in reader.run_jobs(run_id))):
            uncertain = True
            continue
        checkout = reader.run_checkout(run)
        if (not checkout or not head.startswith(checkout["head"])
                or checkout["pull"] not in (None, pr["number"])
                or reader.latest_runs(head).get(path, {}).get("id") != run_id):
            uncertain = True
            continue
        stale, _ = reader.stale_runs({path: run})
        if stale:
            uncertain = True
            continue
        nodes.append({"name": job["name"], "status": "COMPLETED",
                      "conclusion": job["conclusion"].upper(), "completedAt": job["completed_at"],
                      "workflowName": path, "detailsUrl": url})
    # Re-review triggers are consumed by the same edge as a review verdict.
    # Persistent PR ownership bars automatic amendment but the owner still needs the evidence.
    labels = {s for s in pr["labels"] if not s.startswith("fleet:claim-")}
    live = {**pr, "statusCheckRollup": nodes, "labels": labels - RECHECK_LABELS}
    red.attach_suite_readings(reader, live)
    sig = red.signature(live, red.master_red_files(),
                        {n["workflowName"]: Path(n["workflowName"]).name for n in nodes})
    return sig, uncertain or bool(sig["unread"])


def verdict(pr, lane, failures, state_dir):
    """Return an admission, a bounded unread result or a durable handoff."""
    if not red.master_watch_fresh(state_dir):
        return "unread", None
    events = red.read_events(REPO, pr["number"])
    if events is None:
        return "unread", None
    sig, uncertain = own_checks(GateReader(REPO), pr, failures, events)
    if not sig["own"]:
        return ("unread" if uncertain else "clear"), None
    try:
        if fleet_review_transaction.live_pending(REPO, pr["number"]) or not current(pr, lane):
            return "hold", None
    except (Unreadable, fleet_review_transaction.Stop, KeyError, TypeError, ValueError):
        return "hold", None
    comments = red.read_comments(REPO, pr["number"])
    if comments is None:
        return "hold", None
    op, _, evidence = red._decide_failed_head(
        sig, pr, pr, lambda: events, lambda: comments,
        lambda own: ("route", "", [[name, url] for name, _, _, url in own]),
        before_review=True)
    if op == "review":
        return "clear", None
    return ("route", evidence) if op == "route" else ("hold", None)


def handoff(pr, lane, failures, state_dir, evidence):
    number = pr["number"]
    # The scout already compared the tested base. Recheck the jobs and
    # identity at publication, then repeat the comparison after the comment.
    _, latest = reading(pr, live_jobs(pr))
    if ([j["id"] for j in latest] != [j["id"] for j in failures]
            or not current(pr, lane) or red.post_evidence(REPO, number, json.dumps(evidence))):
        return
    _, latest = reading(pr, live_jobs(pr))
    if not latest or verdict(pr, lane, latest, state_dir) != ("route", evidence):
        return
    edge = "checks-red-needs-human" if evidence["route"] == "human" else "checks-red-needs-fix"
    transition = Path(__file__).with_name("fleet-transition")
    subprocess.run([shutil.which("bash") or "bash", str(transition),
                    edge, str(number), "--repo", REPO], timeout=red.GH_TIMEOUT, check=True)


def evaluate(pr, lane, jobs, state_dir, now):
    pending, failures = reading(pr, jobs)
    ids = [j["id"] for j in failures]
    pr.pop("short_cleared", None)
    if jobs is not None and not set(ids).intersection(pr.get("short_owned", [])):
        pr.pop("short_owned", None)
    if failures and not red.stack_base(pr):
        try:
            decision, evidence = verdict(pr, lane, failures, state_dir)
            if decision in ("route", "hold"):
                pr["short_owned"] = ids
                if evidence:
                    handoff(pr, lane, failures, state_dir, evidence)
                return False
            pending |= decision == "unread"
            if decision == "clear":
                pr.pop("short_owned", None)
        except (Unreadable, fleet_review_transaction.Stop, OSError, subprocess.SubprocessError,
                KeyError, TypeError, ValueError):
            pending = True
    if pr.get("short_owned"):
        return False
    if failures:
        pr["short_cleared"] = ids
    return not pending or now - pr["review_since"] >= BOUND


if __name__ == "__main__":
    filename, number, lane, holder = sys.argv[1:]
    projection = json.loads(Path(filename).read_text(encoding="utf-8"))
    rows = projection.get("candidate_prs", []) + projection.get("flagged_prs", [])
    record = next((p for p in rows if p["repo"] == "engine" and p["number"] == int(number)
                   and not p.get("verdict_replay")), None)
    sys.exit(0 if record and launch(record, lane, holder) else 1)
