"""Shared "is this PR safe to stack a new task on?" predicate for the fleet.

The stackable-blocked fallback tier lets a worker claim a task whose single
blocker still has an open PR, basing the new branch on that PR's head so the
diff stays isolated. Two surfaces decide which bases are eligible:

  * `fleet-state-scout` OFFERS a base by attaching `stackable_blocker_pr`
    to a queued task (`enrich_stackable_blocker_prs`).
  * `fleet-claim claim --stackable-on <pr>` ACCEPTS a base, re-verifying it
    live at claim time.

Both must reject a base that isn't safe to stack on, and they must agree: an
OPEN-but-WIP, OPEN-but-`design-unblocked`, OPEN-but-amending
(`fleet:amending-<host>-<agent>`), or OPEN empty claim-commit skeleton base
is half-built or in flux, and a worker stacked on it folds that state into its
diff or conflicts against it. Both surfaces call `unsafe_base_reason()`, so
the offer and the accept can't drift. The label vocabulary mirrors the
scout's reviewer-skip / design-block sets (a base in any of those states is
mid-flux for the same reasons a reviewer would skip it) but is kept
purpose-named here so the two concerns can evolve independently.

Neither surface gates on ancestry containment: a native stack self-heals a
base that is missing a merged blocker via `gh stack sync` / the server-side
cascade.

Stdlib only — imported by `fleet-state-scout` (pure Python) and by
`fleet-claim` (bash, via an inline `python3` block through `FLEET_LIB_DIR`),
exactly like `fleet_branch_match.py`.
"""

# A base PR carrying any of these labels is in a non-stackable state. The
# discriminator is whether the base's HEAD DIFF is moving. A WIP, amending, or
# design-UNBLOCKED PR is being actively rewritten, so a stack on it would fold
# in or conflict against shifting code. The FROZEN-design states
# (design-blocked / -proposed / -escalated) are the opposite: the worker hit a
# question, escalated, and walked away, so the diff is parked and stable — a
# fine base to stack on (a non-approved base is OK; only WIP/active-rework must
# be gone). If the eventual design answer reworks the base, the native stack
# cascade (`gh stack sync` / server-side rebase) propagates it — the normal
# stacked-PR maintenance path. So the frozen-design labels are deliberately
# NOT rejected here.
#
# `fleet:awaiting-base` is NOT rejected either, for the same reason. It
# states that the base's OWN base has not merged yet — a fact about the base's
# base, not about its head diff, which is typically approved and parked.
# `role-merger.md` mints it on every stacked PR whose base is still open, i.e.
# on this tier's whole population for its entire pre-merge life, so rejecting
# it forbids stacking deeper than one level — silently, since neither surface
# reports a withheld offer (the task just projects free-and-unblocked, with no
# base). Do not re-add it on a "retired / inert legacy label" reading: the
# minting site is live.
NOT_STACKABLE_BASE_LABELS = frozenset({
    # Work-in-progress / mid-amend — the head diff will move under the stack.
    "fleet:wip", "human:wip", "fleet:human-amending", "fleet:merger-cooldown",
    # Architect responded and the worker is resuming the rework — the head diff
    # is about to move, like WIP. (The frozen design states — design-blocked /
    # -proposed / -escalated — are intentionally absent: stable diff, stackable.)
    "fleet:design-unblocked",
    # Pending merger rebase — diff against master is meaningless until resolved;
    # stacking would create a two-rebase chain when the conflict is resolved.
    "fleet:semantic-conflict",
    # Reviewer is holding the child's verdict until the upstream PR is approved,
    # so the base can still be sent back for rework by that upstream verdict.
    "fleet:awaiting-upstream-review",
    # Not the author's own work: the branch carries commits inherited from
    # another open PR, so a stack on it re-parents a foreign prefix the upstream
    # author may rewrite. `role-merger.md` mints this one live too — it stays
    # rejected on the grounds above, not as legacy safety.
    "fleet:fork-of-other-pr",
})

# Dynamic per-host amend claim (`fleet:amending-<host>-<agent>`) — a worker is
# actively rewriting this PR for feedback, so the head is mid-flux. Matched by
# prefix, mirroring `fleet_launch_admission.REVIEW_SKIP_PREFIXES`.
NOT_STACKABLE_BASE_PREFIXES = ("fleet:amending-",)


def unsafe_base_reason(labels, changed_files=None):
    """Return a short human-readable reason a PR is NOT a safe stack base, or
    None when it is safe.

    `labels` — iterable of the base PR's label names.
    `changed_files` — the base PR's changed-file paths when known, or None when
        unknown (the caller couldn't determine them, e.g. a scout cache miss).
        An empty *known* list ([]) is an empty claim-commit-only skeleton and is
        rejected; None (unknown) is NOT treated as empty — the caller decides
        how to handle an unverifiable base (the scout safely omits the offer;
        the claim gate refuses before ever calling with None).
    """
    labels = set(labels or ())

    hit = labels & NOT_STACKABLE_BASE_LABELS
    if hit:
        return sorted(hit)[0]

    for label in sorted(labels):
        for prefix in NOT_STACKABLE_BASE_PREFIXES:
            if label.startswith(prefix):
                return label

    if changed_files is not None and len(changed_files) == 0:
        return "empty claim-commit"

    return None


def orphaned_merged_base(pr, repo_prs, open_stacks):
    """Classify an open PR whose feature-branch base may already be merged.

    Returns ``{"state": "orphan", "parent": <merged PR>}`` only when the
    child is absent from every open native stack, no open PR owns its base
    branch, and the newest PR on that branch is merged. Invalid or unreadable
    inputs return ``{"state": "unknown"}``; every other shape is clean.
    """
    if not isinstance(pr, dict) or not isinstance(repo_prs, list) \
            or not isinstance(open_stacks, list):
        return {"state": "unknown"}

    if pr.get("state", "OPEN") != "OPEN":
        return {"state": "clean"}
    base = pr.get("baseRefName") or "master"
    if base == "master":
        return {"state": "clean"}

    child_number = pr.get("number")
    try:
        child_number = int(child_number)
    except (TypeError, ValueError):
        return {"state": "unknown"}

    for stack in open_stacks:
        if not isinstance(stack, dict):
            return {"state": "unknown"}
        if not stack.get("open"):
            continue
        members = stack.get("pull_requests")
        if not isinstance(members, list):
            return {"state": "unknown"}
        if any(isinstance(member, dict)
               and member.get("number") == child_number for member in members):
            return {"state": "clean"}

    base_prs = [candidate for candidate in repo_prs
                if isinstance(candidate, dict)
                and candidate.get("headRefName") == base]
    if any(candidate.get("state") == "OPEN" for candidate in base_prs):
        return {"state": "clean"}
    merged = [candidate for candidate in base_prs
              if candidate.get("state") == "MERGED"]
    if not merged:
        return {"state": "clean"}
    try:
        parent = max(merged, key=lambda candidate: int(candidate.get("number", 0)))
    except (TypeError, ValueError):
        return {"state": "unknown"}
    if not parent.get("headRefOid"):
        return {"state": "unknown"}
    return {"state": "orphan", "parent": parent}


def needs_orphan_check(pr, open_prs, skip_labels, open_parent_heads=None):
    """Return whether tier-0 should live-check a possible orphaned child."""
    if not isinstance(pr, dict) or not isinstance(open_prs, list):
        return False
    labels = set(pr.get("labels") or ())
    if "fleet:approved" not in labels or labels & skip_labels:
        return False
    base = pr.get("baseRefName") or "master"
    if base == "master":
        return False
    if open_parent_heads is not None:
        return base not in open_parent_heads
    return not any(
        isinstance(candidate, dict)
        and candidate.get("headRefName") == base
        and candidate.get("state", "OPEN") == "OPEN"
        for candidate in open_prs
    )
