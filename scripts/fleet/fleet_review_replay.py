"""fleet_review_replay.py — a submitted fleet review whose verdict edge never landed.

A reviewer posts its body, then stamps the verdict edge as the next call. When
the edge refuses (the reviewing claim was swept mid-iteration) the PR keeps a
current-head review and no verdict label newer than it: invisible to the
opus-recheck and merge lanes, and suppressed for the sonnet lane by the
declined `review:` target. This module is the one definition of that state,
shared by the scout projections, the sonnet-reviewer picker, fleet-survey and
fleet-review-verdict's `--replay` mode:

  head review    the newest submitted review on the PR's current head that the
                 repository's own people wrote (`fleet_trust.insider_rows`).
                 Only it is considered: a later comment-review by another of
                 them on the same head means a human is in the loop. Anyone
                 can review a public pull request, so an outside account's
                 review neither is one nor hides one.
  fleet review   a head review authored by a FLEET_REVIEW_ACTORS login, with a
                 non-empty body carrying exactly the structure review-pr
                 writes: a `**Verdict:**` line and a `Reviewed by` footer.
  verdict event  a labeled or unlabeled event on a verdict label or design block.
                 A deliberate removal also supersedes the review.
  replay pending the head review is a fleet review submitted strictly after
                 the newest verdict event (or there is none). A verdict event
                 at the same second suppresses it.
  journal        the first line of a review body written by the pending-review
                 transaction (fleet_review_transaction.py). While the review
                 is PENDING it says how far the transaction got. Once the
                 review is submitted it says the edge was proved before
                 publication, so a journaled review is never replay pending,
                 whatever its `submitted_at` says: GitHub stamps that at
                 publication, which can be after a newer verdict event.

Review records arrive in two spellings — the GraphQL list the scout fetches
(`author.login`, `commit.oid`, `submittedAt`) and the REST reviews endpoint
(`user.login`, `commit_id`, `submitted_at`); `_fields` reads both.

CLI (fleet-review-verdict is bash; it shells out here rather than re-parsing):

  fleet_review_replay.py skip-swap --pull <pr.json> --reviews <rest-reviews.json> --after <oid>
      exit 0 if the approval label is gone or a fleet approval covers the
      pushed or live head. Any other exit requests re-review.
  fleet_review_replay.py inspect --reviews <rest-reviews.json> --head <oid>
      prints one tab-separated line for the head review:
      `<author>\\t<fleet 0|1>\\t<edge|->\\t<reason>\\t<dispatch|->\\t<agent|->`
      exit 1 when no submitted review pins <oid>.
  fleet_review_replay.py pinned --reviews <rest-reviews.json> --head <oid> [--fleet]
      exit 0 when a submitted review by a trusted account pins <oid>, 1 when
      none does; with --fleet, only a FLEET_REVIEW_ACTORS login's counts.
"""
import argparse
import json
import os
import re
import sys

import fleet_trust

VERDICT_EVENT_LABELS = frozenset({
    "fleet:design-blocked",
    "fleet:approved", "fleet:has-nits", "fleet:needs-fix", "fleet:needs-opus-recheck",
})
VERDICT_EVENT_TYPES = frozenset({"labeled", "unlabeled"})
# Dispatched panes post under the human's own login, so the actor alone
# cannot tell a fleet review from a human one; the body structure must.
DEFAULT_REVIEW_ACTORS = ("jakildev",)
UNSUBMITTED_STATES = frozenset({"PENDING", "DISMISSED"})

VERDICT_LINE_RE = re.compile(r"^[ \t]*\*\*Verdict:\*\*[ \t]*(?P<value>.*?)[ \t]*$", re.MULTILINE)
SIGNATURE_RE = re.compile(r"^[^\w\n]*Reviewed by\b", re.MULTILINE)
# Anchored at a line start: the opus-class ending `Opus recheck not
# required (reviewed at opus class).` must never read as an escalation.
OPUS_REQUIRED_RE = re.compile(r"^[ \t]*Opus recheck required:", re.MULTILINE)
NITS_HEADING_RE = re.compile(r"^###[ \t]+Nits[ \t]*$", re.MULTILINE)
HEADING_RE = re.compile(r"^#{1,6}[ \t]", re.MULTILINE)
PROVENANCE_RE = re.compile(
    r"<!--[ \t]*fleet-review[ \t]+dispatch=(?P<dispatch>\S+)[ \t]+agent=(?P<agent>\S+)[ \t]*-->")

JOURNAL_VERSION = 1
PHASE_PREPARED = "prepared"
PHASE_EDGE_PROVEN = "edge-proven"
# Anchored at the body's start: a review that quotes the marker is not one.
JOURNAL_MARK_RE = re.compile(r"\s*<!-- fleet-review-journal\b")
JOURNAL_RE = re.compile(r"\s*<!-- fleet-review-journal (?P<json>\{[^\n]*\}) -->[ \t]*(?:\r?\n|$)")

EDGE_APPROVE = "verdict-approve"
EDGE_APPROVE_NITS = "verdict-approve-nits"
EDGE_NEEDS_FIX = "verdict-needs-fix"
EDGE_OPUS_RECHECK = "verdict-needs-opus-recheck"


LAST_ROUND = 3
OVER_BUDGET = "verdict-over-budget"
OWNER = "verdict-over-budget-owner"
ROUTES = frozenset({OVER_BUDGET, OWNER})
VERDICT_EDGES = ROUTES | frozenset({
    EDGE_APPROVE, EDGE_APPROVE_NITS, EDGE_NEEDS_FIX, EDGE_OPUS_RECHECK})


def review_actors(env=None):
    env = os.environ if env is None else env
    raw = env.get("FLEET_REVIEW_ACTORS") or ""
    actors = tuple(a.strip() for a in raw.split(",") if a.strip())
    return actors or DEFAULT_REVIEW_ACTORS


def _fields(review):
    """(author, commit, submitted_at, state, body) across both API spellings."""
    author = review.get("author") if "author" in review else review.get("user")
    if isinstance(author, dict):
        author = author.get("login")
    commit = review.get("commit")
    commit = commit.get("oid") if isinstance(commit, dict) else review.get("commit_id")
    submitted = review.get("submittedAt") or review.get("submitted_at") or ""
    return (author or "", commit or "", submitted, str(review.get("state") or "").upper(),
            review.get("body") or "")


def head_review(reviews, head_oid):
    """The newest submitted insider review pinning `head_oid`, or None."""
    if not head_oid:
        return None
    best = None
    best_key = None
    for index, review in enumerate(fleet_trust.insider_rows(reviews)):
        _author, commit, submitted, state, _body = _fields(review)
        if commit != head_oid or not submitted or state in UNSUBMITTED_STATES:
            continue
        key = (submitted, index)
        if best_key is None or key > best_key:
            best, best_key = review, key
    return best


def is_structured(body):
    return bool(body and body.strip() and VERDICT_LINE_RE.search(body)
                and SIGNATURE_RE.search(body))


def is_fleet_review(review, actors=None):
    if review is None:
        return False
    author, _commit, _submitted, _state, body = _fields(review)
    return author in (actors or review_actors()) and is_structured(body)


def head_pinned(reviews, head_oid, fleet=False):
    """Whether a review that may back a verdict stamp pins `head_oid`: one a
    trusted account submitted or, with `fleet`, one with a body from a
    FLEET_REVIEW_ACTORS login. The body need not be `is_structured`: the
    caller names the edge here, and a reviewer may spell the verdict line
    another way (`**Verdict: approve.**`)."""
    for review in reviews:
        author, commit, _submitted, state, body = _fields(review)
        if commit != head_oid or state in UNSUBMITTED_STATES:
            continue
        if fleet:
            if author in review_actors() and body.strip():
                return True
        elif fleet_trust.rest_trusted(review) is True:
            return True
    return False


def _has_substantive_nits(body):
    match = NITS_HEADING_RE.search(body)
    if match is None:
        return False
    following = HEADING_RE.search(body, match.end())
    section = body[match.end():following.start() if following else len(body)]
    return any(line.strip().lstrip("-*").strip() not in ("", "none", "None", "(none)")
               for line in section.splitlines())


def verdict_edge(body):
    """(edge, reason): the verdict edge an existing review body names, or
    (None, why) when the body is ambiguous or names no known verdict.

    `needs-fix` maps to verdict-needs-fix. `approve` maps to
    verdict-needs-opus-recheck when the body escalates (a line starting
    `Opus recheck required:`, or the historical `approve pending Opus
    recheck` verdict), else verdict-approve-nits with a substantive
    `### Nits` section, else verdict-approve."""
    values = VERDICT_LINE_RE.findall(body or "")
    if len(values) != 1:
        return None, f"expected one **Verdict:** line, found {len(values)}"
    token = re.sub(r"[`*_]", "", values[0]).strip().rstrip(".;:!").strip().lower()
    token = re.sub(r"\s+", " ", token)
    if token in ("needs-fix", "needs fix"):
        return EDGE_NEEDS_FIX, "needs-fix verdict"
    if token not in ("approve", "approve pending opus recheck"):
        return None, f"unrecognised verdict {values[0].strip()!r}"
    if token != "approve" or OPUS_REQUIRED_RE.search(body):
        return EDGE_OPUS_RECHECK, "approve with an Opus recheck required"
    if _has_substantive_nits(body):
        return EDGE_APPROVE_NITS, "approve with a ### Nits section"
    return EDGE_APPROVE, "approve"


def blocking_reviews(reviews):
    """Published needs-fix reviews in submission order, including repeated heads."""
    rows = []
    actors = review_actors()
    for review in reviews:
        _, head, submitted, state, body = _fields(review)
        if (head and submitted and state not in UNSUBMITTED_STATES
                and is_fleet_review(review, actors) and verdict_edge(body)[0] == EDGE_NEEDS_FIX):
            rows.append((submitted, head, review.get("id")))
    rows.sort(key=lambda row: row[0])
    return [(head, review_id) for _, head, review_id in rows]


def round_count(reviews):
    return len({head for head, _ in blocking_reviews(reviews)})


def provenance(body):
    """{"dispatch", "agent"} from the body's fleet-review marker, or None."""
    match = PROVENANCE_RE.search(body or "")
    if match is None:
        return None
    return {"dispatch": match.group("dispatch"), "agent": match.group("agent")}


def has_journal(body):
    """True for a body the transaction wrote, readable journal or not."""
    return bool(JOURNAL_MARK_RE.match(body or ""))


def _is_id(value):
    return isinstance(value, int) and not isinstance(value, bool) and value >= 0


def parse_journal(body):
    """The journal dict, or None when there is none or any field is off."""
    match = JOURNAL_RE.match(body or "")
    if match is None:
        return None
    try:
        data = json.loads(match.group("json"))
    except ValueError:
        return None
    cursor, labels, suffix = data.get("cursor"), data.get("labels"), data.get("suffix")
    if (data.get("v") != JOURNAL_VERSION
            or any(not isinstance(data.get(k), str) or not data[k]
                   for k in ("dispatch", "agent", "host", "head"))
            or data.get("edge") not in VERDICT_EDGES
            or not isinstance(cursor, dict) or not _is_id(cursor.get("id"))
            or not _is_id(cursor.get("n")) or bool(cursor["id"]) != bool(cursor["n"])
            or not isinstance(labels, list) or any(not isinstance(x, str) for x in labels)
            or not isinstance(suffix, list) or any(not _is_id(x) for x in suffix)
            or data.get("phase") not in (PHASE_PREPARED, PHASE_EDGE_PROVEN)
            or (data["phase"] == PHASE_PREPARED and suffix)):
        return None
    return data


def render_journal(journal, text):
    """`text` as a review body carrying `journal` on its first line."""
    line = json.dumps(journal, sort_keys=True, separators=(",", ":")).replace(">", "\\u003e")
    return f"<!-- fleet-review-journal {line} -->\n{text}"


def journal_text(body):
    """The review text under a journal line, in the spelling GitHub's round
    trip preserves."""
    match = JOURNAL_RE.match(body or "")
    text = (body or "")[match.end():] if match else (body or "")
    return text.replace("\r\n", "\n").strip()


def pending_journal(reviews, head_oid, actors=None):
    """The journal of the one pending review a replay acts on, or None.
    Two pending reviews, another login's and an unreadable journal are all
    None. So is one pinned to another head than `head_oid`, unless it parks
    the PR: the park outlives a push, and only its replay publishes why."""
    actors = actors or review_actors()
    pending = [rev for rev in reviews or () if _fields(rev)[3] == "PENDING"]
    if not head_oid or len(pending) != 1:
        return None
    author, commit, _submitted, _state, body = _fields(pending[0])
    journal = parse_journal(body)
    if (journal is None or author not in actors or commit != journal["head"]
            or (commit != head_oid and journal["edge"] not in ROUTES)):
        return None
    return journal


def transaction_pending(pr):
    """True for a scout PR record that carries an interrupted review
    transaction. Only its `verdict-replay` may act on the PR until then."""
    return bool(pr.get("pending_fleet_review"))


def owes_replay(pr):
    """True when the PR's one review target is `verdict-replay`."""
    return transaction_pending(pr) or replay_pending(pr)


def newest_verdict_event(events):
    """The newest verdict-label event's `created_at`, "" when there is none."""
    newest = ""
    for event in events or ():
        label = event.get("label") or {}
        name = label.get("name") if isinstance(label, dict) else label
        if event.get("event") in VERDICT_EVENT_TYPES and name in VERDICT_EVENT_LABELS:
            newest = max(newest, event.get("created_at") or event.get("createdAt") or "")
    return newest


def fleet_review_at(reviews, head_oid, actors=None):
    """The head review's `submittedAt` when it is a fleet review whose edge can
    still be owed, else "". A journaled review owes none."""
    review = head_review(reviews, head_oid)
    if not is_fleet_review(review, actors):
        return ""
    fields = _fields(review)
    return "" if has_journal(fields[4]) else fields[2]


def replay_pending(pr):
    """True for a scout PR record whose current-head fleet review postdates
    every verdict event. `verdict_event_at` None means the events were not
    read (not needed, or the fetch failed), which is never pending."""
    reviewed = pr.get("fleet_review_at") or ""
    event = pr.get("verdict_event_at")
    return bool(reviewed) and event is not None and reviewed > event


def load_review_pages(text):
    """The review list from any `gh api --paginate` spelling: one merged array
    (gh 2.89 merges top-level array pages), a `--slurp` array of page arrays,
    or one JSON document per page (the shape object endpoints and older gh
    emit). Raises ValueError on anything else."""
    decoder = json.JSONDecoder()
    pages, pos = [], 0
    while True:
        while pos < len(text) and text[pos].isspace():
            pos += 1
        if pos == len(text):
            break
        page, pos = decoder.raw_decode(text, pos)
        if not isinstance(page, list):
            raise ValueError(f"reviews page is a {type(page).__name__}, not a list")
        pages.append(page)
    if not pages:
        raise ValueError("empty response")
    if len(pages) == 1 and pages[0] and all(isinstance(p, list) for p in pages[0]):
        pages = pages[0]
    return [review for page in pages for review in page]


def _cmd_skip_swap(args, reviews):
    try:
        with open(args.pull, encoding="utf-8") as handle:
            pull = json.load(handle)
        head = pull["head"]["sha"]
        labels = pull["labels"]
        if not isinstance(head, str) or not head or not isinstance(labels, list):
            raise ValueError("invalid head or labels")
        names = [label["name"] for label in labels]
        if not all(isinstance(name, str) for name in names):
            raise ValueError("invalid label name")
    except (OSError, ValueError, KeyError, TypeError) as exc:
        print(f"fleet_review_replay: cannot read pull request: {exc}", file=sys.stderr)
        return 2
    if "fleet:approved" not in names:
        return 0
    fleet = [row for row in reviews if is_fleet_review(row)]
    for oid in (args.after, head):
        review = head_review(fleet, oid)
        if review and verdict_edge(review["body"])[0] in (EDGE_APPROVE, EDGE_APPROVE_NITS):
            return 0
    return 1


def _cmd_inspect(args, reviews):
    review = head_review(reviews, args.head)
    if review is None:
        print(f"fleet_review_replay: no submitted review pins {args.head}", file=sys.stderr)
        return 1
    author, _commit, _submitted, _state, body = _fields(review)
    fleet = is_fleet_review(review)
    edge, reason = verdict_edge(body) if fleet else (None, "head review is not a fleet review")
    prov = provenance(body) or {}
    fields = [author or "-", "1" if fleet else "0", edge or "-", reason.replace("\t", " "),
              prov.get("dispatch") or "-", prov.get("agent") or "-"]
    print("\t".join(fields))
    return 0


def _cmd_pinned(args, reviews):
    return 0 if head_pinned(reviews, args.head, args.fleet) else 1


def main(argv):
    if hasattr(sys.stdout, "reconfigure"):
        sys.stdout.reconfigure(newline="\n")
    parser = argparse.ArgumentParser(prog="fleet_review_replay.py")
    sub = parser.add_subparsers(dest="cmd", required=True)
    inspect = sub.add_parser("inspect", help="describe the head review of a PR")
    inspect.add_argument("--reviews", required=True, help="REST pulls/<N>/reviews JSON")
    inspect.add_argument("--head", required=True, help="the PR's current headRefOid")
    inspect.set_defaults(run=_cmd_inspect)
    pinned = sub.add_parser("pinned", help="whether a review backs a verdict on a head")
    pinned.add_argument("--reviews", required=True, help="REST pulls/<N>/reviews JSON")
    pinned.add_argument("--head", required=True, help="the PR's current headRefOid")
    pinned.add_argument("--fleet", action="store_true",
                        help="count only a review from a FLEET_REVIEW_ACTORS login")
    pinned.set_defaults(run=_cmd_pinned)
    skip = sub.add_parser("skip-swap", help="whether auto-rereview should leave labels alone")
    skip.add_argument("--pull", required=True, help="live REST pull request JSON")
    skip.add_argument("--reviews", required=True, help="REST pulls/<N>/reviews JSON")
    skip.add_argument("--after", required=True, help="pushed head SHA")
    skip.set_defaults(run=_cmd_skip_swap)
    args = parser.parse_args(argv[1:])
    try:
        with open(args.reviews, encoding="utf-8") as handle:
            text = handle.read()
            reviews = load_review_pages(text)
            if args.cmd == "skip-swap" and (not text.strip() or
                                            any(not isinstance(r, dict) for r in reviews)):
                raise ValueError("invalid reviews response")
    except (OSError, ValueError) as exc:
        print(f"fleet_review_replay: cannot read reviews: {exc}", file=sys.stderr)
        return 2
    return args.run(args, reviews)


if __name__ == "__main__":
    sys.exit(main(sys.argv))
