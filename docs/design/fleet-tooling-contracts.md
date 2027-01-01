# Fleet tooling contracts — rationale

Why the rules in [`scripts/fleet/CLAUDE.md`](../../scripts/fleet/CLAUDE.md)
are shaped the way they are. The rules themselves live there; the runtime
protocol is [`FLEET-RUNTIME.md`](../agents/FLEET-RUNTIME.md), the shared
cache is [`FLEET-CACHE.md`](../agents/FLEET-CACHE.md), and the validator
index is [`VALIDATION.md`](../agents/VALIDATION.md). This document holds
only rationale that is still true of the code and not readable from it.

## Hermetic tests fail closed

A fleet suite's verdict must be a function of the fixture, never of
production state. A mock that falls through to `urllib` or `gh` on a miss
keeps the suite green while it reaches live GitHub — and, worse, writes the
production scout's ETag cache from a test. The same silent transition happens
when a function that every suite covered network-free acquires its first
network call: nothing fails, the suites just start certifying whatever the
live repo says that day. That is why the seam is a raise, why `cache_dir` is
injected, and why fixtures should look synthetic: a plausible real issue ID
in a fixture hides the tell that the suite is no longer hermetic.

A `gh` stub that matches a substring of `"$@"` has the same failure mode one
layer down. It accepts flags the real binary rejects, so the suite certifies
a call that has never once succeeded in production; with the real call's
stderr going to `/dev/null`, a whole sweep can be disabled for weeks with
every covering suite green. Modelling the accepted flag set, and pinning it
with a fidelity assertion, is what makes the stub a test of the call rather
than of the string.

## Skips, tallies, and the vacuous pass

`run_all.sh` folds every `exit 0` into "N passed". A guard shaped
`if [[ ! -f "$SUBJECT" ]]; then echo SKIP; exit 0; fi` therefore reports a
suite that verified nothing as a pass — the exact failure mode wiring the
suites into CI was meant to remove, one level down. Exit 3 is a distinct
status the runner tallies as "skipped" so the omission is visible. The
`SKIP:` prefix is reserved for the missing-subject case because a suite that
skips for a missing environment dependency (no `git` on the host) is not
hiding a subject change.

The summary line is a closed grammar for the same reason. `fleet-positive-
control` reads each suite's own tally to decide MEANINGFUL versus VACUOUS; a
bespoke spelling (`echo "PASS: $PASS  FAIL: $FAIL"`) made roughly half the
suites un-controllable, and a local `summarize()` redefinition could print
anything while passing a population check. Seven forms are accepted
(`summarize()`'s two plus five legacy spellings), anchored at both ends so
`run_all.sh`'s own `… N passed, M failed, K skipped` line is excluded, and
`--parse-tally` is the single executor so the grammar has one copy. A tally
the grammar rejects and a suite that printed nothing are reported with
different wording under the same exit status; the tests assert on each
arm's wording and the absence of the other's.

## What a positive control can and cannot grade

Green CI proves a suite passes; only a run against the pre-fix ref proves it
would have gone red on the bug. Hand-staging that control is unreliable
because the wrappers dispatch to the `fleet_*.py` modules beside them: a
partial stage aborts every invocation on the lib-dir preflight, the suite
scores those aborts as ordinary assertion failures, and the result is a
plausible but wrong tally rather than an error. Staging only `scripts/fleet`
has the same flaw one level out: a suite that reads a document, a workflow or
a `scripts/` subject fails for want of the file, and such a read is often
transitive (`fleet-transition` and its edge table), so neither a list kept in
the suite nor a scan of its source finds them all. `fleet-positive-control`
therefore stages the whole tracked tree, in a git repository of its own
because a suite may ask `git ls-files`, and dispatches on the file extension
exactly as `run_all.sh` does, because neither suite type carries a shebang.

It also runs the suite on the working tree, staged the same way, and counts
only the cases that fail at the ref and not there. Building both sides alike
makes a staging artefact cancel even when nothing in the output names it. The
counts are kept apart because only the first is evidence: cases that fail only
at the ref, cases that fail on both, cases that could not run, and skips.
A run whose total falls short of the other's is missing cases. When it is the
working tree, some of the ref's failures may be cases it never ran (a suite's
`setup || bad "fixture"` reports only on failure), so each one comes off the
first count; when none is left, the control is a setup failure.
Equal totals do not prove the same cases ran: unittest leaves the tests behind
a setup fixture that raised out of its total, so those are also found by name.
`--minimal` is the one mode that can leave a file off the stage, so a failing
ref run whose output names a path the ref has and the stage lacks is refused
there rather than scored.

`lib_preflight.sh` is the backstop for controls still run by hand, and its
adoption is ratcheted tree-wide rather than remembered: a guard scoped to
the file it lives in left more than half the hazard-bearing suites
uncovered.

The one axis the control cannot grade is an exclusion assertion — a check
that something is deliberately *not* matched. The verdict is a whole-suite
aggregate, and an exclusion usually predates the fix, so it passes against
the pre-fix ref too and MEANINGFUL came from the other arms. The load-bearing
proof is mutation of the current implementation: delete the exclusion and
watch the assertion go red. Same-fixture reachability (a known violation
beside the exempt declaration, or a coverage count that moves) is cheaper but
complementary — it proves the subject was reached, not that the assertion
bites. Before/after drift counts have the same blind spot: an input rejected
at the entry guard agrees on both revisions vacuously, which is why coverage
is reported beside the drift count.

## Wall clocks and windows

A test arm that derives anything from `now` has a meaning that depends on the
date the suite runs. Widening the window when it goes red removes the red
without restoring the assertion: the arm then passes for every input and no
longer discriminates. An injected clock pinned from the fixture's own
timestamps, paired with a window that excludes the fixture and asserts the
reported boundary, is the form a real clock reproduces for free.

The epic scout suppresses adoption only while an unmanaged, checklist-empty
umbrella is within its 900-second filing window. After that window, a missing
checklist remains eligible for the steward's heal-on-first-claim flow.

## Workflow path filters are two ratchets on one axis each

`fleet-tests.yml` is the only thing that executes the fleet suites, so a
suite whose subject lives outside `scripts/**` runs on a pull request only if
that path is in the workflow's `covered` list. Workflows that filter by
`paths:` have a second problem: GitHub Actions has no YAML anchors, so the
`push:` and `pull_request:` blocks are hand-duplicated and drift
independently. `OUT_OF_TREE_SUBJECTS` in
`tests/test_fleet_tests_workflow_paths.sh` is that one workflow's own
subject-domain list; a subject absent from it is a subject nothing guards,
however green the suite runs, which is why `fleet_test_subjects.py` derives
the subject population from the suite sources themselves and fails on any
member the list omits. Whether a workflow's two blocks *agree* is a
different axis, and `tests/test_workflow_paths_sync.sh` checks it for every
workflow that declares both blocks, deriving the population from a glob
rather than a list. Those workflows live outside `scripts/fleet/**`, so they
are themselves out-of-tree subjects; the sync suite asserts directly off
the glob that each is in `fleet-tests.yml`'s filter, because the derived
side is the one a hand-maintained list cannot follow. The filter's first
glob is `scripts/**` rather than `scripts/fleet/**` because
`lint_python_registry.py` derives its population from the wider root; the
overlap with `render-harness-tests.yml`'s `scripts/*.py` is deliberate.

## Which fleet suites a pull request runs

`fleet-tests.yml` is one job. A push or a manual run executes every suite, so
`master` holds the full reading and a waiting `master` run that a newer one
replaces loses nothing. A pull request runs no suite when the detector covers
no changed file. Otherwise `fleet_test_selection.py` answers with suite names
or with `ALL` and the reason. A narrowed green run says nothing about the
suites it left out.

**Names in suite sources are not enough.** Check F1 of
`fleet_test_subjects.py` sees a file a suite's source names. It cannot see a
file the tool under test opens, or a directory scan. Of the 84 listed single
files some suite reads, 75 had a reader F1 misses. `suite_reads.txt` declares
those readers, and the hosted run checks the declaration: before a suite, each
covered file's access time is set back a day, and a file whose time has moved
afterwards was read. A suite that opened a file selection would not have
picked it for fails, with the missing row in its output. Narrowed runs check
too: a tool outside `scripts/fleet/` can gain an import without triggering a
full run.

**What the check cannot see.** A read through a git object (`git show`, `git
archive`) moves no access time, and git opens `.gitignore` on its own. The
first kind is declared by hand; a changed `.gitignore` runs everything. Python
suites run without cached bytecode, because a cached module is imported
without opening its source.

**Why each worker has a clone.** A shared checkout cannot say which of four
suites changed it, and one suite's damage would reach the others. Linked
worktrees share refs, and tools resolve the main checkout through them.

## Claim lanes and force-pushes

Disjoint claim-label namespaces (`fleet:amending-*`, `fleet:resolving-*`,
`fleet:reviewing-*`) look like a mutex and are not one: a PR that matches
two lanes' filters on one scout tick gets two panes force-pushing the same
head branch, last writer wins. The hazard has three properties that each
produced its own incident. It is **directional** — closing one side leaves
the race live, and both lanes are woken by the same labels by design, so a
one-sided guard reads as complete. It is **per lane pair** — a guard between
two lanes says nothing about a third that force-pushes. And a pre-acquire
GET is a TOCTOU on its own — the exclusion is a mutex only when arbitration
runs on the POST response over the lane union with a symmetric table. Hence
the rule that every force-pushing claim lane routes through the shared
table and that a new guard is enumerated against every other pair.

The merger force-pushes too and is outside the table by design: it takes no
`fleet-claim` lock and uses `--force-with-lease` as its concurrency control.
A mid-review mechanical rebase is an accepted design point, not an
oversight the rule covers.

A lane's admission filter must also be its sole one. An emit-site filter
that the lane's `slice_<role>` twin does not share leaves every other
consumer of the slice — class election, the quiet check, `fleet-up`'s
bootstrap trigger — reading the unfiltered set.

## Unattended loops: log the skip, escalate the warning, keep the edge

A `continue` that withholds a worker-visible affordance (a stackable offer, a
claim candidate, a queue row) produces a symptom a whole pipeline away from
its cause; the `log()` line is the only thing that connects them.

A warning in an every-tick loop persists until a human acts, so a plain
`echo >&2` re-emits identically forever — spam that hides the outage instead
of reporting it (a parked main clone once froze every claim on both repos
behind one line repeated per minute). Counting consecutive identical skips,
escalating once at N, and going quiet is the fix; N is sized against the
outage being caught. The alert file is rewritten on every tick past N, not
just at N, because once stderr is quiet the file is the only standing
signal: a write-once alert freezes its `count=` and age at the escalation
instant, and lets a human triaging the inbox silence a still-live condition
permanently, since nothing would ever recreate it. Counter and alert writes
are best-effort so a read-only `$HOME` cannot break the path being guarded.
The two reference implementations differ only in where the streak lives:
in-process for a loop (`fleet-clone-freshness.sh`), on disk for a one-shot
the dispatcher re-invokes (`fleet-rebase`, where an age ceiling does the
sizing and N is 1).

`fleet-up` is itself a file in the clone it advances, read incrementally by
the bash executing it, so the advance leaves the rest of the boot running
the pre-merge script. Snapshotting the script and exec'ing the copy would
make the boot deterministic but still run the old code; the contract is
instead that everything past the advance runs from the merged tree:
`fleet_up_reexec_if_stale` hashes the script and the helpers it sourced
(`fleet_surface_hash`) across the advance and `exec`s the merged script once
when the hash moved, with `FLEET_UP_REEXEC=1` marking a second pass that
never re-execs again — the one-shot sibling of the daemons' self-reload in
[`FLEET-CACHE.md`](../agents/FLEET-CACHE.md) §"Daemon source staleness",
with no debounce, probe, or cap because the boot runs once and the sentinel
bounds it. Two consequences bind edits to `fleet-up`: the head above the
advance runs twice on a stale boot, so it must stay idempotent — a second
pass over the same conf, argument list, and usage cache has to land on the
same state; and the re-exec runs under the launch environment, not the first
pass's, for the same reason the dispatcher's reload does — every knob the
head resolves is exported under its own name, and `fleet_env_override_names`
would report an inherited copy to the dispatcher as an operator pin that
shadows a later conf edit.

The scout's `queue-manager` and `queue-manager-ingest` lanes compare their
own projection hash inline instead of routing through `update_role_trigger`,
because nothing re-arms them. Recording the hash and then skipping — or
recording it and then failing to spawn — discards the change permanently:
the next tick compares equal and skips too. The write therefore clears the
whole fallible region; "put it below the guards" is the special case. A
multi-command lane needs an explicit partial-failure rule (`queue-manager`
is all-or-none, safe because every sweep it fires is idempotent), and because an
unwritten hash makes the lane retry every tick, its failure path needs the
escalate-then-quiet pair or it becomes exactly the per-tick spam the
previous paragraph forbids.

## Ingest candidates come from above the filters

The remove-half of a `fleet-queue-ingest` round-trip needs the population
its predicate targets. `fetch_task_queue` drops `fleet:plan-review`,
`fleet:needs-human` and `fleet:gated` before the task dict is built, then
splits what survives into `open` versus `in_progress` by claim state, so a
candidate derived from `tasks.open` is blind to three label populations and
to every claimed issue. This is the same reachability class as the defect
such a round-trip usually exists to fix — the input-set builder filtering
the target before the detector runs — which is why the candidate list is
re-derived from the raw issue list rather than reusing a section that looks
close enough, and why the test asserts the row is in the candidate list
*and* absent from every section: the former alone passes with the capture
moved back below a `continue`.

## The bootstrap heredoc

`fleet-up`'s bootstrap block is a standalone `python3 - <<'PY'` with no path
to `FLEET_LIB_DIR`, run under `|| true`. An `ImportError` from sys.path
plumbing is swallowed silently and takes the bootstrap trigger down for every
role at once, which is strictly worse than whatever the import was buying.
Inlining a constant or predicate is the accepted cost; the drift guard that
lifts the heredoc's definitions and asserts they still agree is the whole
price of that duplicate, and a copy with no guard is not allowed. Bash
reaches the Python modules the other way, through CLI arms
(`fleet_task_class.py --pick`, `fleet_completion.py assess`): the dispatcher
fetches, the module decides on files it is handed.

## Fleet pane command guards

A fleet worktree can be rooted in either repository, while the Bash guard and
its policy module live in the engine clone. The generated per-worktree
settings therefore register that absolute engine path for every root. Trying
to suppress the generated registration when project settings already supply
one would make guard presence depend on correctly identifying every session
root; the duplicate engine-root invocation is the smaller failure mode.

The Codex policy is deliberately a conservative projection rather than a
second shell parser. Prefix rules can refuse a fixed leading argv shape, so
they cover bypass flags and protected-ref pushes in fixed positions. They
cannot inspect a REST endpoint that follows a method flag without refusing
unrelated API writes, inspect a GraphQL document inside an argument, discover
which branch a checkout currently names, or match a significant token after
arbitrary options. The Bash guard remains the semantic policy; Codex pins the
expressible prefixes and documents the residual instead of reimplementing
command parsing in the policy generator.

## Shared clones and the ff-only guard

`git merge --ff-only` refuses only when the incoming commits overlap the
dirty files; a disjoint dirty tree fast-forwards silently, which on a shared
clone is WIP-loss-adjacent. The guard is an explicit tracked-dirty check
before the fetch, on every branch arm — an on-master arm that fell through
to an unguarded advance is how the rule acquired its "every arm" clause. The
general form: an unattended mutation of shared state gates on liveness, not
on recoverability.

One tracked-dirty state is repaired and not left alone: a fast-forward that
wrote every file and then failed to write the index. `HEAD` and the index
stay at the old commit while the working tree holds a later one, so the clone
reads dirty forever and the alert's own `merge --ff-only` fails on the files
it would overwrite. `_heal_half_applied_ff` finishes that merge on the
dispatcher tick and at `fleet-up`. It meets the liveness rule because the
state holds no work of anyone's:

- the clone is on `master`, nothing is staged, no `index.lock` exists and no
  merge, rebase, cherry-pick or revert is in progress;
- one commit on the first-parent chain of `HEAD..origin/master` accounts for
  every tracked difference, the files it adds and the files it deletes
  included.

Moving `HEAD` and the index to that commit is then the same act as a healthy
tick's advance, and the repair writes no working-tree file. Just before the
reset it checks the branch, the staged state and `HEAD` again, and gives up if
any of them changed during the match, so it does not move a session's branch,
drop its staging or take `master` backwards. A failing git command means no
match, and the tree is left alone with the usual warning.

A fast-forward that stopped partway through its file writes is not repaired.
Finishing or undoing it means overwriting files, and a session that copied
one upstream file by hand leaves the same tree. That state keeps the `dirty`
warning, and the alert carries git's own message so a person can see which
case it is.

## Windows CRLF and byte-level guards

Native `jq` and native `python3` on MSYS2 CRLF-terminate stdout. `mapfile`
and `read` strip only the trailing `\n`, so a `\r` rides the last field of
every line into path lookups (`$CLAIMS_DIR/_prlabel-<tag>-<agent>\r` never
matches the real liveness marker, so a live claim reads as an orphan and is
swept) and into `gh … --remove-label "$label"`. Stripping at the producer
rather than the first comparison site matters because the captured value is
usually reused downstream. The guard must be byte-level because both GNU
grep on MSYS2 (which strips CRs from text input before matching) and
`$(...)` (which trims a trailing CR with the newline) read clean on the very
host that has the bug; a two-line fixture asserted on its first line with a
binary read is the shape that survives.

## `state.json` shape changes

`fetch_prs` serves a 304 fast path out of the on-disk `state.json`. A change
to the per-PR record shape that does not bump `PR_RECORD_SCHEMA` keeps
serving the pre-change shape after the deploy for an unbounded number of
ticks on a quiet repo, because nothing invalidates the cache until the
upstream data changes.

## Attributing a trial-merge conflict to the base

`fleet-pr-overlap` lowers a conflicted shared path to `base-conflict` only on
proof that the head-side merged file is the reference-side merged file with
the head's own change applied outside every conflict block. The two errors
are not symmetric: a wrong `conflicts` row costs a park, a wrong
`base-conflict` row publishes a real conflict, so every unreadable or
unprovable case stays `conflicts`. Each element of the proof closes a way to
be wrong that the others leave open.

- **The reference is the base commit the head carries**
  (`merge-base(<base tip>, HEAD)`), not the base tip. A base that moved again
  in the contested region has different blocks from the ones the head was
  written against.
- **A path that also conflicts against the reference proves nothing alone.**
  The head can still edit the contested line or the one beside it, or add a
  second conflict to the same file.
- **Equal, non-empty, ordered block lists.** Equality catches a head edit
  inside its own side of a multi-line block, which replays cleanly.
  Non-empty catches a conflict git reports without writing a block (a path
  with the `-merge` attribute), where two empty lists compare equal.
- **A clean replay** of the head's change onto the reference-side merged
  file. Block bytes do not say where a block sits: a head that resolves the
  inherited conflict in one stanza and adds a byte-identical one in the next
  has the same block list.
- **The replay's output equals the head-side merged file.** `git merge-file`
  and `git merge-tree` diff differently, and in repeated content they can
  place one conflict in two different stanzas. The equality ties the clean
  replay to the merge git actually ran.
- **No merged side has a line starting with seven `<` or `>`.** Every such
  line in a merged file is then one git wrote, so the block parse is exact
  and stripping the label after a marker run (the commit ids passed to the
  merge, which differ between the two merges) drops no file content. The
  sides come from the merge's own conflict record, by object id: under a
  rename/add conflict git merges an intermediate blob that already holds
  nested markers, not the blob at `<commit>:<path>`.
- **`merge.conflictStyle=merge` is pinned on the two attribution merges and
  the replay.** Under `diff3` and `zdiff3` git writes a `|||||||` line
  labelled with the merge base, which differs between the two merges when
  the head carries part of the competitor's history. Stripping that label
  would also strip a literal `||||||| …` source line inside a block and hide
  a head edit of it. Pinned, git writes no such line, lines starting with
  `|` or `=` are compared whole, and the grade does not depend on the host.
  The first trial merge only decides which paths conflict and keeps the
  host's style.

The proof does not promise that the head will merge cleanly with whatever
resolution the competitor later writes; it shows that today's conflicts are
the base's and that the head's edits lie outside them. It is an argument
about git's built-in text merge: a host that defines a custom merge driver,
`merge.default` or `merge.renormalize` is outside it.

## Refreshing stale failed checks

An approved, mergeable pull request may be red only because master fixed the
failure after the head ran. The comparison anchor is the failed head run's
creation time, not the merge base: a pull-request workflow tests the head
merged with master as it stood when the push started, so a master success
older than that run was already represented and cannot make the failure stale.
For suite-annotated runs, every failed suite identity on the head must be absent
from master's newer failed set; an unitemized red remains the pull request's.

For stale failed checks, tier-0 refreshes only a master-based branch with no active claim, skip label,
merge commit, in-flight run, or open child. Force-pushing a parent does not
cascade into native-stack children; admitting one would leave their histories
on the old parent until a separate stack sync. One pass refreshes at most one
oldest candidate.

The rate bound counts tier-0's own outstanding refreshes, because a successful
push immediately changes the scout projection and can arm another pass. No head
is refreshed while `FLEET_REBASE_STALE_REFRESH_MAX` (default 2) heads pushed by
earlier refreshes, across both repositories, still have an unfinished run. A
head whose run list cannot be read counts, and so does one with no run yet
inside the five-minute delivery window. Other work queued in Actions does not
count. A pass the bound withholds goes through the hung-lock escalate-then-quiet
cycle, at its threshold.

Each admitted attempt records the current master SHA before branch work, and a
push adds the pushed head, so an attempt that pushes nothing is never
outstanding. A mechanical conflict, file-set drift, refused lease, or failed
live preflight therefore cannot loop against the same master head. Unreadable
classification, child/compare reads, and a pass at the bound do not consume that
memo.

### Refreshing a held suite run

`fleet-automerge` holds a pull request whose green suite run is older than a
`master` change to a file the pull request changes too
([`auto-merge-lane.md` § Suite run freshness](auto-merge-lane.md#suite-run-freshness)).
The hold file is the request, for one head; tier-0 is the only pusher. Before
the stale failed checks, each pass reads the requests and takes the first it can
serve. Both kinds of refresh share the one-per-pass limit, the memo per
`master` SHA and the outstanding bound.

Tier-0 tries a rebase first. If replay conflicts, it aborts the replay and
tries merging `master` into the held branch. A range containing a merge commit
goes straight to that merge because replay could lose changes made during
the earlier merge. The old head is the first parent. The second parent is
the same pinned `master` commit used for the text merge and file comparison.
The push fast-forwards the branch under an exact lease on the old head.
Either update can lose approval under the usual re-review rules.

- A request for a head the branch has left is ignored. The head's shape, claims
  and runs are read live, and one with an unfinished run waits.
- Right before the push, tier-0 lists the open pull requests based on the
  branch. A child, or an unreadable list, stops the push and drops the memo, so
  the next pass looks again. The stale-check refresh and the workflow branch
  update make this check too.
- A linear head that already holds `master`, as after a retarget, is rebased in place:
  the same changes under new commit names. A rerun would repeat the merge the old
  run tested, so only a push gets a run on the base of now.
- Each host pushes at most two refreshes for one pull request, counted over all its
  heads in `suite-freshness/<owner_repo>.<pr>.pushes.json`. The push is recorded
  before it is made. After a crash the next pass reads the branch: still at the
  old head means no push, any other head counts as one.
- A merge conflict (including a file needing a custom or union driver), a
  changed file set, or a merge history already containing the tip counts as
  one failed attempt. After three failures on one head the owner resolves
  any conflicts, checks the file set and pushes the update by hand.

`fleet-automerge` tells the owner about the last two cases and about an open
child. It deletes both files when it merges the pull request.

## Restarting workflows after a push-before-retarget

A force-pushed head followed by a base change can receive no `pull_request`
workflow run: the push was conflicting against the old base, while the base edit
emits only `edited`. `fleet-rebase` repairs that shape after a five-minute
delivery window by closing and immediately reopening the PR. The scout wakes
tier-0 from an approved master-based PR's unread check state; approval is not a
repair precondition once a pass is running.

The shared gate reader requires a gate with no run of any status on the head,
no failed or unfinished workflow run, and a latest base change newer than the
force-push event naming that head. A later reopen is GitHub-backed completion
memory, so the same retarget is never repaired twice. Claims, park labels,
non-master bases, conflicts and open children exclude the repair.

An always-run workflow added to master after the head's earliest `pull_request` run is not
a missing gate for that head. The aggregate status, auto-merge lane, and gate
reader share this owed-set rule: they find master's commit at that earliest run
time and require the workflow only when that commit's copy was always-run too.
They never read the pull request's tree. A reopen's later run does not move the
time forward. Without a pull-request run the full tip set applies. Unreadable
master history prevents a verdict. This rule also keeps tier-0 from spending a close and
reopen on a workflow GitHub could not have started for the original head.

Tier-0 records the repository, PR and head atomically before closing and sets a
retry deadline before either mutation. Every later pass settles records first:
an open or merged PR drops the record; a closed, unmerged PR on the recorded
head is reopened. A refused close becomes a failure memo and cannot reopen a
later human close. The digest asks the owner only for such a failed attempt, a
record still closed, or a reopen after which runs remain absent past the same
delivery window.

**A head can also run its gates and still never be built.** The long workflows
(`Engine Tests`, `GCC 16 Build`, `Perf Gate`, `Render Harness Tests`) build only for a pull
request aimed at `master`, so a stacked head runs the lints and builds none of
them. Two things keep it so. A `branches` filter on the trigger names `master`
alone, and a pull request stacked by its base alone does not start the
workflow. GitHub starts a workflow on a native stack member as if the member
were aimed at the stack's base, so the filter passes there. Every job of
them therefore carries a condition on the pull request's own base, and the
member's run concludes `skipped` with no job run and no runner taken.

They build when the pull request is replayed onto `master`: a head pushed while
the base is `master` starts them with their jobs run, whether GitHub's own
restack or a fleet replay pushed it. A head left on `master` with no push after
the base change (a base edit alone, a replay whose push failed) has passing
lints and no build. So a path-filtered workflow with no build on a head has two
readings: its filter did not match, or the head was never built.

`fleet_owed_workflows.py` separates the two. It derives the deferred workflows
from master's workflow files (a `pull_request` trigger whose `branches` filter
names `master` alone) and what a head owes: for a pull request aimed at
`master`, each deferred workflow whose `paths:` list admits its changed files.
Only a `pull_request` run on the head itself pays. A dispatched run may do other
work, as a dispatched `Perf Gate` does. Four readers use that one answer. The
merge lane refuses the head, the `all-checks` status is `pending`, the digest
holds it, and tier-0 closes and reopens it once, on the same head. An owed set
that cannot be computed counts as owed for the first three and never authorizes
the fourth.

**A skipped run is no build.** For a deferred workflow, a head's reading is its
newest `pull_request` run. If that run concluded `skipped`, the head has no
build of the workflow, exactly as if it had no run. The newest run decides, so
an older passing or failed run under a skipped one counts for nothing.
`fleet_owed_workflows.builds` is the one function that answers this, and every
reader above calls it. A skipped run is never a carried reading either. The
rule holds only while every job carries the condition, so a deferred workflow
with a job that lacks it is an error of the module: that job alone could run on
a stacked head and conclude the run `success`. The suite also fails on a
workflow that carries the condition without the filter, which no reader would
know as deferred.

Tier-0 needs proof that the base changed after the head's push. No force-push
event may name the head, so it compares the newest base change
(`base_ref_changed`, or `automatic_base_change_succeeded` from GitHub's restack)
with the newest lint run on the head. A workflow that also starts on `edited`
is no evidence, because the base edit itself starts it.

## Restack carry: what a patch-equal restack keeps

When a native stack's parent merges, GitHub retargets the child and rebases it
server-side. The child's patch is unchanged, but its head has a new id and no
check runs. `restack-carry.yml` proves the patch equal (see
`fleet_restack_carry.py` for the proof) and writes one check on the new head,
`restack-carry`, whose external id names the old head. That check certifies
patch equality and nothing else.

**The old base is anchored to a recorded parent tip, and the child may lag
it.** The proof recovers the old base as `BEFORE~N` and must tie it to
something GitHub recorded independently of `BEFORE`. Without that tie, a
restack that dropped a child commit reads as a shorter range whose bottom is
the dropped commit, and range-diff calls it equal. The recorded tips are the
merged parent's head and the commit the parent was force-pushed from. The
merged parent counts only when its merge commit is the new base, so a merged
PR that reused the head name cannot stand in. A tip anchors the old base when
`git merge-base --all BEFORE <tip>` is exactly the old base. That covers the
tip itself, and the usual fleet shape where the parent took review fixes after
the child was stacked and the child was never rebased onto them. A dropped
child commit is never in the parent's history, so the merge-base stays below
it. A tip whose history holds a commit of the claimed child range moves the
merge-base past the old base and matches nothing either; a bare "old base is
an ancestor of the tip" test would accept it. The tip is fetched by sha, and a
tip that cannot be fetched carries nothing. If master moved between the
parent's merge and the event, the new base is not the merge commit and
nothing carries.

What the widened anchor does not prove is the parent commits the child never
ran with: the tail between the old base and the tip. No head the carry reads
ran the child on top of them. That is base movement, the same class
`strict: false` already admits when master moves under an approved PR, and
those commits ran on the parent's own head before it merged.

**The token that writes the marker never runs pull-request bytes.** The
workflow triggers on `pull_request_target`, so its definition comes from the
base branch, and it checks out the default branch, so the helper is master's
reviewed copy. The PR's commits are fetched by sha and read with git. A
`pull_request` trigger would take both the definition and the helper from the
pushed head: a PR could change either and run it with `checks: write` while
the `fleet:approved` label in the event still read as approval. The label gate
saves runner time and nothing more; the proof is the gate. One limit stays.
Any account that can push a branch to this repository can write an Actions-app
check from a workflow on that branch, so the marker is as trustworthy as the
required checks and no more. A stacked child's run also reads its base
branch's copy of the definition, which is another PR's head.

**GitHub keeps a required context closed while that workflow's own run is
pending.** Measured on two probe restacks in December 2026: a completed,
passing check run with the same name and from the same app (GitHub Actions,
the app master's protection requires) sat on the new head for every one of
the five required contexts. `mergeStateStatus` stayed `BLOCKED` until the
workflow's own run of the last one finished, 75 s in the longer probe. The
copies had higher check-run ids than the pending runs, so the newest id does
not decide. A pending run in its own check suite holds the context.

So nothing re-posts a check under a required context's name. Such a copy buys
nothing in the merge box. It also outranks the workflow's own run in readers
that take the newest run per name (`fleet_checks_aggregate.py`), so a fresh
failure could read green there. No other carry gets around the rule while
protection stays as it is. Only an Actions job can write a context required
from the Actions app. The proof needs git, so it needs a runner, and that job
waits in the same queue as the lints it would stand in for.

**The wait that remains** after a restack is queue wait plus the five required
lints on the new head: 57–82 s measured on an empty queue. Only a change to
branch protection removes it. Queue depth is a separate problem. Merging a
higher pull request of a native stack merges everything below it in one
action, with no restack in between, so it has no wait.

**What `fleet-decisions` carries.** For a gate with no completed run on the
head, and for any other workflow still running there, it follows trusted
`restack-carry` checks back through earlier restacks and reads the first head
that ran it. The second kind matters because the long checks are path-filtered,
so they are not gates, and they are what keeps the merge box `UNSTABLE` after
the lints finish. Trusted means: from the Actions app, passing, and naming a
full sha. The walk is bounded at 16 markers, because the child at position p is
restacked p−1 times before its turn. A stacked head built no long workflow and
its skipped run is not carried, so it has none to give: a child's first build is
the one on `master`, and the merge lane counts no carried reading toward what a
head owes. A long workflow carries from the replaced head's newest
`pull_request` run alone, so a dispatched pass there never hides a failed build.
Failures carry as failures, and every
carried reading names its source head. The carry saves the wait on the gates
GitHub does not require. `fleet-tests` is the longest of them whenever it runs
every suite ([below](#which-fleet-suites-a-pull-request-runs)).

**What it never carries.**
- It never replaces a completed run on the head itself.
- It never follows a marker from another app, a failed marker, or a malformed
  one.
- It never treats a carried reading as clearing the merge box. With a carried
  reading in play, `BLOCKED` (the head's own required runs are pending) and
  `UNKNOWN` (GitHub has not computed the state) are holds that name the
  restacked head and say there is nothing to trigger. `UNSTABLE` is accounted
  for by the carry note, and `CLEAN` passes as it would anyway.
- It never lets the carry note cover a workflow nothing has read. One still
  running on the head that no head in the chain finished is a hold of its own.
- It never lets a carried build stand in for the replay of a stacked head. The
  replay hold reads the stacked head's own build, so it does not come and go
  with whether a gate still running there started the walk.
- It never makes a carried failure a stale-refresh candidate. Tier-0's
  stale classification reads only the head's own runs, so a carried red stays
  a hold until the head runs the gate itself.

## Timing captures are guarded and budgeted

The quiet guard is opt-in because it closes one host's dispatch while a
benchmark drains and runs. On 2026-12-18, after repeated windows closed the
macOS host for hours, timing captures were removed from ordinary worker work.
The owner's 2026-12-24 decision replaces that ruling on every host: a worker
may run the capture an accepted plan names, with the guard enabled for its one
command, and only a guarded record is evidence. The host-wide rolling budget
bounds both one long window and a series of retries without making unguarded
timings acceptable.

The native-Windows cells of #6014 on PR #6246 were allowed once on the same
day. Under the replacement rule they are no longer an exception: they are an
ordinary plan-named guarded capture. The operational rule and plan fields live
in [`VALIDATION-PERF.md` § Timing captures](../agents/VALIDATION-PERF.md#timing-captures).

## Pull requests from forks

The repository is public, so anyone can open a pull request from a fork.
Pushing a branch to the repository itself takes write access; a fork's head
is code and text from an account the owner never admitted. The fleet takes
no action on one, and a human reads it:

- **No record.** `_drop_fork_prs` removes it from the scout's open list
  before anything is derived, so no lane is dispatched for it, nothing polls
  its checks and nothing caches its diff. It cannot mark a queued task in
  flight either: an outside account does not park the queue by opening a
  pull request that names an issue. Only an explicit `isCrossRepository:
  true` drops a row. An unreadable field keeps it, because an emptied list
  reads as every pull request having closed.
- **No checkout.** `fleet-pr-checkout-detached` refuses unless GitHub
  answers a plain `false`, before any fetch. `origin/<head-ref>` would not
  name a fork's commits in any case: it resolves in the repository, so a
  fork branch that shares a name with one there would check out the wrong
  code silently.
- **No capture.** `fleet-perf-capture` parks a request declared on a fork's
  pull request, and one an issue declares against it. `refs/pull/<N>/head`
  serves a fork's commits like any other, and a capture builds and runs
  what it fetches.
- **No merge.** The auto-merge lane refuses it, and counts only a lane
  account's review as an approval ([`auto-merge-lane.md`](auto-merge-lane.md)).

The label-gated lanes need no gate of their own. Applying a label takes
triage permission, so a `fleet:*` label on a pull request is the act of an
account the owner admitted; what an outside account controls is the head
branch, the title, the body and its own comments.

`fleet-decisions` lists every open fork pull request under "Outside pull
requests". To hand one to the fleet, the owner pushes its commits to a
branch in the repository and opens a pull request from that branch: the push
is the act of admitting the code. A human-cued review stops at the
`review-pr` bail check.

## Text from outside accounts

Anyone can also open an issue, comment on any thread and submit a review.
None of that takes a label, and an issue's author can rewrite its body after
a label lands, so a label vouches for the moment it was applied and not for
the text under it. The fleet reads an issue, a comment or a review only when
GitHub says a trusted account wrote it (`fleet_trust.py`):

- the repository's owner, a member or a collaborator, by the association
  GitHub computes for every author; or
- a bot, which writes to a repository only through an App its owner
  installed there or through one of the repository's own workflows.

`gh --json` gives a comment's association and a login with no account type,
so a bot reads there like any outside account. Its REST row settles it,
matched on the node id both spellings carry; a login alone never does, since
a person can register a bot's bare name. `gh issue list --json` gives no
association at all, so a member or a collaborator reads there like an outside
account and is settled the same way (`unvouched_rows`).

`scripts/fleet/tests/test_outside_text_readers.py` finds every fetch of an
issue's title or body, a comment or a review in the tools' source and holds
the count per file to a list that says how each is screened. A new fetch
fails there until its author is settled and the list updated. An `issue` or
`pr` read with no `--json` in sight, a `--json` whose field list the source does
not show, and every GraphQL call count as fetches.

- **No record of the issue.** `_drop_outside_issues` removes an outside
  account's issue from every REST issue list the scout reads, so it is in no
  queue, no epic and no untriaged count, whatever labels it carries. As with
  a fork, only a row GitHub marks as outside is dropped. An epic's children
  (`discover_children`) leave out an outside account's issue, because anyone
  can write the line that names the epic; one whose author cannot be read
  stays, without its text, because a missing child reads as delivered.
  `fleet-pr-body-lint` takes criteria only from a trusted account's issue
  body.
- **No triage.** `fleet-triage-sweep` lists, stamps and applies only issues
  the owner or a bot opened, and names the others by number alone.
- **No standing in a live list.** A tool that lists issues itself does not
  pass through the scout. `fleet-nit-close-for-pr` and
  `fleet-queue-backfill-model-labels` write from an issue's body, so they
  touch only an issue the owner or a bot opened. `fleet-queue-list` drops an
  outside account's and names it on stderr, and `fleet-campaign-status` does
  not count it. `fleet-survey` and `fleet-decisions` keep the row and withhold
  its title and body (`withhold_listing`), because an issue missing from an
  open list reads as closed; the survey offers none for approval or triage.
  These readers take a member's or a collaborator's issue as the owner's. When
  the read that would settle an author fails, the queue list leaves the issue
  out and says so, and the other two withhold its text.
- **No text read by number.** A tool handed an issue's number settles its
  author before it reads the title or the body (`screen_issue`).
  `fleet-epic-status` withholds such an umbrella's title and checklist,
  `fleet-validate-stack` a named child's text and the umbrella's checklist,
  and `fleet-pr-overlap` follows no `Blocked by:` line out of it.
  `fleet-pr-body-lint` stores neither the title nor a comment of anyone else
  in the snapshot the publishing agent reads back. `fleet-plan-lint` lets a
  title relax a check only on an issue the owner or a bot opened. A read that
  cannot settle the author withholds.
- **No say in a claim.** `fleet-claim` settles the author before it acts on a
  body (`_issue_author_vouched`). A claim that needs `Blocked by:`, `Model:`,
  the cited shader files or a pull request's `Host:` is refused when no trusted
  account is known to have opened the item: read as absent, the field would
  clear the gate it feeds. Labels are read whoever opened it. `fleet-issue
  set-field` refuses such an issue, and `fleet-start-next-task` takes no branch
  name from its title.
- **No progress.** A dispatch that left nothing on its target but a
  bystander's comment, review, cross-reference, mention or subscription made
  no progress (`timeline_progress_since`), and text whose author cannot be
  settled is a bystander's. A cross-reference counts only when the account
  that made it and the one that opened the thread it was made in are both
  trusted, and only from this repository, because an association is relative
  to the repository its row lives in. A commit's reference counts only from
  this repository too: anyone can push one to a fork.
- **No text in a thread.** `fleet-issue view`, `fleet-pr view` and
  `fleet-pr comments` withhold what an outside account wrote: the comment,
  review or inline note keeps its place and its body is replaced. The scout
  screens a thread the same way before caching it and stamps the record
  `_screened`. A record without the current stamp is fetched again by the
  scout and never printed by a viewer, not even when GitHub cannot be read. A
  read that cannot settle an author withholds.
- **No review in a record.** The scout leaves an outside account's review
  out of a pull request's record, so its body is in no state file and it
  never stands in for the fleet's latest review.
- **No text carried forward.** A state snapshot is stamped with the version
  of these rules it was read under (`STATE_SCREEN`). When a fetch fails or
  answers empty, the scout republishes the last snapshot's section only when
  the stamp is current, since a section does not say who wrote its text. An
  open pull request list GitHub reports as unchanged is reused only under a
  current stamp too, and fetched again otherwise. A follower refuses a
  leader's bundle by the same test.
- **No say in a verdict.** The replay of a review whose verdict label never
  landed passes over an outside account's review (`head_review`), so a later
  one does not hide the fleet's. `fleet-review-verdict` stamps an agent's
  verdict only over a review from a `FLEET_REVIEW_ACTORS` login, and a
  person's only over a trusted account's.
- **No plan.** A `## Plan` or `## Plan corrections` comment counts only when
  the repository's own people wrote it, in every reader: queue ingest,
  `fleet-plan-lint`, `fleet-pr-body-lint`, the planner's claim and
  `fleet-epic-status`. A plan or a review that names no association counts as
  an outside account's (`insider_rows`).
- **No ledger.** An umbrella's `## Steward ledger` counts only when the fleet
  itself wrote it (`is_steward_ledger`). The steward finds it with
  `fleet-issue ledger`, which prints the comment's id for the in-place edit.
- **No marker.** A `declined:` line, a merger signoff, a master-CI run marker
  and a checks-red ledger entry are read only from the fleet's own comments
  (`from_fleet`): the owner's, or those of an App the owner owns. A member's,
  a collaborator's, a workflow's and one that names no author do not count. A
  master-CI tracker is an issue the owner or a bot opened (`opened_by_fleet`),
  because GitHub does not name the App on an issue row; `fleet-render-watch`
  holds its own tracker to the same.
- **No capture request.** `fleet-perf-capture` takes a request only from an
  item a trusted account opened. It parses the body only once the label is
  known to cover the last edit, because its parked-request comment quotes a
  parse error.
- **No false "already done".** A tool that skips a write because its comment
  is already on the thread looks only at comments the fleet could have
  written: the triage stamp (`insider_rows`), and the plan-file migration, the
  auto-merge audit and the performance-capture report (`from_fleet`).

A role reads a thread through those wrappers, never `gh pr view --comments`
or `gh issue view --comments`, which print every account's text.
`fleet-guard-bash` refuses those and the other `gh` spellings of the same
read in a Claude session (its `thread-read` rule): the comments flag, the
`comments`, `reviews` and `latestReviews` fields, and a read of the comment,
review and timeline REST endpoints. It is the seatbelt the rest of that guard
is, for the habit and not against intent: a GraphQL query, `curl` and a
field list held in a variable pass, and a Codex role is refused only the
flag in leading position. To take up what an outside account reported, the
owner opens an issue of their own.

**Pull requests are not screened by author; GitHub keeps outside ones out.**
The scout drops a pull request whose head is in a fork, and the lane merges
only the owner's. A tool that lists pull requests itself (`fleet-claim`,
`fleet_close_delivered.py`) matches on a branch name and on a `Closes` line,
both of which a fork's pull request can carry, so one could hold an issue's
claim until a human closed it. What prevents that is a repository setting and
not this code: `pull_request_creation_policy: collaborators_only` lets only
collaborators open a pull request, and it does not expire. With it at `all`,
an interaction limit is all that stands in the way, for six months at most.
