# PLANNING-PROTOCOL.md — handling `fleet:needs-plan` issues

How a `fleet:needs-plan` issue becomes a queue-ready task. Used by
`role-worker.md` (plans autonomously, on dispatch) and
`role-opus-architect.md` (plans on request in a design conversation).

**Who plans.** Planning runs at opus class or higher (`FLEET_ROLE_MODEL`);
that is "The flow" below. A **mechanical** task of sonnet class (a
`fleet:sonnet` label, else `**Model:** sonnet` in the body) takes the
[lightweight path](#lightweight-plan-for-mechanical-fleetsonnet-tasks): the
sonnet lane light-plans and self-queues, skipping the opus+ planning pass
and the plan review.

**The plan is a comment, not a file.** The canonical plan is a `## Plan`
comment on the issue, read with any later `## Plan corrections` comments.
Nothing is committed or staged — no plan-doc PR, no plan file in the
implementation PR, no local copy. Drift absorbed at pickup is recorded in
the PR body under `## Plan departures` (§ "Drift at pickup"). Engine-level
*design docs* (`docs/design/<feature>.md`) that need review independent of
a task are a separate docs-first PR — [`architect-protocol.md`](architect-protocol.md)
§"Handling `fleet:design-blocked` PRs".

---

## Plans are lightweight

A plan locks what a reviewer would reject the PR for getting wrong — the
**Scope**, the **Decisions**, the **Acceptance criteria** — and leaves the
rest to the implementer, who absorbs whatever moves between planning and
pickup (§ "Drift at pickup"). A longer, more literal or more choreographed
plan goes stale on the next surface move and costs a re-plan, not a rebase:

- **About a page.** A handful of locked decisions — public names and
  surfaces, formats, ownership boundaries, what is out of scope — each with
  its rejected alternative in a line; `fleet-plan-lint` warns past ~150
  lines.
- **Lock behaviour, not transcripts.** A status string, log line or argv
  belongs in a plan only as a contract another party reads (a child's argv,
  a probe's PASS line, a flag); otherwise a criterion names what its
  validator must distinguish and the implementer picks the wording.
- **A dependency's surface is the dependency's to shape.** A plan consuming
  an unlanded API locks the behaviour it needs and names the issue; call,
  key and field names are read at pickup from what landed, never guessed.
- **No pickup choreography.** A plan never scripts a park, a claim release
  or `fleet:needs-human` because the surface moved or another PR touches
  the same files — that is a rebase at pickup and before `commit-and-push`.
  The only scripted bail is a phase-0 premise refutation (step 2).
- **Leave open details open, explicitly**: `(implementer's call)`, not a
  guess. The lint's fork check rejects an undecided design choice ("option
  A or B"), not a delegated detail.
- **Reconcile in-flight PRs by ownership** (which change lands where),
  never by sequencing on their heads: `**Blocked by:**` names work the plan
  consumes, not a neighbour editing the same file. Verified current state
  is the facts the decisions rest on, not a census of the tree or of PRs.

---

## The flow

0. **The claim arrives with the dispatch.** The dispatcher pre-claims one
   needs-plan issue (`fleet-claim planning-claim`, under your worktree
   basename) and hands it over as `FLEET_PLAN_ISSUE=<repo>:<N>` — the `plan`
   kind of `FLEET_DISPATCH_TARGET` (`role-worker.md` § Your assignment).
   - **Set** — the issue is yours and already locked. If `fleet:needs-plan`
     is no longer on it (it went stale between claim and read), release
     (`fleet-claim planning-release <N> <your-agent-name>`, `--repo game`
     for a `game:` assignment) and skip. Otherwise plan exactly that issue;
     never call `planning-claim` yourself.
   - **Unset** — do no planning this iteration; never self-select.

   The `fleet:planning-<host>-<agent>` lock and its orphan sweep:
   [`fleet-labels-reference.md § fleet:planning-*`](fleet-labels-reference.md).

1. **Read the full issue thread** with `fleet-issue view <N>` (`--repo
   game` for game issues) — bare `gh issue view` omits comments.

2. **Post the plan as a `## Plan` issue comment.** Its first heading starts
   with `## Plan` (`## Plan: <title>` is accepted); the queue gate and the
   implementing worker key on that prefix.

   Lock Scope, Decisions and runnable Acceptance criteria (§ "Plans are lightweight").
   - **Verified current state.** Reproduce defects on the actual code path.
     Check all candidate sources before declaring a capability absent.
   - **Fault model.** Engine plans (including light plans) must declare one for
     Affected files in `scripts/fleet/` except `tests/` and Markdown, or
     `engine/tools/{bin/ir-acquire,lib/concurrency_helpers.sh,lib/quiet_window.py}`.
     Lint checks presence. Plan review rejects false exemptions and requires a
     model anywhere locks, leases, claims, dispatch, merge gates, command guards
     or external format parsers change. For unrelated edits give a one-line reason.
     Name concurrent actors, interleavings, steps, faults, invariants, accepted
     and refused inputs and exclusions. Consider death between steps, refused
     signals, storage failures, clock jumps, stale reads and API failures.
     Name a mechanism guaranteeing universal claims or limit them to listed cases.
     Require a runnable criterion covering the model with a fixture-local table,
     generator or seeded schedules. PR evidence gives command, cases/count, seed
     if applicable and result.
   - **Mechanism premises are measured, not asserted.** When a phase's
     lever rests on a measurable claim (where a cost lives, which path
     dominates, that a stage fires, that two values share storage), cite an
     existing measurement with its source (a per-system timer row, an
     `--auto-profile` table, a disarm probe per
     [`docs/design/gpu-stage-timing-cost-model.md § 3`](../design/gpu-stage-timing-cost-model.md),
     a DOMAIN-STATE log) or name a cheap **phase 0** probe: what the
     implementer runs, the reading that confirms the premise, and the bail
     path (stop, comment the measurement, design-block or flag for re-plan).
     A Decision depending on this proof makes it deliverable zero, names the
     Affected files that wait, and never starts dependent edits first.
   - **Decisions locked; the path belongs to the implementer.** Lock every
     load-bearing decision — public names and surfaces, formats, ownership
     boundaries, architectural splits, what is out of scope — with rejected
     alternatives. A live fork handed downstream ("option A or B, decide
     while implementing"; the imperative "check whether X should also apply
     to Y") is forbidden — `fleet-plan-lint` rejects both. If a decision
     cannot be made yet, the issue is not plannable: keep `fleet:needs-plan`
     and say what is missing, or reframe it as an explicit **investigation
     spike** (the literal phrase in the title or body;
     [`architect-protocol.md § Carve-offs`](architect-protocol.md)).

     **Park it when no later planner could do better.** Leaving
     `fleet:needs-plan` on is right when the gap is more planning thought.
     A blocker or one-OS host the plan locks is not a park: set the line
     with `fleet-issue set-field`, citing the plan decision. When the
     blocker needs a human action — refuted premise, parent
     `fleet:design-blocked`, superseded issue — also add `fleet:needs-human`
     (keep `fleet:needs-plan` and `human:approved`), comment what the human
     must do (close, revise direction), and `planning-release`. A parked
     issue leaves the projection; removing `fleet:needs-human` re-enters it.

     Keep findings in Verified current state or Decisions and any advisory
     path in `### Approach sketch`. Omit code, line anchors and step lists.
   - **Reconcile ownership** with sibling tasks and open PRs on this surface.
   - **One task or a stack**, with a model tag per piece — FLEET.md §"Model split".
   - **Gated self-config stays out of Affected files** (`fleet-plan-lint` warns).
     Write its exact change under `### Owner action`; the rest is still workable,
     and a partly gated PR parks `fleet:gated`
     ([`FLEET-FEEDBACK-HANDLING.md`](FLEET-FEEDBACK-HANDLING.md) § DEFER).
   - **Acceptance criteria** — the definition of done. Each criterion names
     the validator ([`VALIDATION.md`](VALIDATION.md)) and required reading.
     The planner inspects its argv (never `eval` or blindly pastes Markdown), runs
     each safe command once on plan-time master, and records `Plan-time: <reading>;
     <elapsed or <1m>`. An unavailable command names why and who runs it; mutation,
     network, unavailable-host and owner-only effects keep that route. Say whether a
     failure must change or pass stay green. At least one is **positive-fire** with
     the feature ON (count > 0, asserted reading, visible delta) — byte-identical
     output proves only that OFF is a no-op. Name the fixture
     or scene it fires on, and that fixture exists, or creating it is part of
     this plan, or it is filed as a blocker first. A speed criterion gives the
     worker no local frame-time or stage threshold and follows [Timing captures](VALIDATION-PERF.md#timing-captures):
     name the guarded command and configurations, host/build/commit, run and
     closed-dispatch budgets, passing reading, and record destination.
     **Pixel evidence for a placement re-bless** (render-verify and
     light-verify rows). A change that moves content by **whole**
     framebuffer pixels may use a translation check: the old image shifted
     by one `(dx, dy)` equals the new one on interior crops. A change that
     moves content by a **sub-pixel** amount (an offset floored or
     re-split, a residual moved between stages, a pitch correction)
     re-rasterizes every edge at its own phase, so no uniform shift exists
     and a translation check fails on a correct change. Its criterion is
     per pixel, on named rows: every pixel that differs between old and
     new has its new colour present in the old image within one
     framebuffer pixel — a `(2·scale+1)²` screen-pixel window at output
     scale `scale`, exact RGB compare, a `2·scale`-pixel frame border
     ignored. It does not prove a colour that vanished (run the reverse
     direction, old in new, to see it). A change that re-samples a shading
     factor takes the [shade-factor clause](VALIDATION-RENDER-FEATURES.md#shade-factor-re-bless-clause).
     A coverage-only change takes the [coverage clause](VALIDATION-RENDER-FEATURES.md#coverage-re-bless-clause).
     Never use face-colour equality ("new equals adjacent lit face"): it fails on
     the merged reference. Executor and "old" source: `AUTHOR-PIPELINE.md`
     §"Render-verify and light-verify rows".
   - **Gotchas** — invariants the implementation must not violate.
   - **Cross-system audit** when deleting or migrating a shared resource
     (component, SSBO, GPU buffer, system, coordinate convention): every
     consumer and its migration, found by grep on the symbol AND on
     slot/binding numbers.

   ```markdown
   ## Plan: <issue title>

   - **Issue:** #N
   - **Model:** fable | opus | sonnet — per FLEET.md §"Model split"
   - **Date:** YYYY-MM-DD

   ### Scope
   <what "done" means, in a sentence or two>

   ### Verified current state
   <measured facts with sources; the confirmed repro for a defect>

   ### Decisions
   <locked calls and rejected alternatives>

   ### Fault model
   <where required, the model or reason for exemption>

   ### Affected files
   - `path/to/file.hpp` — <what changes>  (best-known set, not a contract)

   ### Acceptance criteria
   <runnable, positive-fire checks naming validators and compact `Plan-time:` readings>

   ### Gotchas
   <invariants; pitfalls>

   ### Approach sketch (optional)
   <advisory path>
   ```

   A new `creations/<demo>/` directory lists both its `CMakeLists.txt` and
   the parent `creations/CMakeLists.txt` `add_subdirectory` entry. Plans are
   world-readable — engine terminology only
   ([`CLAUDE-BASELINE.md` §"Cross-repo information isolation"](CLAUDE-BASELINE.md)).
   A multi-issue stack, or more than one carve-off touching the same
   surface, is a `file-epic` chain, never hand-filed flat siblings —
   [`TASK-FILING.md § Multi-issue stacks`](TASK-FILING.md#multi-issue-stacks-epic-decomposition).

3. **Hand the plan to review and release the claim**, leaving
   `human:approved` in place:
   ```
   gh issue edit <N> --repo <owner/repo> \
     --remove-label "fleet:needs-plan" --add-label "fleet:plan-review"
   fleet-claim planning-release <N> <your-agent-name>
   ```
   `<owner/repo>` is where the issue lives (`jakildev/IrredenEngine` or
   `jakildev/irreden`; `--repo game` on `fleet-claim`). Release on every
   exit path, including the disagree branch below.

   There is no human approach gate: the step-4 verdict is the only
   pre-queue gate on a worker-planned issue. The human steers with
   `human:approved` at triage, `human:revise-plan` on a posted plan,
   `fleet:needs-human` when a planner needs a decision, and PR review.

4. **Plan review.** While `fleet:plan-review` is on, `fleet-queue-ingest`
   skips the issue. A plan reviewer judges the `## Plan` comment against
   step 2 — verified current state, every load-bearing decision locked,
   sibling/in-flight reconciliation, required audits, measured premises and
   positive-fire criteria. Inspect argv, never evaluate pasted Markdown; re-run
   acceptance commands recorded under one minute and other cheap measurements.
   Before replacing a pixel clause, run the replacement on a candidate capture; otherwise
   keep the plan's reading. Failures must match its recorded failure; mutation, network, host and owner routes stay named.
   `fleet-plan-lint <N>` is the structural and static-command half.

   **Drift is not a bounce.** A moved symbol, a neighbour PR merged or open
   on the same surface, or an unlanded dependency's shape is at most a
   `## Plan corrections` note (the worker absorbs it at pickup), as is
   striking a scripted pickup park or a guessed dependency shape.
   - **Sound →** remove `fleet:plan-review`; the scout stamps `fleet:queued`.
   - **Sound with corrections →** bounded fixes that change no locked
     decision (a wrong path, a stale reference, a missing gotcha, a
     corrected measurement): post a comment whose first line is
     `## Plan corrections`, then remove `fleet:plan-review`. Corrections are
     part of the plan; bounce only when a locked decision is wrong.
   - **Not sound →** swap `fleet:plan-review` → `fleet:needs-plan` and
     comment the gaps; the next planning pass revises the `## Plan` comment.

5. **Queue and implement.** With `human:approved`, a `## Plan` comment, and
   neither gate label, the scout stamps `fleet:queued` plus the model label.
   The worker reads the newest `## Plan` comment plus every later
   `## Plan corrections` comment (`fleet-issue view <N>` shows both) and
   opens **one** PR (`Closes #<N>`). Drift is absorbed and recorded under
   `## Plan departures`; only a contract break escalates (§ "Drift at pickup").

**Disagree with the issue's direction?** Comment your concerns, keep
`fleet:needs-plan`, add `fleet:needs-human`, release the claim — the park
makes "let the human decide" terminal instead of a re-dispatch loop.

**Mechanical backstop.** An issue whose planning dispatches keep releasing
without a plan or a park hits the dispatcher's per-target cap
(`FLEET_TARGET_DISPATCH_CAP`, FLEET.md), which applies the same park.

### Human: requesting plan changes (`human:revise-plan`)

A human who wants a posted plan's **approach** reworked adds one label,
`human:revise-plan`, plus a comment. On the next tick `fleet-queue-ingest`
adds `fleet:needs-plan` (an opus+ planner re-plans, reading the comment),
strips the stale stage labels (`fleet:plan-review`, any model /
`fleet:blocked` label), consumes `human:revise-plan`, and keeps
`human:approved`. The re-planner revises the `## Plan` comment and swaps
back to `fleet:plan-review`. Pre-queue stages only; a queued plan that went
stale uses the flow below.

---

## Drift at pickup: adapt, record, escalate only on a contract break

The tree has moved since the plan was written. The worker absorbs that
movement — no re-plan, no park, whatever the plan's Gotchas say — and
records each item as one line under `## Plan departures` in the PR body
(what the plan said, what the tree has, what you did):

- a renamed, moved or removed symbol, helper or file;
- a PR merged since the plan, or one open on the same files (rebase at
  pickup and again before `commit-and-push`);
- a blocker that landed with an equivalent surface under other names or
  another call shape;
- a literal (status text, log line, path) worded differently while the
  validator still distinguishes the outcomes;
- an approach-sketch step that turns out wrong.

**Escalate only on a contract break** — `fleet:design-blocked` with
`## NEEDS-DESIGN` on the PR once work has started, else the `Plan stale:`
flip below: Scope can no longer be met as written; an acceptance criterion
is unmeetable; or a locked decision is refuted (a phase-0 premise fails)
or contradicts the tree in a way only a product or architecture call
resolves. A decision honoured in substance under a different shape is a
departure, not a break; the acceptance grader reads `## Plan departures`
and grades substance ([`AUTHOR-PIPELINE.md § Acceptance evidence`](AUTHOR-PIPELINE.md#acceptance-evidence)).

---

## Re-planning a stale queued plan

When a `fleet:queued` task's plan is stale — a contract break (§ "Drift at
pickup") found before work started: its blocker shipped a design a locked
decision cannot survive, a premise was refuted, a decision was superseded
— **flip and move on**, no lock, no inline re-derivation:

```
gh issue edit <N> --repo <owner/repo> \
  --remove-label "fleet:queued" --add-label "fleet:needs-plan"
gh issue comment <N> --repo <owner/repo> \
  --body "Plan stale: <what shipped differently and where> — flagging for re-plan."
```

The dispatcher routes the re-plan like a first plan: its claim hits the
`## Plan`-comment dedup (exit 3) and retries with `--replan`, which gates on
the live `fleet:needs-plan` label. Workers never pass `--replan` themselves.
The re-planner posts a **fresh** `## Plan` comment noting that it supersedes
the prior one (the old comment stays as audit trail; the newest `## Plan` is
authoritative), then proceeds from step 3.

---

## Skipping the plan for simple ad-hoc issues

`fleet-queue-ingest` refuses to stamp `fleet:queued` on an approved issue
with no `## Plan` comment unless it is opted out, and otherwise bounces it to
`fleet:needs-plan`. Opt-outs:

- **`human:no-plan`** — the human's label at filing.
- **`fleet:no-plan`** — the agent-applied twin, from the agent-approved
  follow-up lane ([`TASK-FILING.md § Agent-approved follow-up lane`](TASK-FILING.md))
  when the fix is bounded enough to investigate-and-fix in one session.
- **`[no-plan]`** in the title or body, or the literal phrase
  **investigation spike**.

---

## Lightweight plan for mechanical (`fleet:sonnet`) tasks

A task whose plan "is the issue itself" (a localized rename, a well-scoped
doc or test change, a mechanical refactor with no design choice) skips the
opus+ planning and plan-review passes.

**Eligibility is the issue's class** (`fleet_task_class._plan_class`): its
`fleet:<class>` label, else the body's `**Model:**` field, is `sonnet`.
Never set either one on a `fleet:needs-plan` issue to take this path. The
dispatcher routes it to the sonnet lane.

**[worker, sonnet class]**, for the issue the dispatch names:

1. **The claim arrives with the dispatch** (`FLEET_PLAN_ISSUE`, step 0
   mechanics): verify `fleet:needs-plan` is still live, release and skip if
   not; unset → no planning.
2. **Read the thread** (`fleet-issue view <N>`). If writing the plan needs a
   cross-system audit or a repro spike, the task is not mechanical — take
   the lint-fail branch below.
3. **Post a thin `## Plan` comment**: `**Model:** sonnet`, then `### Scope`
   (one line), `### Decisions` ("implement as described" plus the concrete
   edit), `### Affected files`, `### Acceptance criteria` (with validators).
   Use headings, including `### Fault model` where step 2 requires it.
4. **Run `fleet-plan-lint <N>`** (`--repo game` for game issues):
   - **exit 0** → remove `fleet:needs-plan` (do **not** add
     `fleet:plan-review`) and release; ingest queues it next tick. The impl
     PR still gets a normal code review.
     ```
     gh issue edit <N> --repo <owner/repo> --remove-label "fleet:needs-plan"
     fleet-claim planning-release <N> <your-agent-name>
     ```
   - **exit 1** → swap `fleet:needs-plan` → `fleet:plan-review` and release;
     the opus plan review (step 4) blesses the thin plan or bounces it.
     ```
     gh issue edit <N> --repo <owner/repo> \
       --remove-label "fleet:needs-plan" --add-label "fleet:plan-review"
     fleet-claim planning-release <N> <your-agent-name>
     ```

A sonnet-class task that turns out to need design judgment routes back to
opus+ through the lint-fail branch or the implementing worker's
`fleet:design-blocked`.

---

## Role-specific notes

**[worker, opus+ classes]** The dispatch names your issue
(`FLEET_PLAN_ISSUE=<repo>:<N>`); an iteration without an assignment does no
planning. A `game:` assignment takes `--repo game` on `fleet-issue` /
`fleet-claim` and `--repo jakildev/irreden` on `gh issue edit`. You post the
`## Plan` comment and swap to `fleet:plan-review`; implementation may land
on a cheaper class or another host.

**[plan reviewer]** Scan open issues carrying `fleet:plan-review` and apply
the step-4 verdict. The architect does this in a design conversation; the
opus reviewer loop does it autonomously alongside its PR pass.

**[opus-architect]** You plan on request during a design conversation, same
flow, and never poll. If the plan needs an independently reviewed design doc
first, see [`architect-protocol.md § Handling fleet:design-blocked PRs`](architect-protocol.md)
for the docs-first PR + `**Blocked by:** #<docs-PR>` routing.
