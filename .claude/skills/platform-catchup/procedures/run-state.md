# platform-catchup: run state, coverage and bounded batches

The record a catch-up keeps so it finishes across several commands, several
sessions, and whichever session runs it. `SKILL.md` steps 2, 4, 6, 8 and
Recovery point here.

## What one run covers

A run verifies **one master commit**: the `origin/master` that step 4
fetched, recorded as `master`. Every path the run writes is keyed on it.

- A merged PR is **covered** when its merge commit is an ancestor of that
  commit (`git merge-base --is-ancestor <mergeCommit.oid> <master>` exits 0)
  and its diff touches no held path. One green cohort repays every covered
  PR; no PR gets a run of its own.
- A PR merged after `master` is not covered. It keeps its label for the
  next run.
- The walk-back of step 8d is the only place an older commit is built.

## Run state

- State: `~/.fleet/platform-catchup/runs/<repo-basename>-<host-tag>-<sha12>.json`
- Logs: `~/.fleet/platform-catchup/logs/<host-tag>/<sha12>/`

`<sha12>` is the first 12 characters of `master`. A log outside that
directory belongs to another commit and is never read as a result.

```json
{
  "master": "<full oid>",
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
- `remaining` is the ordered work list: every step 6 target that built,
  then one `parity:<target>` item per step 6b demo.
- Write the file whole to a temporary name beside it and rename it over the
  old one, after **every** item. An item leaves `remaining` only once its
  result is written, so a batch that dies loses the item in flight and
  nothing else.

## Start or resume

After step 4's fetch, before any build:

1. **Unfinished run at an older commit.** A state file whose `phase` is not
   `done` or `abandoned` and whose `master` is not the fetched commit: finish
   it at its own commit. `git checkout --detach <master>`, rebuild (step 5 is
   incremental), and continue its `remaining`. Master moves several times a
   day, so restarting at each new commit would never finish. Mark it
   `abandoned` and start fresh only when its `updated_at` is more than 72
   hours old.
2. **Run state for the fetched commit.** Resume it at its `phase`.
3. **Neither.** Create the state at `phase: "build"` with an empty
   `results`.

Before continuing a state another session wrote: when `updated_at` is under
15 minutes old and `owner` is not you, that session is still running it.
Stop and report. Two catch-ups on one host only queue on the `gpu` lock and
repeat each other's work. Otherwise set `owner` to yourself and go on.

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
IR_QUEUE_TIMEOUT=1800 ir-acquire gpu -- bash <run-phase.sh> <run-state.json>
```

`<run-phase.sh>` exports `IR_RUN_GL_EXCLUSIVE=0`, records its own start
time, and takes items from `remaining` in order. Per item it runs the step 6
or step 6b command, classifies the result, applies the retry rules, and
writes the state.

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

After each batch: read the state, add one to `batches`, and launch the next
batch while `remaining` is not empty. A batch that ends `LOCK-FAILED`
started nothing; launch it again. A batch the harness killed anyway is read
the same way, from the state. Never start a second batch while one is
running.

The aggregate build (step 5) is also launched with `timeout: 7200000`. A
build killed at the limit is launched again and continues where it stopped;
no demo is running, so that kill is safe.

## One record per host, whoever runs it

The marker, the run state and the PR labels are the whole record. A fleet
pane running this skill and a session outside the fleet on the same host
keep the same one:

- Read the marker and the run states before building anything, and write
  them when you stop.
- A session that verified some targets at a commit by another route records
  them in that commit's run state, in this schema and by step 6's pass
  criteria. The next catch-up then resumes from them.
- Only step 8 moves `fleet:needs-<host>-smoke` to `fleet:verified-<host>` on
  merged PRs, and only for covered ones. A smoke of one open PR's head moves
  that PR's label alone and never touches the marker or a run state.
- Other hosts read nothing but the labels.
