# scripts/fleet/

Launcher and per-machine installer for the Irreden Engine parallel-agent
fleet workflow.

## Files

- **`fleet-up`** — brings the tmux fleet online. Idempotent.
  Creates any missing worktrees (the shared `pool-1`…`pool-9` pool
  worktrees plus the named architect worktrees), resets each to a
  fresh branch off
  `origin/master`, and builds a `fleet` tmux session with a fleet
  window (pool panes 1–6 + the architect panes) and an ops window
  (queue-manager scratch, pool panes 7–9, witness, terminal). The
  architect panes auto-launch `claude`; pool panes sit at bash and
  `fleet-dispatcher` routes transient roles (worker, reviewers,
  merger, smoke-worker, epic-steward, design-answerer, feedback-review,
  platform-catchup, triage) into whichever pool pane is
  idle. Per-role `FLEET_CONCURRENCY_<ROLE>` caps reserve each role's
  share of the pool: elastic by default (every launch leaves a free pane
  for each other pending under-cap role, so a role at cap can still take
  the panes none of them needs), hard ceilings under
  `FLEET_CAP_MODE=strict`; the fable cap is hard either way. The
  worker, reviewer, and smoke lanes are target-bound: the dispatcher
  pre-claims one item per launch and hands it in as
  `FLEET_DISPATCH_TARGET`, so a pane never launches with nothing to
  claim (`docs/agents/FLEET.md` § "Who takes the claim"). Default mode is `dry-run` (startup + stand-by);
  `fleet-up live` skips dry-run, goes straight to the normal loop, and
  auto-attaches the tmux session. `fleet-up review-only` runs the
  loop but tells worker / queue-manager roles to skip new task
  pickup and new issue ingestion — reviewers, mergers, smoke
  validators, semantic-conflict resolvers, feedback handlers, and
  in-flight molecule continuation all still run, so it's the right
  mode for closing out open PRs without expanding the queue (e.g.
  conserving credits before a session boundary). Pass `--no-attach`
  to opt out of the attach (CI / headless runs).
- **`fleet-down`** — graceful shutdown of the fleet. Sends Ctrl-C +
  "exit" to each pane, waits a short grace period, then kills the
  tmux session and clears stale fleet-claim locks. `--force` skips
  the graceful step; `--keep-claims` preserves `~/.fleet/claims`.
- **`solo-architect`** — the inverse of `fleet-up`: launches a single
  architect interactively (`solo-architect` for the engine
  `/role-opus-architect`, `solo-architect game` for
  `/role-game-architect`, `solo-architect engine --campaign <slug>` for a
  persistent `/role-campaign <slug>` session per
  `docs/agents/campaign-protocol.md`; under the fleet the same pane comes
  from `FLEET_CAMPAIGNS="<slug>"` in `~/.fleet/fleet-up.conf`) WITHOUT
  spawning any workers, reviewers,
  merger, or scout daemon. Same model / effort / worktree / persisted-
  session resume as the fleet's architect pane, so you get the full
  design-partner + sub-agent-direction role as a one-off conversation.
  Primes the scout cache with one `fleet-state-scout --once` tick (skip
  with `--no-scout`) and appends a solo-mode prompt so the role doesn't
  exit on a stale/missing cache. `--fresh` starts a new conversation;
  `--dry-run` does startup + stand-by only. Tasks it files just wait in
  the queue until you bring the fleet up.
- **`install.sh`** — one-time setup per machine. Symlinks every
  `scripts/fleet/fleet-*` script into `~/bin/` and symlinks each
  `.claude/commands/role-*.md` into `~/.claude/commands/`. Picks up
  the game-architect role from `creations/game/` if that repo is
  cloned. Installs shell completions; for zsh, **idempotently appends**
  a marked two-line block to `~/.zshrc` that sources
  `~/.zsh/completions/irreden-fleet.zsh` (skip duplicate if the marker
  is already there). Use **`--no-zshrc`** or **`IRREDEN_INSTALL_SKIP_ZSHRC=1`**
  to only symlink completions without editing `~/.zshrc` (e.g. CI).
  Run **`install.sh --help`** for options. Warns (but does not edit PATH) if `~/bin` is
  not on your PATH. **Ubuntu / WSL:** same script; bash completion uses
  `~/.local/share/bash-completion/completions/` (needs the
  `bash-completion` package and the usual `~/.bashrc` hook). The
  `~/.zshrc` snippet is added only when you already use zsh (or macOS);
  pure-bash setups are not given a new `~/.zshrc`.
  Idempotent — re-run after every `git pull` that
  touches fleet tooling.
- **`fleet-run --targets`** (also the `fleet-run-targets` script in this
  directory) — lists names you can pass to `fleet-run`: built executables
  under `creations/` and `test/` by default, or `--plan` for CMake
  demo/test target names from `cmake --build --target help`. Use
  `fleet-run --targets --plain` for one name per line (e.g. pipe to `fzf`).
- **`fleet-debug`** — builds a target through `fleet-build`, finds the
  resulting executable under `build/`, changes to its runtime directory,
  and launches it under `lldb` or `gdb`. Use `--batch` for non-interactive
  crash triage that runs once and prints all thread backtraces.
- **`fleet-jobs`** — pane-scoped durable jobs for work that outlives the
  tool window: `start build|fleet-tests|render-verify|light-verify|gui-verify`,
  then `status`,
  `wait` (streams the log, exits with the child's code), `kill`, `list`.
  A new-session supervisor owns the child, so the job survives the
  invoking tool call or Codex session; state lives under
  `~/.fleet/state/jobs/<pane>/`. Profiles are fixed — there is no
  arbitrary-command form. `fleet-build --detach` enters the build profile.
  Contract: `docs/agents/FLEET-RUNTIME.md` § "Long-running jobs".
- **`fleet-scratch`** — a pane's own cleanup, bounded by its assignment
  (`FLEET_ASSIGNED_WORKTREE`): `dir [<name>]` creates and prints
  `/tmp/fleet-<pane>[/<name>]`; `rm <path>...` deletes only inside that
  scratch root or, in the pane's worktrees, `build*/`, git-ignored and
  `__pycache__` paths holding no tracked file (all arguments checked before
  any is deleted); `reap <pid>` stops one process the caller owns whose
  working directory is in those roots. `fleet-scratch --help` for the rules.
- **`fleet-luajit`** — runs a Lua file under LuaJIT on a host with no
  `luajit` on PATH: it execs the PATH one when there is one, else the newest
  `build*/_deps/luajit_src-src/src/luajit` of the checkout it runs in, else
  exits 2 naming both places.
- **`fleet-health`** — read-only report on whether the fleet is spending
  its panes on work. Per role: dispatches launched vs productive vs no-op
  (with durations and the claude/codex split), who armed each trigger
  (scout, tier-0 `fleet-rebase`, periodic worker re-arm), the merger
  ladder's tier-0 → LLM hand-offs, provider readiness plus the open PRs
  still missing a `fleet:author-*` stamp, standing alerts, and the
  performance-capture lane's durable wait status, iterations in flight, any
  live dispatch whose quiet-window session parker has ended, and
  any worktree outside the pool layout. Window defaults to the current dispatcher boot
  (`--since 24h`, `7d`, or an ISO timestamp to widen); `--json` for
  scripting; exit 1 when it has a WARN line.
- **`fleet-worktree-sweep`** — lists every worktree of the engine and nested
  game clones that is not the main checkout, not under `.claude/worktrees/`, and
  not `fleet-rebase`'s scratch: path, HEAD, dirty-file count, whether HEAD is on
  an `origin/` ref, size. `--prune` removes the clean on-origin ones and
  salvages any other HEAD to `salvage/<path-slug>` first; `--dirty-too` extends
  it to dirty ones. Leaks are pruned deepest first and a leak that contains a
  kept one is kept, so a game worktree nested in an engine leak is never
  deleted through its parent. A clone whose worktrees cannot be listed exits 3,
  never clean. `fleet-health` runs the listing and warns on a non-empty or
  failed one.
- **`fleet-clean`** — reports regenerable disk in a fleet clone, and with
  `--apply` deletes it: build dirs (`build/`, `build-*/`, `cmake-build-*/`)
  untouched for `--days` (default 14) in pool worktrees, at the engine root,
  and in worktrees outside the pool layout; dirs under `.claude/worktrees/`
  that `git worktree list` does not know; registered worktrees under a temp
  dir; old `*.prof` / `save_files/` output; and `tmp_pack_*` git garbage. A
  worktree outside the pool layout is listed as a `leak` with its size, and
  its tree is left to `fleet-worktree-sweep --prune`. `--wipe-builds` also
  clears every idle pool's and leak's builds. Agent scratch outside the clones
  is covered too. Under `~/.fleet`, a build dir untouched for `--days` goes as
  `scratch-build` when it sits in a throwaway clone that ignores it and tracks
  nothing in it, or in a retired-worktree husk and holds a `CMakeCache.txt`
  (the clone or husk itself stays), and a `platform-catchup/logs/<host>/` run
  dir or loose log goes as `old-log`. `--temp-scratch <dir>` (repeatable) opts
  a temp dir in: each top-level entry untouched for `--days` goes whole as
  `temp-scratch`, unless it holds a registered worktree, a checkout that is
  dirty or has a commit on no remote-tracking ref, a linked checkout or bare
  repository, a socket or pipe, or a `locks/` dir, or is a busy pane's
  `fleet-<pane>` scratch; an entry that stays still gives up its stale build
  dirs. For `scratch-build` and `temp-scratch`, age is the later of
  modification and change time, so a tree unpacked or copied with its old
  timestamps is as old as its arrival. The temp dir is never guessed, because
  the calling shell's `/tmp` need not be the agents' (MSYS2 and Git Bash
  disagree on one host): name the dir the fleet's shell calls `/tmp`. Never
  touches a busy, dirty or locked worktree, a build dir git does not ignore,
  or a tracked file, and re-runs each item's checks immediately before its
  `--apply` deletion. It writes
  nothing while finding items and deletes whole directories first, so it runs
  on a full disk; `fleet-clean --help` lists every rule. The main clone's
  `build/` and `build-launcher/` stay at any age. `--temp-only` limits a run to
  the named temp dirs and keeps whatever appeared in them during a dispatch that
  runs or can still be resumed; the dispatcher runs it hourly where `FLEET_AUTO_CLEAN=1`.
- **`fleet_host_disk.py`** — free space on the clones' and the temp dir's
  volumes against `FLEET_DISK_MIN_GIB`, for `fleet-health`,
  `fleet-gate-status` and the dispatcher, which launches nothing under it.
- **`fleet_dispatch_scratch.py`** — the inventory of the temp dir taken before
  each launch, and from it the entries that appeared during that dispatch or a
  resume of it. Its docstring is the contract. `fleet_start_resumed.sh` starts
  the agent of a resumed Claude session and dates the resume there.
- **`fleet-edit`** — exact string replacement CLI (Python3). Takes a
  target file, an old-text file, and a new-text file; replaces exactly
  one occurrence (or all with `--replace-all`). Use for tasks that need
  to modify documentation or configuration files where the built-in
  `Edit` tool is unavailable.
- **`fleet-help`** — prints an index of all `fleet-*` tools (build, run,
  tmux fleet, claims, …) and how to install them; `fleet-help <cmd>`
  forwards to `--help` when the tool supports it (or a short summary).
- **`completions/fleet-run.bash`** — bash tab completion for `fleet-run`
  and `ir-run` (built exe names when the word does not start with `-`),
  `fleet-build` and `ir-build` (CMake demo names after `--target`), plus
  `fleet-debug`. `install.sh` symlinks it into
  `${XDG_DATA_HOME:-~/.local/share}/bash-completion/completions/`
  for bash-completion / Homebrew `bash-completion@2`.
- **`completions/irreden-fleet.zsh`** — zsh entry: ensures `compinit` (if
  needed), runs `bashcompinit`, then sources `fleet-run.bash`. **macOS
  default shell is zsh**; the bash-completion directory is not used.
  `install.sh` symlinks this and `fleet-run.bash` into `~/.zsh/completions/`
  and may append a marked `source` line to `~/.zshrc` when zsh is likely in
  use (see `install.sh`); safe to re-run.

All files are portable across Linux (WSL/Ubuntu) and macOS. None
requires sudo.

## Quick start

```bash
cd ~/src/IrredenEngine
scripts/fleet/install.sh
# (follow the PATH warning if ~/bin isn't on PATH yet)
fleet-up dry-run                # dry run — confirms panes spawn cleanly
# ...inspect, then promote each pane manually, or:
fleet-down                      # shut down before going live
fleet-up live                   # full loop, auto-attaches
# Ctrl-a d to detach without killing the fleet.
fleet-down                      # graceful shutdown when done for the day.
```

## Updating the fleet across machines

Because `install.sh` uses symlinks, editing `scripts/fleet/fleet-up`
in the repo and committing it is enough — every machine that has run
`install.sh` sees the new version on its next `git pull`. Same story
for the role slash commands under `.claude/commands/role-*.md`.

The only time you need to re-run `install.sh` is when a new file is
added (or a file is deleted) — `git pull` alone doesn't create new
symlinks or prune stale ones.

## Full docs

See [`docs/AGENT_FLEET_SETUP.md`](../../docs/AGENT_FLEET_SETUP.md) for
the complete setup guide: worktree layout, role-to-model split,
`~/.tmux.conf` template, daily ritual, dry-run walkthrough, permission
allowlists, and troubleshooting.
