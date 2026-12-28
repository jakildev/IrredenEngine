# Cross-host smoke validation

OpenGL (Linux/Windows) and Metal (macOS) are independent backends; a
render PR built on one host can fail to compile, link shaders, or render
on the other with no local signal, so a fleet agent on the other host
checks the PR out, builds the smoke target, runs it, and verdicts. This
doc owns both halves; role files point here. **Both repos:** the engine
reviewer mirror tags engine PRs and the game reviewer mirror (the game
repo's own copy of `review-pr`) tags game PRs with the same labels, and
one author-side lane clears both — the scout's smoke projection and slice
span every repo in `state["repos"]`, each record tagged with its `repo`
(#2865). Labels:
[`fleet-labels-reference.md § Cross-host smoke`](fleet-labels-reference.md);
an outstanding `fleet:needs-<host>-smoke` label is **smoke debt** — a
post-merge ledger entry, never a merge gate (§ "Ledger, not a gate").

**Every full-profile host serves its own smoke.** The dispatcher serves
`role-smoke-worker` by default, dispatching it into idle pool panes to
claim this host's smoke labels; `FLEET_SMOKE_WORKER=0` in
`~/.fleet/fleet-up.conf` switches the lane off
(`scripts/fleet/fleet-up.conf.sample`). To serve smoke and
*nothing else* — or smoke plus `**Host:**`-pinned tasks only, the
native-Windows satellite — set `FLEET_DISPATCH_ROLES` instead, which
names the exact roles the host serves and switches the merger and
reviewer lanes off (§ "Satellite host profile" below).

---

## Reviewer side: tagging

After setting a verdict on an engine PR, decide from paths
(`gh pr diff <N> --name-only`), reading hunks only for a `CMakeLists.txt`.
Tag when the PR is not in a needs-fix / WIP state and the diff touches
`engine/render/`, `engine/prefabs/irreden/render/`, any `*.glsl` / `*.metal`, anything under
`engine/render/src/shaders/`, `engine/system/**` (platform-conditional
blocks), any `CMakePresets.json`, or a `CMakeLists.txt` hunk that can affect
how a shipped target compiles, links or selects a platform. A hunk that only
registers tests or defines test-only targets does not count. Skip game-repo
PRs (the game reviewer mirror tags those from its own path set),
non-render engine PRs, and PRs already carrying the label (tagging is
idempotent across the sonnet pass and the opus recheck).

Two tiers: OpenGL `{linux, windows}` (either host satisfies it; `windows`,
the ship platform, is the canonical representative) and Metal `{macos}`.
`fleet:authored-on-<host>` covers the author's tier, so add only the tier
the author did not cover. **The OpenGL tier is always minted as
`fleet:needs-windows-smoke`.** `fleet:needs-linux-smoke` is retired for
minting (no Linux host has cleared one since 2026-06); the copies already
on merged PRs are ledger entries a Windows run clears:

```
# fleet:authored-on-linux or -windows (OpenGL covered):
gh pr edit <N> --add-label "fleet:needs-macos-smoke"

# fleet:authored-on-macos (Metal covered):
gh pr edit <N> --add-label "fleet:needs-windows-smoke"

# no authored-on label:
gh pr edit <N> --add-label "fleet:needs-windows-smoke"
gh pr edit <N> --add-label "fleet:needs-macos-smoke"
```

Not a merge gate. OpenGL coverage is *recorded* by an OpenGL author or by
either `fleet:verified-windows` / `fleet:verified-linux`; the human merges
on the review verdict alone (§ "Ledger, not a gate"). To record Windows
debt on every render PR, also add `fleet:needs-windows-smoke` to
linux-authored PRs.

`fleet:verified-<host>` means the PR **builds and runs clean** on that host:
it compiled, linked its shaders, and exited clean with its screenshots
captured. It does **not** mean the PR **renders as the references say**:
that is the separate parity verdict, `render-verify` against the host's
`test/references/<preset>/` sets. A red parity result is reported and
holds the PRs touching that demo; no label carries it.

---

## Ledger, not a gate

Cross-host verification never blocks implementation (human ruling,
2026-10-06). A `fleet:needs-<host>-smoke` label records smoke debt the
other backend owes: the PR merges on its review verdict, the label rides
onto the merged PR, and the debt is repaid later by the smoke lane or
`platform-catchup`. Consequences:

- A reviewer grades a criterion only the other backend can produce (a
  `windows-debug` reference re-bless, a GL-only reading) as *deferred to
  #<the host-pinned child>*, never *unmet*; that child stays queued with
  its `**Host:**` pin and is the ledger's pointer.
- A worker never parks a PR `fleet:awaiting-infra` on a smoke label or a
  host-only verification child.
- `fleet-decisions` lists the label on an approved PR as a note, not a
  hold.
- The auto-merge lane merges through the label too. A host that sets
  `FLEET_AUTOMERGE_SMOKE_DEBT=wait` has its lane leave such a PR alone until
  the label clears; the human's own merge is never held
  ([`auto-merge-lane.md`](../design/auto-merge-lane.md)).
- An epic's close-out criterion of the form "every render child carries
  `fleet:verified-<host>` for both backends" is discharged on what the
  fleet executes today (CI parity arms, perf-gate's Mesa GLSL compile, the
  authoring backend's runs); the labels stay as debt.

### Catch-up order

Debt is repaid in **merge order, oldest first** — never newest-first and
never by label date. `platform-catchup` builds master once, then walks the
merged PRs carrying the host's label from the oldest, so every reference
that moves is attributed to the first PR that moved it and parity is
re-established feature by feature. A red parity result holds that PR and
every later PR touching the same demo; earlier PRs still clear. The
skill's newest-first walk is for a master build break only.

---

## Author side: claiming + running

Worker iterations of every class poll for their host's label (at most one
smoke run per iteration); `role-smoke-worker` does only this.

**Host key** from `uname -s`: `Linux` → `linux`, `Darwin` → `macos`,
`MINGW*` / `MSYS*` / `CYGWIN*` → `windows`; poll `fleet:needs-<key>-smoke`.
On native Windows `fleet-build` / `fleet-run` apply the MSYS2 mingw64
`PATH` fix and resolve the `.exe`; with no Windows fleet online,
`platform-catchup` clears `fleet:needs-windows-smoke`. The routing is also
enforced in code — `fleet_task_class.HOST_SMOKE_LABELS` maps each host key
to its label (macOS key `mac`, label `macos`), and `fleet-up`'s boot
predicate and the dispatcher's `smoke_worker_should_fire` never wake a
host with no smoke work of its own — while the projection stays
host-agnostic so `state.json` records all outstanding smoke debt.
`review-claim` has no host term, so this host check is what stops a pane
reached by another route from smoking another host's PR.

**Pick** from the smoke-worker slice
(`~/.fleet/state/projections/smoke-worker.json`, `smoke_pending_prs[]`,
each record carrying `repo`), or equivalently from cached
`repos.{engine,game}.prs[]` with the same filter: labels contain
`fleet:needs-<host>-smoke` and `fleet:approved`, none of `fleet:needs-fix`,
`human:wip`, `fleet:wip`, `fleet:merger-cooldown`, `human:needs-fix`, and
no `fleet:reviewing-*`. Engine first, oldest within
each repo (the slice is already in that order). A dispatched pane gets
its PR as `FLEET_DISPATCH_TARGET=smoke:<repo>:<N>`.

**Per-repo substitutions.** Every step below is written for an engine PR;
a game PR (`repo == "game"`) substitutes this table. Each cell is a silent
engine default otherwise — the same PR number exists in both repos.

| | engine PR | game PR |
|---|---|---|
| `gh` repo flag | `--repo jakildev/IrredenEngine` | `--repo jakildev/irreden` |
| claim / release | `fleet-claim review-claim <N> <agent>` / `review-release` | `fleet-claim --repo game review-claim <N> <agent>` / `--repo game review-release` (`--repo` precedes the subcommand) |
| cwd | engine pool worktree (`~/src/IrredenEngine/.claude/worktrees/<agent>`) | `cd ~/src/IrredenEngine/creations/game/.claude/worktrees/<agent>` first, as its own Bash call |
| checkout | `fleet-pr-checkout-detached <N> --repo jakildev/IrredenEngine` | `fleet-pr-checkout-detached <N> --repo jakildev/irreden` |
| build | `fleet-build --target IRShapeDebug` | `env IRREDEN_BUILD_DIR=<engine-wt>/build-game fleet-build --target IRGame` — one-time configure per [BUILD.md § Dedicated game build dir](BUILD.md#dedicated-game-build-dir-against-a-specific-engine-worktree-build-game), reused across iterations |
| run | `fleet-run IRShapeDebug --auto-screenshot 10` | `env IRREDEN_BUILD_DIR=<engine-wt>/build-game fleet-run IRGame --auto-screenshot 10` |
| verdict comment | "… IRShapeDebug --auto-screenshot 10 …" | "… IRGame --auto-screenshot 10 …" |
| reset | `git -C <engine-wt> checkout -B claude/<agent>-scratch origin/master` | `git -C <game-wt> checkout -B claude/game-<agent>-scratch origin/master` |

`<engine-wt>` is the engine pool worktree's absolute path; the game build
dir is bound to it, so the game smoke builds against the engine at that
worktree's `origin/master` checkout (reset it first if it is on a feature
branch).

**Claim before checkout** (two same-host panes can race); exit 0 → yours,
exit 1 → another agent's, move on:

```
fleet-claim review-claim <N> <your-worktree-basename>
```

**Build + run:**

```
fleet-heartbeat <your-worktree-basename>
fleet-pr-checkout-detached <N> --repo jakildev/IrredenEngine
fleet-build --target IRShapeDebug
fleet-run IRShapeDebug --auto-screenshot 10
```

`10` is the warmup-frame count; the shot table decides the screenshots
and `IRWindow::closeWindow()` ends the run (10–20 s). No `--timeout`: it
reports "alive at deadline" as success and would mask a hang. Verdict per
[`FLEET.md § Clean-exit policy`](FLEET.md).

**Environment failure is not a PR failure.** Classify the run as ENV-FAIL
— no verdict, no label change — when the failure is outside the PR's
diff: the dedicated game configure fails; the build fails in code the PR
did not touch; or `RESULT=NO-DISPLAY` (exit 69) reports that the run logged
`Discovered 0 display monitors` (GLFW found no display session on this pane)
and never reached the auto-screenshot exit.
Post the log excerpt and the host, leave the smoke label on, do **not**
drop `fleet:approved`, release, and exit; a dispatched pane declines
(`fleet-claim decline`) with no marker because ENV-FAIL is temporary, so a
recurrence becomes a host issue, not a PR issue. This is the stance `role-worker.md` step 1c.g
already takes for game builds; it applies to both repos.

**Verdict** — success (build and run exited zero, no crash) is the
`smoke-verify-<host>` edge plus a comment:

```
gh pr edit <N> --repo jakildev/IrredenEngine --remove-label "fleet:needs-<host>-smoke" --add-label "fleet:verified-<host>"
gh pr comment <N> --repo jakildev/IrredenEngine --body "Cross-host smoke OK on <host> (fresh checkout build + IRShapeDebug --auto-screenshot 10)."
```

Failure (build failed in the PR's own diff, run crashed or non-zero):
leave the smoke label, comment the details, and drop the verdict while
still holding the claim (`fleet-review-verdict` refuses unless you hold
`fleet:reviewing-<host>-<basename>` on that PR):

```
gh pr comment <N> --repo jakildev/IrredenEngine --body "Cross-host smoke FAILED on <host>: <one-line symptom>. Details: <log excerpt>"
fleet-review-verdict verdict-needs-fix <N> --agent <your-worktree-basename> --repo jakildev/IrredenEngine
```

**Release + reset**, pass or fail, each as its own Bash call:

```
fleet-claim review-release <N> <your-worktree-basename>
fleet-assert-worktree <your-worktree-basename>
git -C ~/src/IrredenEngine/.claude/worktrees/<your-worktree-basename> checkout -B claude/<your-worktree-basename>-scratch origin/master
```

If the assert fails, `cd` into your worktree as its own call first
([REVIEWER-PROTOCOL.md § Scratch reset & main-clone cwd discipline](REVIEWER-PROTOCOL.md#scratch-reset--main-clone-cwd-discipline)).
A forgotten `fleet:reviewing-*` label blocks re-smoke until `cleanup --gh`
sweeps it (30 min locally, 12 h remotely). A game PR resets the game twin worktree too (table
above); the engine worktree stays on its scratch branch throughout.

---

## Sonnet-vs-Opus split

A sonnet-class smoke catches what the exit codes and logs show — build
breakage, non-zero `fleet-run`, crashes, shader-compile errors in
stdout/stderr — and does not inspect screenshots; if the log shows
shader-compile warnings but the run exited zero, comment "smoke run
exited clean but log flagged compile warnings; flagging for Opus recheck"
and leave the smoke label on for an opus+ pass. An opus+-class smoke also
reads the captured screenshots against `engine/render/CLAUDE.md`
"Verifying render changes", judges ambiguous output (color drift,
half-voxel silhouettes), and for shader / render-system diffs runs
`render-debug-loop` instead of a single-shot smoke. A smoke label that
sits for multiple iterations without an opus+ pickup means heavy-class
capacity is short on that host — surface it in the feedback channel
([`FLEET.md § Fleet feedback channel`](FLEET.md)).

---

## Satellite host profile

`fleet-up --satellite` runs a *subset* of the fleet on a host: only the
work no other host can do, while its architect panes stay up as the
operator's interactive sessions. The canonical satellite is the
native-Windows ship-platform machine, which clears
`fleet:needs-windows-smoke`, takes tasks pinned `**Host:** windows`
([`TASK-FILING.md`](TASK-FILING.md)) and GL-host work
(`fleet:needs-gl-host` with no finer OS pin — the Metal fleet refuses it,
so a GL satellite is its only taker), and leaves merging, reviewing, and
the unpinned queue to the Linux/macOS fleet. The flag sets two dispatcher
knobs for that launch; the same knobs in `~/.fleet/fleet-up.conf` make
the profile permanent (`scripts/fleet/fleet-up.conf.sample` § "Host
profile"):

| Knob | Effect |
|---|---|
| `FLEET_DISPATCH_ROLES="smoke-worker worker platform-catchup"` | the exact set of roles the dispatcher serves; replaces the default list and the `FLEET_SMOKE_WORKER` / `FLEET_EPIC_STEWARD` / `FLEET_DESIGN_ANSWERER` knobs. The only way to switch a lane off — a zero cap means *uncapped*. |
| `FLEET_WORKER_HOST_PINNED_ONLY=1` | the worker lane elects only items pinned to this host (`needs_host`, inherited by feedback PRs; `fleet:needs-macos-host` on mac; `fleet:needs-gl-host` / `needs_gl_host` with no OS pin on linux or windows); conflicts and plans are never elected; with nothing pinned it stands down rather than launching an unassigned worker. |
| `FLEET_CATCHUP_ON_BOOT=1` | in live mode, arm one opus-class `platform-catchup` dispatch when any mapped repo's marker is absent, unreadable, or behind its fetched `origin/master`, or when the marker of a repo that builds on the engine records an engine commit other than the engine's `origin/master`. An explicit 0 from the environment or conf keeps the batch manual and wins over `--satellite`; a full-profile host can opt in with 1. |

The boot predicate reads only local markers and Git refs; it makes no GitHub
request. It writes one trigger for the whole repo map, and only when the
owner-installed `role-platform-catchup.md` exists. Dry-run and review-only
never arm it. The role runs the skill once per mapped repo, whose existing
marker/backlog short-circuit decides whether that repo needs a cohort run.

On a Windows satellite, feedback pickup follows the same host pins as task
pickup. While a PR carries `fleet:needs-gl-host`, its explicit single-host
`**Host:**` field pins the residual and takes precedence over an inherited
backing-issue pin. Removing that label disables the PR-body pin gate, while
backing-issue pin behavior stays the same. Without an explicit PR field, the
PR inherits a consistent pin from linked issues. Conflicting linked-issue
pins remain ungated for human review. `fleet:needs-macos-host` still pins the
PR residual to macOS. A generic `fleet:needs-gl-host` PR is Windows eligible.
An explicit Linux pin keeps it on Linux.
`fleet:needs-fix` is actionable
feedback even when `fleet:wip` is present, while a plain WIP PR is not elected.
`fleet:design-unblocked` is the explicit resume signal allowed through WIP;
reconcile R7 re-arms that label for stale stranded WIP after its ownership
checks. Smoke labels record build/run debt and do not make a PR actionable
feedback or parity work. A Linux-only proof stays
with Linux and does not discharge Windows smoke debt or a Windows parity
comparison. Those remain separate host results.

`fleet-up` writes the profile to `~/.fleet/state/host-profile` (`full` or
`satellite`; `fleet-down` removes it), which the architect panes read at
startup ([`architect-protocol.md`](architect-protocol.md) § "Startup
actions"): on a satellite they plan engine and game work as usual, file
everything that does not need this OS as ordinary tasks for the primary
fleet, pin `**Host:**` only when it does, and never claim unpinned queue
work — the pane is where the human iterates on creations, scenes, and
MIDI. The served set and the pinned-only flag print on every `config:`
line of the dispatcher log. A satellite still runs the scout, so its state
cache and the boot-triggered `platform-catchup` batch work as on any host;
make it a poll `follower` in `~/.config/irreden/host.toml` when a primary
fleet already polls for the account ([`FLEET-CACHE.md`](FLEET-CACHE.md)
§ "Centralized cross-device polling").
