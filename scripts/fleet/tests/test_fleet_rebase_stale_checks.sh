#!/usr/bin/env bash
# End-to-end stale-check refresh, once-per-master memo and outstanding-bound
# coverage.

set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "$0")/.." && pwd)"
source "$(dirname "$0")/lib_preflight.sh"
source "$(dirname "$0")/lib_assert.sh"
source "$(dirname "$0")/lib_pending_review.sh"
REBASE="$SCRIPT_DIR/fleet-rebase"

if [[ ! -x "$REBASE" ]]; then
    echo "SKIP: fleet-rebase not executable at $REBASE" >&2
    exit 3
fi

TMPROOT=$(mktemp -d)
trap 'rm -rf "$TMPROOT"' EXIT
export HOME="$TMPROOT"
export FLEET_ENGINE_ROOT="$TMPROOT/src/IrredenEngine"
export FLEET_STATE_DIR="$TMPROOT/.fleet/state"
export FLEET_REBASE_SCRATCH="$TMPROOT/.fleet/rebase-scratch"
export FLEET_ALERTS_DIR="$TMPROOT/.fleet/alerts"
unset FLEET_REBASE_STALE_REFRESH_MAX FLEET_REBASE_HUNG_LOCK_ESCALATE_N FLEET_REBASE_NOW
export TEST_STRAY_QUEUE_READS="$TMPROOT/stray-queue-reads"
export GIT_AUTHOR_NAME=test GIT_AUTHOR_EMAIL=test@test
export GIT_COMMITTER_NAME=test GIT_COMMITTER_EMAIL=test@test
mkdir -p "$FLEET_STATE_DIR/projections" "$TMPROOT/bin"

REMOTE="$TMPROOT/remote.git"
AUTHOR="$TMPROOT/author"
ENGINE="$FLEET_ENGINE_ROOT"
git init --bare -b master "$REMOTE" >/dev/null
git clone -q "$REMOTE" "$AUTHOR"
git -C "$AUTHOR" config commit.gpgsign false
echo base > "$AUTHOR/base.txt"
git -C "$AUTHOR" add base.txt
git -C "$AUTHOR" commit -q -m base
git -C "$AUTHOR" push -q origin master
git -C "$AUTHOR" checkout -q -b feature
echo feature > "$AUTHOR/feature.txt"
git -C "$AUTHOR" add feature.txt
git -C "$AUTHOR" commit -q -m feature
git -C "$AUTHOR" push -q origin feature
git -C "$AUTHOR" checkout -q master
echo master-one >> "$AUTHOR/base.txt"
git -C "$AUTHOR" commit -q -am master-one
git -C "$AUTHOR" push -q origin master
git clone -q "$REMOTE" "$ENGINE"
git -C "$ENGINE" config commit.gpgsign false
export TEST_REMOTE="$REMOTE" TEST_PENDING_REVIEW="$TMPROOT/pending-review.json"

printf '%s\n' '{"prs":[{"repo":"engine","number":7,"headRefName":"feature","baseRefName":"master","mergeable":"MERGEABLE","labels":["fleet:approved"]}]}' \
    > "$FLEET_STATE_DIR/projections/merger.json"

cat > "$TMPROOT/bin/gh" <<'GHEOF'
#!/usr/bin/env bash
set -euo pipefail
test_case=${TEST_CASE:-green}
base=master
labels='[{"name":"fleet:approved"}]'
head_conclusion=failure
master_created=2026-01-02T00:00:00Z
master_conclusion=success
head_extra=''
child=''
child_census=''
merge_parents='[{}]'
extra_prs=''
extra_census=''
if [[ "$test_case" == "suites" ]]; then
    pr=8
    branch=feature-suites
    master_conclusion=failure
elif [[ "$test_case" == "mixed_suites" ]]; then
    pr=11
    branch=feature-mixed-suites
    master_conclusion=failure
elif [[ "$test_case" == "stale_inherited" ]]; then
    pr=12
    branch=feature-stale-inherited
    head_extra=',{"id":102,"path":".github/workflows/inherited.yml","status":"completed","conclusion":"failure","created_at":"2026-01-01T00:00:00Z"}'
elif [[ "$test_case" == "late_reviewing" || "$test_case" == "late_pending" ]]; then
    pr=13
    branch=feature-late-reviewing
elif [[ "$test_case" == "head_moved" ]]; then
    pr=14
    branch=feature-head-moved
elif [[ "$test_case" == bound ]]; then
    pr=15
    branch=feature-bound-a
    second=$(git --git-dir="$TEST_REMOTE" rev-parse refs/heads/feature-bound-b)
    extra_prs=',{"number":16,"createdAt":"2026-01-01T02:00:00Z","headRefName":"feature-bound-b","headRefOid":"'"$second"'","baseRefName":"master","mergeable":"MERGEABLE","labels":[{"name":"fleet:approved"}]}'
    extra_census=',{"number":16}'
elif [[ "$test_case" == leave_* ]]; then
    pr=9
    branch=feature-leave
    case "$test_case" in
        leave_green) head_conclusion=success ;;
        leave_red_unitemized) master_conclusion=failure ;;
        leave_identical) master_conclusion=failure ;;
        leave_different_identity) master_conclusion=failure ;;
        leave_older) master_created=2025-12-31T00:00:00Z ;;
        leave_native_child) base=feature-parent ;;
        leave_open_child)
            child=',{"number":10,"createdAt":"2026-01-01T01:00:00Z","headRefName":"child","headRefOid":"child-sha","baseRefName":"feature-leave","mergeable":"MERGEABLE","labels":[]}'
            child_census=',{"number":10}'
            ;;
        leave_skip) labels='[{"name":"fleet:approved"},{"name":"fleet:wip"}]' ;;
        leave_claim) labels='[{"name":"fleet:approved"},{"name":"fleet:claim-owner"}]' ;;
        leave_amending) labels='[{"name":"fleet:approved"},{"name":"fleet:amending-owner"}]' ;;
        leave_resolving) labels='[{"name":"fleet:approved"},{"name":"fleet:resolving-owner"}]' ;;
        leave_reviewing) labels='[{"name":"fleet:approved"},{"name":"fleet:reviewing-owner"}]' ;;
        leave_merge) merge_parents='[{},{}]' ;;
        leave_inflight)
            head_extra=',{"id":101,"path":".github/workflows/engine-tests.yml","status":"in_progress","conclusion":null,"created_at":"2026-01-01T01:00:00Z"}'
            ;;
    esac
else
    pr=7
    branch=feature
fi
if [[ "$1" == "pr" && "$2" == "view" ]]; then
    if [[ "$test_case" == late_reviewing ]]; then
        printf 'OPEN\tmaster\tfleet:approved,fleet:reviewing-mac-pool-2\n'
    else
        printf 'OPEN\tmaster\tfleet:approved\n'
    fi
    exit 0
fi
if [[ "$1" == "pr" && "$2" == "list" ]]; then
    head=$(git --git-dir="$TEST_REMOTE" rev-parse "refs/heads/$branch")
    if [[ "$test_case" == head_moved ]]; then
        head="$TEST_CLASSIFIED_HEAD"
    fi
    printf '[{"number":%s,"createdAt":"2026-01-01T00:00:00Z","headRefName":"%s","headRefOid":"%s","baseRefName":"%s","mergeable":"MERGEABLE","labels":%s}%s%s]\n' "$pr" "$branch" "$head" "$base" "$labels" "$child" "$extra_prs"
    exit 0
fi
[[ "$1" == "api" ]] || exit 2
path="$2"
case "$path" in
    repos/jakildev/IrredenEngine/pulls/"$pr")
        printf '{"head":{"sha":"%s"},"labels":[]}\n' \
            "$(git --git-dir="$TEST_REMOTE" rev-parse "refs/heads/$branch")"
        ;;
    repos/jakildev/IrredenEngine/pulls/"$pr"/reviews\?per_page=100)
        if [[ "$test_case" == late_pending ]]; then cat "$TEST_PENDING_REVIEW"; else echo '[]'; fi
        ;;
    repos/jakildev/IrredenEngine/pulls/16)
        printf '{"head":{"sha":"%s"},"labels":[]}\n' "$second"
        ;;
    repos/jakildev/IrredenEngine/pulls/16/reviews\?per_page=100)
        echo '[]'
        ;;
    repos/jakildev/IrredenEngine/pulls\?state=open\&per_page=100*)
        printf '[{"number":%s}%s%s]\n' "$pr" "$child_census" "$extra_census"
        ;;
    repos/jakildev/*/actions/runs\?status=queued*)
        echo "$path" >> "$TEST_STRAY_QUEUE_READS"
        [[ -n "${TEST_QUEUED:-}" ]] || exit 2
        printf '%s\n' "$TEST_QUEUED"
        ;;
    repos/jakildev/IrredenEngine/commits/master)
        git --git-dir="$TEST_REMOTE" rev-parse refs/heads/master
        ;;
    repos/jakildev/IrredenEngine)
        printf '%s\n' '{"default_branch":"master"}'
        ;;
    repos/jakildev/IrredenEngine/contents/.github/workflows\?ref=master)
        printf '%s\n' '[{"type":"file","name":"engine-tests.yml","path":".github/workflows/engine-tests.yml"}]'
        ;;
    repos/jakildev/IrredenEngine/contents/.github/workflows/engine-tests.yml\?ref=master)
        printf '%s\n' '{"content":"b246IHB1bGxfcmVxdWVzdAo="}'
        ;;
    repos/jakildev/IrredenEngine/compare/master...*)
        printf '{"status":"ahead","commits":[{"parents":%s}]}\n' "$merge_parents"
        ;;
    repos/jakildev/*/actions/runs\?head_sha=*\&per_page=100*)
        sha=${path#*head_sha=}
        sha=${sha%%&*}
        if [[ " ${TEST_UNREADABLE_SHAS:-} " == *" $sha "* ]]; then
            exit 1
        fi
        if [[ " ${TEST_NO_RUN_SHAS:-} " == *" $sha "* ]]; then
            printf '%s\n' '{"workflow_runs":[]}'
            exit 0
        fi
        if [[ " ${TEST_UNFINISHED_SHAS:-} " == *" $sha "* ]]; then
            printf '%s\n' '{"workflow_runs":[{"id":103,"path":".github/workflows/engine-tests.yml","status":"in_progress","conclusion":null,"created_at":"2026-01-01T02:00:00Z"}]}'
            exit 0
        fi
        printf '{"workflow_runs":[{"id":100,"path":".github/workflows/engine-tests.yml","status":"completed","conclusion":"%s","created_at":"2026-01-01T00:00:00Z"}%s]}\n' "$head_conclusion" "$head_extra"
        ;;
    repos/jakildev/IrredenEngine/actions/workflows/engine-tests.yml/runs\?branch=master*)
        printf '{"workflow_runs":[{"id":200,"path":".github/workflows/engine-tests.yml","status":"completed","conclusion":"%s","created_at":"%s"}]}\n' "$master_conclusion" "$master_created"
        ;;
    repos/jakildev/IrredenEngine/actions/workflows/inherited.yml/runs\?branch=master*)
        printf '%s\n' '{"workflow_runs":[{"id":202,"path":".github/workflows/inherited.yml","status":"completed","conclusion":"failure","created_at":"2026-01-02T00:00:00Z"}]}'
        ;;
    repos/jakildev/IrredenEngine/actions/runs/100/jobs\?per_page=100*)
        printf '%s\n' '{"jobs":[{"id":300,"conclusion":"failure","steps":[{"conclusion":"failure"}]}]}'
        ;;
    repos/jakildev/IrredenEngine/actions/runs/200/jobs\?per_page=100*)
        printf '{"jobs":[{"id":301,"conclusion":"%s","steps":[{"conclusion":"%s"}]}]}\n' "$master_conclusion" "$master_conclusion"
        ;;
    repos/jakildev/IrredenEngine/actions/runs/102/jobs\?per_page=100*)
        printf '%s\n' '{"jobs":[{"id":302,"conclusion":"failure","steps":[{"conclusion":"failure"}]}]}'
        ;;
    repos/jakildev/IrredenEngine/actions/runs/202/jobs\?per_page=100*)
        printf '%s\n' '{"jobs":[{"id":303,"conclusion":"failure","steps":[{"conclusion":"failure"}]}]}'
        ;;
    repos/jakildev/IrredenEngine/check-runs/300/annotations\?per_page=100*)
        if [[ "$test_case" == leave_red_unitemized ]]; then
            printf '%s\n' '[]'
        elif [[ "$test_case" == leave_identical ]]; then
            printf '%s\n' '[{"title":"fleet-tests failed suites","message":"same.py@identity"}]'
        elif [[ "$test_case" == leave_different_identity ]]; then
            printf '%s\n' '[{"title":"fleet-tests failed suites","message":"same.py@head"}]'
        elif [[ "$test_case" == mixed_suites ]]; then
            printf '%s\n' '[{"title":"fleet-tests failed suites","message":"fixed.py@head inherited.py@same"}]'
        else
            printf '%s\n' '[{"title":"fleet-tests failed suites","message":"fixed.py@head"}]'
        fi
        ;;
    repos/jakildev/IrredenEngine/check-runs/301/annotations\?per_page=100*)
        if [[ "$test_case" == leave_red_unitemized ]]; then
            printf '%s\n' '[]'
        elif [[ "$test_case" == leave_identical ]]; then
            printf '%s\n' '[{"title":"fleet-tests failed suites","message":"same.py@identity"}]'
        elif [[ "$test_case" == leave_different_identity ]]; then
            printf '%s\n' '[{"title":"fleet-tests failed suites","message":"same.py@master"}]'
        elif [[ "$test_case" == mixed_suites ]]; then
            printf '%s\n' '[{"title":"fleet-tests failed suites","message":"other.py@master inherited.py@same"}]'
        else
            printf '%s\n' '[{"title":"fleet-tests failed suites","message":"other.py@master"}]'
        fi
        ;;
    repos/jakildev/IrredenEngine/check-runs/302/annotations\?per_page=100*|repos/jakildev/IrredenEngine/check-runs/303/annotations\?per_page=100*)
        printf '%s\n' '[{"title":"fleet-tests failed suites","message":"same.py@same"}]'
        ;;
    *)
        printf 'unmodelled gh call: %s\n' "$*" >&2
        exit 2
        ;;
esac
GHEOF
chmod +x "$TMPROOT/bin/gh"
export PATH="$TMPROOT/bin:$PATH"

before=$(git --git-dir="$REMOTE" rev-parse refs/heads/feature)
first=$($REBASE --auto 2>&1)
after_first=$(git --git-dir="$REMOTE" rev-parse refs/heads/feature)
second=$($REBASE --auto 2>&1)
after_second=$(git --git-dir="$REMOTE" rev-parse refs/heads/feature)

[[ "$before" != "$after_first" ]] && ok "stale green-master case pushes a rebased head" || bad "head did not move"
assert_contains "$first" "stale-check refresh admitted" "refresh path reports admission"
assert_contains "$second" "already attempted on master" "second pass reads the memo"
assert_eq "$after_second" "$after_first" "two passes on one master produce one push"
git --git-dir="$REMOTE" merge-base --is-ancestor refs/heads/master refs/heads/feature \
    && ok "refreshed feature is based on the master tip" \
    || bad "feature does not contain master"

echo master-two >> "$AUTHOR/base.txt"
git -C "$AUTHOR" commit -q -am master-two
git -C "$AUTHOR" push -q origin master
third=$($REBASE --auto 2>&1)
after_third=$(git --git-dir="$REMOTE" rev-parse refs/heads/feature)
[[ "$after_third" != "$after_second" ]] \
    && ok "a newer master head permits one new refresh" \
    || bad "new master head did not permit a refresh"
assert_contains "$third" "stale-check refresh admitted" \
    "the master-SHA memo re-arms after master advances"

git -C "$AUTHOR" checkout -q -b feature-suites
echo suites > "$AUTHOR/suites.txt"
git -C "$AUTHOR" add suites.txt
git -C "$AUTHOR" commit -q -m suites
git -C "$AUTHOR" push -q origin feature-suites
git -C "$AUTHOR" checkout -q master
echo master-three >> "$AUTHOR/base.txt"
git -C "$AUTHOR" commit -q -am master-three
git -C "$AUTHOR" push -q origin master
export TEST_CASE=suites
before_suites=$(git --git-dir="$REMOTE" rev-parse refs/heads/feature-suites)
suite_refresh=$($REBASE --auto 2>&1)
after_suites=$(git --git-dir="$REMOTE" rev-parse refs/heads/feature-suites)
[[ "$before_suites" != "$after_suites" ]] \
    && ok "disjoint red-master suites push a rebased head" \
    || bad "disjoint suite head did not move"
assert_contains "$suite_refresh" "stale-check refresh admitted" \
    "suite-granularity refresh reports admission"

git -C "$AUTHOR" checkout -q -b feature-mixed-suites
echo mixed-suites > "$AUTHOR/mixed-suites.txt"
git -C "$AUTHOR" add mixed-suites.txt
git -C "$AUTHOR" commit -q -m mixed-suites
git -C "$AUTHOR" push -q origin feature-mixed-suites
git -C "$AUTHOR" checkout -q master
echo master-mixed >> "$AUTHOR/base.txt"
git -C "$AUTHOR" commit -q -am master-mixed
git -C "$AUTHOR" push -q origin master
export TEST_CASE=mixed_suites
mixed_before=$(git --git-dir="$REMOTE" rev-parse refs/heads/feature-mixed-suites)
mixed_refresh=$($REBASE --auto 2>&1)
mixed_after=$(git --git-dir="$REMOTE" rev-parse refs/heads/feature-mixed-suites)
[[ "$mixed_before" != "$mixed_after" ]] \
    && ok "a stale suite beside an inherited suite in one run refreshes" \
    || bad "mixed stale and inherited suites did not refresh"
assert_contains "$mixed_refresh" "stale-check refresh admitted" \
    "mixed-suite refresh reports admission"

git -C "$AUTHOR" checkout -q master
git -C "$AUTHOR" checkout -q -b feature-stale-inherited
echo stale-inherited > "$AUTHOR/stale-inherited.txt"
git -C "$AUTHOR" add stale-inherited.txt
git -C "$AUTHOR" commit -q -m stale-inherited
git -C "$AUTHOR" push -q origin feature-stale-inherited
git -C "$AUTHOR" checkout -q master
echo master-inherited >> "$AUTHOR/base.txt"
git -C "$AUTHOR" commit -q -am master-inherited
git -C "$AUTHOR" push -q origin master
export TEST_CASE=stale_inherited
workflow_before=$(git --git-dir="$REMOTE" rev-parse refs/heads/feature-stale-inherited)
workflow_refresh=$($REBASE --auto 2>&1)
workflow_after=$(git --git-dir="$REMOTE" rev-parse refs/heads/feature-stale-inherited)
[[ "$workflow_before" != "$workflow_after" ]] \
    && ok "a stale workflow beside an inherited workflow refreshes" \
    || bad "stale plus inherited workflows did not refresh"
assert_contains "$workflow_refresh" "stale-check refresh admitted" \
    "mixed-workflow refresh reports admission"

git -C "$AUTHOR" checkout -q master
git -C "$AUTHOR" checkout -q -b feature-late-reviewing
echo late-reviewing > "$AUTHOR/late-reviewing.txt"
git -C "$AUTHOR" add late-reviewing.txt
git -C "$AUTHOR" commit -q -m late-reviewing
git -C "$AUTHOR" push -q origin feature-late-reviewing
git -C "$AUTHOR" checkout -q master
echo master-late >> "$AUTHOR/base.txt"
git -C "$AUTHOR" commit -q -am master-late
git -C "$AUTHOR" push -q origin master
export TEST_CASE=late_reviewing
late_before=$(git --git-dir="$REMOTE" rev-parse refs/heads/feature-late-reviewing)
late_refresh=$($REBASE --auto 2>&1)
late_after=$(git --git-dir="$REMOTE" rev-parse refs/heads/feature-late-reviewing)
assert_eq "$late_after" "$late_before" \
    "a reviewing claim added after classification blocks the refresh push"
assert_contains "$late_refresh" "pre-push re-verify failed" \
    "the refresh-only full-claim guard runs immediately before push"
rm -f "$FLEET_STATE_DIR/stale-check-refresh/engine-13"
export TEST_CASE=late_pending
pending_review_json "$late_before" > "$TEST_PENDING_REVIEW"
pending_refresh=$($REBASE --auto 2>&1)
assert_eq "$(git --git-dir="$REMOTE" rev-parse refs/heads/feature-late-reviewing)" "$late_before" \
    "an interrupted review pinned to the head blocks the refresh push"
assert_contains "$pending_refresh" "engine#13: pre-push re-verify failed" \
    "and the refusal is the live one before the push"

git -C "$AUTHOR" checkout -q master
git -C "$AUTHOR" checkout -q -b feature-head-moved
echo classified > "$AUTHOR/head-moved.txt"
git -C "$AUTHOR" add head-moved.txt
git -C "$AUTHOR" commit -q -m classified-head
git -C "$AUTHOR" push -q origin feature-head-moved
export TEST_CLASSIFIED_HEAD
TEST_CLASSIFIED_HEAD=$(git --git-dir="$REMOTE" rev-parse refs/heads/feature-head-moved)
echo moved >> "$AUTHOR/head-moved.txt"
git -C "$AUTHOR" commit -q -am moved-head
git -C "$AUTHOR" push -q origin feature-head-moved
export TEST_CASE=head_moved
moved_before=$(git --git-dir="$REMOTE" rev-parse refs/heads/feature-head-moved)
moved_refresh=$($REBASE --auto 2>&1)
moved_after=$(git --git-dir="$REMOTE" rev-parse refs/heads/feature-head-moved)
assert_eq "$moved_after" "$moved_before" \
    "a head moved after classification is not refreshed"
assert_contains "$moved_refresh" "head moved after stale-check classification" \
    "the refresh is bound to the classified head SHA"

git -C "$AUTHOR" checkout -q master
git -C "$AUTHOR" checkout -q -b feature-leave
echo leave > "$AUTHOR/leave.txt"
git -C "$AUTHOR" add leave.txt
git -C "$AUTHOR" commit -q -m leave
git -C "$AUTHOR" push -q origin feature-leave
git -C "$AUTHOR" checkout -q master
echo master-four >> "$AUTHOR/base.txt"
git -C "$AUTHOR" commit -q -am master-four
git -C "$AUTHOR" push -q origin master
leave_before=$(git --git-dir="$REMOTE" rev-parse refs/heads/feature-leave)
for test_case in \
    leave_green leave_red_unitemized leave_identical leave_different_identity leave_older \
    leave_native_child leave_open_child leave_skip leave_claim leave_amending \
    leave_resolving leave_reviewing leave_merge leave_inflight; do
    export TEST_CASE="$test_case"
    $REBASE --auto >/dev/null 2>&1
    leave_after=$(git --git-dir="$REMOTE" rev-parse refs/heads/feature-leave)
    assert_eq "$leave_after" "$leave_before" "$test_case leaves the head untouched"
done

# --- the outstanding-refresh bound ------------------------------------------

memo_dir="$FLEET_STATE_DIR/stale-check-refresh"
bound_alert="$FLEET_ALERTS_DIR/fleet-rebase-stale-refresh-bound"
sha_one=$(printf 'a%.0s' {1..40})
sha_two=$(printf 'b%.0s' {1..40})

git -C "$AUTHOR" checkout -q master
for name in feature-bound-a feature-bound-b; do
    git -C "$AUTHOR" checkout -q -b "$name" master
    echo "$name" > "$AUTHOR/$name.txt"
    git -C "$AUTHOR" add "$name.txt"
    git -C "$AUTHOR" commit -q -m "$name"
    git -C "$AUTHOR" push -q origin "$name"
done
git -C "$AUTHOR" checkout -q master

remote_head() { git --git-dir="$REMOTE" rev-parse "refs/heads/$1"; }

# A clean slate on a newer master, so both bound candidates are behind it.
fresh_pass_state() {
    rm -f "$memo_dir"/* "$bound_alert" "$FLEET_STATE_DIR"/.fleet-rebase-stale-refresh-bound-skip \
        "$TEST_STRAY_QUEUE_READS"
    unset TEST_UNFINISHED_SHAS TEST_UNREADABLE_SHAS TEST_NO_RUN_SHAS TEST_QUEUED \
        FLEET_REBASE_STALE_REFRESH_MAX FLEET_REBASE_NOW
    echo master-bound >> "$AUTHOR/base.txt"
    git -C "$AUTHOR" commit -q -am master-bound
    git -C "$AUTHOR" push -q origin master
}

seed_memo() {  # $1 = <repo>-<N>, $2 = pushed head, or nothing for a one-line memo
    mkdir -p "$memo_dir"
    printf '%s\n' old-master > "$memo_dir/$1"
    if [[ -n "${2:-}" ]]; then
        printf '%s %s\n' "$2" 1000 >> "$memo_dir/$1"
    fi
}

export TEST_CASE=bound

assert_eq "$(wc -l < "$memo_dir/engine-13" | tr -d ' ')" 1 \
    "an attempt that pushes nothing records no pushed head"

fresh_pass_state
export TEST_QUEUED=7
before_a=$(remote_head feature-bound-a)
before_b=$(remote_head feature-bound-b)
queued_pass=$($REBASE --auto 2>&1)
assert_contains "$queued_pass" "engine#15: stale-check refresh admitted" \
    "queued runs with nothing outstanding admit the oldest candidate"
assert_eq "$(remote_head feature-bound-b)" "$before_b" "one head per pass"
assert_eq "$(cat "$TEST_STRAY_QUEUE_READS" 2>/dev/null || true)" "" \
    "the repository queue is not read"
assert_eq "$(sed -n '2s/ .*//p' "$memo_dir/engine-15")" "$(remote_head feature-bound-a)" \
    "a pushed refresh records its head in the memo"

fresh_pass_state
seed_memo engine-90 "$sha_one"
seed_memo engine-91 "$sha_two"
export TEST_UNFINISHED_SHAS="$sha_one $sha_two"
before_a=$(remote_head feature-bound-a)
at_bound=$($REBASE --auto 2>&1)
assert_eq "$(remote_head feature-bound-a)" "$before_a" "two outstanding refreshes admit nothing"
assert_contains "$at_bound" "engine#90@aaaaaaaaa engine#91@bbbbbbbbb" \
    "the skip logs the outstanding heads"
[[ ! -e "$memo_dir/engine-15" ]] \
    && ok "a pass at the bound consumes no candidate memo" \
    || bad "the withheld candidate was memoed"

fresh_pass_state
seed_memo engine-90 "$sha_one"
seed_memo engine-91 "$sha_two"
export TEST_UNFINISHED_SHAS="$sha_one"
below_bound=$($REBASE --auto 2>&1)
assert_contains "$below_bound" "engine#15: stale-check refresh admitted" \
    "one outstanding refresh is below the default bound"
assert_eq "$(cat "$memo_dir/engine-91")" old-master "a finished head leaves the memo"

fresh_pass_state
seed_memo engine-90 "$sha_one"
export TEST_UNFINISHED_SHAS="$sha_one" FLEET_REBASE_STALE_REFRESH_MAX=1
before_a=$(remote_head feature-bound-a)
$REBASE --auto >/dev/null 2>&1
assert_eq "$(remote_head feature-bound-a)" "$before_a" "a bound of 1 admits nothing beside one outstanding"

fresh_pass_state
seed_memo engine-90
seed_memo engine-91
legacy=$($REBASE --auto 2>&1)
assert_contains "$legacy" "engine#15: stale-check refresh admitted" \
    "one-line memos count as nothing outstanding"

fresh_pass_state
seed_memo engine-90 "$sha_one"
seed_memo game-91 "$sha_two"
export TEST_UNREADABLE_SHAS="$sha_one" TEST_UNFINISHED_SHAS="$sha_two"
before_a=$(remote_head feature-bound-a)
mixed=$($REBASE --auto 2>&1)
assert_eq "$(remote_head feature-bound-a)" "$before_a" \
    "an unreadable run list and a game refresh both count"
assert_contains "$mixed" "engine#90@aaaaaaaaa game#91@bbbbbbbbb" \
    "the bound spans both repositories"

# The rate: a second candidate waits for the first head's runs.
fresh_pass_state
seed_memo engine-90 "$sha_one"
export TEST_UNFINISHED_SHAS="$sha_one"
rate_first=$($REBASE --auto 2>&1)
assert_contains "$rate_first" "engine#15: stale-check refresh admitted" "the first candidate is admitted"
export TEST_UNFINISHED_SHAS="$sha_one $(remote_head feature-bound-a)"
before_b=$(remote_head feature-bound-b)
$REBASE --auto >/dev/null 2>&1
assert_eq "$(remote_head feature-bound-b)" "$before_b" \
    "no second head while the first head's runs are unfinished"
export TEST_UNFINISHED_SHAS="$sha_one"
rate_third=$($REBASE --auto 2>&1)
assert_contains "$rate_third" "engine#16: stale-check refresh admitted" \
    "the second head is admitted once the first head's runs finish"

# The push that lists no run yet, then the same head past the delivery window.
fresh_pass_state
export FLEET_REBASE_NOW=5000 FLEET_REBASE_STALE_REFRESH_MAX=1
$REBASE --auto >/dev/null 2>&1
export TEST_NO_RUN_SHAS
TEST_NO_RUN_SHAS=$(remote_head feature-bound-a)
before_b=$(remote_head feature-bound-b)
export FLEET_REBASE_NOW=5299
$REBASE --auto >/dev/null 2>&1
assert_eq "$(remote_head feature-bound-b)" "$before_b" \
    "a head with no run yet counts inside the delivery window"
export FLEET_REBASE_NOW=5300
window_closed=$($REBASE --auto 2>&1)
assert_contains "$window_closed" "engine#16: stale-check refresh admitted" \
    "a head with no run past the window no longer counts"

# Escalate, then quiet, then clear.
fresh_pass_state
seed_memo engine-90 "$sha_one"
export TEST_UNFINISHED_SHAS="$sha_one" FLEET_REBASE_STALE_REFRESH_MAX=1
loud=$($REBASE --auto 2>&1)
assert_contains "$loud" "stale-check refresh skipped" "the first skip at the bound is logged"
assert_contains "$(cat "$bound_alert" 2>/dev/null || true)" "heads=engine#90@aaaaaaaaa count=1" \
    "the skip writes the alert at the threshold"
quiet=$($REBASE --auto 2>&1)
assert_absent "$quiet" "stale-check refresh" "a repeated skip is silent"
assert_contains "$(cat "$bound_alert" 2>/dev/null || true)" "count=2" "the alert is rewritten"
unset TEST_UNFINISHED_SHAS
$REBASE --auto >/dev/null 2>&1
[[ ! -e "$bound_alert" ]] && ok "an admitting pass clears the alert" || bad "alert survived an admit"

fresh_pass_state
seed_memo engine-90 "$sha_one"
export TEST_UNFINISHED_SHAS="$sha_one" FLEET_REBASE_STALE_REFRESH_MAX=1
$REBASE --auto >/dev/null 2>&1
[[ -e "$bound_alert" ]] && ok "the next streak escalates again" || bad "no alert for a new streak"
TEST_CASE=leave_green $REBASE --auto >/dev/null 2>&1
[[ ! -e "$bound_alert" ]] \
    && ok "a pass with no candidate clears the alert" \
    || bad "alert survived a pass with no candidate"

header=$($REBASE --help)
assert_absent "$header" "queued Actions work is used" "the header drops the queue gate"
assert_contains "$header" "FLEET_REBASE_STALE_REFRESH_MAX" "the header names the bound's variable"

summarize "fleet-rebase stale-check refresh tests"
