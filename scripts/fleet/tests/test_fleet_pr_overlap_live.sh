#!/usr/bin/env bash
set -uo pipefail

SCRIPT_DIR=$(cd "$(dirname "$0")/.." && pwd)
source "$(dirname "$0")/lib_preflight.sh"
SUBJECT="$SCRIPT_DIR/fleet-pr-overlap"
if [[ ! -x "$SUBJECT" ]]; then
    echo "SKIP: subject under test missing at $SUBJECT" >&2
    exit 3
fi
source "$(dirname "$0")/lib_assert.sh"

source "$(dirname "$0")/lib_pr_overlap.sh"

branch_from ours master
edit_line src/y.txt 5 ours
commit_all ours
publish_pr 11 ours
branch_from neighbor master
edit_line src/y.txt 5 theirs
commit_all theirs
publish_pr 12 neighbor
branch_from apart master
edit_line src/z.txt 4 apart
commit_all apart
publish_pr 13 apart
branch_from later master
edit_line src/y.txt 20 later
commit_all later
publish_pr 14 later
g checkout -q ours
shared=$(pr_row 12 neighbor master false - src/y.txt)
apart=$(pr_row 13 apart master false - src/z.txt)
park='[{"name":"fleet:awaiting-infra"}]'
marker='"Parked-until: #71"'
parked=$(PR_ROW_BODY_JSON="$marker" PR_ROW_LABELS_JSON="$park" pr_row 12 neighbor master false - src/y.txt)
printf 'Closes #71\n' > "$TMP/body"

for change in label base head body open close; do
    reset_stub
    before=$apart
    case "$change" in
        label) after=$(PR_ROW_LABELS_JSON="$park" pr_row 13 apart master false - src/z.txt) ;;
        base) after=$(pr_row 13 apart ours false - src/z.txt) ;;
        head) after=$(PR_ROW_OID="$MASTER" pr_row 13 apart master false - src/z.txt) ;;
        body) after=$(PR_ROW_BODY_JSON="$marker" pr_row 13 apart master false - src/z.txt) ;;
        open) before=""; after=$apart ;;
        close) after="" ;;
    esac
    pr_json "$GH_STUB_DIR/prs.1.json" "$shared" "$before"
    pr_json "$GH_STUB_DIR/prs.json" "$shared" "$after"
    run_tool
    assert_rc 3 "unrelated $change keeps the block"
    assert_eq "$(cat "$GH_STUB_DIR/calls")" 2 "unrelated $change takes two readings"
done

for change in label body head base enter leave; do
    before=$shared
    after=$parked
    expected=1
    row='src/y.txt sequenced'
    case "$change" in
        label) before=$(PR_ROW_BODY_JSON="$marker" pr_row 12 neighbor master false - src/y.txt) ;;
        body) before=$(PR_ROW_LABELS_JSON="$park" pr_row 12 neighbor master false - src/y.txt) ;;
        head) after=$(PR_ROW_OID=$(oid later) pr_row 12 neighbor master false - src/y.txt)
              row='src/y.txt clean' ;;
        base) after=$(pr_row 12 neighbor apart false - src/y.txt)
              expected=3; row='src/y.txt conflicts' ;;
        enter) before="" ;;
        leave) after=""; expected=0; row='VERDICT: clean' ;;
    esac
    for frequency in once twice; do
        reset_stub
        pr_json "$GH_STUB_DIR/issues.json" "$(issue_row 71 OPEN)"
        pr_json "$GH_STUB_DIR/prs.1.json" "$before"
        pr_json "$GH_STUB_DIR/prs.json" "$after"
        if [[ "$frequency" == twice ]]; then
            cp "$GH_STUB_DIR/prs.1.json" "$GH_STUB_DIR/prs.3.json"
        fi
        run_tool --body-file "$TMP/body"
        assert_eq "$(cat "$GH_STUB_DIR/calls")" 3 "$change $frequency reuses the closing reading"
        if [[ "$frequency" == once ]]; then
            assert_rc "$expected" "$change once regrades"
            assert_contains "$OUT" "$row" "$change once uses the new rows"
        else
            assert_rc 2 "$change twice is ungraded"
            assert_contains "$ERR" "#12" "$change twice names the competitor"
            assert_absent "$OUT" "VERDICT:" "$change twice emits no verdict"
        fi
    done
done

reset_stub
pr_json "$GH_STUB_DIR/prs.json" "$apart"
run_tool --body-file "$TMP/body"
assert_rc 0 "disjoint competitors need no issue graph"
assert_eq "$(cat "$GH_STUB_DIR/issue-calls" 2>/dev/null || echo 0)" 0 "no issue calls"

reset_stub
missing=$(PR_ROW_OID=aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa pr_row 12 neighbor master false - src/y.txt)
pr_json "$GH_STUB_DIR/prs.1.json" "$missing"
pr_json "$GH_STUB_DIR/prs.json" "$shared"
run_tool
assert_rc 3 "a missing advertised commit recovers on the next reading"
assert_eq "$(cat "$GH_STUB_DIR/calls")" 3 "replacement head is checked again"

reset_stub
pr_json "$GH_STUB_DIR/prs.2.json" "$missing"
pr_json "$GH_STUB_DIR/prs.json" "$shared"
run_tool
assert_rc 3 "an incomplete closing reading gets one fresh grade"
assert_eq "$(cat "$GH_STUB_DIR/calls")" 4 "a missing closing commit cannot supply an opening"

reset_stub
pr_json "$GH_STUB_DIR/prs.1.json" "$apart"
pr_json "$GH_STUB_DIR/prs.json" "$(PR_ROW_OID=$MASTER pr_row 13 apart master false - src/z.txt)"
run_tool --base apart
assert_rc 3 "a stale parent still blocks"
assert_eq "$(cat "$GH_STUB_DIR/calls")" 3 "a non-sharing parent head triggers a regrade"

branch_from deleted master
g rm -q src/y.txt
commit_all deleted
publish_pr 15 deleted
branch_from moved master
g mv src/y.txt src/new.txt
edit_line src/new.txt 5 moved
commit_all moved
publish_pr 16 moved
branch_from emptied master
awk 'NR != 5' "$WORK/src/y.txt" > "$WORK/temp"
mv "$WORK/temp" "$WORK/src/y.txt"
commit_all emptied
deleted_row=$(pr_row 15 deleted master false - src/y.txt)
moved_row=$(pr_row 16 moved master false - src/new.txt | sed 's/"path":/"changeType":"RENAMED","path":/')
for shape in delete reverse-delete move reverse-move move-delete delete-move emptied ordinary; do
    branch=ours
    row=$shared
    number=12
    case "$shape" in
        delete) branch=deleted; detail='HEAD deleted, PR edited' ;;
        reverse-delete) row=$deleted_row; number=15; detail='HEAD edited, PR deleted' ;;
        move) branch=moved; detail='HEAD moved to src/new.txt, PR edited' ;;
        reverse-move) row=$moved_row; number=16; detail='HEAD edited, PR moved to src/new.txt' ;;
        move-delete) branch=moved; row=$deleted_row; number=15; detail='HEAD moved to src/new.txt, PR deleted' ;;
        delete-move) branch=deleted; row=$moved_row; number=16; detail='HEAD deleted, PR moved to src/new.txt' ;;
        emptied) branch=emptied; detail="HEAD deleted block, PR edited 'theirs'" ;;
        ordinary) detail="" ;;
    esac
    g checkout -q "$branch"
    pr_json "$TMP/rows" "$row"
    run_tool --pr-json "$TMP/rows"
    assert_rc 3 "$shape blocks"
    assert_eq "$(row_count)" 1 "$shape has one row"
    assert_eq "$(printf '%s\n' "$OUT" | head -1)" "#$number src/y.txt conflicts${detail:+ ($detail)}" "$shape names both sides"
done

summarize
