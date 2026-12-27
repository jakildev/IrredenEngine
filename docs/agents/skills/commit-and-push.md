# commit-and-push — shared flow

Stage, commit, push a feature branch, and open a PR against the repo's
default branch. Never commit to the default branch. Invoke on a publication
request or under the repository’s standing publication instructions. See
[interactive Codex sessions](../../../AGENTS.md#interactive-codex-sessions).

For interactive Codex Desktop work on Windows, use a ready-for-review PR
unless the user limits publication. Run
`fleet-assert-worktree <name>` in the assigned linked checkout. Keep the
normal checks and hooks enabled. Never set the main-clone override.

Each repo's `.claude/skills/commit-and-push/SKILL.md` is a thin wrapper that
points here and answers the delta keys below
([`docs/design/skill-sharing.md`](../../design/skill-sharing.md)). A step
that needs a repo-specific value names its **delta key** in bold.

---

## Repo deltas this flow needs

| Delta key | What it is | Engine value |
|---|---|---|
| **repo** | The `gh --repo` slug. | `jakildev/IrredenEngine` |
| **default branch** | The PR base in the common case. | `master` |
| **remote** | Git remote pushed to. | `origin` |
| **branch prefix** | New feature-branch prefix. | `claude/` |
| **worktree-assert command** | Fails if you're in the shared main clone. | `fleet-assert-worktree` |
| **claim tool** | The fleet claim/stack helper. | `fleet-claim` |
| **simplify skill** | The repo's pre-commit quality skill. | `simplify` |
| **scope vocabulary** | Commit-title scope prefixes. | `render:`, `engine/voxel:`, `game/nav:`, `build:`, `docs:` |
| **visual-file globs** | Paths whose change requires screenshots. | `engine/render/`, `engine/prefabs/irreden/render/`, `*.glsl`, `*.metal`, `creations/demos/*/src/**`, `creations/demos/*/main*.cpp` |
| **screenshot skill** | The repo's screenshot-capture skill. | `attach-screenshots` |
| **capture-exists check** | Exits 0 when this branch's captures are already published. | `fleet-media-push --exists docs/pr-screenshots/<branch>` |
| **info-isolation check** | The cross-repo leakage scan. | `docs/agents/CLAUDE-BASELINE.md` §"Cross-repo information isolation" |
| **co-author trailer** | The commit trailer. | `Co-Authored-By: Claude <noreply@anthropic.com>` (exact form per the harness system prompt) |
| **procedures** | Repo-specific step expansions. | the engine wrapper's `procedures/*.md` |

---

## Preconditions

- You are in your own worktree: the **worktree-assert command** exits 0
  (human-only override `FLEET_ALLOW_MAIN_CLONE=1`).
- `git rev-parse --abbrev-ref HEAD` is not the **default branch**.
- `gh auth status` succeeds.
- `git status` shows something to commit.

## Mode detection

Priority order; first match wins. The modes are mutually exclusive.

1. **Fleet stack mode** — `<claim-tool> stack-pr-state <worktree>` reports a
   stack claim. One PR per task, chained by `--base`. **procedures**
   `fleet-stack.md`.
2. **Cursor stack mode** — `git config branch.<name>.cursor-stack-base` is
   set (written by `start-next-task`). The PR targets the parent branch.
   **procedures** `cursor-stack.md`.
3. **Single-task mode** (default) — base from `<claim-tool> claim-base
   <issue#>`: the **default branch** for a normal claim or plain human PR,
   the blocker's branch for a stackable claim. **procedures**
   `stackable-on.md`.

---

## Flow

### 1. Gather state

```
git rev-parse --abbrev-ref HEAD
git status
git diff --stat
git diff
git log --oneline -10
```

### 2. Feature branch

On the default branch: `git checkout -b <branch prefix><area>-<topic>`
before staging. Fleet stack mode: `<branch prefix><task-id>-<short-topic>`
off `<claim-tool> stack-base <agent> <task-id>`. Already on a feature
branch: keep it.

With a fleet claim the branch name must encode the claimed issue number —
the claim-liveness matcher ties the open PR to the issue by it, and an
unmatched claim gets judged abandoned and re-worked. The issue number
comes from the claim, not from any lookup:

```bash
<claim-tool> [--repo <ns>] branch-check <issue#>   # exit 0 = ok, 1 = mismatch
git branch -m claude/<issue#>-<short-topic>        # on mismatch, before step 7
```

Skip for a plain human PR with no claimed issue.

### 3. Pre-commit checks

In this order:

- **Rebase guard** (**procedures** `rebase-guard.md`) if the branch was
  rebased this session.
- **Screenshots.** If `git diff --name-only <remote>/<default-branch>...HEAD`
  matches a **visual-file glob** and the **capture-exists check** exits
  non-zero, run the **screenshot skill** first. It publishes to the repo's
  media branch, never to this branch, so nothing screenshot-shaped is
  staged here. Docs/tests/mechanical/build-only diffs skip this.
- **info-isolation check** over staged paths and the PR-body draft.
- Python under `scripts/`: `ruff check --fix scripts/` then `ruff check
  scripts/` must exit 0 (CI-gated; `docs/agents/BUILD.md` §"Pinned
  development tools").
- The **simplify skill**, for every diff type. Afterwards re-run `git
  status`; a clean tree means stop and report.
- When the repo has `scripts/fleet/fleet_fast_tests.py`, run `python3
  scripts/fleet/fleet_fast_tests.py` with at least five minutes for the [slot wait and tests](../FLEET-RUNTIME.md#long-running-jobs). Retry on 75. Any
  non-zero result blocks the push; include its output in the PR test plan.
  If it names a failing suite, fetch and check that suite on `origin/master`.
  Rebase and re-run when the fix is already there. If master is still red,
  leave the unrelated repair to the open `fleet:master-red` incident and
  report the inherited red as the reason this push is held.

After processing these results, the next action is a tool call into step 4,
not a prose summary that ends the turn.

### 4. Commit message

```
<area>: <one-line overview of what this slice accomplished>

<1–3 short paragraphs: the why, and the non-obvious what>

<co-author trailer>
```

Title ≤ 72 chars, lowercase, no trailing period, scope prefix from the
**scope vocabulary** by dominant changed path; body wraps at ~72. A
subdirectory `CLAUDE.md` that specifies its own shape wins.

### 5. Stage

`git add <path1> <path2> ...` — never `git add -A` / `git add .`. Unless
the user asks, never stage worktree/session state (`.claude/worktrees/`,
`.claude/settings.local.json`), `.vscode/*`, secret-shaped files (`.env*`,
`credentials*`, `*_key`, `*.pem`), `save_files/`, `build/`, large binaries
or generated assets, or anything gitignored under a private creation (it
has its own repo — run this skill there). Warn if the diff contains any.

### 6. Commit

```bash
if git diff --cached --quiet; then
    echo "commit-and-push: refusing to commit — no staged changes." >&2
    exit 1
fi
```

An empty staged tree on a fleet branch means `simplify`/`optimize` stripped
every line — stop and investigate. Pass the message via HEREDOC. If a
pre-commit hook fails, fix, re-stage, and make a **new** commit. Never
`--amend` unless asked.

### 7. Push

```
git push -u <remote> HEAD
```

### 8. Open the PR

Body template and rules: **procedures** `pr-body.md`. Write the body with
the Write tool to the worktree-local, gitignored `.pr-body.md` and pass
`--body-file`. `--body "$var"` is forbidden (an unset variable opens an
empty body and nothing reports it), as is `$(cat <<'EOF' …)` (the
shell-substitution gate) and `printf … > file` (the Bash tool blocks `>`).
If the **screenshot skill** ran, fold its snippet in as printed, straight
after the summary — its URLs are already pinned to the media-branch commit.

For interactive Codex Desktop publication on Windows, add
`--label fleet:needs-macos-smoke` to creation, including
for non-render changes. Omit `--draft` for fleet PRs. When updating
an existing PR, check the current head and reuse its verified macOS evidence
if still valid. Otherwise add the smoke request with `gh pr edit`. After
stamping, read back the head, draft state and labels. A smoke request records
pending work and does not certify a pass.

Single-task common case:

```bash
gh pr create --base <default-branch> --title "<scope>: <title>" \
    --body-file .pr-body.md --label "fleet:author-${FLEET_RUNTIME:-claude}"
```

Stack modes and stackable claims resolve the base and edit-or-create per
the **procedures** (`fleet-stack.md`, `cursor-stack.md`, `stackable-on.md`,
`native-stack-link.md`). Whichever path opened the PR, step 8b runs next.

No WIP label on a human-ready single PR — fleet reviewers skip WIP. WIP is
the fleet-worker claim lane's marker only.

**Would-close lint — every PR, before `gh pr create` / `gh pr edit`.** Not
part of 8a and not skipped by it: a body with no `Closes` line is exactly
the case this covers.

```bash
fleet-pr-closes-lint --base "$base" --repo <repo> \
    --title "<scope>: <title>" --body-file .pr-body.md
```

`--base` supplies only the commit list; `--title` and `--body-file` supply
the rest, and all three are required. The tool reports every issue the
merge would close — from the title, any commit message (raw: backticks do
not protect a commit message), or the body — that the body does not declare
on a link line. Exit 1 or 2 stops publication. Remedies, as the tool prints
them: an intended close gets a link line in the body; an unintended one in
the title or body is reworded so the verb no longer directly precedes the
ref ("close issue N"); one in a commit message means the message itself
changes — amend an unpushed HEAD commit, otherwise
`git reset --soft "$(git merge-base HEAD origin/<base>)"` and recommit with
a clean message (use the merge-base, never the base tip). An already-pushed
branch is rewritten only through `fleet-pr-checkout-detached` +
`fleet-pr-amend-push`. CI re-runs the same check on every push and every
title/body edit (`pr-closes-lint.yml`).

GitHub's `closingIssuesReferences` oracle can lag after a body edit. An
oracle-only reference to a closed issue is printed as informational because
the merge cannot close that issue again; an issue found in the title, commit,
or body still fails regardless of its state.

#### 8a. Checks keyed on `Closes #N` (before `gh pr create`)

Skip when the body has no `Closes #N`.

```bash
closes_n="<N from the drafted body>"
fleet-pr-body-lint "$closes_n" --repo <repo> --body-file .pr-body.md \
    --write-issue-json ".issue-${closes_n}.json"
issue_title=$(jq -r '.title' ".issue-${closes_n}.json")
```

Run this snapshot + lint block once per distinct closing issue. Exit 1 means
the evidence section is absent or short; exit 2 means the issue thread or
Markdown could not be read safely. Either status stops publication.
`fleet-pr-body-lint` sets `comments_complete: true` only after pagination
finishes; reuse its snapshot for the title-token check. In multi-issue bodies,
group evidence rows under `### Issue #N`; one issue's rows cannot satisfy
another's criteria.

Tokenize the issue title and the PR title, branch, and first commit line
(lowercase, strip punctuation + stop words), then intersect the remaining
words. An empty intersection is a non-blocking warning: pause for human
acknowledgement in interactive mode; in autonomous mode log it prominently
and verify the number independently before proceeding.

- **Issue match.** Reuse `$issue_title` from the snapshot above for the
  token-intersection check. A mismatch remains non-blocking because an umbrella
  issue may legitimately have a different title.
- **Acceptance evidence.** If the issue states acceptance criteria anywhere
  (a `## Plan` comment's `### Acceptance criteria`, or a bold `**Acceptance
  criteria**` line in the body), the PR body needs a `## Acceptance
  evidence` table with one row per criterion; fewer rows than criteria is
  incomplete. A criterion graded not-shipped downgrades `Closes #N` to
  `Refs #N`.
- **Test plan** (a body with no evidence table) records verification
  already run, written from observed output; no unticked `- [ ]` boxes.
- **Duplicate PR.**
  ```bash
  gh pr list --repo <repo> --state open --json number,body \
      --jq ".[] | select(.body | test(\"(Closes|Fixes|Resolves) #${closes_n}\\\\b\"; \"i\")) | .number"
  ```
  All three verbs, case-insensitive — the same pattern as the worker's
  in-flight check. A hit means stop: add any missing `Closes` line to the
  existing PR and comment the issue with the disposition.
- **Stale diagnostics.**
  ```bash
  git grep -nE "(remove|delete|drop).{0,30}#${closes_n}\b|#${closes_n}\b.{0,30}(remove|delete|drop)" -- ':!docs'
  ```
  A hit is a block annotated "remove when #N closes" about to ship as dead
  code — remove it in a new commit, or re-point it at a live follow-up.
- **Open-PR overlap.**
  ```bash
  fleet-pr-overlap --base "$base" --repo <repo> --body-file .pr-body.md
  ```
  `$base` is the same value step 8 passes to `gh pr create --base` /
  `gh pr edit --base`. Before the PR exists, the drafted body's `Closes`
  lines are the issues this branch closes; once it exists, its live body is.

  | exit | meaning | do |
  |---|---|---|
  | 0 | `VERDICT: clean` | proceed |
  | 1 | `VERDICT: sequenced` — every shared path is a `sequenced` row: a competitor actively parked behind an issue this branch closes (`(Parked-until: #N)`) or behind an issue whose every open closing PR is itself sequenced, transitively (`(Parked-until: #<issue> -> #<PR> -> #N)`; a park cycle that never reaches this branch's issue still trial-merges), a competitor stacked on a sequenced one (`(stacked on #<PR> -> #N)`), or, when this branch closes an open `fleet:master-red` issue, a conflict with a competitor that lacks `fleet:approved` (`(fleet:master-red: #N)`) | proceed; quote the rows in the PR body so the reviewer can confirm the sequence; do not park this chain head behind its descendants. For each `fleet:master-red` row, under this verdict or `overlap`: once `gh pr create` returns, read the competitor's thread and, unless it already says so, comment that it lands after this PR and the incident (`Lands after #<this PR>, the fix for master-red #<issue>; rebase once it merges.`). Do not edit the competitor's body or labels |
  | 1 | `VERDICT: overlap` — shared paths whose trial merges are clean, or `base-conflict` rows: a conflict the competitor already has with the base commit this branch carries, which this branch neither adds to nor touches | proceed; quote the rows in the PR body so the reviewer checks clean docs and instruction edits for semantic disagreement and sees which competitor has to resolve against the base |
  | 3 | `VERDICT: block` — a trial-merge conflict in any tree that this branch adds or cannot be proven clear of (a `conflicts` row, with a suffix identifying moves, deletions or edits opposite an empty block), or a stale stack base. A fix closing an open `fleet:master-red` issue blocks only on an approved competitor; an unapproved one is a `sequenced` row (exit 1) | do not publish. When the overlapping PR is a sibling of your epic or carries `fleet:approved`, base the branch on it (`--base <its head branch>`, a native stack) and re-run. Otherwise leave the PR `fleet:wip`, comment the rows on it, park it `fleet:awaiting-infra` with a `Parked-until: #<issue>` line **in the PR body** (not only in the comment — reconcile reads the body; a leading list bullet or paired bold/backtick emphasis on the marker is tolerated, a marker mid-sentence is not) naming the overlapping PRs' **backing issues** (never PR numbers), and re-run `commit-and-push` once they merge |
  | 2 | could not grade after one retry of a failed read or one regrade of changed verdict inputs, or an invocation or environment error | correct the reported error or re-run once the named input settles |

#### 8b. Post-open stamps — every PR, every mode, every runtime

**procedures** `host-label.md` carries the gate. Run it as soon as
`gh pr create` / `gh pr edit` returns, and again after every push that
precedes a review:

```bash
fleet-pr-stamp <N> --repo <engine|game|owner/repo>
```

Exit 0 plus the printed label line means the PR is open to the fleet; quote
that line in step 9. A non-zero exit means it is not open, and the line shows
what is missing. The create-time `--label` is only a head start; this gate is
authoritative and corrects a wrong guess. The label names the provider that
made the change, amendments included. The gate also marks a draft ready: never
open one, `fleet:wip` is the only work-in-progress mark. No Claude co-author
trailer on Codex-authored work. A PR that reaches the fleet unstamped is still reviewed,
and the scout backfills `fleet:author-claude` from the trailer
(`fleet-pr-stamp --backfill`); a Codex stamp is only ever the author's.
Provider behavior is defined in
[`fleet-labels-reference.md`](../fleet-labels-reference.md#provider-routing).

### 9. Report

Branch pushed, PR URL, the 8b read-back line, files committed, confirmation
that push and PR both succeeded, anything intentionally left unstaged. Then stop —
`start-next-task` resets the worktree. After a needs-fix review, your role
file's feedback flow adds the changes-made label.

---

## Recovery

- Changes you did not make this session: ask before staging. Never `git
  stash` to park them — `refs/stash` is shared across worktrees, and
  selective `git add` already leaves them alone.
- `gh pr create` reports an existing PR for the branch: report its URL;
  never force a second.
