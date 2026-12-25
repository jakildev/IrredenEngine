#!/usr/bin/env python3
"""Decision-round eligibility, persisted round state, and decision ledger."""

import argparse
import json
import os
import subprocess
import sys
import tempfile
from datetime import date, datetime, timedelta, timezone
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import fleet_codex_models  # noqa: E402
import fleet_completion  # noqa: E402
import fleet_github  # noqa: E402
import fleet_merge_class  # noqa: E402
import fleet_poll_topology  # noqa: E402
import fleet_trust  # noqa: E402

REPO_SLUGS = {"engine": "jakildev/IrredenEngine", "game": "jakildev/irreden"}
DIRECT_LABELS = {"fleet:needs-human", "fleet:human-deferred", "fleet:triage-recommend"}
ANSWERER_LABELS = {"fleet:design-blocked", "fleet:steward-proposal"}
OPEN_COUNT = 4
OLD_AGE = timedelta(hours=6)
LARGE_GATE = 5
ROUND_INTERVAL = timedelta(hours=3)
CHECK_INTERVAL = timedelta(hours=2)
QUIET_START = 22
QUIET_END = 8
STALE_CACHE_SECONDS = 300


class ReadFailure(RuntimeError):
    pass


def parse_time(value):
    if not value:
        return None
    parsed = datetime.fromisoformat(str(value).replace("Z", "+00:00"))
    if parsed.tzinfo is None:
        parsed = parsed.replace(tzinfo=timezone.utc)
    return parsed


def stored_time(value):
    """A time read back from a fleet file; None when absent or unreadable."""
    try:
        return parse_time(value)
    except ValueError:
        return None


def iso_time(value):
    return value.astimezone(timezone.utc).isoformat().replace("+00:00", "Z")


def write_atomic(path, value):
    path = Path(path)
    path.parent.mkdir(parents=True, exist_ok=True)
    payload = json.dumps(value, indent=2, sort_keys=True) + "\n"
    with tempfile.NamedTemporaryFile("w", encoding="utf-8", dir=path.parent,
                                     prefix=f".{path.name}.", delete=False) as tmp:
        tmp.write(payload)
        tmp_path = Path(tmp.name)
    os.replace(tmp_path, path)


def read_json(path, default):
    try:
        value = json.loads(Path(path).read_text(encoding="utf-8"))
    except (OSError, ValueError):
        return default
    return value if isinstance(value, type(default)) else default


def label_names(item):
    return set(fleet_completion.label_names(item.get("labels")))


def item_key(item):
    identity = item.get("number", item.get("proposal_id", item.get("identity")))
    return f"{item['repo']}:{item['kind']}:{identity}"


def _run_json(args):
    result = fleet_github.run(args, capture_output=True, text=True)
    if result.returncode != 0:
        raise ReadFailure(result.stderr.strip() or "GitHub listing failed")
    try:
        return json.loads(result.stdout)
    except json.JSONDecodeError as exc:
        raise ReadFailure("GitHub returned unreadable JSON") from exc


def _trusted_listing(rows, slug):
    return fleet_trust.withhold_listing(rows, slug, fleet_github.rest_reader(slug))


def fetch_listings(repos):
    listings = {}
    for key, slug in repos.items():
        issues = _run_json([
            "issue", "list", "--repo", slug, "--state", "open", "--limit", "300",
            "--json", "number,title,labels,body,createdAt,updatedAt,author",
        ])
        prs = _run_json([
            "pr", "list", "--repo", slug, "--state", "open", "--limit", "200",
            "--json", ("number,title,labels,body,createdAt,updatedAt,author,headRefName,"
                       "baseRefName,isCrossRepository"),
        ])
        listings[key] = {
            "issues": _trusted_listing(issues, slug),
            "prs": _trusted_listing(prs, slug),
        }
    return listings


def fetch_events(slug, number):
    pages = _run_json([
        "api", f"repos/{slug}/issues/{number}/events?per_page=100", "--paginate", "--slurp",
    ])
    if pages and isinstance(pages[0], list):
        return [event for page in pages for event in page]
    return pages


def newest_label_times(events, active_labels):
    found = {}
    for event in events:
        if event.get("event") != "labeled":
            continue
        label = (event.get("label") or {}).get("name")
        when = parse_time(event.get("created_at"))
        if label in active_labels and when and (label not in found or when > found[label]):
            found[label] = when
    if active_labels - found.keys():
        missing = ", ".join(sorted(active_labels - found.keys()))
        raise ReadFailure(f"label history missing for {missing}")
    return found


def read_conf(conf_path):
    try:
        return fleet_merge_class.parse_conf_text(Path(conf_path).read_text(encoding="utf-8"))
    except OSError:
        return {}


def _survey(listings, state_path, now, survey_path=None):
    if survey_path:
        report = read_json(survey_path, {})
        if not report:
            raise ReadFailure("survey fixture is unreadable")
        return report
    with tempfile.TemporaryDirectory(prefix="fleet-decision-round-") as tmp:
        args = [str(Path(__file__).with_name("fleet-survey")), "--state", str(state_path),
                "--json", "--require-fresh", "--now", iso_time(now)]
        for key, rows in listings.items():
            for noun in ("issues", "prs"):
                path = Path(tmp) / f"{key}-{noun}.json"
                path.write_text(json.dumps(rows[noun]), encoding="utf-8")
                args += [f"--{noun}", f"{key}={path}"]
        result = subprocess.run(args, capture_output=True, text=True, check=False)
        if result.returncode != 0:
            raise ReadFailure(result.stderr.strip() or "fleet-survey failed")
        try:
            return json.loads(result.stdout)
        except json.JSONDecodeError as exc:
            raise ReadFailure("fleet-survey returned unreadable JSON") from exc


def _answered_keys(ledger_path):
    answered = {}
    try:
        lines = Path(ledger_path).read_text(encoding="utf-8").splitlines()
    except OSError:
        return answered
    for line in lines:
        try:
            row = json.loads(line)
        except json.JSONDecodeError:
            continue
        item = row.get("item") or {}
        if row.get("outcome") == "answered" and item.get("repo") and item.get("kind"):
            when = stored_time(item.get("label_event_at"))
            if when:
                answered[item_key(item)] = when
    return answered


def _feedback_proposals(fleet_home):
    path = Path(fleet_home) / "feedback" / ".fix-log.jsonl"
    try:
        lines = path.read_text(encoding="utf-8").splitlines()
    except OSError:
        return []
    proposals = []
    for line in lines:
        try:
            row = json.loads(line)
        except json.JSONDecodeError:
            continue
        if row.get("source_pass") and row.get("outcome") == "propose" \
                and row.get("status") == "proposed" and not row.get("tracking_issue"):
            proposals.append(row)
    return proposals


def collect_items(listings, survey, conf, fleet_home, event_reader):
    answerer_on = conf.get("FLEET_DESIGN_ANSWERER") == "1"
    dependents = {key: value.get("dependents", {})
                  for key, value in (survey.get("repos") or {}).items()}
    items = []
    excluded = {
        "approved pull requests": 0,
        "outside pull requests": 0,
        "gated self-config": 0,
        "state drift": 0,
        "ghosts": 0,
        "lapsed parks": 0,
        "owed captures": 0,
        "red-master incidents": 0,
        "backlog cues": 0,
    }
    for repo, rows in listings.items():
        repo_survey = (survey.get("repos") or {}).get(repo, {})
        excluded["backlog cues"] += len(repo_survey.get("untriaged") or [])
        ghost_numbers = {int(str(row.get("id")).lstrip("#"))
                         for row in (repo_survey.get("queue") or {}).get("ghost", [])}
        lapsed_parks = set()
        for ghost in (repo_survey.get("queue") or {}).get("ghost", []):
            excluded["ghosts"] += 1
        for park in repo_survey.get("parks") or []:
            if str(park.get("verdict") or "").startswith(("lifted:", "malformed:",
                                                          "parked on a delivered")):
                excluded["lapsed parks"] += 1
                lapsed_parks.add(park.get("pr"))
        for kind, noun in (("issue", "issues"), ("pr", "prs")):
            for row in rows[noun]:
                labels = label_names(row)
                if row.get("withheld"):
                    continue
                if kind == "pr" and row.get("isCrossRepository"):
                    excluded["outside pull requests"] += 1
                    continue
                if "fleet:gated" in labels:
                    excluded["gated self-config"] += 1
                if "fleet:state-drift" in labels:
                    excluded["state drift"] += 1
                if "fleet:needs-perf-capture" in labels:
                    excluded["owed captures"] += 1
                if "fleet:master-red" in labels:
                    excluded["red-master incidents"] += 1
                if "fleet:coding-improvement" in labels:
                    excluded["backlog cues"] += 1
                active = labels & DIRECT_LABELS
                if not answerer_on:
                    active |= labels & ANSWERER_LABELS
                if kind == "pr" and "fleet:approved" in labels and not active:
                    excluded["approved pull requests"] += 1
                excluded_labels = {"fleet:gated", "fleet:state-drift",
                                   "fleet:needs-perf-capture", "fleet:master-red"}
                if (labels & excluded_labels
                        or (kind == "issue" and row["number"] in ghost_numbers)
                        or (kind == "pr" and row["number"] in lapsed_parks)):
                    continue
                if not active:
                    continue
                times = newest_label_times(event_reader(repo, row["number"]), active)
                applied = min(times.values())
                item = {
                    "repo": repo,
                    "kind": kind,
                    "number": row["number"],
                    "title": row.get("title") or "",
                    "labels": sorted(active),
                    "waiting_since": iso_time(applied),
                    "label_event_at": iso_time(max(times.values())),
                }
                item["dependents"] = dependents.get(repo, {}).get(
                    f"{kind}:{row['number']}", [])
                item["gate_count"] = len({f"{d['kind']}:{d['number']}"
                                          for d in item["dependents"]})
                items.append(item)
        open_issues = {row["number"]: row for row in rows["issues"]}
        for gap in repo_survey.get("approval_gap") or []:
            parent = open_issues.get(gap.get("epic"))
            if parent and label_names(parent) & {"human:approved", "fleet:agent-approved"}:
                continue
            issue = open_issues.get(gap["issue"], {})
            when = parse_time(issue.get("createdAt"))
            if not when:
                raise ReadFailure(f"approval-gap issue {repo}#{gap['issue']} has no creation time")
            item = {"repo": repo, "kind": "issue", "number": gap["issue"],
                    "title": gap.get("title") or "", "labels": ["approval-gap"],
                    "waiting_since": iso_time(when), "label_event_at": iso_time(when)}
            item["dependents"] = dependents.get(repo, {}).get(f"issue:{gap['issue']}", [])
            item["gate_count"] = len({f"{d['kind']}:{d['number']}"
                                      for d in item["dependents"]})
            items.append(item)
    for proposal in _feedback_proposals(fleet_home):
        when = stored_time(proposal.get("proposed_at"))
        if not when:
            continue
        items.append({"repo": "host", "kind": "proposal",
                      "proposal_id": proposal.get("id") or proposal.get("signature"),
                      "title": proposal.get("proposal") or proposal.get("signature") or "",
                      "labels": ["feedback-proposal"], "waiting_since": iso_time(when),
                      "label_event_at": iso_time(when), "dependents": [], "gate_count": 0})
    if "engine" in listings:
        model_check = fleet_codex_models.check(fleet_home)
        for finding in model_check["findings"]:
            replacement = finding["best_model"] or "no listed replacement"
            items.append({
                "repo": "host",
                "kind": "codex-model",
                "identity": finding["identity"],
                "title": (f"{finding['class']} uses {finding['model']}; "
                          f"best listed family model is {replacement}"),
                "labels": ["codex-model"],
                "waiting_since": finding["first_seen"],
                "label_event_at": finding["first_seen"],
                "dependents": [],
                "gate_count": 0,
                **finding,
            })
    unique = {}
    for item in items:
        key = item_key(item)
        if key not in unique:
            unique[key] = item
            continue
        prior = unique[key]
        prior["waiting_since"] = iso_time(min(parse_time(prior["waiting_since"]),
                                                 parse_time(item["waiting_since"])))
        prior["labels"] = sorted(set(prior["labels"]) | set(item["labels"]))
        for dependent in item["dependents"]:
            if dependent not in prior["dependents"]:
                prior["dependents"].append(dependent)
        prior["gate_count"] = len({f"{d['kind']}:{d['number']}"
                                   for d in prior["dependents"]})
    answered = _answered_keys(Path(fleet_home) / "decisions" / "ledger.jsonl")
    filtered = []
    for item in unique.values():
        answered_event = answered.get(item_key(item))
        if answered_event and parse_time(item["label_event_at"]) <= answered_event:
            continue
        filtered.append(item)
    return filtered, excluded


def merge_carried(items, round_state):
    carried = {item_key(item): item for item in round_state.get("carried_items", [])
               if isinstance(item, dict) and item.get("repo") and item.get("kind")}
    for item in items:
        old = carried.get(item_key(item))
        since = stored_time(old.get("waiting_since")) if old else None
        if since and since < parse_time(item["waiting_since"]):
            item["waiting_since"] = old["waiting_since"]
    return items


def reason_for(items, now):
    oldest = min((parse_time(item["waiting_since"]) for item in items), default=None)
    largest = max((item.get("gate_count", 0) for item in items), default=0)
    if len(items) >= OPEN_COUNT:
        return "open", f"{len(items)} owner decisions wait", oldest, largest
    if oldest and now - oldest > OLD_AGE:
        hours = int(OLD_AGE.total_seconds() / 3600)
        return "open", f"oldest owner decision has waited over {hours}h", oldest, largest
    if largest >= LARGE_GATE:
        return "open", f"one owner decision gates {largest} open items", oldest, largest
    return "skip", f"{len(items)} recent owner decisions wait; no threshold met", oldest, largest


def _early_verdict(conf, profile_path, round_state, now):
    if conf.get("FLEET_DECISION_ROUNDS") != "1":
        return "skip", "decision rounds are disabled"
    try:
        profile = Path(profile_path).read_text(encoding="utf-8").strip()
    except OSError:
        profile = ""
    if profile != "full":
        return "skip", f"host profile is {profile or 'absent'}, not full"
    if now.hour >= QUIET_START or now.hour < QUIET_END:
        return "skip", f"quiet hours {QUIET_START:02d}:00-{QUIET_END:02d}:00 local"
    opened = stored_time(round_state.get("opened_at"))
    if opened and now - opened < ROUND_INTERVAL:
        return "skip", f"next round may open at {iso_time(opened + ROUND_INTERVAL)}"
    return None


def _write_check_snapshot(path, now, verdict, reason, items=None, excluded=None,
                          oldest=None, largest=None):
    previous = read_json(path, {})
    snapshot = dict(previous)
    snapshot.update({
        "checked_at": iso_time(now),
        "verdict": verdict,
        "reason": reason,
        "thresholds": {
            "count": OPEN_COUNT,
            "oldest_seconds": int(OLD_AGE.total_seconds()),
            "largest_gate": LARGE_GATE,
            "round_interval_seconds": int(ROUND_INTERVAL.total_seconds()),
            "check_interval_seconds": int(CHECK_INTERVAL.total_seconds()),
            "quiet_hours_local": [QUIET_START, QUIET_END],
        },
    })
    if items is not None:
        threshold = verdict == "open"
        prior_since = previous.get("threshold_met_since")
        snapshot.update({
            "count": len(items),
            "counted_at": iso_time(now),
            "oldest": iso_time(oldest) if oldest else None,
            "largest_gate": largest or 0,
            "items": items,
            "excluded": excluded or {},
            "threshold_met_since": prior_since if threshold and prior_since else (
                iso_time(now) if threshold else None),
        })
    write_atomic(path, snapshot)
    return snapshot


def check(args):
    fleet_home = Path(args.fleet_home)
    now = parse_time(args.now) if args.now else datetime.now().astimezone()
    conf = read_conf(args.conf or fleet_home / "fleet-up.conf")
    round_path = fleet_home / "state" / "decision-round.json"
    check_path = fleet_home / "state" / "decision-round-check.json"
    round_state = read_json(round_path, {})
    early = _early_verdict(conf, args.profile or fleet_home / "state" / "host-profile",
                           round_state, now)
    if early:
        verdict, reason = early
        snapshot = _write_check_snapshot(check_path, now, verdict, reason)
        return snapshot, 3
    state_path = Path(args.state or fleet_home / "state" / "state.json")
    state = read_json(state_path, {})
    if not state or fleet_poll_topology.state_age_seconds(
            state.get("generated_at"), mtime=0.0, now=now.timestamp()) > STALE_CACHE_SECONDS:
        reason = "could not read: scout cache stale or missing"
        return _write_check_snapshot(check_path, now, "error", reason), 2
    try:
        if args.issues:
            listings = {}
            pairs = {noun: {} for noun in ("issues", "prs")}
            for noun, values in (("issues", args.issues), ("prs", args.prs)):
                for pair in values or []:
                    key, sep, path = pair.partition("=")
                    if not sep:
                        raise ReadFailure(f"expected REPO=FILE for --{noun}")
                    pairs[noun][key] = read_json(path, [])
            for key in pairs["issues"]:
                if key not in pairs["prs"]:
                    raise ReadFailure(f"missing PR listing for {key}")
                listings[key] = {"issues": pairs["issues"][key], "prs": pairs["prs"][key]}
        else:
            repos = {key: REPO_SLUGS[key] for key in state.get("repos", {}) if key in REPO_SLUGS}
            if not repos:
                raise ReadFailure("scout cache names no fleet repository")
            listings = fetch_listings(repos)
        survey = _survey(listings, state_path, now, args.survey)
        event_fixtures = {}
        for pair in args.events or []:
            key, sep, path = pair.partition("=")
            if not sep:
                raise ReadFailure("expected REPO=FILE for --events")
            event_fixtures[key] = read_json(path, {})

        def event_reader(repo, number):
            if event_fixtures:
                events = event_fixtures.get(repo, {}).get(str(number))
                if events is None:
                    raise ReadFailure(f"missing event fixture for {repo}#{number}")
                return events
            return fetch_events(REPO_SLUGS[repo], number)

        items, excluded = collect_items(listings, survey, conf, fleet_home, event_reader)
        items = merge_carried(items, round_state)
        verdict, reason, oldest, largest = reason_for(items, now)
        omitted = ", ".join(f"{name}={count}" for name, count in excluded.items() if count)
        if omitted:
            reason += f"; left out {omitted}"
        snapshot = _write_check_snapshot(check_path, now, verdict, reason, items, excluded,
                                         oldest, largest)
        return snapshot, 0 if verdict == "open" else 3
    except ReadFailure as exc:
        reason = f"could not read: {exc}"
        return _write_check_snapshot(check_path, now, "error", reason), 2


def open_round(args):
    home = Path(args.fleet_home)
    check_state = read_json(home / "state" / "decision-round-check.json", {})
    if check_state.get("verdict") != "open":
        print("fleet-decisions: last round check is not open", file=sys.stderr)
        return 2
    now = parse_time(args.now) if args.now else datetime.now().astimezone()
    state = {"opened_at": iso_time(now), "carried_items": check_state.get("items", [])}
    write_atomic(home / "state" / "decision-round.json", state)
    print(f"round opened: {len(state['carried_items'])} item(s)")
    return 0


def _is_check_item(item):
    """Whether a record's item carries what a later check reads back from the ledger."""
    if not isinstance(item, dict) or not item.get("repo") or not item.get("kind"):
        return False
    if item["kind"] == "codex-model":
        return bool(item.get("identity"))
    return (not item_key(item).endswith(":None")
            and stored_time(item.get("label_event_at")) is not None)


def record_round(args):
    home = Path(args.fleet_home)
    record = read_json(args.record_file, {})
    required = {"asked_at", "item", "options", "recommendation", "outcome",
                "answer", "seconds_to_answer", "write"}
    if required - record.keys() or record.get("outcome") not in {
            "answered", "unanswered", "skipped"}:
        print("fleet-decisions: record file is missing required fields", file=sys.stderr)
        return 2
    item = record.get("item")
    if not _is_check_item(item):
        print("fleet-decisions: record item must be copied unchanged from a check "
              "(repo, kind, identity and a readable label_event_at)", file=sys.stderr)
        return 2
    if item["kind"] == "codex-model":
        if record.get("outcome") == "answered":
            has_model = isinstance(record.get("model"), str) and bool(record["model"])
            has_keep = isinstance(record.get("keep_until"), str) and bool(record["keep_until"])
            if has_model == has_keep:
                print("fleet-decisions: codex-model answer requires exactly one of model "
                      "or keep_until", file=sys.stderr)
                return 2
            if has_keep:
                today = fleet_codex_models.utc_date(
                    parse_time(args.now) if args.now else datetime.now(timezone.utc))
                try:
                    keep_until = date.fromisoformat(record["keep_until"])
                except ValueError:
                    keep_until = None
                if keep_until is None or keep_until <= today:
                    print("fleet-decisions: codex-model answer requires exactly one of model "
                          f"or keep_until, and keep_until must be an ISO date after {today} "
                          "(today, UTC)", file=sys.stderr)
                    return 2
    ledger = home / "decisions" / "ledger.jsonl"
    ledger.parent.mkdir(parents=True, exist_ok=True)
    with ledger.open("a", encoding="utf-8") as stream:
        stream.write(json.dumps(record, sort_keys=True) + "\n")
    state_path = home / "state" / "decision-round.json"
    state = read_json(state_path, {})
    key = item_key(item)
    if record["outcome"] != "unanswered":
        state["carried_items"] = [carried for carried in state.get("carried_items", [])
                                  if item_key(carried) != key]
    write_atomic(state_path, state)
    print(f"round recorded: {key} {record['outcome']}")
    return 0


def parser():
    result = argparse.ArgumentParser(prog="fleet-decisions")
    mode = result.add_mutually_exclusive_group(required=True)
    mode.add_argument("--round-check", action="store_true")
    mode.add_argument("--round-open", action="store_true")
    mode.add_argument("--round-record", action="store_true")
    result.add_argument("--json", action="store_true")
    default_home = os.environ.get("FLEET_HOME", Path.home() / ".fleet")
    result.add_argument("--fleet-home", default=default_home, help=argparse.SUPPRESS)
    result.add_argument("--now", help=argparse.SUPPRESS)
    result.add_argument("--conf", help=argparse.SUPPRESS)
    result.add_argument("--profile", help=argparse.SUPPRESS)
    result.add_argument("--state", help=argparse.SUPPRESS)
    result.add_argument("--issues", action="append", help=argparse.SUPPRESS)
    result.add_argument("--prs", action="append", help=argparse.SUPPRESS)
    result.add_argument("--events", action="append", help=argparse.SUPPRESS)
    result.add_argument("--survey", help=argparse.SUPPRESS)
    result.add_argument(
        "--record-file",
        help=("JSON with asked_at, item, options, recommendation, outcome, answer, "
              "seconds_to_answer, and write"),
    )
    return result


def main(argv=None):
    args = parser().parse_args(argv)
    if args.round_check:
        snapshot, status = check(args)
        if args.json:
            print(json.dumps(snapshot, sort_keys=True, separators=(",", ":")))
        else:
            prefix = "open" if snapshot["verdict"] == "open" else (
                "skip" if snapshot["verdict"] == "skip" else "could not read")
            reason = snapshot["reason"].removeprefix("could not read: ").strip()
            print(f"{prefix}: {reason}")
        return status
    if args.round_open:
        return open_round(args)
    if not args.record_file:
        parser().error("--round-record requires --record-file")
    return record_round(args)


if __name__ == "__main__":
    raise SystemExit(main())
