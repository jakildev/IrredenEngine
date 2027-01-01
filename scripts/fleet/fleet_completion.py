"""fleet_completion.py — the completion contract on a dispatch target.

Every live dispatch of a target-bound role is launched after ONE pre-claimed
item (fleet-dispatcher assign_for_pane). When the pane returns to its shell
the dispatcher asks: did the iteration discharge that item? The answer is
read from GitHub and the receipt for any shared wait this pane confirmed.

  declined   a `declined:` comment or confirmed wait receipt from this
             host and agent since dispatch. Shared waits track their own
             conditions independently of the dispatcher's local decline TTL.
  abandoned  the lane's claim label for this host+agent still stands, and the
             iteration left no record of why. When the caller supplies the
             repo's open PRs (the kinds whose label legitimately rides a PR's
             review/merge lifecycle), an open PR referencing the item means
             the label is riding it, not abandoned
  handoff    a review pane ended with its transaction unfinished: the PR's
             head carries this host+agent's own pending review journal
             (fleet_review_transaction.py). The work is on the PR, so this is
             productive; the dispatcher releases the claim and a
             `verdict-replay` finishes it
  noop       the claim was released, but the target's timeline contains no
             progress since dispatch beyond claim-label churn and the
             dispatcher's own audit label
  finished   the target shows progress, or a task's PR is open
  unknown    the claim was released but its timeline could not be read

The decision is a pure function of what it is handed (``assess``): the
dispatcher composes the claim label to look for from fleet-common.sh's
FLEET_TARGET_LABEL and fetches the JSON, so this module holds no kind
vocabulary, and the same verdicts are unit-testable against fixtures. The
CLI prints ``<verdict>\\t<updated_at>\\t<detail>`` — the issue's post-release
``updated_at`` rides along because the dispatcher stamps the decline memory
with it. Grammar of the decline line, read past code spans like the claim
grammar it mirrors:

    declined: <role>/<class> @<host>-<agent> <reason>

The one claimless kind, ``merge`` (``assess_merge``), has no label to read
released, so its ``finished`` is the merger's own durable mark on the PR:
a ``— fleet merger`` comment since dispatch, one of MERGE_OUTCOME_LABELS
with the PR's ``updated_at`` at or after the dispatch, the PR closed or
merged, or GitHub reporting it MERGEABLE (the conflict is gone, whoever
cleared it). Anything else is ``abandoned`` — the iteration walked away
from a CONFLICTING PR without recording why.
"""
import argparse
import json
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.realpath(__file__)))
import fleet_decline  # noqa: E402
import fleet_trust  # noqa: E402
from fleet_branch_match import issue_pr_state  # noqa: E402
from fleet_poll_topology import parse_generated_at  # noqa: E402
from fleet_scope_shipped import strip_code_spans  # noqa: E402

VERDICT_FINISHED = "finished"
VERDICT_DECLINED = "declined"
VERDICT_ABANDONED = "abandoned"
VERDICT_HANDOFF = "handoff"
VERDICT_NOOP = "noop"
VERDICT_UNKNOWN = "unknown"

_TIMELINE_UNSET = object()
_TIMELINE_UNREADABLE = object()
CLAIM_LABEL_RE = re.compile(
    r"^fleet:(?:claim|reviewing|amending|resolving|planning|stewarding)-"
)
# The dispatcher writes this label itself, right after it launches the review.
DISPATCHER_AUDIT_LABEL = "fleet:same-provider-review"

# `declined:` at the start of a line (optionally bold), then who, then the
# `@<host>-<agent>` the claim was taken under, then free text. Anchored to a
# line start so a quoted grammar inside prose never counts; code spans are
# stripped before matching for the same reason.
DECLINE_RE = re.compile(
    r"^[ \t]*(?:\*\*)?declined:\**[ \t]*(?P<who>\S+)[ \t]+@(?P<agent>\S+)[ \t]*(?P<reason>.*)$",
    re.MULTILINE,
)


def fleet_comments(comments):
    """The REST comment rows the fleet wrote. A `declined:` line or a merger
    signoff from any other account, a collaborator's included, is not the
    iteration's record."""
    return [comment for comment in comments or [] if fleet_trust.from_fleet(comment)]


def declined_since(comments, host_agent, since_epoch):
    """The reason of a `declined:` comment from `@<host_agent>` created at or
    after `since_epoch`, else None. Comments are REST rows: the author fields
    decide whether one counts."""
    for comment in fleet_comments(comments):
        created = comment.get("created_at") or ""
        if (parse_generated_at(created) or 0) < since_epoch:
            continue
        match = DECLINE_RE.search(strip_code_spans(comment.get("body") or ""))
        if match and match.group("agent") == host_agent:
            return match.group("reason").strip() or "no reason given"
    return None


def timeline_event_epoch(event):
    """Return an issue-timeline event's epoch, or zero when GitHub supplied
    no usable timestamp. Reviews and commits use different fields from the
    ordinary issue events."""
    stamps = [
        event.get("created_at"),
        event.get("submitted_at"),
        (event.get("committer") or {}).get("date"),
        (event.get("author") or {}).get("date"),
    ]
    for stamp in stamps:
        epoch = parse_generated_at(stamp or "") or 0
        if epoch:
            return epoch
    return 0


# Timeline events an account with no write access can put on a thread. A
# subscription or a mention is nobody's progress. A comment or a review is
# progress only when its row says a trusted account wrote it. A
# cross-reference carries two accounts: `actor` made it, and `source.issue`
# names whoever opened the thread it was made in, which any account can
# comment on. Both must be trusted. An association is relative to the
# repository its row lives in, so a reference made in another repository, by
# an issue or by a fork's commit, says nothing about its author here.
# Labels, this repository's commits and the rest take write access, and count.
_BYSTANDER_EVENTS = frozenset({"mentioned", "subscribed", "unsubscribed"})
_TEXT_EVENTS = frozenset({"commented", "reviewed"})
_GROUPED_COMMENT_EVENTS = frozenset({"line-commented", "commit-commented"})


def _actor_trusted(actor, source, home):
    """Whether a cross-reference's `actor` is a trusted account. An actor
    carries no association: the owner and a bot are known by themselves, a
    member or a collaborator only when they also opened `source`, whose
    association has already been found trusted."""
    if not isinstance(actor, dict):
        return False
    slug = home.partition("/repos/")[2]
    if (fleet_trust.rest_trusted({"user": actor}) is True
            or fleet_trust.author_trusted(actor, slug) is True):
        return True
    login = actor.get("login")
    return bool(login) and login == (source.get("user") or {}).get("login")


def _bystander_event(event, home):
    kind = event.get("event")
    if kind in _BYSTANDER_EVENTS:
        return True
    if kind == "cross-referenced":
        source = (event.get("source") or {}).get("issue")
        if not isinstance(source, dict) or not home:
            return True
        return (source.get("repository_url") != home
                or fleet_trust.rest_trusted(source) is not True
                or not _actor_trusted(event.get("actor"), source, home))
    if kind == "referenced":
        return not home or not str(event.get("commit_url") or "").startswith(f"{home}/commits/")
    if kind in _GROUPED_COMMENT_EVENTS:
        return not any(fleet_trust.rest_trusted(row) is True
                       for row in event.get("comments") or ())
    return kind in _TEXT_EVENTS and fleet_trust.rest_trusted(event) is not True


def timeline_progress_since(timeline, since_epoch, home=None):
    """Return the first progress event since dispatch, or None. Claim-label
    add/remove events from every lane and host are coordination churn, not
    progress on the target, and neither is the dispatcher's own audit label or
    an event only a bystander made.
    `home` is the target's REST `repository_url`."""
    if not isinstance(timeline, list):
        return _TIMELINE_UNREADABLE
    for event in timeline:
        if not isinstance(event, dict):
            return _TIMELINE_UNREADABLE
        event_epoch = timeline_event_epoch(event)
        if not event_epoch:
            return _TIMELINE_UNREADABLE
        if event_epoch < since_epoch:
            continue
        kind = event.get("event") or "unknown"
        label = (event.get("label") or {}).get("name") or ""
        if kind in {"labeled", "unlabeled"} and (
                CLAIM_LABEL_RE.match(label) or label == DISPATCHER_AUDIT_LABEL):
            continue
        if _bystander_event(event, home):
            continue
        return kind
    return None


# The labels the merger LLM pass leaves on a PR it acted on (role-merger.md
# step 5): the cooldown after any push or a recurring semantic conflict, the
# durable handoffs after a semantic / fork / gated outcome.
MERGE_OUTCOME_LABELS = frozenset({
    "fleet:merger-cooldown", "fleet:semantic-conflict",
    "fleet:needs-info", "fleet:gated",
})
MERGER_SIGNOFF = "— fleet merger"


def assess_merge(labels, comments, host_agent, since_epoch, updated_at="",
                 state="open", merged=False, mergeable=None):
    """(verdict, detail) for a claimless `merge` target at exit. `state`,
    `merged`, `mergeable` are the REST pull object's fields (`mergeable`
    is true / false / None-while-computing)."""
    reason = declined_since(comments, host_agent, since_epoch)
    if reason is not None:
        return VERDICT_DECLINED, f"declined this iteration: {reason}"
    if merged or (state or "open") != "open":
        return VERDICT_FINISHED, "PR closed or merged"
    for comment in fleet_comments(comments):
        created = comment.get("created_at") or ""
        if ((parse_generated_at(created) or 0) >= since_epoch
                and MERGER_SIGNOFF in (comment.get("body") or "")):
            return VERDICT_FINISHED, "merger commented this iteration"
    marks = MERGE_OUTCOME_LABELS & set(labels or [])
    if marks and (parse_generated_at(updated_at or "") or 0) >= since_epoch:
        return VERDICT_FINISHED, f"{sorted(marks)[0]} set this iteration"
    if mergeable is True:
        return VERDICT_FINISHED, "PR is MERGEABLE; nothing left to resolve"
    return VERDICT_ABANDONED, "no merger mark on the PR since dispatch"


def assess(claim_label, labels, comments, host_agent, since_epoch,
           open_prs=None, number=None, repo="engine", timeline=_TIMELINE_UNSET,
           home=None, pending_review=None):
    """(verdict, detail) for one target at exit. `claim_label` is the lane
    claim the dispatcher took for this pane (`<prefix><host>-<agent>`),
    `labels` the target's current label names, `comments` its comments since
    dispatch, `open_prs` the repo's open PRs when the label may ride one
    (None skips the coverage test). A parked PR still counts as coverage: the
    iteration produced a PR, so the work is on it, not in a worktree to
    salvage. `pending_review` is the summary of the journal a replay
    of the PR acts on, or None."""
    reason = declined_since(comments, host_agent, since_epoch)
    if reason is not None:
        return VERDICT_DECLINED, f"declined this iteration: {reason}"
    if pending_review and (f"{pending_review.get('host')}-{pending_review.get('agent')}"
                           == host_agent):
        return VERDICT_HANDOFF, (f"unpublished review on the head, {pending_review.get('edge')} "
                                 f"{pending_review.get('phase')}")
    if open_prs is not None and issue_pr_state(open_prs, str(number), repo) != "none":
        return VERDICT_FINISHED, f"an open PR references #{number}; {claim_label} rides it"
    if claim_label in (labels or []):
        return VERDICT_ABANDONED, f"{claim_label} still standing with no record of why"
    if timeline is _TIMELINE_UNSET:
        return VERDICT_FINISHED, f"{claim_label} released"
    if timeline is None:
        return VERDICT_UNKNOWN, "target timeline unavailable"
    progress = timeline_progress_since(timeline, since_epoch, home)
    if progress is _TIMELINE_UNREADABLE:
        return VERDICT_UNKNOWN, "target timeline unreadable"
    if progress is not None:
        return VERDICT_FINISHED, f"target timeline records {progress} since dispatch"
    return VERDICT_NOOP, "claim released without target progress"


def _load(path):
    if not path:
        return None
    with open(path, encoding="utf-8") as handle:
        return json.load(handle)


def label_names(labels):
    """GitHub spells labels as `{name}` objects on the REST issue and as
    strings in the scout's projections; accept both."""
    return [lbl.get("name", "") if isinstance(lbl, dict) else str(lbl)
            for lbl in labels or []]


def wait_receipt(state, target, agent, since):
    try:
        receipt = json.loads(fleet_decline.receipt_path(state, target, agent).read_text())
        return (receipt["target"] == target and receipt["agent"] == agent
                and receipt["time"] >= since)
    except (OSError, KeyError, ValueError, TypeError):
        return False


def main(argv):
    parser = argparse.ArgumentParser(prog="fleet_completion.py")
    sub = parser.add_subparsers(dest="cmd", required=True)
    a = sub.add_parser("assess",
                       help="print `<verdict>\\t<updated_at>\\t<detail>` for one target")
    a.add_argument("--claim-label", required=True,
                   help="the lane claim label the dispatcher took, `<prefix><host>-<agent>`")
    a.add_argument("--host-agent", required=True, help="`<host>-<agent>`")
    a.add_argument("--since", type=int, required=True, help="dispatch epoch")
    a.add_argument("--issue-json", required=True,
                   help="the REST issue object (labels + updated_at), "
                        "or a JSON array of labels")
    a.add_argument("--comments-json", required=True,
                   help="a JSON array of REST comment rows")
    a.add_argument("--timeline-json", default=None,
                   help="the paginated REST issue timeline, or JSON null when unavailable")
    a.add_argument("--prs-json", default=None,
                   help="open PRs as {number, headRefName, body, labels}; "
                        "for the kinds whose label rides a PR")
    a.add_argument("--pending-review-json", default=None,
                   help="`fleet_review_transaction.py pending` output for a `review` target")
    a.add_argument("--target")
    a.add_argument("--state-dir")
    a.add_argument("--number", default=None)
    a.add_argument("--repo", default="engine")
    a.add_argument("--kind", default=None,
                   help="`merge` selects the claimless contract (assess_merge)")
    a.add_argument("--pr-json", default=None,
                   help="the REST pull object (state, merged, mergeable); "
                        "`merge` only")
    args = parser.parse_args(argv[1:])
    if hasattr(sys.stdout, "reconfigure"):
        sys.stdout.reconfigure(newline="\n")
    issue = _load(args.issue_json)
    home = None
    if isinstance(issue, dict):
        labels, updated = issue.get("labels"), issue.get("updated_at") or ""
        home = issue.get("repository_url")
    else:
        labels, updated = issue, ""
    if args.target and wait_receipt(args.state_dir, args.target, args.host_agent, args.since):
        verdict, detail = VERDICT_DECLINED, "wait receipt"
    elif args.kind == "merge":
        pull = _load(args.pr_json) or {}
        verdict, detail = assess_merge(
            label_names(labels), _load(args.comments_json) or [],
            args.host_agent, args.since, updated_at=updated,
            state=pull.get("state") or "open", merged=bool(pull.get("merged")),
            mergeable=pull.get("mergeable"))
    else:
        timeline = (_load(args.timeline_json) if args.timeline_json
                    else _TIMELINE_UNSET)
        verdict, detail = assess(
            args.claim_label, label_names(labels), _load(args.comments_json) or [],
            args.host_agent, args.since, open_prs=_load(args.prs_json),
            number=args.number, repo=args.repo, timeline=timeline, home=home,
            pending_review=_load(args.pending_review_json))
    print(f"{verdict}\t{updated}\t{detail}")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
