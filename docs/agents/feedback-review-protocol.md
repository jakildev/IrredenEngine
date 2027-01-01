# Weekly fleet-feedback review protocol

The `feedback-review` batch role is a host-local, opt-in complement to the
owner-cued [`review-fleet-feedback`](../../.claude/skills/review-fleet-feedback/SKILL.md)
flow. `FLEET_FEEDBACK_REVIEW=1` enables one hard-capped opus-class lane; cadence,
minimum unread entries, slice limits, and filing cap are documented in
`scripts/fleet/fleet-up.conf.sample`.

## Pass contract

1. Run `review-fleet-feedback weekly-snapshot`. Exit when it reports
   `due: false`. Otherwise read every emitted slice to its end, across tool
   pages when necessary. Entries are whole and identity-keyed; a snapshot reads
   the oldest six 80-KB slices by default and reports the remainder.
2. Cluster every entry by the change that would prevent recurrence. For each
   cluster, inspect current `origin/master`, search open and recently closed
   issues in its target repository, and record one outcome: `file`, `covered`,
   `gone`, or `propose`.
3. A `file` decision cites its incident entry identities, master commit and
   executed check, issue search, repository, and model. It is limited to a
   verified defect. Rule changes, capabilities, design calls, gated self-config,
   missing evidence, and public-text failures become `propose` decisions.
4. Run `review-fleet-feedback weekly-apply --dry-run`, inspect every effective
   outcome, then run it without `--dry-run`. The command serializes against the
   cue-only flow, writes the fix log first, creates each issue with
   `fleet:agent-approved` (and `fleet:no-plan` only for a bounded one-session
   fix), records each URL immediately, carries over-cap rows in the fix log for
   the next pass to re-check, then writes the reviewed identities and
   advances the marker to snapshot time. An interruption before the final two
   writes repeats the pass and issue-row identities prevent duplicates.

The marker is also the due clock. A newly created reviewed set seeds identities
older than the cold-start floor, so old history never becomes unread on the
second pass. A capped/incomplete read may mark an assigned applied fix recurring,
but closes no fix; closing requires a complete read and seven quiet days.
`apply` in the cue-only flow accepts the same cluster-to-row assignments, while
`digest` retains regex groups only as hints and merged-PR detection.

## Review numbers

When the snapshot is due, run `fleet-retro`, then `fleet-retro --repo game`.
Each prints the week's review and merge numbers beside the previous week's and
marks `WORSE` any that rose by more than a quarter. For a marked number, read
the pull requests it lists under `most rounds` and add at most three `propose`
rows a pass. A row names the check, tool change or deletion that would have
saved the rounds, never an added prose rule.

## Repository boundary

Engine-bound issue text passes `fleet_public_text.py`. Feedback that names the
other repository may be cited only by role and date, never quoted. Each
repository is searched and filed independently; one repository's raw feedback
is never copied into the other.

The pass lists owner proposals through `fleet-decisions`; it does not file them.
The cue-only skill remains the owner's full review and manual decision surface.
