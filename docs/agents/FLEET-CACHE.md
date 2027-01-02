# Fleet state cache

`fleet-state-scout` (started by `fleet-up`) polls GitHub and git on a
60-second tick into `~/.fleet/state/`. Every role reads this cache instead
of running its own `gh` / `git` list queries.

## Layout

| Path | Producer | Reader | Purpose |
|---|---|---|---|
| `state.json` | scout | every role | open PRs (labels, reviews, mergeable), needs-plan / approved issues, open `fleet:queued` rows; compact JSON, under 256 KB (below); per-section field sets and caps in "`state.json` sections" |
| `projections/<role>.json` | scout | the named role | pre-filtered per-role slice, ~5 KB; prefer it over `state.json` |
| `prs/<repo>/<N>.json` | scout | `fleet-pr view`; `fleet-pr comments` on `gh` failure | full PR detail, with what an outside account wrote withheld ([`fleet-tooling-contracts.md` § Text from outside accounts](../design/fleet-tooling-contracts.md#text-from-outside-accounts)); refreshed when the list's `updatedAt` advances or the file predates the screen |
| `diffs/<repo>/<N>-<sha>.diff` | scout | `fleet-pr diff` | raw diff keyed by head SHA; old SHAs GC'd |
| `issues/<repo>/<N>.json` | scout | `fleet-issue view` on `gh` failure | screened threads for open tasks, plan review, needs-plan, approved, epic and untriaged issues, including shared decline waits |
| `repos.json` | `fleet-up` | reviewer / merger | `{"engine": "jakildev/IrredenEngine", "game": "jakildev/irreden"}` |
| `triggers/<role>` | scout | `fleet-babysit` | touched when the role's projection changed |
| `seen-hashes/<role>` | scout | scout, `fleet-debug triggers` | last-projection fingerprint: a bare 16-hex hash, or `{"fmt":2,"kinds":{…}}` for `PER_KIND_TRIGGER_ROLES` (`worker`); an unparseable file reads as all-new and fires once |

`<repo>` keys: `engine`, `game`.

## Freshness

`state.json` and every projection carry `generated_at`. Older than ~5
minutes, or missing → print `scout cache stale or missing — run fleet-up`
and exit; no direct `gh` / `git` fallback (that re-introduces the
rate-limit burst the cache prevents); `fleet-babysit` relaunches on
cadence and the human restarts the scout with `fleet-up`. Staleness is
judged by `generated_at`, never mtime
([`FLEET-RUNTIME.md`](FLEET-RUNTIME.md) § Startup).

### Size invariant: `state.json` under 256 KB

Every role reads `state.json` with the Read tool, which hard-errors above
256 KB. The scout emits it compact (`separators=(",", ":")`,
`sort_keys=True`; the human-read caches keep `indent=2`; reflate with
`jq .`) and keeps a review body only on the latest review per PR, capped at
`REVIEW_BODY_HEAD` + `REVIEW_BODY_TAIL` (the tail is sized so the opus
reviewer's `Opus recheck required` phrase test still fires — re-measure
before lowering). Any change to a `prs[]` record's shape bumps
`PR_RECORD_SCHEMA` in `fleet-state-scout`, or the 304 path keeps serving
the on-disk shape until an unrelated list change flips the ETag. The
scout warns at 7/8 of the cap and writes
`${FLEET_ALERTS_DIR:-~/.fleet/alerts}/state-scout-state-size` while the
condition holds; check it after adding a field.

### `state.json` sections

Under `repos.<engine|game>`, every section `emit_state` writes, with its
field set and cap. Re-check this table against the size alert whenever a
section grows a field — that is the omission this table exists to close.
A `needs_plan` record carries `closing_pr` (`repo#number`) while an open,
unparked PR explicitly closes it in either repository. That link, an open
predecessor or a human gate removes `plannable_since`. The wait starts at
the first eligible tick’s `generated_at`.

| Section | Fields | Cap |
|---|---|---|
| `prs` | `number, title, headRefName, headRefOid, baseRefName, author, labels, mergeable, checks, isDraft, isCrossRepository, reviews[], updatedAt, closes_issues, closes_cross_repo, refs_issues, stack_position, fleet_review_at, verdict_event_at, not_started, pending_fleet_review, schema` | open PRs whose head is in the repository itself (a fork's gets no record: [`fleet-tooling-contracts.md` § Pull requests from forks](../design/fleet-tooling-contracts.md#pull-requests-from-forks)), up to `OPEN_PR_FETCH_LIMIT` (200); `checks` = the head's `statusCheckRollup` reduced to `red` (a check failed) / `unread` (one has not concluded) / `green`, not counting a cancelled run that a later green run of the same check replaced; `reviews[]` keeps a body only on the latest review per PR; `closes_issues` = closing refs to the PR's own repo (bare ints), `closes_cross_repo` = `{repo, number}` for GitHub's `Closes owner/repo#N` naming the other fleet repo; `refs_issues` = own-repo `Refs #N` bare ints (non-closing link, read only by the feedback host pin); `stack_position` = the native stack position from the REST detector, or null; `fleet_review_at` = `submittedAt` of the newest current-head review when it is a fleet review (`fleet_review_replay.py`), else `""`; `verdict_event_at` = the newest labeled/unlabeled event on a verdict label (`""` for none), read only for a PR with a `fleet_review_at` a reviewer lane admits, else `null` (also on a failed read; never replay work); `not_started` = the failure-level annotation text when every failed check on a `red` head is a job GitHub refused to start (`failure`, no steps; `fleet_not_started.py`), key omitted otherwise or when a read failed; `pending_fleet_review` = `{dispatch, agent, host, head, edge, phase}` of the unpublished review an interrupted `fleet-review-verdict --submit` left on the current head, or of a budget park it left on any head, key omitted otherwise, read as the panes' login (GitHub shows a pending review only to its author). While it stands the PR is `verdict-replay` work and no other lane's |
| `needs_plan` | `number, title, labels, updatedAt, blocked, closing_pr?, plannable_since?` | `fleet:needs-plan` open issues, one REST page (100) |
| `plan_review` | `number, title, labels, updatedAt` | `fleet:plan-review` open issues, one REST page (100) |
| `human_approved` | `number, title, labels, updatedAt, blocked` | `human:approved` + `fleet:agent-approved` open issues, deduped; up to 300 each (600 combined) |
| `untriaged` | `number, title, labels, updatedAt, createdAt` | trusted-author engine issues carrying no `fleet:` / `human:` state label, oldest first, from up to 10 REST pages; outside or unreadable authors are absent |
| `closed_fleet_queued` | `number` | closed `fleet:queued` issues, newest 100 |
| `recent_merged_prs` | `number, title, headRefName, baseRefName, mergedAt` | newest 30 merges by `mergedAt` (any PR number), from up to 3 newest-updated closed pages; a cap hit writes `${FLEET_ALERTS_DIR:-~/.fleet/alerts}/state-scout-recent-merged-<owner>-<repo>` while it holds |
| `merged_refs` | `issue, pr, mergedAt`, and `baseRefName` when it is not `master` | one row per (open issue, merged PR whose body says `Refs` and not `Closes`), newest merge first, 64 rows per repo across all issues; no `fleet:epic` issue. Built from the `recent_merged_prs` pages and the `epic_backrefs` scan, and carried forward until a complete scan shows the issue closed; either read failing leaves the section as it was. Past the cap the oldest rows go and `${FLEET_ALERTS_DIR:-~/.fleet/alerts}/state-scout-merged-refs-<owner>-<repo>` is written while it holds |
| `epics` | `number, title, labels, updatedAt, checklist, managed, pending_proposal?` | `pending_proposal` is the proposal comment ID from the newest fleet-owned ledger, ignored for distribution on a degraded epic list. Open `fleet:epic` issues, one REST page (100); `checklist[]` = `number, checked, partial_prs, closed`, where `partial_prs` lists the PRs named by `<!-- fleet-partial-pr:N -->` markers on that child's row |
| `epic_backrefs` | `number, title, epics, approved` | open issues (any labels) whose body declares epic membership (`fleet_epic_membership.py`), from up to 10 REST pages (1000 issues + PRs); a cap hit writes `${FLEET_ALERTS_DIR:-~/.fleet/alerts}/state-scout-epic-backrefs-<owner>-<repo>` while it holds |
| `tasks.open` / `tasks.in_progress` | `status, title, summary, id, model, effort, labels, owner, area, blocked_by, blocked, has_open_blocker, needs_gl_host, needs_host, backend_symmetric, issue, updatedAt` | open `fleet:queued` issues minus `fleet:needs-human`/`fleet:plan-review`/`fleet:gated`, up to 200 (2 REST pages) |
| `tasks.done` | `id` | one record per `closed_fleet_queued` entry — same 100-item cap, not an independent population |
| `tasks.plan_gated` | bare issue numbers, not issue-shaped records | same pre-filter population as `tasks.open`/`tasks.in_progress` |

## Per-item drill-ins

| Wrapper | Policy | Replaces |
|---|---|---|
| `fleet-pr view <N> [--repo engine\|game]` | snapshot (stamp on stderr; a miss is read live and screened) | `gh pr view <N> --comments` |
| `fleet-pr diff <N> [--repo engine\|game]` | snapshot | `gh pr diff <N>` |
| `fleet-pr comments <N> [--repo engine\|game]` | live-first | `gh pr view --json comments,reviews` + the review-comments API |
| `fleet-pr fork-of <N> [--repo engine\|game]` | live-only, no cache fallback (a failure exits non-zero with empty stdout) | the merger's per-PR `git merge-base --is-ancestor` loop + `gh api repos/<slug>/commits/<sha>/pulls` |
| `fleet-issue view <N> [--repo engine\|game]` | live-first | `gh issue view --json number,title,state,labels,body,comments` |
| `fleet-issue ledger <N> [--repo engine\|game]` | live-only, no cache fallback (a failure exits non-zero with empty stdout) | finding `## Steward ledger` in `gh issue view --json comments` |

Live-first exists because those callers were woken by the very item they
need (the verdict review that stamped a label, the `## Plan` comment),
which postdates the snapshot. On a `gh` failure they serve the cached
record with `serving cached snapshot from <_cached_at>; newer
comments/reviews may be missing` on stderr — one attempt, no retry loop. A
record without the current `_screened` stamp counts as no record.
The two scripts share no code; `test_fleet_cache_reader_freshness.sh` pins
the mirrored wording. Stays direct: all writes, `gh pr diff --name-only`,
`gh pr list --state merged`, and the issue timeline API.

## Per-role projections

| Role | Slice keys |
|---|---|
| worker | `tasks_open` (all classes, both repos), `needs_plan`, `feedback_prs`, `semantic_conflict_prs` |
| sonnet-reviewer | `candidate_prs` (review-skip filter applied; targets with a live `fleet:reviewing-*` claim excluded; `verdict_replay: true` marks an interrupted current-head fleet review, dispatched as `verdict-replay:<repo>:<N>`) |
| opus-reviewer | `flagged_prs` (`fleet:needs-opus-recheck`), `plan_review` (both repos; targets with a live `fleet:reviewing-*` claim excluded) |
| smoke-worker | `smoke_pending_prs` (engine + game, tagged with `repo`, engine first; host-agnostic — the dispatcher applies the host) |
| merger | `prs` (engine + game, approved or non-MERGEABLE, tagged with `repo`), `merger_candidates` (the PRs tier-0 can name as `merge:` targets, with `signal`), `merger_held` (`repo` + `number` of each PR that only a live claim or an interrupted review keeps from being one) |
| triage | `issues` (trusted-author engine issues with no state label, oldest first), `triggers` (the stable wake records); served only where `FLEET_TRIAGE=1` |

For the target-bound lanes the slice is the dispatcher's input
([`FLEET.md § Who takes the claim`](FLEET.md)); the epic steward and
target-less runs read it directly, falling back to `state.json` only
for cross-role data (a reviewer resolving an upstream PR by
`headRefName`). Review bodies over 2 KB are stored head + tail with
`…[truncated]…`; fetch the full body with `fleet-pr comments <N>`, not
`fleet-pr view`.

### Shadowed close-outs and resolved blockers

A task row carrying `shadow_merged_pr` means a **recently merged** PR's head
branch names that issue, so part of the work may already be on master under a
`Ref` reference (which merges without closing the issue, leaving the row queued
and owner-free). **Read that PR before you branch** — `fleet-pr view <number>` —
and scope your change to what it left. Shadow evidence alone remains advisory:
a `Ref` merge may be partial, so the task remains claimable.

When the same task also has a current worker decline marked
`--delivered-by <PR>` at its current `updatedAt`, it is a **shadowed
close-out**: terminal for dispatch and reported by `fleet-queue-list`,
`fleet-survey`, and `fleet-decisions`. The marker names the evidence PR and
holds for seven days. `fleet-claim reconcile --apply` (R13) closes it on the
host that recorded the decline, when the marker's PR is also the issue's branch
match. Reports are read-only and never infer completion from a merge alone.

`blocked` remains the ingest-owned label round-trip. `has_open_blocker` is the
scout's separate same-repo resolution fact, and worker election treats either
as blocked; an eligible `stackable_blocker_pr` still routes the row to the stack
tier. Cross-repo blockers are deliberately absent from `has_open_blocker` and
remain claim-time gated; a queued task lacking `fleet:blocked` can therefore be
elected and refused in that residual shape. A same-repo ref the REST read
answers with a definite 404 (usually a cross-repo ref written without its
`Repo#` qualifier) keeps the task blocked and adds `blocked_by_unresolvable`
(`#N[, #M]`) to the row; `fleet-claim reconcile` R11 flags it and `fleet-survey`
prints `blocked (unresolvable ref #N)`. Timeouts, 5xx, 401 and malformed bodies
stay fail-closed with no field.

### `inflight_pr` on a `tasks_open` row — the open-PR gate

`{number, headRefName, parked, repo}`: an open PR that is this task's own
implementation, by its `claude/<N>-…` or `codex/<N>-…` branch, a `Closes #N` in its body, or —
the only arm that crosses repos — a PR in the **other** fleet repo whose body
carries GitHub's `Closes owner/repo#N` naming this repo (`closes_cross_repo`).
`repo` is the key of the repo the PR lives in; a cross-repo tag means no
fresh worker on this repo can advance the work, so the dispatcher does not
elect the task and `fleet-claim claim` refuses it. A `claude/<N>-…` / `codex/<N>-…` branch or
a bare `Closes #N` in the other repo is that repo's #N and never tags here.

The branch match covers the fresh-merge window only: the scout reads the
already-cached `recent_merged_prs[]` (30 records per repo), so an older
shadowing merge leaves no tag. Absence of the field is not evidence that
nothing shipped.

### `merged_refs`: partial deliveries

A merged PR that says `Refs #N` leaves #N open, and this section is the record.
Three readers use it: the launch prompt of a `task`, `stack` or `plan` target
names the PRs and asks for a comparison before any other work;
`fleet-claim reconcile` R16 prints one line per row; and an open, unticked epic
child with a row its `partial_prs` does not name raises the steward's `partial`
trigger. It is advisory. It never gates pickup and is never closing evidence,
and a missing row may be an evicted one, so absence does not prove that nothing
was partly delivered.

## Repo slug discovery

`fleet-up` writes `repos.json` from each repo's `origin`. Roles needing
`--repo <slug>` read it instead of `gh repo view`; if it is missing, fall
back to live discovery.

## Centralized cross-device polling

Several hosts on one GitHub account share one poller. Per host in
`~/.config/irreden/host.toml`:

```toml
[fleet]
poll_role  = "leader"    # polls GitHub; serves ~/.fleet/state on the LAN
poll_port  = 8477
# follower: poll_role = "follower", poll_port = 8477, leader_host = "192.168.1.10"
```

Missing file or section ⇒ leader. The leader serves `state.json` + the
detail caches at `http://0.0.0.0:<poll_port>/state` (ETag =
`generated_at`); a follower does a conditional GET, writes its own
`~/.fleet/state/` preserving the leader's `generated_at` (re-deriving
only `clone_freshness` and `repos.<key>.path`), recomputes projections
and triggers, makes zero GitHub read calls while the leader is reachable,
and self-polls for a tick when it is not. Global mutations (`fleet-claim
cleanup --gh`, `fleet-pr-stamp --backfill`, `fleet-queue-ingest`,
`fleet-stalled-sweep`) run only on the authoritative poller; a follower runs `fleet-claim cleanup --gh --own-host`
over its own host's claim labels ([`fleet-claim-liveness.md`](fleet-claim-liveness.md)),
and `fleet-claim reconcile --apply` runs on every host.

## Degraded fetches

When a `gh` fetch fails, the scout keeps the previous snapshot's data for
that section, writes a fresh `generated_at`, and lists the section in a
top-level `"degraded": ["engine.prs", …]`. Treat listed sections as one
tick stale (rely on `fleet-claim`'s live duplicate-PR backstop for
pickup; flagged PRs surface next tick) and never read a degraded snapshot
as "no work". Ingest and `reconcile --apply` are suppressed during
degraded ticks.

A snapshot whose top-level `_screened` is not the scout's current
`fleet_trust.STATE_SCREEN` was read before the fleet checked who wrote its
text, so neither this arm nor the next one republishes a section of it: the
section is empty and listed in `degraded`. An unchanged (304) open-PR list is
fetched again instead of reused. A follower self-polls instead of taking such
a bundle.

A label-filtered list that answers `200 []` while the previous snapshot
held rows takes the same arm for one tick (GitHub's label-filtered
`/issues` list is eventually consistent; a one-tick `[]` over a populated
label set is a known shape of it, #3459): the section is held at
last-known-good, listed in `degraded`, and also in a top-level
`"held_empty": ["engine.epics", …]`. The same empty answer on the next
tick confirms it and is written through as a normal `[]`; a fresh
non-empty answer clears the hold. Every issue-list section and `tasks`
take it; `prs` does not (its open set is read through its own
change-detector and empties routinely on a merge). **Degrade, never silent-empty:** any fleet script that
fetches GitHub data warns on stderr and writes an explicit error marker
into what it emits — an all-empty artifact with a fresh timestamp is
indistinguishable from "no work anywhere".

## Main-clone freshness

The scout, `fleet-claim`, and ingest run from the main clone via `~/bin`
symlinks, so a `master` behind `origin/master` runs stale fleet code.
`fleet-up` and the dispatcher fast-forward it
(`fleet-clone-freshness.sh advance_main_clone`); the scout records
`clone_freshness: {head, origin_master_head, behind, fresh}`; `fleet-claim
claim` refuses while `fresh` is false (`assert_clone_fresh`;
`FLEET_SKIP_CLONE_FRESHNESS=1` opts out). A persistently false value means
the clone is off-master, dirty, or diverged. The `clone-freshness-<repo>` alert
names which in `reason=` and what to do in `remedy=`; follow that. For
`dirty`, `merge --ff-only` cannot work: ship or discard the changes and the
advance resumes by itself.

### Daemon source staleness

A fresh clone does not imply a fresh daemon. `fleet-dispatcher` is bash —
a function body is parsed once at exec — and `fleet-state-scout` binds its
modules once at import; `fleet-up` launches both under `nohup` and they
live for days, so a merged fix can sit inert on the running fleet with
nothing to indicate it. Both daemons self-reload at the tick boundary:
each hashes its own load-time source surface once per tick — the script
itself plus, for the dispatcher, its `source`d files and `$FLEET_CONF`;
for the scout, the import closure it bound at boot — and `exec`s
itself in place when that hash moves. `exec` keeps the pid, so pid files,
the dispatcher's singleton lock (adopted back from its own previous
image), and the tmux pane survive; daemon-lifetime counters (run window,
dispatch counts, cap-defer state) reset, because they describe the old
image.

The hash is the trigger, not the decision. Three gates stand between a
moved surface and the `exec`: a two-tick debounce (a torn read taken
mid-`git checkout` never re-execs a half-written file), a probe of the
**on-disk** image, and an oscillation cap. The probe runs that image's own
`--print-surface` in a fresh interpreter and gates on the files *it*
lists — the scout by importing its closure, the dispatcher by sourcing its
files and running `"$BASH" -n` over each (every listed file must exist,
`$FLEET_CONF` excepted). Membership belongs to the image doing the loading:
a merged change that adds a `source` line or an import adds a file the
running image never listed, and one that drops a module leaves a path the
running image can no longer read, so a gate over the running image's own
surface would exec into an image that dies on the first and wedge on the
second. The probe's aggregate is also the revision the reload compares
against.
`FLEET_RELOAD_MAX` (default 3) is the number of attempts **permitted**
per `FLEET_RELOAD_WINDOW_SECONDS` (default 900) — 3 allows three reloads
and refuses the fourth, 1 allows one, `0` disables self-reload entirely —
and a refused attempt still counts toward the window, so a surface that
keeps moving holds the cap shut until the window drains. A cap refusal is
reported once per distinct surface hash and re-arms when the surface
moves again; a *probe* refusal is reported once per distinct reason but
re-probed every `FLEET_RELOAD_REPROBE_TICKS` ticks (default 10), because
the file to repair is often one the running daemon cannot see — a file
the new image adds is outside the running image's surface, so fixing it
moves nothing that daemon hashes.

Only the load-time surface reloads. Sibling executables (`fleet-claim`,
`fleet-labels`, `fleet-rebase`) and `fleet_task_class.py` are spawned
fresh per call, so they already pick up merged fixes and are deliberately
in neither surface. The dispatcher's surface is the `DAEMON_SOURCE_SURFACE`
array — one entry per `source` line, ratcheted by `test_daemon_reload.sh`
— and every `fleet_*` import in the scout's closure is top level, ratcheted
by `test_scout_reload_unit.py`, since a lazy import joins the closure only
after boot. The scout does not fetch its own source — new code reaches its
disk only via the dispatcher's `advance_main_clone` or a human pull, so a
dispatcher-down fleet does not self-heal.

Worktree settings are refreshed as well. A session reads its worktree's
`.claude/settings.local.json` when it starts, and
`scripts/fleet/fleet_worktree_settings.py` generates that file. `fleet-up` runs
the generator at start. The dispatcher runs it again, right after its reload
check and before any dispatch, on the first tick after a boot and whenever the
generator's blob on `origin/master` changes, so a merged hook or allow rule
reaches each pane's next dispatch without a restart. A file whose bytes would
not change is left alone, and each rewritten worktree gets one
`worktree settings refreshed:` line in the dispatcher log. A person's allow,
deny and ask rules, hooks and environment entries carry over; a rule or hook the
fleet drops has to be named in `SUPERSEDED_ALLOWS` or `FLEET_HOOK_MARKERS`, or
the existing files keep it.

A save that arrives during a refresh is kept. The new file is exchanged with the
old one in one step, and a save found in the displaced file is merged into the
live one. Each written version carries a number, `FLEET_SETTINGS_VERSION` under
`env`, and the record `.settings.local.json.refresh` beside the live file holds,
for each of the latest numbers, what every content seen under it had in common. A
save is compared with that, so several saves made under one number all keep what
they added. One made under an older number puts the old hooks back until the next
refresh, which then merges its changes. Where a file cannot show whether its
editor removed an entry or never saw it, the entry stays, and where it cannot show
whether an entry was put back or was never seen to go, it comes back. Such a
removal has to be made once more, in the refreshed file, and so has changing a
value back. A save without a number removes nothing; one that is just `{}` clears a
person's entries.

Where a save replaces an `env` value that another save had set, the later one
stands, and both are kept in `.settings.local.json.conflict-<digest>` beside the
live file. The dispatcher logs one `worktree settings conflict:` line that names it.
Put the right value into the live file, then delete that one.

A refresh keeps the live file's mode, except that it never gives others a permission
that a file merged into it, now or in an earlier refresh, withheld. A live file that
gives them one, such as a file opened to others again, is closed to everyone but its
owner by the next refresh. The record, the conflict files and every temporary file can
hold the same `env` values, so only their owner can read them. On native Windows they
get the access rights of the folder instead.

A run that was interrupted, or that found either file open in another process, is
continued on the next tick from the record and the displaced file, so delete
neither by hand. A file that is saved on every attempt is also left for the next
tick, and so is one on a file system without that exchange. One run writes at a
time.

The refresh runs the merged blob, not the file on disk. It is withheld while the
main clone's copy differs from `origin/master` (an uncommitted edit, another
branch, a clone that is behind) or the ref cannot be read, and it is tried again
on every tick. After about three minutes (`FLEET_SETTINGS_ESCALATE_N` ticks) the
dispatcher logs the reason once and holds the alert
`~/.fleet/alerts/dispatch-worktree-settings` until a refresh succeeds. A
generator that fails is retried and reported the same way.

A dispatcher reload re-reads `$FLEET_CONF` the way a restart does: the
`exec` runs under the environment the daemon was **launched** with, not the
one the old image accumulated, and a knob `fleet-up` exported from its own
resolution yields to the conf unless `FLEET_ENV_OVERRIDES` — the list
`fleet-up` hands only to the dispatcher's launch — names it as its caller's
override. So an edited knob takes its new value, a deleted one
returns to its default, and a genuine `FLEET_CONCURRENCY_*=… fleet-up`
override survives; changing *that* override still needs a `fleet-up`
restart. The fable-class probe runs only in `fleet-up`
(`FLEET_MODEL_FABLE_PROBED`), so a reload re-reads a pin but never
re-probes. Each boot logs its resolved caps and models on a `config:` line
beside `started`; `fleet-dispatcher --print-config` prints the same line
from disk.

From the operator's shell, check what a daemon is actually running by
comparing its revision against the on-disk source:

```bash
fleet-dispatcher --print-surface     # per-file + aggregate hash, on-disk truth
fleet-state-scout --print-surface
grep 'started (pid=' ~/.fleet/logs/dispatcher.log | tail -1   # rev= of the running image
```

The dispatcher stamps `rev=` into every `started (pid=…)` line, so
consecutive `started` lines with the **same pid and different revs** are
the reload audit trail. The scout publishes the same aggregate as a
top-level `scout_source_rev` in `state.json`; if that differs from
`fleet-state-scout --print-surface`'s aggregate, the running scout has not
loaded what is on disk.
