# fleet-unblock — shared flow

Find what is stuck across the fleet's repos, unblock what the session has
the authority to unblock, ask the human the decisions in the session,
hand them only what needs their hands, and file the next work the state
calls for. The deterministic half is the
read-only `fleet-survey` tool; the acting half is this flow.

**Ordinary runs are cue-only.** Cues: "unblock the fleet", "fleet unblock",
"why is the fleet idle", "is anything really blocked", "what should the
fleet work on next". The separately bounded
[`decision-round`](decision-round.md) flow may invoke the four-row timed grant
below. An objectives or triage sweep may follow a cued run's findings; neither
is part of a timed round.

Each repo's `.claude/skills/fleet-unblock/SKILL.md` is a thin wrapper that
points here and answers the delta keys below
([`docs/design/skill-sharing.md`](../../design/skill-sharing.md)).

---

## Repo deltas this flow needs

| Delta key | What it is |
|---|---|
| **repos** | The repo keys and slugs the tool reads (`engine` → `owner/name`, `game` → `owner/name`). |
| **objectives-path** | Where the standing objectives live; new-work proposals are judged against them. |
| **triage staging dir** | Where `fleet-triage-sweep` staging files go (`~/.fleet/triage/`). |
| **decisions tool** | The human-digest tool (`fleet-decisions`); the flow consumes its merge queue and decisions list, never repeats it. |
| **filing lane** | The follow-up lane for verified fleet defects (`TASK-FILING.md` § Agent-approved follow-up lane) and its fired-incident bar. |
| **granted classes** | Which rows of the authority table the repo's owner has granted to a cued run. A row not granted is staged for the human instead. |
| **feedback file** | The session's end-of-iteration feedback file. |

---

## Hard rules

- **Act only inside the authority table.** A cued run uses the wrapper's
  grant. By the owner's decision of 2026-12-24, a timed decision round carries
  only four rows: factual `fleet:needs-human`; a park whose blocker PR merged
  while its issue remains open for a check; a park with no parsable
  `Parked-until:` line; and the ghost row's fallback. It never answers a
  product or design call, decides because time passed, merges, or acts outside
  the table. Everything else is asked in-session or listed for human hands.
  Label writes for untriaged issues still go through `fleet-triage-sweep
  apply`; a timed round never runs triage.
- **Every close and every approval cites its evidence** in the comment or
  the staging basis: the merged PR, the plan comment, the umbrella, the
  file read. A verdict without a citation is not executed.
- **Never claim queue work, never merge, never push to a worker's branch.**
  A stranded PR is handed to the resume lane or named in the report.
- **Fleet-infrastructure defects need a fired incident** (a log line, a
  declined dispatch, a park comment) before they file through the lane.

## Authority table

| Finding | The session does | The human does |
|---|---|---|
| Ghost: a queued issue with no PR in flight and a current worker decline marked `--delivered-by <PR>` | nothing: `fleet-claim reconcile` R13 closes it on the host that recorded the decline, and the close shows once in the **decisions tool**. Only for a ghost reconcile reports as not closed: `gh issue close <N> --comment "Delivered by PR #<M>; <residual owner if any>"` | nothing |
| Unapproved `fleet:task` that is defect-shaped with verifiable forensics, an epic child under a `human:approved` umbrella, or filed by the human with a structured body | stamps `human:approved` plus the body's model label | nothing |
| Unapproved `fleet:task` that is direction-shaped: a new capability, a public API addition, a Non-goal crossing, a design choice | asks the human in the session, one-line recommendation first; stamps the labels an approve answer names | answers |
| Ordinary trusted-author untriaged issue | judges per `triage-protocol.md`, stages class `default`, and `apply` stamps `fleet:agent-approved` plus the model; the autonomous lane normally reaches it first | nothing; the stamp shows once in the **decisions tool** |
| Untriaged `objective-amendment`, `non-goal-crossing`, `engine-api-removal`, `gated-self-config`, `fleet-mechanism`, or `product-call` | stages one question sentence, two to four options and a recommendation; `apply` posts the question and writes only `fleet:needs-human` | answers one question per entry |
| Untriaged issue with a non-approval verdict | stages it for the human under the ordinary triage mechanics; recommend-close remains a reported, human-run close | answers or closes |
| Untriaged issue in the `rebless` class (`triage-protocol.md` § Graduation): a reference re-bless or render-verify refresh with a measured table on the named host and a confinement rule in its criteria | stages it with `class` and `bar`, confirms it, and `apply` stamps `fleet:agent-approved` plus the model label | nothing; the stamp shows once in the **decisions tool** |
| Untriaged issue in the `docs-capture` class: a doc capturing a posted ruling, with the ruling comment and a grep showing the doc lacks it on master | the same | nothing |
| Untriaged issue in the `plan-residual` class: a residual an approved `## Plan` comment names, with its decision line | the same | nothing |
| Untriaged issue in the `verification-run` class: a verification run or parity measurement with runnable criteria, a named host and `fleet:no-plan` | the same, with `fleet:no-plan` staged beside the model label | nothing |
| Untriaged issue in the `objective-row` class: an objective Done-means row filed by the architect or the steward, with the row verbatim and runnable criteria | the same | nothing |
| `fleet:needs-human` whose open question is factual: does X hold on master, did Y merge, what does the measurement read | gathers the evidence, posts it, removes the label, takes the resulting action (close, approve, unpark) | nothing |
| `fleet:needs-human` whose question is a product or design call | asks the human in the session, recommendation first; posts the answer on the thread and takes the resulting action | answers |
| `fleet:awaiting-infra` park whose named blocker is a ghost | nothing: reconcile R13 closes the ghost and R8 lifts the park; a ghost R13 skipped is the ghost row's fallback | nothing |
| Park whose blocker PR merged but whose issue stays open for a check | the factual needs-human row above | nothing |
| Park with no parsable `Parked-until:` line | repairs the line when the park comment makes the blocker unambiguous, and says so | nothing |
| Issue (untriaged, approved, or parked) whose fix lands in files an open PR edits, or whose planner asked for a dependency it could verify | adds `**Blocked by:** #<that PR's backing issue>` (one per line; never removes a line, never retitles or re-scopes) and comments the citation | nothing |
| Stranded `fleet:wip` PR with no owner label | leaves it to reconcile R7; when it is a chain head and conflicts, posts the land order on it | nothing |
| `fleet:design-blocked` PR | `architect-protocol.md` § Handling `fleet:design-blocked` PRs | nothing |
| Orphan claim labels, a stack whose base merged | `architect-protocol.md` self-heal step | nothing |
| Epic whose only remaining children are ghosts or closed | nothing: reconcile R13 closes the ghosts (ghost-row fallback for a skipped one) and the steward closes the umbrella | nothing |
| `fleet:approved` PR in the merge queue | nothing | merges |
| PR labeled `fleet:checks-red` and `fleet:needs-fix` (its first red head) | nothing: reconcile R12 sent it to the author lane and named the failed runs in a comment | nothing |
| PR labeled `fleet:checks-red` and `fleet:needs-human` (a later red head), or approved again on a red head R12 already routed | nothing: lists it with the runs R12's comment names | merges it as it is, or replaces the verdict label with `fleet:needs-fix` (back to the author); removing `fleet:needs-human` returns it to review |
| `fleet:approved` stack child whose checks are red | nothing: its red can come from its parent's branch, so it keeps its approval; the hold names the parent PR | nothing until the parent merges |
| Human-filed issue that should close as not planned, fleet self-config, an objective amendment | asks; closes, files or edits on the answer | answers |

## Step 1 — Survey

```
fleet-survey                 # both repos
fleet-survey --repo engine
fleet-survey --json          # for a report artifact
```

A stale cache means `fleet-up` is not running: say so and stop. Read the
sections in order (dispatch health, queue partition, parks, stranded WIP,
approval gap, epics, untriaged), then the **decisions tool** for the merge
queue and the human-parked items.

## Step 2 — Explain the idle fleet

One line per cause, from the queue partition:

| bucket | what it means | what unblocks it |
|---|---|---|
| `ghost` | a queued task with a delivered-marked worker decline | reconcile R13 on its next `--apply` pass; a skipped one, the ghost-row fallback |
| `pinned_away` | `**Host:**` or `fleet:needs-gl-host` for another OS | a satellite host, or a wrong pin corrected in the body |
| `pinned_away`, `needs mac + gl-host — claimable on no host` | contradictory pins: every host refuses it (the scout also writes a `state-scout-host-pin-conflict-*` alert) | a filing defect, never a satellite-host item: correct the body's Host line or GL wording |
| `in_flight` | an open PR exists | that PR's own state |
| `blocked` | `**Blocked by:**` names an open issue | the named issue; check whether it is itself a ghost |
| `in_progress` | a pane holds the claim | nothing unless the owner's heartbeat is stale |
| `claimable_here` | real work | nothing; if marked `gated: main clone stale`, no repo can claim until the main clone advances — apply the survey's remedy |

Dispatch health is the second half: a stale cache, a closed usage gate, or
a decline loop (`idle ticks` high while `claimable_here` is non-empty).

## Step 3 — Unblock PRs

Work the parks, the stranded list, the design-blocked set and every PR
the **decisions tool** parks on a human label, each against its row in the
authority table. Order: ghosts reconcile skipped first (a close lifts parks
and epics for free), then factual needs-human items, then state repairs. Post what you
did on the PR in one comment; the labels move through the named
transitions (`fleet-transition`), never two separate edits.

## Step 4 — Unblock issues

Then the issue side: skipped ghosts, the approval gap (epic children first), the
needs-human items, and the untriaged set through the triage sweep. Each
executed row gets its citation; each non-granted row gets its one-line
recommendation and command in the report.

Confirmation is a conversation, not a file edit. After staging, ask the
human one question per entry the **granted classes** do not cover: the
recommended verdict as the first option, marked recommended, the other
verdicts of `triage-protocol.md` § Per-issue judgment beside it, and the
basis as the question's context (Claude Code's `AskUserQuestion`, up to
four entries per call; a numbered prompt where the harness has no
question tool). Write each answer into its entry (`confirmed`, the
`labels` the answer names), set `human_confirmed` and
`confirmed_by: "in-session <ISO date>"`, then run `apply`. A confirmed
recommend-close entry stages no labels; `apply` reports its
`gh issue close` line (only if it passes the race guard) and never runs
it, so the session runs exactly the reported lines with the staged
comment. A deferred answer leaves `confirmed: false`, and the
entry re-surfaces annotated on the next sweep.

The staging-file write and `fleet-triage-sweep apply` are two separate
tool calls, each one bare command. A call that chains them, or wraps
either in `cd &&`, a heredoc or a pipe, is not matched by the repo's
allow rules; the harness's permission classifier sees the compound
string and refuses it, and the sweep's audit log never runs. The same
holds for every `gh` write this flow makes: one command per call, text
through `--body-file`.

## Step 5 — Create the next work

After the unblocks, the state says what is missing:

- A fleet defect with a fired incident → the **filing lane**, one issue
  per defect, after a duplicate search.
- Per `active` objective under **objectives-path**: the next plannable
  slice this host can run, with `**Objective:** <slug>`: approved where
  the repository records a standing approval for the session, unlabeled
  otherwise (a decomposition goes through `file-epic`).
- A residual carved off an in-flight ticket → planning, never queued as a
  hypothesis (`architect-protocol.md` § Filing tasks).
- An epic the unblocks made close-out ready → say so; the steward closes.

When no claimable work remains for this host after the unblocks, say so
and name the two proposals that would change that.

## Step 6 — Report and feedback

Three lists: **executed** (each action with the command that ran and its
citation), **for the human** (merges, product calls, non-granted rows,
each with its command), **filed** (issues with numbers). Then walk the
for-the-human list in the session: every item that is a decision the
session can act on (a product call, a decomposition choice, a close as
not planned, a self-config change) is one question, recommendation
first; the answer is executed and posted on the thread (`--body-file`)
with its citation. Only what needs the human's hands (a merge, a run on
another host, a GitHub setting) stays a listed command. Then append the
session's snags to the **feedback file**.

## Anti-patterns

- Reporting the queue count as available work without the partition.
- Closing a ghost reconcile has not skipped, or any ghost without citing the
  PR that delivered it, or stripping `fleet:queued` instead of closing.
- Approving direction-shaped work because it is well written.
- Treating `fleet:awaiting-infra` as always legitimate; the park's reason
  can lapse while the label stays (the stalled sweep exempts it).
- Re-listing the decisions tool's merge queue as a finding.
- Filing a fleet-infrastructure issue from a source read alone.
- Handing the human a staging file to flip by hand, or a decision as a
  report line: the session asks, writes the markers, and acts on the
  answer.
