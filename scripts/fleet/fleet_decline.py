"""Decline-memory parsing shared by queue election and runtime routing."""

import hashlib
import json
import os
import re
import subprocess
import sys
import time
from datetime import datetime
from pathlib import Path

import fleet_github
import fleet_trust
from fleet_codex_usage import atomic_json

DECLINE_TTL_SECONDS = 7 * 24 * 3600
DECLINE_TRANSIENT_TTL_SECONDS = 30 * 60
DECLINE_TRANSIENT_RE = re.compile(
    r"HTTP 401|Bad credentials|HTTP 5\d\d|rate limit|API rate|timed out|Could not resolve host",
    re.IGNORECASE)
DECLINE_HOST_RE = re.compile(
    r"RESULT=NO-DISPLAY|0 display monitors|online displays? 0|no online display|no display|"
    r"\bawake=0(?!\d)|"
    r"(?:GPU|ir-acquire).{0,80}(?:lock|lease).{0,80}(?:held|unavailable|"
    r"did not become available)", re.IGNORECASE)
DECLINE_SANDBOX_RE = re.compile(
    r"sandbox|operation not permitted|rejected by .{0,40}policy|"
    r"approval required by policy|(?:command|tool) window", re.IGNORECASE)
DECLINE_DETAIL_PREFIX = "declined this iteration: "
DECLINE_MARKER_RE = re.compile(
    r"^\[(?:(objection)|(delivered-by) #(\d+))\](?:\s+|$)")


def parse_detail(detail):
    """Return the explicit marker, delivered PR, and bare decline reason."""
    text = detail
    if text.startswith(DECLINE_DETAIL_PREFIX):
        text = text[len(DECLINE_DETAIL_PREFIX):]
    match = DECLINE_MARKER_RE.match(text)
    if match is None:
        return None, None, text
    marker = "objection" if match.group(1) else "delivered"
    delivered_pr = int(match.group(3)) if match.group(3) else None
    return marker, delivered_pr, text[match.end():]


def codex_device_decline(detail):
    marker, _, reason = parse_detail(detail)
    return not marker and re.search(
        r"\bNO-DISPLAY\b|\b(?:no|missing|failed to create) Metal device\b|"
        r"\bMetal device (?:missing|unavailable|not found)\b", reason, re.IGNORECASE)


def reason_class(detail):
    marker, _delivered_pr, reason = parse_detail(detail)
    if marker:
        return "objection"
    if DECLINE_SANDBOX_RE.search(reason):
        return "sandbox"
    if DECLINE_HOST_RE.search(reason):
        return "host"
    if DECLINE_TRANSIENT_RE.search(reason):
        return "transient"
    return "temporary"


def target(kind, record, extra=None):
    number = record.get("number")
    if number is None:
        number = str(record.get("issue") or "").lstrip("#") or None
    if number is None:
        return None
    line = f"{kind}:{record.get('repo') or 'engine'}:{number}"
    return f"{line}:{extra}" if extra is not None else line


def metadata(kind, record, role=None, extra=None):
    current = record.get("updatedAt") or ""
    target_line = target(kind, record, extra)
    if target_line is None or not current:
        return None
    fleet_home = os.environ.get("FLEET_HOME") or os.path.join(os.path.expanduser("~"), ".fleet")
    state = os.environ.get("FLEET_STATE_DIR") or os.path.join(fleet_home, "state")
    path = os.path.join(state, "declined", target_line.replace(":", "-"))
    try:
        age = time.time() - os.stat(path).st_mtime  # lint: state-mtime-ok decline TTL
        if age > DECLINE_TTL_SECONDS:
            return None
        with open(path, encoding="utf-8") as handle:
            lines = handle.read().splitlines()
    except OSError:
        return None
    stored = lines[0].strip() if lines else ""
    detail = lines[1] if len(lines) > 1 else ""
    stored_role = lines[2].strip() if len(lines) > 2 else ""
    keyed = {}
    for line in lines[3:]:
        key, separator, value = line.partition("=")
        if separator:
            keyed[key] = value
    marker, delivered_pr, reason = parse_detail(detail)
    device = keyed.get("device") == "unavailable" and keyed.get("runtime") == "codex" and not marker
    decline_class = "sandbox" if device else reason_class(detail)
    if marker is None and not device and age > DECLINE_TRANSIENT_TTL_SECONDS:
        return None
    if stored_role and role and stored_role != role:
        return None
    if not stored:
        return None
    if current > stored:
        digest = keyed.get("issue_digest", "")
        if (marker != "objection" or kind not in ("plan", "task", "stack", "planreview")
                or not re.fullmatch("[0-9a-f]{64}", digest)):
            return None
        _, repo, number, *_ = target_line.split(":")
        if issue_changed(Path(state) / "issues" / repo / f"{number}.json", current, digest):
            return None
    shadow = int(keyed["shadow_merged_pr"]) \
        if keyed.get("shadow_merged_pr", "").isdigit() else None
    return {"updated_at": stored, "reason": reason, "role": stored_role,
            "marker": marker, "delivered_pr": delivered_pr,
            "shadow_merged_pr": shadow, "transient": marker is None and not device,
            "class": decline_class, "device_unavailable": device,
            "runtime": keyed.get("runtime") or None,
            "age_seconds": max(0, int(age))}


# The same wire record is read from REST at admission and from screened gh
# detail rows on every host, including followers.
WAIT_LINE = re.compile(r"declined: ([\w-]+)/[\w-]+ @\S+ \[wait-(head|run) ([a-f0-9]+)\] .+")
IGNORED = {"fleet:in-progress", "fleet:same-provider-review", "fleet:merger-cooldown"}
CLAIMS = ("fleet:claim-", "fleet:planning-", "fleet:reviewing-", "fleet:amending-",
          "fleet:resolving-", "fleet:stewarding-")


def routing_labels(labels):
    names = (label["name"] if isinstance(label, dict) else label for label in labels)
    return tuple(sorted(name for name in names
                        if name not in IGNORED and not name.startswith(CLAIMS)))


DECLINE_PREFIX = re.compile(r"declined: [\w-]+/[\w-]+ @[\w-]+-[\w-]+(?:\s|$)")


def issue_digest(issue, comments, *, cached=False):
    """Compare REST and screened scout threads by stable node id and content."""
    def normalize(text):
        return ("" if text is None else text).replace("\r\n", "\n").replace("\r", "\n")

    if not isinstance(comments, list) or not isinstance(issue["labels"], list):
        raise ValueError("incomplete issue thread")
    answers = []
    for row in comments:
        if cached:
            if row.get("withheld"):
                continue
        else:
            trusted = fleet_trust.rest_trusted(row)
            if trusted is None:
                raise ValueError("unknown comment author")
            # The full thread is fetched after the issue that supplied the stamp.
            if not trusted or row["created_at"] > issue["updated_at"]:
                continue
        body = normalize(row["body"])
        if not DECLINE_PREFIX.match(body):
            answers.append((row["id" if cached else "node_id"], body))
    content = [normalize(issue["title"]), normalize(issue["body"]),
               routing_labels(issue["labels"]), sorted(answers)]
    return hashlib.sha256(json.dumps(content).encode()).hexdigest()


def issue_changed(path, current, digest):
    # A follower can receive the new projection before the screened thread.
    try:
        issue = json.loads(path.read_text(encoding="utf-8"))
        if (not fleet_trust.is_screened(issue) or issue.get("withheld")
                or issue["updatedAt"] < current):
            return False
        return issue_digest(issue, issue["comments"], cached=True) != digest
    except (OSError, ValueError, KeyError, TypeError, AttributeError):
        return False


def records(rows, repo, number, *, cached=False):
    """Oldest first, with REST's numeric id breaking same-second ties."""
    found = []
    for row in rows:
        if cached:
            if (row.get("author") or {}).get("login") != fleet_trust.FLEET_OWNER:
                continue
        elif not fleet_trust.from_fleet(row):
            continue
        body = row.get("body") or ""
        if not body.startswith("declined: "):
            continue
        lines = body.splitlines()
        match = WAIT_LINE.fullmatch(lines[0]) if len(lines) >= 2 else None
        if not match or not lines[1].startswith("fleet-wait "):
            continue
        role, mode, value = match.groups()
        try:
            line, labels = json.loads(lines[1].removeprefix("fleet-wait "))
            if not isinstance(line, str) or not isinstance(labels, list) or not all(
                    isinstance(name, str) for name in labels):
                continue
            if not re.fullmatch(rf"(?:stack:{repo}:{number}:[1-9]\d*|"
                                rf"[a-z-]+:{repo}:{number})", line):
                continue
            if not re.fullmatch("[0-9a-f]{40}" if mode == "head" else "[1-9][0-9]*", value):
                continue
            created = datetime.fromisoformat(
                (row.get("createdAt") if cached else row["created_at"]).replace("Z", "+00:00"))
            ident = str(row["id"]) if cached else int(row["id"])
            found.append((created.timestamp(), ident, (role, line, mode, value, tuple(labels))))
        except (ValueError, TypeError, KeyError, AttributeError):
            continue
    return sorted(found)


def holds(record, now, labels, pr, run_status):
    created, _, (_, line, mode, value, expected) = record
    if now - created > DECLINE_TTL_SECONDS:
        return False
    if labels is not None and routing_labels(labels) != expected:
        return False
    if line.startswith("merge:") and pr.get("mergeable") in (False, "CONFLICTING"):
        return False
    if mode == "run":
        return run_status(value) not in ("completed", "missing")
    head = pr.get("headRefOid") or (pr.get("head") or {}).get("sha")
    return pr.get("state", "open").lower() == "open" and (not head or head == value)


def api(slug, path, *args, missing_ok=False):
    result = fleet_github.run(["api", f"repos/{slug}/{path}", *args], capture_output=True,
                              text=True, encoding="utf-8", timeout=30)
    if result.returncode:
        if missing_ok and "HTTP 404" in result.stderr:
            return {"status": "missing"}
        raise ValueError(f"GitHub request failed for {path}: {result.stderr.strip()}")
    if args and args[0] != "--paginate":
        return None
    return fleet_github.load_pages(result.stdout)


def thread(slug, line):
    _, repo, number, *_ = line.split(":")
    for attempt in range(2):
        try:
            rows = api(slug, f"issues/{number}/comments?per_page=100", "--paginate")
            if not isinstance(rows, list) or not all(isinstance(row, dict) for row in rows):
                raise ValueError("unreadable thread")
            return records(rows, repo, number)
        except (ValueError, OSError, subprocess.TimeoutExpired):
            if attempt:
                raise
            time.sleep(0.2)


def live_state(slug, line, need_head):
    """(the target's REST record, the PR a head wait is judged on)."""
    kind, _, number, *base = line.split(":")
    if kind in ("task", "stack", "plan", "planreview"):
        item = api(slug, f"issues/{number}")
        pr = api(slug, f"pulls/{base[0]}") if base and need_head else {}
    else:
        item = pr = api(slug, f"pulls/{number}")
    if not isinstance(item["labels"], list):
        raise ValueError("unreadable labels")
    if need_head and not re.fullmatch("[0-9a-f]{40}", pr["head"]["sha"]):
        raise ValueError("unreadable PR head")
    return item, pr


def live_run(slug, value):
    status = api(slug, f"actions/runs/{value}", missing_ok=True)["status"]
    if not status:
        raise ValueError("unreadable run")
    return status


def check(slug, line, role):
    """(whether a wait holds, the target it was judged on). The second is None
    when no wait is recorded, else the `{state, labels}` document that
    fleet_launch_admission.py reads: a label change clears a wait, but the new
    labels can still bar the lane, so a launch owes them a second look."""
    matching = [row for row in thread(slug, line) if row[2][:2] == (role, line)]
    if not matching:
        return False, None
    item, pr = live_state(slug, line, any(row[2][2] == "head" for row in matching))
    held = any(holds(row, time.time(), item["labels"], pr, lambda value: live_run(slug, value))
               for row in matching)
    return held, {"state": item["state"].upper(), "labels": item["labels"]}


def receipt_path(state, line, agent):
    return Path(state) / "wait-receipts" / f"{line.replace(':', '-')}-{agent}.json"


def publish(slug, line, role, agent, mode, value, comment, state):
    item, pr = live_state(slug, line, mode != "run")
    labels = item["labels"]
    if mode == "auto":
        if pr.get("mergeable") is not True:
            return 3
        mode, value = "head", pr["head"]["sha"]
    if mode == "head":
        sha = pr["head"]["sha"]
        if not re.fullmatch("[0-9a-f]{7,40}", value) or not sha.startswith(value):
            raise ValueError("head changed or invalid SHA")
        value = sha
    elif not re.fullmatch("[1-9][0-9]*", value):
        raise ValueError("invalid run id")
    key = role, line, mode, value, routing_labels(labels)
    now = time.time()
    if not holds((now, 0, key), now, labels, pr, lambda run: live_run(slug, run)):
        raise ValueError("condition already cleared")

    def matches():
        return [row for row in thread(slug, line)
                if row[2] == key and now - row[0] <= DECLINE_TTL_SECONDS]

    number = line.split(":")[2]
    if not matches():
        prefix = " ".join(comment.splitlines()).split(" ", 3)
        reason = prefix.pop()
        body = f"{' '.join(prefix)} [wait-{mode} {value}] {reason}\nfleet-wait " + json.dumps(
            [line, key[-1]], ensure_ascii=True)
        api(slug, f"issues/{number}/comments", "-f", f"body={body}")
    confirmed = matches()
    if not confirmed:
        raise ValueError("wait not visible after write")
    for _, ident, _ in confirmed[1:]:
        api(slug, f"issues/comments/{ident}", "-X", "DELETE", missing_ok=True)
    atomic_json(receipt_path(state, line, agent),
                {"target": line, "agent": agent, "time": time.time()})
    return 0


if __name__ == "__main__":
    try:
        if sys.argv[1] == "issue-digest":
            issue = json.loads(Path(sys.argv[2]).read_text(encoding="utf-8"))
            comments = fleet_github.load_pages(Path(sys.argv[3]).read_text(encoding="utf-8"))
            print(issue_digest(issue, comments))
            sys.exit(0)
        if sys.argv[1] == "codex-device":
            sys.exit(0 if codex_device_decline(sys.argv[2]) else 1)
        if sys.argv[1] == "check":
            held, document = check(*sys.argv[2:])
            if held:
                sys.exit(10)
            if document:
                print(json.dumps(document))
            sys.exit(0)
        sys.exit(publish(*sys.argv[2:]))
    except (ValueError, KeyError, IndexError, TypeError, AttributeError, OSError,
            subprocess.TimeoutExpired) as error:
        print(f"fleet decline wait: {error}", file=sys.stderr)
        sys.exit(2)
