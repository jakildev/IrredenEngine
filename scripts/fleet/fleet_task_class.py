"""fleet_task_class.py — pick the model class + effort for a worker dispatch.

The dispatcher can't change a claude process's model or effort after launch,
so per-task model routing has to be resolved *before* the iteration starts.
This module reads a worker lane's projection slice (written every scout tick
to ~/.fleet/state/projections/<role>.json) and answers: which model class
should the next iteration for this lane launch with, and at what effort?

Resolution order is the dispatch priority; a worker handed a target works
that target regardless of its own in-iteration step order:

  1. semantic-conflict PRs — always opus: judging two sides' intent in a
                      conflicted rebase is opus-tier work (role-worker step
                      1c), and a conflicted PR holds up every merge queued
                      behind it, so conflicts outrank feedback and tasks.
                      The scout pre-filters the slice's
                      ``semantic_conflict_prs[]`` (CONFLICTING-gated,
                      step-1c label exclusions, fleet:resolving-* unclaimed,
                      stacked-child-deferred), so every entry counts.
  2. feedback PRs   — class from review severity: ``fleet:fable`` on the PR
                      routes the fix to fable (reviewer judged the approach
                      itself wrong; fable is opus+ so it also serves a
                      fable-tagged design-unblocked resume — checked first),
                      or to opus while Fable's usage window is walled
                      (``FABLE_WALLED``) so a fix never waits out a weekly
                      reset;
                      ``fleet:design-unblocked`` otherwise routes to opus
                      (tier-4 resume is opus+-only work); a blocking label
                      (``fleet:needs-fix`` / ``human:needs-fix`` /
                      ``human:blocker``) routes to opus; nits-only feedback
                      routes to sonnet.
  3. open tasks     — the oldest claimable task's class (slices are sorted
                      by issue number; ``model`` comes from the
                      fleet:fable/opus/sonnet labels via the scout).
  4. needs_plan     — the plan inherits the TASK's own class (label, else
                      ``**Model:**``; see `_plan_class`): sonnet light-plans
                      and self-queues, fable buys an architect-tier plan
                      (falling back to opus when the fable cap is saturated so
                      planning never stalls behind a long fable implementation
                      iteration), and everything else plans at opus.

Effort: the task's ``**Effort:**`` field when present (scout validates it),
else the class default below. Work dispatches (feedback, conflicts, tasks)
default to ``high`` for every class — the Claude 5-family models are tuned
for ``high``; opt a task up via ``**Effort:**`` only where the extra depth
has earned it. Planning dispatches keep ``xhigh`` (``PLAN_EFFORT``): plans
are the fleet's design surface, the same reason the architect panes run
xhigh.

``fable_blocked`` is falsy (fable servable), truthy (the concurrency cap is
saturated), or ``FABLE_WALLED`` (Fable's usage window is at its wall — truthy,
so everything a saturated cap does applies, and feedback fixes degrade too).
The CLI spells these ``0`` / ``1`` / ``walled``.

The fable concurrency cap is enforced here by *skipping* fable items when
the cap is reached — the lane then serves its next non-fable item instead
of idling. When the only work left is non-actionable — cap-blocked fable,
tasks already covered by an open implementation PR (``inflight_pr``),
a ``blocked`` task with no valid stackable base (the scout left off
``stackable_blocker_pr`` because the blocker has no open PR or only a
parked/conflicting one), or backend-specific tasks this host can't run
(``needs_gl_host`` on a Metal-only host) — the verdict is ``defer``
(keep the trigger, dispatch nothing) rather than an empty result, so the
dispatcher doesn't burn an iteration on a lane whose only work a fresh
worker would refuse.

Output protocol (one line on stdout, consumed by fleet-dispatcher):

  ``<class> <effort> <more> <count> <plan>``
                                  — dispatch this class; ``more`` is 1 when
                                  claimable items of a *different* class
                                  remain (keep the trigger so the next tick
                                  serves them), else 0; ``count`` is the number
                                  of claimable items OF THIS CLASS right now, so
                                  the dispatcher can cap its fan-out at one
                                  worker per claimable item instead of one per
                                  idle pane; ``plan`` is 1 when that count
                                  includes the class's needs-plan yield (kept
                                  for the --resolve-class print; the
                                  dispatcher takes every claim through
                                  ``--pick``, planning included).
  ``defer``                     — queue isn't empty but nothing is claimable
                                  right now (only cap-blocked fable, tasks with
                                  an open implementation PR, a `blocked` task
                                  with no valid stackable base, or GL-only tasks
                                  on a non-GL host). Keep the trigger; dispatch
                                  nothing.
  (empty)                       — nothing class-routable in the slice; the
                                  dispatcher falls back to the lane default
                                  (this path covers reservation resumes and
                                  a missing/stale slice).

A second CLI mode, ``--pick <slice.json> <class> <fable-blocked 0|1|walled>
[lane-default]``, prints the ordered dispatch targets for one worker class —
``<kind>:<repo>:<N>[:<extra>]`` lines, every claimable work item of that class
in pickup order, then its planning candidates (``plan:<repo>:<N>``). Its
sibling ``--pick-role <slice.json> <role>`` does the same for the reviewer and
smoke lanes from their own slices. The dispatcher walks these taking each
item's lane claim until one is granted; that item becomes the dispatch's
target (fleet-dispatcher assign_for_pane).

A third CLI mode, ``--smoke-check <smoke-worker-slice.json>``, prints one
``<repo>:<number>`` line per PR in the slice's ``smoke_pending_prs`` whose
pending smoke label names THIS host (`HOST_SMOKE_LABELS` / `smoke_pr_for_host`);
the slice spans both repos, so the bare number is ambiguous. Empty output
means this host owes no smoke work, and the dispatcher stands the lane down
instead of spending a pane on another host's backlog.

``--liveness-targets <slice.json> <role>`` is the scout's read-only view of
one dispatch lane. It prints JSON with the targets the dispatcher can claim
and the targets withheld only by host-local decline memory or sweep cooldown,
including each hold's reason and expiry.

``--overdue-plans <worker-slice.json> <fable-blocked 0|1|walled>`` prints one
``<target> <class> <effort> <wait-secs>`` line per planning target that has
been plannable longer than the bound, longest wait first (`overdue_plans`).
It changes neither the election nor ``--pick``: the dispatcher decides when
one of these goes ahead of the order above.

``--plan-effort <class>`` prints the `PLAN_EFFORT` of that class. An election
carries its first candidate's effort only, so the dispatcher reads a planning
target's own effort here when a pane takes one.

Environment: ``FLEET_WORKER_HOST_PINNED_ONLY=1`` (exported by fleet-dispatcher
from ``~/.fleet/fleet-up.conf``) narrows the worker lane to items pinned to
this host — see `HOST_PINNED_ONLY_ENV` — for a satellite host that covers
only the work no other host can do. ``FLEET_PLAN_WAIT_BOUND_SECONDS`` (same
source) is the bound ``--overdue-plans`` applies.
"""

import calendar
import json
import os
import platform
import sys
import time

import fleet_decline
import fleet_runtime

# Work-dispatch effort defaults — `high` across the board. The Claude
# 5-family models default to effort `high`, and xhigh buys measurable gains
# only on design-shaped work; a task that needs more carries its own
# `**Effort:**` field (validated by the scout, honored in `_class_effort`).
CLASS_DEFAULT_EFFORT = {"fable": "high", "opus": "high", "sonnet": "high"}

# Planning-dispatch effort. Plan authoring is the fleet's design surface
# (the same reason the architect panes run xhigh), so fable/opus planning
# keeps xhigh; the sonnet light-plan lane is mechanical by construction.
PLAN_EFFORT = {"fable": "xhigh", "opus": "xhigh", "sonnet": "high"}

# `fable_blocked` value meaning the Fable usage window, not the cap, blocks
# the class. Truthy on purpose: a walled class is also a blocked one.
FABLE_WALLED = "walled"


def parse_fable_blocked(arg):
    """CLI spelling (`0` / `1` / `walled`) -> False / True / FABLE_WALLED."""
    if arg == FABLE_WALLED:
        return FABLE_WALLED
    return arg == "1"


# Review-severity labels that make a feedback fix opus-class. Nits-only
# feedback (fleet:has-nits) stays sonnet.
FEEDBACK_BLOCKING_LABELS = {"human:needs-fix", "human:blocker", "fleet:needs-fix"}

# Hosts that can build/run/verify the OpenGL backend. macOS GL is 4.1 < the
# shaders' required 4.5, so a Metal-only host genuinely cannot do GL work; a
# `fleet:needs-gl-host` task (scout field `needs_gl_host`) is unclaimable there
# and dispatching to it is a guaranteed no-op.
GL_CAPABLE_HOSTS = {"linux", "windows"}

# The raw label behind that scout field. PR records carry labels but no derived
# `needs_gl_host`, so the feedback dimension of the gate matches on this.
GL_HOST_LABEL = "fleet:needs-gl-host"

# The macOS counterpart: a one-OS residual pin (host key `mac`), stamped on a
# PR by whoever knows the remaining work is Metal/macOS-only. It overrides a
# derived `needs_host` — the label describes the residual, the derived pin the
# task — and it has no backend-symmetric narrowing, since it names an OS, not
# a backend two OSes share.
MACOS_HOST_LABEL = "fleet:needs-macos-host"

# Hosts that can build/run/verify the Metal backend — the narrowing side of the
# gate above. A `fleet:backend-symmetric` task must be fixed in both a
# `.glsl` and its `.metal` twin, so a Metal host can author both halves,
# compile-verify both, and natively run + visually verify the Metal one; the GL
# runtime residual rides the reviewer-stamped `fleet:needs-{linux,windows}-smoke`
# lane. The discriminator opens ONLY the mac door: an unrecognized host still
# refuses, matching `_current_host`'s fail-closed stance. Deliberately no
# `BACKEND_SYMMETRIC_LABEL` constant mirroring `GL_HOST_LABEL`:
# `_host_incompatible` matches the scout-stamped `backend_symmetric` task
# field, never the raw label on a record.
METAL_CAPABLE_HOSTS = {"mac"}

# Smoke validation is the one lane whose work is *definitionally* host-specific:
# only a native-Windows host can clear `fleet:needs-windows-smoke`. The scout's
# smoke projection is host-agnostic on purpose — it is the cross-host record of
# every repo's outstanding smoke debt — so the host dimension is
# applied dispatch-side instead, the same layer `_host_incompatible` gates the
# task and feedback-PR lanes at. Without it, a standing Windows-pending set
# has every non-Windows host dispatching no-op smoke panes on every projection
# change.
#
# Keys are `_current_host()` host keys. The host detectors agree but the
# spellings differ: the `mac` host key maps to a `macos` label, and this map is
# the single place the two vocabularies meet. An unrecognized host key resolves
# to no label at all — fail-closed, matching `_host_incompatible`'s stance on
# `unknown`.
#
# `fleet-state-scout`'s `_SMOKE_PENDING_LABELS` holds the same three labels as a
# flat set — the host-agnostic half, which is what makes the projection readable
# from any host. A new smoke host needs an entry in both.
#
# Keep in sync with the inlined copy in `fleet-up`'s bootstrap heredoc, which
# cannot import this module (see `smoke_pr_for_host`).
HOST_SMOKE_LABELS = {
    "linux": "fleet:needs-linux-smoke",
    "mac": "fleet:needs-macos-smoke",
    "windows": "fleet:needs-windows-smoke",
}


# Satellite-host mode for the worker lane. A host that exists to cover work
# only it can do — the native-Windows box that the ship-platform smoke and
# `**Host:** windows` tasks need, while the operator uses it interactively for
# everything else — sets this to `1` in `~/.fleet/fleet-up.conf`
# (fleet-dispatcher exports it into this module's environment). The lane then
# elects ONLY items pinned to this host: tasks and feedback PRs whose
# `needs_host` (scout-derived from the `**Host:**` body field, inherited by a
# feedback PR from its Closes issue) names this host, a
# `fleet:needs-macos-host` PR on mac, or a GL-host item (`needs_gl_host` on a
# task, `fleet:needs-gl-host` on a PR) with no finer OS pin on a GL-capable
# host. The GL label names a host class the Metal fleet refuses outright, so
# a GL satellite is that work's only taker; an OS pin on the same item is
# finer and still wins (a linux-pinned GL task is not windows work).
# Semantic-conflict PRs and needs-plan issues carry no host and are never
# host-specific work, so the mode skips them outright. Everything unpinned
# stays for the primary fleet.
#
# The filter lives in `_candidates`, the one seam `resolve` (class election)
# and `pick` (the dispatcher's claim walk) both read, so a satellite can never
# be handed an unpinned target. With nothing pinned claimable, `resolve` falls
# through to '' exactly as an empty slice does, and the dispatcher's
# lane-default gate stands the lane down (or resumes a reservation, which is
# a pane's own interrupted task, never a fresh claim). Fail-closed on an
# `unknown` host: nothing is pinned to a host that has no key.
HOST_PINNED_ONLY_ENV = "FLEET_WORKER_HOST_PINNED_ONLY"


def _host_pinned_only():
    return os.environ.get(HOST_PINNED_ONLY_ENV, "").strip() == "1"


def _required_host(item):
    """The one host an item is pinned to (`mac` | `linux` | `windows`), or
    None when it is unpinned. The macOS residual label wins over the derived
    field, the same precedence `_host_incompatible` applies."""
    if MACOS_HOST_LABEL in (item.get("labels") or []):
        return "mac"
    return item.get("needs_host") or None


def _needs_gl_host(item):
    """True when the item needs an OpenGL-4.5 host. Reads both record shapes
    the slice carries: the scout derives `needs_gl_host` on TASK records,
    while PR records (`_slice_pr_with_repo`) carry only raw `labels`."""
    return (bool(item.get("needs_gl_host"))
            or GL_HOST_LABEL in (item.get("labels") or []))


def _pinned_to_host(item, host):
    if host == "unknown":
        return False
    required = _required_host(item)
    if required:
        return required == host
    return _needs_gl_host(item) and host in GL_CAPABLE_HOSTS


def smoke_pr_for_host(labels, host):
    """True when a smoke-pending PR's label names ``host``.

    `fleet-up`'s bootstrap heredoc carries an inlined copy of this predicate
    rather than importing it: that heredoc is a standalone `python3 - <<'PY'`
    running under `|| true`, so an ImportError from sys.path plumbing would be
    swallowed and kill the bootstrap trigger for *every* role at once — the
    same reason `_current_host` is itself inlined rather than imported.
    `fleet-dispatcher` reaches this one through the
    ``--smoke-check`` CLI arm in `main`, the seam it already uses for
    ``--pick``.
    """
    want = HOST_SMOKE_LABELS.get(host)
    return bool(want) and want in (labels or [])


def smoke_prs_for_host(prs, host):
    """The subset of a smoke slice's ``smoke_pending_prs`` this host can serve."""
    return [pr for pr in (prs or []) if smoke_pr_for_host(pr.get("labels"), host)]


def _current_host():
    # Canonical host key (mac | linux | windows | unknown), mirroring
    # fleet-claim's host_from_uname/derive_host: the FLEET_TEST_HOST seam plus
    # the same uname mapping (MINGW*/MSYS*/CYGWIN*/Windows* all = windows).
    # Inlined rather than imported — module resolution across the scout's ~/bin
    # symlink vs the dispatcher's FLEET_LIB_DIR is fragile, and
    # fleet-claim's mapping is bash. Fail-closed: an unrecognized host is
    # "unknown" (treated as not GL-capable); real dispatch hosts are always
    # mac/linux/windows.
    override = os.environ.get("FLEET_TEST_HOST")
    if override:
        return override
    sysname = platform.system()
    if sysname == "Darwin":
        return "mac"
    if sysname == "Linux":
        return "linux"
    if sysname.startswith(("Windows", "MINGW", "MSYS", "CYGWIN")):
        return "windows"
    return "unknown"


def _host_incompatible(item, host):
    # An item the body pins to ONE OS (`needs_host`, scout-derived on task
    # records, and inherited from the closed issue on a feedback PR in the
    # worker slice) is unclaimable everywhere else. Finer than the GL gate below,
    # which treats linux and windows alike: a "must run on a Linux host" task
    # (blessing linux-debug references) passes the GL gate on a Windows pane,
    # and without this the dispatcher elects it every tick while each worker
    # reads the body, refuses, and exits. Fail-closed on `unknown`, like the
    # GL gate. A `MACOS_HOST_LABEL` on the record is the same pin read from a
    # label, and it wins over the derived field.
    required_host = _required_host(item)
    if required_host and host != required_host:
        return True
    # A GL-only item on a non-GL host (macOS/Metal, or unknown) can never be
    # built/run/verified here — terminally unclaimable, like inflight.
    if not _needs_gl_host(item):
        return False
    if host in GL_CAPABLE_HOSTS:
        return False
    # Backend-symmetric narrowing — TASK records only, and deliberately so. The scout
    # stamps `backend_symmetric` on tasks and never on PRs, so this reads the
    # field alone and NOT `item["labels"]`: symmetry is an axis of the *task*,
    # while `fleet:needs-gl-host` on a PR is a claim about the *residual*
    # ("what's left needs GL"), stamped by whoever knows what remains. Honoring
    # the discriminator on a PR would be a category error and would inflate
    # the feedback-election counts with phantom items. Pinned by a test that
    # asserts a PR carrying BOTH labels is still refused on mac.
    return not (host in METAL_CAPABLE_HOSTS and bool(item.get("backend_symmetric")))



def _claimable_on_no_host(item):
    """True when every dispatch host (the `HOST_SMOKE_LABELS` keys) refuses
    the item: contradictory pins (a macOS pin plus a GL need with no
    backend-symmetric narrowing), a filing defect the scout reports and
    `fleet-survey` prints with both needs."""
    return all(_host_incompatible(item, host) for host in HOST_SMOKE_LABELS)


def _task_claimable(task, host):
    # `inflight_pr` (set by the scout) means an open PR already implements this
    # issue — parked on a design question or otherwise in flight — so a fresh
    # worker can't start it off the queue. Skipping it here stops the dispatcher
    # churning no-op iterations on a head-of-queue task every candidate refuses,
    # which starves lower-class work queued behind it. The `needs_gl_host`
    # clause does the same for backend-specific tasks a Metal-only host can't run.
    #
    # A `blocked` task is claimable ONLY as a stack on its blocker's PR. The
    # scout sets `stackable_blocker_pr` exactly when that blocker has a single
    # open, non-parked, non-conflicting PR to base on — the same gate the
    # worker's stackable tier would otherwise re-run live. So a blocked task
    # WITH the field is claimable (stack it) and a blocked task WITHOUT it has
    # no valid base: a fresh worker refuses it on sight, so it's terminally
    # unclaimable like an inflight task. Electing it here (rather than dropping
    # to the '' lane-default fallthrough on any blocked task) is what stops the
    # dispatcher firing no-op iterations whose only "work" is re-deriving the
    # not-stackable verdict the scout already reached.
    if task.get("owner") not in (None, "", "free"):
        return False
    if task.get("inflight_pr") or _host_incompatible(task, host):
        return False
    if _shadowed_closeout(task):
        return False
    if _task_blocked(task):
        return bool(task.get("stackable_blocker_pr"))
    return True


def _task_blocked(task):
    """Worker-side blocked state: durable label state or this tick's resolver fact."""
    return bool(task.get("blocked") or task.get("has_open_blocker"))


def _terminally_unclaimable(task, host):
    """True when no dispatch can ever let a fresh worker claim this task as it
    stands: an open PR already implements it (`inflight_pr`), this host can't
    build/run/verify it (`needs_gl_host` on a non-GL host), or it's
    `blocked` with no valid stackable base (the scout omits
    `stackable_blocker_pr` when the blocker has no open PR or only a
    parked/conflicting one). Each clears only via a merge, a host change, or a
    design answer — never via dispatching a worker — so a queue of only these is
    a no-op to dispatch into."""
    return bool(
        task.get("inflight_pr")
        or _host_incompatible(task, host)
        or _shadowed_closeout(task)
        or (_task_blocked(task) and not task.get("stackable_blocker_pr"))
    )


# Sweep cooldown. `fleet-claim cleanup --gh` stamps `fleet:sweep-cooldown` on a
# PR when it removes a `fleet:amending-*` / `fleet:resolving-*` claim on age
# alone — an owner it could not vouch was dead, which may still be working on
# another host. The PR's feedback/conflict target is withheld while its
# `updatedAt` (bumped by that label add) is younger than the cooldown, so a
# second pane is not sent into work the first may be about to push. The winning
# claim, or the sweep once the cooldown has passed, removes the label.
SWEEP_COOLDOWN_LABEL = "fleet:sweep-cooldown"
DEFAULT_SWEEP_COOLDOWN_SECS = 1800


def _sweep_cooldown_secs():
    raw = os.environ.get("FLEET_CLAIM_SWEPT_COOLDOWN_SECS", "")
    return int(raw) if raw.isdigit() else DEFAULT_SWEEP_COOLDOWN_SECS


def _now():
    # FLEET_TASK_CLASS_NOW is the suites' clock seam.
    raw = os.environ.get("FLEET_TASK_CLASS_NOW", "")
    return int(raw) if raw.isdigit() else int(time.time())


def _iso_epoch(stamp):
    try:
        return calendar.timegm(time.strptime(stamp, "%Y-%m-%dT%H:%M:%SZ"))
    except (TypeError, ValueError, OverflowError):
        return 0


def _sweep_cooldown_age(pr):
    """Seconds since a cooling PR's last update, or None when the PR is not
    cooling down (no label, no parsable `updatedAt`, or the cooldown passed)."""
    if SWEEP_COOLDOWN_LABEL not in (pr.get("labels") or []):
        return None
    updated = _iso_epoch(pr.get("updatedAt") or "")
    if not updated:
        return None
    age = max(0, _now() - updated)
    return age if age < _sweep_cooldown_secs() else None


def sweep_cooldown_deferrals(slice_data):
    """``(target, age, updatedAt)`` for every conflict/feedback PR in the
    worker slice that `_candidates` withholds for a sweep cooldown."""
    out = []
    for kind, key in (("conflict", "semantic_conflict_prs"), ("feedback", "feedback_prs")):
        for pr in slice_data.get(key) or []:
            age = _sweep_cooldown_age(pr)
            target = _target(kind, pr)
            if age is not None and target is not None:
                out.append((target, age, pr.get("updatedAt") or ""))
    return out


def _only_unclaimable_work(slice_data, host):
    """True when the slice carries claimable-shaped work but EVERY item of it
    is terminally unclaimable — tasks per `_terminally_unclaimable`, feedback
    PRs per the host gate — or held off for now by a sweep cooldown.

    Used to pick 'go quiet' (defer) over the lane-default dispatch fallthrough:
    in this shape a fresh worker can claim nothing, so a dispatch is a no-op.
    Requiring *all* items to be terminal keeps a mixed slice — a terminal head
    plus an owner-held or otherwise non-terminal task — on the '' fallthrough so
    reservation resumes and the like still get their dispatch. A genuinely
    stackable `blocked` task is NOT terminal (it carries `stackable_blocker_pr`)
    and is elected as a candidate above, so it never reaches this gate.

    Feedback PRs must be folded in, or the `_candidates` host gate only
    relocates the churn it removes: a slice whose one item is a
    host-locked feedback PR yields no candidate, and a tasks-only quiet check
    then reports nothing-unclaimable and falls through to a lane-default
    no-op. A cooling-down PR is folded in the same way: an untargeted worker
    launched on the '' fallthrough scans the cached PRs itself and would claim
    the very PR the cooldown withholds. needs_plan is not consulted because
    reaching this point means it yielded nothing, and it yields
    unconditionally when non-empty."""
    tasks = slice_data.get("tasks_open") or []
    feedback = slice_data.get("feedback_prs") or []
    conflicts = slice_data.get("semantic_conflict_prs") or []
    if not (tasks or feedback or conflicts):
        return False
    return (all(_terminally_unclaimable(t, host) for t in tasks)
            and all(_host_incompatible(pr, host) or _sweep_cooldown_age(pr) is not None
                    for pr in feedback)
            and all(_sweep_cooldown_age(pr) is not None for pr in conflicts))


def feedback_pr_class(labels):
    label_set = set(labels or [])
    # fleet:fable is checked first: fable is an opus+ class (role-worker.md
    # "opus+ = opus or fable") and so it handles tier-4 design-unblocked
    # resumes too. Checking it before fleet:design-unblocked keeps the rare
    # both-tagged PR (an architect unblocked a fable-tier task) on fable
    # rather than silently downgrading it to opus.
    if "fleet:fable" in label_set:
        return "fable"
    # Design-unblocked resume is opus+-only work (FLEET-FEEDBACK-HANDLING
    # tier 4: "Opus+ classes only; sonnet-class iterations skip this tier").
    # Routed to opus so the dispatched worker can serve tier 4: without this
    # clause the scout surfaces a design-unblocked PR as the top feedback item,
    # this resolver routes it to sonnet, and the dispatched sonnet worker
    # refuses tier 4 — a no-op every tick, with opus needs_plan starved behind
    # it.
    #
    # Reading the PR's labels alone is CORRECT here, not a shortcut: the
    # backing task's class is a task-axis fact that does not belong on a PR
    # record, and the invariant this pin assumes — a PR
    # parked in the design lane has an opus+ backing task — is held on the
    # issue side by `fleet-claim reconcile` R9, which re-tags a fleet:sonnet
    # backing issue one class up while any of its PRs carries a design-lane
    # label. Without R9 a fleet:sonnet-backed design resume is
    # unreachable by EVERY class: this pin dispatches only opus, and the opus
    # pane correctly declines on the class gate.
    if "fleet:design-unblocked" in label_set:
        return "opus"
    if label_set & FEEDBACK_BLOCKING_LABELS:
        return "opus"
    return "sonnet"


def _plan_class(issue, fable_blocked):
    """Model class that should author this needs-plan issue's plan.

    The plan inherits the TASK's declared class, so a plan costs what the work
    it plans is worth. The declared class resolves the way the scout resolves
    a task's: a `fleet:<class>` label first, then the body's `**Model:**`
    field (`model`, stamped by `resolve_needs_plan_blocked_by` before it pops
    the body), then opus. The body fallback is load-bearing, not a nicety — a
    needs-plan issue rarely carries a class label: ingest bounces an unplanned
    issue to needs-plan BEFORE it stamps one, the `human:revise-plan` reset
    strips it, and TASK-FILING.md tells filers not to apply it. Stakes are a
    human signal (`**Model:** fable` or `fleet:fable`); nothing is computed.

    - `sonnet` — MECHANICAL. The sonnet lane authors a thin `## Plan`
      comment ("basically the issue itself") and self-queues on
      `fleet-plan-lint` pass (PLANNING-PROTOCOL.md §"Lightweight plan for
      mechanical (fleet:sonnet) tasks"), skipping BOTH the heavy planning pass
      and the opus plan-review pass.
    - `fable` — HIGH-STAKES design planning: fable while the cap has
      headroom, degrading to opus when it is saturated (`fable_blocked`). The
      downgrade is pre-resolved here (never yields a cap-blocked `fable`).
    - everything else — ordinary opus-tier planning at `PLAN_EFFORT` xhigh.

    An opus-authored plan is still vetted: the `planreview:` pass is the
    safety net over every plan this does not route to sonnet.
    """
    labels = issue.get("labels") or []
    if "fleet:sonnet" in labels:
        cls = "sonnet"
    elif "fleet:fable" in labels:
        cls = "fable"
    elif "fleet:opus" in labels:
        cls = "opus"
    else:
        cls = (issue.get("model") or "opus").lower()
    if cls == "fable":
        return "opus" if fable_blocked else "fable"
    return "sonnet" if cls == "sonnet" else "opus"


def _candidates(slice_data, lane_default, host, fable_blocked=False, declined_only=False):
    """Yield (class, effort, kind) per actionable item, dispatch-priority order.

    An open `fleet:master-red` incident comes first (it holds back other
    merges until it closes), then semantic-conflict PRs (a conflicted PR holds up
    every merge queued behind it), then feedback PRs (review feedback before
    new work), then unblocked open tasks, then stackable `blocked` tasks (a
    fallback tier, claimable only as a stack on the blocker's PR), then
    needs_plan.
    This is the *dispatch* priority, not the worker role doc's step numbering
    — a worker launched with `FLEET_DISPATCH_TARGET` works that one target and
    skips every scan, so step 1c following step 1 in role-worker.md orders
    only an unassigned loop and does not constrain this order. The elected
    class therefore matches the target the dispatcher hands over, and one
    yield per item lets the caller count claimable work per class for the
    dispatcher's fan-out cap.
    ``kind`` is "plan" for a needs_plan yield and "work" for everything else —
    `resolve` uses it to flag the elected class's planning candidate so the
    dispatcher pre-claims a specific issue for the dispatch.

    needs_plan yields once PER PLANNING CLASS, not once per issue: one planning
    assignment per class per tick is a deliberate serialization — planning is
    not the throughput bottleneck — while parallelism across classes (a sonnet
    light-plan alongside an opus plan alongside a fable design plan) is
    preserved. Each issue plans at its declared class (`_plan_class`): a
    sonnet-class issue is a light plan the sonnet lane authors, a fable-class
    one is architect-tier design planning (opus when the fable cap is
    saturated), and everything else plans at opus. The dispatcher turns the
    per-class yield into a single pre-claimed assignment (`--pick` +
    `fleet-claim planning-claim` before launch), so same-class planning
    dispatches never contend for one issue. Iteration order is
    oldest-within-each-repo, engine-repo-first — not a true global sort by
    issue number — because `slice_worker()` in `fleet-state-scout` appends all
    of `repos.engine.needs_plan[]` before any of `repos.game.needs_plan[]`
    (same pre-existing composition order `tasks_open`/`feedback_prs` already
    inherit above). See `_plan_class` and PLANNING-PROTOCOL.md §"Lightweight
    plan for mechanical (fleet:sonnet) tasks".
    """
    def _class_effort(task):
        cls = (task.get("model") or lane_default).lower()
        if cls not in CLASS_DEFAULT_EFFORT:
            cls = lane_default
        return cls, task.get("effort") or CLASS_DEFAULT_EFFORT[cls]

    pinned_only = _host_pinned_only()
    tasks = slice_data.get("tasks_open", []) or []
    if pinned_only:
        tasks = [task for task in tasks if _pinned_to_host(task, host)]

    def _unblocked(rows):
        # A work item this host declined at its current updatedAt is not
        # claimable here: it neither counts toward the election nor reaches the
        # dispatcher's claim walk. (A numberless record still counts — the
        # dispatcher simply has nothing to claim for it, target None.)
        for task in rows:
            if (_task_claimable(task, host) and not _task_blocked(task)
                    and _declined("task", task, "worker") == declined_only):
                yield (*_class_effort(task), "work", _target("task", task))

    yield from _unblocked(task for task in tasks if task.get("master_red"))
    # A conflicted PR blocks the merge flow for everything queued behind it,
    # so conflicts dispatch ahead of feedback and tasks. Resolving one is
    # opus+-only work, so each conflict is one opus claimable item. The scout
    # already filtered the slice (CONFLICTING-gated, step-1c label exclusions,
    # no fleet:resolving-* claim, stacked children deferred to their base),
    # so no re-filtering here. No host gate either: step 1c build-verifies
    # IRShapeDebug, which every fleet host builds natively.
    # A PR in its sweep cooldown is withheld exactly like a declined one: it
    # neither counts toward the election nor reaches the claim walk
    # (`--sweep-cooldowns` reports it to the dispatcher's log).
    # Satellite host (HOST_PINNED_ONLY_ENV): only items pinned to THIS host
    # are candidates. Conflicts and plans carry no pin, so the mode yields
    # none of either; the primary fleet serves them.
    if not pinned_only:
        for pr in slice_data.get("semantic_conflict_prs", []) or []:
            if _sweep_cooldown_age(pr) is not None:
                continue
            if _declined("conflict", pr, "worker") == declined_only:
                yield "opus", CLASS_DEFAULT_EFFORT["opus"], "work", _target("conflict", pr)
    for pr in slice_data.get("feedback_prs", []) or []:
        # Same host gate tasks get via `_task_claimable`: a
        # `fleet:needs-gl-host` feedback PR has GL-only work left, so
        # role-worker step 1 skips it on a Metal-only host and
        # `amending-claim` refuses the claim outright. Counting it
        # would inflate the elected class's claimable count on exactly the
        # hosts that can't serve it — and since `feedback_pr_class` routes
        # `fleet:design-unblocked` to opus, one phantom item is enough to win
        # the class election every tick and starve the other lanes behind the
        # concurrency cap.
        if _host_incompatible(pr, host):
            continue
        if pinned_only and not _pinned_to_host(pr, host):
            continue
        if _sweep_cooldown_age(pr) is not None \
                or _declined("feedback", pr, "worker") != declined_only:
            continue
        cls = feedback_pr_class(pr.get("labels", []))
        if cls == "fable" and fable_blocked == FABLE_WALLED:
            cls = "opus"
        yield cls, CLASS_DEFAULT_EFFORT[cls], "work", _target("feedback", pr)
    yield from _unblocked(task for task in tasks if not task.get("master_red"))
    for task in sorted(tasks, key=lambda task: not task.get("master_red")):
        if not (_task_claimable(task, host) and _task_blocked(task)):
            continue
        base = (task.get("stackable_blocker_pr") or {}).get("number")
        if _declined("stack", task, "worker", base) == declined_only:
            yield (*_class_effort(task), "work", _target("stack", task, base))
    seen_plan_classes = set()
    plans = [] if pinned_only else (slice_data.get("needs_plan") or [])
    for issue in plans:
        if _declined("plan", issue, "worker") != declined_only:
            continue
        pcls = _plan_class(issue, fable_blocked)
        if declined_only:
            yield pcls, PLAN_EFFORT[pcls], "plan", _target("plan", issue)
            continue
        if pcls in seen_plan_classes:
            continue
        seen_plan_classes.add(pcls)
        yield pcls, PLAN_EFFORT[pcls], "plan", None


# Dispatch targets: `<kind>:<repo>:<N>[:<extra>]`, one item of one lane. The
# vocabulary and each kind's claim/release pair live in fleet-common.sh
# (FLEET_TARGET_CLAIM / FLEET_TARGET_RELEASE); this module only produces the
# lines the dispatcher walks (fleet-dispatcher assign_for_pane).

# Decline memory. One file per declined target under
# $FLEET_STATE_DIR/declined/, named from the target key with `:` replaced by
# `-` (including a stack target's base-PR suffix),
# written by fleet-dispatcher on the completion contract's `declined` verdict
# (`fleet-claim decline` posts the record; the dispatcher reads it at exit);
# its first line is the target's post-release `updated_at`. An item declined at that
# stamp is not offered again on this host until the item CHANGES — a new
# comment, a label, a push — or the file ages past the TTL; without this the
# claim-time gate cannot see a refusal the iteration only discovers by reading
# the body.
DECLINE_TTL_SECONDS = fleet_decline.DECLINE_TTL_SECONDS
# An unmarked decline says nothing durable about the item, so it expires after
# this much time. Reason patterns still classify it for reporting and runtime
# routing, but only an explicit marker grants the full decline TTL.
DECLINE_TRANSIENT_TTL_SECONDS = fleet_decline.DECLINE_TRANSIENT_TTL_SECONDS
DECLINE_TRANSIENT_RE = fleet_decline.DECLINE_TRANSIENT_RE


def _declined_dir():
    fleet_home = os.environ.get("FLEET_HOME") or os.path.join(os.path.expanduser("~"), ".fleet")
    state = os.environ.get("FLEET_STATE_DIR") or os.path.join(fleet_home, "state")
    return os.path.join(state, "declined")


def _record_number(record):
    number = record.get("number")
    if number is None:
        number = str(record.get("issue") or "").lstrip("#") or None
    return number


def decline_reason_class(detail):
    """Classify a decline for TTL and provider-scoping decisions."""
    return fleet_decline.reason_class(detail)


def _decline_metadata(kind, record, role=None, extra=None):
    """Validated metadata when this host's `role` declined the unchanged item.

    fleet-dispatcher writes `<state>/declined/<target-key-with-colons-replaced>` on the
    completion contract's `declined` verdict, line 1 the item's `updated_at`
    as fetched AFTER the iteration's comment and release bumped it, line 3
    the role that declined. The record is skipped while its own `updatedAt`
    is not newer than that stamp — `<=`, not `==`, so a projection the scout
    has not refreshed since the release (still carrying the pre-release
    stamp) cannot re-elect the item in the gap. A record without `updatedAt`
    cannot be compared and is offered (fail open); the memory expires by
    mtime after DECLINE_TTL_SECONDS.

    The memory is scoped to the declining role: a decline is one lane's
    judgement of one head, and the sonnet and opus reviewers share the
    `review` kind, so an unscoped record let a sonnet "fresh approval
    already posted; escalation standing" decline hide that PR from the
    opus lane it had just been escalated to, for as long as nothing touched
    it. A record with no role line (written before the role was recorded)
    keeps its old reach and suppresses every role.
    """
    return fleet_decline.metadata(kind, record, role, extra)


def _declined(kind, record, role=None, extra=None, env=None):
    """True when current decline metadata exists for this lane and item."""
    metadata = _decline_metadata(kind, record, role, extra)
    if metadata is None:
        return False
    declined_runtime = metadata["runtime"] if metadata["class"] == "sandbox" else None
    if not declined_runtime:
        return True
    try:
        fleet_runtime.choose_runtime(kind, record, _target(kind, record, extra),
                                     env or os.environ,
                                     declined_runtime=declined_runtime,
                                     device_unavailable=metadata.get("device_unavailable", False))
    except fleet_runtime.DeclinedRuntimeWithheld:
        return True
    except ValueError:
        return False
    return False


def declined_deferrals(slice_data, host=None):
    """Targets the worker lane currently withholds because of decline memory."""
    host = host or _current_host()
    return [target for _cls, _effort, _kind, target in _candidates(
        slice_data, "opus", host, declined_only=True) if target is not None]


def _shadow_number(record):
    shadow = record.get("shadow_merged_pr") or {}
    value = shadow.get("number") if isinstance(shadow, dict) else shadow
    try:
        return int(value)
    except (TypeError, ValueError):
        return None


def _shadowed_closeout(record):
    """Validated merged-delivery marker from a current worker decline."""
    if _task_blocked(record):
        return None
    metadata = _decline_metadata("task", record, "worker")
    if metadata is None or metadata["delivered_pr"] is None:
        return None
    return {"shadow_pr": metadata["delivered_pr"], "reason": metadata["reason"]}


def _target(kind, record, extra=None):
    """`<kind>:<repo>:<N>[:<extra>]` for a slice record (a PR, task, or issue
    record carrying `repo` from the scout's `_slice_*_with_repo`), or None
    when the record carries no number to name."""
    number = _record_number(record)
    if number is None:
        return None
    line = f"{kind}:{record.get('repo') or 'engine'}:{number}"
    return f"{line}:{extra}" if extra is not None else line


# A PR another agent is mid-review on. Every reviewer skips these in-iteration
# from the cached labels at zero cost; the dispatcher's claim walk must too,
# or each held PR costs a real `review-claim` round trip before it is refused.
def _held_for_review(pr):
    return any(str(label).startswith("fleet:reviewing-")
               for label in pr.get("labels") or [])


def pick(slice_data, cls, fable_blocked, lane_default="opus"):
    """Ordered dispatch targets for one worker class: every claimable work
    item of that class in `_candidates` pickup order (conflict, feedback,
    task, stack), then the class's planning candidates (`plan_pick`)."""
    if lane_default not in CLASS_DEFAULT_EFFORT:
        lane_default = "opus"
    host = _current_host()
    picks = [target for item_cls, _effort, kind, target in _candidates(
                 slice_data, lane_default, host, fable_blocked)
             if kind != "plan" and item_cls == cls and target is not None]
    return picks + plan_pick(slice_data, cls, fable_blocked)


# Reviewer pickup order: a PR the human marked urgent first, then oldest first
# within each repo (engine before game), so a queue drains from its tail
# unless something was given priority.
REVIEW_PRIORITY_LABELS = frozenset({"human:blocker", "fleet:blocker", "human:re-review"})


def _review_order(records):
    def key(record):
        labels = set(record.get("labels") or [])
        number = _record_number(record)
        try:
            number = int(str(number).lstrip("#"))
        except (TypeError, ValueError):
            number = 0
        return (not (labels & REVIEW_PRIORITY_LABELS),
                0 if (record.get("repo") or "engine") == "engine" else 1,
                number)
    return sorted(records, key=key)


def pick_role(slice_data, role):
    """Ordered dispatch targets for a non-worker lane, from that role's own
    projection slice: reviewers get one `review:<repo>:<N>` per candidate PR
    not already under another agent's review claim (a sonnet candidate with a
    stranded current-head review is `verdict-replay:<repo>:<N>` instead; the
    opus reviewer also
    `planreview:<repo>:<N>` per plan-review issue), the smoke worker one
    `smoke:<repo>:<N>` per PR THIS host can validate. Slice order is the role
    doc's pickup order (engine first, oldest first)."""
    picks = []
    if role == "sonnet-reviewer":
        # A candidate the scout marked `verdict_replay` already carries a
        # current-head fleet review; its target is a distinct kind, so a
        # declined `review:` target on the same PR never hides the replay.
        for pr in _review_order(slice_data.get("candidate_prs") or []):
            kind = "verdict-replay" if pr.get("verdict_replay") else "review"
            if not _held_for_review(pr) and not _declined(kind, pr, role):
                picks.append(_target(kind, pr))
    elif role == "opus-reviewer":
        picks = [_target("review", pr)
                 for pr in _review_order(slice_data.get("flagged_prs") or [])
                 if not _held_for_review(pr) and not _declined("review", pr, role)]
        picks += [_target("planreview", issue)
                  for issue in slice_data.get("plan_review") or []
                  if not _held_for_review(issue) and not _declined("planreview", issue, role)]
    elif role == "smoke-worker":
        picks = [_target("smoke", pr) for pr in smoke_prs_for_host(
            slice_data.get("smoke_pending_prs"), _current_host())
            if not _held_for_review(pr) and not _declined("smoke", pr, role)]
    return [p for p in picks if p is not None]


def _liveness_candidate_records(slice_data, role):
    """Resolver-visible ``(target, kind, record, extra)`` rows for a lane."""
    rows = []
    if role == "worker":
        host = _current_host()
        pinned_only = _host_pinned_only()
        for pr in slice_data.get("semantic_conflict_prs") or []:
            target = _target("conflict", pr)
            if target is not None:
                rows.append((target, "conflict", pr, None))
        for pr in slice_data.get("feedback_prs") or []:
            if _host_incompatible(pr, host) or (pinned_only and not _pinned_to_host(pr, host)):
                continue
            target = _target("feedback", pr)
            if target is not None:
                rows.append((target, "feedback", pr, None))
        tasks = slice_data.get("tasks_open") or []
        if pinned_only:
            tasks = [task for task in tasks if _pinned_to_host(task, host)]
        for task in tasks:
            if not _task_claimable(task, host):
                continue
            kind = "stack" if _task_blocked(task) else "task"
            extra = (task.get("stackable_blocker_pr") or {}).get("number") \
                if kind == "stack" else None
            if kind == "stack" and extra is None:
                continue
            target = _target(kind, task, extra)
            if target is not None:
                rows.append((target, kind, task, extra))
        if not pinned_only:
            for issue in slice_data.get("needs_plan") or []:
                target = _target("plan", issue)
                if target is not None:
                    rows.append((target, "plan", issue, None))
        return rows

    key = "candidate_prs" if role == "sonnet-reviewer" else "flagged_prs"
    for record in slice_data.get(key) or []:
        if _held_for_review(record):
            continue
        kind = "verdict-replay" if record.get("verdict_replay") else "review"
        target = _target(kind, record)
        if target is not None:
            rows.append((target, kind, record, None))
    if role == "opus-reviewer":
        for record in slice_data.get("plan_review") or []:
            if _held_for_review(record):
                continue
            target = _target("planreview", record)
            if target is not None:
                rows.append((target, "planreview", record, None))
    return rows


def liveness_targets(slice_data, role):
    """Dispatchable and host-memory-withheld targets for one dispatch lane."""
    if role == "worker":
        dispatchable = []
        for cls in CLASS_DEFAULT_EFFORT:
            dispatchable.extend(pick(slice_data, cls, False))
    else:
        dispatchable = pick_role(slice_data, role)
    dispatchable = list(dict.fromkeys(dispatchable))

    withheld = []
    now = int(time.time())
    for target, kind, record, extra in _liveness_candidate_records(slice_data, role):
        if role == "worker" and kind in ("conflict", "feedback") \
                and _sweep_cooldown_age(record) is not None:
            continue
        if target in dispatchable or not _declined(kind, record, role, extra):
            continue
        metadata = _decline_metadata(kind, record, role, extra)
        if metadata is None:
            continue
        ttl = DECLINE_TRANSIENT_TTL_SECONDS if metadata["transient"] \
            else DECLINE_TTL_SECONDS
        expires_epoch = now + max(0, ttl - metadata["age_seconds"])
        withheld.append({
            "target": target,
            "reason": metadata["reason"] or "decline memory",
            "expires_at": time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime(expires_epoch)),
        })

    if role == "worker":
        cooldown = _sweep_cooldown_secs()
        for target, age, _updated in sweep_cooldown_deferrals(slice_data):
            withheld.append({
                "target": target,
                "reason": "sweep cooldown",
                "expires_at": time.strftime(
                    "%Y-%m-%dT%H:%M:%SZ", time.gmtime(now + cooldown - age)),
            })
    return {"dispatchable": dispatchable, "withheld": withheld}


def plan_pick(slice_data, cls, fable_blocked):
    """Ordered ``plan:<repo>:<N>`` planning targets for one class.

    The slice's ``needs_plan[]`` entries whose `_plan_class` routes to ``cls``,
    in slice order (engine-first, oldest-first within repo — the priority the
    per-class yield in `_candidates` elects from). The dispatcher iterates
    these attempting ``fleet-claim planning-claim`` until one is granted; a
    line held by a cross-host dispatcher or the architect just falls through
    to the next, so a lost race assigns the *next* issue instead of burning
    the dispatch.
    """
    if _host_pinned_only():
        return []  # plans carry no host pin; a satellite never authors one
    picks = [_target("plan", issue) for issue in slice_data.get("needs_plan") or []
             if _plan_class(issue, fable_blocked) == cls and not _declined("plan", issue, "worker")]
    return [p for p in picks if p is not None]


# How long an issue may stay plannable before its plan goes ahead of claimable
# work, in seconds; 0 turns the promotion off. fleet-dispatcher holds the same
# default for its own fallback, and fleet-up.conf.sample documents it.
PLAN_WAIT_BOUND_ENV = "FLEET_PLAN_WAIT_BOUND_SECONDS"
DEFAULT_PLAN_WAIT_BOUND_SECS = 7200


def plan_wait_bound(raw):
    """The bound a configured value means; anything but a non-negative
    integer reads as the default."""
    raw = raw or ""
    return int(raw) if raw.isascii() and raw.isdigit() else DEFAULT_PLAN_WAIT_BOUND_SECS


def _planning_claimed(issue):
    return any(str(label).startswith("fleet:planning-") for label in issue.get("labels") or [])


def _master_red_claimable(slice_data):
    red = [task for task in slice_data.get("tasks_open") or [] if task.get("master_red")]
    return any(_candidates({"tasks_open": red}, "opus", _current_host()))


def overdue_plans(slice_data, fable_blocked):
    """``(target, class, effort, wait_secs)`` for every planning target this
    host could claim that has been plannable longer than the bound, longest
    wait first. Empty while a master-red task is claimable: a red master
    outranks a late plan."""
    bound = plan_wait_bound(os.environ.get(PLAN_WAIT_BOUND_ENV))
    if not bound or _host_pinned_only() or _master_red_claimable(slice_data):
        return []
    now = _now()
    rows = []
    for issue in slice_data.get("needs_plan") or []:
        since = _iso_epoch(issue.get("plannable_since"))
        target = _target("plan", issue)
        if (not since or now - since <= bound or target is None
                or _planning_claimed(issue) or _declined("plan", issue, "worker")):
            continue
        cls = _plan_class(issue, fable_blocked)
        rows.append((target, cls, PLAN_EFFORT[cls], now - since))
    return sorted(rows, key=lambda row: -row[3])


def resolve(slice_data, lane_default, fable_blocked, exclude=()):
    """Return 'cls effort more count plan', 'defer', or '' per the protocol.

    `exclude` is a set of classes the caller has already served-and-saturated
    this tick (the dispatcher's cross-class fan-out: when the elected class is
    fully cap-covered but another class is claimable, it re-resolves excluding
    the covered class to serve the next one instead of deferring the whole tick).
    An excluded class is dropped from consideration entirely — not chosen, not
    counted toward `more`. If excluding leaves nothing electable but a claimable
    (excluded) class existed, the verdict is `defer`, NOT '' — there is real work,
    just none the caller can serve right now, so it must not fall through to a
    lane-default dispatch.
    """
    if lane_default not in CLASS_DEFAULT_EFFORT:
        lane_default = "opus"
    exclude = set(exclude or ())
    host = _current_host()
    chosen = None
    skipped_fable = False
    excluded_any = False
    servable_classes = set()
    class_counts = {}
    plan_classes = set()
    for cls, effort, kind, _target_line in _candidates(
            slice_data, lane_default, host, fable_blocked):
        if cls in exclude:
            excluded_any = True
            continue
        if cls == "fable" and fable_blocked:
            # Cap-blocked fable is not currently servable: don't let it
            # hold the trigger open via `more` (that would re-dispatch
            # every tick to no effect). When the in-flight fable
            # iteration finishes, its label changes re-fire the scout
            # projection, and the periodic worker safety re-arm covers
            # the quiescent-scout corner.
            skipped_fable = True
            continue
        servable_classes.add(cls)
        class_counts[cls] = class_counts.get(cls, 0) + 1
        if kind == "plan":
            plan_classes.add(cls)
        if chosen is None:
            chosen = (cls, effort)
    if chosen is not None:
        more = 1 if servable_classes - {chosen[0]} else 0
        # `count` = claimable items of the elected class right now. The
        # dispatcher caps its idle-pane fan-out to this so it never spins up
        # more workers of a class than there is work for them to claim (the
        # surplus would only iterate-and-exit, a no-op opus iteration is not
        # free). `more` still drives the *other-class* follow-up dispatch.
        # `plan` = that count includes the class's (single, per-class-deduped)
        # needs-plan yield — the dispatcher's cue to pre-claim an assignment.
        count = class_counts[chosen[0]]
        plan = 1 if chosen[0] in plan_classes else 0
        return f"{chosen[0]} {chosen[1]} {more} {count} {plan}"
    if skipped_fable or excluded_any:
        return "defer"
    # Nothing servable AND no cap-blocked fable. If the queue's only content is
    # work no fresh worker can claim — tasks already implemented by an open PR
    # (`inflight_pr`), GL-only items on a Metal-only host, or host-locked
    # feedback PRs — a lane-default dispatch is a guaranteed no-op, since a
    # fresh worker refuses every one on sight, so the lane goes quiet instead
    # of churning that no-op every tick. Any other shape (a claimable
    # task would have been chosen above; a plain `blocked` host-compatible task
    # may still be stackable; an owned task, an empty/missing slice) returns ''
    # so the dispatcher's lane-default fallthrough keeps covering the stackable
    # tier, reservation resumes, and missing slices.
    if _only_unclaimable_work(slice_data, host):
        return "defer"
    return ""


def _load_slice(slice_path):
    try:
        with open(slice_path) as f:
            return json.load(f)
    except (OSError, json.JSONDecodeError):
        return None


def target_shadow(slice_data, target):
    parts = target.split(":")
    if len(parts) < 3 or parts[0] != "task" or parts[1] not in ("engine", "game"):
        return None
    repo, number = parts[1], parts[2]
    for task in (slice_data.get("tasks_open") or []):
        if (task.get("repo") or "engine") != repo:
            continue
        if str(_record_number(task)) == number:
            return _shadow_number(task)
    return None


# The target kinds whose launch prompt carries a merged-work brief.
BRIEF_KINDS = ("task", "stack", "plan")


def merged_refs_brief(state, target):
    """The launch-prompt text for a target issue that merged PRs already name
    with `Refs`, or "" when state.json's `merged_refs` has no row for it.
    Advisory: a missing row may be an evicted one, never proof of no PR."""
    parts = target.split(":")
    if (len(parts) < 3 or parts[0] not in BRIEF_KINDS
            or parts[1] not in ("engine", "game") or not parts[2].isdigit()):
        return ""
    kind, repo, number = parts[0], parts[1], int(parts[2])
    repo_state = (state.get("repos") or {}).get(repo) or {}
    prs = []
    for row in repo_state.get("merged_refs") or []:
        if row.get("issue") != number:
            continue
        base = row.get("baseRefName")
        into = f" into `{base}`, not `master`" if base else ""
        prs.append(f"PR #{row['pr']} (merged {str(row.get('mergedAt'))[:10]}{into})")
    if not prs:
        return ""
    flag = " --repo game" if repo == "game" else ""
    return (
        f"Check this before any other work: {repo} issue #{number} is open, but merged "
        f"work already names it with a `Refs` line: {', '.join(prs)}. Read each one "
        f"(`fleet-pr view <PR>{flag}`) and compare it with the issue's acceptance "
        "criteria before you branch or plan, then do only what remains. If nothing "
        f"remains, run `fleet-claim{flag} decline {kind} {number} --reason \"<why>\" "
        "--delivered-by <PR>` and stop."
    )


def merged_refs_brief_from(state_path, target):
    """`merged_refs_brief` over a state file; an unreadable or malformed one
    gives no text, because a launch never waits on its advisory."""
    try:
        with open(state_path, encoding="utf-8") as f:
            return merged_refs_brief(json.load(f), target)
    except (OSError, ValueError, AttributeError, KeyError, TypeError):
        return ""


def shadowed_closeouts(state, repo):
    repo_state = (state.get("repos") or {}).get(repo) or {}
    rows = []
    tasks = (repo_state.get("tasks") or {}).get("open") or []
    for source in tasks:
        task = dict(source)
        task["repo"] = repo
        closeout = _shadowed_closeout(task)
        if closeout is None:
            continue
        rows.append({
            "number": _record_number(task),
            "shadow_pr": closeout["shadow_pr"],
            "reason": closeout["reason"],
        })
    return rows


def main(argv):
    # Every CLI mode prints line-oriented output that bash consumers parse
    # (`mapfile`, `while read`, `=~ ^[0-9]+$` gates). A native-Windows
    # python3 translates "\n" to "\r\n" on a text stdout by default, which
    # fails those gates on every line but the last. Pin LF.
    if hasattr(sys.stdout, "reconfigure"):
        sys.stdout.reconfigure(newline="\n")
    if argv[1:2] == ["--target-shadow"]:
        if len(argv) != 4:
            print("usage: fleet_task_class.py --target-shadow <worker-slice.json> "
                  "<task-target>", file=sys.stderr)
            return 2
        slice_data = _load_slice(argv[2])
        if slice_data is None:
            return 0
        shadow = target_shadow(slice_data, argv[3])
        if shadow is not None:
            print(shadow)
        return 0
    if argv[1:2] == ["--merged-refs-brief"]:
        if len(argv) != 4:
            print("usage: fleet_task_class.py --merged-refs-brief <state.json> "
                  "<target>", file=sys.stderr)
            return 2
        brief = merged_refs_brief_from(argv[2], argv[3])
        if brief:
            print(brief)
        return 0
    if argv[1:2] == ["--shadowed-closeouts"]:
        if len(argv) != 4 or argv[3] not in ("engine", "game"):
            print("usage: fleet_task_class.py --shadowed-closeouts <state.json> "
                  "<engine|game>", file=sys.stderr)
            return 2
        state = _load_slice(argv[2])
        if state is None:
            print(f"fleet_task_class.py: cannot read state: {argv[2]}", file=sys.stderr)
            return 1
        print(json.dumps(shadowed_closeouts(state, argv[3]), separators=(",", ":")))
        return 0
    if argv[1:2] == ["--pick"]:
        # --pick <slice.json> <class> <fable-blocked 0|1|walled> [lane-default]: the
        # ordered dispatch targets for one worker class (see pick). The
        # dispatcher's assign_for_pane walks these taking the lane's claim.
        if len(argv) not in (5, 6):
            print("usage: fleet_task_class.py --pick <slice.json> <class> "
                  "<fable-blocked 0|1|walled> [lane-default]", file=sys.stderr)
            return 2
        slice_data = _load_slice(argv[2])
        if slice_data is None:
            return 0  # empty output -> nothing to assign
        lane_default = argv[5] if len(argv) == 6 else "opus"
        for line in pick(slice_data, argv[3], parse_fable_blocked(argv[4]), lane_default):
            print(line)
        return 0
    if argv[1:2] == ["--sweep-cooldowns"]:
        # --sweep-cooldowns <worker-slice.json>: one
        # `<target> <age-secs> <cooldown-secs> <updatedAt>` line per PR the
        # worker lane withholds for a sweep cooldown. `_candidates` already
        # withholds them; the dispatcher only logs these (log once per
        # target + updatedAt), which a generator behind --pick cannot do.
        if len(argv) != 3:
            print("usage: fleet_task_class.py --sweep-cooldowns <slice.json>",
                  file=sys.stderr)
            return 2
        slice_data = _load_slice(argv[2])
        if slice_data is None:
            return 0
        cooldown = _sweep_cooldown_secs()
        for target, age, updated in sweep_cooldown_deferrals(slice_data):
            print(f"{target} {age} {cooldown} {updated}")
        return 0
    if argv[1:2] == ["--overdue-plans"]:
        if len(argv) != 4:
            print("usage: fleet_task_class.py --overdue-plans <slice.json> "
                  "<fable-blocked 0|1|walled>", file=sys.stderr)
            return 2
        slice_data = _load_slice(argv[2])
        if slice_data is None:
            return 0
        for row in overdue_plans(slice_data, parse_fable_blocked(argv[3])):
            print(*row)
        return 0
    if argv[1:2] == ["--plan-effort"]:
        if len(argv) != 3 or argv[2] not in PLAN_EFFORT:
            print("usage: fleet_task_class.py --plan-effort <fable|opus|sonnet>",
                  file=sys.stderr)
            return 2
        print(PLAN_EFFORT[argv[2]])
        return 0
    if argv[1:2] == ["--declined"]:
        if len(argv) != 3:
            print("usage: fleet_task_class.py --declined <worker-slice.json>",
                  file=sys.stderr)
            return 2
        slice_data = _load_slice(argv[2])
        if slice_data is None:
            return 0
        for target in declined_deferrals(slice_data):
            print(target)
        return 0
    if argv[1:2] == ["--pick-role"]:
        # --pick-role <slice.json> <role>: the ordered dispatch targets for a
        # non-worker lane (see pick_role).
        if len(argv) != 4:
            print("usage: fleet_task_class.py --pick-role <slice.json> <role>",
                  file=sys.stderr)
            return 2
        slice_data = _load_slice(argv[2])
        if slice_data is None:
            return 0
        for line in pick_role(slice_data, argv[3]):
            print(line)
        return 0
    if argv[1:2] == ["--liveness-targets"]:
        if len(argv) != 4 or argv[3] not in (
                "worker", "sonnet-reviewer", "opus-reviewer"):
            print("usage: fleet_task_class.py --liveness-targets <slice.json> "
                  "<worker|sonnet-reviewer|opus-reviewer>", file=sys.stderr)
            return 2
        slice_data = _load_slice(argv[2])
        if slice_data is None:
            print(f"fleet_task_class.py: cannot read slice: {argv[2]}", file=sys.stderr)
            return 1
        print(json.dumps(liveness_targets(slice_data, argv[3]), separators=(",", ":")))
        return 0
    if argv[1:2] == ["--smoke-check"]:
        # --smoke-check <smoke-worker-slice.json>: print the PRs in the
        # slice's `smoke_pending_prs` that THIS host can actually validate, one
        # `<repo>:<number>` per line (a record without `repo` — a slice written
        # by an engine-only scout — prints as `engine:<number>`, mirroring
        # `_target`).
        # Empty output = nothing servable here, i.e. don't dispatch.
        # fleet-dispatcher's `smoke_worker_should_fire` shells out to this
        # (see `smoke_pr_for_host` for why it is a CLI seam and not an import).
        if len(argv) != 3:
            print("usage: fleet_task_class.py --smoke-check <slice.json>",
                  file=sys.stderr)
            return 2
        slice_data = _load_slice(argv[2])
        if slice_data is None:
            return 0  # empty output -> nothing servable
        for pr in smoke_prs_for_host(slice_data.get("smoke_pending_prs"),
                                     _current_host()):
            if pr.get("number") is not None:
                print(f"{pr.get('repo') or 'engine'}:{pr['number']}")
        return 0
    # Optional 4th arg: comma-separated classes to exclude (the dispatcher's
    # cross-class fan-out re-resolve). Absent -> exclude nothing.
    if len(argv) not in (4, 5):
        print("usage: fleet_task_class.py <slice.json> <lane-default> "
              "<fable-blocked 0|1|walled> [exclude-classes]", file=sys.stderr)
        return 2
    slice_path, lane_default = argv[1], argv[2]
    fable_blocked = parse_fable_blocked(argv[3])
    exclude = [c for c in (argv[4].split(",") if len(argv) == 5 else []) if c]
    slice_data = _load_slice(slice_path)
    if slice_data is None:
        return 0  # empty output -> lane default
    out = resolve(slice_data, lane_default, fable_blocked, exclude)
    if out:
        print(out)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
