# Fleet feedback-label handling

Procedure for addressing the feedback labels a reviewer or human sets on
an open PR. `role-worker.md` pulls it in at its step 1; the architect
follows it when the human directs it to a PR. Label semantics:
[`fleet-labels-reference.md`](fleet-labels-reference.md).

---

## When to invoke

Each iteration, before new work, address the oldest flagged PR in the
highest tier you own, matching the cached `labels` arrays
(`~/.fleet/state/state.json`) — no fresh `gh pr list`. Address all flagged
PRs before any other work.

## Priority order

One PR per iteration, oldest within each tier:

1. `human:needs-fix` / `human:blocker`.
2. `fleet:needs-fix`.
3. `fleet:has-nits` — approved, but the labeled nits land before merge;
   address every one unless purely subjective.
4. `fleet:design-unblocked` — follow its two-source handling under
   [Reading the feedback](#reading-the-feedback). **Opus+ classes only** — a
   design-parked PR always has an opus+ backing task: `fleet-claim reconcile`
   R9 re-tags a `fleet:sonnet` backing issue to `fleet:opus` while any of its
   PRs is design-parked.

Skip a PR carrying persistent `fleet:claim-*` ownership unless you are its
explicitly assigned owner; human feedback does not transfer ownership.
See [persistent PR ownership](fleet-labels-reference.md#claims-dynamic-script-owned).

Skip `human:wip`; `fleet:semantic-conflict` at sonnet class (the opus+
lane, `role-worker.md` step 1c; its escalation to `human:needs-fix`
re-enters tier 1); a `fleet:amending-*` label (another worker's claim; the
Step a claim is the real mutex); `fleet:needs-gl-host` unless this host is
GL-capable (`{linux, windows}`); `fleet:needs-macos-host` unless this host
is macOS (a new tier lifts the pin: § "Host pins and new reviews"); a
`fleet:reviewing-*` or `fleet:resolving-*` label held by another agent (a
review is mid-flight and your force-push would land its verdict on a diff
nobody read; a conflict resolution force-pushes the same head);
`fleet:needs-opus-recheck` (`fleet:has-nits` beside it is not a verdict —
the pending opus pass owns the PR); a live
`fleet:design-blocked` / `fleet:design-proposed` park still carrying
`fleet:needs-fix` or `fleet:has-nits` (whichever lane parked it, the fleet
tier is stale until `fleet:design-unblocked` re-arms it); a live
`fleet:awaiting-infra` park still carrying a fleet verdict tier (the PR is
complete — its own `Parked-until: #N` line names the open blocker, and the
tier is stale until `fleet-claim reconcile` removes the label once that
blocker closes; do not strip the label yourself).
`amending-claim` re-checks the live labels before its lock, label POST, or
incumbent ownership refresh. It refuses a PR with no worker tier, a fleet tier
suppressed by the scout's skip labels, or an absolute `human:wip` /
`fleet:gated` park. `human:needs-fix`, `human:blocker`, and the in-flight human
AMEND marker `fleet:human-amending` outrank suppressible parks;
`fleet:design-unblocked` remains actionable through `fleet:wip`. A failed live
fetch is re-read a bounded number of times (every lane's precheck does), then
refused with a distinct reason, before any POST. The cross-lane backstop still
refuses reviewing / resolving / foreign amending claims, and its independent
two-read confirmation with `review-claim` and `resolving-claim` closes the
observed snapshot race. The scout's `worker_feedback_labels()` enforces the
reviewing / resolving / opus-recheck / design-park / awaiting-infra skips in
both the worker trigger and `projections/worker.json`.
The reviewing skip, a live foreign `fleet:amending-*` claim, and a
`fleet:design-blocked` / `fleet:design-proposed` park also bar the
conflict-resolution lane (`role-worker.md` step 1c), which force-pushes too:
`_semantic_conflict_claimable` suppresses the item and `resolving-claim`
refuses the claim through the same confirmation. A pane already holding the
other claim passes the claim-side gate.

## Step a — claim the PR atomically (before anything else)

The dispatcher launches your role into every idle pane on one trigger, so
two workers routinely select the same PR. The atomic claim, taken before
reading feedback or touching a label, is what makes pickup safe:

```
fleet-pr-claim-feedback <N> <your-worktree-basename>
```

(`--repo jakildev/irreden` for game PRs.) It wins the lex-min
`fleet:amending-<host>-<agent>` claim, then composes
`fleet-pr-checkout-detached` — fetch the head ref, `git checkout --detach
origin/<head-ref>`, write the `.git/fleet-amend-ref` sentinel — and
releases the claim if the checkout fails. There is no busy-branch filter;
any number of worktrees may sit on the same commit, and concurrency safety
is `--force-with-lease` at push time. A dispatched `feedback` target
arrives with the claim held; run the command anyway for the checkout
(re-acquiring your own label refreshes its ownership only while the live
worker-tier gate still admits the PR).

- **Exit 0** — you own the PR and it is checked out detached; reviewers
  skip it while the claim stands.
- **Non-zero** — lost the claim, `gh` unreachable, or the checkout failed
  (already released). Skip the PR without reading or labeling it.

The claim covers every feedback path and both dispositions, is held for
the whole iteration, and is released once (Step e, or the end of ESCALATE
/ DEFER). An abandoned claim is swept by `fleet-claim cleanup --gh`: once a
later dispatch of any role lands in that worktree the claim's recorded
owning dispatch is superseded, which proves the owner ended, and the sweep
reaps it after a 120 s grace. Until such a dispatch lands, the claim
outlives the 30-min TTL only while its owner is live — a dispatch record
naming the PR, or a fresh heartbeat under the claim's own dispatch id
([`fleet-claim-liveness.md`](fleet-claim-liveness.md)). The pane heartbeat
alone proves nothing here (`FLEET-RUNTIME.md` § "Heartbeat — step 0").

A **reservation resume** (step 0.5) runs under a new dispatch, so its
predecessor's claim is a confirmed orphan and is reaped. Re-run
`fleet-pr-claim-feedback <N> <worktree>` rather than assuming you inherit
the label; a label you already hold is confirmed without a re-POST only when
the live worker-tier gate still admits the PR, and either successful path
rewrites the record under the new dispatch id. A
`--resume` continuation is the same dispatch and needs nothing.

## Reading the feedback

```
fleet-pr comments <N>
```

Live-first, so it includes the verdict that woke you; if it prints
`serving cached snapshot from <time>; newer comments/reviews may be
missing`, the missing item is likely the one you were dispatched for.
Build a checklist with one item per output line — every `[comment …]`,
`[review …]` summary, and `[path:line]` thread — and address every item;
the Step e summary confirms each. Older perf-gate reports are the one omission,
counted on their own line; `--all-perf` prints them.

- **`fleet:has-nits`**: the latest review's `### Nits`, landed in one
  batched push. `### Nits (follow-up)` items ride your next PR on that
  surface, never an amend.
- **What the reviewer supplies is input, not a patch.** Resolve a
  `file:line` or precedent citation against the head under review (you are
  on it; `origin/master` only for precedents outside the diff). Re-derive a
  supplied value against constraints the reviewer had no reason to check;
  for a measurement, require the method that reproduces it
  (`AUTHOR-PIPELINE.md` § "Acceptance evidence"). For an explanation you
  will transcribe into a body or doc, verify the consequence, not the
  cited mechanism. If it does not hold, say so in the summary and take or
  propose an alternative.
- **`fleet:design-unblocked`**: also re-read the issue's newest `## Plan`
  and every later `## Plan corrections` (`fleet-issue view <N>`) — you may
  be resuming someone else's escalation, and the PR plus the issue are the
  whole handoff. With design history, the architect's latest PR comment
  wins. A `fleet:wip` PR with no preceding design park or architect direction
  is an R7 re-arm: read its body and thread, then finish its stated residuals
  and plan criteria, use
  [PARK](#park--a-fleetdesign-unblocked-pr-nothing-can-verify) when complete
  work is externally blocked, or close an obsolete PR. Never decline this
  shape solely because architect direction is absent.
- **Carried-over measurements are unverified.** Uncommitted or unpushed
  numbers left by a prior iteration are re-run on your host before
  pushing; the pushed head plus plan and comments is the handoff, never
  the local tree.

### PARK — a `fleet:design-unblocked` PR nothing can verify

If the work is complete but cannot be built, run, or verified on any host
until another issue lands, resuming is a no-op every pane repeats
(reconcile R7 re-arms the label). Park it instead:

```
gh pr edit <N> --remove-label "fleet:design-unblocked" --add-label "fleet:awaiting-infra"
```

then append `Parked-until: #<blocker-issue>` to the PR body — not a
comment — on its own line (several blockers as `#A, #B` or one marker line
each, every line counts, so a re-park appends a line and dropping a blocker
means deleting its marker; a blocker in the other fleet repo as
`IrredenEngine#N` / `irreden#N` or `owner/repo#N`, while a qualifier naming
neither fleet repo is no blocker at all; a list bullet or paired
bold/backtick emphasis is tolerated, a marker mid-sentence is not), comment
the rationale, keep `fleet:wip`, and release the claim; reconcile un-parks
it when the blocker (every listed blocker, in whichever repo) closes. A wait
on the other repo's issue is this park, not a `declined:` exit — a decline
is remembered against the PR's `updatedAt`: an unmarked one re-dispatches
every 30 minutes until the cap parks it, while a marked one waits for a PR
change. No park
when the backing issue is `fleet:blocked` (a plain label clear is terminal)
or when the residual is host-class-only (`fleet:needs-gl-host` or
`fleet:needs-macos-host` — stamp the one naming the residual's host if the
PR lacks it, drop the other, and leave it for a capable pane). Semantics:
[`fleet-labels-reference.md`](fleet-labels-reference.md)
§`fleet:awaiting-infra`.

### Host pins and new reviews

A tier is new work no pane has sized by host, so it lifts the pin: the
`verdict-needs-fix` and `verdict-approve-nits` edges drop it, and
`fleet-claim reconcile` R14 drops it under a `human:needs-fix` /
`human:blocker` (or any tier) applied after it. The pane that takes the
review sizes the residual from two sources — the review's items, and the
PR's evidence rows or pin-stamping comment (the timeline's `unlabeled`
event under the verdict) that still need the host. Every item needs it:
stamp the pin now, leave the tier, release (the host-class-only branch
above); the fresh stamp outranks the tier, so R14 keeps it. Otherwise fix
what this host can and re-stamp at release only for host-only work left.

## AMEND vs ESCALATE (human-label paths only)

Only `human:needs-fix` / `human:blocker` get a disposition. Fleet-label
paths (`fleet:needs-fix`, `fleet:has-nits`, `fleet:design-unblocked`)
always AMEND, except the DEFER case.

### DEFER (gated-self-config) — fleet:needs-fix only

When a `fleet:needs-fix` PR's entire changed-file set is gated self-config
as defined by `is_gated_self_config` in `scripts/fleet/fleet_gated_self_config.py`,
no class can amend it. The gate is also
content-based — an edit granting a fleet role a new review bypass (a
`fleet-state-machine.json` transition letting a class self-approve its
plan) is blocked on any path; treat it the same way. The PR analogue of
`role-worker.md` step 8b:

1. Comment the precise human fix:
   ```
   gh pr comment <N> --repo jakildev/IrredenEngine \
     --body "Fix surface is entirely gated self-config; cannot amend. \
   Human fix needed: <exact file> — <what to change>. \
   Parking fleet:gated. — worker"
   ```
2. Swap labels, keeping `fleet:approved` if present:
   ```
   gh pr edit <N> --repo jakildev/IrredenEngine \
     --remove-label "fleet:needs-fix" \
     --add-label "fleet:gated"
   ```
3. `fleet-claim amending-release <N> <your-worktree-basename>` — no amend,
   no push.

`fleet:gated` is in every picker's skip set. A partially gated PR is
amended on its non-gated part with the gated part commented for the human.

### AMEND (default)

Fix inline; merge holds until the reviewer re-approves (Step b makes that
visible).

### ESCALATE

File a follow-up and leave the approval intact when the concern is scope
expansion, a downstream-PR dependency rather than a bug in this PR, a
concern the original review explicitly deferred that the human is
overriding into its own design issue, or a fix needing a heavier class
than yours. A `fleet:fable` PR handed to an opus iteration is not that: the
dispatcher degrades it while Fable's usage window is walled, so amend it
(never decline it for class). Default to AMEND when uncertain.

1. Write the issue body to a scratch file with the Write tool, then run
   `gh issue create --repo jakildev/IrredenEngine --title "<short title>"
   --body-file <scratch-file>` with **Context** (escalated from PR #N; each concern
   with file:line), **Why escalating**, **Model:** `opus` or `sonnet`,
   **Area:**, **Blocked by:** `(none)` or `#NNN`, and a suggested approach.
2. Swap labels in one call (no labeless window):
   ```
   gh pr edit <N> \
     --remove-label "human:needs-fix" \
     --remove-label "human:blocker" \
     --add-label "fleet:human-deferred" \
     --add-label "fleet:changes-made"
   ```
3. Keep `fleet:approved`; `fleet:human-deferred` is not a merge gate and
   whoever pushes new commits drops it.
4. Comment:
   ```
   gh pr comment <N> --body "Escalated — filed issue #<M> for the \
   <opus|sonnet> work. Concerns map to <one-line summary>. PR is \
   internally OK to merge if you accept the deferral; re-add \
   human:needs-fix to switch to AMEND mode. — <role-name>"
   ```
5. `fleet-claim amending-release <N> <your-worktree-basename>`; skip the
   AMEND steps.

## AMEND path

### Step b — leave the verdict tier on

A verdict tier stays on for the whole pass: the claim keeps other panes and
reviewers off, and its release clears the tier once the pass has answered
(Step e). For `fleet:design-unblocked`, now run `fleet-pr-clear-feedback-labels
<N> --labels "fleet:design-unblocked"`. For `human:needs-fix` /
`human:blocker`, as separate calls because the removals may be absent:

```
gh pr edit <N> --add-label "fleet:human-amending"
gh pr edit <N> --remove-label "fleet:approved"
fleet-pr-clear-feedback-labels <N> --labels "fleet:human-deferred"
```

A human tier outranks the `fleet:design-blocked` and `fleet:needs-human`
parks, so a pass that parks without a push also names it:
`fleet-pr-clear-feedback-labels <N> --labels "human:needs-fix,human:blocker"`.

#### Worker-only: reserve the worktree for the in-flight amendment

`human:needs-fix` / `human:blocker` only (the architect never reserves).
The issue number comes from the branch (`claude/<issue>-…`); the
reservation makes a `fleet-down` or crash before the push resume the
amendment through the reservation check instead of starting fresh:

```
fleet-claim reserve <issue-number> <your-worktree-basename> <branch>
```

### Step c — address the feedback

Edit, `fleet-build --target <name>`, run the executable if there is one
([`BUILD.md`](BUILD.md)). If the feedback asks for a screenshot pair, run
`attach-screenshots --two-ref` (you are on the detached HEAD it expects);
run `python3 scripts/light-verify.py --if-changed`, the unconditional author-side step in
[`AUTHOR-PIPELINE.md § Build and run`](AUTHOR-PIPELINE.md#build-and-run);
after Step d pushes, append its snippet (URLs already pinned to the
`media` commit it published) to the existing body: `gh pr view <N> --json
body -q .body`, **Write** `.pr-body.md`
(worktree-local, gitignored; no `>` redirects), `gh pr edit <N>
--body-file .pr-body.md`. Never `gh pr edit --body "$var"` (an empty
variable blanks the body).

### Step d — push the fixes

Stage and commit as usual (`/simplify` first), then:

```
fleet-pr-amend-push
```

It reads `.git/fleet-amend-ref` and runs `git push --force-with-lease
origin HEAD:<head-ref>`; if the remote moved since Step a the lease fails
and the iteration exits clean for the next retry. Not `commit-and-push`
(detached HEAD; a PR already exists). A second amend in the same checkout
(CI came back red) uses `fleet-pr-amend-push --continue`
(fast-forward-only); never re-run `fleet-pr-checkout-detached`, which
would orphan the new commit — it refuses and names the commits at risk,
and `--discard` is right only when every commit reports `SUPERSEDED`.
Reconcile the PR body in the same pass: re-derive every count in
`## Summary` / `## Test plan` / `## Acceptance evidence`.

### Step e — ask for the re-review, then release the claim

Re-read the thread first: a tier re-added while it was on leaves no event.
Label swap next, so the PR is never label-less before the re-review:

- `human:needs-fix` / `human:blocker`:
  `gh pr edit <N> --remove-label "fleet:human-amending" --add-label "fleet:changes-made"`
- `fleet:needs-fix`, and `fleet:has-nits` answered without a push (a body
  edit, every nit declined): `gh pr edit <N> --add-label "fleet:changes-made"`
- `fleet:has-nits` with a push — no label; `auto-rereview.yml` swaps
  `fleet:approved` for `human:re-review`. Never re-add `fleet:approved`.
- `fleet:design-unblocked` — no label to add; a finished PR still carrying
  `fleet:wip` goes through `fleet-transition hand-to-review <N>`.

Then, every path:

```
fleet-claim amending-release <N> <your-worktree-basename>
gh pr comment <N> --body "Addressed feedback: <bullet list of what changed>"
```

The release clears the tiers the claim found when the head moved or a re-review
label was added since; else it keeps them and prints why. On exit 1, run it
again. In the comment, one line per finding: what it was, then what changed or
why it was declined. New readings go in the body's evidence table, never here
(`commit-and-push` `procedures/pr-body.md` § "What the page is for").

### Step f — leave the verdict label to the reviewer

If the release kept a tier this pass did answer, remove it with `--labels`;
never stamp `fleet:approved`. If that leaves no verdict label, add
`fleet:changes-made` so the PR re-enters review.

### Step g — downstream propagation is automatic

Native stacks retarget downstream PRs when the upstream merges; `gh stack
sync` propagates sooner, optionally.

### Step h — release the amendment reservation

`fleet-claim release-worktree <your-worktree-basename>` — idempotent, safe on
every path.

### Step i — exit

Exit; do not call `start-next-task` from the feedback path. There is no
reflection step: a fix that revealed a class of defect files a follow-up
([`TASK-FILING.md`](TASK-FILING.md)) only when the improvement is a validator
(a check, ratchet, or test the fleet can execute) and the defect fired —
FLEET.md §"Improvement posture". A rule, a reminder, or a preference is
not filed.

---

## Game-side feedback work

Symmetric across repos: `cd
~/src/IrredenEngine/creations/game/.claude/worktrees/<your-worktree-name>`
before any git/gh op (cwd persists for the iteration), add `--repo
jakildev/irreden` to every `gh` call, and pass it to Step a
(`fleet-pr-claim-feedback <N> <your-worktree-name> --repo jakildev/irreden`).
