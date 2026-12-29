# AUTHOR-PIPELINE.md — shared build → verify → optimize → ship pipeline

The work-and-ship steps every author-side iteration (`role-worker.md`,
any class) runs between "branch is ready" and "PR is finalized"; class
deltas are tagged **[opus+ classes]** / **[sonnet class]**. Runtime
ceremonies: [`FLEET-RUNTIME.md`](FLEET-RUNTIME.md); claim / PR-open /
stacked sequences: [`FLEET.md`](FLEET.md).

---

## Build and run

```
fleet-build --target <name>
```

If the diff adds files under `engine/prefabs/**/systems/` or changes the
signature of a free function or method used elsewhere, also build
`IrredenEngineTest` (or the engine library): creation targets link only
what they reference, so a demo-only build misses a new system's
`SystemName` enum entry and stale call sites under `test/**`. Run whatever
the touched code has an executable for: `--auto-screenshot` demos with
`fleet-run <name> --auto-screenshot 10` (no `--timeout`; the run ends at
`closeWindow()`), other GUI and test executables with `fleet-run --timeout
15 <name>`. Never `cd <dir> && ./<exe>` (compound-command security gate).
Verdict per [`FLEET.md § Clean-exit policy`](FLEET.md). A build, fleet
suite, or verifier run (`render-verify`, `light-verify`, `gui-verify`)
expected to outlive the tool window runs detached per
[`FLEET-RUNTIME.md § Long-running jobs`](FLEET-RUNTIME.md#long-running-jobs);
its evidence is the later terminal `wait`.

Run `python3 scripts/light-verify.py --if-changed` unpiped (or as its
detached job) before publishing every author change. The script includes committed, staged, unstaged, and
untracked paths in its trigger decision and runs for engine, lighting-demo,
render-harness, and build-system inputs. It grades every lighting target that
has committed baselines. A capture/domain failure that remains after one rerun
blocks the PR. For an image failure, compare the same row on the base: a row
moved by the PR must be fixed or re-blessed in the same PR with
`--target <name> --update-baselines --force` and its cause recorded; an inherited row
may proceed only when the PR body shows matching head/base metrics and names an
open macOS re-bless issue (file one per TASK-FILING.md if none exists). A host
without image baselines still runs the command because the domain assertions
apply there; no display is recorded as `unverifiable on <host>`.

---

## Verify visual output (when it changed)

`git diff --name-only origin/master...HEAD` touching `engine/render/`,
`engine/prefabs/irreden/render/`, any `*.glsl` / `*.metal`, or
`creations/demos/*/src/**` / `creations/demos/*/main*.cpp` requires
**both** skills before `optimize` and `commit-and-push`, so fixes land in
the same commit:

a. **`attach-screenshots`** — before/after pairs (master vs the committed head in `--two-ref` mode; master vs working tree on the Cursor path)
   published to the `media` branch under `docs/pr-screenshots/<branch>/`
   and embedded in the PR body; skip if `fleet-media-push --exists
   docs/pr-screenshots/<branch>` already finds this branch's screenshots.
b. **`render-debug-loop`** — drives an `--auto-screenshot` creation, reads
   each frame, diagnoses against the topic-indexed reference; required by
   `engine/render/CLAUDE.md` "Verifying render changes" for render changes
   with a visual effect.

Skip both only for docs, tests, mechanical refactors, or build/CI changes
with no visual effect, as `engine/render/CLAUDE.md` states. "The default
shot table is byte-identical for this
change" is a reason to change the shot, never to attach nothing: the
camera-yaw / pivot family is byte-identical at cardinal poses by design,
so use a non-cardinal shot (`attach-screenshots` § "Camera-yaw fixes need
a non-cardinal shot") or the PR's own sweep / verify harness as the
capture vehicle. **[sonnet class]** If `render-debug-loop` surfaces
something the diagnostic table does not match, or the fix would touch
core render pipeline code, stop and escalate one class up
(`role-worker.md` step 8a).

---

## Optimize before commit

Run `optimize`. **[opus+ classes]** almost always (skip only pure docs or
refactors that preserve hot-path structure). **[sonnet class]** only when
the change touches a system tick, a render stage, a shader, audio/video,
math hot paths, or the per-frame critical path. It runs before
`commit-and-push`'s `simplify` pass because it may add `IR_PROFILE_*`
blocks and rationale comments simplify should leave alone; re-run it
after feedback edits that change the perf surface.

---

## Acceptance evidence

The ticket-derived exit gate: the plan's `### Acceptance criteria`
(authored under [`PLANNING-PROTOCOL.md`](PLANNING-PROTOCOL.md)'s
positive-fire rule) re-checked against the finished tree. Skip only when
there is no originating issue or the issue has neither a `## Plan` comment
nor an `**Acceptance criteria**` block.

1. Re-read the criteria: the newest `## Plan` comment's `### Acceptance
   criteria` as amended by later `## Plan corrections` (`fleet-issue view
   <N>`), or the body block for a no-plan issue.
2. Run each named check now, on the final tree, and record the exact
   command and the output line that proves the criterion fired (a count
   > 0, an asserted probe reading, a visible delta) — "nothing broke" is
   the build's job, not evidence. A figure or claim you derived yourself
   carries its method: the scoring convention behind a number, the
   executed sweep and its coverage behind a claim of absence.
3. Paste an `## Acceptance evidence` section into the PR body (template:
   `commit-and-push` `procedures/pr-body.md`), one row per criterion —
   criterion | check run | observed.
4. Grade as written. *Unverifiable on this host* → `unverifiable on
   <host>: <reason>` in the row (cite a fleet-tracked host limitation's
   issue and re-check it is still open at rebase); the reviewer and smoke
   lane pick it up. *Fails* → not done: fix it, or escalate per
   `role-worker.md` step 8 if the criterion's premise is false. *Satisfied
   by a different mechanism or under different wording* → record what
   proves it and the delta from the plan, here and under the PR body's
   `## Plan departures` (PLANNING-PROTOCOL.md § "Drift at pickup"). The
   grader grades the substance a criterion names — what its validator
   must distinguish — so a re-worded status line or a renamed helper is
   met when the evidence still distinguishes the outcomes, and *Fails*
   when it no longer can. A literal the plan marks as a contract (a
   child's argv, a probe's PASS line, a flag another party reads) is
   graded as written.

**Render-verify and light-verify rows.** A render-verify criterion is met when
every row the PR moves passes, and `--against-control` grades every other
failing row as inherited from the cached record for the exact merge-base
commit on the same host and preset. Each inherited row remains tracked by an
open re-bless issue; the PR body names the control commit and tracker. A
light-verify criterion keeps the same-session rule: every row the PR moves
passes, and every other failing row has the same metrics on a master control
run in that session and an open re-bless issue. A row that fails only on the
PR head, or a tracked row whose metrics differ from its control, still fails.

A pixel-level clause for a placement or coverage re-bless follows the contract in
[`PLANNING-PROTOCOL.md`](PLANNING-PROTOCOL.md) (whole-pixel translation vs
sub-pixel colour locality vs shade-factor re-sampling vs
[coverage](VALIDATION-RENDER-FEATURES.md#coverage-re-bless-clause)); run it
on the first capture and record the readings with the script. "Old" is `origin/master`'s
committed reference for a render-verify row. A light-verify row whose master
reference is stale cannot be re-derived from committed files: its "old" is the
same-session master control capture. For shade-factor re-sampling, "old" is
always the same-session parent capture, never a committed reference; the same
is true for coverage. Both [shade-factor](VALIDATION-RENDER-FEATURES.md#shade-factor-re-bless-clause)
and coverage clauses use an exact compare.

If `commit-and-push`'s simplify pass applies a behavior-affecting fix,
re-run the affected checks before the PR opens; the reviewer grades this
table against the plan.

---

## Finalize the PR

**`Closes` or `Refs`.** Write `Closes #N` when every acceptance criterion is
met, including when the only action left is the cross-host smoke a
`fleet:needs-<host>-smoke` label already tracks. Write `Refs #N` when this PR
leaves a criterion unmet, because part of the work is held back or a reading
is still owed; the body then names what is left and who can complete it. A
merged `Refs` keeps the issue open and queued, and the next worker's launch
prompt sends them to that body
([`FLEET-CACHE.md`](FLEET-CACHE.md) § "`merged_refs`: partial deliveries").

`commit-and-push` pushes to the existing PR branch (cwd's repo). Then drop
the WIP label, strip a trailing `[WIP]` from the title (a squash-merge
writes the title into master's history), and release the claim.
Unverifiable on this host is never a reason to leave `fleet:wip` on: record
the host limitation in the acceptance evidence row, then hand the PR off so it
is reviewable and the cross-host smoke lane can pick it up. `hand-to-review`
marks a draft ready, then removes the label; non-zero means the PR is still yours:

```
# engine task
fleet-transition hand-to-review <N>
gh pr view <N> --json title --jq .title
# When the printed title ends in [WIP]:
gh pr edit <N> --title "<title without trailing [WIP]>"
fleet-claim release <issue-#>
```

Game task (you `cd`'d into the game worktree at claim time): add `--repo
jakildev/irreden` to each `gh` / `fleet-transition` call and use
`fleet-claim --repo game release <issue-#>`. Paste the PR URL.

`fleet-claim release` clears the FS lock and the worktree reservation.
The issue's `fleet:claim-<host>-<agent>` and `fleet:in-progress` stay
while a live PR backs the claim (never hand-strip them); with no live PR
(a design-blocked park, a decline after claim) `release` clears both
itself unless another host's claim is still live. `fleet-claim cleanup
--gh` is the TTL safety net for a claim never released. Then the shared
shutdown —
[`FLEET-RUNTIME.md § Per-iteration shutdown`](FLEET-RUNTIME.md#per-iteration-shutdown--final-step).
