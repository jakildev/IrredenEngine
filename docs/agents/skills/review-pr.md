# review-pr — shared flow

Review an open PR, post a structured review, and set the verdict label.

Each repo's `.claude/skills/review-pr/SKILL.md` is a thin wrapper that
points here and answers the delta keys below — most importantly its own
**review checklist**, which is inherently repo-specific
([`docs/design/skill-sharing.md`](../../design/skill-sharing.md)). A step
that needs a repo-specific value names its **delta key** in bold.

---

## Repo deltas this flow needs

| Delta key | What it is | Engine value |
|---|---|---|
| **repo** | The `gh --repo` slug / `gh api repos/<repo>` path. | `jakildev/IrredenEngine` |
| **claim tool** | The fleet claim/release helper. | `fleet-claim` |
| **default branch** | The repo's main branch (step-1c base check). | `master` |
| **review checklist** | The repo's domain-specific review items (step 4). | the engine checklist in the wrapper |
| **acceptance grader** | Optional subagent that grades the PR against the originating issue's acceptance criteria (step 4b). | the `review-acceptance` agent |
| **smoke procedure** | Cross-host/backend validation tagging, if any. | the wrapper's `procedures/cross-host-smoke.md` |
| **re-review procedure** | The repo's re-review expansion. | the wrapper's `procedures/re-review.md` |
| **stacked-review procedure** | Per-PR scoping for stacked PRs. | the wrapper's `procedures/stacked-pr-review.md` |
| **fleet doc** | The repo's fleet reference (model split, reviewer loop). | [`docs/agents/FLEET.md`](../FLEET.md) |

The verdict labels (`fleet:approved`, `fleet:needs-fix`,
`fleet:has-nits`) and the bail labels are shared fleet machinery; a repo
that renames them notes the mapping in its wrapper.

---

## When to run

From a persistent reviewer-loop session polling `gh pr list`, once per
unreviewed PR; or on explicit ask ("review PR <N>", "review the last PR").
Never from inside an unrelated working session.

## Model expectations

- **Sonnet first pass** catches style, obvious bugs, naming, untested
  branches. Anything subtle it cannot confirm (lifetime, concurrency, deep
  invariants, GPU/CPU handoff) ends the body with `Opus recheck required:
  <reason>` (§ "Escalation footer"), the line the verdict tools read.
- **Opus second or sole pass** for core invariants, performance, GPU/CPU
  sync, concurrency, or any Sonnet escalation. Read the prior Sonnet review
  first and focus on what it could not confirm. **fleet doc** "Model split".

## Preconditions

`gh` authenticated; a PR number, URL, or "latest" resolved; you did not
write the code (if the author asks anyway, warn about tunnel vision and
proceed).

---

## Flow

### 1. Resolve the PR and pull its metadata

Read author and human comments before the diff — they mark deliberate
scope and pre-flagged concerns.

```bash
gh pr view <N> --json number,title,body,headRefName,baseRefName,isCrossRepository,author,files,additions,deletions,commits,mergeable,mergeStateStatus,statusCheckRollup,labels
fleet-pr comments <N>
```

The second call prints the conversation, the review summaries and the inline
comments (`--repo game` for the game repo). It withholds what an account
outside the repository wrote, which is not review input
([`fleet-tooling-contracts.md` § Text from outside accounts](../../design/fleet-tooling-contracts.md#text-from-outside-accounts));
never read the thread with `gh pr view --comments`.
`statusCheckRollup` is the checks on the head as the human will see them at
merge; `mergeStateStatus` is `UNSTABLE` while any of them fails or is
still running.
"Latest": `gh pr list --state open --limit 5`, confirm if ambiguous.

### 1b. Bail check, then diff

If the labels include `fleet:semantic-conflict`, `fleet:merger-cooldown`,
`fleet:wip`, `human:wip`, or any `fleet:amending-*`: release and skip
without fetching the diff or posting.

```bash
<claim-tool> review-release <N> <your-worktree-name>
```

`isCrossRepository: true` means the head is in a fork: release and skip the
same way, and tell the human. The fleet does not review, label or check out
a fork's pull request
([`fleet-tooling-contracts.md` § Pull requests from forks](../../design/fleet-tooling-contracts.md#pull-requests-from-forks)).

Otherwise `gh pr diff <N>`.

### 1c. Stacked?

`baseRefName != <default-branch>` means stacked on that branch (a legacy
`Stacked on:` body line is confirmation only, never the signal). Apply the
**stacked-review procedure**, then continue.

### 1d. Churn audit when `mergeable == CONFLICTING`

From the per-file `additions`/`deletions`:

- A file with ≥100 added+deleted lines the body does not mention →
  **Needs-fix** (Blocker if it deletes functions/files that break the
  build): the branch may be silently reverting work that landed after it
  was cut.
- A file neither described in the body nor a mechanical side-effect of the
  claimed scope → **Needs-fix**: acknowledge or rebase it away.

If neither fires, note "CONFLICTING state checked — no out-of-scope files
or oversized churn."

### 2. Check out the branch (read-only)

`git fetch origin <headRefName>` then `git checkout --detach FETCH_HEAD`,
and compare `git rev-parse HEAD` with `headRefOid` from
`gh pr view <N> --json headRefName,headRefOid`. Never `gh pr checkout`: it
wants a local branch of the PR's name, and a stale one in the pool worktree
makes it fail. A failed checkout leaves the old tree in place — report the blocker through the completion contract rather
than testing that tree. Never commit or push from a review.

### 3. Read the diff in context

Read each changed file in full, not just the hunks. Cross-reference new
symbols against existing conventions; a changed shader means also reading
the CPU-side struct that feeds it.

Rank findings. The blocker / needs-fix line is "does the default branch
survive this merge?":

- **Blocker** — build breaks, crash/hang, or on-disk data corruption.
- **Needs-fix** — compiles and runs, but a correctness or perf regression
  that must be repaired before merge.
- **Nit** — style, naming, minor simplification, docs. Truly optional.
- **Praise** — a non-obvious good decision.

Two rules for the findings themselves:

- A finding of the shape "X does this via Y; align with it" requires
  having read Y in the tree; otherwise phrase it as a question. Asserting
  that something does *not* exist (no tracking issue, no label, no
  precedent) requires having run the enumerating command (`gh issue list
  --search` in both fleet repos, `gh label list`, a grep) and saying what
  was searched.
- Grep the diff for `remove when #`, `TODO`, `FIXME` markers referencing an
  issue this PR's body closes — those blocks must be gone before merge.

### 4. Apply the review checklist

Walk the **review checklist** explicitly; confirm or raise each item. If
the PR touches a subdirectory with its own `CLAUDE.md` or `REVIEW.md`,
apply that too — the repo checklist is the baseline, the subdirectory's
rules are the delta.

Reread current checks before the verdict, even after the five-minute lint wait.
Compare failures with the tested base (the parent for a stack). When both
are red, compare the failed suites, never the workflow names: each run's
`fleet-tests failed suites` annotation lists them
(`gh api repos/<slug>/check-runs/<job-id>/annotations`).

- A suite only the head fails is the PR's own: needs-fix, naming the suite
  (REVIEWER-PROTOCOL.md § Nits vs needs-fix: "a CI validator the PR turns red").
- A suite both fail is inherited, unless the run log shows this PR adding a
  new failing assertion to it: name it and do not hold it against the PR.
- A run with no annotation is unread, not inherited: read both run logs, or
  say in the verdict that the red is unread.

Name missing, cancelled and unfinished checks as unread. Ignore superseded runs.
Only a demonstrated regression warrants `fleet:needs-fix`, including a failure
whose workflow passed on the tested base. The merge lane waits for checks.
The exception is a long workflow (`Engine Tests`, `Perf Gate`, `Render Harness
Tests`, `Sanitizer Tests`) on a stacked PR: it builds nothing there (no run, or in a native stack
a run that concluded `skipped`) and builds when the PR is replayed onto
`<default-branch>`. Say the build is **deferred**, neither unread nor passed;
it is no finding. A stacked head with a run of one whose jobs ran (its branch's
workflow files lack the condition) is read as any other run. On a PR aimed at
`<default-branch>`, one the changed files admit with no build on the head is
owed, and the merge lane waits
([`fleet-tooling-contracts.md` § Restarting workflows after a push-before-retarget](../../design/fleet-tooling-contracts.md#restarting-workflows-after-a-push-before-retarget)). A
verdict written from the diff alone, with a red rollup unmentioned, is the
gap that let regressions merge under approval.

For the engine's `baseline-edits` status, use its shared three-way reading:
current green passes, current red is needs-fix, and a missing, pending or
input-stale answer is unread. Never turn the unread state into needs-fix.

### 4b. Grade acceptance against the originating issue

When the repo defines an **acceptance grader** and the body carries `Closes
#N`, dispatch it (Agent tool) with the PR and issue numbers — concurrently
with step 4; it needs step 1's metadata, not your findings. It grades each
planned criterion met / unmet / unverifiable from the PR's `## Acceptance
evidence`. Fold it in as `### Acceptance (issue #N)`: the count of met
criteria, then the grader's row for each criterion graded unmet or
unverifiable (the met rows stay in your context, not on the page). Mirror
every unmet criterion into the top-level `### Needs-fix` (or `###
Blockers`) list — blocking items never live only inside the fragment. Skip
when there is no grader, no `Closes #N`, or no planned criteria.

### 5. Post the review

Post and label as one indivisible action. Write the body to
`.review-body.md` in the worktree root (gitignored; not `/tmp/`). A
dispatched iteration starts without one — `fleet-dispatch-wrap` removes
stale scratch bodies before a fresh launch; in an interactive session
overwrite any previous one rather than `rm -f`-ing it first. With
`FLEET_DISPATCH_ID` set, one command publishes the body and the verdict
(step 5b names `<edge>`; `--head` is the `headRefOid` you reviewed):

```bash
fleet-review-verdict --submit <edge> <N> --head <oid> --body-file .review-body.md --agent <worktree-basename>
```

An interactive human runs `gh pr review <N> --comment --body-file
.review-body.md`, then step 5b's label-only call.

Never `--body "$(cat <<'EOF'…)"` or any `$(...)` (the security gate trips
on backticks). Never `--approve` / `--request-changes` — every fleet agent
shares one account and the API rejects formal reviews on its own PRs;
merging is the human's call.

```markdown
## Review — <title>

**Verdict:** <approve | needs-fix>   (a Blockers section rides on needs-fix)

<one sentence: why this verdict>

### Blockers
- <path:line> — <issue> — <suggested fix>

### Needs-fix
- <path:line> — <issue> — <suggested fix>

### Nits
- <path:line> — <nit>

### Nits (follow-up)
- <path:line> — <wording-tier nit; no amend, no `fleet:has-nits`>

### Praise
- <non-obvious good decision, if any>

### Acceptance (issue #N)
<from the grader's table, when step 4b ran: `7 of 7 met`, then its row for each criterion not met>

### Checked
- <what you ran or read yourself, one line each; an inherited or unread check is named here>

### Test plan the author should run before merge
- [ ] <...>

<!-- fleet-review dispatch=<FLEET_DISPATCH_ID> agent=<worktree-basename> -->
🤖 Reviewed by Claude <model> (review-pr skill)

<first pass only: the closing line from § "Escalation footer">
```

The author test plan names only suites implicated by the diff. A requested
check expected to outlive the tool window uses `fleet-jobs` and cites the
terminal wait contract in
[`FLEET-RUNTIME.md`](../FLEET-RUNTIME.md#long-running-jobs), never a whole-suite
request by default.

Cite `file:line` and a concrete fix for every issue; drop empty sections.
The `**Verdict:**` line carries the verdict word alone (the verdict wrapper
parses it); the reason goes on the line below. A review does not restate
the PR (`commit-and-push` `procedures/pr-body.md` § "What the page is
for"): no paragraph describing what the change does, no row for a
criterion that is met, no account of how the review went. An approve with
no findings is the verdict, its sentence, the acceptance count and
`### Checked` — about ten lines.
The `fleet-review` marker is written only when `FLEET_DISPATCH_ID` is set
(a dispatched fleet reviewer); an interactive human drops it. `--submit`
refuses a body without it.

**The bright line:** a Nit is truly optional. Anything phrased "must
resolve before merge", "the comment and code must agree", "needs to be
reconciled" is needs-fix — move it and drop the verdict. "Approve, but fix
X before merge" is forbidden. Real nits are welcome: author roles address
every nit on approved PRs before landing. An unmet acceptance criterion is
blocking by definition.

### 5b. Set the verdict label

The edges are `verdict-needs-fix`, `verdict-needs-opus-recheck` (sonnet
class, an approve with `Opus recheck required:`, nits or not),
`verdict-approve-nits` (a non-empty `### Nits`), and `verdict-approve`.
`--submit` already applied yours; do not apply it again. An interactive human
runs `fleet-review-verdict <edge> <N>` right after `gh pr review`, without
`--agent`: the tool verifies a review pinned to the current head, then
delegates the swap to `fleet-transition`. A PR carries exactly one of
`fleet:approved` / `fleet:needs-fix`; `fleet:has-nits`
rides on top of `fleet:approved` and covers only `### Nits` (amend-worthy)
— `### Nits (follow-up)` sets no label and rides the author's next PR
(REVIEWER-PROTOCOL.md §"Nits vs needs-fix"). Stale verdict labels are
removed and the stacked-PR gate `fleet:awaiting-upstream-review` is cleared
in the same swap.

### 5c. Cross-host smoke

If the diff touches paths the **smoke procedure** covers, apply it after
the verdict label (it subtracts the author's host).

### 6. Report

PR number, title, verdict; counts of blockers / needs-fix / nits; link to
the review comment; one sentence on the author's next step.

---

## Re-review

"re-review PR <N>", or `fleet:changes-made` on a PR this loop previously
flagged: verify the previously-flagged items against the new commits
*before* running the checklist — the **re-review procedure**.

## Escalation footer

A first-pass (sonnet-reviewer) body ends with one line, on every verdict
(the engine's REVIEWER-PROTOCOL.md § "Review class"):

- At `sonnet` class (`FLEET_ROLE_MODEL`): `Opus recheck not required.` or
  `Opus recheck required: <reason>`. The second starts its own line, where
  verdict replay reads it.
- At `opus` or `fable` class: `Opus recheck not required (reviewed at opus
  class).` The pass is final and stamps its own verdict.

The opus-reviewer writes no such line; its verdict stands.
