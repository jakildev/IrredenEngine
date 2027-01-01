#!/usr/bin/env bash
# Each case builds a throwaway git repo mirroring a synchronize-event graph
# and asserts the classify script's emitted rebase_only/docs_only decision.
#
# Hermetic: no live GitHub, no origin remote, no ~/.fleet. The script's
# best-effort `git fetch origin` fails closed to the local objects built here.

set -euo pipefail

SCRIPT_DIR=$(cd "$(dirname "$0")/.." && pwd)
SCRIPT="$SCRIPT_DIR/classify-auto-rereview.sh"

if [[ ! -f "$SCRIPT" ]]; then
    echo "SKIP: script not found at $SCRIPT" >&2
    exit 3  # skip status — run_all.sh must not count this as a pass
fi
if ! command -v git >/dev/null 2>&1; then
    echo "SKIP: git not available" >&2
    exit 0
fi

source "$SCRIPT_DIR/tests/lib_assert.sh"
TMPROOT=""
cleanup() { [[ -n "$TMPROOT" && -d "$TMPROOT" ]] && rm -rf "$TMPROOT"; }
trap cleanup EXIT
TMPROOT=$(mktemp -d)

# Deterministic commit identity + dates so SHAs don't depend on wall-clock.
export GIT_AUTHOR_NAME=test GIT_AUTHOR_EMAIL=t@t
export GIT_COMMITTER_NAME=test GIT_COMMITTER_EMAIL=t@t
export GIT_AUTHOR_DATE="2026-01-01T00:00:00 +0000"
export GIT_COMMITTER_DATE="2026-01-01T00:00:00 +0000"
# Never let rebase/commit open an editor.
export GIT_EDITOR=true GIT_SEQUENCE_EDITOR=true

new_repo() {  # $1 = name -> echoes path
    local d="$TMPROOT/$1"
    git -c init.defaultBranch=master init -q "$d"
    ( cd "$d" && echo base > base.txt && git add base.txt && git commit -qm M0 )
    echo "$d"
}

add() {  # $1 = repo  $2 = file  $3 = msg
    ( cd "$1" && echo "$2" > "$2" && git add "$2" && git commit -qm "$3" )
}

classify() {  # $1 = repo  BEFORE AFTER BASE_SHA — echoes the decision line
    ( cd "$1" && BEFORE="$2" AFTER="$3" BASE_SHA="$4" bash "$SCRIPT" 2>/dev/null ) || echo "classifier exited $?"
}

expect() {  # $1 = label  $2 = got  $3 = want
    if [[ "$2" == "$3" ]]; then ok "$1 -> $2"; else bad "$1: got '$2' want '$3'"; fi
}

# --- T1: stacked child retargeted after parent SQUASH-merge ------------------
echo "T1: retarget-after-squash-merge (the bug) -> rebase_only=true"
R=$(new_repo t1)
git -C "$R" checkout -q -b parent
add "$R" parent1.txt p1
add "$R" parent2.txt p2
PARENT_TIP=$(git -C "$R" rev-parse HEAD)
git -C "$R" checkout -q -b child
add "$R" child1.txt c1
add "$R" child2.txt c2
BEFORE=$(git -C "$R" rev-parse HEAD)
git -C "$R" checkout -q master
git -C "$R" merge --squash -q parent >/dev/null
git -C "$R" commit -qm "squash parent"
BASE_SHA=$(git -C "$R" rev-parse HEAD)
git -C "$R" rebase -q --onto master "$PARENT_TIP" child >/dev/null
AFTER=$(git -C "$R" rev-parse child)
expect "T1" "$(classify "$R" "$BEFORE" "$AFTER" "$BASE_SHA")" "rebase_only=true"

# --- T2: in-place catch-up rebase onto advanced master -----------------------
echo "T2: in-place catch-up rebase, child diff unchanged -> rebase_only=true"
R=$(new_repo t2)
git -C "$R" checkout -q -b feature
add "$R" child1.txt c1
add "$R" child2.txt c2
BEFORE=$(git -C "$R" rev-parse HEAD)
git -C "$R" checkout -q master
add "$R" master_extra.txt m1
BASE_SHA=$(git -C "$R" rev-parse HEAD)
git -C "$R" checkout -q feature
git -C "$R" rebase -q master >/dev/null
AFTER=$(git -C "$R" rev-parse HEAD)
expect "T2" "$(classify "$R" "$BEFORE" "$AFTER" "$BASE_SHA")" "rebase_only=true"

# --- T3: real content change (amended tip) -----------------------------------
echo "T3: real content change -> rebase_only=false"
R=$(new_repo t3)
BASE_SHA=$(git -C "$R" rev-parse master)
git -C "$R" checkout -q -b feature
add "$R" child1.txt c1
add "$R" child2.txt c2
BEFORE=$(git -C "$R" rev-parse HEAD)
( cd "$R" && echo "edited content" > child2.txt && git add child2.txt \
    && git commit -q --amend -m c2 )
AFTER=$(git -C "$R" rev-parse HEAD)
expect "T3" "$(classify "$R" "$BEFORE" "$AFTER" "$BASE_SHA")" \
    "rebase_only=false"$'\n'"docs_only=false"

# --- T4: BEFORE unavailable (orphaned, unfetchable) --------------------------
echo "T4: before commit unavailable -> rebase_only=false (conservative)"
R=$(new_repo t4)
BASE_SHA=$(git -C "$R" rev-parse master)
git -C "$R" checkout -q -b feature
add "$R" child1.txt c1
AFTER=$(git -C "$R" rev-parse HEAD)
BEFORE=0000000000000000000000000000000000000000
expect "T4" "$(classify "$R" "$BEFORE" "$AFTER" "$BASE_SHA")" \
    "rebase_only=false"$'\n'"docs_only=false"

# --- T5: plain force-push, identical tree, new SHA ---------------------------
echo "T5: no-op force-push (same tree, new SHA) -> rebase_only=true"
R=$(new_repo t5)
BASE_SHA=$(git -C "$R" rev-parse master)
git -C "$R" checkout -q -b feature
add "$R" child1.txt c1
add "$R" child2.txt c2
BEFORE=$(git -C "$R" rev-parse HEAD)
# Re-committing the identical tree with a later committer date yields a new
# SHA over the same tree, mirroring a bare `git push --force` with no edits.
GIT_COMMITTER_DATE="2026-02-02T00:00:00 +0000" \
    git -C "$R" commit -q --amend --no-edit
AFTER=$(git -C "$R" rev-parse HEAD)
[[ "$AFTER" != "$BEFORE" ]] || bad "T5 setup: AFTER SHA should differ from BEFORE"
expect "T5" "$(classify "$R" "$BEFORE" "$AFTER" "$BASE_SHA")" "rebase_only=true"

add_at() {  # $1 = repo  $2 = (possibly nested) path  $3 = content  $4 = msg
    ( cd "$1" && mkdir -p "$(dirname "$2")" && echo "$3" > "$2" \
        && git add "$2" && git commit -qm "$4" )
}

# --- T6: docs-only amend (non-canon .md) -> docs_only=true -------------------
echo "T6: net delta touches only a non-canon .md -> docs_only=true"
R=$(new_repo t6)
BASE_SHA=$(git -C "$R" rev-parse master)
git -C "$R" checkout -q -b feature
add_at "$R" "docs/agents/notes.md" "v1" doc
add "$R" child1.txt c1
BEFORE=$(git -C "$R" rev-parse HEAD)
add_at "$R" "docs/agents/notes.md" "v2 wording tweak" doc-amend
AFTER=$(git -C "$R" rev-parse HEAD)
expect "T6" "$(classify "$R" "$BEFORE" "$AFTER" "$BASE_SHA")" \
    "rebase_only=false"$'\n'"docs_only=true"

# --- T7: canon design doc (docs/design/**) -> docs_only=false ----------------
echo "T7: net delta touches a canon design doc -> docs_only=false"
R=$(new_repo t7)
BASE_SHA=$(git -C "$R" rev-parse master)
git -C "$R" checkout -q -b feature
add_at "$R" "docs/design/feature.md" "v1" design
BEFORE=$(git -C "$R" rev-parse HEAD)
add_at "$R" "docs/design/feature.md" "v2 changed intent" design-amend
AFTER=$(git -C "$R" rev-parse HEAD)
expect "T7" "$(classify "$R" "$BEFORE" "$AFTER" "$BASE_SHA")" \
    "rebase_only=false"$'\n'"docs_only=false"

# --- T8: mixed .md + code delta -> docs_only=false ---------------------------
echo "T8: net delta mixes docs and code -> docs_only=false"
R=$(new_repo t8)
BASE_SHA=$(git -C "$R" rev-parse master)
git -C "$R" checkout -q -b feature
add_at "$R" "docs/agents/notes.md" "v1" doc
add "$R" child1.txt c1
BEFORE=$(git -C "$R" rev-parse HEAD)
( cd "$R" && echo "v2" > docs/agents/notes.md && echo "edited" > child1.txt \
    && git add docs/agents/notes.md child1.txt && git commit -qm mixed-amend )
AFTER=$(git -C "$R" rev-parse HEAD)
expect "T8" "$(classify "$R" "$BEFORE" "$AFTER" "$BASE_SHA")" \
    "rebase_only=false"$'\n'"docs_only=false"

# The upstream code change belongs to neither PR diff, even though the
# amended notes were replayed onto a different base.
echo "T9: docs-only amend atop a catch-up rebase -> docs_only=true"
R=$(new_repo t9)
git -C "$R" checkout -q -b feature
add_at "$R" ".fleet/status/notes-42.md" "notes v1" notes
BEFORE=$(git -C "$R" rev-parse HEAD)
git -C "$R" checkout -q master
add "$R" master_code.txt m1
BASE_SHA=$(git -C "$R" rev-parse master)
git -C "$R" checkout -q feature
git -C "$R" rebase -q master >/dev/null
( cd "$R" && echo "notes v2 amended" > .fleet/status/notes-42.md \
    && git add .fleet/status/notes-42.md && git commit -q --amend -m notes )
AFTER=$(git -C "$R" rev-parse HEAD)
expect "T9" "$(classify "$R" "$BEFORE" "$AFTER" "$BASE_SHA")" \
    "rebase_only=false"$'\n'"docs_only=true"

review=$'rebase_only=false\ndocs_only=false'
R=$(new_repo merges)
git -C "$R" checkout -qb feature
add_at "$R" logic.py $'if active:\n    work()\n    finish()' feature
BEFORE=$(git -C "$R" rev-parse HEAD)
dedent() {
    printf 'if active:\n    work()\nfinish()\n' > "$R/logic.py"
}
dedent
git -C "$R" commit -qa --amend --no-edit
expect "force-pushed dedent" "$(classify "$R" "$BEFORE" HEAD master)" "$review"
git -C "$R" checkout -q master
add "$R" upstream.py upstream
git -C "$R" checkout -qb merged "$BEFORE"
git -C "$R" merge -q --no-edit master
MERGED=$(git -C "$R" rev-parse HEAD)
expect "clean merge" "$(classify "$R" "$BEFORE" HEAD master)" "rebase_only=true"
add "$R" notes.md docs
expect "merge plus docs" "$(classify "$R" "$BEFORE" HEAD master)" $'rebase_only=false\ndocs_only=true'
dedent
git -C "$R" commit -qam dedent
expect "merge plus docs and dedent" "$(classify "$R" "$BEFORE" HEAD master)" "$review"
git -C "$R" checkout -qb indentation "$MERGED"
dedent
git -C "$R" commit -qam dedent
expect "merge plus dedent" "$(classify "$R" "$BEFORE" HEAD master)" "$review"
git -C "$R" checkout -qb code "$MERGED"
add "$R" extra.py code
expect "merge plus code" "$(classify "$R" "$BEFORE" HEAD master)" "$review"
git -C "$R" checkout -qb binary "$MERGED"
printf '\0binary' > "$R/data.bin"
git -C "$R" add data.bin
git -C "$R" commit -qm binary
expect "merge plus binary" "$(classify "$R" "$BEFORE" HEAD master)" "$review"
git -C "$R" checkout -qb edited "$MERGED"
echo 'finish()' >> "$R/logic.py"
git -C "$R" commit -qa --amend --no-edit
expect "edit inside merge" "$(classify "$R" "$BEFORE" HEAD master)" "$review"
git -C "$R" checkout -q master
add "$R" more.py more
git -C "$R" checkout -qb again "$MERGED"
git -C "$R" merge -q --no-edit master
expect "second clean merge" "$(classify "$R" "$MERGED" HEAD master)" "rebase_only=true"
git -C "$R" checkout -q master
add_at "$R" logic.py 'upstream()' conflict
git -C "$R" checkout -q again
if git -C "$R" merge -q --no-edit master; then
    bad "changed resolution setup: expected a conflict in logic.py"
    summarize
fi
add_at "$R" logic.py 'resolved()' resolution
expect "changed resolution" "$(classify "$R" "$MERGED" HEAD master)" "$review"

R=$(new_repo prefix)
git -C "$R" checkout -qb guard
add "$R" guard.py guard
git -C "$R" checkout -qb feature
add "$R" own.py own
add "$R" extra.py extra
git -C "$R" checkout -qb replay master
add "$R" own.py own
expect "drop first of two" "$(classify "$R" feature~1 replay master)" "$review"
add "$R" extra.py extra
expect "drop first of three" "$(classify "$R" feature replay master)" "$review"

git -C "$R" checkout -qb notes guard
add_at "$R" notes.md v1 notes
git -C "$R" checkout -qb amended master
add_at "$R" notes.md v2 amended
expect "drop guard and amend Markdown" "$(classify "$R" notes amended master)" "$review"

git -C "$R" checkout -qb conflict master
add_at "$R" guard.py different upstream
git -C "$R" checkout -qb conflicted-replay
add "$R" own.py own
expect "conflicting upstream guard" "$(classify "$R" feature~1 HEAD conflict)" "$review"

git -C "$R" checkout -q master
add "$R" upstream.py upstream
git -C "$R" checkout -qb advanced
add "$R" own.py own
expect "drop after upstream advance" "$(classify "$R" feature~1 advanced master)" "$review"
git -C "$R" checkout -q master
# Pinned dates can otherwise make a one-commit squash identical to its parent branch.
git -C "$R" merge --squash -q guard >/dev/null
git -C "$R" commit -qm "squash parent"
expect "guard only in later event tip" "$(classify "$R" feature~1 advanced master)" "$review"
git -C "$R" checkout -qb retarget
add "$R" own.py own
expect "squash with unrelated file" "$(classify "$R" feature~1 retarget master)" "rebase_only=true"
git -C "$R" checkout -q master
git -C "$R" revert --no-edit HEAD >/dev/null
git -C "$R" checkout -qb reverted
add "$R" own.py own
expect "drop after reverted squash" "$(classify "$R" feature~1 reverted master)" "$review"

git -C "$R" checkout -qb combined master
echo own.py > "$R/own.py"
git -C "$R" add own.py
add "$R" extra.py combined
git -C "$R" checkout -qb split master
add "$R" own.py own
add "$R" extra.py extra
expect "split puts candidate below fork" "$(classify "$R" combined split master)" "$review"

R=$(new_repo shared)
lines=$'\none\ntwo\nthree\nfour\nfive\nend'
add_at "$R" shared.txt "start$lines" initial
git -C "$R" checkout -qb parent
add_at "$R" shared.txt "parent$lines" parent
git -C "$R" checkout -qb child
add "$R" own.py own
git -C "$R" checkout -q master
echo upstream >> "$R/shared.txt"
git -C "$R" commit -qam upstream
git -C "$R" merge --squash -q parent >/dev/null
git -C "$R" commit -qm "squash parent"
git -C "$R" checkout -qb retarget
add "$R" own.py own
expect "squash with independent same-file edit" "$(classify "$R" child retarget master)" "rebase_only=true"

text=$'a\nb\nc'
own=$'one\ntwo\nthree'
docs_kept=$'rebase_only=false\ndocs_only=true'

branch() {  # $1 = repo  $2 = new branch  [$3 = start]
    git -C "$1" checkout -qb "$2" ${3:+"$3"}
}

new_text_repo() {  # $1 = name -> echoes path
    local d
    d=$(new_repo "$1")
    add_at "$d" f.txt "$text" initial
    echo "$d"
}

new_undo_stack() {  # $1 = name -> echoes path, on a child that removed its parent's line
    local d
    d=$(new_text_repo "$1")
    branch "$d" parent
    add_at "$d" f.txt "$text"$'\nskip=1' parent
    branch "$d" child
    add_at "$d" f.txt "$text" undo
    echo "$d"
}

squash_parent() {  # $1 = repo; leaves master checked out
    git -C "$1" checkout -q master
    git -C "$1" merge --squash -q parent >/dev/null
    git -C "$1" commit -qm "squash parent"
}

add_own_in_three() {  # $1 = repo
    add_at "$1" own.py one own1
    add_at "$1" own.py $'one\ntwo' own2
    add_at "$1" own.py "$own" own3
}

R=$(new_undo_stack undo)
add "$R" own.py own
squash_parent "$R"
branch "$R" replay
add "$R" own.py own
expect "dropped undo of the parent" "$(classify "$R" child replay master)" "$review"

R=$(new_undo_stack undo-docs)
add_at "$R" notes.md v1 notes
squash_parent "$R"
branch "$R" replay
add_at "$R" notes.md v2 notes
expect "dropped undo and amended Markdown" "$(classify "$R" child replay master)" "$review"

# The conflicted merge keeps AFTER's copy of a binary, so only the conflicted
# name reports the loss.
binary_undo() {  # $1 = repo name  $2 = binary path -> echoes the decision
    local d
    d=$(new_repo "$1")
    put_binary() { printf "$2"'\0bc\n' > "$d/$1"; git -C "$d" add "$1"; }
    put_binary "$2" a
    git -C "$d" commit -qm initial
    branch "$d" parent
    put_binary "$2" b
    git -C "$d" commit -qm parent
    branch "$d" child
    put_binary "$2" a
    git -C "$d" commit -qm undo
    add_at "$d" notes.md v1 notes
    squash_parent "$d"
    put_binary "$2" c
    git -C "$d" commit -qm upstream
    branch "$d" replay
    add_at "$d" notes.md v2 notes
    classify "$d" child replay master
}
expect "dropped undo of a binary" "$(binary_undo undo-binary logic.dat)" "$review"
expect "dropped undo of a binary Markdown file" "$(binary_undo undo-binary-docs memo.md)" "$docs_kept"

R=$(new_text_repo undo-delete)
branch "$R" parent
git -C "$R" rm -q f.txt
git -C "$R" commit -qm parent
branch "$R" child
add_at "$R" f.txt "$text" restore
add "$R" own.py own
squash_parent "$R"
branch "$R" replay
add "$R" own.py own
expect "dropped restore of a file the parent deleted" "$(classify "$R" child replay master)" "$review"

R=$(new_undo_stack undo-then-merge)
git -C "$R" checkout -q master
add "$R" upstream.py upstream
git -C "$R" checkout -q child
git -C "$R" merge -q --no-edit master
add "$R" own.py own
squash_parent "$R"
branch "$R" replay
add "$R" own.py own
expect "dropped undo below a merge of master" "$(classify "$R" child replay master)" "$review"

R=$(new_text_repo undo-in-merge)
branch "$R" parent
add_at "$R" f.txt "$text"$'\nskip=1' parent
branch "$R" child master
git -C "$R" merge -q --no-ff --no-edit -s ours parent
add "$R" own.py own
squash_parent "$R"
branch "$R" replay
add "$R" own.py own
expect "dropped undo inside the merge of the parent" "$(classify "$R" child replay master)" "$review"

R=$(new_repo undo-union)
add_at "$R" .gitattributes '*.txt merge=union' attributes
add_at "$R" f.txt "$text" initial
branch "$R" parent
add_at "$R" f.txt "$text"$'\nskip=1' parent
branch "$R" child
add_at "$R" f.txt "$text" undo
add "$R" own.py own
squash_parent "$R"
add_at "$R" f.txt "$text"$'\nskip=2' upstream
branch "$R" replay
add "$R" own.py own
expect "dropped undo under merge=union" "$(classify "$R" child replay master)" "$review"

R=$(new_undo_stack undo-split)
add_at "$R" own.py "$own" own
squash_parent "$R"
branch "$R" split
add_own_in_three "$R"
expect "dropped undo, survivor split in three" "$(classify "$R" child split master)" "$review"
echo notes > "$R/notes.md"
git -C "$R" add notes.md
git -C "$R" commit -q --amend --no-edit
expect "dropped undo, split survivor plus Markdown" "$(classify "$R" child split master)" "$review"

R=$(new_text_repo undo-split-parent)
branch "$R" parent
add "$R" other.py other
add_at "$R" f.txt "$text"$'\nskip=1' parent
branch "$R" child
add_at "$R" f.txt "$text" undo
add_at "$R" own.py "$own" own
squash_parent "$R"
branch "$R" split
add_own_in_three "$R"
expect "dropped undo, split survivor, two parent commits" "$(classify "$R" child split master)" "$review"

R=$(new_undo_stack undo-merge)
add "$R" own.py own
squash_parent "$R"
branch "$R" merged child
git -C "$R" merge -q --no-edit master
expect "merge of the squashed parent reverts the undo" "$(classify "$R" child merged master)" "$review"
add "$R" notes.md notes
expect "the same merge plus Markdown" "$(classify "$R" child merged master)" "$review"

R=$(new_text_repo parent-rewrite)
branch "$R" parent
add_at "$R" f.txt "$text"$'\ndebug=1' parent
add_at "$R" f.txt "$text"$'\nkeep=1' rewrite
branch "$R" child
add "$R" own.py own
squash_parent "$R"
branch "$R" replay
add "$R" own.py own
expect "parent rewrote its own line" "$(classify "$R" child replay master)" "rebase_only=true"

R=$(new_text_repo parent-merge)
branch "$R" parent
add "$R" parent.py parent
git -C "$R" checkout -q master
add_at "$R" f.txt $'a\nb\nc1' upstream1
git -C "$R" checkout -q parent
git -C "$R" merge -q --no-edit master
branch "$R" child
add "$R" own.py own
git -C "$R" checkout -q master
add_at "$R" f.txt $'a\nb\nc2' upstream2
squash_parent "$R"
branch "$R" replay
add "$R" own.py own
expect "parent merged master, upstream edits again" "$(classify "$R" child replay master)" "rebase_only=true"

R=$(new_text_repo older-parent)
branch "$R" parent
add "$R" parent1.py parent1
branch "$R" child
add "$R" own.py own
git -C "$R" checkout -q parent
add "$R" parent2.py parent2
squash_parent "$R"
branch "$R" replay
add "$R" own.py own
expect "child forked from an older parent commit" "$(classify "$R" child replay master)" "rebase_only=true"
no_identity=$(
    unset GIT_AUTHOR_NAME GIT_AUTHOR_EMAIL GIT_COMMITTER_NAME GIT_COMMITTER_EMAIL
    export GIT_CONFIG_GLOBAL=/dev/null GIT_CONFIG_SYSTEM=/dev/null
    export GIT_CONFIG_COUNT=1 GIT_CONFIG_KEY_0=user.useConfigOnly GIT_CONFIG_VALUE_0=true
    if git -C "$R" commit-tree "HEAD^{tree}" -m probe >/dev/null 2>&1; then
        echo "setup: git found an identity"
    fi
    classify "$R" child replay master
)
expect "squash retarget without a git identity" "$no_identity" "rebase_only=true"

R=$(new_text_repo resolved)
branch "$R" child
add_at "$R" f.txt $'a\nb\nchild' edit
add "$R" own.py own
git -C "$R" checkout -q master
add_at "$R" f.txt $'a\nb\nmaster' upstream
git -C "$R" checkout -q child
if git -C "$R" merge -q --no-edit master >/dev/null 2>&1; then
    bad "resolved conflict setup: expected a conflict in f.txt"
    summarize
fi
add_at "$R" f.txt $'a\nb\nboth' resolution
git -C "$R" checkout -q master
add "$R" upstream.py upstream
branch "$R" merged child
git -C "$R" merge -q --no-edit master
expect "clean merge after a resolved conflict" "$(classify "$R" child merged master)" "rebase_only=true"

R=$(new_text_repo retarget-docs)
branch "$R" parent
add "$R" parent.py parent
branch "$R" child
add "$R" own.py own
add_at "$R" notes.md v1 notes
squash_parent "$R"
branch "$R" replay
add "$R" own.py own
add_at "$R" notes.md v2 notes
expect "squash retarget that amends Markdown" "$(classify "$R" child replay master)" "$docs_kept"

summarize
