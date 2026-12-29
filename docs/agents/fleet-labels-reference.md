# Fleet label reference

Canonical, repo-neutral meaning, owner, and transitions for every `fleet:*`
and `human:*` label. Both repos consume it by reference
([`docs/design/claude-md-sharing.md`](../design/claude-md-sharing.md)).

Static catalog labels belong here, in `scripts/fleet/fleet-labels` and
[`fleet-state-machine.json`](fleet-state-machine.json). Dynamic families declare semantics here; their owner creates concrete names.
`bash scripts/fleet/fleet-labels --check` compares the catalog and JSON; CI runs it.
Run from the worktree: the installed symlink uses the main clone.

---

## Issue/PR labeling discipline (applies everywhere, all agents)

File issues and PRs with **no state labels**. Every label has an owner and a
filing agent is not one. Three deliberate exceptions, each the filer's own:
`fleet:coding-improvement` (a classification tag), and the agent-approved
follow-up lane's `fleet:agent-approved` plus either `fleet:no-plan` or
`fleet:plan-review` ([`TASK-FILING.md § Agent-approved follow-up
lane`](TASK-FILING.md)). Acting inside your own lane (a reviewer stamping its
verdict) is not filing.

The human adds `human:approved`; `fleet-queue-ingest` adds `fleet:queued`
and the model tag (or `fleet:needs-plan` / `fleet:needs-info`) on the next
scout tick.

## Named edges

`fleet-review-verdict` (reviewers, guarded by the reviewing claim) and
`fleet-transition` apply a named edge as one idempotent `gh pr edit` against the
live label set. The remove/add sets live in the JSON; edit there, never here.

| Edge | Meaning |
|---|---|
| `verdict-approve` | clean approval; also clears `fleet:has-nits` on a re-review |
| `verdict-approve-nits` | approval with a non-empty `### Nits` section |
| `verdict-needs-fix` | send back (the only send-back edge) |
| `verdict-needs-opus-recheck` | sonnet-reviewer escalation; sets no verdict |
| `design-block` / `design-unblock` / `design-propose` | the design-escalation cycle |
| `plan-propose` / `plan-approve` / `plan-reject` | the planning gate |
| `smoke-verify-{linux,macos,windows}` | cross-host smoke passed |

Every verdict edge also removes `fleet:needs-opus-recheck` and
`fleet:awaiting-upstream-review`, and consumes the re-review triggers
`fleet:changes-made` / `human:re-review` (the escalation edge too): a trigger
left under a verdict would re-dispatch the sonnet lane every tick.

## Queue and planning (issues)

- `human:approved` — **human**. "Work on this." Ingest keys off it (or
  `fleet:agent-approved`). Kept through every park (`fleet:needs-human`,
  `fleet:gated`, `human:owned`); an agent never strips it.
- `fleet:agent-approved` — **author agent, at filing**, on a follow-up that
  meets the lane's bar ([`TASK-FILING.md`](TASK-FILING.md)), or **triage** on a graduated class ([`triage-protocol.md`](triage-protocol.md) § Graduation). Approval-equivalent
  to `human:approved` and never removed (`gh issue list --label
  fleet:agent-approved` is the audit trail of work that queued without human
  triage). Never on another agent's issue, a `fleet:coding-improvement` ticket,
  an epic, or gated-self-config work. Human veto: close, or park with
  `human:owned` / `fleet:needs-human`.
- `fleet:epic` — **human**. Umbrella whose body lists `- [ ] #N` children
  under `## Children`. Ingest skips it; children ingest individually. The
  epic-steward owns the checklist, the `## Steward ledger` comment, and
  close-out ([`epic-steward-protocol.md`](epic-steward-protocol.md)).
- `fleet:queued` / `fleet:task` — **`fleet-queue-ingest`**, once approval
  is observed and the issue has a `## Plan` comment or an opt-out
  (`human:no-plan`, `fleet:no-plan`, a `[no-plan]` tag, "investigation
  spike"). Ingest stamps every approved, non-skip task up front, with its
  model label and `fleet:blocked` where a predecessor is open.
- `fleet:master-red` — **master-CI scout and auto-merge host reader**, on the
  single open incident for an engine workflow. Only a fixing PR closes it. It
  is approved, no-plan work, elected before all other work
  ([evidence, culprit and order](../design/master-red-recovery.md)).
- `fleet:fable` / `fleet:opus` / `fleet:sonnet` — **ingest**, from the
  `**Model:**` field (opus when absent). The dispatcher launches each iteration
  with its task's class and `fleet-claim` exact-matches it. A reviewer may add
  `fleet:fable` to a PR to route an approach-is-wrong fix. Two mechanisms move a
  task up the ladder after ingest and nothing moves it down: a worker's own
  step-8a re-tag on its claimed task, and reconcile R9, which re-tags a
  `fleet:sonnet` backing issue to `fleet:opus` while any of its PRs is parked in
  the design lane. [`FLEET.md § Model split`](FLEET.md).
- `fleet:blocked` — **ingest**. Queued, but a `**Blocked by:**` predecessor
  is open. `fleet-claim` refuses a plain claim; `--stackable-on <blocker
  PR>` works. Ingest removes it after a live state re-check once the last
  blocker closes. [`fleet-queue-stacking.md`](../design/fleet-queue-stacking.md).
- `fleet:needs-plan` — **ingest**: approved, unplanned, not opted out. A
  dispatcher-assigned planner (`FLEET_PLAN_ISSUE`, under a `fleet:planning-*`
  claim) or the architect posts the plan and applies `plan-propose`
  ([`PLANNING-PROTOCOL.md`](PLANNING-PROTOCOL.md)). Workers never self-select
  one. Retracting gate: landing on an already-queued issue makes the next ingest
  remove `fleet:queued`, and `fleet-claim claim` refuses meanwhile.
- `fleet:plan-review` — **planner** sets (`plan-propose`); the **plan
  reviewer** (architect or opus-reviewer) clears with `plan-approve`
  (queues on the next ingest) or `plan-reject` (back to `fleet:needs-plan`
  with a comment naming the gaps). An ingest-skip label on both the scout
  and ingest sides; the two sets must stay in sync. Also applied at filing
  by an agent-approved follow-up filed with a `## Plan` comment.
- `human:no-plan` — **human, at filing**: skip planning, queue directly.
  The `[no-plan]` token and "investigation spike" are honored the same way.
- `fleet:no-plan` — **author agent** (or a `verification-run` triage stamp), the
  agent twin of `human:no-plan`, applied with `fleet:agent-approved` when the fix
  is bounded to one session (single module, no design choice, runnable criteria). Never
  together with `fleet:plan-review`.
- `human:revise-plan` — **human only**, on a plan in review whose approach
  needs rework, with a comment. On the next tick ingest adds
  `fleet:needs-plan`, strips `fleet:plan-review` / model / `fleet:blocked`,
  consumes this label, and keeps `human:approved`. Pre-queue only; a queued
  stale plan uses [`PLANNING-PROTOCOL.md`](PLANNING-PROTOCOL.md)
  §"Re-planning a stale queued plan".
- `fleet:needs-info` — on an **issue**: ingest, alongside `fleet:queued`,
  when no worker could start; workers skip; the human adds detail and
  removes it. On a **PR**: the merger, for an accidental fork (branch
  inherited another open PR's commits but targets `master`); the PR leaves
  the merger queue until the human links or re-scopes it.
- `fleet:needs-human` — **author worker** (a queued task whose remaining step is
  a gated self-config edit: comment what the human must apply, remove
  `fleet:queued`, add this, release), **planner** (a `fleet:needs-plan` issue no
  planner can plan — premise refuted, target code absent, parent design-blocked,
  direction needs a human: comment, add this, **keep** `fleet:needs-plan`, release
  the planning claim), **tier-0** (an approved child orphaned from a merged
  parent cannot be repaired), **reconcile R12** (a PR's later red head), or **dispatcher** at
  the per-target cap. Keeps `human:approved`; ingest, both planning projections, `fleet-claim
  claim` / `stack` / `planning-claim`, and (on a PR) the merger's own skip sets skip it too. Not for a PR whose merge alone waits: that is a merge hold.
- `fleet:needs-perf-capture` — **human/architect**, on an engine issue or PR with one authorized JSON capture fence. It parks every lane; the no-model macOS daemon removes only this label after a clean, fully posted report. Body edits require reapplication; one disturbed attempt retries.
- `fleet:scope-shipped` — **ingest** pre-flight: a merged PR references #N, so the scope landed elsewhere. Set with a comment citing the PR; ingest skips it; the human closes after verifying coverage.
- `fleet:coding-improvement` — **anyone**, only for a validator-shaped
  improvement (a check, ratchet, lint, or test) with the incident that
  fired; prose-rule proposals are not filed (FLEET.md §"Improvement
  posture"). Classification tag only: no `human:approved` /
  `fleet:queued`; the human-cued `triage-coding-improvements` batch
  drains it, accepting a validator or closing.
- `fleet:triage-recommend` — **triage role**
  ([`triage-protocol.md`](triage-protocol.md)), with a `## Triage` comment, on
  every verdict that is not a graduated stamp. Inert; routes the issue into
  `fleet-decisions`. The human acts and removes it, which re-arms re-triage.
- `human:owned` — **human** de-queue on an issue: ingest never re-stamps
  `fleet:queued`. Reconcile R6 flags `fleet:queued` + `human:owned` and
  never auto-strips either.
- `fleet:in-progress` — a worker holds the issue's claim; set and retained
  with `fleet:claim-*` (below).

## Campaign membership

`fleet:campaign-<slug>` is contributor-authored membership, not a claim or queue state; it survives merge. See [shared participation](campaign-protocol.md#shared-participation).

## Claims (dynamic, script-owned)

`fleet-claim` owns these labels; never add them by hand. Acquisition requires
two complete live label reads with no contender; the POST never grants ownership
([claim consistency contract](FLEET.md#claims)). Host-qualified names distinguish pools across hosts.

| Label | Surface | Taken by | Released by |
|---|---|---|---|
| `fleet:claim-<host>-<agent>` | PR | `fleet-claim pr-claim <pr> <agent>` — persistent ownership across interactive sessions | `pr-release <pr> <agent>` explicitly hands it back; no TTL, heartbeat or dispatch expiry |
| `fleet:claim-<host>-<agent>` | issue | `fleet-claim claim` (after the per-host `mkdir` lock under `~/.fleet/claims/`) | retained through the PR lifecycle and on the closed issue as the record of who worked it; `release` clears it and `fleet:in-progress` only when no live PR backs the claim and no other host's claim is live. Behind a `fleet:wip` PR, reconcile R7/R2 do not count a label naming this host with a known agent that no FS claim, reservation or live dispatch record vouches for (a dead pane's label); foreign-host and `-unknown` labels always count |
| `fleet:reviewing-<host>-<agent>` | PR (issue for plan review) | `review-claim` — reviewers and smoke runs | `review-release --require-verdict` after a verdict; plain `review-release` for no-verdict exits, smoke, plan review; the orphan sweep covers both PRs and plan-review issues |
| `fleet:amending-<host>-<agent>` | PR | `amending-claim` — the single mutex for every feedback path | `amending-release` at the terminal step, which clears an answered verdict tier first |
| `fleet:resolving-<host>-<agent>` | PR | `resolving-claim` — semantic-conflict resolution | `resolving-release` |
| `fleet:planning-<host>-<agent>` | issue | `planning-claim` — the dispatcher before a plan dispatch, or the architect | `planning-release` after `plan-propose`; `fleet-dispatch-wrap` when a resume discards the assignment |

Persistent PR ownership blocks foreign amendment and conflict pickup, including human feedback,
while allowing review. The interactive owner handles feedback directly and still takes a transient mutation claim before editing;
`fleet:wip` controls review readiness. Resume with the same dedicated agent name.
Handoff or abandoned ownership needs explicit release; failed removal needs explicit retry,
never orphan replay that could erase resumed ownership. Issue claims are unchanged.

`cleanup --gh` sweeps transient claims after their TTL (30 min for review/amend/resolve;
`FLEET_CLAIM_STALE_SECS_PLANNING` for planning), or after a missing/mismatched same-host
liveness marker exceeds `FLEET_CLAIM_PRLABEL_ORPHAN_GRACE_SECS` (120 s), and replays orphans.
A past-TTL `fleet:amending-*`, `fleet:claim-*` or `fleet:stewarding-*` label survives while live;
another host's stays until a 12 h backstop ([`fleet-claim-liveness.md`](fleet-claim-liveness.md)).
Reviewer projections skip `fleet:amending-*`; worker feedback/conflict tiers skip
`fleet:reviewing-*` and each other's mutation claims. The live precheck and both
confirmation reads arbitrate the symmetric excluded-prefix union; same-agent
lane transitions remain allowed.

For `fleet:amending-*` the confirmed-orphan marker is the **dispatch**, not
the pane: `amending-claim` stamps the claiming iteration's `FLEET_DISPATCH_ID`
into `~/.fleet/amend-snapshots/<pr>.json`, `fleet-dispatch-wrap` records
each worktree's current dispatch at launch, and a same-host label whose
owner is no longer that dispatch is the confirmed orphan the 120 s grace
applies to (why not the heartbeat: [`fleet-claim-liveness.md`](fleet-claim-liveness.md)).

The pre-claim `fleet-dispatcher` takes for a `feedback` or `task` target is
acquired before the iteration that will own it has an id, so it records the
`preclaim` sentinel instead. An amending pre-claim reads as live for
`FLEET_CLAIM_PRECLAIM_GRACE_SECS` (300 s) from the snapshot's
`acquired_epoch` without consulting the heartbeat, and never as superseded;
the role's step-a re-acquire overwrites it with the minted id and ends the
window. Past the grace, the dispatch record naming the target keeps it for
as long as the iteration runs.

Claim and sweep are separate processes, so the verdict alone does not close
that window: `cleanup --gh` can judge the carried label from the old record,
the claim can then re-read its label as held and stamp the sentinel, and the
sweep removes the label off its earlier verdict. Both sides therefore run
their read-decide-act under a per-PR lock beside the record
(`~/.fleet/amend-snapshots/<pr>.lock`), bounded (a held lock is waited on,
then the caller fails closed; a holder older than 10 min is stolen as
crashed) and owned (a resumed stale holder releases nothing, stamps nothing,
issues no removal, and fails). A removal already out cannot be recalled, so
a sweep, release or tier clear declares it in an intent file that lasts as long as
its lock, and while that writer is alive every claim refuses — the label's own
agent included, since a claimant on another host sees only the GitHub label
set and could take a second hold nothing local can revoke — and every other
sweep skips the label. Nothing is ever re-added from local state; a dead
writer's intent is retired by the next lock holder; it is renamed into place,
never rewritten, and an unreadable one is a live fence until it is past the
lock's presumed-dead bound. Rationale: `fleet-claim`'s `_amend_lock_acquire`.

## Review verdicts (PRs)

- `fleet:approved` / `fleet:has-nits` / `fleet:needs-fix` — **reviewer agents**,
  via the `verdict-*` edges. `fleet:has-nits` rides with `fleet:approved` and
  means the nits are worth one amend push ([`REVIEWER-PROTOCOL.md § Nits vs
  needs-fix`](REVIEWER-PROTOCOL.md)). `auto-rereview.yml` swaps `fleet:approved`
  for `human:re-review` on substantive PR changes unless the pushed or live
  head already has fleet approval. An author never re-adds it.
- `fleet:needs-opus-recheck` — **sonnet-reviewer at sonnet class**, instead
  of a verdict, when its pass ends `Opus recheck required:` (a first pass
  the dispatcher ran at opus class is final and never stamps it —
  REVIEWER-PROTOCOL.md § "Review class"). The signal
  `project_opus_reviewer` wakes on; every opus-reviewer verdict edge
  removes it. Dormant under the review-skip labels. `fleet:has-nits`
  alongside it is not a verdict; the worker feedback tier skips such PRs,
  and so does the sonnet lane until a re-review trigger appears (the
  missing verdict label is the escalation, not an unreviewed PR).
- `fleet:changes-made` — **author worker** after pushing a feedback fix,
  and on the ESCALATE swap. Re-triggers review (`RECHECK_LABELS`); the
  verdict edge consumes it. Also added whenever clearing a feedback label
  would leave no verdict label.
- `fleet:awaiting-upstream-review` — **reviewer**, on a stacked child whose
  upstream is not yet approved; cleared on the next pass or by any verdict
  edge. Keeps an approved child from pulling an unapproved parent in via a
  coupled stack merge. A child that goes CONFLICTING under the hold is
  merger work once its upstream is approved (the scout's
  `stacked-child-conflict` row): tier-0 routes it to the LLM pass, which
  rebases it onto its base, and the reviewer admits it when it is
  MERGEABLE again. No lane touches it while the upstream is unapproved.
- `human:re-review` — **human** pushed commits and wants a re-review;
  cleared by the verdict edge.
- `human:hold` — **human**: `fleet-automerge` never merges it. The fleet's `gh` launchers refuse a dispatched session's write to it; agents use the next label.
- `fleet:merge-hold-<comment id>` — **any fleet session**, through `fleet-merge-hold set <PR> --reason <why>` with one of `--after-merge`, `--after-close`, `--reading` or `--owner-step` (the owner's `human:baseline-raise`, never the merge decision): only the merge waits, and review, amend, conflict and rebase work go on. Use it in place of `fleet:needs-human`, which stops every lane, when the PR itself is done. The fleet's `gh` launchers refuse direct writes by dispatched sessions. A label with no record, `fleet:merge-hold` alone included, blocks and is flagged. R17 lifts a met hold; for a reading it leaves `fleet:merge-hold-<comment id>.<head>`, which lets only that head merge. An owner step is met once the owner's `human:baseline-raise` is on, and the merge does not wait for the lift ([lane](../design/auto-merge-lane.md#merge-holds)).
- `human:baseline-raise` — **repository owner**: permits baseline growth, and is the owner's whole step: the lane merges the PR once it is approved and `baseline-edits` is current. A dispatched session's write to it is refused (`fleet_label_guard.py`).
- `fleet:auto-merged` — **`fleet-automerge`**, after its squash merge; the
  permanent audit trail, never removed, refuses a second pass.
- `fleet:checks-red` — **reconcile R12** compared an approved master-based engine PR's red head with the
  master base that run tested (ungraded: the graded runs around it), then handed an own failure, or one unread for 4 h, to
  `fleet:needs-fix` (first) or `fleet:needs-human` (later). Inherited, never-started, stale: not routed. A stack child keeps `fleet:approved`.
- `fleet:merger-cooldown` — **merger** touched the PR; skip until the next iteration.
- `fleet:sweep-cooldown` — **`fleet-claim cleanup --gh`** removed the PR's
  `fleet:amending-*` / `fleet:resolving-*` claim on age alone, without proof its
  owner was dead. The **dispatcher** withholds the PR's `feedback` / `conflict`
  target while `updatedAt` is younger than `FLEET_CLAIM_SWEPT_COOLDOWN_SECS`
  (default 1800). A won `amending-claim` / `resolving-claim` removes it; so
  does the sweep once the PR has been quiet past the cooldown.

## Feedback and amendment (PRs)

Protocol: [`FLEET-FEEDBACK-HANDLING.md`](FLEET-FEEDBACK-HANDLING.md).

- `human:needs-fix` / `human:blocker` — **human**; the top feedback tier.
  The worker claims (`amending-claim`), then either AMENDs (add
  `fleet:human-amending`, drop `fleet:approved`, fix, push, swap that to
  `fleet:changes-made`; the release removes the tier) or ESCALATEs (file the follow-up, swap to
  `fleet:human-deferred` + `fleet:changes-made` in one call, keep
  `fleet:approved`). Re-adding `human:needs-fix` forces AMEND.
- `fleet:human-amending` — "hold merge, fixes pending."
- `fleet:human-deferred` — concerns filed as a follow-up, PR internally OK. Not a merge gate
  (every PR is human-merged); the merger does not skip it. Scoped to the diff at defer time: new
  commits drop it and the PR re-enters review, honoring the linked issue without re-raising.
- `human:wip` — **human** is editing the PR; every agent stands off.
- `fleet:wip` — **author worker or campaign driver** while a PR is not ready for review;
  reviewers skip it. Not on Cursor / human-ready PRs; not on issues. It is the only WIP mark: a
  fleet PR is never a GitHub draft (the review lane skips drafts; `fleet-transition
  hand-to-review <N>`, `fleet-pr-stamp` and R15 mark one ready).
- `fleet:stalled` — hourly `fleet-stalled-sweep`, **scout**-spawned on the authoritative
  poller: a `fleet:wip` PR idle 7+ days by `updatedAt` takes the label plus one comment;
  `human:wip` / `fleet:awaiting-infra` exempt, design parks not. Removal bumps `updatedAt`,
  re-arming the timer; the sweep drops the label once `fleet:wip` is off. Closing the PR is the
  reap path — `cleanup --gh` then sweeps the issue's claim labels once the TTL passes.

## Escalation and parks

- `fleet:design-blocked` / `fleet:design-unblocked` — the worker escalates
  (`design-block`), the architect, the steward or the dispatched
  design-answerer answers (`design-unblock`), the
  worker clears on resume or re-escalates with `design-block`. Mutually
  exclusive; coexist with `fleet:wip`. Reviewers skip design-blocked PRs. The
  resume tier is opus+-only, so a design-parked PR must have an opus+ backing
  task: reconcile R9 re-tags a `fleet:sonnet` backing issue one class up while
  the PR is parked. [`FLEET.md § Design-escalation flow`](FLEET.md).
- `fleet:design-proposed` (PR) / `fleet:steward-proposal` (umbrella issue)
  — **epic steward**. `design-propose` parks a design-blocked epic child
  whose question is novel; reviewer, merger and reconcile skip it;
  `design-unblock` clears it. The umbrella label is the pending-answer
  queue: the dispatched **design-answerer** (`FLEET_DESIGN_ANSWERER=1`,
  [`design-answerer-protocol.md`](design-answerer-protocol.md)) or the human
  answers inline and removes it, which re-fires the steward; a product call
  the answerer will not make gains `fleet:needs-human` beside it and waits
  for the human. [`epic-steward-protocol.md`](epic-steward-protocol.md).
- `fleet:gated` — **whichever agent first hits the auto-mode self-edit
  gate**: the merger (a conflict whose whole surface is gated, instead of
  `fleet:semantic-conflict`) or a worker (a gated semantic conflict; a
  `fleet:needs-fix` PR whose whole fix surface is gated —
  FLEET-FEEDBACK-HANDLING.md DEFER; an issue whose task needs a gated
  edit). A hard human-only stop: every picker skips it on PRs and issues,
  `human:approved` is kept. Distinct from `fleet:human-deferred`, which is
  mergeable and which the merger does not skip.
- `fleet:awaiting-infra` — **worker** park on a PR that is complete but
  unverifiable on any host until another issue lands: remove
  `fleet:design-unblocked`, add this, append `Parked-until: #<issue>` to
  the PR **body** (not a comment) on its own line — the **backing issue** of
  the blocking PR, never the PR number (reconcile unions the `#N` run after
  **every** marker line and un-parks only when all read CLOSED or MERGED, so
  dropping a blocker means deleting its marker; the other fleet repo's issue
  is `IrredenEngine#N` / `irreden#N`, checked there — a park, never a
  `declined:` exit; marker grammar: FLEET-FEEDBACK-HANDLING.md § PARK),
  comment the rationale, keep `fleet:wip`, `fleet-claim release <N> --wip-ok`.
  Never park on a smoke label or a host-only verification child
  ([`FLEET-CROSS-HOST-SMOKE.md § Ledger, not a gate`](FLEET-CROSS-HOST-SMOKE.md)).
  Reconcile R7/R2 skip it; R8 removes it when the blocker closes, after
  which R7 re-arms `fleet:design-unblocked`. A park with no parsable line
  accrues to `fleet:state-drift`. Not needed when the backing issue is
  `fleet:blocked` (R7 skips those) or the residual is host-class-only
  (`fleet:needs-gl-host`, `fleet:needs-macos-host`).
- `fleet:semantic-conflict` — **merger**, either repo, when the rebase is
  not mechanical (`fleet:approved` removed). Cleared by an opus+ worker
  that resolves it (rebase, build-verify, push; game via the game worktree
  + `--repo jakildev/irreden`) or escalates to `human:needs-fix`. Claimable
  only while live `mergeable == CONFLICTING`, no exclusion label, no
  feedback or design-resume tier owing (that lane goes first), no
  `fleet:resolving-*`, no design park, no live `fleet:reviewing-*` or
  `fleet:amending-*` (the lane force-pushes; both namespaces are disjoint,
  so each is excluded explicitly); stacked children defer to their base. Counts as one opus
  item in the class election, ranked ahead of feedback and ordinary tasks.
- `fleet:needs-gl-host` / `fleet:needs-macos-host` — issue and PR. **Human/architect** signal
  (GL scout backstop, precision-first: an explicit Linux / Windows / OpenGL need or a
  `src/opengl/` file, never `.glsl` or `src/metal/`) naming the host (GL 4.5, or macOS) the
  task or remaining work needs; swapped, never carried together; the macOS one beats an
  inherited `**Host:**` pin. Enforced by dispatch, `claim`, `amending-claim`. On a PR: stamped
  at unblock or for a host-only residual, removed by the finishing pane, dropped by a new tier
  (`verdict-needs-fix` / `verdict-approve-nits`; R14 if hand-applied later). The pane taking
  that review re-stamps it if the review or host-only evidence still needs that host.
- `fleet:backend-symmetric` — issue only. **Human/architect** (scout
  backstop: the body cites a real `.glsl` and a real `.metal`). Paired with
  `fleet:needs-gl-host` it narrows the issue-claim refusal to hosts that
  are neither Metal nor GL; the GL runtime residual rides
  `fleet:needs-{linux,windows}-smoke`. Never narrows the PR path.
- `fleet:state-drift` — **reconcile**'s single deduped tracker for
  flag-only findings (R2, R6, malformed parks) that persist
  `FLEET_RECONCILE_DRIFT_TICKS` (3) `--apply` ticks. Body refreshed in
  place; auto-closed once every finding clears.

## Cross-host smoke (engine and game PRs)

Protocol: [`FLEET-CROSS-HOST-SMOKE.md`](FLEET-CROSS-HOST-SMOKE.md).

- `fleet:authored-on-{linux,macos,windows}` — **`commit-and-push`** at PR
  creation. A permanent fact, not a state.
- `fleet:needs-{linux,macos,windows}-smoke` — **reviewer**, after the
  verdict; the engine reviewer mirror mints them on engine PRs and the
  game reviewer mirror mints the same labels on game PRs, and the one
  smoke lane (repo-agnostic since #2865) clears both. OpenGL is one tier
  (`linux` or `windows`, never both); Metal (`macos`) is another. Cleared
  by `smoke-verify-<host>` on success (Windows: the native fleet, or
  `platform-catchup`); on failure the label stays and the verdict drops to
  `needs-fix`. Not a merge gate: the label is smoke debt that rides onto
  the merged PR and is repaid in merge order
  ([`FLEET-CROSS-HOST-SMOKE.md § Ledger, not a gate`](FLEET-CROSS-HOST-SMOKE.md)).
  The OpenGL tier is minted as `windows`; `fleet:needs-linux-smoke` is
  retired for minting and survives only as ledger on older PRs.
- `fleet:verified-{linux,macos,windows}` — **smoking agent**; permanent
  audit trail, not read by the merge gate.

## Provider routing (catalog only, not in the state machine)

- `fleet:author-claude` / `fleet:author-codex` — PR provenance: the most
  recent implementation provider. Set by `commit-and-push`, re-stamped on each
  amend by `fleet_runtime.stamp()` (swaps the pair in one edit, refuses under a
  reviewer role), and backfilled from a head's Claude trailer by the scout's
  `fleet-pr-stamp --backfill`, never for Codex ([`CODEX.md`](CODEX.md)). Under
  `FLEET_CROSS_PROVIDER_REVIEW=1` the review goes to the other provider; absent,
  to any available one. Two author labels is a hard error. Not for issues.
- `fleet:same-provider-review` — **dispatcher**; audit trail, never removed or
  read: a review ran on Claude, its author's provider, as Codex was closed.
- `fleet:runtime-claude` / `fleet:runtime-codex` — human pin of an issue or
  PR to a provider, honoured ahead of every other signal for non-review
  dispatch (on a review, a Codex pin only blocks the Claude fallback); two pins
  is a hard error. Unpinned feedback and conflict follow the author stamp, else
  `FLEET_WORKER_RUNTIME` decides (a provider name pins globally; `balanced`
  hashes the target, so the split is stable across hosts and restarts and
  spreads assignments, not subscription use). A `FLEET_RUNTIMES="claude"` host
  waits for a Codex-bound item rather than substituting. [`CODEX.md`](CODEX.md).

`fleet:nit-of-pr` (REVIEWER-PROTOCOL.md § Nit-tracking issues) is a
reviewer convention the merger's auto-close reads; it is not in the catalog.

## Retired

`human:review-plan`, and the stacking labels `fleet:stacked`, `fleet:awaiting-base`,
`fleet:needs-base-update`, `fleet:stacked-rebase`, `fleet:fork-of-other-pr` (native stacks own
that state; `scripts/fleet/legacy/stacked-prs/README.md`). A straggler is inert: treat it as
skip/handoff, never re-apply.

## Reconcile

`fleet-claim reconcile` cross-checks the four claim surfaces (labels, open-PR state,
host-local FS claims, worktree reservations). Report-only by default; `--apply` performs R1
(stale claim), R3 (reservation mismatch), R4 (contradictory / orphaned labels), R7 (re-add
`fleet:design-unblocked` to a stranded `fleet:wip` PR — neither design label, `fleet:queued`
issue, no claim or only own-host claim labels no FS claim / reservation / dispatch record
vouches for — after the drift-tick threshold; skips `fleet:blocked`,
`fleet:design-proposed`, `fleet:awaiting-infra`), R8 (un-park), R9 (re-tag a `fleet:sonnet`
backing issue to `fleet:opus` while any of its PRs carries a design-lane label, so the
opus+-only resume tier has a class to dispatch), R10 (remove this host's `fleet:amending-*`
label whose owner is dead or unvouched past the TTL, through `cleanup --gh`'s locked sweep),
R12 (hand off an approved engine PR's own red checks, on the host whose master-CI watch is
fresh), R13 (close a queued issue whose worker decline and branch match name one merged PR),
R14 (drop a PR's host pin under a feedback tier applied after it), R15 (mark ready a
fleet-labelled draft without `fleet:wip` / `human:wip`; failing repairs join the drift tracker) and
R17 (lift a met `fleet:merge-hold-*`, flag one nothing can lift; take hold labels off merged and closed PRs, then archive and delete a [name nothing carries](../design/auto-merge-lane.md#merge-holds)).
R2 (same claim reading on a wip PR), R6, R11 (a same-repo `Blocked by:` ref that 404s) and R16 (an open
issue a merged PR `Refs`; a green incident) are flag-only. Runs at `fleet-up` boot and queue-manager edges.
