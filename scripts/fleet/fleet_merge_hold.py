#!/usr/bin/env python3
"""The merge-only hold: `fleet:merge-hold` and the record that explains it.

The label keeps an approved pull request from merging and stops nothing else:
`fleet_merge_class.label_block_reason` refuses it, and no review, amend,
conflict or rebase lane reads it. A hold is the label plus one comment from the
fleet that names a reason and exactly one condition:

- `merge`: a pull request that has to merge. Closing it unmerged does not count.
- `close`: an issue that has to close.
- `reading`: evidence that has to be posted on this pull request. It arrives as
  a receipt, a second comment that names this hold, the head the reading was
  taken on and the comment that holds the evidence.
- `owner`: a step only the repository's owner can take.

The record is bound to one application of the label by the id of its `labeled`
event. A label taken off and put back has a new id, so it cannot inherit an old
record whose condition is already met. Records and receipts count only from the
fleet's own accounts (`fleet_trust.from_fleet`), because anyone can comment on a
public pull request. A label with no record, or with two that disagree, is
reported and stays.

A label that is off is no proof of a release, because GitHub removes a label by
name: a session that lifts one hold can take off a newer one it never read. So
a release first posts a comment that names the application it lifts, and the
merge lane refuses a pull request whose newest application has none
(`unreleased`). No merge can pass between the removal and its check, whether or
not the check succeeds. The releasing session puts such a hold back with its
record, and so does reconcile.

`fleet-claim reconcile` R17 lifts a hold whose condition GitHub shows as met. It
never lifts an owner step: every fleet session shares the owner's login, so no
comment can stand for the owner's word. Whatever cannot be read stays held.

`fleet-merge-hold` is the command. `python3 fleet_merge_hold.py apply` is
reconcile's apply arm: it reads one finding on stdin and re-reads everything
before it writes.
"""
import argparse
import json
import os
import re
import subprocess
import sys
import time
from dataclasses import dataclass
from pathlib import Path
from urllib.parse import quote

sys.path.insert(0, str(Path(__file__).resolve().parent))
import fleet_branch_match  # noqa: E402
import fleet_github  # noqa: E402
import fleet_label_guard  # noqa: E402
import fleet_public_text  # noqa: E402
import fleet_trust  # noqa: E402
from fleet_gate_reader import Unreadable, gh_api, gh_api_list  # noqa: E402
from fleet_merge_class import MERGE_HOLD_LABEL as LABEL  # noqa: E402

PROG = "fleet-merge-hold"
VERSION = 1
MERGE, CLOSE, READING, OWNER = "merge", "close", "reading", "owner"
ITEM_KINDS = (MERGE, CLOSE)
ACTIVE, BARE, AMBIGUOUS = "active", "bare", "ambiguous"
MET, WAITING, BROKEN = "met", "waiting", "broken"
# The two finding types reconcile hands to `apply`.
LIFT, RESTORE = "lift_merge_hold", "restore_merge_hold"
GH_TIMEOUT = 60
# A pull request's whole history: the hold on a long-lived one can be far back.
MAX_PAGES = 30
# The event list can lag the label it describes.
POLLS = 5

_RECORD_RE = re.compile(r"<!-- fleet-merge-hold (\{.*\}) -->")
_RECEIPT_RE = re.compile(r"<!-- fleet-merge-hold-reading (\{.*\}) -->")
_RELEASE_RE = re.compile(r"<!-- fleet-merge-hold-release (\{.*\}) -->")
_REF_RE = re.compile(r"(?:(?P<repo>[A-Za-z0-9][\w.-]*(?:/[A-Za-z0-9][\w.-]*)?)?#)?(?P<n>[1-9]\d*)")
_SLUG_RE = re.compile(r"[A-Za-z0-9][\w.-]*/[A-Za-z0-9][\w.-]*")
_EVIDENCE_RE = re.compile(r"(?:.*#issuecomment-)?(\d+)")


class Refused(Exception):
    """The command wrote nothing, or left the hold as it was."""


@dataclass(frozen=True)
class Hold:
    state: str           # ACTIVE | BARE | AMBIGUOUS
    event: int           # the `labeled` event the label stands on
    since: str           # when GitHub recorded it
    record: dict | None = None
    comment: int | None = None


def _marker(pattern, row):
    """The JSON a fleet comment opens with, or None. A comment that quotes a
    marker further down is not one."""
    if not fleet_trust.from_fleet(row):
        return None
    match = pattern.match(str(row.get("body") or ""))
    if not match:
        return None
    try:
        found = json.loads(match.group(1))
    except ValueError:
        return None
    return found if isinstance(found, dict) else None


def _text(value):
    return isinstance(value, str) and bool(value.strip())


def parse_record(row):
    """The hold record in a REST comment row, or None."""
    found = _marker(_RECORD_RE, row)
    if (not found or found.get("v") != VERSION or not isinstance(found.get("event"), int)
            or not _text(found.get("reason"))):
        return None
    if found.get("kind") in ITEM_KINDS:
        valid = (isinstance(found.get("number"), int) and _text(found.get("repo"))
                 and _SLUG_RE.fullmatch(found["repo"]))
    else:
        valid = found.get("kind") in (READING, OWNER) and _text(found.get("what"))
    return found if valid else None


def _terms(record):
    """What makes two records the same hold."""
    return tuple(record.get(key) for key in ("kind", "repo", "number", "what", "reason"))


def label_events(events):
    """The label's own events, oldest first."""
    return sorted((e for e in events if isinstance(e, dict)
                   and e.get("event") in ("labeled", "unlabeled")
                   and (e.get("label") or {}).get("name") == LABEL), key=lambda e: e["id"])


def hold_of(event, since, comments):
    """The Hold of one application of the label, from the records bound to it."""
    found = [(row.get("id"), record) for row in comments
             if (record := parse_record(row)) and record["event"] == event]
    state = AMBIGUOUS if len({_terms(r) for _, r in found}) > 1 else ACTIVE if found else BARE
    comment, record = found[0] if state == ACTIVE else (None, None)
    return Hold(state, event, since, record, comment)


def read_hold(events, comments):
    """The Hold a labelled pull request carries. Raises Unreadable when the
    events do not show the label yet."""
    rows = label_events(events)
    if not rows or rows[-1]["event"] != "labeled":
        raise Unreadable(f"the label history does not show {LABEL} yet")
    return hold_of(rows[-1]["id"], rows[-1].get("created_at") or "", comments)


def unreleased(repo, number):
    """The newest Hold of a pull request whose label is off, when no release
    names it, or None. A record also proves an application, because the event
    list can lag behind it."""
    applied = {e["id"]: e.get("created_at") or "" for e in label_events(events_of(repo, number))
               if e["event"] == "labeled"}
    if not applied:
        return None
    comments = comments_of(repo, number)
    newest = max([*applied, *(r["event"] for row in comments if (r := parse_record(row)))])
    released = [r["event"] for row in comments if (r := _marker(_RELEASE_RE, row))
                and isinstance(r.get("event"), int)]
    if max(released, default=0) >= newest:
        return None
    return hold_of(newest, applied.get(newest, ""), comments)


def waits_for(record, repo):
    """What a hold on a pull request of `repo` waits for, in a few words."""
    if record["kind"] in ITEM_KINDS:
        where = "" if record["repo"].lower() == repo.lower() else record["repo"]
        return (f"{where}#{record['number']} to "
                f"{'merge' if record['kind'] == MERGE else 'close'}")
    return f"{'a posted reading' if record['kind'] == READING else 'the owner'}: {record['what']}"


def labels_of(item):
    return {label.get("name") for label in item.get("labels") or ()}


def read_pull(repo, number):
    pull = gh_api(f"repos/{repo}/pulls/{number}")
    if not isinstance(pull, dict) or not (pull.get("head") or {}).get("sha"):
        raise Unreadable(f"{repo}#{number} is not a readable pull request")
    return pull


def read_item(repo, number):
    """The issue-route row of an issue or pull request. One GitHub answered
    from another number or repository was transferred, and says nothing about
    the item that was named."""
    item = gh_api(f"repos/{repo}/issues/{number}")
    home = str((item or {}).get("repository_url") or f"/{repo}").lower()
    if not item or item.get("number") != number or not home.endswith(f"/{repo}".lower()):
        raise Unreadable(f"{repo}#{number} could not be read")
    return item


def item_state(record, item):
    """`(state, why)` of a merge or close condition, from its issue row."""
    pull, closed = item.get("pull_request"), item.get("state") == "closed"
    name = f"#{record['number']}"
    if record["kind"] == MERGE:
        if pull is None:
            return BROKEN, f"{name} is an issue, not a pull request"
        if pull.get("merged_at"):
            return MET, f"{name} merged"
        return (BROKEN, f"{name} closed without merging") if closed else (WAITING,
                                                                          f"{name} is open")
    if pull is not None:
        return BROKEN, f"{name} is a pull request, not an issue"
    return (MET, f"{name} closed") if closed else (WAITING, f"{name} is open")


def is_evidence(row):
    """Whether a comment can hold a reading: the fleet wrote it, and it is not
    one of this tool's own."""
    return (fleet_trust.from_fleet(row) and _text(row.get("body"))
            and not any(marker.match(row["body"])
                        for marker in (_RECORD_RE, _RECEIPT_RE, _RELEASE_RE)))


def reading_state(hold, head, comments):
    """`(state, why)` of a reading condition."""
    evidence = {row.get("id") for row in comments if is_evidence(row)}
    receipts = [r for row in comments if (r := _marker(_RECEIPT_RE, row))
                and r.get("hold") == hold.event]
    if any(r.get("head") == head and r.get("evidence") in evidence for r in receipts):
        return MET, "its reading is posted for the current head"
    if any(r.get("head") == head for r in receipts):
        return WAITING, "its receipt names evidence that is not on the pull request"
    return WAITING, ("its reading is for an older head" if receipts else "no reading is posted")


def condition(hold, head, comments):
    """`(state, why)` for an active hold, read live."""
    kind = hold.record["kind"]
    if kind in ITEM_KINDS:
        return item_state(hold.record, read_item(hold.record["repo"], hold.record["number"]))
    if kind == READING:
        return reading_state(hold, head, comments)
    return WAITING, "only the owner releases it"


def comments_of(repo, number):
    return gh_api_list(f"repos/{repo}/issues/{number}/comments", max_pages=MAX_PAGES)


def events_of(repo, number):
    return gh_api_list(f"repos/{repo}/issues/{number}/events", max_pages=MAX_PAGES)


def fetch_hold(repo, number):
    """`(Hold, comments)` of a pull request known to carry the label."""
    comments = comments_of(repo, number)
    return read_hold(events_of(repo, number), comments), comments


def assess(repo, number):
    """`(hold, state, why)` read live. `hold` is None when the pull request is
    not open with the label on it."""
    pull = read_pull(repo, number)
    if pull.get("state") != "open" or LABEL not in labels_of(pull):
        return None, None, "it is not an open pull request with a merge hold"
    hold, comments = fetch_hold(repo, number)
    if hold.state == BARE:
        return hold, BROKEN, (f"{LABEL} has no record of what it waits for; set it with "
                              f"`{PROG} set`, or take it off")
    if hold.state == AMBIGUOUS:
        return hold, BROKEN, f"two records disagree about what {LABEL} waits for"
    return hold, *condition(hold, pull["head"]["sha"], comments)


# --- writes --------------------------------------------------------------------


def _write(args, action):
    try:
        done = fleet_github.run(args, capture_output=True, text=True, timeout=GH_TIMEOUT)
    except (OSError, subprocess.SubprocessError) as exc:
        raise Refused(f"{action} failed: {exc}") from exc
    if done.returncode != 0 and "HTTP 404" not in done.stderr:
        raise Refused(f"{action} failed: {' '.join(done.stderr.split())}")
    return done.returncode == 0


def _add_label(repo, number):
    if not _write(["api", "-X", "POST", f"repos/{repo}/issues/{number}/labels",
                   "-f", f"labels[]={LABEL}"], f"adding {LABEL}"):
        raise Refused(f"adding {LABEL} failed: {repo}#{number} was not found")


def restore(repo, number):
    """Put back a hold that is off without a release, with its record, and
    return what was done, or None when there is none."""
    pull = read_pull(repo, number)
    if pull.get("state") != "open" or LABEL in labels_of(pull):
        return None
    lost = unreleased(repo, number)
    if lost is None:
        return None
    _add_label(repo, number)
    if lost.record is None:
        return "put back a hold that was taken off without a release; it has no record"
    applied = _settle(repo, number, lambda hold: True)
    _post(repo, number, record_body({**lost.record, "event": applied.event}, repo))
    return ("put back a hold that was taken off without a release: it waits for "
            f"{waits_for(lost.record, repo)}")


def remove(repo, number, hold, why):
    """Release `hold` and return what happened. The release is on record before
    the label goes, and a newer hold the removal took with it is put back."""
    _post(repo, number, release_body(hold.event, why))
    removed = _write(["api", "-X", "DELETE",
                      f"repos/{repo}/issues/{number}/labels/{quote(LABEL, safe='')}"],
                     f"removing {LABEL}")
    try:
        newer = restore(repo, number)
    except (Refused, Unreadable) as exc:
        return (f"removed; a newer hold could not be ruled out ({exc}), and the lane checks "
                "again before it merges")
    return "; ".join(filter(None, ["removed" if removed else "it was already off", newer]))


def lift(repo, number, event=None):
    """Lift a hold whose condition is met now; returns the line to print."""
    hold, state, why = assess(repo, number)
    name = f"{repo} PR#{number}"
    if hold is None:
        raise Refused(f"{name}: {why}")
    if event is not None and hold.event != event:
        raise Refused(f"{name}: a newer hold was set since the read")
    if state != MET:
        raise Refused(f"{name} stays held: {why}")
    return f"lifted the merge hold on {name} ({why}): {remove(repo, number, hold, why)}"


def _json(value):
    """JSON that cannot end the HTML comment around it."""
    return json.dumps(value, sort_keys=True).replace(">", "\\u003e")


def record_body(record, repo):
    how = {READING: f"`{PROG} reading` posts the receipt, and `fleet-claim reconcile` then "
                    "lifts the hold.",
           OWNER: f"The owner lifts it with `{PROG} release <PR> --owner-done`.",
           }.get(record["kind"], "`fleet-claim reconcile` lifts it when that happens.")
    return "\n".join([
        f"<!-- fleet-merge-hold {_json(record)} -->",
        "**Merge hold.** Review and fixes go on as usual; the auto-merge lane waits.", "",
        f"- Waits for: {waits_for(record, repo)}",
        f"- Reason: {record['reason']}", "", how, ""])


def receipt_body(receipt, what):
    return "\n".join([
        f"<!-- fleet-merge-hold-reading {_json(receipt)} -->",
        f"**Reading posted for the merge hold** ({what}).", "",
        f"Taken on {receipt['head']}; the evidence is comment {receipt['evidence']} on this "
        "pull request.", ""])


def release_body(event, why):
    return "\n".join([
        f"<!-- fleet-merge-hold-release {_json({'v': VERSION, 'event': event})} -->",
        f"**Merge hold released:** {why}.", ""])


def _post(repo, number, body):
    """Post one comment. An identical earlier one counts as posted."""
    check_public(body, repo)
    try:
        done = fleet_github.run(
            fleet_github.comment_args("pr", str(number), "--repo", repo, "--body-file", "-"),
            input=body, once=True, capture_output=True, text=True, timeout=GH_TIMEOUT)
    except (OSError, subprocess.SubprocessError) as exc:
        raise Refused(f"the comment was not posted: {exc}") from exc
    if done.returncode != 0:
        raise Refused(f"the comment was not posted: {' '.join(done.stderr.split())}")


def check_public(body, repo):
    try:
        findings = fleet_public_text.find_public_text(
            body, repo, git_root=os.environ.get("FLEET_ENGINE_ROOT"))
    except (OSError, ValueError) as exc:
        raise Refused(f"its text could not be checked for private names ({exc})") from exc
    if findings:
        raise Refused(
            "its text names something private on a public pull request ("
            + ", ".join(fleet_public_text.format_finding(f) for f in findings)
            + "); hold on --reading with wording that can be published")


def _settle(repo, number, ready):
    """Poll the live hold until `ready(hold)`, or raise Refused."""
    seen = "it could not be read"
    for attempt in range(POLLS):
        if attempt:
            time.sleep(float(os.environ.get("FLEET_MERGE_HOLD_POLL_SECS") or 2))
        try:
            if LABEL not in labels_of(read_pull(repo, number)):
                seen = "the label is not on"
                continue
            hold, _ = fetch_hold(repo, number)
        except Unreadable as exc:
            seen = str(exc)
            continue
        if ready(hold):
            return hold
        seen = f"it reads {hold.state}"
    raise Refused(f"the hold is not confirmed on {repo}#{number}: {seen}")


# --- commands ------------------------------------------------------------------


def parse_ref(text, default_repo):
    match = _REF_RE.fullmatch(text.strip())
    repo = match and match.group("repo")
    slug = (fleet_branch_match.repo_slug(repo) or (repo if "/" in repo else None)
            if repo else default_repo)
    if not match or not slug:
        raise Refused(f"{text!r} is not a pull request or issue number (#N, or owner/repo#N)")
    return slug, int(match.group("n"))


def build_record(args, repo):
    """The record the `set` arguments describe, its item checked live."""
    record = {"v": VERSION, "reason": " ".join(args.reason.split())}
    if os.environ.get(fleet_label_guard.DISPATCH_VAR):
        record["dispatch"] = os.environ[fleet_label_guard.DISPATCH_VAR]
    if not record["reason"]:
        raise Refused("--reason is blank")
    for kind, value in ((READING, args.reading), (OWNER, args.owner_step)):
        if value is not None:
            if not value.strip():
                raise Refused("the condition is blank")
            return {**record, "kind": kind, "what": " ".join(value.split())}
    kind = MERGE if args.after_merge is not None else CLOSE
    slug, number = parse_ref(args.after_merge if kind == MERGE else args.after_close, repo)
    if (slug.lower(), number) == (repo.lower(), args.pr):
        raise Refused("a pull request cannot wait for itself")
    return {**record, "kind": kind, "repo": slug, "number": number}


def cmd_set(args, repo):
    record = build_record(args, repo)
    check_public(record_body(record, repo), repo)
    pull = read_pull(repo, args.pr)
    if pull.get("state") != "open":
        raise Refused(f"{repo}#{args.pr} is not open")
    held = LABEL in labels_of(pull)
    if held:
        hold, _ = fetch_hold(repo, args.pr)
        if hold.state == ACTIVE and _terms(hold.record) == _terms(record):
            return f"already held: waits for {waits_for(record, repo)}"
        if hold.state == ACTIVE:
            raise Refused(f"{repo}#{args.pr} is already held, waiting for "
                          f"{waits_for(hold.record, repo)}")
        if hold.state == AMBIGUOUS or not args.adopt:
            raise Refused(f"{repo}#{args.pr} carries {LABEL} with "
                          + ("two records that disagree" if hold.state == AMBIGUOUS else
                             "no record. If your own `set` stopped half way, run it again "
                             "with --adopt"))
    elif unreleased(repo, args.pr):
        raise Refused(f"an earlier hold on {repo}#{args.pr} was taken off without a release; "
                      "`fleet-claim reconcile --apply` puts it back")
    if record["kind"] in ITEM_KINDS:
        state, why = item_state(record, read_item(record["repo"], record["number"]))
        if state != WAITING:
            raise Refused(f"nothing to wait for: {why}")
    if not held:
        _add_label(repo, args.pr)
    try:
        applied = _settle(repo, args.pr, lambda hold: True)
        _post(repo, args.pr, record_body({**record, "event": applied.event}, repo))
        _settle(repo, args.pr, lambda hold: hold.state == ACTIVE
                and _terms(hold.record) == _terms(record))
    except (Refused, Unreadable) as exc:
        raise Refused(f"{exc}. {LABEL} may be on, and then it blocks the merge without a "
                      f"complete record: `{PROG} show {args.pr}`") from exc
    return f"held: {repo}#{args.pr} waits for {waits_for(record, repo)}"


def cmd_reading(args, repo):
    match = _EVIDENCE_RE.fullmatch(args.evidence.strip())
    if not match:
        raise Refused("--evidence takes the URL or id of a comment on this pull request")
    hold, _, why = assess(repo, args.pr)
    if hold is None or hold.state != ACTIVE:
        raise Refused(f"{repo}#{args.pr}: {why}")
    if hold.record["kind"] != READING:
        raise Refused(f"{repo}#{args.pr} waits for {waits_for(hold.record, repo)}, not a reading")
    head = read_pull(repo, args.pr)["head"]["sha"]
    if len(args.head) < 7 or not head.startswith(args.head.lower()):
        raise Refused(f"the reading is of {args.head}, and the head is {head}")
    evidence = int(match.group(1))
    if not any(row.get("id") == evidence and is_evidence(row)
               for row in comments_of(repo, args.pr)):
        raise Refused(f"comment {evidence} is not a fleet comment on {repo}#{args.pr}")
    _post(repo, args.pr, receipt_body(
        {"v": VERSION, "hold": hold.event, "head": head, "evidence": evidence},
        hold.record["what"]))
    return f"receipt posted on {repo}#{args.pr}; reconcile lifts the hold on its next pass"


def cmd_release(args, repo):
    if not (args.owner_done or args.withdraw):
        return lift(repo, args.pr)
    dispatched = fleet_label_guard.dispatched()
    if args.owner_done and dispatched:
        raise Refused("only the owner releases an owner step, outside a dispatched session")
    hold, _, why = assess(repo, args.pr)
    if hold is None:
        raise Refused(f"{repo}#{args.pr}: {why}")
    record = hold.record or {}
    if args.owner_done and record.get("kind") != OWNER:
        raise Refused(f"{repo}#{args.pr} does not wait for an owner step")
    if args.withdraw and dispatched and (
            record.get("kind") in (None, OWNER)
            or record.get("dispatch") != os.environ.get(fleet_label_guard.DISPATCH_VAR)):
        raise Refused("a dispatched session withdraws only a hold it set itself, and never "
                      "an owner step")
    done = "the owner's step is done" if args.owner_done else "withdrawn"
    return f"{repo}#{args.pr}: {remove(repo, args.pr, hold, done)}"


def cmd_show(args, repo):
    hold, state, why = assess(repo, args.pr)
    if hold is None or hold.record is None:
        return f"{repo}#{args.pr}: {why}"
    return (f"{repo}#{args.pr}: held since {hold.since}, waits for "
            f"{waits_for(hold.record, repo)} ({state}: {why}). Reason: {hold.record['reason']}")


class Once(argparse.Action):
    """An option that is refused when it is given twice. argparse keeps the
    last of two values, and the first is then lost without a word."""

    def __call__(self, parser, namespace, values, option_string=None):
        given = vars(namespace).setdefault("given", set())
        if self.dest in given:
            parser.error(f"{option_string} is given more than once")
        given.add(self.dest)
        setattr(namespace, self.dest, values)


def build_parser():
    parser = argparse.ArgumentParser(
        prog=PROG, description="Hold an approved pull request's merge until one named thing "
        "has happened. Review, amend and rebase go on; reconcile lifts the hold.")
    commands = parser.add_subparsers(dest="command", required=True)

    def command(name, run, text):
        sub = commands.add_parser(name, help=text, description=text)
        # The action of every option that takes a value.
        sub.register("action", None, Once)
        sub.add_argument("pr", type=int)
        sub.add_argument("--repo", default="engine", help="engine | game | owner/name")
        sub.set_defaults(run=run)
        return sub

    hold = command("set", cmd_set, "Hold the merge, for one reason and one condition.")
    hold.add_argument("--reason", required=True, help="why the merge waits")
    until = hold.add_mutually_exclusive_group(required=True)
    until.add_argument("--after-merge", metavar="PR", help="until this pull request has merged")
    until.add_argument("--after-close", metavar="ISSUE", help="until this issue has closed")
    until.add_argument("--reading", metavar="WHAT", help="until this reading is posted here")
    until.add_argument("--owner-step", metavar="WHAT", help="until the owner has done this")
    hold.add_argument("--adopt", action="store_true",
                      help="finish a `set` that stopped after it added the label")
    reading = command("reading", cmd_reading, "Post the receipt for an awaited reading.")
    reading.add_argument("--evidence", required=True, metavar="COMMENT",
                         help="URL or id of the comment that holds the reading")
    reading.add_argument("--head", required=True, metavar="SHA",
                         help="the commit the reading was taken on")
    release = command("release", cmd_release, "Lift a hold whose condition is met.")
    how = release.add_mutually_exclusive_group()
    how.add_argument("--owner-done", action="store_true",
                     help="the owner's step is done (owner only)")
    how.add_argument("--withdraw", action="store_true",
                     help="take the hold off although its condition is not met")
    command("show", cmd_show, "Print what a hold waits for and whether it is met.")
    return parser


def main(argv=None):
    args = build_parser().parse_args(argv)
    repo = fleet_branch_match.repo_slug(args.repo) or args.repo
    if not _SLUG_RE.fullmatch(repo):
        print(f"{PROG}: --repo must be engine, game or owner/name", file=sys.stderr)
        return 2
    try:
        print(args.run(args, repo))
    except (Refused, Unreadable) as exc:
        print(f"{PROG}: {exc}", file=sys.stderr)
        return 1
    return 0


def main_apply():
    action = json.load(sys.stdin)["apply"]
    repo, number = action["repo"], action["pr"]
    try:
        if action["type"] == RESTORE:
            print(f"R17 on {repo} PR#{number}: "
                  + (restore(repo, number) or "no hold is missing any more"))
        else:
            print("R17 " + lift(repo, number, action["event"]))
    except (Refused, Unreadable) as exc:
        print(f"R17 wrote less than planned on {repo} PR#{number}: {exc} "
              "(the next pass retries)")
    return 0


if __name__ == "__main__":
    if sys.argv[1:] == ["apply"]:
        sys.exit(main_apply())
    print("usage: fleet_merge_hold.py apply < <finding-json>", file=sys.stderr)
    sys.exit(2)
