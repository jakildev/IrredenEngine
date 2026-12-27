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
after `fleet-automerge` in the merger tick's background chain. Both use the
lane's reading clone, so both take the lane's lock, and whichever finds it held
stands down.

**Candidates.** The first-parent merges after the newest green reading, up to
the first red one. A reading is a hosted master run or a host reading of the
merge.

- A hosted run that succeeded with a skipped job is not a green reading, and
  neither is a host reading in which one of the incident's failed suites did not
  pass.
- A red on other suites is not a red reading of this break.
- The range starts at the incident's first red evidence. A later red or green
  does not move it.
- The green is looked for at most 40 merges back. Without one, the candidates
  have no lower bound and no culprit is named.

**Culprit.** The merge that reads red and whose first parent reads green. One
red reading names a red commit, not the merge that made it red. In a skew pair
the culprit is the later merge, not the pull request it collided with.

- One candidate sits between adjacent green and red readings, so the recorded
  readings name it.
- Several candidates on a `fleet-tests.yml` incident are bisected: the failed
  suites run on candidate trees (`fleet_trial_merge.read_suites`) until
  a merge and its first parent have both been read on this host. A suite the
  tree does not have cannot fail there. A suite that was skipped has no reading,
  and without a failure beside it the search stops unread.
- Several candidates on any other workflow stay unresolved. No other workflow
  can be read on the host in bounded time.

`read_suites` keeps each reading in the lane's named-suite records, never as the
tree's full reading, so a search stopped by its 300-second deadline goes on
where it stopped and a finished one runs nothing again. Three searches in a row
without a usable reading raise the `fleet-master-red-unread-*` alert, and the
search then runs once an hour.

A named culprit is not withdrawn while it is still a candidate. A host without
the readings that named it leaves the comment alone.

## Evidence on the incident

Red evidence is commented when its failed suites differ, by name, from the
incident's newest evidence, or when that evidence is green. Every merge onto a
red master is red on the same suites, and repeating that says nothing. The
repeated reading still counts as delivered to the incident and still refreshes
the alert. A host reading is compared over the suites it read: a known failure
outside its tier is neither repeated nor withdrawn by it.

A repeat is recorded without a comment: its marker, with its commit, is added to
the post that holds the newest evidence, which can be the incident body. The
order of evidence therefore follows the newest red commit, not the newest
commented one, and a late green on an earlier commit clears nothing. The record
is on GitHub, not in a host's state, so every host reads it and a run stays
known after its incident closes.

A host stores a red reading before it delivers it. Until the delivery, a hosted
green on the same commit changes nothing on that host.

## Order

An open, unblocked incident is the first candidate in the worker election,
ahead of semantic conflicts and feedback (`fleet_task_class._candidates`).
Until it closes, other merges are held or need a trial that adds no failure
([gate 8](auto-merge-lane.md#merging-through-a-suite-incident)), so resolving a
conflict first gains little.
