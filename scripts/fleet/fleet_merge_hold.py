#!/usr/bin/env python3
"""The merge-only hold: a `fleet:merge-hold-<id>` label and the record it names.

The label keeps an approved pull request from merging and stops nothing else:
`fleet_merge_class.label_block_reason` refuses it, and no review, amend,
conflict or rebase lane reads it. `<id>` is the id of a comment from the fleet
on the same pull request, the record, which gives a reason and exactly one
condition:

- `merge`: a pull request that has to merge. Closing it unmerged does not count.
- `close`: an issue that has to close.
- `reading`: evidence that has to be posted on this pull request. It arrives as
  a receipt, a second comment that names this hold, the head the reading was
  taken on and the comment that holds the evidence.
- `owner`: the owner's `human:baseline-raise` label, the one step only the
  repository's owner can take. It is met when that label is on the pull request,
  which no dispatched session can bring about (`fleet_label_guard.py`). The merge
  is never an owner step: an approval is the merge decision.

Every hold has a label name of its own because GitHub removes a label by name
and by nothing else. A release can therefore take off only the hold it read: a
hold set meanwhile has another name and stays on. A release writes to the labels
of its own pull request and to nothing else.

A hold is its label and the record that label names, however often and whenever
the label went on. A label that was taken off and put back asks for the same
condition again. GitHub says when a label went on only in a list that is read
apart from the labels and can lag behind them, so no rule here depends on it.

The record is posted before the label. A `set` that stops between the two holds
nothing and says so, and a numbered label that is on always has its record.
Records and receipts count only from the fleet's own accounts
(`fleet_trust.from_fleet`), because anyone can comment on a public pull request.
A label with no record (the bare `fleet:merge-hold` a person can pick in the web
page, or a number that is no record here) is reported and stays.

A reading is good for one head, and a push can land between any check and any
write. So its release never leaves the pull request without a label: it first
adds `fleet:merge-hold-<id>.<head>`, and only then removes `fleet:merge-hold-<id>`.
The merge lane admits a head that one of these labels names and refuses every
other, so the hold is back in force by itself when a new head arrives, and that
head needs its own reading. No release removes a label that names a head, not
even one for an older head. So no late, repeated or concurrent release can undo
another, and only a withdrawal takes such a label off an open pull request. What
is left on closed ones, and in the repository's label list, is retired by
`fleet_merge_hold_retire.py`.

A label is never enough to let a head pass, because anyone who can label can
write that name. `passes` is the one rule for that: the receipt for exactly this
head and its evidence are on the pull request. The lane asks `block_reason`
before each merge request, and the digest and this tool use the same rule. The
label's own text only spares the scout a read.

An owner step that the pull request's labels meet holds nothing back either
(`owner_met`): the lane and the digest leave its label out of what they judge
(`met_labels`), so the merge does not wait for reconcile to take the label off.
The record is the proof, as for a reading: a hold label with no record, or with
any other condition, refuses whatever else the pull request carries.

`fleet-claim reconcile` R17 lifts a hold whose condition GitHub shows as met. The
item of a `merge` or `close` hold is read once more as the last call before the
label comes off. An issue that opens again after that read is one that opened
again after the release, which no hold covers. An owner step is met by the
owner's `human:baseline-raise` on the pull request and by no comment: every
fleet session shares the owner's login, so no comment can stand for the owner's
word, and no dispatched session can write that label. The pull request's labels
are read once more before the label comes off. Whatever cannot be read stays
held.

`fleet-merge-hold` is the command. `python3 fleet_merge_hold.py apply` is
reconcile's apply arm: it reads one finding on stdin and re-reads everything
before it writes.
"""
import argparse
import json
import os
import re
import secrets
import subprocess
import sys
import time
from dataclasses import dataclass, replace
from functools import partial
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import fleet_baseline_status  # noqa: E402
import fleet_branch_match  # noqa: E402
import fleet_github  # noqa: E402
import fleet_label_guard  # noqa: E402
import fleet_public_text  # noqa: E402
import fleet_trust  # noqa: E402
from fleet_gate_reader import Unreadable, gh_api, gh_api_list  # noqa: E402
from fleet_merge_class import MERGE_HOLD_HEAD_CHARS, hold_name, holds_naming  # noqa: E402
from fleet_merge_class import MERGE_HOLD_LABEL as LABEL  # noqa: E402

PROG = "fleet-merge-hold"
VERSION = 1
MERGE, CLOSE, READING, OWNER = "merge", "close", "reading", "owner"
ITEM_KINDS = (MERGE, CLOSE)
ACTIVE, BARE = "active", "bare"
# PASSED: a reading's labels already name the current head, so nothing waits.
MET, WAITING, BROKEN, PASSED = "met", "waiting", "broken", "passed"
# The finding type reconcile hands to `apply`.
LIFT = "lift_merge_hold"
GH_TIMEOUT = 60
# All of a pull request's comments: the record on a long-lived one can be far back.
MAX_PAGES = 30
# A read can lag the write before it.
POLLS = 5

_RECORD_RE = re.compile(r"<!-- fleet-merge-hold (\{.*\}) -->")
_RECEIPT_RE = re.compile(r"<!-- fleet-merge-hold-reading (\{.*\}) -->")
_RELEASE_RE = re.compile(r"<!-- fleet-merge-hold-release (\{.*\}) -->")
_REF_RE = re.compile(r"(?:(?P<repo>[A-Za-z0-9][\w.-]*(?:/[A-Za-z0-9][\w.-]*)?)?#)?(?P<n>[1-9]\d*)")
_SLUG_RE = re.compile(r"[A-Za-z0-9][\w.-]*/[A-Za-z0-9][\w.-]*")
_COMMENT_RE = re.compile(r"(?:.*#issuecomment-)?(\d+)")
_SHA_RE = re.compile(r"[0-9a-f]{40}")


class Refused(Exception):
    """The command wrote nothing, or left the hold as it was."""


class Unmet(Refused):
    """The condition is not met at the removal, so the hold stays on."""


@dataclass(frozen=True)
class Hold:
    state: str           # ACTIVE | BARE
    labels: tuple        # every label on the pull request that names its record
    record: dict | None = None
    comment: int | None = None
    since: str = ""      # when its record was posted
    head: str = ""       # the head `assess` judged it on

    @property
    def label(self):
        return self.labels[0]

    def names(self, head):
        """Whether its labels let `head` pass by name; no proof of a reading."""
        return holds_naming(self.labels, head) == set(self.labels)


def is_hold(label):
    return label == LABEL or str(label).startswith(f"{LABEL}-")


def record_id(label):
    """The comment id a hold's label names, or None."""
    name = hold_name(label)
    return name and name[0]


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


def _positive_int(value):
    return type(value) is int and value > 0


def _this_version(found):
    """JSON `true` and `1.0` equal 1 in Python, and are not the version."""
    return _positive_int(found.get("v")) and found["v"] == VERSION


def parse_record(row):
    """The hold record in a REST comment row, or None."""
    found = _marker(_RECORD_RE, row)
    if not found or not _this_version(found) or not _text(found.get("reason")):
        return None
    if found.get("kind") in ITEM_KINDS:
        valid = (_positive_int(found.get("number")) and _text(found.get("repo"))
                 and _SLUG_RE.fullmatch(found["repo"]))
    else:
        valid = found.get("kind") in (READING, OWNER) and _text(found.get("what"))
    return found if valid else None


def parse_receipt(row):
    """The receipt of a reading in a REST comment row, or None."""
    found = _marker(_RECEIPT_RE, row)
    if (not found or not _this_version(found)
            or not all(_positive_int(found.get(key)) for key in ("hold", "evidence"))
            or not _SHA_RE.fullmatch(str(found.get("head")))):
        return None
    return found


def _terms(record):
    """What makes two records the same hold."""
    return tuple(record.get(key) for key in ("kind", "repo", "number", "what", "reason"))


def fetch_holds(repo, number, labels):
    """`(holds, comments)` of a pull request that carries `labels`."""
    names = sorted(filter(is_hold, labels))
    if not names:
        return [], []
    comments = comments_of(repo, number)
    rows = {row.get("id"): row for row in comments}
    holds, by_record = [], {}
    for name in names:
        row = rows.get(record_id(name)) or {}
        record = parse_record(row)
        # Only a reading is released for one head.
        if record is None or (hold_name(name)[1] and record["kind"] != READING):
            holds.append(Hold(BARE, (name,)))
        else:
            by_record.setdefault(row["id"], (row, record, []))[2].append(name)
    for comment, (row, record, own) in by_record.items():
        holds.append(Hold(ACTIVE, tuple(own), record, comment, row.get("created_at") or ""))
    return holds, comments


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
    receipts = [r for row in comments if (r := parse_receipt(row))
                and r["hold"] == hold.comment]
    if any(r["head"] == head and r["evidence"] in evidence for r in receipts):
        return MET, "its reading is posted for the current head"
    if any(r["head"] == head for r in receipts):
        return WAITING, "its receipt names evidence that is not on the pull request"
    return WAITING, ("its reading is for an older head" if receipts else "no reading is posted")


def owner_state(record, labels):
    """`(state, why)` of an owner step, from the pull request's labels. A step
    that names no label the owner adds is met by nothing on the pull request."""
    permit = fleet_baseline_status.OWNER_LABEL
    if not names_baseline_step(record["what"]):
        return WAITING, "only the owner releases it"
    if permit in labels:
        return MET, f"the owner added {permit}"
    return WAITING, f"the owner has not added {permit}"


def condition(hold, head, comments, labels):
    """`(state, why)` for an active hold, read live. `labels` are the pull
    request's own."""
    kind = hold.record["kind"]
    if kind in ITEM_KINDS:
        return item_state(hold.record, read_item(hold.record["repo"], hold.record["number"]))
    if kind == READING:
        return reading_state(hold, head, comments)
    return owner_state(hold.record, labels)


def passes(hold, head, comments):
    """Whether `hold` is a released reading that lets `head` merge."""
    return (hold.state == ACTIVE and hold.names(head)
            and reading_state(hold, head, comments)[0] == MET)


def owner_met(hold, labels):
    """Whether `hold` is an owner step that `labels`, the pull request's own,
    meet."""
    return (hold.state == ACTIVE and hold.record["kind"] == OWNER
            and owner_state(hold.record, labels)[0] == MET)


def admits(hold, head, comments, labels):
    """Whether `hold` lets `head` merge as the pull request stands."""
    return passes(hold, head, comments) or owner_met(hold, labels)


def met_labels(repo, number, labels):
    """The hold labels among `labels` whose owner step the pull request's own
    labels meet, by their records. Nothing is read unless the owner's label and
    a hold are both on."""
    if fleet_baseline_status.OWNER_LABEL not in labels:
        return frozenset()
    holds, _ = fetch_holds(repo, number, labels)
    return frozenset(label for hold in holds if owner_met(hold, labels)
                     for label in hold.labels)


def block_reason(repo, number, labels, head):
    """Why the holds among `labels` keep `head` from merging, or None."""
    holds, comments = fetch_holds(repo, number, labels)
    for hold in holds:
        if not admits(hold, head, comments, labels):
            return f"blocked by label {hold.label}: {judge(hold, head, comments, labels)[1]}"
    return None


def comments_of(repo, number):
    return gh_api_list(f"repos/{repo}/issues/{number}/comments", max_pages=MAX_PAGES)


def judge(hold, head, comments, labels):
    """`(state, why)` for any hold, read live."""
    if hold.state == BARE:
        return BROKEN, (f"{hold.label} has no record of what it waits for; take it off and "
                        f"use `{PROG} set`")
    if passes(hold, head, comments):
        return PASSED, "its reading is posted, and the current head may merge"
    return condition(hold, head, comments, labels)


def assess(repo, number):
    """`[(hold, state, why)]` read live; empty when the pull request is not
    open or carries no hold."""
    pull = read_pull(repo, number)
    if pull.get("state") != "open":
        return []
    head = pull["head"]["sha"]
    labels = labels_of(pull)
    holds, comments = fetch_holds(repo, number, labels)
    return [(replace(hold, head=head), *judge(hold, head, comments, labels)) for hold in holds]


# --- writes --------------------------------------------------------------------


def _write_label(repo, number, label, on, action):
    """One label write; False when GitHub does not know the target. The rules on
    who may release what are checked before this is called."""
    try:
        done = fleet_github.write_hold_label(repo, number, label, on, capture_output=True,
                                             text=True, timeout=GH_TIMEOUT)
    except (OSError, subprocess.SubprocessError) as exc:
        raise Refused(f"{action} failed: {exc}") from exc
    if done.returncode != 0 and "HTTP 404" not in done.stderr:
        raise Refused(f"{action} failed: {' '.join(done.stderr.split())}")
    return done.returncode == 0


def _remove_label(repo, number, label):
    """Take one label off this pull request; whether it was on. The label stays
    in the repository's label list: deleting it there takes it off every item
    that carries it."""
    return _write_label(repo, number, label, False, f"removing {label}")


def _add_label(repo, number, label):
    """Put a label on and see it there; the hold labels then on."""
    if not _write_label(repo, number, label, True, f"adding {label}"):
        raise Refused(f"{repo}#{number} was not found")
    return _confirm(repo, number, label)


def _still_met(repo, number, hold):
    """Read what `hold` on `repo`#`number` waits for again; Unmet unless its
    condition is met."""
    record = hold.record
    try:
        if record["kind"] == OWNER:
            state, why = owner_state(record, labels_of(read_pull(repo, number)))
        else:
            state, why = item_state(record, read_item(record["repo"], record["number"]))
    except Unreadable as exc:
        raise Unmet(str(exc)) from exc
    if state != MET:
        raise Unmet(why)


def remove(repo, number, hold, why, check=None):
    """Release `hold`, and only it. Returns what happened. `check` is the last
    call before each removal and raises to keep the label on. The comment follows
    the removal, so none says that a hold is off while it is on."""
    was_on = False
    for label in hold.labels:
        if check:
            check(hold)
        was_on |= _remove_label(repo, number, label)
    return _announce(repo, number, hold, why, "removed") if was_on else "it was already off"


def _announce(repo, number, hold, why, done):
    """Post that `hold` is released; `done`, with what went wrong if it did."""
    try:
        _post(repo, number, release_body(hold.label, why), once=True)
    except Refused as exc:
        return f"{done}, but {exc}"
    return done


def remove_met(repo, number, hold, why):
    """Release a hold because its condition is met. An issue can open again and
    the owner's label can come off after any earlier read, so either is read once
    more right before the removal. A
    reading releases only the head it was judged on, and the lane reads its proof
    again: see the module docstring for why the new label goes on first, and why
    the labels that name a head stay."""
    if hold.record["kind"] == READING:
        head = hold.head[:MERGE_HOLD_HEAD_CHARS]
        _add_label(repo, number, f"{LABEL}-{hold.comment}.{head}")
        for label in hold.labels:
            if not hold_name(label)[1]:
                _remove_label(repo, number, label)
        return _announce(repo, number, hold, f"{why} ({head}); a new head needs its own",
                         f"the head {head} may merge")
    return remove(repo, number, hold, why, check=partial(_still_met, repo, number))


def lift(repo, number, label):
    """Lift the hold `label` if its condition is met now; returns the line to
    print."""
    name = f"{repo} PR#{number}"
    for hold, state, why in assess(repo, number):
        if label in hold.labels:
            if state != MET:
                raise Refused(f"{name} stays held: {why}")
            try:
                done = remove_met(repo, number, hold, why)
            except Unmet as exc:
                raise Refused(f"{name} stays held: {exc}") from exc
            return f"lifted the merge hold on {name} ({why}): {done}"
    raise Refused(f"{name} does not carry {label} any more")


def _json(value):
    """JSON that cannot end the HTML comment around it."""
    return json.dumps(value, sort_keys=True).replace(">", "\\u003e")


def record_body(record, repo):
    how = {READING: f"`{PROG} reading` posts the receipt, and `fleet-claim reconcile` then "
                    "lifts the hold.",
           OWNER: f"`fleet-claim reconcile` lifts it once the owner has added "
                  f"`{fleet_baseline_status.OWNER_LABEL}` to this pull request.",
           }.get(record["kind"], "`fleet-claim reconcile` lifts it when that happens.")
    return "\n".join([
        f"<!-- fleet-merge-hold {_json(record)} -->",
        "**Merge hold.** Review and fixes go on as usual; the auto-merge lane waits.", "",
        f"- Waits for: {waits_for(record, repo)}",
        f"- Reason: {record['reason']}", "",
        f"In force while the `{LABEL}-` label with this comment's id is on. {how}", ""])


def receipt_body(receipt, what):
    return "\n".join([
        f"<!-- fleet-merge-hold-reading {_json(receipt)} -->",
        f"**Reading posted for the merge hold** ({what}).", "",
        f"Taken on {receipt['head']}; the evidence is comment {receipt['evidence']} on this "
        "pull request.", ""])


def release_body(label, why):
    return "\n".join([
        f"<!-- fleet-merge-hold-release {_json({'v': VERSION, 'hold': label})} -->",
        f"**Merge hold released:** {why}.", ""])


def _post(repo, number, body, once=False):
    """Post one comment and return what `gh` printed, its URL. With `once` an
    identical earlier comment counts as posted."""
    check_public(body, repo)
    try:
        done = fleet_github.run(
            fleet_github.comment_args("pr", str(number), "--repo", repo, "--body-file", "-"),
            input=body, once=once, capture_output=True, text=True, timeout=GH_TIMEOUT)
    except (OSError, subprocess.SubprocessError) as exc:
        raise Refused(f"the comment was not posted: {exc}") from exc
    if done.returncode != 0:
        raise Refused(f"the comment was not posted: {' '.join(done.stderr.split())}")
    return done.stdout.strip()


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


def _confirm(repo, number, label):
    """Poll until the pull request shows `label`; its hold labels, or Refused."""
    seen = "the label is not on"
    for attempt in range(POLLS):
        if attempt:
            time.sleep(float(os.environ.get("FLEET_MERGE_HOLD_POLL_SECS") or 2))
        try:
            labels = labels_of(read_pull(repo, number))
        except Unreadable as exc:
            seen = str(exc)
            continue
        if label in labels:
            return sorted(filter(is_hold, labels))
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


# The one owner step `set` writes. A record from before this was the rule can
# say more around the label, which `names_baseline_step` still reads.
OWNER_STEP = f"apply {fleet_baseline_status.OWNER_LABEL}"
_BASELINE_STEP_RE = re.compile(
    rf"(?<![\w:-]){re.escape(fleet_baseline_status.OWNER_LABEL)}(?![\w:-])")


def names_baseline_step(what):
    """Whether a recorded owner step's text names the owner's baseline label."""
    return bool(_BASELINE_STEP_RE.search(what))


_ACTOR = r"(?:(?:repo|repository|project) )?(?:owner|human)(?! authored\b)"
_ACTION = (r"(?:review(?:s|ed|ing)?|approv(?:al|e[ds]?|ing)|look(?:s|ed|ing)?|"
           r"sign(?:s|ed|ing)? ?off|merg(?:e[ds]?|ing)(?! checks?\b))")
_OWNER_REQUEST = re.compile(
    rf"\b{_ACTOR} (?:\w+ ){{0,3}}?{_ACTION}\b|"
    rf"\b{_ACTION} (?:\w+ ){{0,6}}?(?:by|from) (?:\w+ ){{0,2}}?{_ACTOR}\b|"
    rf"\b{_ACTION} (?:of |on )?(?:the |a )?{_ACTOR}\b")
_MERGE_DECISION = re.compile(
    r"\b(?:merge decision|(?:whether|when) to merge|(?:decide[sd]?|decision|deciding) (?:on )?"
    r"(?:(?:whether|when|if) (?:\w+ ){0,3}?)?(?:to |the )?merg(?:e[sd]?|ing))\b")


def requests_merge_decision(what):
    """Match requests in either order, even after a genuine evidence clause."""
    text = re.sub(r"\bhuman:re-review\b", " ", what.casefold())
    words = " ".join(re.findall(r"[^\W_]+", text))
    return bool(_OWNER_REQUEST.search(words) or _MERGE_DECISION.search(words))


def build_record(args, repo):
    """The record the `set` arguments describe, its item checked live."""
    # The nonce tells this record from an equal one of an earlier hold.
    record = {"v": VERSION, "nonce": secrets.token_hex(4),
              "reason": " ".join(args.reason.split())}
    if os.environ.get(fleet_label_guard.DISPATCH_VAR):
        record["dispatch"] = os.environ[fleet_label_guard.DISPATCH_VAR]
    if not record["reason"]:
        raise Refused("--reason is blank")
    for kind, value in ((READING, args.reading), (OWNER, args.owner_step)):
        if value is not None:
            what = " ".join(value.split())
            if not what:
                raise Refused("the condition is blank")
            if kind == READING and requests_merge_decision(what):
                raise Refused(
                    "An approval is the merge decision. Name a measurement or record in "
                    "--reading, approve with no hold or send the change back.")
            if kind == OWNER and what != OWNER_STEP:
                raise Refused(
                    f'the one owner step is "{OWNER_STEP}", the label only the owner adds; say '
                    "why in --reason. The merge is not an owner step: an approval is the merge "
                    "decision, so approve with no hold or send the change back")
            return {**record, "kind": kind, "what": what}
    kind = MERGE if args.after_merge is not None else CLOSE
    slug, number = parse_ref(args.after_merge if kind == MERGE else args.after_close, repo)
    if (slug.lower(), number) == (repo.lower(), args.pr):
        raise Refused("a pull request cannot wait for itself")
    return {**record, "kind": kind, "repo": slug, "number": number}


def cmd_set(args, repo):
    record = build_record(args, repo)
    body = record_body(record, repo)
    check_public(body, repo)
    pull = read_pull(repo, args.pr)
    if pull.get("state") != "open":
        raise Refused(f"{repo}#{args.pr} is not open")
    passed = set()
    holds, comments = fetch_holds(repo, args.pr, labels_of(pull))
    for hold in holds:
        if passes(hold, pull["head"]["sha"], comments):
            passed.add(hold.comment)
            continue
        if hold.state != ACTIVE:
            raise Refused(f"{repo}#{args.pr} carries {hold.label}, which is {hold.state}; "
                          f"`{PROG} release {args.pr} --withdraw` takes it off")
        if _terms(hold.record) == _terms(record):
            return f"already held: waits for {waits_for(record, repo)}"
        raise Refused(f"{repo}#{args.pr} is already held, waiting for "
                      f"{waits_for(hold.record, repo)}")
    if record["kind"] in ITEM_KINDS:
        state, why = item_state(record, read_item(record["repo"], record["number"]))
        if state != WAITING:
            raise Refused(f"nothing to wait for: {why}")
    posted = _COMMENT_RE.fullmatch(_post(repo, args.pr, body))
    if not posted:
        raise Refused("the merge is not held: the id of its record is unknown; run it again")
    label = f"{LABEL}-{posted.group(1)}"
    try:
        held = _add_label(repo, args.pr, label)
    except Refused as exc:
        raise Refused(f"the merge may not be held: {exc}. Run it again, or read "
                      f"`{PROG} show {args.pr}`") from exc
    # Of two sessions that set a hold at once the older record stands. When
    # neither sees the other's label, both holds do. A hold that had let this
    # head pass was no reason to refuse, and is none here.
    if any(0 < (record_id(other) or 0) < record_id(label) and record_id(other) not in passed
           for other in held):
        _remove_label(repo, args.pr, label)
        raise Refused(f"another session held {repo}#{args.pr} at the same time; "
                      f"`{PROG} show {args.pr}`")
    return f"held: {repo}#{args.pr} waits for {waits_for(record, repo)}"


def cmd_reading(args, repo):
    match = _COMMENT_RE.fullmatch(args.evidence.strip())
    if not match:
        raise Refused("--evidence takes the URL or id of a comment on this pull request")
    found = require_held(args, repo)
    waiting = [hold for hold, state, _ in found
               if hold.state == ACTIVE and hold.record["kind"] == READING and state != PASSED]
    if not waiting:
        raise Refused(f"{repo}#{args.pr} does not wait for a reading: {reasons(found)}")
    if len(waiting) > 1:
        raise Refused(ambiguous(repo, args.pr, waiting))
    hold, = waiting
    head = read_pull(repo, args.pr)["head"]["sha"]
    if len(args.head) < 7 or not head.startswith(args.head.lower()):
        raise Refused(f"the reading is of {args.head}, and the head is {head}")
    evidence = int(match.group(1))
    if not any(row.get("id") == evidence and is_evidence(row)
               for row in comments_of(repo, args.pr)):
        raise Refused(f"comment {evidence} is not a fleet comment on {repo}#{args.pr}")
    _post(repo, args.pr, receipt_body(
        {"v": VERSION, "hold": hold.comment, "head": head, "evidence": evidence},
        hold.record["what"]), once=True)
    return f"receipt posted on {repo}#{args.pr}; reconcile lifts the hold on its next pass"


def require_held(args, repo):
    """`assess`, or of it the one hold that --hold names."""
    found = assess(repo, args.pr)
    if not found:
        raise Refused(f"{repo}#{args.pr} is not an open pull request with a merge hold")
    if args.hold is not None:
        match = _COMMENT_RE.fullmatch(args.hold.strip())
        label = f"{LABEL}-{match.group(1)}" if match else args.hold.strip()
        found = [row for row in found if label in row[0].labels
                 or (match and row[0].comment == int(match.group(1)))]
        if not found:
            raise Refused(f"{repo}#{args.pr} does not carry {label}")
    return found


def reasons(found):
    return "; ".join(why for _, _, why in found)


def ambiguous(repo, number, holds):
    return (f"{repo}#{number} has {len(holds)} such holds; name one with --hold: "
            + "; ".join(f"{hold.comment or hold.label} waits for "
                        f"{waits_for(hold.record, repo) if hold.record else 'nothing'}"
                        for hold in holds))


def cmd_release(args, repo):
    """Release what the options cover; the other holds stay. Without an option
    that is every hold whose condition is met. The two that release on a
    person's word cover one hold, named by --hold when there is a choice."""
    dispatched = fleet_label_guard.dispatched()
    if args.owner_done and dispatched:
        raise Refused("only the owner releases an owner step, outside a dispatched session")
    found = require_held(args, repo)
    # A hold that lets the current head pass is in nobody's way. It is withdrawn
    # when it is named, or when it is the only one.
    waiting = [row for row in found if row[1] != PASSED]
    if waiting and args.hold is None:
        found = waiting

    def kind(hold):
        return (hold.record or {}).get("kind")

    def covered(hold, state):
        if args.owner_done:
            return kind(hold) == OWNER
        if not args.withdraw:
            return state == MET
        return not dispatched or (
            kind(hold) not in (None, OWNER) and hold.record.get("dispatch")
            == os.environ.get(fleet_label_guard.DISPATCH_VAR))

    chosen = [row for row in found if covered(*row[:2])]
    if not chosen:
        raise Refused(f"{repo}#{args.pr} " + (
            "does not wait for an owner step" if args.owner_done else
            "stays held: a dispatched session withdraws only a hold it set itself, and never an "
            "owner step" if args.withdraw else
            f"{'stays' if waiting else 'is not'} held: {reasons(found)}"))
    by_word = "the owner's step is done" if args.owner_done else args.withdraw and "withdrawn"
    if by_word and len(chosen) > 1:
        raise Refused(ambiguous(repo, args.pr, [hold for hold, _, _ in chosen]))
    lines, stays = [], []
    for hold, _, why in chosen:
        try:
            done = (remove(repo, args.pr, hold, by_word) if by_word
                    else remove_met(repo, args.pr, hold, why))
        except Unmet as exc:
            stays.append(str(exc))
            continue
        lines.append(f"{by_word or why}: {done}")
    stays += [row[2] for row in waiting if row not in chosen]
    if not lines:
        raise Refused(f"{repo}#{args.pr} stays held: {'; '.join(stays)}")
    if stays:
        lines.append(f"still held: {'; '.join(stays)}")
    return f"{repo}#{args.pr}: {'; '.join(lines)}"


def cmd_show(args, repo):
    found = assess(repo, args.pr)
    if not found:
        return f"{repo}#{args.pr} is not an open pull request with a merge hold"
    return "\n".join(
        f"{repo}#{args.pr}: {why}" if hold.record is None else
        f"{repo}#{args.pr}: hold {hold.comment}, since {hold.since}, waits for "
        f"{waits_for(hold.record, repo)} ({state}: {why}). Reason: {hold.record['reason']}"
        for hold, state, why in found)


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
    until.add_argument("--reading", metavar="WHAT",
                       help="a measurement or record posted for this head, never an owner review "
                            "or merge decision")
    until.add_argument("--owner-step", metavar="WHAT",
                       help=f'until the owner has done it; WHAT is "{OWNER_STEP}"')
    reading = command("reading", cmd_reading, "Post the receipt for an awaited reading.")
    reading.add_argument("--evidence", required=True, metavar="COMMENT",
                         help="URL or id of the comment that holds the reading")
    reading.add_argument("--head", required=True, metavar="SHA",
                         help="the commit the reading was taken on")
    names = {"metavar": "ID", "help": "only the hold with this record: its comment id or URL, or "
             "its label's name"}
    reading.add_argument("--hold", **names)
    release = command("release", cmd_release, "Lift a hold whose condition is met.")
    how = release.add_mutually_exclusive_group()
    how.add_argument("--owner-done", action="store_true",
                     help="the owner's step is done (owner only)")
    how.add_argument("--withdraw", action="store_true",
                     help="take the hold off although its condition is not met")
    release.add_argument("--hold", **names)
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
        print("R17 " + lift(repo, number, action["label"]))
    except (Refused, Unreadable) as exc:
        print(f"R17 wrote less than planned on {repo} PR#{number}: {exc} "
              "(the next pass retries)")
    return 0


if __name__ == "__main__":
    if sys.argv[1:] == ["apply"]:
        sys.exit(main_apply())
    print("usage: fleet_merge_hold.py apply < <finding-json>", file=sys.stderr)
    sys.exit(2)
