"""fleet_review_transaction.py — one review, one verdict edge, published last.

A fleet review is written as a PENDING review whose first body line is a
journal, the verdict edge is applied and proved against the PR's label events,
and only then is the review submitted. A pane that dies anywhere in between
leaves either nothing public, or a pending review whose journal says whether
its edge landed. `fleet-review-verdict --submit` and `--replay` drive this
module; fleet_review_replay.py owns the journal's grammar.

The journal names the dispatch, the pinned head, the edge, the labels the edge
can touch as they stood, and a cursor: the newest of those labels' events and
how many came up to it. Everything after the cursor is the suffix. The edge is
proved when the suffix is exactly the events that edge makes from those labels
and the labels are its result:

  PRISTINE   no event since the cursor, labels as recorded
  PARTIAL    some of the edge's events and no other
  UNSETTLED  the events and the labels disagree (a read behind a write)
  PROVEN     exactly the edge's events, and its labels
  DIVERGED   any other event, a cursor the list no longer carries in place, or
             recorded labels that the events show never stood at the cursor

Events are compared by identity and position, never by time or by the label
set alone: a newer decision that restores the same labels still diverges.

Every read of the labels or events also reads the head. A head that moves
before publication ends the submission: its own edge comes back off (`retract`)
and the draft is withdrawn, so no verdict stands on a commit nobody reviewed.
auto-rereview cannot do this. It acts only on an approval already in place at
the push, and a push can land between the last head read and the edge. A pane
that dies inside that window leaves its edge standing: the draft is stale, so
no replay adopts it, and fleet-automerge refuses the head for want of a review.

Recovery of a verdict edge writes no label. It submits a proved journal, and
deletes one whose edge is unproved or has been followed by another verdict
event. A submitted journaled review is final; nothing replays it.

A budget park (`replay.ROUTES`) is never taken back, because the events cannot
tell its labels from a person's. Once it has landed its findings are published,
on whatever head and beside whatever label came later. Before that the draft is
withdrawn and no label is written. Its edge is `add_first` in the state machine,
so one that has not landed has removed nothing. So an interrupted park always ends as if the
submission had finished before the later edit or push, or had never started.

GitHub shows a pending review only to its author. Reviews are written under
the panes' login while the daemons run as the App, so every read here uses the
user identity.

CLI:
  submit  --repo S --pr N --head OID --edge E --body-file F --dispatch D
          --agent A --host H --transition-bin PATH [--dry-run]
  rule --repo S --pr N --choice bound|replace|split --body-file F --transition-bin PATH
  recover --repo S --pr N --agent A --host H --transition-bin PATH
  state   --repo S --pr N --dispatch D    `none`, `pending` or `landed <edge>`
  pending --repo S --pr N                 the replayable journal's summary, or null

Exit: 0 done; 1 a GitHub call failed or its effect could not be confirmed (run
the same command again, it resumes); 2 bad input; 3 (recover) no journal to
recover; 6 the head moved, and `submit` left no edge of its own; 7 another
pending review stands on the PR.
"""
import argparse
import json
import os
import re
import shutil
import subprocess
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.realpath(__file__)))
import fleet_github  # noqa: E402
import fleet_review_replay as replay  # noqa: E402
from fleet_github_identity import user_environment  # noqa: E402

PROG = "fleet-review-verdict"
GH_TIMEOUT = 60
SETTLE_READS = 5

OK, FAILED, USAGE, NO_JOURNAL, HEAD_MOVED, PENDING_STANDS = 0, 1, 2, 3, 6, 7
PRISTINE, PARTIAL, UNSETTLED, PROVEN, DIVERGED = (
    "pristine", "partial", "unsettled", "proven", "diverged")


class Stop(Exception):
    """End the command with `code` after printing the message."""

    def __init__(self, code, message):
        super().__init__(message)
        self.code = code


def state_machine_path():
    return os.environ.get("FLEET_STATE_MACHINE") or os.path.join(
        os.path.dirname(os.path.realpath(__file__)), "..", "..", "docs", "agents",
        "fleet-state-machine.json")


def edge_labels(edge):
    """(add, remove) label sets of one verdict edge."""
    with open(state_machine_path(), encoding="utf-8") as handle:
        transitions = json.load(handle)["transitions"]
    found = next(t for t in transitions if t["name"] == edge)
    return frozenset(found.get("add") or ()), frozenset(found.get("remove") or ())


def tracked_labels(edge):
    add, remove = edge_labels(edge)
    return add | remove | replay.VERDICT_EVENT_LABELS


def label_events(events, tracked):
    """[(id, event, label)] for the tracked labels in list order, or None when
    an event has no usable identity."""
    out = []
    for event in events:
        name = (event.get("label") or {}).get("name") if isinstance(event, dict) else None
        if not isinstance(event, dict):
            return None
        if event.get("event") not in replay.VERDICT_EVENT_TYPES or name not in tracked:
            continue
        if not isinstance(event.get("id"), int):
            return None
        out.append((event["id"], event["event"], name))
    return out if len({row[0] for row in out}) == len(out) else None


def cursor_of(rows):
    return {"id": rows[-1][0] if rows else 0, "n": len(rows)}


def suffix_after(rows, cursor):
    """The rows after `cursor`, or None when it is not where it was."""
    if not cursor["n"]:
        return rows
    at = cursor["n"] - 1
    return rows[cursor["n"]:] if at < len(rows) and rows[at][0] == cursor["id"] else None


def accounts_for(rows, live):
    """True when the events say exactly the `live` tracked labels are on."""
    return {label for label, event in {row[2]: row[1] for row in rows}.items()
            if event == "labeled"} == live


def classify(journal, events, labels):
    """(state, suffix ids) of `journal` against the live events and labels."""
    add, remove = edge_labels(journal["edge"])
    tracked = tracked_labels(journal["edge"])
    before = frozenset(journal["labels"])
    after = (before - remove) | add
    live = frozenset(labels) & tracked
    rows = label_events(events, tracked)
    suffix = None if rows is None else suffix_after(rows, journal["cursor"])
    if suffix is None:
        return DIVERGED, []
    ids = [row[0] for row in suffix]
    made = [(event, label) for _id, event, label in suffix]
    expected = ({("labeled", label) for label in add - before}
                | {("unlabeled", label) for label in remove & before})
    if len(set(made)) != len(made) or not set(made) <= expected:
        return DIVERGED, ids
    if journal["phase"] == replay.PHASE_EDGE_PROVEN and ids != journal["suffix"]:
        return DIVERGED, ids
    # Events that explain the live labels are not behind them, so a mismatch
    # is the journal's: no later read can settle it.
    mismatch = DIVERGED if accounts_for(rows, live) else UNSETTLED
    if set(made) == expected:
        return (PROVEN if live == after else mismatch), ids
    if not made:
        return (PRISTINE if live == before else mismatch), ids
    return PARTIAL, ids


class PullRequest:
    """One PR's reads and writes, under the user identity. A read that fails
    or does not parse raises Stop(1); nothing here reads a failure as empty."""

    def __init__(self, repo, number, sleep=time.sleep):
        self.repo, self.number, self.sleep = repo, int(number), sleep
        self.env = user_environment()

    def _gh(self, args, payload=None):
        try:
            return fleet_github.run(
                args, env=self.env, capture_output=True, text=True, encoding="utf-8",
                timeout=GH_TIMEOUT, input=None if payload is None else json.dumps(payload))
        except (OSError, ValueError, subprocess.SubprocessError) as exc:
            return subprocess.CompletedProcess(args, 1, "", str(exc))

    def _read(self, what, args, parse):
        proc = self._gh(args)
        if proc.returncode == 0:
            try:
                return parse(proc.stdout)
            except (ValueError, KeyError, TypeError, AttributeError):
                pass
        raise Stop(FAILED, f"could not read {what} of {self.repo}#{self.number}: "
                           f"{proc.stderr.strip() or 'unreadable answer'}")

    def login(self):
        return self._read("the login", ["api", "user"], lambda t: json.loads(t)["login"])

    def head_and_labels(self):
        def parse(text):
            data = json.loads(text)
            return data["head"]["sha"], [label["name"] for label in data["labels"]]
        return self._read("the head and labels",
                          ["api", f"repos/{self.repo}/pulls/{self.number}"], parse)

    def events(self):
        return self._read("the label events", [
            "api", f"repos/{self.repo}/issues/{self.number}/events?per_page=100",
            "--paginate"], replay.load_review_pages)

    def reviews(self):
        return self._read("the reviews", [
            "api", f"repos/{self.repo}/pulls/{self.number}/reviews?per_page=100",
            "--paginate"], replay.load_review_pages)

    def comments(self):
        return self._read("the rulings", [
            "api", f"repos/{self.repo}/issues/{self.number}/comments?per_page=100",
            "--paginate"], replay.load_review_pages)

    def comment(self, body):
        return self._gh(["api", "-X", "POST", f"repos/{self.repo}/issues/{self.number}/comments",
                         "--input", "-"], {"body": body})

    def edit_labels(self, add, remove):
        args = ["pr", "edit", str(self.number), "--repo", self.repo]
        for flag, names in (("--add-label", add), ("--remove-label", remove)):
            for name in sorted(names):
                args += [flag, name]
        return self._gh(args)

    def _write(self, method, path, payload=None):
        args = ["api", "-X", method, f"repos/{self.repo}/pulls/{self.number}/reviews{path}"]
        if payload is not None:
            args += ["--input", "-"]
        return self._gh(args, payload)

    def create_pending(self, head, body):
        return self._write("POST", "", {"commit_id": head, "body": body})

    def update_body(self, review_id, body):
        return self._write("PUT", f"/{review_id}", {"body": body})

    def submit(self, review_id, body):
        return self._write("POST", f"/{review_id}/events", {"event": "COMMENT", "body": body})

    def delete_pending(self, review_id):
        return self._write("DELETE", f"/{review_id}")


def say(text):
    print(f"{PROG}: {text}", file=sys.stderr)


def _author(review):
    return (review.get("user") or {}).get("login") or ""


def own_pending(reviews, login):
    return [rev for rev in reviews
            if str(rev.get("state")).upper() == "PENDING" and _author(rev) == login]


def _find(reviews, review_id):
    return next((rev for rev in reviews if rev.get("id") == review_id), None)


def _is_journal(review, journal):
    return review is not None and replay.parse_journal(review.get("body")) == journal


def labels_on(pull, journal):
    """The live labels, or Stop(6) when the head is not the journal's."""
    head, labels = pull.head_and_labels()
    if head != journal["head"]:
        raise Stop(HEAD_MOVED, f"the head of #{pull.number} moved from {journal['head']} to "
                               f"{head}; the review of the old head was not published")
    return labels


def settle(pull, journal, done):
    """(state, suffix ids), re-reading until `done(state)` or the reads run out."""
    for attempt in range(SETTLE_READS):
        if attempt:
            pull.sleep(2)
        labels = labels_on(pull, journal)
        state, ids = classify(journal, pull.events(), labels)
        if state == DIVERGED or done(state):
            break
    return state, ids


def snapshot(pull, head, edge):
    """(cursor, tracked labels) as they stood together. The two come from
    separate reads, so a label edit between them shows up as events that do not
    account for the labels. A reading that repeats is taken as it is: GitHub
    makes no event when a label is deleted from the repository."""
    tracked, previous = tracked_labels(edge), None
    for attempt in range(SETTLE_READS):
        if attempt:
            pull.sleep(2)
        live = frozenset(labels_on(pull, {"head": head})) & tracked
        rows = label_events(pull.events(), tracked)
        if rows is None:
            raise Stop(FAILED, f"the label events of #{pull.number} carry no usable identity")
        if accounts_for(rows, live) or (rows, live) == previous:
            return cursor_of(rows), sorted(live)
        previous = rows, live
    raise Stop(FAILED, f"the labels of #{pull.number} keep changing; nothing was written")


def cancel(pull, review_id, journal, why):
    """Delete exactly this pending journal. Labels are left as they stand."""
    live = _find(pull.reviews(), review_id)
    if live is not None:
        if str(live.get("state")).upper() != "PENDING" or not _is_journal(live, journal):
            raise Stop(FAILED, f"review {review_id} on #{pull.number} changed while it was "
                               "being withdrawn; left as it is")
        proc = pull.delete_pending(review_id)
        if _find(pull.reviews(), review_id) is not None:
            raise Stop(FAILED, f"could not withdraw pending review {review_id} on "
                               f"#{pull.number}: {proc.stderr.strip()}")
    say(f"withdrew the unpublished review on #{pull.number}: {why}.")


def own_edge_labels(journal, events, labels):
    """(off, back, settled): the labels to remove and to restore so nothing of
    the journal's edge is left. A label another actor has touched since the
    cursor is theirs, and beside one nothing is restored. `settled` is False
    while a label shows a change the event list does not carry yet."""
    add, remove = edge_labels(journal["edge"])
    before, live = frozenset(journal["labels"]), frozenset(labels)
    added, removed = add - before, remove & before
    rows = label_events(events, tracked_labels(journal["edge"]))
    suffix = None if rows is None else suffix_after(rows, journal["cursor"])
    if suffix is None:
        # Nothing says whose the label is. Losing another actor's costs one
        # more review; keeping this one leaves an unreviewed commit approved.
        return added & live, frozenset(), True
    made = {}
    for _id, event, label in suffix:
        made.setdefault(label, []).append(event)
    ours = {**{label: ["labeled", "unlabeled"] for label in added},
            **{label: ["unlabeled", "labeled"] for label in removed}}
    foreign = any(seen != ours.get(label, [])[:len(seen)] for label, seen in made.items())
    off = {label for label in added & live if made.get(label) == ["labeled"]}
    back = {label for label in removed - live if made.get(label) == ["unlabeled"]}
    unread = ((added & live) | (removed - live)) - set(made)
    return off, set() if foreign else back, not unread


def retract(pull, review_id, journal):
    """Take this submission's edge off a PR whose head has moved, then
    withdraw its draft. The draft is deleted last: while it stands, the same
    command finds it and finishes the retraction. One read never settles it,
    because the first can still be behind the edge."""
    for attempt in range(SETTLE_READS):
        if attempt:
            pull.sleep(2)
        _head, labels = pull.head_and_labels()
        off, back, settled = own_edge_labels(journal, pull.events(), labels)
        if off or back:
            pull.edit_labels(back, off)
        elif settled and attempt:
            break
    else:
        raise Stop(FAILED, f"could not take {journal['edge']} back off #{pull.number}, whose "
                           "head moved; run the same command again")
    cancel(pull, review_id, journal, f"the head moved and {journal['edge']} no longer stands")


def advance(pull, review_id, journal, ids, text):
    """Record the proof in the pending body; returns the advanced journal."""
    proven = {**journal, "phase": replay.PHASE_EDGE_PROVEN, "suffix": ids}
    proc = pull.update_body(review_id, replay.render_journal(proven, text))
    if not _is_journal(_find(pull.reviews(), review_id), proven):
        raise Stop(FAILED, f"could not record the proved edge on #{pull.number}: "
                           f"{proc.stderr.strip()}")
    return proven


def post(pull, review_id, journal, text):
    """Submit an edge-proven journal."""
    proc = pull.submit(review_id, replay.render_journal(journal, text))
    live = _find(pull.reviews(), review_id)
    if live is None or str(live.get("state")).upper() == "PENDING":
        raise Stop(FAILED, f"could not publish review {review_id} on #{pull.number}: "
                           f"{proc.stderr.strip()}")
    say(f"published the review on #{pull.number} with {journal['edge']} already in place.")


def publish(pull, review_id, journal, text):
    """Submit an edge-proven journal, or withdraw it when a verdict event has
    landed since the proof. Writes no label."""
    state, _ids = settle(pull, journal, lambda s: s == PROVEN)
    if state != PROVEN:
        cancel(pull, review_id, journal, "a newer verdict event stands")
        return
    post(pull, review_id, journal, text)


def check_body(text, edge, dispatch, agent):
    """Raise Stop(2) unless `text` is this dispatch's review naming `edge`."""
    if replay.JOURNAL_MARK_RE.match(text):
        raise Stop(USAGE, "the review body already starts with a journal line")
    if not replay.is_structured(text):
        raise Stop(USAGE, "the review body needs a **Verdict:** line and a `Reviewed by` footer")
    named, why = replay.verdict_edge(text)
    if named != edge:
        raise Stop(USAGE, f"the review body reads as {named or why}, not {edge}")
    if replay.provenance(text) != {"dispatch": dispatch, "agent": agent}:
        raise Stop(USAGE, "the review body needs this dispatch's own marker: "
                          f"<!-- fleet-review dispatch={dispatch} agent={agent} -->")


RULING = re.compile(r"<!-- fleet-ruling review=(\d+) choice=(bound|replace|split) -->\r?\n")


def rulings(pull):
    actors = replay.review_actors()
    result = {}
    for comment in pull.comments():
        match = RULING.match(comment.get("body") or "")
        if match and _author(comment) in actors:
            result[int(match[1])] = comment["body"].replace("\r\n", "\n").strip()
    return result


def budget_edge(pull, reviews, head, text=None):
    rows = replay.blocking_reviews(reviews)
    heads = {oid for oid, _ in rows} | {head}
    if len(heads) == replay.LAST_ROUND and text is not None and not re.match(
            r"^[#*_ \t]*Third round\b", text):
        raise Stop(USAGE, "Start the first line with 'Third round'. This is the last round. "
                          "List every remaining blocking finding. The next goes for a ruling.")
    if len(heads) <= replay.LAST_ROUND:
        return replay.EDGE_NEEDS_FIX
    answered = rulings(pull)
    for index in reversed(range(len(rows))):
        if rows[index][1] in answered:
            ruled = {oid for oid, _ in rows[:index + 1]}
            return replay.EDGE_NEEDS_FIX if len(heads - ruled) <= 1 else replay.OWNER
    return replay.OVER_BUDGET


def transition(pull, args, edge):
    proc = subprocess.run(
        [shutil.which("bash") or "bash", args.transition_bin, edge, str(pull.number),
         "--repo", pull.repo], env=pull.env, capture_output=True, text=True, encoding="utf-8")
    sys.stderr.write(proc.stdout + proc.stderr)
    return proc.returncode


def rule(args, sleep=time.sleep):
    with open(args.body_file, encoding="utf-8") as handle:
        text = handle.read().strip()
    sections = re.split(r"(?m)^## (Still blocks|Does not block)[ \t]*$", text)
    if (len(sections) != 5 or sections[1::2] != ["Still blocks", "Does not block"]
            or not all(part.strip() for part in sections[2::2])):
        raise Stop(USAGE, "Supply nonempty ## Still blocks and ## Does not block sections")
    pull = PullRequest(args.repo, args.pr, sleep)
    if pull.login() not in replay.review_actors():
        raise Stop(USAGE, "only a FLEET_REVIEW_ACTORS login can record a ruling")
    head, labels = pull.head_and_labels()
    reviews = pull.reviews()
    rows = replay.blocking_reviews(reviews)
    if ("fleet:design-blocked" not in labels or "fleet:needs-human" in labels
            or len({oid for oid, _ in rows}) <= replay.LAST_ROUND
            or any(r["state"].upper() == "PENDING" for r in reviews)):
        raise Stop(USAGE, "need an over-budget design block without a pending review or owner hold")
    review_id = rows[-1][1]
    if not isinstance(review_id, int):
        raise Stop(FAILED, "missing review identity")
    body = (f"<!-- fleet-ruling review={review_id} choice={args.choice} -->\n"
            f"## Ruling — {args.choice} (review {review_id})\n\n{text}")
    recorded = rulings(pull).get(review_id) == body
    if args.dry_run:
        say(f"(dry-run) would record {args.choice} and apply design-unblock")
        return OK
    if not recorded:
        if pull.head_and_labels() != (head, labels):
            raise Stop(HEAD_MOVED, "head or labels changed before the ruling")
        pull.comment(body)
        if rulings(pull).get(review_id) != body:
            raise Stop(FAILED, "could not confirm the ruling. Retry the same command")
    live_head, live_labels = pull.head_and_labels()
    if ("fleet:needs-human" in live_labels or "fleet:design-blocked" not in live_labels
            or live_head != head or pull.reviews() != reviews):
        raise Stop(HEAD_MOVED, "the review or head changed before design-unblock")
    if transition(pull, args, "design-unblock"):
        raise Stop(FAILED, "could not confirm design-unblock")
    return OK


def _apply_edge(pull, args, journal):
    labels = labels_on(pull, journal)
    claim = f"fleet:reviewing-{args.host}-{args.agent}"
    if claim not in labels:
        raise Stop(FAILED, f"'{claim}' is no longer on #{pull.number}; the edge was not applied")
    transition(pull, args, journal["edge"])


def own_draft(reviews, login, args):
    """(review id, journal) of the one draft this dispatch and agent left."""
    standing = own_pending(reviews, login)
    journal = replay.parse_journal(standing[0].get("body")) if len(standing) == 1 else None
    if journal and (journal["dispatch"], journal["agent"]) == (args.dispatch, args.agent):
        return standing[0]["id"], journal
    return None, None


def land(pull, args, review_id, journal, text):
    """Apply, prove and publish a journaled review on its own head."""
    if journal["phase"] == replay.PHASE_PREPARED:
        labels = labels_on(pull, journal)
        state, ids = classify(journal, pull.events(), labels)
        if state in (PRISTINE, PARTIAL):
            _apply_edge(pull, args, journal)
            state, ids = settle(pull, journal, lambda s: s == PROVEN)
        elif state == UNSETTLED:
            state, ids = settle(pull, journal, lambda s: s == PROVEN)
        if state == DIVERGED:
            cancel(pull, review_id, journal, "another verdict event landed beside this one")
            return
        if state != PROVEN:
            raise Stop(FAILED, f"{args.edge} is {state} on #{args.pr}; the review stays "
                               "unpublished")
        journal = advance(pull, review_id, journal, ids, text)
    publish(pull, review_id, journal, text)


def read_park(journal, events, labels):
    """(landed, left, behind) of a budget park. It landed once every label it
    had to add has been added since the cursor, whoever did it and whatever
    came after. `left` is what it still has to remove: labels nobody has
    touched since. `behind` is True while a label of the park is on and the
    event list does not carry it yet."""
    add, remove = edge_labels(journal["edge"])
    before, live = frozenset(journal["labels"]), frozenset(labels)
    rows = label_events(events, tracked_labels(journal["edge"]))
    suffix = None if rows is None else suffix_after(rows, journal["cursor"])
    if suffix is None:
        return add <= live, frozenset(), False
    added = {label for _id, event, label in suffix if event == "labeled"}
    touched = {label for _id, _event, label in suffix}
    return (add - before <= added, (remove & before & live) - touched,
            bool((add - before) & live - touched)
            and not accounts_for(rows, live & tracked_labels(journal["edge"])))


def park(pull, args, journal):
    """The suffix ids once the park has landed, or None when it has not and
    something newer stands: a pushed head or a label event not of this edge.
    None needs two readings, because one can be behind the edge."""
    applied = absent = False
    for attempt in range(SETTLE_READS):
        if attempt:
            pull.sleep(2)
        head, labels = pull.head_and_labels()
        events = pull.events()
        state, ids = classify(journal, events, labels)
        landed, left, behind = read_park(journal, events, labels)
        overtaken = head != journal["head"] or state == DIVERGED
        if landed and not left:
            return ids
        if not overtaken and not applied and state in (PRISTINE, PARTIAL):
            try:
                _apply_edge(pull, args, journal)
                applied = True
            except Stop as stop:
                if stop.code != HEAD_MOVED:
                    raise
        elif landed:
            pull.edit_labels((), left)
        elif overtaken and not (applied or behind or state == UNSETTLED):
            if absent:
                return None
            absent = True
    raise Stop(FAILED, f"{journal['edge']} is unsettled on #{pull.number}; the review stays "
                       "unpublished")


def finish_park(pull, args, review_id, journal, text):
    """Publish a routed review whose park landed, whatever happened since, and
    return True. Withdraw one whose park never did and return False."""
    if journal["phase"] == replay.PHASE_PREPARED:
        ids = park(pull, args, journal)
        if ids is None:
            cancel(pull, review_id, journal, f"{journal['edge']} was overtaken before it landed")
            return False
        journal = advance(pull, review_id, journal, ids, text)
    post(pull, review_id, journal, text)
    return True


def submit(args, sleep=time.sleep):
    with open(args.body_file, encoding="utf-8") as handle:
        text = handle.read().replace("\r\n", "\n").strip()
    check_body(text, args.edge, args.dispatch, args.agent)
    pull = PullRequest(args.repo, args.pr, sleep)
    login = pull.login()
    head, _labels = pull.head_and_labels()
    reviews = pull.reviews()
    draft_id, draft = own_draft(reviews, login, args)
    if draft and not args.dry_run and (draft["edge"] in replay.ROUTES or draft["head"] != head):
        # This dispatch's own submission, stopped before its end.
        if draft["edge"] in replay.ROUTES:
            held = replay.journal_text(_find(reviews, draft_id)["body"])
            posted = finish_park(pull, args, draft_id, draft, held)
            if draft["head"] == args.head and held == text and (posted or head == args.head):
                return OK
        else:
            retract(pull, draft_id, draft)
        head, _labels = pull.head_and_labels()
        reviews = pull.reviews()
    if head != args.head:
        raise Stop(HEAD_MOVED, f"#{args.pr} is at {head}, not the reviewed {args.head}; "
                               "review the new head")
    journal = review_id = None
    for review in reviews:
        found = replay.parse_journal(review.get("body"))
        if (found and _author(review) == login and found["dispatch"] == args.dispatch
                and str(review.get("state")).upper() != "PENDING" and found["head"] == head
                and replay.journal_text(review.get("body")) == text):
            say(f"this dispatch's review of #{args.pr} is already published.")
            return OK
    if args.edge == replay.EDGE_NEEDS_FIX:
        args.edge = budget_edge(pull, reviews, head, text)
        if args.edge in replay.ROUTES:
            say(f"review budget exceeded, routing findings via {args.edge}")
    standing = own_pending(reviews, login)
    if len(standing) > 1:
        raise Stop(PENDING_STANDS, f"#{args.pr} carries {len(standing)} pending reviews")
    if standing:
        review = standing[0]
        found = replay.parse_journal(review.get("body"))
        if found is None:
            raise Stop(PENDING_STANDS, f"{login} has an unsubmitted draft review on #{args.pr}; "
                                       "submit or discard it first")
        mine = (found["dispatch"], found["agent"]) == (args.dispatch, args.agent)
        if (mine and found["head"] == review.get("commit_id") == head
                and found["edge"] == args.edge
                and replay.journal_text(review.get("body")) == text):
            journal, review_id = found, review["id"]
        elif not mine:
            if replay.pending_journal(reviews, head, (login,)):
                raise Stop(PENDING_STANDS, f"an interrupted review stands on #{args.pr}; its "
                                           "verdict-replay finishes it")
            raise Stop(PENDING_STANDS, f"dispatch {found['dispatch']} ({found['agent']}) left "
                                       f"unpublished review {review['id']} of {found['head']} on "
                                       f"#{args.pr}, which is now at {head}. Nothing replays or "
                                       f"deletes it: {login} must submit or discard it on GitHub "
                                       "before another review can be written")
        elif args.dry_run:
            say(f"(dry-run) would withdraw pending review {review['id']} on #{args.pr}.")
        else:
            # This dispatch's own earlier draft. GitHub allows a login a single
            # pending review per PR, so it has to go before the new one.
            cancel(pull, review["id"], found, "it was replaced by a new review")
    if args.dry_run:
        say(f"(dry-run) would publish this review on #{args.pr} with {args.edge}.")
        return OK

    if journal is None:
        cursor, standing_labels = snapshot(pull, head, args.edge)
        journal = {"v": replay.JOURNAL_VERSION, "dispatch": args.dispatch, "agent": args.agent,
                   "host": args.host, "head": head, "edge": args.edge,
                   "cursor": cursor, "labels": standing_labels,
                   "phase": replay.PHASE_PREPARED, "suffix": []}
        proc = pull.create_pending(head, replay.render_journal(journal, text))
        created = own_pending(pull.reviews(), login)
        if (len(created) != 1 or not _is_journal(created[0], journal)
                or created[0].get("commit_id") != head):
            raise Stop(FAILED, f"could not create the pending review on #{args.pr}: "
                               f"{proc.stderr.strip()}")
        review_id = created[0]["id"]

    if args.edge in replay.ROUTES:
        if not finish_park(pull, args, review_id, journal, text):
            labels_on(pull, journal)
        return OK
    try:
        land(pull, args, review_id, journal, text)
    except Stop as stop:
        if stop.code == HEAD_MOVED:
            _id, standing_journal = own_draft(pull.reviews(), login, args)
            retract(pull, review_id, standing_journal or journal)
        raise
    return OK


def recover(args, sleep=time.sleep):
    pull = PullRequest(args.repo, args.pr, sleep)
    login = pull.login()
    head, _labels = pull.head_and_labels()
    reviews = pull.reviews()
    journal = replay.pending_journal(reviews, head, (login,))
    if journal is None:
        last = replay.head_review(reviews, head)
        if last is not None and _author(last) == login and replay.has_journal(last.get("body")):
            say(f"the review on #{args.pr} is already published with its edge; nothing to replay.")
            return OK
        if (replay.is_fleet_review(last)
                and replay.verdict_edge(last["body"])[0] == replay.EDGE_NEEDS_FIX):
            edge = budget_edge(pull, reviews, head)
            if edge in replay.ROUTES:
                live_head, labels = pull.head_and_labels()
                if f"fleet:reviewing-{args.host}-{args.agent}" not in labels:
                    raise Stop(FAILED, "review claim lost during replay")
                if live_head != head:
                    raise Stop(HEAD_MOVED, "head moved during replay")
                say(f"routing the published findings via {edge}")
                if not args.dry_run and transition(pull, args, edge):
                    raise Stop(FAILED, "could not apply the routed edge")
                return OK
        return NO_JOURNAL
    review = own_pending(reviews, login)[0]
    text = replay.journal_text(review.get("body"))
    if args.dry_run:
        say(f"(dry-run) would finish the {journal['phase']} review on #{args.pr}.")
        return OK
    if journal["edge"] in replay.ROUTES:
        finish_park(pull, args, review["id"], journal, text)
        return OK
    if journal["phase"] == replay.PHASE_PREPARED:
        state, ids = settle(pull, journal, lambda s: s in (PROVEN, PRISTINE))
        if state != PROVEN:
            cancel(pull, review["id"], journal, f"its edge is {state}, not proved")
            return OK
        journal = advance(pull, review["id"], journal, ids, text)
    publish(pull, review["id"], journal, text)
    return OK


def summary(journal):
    """The bounded form state.json and the completion contract carry."""
    return None if journal is None else {
        key: journal[key] for key in ("dispatch", "agent", "host", "head", "edge", "phase")}


def live_pending(repo, number):
    """The summary of the journal a replay of the PR acts on, or None.
    Raises Stop when GitHub cannot answer."""
    pull = PullRequest(repo, number)
    head, _labels = pull.head_and_labels()
    return summary(replay.pending_journal(pull.reviews(), head))


OPEN_PENDING_QUERY = """query($owner:String!,$name:String!,$endCursor:String){
 repository(owner:$owner,name:$name){pullRequests(states:OPEN,first:100,after:$endCursor){
  pageInfo{hasNextPage endCursor} nodes{number headRefOid
   reviews(states:PENDING,first:2){nodes{body state author{login} commit{oid}}}}}}}"""


def open_pending(repo):
    """{PR number: summary} for every open PR of `repo` that carries a journal
    a replay acts on. Raises Stop when GitHub cannot answer."""
    owner, name = repo.split("/", 1)
    try:
        proc = fleet_github.run(
            ["api", "graphql", "--paginate", "-f", f"owner={owner}", "-f", f"name={name}",
             "-f", f"query={OPEN_PENDING_QUERY}"], env=user_environment(),
            capture_output=True, text=True, encoding="utf-8", timeout=GH_TIMEOUT)
        if proc.returncode != 0:
            raise ValueError(proc.stderr.strip())
        found, text, pos, decoder = {}, proc.stdout.strip(), 0, json.JSONDecoder()
        if not text:
            raise ValueError("empty answer")
        while pos < len(text):
            page, pos = decoder.raw_decode(text, pos)
            while pos < len(text) and text[pos].isspace():
                pos += 1
            for node in page["data"]["repository"]["pullRequests"]["nodes"]:
                journal = replay.pending_journal(node["reviews"]["nodes"], node["headRefOid"])
                if journal is not None:
                    found[node["number"]] = summary(journal)
        return found
    except (OSError, ValueError, KeyError, TypeError, subprocess.SubprocessError) as exc:
        raise Stop(FAILED, f"could not list the pending reviews of {repo}: {exc}") from exc


def state_line(args):
    pull = PullRequest(args.repo, args.pr)
    head, _labels = pull.head_and_labels()
    reviews = pull.reviews()
    if replay.pending_journal(reviews, head) is not None:
        return "pending"
    last = replay.head_review(reviews, head)
    journal = replay.parse_journal((last or {}).get("body"))
    if journal and journal["dispatch"] == args.dispatch:
        return f"landed {journal['edge']}"
    return "none"


def main(argv):
    if hasattr(sys.stdout, "reconfigure"):
        sys.stdout.reconfigure(newline="\n")
    parser = argparse.ArgumentParser(prog="fleet_review_transaction.py")
    sub = parser.add_subparsers(dest="cmd", required=True)
    commands = {name: sub.add_parser(name) for name in (
        "submit", "recover", "state", "pending", "rule")}
    for command in commands.values():
        command.add_argument("--repo", required=True)
        command.add_argument("--pr", required=True, type=int)
    for flag in ("--head", "--edge", "--body-file", "--dispatch", "--agent", "--host",
                 "--transition-bin"):
        commands["submit"].add_argument(flag, required=True)
    commands["state"].add_argument("--dispatch", required=True)
    for flag in ("--agent", "--host", "--transition-bin"):
        commands["recover"].add_argument(flag, required=True)
    commands["rule"].add_argument("--choice", choices=("bound", "replace", "split"), required=True)
    for flag in ("--body-file", "--transition-bin"):
        commands["rule"].add_argument(flag, required=True)
    for name in ("submit", "recover", "rule"):
        commands[name].add_argument("--dry-run", action="store_true")
    args = parser.parse_args(argv[1:])
    try:
        if args.cmd == "rule":
            return rule(args)
        if args.cmd == "submit":
            return submit(args)
        if args.cmd == "recover":
            return recover(args)
        print(state_line(args) if args.cmd == "state"
              else json.dumps(live_pending(args.repo, args.pr), sort_keys=True))
        return OK
    except Stop as stop:
        say(str(stop))
        return stop.code
    except OSError as exc:
        say(str(exc))
        return USAGE


if __name__ == "__main__":
    sys.exit(main(sys.argv))
