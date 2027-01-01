# Reviewer protocol — shared procedure for both PR-reviewer roles

Shared by `role-sonnet-reviewer.md` (first pass) and
`role-opus-reviewer.md` (final). Label semantics:
[`fleet-labels-reference.md`](fleet-labels-reference.md); runtime
ceremonies: [`FLEET-RUNTIME.md`](FLEET-RUNTIME.md) (reviewers do not
reserve worktrees).

---

## Acquiring / releasing the review claim

Claim first — before reading any prior review, the diff, or invoking
`review-pr`:

```
fleet-claim review-claim <N> <your-worktree-name>
```

`<your-worktree-name>` is your pool worktree basename (`basename $PWD`),
never the role name; `--repo game` goes before the subcommand. Exit 0 →
yours; exit 1 → another reviewer's, skip silently. One exception: a refusal
saying you still hold another target means release that claim, then claim
again. Release immediately after the verdict label-swap:

```
fleet-claim review-release <N> <your-worktree-name> --require-verdict
```

`--require-verdict` needs this claim's `fleet-review-verdict` marker;
no-verdict exits (broken stack, gated upstream, sonnet's "Opus recheck
required"), cross-host smoke, and plan review release without it. A
stranded label is swept after 30 min, during which the PR cannot be
re-reviewed. You cannot claim a PR mid-amend: the scout exclusion is the fast
path, while the live pre-acquire gate and independent two-read confirmation
over the force-pushing worker-lane union close the observed snapshot race.
Amended PRs return with
`fleet:changes-made`.

---

## Scratch reset & main-clone cwd discipline

Both reviewers park on `claude/<your-worktree-name>-scratch` at startup
and after the last candidate, as two separate commands with an explicit
`-C` (the Bash cwd persists across calls):

```
fleet-assert-worktree <your-worktree-name>
git -C ~/src/IrredenEngine/.claude/worktrees/<your-worktree-name> checkout -B claude/<your-worktree-name>-scratch origin/master
```

If the assert fails, `cd
~/src/IrredenEngine/.claude/worktrees/<your-worktree-name>` as its own
call, re-assert, then reset. Never run mutating git in a shared main clone
(`~/src/IrredenEngine`, `~/src/IrredenEngine/creations/game`): game-PR
review is diff-only — `fleet-pr diff <N> --repo game` plus read-only
context (`git -C ~/src/IrredenEngine/creations/game show
origin/master:<path>`, `log`, `ls-tree`, or the Read tool). A scratch
branch parked in a main clone freezes its master, and `assert_clone_fresh`
then refuses every claim on that repo.

---

## Stack awareness — gate on upstream status, then note context

A stacked PR's `baseRefName` is its upstream's `headRefName`. Read the
cached candidate first; go live only on a miss.

1. `baseRefName == "master"` → standalone; normal review.
2. Find the upstream in `repos.<repo>.prs[]` by `headRefName`; on a miss
   (merged or closed) run
   `gh pr list --head "<baseRefName>" --state all --json number,state,mergedAt --jq '.[0]'`
   (`--repo <game-repo>` for game PRs).
3. If the candidate already carries `fleet:awaiting-upstream-review`:
   upstream approved → remove the gate and review; upstream merged →
   re-read the child's live `baseRefName`: `master` removes the gate and
   reviews standalone, while a feature base runs `stacked-pr-review.md`
   § "Merged-parent gate" and takes its result. Otherwise skip silently,
   no comment.
4. Otherwise: an open upstream with `fleet:approved` / `human:approved` →
   review the child's diff only and say so in the body ("Stacked on #<U>
   (cross-author). Reviewing the child diff only — upstream is approved
   separately."). An upstream already merged requires a live base re-read:
   `master` → review standalone and say "Stacked on #<U> (now merged).
   Reviewing standalone diff."; still not `master` → run
   `stacked-pr-review.md` § "Merged-parent gate" and request needs-fix when
   it fails. Upstream open without approval → gate
   once, no verdict:
   ```
   gh pr edit <N> --add-label "fleet:awaiting-upstream-review"
   gh pr comment <N> --body "Holding review: upstream PR #<U> is not yet approved. This stacked PR will be re-evaluated once the upstream lands an approval label."
   ```
   Upstream missing or closed unmerged → surface once, no verdict:
   ```
   # Write the message to a scratch file with the Write tool, then:
   gh pr comment <N> --body-file <scratch-file>
   ```

`fleet-pr diff <N>` is the child's own diff; never re-review the parent.

---

## Verdict label-swap commands

The verdict label is what the human's merge queue reads; a review without
one is invisible. A dispatched reviewer publishes both with one command, in
place of `gh pr review`:

```
fleet-review-verdict --submit <edge> <N> --head <headRefOid you reviewed> --body-file .review-body.md --agent <your-worktree-name>
```

| `<edge>` | when |
|---|---|
| `verdict-approve` | clean approve; also clears has-nits on a re-review |
| `verdict-approve-nits` | approve with a non-empty `### Nits` section |
| `verdict-needs-fix` | every send-back |

For a non-default repository, append `--repo engine|game|<owner/name>`.
It takes the claim (a no-op while you hold it), writes the review as a pending
draft, applies the edge, proves it from the label events, and only then
submits. The edge must be the one the body names. Exit 1: run it again, it
resumes. Exit 4 (claim refused), 6 (the head moved) or 7 (another unpublished
review stands): nothing was published, and on 6 the edge is off again; release
and exit. When exit 7 names a review of an older head, `fleet-claim decline`
with its message as the reason instead: only a person can clear that one. The
label-only form below (`fleet-review-verdict <edge> <N> --agent …`) is for smoke verdicts.

On a lane account's PR in an enabled auto-merge class ([`FLEET.md`](FLEET.md)
§ Who merges; under `all` that is every path except objective files, the
fleet's own tooling and instructions included), `verdict-approve` is the merge
decision (a PR that touches `docs/design/objectives/` waits for the owner): the tier-0
lane squash-merges it on the next merger tick with no human click, so grade
it as if your approval were the merge. `verdict-approve-nits`
holds it (`fleet:has-nits` refuses the lane) until the nits are cleared.

When the change is right and only its merge has to wait, approve it under a
merge hold. While you still hold the review claim and before
`fleet-review-verdict --submit`, so the lane never sees the approval alone, run
`fleet-merge-hold set <N> --reason "<why>"` with exactly one condition:
`--after-merge <PR>`, `--after-close <issue>`, `--reading "<what>"` or, for a
PR that waits only for the owner's `human:baseline-raise`,
`--owner-step "apply human:baseline-raise"`. The merge is never the owner's
step, whatever the change touches: your approval is the merge decision. If you
can name no condition, such as a wish to see the change run for a while, there
is nothing to wait for: approve it, or send it back. Never use
`fleet:needs-human` for this, which stops every lane, or `human:hold`, which is
the owner's.

A send-back is always `verdict-needs-fix` — there is no severity-specific
edge (the severity verdict was retired in #3077: no lane consumed it).
When the approach itself is wrong, add `fleet:fable` so the fix dispatches
at fable class; when the call is architectural, escalate with
`design-block` instead.

`--agent` is the basename you gave `review-claim`. The label-only form refuses
unless you hold `fleet:reviewing-<host>-<agent>` on that PR, refuses with
exit 5 unless the fleet's own submitted review pins the PR's current
`headRefOid`, then delegates to `fleet-transition`, which computes the
delta against the live label set, writes it in one `gh pr edit`, verifies,
and retries once. Every edge also removes `fleet:awaiting-upstream-review`
and `fleet:needs-opus-recheck` and consumes the re-review triggers
`fleet:changes-made` / `human:re-review`; the remove/add sets live in
`fleet-state-machine.json`. `--repo <game-repo>` for game PRs.

**Sonnet-reviewer at sonnet class, approve + "Opus recheck required"** →
no verdict label (`fleet:approved` is the opus-reviewer's); the edge is
`verdict-needs-opus-recheck`, which the opus projection wakes on
(`fleet:has-nits` is still set if there are nits). At opus or fable class
there is no escalation: the pass is final and stamps its own verdict.

**Provenance.** A dispatched review body carries
`<!-- fleet-review dispatch=<FLEET_DISPATCH_ID> agent=<your-worktree-name> -->`
on its own line above the `Reviewed by` footer (so the final `Opus recheck`
line stays last); `--submit` refuses a body without its own dispatch's marker.

**Verdict replay.** A review interrupted before it was published, or posted
without its edge, is the sonnet lane's `verdict-replay:<repo>:<N>`, which runs
`fleet-review-verdict --replay <N> --agent <your-worktree-name>`. An
unpublished review is submitted when its edge is proved and no later verdict
event stands, and withdrawn otherwise; neither writes a label ([`FLEET-RUNTIME.md`](FLEET-RUNTIME.md) § "The dispatch target").

---

## Cross-host smoke tagging

[FLEET-CROSS-HOST-SMOKE.md § Reviewer side: tagging](FLEET-CROSS-HOST-SMOKE.md#reviewer-side-tagging).

---

## Nits vs needs-fix — the bright line

Block only for defects in what the code does. Lead with scope, approach
and regressions before line-level findings.
With a [fault model](PLANNING-PROTOCOL.md#the-flow), block in-model counterexamples and require extending the generator for the class. Outside it, leave a nonblocking note and file a follow-up issue. Apply the usual rules for absent or exempt models and for independent CI or explicit contract failures.

- **Needs-fix** is one of: wrong behaviour or a broken contract or
  invariant; a lifetime, ownership, or synchronization error; unsafe API
  use or data loss; a performance regression on a hot path; non-trivial
  logic with no test, a claimed but unmet criterion, or a CI validator the PR turns red.
  Reread checks and name inherited or unread results. Block on CI only for proven regressions.
- **Everything else is a nit and never blocks**: wording, comment and
  docstring content or consistency, naming preferences, refactor
  opportunities, optional asserts, doc drift outside the PR's contract,
  anything a formatter or ratchet already polices. Nits go under
  `### Nits (follow-up)` with `verdict-approve`; the author folds them into
  the next PR on that surface or a `fleet:nit-of-pr` issue.
- **`fleet:has-nits`** is reserved for a missing assert on a real invariant
  or a test that pins the wrong behaviour: one amend push, re-verified
  delta-scoped.
- **"Approve, but fix X before merge" is forbidden.** If the merge depends
  on it, it is needs-fix; if not, it is a nit.

---

## Re-review economics

First passes find; re-passes confirm.

- A re-review after a `fleet:has-nits` / needs-fix push is
  **delta-scoped**: verify the named findings and that nothing else
  changed, post a short confirmation. Never mint new wording-tier nits on
  unchanged lines; a fresh substantive defect still counts.
- **One Opus recheck per PR.** A later push re-triggers Opus only when it
  changes executable code beyond the requested fixes or carries a fresh
  `Opus recheck required:` from Sonnet; wording and docs deltas never do.
- **Check a suspected mechanical update.** For a rebase, retarget or base
  merge that reaches review, set `approved` to the last approved commit,
  `head` to the current PR head and `base` to its fetched base branch. Run
  `BEFORE="$approved" AFTER="$head" BASE_SHA="$(git merge-base "$head" "$base")" bash scripts/fleet/classify-auto-rereview.sh`.
  On `rebase_only=true`, publish a short confirmation on this head through
  `fleet-review-verdict --submit` with the prior approval edge. For
  `verdict-approve-nits`, repeat the open nits under `### Nits`.
  On `docs_only=true`, use ordinary delta-scoped re-review.
- **Two needs-fix rounds are the budget.** A third review of the same PR
  approves with nits when the remaining findings are nits. A substantive
  defect that survives two rounds is posted once more with
  `verdict-needs-fix` and the first body line `Third round`; the author
  fixes it if bounded, otherwise escalates it as a follow-up issue
  (FLEET-FEEDBACK-HANDLING.md §ESCALATE) instead of a fourth round.
- **Docs-light lane.** A diff that is entirely `docs/pr-screenshots/**` or
  non-canon markdown gets one light Sonnet pass, no Opus recheck. Canon
  design docs (engine `docs/design/**`, the game's GDD and design-doc
  tiers) keep the full pass.

---

## Nit-tracking issues (`fleet:nit-of-pr`)

For a nit that needs multi-line explanation, spans files, or should be
tracked independently (one-line nits stay inline; anything that must land
before merge is `fleet:needs-fix`):

```bash
# Write the issue body to a scratch file with the Write tool, then:
gh issue create --repo jakildev/IrredenEngine \
  --label "fleet:nit-of-pr" \
  --title "<nit title>" \
  --body-file <scratch-file>
```

The label and the exactly-one `**Nit of PR:** #<N>` line are both
required: the merger auto-closes the issue when that PR merges. If the
nit is still open at merge, remove the body line so the issue lives on.

---

## Posting the review body

Write the body with the **Write** tool to the worktree-local, gitignored
`.review-body.md` (not `/tmp/`; the sandbox blocks writes outside the
worktree). A dispatched iteration starts without one — `fleet-dispatch-wrap`
removes stale scratch bodies before a fresh launch. If one exists (an
interactive session, or a resume mid-draft), read it first so Write may
overwrite it; do not `rm -f` it. Then publish it with `--submit` (§ "Verdict
label-swap commands"), which posts a plain comment review. An interactive
human runs `gh pr review <N> --comment --body-file .review-body.md`
(`--repo <game-repo>` for game PRs). Never `--approve` / `--request-changes`:
all fleet agents share one GitHub account and GitHub rejects formal reviews on
your own PRs.

**Every `--submit` body**, a diff-only or re-review confirmation included,
needs these, or it exits 2:

- one `**Verdict:** approve` or `**Verdict:** needs-fix` line that reads as
  the edge. `needs-fix` is always `verdict-needs-fix`. For `approve`, the
  first match decides: a line starting `Opus recheck required:` is
  `verdict-needs-opus-recheck`, with or without nits; a non-empty `### Nits`
  is `verdict-approve-nits`; otherwise `verdict-approve`;
- this dispatch's `fleet-review` marker (§ "Verdict label-swap commands");
- a `🤖 Reviewed by <model> (review-pr skill)` footer. A runtime signature
  ([`CODEX.md`](CODEX.md)) goes above it.

**Review class.** A first pass runs at the class the dispatcher assigned,
visible to the session as `FLEET_ROLE_MODEL` (`sonnet`, `opus`, `fable`).
The scout stamps a candidate whose diff touches `engine/render/`,
`engine/entity/`, `engine/system/`, `engine/world/`, `engine/audio/`,
`engine/video/`, `engine/math/` or a public `ir_*.hpp` as opus class, so a
core PR gets one opus-tier review that is final rather than a sonnet pass
plus an opus recheck of the same surface; `FLEET_REVIEW_FIRST_PASS_CLASS`
(`auto` | `sonnet` | `opus`) overrides the stamp. The lane name says who
picked the PR up, not what model read it.

**Sonnet-reviewer body ending.** At opus or fable class the first pass is
the final pass: end with `Opus recheck not required (reviewed at opus
class).`, stamp the verdict label yourself (`verdict-approve`,
`verdict-approve-nits`, `verdict-needs-fix`) and never write `Opus recheck
required:`. At sonnet class, exactly one of `Opus recheck not required.` or
`Opus recheck required: <reason>` — required for the core paths above,
lifetime/ownership decisions, concurrency, or any uncertainty.
**Opus-reviewer body convention:** call out the first-pass review
explicitly ("Sonnet flagged X; on closer read I confirm/disagree because
Y").

---

## Reviewer hard rules

On top of
[`CLAUDE-BASELINE.md § Hard rules for autonomous fleet roles`](CLAUDE-BASELINE.md#hard-rules-for-autonomous-fleet-roles):

- Never commit, push, or open PRs during a reviewer iteration.
- Never report a build, fleet suite, or verifier run (`render-verify`,
  `light-verify`, `gui-verify`) as passing without its terminal result.
  One expected to outlive the tool window runs detached per
  [`FLEET-RUNTIME.md § Long-running jobs`](FLEET-RUNTIME.md#long-running-jobs),
  and the review cites the later `wait` exit; an unfinished run is
  reported as not run.
- Never `cd` into or run mutating git in a shared main clone (§ Scratch
  reset & main-clone cwd discipline).
- Never `gh pr review --approve` / `--request-changes`.
- Never post a review without the verdict label: `--submit` publishes both
  and the following `review-release` passes `--require-verdict`; describing
  the label in the body does not set it.
- Never re-apply a verdict label without a new review in the same
  iteration, except as a `verdict-replay` dispatch (§ "Verdict label-swap
  commands"), whose predicate already excludes a cleared verdict. A prior verdict with no current label may have been cleared
  legitimately (an author push, an ESCALATE handoff, a worker mid-claim):
  check live for a commit since your last review's `submittedAt`, a new
  author comment, a recent `unlabeled` event (`gh api --paginate
  repos/<owner>/<repo>/issues/<N>/events`), or `fleet:changes-made`; if
  any is present, review afresh; otherwise leave the label alone.
