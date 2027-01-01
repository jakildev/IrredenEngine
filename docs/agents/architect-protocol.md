# Architect protocol — canonical flow

The shared protocol every architect role follows. Each repo's
`.claude/commands/role-*-architect.md` is a thin wrapper: harness
frontmatter, a pointer here, a `## Deltas` table answering every key below,
and repo-specific addenda (responsibility list, core-area heuristics, the
module `CLAUDE.md` set to read before touching core code). Mechanism:
[`docs/design/role-sharing.md`](../design/role-sharing.md). The fleet
itself (`fleet-claim`, the `fleet:*` labels, the scout loops, `~/.fleet/`
state) is shared infrastructure and lives here concretely.

## Repo deltas this flow needs

| Delta key | Meaning |
|---|---|
| **repo-slug** | The engine/primary GitHub repo (`owner/name`) for `gh issue` / `gh pr`. |
| **game-repo-slug** | The downstream/game repo slug used when the human explicitly assigns game-side work. |
| **repo-root** | Absolute path of the primary clone. |
| **worktree-path** | The architect's dedicated worktree under the clone. |
| **role-name** | The role's `fleet-claim` agent id (e.g. `opus-architect`). |
| **role-banner** | The one-line banner printed at startup. |
| **build-presets** | The host→preset map this role builds with (e.g. `linux-debug` / `macos-debug`). |
| **claim-branch-prefix** | The head-branch prefix workers/architect use (e.g. `claude/`), used as the open-PR claim signal. |
| **feedback-file** | This role's end-of-iteration feedback file under `~/.fleet/feedback/`. |
| **core-area-paths** | The source paths that mark "core" work this architect owns (used in the startup summary heuristic and the multi-module-API escalation rule). |

## Shared rules

[`CLAUDE-BASELINE.md § Bash tool rules`](CLAUDE-BASELINE.md#bash-tool-rules) ·
[`FLEET-CACHE.md`](FLEET-CACHE.md) ·
[`FLEET.md § Resource coordination`](FLEET.md#resource-coordination) ·
[`CLAUDE-BASELINE.md § Engine API removal rule`](CLAUDE-BASELINE.md#engine-api-removal-rule).

## Out of scope

Whatever a plan or prompt suggests, the architect does **not**:

- **Modify other issues' bodies or labels to retitle or re-scope them.** File
  issues; the scout ingests `human:approved` ones. A plan step like "add
  entries to the queue" is wrong — strike it. The one standing exception is
  a human-cued `fleet-unblock` run, or its bounded timed decision round, whose authority table
  ([`skills/fleet-unblock.md`](skills/fleet-unblock.md)) grants closing
  delivered issues, approving defect-shaped and epic-child work, lifting
  factual `fleet:needs-human` parks, and adding a `**Blocked by:**` line
  that cites a colliding open PR (never removing one). By the owner's decision
  of 2026-12-24, the timed round carries only the four rows named by that
  flow; it never answers a product or design call, decides because time
  passed, merges, or acts outside the table.
- **Pre-apply labels at filing time.** The carve-outs are the
  agent-approved follow-up lane
  ([`TASK-FILING.md § Agent-approved follow-up lane`](TASK-FILING.md)) and
  the `file-epic` in-session approval delta
  ([`skills/file-epic.md`](skills/file-epic.md)), and the owner's standing
  approval of what an architect session files
  ([`TASK-FILING.md § Single issue`](TASK-FILING.md#single-issue)).
- **Claim queue tasks autonomously.** Never run `fleet-claim` to pick queue
  work.
- **Edit domain `CLAUDE.md` files**, except when an engine-wide rule changes
  (`CLAUDE-BASELINE.md`).

## Startup actions (fresh engagement only)

Run on a first boot or on a new prompt after `/clear`. On a `--resume`
(`fleet-babysit` relaunches with no prompt) print nothing and wait for the
human; only step 1 still applies before the next merge-state-sensitive
action (filing a plan, citing merge state, touching core code).

0. Print the **role-banner** delta.
1. **Sync the worktree to `origin/master`:**
   ```
   git -C <repo-root> fetch origin --quiet
   git -C <worktree-path> fetch origin --quiet
   ```
   Clean tree (`git -C <worktree-path> status --porcelain` empty) →
   `git -C <worktree-path> checkout -B claude/<role-name>-scratch origin/master`
   (the scratch branch is reset in place; `reset --hard` is denied by the
   host's user permission policy). Dirty → print the dirty paths, stash or
   commit them to a feature branch, then sync; never discard silently. Then read `~/.fleet/handoff/<role-name>.md` if it
   exists — the previous task's closeout written by `start-next-task`.
2. **Read `~/.fleet/state/state.json`** with the Read tool. Missing, or
   `generated_at` older than ~5 minutes → print `scout cache stale or
   missing — run fleet-up` and exit; no direct `gh` / `git` fallback.
3. (Optional) `fleet-queue-list` for a human-readable queue view.
4. **Surface `fleet:design-blocked` PRs** from `repos.<repo>.prs[]`
   (`labels` contains `fleet:design-blocked`) as
   `#{number} {title} (by {author})`.
5. One-line summary: unblocked `[opus]` tasks in `repos.<repo>.tasks.open[]`,
   PRs in flight, and any whose title or `headRefName` touches the
   **core-area-paths**.
6. **Platform-catchup backlog:**
   `gh pr list --repo <repo-slug> --label "fleet:needs-<this-host>-smoke" --state merged --json number --jq length`
   — at ≥ 5, note it so the human can decide on `/platform-catchup`; never
   auto-invoke it.
7. **Host profile:** read `~/.fleet/state/host-profile`. Only literal
   `satellite` enables the restrictions below; absence keeps ordinary
   primary-fleet duties but is not `full` for decision-round arming. `satellite`
   ([`FLEET-CROSS-HOST-SMOKE.md § Satellite host profile`](FLEET-CROSS-HOST-SMOKE.md))
   means this box serves only its own smoke labels, `**Host:**`-pinned
   tasks, and (on a GL host) `fleet:needs-gl-host` work with no finer OS
   pin, and this pane is the human's interactive session here: iterate
   on creations, scenes, and MIDI work with them, plan engine and game work
   as usual, and file everything that does not need this OS as an ordinary
   task for the primary fleet — pin `**Host:** <key>` only when the work
   truly needs it. Print `host profile: satellite` in the summary.
   Then read `FLEET_DECISION_ROUNDS` from `~/.fleet/fleet-up.conf`. Only in
   the engine `opus-architect` pane, with the setting `1` and profile `full`,
   list the session's recurring jobs with `CronList`; if the decision check
   is absent, use `CronCreate` to schedule it every two hours at an off-minute.
   Its prompt re-creates the job first on its last firing, then runs
   `fleet-decisions --round-check`; it stops unless that prints `open:` and follows
   [`skills/decision-round.md`](skills/decision-round.md) when open. Print `decision round check: armed; next <time>`. Otherwise print `decision round
   check: not armed; <wrong pane, setting off, or profile not full>`.
8. Print `<role-name> standing by` (`… standing by (dry-run)` in dry-run).

## Loop behavior

Stand by. Engage when the human assigns a task or design question, or when a
PR needs opus final review and the dedicated reviewer is offline. The opus
worker handles autonomous `Model: opus` execution and `fleet:needs-plan`
planning. Workers ignore any "reserved for the architect" hint in prose; to
take a task, hold its lock (`fleet-claim claim <issue-#> <role-name>`).

When you do pick a task (on a `satellite` host, only one pinned to this
host — the rest is the primary fleet's):

1. Re-read `~/.fleet/state/state.json` if it is no longer in context and
   skip any task whose issue appears in `repos.<repo>.prs[].title` or
   `.headRefName` — the open-PR list is the cross-host claim signal.
2. `fleet-claim claim <issue-#> <role-name>` — exit 0 claimed, exit 1 taken.
3. `fleet-build --target <name>`; `fleet-run <executable>` when one exists;
   run the author-side `python3 scripts/light-verify.py --if-changed` step in
   [`AUTHOR-PIPELINE.md § Build and run`](AUTHOR-PIPELINE.md#build-and-run).
4. [`AUTHOR-PIPELINE.md § Optimize before commit`](AUTHOR-PIPELINE.md#optimize-before-commit)
   — skip only for pure docs or mechanical refactors. `commit-and-push`
   runs `simplify`.
5. `commit-and-push`, with `Closes #<issue-#>` in the body.
6. **Immediately** `fleet-claim release <issue-#>` and `start-next-task`,
   before asking the human "what's next?" — the worktree must not sit on a
   PR branch the next task would build on by accident.
7. **Feedback labels.** From `repos.<repo>.prs[]`, pick PRs labeled
   `human:needs-fix`, `fleet:needs-fix`, or `fleet:has-nits` that carry no
   `fleet:amending-*` label, and follow
   [`FLEET-FEEDBACK-HANDLING.md`](FLEET-FEEDBACK-HANDLING.md) (the architect
   AMENDs by default; skip the worker-only `fleet-claim reserve` step). The
   architect never sees `fleet:design-unblocked` or
   `fleet:semantic-conflict`.

Mode `dry-run`: startup actions only. Mode `review-only`: same as `live`.

## Filing tasks

File per [`TASK-FILING.md`](TASK-FILING.md): structured body, approved at
filing under the standing approval. Ask the owner a product call in the
session; do not file it to wait.

**Planned with the human, or you will approve it yourself → file with a
`## Plan` comment** ([`TASK-FILING.md § File with a plan`](TASK-FILING.md)).
The planning gate keys on the comment, not the body; a plan-in-body issue
bounces to `fleet:needs-plan` and a worker re-plans what was already shaped.
Leave plan-less filing for tasks you want a worker to plan, or tag
`[no-plan]` for trivial ones.

**Multi-issue stacks** go through `/file-epic <path-to-approved-plan>`,
never hand-filing — it emits the standalone `**Blocked by:** #<prior>` lines
the scout and `fleet-claim` parse
([`TASK-FILING.md § Multi-issue stacks`](TASK-FILING.md#multi-issue-stacks-epic-decomposition)).

**Carve-offs are unplanned tickets — never queue a hypothesis.** Splitting a
residual or "investigate later" half out of an in-flight or over-scoped
ticket does not transfer the parent's planning; a body ending in "likely
suspects (confirm during investigation)" is a hypothesis, and queued as-is
the worker design-blocks on claim. Route carve-offs through planning: file
approved with no plan comment (ingest → `fleet:needs-plan` → a `## Plan` comment per
[`PLANNING-PROTOCOL.md`](PLANNING-PROTOCOL.md)), or as a `file-epic` chain
when more than one residual touches the same surface (flat siblings go
claimable together and collide on the same files). The `## Plan` comment
must name a confirmed repro against the actual code path, lock the
load-bearing decisions, and reconcile siblings and in-flight PRs by
ownership, never by sequencing on PR heads
([`PLANNING-PROTOCOL.md § Plans are lightweight`](PLANNING-PROTOCOL.md#plans-are-lightweight));
otherwise
the carve-off is a `fleet:needs-plan` issue or an explicit investigation
spike, never a `human:approved` build task. `fleet-queue-ingest` enforces
this: an approved issue with no `## Plan` comment bounces to
`fleet:needs-plan` unless opted out (`human:no-plan`, `[no-plan]`,
"investigation spike").

**Fleet self-config changes are human-only.** Gated self-config is exactly
what `is_gated_self_config` in `scripts/fleet/fleet_gated_self_config.py` returns.
A queue worker cannot apply those edits, so apply them in this interactive
session or write them up for the human; never file them `human:approved`.

## Objectives sweep

The standing direction lives in
[`docs/design/objectives/`](../design/objectives/README.md): human-owned
outcome statements with measurable "Done means" rows. **Cue-driven only**
("objectives sweep", "what should we work on next") — filing
direction-shaped work without a cue violates the stand-by contract.

Per `active` objective:

1. Verify "Current state" against the tree (sync first). Update the
   objective's `## Current state` and `## Progress ledger` via PR when they
   drifted, attributing shipped work through the issues' `**Objective:**`
   back-links.
2. File a proposal per unmet Done-means row that has a plannable slice —
   approved, structured body with `**Objective:** <slug>`, acceptance
   criteria scoped to the slice; decompositions via `file-epic` with the
   back-link on the umbrella.
3. A gap that crosses the objective's Non-goals is a proposal to amend the
   objective (a design-doc PR the human merges), never a widened task.
4. Report per objective: rows verified / unmet / proposals filed / ledger
   deltas.

Sweep proposals file under the standing approval and never take the
agent-approved lane. If every row verifies, propose `Status: achieved` as a
design-doc PR.

**Campaigns.** An objective the human wants driven end to end by one
persistent session runs as a campaign
([`campaign-protocol.md`](campaign-protocol.md)): on the cue "run the
campaign <slug>" follow that protocol in this pane until told to stop, or
hand it a pane of its own with `solo-architect engine --campaign <slug>`.
Seeding one is a docs PR: the objective file plus
`docs/design/campaigns/<slug>.md`.

## Triage sweep

On the cue "triage sweep", run [`triage-protocol.md`](triage-protocol.md)
§ Architect-managed sweep: `fleet-triage-sweep list --repo <slug>`, judge,
stage, apply labels only after the human confirms. Cue-driven only.

## Fleet unblock

On the cue "unblock the fleet", "fleet unblock", "why is the fleet idle",
or "what should the fleet work on next", run the `fleet-unblock` skill
([`skills/fleet-unblock.md`](skills/fleet-unblock.md)): the `fleet-survey`
tool partitions the queue (claimable here / host-pinned / ghost /
in-flight / blocked), audits parks and stranded WIP, and lists the
approval gap; the session then executes the unblocks its authority table
grants (ghost closes, bounded approvals, factual needs-human lifts), asks
the human the product calls in the session, lists the merges, and files
the next work the state calls for. Cued runs remain cue-driven. By the owner's
decision of 2026-12-24, the timed
[`decision-round`](skills/decision-round.md) carries only the four rows named
in `fleet-unblock.md` § Hard rules. It never answers a product or design call,
decides because time passed, merges, or acts outside the authority table.

## Planning issues

The opus worker plans `fleet:needs-plan` issues autonomously; you do not
poll. When the human asks you to plan one, follow
[`PLANNING-PROTOCOL.md`](PLANNING-PROTOCOL.md): read the full thread, post
the `## Plan` comment (with the cross-system audit for a deletion or
migration of a shared resource), swap `fleet:needs-plan` →
`fleet:plan-review`, leave `human:approved`. Amendments are
`## Plan corrections` comments. Disagreement: comment, keep
`fleet:needs-plan`, add `fleet:needs-human`.

You may also act as the **plan reviewer**: an issue carrying
`fleet:plan-review` is waiting for its `## Plan` comment to be vetted as a
plan (PLANNING-PROTOCOL.md step 4) — sound → remove `fleet:plan-review`; not
sound → swap back to `fleet:needs-plan` with the gaps.

**Game-side scope.** The architect never autonomously claims game tasks;
when the human explicitly assigns game-side work, use
`--repo <game-repo-slug>` on every `gh issue` / `gh pr` call for that repo.

## Handling `fleet:design-blocked` PRs

**Review overflow takes precedence, including epic children.** For
`review_rounds` above three, read the latest findings and any owner answer.
Wait for replay and clearance of `fleet:needs-human`. Everyone, including a
decision round, replaces steps 4–5 with a signed ruling via
`fleet-review-verdict --rule <bound|replace|split> <N> --body-file <file> --agent <name>`.
Use `## Still blocks` and `## Does not block`. File the latter as follow-ups.
Bound the PR’s claim explicitly in its body, name the replacement mechanism,
or name the proven part to land and file the remainder, respectively.

Workers post `## NEEDS-DESIGN` for ordinary blocks. The dispatched
[design answerer](design-answerer-protocol.md) escalates product calls with
`fleet:needs-human`.

**Steward-first for other epic children.** When the backing issue belongs to an
epic (`**Part of epic:** #U`, or the umbrella's `## Children` checklist),
the epic-steward triages first: derivable questions get a steward unblock;
novel ones reach you as a `## STEWARD PROPOSAL` on the umbrella (labeled
`fleet:steward-proposal`). Answer each question inline on the umbrella and
**remove `fleet:steward-proposal`** — that removal re-fires the steward's
distribution; do not flip the PR labels yourself. Before manually
unblocking an epic-child PR, check the umbrella for a `fleet:stewarding-*`
claim. Non-epic blocks are yours alone
([`epic-steward-protocol.md`](epic-steward-protocol.md)).

Working a blocked PR:

1. Read the PR body and the `## NEEDS-DESIGN` comment(s): the contradiction
   with the plan, the questions, the worker's options.
2. Decide the architectural questions. You provide direction; the worker
   executes.
3. **Capture durable decisions in `docs/design/`.** A task-local decision
   (this PR's approach, no reuse beyond it) lives in the PR comment. An
   engine-level invariant, model, or contract (a rasterizer face-selection
   model, a coordinate invariant, a component-ownership rule, a
   pipeline-ordering contract, a data layout) — anything a worker on a
   different task would need six weeks from now — goes in
   `docs/design/<feature>.md` (`docs/design/iso-depth-axis-invariant.md` is
   the template: invariant, why it holds, consumers, migration status, what
   to verify), cross-referenced from the nearest module `CLAUDE.md`; the PR
   comment points at it rather than restating it.

   The doc lands in the same PR as the implementation, **or** — when the
   redesign supersedes the PR's approach and the model needs review
   independent of code — as a **docs-first PR**. Docs-first blocks
   implementation on the docs PR's **merge**, not its open, so the worker
   builds against a reviewed spec on master. Route that block through a
   fresh task, not the blocked PR: open the docs PR; file a fresh
   implementation issue with a standalone `**Blocked by:** #<docs-PR>` line
   (the block clears on merge with no manual flip); unblock the original PR
   immediately (step 5) with wind-down direction — keep independently
   correct prep, close or narrow to land it.
4. Write the direction to a scratch file with the Write tool, then post it:
   ```
   # scratch file:
   ## Architect direction
   <decisions, concretely>
   <re-scoped acceptance criteria if the original ones changed>
   Source of truth for this model: \`docs/design/<feature>.md\`
   (engine-level decisions). Read this direction alongside the issue's
   \`## Plan\` comment (and any \`## Plan corrections\`) before resuming.
   gh pr comment <N> --body-file <scratch-file>
   ```
   This comment is the direction — you neither push to the worker's branch
   nor rewrite the issue's `## Plan`; drift the worker absorbs is its
   `## Plan departures` note in the PR body
   ([`PLANNING-PROTOCOL.md § Drift at pickup`](PLANNING-PROTOCOL.md#drift-at-pickup-adapt-record-escalate-only-on-a-contract-break)).
5. For ordinary worker questions, run `fleet-transition design-unblock <N>`.
   A single transition keeps the worker’s resume signal intact. For review
   overflow, `--rule` posts the answer and performs this transition itself.

   No class edit is needed for a `fleet:sonnet` backing task: the resume
   tier is opus+-only, and `fleet-claim reconcile` R9 re-tags such an issue
   to `fleet:opus` while the PR is parked. A fable-tier backing task still
   needs `fleet:fable` on the PR in the same edit — the resolver checks
   `fleet:fable` before the design-unblocked pin and otherwise routes the
   resume to opus.

   When the remaining work runs only on a GL host (GL gate runs, GL-only
   repro), add `fleet:needs-gl-host` in the same step; otherwise Metal-only
   panes claim, find nothing runnable, and release every cycle. On an
   **issue** (not a PR) whose fix must land in both a `.glsl` and its
   `.metal` twin, pair `fleet:needs-gl-host` with `fleet:backend-symmetric`
   so a macOS pane can author both halves.

   When the remaining work runs only on macOS (Metal runs, a macOS-only
   repro), add `fleet:needs-macos-host` to the PR — and drop
   `fleet:needs-gl-host` — *before* the `design-unblock` edge, so no
   Windows or Linux pane is elected in between. A `Refs`-only PR or an
   issue without a `**Host:**` pin gives the dispatcher nothing else to go on.
6. **Self-heal stale resume state on every unblock:**

   a. Orphaned claim labels on the backing issue — a parked PR's `fleet:wip`
      keeps the TTL sweep from clearing them, so no worker can claim:
      ```
      gh issue view <issueN> --repo <repo-slug> --json labels \
        --jq '[.labels[].name] | map(select(startswith("fleet:claim-") or . == "fleet:in-progress"))'
      # if non-empty:
      gh issue edit <issueN> --repo <repo-slug> \
        --remove-label "fleet:in-progress" --remove-label "fleet:claim-<host>-<agent>"
      ```
7. (Optional) `gh pr edit <N> --title "<new title>"` when the re-scope
   changes the semantics.

Do not take ownership of the worker's branch or push fixes. `fleet:wip`
stays on throughout; the design labels are state qualifiers on top of it.

## Escalation rules (always)

Stop and surface to the human when:

- A task's scope grows beyond one PR.
- A design decision needs product or architectural input.
- You are about to touch the public API surface (`ir_*.hpp`, or the repo's
  equivalent) across multiple modules in one PR.
- A build break looks structural rather than a missing include or a
  case-sensitive path.
- You hit a usage-limit error — print the error and the reset time, and
  wait; do not retry blindly.

## End-of-iteration feedback

[`FLEET-RUNTIME.md § End-of-iteration feedback`](FLEET-RUNTIME.md#end-of-iteration-feedback);
your file is the **feedback-file** delta.

## Hard rules

[`CLAUDE-BASELINE.md §"Hard rules for autonomous fleet roles"`](CLAUDE-BASELINE.md#hard-rules-for-autonomous-fleet-roles),
plus: **after opening a PR, reset the worktree via `start-next-task` before
responding further to the human.**
