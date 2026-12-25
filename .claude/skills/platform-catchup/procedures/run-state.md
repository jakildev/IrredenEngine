# platform-catchup: run state, coverage and bounded batches

The record a catch-up keeps so it finishes across several commands, several
sessions, and whichever session runs it. `SKILL.md` steps 2, 4, 6, 8 and
Recovery point here.

`fleet-catchup-state` is the only reader and writer of the record. Never
write, edit or parse a state file by hand. This file is the command's
contract; `fleet-catchup-state --help` lists the arguments.

## What one run covers

A run verifies **one master commit**: the `origin/master` that step 4
fetched, recorded as `master`. Every path the run writes is keyed on it.

A run of a repo that builds on the engine verifies a **pair**: that repo's
commit and the engine commit it was built on, recorded as `engine`. A
finished run answers only for its own pair, so an unmoved repo commit is
verified again once the engine has moved.

- A merged PR is **covered** when that commit contains its merge commit and
  its diff touches no held path. One green cohort repays every covered PR;
  no PR gets a run of its own. From a checkout of the repo:

  ```bash
  fleet-catchup-state covered --state <state> <mergeCommit.oid>
  ```

  Exit 0 is contained and 1 is not. Exit 2 means git or the record could not
  answer, for example an unfetched commit. Every nonzero exit keeps the label.
- A PR merged after `master` is not covered. It keeps its label for the
  next run.
- The walk-back of step 8d is the only place an older commit is built.

## Run state

- State: `~/.fleet/platform-catchup/runs/<repo-basename>-<host-tag>-<run-id>.json`
- Logs: `~/.fleet/platform-catchup/logs/<host-tag>/<run-id>/`

`<run-id>` is `<sha12>`, the first 12 characters of `master`. For a run with
an engine commit it is `<sha12>-<engine12>`, ending in the first 12
characters of `engine`. A log outside that directory belongs to another run
and is never read as a result.

```json
{
  "master": "<full oid>",
  "engine": "<full oid>",
  "phase": "build" | "run" | "sweep" | "done" | "abandoned",
  "owner": "<pane or session name>",
  "updated_at": "<ISO8601>",
  "batches": 0,
  "results": {
    "<target>": {"build": "ok", "run": "pass", "parity": "green"}
  },
  "remaining": ["<target>", "parity:<target>"]
}
```

- `results` values: `build` is `ok` or `failed`. `run` is `pass`, `crash`,
  `hang`, `no-shots` or `no-verdict`. `parity` is `green`, `red`,
  `no-verdict` or `skipped`. A key is absent until that leg has a result.
- `remaining` is the ordered work list: every step 6 target, then one
  `parity:<target>` item per step 6b demo.
- `engine` is present only on a run started with `--engine`.
- `updated_at` carries a UTC offset. An unknown key or value makes the whole
  record invalid.

Every write replaces the file whole, under one lock per run directory, so a
reader never sees part of a record and no writer undoes another's change.

| Call | Effect |
|---|---|
| `start` | selects or creates the run and takes its lease (next section) |
| `record --state <state> --owner <name> <target> <leg> <result>` | stores the result and removes its item in one write |
| `batch-end --state <state> --owner <name>` | adds one to `batches`, sets `phase` to `run`, or to `sweep` when nothing remains, and prints `remaining=<n>` |
| `done --state <state> --owner <name>` | sets `phase: "done"`; refused while an item remains |
| `show --state <state>` | prints the record |
| `show --repo <repo-basename> --host-tag <host-tag>` | prints one line per unfinished run, nothing when there is none |

Exit 0 is success. Exit 1 is a refusal: another owner holds the run, the run
is finished, or the item is not in `remaining`. Exit 2 is bad input or a
record that cannot be trusted.

- Record an item as soon as it is classified. A batch that dies then loses
  the item in flight and nothing else.
- `build: ok` removes nothing. `build: failed` removes the target's run and
  parity items, and is final for the run: record build results only after a
  build that finished, never from one that was killed. A build result is
  accepted for a target with no run item.
- On a host with no display, record `run: no-verdict` for each run item, then
  call `done`.
- A host that does not batch calls `batch-end` once, after its run pass.

## Start or resume

After step 4's fetch, before any build:

```bash
fleet-catchup-state start --repo <repo-basename> --host-tag <host-tag> \
  --master <fetched oid> --owner <pane or session name> \
  --item <target> ... --item parity:<target> ...
```

For a repo that builds on the engine, add `--engine <oid>`: the commit of the
engine tree the build uses.

It prints `result=`, `master=` and `state=`, and `engine=` for a run that has
one. Verify **that** `master`, which may be older than the fetched one, and
pass `state` to every later call.

| `result` | Meaning |
|---|---|
| `created` | a new run at the fetched commit, `phase: "build"`, with the `--item` list as `remaining` |
| `resumed` | your own unfinished run |
| `took-over` | an unfinished run whose owner went quiet; you own it now |
| `done` | the fetched commit is already verified, on the given engine commit when there is one; the record is unchanged and its results decide the sweep |

- **An unfinished run at an older commit wins.** `git checkout --detach
  <master>`, rebuild (step 5 is incremental), and continue its `remaining`.
  Master moves several times a day, so restarting at each new commit would
  never finish. One not updated for more than 72 hours is marked `abandoned`
  and a new run starts. A run at the fetched commit resumes at any age.
- **A run on another engine commit is never resumed.** Once the lease allows
  it, `start` marks an unfinished run whose `engine` differs from `--engine`
  `abandoned` and creates the run at the requested pair. A run with no
  `engine` and a request with one differ in the same way. The build under
  such a repo is the engine tree the session has checked out, so results
  from two engine trees never share a record.
- **The lease is 15 minutes.** `start` on a run another owner updated under
  15 minutes ago exits 1 and names that owner. Stop and report: two catch-ups
  on one host only queue on the `gpu` lock and repeat each other's work.
- **Renew it while you wait.** Every write renews the lease, but an aggregate
  build or a queued batch writes nothing for longer than that. Repeat `start`
  with the run's own `master`, and its own `--engine` when it has one, at
  least every 10 minutes until it returns. If the renewal exits 1, another
  owner has the run: launch nothing more.
- **Exit 2 names each file it cannot trust:** a malformed record, one dated in
  the future, or two unfinished runs of any age. Read them, then move the bad
  file, or the one of the two to drop, out of `runs/` and start again. Until
  then no run of that repo starts on this host.

A resumed batch asserts `git rev-parse HEAD` equals `master` before it
launches anything.

## Bounded batches (`windows-x86_64`)

A Bash call started with `run_in_background` is **killed** at its `timeout`:
600000 ms by default, 7200000 ms at most. It is not detached, so there is no
job left to wait on, and a kill while a demo is inside the driver leaves a
live GL context (Native Windows delta). The run phase is therefore a series
of batches. Each batch is one background Bash call with `timeout: 7200000`
and its own `gpu` hold:

```bash
IR_QUEUE_TIMEOUT=1800 ir-acquire gpu -- bash <run-phase.sh> <state> <owner>
```

`<run-phase.sh>` exports `IR_RUN_GL_EXCLUSIVE=0`, records its own start
time, and takes the items `show` lists in `remaining` in order. Per item it
runs the step 6 or step 6b command, classifies the result, applies the retry
rules, and calls `record`. It stops when `record` exits nonzero.

**It starts an item only if the item's worst case still fits.** With up to
1800 s spent queueing, the script has 4800 s of its own, which leaves 600 s
under the limit. Before each item:

| Item | Worst case |
|---|---|
| smoke target | 360 s: the 30 s run, one 300 s `ALIVE-TIMEOUT` retry, one `HOST-CLOSED` re-run |
| exit-code target (`IRRepositionStress`, `IRRunVerdict`) | 240 s: the 120 s run and one `HOST-CLOSED` re-run |
| `parity:<target>` | 270 s for each capture pass the demo's manifest declares: the 60 s pass, its kill-grace stages and backstop, and one `HOST-CLOSED` re-run |

When elapsed time plus that figure passes 4800 s, the script starts nothing
more, prints `BATCH-END remaining=<n>` and exits 0. The lock is released
with it.

After each batch, call `batch-end` and launch the next batch while it prints a
nonzero `remaining`. A batch that ends `LOCK-FAILED` started nothing; launch
it again without `batch-end`. A batch the harness killed anyway ends the same
way, with `batch-end`. Never start a second batch while one is running.

The aggregate build (step 5) is also launched with `timeout: 7200000`. A
build killed at the limit is launched again and continues where it stopped;
no demo is running, so that kill is safe.

## One record per host, whoever runs it

The marker, the run state and the PR labels are the whole record. A fleet
pane running this skill and a session outside the fleet on the same host
keep the same one:

- Read the marker and call `start` before building anything, and write the
  marker when you stop.
- A session that verifies targets by another route calls `start` first,
  verifies at the commit it prints, and records by step 6's pass criteria.
  The next catch-up then resumes from those results. A session that cannot
  verify at that commit records nothing.
- Only step 8 moves `fleet:needs-<host>-smoke` to `fleet:verified-<host>` on
  merged PRs, and only for covered ones. A smoke of one open PR's head moves
  that PR's label alone and never touches the marker or a run state.
- Other hosts read nothing but the labels.
