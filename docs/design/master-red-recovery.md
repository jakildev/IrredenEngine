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

An open incident is a row of the scout's merger projection, so it wakes that
chain on a fleet with no pull request to act on. The row comes from the host's
master-CI alert, or from the queue on a host without one. It stays until the
incident closes: the re-arm of an unchanged projection then runs the chain every
30 minutes, which retries an unfinished search and picks up later readings.

The lane's lock is a kernel lock on `automerge.lock`. A lane process started
from an image without it uses the directory `automerge.lock.d` and can outlive a
dispatcher reload. A holder therefore stands down while such a process lives, and
occupies that name itself, with a symlink the other image can neither replace nor
clear. A holder that was killed leaves the link; the next one clears it. Going back
to an image without the kernel lock needs that link removed by hand. On Windows,
where a symlink needs a privilege, only a directory that is already there is seen.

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

A named culprit is not withdrawn while it is still a candidate.

**One publisher.** The lane's lock covers one host, and two hosts can search at
once. A section is signed with its host's writer id, and only that host edits it.

- Another host leaves a named culprit alone and does not search. Where none is
  named it searches too, and when it finds the culprit it deletes the section and
  posts its own. An edit of a deleted comment fails, so the replaced host cannot
  write over the new section.
- After a post the thread is read again. The section that names a culprit stands,
  or else the oldest; a host deletes its own others and any that names none. An
  overlap of two hosts so ends with one section.
- A host that dies between those steps can leave no section, or a second one that
  names a culprit. The next pass of any host, or of that one, repairs it.

## Evidence on the incident

Red evidence is commented when its failed suites differ, by name, from the
incident's newest evidence, or when that evidence is green. Every merge onto a
red master is red on the same suites, and repeating that says nothing. The
repeated reading still counts as delivered to the incident and still refreshes
the alert. A host reading is compared over the suites it read: a known failure
outside its tier is neither repeated nor withdrawn by it.

A repeat is recorded without a comment of its own: its marker, with its commit
and suites, is added to a post, which can be the incident body. The record is on
GitHub, not in a host's state, so every host reads it and a run stays known after
its incident closes.

- **A post has one writer.** GitHub replaces a body whole and has no conditional
  edit, and a tracker lock covers one host. Each host therefore signs its red
  posts with a random id kept beside its tracker locks and adds markers only to
  its own. A host with no post on the incident makes one for its first repeat, so
  an incident gets at most one such comment per host.
- **A repeat has no place in the order.** It can sit in an older post than the
  newest evidence. A green is held against the newest evidence and against each
  writer's last repeats, so a late green on an earlier commit clears nothing.
- **A green can be told while a repeat is being recorded.** The writer reads the
  incident again after the edit, and comments the red if a green is now newest.

A host stores a red reading before it delivers it. Until the delivery, a hosted
green on the same commit changes nothing on that host.

## Order

An open, unblocked incident is the first candidate in the worker election,
ahead of semantic conflicts and feedback (`fleet_task_class._candidates`).
Until it closes, other merges are held or need a trial that adds no failure
([gate 8](auto-merge-lane.md#merging-through-a-suite-incident)), so resolving a
conflict first gains little.
