# decision-round — shared flow

A timed decision round brings a bounded set of real owner decisions to the
human without granting the session any new judgment. It reuses
[`fleet-unblock.md`](fleet-unblock.md) for the survey, authority table, live
writes, citations, and final report; this flow owns only the timed round.

Run this flow only in the engine architect pane, from the recurring session
job armed by
[`architect-protocol.md` § Startup actions](../architect-protocol.md#startup-actions-fresh-engagement-only).

## Repo deltas this flow needs

| Delta key | What it is |
|---|---|
| **round check** | The command that decides whether a round opens. |
| **notifier** | The command that tells the owner a round is ready. |
| **pane** | The one pane that runs rounds. |

## Step 1 — Check

If the firing reports that it is the recurring job's last scheduled
occurrence, re-create the same two-hour job before running any check, unless
the job prompt already did. Then run
`fleet-decisions --round-check --json`. A `skip` verdict (exit 3) ends the
firing without notification or state changes outside the check snapshot. An
`error` verdict (exit 2), or any unexpected status, ends it and reports the
failure. Continue only from an `open` verdict (exit 0). Read the candidate
list from the output's `items` array; the same snapshot is stored at
`~/.fleet/state/decision-round-check.json`.

## Step 2 — Clear and re-check

Run the survey and work only the four timed-grant rows named in
[`fleet-unblock.md` § Hard rules](fleet-unblock.md#hard-rules), using that
flow's evidence, race guards, and writes. Run `fleet-decisions --round-check --json`
again after the clears. A non-open result ends the firing without notifying,
asking, or recording a round.

## Step 3 — Brief

Order the remaining items by largest direct gate first, then longest waiting.
For each, prepare:

- the question in one sentence;
- two to four options and what each does;
- a recommendation;
- what the answer unblocks.

The snapshot is a candidate list, not authority to write. Use the live issue,
pull-request, or proposal source when preparing the brief.

## Step 4 — Open, notify, and ask

Immediately before notification, run `fleet-decisions --round-open`. Then
call `fleet-notify` with the round count and tell the human the architect pane
is ready. Ask at most four questions per batch and at most three batches per
round, following `fleet-unblock.md` Step 4's conversation form. Never select
an option because the human did not answer.

## Step 5 — Apply and record

For issues and PRs, re-read the item's labels, state, and newest comments
before writing. If it moved, write nothing and record `skipped` with what
changed. Otherwise apply the selected option through the authority table
and post the answer as a dated note.

For a `proposal` item, re-read the row identified by `proposal_id` in
`feedback/.fix-log.jsonl` under `FLEET_HOME` (default `~/.fleet`). If the row
is missing, its `status` has moved from `proposed`, or it has a
`tracking_issue`, write nothing and record `skipped`. This live check guards
against duplicate filing.

- Yes runs `review-fleet-feedback file-tasks --ids <id> --repo <slug>`.
  Take the slug from the row's `target_repo` (`game` selects the game repo,
  otherwise use the engine repo). Read `proposal` and `notes` first. Filing
  publishes the proposal and `notes` can record a public-text refusal.
  Confirm the matching output entry has a `tracking_issue` before recording
  the write. Post the dated answer on that issue.
- No runs `review-fleet-feedback apply --decisions <file>` with a
  `status_transitions` entry `{"id": "<id>", "to": "dropped", "notes": "<dated answer>"}`.
- Any other proposal answer leaves the row open in the digest.

With no answer, write nothing and record `unanswered`. The item remains
eligible for the next check.

For every asked item, write a JSON record containing `asked_at`, the snapshot
`item` copied unchanged from the post-clear check's `items` array, `options`,
`recommendation`, `outcome`, `answer`,
`seconds_to_answer`, and the `write` performed, then run
`fleet-decisions --round-record --record-file <path>`. Items not reached in
the three batches remain carried by the opened round. Preserve fields such as
`label_event_at`: the ledger uses them to distinguish an already answered
item from a later recurrence.

## Step 6 — Report

Use `fleet-unblock.md` Step 6's three-list report. Include the opening and
post-clear check lines, what the timed grant cleared and its evidence, the
questions and answers, each skipped or unanswered item, and every comment or
label write. The human still performs every merge.
