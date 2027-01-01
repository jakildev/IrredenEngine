"""Shared "may this lane launch on this target?" label rules for the fleet.

The scout elects review, plan-review and merge candidates from a snapshot; the
dispatcher launches on them later. Both read the rules here, so a candidate is
judged the same way when it is elected and when it is launched:

  * `fleet-state-scout` imports the label sets and `review_refusal()`.
  * `fleet-claim review-claim` runs the `review` / `planreview` arm on every
    live label read it makes: before it adds a label, and again on each read
    that confirms the claim.
  * `fleet-dispatcher` runs the `merge` arm on the live pull request, since the
    merger lane takes no claim, every arm with `--parking` before its dispatch
    cap parks a target for the human, and every arm again on the labels its
    decline-wait check reads, the last reading before a launch. That one also
    names the launching pane's own claim (`--holder`), which must still be live.

CLI: reads a target's `{state, labels}` document from stdin (`gh pr|issue view
--json state,labels`, or what `fleet_decline.py check` prints), or with `--names`
the label names of an open target, one per line. Prints the reason and exits
`STALE_EXIT` for a target whose work is settled, `HELD_EXIT` for one that only a
live claim bars, so it can become eligible again with no other change. Exit 0 is
the only "launch"; any other status (an incomplete document, a crash) means the
target could not be judged, and is never evidence of either.
"""

import argparse
import json
import re
import sys

import fleet_decline

STALE_EXIT = 4
UNREADABLE_EXIT = 5
HELD_EXIT = 6

SONNET_LANE = "sonnet-reviewer"
OPUS_LANE = "opus-reviewer"

REVIEW_VERDICT_LABELS = frozenset({
    "fleet:approved", "fleet:needs-fix", "fleet:has-nits",
})
REVIEW_SKIP_LABELS = frozenset({
    "fleet:wip", "human:wip", "fleet:merger-cooldown", "human:needs-fix",
    "fleet:semantic-conflict", "fleet:design-blocked",
    # Worker is amending the PR for the human's concerns; the diff
    # the reviewer sees is in flux. Re-evaluate once fleet:changes-made
    # appears (which RECHECK_LABELS picks up).
    "fleet:human-amending",
    # Parked in an epic-steward proposal package — the PR's open design
    # question is queued on the umbrella for the human/architect; reviewing
    # the in-flux diff is wasted work until design-unblock clears it.
    "fleet:design-proposed",
    # A PR whose verdict was deferred to a follow-up issue, or that requires
    # manual human action. Re-reviewing would re-flag needs-fix indefinitely;
    # skip until the human acts and the label is cleared. Note: the merger's
    # _merger_action_signal does NOT skip fleet:human-deferred (an approved
    # deferred PR is still mergeable) — this skip is reviewer-only.
    "fleet:human-deferred", "fleet:needs-human",
    # Blocked on a gated self-config edit no agent can push (role-*.md /
    # .claude/agents/* / SKILL.md). Human-only; every picker skips it
    # unconditionally — see _merger_action_signal and project_worker. Unlike
    # fleet:human-deferred this is NOT mergeable-by-the-merger: the conflict
    # itself sits in the gated file, so a human must resolve before merge.
    "fleet:gated",
    # Complete, but parked behind an open blocker named in the PR's own
    # `Parked-until: #N` line. Re-reviewing the unchanged head every tick
    # re-stamps a fleet verdict tier, which WORKER_SKIP_LABELS below then
    # re-declines — an unbounded review/decline cycle with no diff change
    # and no blocker change. Resume signal is `fleet-claim reconcile`'s
    # auto-un-park removing the label once the blocker closes.
    "fleet:awaiting-infra",
    "fleet:needs-perf-capture",
})
# Dynamic per-host claim prefixes that also bar reviewer pickup. A worker
# amending a fleet:needs-fix PR holds fleet:amending-<host>-<agent> (minted
# by `fleet-claim amending-claim`) for the whole fix; reviewers must not
# review a diff mid-amend. Same intent as the static fleet:human-amending
# above, but host-suffixed so the label doubles as an atomic fixer-vs-fixer
# claim. Released alongside fleet:changes-made, which re-triggers review via
# RECHECK_LABELS.
REVIEW_SKIP_PREFIXES = ("fleet:amending-",)
RECHECK_LABELS = frozenset({"human:re-review", "fleet:changes-made"})

# Only an explicit escalation wakes the opus-reviewer for PR work. Author-facing
# verdict labels belong to the feedback lane, while ordinary re-reviews belong
# to the sonnet lane via RECHECK_LABELS. The opus reviewer clears this marker in
# its verdict swap, so a handled escalation drops back out of the projection.
OPUS_REVIEWER_FLAG_LABELS = frozenset({"fleet:needs-opus-recheck"})

# Gate labels that take an issue out of fleet *planning/dispatch* rotation:
# human:owned (de-queued), human:wip (human is on it), human:no-plan and its
# agent-applied twin fleet:no-plan (queue directly, never plan), and
# fleet:needs-human (parked: the fleet cannot proceed until a human acts). A
# needs-plan or plan-review issue carrying any of these is not worker-actionable,
# so the worker slice and the review projections drop it rather than waking a
# no-op iteration on it.
#
# fleet:needs-human is the planner's park. An issue whose *unplannability*
# no later planner can resolve — premise refuted, target code absent from master,
# parent design-blocked, direction disagreement — keeps fleet:needs-plan (which is
# still true) and gains this label, so the human routes it. Without the gate the
# lane head is re-dispatched every tick to reach the same verdict. The scout's
# fetch_needs_plan still returns a parked issue: state.json is the full
# cross-host record and the projections do the filtering.
#
# Consequence, intended: the set also gates plan_review (project_opus_reviewer /
# slice_opus_reviewer), so an issue parked mid-vet leaves that lane too. A parked
# plan should not be vetted — the routing decision precedes the rigor question.
HUMAN_GATE_LABELS = frozenset({"human:owned", "human:wip", "human:no-plan",
                               "fleet:no-plan", "fleet:needs-human"})
PLAN_REVIEW_LABEL = "fleet:plan-review"

REBASE_SKIP_LABEL_RE = re.compile(
    r"fleet:semantic-conflict|fleet:wip|human:wip|fleet:needs-fix|"
    r"human:needs-fix|human:blocker|human:re-review|fleet:design-blocked|"
    r"fleet:amending-|fleet:claim-|"
    r"fleet:needs-info|fleet:fork-of-other-pr|fleet:needs-human|"
    r"fleet:needs-perf-capture"
)

# The labels that park a PR away from the merger entirely. The cross-host
# smoke labels (`_SMOKE_PENDING_LABELS`) are deliberately NOT here: the human
# merges without waiting for smoke, and a conflicting head must change before
# anything merges, so a pending smoke never holds conflict work.
# The scout's `_merger_action_signal` still keeps a smoke-pending PR off `merge-ready`.
MERGER_PROJECTION_SKIP_LABELS = frozenset({
    "fleet:wip", "human:wip",
    "fleet:fork-of-other-pr", "fleet:design-blocked",
    # Parked by the epic-steward pending a proposal answer on the
    # umbrella — same not-the-merger's-business semantics as
    # design-blocked; design-unblock re-surfaces it.
    "fleet:design-proposed",
    "fleet:needs-info",
    # Blocked on a gated self-config edit no agent can push. The
    # conflict itself is in the gated file, so the merger can never
    # resolve or merge it — skip unconditionally (human-only). This is
    # the merger-side counterpart of fleet:human-deferred's deliberate
    # NON-skip (see the scout's _merger_action_signal): human-deferred marks an
    # *approved, still-mergeable* PR; fleet:gated marks one a human must
    # touch before it can merge.
    "fleet:gated",
    # Human-owes-a-fix labels — mirror role-merger.md step 3. NOT
    # `FEEDBACK_LABELS`: that set carries `fleet:has-nits` (an
    # approved+has-nits PR is still merge-ready, so the merger must
    # see it) and omits `human:re-review` (a reviewer concern that
    # IS the merger's cue to skip). Hand-list the four deliberately.
    "human:needs-fix", "human:blocker",
    "fleet:needs-fix", "human:re-review",
    # The dispatch circuit breaker's park (fleet-dispatcher park_target):
    # re-entry is the human removing the label, not the merger re-finding
    # the same target on the next projection.
    "fleet:needs-human",
    "fleet:needs-perf-capture",
})
# The LLM merger pass's own skip set (role-merger.md step 3) on top of the
# projection's: a PR another lane is rewriting, or one already handed to the
# worker as a semantic conflict, is never a merge target. The projection's
# stack-root wake shares only the mutation-claim prefixes: semantic-conflict
# is merger-set state and must not move its hash.
MERGER_LLM_SKIP_LABELS = frozenset({"fleet:semantic-conflict"})
MERGER_LLM_SKIP_PREFIXES = ("fleet:amending-", "fleet:claim-")


def review_skip_label(labels):
    """The label that bars either reviewer lane from the PR, or None: an
    exact-name skip label or a dynamic per-host claim (fleet:amending-*)."""
    for label in sorted(labels):
        if label in REVIEW_SKIP_LABELS or label.startswith(REVIEW_SKIP_PREFIXES):
            return label
    return None


def review_refusal(labels, lane):
    """Why `labels` give `lane` no review to do, or None when they do. The lane
    decides, not the model class: one class can run in either lane."""
    if lane not in (SONNET_LANE, OPUS_LANE):
        raise ValueError(f"no review rules for lane {lane!r}")
    skip = review_skip_label(labels)
    if skip:
        return f"live label [{skip}] bars review"
    escalated = sorted(labels & OPUS_REVIEWER_FLAG_LABELS)
    if lane == OPUS_LANE:
        if escalated:
            return None
        return f"required label [{', '.join(sorted(OPUS_REVIEWER_FLAG_LABELS))}] is not live"
    # Re-review triggers override every standing-state check below.
    if labels & RECHECK_LABELS:
        return None
    # An escalated PR carries no verdict label BY DESIGN (the sonnet edge sets
    # none; the opus verdict swap is what does), so "no verdict" is not
    # "unreviewed" here. Admitting it re-elects the same head every tick for a
    # full sonnet pass that ends in the same escalation. The opus lane owns it
    # until an author push re-adds a RECHECK label.
    if escalated:
        return f"live label [{escalated[0]}] leaves the review to {OPUS_LANE}"
    verdicts = sorted(labels & REVIEW_VERDICT_LABELS)
    if verdicts:
        return f"live verdict label [{verdicts[0]}] and no re-review label"
    return None


def plan_review_refusal(labels):
    gates = sorted(labels & HUMAN_GATE_LABELS)
    if gates:
        return f"live label [{gates[0]}] bars plan review"
    if PLAN_REVIEW_LABEL not in labels:
        return f"required label [{PLAN_REVIEW_LABEL}] is not live"
    return None


def merge_refusal(labels):
    """Why `labels` bar the LLM merger pass, or None. Tier-0's own gate counts
    too: a target it would skip today is one it would no longer name."""
    for label in sorted(labels):
        if (label in MERGER_PROJECTION_SKIP_LABELS or label in MERGER_LLM_SKIP_LABELS
                or label.startswith(MERGER_LLM_SKIP_PREFIXES)
                or REBASE_SKIP_LABEL_RE.search(label)):
            return f"live label [{label}] bars the merger"
    return None


def without_claims(labels):
    """`labels` as they stand once every live claim is released."""
    return {label for label in labels if not label.startswith(fleet_decline.CLAIMS)}


def park_refusal(labels):
    """The live claim that makes a target its holder's work, so not one to park
    for the human, or None. A launch does not ask this: the claim itself settles
    ownership there, and can take over from a dead holder."""
    for label in sorted(labels):
        if label.startswith(fleet_decline.CLAIMS):
            return f"live claim [{label}] holds the target"
    return None


def ownership_refusal(labels, holder):
    """Why the pane that took the claim label `holder` no longer owns the
    target, or None. Another claim beside it is no loss: a claim is granted to a
    sole holder, so a later claimant that sees it withdraws."""
    if holder in labels:
        return None
    taken = park_refusal(labels)
    return f"own claim [{holder}] is no longer live" + (f"; {taken}" if taken else "")


def refusal(kind, state, labels, lane=None, parking=False, holder=None):
    """(exit status, reason) for a `kind` target that may not launch, or be
    parked when `parking`; (0, None) when it may. `holder` is the claim label
    the launch relies on, once one is taken. A settled reason outranks a claim:
    releasing the claim would not make that target eligible."""
    def lane_refusal(names):
        if kind == "review":
            return review_refusal(names, lane)
        if kind == "planreview":
            return plan_review_refusal(names)
        return merge_refusal(names)

    if state != "OPEN":
        return STALE_EXIT, f"live state is {state}"
    settled = lane_refusal(without_claims(labels))
    if settled:
        return STALE_EXIT, settled
    held = (lane_refusal(labels) or (park_refusal(labels) if parking else None)
            or (ownership_refusal(labels, holder) if holder else None))
    return (HELD_EXIT, held) if held else (0, None)


def read_document(text):
    """(state, labels) from `gh pr|issue view --json state,labels`. Raises ValueError
    unless both fields are complete, so a partial read is never an empty
    label set."""
    document = json.loads(text)
    if not isinstance(document, dict):
        raise ValueError("the document is not an object")
    state, rows = document.get("state"), document.get("labels")
    if not isinstance(state, str) or not state:
        raise ValueError("the document has no state")
    if not isinstance(rows, list):
        raise ValueError("the document has no label list")
    names = [row.get("name") if isinstance(row, dict) else None for row in rows]
    if not all(isinstance(name, str) and name for name in names):
        raise ValueError("a label has no name")
    return state, set(names)


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("kind", choices=("review", "planreview", "merge"))
    parser.add_argument("--lane", choices=(SONNET_LANE, OPUS_LANE))
    parser.add_argument("--parking", action="store_true",
                        help="also refuse a target that a live claim holds")
    parser.add_argument("--holder", metavar="LABEL",
                        help="also refuse a target that no longer carries this claim label")
    parser.add_argument("--names", action="store_true",
                        help="stdin is an open target's label names, one per line")
    args = parser.parse_args(argv)
    if args.kind == "review" and not args.lane:
        parser.error("review requires --lane")
    try:
        text = sys.stdin.read()
        state, labels = ("OPEN", set(text.splitlines())) if args.names else read_document(text)
    except ValueError as exc:
        print(f"live labels unreadable: {exc}")
        return UNREADABLE_EXIT
    status, reason = refusal(args.kind, state, labels, args.lane, args.parking, args.holder)
    if reason:
        print(reason)
    return status


if __name__ == "__main__":
    sys.exit(main())
