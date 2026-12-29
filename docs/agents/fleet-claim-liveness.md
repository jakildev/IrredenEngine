# Claim liveness

The detail behind the liveness summary in [`FLEET.md` § Claims](FLEET.md#claims).

Liveness is heartbeat- and dispatch-derived, and it is judged only on the host
that owns the claim. Every sweep that removes a claim label asks one
predicate first (`scripts/fleet/fleet_claim_liveness.py`), before any orphan
or TTL rule: `cleanup --gh`'s PR-label, issue-claim, planning and steward
passes, the claim-time force-sweep, and `reconcile` R1. A live owner keeps its
label at any age. What vouches for an owner depends on the lane:

| Claim | Live while |
|---|---|
| `fleet:amending-*`, `fleet:claim-*` | a dispatch record in `~/.fleet/state/dispatch/` names the owner on this item, or the heartbeat arm below holds |
| `fleet:reviewing-*` | a `review`, `smoke`, `planreview` or `verdict-replay` record names the owner on this item |
| `fleet:resolving-*` | a `conflict` record names the owner on this item |
| `fleet:planning-*` | a `plan` record names the owner on this item |
| `fleet:stewarding-*` | the label names this umbrella and the tag of the pane's current dispatch, whose record shows an epic-steward or design-answerer (a label without a token: its stamp, `$CLAIMS_DIR/_steward-<ns>-<N>-<agent>.json`, names that dispatch) |

A record exists only while its pane is occupied, so a dead dispatch stops
vouching at once and the label ages out on its TTL.

The heartbeat arm: `~/.fleet/heartbeats/<agent>` is younger than the sweep's
own TTL and the claim's stamped dispatch id is the pane's current one (or
either id is absent, or the pane's reservation names the item). A heartbeat
never vouches alone, since every role refreshes it. The branch name is the
ownership check (a PR matching the issue keeps the claim as active work), never
the liveness check, so a pane on a detached HEAD is as live as its heartbeat.
Heartbeats refresh only when a role re-runs `fleet-heartbeat`, so a long
stretch of evidence work with no build step leans on the dispatch record.

| Knob | Default | What it bounds |
|---|---|---|
| `FLEET_CLAIM_STALE_SECS` | 1800 | PR-label TTL (review/amend/resolve), `reconcile` R1, and the heartbeat window those sweeps accept |
| `FLEET_CLAIM_STALE_SECS_ISSUES` | 7200 | issue-claim TTL and its heartbeat window |
| `FLEET_CLAIM_CROSSHOST_STALE_SECS` | 43200 | backstop for another host's PR, planning, steward or issue claim |
| `FLEET_CLAIM_SWEPT_COOLDOWN_SECS` | 1800 | dispatcher deferral after an age-only sweep |

The authoritative poller runs the full `cleanup --gh`; every follower runs
`cleanup --gh --own-host` on the same cadence, over labels naming its own
host, including planning and steward claims. Another host’s PR, planning,
steward and issue claims can remain for 12 h after a crash. Recover on that
host with `fleet-up` (a steward label ages out on the host's own sweep instead)
or remove a confirmed dead label manually. Local heartbeat, label, lock and abandon-pin
ages exclude measured sleep on this boot. Missing boot data means wall time.
Remote hosts cannot measure the owner's sleep and use wall time.

When the sweep removes an amending or resolving claim on age alone, not on
proof of death, it stamps `fleet:sweep-cooldown` on the PR, and the dispatcher
withholds that PR's `feedback` / `conflict` target until its `updatedAt` is
older than the cooldown, logging `deferring <target>: claim swept <age>s ago`
once. A won claim clears the label
([`fleet-labels-reference.md`](fleet-labels-reference.md) § `fleet:sweep-cooldown`).

GitHub removes a label by name only, and a removal can land after its client gave
up on it. So every steward claim posts a label of its own,
`fleet:stewarding-<host>-<agent>.<umbrella>-<token>`, and a late or replayed
removal can only hit the claim it was issued for. The token starts with the
claiming dispatch's tag and ends in the host's next claim number
(`~/.fleet/state/steward-claim-serial`), so no name repeats when the clock steps
back. `steward-release` takes only its own dispatch's labels, and `steward-claim`
is refused over a label of the pane's live dispatch. A leftover of an ended
dispatch goes with the pane's next claim or the sweep. Removing one deletes the repository
label: `gh label delete <label>`.

A review label keeps one name per agent, so on the owning host every step that
decides on it and then writes runs under that agent's lock,
`~/.fleet/state/review-locks/<agent>`: `review-claim` (a claim already held
included), `review-release` and both sweeps. A sweep leaves a held label for its
next pass; a claim or release waits `FLEET_REVIEW_LOCK_WAIT_SECS` (60), then
refuses and says to retry. The label's age counts from the newer of its last
label event and this host's marker, since claiming a label that is already on
adds no event. Two removals stay outside the lock: one that lands after its
client was killed or timed out, and one by another host, which waits out the
cross-host backstop.

## Why an amending claim's marker is the dispatch, not the heartbeat

The heartbeat is pane-scoped, so any later dispatch of any role in the pane
renews it: as the `fleet:amending-*` orphan marker it would keep a dead claim
live indefinitely, leaving the PR at once un-reapable and un-claimable. The
dispatcher's `preclaim` sentinel skips the heartbeat for the same reason in
reverse: the pane it launches into is idle and its heartbeat still belongs to
the previous iteration, so deferring to it would reap the dispatcher's own
fresh claim off a carried-over past-TTL label and admit a second feedback
worker ([`fleet-labels-reference.md § Claims`](fleet-labels-reference.md#claims-dynamic-script-owned)).
