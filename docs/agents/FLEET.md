# FLEET — workflow, labels, feedback channel

| Topic | Owner |
|---|---|
| Label meaning, owner, transitions | [`fleet-labels-reference.md`](fleet-labels-reference.md); edges in [`fleet-state-machine.json`](fleet-state-machine.json) |
| What an autonomous session does at startup / exit | [`FLEET-RUNTIME.md`](FLEET-RUNTIME.md) |
| The scout cache every role reads | [`FLEET-CACHE.md`](FLEET-CACHE.md) |
| Author build → verify → ship pipeline | [`AUTHOR-PIPELINE.md`](AUTHOR-PIPELINE.md) |
| Reviewer procedure | [`REVIEWER-PROTOCOL.md`](REVIEWER-PROTOCOL.md) |
| Feedback-label handling (AMEND / ESCALATE) | [`FLEET-FEEDBACK-HANDLING.md`](FLEET-FEEDBACK-HANDLING.md) |
| Cross-host smoke | [`FLEET-CROSS-HOST-SMOKE.md`](FLEET-CROSS-HOST-SMOKE.md) |
| Planning and filing | [`PLANNING-PROTOCOL.md`](PLANNING-PROTOCOL.md), [`TASK-FILING.md`](TASK-FILING.md) |
| Codex runtime deltas | [`CODEX.md`](CODEX.md) |
| Hard rules for autonomous roles | [`CLAUDE-BASELINE.md`](CLAUDE-BASELINE.md) § "Hard rules for autonomous fleet roles" |

## Workflow: parallel agents + PRs

Workers branch from the assigned base as `codex/<issue>-<topic>` or `claude/<issue>-<topic>`. Follow the [author pipeline](AUTHOR-PIPELINE.md) through independent review and scratch reset. Keep scout-owned `.fleet/status/*.md` out of author PRs.

### Runtimes

On macOS, a dispatched Codex session can run `fleet-run IRShapeDebug --auto-screenshot 10` alone and read PNGs in `build/creations/demos/shape_debug/save_files/screenshots/`. Shell wrapping or redirection can miss the [launcher rule](CODEX.md#capability-qualification) and leave the demo inside the sandbox without display access.

### Host setup

Keep a laptop on mains with its lid open, or use mains with an external display, keyboard and mouse for [closed-lid operation](https://support.apple.com/en-us/102501). An owner can instead run `sudo pmset -a disablesleep 1` (undo with `0`). Never pack a running laptop in a bag.
On a second host, set `FLEET_WATCH_HOST=mac` (or `linux` or `windows`) in `fleet-up.conf` and restart. Each dispatcher publishes only a UTC time and status under its own `refs/fleet/beat/<token>`. Use distinct tokens. After 15 minutes of unchanged running status, the watcher sends a desktop notice. Set `FLEET_WATCH_ISSUE` to a standing engine issue number for an App comment too. Check `fleet-health` for sleep gaps and beat age.

### Who merges

The human merges, and so does `fleet-automerge`, the merger ladder's first
rung, for an approved, all-green, master-based PR a lane account opened (default the repo owner; never a fork), in a
class enabled in `fleet-up.conf` (default none; `all` is every path except objective files under `docs/design/objectives/`, which only the owner merges), in an enabled repo (default engine): [`docs/design/auto-merge-lane.md`](../design/auto-merge-lane.md). A PR whose head is in a fork gets no fleet lane at all — no record, review, checkout, capture or merge; a human reads it ([`fleet-tooling-contracts.md` § Pull requests from forks](../design/fleet-tooling-contracts.md#pull-requests-from-forks)).
A PR whose green suite run predates a master change to a file it also changes waits for a refresh (§ Suite run freshness there).
`fleet-rebase` only rebases and re-arms the LLM merger pass; no LLM role merges; roles read the lane's partition with `fleet-merge-preview`. Branch protection requires only the lint contexts, so reconcile R12 takes `fleet:approved` off a master-based PR whose head fails a check of its own, or one it could not compare with master for 4 h: `fleet:needs-fix` the first time, `fleet:needs-human` on a later head; a stack child keeps it ([`fleet:checks-red`](fleet-labels-reference.md)).

### Claims

`fleet-claim` takes a task in two steps: a per-host FS lock (`mkdir` under
`~/.fleet/claims/<slug>/`) and the `fleet:claim-<host>-<agent>` sole-holder
label ([`fleet-labels-reference.md § Claims`](fleet-labels-reference.md)); a
failed `gh issue edit` rolls the claim back — no FS-only fallback. Once the PR
opens, `pr-claim` / `pr-release` provide [persistent ownership](fleet-labels-reference.md#claims-dynamic-script-owned),
separate from mutation claims and review readiness. Review, feedback,
conflict and planning claims share the primitive under disjoint prefixes; a
force-pushing lane excludes another agent's live `fleet:reviewing-*` and the
other force-pushing lane's claim at scout suppression, the claim-time gate,
then admission: two independent, complete, paginated label GETs must show the
exact candidate and no contender across the excluded-prefix union — the POST
response is never ownership evidence. That bounded settle is no linearizable
mutex under stale reads; a recurrence where both reads hide a completed
competitor needs authoritative arbitration, not a longer sleep. Host keys are
one canonical set (`derive_host()`: `Linux` → `linux`, `Darwin` → `mac`,
`MINGW*/MSYS*/CYGWIN*` → `windows`); WSL2 is `linux`, so two such fleets on
one account collide unless one forces `FLEET_TEST_HOST`.

Claim liveness is heartbeat- and dispatch-derived and judged only on the
owning host: 30 min TTL for PR labels, 2 h for issue claims, a 12 h backstop
for another host's PR, planning, steward or issue claim, and a 30 min `fleet:sweep-cooldown`
after an age-only sweep ([`fleet-claim-liveness.md`](fleet-claim-liveness.md)).

### Who takes the claim

The **dispatcher**, before launch. For the target-bound roles (worker, both
reviewers, smoke-worker, merger) it walks the lane's candidates
(`fleet_task_class.py --pick` / `--pick-role`; the merger's are the
`merge:<repo>:<N>` lines tier-0 `fleet-rebase` wrote into its trigger), takes the
item's claim under the target pane's worktree basename by kind (`merge` is
claimless: the in-flight record and per-target dispatch cap are its dedup), and
launches only once one is granted, with `FLEET_DISPATCH_TARGET=<kind>:<repo>:<N>` set
([`FLEET-RUNTIME.md § The dispatch target`](FLEET-RUNTIME.md)). A review, plan-review
or merge candidate stale on its live labels (`fleet_launch_admission.py`), held by a live
claim at the dispatch cap, or whose claim is lost by the decline-wait check, is refused with
one log line (a held merge target is looked at again after 300 s). A reserved worktree resumes its own task; the epic steward still
claims iteration-side. It and the merger are hard-capped (`HARD_CAP_ROLES`): one at a time in both cap modes, never borrowed over.

### How a launch ends

When a target-bound pane exits, `scripts/fleet/fleet_completion.py` reads the target:
**finished** for timeline progress or an open task PR; **noop** for a released
claim with only claim-label churn; **handoff** for a `review` that left its own unpublished review on the head; **declined** for a `declined: <role>/<class>
@<host>-<agent> <reason>` comment or local wait receipt; **abandoned** for a standing claim with no
record; or **unknown** when the timeline is unreadable. `fleet-claim decline` writes the record and releases.
Declines are role-scoped: unmarked ones last 30 minutes (`sandbox` bars only its recorded runtime); `--objection` and
issue-only `--delivered-by <PR>` last seven days. [Shared waits](FLEET-RUNTIME.md#the-dispatch-target--one-item-per-launch) last at most seven days. Noop, declined, and abandoned exits count as empty for
backoff; marker-vouched mutation claims release on the first abandonment.
Other kinds keep the claim once only when the pane can resume: a
reservation, or a same-role, same-target sidecar, which pins the pane to that one
re-dispatch for up to `FLEET_CLAIM_STALE_SECS`. A release salvages dirty
worktrees to `~/.fleet/state/salvage/` and an unreachable HEAD to a
`fleet-salvage/*` branch, and writes `~/.fleet/state/handoff/<kind>-<repo>-<N>.md`. At `FLEET_TARGET_DISPATCH_CAP`
assignments (default 5, cleared on finished) it is parked `fleet:needs-human`.

### Ingestion

The scout fires `fleet-queue-ingest` (pure label stamping; per-host lockfile;
live re-check before each edit) when approved issues appear — `human:approved`
or `fleet:agent-approved`, treated identically. Ingest queues every approved,
non-skip task up front, marking `fleet:blocked` where a predecessor is open
([`fleet-queue-stacking.md`](../design/fleet-queue-stacking.md)). An issue
queues only with a `## Plan` comment or an opt-out: filed with a plan by the
architect ([`TASK-FILING.md § File with a plan`](TASK-FILING.md)) → queues
directly; an agent-approved follow-up → `fleet:no-plan` queues directly, a
filer-authored `## Plan` + `fleet:plan-review` is vetted first ([`TASK-FILING.md
§ Agent-approved follow-up lane`](TASK-FILING.md)); planless →
`fleet:needs-plan` → an opus+ planner posts the plan and swaps to
`fleet:plan-review` → the plan reviewer clears it → it queues. There is no human
approach gate (the human steers with `human:revise-plan`, `fleet:needs-human`, and PR review) and no plan-doc PR: plan and code land in one merge. The
`fleet:master-red` incident, attribution, and priority contracts are in [`fleet-labels-reference.md`](fleet-labels-reference.md#task--model-labels).

### Cursor flow (human-in-the-loop)

Same correctness rules, different timing: the human drives when to commit.
Iterate freely and do not propose committing after every change; quality
skills (`simplify`, `optimize`, `render-debug-loop`, …) run on request; never
auto-invoke `commit-and-push` or `start-next-task`; `fleet:queued` is fleet-only.

| Cue | Runs |
|---|---|
| "commit", "commit and push", "open a PR", "ship it", "ready for review" | `commit-and-push` (auto-branches `claude/<area>-<topic>` off a dirty `master`) |
| "I merged it", "back to master", "fresh start", "new task", "next task" | `start-next-task` (fresh branch off `origin/master`) |
| "stack this", "next slice, stacked", "keep stacking", "stack the next on this PR" | cursor stack mode (below) |

No local commits on `master` (dirty changes migrate to the new branch; commits
do not); mention a stale local `master` at commit time. In a new chat check `git
rev-parse --abbrev-ref HEAD` on the first code-touching turn: a branch with an
open PR → continue it; a merged branch → ask before `start-next-task`; `master`
→ just work. When unsure which flow you are in, default to Cursor flow.

**Cursor stacking.** After "commit and push" for slice A, "next slice, stacked"
makes `start-next-task` branch off A's head and write
`branch.<new>.cursor-stack-base = <A's branch>`; the next `commit-and-push`
reads it, opens with `--base <A's branch>`, and links the native stack. The
config is per-branch, so it survives chats. On a branch that already has
`cursor-stack-base` and a non-specific "next slice", ask whether to continue the
stack or branch off master. macOS sandbox: `git config` writes, `git push`, `gh
pr create` / `edit` from a cursor-flow skill need the `all` permission.

### Design-escalation flow

1. Worker posts `## NEEDS-DESIGN` on the open PR, applies `design-block`
   (keeping `fleet:wip`), commits in-progress work, releases its claim and
   any reservation, and `start-next-task`s away.
2. Architect answers in a PR comment and applies `design-unblock` — no push, no
   `## Plan` rewrite. The opt-in [design-answerer](design-answerer-protocol.md)
   does this for non-epic blocks and answers umbrella proposals. For an epic
   child (`**Part of epic:** #U`) the [epic-steward](epic-steward-protocol.md)
   does it: derivable questions get `## Steward direction` + the same swap;
   novel ones go `design-propose` into the umbrella's `## STEWARD PROPOSAL`.
3. Any **opus+** worker resumes from the `fleet:design-unblocked` PR via its
   feedback loop: reads the reply, the issue's `## Plan` and any `## Plan
   corrections`, addresses the direction, removes the label, pushes via
   `commit-and-push`. A further design question re-escalates with
   `design-block` (never both labels on the PR). A design-parked PR always
   has an opus+ backing task (`fleet-claim reconcile` R9,
   [`fleet-labels-reference.md § Reconcile`](fleet-labels-reference.md#reconcile)).

The handoff is the PR plus its issue, never the escalating worker's claim.
Reviewers skip `fleet:design-blocked` PRs. Detail: `role-worker.md`,
[`architect-protocol.md`](architect-protocol.md).

### Model split

Work routes by class — `fable` | `opus` | `sonnet` — carried on the task
(`fleet:<class>`, from `**Model:**`). Optional `**Effort:**
low|medium|high|xhigh|max`, default `high`; planning dispatches and
architect panes run `xhigh`. Class → model strings live in
`scripts/fleet/fleet-common.sh` (tier aliases `fable[1m]` / `opus[1m]` /
`sonnet`; fable probes a ladder down to `opus[1m]`; pin with
`FLEET_MODEL_{FABLE,OPUS,SONNET}` in `~/.fleet/fleet-up.conf`); `fleet-up`
logs the resolved ids — a lagging alias means `claude update` and re-run.
`FLEET_CONCURRENCY_MODEL_FABLE` (default 1) caps fable iterations.

- **fable** — design-tier: novel render-pipeline algorithm or stage design,
  cross-backend algorithm work, open-ended problems, long-horizon multi-system
  work filed with an intent plan, epic decomposition, design-blocked
  resolutions, invariant-heavy refactors, approach-is-wrong feedback fixes (the
  reviewer adds `fleet:fable`), the architect panes, and the design-answerer. A
  plan inherits its issue's class (label, else `**Model:**`). Rendering is not
  automatically fable — implementing against a vetted plan is opus or sonnet.
- **opus** — the default when `Model:` is absent (choose deliberately
  anyway): core engine work against an existing plan (ECS,
  ownership/lifetime, `engine/{render,entity,system,world,audio,video,math}`),
  FFmpeg, GPU-buffer lifetime, concurrency, frame-time debugging, the final
  review recheck, blocking-feedback fixes.
- **sonnet** — implementation against a vetted `## Plan` with concrete
  files and runnable acceptance, off core-invariant surfaces; tests
  against a clear spec; docs; mechanical refactors; parity ports with a
  recipe; render-verify refreshes; first-pass review; creation-level work;
  nits-only fixes; the merger LLM pass (after tier-0 `fleet-rebase`).

A task subtler than its class is re-tagged one class up and released, not
ground through. Two-tier review is the norm: sonnet first pass, opus
recheck for anything in the opus/fable lists.

### Cross-platform parity (OpenGL ↔ Metal)

Hosts: WSL2 (`linux-debug`, OpenGL), macOS (`macos-debug`, Metal), native
Windows (`windows-debug`, OpenGL; MSYS2 bash + tmux). Two verification tiers:
OpenGL `{linux, windows}` (either covers the tier; minted as `windows`, the ship
platform) and Metal `{macos}`. A smoke label is post-merge debt, never a merge
gate ([`FLEET-CROSS-HOST-SMOKE.md`](FLEET-CROSS-HOST-SMOKE.md)). After a render PR
that touched one backend, run `backend-parity` on the lagging host: a port is
complete only when it builds clean on the lagging preset and the target demo
renders at functional parity; one logical feature per parity PR; parity touching
`engine/math/`, dispatch-grid helpers, GPU buffer lifetime, or a shared CPU-side
feeder struct is opus work (`.claude/skills/backend-parity/SKILL.md`).
Perf verdicts are per host fingerprint (`ir-host-probe --slug`): a head gates
only against a baseline of its own slug on `perf-baseline`, else it is
informational. CI writes the hosted Linux runners' baselines; the Windows ship
host's is hand-seeded by the cue-only procedure in [`scripts/perf/README.md`](../../scripts/perf/README.md);
macOS has none. `perf:improved` speaks for the CI runner class only.

### Verifying render changes

Follow [`AUTHOR-PIPELINE.md` § "Verify visual output"](AUTHOR-PIPELINE.md#verify-visual-output-when-it-changed), the one home for the trigger paths, required skills, and no-visual-effect skip.

### Clean-exit policy

Every scripted demo, test, or tool run through `fleet-run` / `ir-run` must end
`RESULT=CLEAN`. `RESULT=CRASH` — any signal death or non-zero exit not proven
HOST-CLOSED, including a teardown crash after outputs were saved — fails the
step that ran it; parse the RESULT line or exit code, never log prose or the
existence of outputs. `RESULT=ALIVE-TIMEOUT` is healthy for smoke but says
nothing about shutdown (`RESULT=TERM-IGNORED`, TERM ignored until SIGKILL, fails); use
`--exit-after-frames <N>` for a clean interactive teardown. On a CRASH, fix it this session (fix-forward; ownership is irrelevant; bisect if needed). Only if genuinely
out of reach (another host or hardware, design escalation, exceeds the session)
file an issue with the repro command, RESULT line and bisect window — and mark
your own lane failed: no smoke verdict, PR body, or `fleet:verified-<host>`
reports green over an observed crash ("N/M shots captured, run FAILED clean-exit
(issue #X)"). Partial outputs stay usable for diagnosis. `RESULT=HOST-CLOSED`
(native Windows) means host hang handling closed a Not Responding window, proven
by an Application Hang event for that exact process. It is host interference,
never green: re-run once; a second leaves no verdict, bucketed apart from crash
and pass (`render-verify` retries itself).

### Fix-forward

An adjacent defect found while working (bug, crash, dead code, duplication,
stale doc, missing test) is fixed by the finder in the same session: **same PR**
for small or mechanical fixes, in their own commit under `## Opportunistic
fixes` in the PR body (reviewers review that section on its merits and ask for a
split only when it materially raises risk); **immediate sibling PR** for
separable fixes or anything that balloons the primary PR (finish,
`start-next-task`, ship next, stacked when dependent); **issue** only when the
fix needs design escalation, another host, or exceeds the session — with full
forensics (repro, output, suspected window, what was ruled out).

### Resource coordination

`ir-acquire` gates heavy builds and benchmarks. **Acquire late, release early:** hold a lock for the operation only;
never across simplify, commit, drafting, or feedback. This applies to every caller of `ir-build`, `ir-run`, or an
`ir-acquire` wrapper. Launch executables only through `ir-run` / `fleet-run`: on native Windows it holds the gpu lock
because a second live GL context stalls shader links for minutes ([`BUILD.md`](BUILD.md) §"`ir-build` / `ir-run`").
The `benchmark` quiet window is **off by default** (`[quiet] guard` in `engine/tools/concurrency.toml`): a benchmark
takes its locks and reports `QUIET=unguarded`. A guarded window prevents launches and
parks every leased dispatch until quiet (exit 0 `QUIET=guarded` = covered, 75 = undrained, 76 = contaminated; capture ownership:
[`VALIDATION-PERF.md`](VALIDATION-PERF.md#timing-captures); hooks: [`CODEX.md`](CODEX.md) §"Quiet-window hook"). Human sessions, daemons, non-fleet processes, double-forks, the
measurement subtree and sub-sample Windows children stay outside it. The host kill switch over every guard is
`ir-acquire --quiet-disable [reason]`; tuning: [`engine/tools/README.md`](../../engine/tools/README.md).

An engine PR or issue can owe a no-model macOS idle capture through `fleet:needs-perf-capture` and one authorized JSON `fleet-perf-capture` fence. The daemon waits for 15 agent-free minutes in the 00:00–07:00 window, admits only registered tools and reachable engine refs, and uses a shared lock to exclude dispatcher admission while the label parks every fleet lane. Tools keep their native benchmark acquisition and record per-run CPU/dispatch witnesses. One disturbed attempt retries; only a clean, sanitized, fully posted report removes the label. This lane never enables the quiet guard.

### Window mode

An unattended launch never takes the host's screen: `fleet-run` and every pane
mark launches `FLEET_UNATTENDED=1`, an agent harness (Claude Code, Codex CLI)
marks one the same way, and an unattended `ir-run` defaults to `offscreen`;
`FLEET_WINDOW_MODE` overrides that default; a human's bare `ir-run` shows its
window. Modes and the `--window-mode normal` escape: `engine/window/CLAUDE.md`.

### Worktree identity

Every agent works inside its own `…/.claude/worktrees/<name>/`; the main clones are shared. `commit-and-push`,
`start-next-task` and `fleet-pr-checkout-detached` run `fleet-assert-worktree` first and refuse outside a
`.claude/worktrees/*` path — `cd` into your worktree and retry rather than setting `FLEET_ALLOW_MAIN_CLONE=1`.
Absolute Edit/Write paths start with your worktree root ([`CLAUDE-BASELINE.md`](CLAUDE-BASELINE.md) §"Hard rules
for autonomous fleet roles"). An agent never runs `git worktree add` outside its own pool worktree: scratch
checkouts go inside its tree or under a path the task's close-out removes (`fleet-worktree-sweep` lists what escapes).

### Editing `.claude/` paths in headless mode (`fleet-edit`)

Gated self-config is exactly what `is_gated_self_config` in
`scripts/fleet/fleet_gated_self_config.py` returns; no dispatched role may edit a path
in that set. Comment the exact change and park it for a human. For other
`.claude/` paths in a human-cued session, use `fleet-edit <file> <old-text-file>
<new-text-file>` with Write-tool scratch files; use
`--replace-all` for non-unique text (requires `Bash(fleet-edit:*)`).

---

## Stacked PRs

Stacks are GitHub-native: every mode ends with `commit-and-push`'s link step
([`native-stack-link.md`](../../.claude/skills/commit-and-push/procedures/native-stack-link.md)),
after which GitHub retargets and rebases children server-side when a parent
merges, cascades with `gh stack sync` (a conflicting replay pauses with exit 3
for `gh stack rebase --continue`), and merges couple bottom-up; the
auto-rereview classifier keeps the verdict across the content-identical
force-push
([`native-stacked-prs-migration.md`](../design/native-stacked-prs-migration.md)).
The merger labels an accidental fork (`baseRefName` `master` with commits from
another open PR) `fleet:needs-info`. If a parent merges during claim→open,
`claim-base` / link replay-retarget-push; review rejects misses and tier-0 repairs
or parks approved orphans. A push must follow retarget; if hand replay reverses
them, the scout's unread-check row wakes `fleet-rebase` to close/reopen once.

### Cross-author stacking (scheduler)

A fallback tier for otherwise-idle workers: pick a blocked issue whose
single blocker has an open PR (the scout pre-computes
`stackable_blocker_pr = { number, headRefName }`; multi-blocker issues are
never eligible), claim `fleet-claim claim <Y> <agent> --stackable-on <PR>`,
branch off `origin/<blocker branch>`, open with `--base <blocker branch>`,
link. Reviewers gate on the upstream's approval and review the child's
delta only. Both repos are stackable (`--repo game`).

### Molecule resume protocol

`fleet-claim stack "<A> <B> …"` writes `~/.fleet/molecules/<worktree>.yml`.
Authoring roles run `fleet-claim molecule resume <worktree>` before normal
pickup; it always exits 0. An issue number on stdout → that issue is yours
(`fleet:in-progress`): skip pickup, `fleet-claim stack-pr-state
<worktree>` shows its PR and branch, check the branch out and continue —
resuming coherent partial work, discarding incoherent work (`git restore
--staged .` + `git checkout -- .`). After committing an issue:
`fleet-claim molecule advance <worktree> <issue> done pr=<url>
commit=<sha>` (`failed` abandons it; surface to the human). Empty stdout →
nothing to resume; if stderr says the molecule is fully complete, run
`fleet-claim molecule complete <worktree>` (idempotent) to archive it.

#### Cross-repo molecules

`fleet-claim stack` stamps its namespace into the record
(`_stack_<agent>/ns` and a `repo:` line) and `molecule resume` prints it
on stderr — every game id is also a live engine id. `cd` into that repo's
twin worktree (same `pool-<N>` basename) before resuming. `--repo` is
ignored by `molecule resume` / `show` / `list` / `advance` and
`stack-pr-state` (keyed by `<agent>`); `molecule complete` →
`release-stack` adopts the recorded namespace when absent and **refuses**
(exit 2, releasing nothing) when an explicit `--repo` contradicts it.

### Per-task stacked PR command sequence

For the first `(pending)` row in `fleet-claim stack-pr-state <worktree>`
(`commit-and-push`'s stack-aware mode drives this):

1. `fleet-claim stack-base <worktree> <issue>` prints `<base>` — `master`
   for the first issue, else the previous issue's branch.
2. `git fetch origin <base>`, then `git checkout -b claude/<issue>-<topic> origin/<base>`.
3. Work and commit as normal — one issue per branch, no subject prefix.
4. Write the PR body to a scratch file with the Write tool; run `gh pr create
   --base <base> --title "<title> (#<N>)" --body-file <scratch-file> --label
   "fleet:wip"`, then `fleet-claim stack-set-pr <worktree> <issue> <branch> <pr-url>`
   and the native-link step (skipped when `<base>` is `master`).

PR body: `## Summary`, evidence table or `## Test plan`, `Closes #<N>`; no stack markers.
After an upstream merge, `gh stack sync` before continuing local work
downstream. Feedback on a stacked PR is pushed on its own branch.

### Single-task base resolution (`claim-base`)

`fleet-claim claim-base <N>` returns `master` (branch off `origin/master`;
`git commit --allow-empty -m "claim: <title>"`) or the upstream branch of a
`--stackable-on` claim (`git fetch origin <branch>`; `git checkout -b
claude/<N>-<topic> origin/<branch>`; open with `--base <branch>`; link with
parent = the blocker PR). With no live claim it prints `master` and warns
`base is UNVERIFIED`: confirm the fork point (`git merge-base
--is-ancestor origin/<blocker-branch> HEAD`) or use `claim-base <N>
--strict` to fail closed. Every PR body carries `Closes #<N>`:

Write the body to a scratch file with the Write tool, then run `gh pr create --title "<issue title> (#<N>)" --body-file <scratch-file> --label "fleet:wip"`.

`commit-and-push` resolves the base via `claim-base` and runs the link itself
([`stackable-on.md`](../../.claude/skills/commit-and-push/procedures/stackable-on.md)).

---

## Rate-limit handling

Gates resume automatically. Keep `fleet-gate-status` in sync with `fleet-dispatcher`.

- **Host load** — after 60 awake seconds at ≥2× logical cores, hold launches above two live sessions until load falls below 1.5×. See `FLEET_LOAD_*` in `fleet-up.conf.sample` and `fleet-health --json` for the last hour. **Disk floor**: no launch or resume if the clones' or temp volume is under `FLEET_DISK_MIN_GIB`. `FLEET_AUTO_CLEAN=1` clears temp scratch.

- **Fleet-wide usage gate** — `fleet-claude-stream` latches every `rate_limit_event`
  into `~/.fleet/state/usage/<type>.json` (with the observing `model`); the wall's
  `rejected` event is its own `<type>.rejected.json` at 100 % that no later warning
  overwrites (the wall's result text alone: `wall.rejected.json`, no `resetsAt`).
  Claude dispatch defers while an observation is at or above threshold (`five_hour`
  80 %, any `seven_day*` 95 %; `FLEET_DISPATCHER_USAGE_GATE[_<TYPE>]`) until its
  `resetsAt` plus `FLEET_DISPATCHER_RESET_GRACE_SECONDS` (600); one with no `resetsAt`
  ages out (`FLEET_DISPATCHER_USAGE_STALE_SECONDS`, 3600; `fleet-up --reset-usage`
  wipes them after an account switch); a rejection binds past any threshold. A type metering one model family (Fable's weekly
  `seven_day_overage_included`, any type with a `<family>` name token; `FLEET_DISPATCHER_USAGE_SCOPE_<TYPE>`) defers only launches on that family (a reserved resume is gated on its own session's model and, walled, holds only its pane);
  a walled fable model serves as a saturated fable cap, but `fleet:fable` fixes degrade to opus. A rejection also holds its session's family for `FLEET_DISPATCHER_LIMIT_DELAY` (family breaker).
- **GitHub API quota** — identity-qualified core and GraphQL observations gate their
  consuming lanes; see [`FLEET-RUNTIME.md § GitHub App identity`](FLEET-RUNTIME.md).
- **GraphQL refusal** — a `gh pr|issue` refusal (`GraphQL: API rate limit already
  exceeded`, self-report healthy, REST answering) seen by the scout or `fleet-net.sh`'s
  `gh()` latches `github-<identity>-graphql.rejected.json` at 100 % until that identity's graphql reset (else
  15 min); that `gh()` re-runs the call over REST (modeled shapes: `fleet_gh_fallback.py`
  docstring). An agent's own `gh` gets no fallback: use `gh api repos/<slug>/issues/<N>`
  (`/labels`, `/comments -F body=@<file>`).
- **Per-pane cooldown** — a launch that died at the wall (`claude` exit 1
  with a stream-flagged rejection; legacy exit 2) excludes the pane for
  `FLEET_DISPATCHER_LIMIT_DELAY` seconds (900). The exit is a provider
  event, not a target outcome, and `fleet-babysit` holds relaunches while
  the gate is closed ([`FLEET-RUNTIME.md § Usage-limit handling`](FLEET-RUNTIME.md));
  Codex twin: 15-minute `runtime-cooldown/codex.json` ([`CODEX.md`](CODEX.md)).

`fleet-gate-status [--json]` prints gate state, wall, reset ETA, cooldowns, and GitHub
lanes; `fleet-dispatcher --gate-status [all|claude|shared|daemon|scoped] [<model>]`
is the one-liner (`shared` is pane admission; `daemon` is daemon admission).
`fleet-health [--since 24h|7d|ISO] [--json]` is the first read after
autonomous running: per-role productive vs empty iterations, trigger
sources, merger tier-0 vs LLM hand-offs, provider readiness, unstamped
`fleet:author-*` PRs, standing alerts, iterations in flight; a mostly-no-op role is a WARN and exit 1.

---

## Issue/PR labeling discipline

Every label's meaning, owner, and transitions:
[`fleet-labels-reference.md`](fleet-labels-reference.md). File issues and
PRs with no state labels.

---

## Improvement posture

Instructions cost every task that loads them, so an improvement must earn
its lines:

- **Validator or nothing.** A snag a check, ratchet, lint, or test can catch
  becomes that check, its failure message carrying the rule; a snag nothing can
  execute is almost always something the model already does, and is dropped.
- **Prose only for facts the model cannot derive** — build commands,
  invariants, platform gotchas — at one canonical home, within the file's
  budget (`scripts/lint_instruction_size.py`), replacing text, not adding.
- **Reviews block on the big picture.** Needs-fix is for defects in what
  the code does; wording and comments are nits that never block
  (REVIEWER-PROTOCOL.md §"Nits vs needs-fix").
- **Filing is rare.** An improvement is filed only as a validator with the
  incident that fired, as an ordinary follow-up ([`TASK-FILING.md`](TASK-FILING.md)).

## Fleet feedback channel

Durable observations go to `~/.fleet/feedback/<role>.md` (`mkdir -p` first;
append; file names in [`FLEET-RUNTIME.md § End-of-iteration
feedback`](FLEET-RUNTIME.md)). One-way: the human reads `fleet-feedback` and
responds by editing the fleet. The bar is "would a future `fleet-up` benefit
from the human knowing this" — a fleet bug or surprising state, a missing tool /
permission / confusing instruction that cost time, a pattern across iterations.
Routine completion notes go to logs; most iterations write nothing.

```
## YYYY-MM-DD HH:MM
<one-line headline, action-oriented>

<optional 1-3 lines: what you tried, what surprised you, what you suggest>
```

`fleet-feedback` (last 24 h, all roles); `--since 1h|30m|2d|7d`; `--role
merger`; `--headlines`; `--clear` archives to
`~/.fleet/feedback/.archive/<timestamp>/`.

## The decision digest (`fleet-decisions`)

`fleet-decisions [--repo engine|game]` read-only reports the merge queue
(`fleet:approved`, CI holds, smoke-debt notes), human-only label decisions,
shadowed queued close-outs and their survey-owned blocker/park/epic impacts (timed asking: [`skills/decision-round.md`](skills/decision-round.md)),
backlog and unread-feedback cues, and per-repo counts. `fleet-queue-list` keeps
those close-outs outside Available; `fleet-survey` owns their compound
merged-delivery-plus-current-decline predicate and reverse impacts. Reports
offer commands but never close issues. `fleet-digest-tick` refreshes
`~/.fleet/digest/latest.md` and fires `fleet-notify` only when relevant content
changes; schedule it per host by cron (`*/30 * * * * $HOME/bin/fleet-digest-tick`;
read-only, host-local, no coordination).
