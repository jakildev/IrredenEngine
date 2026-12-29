# Recovering a red master

An open `fleet:master-red` incident gets a worker without a person: it is
created approved and plan-free, by the scout from a hosted run or by the merge
lane from a [host reading](auto-merge-lane.md#exact-tree-master-reading). This
document covers what makes the fix quick: the incident names the merge that
broke master, and it is worked before anything else. Only a merged pull request
that closes the incident ends it.

## The culprit section

`scripts/fleet/fleet-master-red --auto` keeps one comment on each open incident
and edits it in place. It is a separate executable because reading a suite
takes seconds to minutes in a checkout, and neither the scout's tick nor the
incident body, which is written once, can wait for that. The dispatcher runs it
after `fleet-automerge` in the merger tick's background chain.

An open incident is a row of the scout's merger projection, so it wakes that
chain on a fleet with no pull request to act on. The row comes from the host's
master-CI alert, or from the queue on a host without one. It stays until the
incident closes: the re-arm of an unchanged projection then runs the chain every
30 minutes, which retries an unfinished search and picks up later readings.

The search shares no checkout and no lock with the merge lane. It reads in a
clone of its own, `~/.fleet/master-red/clone`, under a kernel lock of its own, so
neither waits for the other and a second run on the host stands down. The two
share only the reading records. A named-suite record holds one suite of one tree,
so a write replaces nothing that the other tool read.

**Candidates.** The first-parent merges after the newest green reading, up to
the first red one. A reading is a hosted master run or a host reading of the
merge.

- A hosted run that succeeded with a skipped job is not a green reading, and
  neither is a host reading in which one of the incident's failed suites did not
  pass.
- `fleet-tests.yml` succeeds with skipped suites and does not mention a suite
  that its tree lacks, so its green counts only when the job log has a pass for
  each of the incident's failed suites. A log that is gone says nothing. The range
  then reaches further back, and the search reads the suites on that merge itself.
- A red on other suites is not a red reading of this break.
- A merge can be read in several places: by a hosted run and by each host. It is
  green only when each of its readings is. The green that bounds the range and the
  red that ends it can be from different places, which narrows the range but names
  nobody.
- The range starts at the incident's first red evidence. A later red or green
  does not move it.
- The green is looked for at most 40 merges back. Without one, the candidates
  have no lower bound and no culprit is named.

**Culprit.** The merge that reads red and whose first parent passed every suite
that fails on it, both read in the same place: by hosted runs, or by one host. One
red reading names a red commit, not the merge that made it red, and a suite can
fail in one place only. In a skew pair the culprit is the later merge, not the
pull request it collided with.

- The recorded readings name it when they hold such a pair. A host reading on the
  incident counts for the host that signed it, and only for the suites which that
  host itself read as failed.
- Any other `fleet-tests.yml` incident is bisected, with one candidate too: the
  failed suites run on candidate trees (`fleet_trial_merge.read_suites`) until
  a merge and its first parent have both been read on this host. A suite that was
  skipped has no reading, and without a failure beside it the search stops unread.
- A suite the tree does not have cannot fail there, which guides the bisection,
  but it did not pass either. When a merge adds a suite that fails, no culprit is
  named. The section says on which merge the suites first fail and which of them
  its first parent does not have.
- A suite that hangs on a candidate is this host's failure when the hosted run on
  that commit names the suite too, and unread otherwise
  ([limit, record and retry](auto-merge-lane.md#superseded-suite-run)). Both
  readings of the pair are still this host's own. The section says that the suite
  timed out and names the hosted run, which is asked again after the thread has
  been read, right before the section is written. When another reader has since
  replaced the hang in this host's records, with a pass or a plain failure, or the
  record is gone, that search names nobody and the next one reads the suite or the
  new record. Without the record a hang would pass for a plain failure. A hang on a
  candidate whose hosted run was cancelled leaves the culprit unnamed.
- Several candidates on any other workflow stay unresolved. No other workflow
  can be read on the host in bounded time.

`read_suites` keeps each reading in the lane's named-suite records, never as the
tree's full reading, so a search stopped by its 300-second deadline goes on
where it stopped and a finished one runs nothing again. Three searches in a row
without a usable reading raise the `fleet-master-red-unread-*` alert, and the
search then runs once an hour.

A named culprit is not withdrawn while it is still a candidate.

**Two hosts.** The tool's lock covers one host, and two hosts can search at once.
GitHub has no conditional edit or delete, so a host that acts on another host's
comment acts on a body that may have changed since it read it. A section is
therefore signed with its host's writer id, and only that host edits or deletes
it.

- The section that stands is the oldest one that names a culprit, or else the
  oldest one. A host deletes its own section when another one stands. The oldest
  named section is so never deleted, and a named culprit cannot get lost.
- A host leaves a culprit that another host named alone and does not search. Where
  none is named it searches too, and posts its own section only when it finds the
  culprit. The other host then deletes the one it wrote.
- The thread is read before a write, because a search takes minutes, and again
  after it, because another host can write at the same time. A host deletes its
  spare sections when a pass starts and after that second read, never between the
  first read and the write.

A second section can so stand until the next pass of the host that wrote it. An
unresolved section says that a comment which names a culprit replaces it. It stays
when its host does not run again.

## Evidence on the incident

Red evidence is commented when its failed suites differ, by name, from the
incident's newest evidence, or when that evidence is green. Every merge onto a
red master is red on the same suites, and repeating that says nothing. The
repeated reading still counts as delivered to the incident and still refreshes
the alert. A host reading is compared over the suites it read: a known failure
outside its tier is neither repeated nor withdrawn by it.

A repeat is recorded without a comment of its own: its marker, with its commit
and suites, is added to a post, which can be the incident body. A green on a later
commit than every recorded one is recorded the same way while the incident already
says green. The record is on GitHub, not in a host's state, so every host reads it
and a run stays known after its incident closes.

- **A recorded green settles every red it answers.** Before a red is told or
  recorded, it is held against all the greens on the incident. One on a later
  commit settles it, and so does a host green on the same one: it is not told, and
  it does not raise the alert again. This holds for a first delivery and for a
  retry alike.
- **A green answers suites, not the incident.** A host green names the failed
  suites it was accepted for, and only ones it passed: a suite its tier skipped
  has no reading. A hosted green answers all suites. A red is settled when each
  suite it failed is answered, by one green or by several. A later green for one
  suite so never hides an earlier one for another.
- **A host green is held to every open red.** It is accepted when, for each suite
  that any red on the incident failed, it read the suite or an earlier green has
  answered it. The newest red does not say all that fails: an older one can name
  another suite, and a repeat has no comment. A suite outside every host's tier, and
  a red that names no suite, so wait for a hosted green.
- **A post has one writer.** GitHub replaces a body whole and has no conditional
  edit, and a tracker lock covers one host. Each host therefore signs its posts
  with a random id kept beside its tracker locks and adds markers only to its own.
  A host with no post on the incident makes one for its first repeat, so an
  incident gets at most one such comment per host.
- **Posts are not in commit order.** A repeat can sit in an older post than the
  newest evidence, and a named reading can be on an older commit than the one
  before it. A green is therefore held against every red that was commented and
  against each writer's last repeats, so a late green on an earlier commit clears
  nothing. A writer keeps its own repeats in commit order, so its last repeat for
  a suite is its newest.
- **Another host can write during a write.** The writer reads the incident again
  after the edit. A repeated red that no green settles is then commented when the
  incident has come to say green, or red on other suites. A repeated green is
  commented when a red on an earlier commit was told meanwhile.
- **A marker does not prove that its reading was told.** The writer can stop
  between the edit and the comment. A reading that finds its commit or run already
  on the incident therefore asks the same questions again. A red with a comment of
  its own since the last green one is told, so it is not commented a second time.
- **A commit can have readings of several hosts.** A red is on the incident only
  when a red on its commit names its suites. Another host's green there, on other
  suites, does not stand for it. A host that adds a failure to such a commit
  comments the failures of all hosts together, because later readings are compared
  with the newest comment. The comment names its own ones apart, and only those are
  evidence for a culprit.

A shared failure that the merge lane posts can be such a confirmed hang. The hosted
run is asked again right before the post, after the incident has been read, and
nothing is posted when it no longer agrees. A post is not withdrawn: a rerun that
turns green later leaves it as this host's red. A green on a later commit settles it.

A host stores a red reading before it delivers it. Until the delivery, a hosted
green on the same commit changes nothing on that host.

## Order

An open, unblocked incident is the first candidate in the worker election,
ahead of semantic conflicts and feedback (`fleet_task_class._candidates`).
Until it closes, other merges are held or need a trial that adds no failure
([gate 8](auto-merge-lane.md#merging-through-a-suite-incident)), so resolving a
conflict first gains little.

## When the fix takes too long

After an incident has been open longer than `FLEET_MASTER_RED_REVERT_MINS`
in the daemon's `fleet-up.conf` (default 60 minutes, zero disables proposals),
`fleet-master-red` can propose a revert for ordinary review. It never merges
or pushes to master. An approved fix takes precedence. An open revert of
the same pull request takes precedence when the fleet owner opened it or its
head branch is in this repository. An unapproved fix can race the revert.

The pull request is opened as the user's account, not the daemon's GitHub App,
because the merge lane takes only a lane account's pull request
([`auto-merge-lane.md`](auto-merge-lane.md), gate 2). That one `pr create` call
runs with `FLEET_GH_IDENTITY=user` and neither GitHub token. Every other call
the tool makes keeps the daemon's identity.

The standing section must name a culprit with a red reading and a green
first parent. The host checks its own merge ledger for that exact commit,
repository and pull request, and refuses a recorded rollback. The host that
merged acts even when another host signed the section. A host without a
ledger entry stays silent when the pull request carries `fleet:auto-merged`.

In a disposable checkout the tool reverts the squash commit on the current
master tip. It tests each suite with an unanswered red, using the same
commit ordering and suite coverage as the incident. Both dates on the
revert commit come from the tip. The host saves each result for this
incident and commit pair, so an interrupted trial resumes with the missing
suites. A new tip starts a new trial on both trees.

- At least one suite must fail on the tip. Every suite must pass on the
  reverted tree or be absent there because the revert removed it.
- A suite that hangs on the tip fails there when the tip's hosted run names it too.
  The stored result stays a timeout, so each pass asks the hosted run again, and the
  pull request's body names that run. Each hosted run the body names for a hang, on
  the culprit or on the tip, is asked again before the push and before the pull
  request is opened. Two commits are two reads, and the first run can change during
  the second, so one listing of `master`'s newest 100 runs then has to show both
  unchanged. When one no longer agrees or is older than that listing, or another
  reading has replaced a hang in this host's records, nothing is opened. A section
  that another host wrote cites that host's readings, so only the hosted run is
  asked about its hang. A record of this host that cannot be read stops it like a
  replaced one. So does a missing record of the tip, which this pass has just read;
  a section this host wrote earlier may outlive its record. No hosted run reads the
  reverted tree, so a hang there leaves the trial unread.
- A skip on either tree prevents a proposal. After three attempts in a row
  that could not read one of the trees, the host raises an alert and retries
  the trial at most once an hour. The streak belongs to the incident and
  culprit commit, so a new tip does not reset it. Reading both trees or closing
  the incident clears the streak and alert. During the wait the host runs no
  suites and posts no comment for the trial. The incident gets one comment per
  proposal refusal reason.
- Everything the trial was judged by is read again before the push and before the
  pull request is opened: the tip, the merge ledger, competing fixes, the incident
  and the culprit section, which has to be the same text by the same writer. The
  hosted runs a hang rests on are read before all of that and once more after it, so
  it all held at one moment. These checks only read. When something changed, nothing
  is opened on that pass.
  A branch that was pushed by then stays, and the next pass on the same tip uses it.
  GitHub has no conditional write, so a change after the last read is not seen.
  Review still matters because an intermittent failure can disappear between runs.
  Another workflow's incident can hold the proposal at the ordinary merge gate.

The proposing host records the branch and readings under
`state/master-red-reverts/` before asking GitHub to open the pull request.
It follows those branches even after the incident closes or proposals are
disabled. Each pending record keeps a merger projection row until settlement.
Each record settles independently. A failed follow-up blocks new proposals for
its own incident for that pass. An unreadable record listing blocks all proposals.
Once the incident is closed and a successful branch listing shows no pull
request, the host deletes the pending record and leaves the branch in place.
If the incident closes first, the tool closes the open revert with a comment.
The lane independently checks the incident number in the generated branch
name and refuses the revert if the incident is no longer open. A closed
record prevents another proposal for the same incident and merge, even
after a new tip. If the revert merges, it clears the delivered issues' stale claims
and `fleet:in-progress`, reopens them and comments the readings. A marker
on each issue lets a partial retry skip completed work. The branch stays
for the usual cleanup. The merge lane records the rollback during its
ordinary reconciliation.
