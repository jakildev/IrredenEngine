# Codex fleet adapter

Codex and Claude share project conventions, intent plans, role
responsibilities, claims, acceptance checks, and host-smoke requirements;
launching, permissions, event parsing, and conversation IDs belong to the
adapter. A model name confers no role or permission. This file owns only
the Codex deltas.

## Instruction and tool compatibility

Read the root `AGENTS.md`, then the assigned role file and its linked
protocols. Role files under `.claude/commands/` are ordinary instructions,
not slash commands. `Read`, `Grep`, `Glob`, `Write`, and `Bash` mean the
equivalent Codex tools (`rg`, explicit working directories, file patches).
Bash restrictions motivated only by Claude's harness do not apply; their
underlying rules about quoting, worktree ownership, and explicit
repository selection do.

One `apply_patch` call names each path at most once: `Write` over an
existing file is an `*** Update File` hunk, or a `Delete File` call
followed by a separate `Add File` call — Delete + Add of the same path
inside one call is rejected. A dispatched iteration starts with no
`.review-body.md`, `.pr-body.md`, or `.merger-body.md`:
`fleet-dispatch-wrap` removes stale scratch bodies before every fresh
launch, so a plain `Add File` is the normal first write.

The queue classes `fable` / `opus` / `sonnet` describe task complexity;
`FLEET_ROLE_MODEL` carries the class independently of the model. The
Codex model for each class is `CODEX_MODELS` in
`scripts/fleet/fleet_runtime.py`:

| Class | Work | Model | Effort |
|---|---|---|---|
| `fable` | design | `gpt-6.3-astra` | `xhigh` |
| `opus` | substantial implementation, final review | `gpt-6.3-astra` | `medium`; `high` for the final review |
| `sonnet` | bounded implementation, first review | `gpt-6.2-sol` | `medium` |

Luna runs only when selected explicitly for mechanical tasks, and a worker
never uses `max` or Ultra implicitly. A model that `codex debug models`
hides, or that has a newer release in its family, is out of date. The
owner picks its replacement; the ID then changes in this table and in
`CODEX_MODELS` together. Sign plans, reviews, pull requests, and issue comments as
`— <role> (Codex, <model-id>, <effort>)`. The model ID and effort come from
the launch prompt and are never guessed; never imply a Claude session did
work Codex did. A review carries that line above its `Reviewed by` footer
and keeps the footer, which verdict replay matches.

Skill names are procedures, not commands: read the named `SKILL.md` and
execute it with the tools above. The one skill with an executable twin is
`start-next-task` — run `fleet-start-next-task` wherever a role or runtime
contract says `start-next-task` (it is on `PATH` beside the other
`fleet-*` tools).

## Rendering conversations

Before render work read the render module instructions and the
[render-trixel-pipeline](../../.claude/skills/render-trixel-pipeline/SKILL.md),
[render-debug-loop](../../.claude/skills/render-debug-loop/SKILL.md), and
[render-verify](../../.claude/skills/render-verify/SKILL.md) skills; use
[attach-screenshots](../../.claude/skills/attach-screenshots/SKILL.md) for
PR evidence and
[backend-parity](../../.claude/skills/backend-parity/SKILL.md) with
[cross-host smoke](FLEET-CROSS-HOST-SMOKE.md). Image reads, including
every ROI crop, go through `view_image`; inspect captured images before
describing them, and a generated illustration is never renderer evidence.
Record commit, host/GPU/backend, scene, camera, viewport, entity/light
counts, rotation, shadow settings, and capture command; match
before/after settings; keep full frames and detail crops for shadow-edge
or rotation discussions. A frame-rate criterion names hardware,
resolution, scene population, visible geometry, lighting/shadow settings,
and frame-time statistics, measured CPU and GPU separately with warmup; a
screenshot proves appearance, not throughput. Check open issues and PRs
before proposing a competing render change.

## Planning and review

Use [intent plans](PLANNING-PROTOCOL.md); workers own implementation
choices inside that contract. Either provider may author any class of
work; prefer the other provider for review. Review the actual head commit,
form an independent assessment, then reconcile earlier findings. Evidence
and tests settle disagreements; model agreement is not an acceptance
check.

## Model catalog decisions

`fleet-decisions` compares each Codex queue class's resolved model with the
host CLI catalog at most once a day. A hidden, absent, or outranked model is
one owner decision in the digest and decision round; a failed catalog read is
only a cue. The check reads `FLEET_CODEX_MODEL_<CLASS>` overrides and never
changes an assignment.

The decision-round record answers a `codex-model` item with exactly one of
`model` (the selected ID) or `keep_until` (an ISO date after today, UTC). The
session recording a model answer applies it by changing `CODEX_MODELS` and its
sample configuration and documentation, or by changing the owner's override
when the finding names that source. A keep answer suppresses the same proposal until
its date; a different best catalog model creates a new decision.

## Permissions

Sandbox boundaries and command approvals are separate; a trusted
repository does not make protected configuration or git metadata
writable. Unattended sessions need preconfigured permissions for the
assigned worktree, required git metadata, fleet state, build/test tools,
and GitHub operations; a blocked command produces a recoverable failure,
never a claim-and-retry loop or a prompt a human must answer
mid-iteration. Keep authoring and reviewer capabilities distinct and never
run a merge ([`FLEET.md`](FLEET.md) § Who merges); run interpreters and tests inside the
workspace sandbox and approve specific external operations separately;
never copy Claude's broad interpreter permissions into unsandboxed rules;
never silently switch from a saved subscription login to API billing.
References:
[instructions](https://learn.chatgpt.com/docs/agent-configuration/agents-md),
[skills](https://learn.chatgpt.com/docs/build-skills),
[non-interactive execution](https://learn.chatgpt.com/docs/non-interactive-mode),
[permissions](https://learn.chatgpt.com/docs/sandboxing),
[models](https://learn.chatgpt.com/docs/models).

## Quiet-window hook

The benchmark quiet window is off by default (`[quiet] guard` in
`engine/tools/concurrency.toml`); an unflagged `ir-acquire benchmark` raises
none and reports `QUIET=unguarded`. Capture ownership and the guarded-evidence
contract live in [`VALIDATION-PERF.md` § Timing captures](VALIDATION-PERF.md#timing-captures).
`ir-acquire --quiet-disable [reason]` is the host kill switch over
both. The hook below parks a session only while such a window is open.

Non-interactive launches with `IR_QUIET_OWNER` set add a matcher-less
`hooks.PreToolUse` group that runs the absolute `fleet-quiet-wait` path before
every tool. The command bakes in `IR_QUIET_OWNER`, `IR_LOCK_ROOT`, and a
minimal engine/fleet/system `PATH`, so it does not depend on the model shell's
environment filtering. Fresh and resumed launches use the same hook;
interactive launches and ownerless sessions do not.

The launcher also passes `--dangerously-bypass-hook-trust`. That bypass covers
every hook visible to the session, so the launcher first inspects the working
root's `.codex/` directory. Only the generated `rules/fleet.rules` is accepted;
any other entry disables the hook and bypass and is named on stderr. The fleet
test suite also refuses tracked `.codex/` configuration. The command hook waits
synchronously for shell and in-process edit tools. The limit is the handler key
`timeout`, in seconds, default 600; Codex CLI 0.166.0 ignores `timeoutSec`. A
hook that reaches it is killed and **its call runs**, so the registration states
`timeout=600` and the hook command passes `--park-seconds 540`. A window still
open at that bound refuses the call with a `PreToolUse` denial.

“Script running” with empty polls can mean a quiet window is holding the
call. Keep waiting on the same call in long intervals. A status probe,
`fleet-claim decline` and the iteration summary would all wait too. Silence
alone never warrants cancelling, duplicating the call, diagnosing a runner
failure, declining the claim or ending the turn. The pending call can still
run after release. Continue normally when it completes. Reissue the same
call if the quiet-window denial explicitly says it was not run. Handle
other terminal errors, including permission failures, as usual.

The hook gates a call, not the runtime. A call that returns inside a hold, or a
park that reaches its bound there, hands the model a turn, and a Codex turn
reads above `[quiet] settle_cpu`. So the launcher names the `codex exec` process
to its lease, and the window stops that process as its hold begins and continues
it at the release. The session loses the length of the hold, at most `[quiet]
max_seconds`. A running command can continue until its output fills the pipe.
Further writes block until the runtime resumes reading at release. The runtime
also reads any pending refusal then. `[quiet] hold_runtimes =
"off"` in `host.toml` turns the stop off for a host. What a window certifies:
[`engine/tools/README.md`](../../engine/tools/README.md).

## Command guards

`fleet-up` installs the engine clone's absolute `fleet-guard-bash` path as a
Claude `Bash` `PreToolUse` hook in every generated worktree settings file.
That includes engine worktrees and worktrees rooted in the second repository;
an engine-rooted session also sees the checked-in registration, and the
intentional duplicate costs one extra no-op guard invocation.

Codex does not run Claude hooks. Its generated prefix policy refuses the
guard classes that fixed argv prefixes can identify: protected-ref pushes
from the assigned checkout, fixed merge commands, an immediately
positioned `--no-verify` or `-n` on `git commit` (or `--no-verify` on `git
merge` or `git push`), and an immediately positioned `--comments` or `-c` on
`gh pr view` or `gh issue view`. Prefix rules cannot distinguish a protected REST
endpoint from unrelated writes when `gh api -X/--method` precedes the
endpoint, inspect GraphQL query text, resolve the current branch for author
commits, follow an arbitrary `git -C` directory or remote, or find a flag or
endpoint after arbitrary intervening arguments. REST and GraphQL writes,
branch-dependent author commits, and those reordered command shapes remain
guarded in Claude and by repository branch protection, but are residual
Codex-policy coverage. So is a thread read whose comments flag follows the
number, or that names its fields or a REST endpoint: Claude refuses it, and
a Codex role has only its instructions to read through `fleet-pr` and
`fleet-issue`.

## Host setup and rollout

1. `scripts/fleet/install.sh`; `codex login` with ChatGPT; `codex login
   status`. The adapter forces ChatGPT login and drops inherited API-key
   overrides; token counts are telemetry, not a remaining-quota estimate.
2. Open and trust the project in Codex once per host (project rules load
   only from a trusted layer).
3. From each dedicated worktree, `fleet-codex --role worker --check`
   writes `.codex/rules/fleet.rules` and checks command decisions against
   the installed CLI; repeat for reviewer roles. Keep personal rules in
   separate files — regeneration refuses a manually modified generated
   policy. No blanket unsandboxed Python/Bash rule is added.
4. `fleet-codex --role worker --doctor` probes real create/rename/delete
   access inside the sandbox and, on macOS, counts the displays the
   launcher's session sees, without a model call. Every unattended launch
   repeats both (the display check covers only the roles that launch
   demos: worker, smoke-worker, architect); a
   failure records the kind (`permissions` / `display`) and reason in
   `state/runtime-cooldown/codex.json`, exits 2 (preserving a resume
   sidecar), and pauses Codex dispatch 15 minutes while Claude stays
   eligible. Fix the host, re-run the doctor, let the cooldown expire. Zero
   displays means `fleet-up` runs outside the logged-in GUI session (ssh,
   a LaunchDaemon).
5. Qualify build, GitHub, and screenshot access per OS before enabling its
   pool (below); filesystem probes certify none of GPU/display,
   authentication, or project-rule trust.

The launcher writes the role policy, then runs with workspace-write,
network access, and approval policy `never`; unknown or blocked commands
fail rather than wait. Writable roots: the assigned checkout; both
resolved git directories — the linked worktree's gitdir (`git rev-parse
--absolute-git-dir`) and the common dir (`git rev-parse --git-common-dir`,
including `hooks/`, `config`, `refs/heads/master`), named explicitly
because the sandbox carves every `.git` path out of a writable root unless
a root names it; the downstream game worktree and `build-game-<worktree>`;
an explicit `IRREDEN_BUILD_DIR`; the configured fleet state directories.
The main checkout's working tree is not writable, and build/cache/lock
overrides are set in the launch environment (a worker cannot change its
own roots). Command rules prevent common workflow mistakes (merge,
force-push, reviewer push) but are not a security boundary against
arbitrary programs holding the same GitHub credentials; GitHub branch
protection stays the merge boundary, and enabling a Codex worker accepts
that posture. Both adapters forbid `gh pr merge` and every spelling of
`fleet-automerge` for every LLM role (the generated Codex rules and the
Claude `deny` list); the dispatcher daemon is the lane's only automatic
caller, and its enablement is read from the human-owned conf alone
([`FLEET.md`](FLEET.md) § Who merges). Both allow `fleet-merge-preview`, which
runs the executor only as `--dry-run`.

## Capability qualification

Claude's `Bash(...)` allowlist and hooks are not Codex permissions;
ordinary Python, Bash, CMake, tests, and file operations run inside the
sandbox regardless of prefix rules, and the generated policy grants no
unrestricted interpreter. Verify from an idle dedicated checkout on every
host and after upgrading Codex:

| Workflow | Qualification | Boundary |
|---|---|---|
| Checkout, branch, index, stash | `--doctor`, then disposable branch/index operations | both resolved git directories; branch protection owns merge |
| Claims and shutdown | `--doctor`; inspect a real assigned iteration's claim/release and summary | configured fleet state roots |
| Build and tests | `fleet-build --target <configured-target>` and the project's test command | worktree build, downstream build, cache and lock paths |
| Screenshots and ROI inspection | the render skills, `fleet-run` auto-capture, `view_image` on frame and crop | real display/GPU session and a writable capture destination |
| GitHub review and PR publication | read-only `gh pr view`; a real assigned review or publication | login, network, trusted rules are separate from filesystem access |
| Skills and helpers | read the named `SKILL.md` and procedures; use equivalent tools | slash commands do not run in Codex; the launcher emits the supported quiet-window hook above |

### macOS engine probes

Prepare [the probe suite](../../scripts/fleet/fleet_codex_probes.py) in an idle linked checkout.
Run `fleet-build --target IRShapeDebugPackage IrredenEngineTest IRPerfGrid IRMetalShaderCompile IRCanvasStress IRAudioPlayback IRLuaSteering IRChunkStreamingSmoke IrredenMathBench ir_ref_bench`
and `fleet-build --release --target IRShapeDebug IRCollisionOverlapDemo IRCanvasStress IRPerfGrid`.
From an **interactive** session
approve `python3 scripts/fleet/fleet_codex_probes.py /tmp/launch-check` once
with host access. Use a fresh directory. `--only <names...>` selects rows and
`--replay <prior-directory>` reuses its worker rules. The suite checks each
command with `codex execpolicy check`, runs allowed commands directly and
unmatched commands through `codex sandbox`. It records logs and `results.jsonl`
and exits nonzero for blocked rows. Include `build` before verifier rows.
For cross-axis and grid comparisons, supply `--parent-release DIR --parent-commit SHA`.
The default same-tree runs launch both sides and fail the distinct-artifact checks.

| Probe | Worker form |
|---|---|
| Build, tests, Lua, audio, virtual MIDI, save, video, screenshots | `fleet-build --target …`, `fleet-run IrredenEngineTest`, `fleet-run [--release or --build-dir DIR] [--timeout SEC] [--env IR_SHAPE_PROBE=1] TARGET …` |
| Shader compile, Dock, package, direct render/GUI/light and Python capture drivers | `python3 scripts/…` using the outer driver in [DISPLAY_VALIDATORS or MAC_DISPLAY_VALIDATORS](../../scripts/fleet/fleet_codex_policy.py), including `python3 scripts/perf/collider_controls.py --release …`. Use the driver's `--quiet-guard` for timing evidence. |
| Canvas capture and rotation sweeps | `bash scripts/dev/canvas-stress-capture …` and the same form for `canvas-stress-rotate-jitter-sweep`, `perf-grid-rotate-sweep` and `shape-rotate-jitter-sweep` |
| Grid matrix and CPU math | `bash scripts/perf/perf_grid_matrix.sh …` and `bash scripts/perf/run_math_bench.sh …` (CPU only, sandboxed) |
| GPU lock, guarded benchmark | `ir-acquire gpu -- fleet-run …`, `ir-acquire --quiet-guard benchmark -- fleet-run …` |
| Native Metal | `ir-acquire gpu -- python3 scripts/perf/sun_hierarchy_probe.py --self-test --spatial --output DIR`. Same prefix for other `METAL_VALIDATORS`, or use the benchmark lease for measurements. Run `sun_hierarchy_build_probe.py` on the matching two-pass revision `0def88754` with its default 14-pass base `e766f2bb8`. |
| Detached render, GUI, light | `fleet-jobs start PROFILE -- …` with `render-verify`, `gui-verify` or `light-verify`, then [wait for exit](FLEET-RUNTIME.md#long-running-jobs) |
| No local form | `HOSTED_ONLY` routes `ci_gate.py`, `ci_pair.py` and `ci_compare_step.sh` to the hosted perf gate and `linux-package-clean-box.sh` to Linux packaging. |

Use bare commands and relative or absolute script paths. An environment
prefix, interpreter flag, redirection, subshell or compound command can lose
the rule. The sandbox denies WindowServer lookup. A sandboxed parent passes
that restriction to its children. Use `--env` (also supports `IR_WINDOW_MODE`)
or set build overrides in the session environment. Decline an unresolved
launch with the literal `NO-DISPLAY` (exit 69) or `No Metal device`. The Mac
dispatcher returns that Codex grant and routes the unchanged target to Claude
for up to seven days, subject to pins and provider gates. A Codex-only host
keeps the ordinary 30-minute decline and charges the attempt.

After a failed checkout, verify `git rev-parse HEAD` against the PR's
`headRefOid` before testing — never attribute the old checkout's results
to the PR — and report a blocked checkout through the completion contract.

### Approval and resume transport

Unattended transport is `codex exec --json` with approvals `never`; its
event log is observability, not an approval channel, and `on-request`
alone connects nothing to the human. Human-attended approval is the
interactive architect launcher, and a permission granted there does not
rewrite any pool's roots. A fleet-wide approval inbox is not implemented;
preconfigured capabilities plus the deterministic preflight are the
supported path
([sandbox/approval distinction](https://learn.chatgpt.com/docs/sandboxing),
[app-server protocol](https://learn.chatgpt.com/docs/app-server)).

## Enabling mixed-provider dispatch

After qualifying the host, in `~/.fleet/fleet-up.conf`, then restart the
dispatcher:

```bash
FLEET_RUNTIMES="claude,codex"
FLEET_CROSS_PROVIDER_REVIEW=1
FLEET_WORKER_RUNTIME="balanced"
```

Create the `fleet:author-*` / `fleet:runtime-*` labels with `fleet-labels`
on each repo first
([`fleet-labels-reference.md § Provider routing`](fleet-labels-reference.md));
pass the `fleet:author-*` label in `gh pr create --label` so provenance
exists from the first tick. Never pass `--draft`: work in progress is the
`fleet:wip` label alone, and the review lane skips drafts. The author label
selects the opposite provider for review when present; absent, any available
provider reviews. Never infer authorship from a missing label: the scout's
`fleet-pr-stamp --backfill` stamps `fleet:author-claude` only from the Claude
co-author trailer on an unstamped PR's head commit, and Codex work, which
carries no trailer, is stamped by its author alone.
`balanced` hashes assignments across the host's available providers.
Every host must enable cross-provider review; a Claude-only host declares
`FLEET_RUNTIMES="claude"` and waits when the required reviewer is Codex. A
PR last amended by Codex goes to Claude and vice versa.

With the Claude gate open, Claude can review a Claude-authored PR when
the Codex gate is closed (`review-fallback=codex-gate-closed`) or a Mac device
decline holds (`review-fallback=codex-device-unavailable`). The dispatcher
logs the reason and adds `fleet:same-provider-review` at launch. When neither
condition holds, the next review goes to Codex. The review waits instead when the PR carries
`fleet:runtime-codex`, when both gates are closed, when the author is
Codex and the Claude gate is closed, and on a Claude-only host. The Claude
gate here is the one for the model the review runs at.

The target-less `epic-steward`, `design-answerer`, and `feedback-review` stay on Claude while the
Claude usage gate is open and fall back to Codex when it closes. `platform-catchup` is also
target-less, but remains on Claude and waits while its gate is closed: its marker and run logs live
outside Codex's writable roots, and its display launch form is not a Codex-qualified bare command.
For the other target-less roles, `FLEET_WORKER_RUNTIME=claude` pins them to Claude and makes them
wait at a closed gate; `codex` moves them to Codex even while Claude is available.
Target-bound work follows the same gate: while the Claude gate binding the
lane's launch model is closed, any target routed to Claude (task, stack, plan,
feedback, conflict, merge, unstamped review) goes to Codex unless its Claude
choice is fixed. Fixed is a `fleet:runtime-claude` pin, `FLEET_WORKER_RUNTIME=claude`
(which also holds a feedback, conflict or merge target its author label sent
to Claude), or cross-provider review of a Codex-authored PR; a fixed target
waits. A live Codex sandbox decline beats the fall-over: that target waits for
Claude rather than going to the provider that refused it. When the gate
reopens, an unclaimed target routes by hash or author again; one launched on
Codex keeps Codex through its claim, reservation or sidecar. The fall-over
writes no label: a Codex session amending a PR it took over stamps
`fleet:author-codex` as on any Codex amend, so the next review goes to Claude.
The steward, answerer and merger stamp no author provenance: a rebase is not
authorship; none of the batch roles opens a PR.

Claims stay the cross-host authority; provider choice precedes claim and
launch. Reservations resume the original Codex target, model, effort, and
class; no target-bearing projection means no fresh live worker. GitHub
quota gates both providers, Claude usage gates only Claude, Codex
usage is polled from the model-free `account/rateLimits/read` app-server
method every five minutes by the dispatcher. At 95 percent, or when ordinary
usage is refused, Codex routing closes; unfixed choices and reviews of
Claude-authored PRs fall over to Claude, while Codex pins wait. A
below-threshold probe reopens routing without restarting `fleet-up`. Codex quota/rate deaths are
provider events: they do not consume a target dispatch grant or create an
abandon handoff, and a mid-task session remains resumable. Ambiguous 429s
also receive the provider-event fold but keep the 15-minute transient
cooldown. `fleet-gate-status` shows the latest windows and probe time.
Model and authentication failures use the existing dispatch-failure and
target circuit breakers.
Host identities are OS keys; two machines with the same OS need a
separate stable machine identity (claims, cleanup, heartbeats,
reservations together) before that topology is safe — never repurpose
smoke labels or a test-only host override.

## Interactive Astra architect

From a dedicated architect worktree at `.claude/worktrees/<architect-name>`,
outside the transient pool:

```bash
fleet-codex --interactive --role opus-architect --model gpt-6.3-astra --effort xhigh
```

It starts with the shared architect instructions and render-skill
references, then waits for the human; approvals stay on-request so a new
capability can be qualified before it enters unattended permissions.
Resume with `fleet-codex --interactive --resume <session-id>`. Architect
sessions are never dispatched or claimed as pool jobs.
