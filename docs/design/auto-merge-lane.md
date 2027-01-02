# Tier-0 auto-merge lane

**Status:** shipped dormant; each host's human enables classes and repos in
`fleet-up.conf`. `rebless` and `docs` are the narrow classes; `all` is every
path except objective files, the human's call that the fleet's approval is the
merge decision for the lane accounts' own pull requests.

The fleet's merge authority has exactly two holders: the human's click, and
`scripts/fleet/fleet-automerge`, a deterministic script with a fixed
predicate that the dispatcher runs as the first rung of the merger ladder.
It makes no model call: a merge costs GitHub requests, never tokens.
No LLM role merges: `gh pr merge` and every spelling of the executor are
forbidden for every role in both runtime adapters (Claude `deny` list,
generated Codex `forbidden` rules). A role reads the lane's partition through
`fleet-merge-preview`, which accepts only `--repo` and always runs the
executor as `--dry-run`. This document is the contract;
`fleet_merge_class.py` is its executable form and the suites under
`scripts/fleet/tests/test_fleet_merge_class.py` and
`test_fleet_automerge*.py` pin every arm.

## Path classes

A PR's **complete** live changed-file set (`pulls/<N>/files`, paginated, and
its count checked against `changedFiles`) classifies as the narrowest of
`auto:rebless`, `auto:docs`, `auto:ratchet`, `auto:mixed`, `auto:all`; an
empty set, or one that touches an [objective file](#objective-files), is
`human` and never merges:

| class | every path matches |
|---|---|
| `rebless` | `**/test/references/**` not nested inside another `test/` or `tests/` tree (a test fixture's own references), `docs/pr-screenshots/**` |
| `docs` | `*.md`, excluding `.claude/**`, `docs/agents/**`, `docs/design/objectives/**` and every `CLAUDE.md` basename |
| `ratchet` | registered shrink-only debt files from `scripts/ratchet_registry.py` |
| `all` | any path except `docs/design/objectives/**`: engine and creation code, tests, CI workflows, `scripts/fleet/**`, `.claude/**`, every instruction file |

A set drawing on multiple narrow classes is `auto:mixed` and needs each one
enabled (or `all`); one path outside their union makes the set `auto:all`,
which only `all` grants. Enabling `all` grants every non-empty set without an
objective file, and the ledger still records the narrowest class. A non-Markdown file under `docs/design/**` is
never `docs`. The `rebless` rule names no repo's layout, so it holds in every
enabled repo; the `docs` exclusions are the engine's instruction tiers, so
enabling `docs` in another repo first confirms that repo's tiers are covered.

`all` has no carve-out for the fleet's own control surface: a change to the
lane's predicate, a reviewer's instructions or a CI workflow merges on the
same approval as any other. The ledger flags those merges (`fleet-control`,
`instructions`) and the digest calls them out; `human:hold` on a PR and the
narrower classes are the ways to keep one for a human click. A PR that has to
wait for one named thing takes a merge hold (§ Merge holds).

### Objective files

The objectives are the owner's, so the lane never merges a pull request that
touches a path under `docs/design/objectives/`, whatever classes are enabled
(`owner_path_reason`). One such file, the directory's `README.md` included,
holds the whole pull request: added, edited, deleted, or on either side of a
rename. GitHub lists a rename once, at its new path, so the lane also reads
`previous_filename`; the old path feeds this rule alone, never the class, the
file count or the ledger. No conf class admits these files. The rule names no
repository.

`fleet-decisions` applies the same rule. Once the account, label, draft and
base predicates admit a pull request, it reads the changed files, once per run,
and lists one that touches an objective file with the merges ready for the
owner, ahead of any red-master pause. A file list that is unreadable, or
shorter than GitHub's count, never reads as the lane's.

## Gates (all live, all required, read immediately before the merge)

1. Open, not a draft, base exactly `master` (stacked children wait for the
   server-side retarget), `mergeable == MERGEABLE`.
2. A lane account opened it, from a branch of the repository itself
   (`author_block_reason`). The repository is public: a pull request from any
   other account, or from a fork, is never the lane's, whatever its labels.
   The lane accounts are `FLEET_AUTOMERGE_AUTHORS`, else the repository's
   owner; logins compare case-insensitively. Every other lane leaves a
   fork's pull request alone too
   ([`fleet-tooling-contracts.md` § Pull requests from forks](fleet-tooling-contracts.md#pull-requests-from-forks)).
3. The canonical label predicate (`label_block_reason`): `fleet:approved`
   present; refuses every `human:*` label (`human:hold` included) but
   `human:baseline-raise`, the owner's permit that gate 5 reads, every
   `fleet:design-*`, every live `fleet:claim-*` / `fleet:amending-*` /
   `fleet:resolving-*` / `fleet:reviewing-*` claim, and the exact set that
   unions `fleet_launch_admission::MERGER_PROJECTION_SKIP_LABELS`,
   `fleet-rebase::SKIP_LABEL_RE`, the admission module's LLM skip set, and the lane's
   own holds (`fleet:has-nits`, `fleet:needs-opus-recheck`,
   `fleet:changes-made`, `fleet:awaiting-upstream-review`,
   `fleet:human-amending`, `fleet:stalled`, `fleet:merger-cooldown`,
   `fleet:sweep-cooldown`, `fleet:merge-hold*`, `fleet:auto-merged`). A drift test fails when
   either existing park set gains a label the predicate lacks.
   `fleet:human-deferred` does not block. Smoke debt (`fleet:needs-*-smoke`)
   does not block either, the ledger rule of
   [`FLEET-CROSS-HOST-SMOKE.md`](../agents/FLEET-CROSS-HOST-SMOKE.md), unless
   the host sets `FLEET_AUTOMERGE_SMOKE_DEBT=wait`: then the lane leaves a PR
   alone while such a label is live, and it merges on the tick after the
   smoke lane clears it or on the human's click.
4. A non-empty check rollup with every `CheckRun` `COMPLETED` and `SUCCESS`
   or `SKIPPED` and every `StatusContext` `SUCCESS`; `NEUTRAL`, pending and
   failed refuse. This is the full live rollup, not the scout's reduced
   human-facing signal. One entry is not counted: a cancelled run that a
   later green run of the same workflow and check replaced
   (`drop_superseded_cancelled`). GitHub lists both on the head when a body
   edit lands on a push, and the merge box shows only the later one. A
   cancelled run with nothing green after it still refuses, and so does a
   failure whatever ran after it.

   One pending status is settled instead of refused: `all-checks`, whose
   writer waits for the same runners as the checks it sums up, so it can stay
   `pending` long after they finished. When it is the only entry short of
   green and gates 5 to 9 have passed, the lane computes the verdict itself
   (`computed_all_checks`), as the last step before the merge. The rule is
   `fleet_checks_aggregate.verdict`, the one that writes the status, over the
   head's statuses, check runs and workflow runs read at that moment. The
   always-run set comes from master's workflow files, read through the API
   with the commit they belong to, once a run: never from a pull request's
   tree, never from a local checkout, which may lag. When one of those
   workflows has no run on the head, it is owed only if it was already
   always-run on master at the head's earliest `pull_request` run. The lane
   reads that historical master commit and workflow through the API; missing
   or unreadable history fails closed. A cancelled newest run is waited for,
   because it may be the only run of a later edit, with one exception:
   `pr-closes-lint.yml`, whose green run can have the lower id of two started
   by events a second apart (`settled_runs`). The lint reads the title and body
   live, so a green lint job that started after the cancelled run was created
   answers for it. That holds only when both runs belong to the pull request
   being merged, aimed at `master` since the green run was created, and the
   merge commit the green job checked out (its log names it) joins the head to
   a commit of `master` and changes nothing the lint could load, new files on
   its import path included (`can_change_lint`). The posted status covers every
   pull request at the head, so no other open one may share it. Another can
   open or reopen there once the status is green, so that success says in its
   description that it rests on the lint of one pull request
   (`ONE_PULL_NOTE`). The lane reads the description of a green `all-checks`
   and computes the verdict for its own candidate unless the words are those of
   an ordinary pass (`verdict_unsettled`). Without the proof the head stays
   pending. A computed `success` merges, and the log and `--dry-run` say the verdict was computed, from
   which master commit, and what the stale status said since when. Everything
   else refuses: a computed `failure` or `pending`, with the module's own
   description; an API error; a listing still full at its page limit; a
   missing, truncated or undecodable workflow file; an empty workflow listing
   or always-run set; a posted status that turned red or vanished; and a head
   that moved during the reads, which makes no merge call and so counts as no
   merge refusal. An `all-checks` status in any other state, and every other
   status, is judged as above.

   A head whose only runs of a required check were cancelled has nothing that
   turns it green, so the lane re-runs the cancelled run, once (§ Re-run of a
   cancelled required check). The head stays refused until that run passes.

   One failed run is superseded instead of refused: the suite workflow's
   (§ Superseded suite run).

   A rollup shows only the checks that started, so the lane also requires each
   workflow the head **owes** (`owed_reading`). The long workflows build only
   for a pull request aimed at `master`. A head pushed while its pull request
   was stacked can therefore have passing lints, a `success` `all-checks` status
   and no build. `fleet_owed_workflows.py` derives what is owed from the same
   master commit's workflow files and the changed files already read. The newest
   `pull_request` run of each owed workflow on the classified head must be
   `completed` with `success`. A `skipped` run is no build
   ([`fleet-tooling-contracts.md` § Restarting workflows after a push-before-retarget](fleet-tooling-contracts.md#restarting-workflows-after-a-push-before-retarget)),
   `neutral` built nothing, and neither a dispatched run, a run on an earlier
   head nor a carried reading counts. The refusal names the workflow and the
   head whatever the posted status says. An owed set that cannot be computed
   refuses. This is read after gates 5 to 9, just before a pending `all-checks`
   is settled.
5. A current green `baseline-edits` answer whose base, owner label and master
   rule blobs all match. The owner label is `human:baseline-raise`, read with
   the PR's other labels at the assessment. The last label read before the
   merge request must show it as the assessment did: a label that came or went
   in between makes the answer one for another label state, and the request is
   not made.
6. The path class is enabled (above). A `ratchet` head is also re-read against
   master immediately before merge and refused if any entry adds or raises.
7. Approval provenance: a lane account's non-empty review on the current
   head, or a completed `Auto re-review` workflow run on the head while
   `fleet:approved` is still live (the mechanical-rebase and docs-only pushes
   that workflow keeps the label across), plus the newest such review.
   Another account's review never counts, nor does a dismissed one.
8. Master is green, or the PR closes the red: with an open `fleet:master-red`
   tracker in the repository, only a PR whose closing references name one of
   the open trackers merges (`master_red_gate`). The tracker list is
   read once a run, and only when a PR has passed every gate above; an
   unreadable list refuses. A tracker for the suite workflow holds less while no
   tracker for another workflow is open (§ Merging through a suite incident).
9. The hold window: `fleet:approved`'s newest `labeled` event is at least
   `FLEET_AUTOMERGE_HOLD_SECS` old; no event in the history refuses. Default
   0.
10. The kill switches are absent: `~/.fleet/automerge.off` on the host, and
   `human:hold` on the PR (covered by gate 3). A dispatched session neither
   sets nor removes that label or `human:baseline-raise`, the two labels that
   are the owner's word to the lane: `fleet_label_guard.py` refuses the write
   in the `gh` shim, both launchers and the REST fallback, and with it any
   write that does not show which labels it changes.

A missing, empty or unreadable field refuses. A refusal is logged with the
decisive reason and the class; `--dry-run` prints the same partition for the
whole merge queue and writes nothing. The candidate read walks every page of
the open-PR list, so no queue length hides an approved PR; an unreadable list
merges nothing and exits 1.

### Merge holds

A merge hold keeps an approved PR from merging and stops nothing else: its
label is in the lane's predicate and in no other skip set. `fleet-merge-hold
set` posts one comment with the reason and exactly one condition, then adds
the label `fleet:merge-hold-<id of that comment>`; the module docstring of
`fleet_merge_hold.py` has the record format.

| Condition | Met when | Who lifts it |
|---|---|---|
| `--after-merge <PR>` | that PR merged; closing it unmerged never counts | reconcile R17 |
| `--after-close <issue>` | that issue closed | R17 |
| `--reading <what>` | `fleet-merge-hold reading` posted a receipt for the current head that names a fleet comment on the PR | R17 |
| `--owner-step "apply human:baseline-raise"` (the one owner step; the merge is never one) | that label is on the PR | R17; the lane does not wait for it (rule 2) |

Five rules:

1. **A hold is its label and the record that label names.**
   `fleet:merge-hold-<id>` means what record `<id>` says, however often and
   whenever it went on. Nothing is read from the PR's event list, or from the
   time or order of label writes: GitHub gives a label on a PR no application to
   bind to, and that list can lag behind the labels.
2. **Letting a head pass takes proof that is on the PR.** Only the head-bound
   label of a reading can admit a head, only the head it names, and only while
   the record, a receipt for exactly that head and the evidence it names are
   there, each from a fleet account: anyone can comment on a public PR. They are
   read at the assessment and before each merge request. What is missing or
   unreadable holds. The digest uses the same rule (`passes` in
   `fleet_merge_hold.py`); the scout reads the name alone, and only to wake the
   merger.

   One hold lets every head pass with its label still on: an owner step, once
   the PR carries `human:baseline-raise` (`owner_met`). The lane and the digest
   leave that hold's label out of the labels they judge (`met_labels`), so the
   merge does not wait for R17 to take it off, and it stays on a PR that
   merged first. The proof is the record: from a fleet account, an owner step,
   its text naming the label. A hold label with no such record is judged as
   before, whatever else the PR carries. The scout does not read records, so it
   wakes the merger for such a PR only once R17 has taken the label off; the
   lane's own pass needs no wake.
3. **Lifting takes proof read at the write:** the PR merged, the issue closed, a
   receipt for the current head, or the owner's `human:baseline-raise` on the PR.
   No comment lifts an owner step, because every fleet session posts under the
   owner's login and none can stand for the owner's word. The label can:
   `fleet_label_guard.py` refuses a dispatched session's write to it, as to
   `human:hold`. A hold label that was put back is
   judged by this rule again. The PR or issue, or for an owner step the PR's own
   labels, is read once more as the last call before the label comes off, after
   any work on other holds.
4. **A label alone is enough to hold.** Every `fleet:merge-hold` label refuses
   every head unless rule 2 admits it. One with no valid record, such as the bare
   name a person can pick in the web page, names no condition: it blocks, R17
   flags it, and only a withdrawal takes it off. R17 also flags a condition that
   can no longer be met.
5. **A release writes to the labels of its own PR and to nothing else.** It takes
   off only the hold it read, because GitHub removes a label by name and each hold
   has its own. The name stays in the repository's label list: deleting it there
   would take it off every item that carries it, so only retirement does (below).

Five limits, from how labels work on GitHub:

- A hold label that is taken off by hand is off. Sessions use the tool: the
  fleet's `gh` launchers refuse a dispatched session's direct write of one
  (`fleet_label_guard.py`), but not a caller with a `gh` or credentials of its own.
- GitHub's merge request pins the head and no label, so a hold that lands after
  the lane's last label read is too late. That read comes right before each merge
  request, with trials on or off; with a trial, the same answer shows `master`'s tip
  and the hosted run a hang rests on. Set the hold before the approval.
- GitHub's label removal takes no condition. An issue that opens again after that
  last read counts as opened after the release, which no hold covers.
- Neither does its deletion of a label name. A person who unarchives a name in the
  web page and puts it on a PR after retirement's last read of it loses that label,
  as does one who opens a closed PR again after the read right before its removal,
  or puts the name on a discussion after the last read of the discussions.
- Every rule is judged on what GitHub answers at the read. A comment list that is
  behind keeps a hold on. A label list that is behind can miss a hold set a moment
  ago. A deleted receipt or evidence comment counts until the list shows it gone.

Around them:

- **The label of a released reading says which head it was taken on.** A push can
  land between any check and any write, so this release never leaves the PR
  without a label. It first adds `fleet:merge-hold-<id>.<first 12 of the head>`,
  then removes `fleet:merge-hold-<id>`. A new head is held again by itself until
  it has a reading of its own. No release removes a label that names a head, so
  one that is late, run again or beside another cannot leave the PR bare. The
  hold admits each head it has such a label for, by rule 2, and none while
  `fleet:merge-hold-<id>` is on. `--withdraw` takes them all off; after the PR
  merges or closes, retirement does.
- **Retirement is not a release.** A release writes to one open PR. R17 also clears
  what old holds leave behind (`fleet_merge_hold_retire.py`): it takes generated
  hold labels off a PR that a direct read shows merged or closed, and removes a
  name from the repository's label list when no issue, PR or discussion carries it.
  No single empty answer decides that. The name is archived first, because GitHub
  adds an archived label to no issue or PR and keeps it, and so the hold, on
  whatever has it. It is deleted by its node id after two more empty reads, with
  the same archive still standing; the second starts five minutes or more after
  the first has ended. A carrier found meanwhile keeps its label, and the name stays
  archived: another host may be about to delete it, so no host makes it assignable
  again. A second PR that needs a hold gets its own from `set`. Nothing is retired
  from a dispatched session. A PR that is closed and later opened again has lost its
  hold: set it again.
- **A lifted hold restores nothing.** The lane reads every other gate again.
- **An owner step that names `human:baseline-raise` keeps the approval.** Until
  the owner applies that label, R12 does not send the PR back for a red
  `baseline-edits`. Any other failure of its own still does.

`fleet-decisions` lists an owner step under Decisions with its reason and age
until the label is on, the other holds on one status line, and no held PR in a
merge queue. The label is the owner's whole step: it turns `baseline-edits`
green, meets the hold and passes the label predicate, and the lane merges the PR
like any other. It permits the PR and not one head, so a later push that widens
the raise merges on its next approval: the review of a push to a PR that
carries the label reads the baseline rows that push changes. A reason
or condition that names a private repository is refused on a public PR; use
`--reading` with wording that can be published.

## Enablement

`FLEET_AUTOMERGE_CLASSES`, `FLEET_AUTOMERGE_REPOS`,
`FLEET_AUTOMERGE_AUTHORS`, `FLEET_AUTOMERGE_SMOKE_DEBT`,
`FLEET_AUTOMERGE_HOLD_SECS`, `FLEET_AUTOMERGE_TRIAL` and
`FLEET_AUTOMERGE_MASTER_RED` in `~/.fleet/fleet-up.conf` are the only inputs.
The executor parses the file itself; it reads no environment variable and
takes no class or repo flag that enables anything, and an unknown class, an
unknown repo key, a token that is not an account login, a smoke-debt policy
other than `merge` or `wait`, a trial policy other than `on` or `off`, a
red-master policy other than `through` or `hold`, a malformed hold, or a knob value that is not
one quoted or bare shell word (an unterminated quote, text glued to a closing
quote, a second word) enables nothing. `FLEET_AUTOMERGE_REPOS` lists repo keys
(`engine`, `game`); unset or empty means `engine` alone. The class list is one
list for every enabled repo, so a repo the human merges by hand stays out of
`FLEET_AUTOMERGE_REPOS`. The dispatcher runs `fleet-ratchet-tighten`, then
spawns `fleet-automerge --auto --repo <key>` for `engine` then `game`, then
[`fleet-master-red`](master-red-recovery.md), ahead of `fleet-rebase`, in one background chain joined by `;`, so a refusal, failure,
disabled lane or repo outside the opt-in still hands the tick to tier-0's
rebase pass; a state-dir lock serializes runs. A disabled lane logs once
(`.automerge-disabled-logged`) until a class is enabled; a repo outside the
opt-in logs once per repo (`.automerge-repo-off-logged.*`), and `--dry-run`
refuses its candidates as `repo not in FLEET_AUTOMERGE_REPOS`.

## When the lane runs

The lane runs on the merger tick, which the scout arms from its merger
projection (`project_merger` in `fleet-state-scout`). Where the lane is
enabled for `all` in a repo and not stopped on the host, that projection
carries one `auto-merge` row for each PR the lane's account, fork and label
predicates admit on a green, mergeable, master-based head (a record without
`isCrossRepository` reads as a fork). A PR turning
ready therefore wakes tier-0, and each merge wakes it again for the next PR,
since the lane merges one a run. The scout reads the host's own conf and
kill switch every tick and spends no GitHub request on it.

A row the lane refuses on a gate the scout cannot read (the changed-file
read, approval provenance, a red master) arms nothing further; the scout's
stalled-projection re-arm (30 minutes by default) retries it. Under a
narrower class the scout adds no row, because the class is decided on changed
paths: the lane then runs only on the ticks other merger work arms.

An approved engine PR with an open child and unread checks has an
`unread-parent` row under the same predicates. Tier-0's own repairs leave a parent alone, so without
the row no tick would come for the
[re-run of a cancelled check](#re-run-of-a-cancelled-required-check).

A head whose last check finishes under a stale pending `all-checks` status
wakes nothing either: the scout's row for it does not change at that moment.
It merges on the next tick other merger work arms, or on the stalled re-arm.
A head whose suite run the lane would supersede waits for such a tick too: the
scout adds no row for a red head.

## Merge and audit

The merge is `gh pr merge --squash --match-head-commit
<classified head> --subject "<PR title> (#<N>)" --body-file <PR body>`, the
subject GitHub's own merge button writes; at most one per run.

After a synchronous merge is recorded, the lane lists every open pull request
whose base is the merged head branch. It keeps the branch while that list is
non-empty, allowing tier-0 to replay an unlinked child onto `master`. A later
enabled `--auto` run retries every branch still owed before assessing a new
candidate. With no open child, the lane deletes the branch only when its tip
still equals the classified head; a moved tip is let go and an already-missing
branch is settled. An unreadable child list or tip, or a failed delete, leaves
the branch owed; the merge's own run always logs it, and later runs log once
per repository until the failure clears. The kill switch, lane enablement and
repository opt-in all gate this cleanup; the master reading, a red master and
the hold window do not. Dry runs never delete or write the ledger.

GitHub refuses that call for a member of a stack. The lane then requests the
same squash (head, subject, body, `merge_action: direct_merge`) through
`PUT /repos/<slug>/pulls/<N>/merge-async`, the endpoint a stack member
requires, and reads that request's result until it is final (90 s). Only the
request's own `merged` result, with the PR `MERGED` at that head, is the lane's
merge: a `MERGED` PR alone may be anyone's, so one whose request failed, or
that was already merged when the lane asked, is a `merge-failed`, as is a PR
merged at another head. A `409` naming a request already in flight is waited
on only when it is the request the lane would have made: its
`expected_head_sha` the classified head, `merge_method: squash`,
`merge_action: direct_merge`, and no `bypass_rules`. Any other is a
`merge-failed`, since it would merge a head the lane never assessed, or merge
it some other way than the classified squash. An `enqueued` result, from the
request or a later read of it, is a `merge-failed` too: GitHub's `enqueued` is
final and means the PR joined a merge queue, so even a queue that later merges
it at the classified head is not the lane's merge. The base gate keeps
this to one PR: a master-based stack member is the stack's bottom, so the
request has no downstack to carry along. The asynchronous path leaves the
head branch in place, since the stack's retarget is GitHub's to finish. A
request still in flight when the wait ends is a `merge-pending` event, the
run's one merge attempt; the next run settles it before anything else, by the
same rule (audit included). A request whose PR is still open after 30 minutes
is a `merge-failed` the next tick may retry. One whose PR is `MERGED` with no
result to say by whom stays in flight for the 24 hours GitHub keeps a result,
then is a `merge-failed`. A PR with a request in flight is skipped, never
requested twice.

On success the lane appends a `merge` event to
`~/.fleet/logs/automerge-audit.log` **before** any audit step, then stamps
`fleet:auto-merged`, posts one comment (`Auto-merged (class=…): approved by
<login> on <sha>[, auto-rereview kept fleet:approved on <head>], checks
green, hold <N>s elapsed.`) and runs `fleet-nit-close-for-pr`. A failed step
appends an `audit-error` tagged with its pass's `attempt`; the next run
completes the missing steps idempotently (label present? comment present?)
and appends `audit-complete`, never merging again. A recovered comment states
the `hold_secs` recorded on the `merge` event, not the current conf. Three
failed passes, however many steps each failed, leave the audit to a human. A
refusal by GitHub appends `merge-failed` and is not retried that run.

### Exact-tree master reading

After an engine `merge` event, the lane runs that tree's own
`scripts/fleet/tests/run_all.sh --tier fast` in a full clone owned under the
fleet root. The clone has its own object store and is reset and cleaned to the
merge commit, so neither shared clone nor a pane worktree supplies or receives
state. The clone, fetch, checkout, full tier, failed-suite confirmation and
atomic record share one 300-second deadline. A tree predating the fast-tier
manifest is `not-applicable` and counts as read.

A full pass records `green`. Ordinary suite failures record `red` only when
the same suite names fail alone on a second run, and only when they are all the
runner's closing list names. Any failure that is not a plain exit status (a
timeout, a changed checkout, a write into the profile directory), a failure the
list and the result lines do not both name, a runner/tool error, an expired
deadline or a failed clone operation records `unread`; the next lane tick
retries it. A red record says that its failure list is complete
(`failures_complete`), and one that does not is read again: a missing name would
let a head merge past its own failure. Records are keyed by repository and
tree, with a commit index, so another commit with the same tree reuses the
reading.

Before candidate assessment, the engine lane settles an asynchronous merge
and requires its newest merge to have a usable reading. An unsettled
`merge-pending`, missing or unread reading, or red reading not yet delivered
to an incident merges nothing. Once any `fleet:master-red` incident is open,
gate 8 alone applies so its fixing PR can merge. `--dry-run` reports this hold
without taking a reading or writing state. Three consecutive identical unread
ticks emit one escalation and create
`fleet-automerge-unread-<repository>` under the alerts directory; later ticks
refresh it silently, and a usable reading clears the counter and alert.

Red and covered green host readings use the same `fleet:master-red` incident
and `scout-master-ci-fleet-tests.yml` alert as hosted workflow runs. A
per-workflow mutation lock serializes the two sources from tracker lookup
through create or comment; a dead holder is reclaimed only after the new
holder re-reads GitHub. Evidence is ordered by commit. A host green clears the
alert only when each suite that a red on the incident failed passed in its tier
or has an earlier green, and never closes the incident; only a fixing PR does
that. Repeated
evidence, the culprit section and the incident's place in the election are in
[`master-red-recovery.md`](master-red-recovery.md).

### Suite run freshness

A green suite run tested the head merged into the `master` of its day, and the
trial below reads the fast tier alone. So a suite outside the tier can break
when `master` later changes a file the pull request changes too, with both runs
green. Before the trial, the engine lane asks whether the head's green run
already tested every such change:

1. The run is the newest `pull_request` run of `fleet-tests.yml` on the head,
   from the pull request's branch, that passed. A failed run after it does not
   replace it. Every run on the head is judged from the same listing: one that is
   not finished refuses, and so does a newest run that did not pass, unless it is
   the very attempt § Superseded suite run excuses. The pull request's own checks
   were read earlier and may not show that run yet.
2. Its checkout log must name this pull request, the head, and the `master`
   commit it merged. A log that names no pull request does not count: two can
   share a head. The merge base is not used: it can be older than what the run
   tested.
3. The pull request's changed paths, both names of a rename, are cut to those
   the suite workflow reads: its detector's filter in the workflow file of the
   tip itself, and the trees whose every file runs all suites. A copy read
   earlier in the lane run does not count for a later tip.
4. Each first-parent commit of `master` after that tested commit, up to and with
   the tip, is read for the paths it touched. A change that a later commit
   reverts still counts.

No path in both sets: the run still answers, and the trial follows. A shared
path refuses the head without a trial. The reason names each path and the pull
request, or for a direct push the commit, that changed it. A tested commit that
is not on `master`'s first-parent line, as after a retarget, refuses the same
way. A comparison that cannot be read refuses for this run; three in a row write
the `suite-freshness-unread-<repository>` alert. The comparison, the trial and
the assessment right before the merge request share the trial's 300 seconds. The
time is checked again as the last step before each merge command starts, with the
request's file written and the `gh` command found and counted. Past the limit no
such command starts, answers on record included; the next run starts a new count
and reuses what is on record. A command that has started runs to its end.

A comparison is kept per pull request, head and tip and holds for one attempt of
one run. The assessment right before each merge request must rest on the same
evidence: a moved tip, another run, or a green run where there was none refuses
there, and the next lane run compares it. That assessment reads the pull request,
then the head's suite runs, then the tip, each once and last. What GitHub shows
only after its own last read is not seen. The check has no switch of its own: it
runs whenever the trial does. A head that touches no covered path, or that the
workflow never owed a run, is not compared, but its runs are judged all the same:
the workflow starts for every pull request. A green run that appears late changes
nothing for a head with no covered path and no hold. A head that touches a covered
path, owes a run and has no green one refuses, unless its failed run is
superseded.

**The hold.** A refusal is recorded in
`$FLEET_STATE_DIR/suite-freshness/<owner_repo>.<pr>.hold.json` and outlives the
head. The pull request then owes a green run of its own: a refreshed head whose
run fails is not merged as a superseded run (§ Superseded suite run), whatever
`master` fails. Such a run cannot show whether the shared change broke the
suite. The hold names the paths that were compared, and those stay compared while
the pull request changes them, also when the tip's detector no longer covers them.
A green run that answers for the tip answers the hold for its head. The file then
asks for nothing, but its paths stay compared for that head until the merge: a
newer green run from before the shared change, or a later change to those paths,
holds the head again. A hold answered on an earlier head is over.

**The refresh.** `fleet-rebase` answers a hold with a branch update, under the
bounds of
[`fleet-tooling-contracts.md` § Refreshing a held suite run](fleet-tooling-contracts.md#refreshing-a-held-suite-run).
It tries to rebase first. If replay conflicts or the branch already has a
merge commit above its base, it tries merging `master` into the branch.
A clean merge must preserve the changed files. Either update can trigger a
new review and remove approval. Each host refreshes a pull request at most
twice across all its heads. Nothing merges because time ran out.

**The owner.** `~/.fleet/alerts/fleet-automerge-suite-freshness-<owner_repo>`
lists each held pull request that no refresh will free, with its move:

| The alert says | Do |
|---|---|
| open child pull requests | rebase and push the whole stack together; the lane never pushes a parent under its children |
| refreshed 2 times already | update the branch, wait for its suite run, and merge by hand |
| 3 refreshes failed | update the branch by hand, resolve any merge conflicts, verify the changed files and push |
| push the branch to get a new suite run | push it; the run names no commit or no pull request, or another head or pull request |

A green run on the pushed head that answers for the tip also answers the hold, and
the lane merges.

**The limit.** Two pull requests that share no file can still break a suite
together, for example a changed function and a new caller elsewhere. This check
does not see that, and the trial sees it only for a suite in the fast tier. The
hosted suite run on `master` after the merge finds the rest.

### Trial merge gate

After every cheaper candidate gate passes, and the suite run is fresh, the
engine lane reads master's tip
from GitHub, fetches that exact commit and the candidate head into the owned
reading clone, and builds their tree with `git merge-tree --write-tree`. It
runs the fast tier from that synthetic merge tree under one 300-second budget,
then re-reads master's tip and refuses a stale tree if it moved during the run.
A head with a trial is assessed once more right before each merge request, a
stack member's asynchronous one included, since a request pins the head and
nothing else. That assessment reads every candidate gate, the failed suite run,
the open suite incidents and, last, the tip. Any of them that
changed against the trial or cannot be read refuses the head for this run, with
no `merge-failed` and no count toward the refusal hold, and the next assessment
starts over. The kill switch and the 300 seconds are checked after all of it, and
only the launch of the merge command follows, for each request of any head. A stop
set during those reads still counts, and so does the time they took. A command
that has started, or an asynchronous request GitHub has accepted, runs to its end.
`FLEET_AUTOMERGE_TRIAL=on` is the default; `off` skips this gate. A repository
without the fast-tier manifest keeps its existing merge behavior.

The full reading shares the exact-tree record store above. A record answers a
request only when its `suites` cover every requested suite, so the failed-suite
reads used during collision search never masquerade as a full-tier result. A
second assessment of the same head and tip reuses the tree reading, and a
later merge commit with that tree reuses it as the post-merge reading.

A green trial posts the `trial-merge` success status and admits the merge. A
red trial posts failure, refuses the candidate, then checks the head on its
merge base before bisecting master's first-parent commits to the current tip.
It runs only the failed suites and names the first colliding pull request when
one can be attributed. One comment per head and tip records the failed suites
and either the collision or why it could not be named. A finished search is kept
for its head, tip and failed suites, also when heads share one merged tree, and
is not repeated; a search that ended in an error is. A status equal to the one last posted on the head is not posted
again. An unread trial refuses
without posting a status; its channel-wide consecutive-attempt counter and
`trial-merge-unread-<repository>` alert are separate from the post-merge
reading's counter and alert. A usable reading clears them.

The lane merges nothing without the status, so a refused status write refuses
the head too. Three in a row, on any heads, write the
`trial-merge-status-unread-<repository>` alert with the refused request and
GitHub's answer, and the next accepted write clears it. The usual cause is a
GitHub App without `Commit statuses: write`.

A head held after refusals by GitHub (§ Transient failures and clearing) takes
no trial and gets no status until the hold clears. A head under a workflow hold
still takes one, because its outcome waits for a trial that passes.

Only the synthetic commit is made under the trial's own Git identity. The suites
run without it, as they do in the hosted run and in the post-merge reading.

A suite the trial fails is first read on the tip alone: one that fails there is
`master`'s failure, not the head's. The lane reads `master` only after its own
merges, so a merge made any other way can leave the tip broken with no incident
open. The lane then takes the tip's full reading, which opens the incident, and
refuses the head for this run with a reason that names `master`; the next run
can merge through the incident (§ Merging through a suite incident). A failing
suite the full reading does not answer for, such as one outside the tier, is
delivered to the incident by name. Its record stays with the named-suite
readings, and a failed delivery is retried on the next assessment; three in a
row write the `suite-incident-unread-<repository>` alert. An open incident may
have only some of the tip's failures, or have replaced one that had them, so
the lane reads what the open one says, delivers the others before a head merges
through it, and refuses the head while it cannot. The assessment before each
merge request refuses a head that shares a failure when the open incidents are
no longer the ones that were checked. A failure whose incident was closed with
the tip still broken opens a new one. No failure
status, comment or collision search covers a suite the tip fails; any other
failed suite is the head's as above. A tip that cannot be read makes the trial
unread. A PR that closes an open incident is not compared: it has to pass every suite.

The ordinary check-rollup gate ignores the status context because this last
gate owns it; only a red trial's failed status routes the head to its author
through R12.

`--dry-run` runs no suite and writes nothing. It reports a cached trial for the
exact head and tip when one exists, otherwise `trial: not taken`, and likewise a
comparison on record, otherwise `suite run not compared with master`.

### Superseded suite run

A suite run tests the head merged into the `master` of its day, so a break on
`master` turns it red with nothing wrong in the head, and the head keeps that
run until something pushes it. Gate 4 passes a failed `fleet-tests.yml` run
when all of these hold:

1. It is the newest run of that workflow on the head, the only failed check is
   its suite job (`SUITE_JOB`), and every other check is green by gate 4's rule,
   `all-checks` and `trial-merge` aside.
2. It names its failed suites in a well-formed annotation. A run that stopped
   early because a suite changed the checkout read only part of the list, so it
   does not count. Neither does one naming a suite that failed `--check-reads`
   alone: no reading on the host runs that check.
3. Each named suite also fails at the base that run tested, which the run's
   checkout line names. `master`'s hosted run answers when it is on the base,
   or on an ancestor whose reading carries forward to it
   (`GateReader.reading_at`). A red run on a later commit does not: it may be
   red for a reason the base never had. With no hosted run, the lane runs the
   named suites on the base commit in the reading clone.
4. The trial of the head on `master`'s tip passes the fast tier and each named
   suite. A named suite outside the tier is run on the trial tree as well. One
   the runner skips has not passed, though the runner exits 0: the trial is
   unread. So is one that hangs there.
5. The `all-checks` verdict, computed as gate 4 computes a pending one but with
   that run counted as passed, is `success`.

Together 3 and 4 are the evidence a new head's green run would give, without a
push. A pull request under a suite-freshness hold is the exception: it needs the
green run itself. They are read after gates 5 to 9, and the trial last. Host and hosted
readings are compared by suite name, because a failure's identity differs
between hosts. Anything unreadable refuses, and so does a lane with the trial
off. A refusal keeps gate 4's reason and adds the condition that failed.

A rerun keeps its run id and can name other suites, so the last read before the
merge compares this evidence with what the trial was taken for. Any difference
refuses the head for this run, a red run that turned green included; the next
assessment starts from the new state.

Named-suite readings live in their own records beside the trial index, one per
suite, never in the tree's record: a few suites must not pass for a full
reading. A tree's full reading does answer for the suites it lists as passed or
failed; one it skipped, or a record that lists no passes, is read by name. A
failure counts only when a second run repeats it.

**A suite that hangs.** A named suite gets at most 180 seconds
(`SUITE_LIMIT_SECONDS`) of the 300-second budget, so its runner can still report
the timeout. A busy host makes a healthy suite slow, so a timeout that only the
host saw is no reading. It is a failure when `master`'s hosted run on that exact
commit is completed, red, and names the suite in a well-formed list. A name given
only for an undeclared read or a changed checkout does not count. A hosted run is
never taken from another commit, so a hang on a trial tree is always unread.

- The record says `timeout`, never `fail`. The hosted run is asked each time the
  record is used, and once more before each write that rests on it: the incident's
  post, the trial status, each merge request. That is the last read before the
  write, and the run's own state is the last part of it. Before a merge request
  one GitHub answer follows it (`LAST_READ_QUERY`), which shows that run again
  together with `master`'s tip and the labels (§ Merge holds). All three so held at
  one moment, and neither a hold nor a rerun can arrive while the other is read. The
  run has to be the one that was read, unchanged, with no newer one on the tip; an
  unfinished one has to be unfinished still. That answer lists the workflow's newest
  100 runs of all branches together, so the lane notes the newest run of any branch
  before it reads the tip's run for the last time. A page that does not reach back
  past the noted run may lack a newer run on the tip, and refuses the merge.
  A rerun that starts or turns green therefore stops the merge, even when an earlier
  run on the trial tree passed the suite. One that turns red after the trial stops it too, up to the
  merge request: the last read covers every named suite the trial compared with the
  tip, not only the ones that were shared. The next run tells the incident first.
  GitHub has no conditional write, so a rerun or a hold between the last answer and
  the write is not seen.
- The host's own records are read right after GitHub's last answer. Another reader can
  replace a hang with a pass once its hosted run is withdrawn, or while GitHub
  answers, when its own run began before the hosted one failed. So a shared failure
  that is no longer on record, or not for the same hosted run, stops the write. A
  failure of the tip that was not shared stops it only when a new comparison would
  share it. One whose hosted run does not name the suite says nothing about a head
  that passes it on the trial tree. While an incident is open and the hosted run is
  unfinished, the comparison reads such a suite on the tip first, so a hang there
  that no hosted run confirms yet stops the merge.
- A record that is gone or cannot be read is no pass. The check before a merge
  request compares from records alone, so it refuses when the trial itself has none,
  or when a suite that the tip's hosted run fails has no reading on the tip. The next
  run takes what is missing.
- A recorded timeout costs no run for an hour (`TIMEOUT_RETRY_SECONDS`). It turns
  into a failure as soon as the hosted run confirms it. After the hour an
  unconfirmed one is run once more; a confirmed one is not. One suite on one tree
  so costs at most one 180-second run an hour, whichever tool reads it: the lane
  and the culprit search hold different locks, so each suite on a tree has a lock
  of its own. A second reader waits for the first inside its own budget, then uses
  its record.
- A run that had less than 180 seconds says nothing when it times out, and is not
  recorded. The repeat of a plain failure does count, whatever time it had.
- A hosted run that cannot be read refuses as unreadable, not as a disagreement.

### Re-run of a cancelled required check

GitHub reports a run as cancelled when its concurrency group replaces it, and
also when a job passes its `timeout-minutes`. A head whose every run of a
required check ended that way waits for a run that nothing starts. The lane
re-runs the newest one (`rerun_cancelled`).

**When.** In `--auto` only, at the check gate, so every gate above it has
passed and none below it is read. The lane must be on for `all`. Everything on
the head short of green is a cancelled check that GitHub requires on `master`
(the branch record lists them), a pending `all-checks` aside. The run is the
newest `pull_request` run of its workflow on the head, is on its first attempt,
and can belong to this pull request alone (`pull_of_run`). No run on the head is
queued or running, by its checks and by GitHub's list of its runs: a run has no
check before its first job. An older green run does not answer for the cancelled
one, because a re-run reads afresh.

**Once, for all hosts.** GitHub's call takes no condition, and a lane lock or
ledger covers one host. The limit is one call for each head and workflow. The
ref `refs/fleet/rerun/<head sha>/<workflow file>` in the engine repository holds it
(`fleet_rerun_reservation.py`), pushed with an empty expected value, so that
only the first writer succeeds. It points at a blob with the pull request, the
run, the host, the time and a nonce. Nothing in the fleet moves or deletes the
ref. Other repositories get no re-run.

**Each workflow by itself.** The head is judged once in a tick, before any
reservation. The lane then takes its cancelled workflows one after another, by
path, in the same tick. It passes over one that already has a reservation on
this head, whoever made it and whatever became of it. When the head's
reservations cannot be read, it makes none in that tick.

After a reservation the lane reads the pull request, the workflow's checks and
runs on the head and the run itself again, and the kill switch at the launch.
Any change, or no answer, means no call. Nothing it reads of another workflow
withholds the call: not a check, a run or a reservation, and not a failed read of
one. Two re-runs of different workflows may be in progress on one head, because
each required workflow has a concurrency group of its own, so a re-run cancels
only a run of its own workflow.

One reservation allows one call, whatever becomes of it. A refused call, a lost
answer and a crash are not retried, and hold no other workflow. The digest then
hands the head to the owner.

**What can still follow the last read.** Each of these costs one lint run, and
none reads as green without a passing run.

- A push or an edit: the re-run can cancel the run that replaced this one. A new
  head has a reservation of its own. On the same head the digest hands over.
- A person's re-run that finishes first: the lane's call adds an attempt.
- A person who deletes the ref allows one more call for that head.

The App holds write access to Actions for this one call. Nothing else may use it.

### Merging through a suite incident

While every open `fleet:master-red` incident is for `fleet-tests.yml`, by the
marker in a body the fleet wrote, a PR that closes none of them still merges
when its trial fails no suite that `master`'s tip passes. The lane reads the
suites the trial fails on the tip itself and refuses for any that pass there,
naming them; the collision search and the comment cover those suites alone.
Condition 4 above then reads: passes each named suite, or the tip fails it too.
A PR that closes any open incident is judged as before, on a green trial.

A hang on the tip that the hosted run confirms is such a failure (§ Superseded
suite run). On the trial tree nothing can confirm it, so the lane reads the tip
first for each named suite that the tip's hosted run fails, and for every named
suite while that run is unfinished and an incident is open. One the tip fails is
shared, and is not run on the trial tree. The log line, the trial status and the
audit comment then say that the suite timed out on the host, and name the hosted
run.

The trial vouches for suites and nothing else, so while an incident for any
other workflow is open, or one whose workflow cannot be read, no PR merges
through a suite incident: only a PR that closes an open incident merges, on a
green trial. A suite fix can therefore merge while `master` is red in another
workflow. A fix for that workflow whose trial fails the suites `master` fails
can then pass once the suite fix is in.

`FLEET_AUTOMERGE_MASTER_RED=through` is the default. `hold` gives gate 8 without
the exception: any PR that closes one of the open incidents passes it, and no
other. With the trial off, no PR merges through an incident.

The lane counts GitHub refusals per PR head in one record per PR at
`$FLEET_STATE_DIR/automerge-latch/<owner_repo>.<pr>.json`. The third refusal
holds the head, so GitHub's timeout wording receives two more attempts but an
unknown standing refusal cannot loop forever. A permission refusal whose
error contains `Resource not accessible by` holds immediately. Another merge
in the repository releases that immediate permission hold, because it may
prove the App's access changed, but preserves its count; a three-refusal hold
is never released by another PR's merge. Later `--auto` runs silently skip a
held head after assessment and before the merge call. `--dry-run` still lists
a counting head as mergeable, and lists a held head as refused with its count
and start time.

### A refusal for want of the `workflows` permission

An app without the `workflows` permission may merge a pull request when every
workflow file in the merge result already exists, byte for byte, on some
branch of the repository. GitHub documents this for the OAuth `workflow`
[scope](https://docs.github.com/en/apps/oauth-apps/building-oauth-apps/scopes-for-oauth-apps)
and holds the app to it too. So a pull request that edits a workflow file
merges as long as `master` has not changed that file since it branched; when
both did, the merge would write content no branch holds, and GitHub answers
`refusing to allow a GitHub App to create or update workflow`. A later attempt
on the same head gets `the base branch policy prohibits the merge` from the
`gh` client.

`workflow_holds` reads such refusals from the ledger, so the lane and
`fleet-decisions` agree on them. The first one holds the head, whatever
ordinary refusals came before; it does not count toward the three, and the
policy text counts as the same refusal only on a head that already had the
workflow text. The hold record then carries `workflow_hold: true`, which is
the request `fleet-rebase` answers on the same merger tick:

- **Update.** Where `master` changed one of the pull request's workflow files
  since the merge base and tier-0 may rebase the head (`eligible_shape`), it
  rebases and pushes over SSH. The head now holds the merge result, the auto
  re-review keeps the approval, and the lane merges the new head. At most one
  update a repository a pass, outside the stale-refresh bound.
- **Owner.** An open child, a merge commit in the range, workflow files
  `master` did not change, or three failed updates: no update cures it. The
  answer goes to `$FLEET_STATE_DIR/workflow-update/<owner_repo>.<pr>.json`,
  and the lane's next run records it once as a `workflow-hold` event with
  `outcome: owner`. Only then do the alert and `fleet-decisions` list the pull
  request, as "edits a workflow file; the fleet's app may not merge it".
- **Defer.** Any other `eligible_shape` answer (`not mergeable`, a claim or
  skip label, no approval) passes by itself: no outcome, no counted attempt.

The hold ends when the head changes, when the pull request merges or closes,
or on evidence that the app gained the permission: the lane merges a pull
request whose squash commit changes a workflow file to content its head does
not hold. That appends `workflow-hold-released`, which ends every hold in the
repository recorded before it and takes their refusals out of the count. A
release that proves wrong costs one attempt, and the head is held again.

### Transient failures and clearing

Rate limits, HTTP 5xx responses, requests that never received an answer
(`Get`, `Post`, `Put`, `Patch` or `Delete` against an HTTP(S) URL, or
`error connecting to`) and GitHub's instruction to try the merge again are
transient failures: they neither increment nor reset the count. This includes
transport failures from a stack member's asynchronous `PUT` request. Every
other error is a refusal. The record and any hold clear when the
PR's head changes, the PR is no longer an open approved PR (including a merge
by hand), that PR merges through the lane, or the record is deleted. One alert
per repo, `~/.fleet/alerts/fleet-automerge-refused-<owner_repo>`, lists only
held heads and their latest refusal text (for a workflow hold, the reason
above); it is removed once no hold stands.

Ledger events (JSONL, one object per line, `ts` first): `merge` (`repo`,
`pr`, `class`, `head`, `merge_sha`, `title`, `provenance`, `hold_secs`,
`files`, `areas`, `flags`, `trial_tree`, `trial_duration`; `branch` for
synchronous merges; `superseded_run` with `run`, `suites`, `base` and
`base_reading` when a suite run was superseded; `merged_through` with
`incidents` and the `suites` the tip fails too when an incident was open, plus
`timed_out`, the hosted run for each of them that hung on the host),
`branch-settled` (`repo`, `pr`, `head`, `branch`, `reason`, and the current
`tip` when it moved), `merge-pending` (the `merge` fields less `merge_sha` and
`branch`, plus the request `uuid`), `audit-complete` (`steps`, `nit_closed`),
`audit-error` (`step`, `attempt`, `error`), `merge-failed`,
`workflow-hold` (`head`, `outcome`, `reason`), `workflow-hold-released` (`pr`
and `merge_sha` of the merge that showed it, `files`),
`rollback` (`pr`, `revert_pr`, `merge_sha`, `revert_merge_sha`),
`rollback-scan-incomplete` (`query`, `read`, `recorded`). `areas` is the
change's top areas by file count (`engine/<module>`, `scripts/fleet`, …, at
most four); `flags` holds `fleet-control` when a path is under `.claude/`,
`.github/`, `scripts/fleet/`, `docs/agents/` or `docs/design/objectives/`,
and `instructions` when a `CLAUDE.md` or `AGENTS.md` changed.

## Rollback oracle

A rollback is a merged, master-based GitHub revert PR whose title begins
`Revert "` and whose body contains `Reverts <slug>#<auto-merged PR>`.
`fleet-automerge --reconcile` joins such PRs to merge events and appends one
`rollback` per auto-merged PR, idempotently (a second revert of the same PR
adds nothing); a lookalike title without the backlink,
or a backlink without the title, does not count. A manual rollback must carry
the backlink to count. The search is bounded below by the oldest unrolled
merge (`merged:>=` that day, less one) and reads up to GitHub search's
1000-result ceiling; a scan that reaches the ceiling still records what it
found, then appends `rollback-scan-incomplete` and exits 1.

## Reporting

`fleet-digest-tick` runs the reconcile pass for each repo, pins the ledger
end, runs
`fleet-decisions` (which renders `## Auto-merged since last digest` from the
tick's cursor to that end and moves nothing), and advances
`~/.fleet/digest/automerge-cursor` only after the digest lands, so every
merge and rollback renders in exactly one successful digest. The section
rolls the merges up by largest area, names the ones flagged `fleet-control`
or `instructions`, and gives each merge's file count and areas.

Where the lane serves a repo, `fleet-decisions` also reads each approved PR
against the lane's account, label and red-master predicates: one the lane
takes is listed under `## Merge queue: auto-merging` and leaves the count of
decisions waiting; one it leaves alone stays in the queue with the reason
(another account, a fork, smoke owed under `wait`, an open red-master tracker
that holds the PR). It reads the complete ledger independently of the
digest cursor. When the newest current-head lane event, ignoring transient
failures, is a `merge-failed` refusal, the PR instead returns to the owner's
ready count with GitHub's text; a later `merge-pending` makes it the lane's
again. A workflow-permission refusal is read apart: while its branch update is
due the PR stays under auto-merging, and once the ledger holds its `owner`
outcome it is ready for the owner with that reason in place of GitHub's text.
This applies under a red master and a narrower enabled class, while a
lane that is off, stopped or not serving the repo changes nothing. That
reading names a PR as the lane's only under `all`, since the digest does not
compute path classes; `fleet-merge-preview` is the lane's own partition. Whatever the lane's
state, a PR opened by another account or from a fork is listed under
`## Outside pull requests` and counted as waiting: no fleet lane merges it.

With trials enabled, the digest also reads the [suite run hold](#suite-run-freshness)
for each approved PR the lane serves. An unanswered owner action puts the PR
under **held** with its reason and the recorded action, even if a workflow
update is pending. After a push, the digest names the original head and reason
and waits for a green run on the current head. An unreadable record holds only
that PR. Answered holds and refreshes left to the fleet do not change the queue.

A head with a cancelled check is held with a line that says who acts. The digest
reads the head with the lane's own classifier (`GateReader.cancelled_runs`) and
the reservation. It leaves the head to the lane for two hours after the head's
last run ended, and for ten minutes after a reservation. Past those, or when this
host's ledger holds a refusal, it names the run for the owner to re-run by hand.
A cancelled run other than the reserved one gets that command only when GitHub's
run list shows that it is the later of the two.

On GitHub, `is:pr is:merged label:fleet:auto-merged` is every merge the lane
made. `fleet-health`
reports `enabled`, `repos`, runs, refusals, merges, rollbacks and partial
audits for its window (audit events pair per repo and PR) and warns on a
rollback, an incomplete audit, or a rollback scan that hit the search ceiling
(the rollback count may then be low).

## Rollout and widening

Merging the implementation enables nothing. The lane's `gh` calls run under
the dispatcher's identity, the fleet's GitHub App where one is configured
([`FLEET-RUNTIME.md`](../agents/FLEET-RUNTIME.md) § GitHub App), so before
the first enablement the App needs **Contents: read & write** (the squash
merge and the branch delete) and **Commit statuses: read & write** (the
`trial-merge` result); without them every attempt lands as a
`merge-failed` event and nothing merges. The human reviews the operator
dry-run (`fleet-merge-preview`), then sets `FLEET_AUTOMERGE_CLASSES`. A
host widening one class at a time reads `fleet-health --since 7d` between
steps: zero rollbacks, zero partial audits and no incomplete rollback scan.
A host that sets `all` has made the review verdict the merge decision for
every path except objective files at once; its checks afterwards are the digest's auto-merged
section and the same `fleet-health` reading. The labels are
`fleet:auto-merged` (permanent audit trail; refuses a second pass) and
`human:hold`.

Opting the game repo in is the human's call on each host: run `fleet-labels`
(it syncs both repos, so the game repo gains the two labels; without
`fleet:auto-merged` every audit there ends partial), review
`fleet-merge-preview --repo game`, then set
`FLEET_AUTOMERGE_REPOS="engine game"`. The App permission above covers every
repo its installation selects. A repo with no server-side branch protection
has the lane's gates as its only merge guard.

## Consumers

`scripts/fleet/fleet-automerge`, `fleet-merge-preview` (the role-allowed
`--dry-run`), `fleet_merge_class.py`, `fleet-rebase` (the workflow
branch update and the suite-freshness refresh), `fleet_suite_freshness.py`, `fleet-dispatcher`
(merger tick), `fleet-digest-tick`, `fleet-decisions`, `fleet-health`,
`fleet-labels` / `fleet-state-machine.json`, `.claude/settings.json` and
`fleet_codex_policy.py` (denials), `fleet_merge_hold.py`, `fleet_merge_hold_retire.py` and
`fleet-claim reconcile` R17 (merge holds), `docs/agents/FLEET.md` § Who merges,
`REVIEWER-PROTOCOL.md` (approval is the merge decision for an enabled class),
`CODEX.md` (adapter boundary), `CLAUDE-BASELINE.md` (hard rule).
