#!/usr/bin/env bash
# Classify a push to a fleet:approved PR as a mechanical rebase (net
# content unchanged) vs a real content change, so the auto-rereview workflow
# only strips fleet:approved when the diff actually changed.
#
# Reads three commit SHAs from the environment (the synchronize-event payload):
#   BEFORE   — the PR head before the push (github.event.before). Orphaned by a
#              force-push, so it may be unfetchable.
#   AFTER    — the PR head after the push (github.event.after).
#   BASE_SHA — the PR's *current* base tip (github.event.pull_request.base.sha),
#              i.e. the base AFTER any retarget performed by the same operation.
#
# Prints one or two lines to stdout (each `key=value`, routed to
# $GITHUB_OUTPUT):
#   rebase_only=true                  — net content unchanged (mechanical)
#   rebase_only=false
#   docs_only=true|false              — only with rebase_only=false: true when
#                                       every file whose NET content changed is
#                                       non-canon documentation (*.md outside
#                                       docs/design/ and the game design tiers,
#                                       docs/pr-screenshots/**)
#                                       — the workflow keeps fleet:approved for
#                                       that class instead of burning a full
#                                       re-review round on a wording delta
#                                       (measured: ~2/3 of re-review rounds
#                                       changed nothing; see the review-cycle
#                                       economics section of REVIEWER-PROTOCOL).
# Diagnostics go to stderr (surfaced in the Actions log). The decision is the
# stdout, not the exit status — exit is 0 on every decided path; a non-zero
# exit means the environment was malformed.
#
# Diffing both tips against BASE_SHA is wrong for a stacked child: once its
# parent squash-merges, the parent's original commits leave history,
# merge-base(BASE_SHA, BEFORE) falls back past the parent's fork point, and
# diff(mb, BEFORE) folds the parent's entire diff into the child's net diff —
# the before/after patch-ids differ even though the child's own change is
# byte-identical, and the mechanical rebase strips fleet:approved.
#
# BEFORE~N (N commits replayed on the pushed base) can be a squashed
# parent or a dropped PR commit. Excluding that prefix is safe only if
# merging it into the pushed base adds nothing, even when upstream edited
# another part of the same file. The event tip may have advanced since
# the replay and cannot establish what the push actually contains.
#
# Equal net diffs do not prove that AFTER still has everything BEFORE did. A
# child that undoes its parent's change has no net change there against the
# fork, so a replay or a merge that brings the change back looks mechanical.
# Merging BEFORE into AFTER with the parent's tip as merge base shows it:
# the result is AFTER only if nothing was lost. The three SHAs do not name
# that tip, but it lies between the fork and BEFORE, so every commit there
# must pass. The count N says nothing about it, because a replay can split
# or join commits.

set -uo pipefail

: "${BEFORE:?BEFORE (github.event.before) required}"
: "${AFTER:?AFTER (github.event.after) required}"
: "${BASE_SHA:?BASE_SHA (github.event.pull_request.base.sha) required}"

emit() { echo "rebase_only=$1"; }       # stdout: the decision, nothing else
emit_docs() { echo "docs_only=$1"; }    # second decision line (false-paths only)

# Non-canon documentation predicate for the docs-only delta class. Canon design
# docs re-review like code — their accuracy IS the product: the engine's
# docs/design/**, and the game repo's design tiers (GDD.md and irreden/docs/*
# outside irreden/docs/dev/). The auto re-review workflow runs this script for
# callers in other repositories too, so every caller's canon paths are listed
# here; each pattern is inert in a repo that doesn't have it.
is_docs_path() {  # $1 = repo-relative path
  case "$1" in
    docs/design/*) return 1 ;;
    GDD.md|*/GDD.md) return 1 ;;
    irreden/docs/dev/*) : ;;      # game dev docs: not canon — fall through
    irreden/docs/*) return 1 ;;
  esac
  case "$1" in
    docs/pr-screenshots/*) return 0 ;;
    *.md) return 0 ;;
    *) return 1 ;;
  esac
}

# docs_only decision for a real (non-mechanical) update: compare the two net
# diffs PER FILE (patch-id, rebase-invariant) so rebase noise from master never
# counts, and require every net-changed file to satisfy is_docs_path. Empty
# changed set (rename edge cases) is conservative: false.
docs_only_delta() {
  local f o n all any=false
  all=$( { git diff --no-renames --name-only "$OLD_BASE" "$BEFORE" &&
           git diff --no-renames --name-only "$NEW_BASE" "$AFTER"; } | sort -u ) || return 1
  while IFS= read -r f; do
    [ -n "$f" ] || continue
    # Git quotes unusual paths. Never treat the quoted form as a pathspec.
    [[ "$f" != '"'* ]] || return 1
    o=$(net_patch_id "$OLD_BASE" "$BEFORE" -- "$f") || return 1
    n=$(net_patch_id "$NEW_BASE" "$AFTER" -- "$f") || return 1
    [ "$o" = "$n" ] && continue
    any=true
    if ! is_docs_path "$f"; then echo false; return; fi
    echo "net-changed docs path: $f" >&2
  done <<EOF_FILES
$all
EOF_FILES
  if [ "$any" = true ]; then echo true; else echo false; fi
}

# Best-effort: make the commits we reason about present locally. The workflow
# checkout brings AFTER + the base tip; BEFORE is orphaned by the force-push and
# may or may not be fetchable. A missing origin (e.g. the hermetic test sandbox)
# fails closed to the local objects we already have.
git fetch --no-tags --quiet origin "$AFTER" "$BASE_SHA" 2>/dev/null || true
git cat-file -e "${BEFORE}^{commit}" 2>/dev/null \
  || git fetch --no-tags --quiet origin "$BEFORE" 2>/dev/null || true

# Net content of a tip against an explicit base, hashed by patch-id (stable
# across rebase/SHA churn). Empty stdout => "unknown", handled by the caller.
net_patch_id() {  # $1 = base  $2 = tip
  git --literal-pathspecs diff "$@" | git patch-id --verbatim | awk '{print $1}'
}

rereview() {  # [$1 = reason]
  echo "${1:-Cannot establish the PR diff} — re-reviewing." >&2
  emit false
  emit_docs false
  exit 0
}

unique_merge_base() {
  local bases
  bases=$(git merge-base --all "$1" "$2") || return 1
  [[ -n "$bases" && "$bases" != *$'\n'* ]] || return 1
  echo "$bases"
}

# The union driver keeps both sides of a conflict, which would hide a loss.
merge_trees() {
  git -c merge.renames=false -c merge.union.driver=false merge-tree --write-tree "$@"
}

# The Actions runner has no git identity, and commit-tree needs one.
probe_commit() {  # $1 = commit or tree  [$2 = parent]
  local tree
  tree=$(git rev-parse --verify "$1^{tree}") || return 1
  GIT_AUTHOR_NAME=fleet GIT_AUTHOR_EMAIL=fleet@localhost \
    GIT_COMMITTER_NAME=fleet GIT_COMMITTER_EMAIL=fleet@localhost \
    git commit-tree "$tree" ${2:+-p "$2"} -m probe
}

# Paths where merging BEFORE into AFTER, with $1 as merge base, conflicts or
# changes AFTER. Throwaway commits set the base because merge-tree has no
# --merge-base option before git 2.40. The conflicted names are needed beside
# the tree difference: a binary or deleted file can conflict and still leave
# AFTER's own copy in the tree.
lost_from() {  # $1 = commit or tree
  local base ours theirs out merged rc=0
  base=$(probe_commit "$1") || return 1
  ours=$(probe_commit "$AFTER" "$base") || return 1
  theirs=$(probe_commit "$BEFORE" "$base") || return 1
  out=$(merge_trees --name-only --no-messages "$ours" "$theirs") || rc=$?
  [ "$rc" -le 1 ] || return 1
  merged=${out%%$'\n'*}
  [ "$rc" = 0 ] || printf '%s\n' "${out#*$'\n'}"
  git diff --no-renames --name-only "$AFTER^{tree}" "$merged"
}

# Paths AFTER lost, over every commit that could be the parent's tip. All of
# them, not the first-parent line: a child can undo parent work inside its own
# merge of the parent. A commit older than the fork can fail on upstream edits
# alone, so it is retried with the fork merged in, and either result is a proof.
lost_paths() {  # $1 = fork
  local commits commit lost joined rc
  commits=$(git rev-list "$1..$BEFORE") || return 1
  for commit in $1 $commits; do
    [ "$commit" != "$BEFORE" ] || continue
    lost=$(lost_from "$commit") || return 1
    [ -n "$lost" ] || continue
    rc=0
    joined=$(merge_trees "$1" "$commit") || rc=$?
    [ "$rc" -le 1 ] || return 1
    if [ "$rc" = 0 ]; then
      lost=$(lost_from "$joined") || return 1
    fi
    [ -z "$lost" ] || printf '%s\n' "$lost"
  done
}

# A fast-forward can include merges of the base. BEFORE..AFTER would
# attribute upstream changes to the PR.
git merge-base --is-ancestor "$BEFORE" "$AFTER"
case $? in
  0)
    OLD_BASE=$(git merge-base "$BASE_SHA" "$BEFORE") || rereview
    NEW_BASE=$(git merge-base "$BASE_SHA" "$AFTER") || rereview
    FORK=$OLD_BASE
    ;;
  1)
    NEW_BASE=$(unique_merge_base "$BASE_SHA" "$AFTER") || rereview
    FORK=$(unique_merge_base "$NEW_BASE" "$BEFORE") || rereview
    N=$(git rev-list --count "$NEW_BASE..$AFTER") || rereview
    [ "$N" -gt 0 ] || rereview
    OLD_BASE=$(git rev-parse --verify --quiet "${BEFORE}~${N}^{commit}") || rereview
    if [[ "$OLD_BASE" != "$FORK" ]]; then
      # Between FORK and BEFORE, the candidate shares the same unique
      # merge base with NEW_BASE. Older or divergent candidates prove nothing.
      git merge-base --is-ancestor "$FORK" "$OLD_BASE" || rereview
      MERGED_TREE=$(git merge-tree --write-tree "$NEW_BASE" "$OLD_BASE") || rereview
      BASE_TREE=$(git rev-parse --verify "${NEW_BASE}^{tree}") || rereview
      [[ "$MERGED_TREE" == "$BASE_TREE" ]] || rereview
    fi
    ;;
  *) rereview ;;
esac

OLD_ID=$(net_patch_id "$OLD_BASE" "$BEFORE") || rereview
NEW_ID=$(net_patch_id "$NEW_BASE" "$AFTER") || rereview
[ -n "$OLD_ID" ] && [ -n "$NEW_ID" ] || rereview
echo "old net patch-id: '${OLD_ID:-<empty>}' (base ${OLD_BASE})" >&2
echo "new net patch-id: '${NEW_ID:-<empty>}' (base ${NEW_BASE})" >&2

if [ "$OLD_ID" = "$NEW_ID" ]; then
  LOST=$(lost_paths "$FORK") || rereview
  [ -z "$LOST" ] || rereview "The push may have lost reviewed changes in: ${LOST//$'\n'/, }"
  echo "Net content diff unchanged — mechanical rebase. Skipping re-review." >&2
  emit true
else
  echo "Net content diff changed — real update." >&2
  DOCS_ONLY=$(docs_only_delta) || DOCS_ONLY=false
  if [ "$DOCS_ONLY" = true ]; then
    LOST=$(lost_paths "$FORK") || rereview
    while IFS= read -r path; do
      [ -z "$path" ] || is_docs_path "$path" \
        || rereview "The push may have lost reviewed changes in: $path"
    done <<<"$LOST"
  fi
  emit false
  if [ "$DOCS_ONLY" = true ]; then
    echo "Every net-changed file is non-canon documentation — keeping approval." >&2
  else
    echo "Delta reaches code or canon docs — re-reviewing." >&2
  fi
  emit_docs "$DOCS_ONLY"
fi
