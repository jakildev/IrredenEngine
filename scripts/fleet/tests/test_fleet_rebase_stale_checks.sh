#!/usr/bin/env bash
# End-to-end stale-check and suite-freshness refresh, once-per-master memo and
# outstanding-bound coverage.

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
elif [[ "$test_case" == held ]]; then
    pr=20
    branch=feature-held
    head_conclusion=success
    child_census="${TEST_CHILD:+,{\"number\":$TEST_CHILD\}}"
    if [[ -n "${TEST_CHILD:-}" ]]; then
        child=',{"number":'"$TEST_CHILD"',"createdAt":"2026-01-01T01:00:00Z","headRefName":"child","headRefOid":"child-sha","baseRefName":"feature-held","mergeable":"MERGEABLE","labels":[]}'
    fi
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
    repos/jakildev/IrredenEngine/pulls\?state=open\&base=*\&per_page=100)
        [[ "$*" == *" --paginate --jq .[].number" ]] || exit 2
        [[ -z "${TEST_CHILD_LIST_FAILS:-}" ]] || exit 1
        if [[ -n "${TEST_REWIND:-}" ]]; then
            git --git-dir="$TEST_REMOTE" update-ref "refs/heads/$branch" "$TEST_REWIND"
        fi
        [[ "$path" != *"base=${branch}&"* ]] || printf '%s' "${TEST_LATE_CHILD:+$TEST_LATE_CHILD$'\n'}"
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

# --- a head the merge lane holds for a new suite run --------------------------

git -C "$AUTHOR" checkout -q -b feature-held master
echo held > "$AUTHOR/held.txt"
git -C "$AUTHOR" add held.txt
git -C "$AUTHOR" commit -q -m held
git -C "$AUTHOR" push -q origin feature-held
git -C "$AUTHOR" checkout -q master
pushes="$FLEET_STATE_DIR/suite-freshness/jakildev_IrredenEngine.20.pushes.json"

held_pass() {  # a newer master, nothing outstanding, and a hold for head $1
    fresh_pass_state
    unset TEST_CHILD TEST_LATE_CHILD TEST_CHILD_LIST_FAILS
    export TEST_CASE=held
    hold_head "${1:-$(remote_head feature-held)}"
}

hold_head() {
    mkdir -p "$FLEET_STATE_DIR/suite-freshness"
    jq -n --arg head "$1" '{repo: "jakildev/IrredenEngine", pr: 20, head: $head, refresh: true,
        owner: "", reason: "fixture", since: "2026-01-01T00:00:00Z"}' \
        > "$FLEET_STATE_DIR/suite-freshness/jakildev_IrredenEngine.20.hold.json"
}

intend_push() {  # $1 = the head the push replaces
    python3 "$SCRIPT_DIR/fleet_suite_freshness.py" intend --state-dir "$FLEET_STATE_DIR" \
        --repo jakildev/IrredenEngine --pr 20 --from "$1" --to "$held_one" \
        || bad "an intended push is recorded"
}

push_count() { jq -r '.pushes | length' "$pushes" 2>/dev/null | tr -d '\r' || true; }

# The branch did not move: $1 = head before the pass, $2 = message.
assert_held_unmoved() { assert_eq "$(remote_head feature-held)" "$1" "$2"; }

held_pass 9999999999999999999999999999999999999999
held_before=$(remote_head feature-held)
$REBASE --auto >/dev/null 2>&1
assert_held_unmoved "$held_before" "a hold for a head the branch has left refreshes nothing"

held_pass
export TEST_CHILD=21
child_known=$($REBASE --auto 2>&1)
assert_held_unmoved "$held_before" "a parent with an open child is not refreshed"
assert_contains "$child_known" "engine#20: suite-freshness refresh waits: open child" \
    "and the pass says why"
unset TEST_CHILD
export TEST_LATE_CHILD=21
child_late=$($REBASE --auto 2>&1)
assert_held_unmoved "$held_before" "a child opened after classification blocks the push"
assert_contains "$child_late" "open child pull request(s) #21; not pushed" "the child is named"
unset TEST_LATE_CHILD
export TEST_CHILD_LIST_FAILS=1
child_unread=$($REBASE --auto 2>&1)
assert_held_unmoved "$held_before" "an unreadable child list blocks the push"
assert_contains "$child_unread" "open child pull requests unreadable; not pushed" \
    "and the pass says so"
unset TEST_CHILD_LIST_FAILS
export TEST_UNFINISHED_SHAS="$held_before"
running=$($REBASE --auto 2>&1)
assert_held_unmoved "$held_before" "a head with an unfinished run is not refreshed"
assert_contains "$running" "waits: the head has an unfinished run" "and the pass says so"
unset TEST_UNFINISHED_SHAS
dry=$($REBASE --auto --dry-run 2>&1)
assert_held_unmoved "$held_before" "a dry run pushes nothing"
assert_contains "$dry" "engine#20: clean rebase onto origin/master (dry-run; not pushed)" \
    "a dry run reaches the held head"
assert_eq "$(push_count)" "" "none of these passes counts a refresh"

# The child is gone and master has not moved: the same tip admits the head now.
one=$($REBASE --auto 2>&1)
held_one=$(remote_head feature-held)
[[ "$held_one" != "$held_before" ]] && ok "the held head is refreshed" || bad "held head did not move: $one"
assert_contains "$one" "engine#20: suite-freshness refresh admitted" "the refresh is logged"
git --git-dir="$REMOTE" merge-base --is-ancestor refs/heads/master refs/heads/feature-held \
    && ok "the refreshed head holds the master tip" || bad "held head lacks master"
assert_eq "$(push_count)" 1 "one refresh is counted"
$REBASE --auto >/dev/null 2>&1
assert_held_unmoved "$held_one" "the same request is not answered twice"
assert_eq "$(push_count)" 1 "and not counted twice"

# The hosted run the refresh started holds the shared bound.
export TEST_UNFINISHED_SHAS="$held_one" FLEET_REBASE_STALE_REFRESH_MAX=1 TEST_CASE=bound
rm -f "$memo_dir/engine-15"
before_a=$(remote_head feature-bound-a)
shared=$($REBASE --auto 2>&1)
assert_eq "$(remote_head feature-bound-a)" "$before_a" \
    "a stale head waits while the refreshed head's run is unfinished"
assert_contains "$shared" "engine#20@${held_one:0:9}" "the skip names the refreshed head"

held_pass
seed_memo engine-90 "$sha_one"
seed_memo engine-91 "$sha_two"
export TEST_UNFINISHED_SHAS="$sha_one $sha_two"
$REBASE --auto >/dev/null 2>&1
assert_held_unmoved "$held_one" "two outstanding stale refreshes withhold a held head"
assert_eq "$(push_count)" 1 "a withheld refresh is not counted"

# A run killed between its push and the record: the push is in the file already.
held_pass
intend_push "$held_one"
$REBASE --auto --dry-run >/dev/null 2>&1
assert_eq "$(jq -r '.pending.from' "$pushes" | tr -d '\r')" "$held_one" \
    "a dry run settles nothing"
intend_push "$held_before"
killed=$($REBASE --auto 2>&1)
assert_eq "$(push_count)" 2 "a push whose run died before recording it is counted"
assert_held_unmoved "$held_one" "so the pull request has had its two refreshes"
assert_contains "$killed" "engine#20: suite-freshness refresh waits: refreshed 2 times already" \
    "the third one is the owner's"

# An intended push that never landed leaves the count alone.
jq -nc --arg first "$held_before" --arg head "$held_one" \
    '{pushes: [{from: $first, to: $head, at: "x"}],
      pending: {from: $head, to: "never-landed", at: "x"}}' > "$pushes"
two=$($REBASE --auto 2>&1)
held_two=$(remote_head feature-held)
[[ "$held_two" != "$held_one" ]] && ok "a push that never landed costs no refresh" || bad "no second refresh: $two"
assert_eq "$(push_count)" 2 "the second refresh is counted"
for _ in 1 2; do
    held_pass
    $REBASE --auto >/dev/null 2>&1
    assert_held_unmoved "$held_two" "a new master and a new run change nothing after two refreshes"
done

# A refresh that cannot be made: the branch conflicts with master.
rm -f "$pushes"
echo theirs > "$AUTHOR/held.txt"
git -C "$AUTHOR" add held.txt
for tries in 1 2 3; do
    held_pass
    $REBASE --auto >/dev/null 2>&1
    assert_eq "$(jq -r '.failures.count' "$pushes" | tr -d '\r')" "$tries" "failed refresh $tries is counted"
done
held_pass
gave_up=$($REBASE --auto 2>&1)
assert_contains "$gave_up" "waits: 3 refreshes of this head failed" "three failures end the attempts"
assert_held_unmoved "$held_two" "a conflicting head is never pushed"

# A damaged record stops the held heads, never the stale ones.
held_pass
echo '{' > "$FLEET_STATE_DIR/suite-freshness/jakildev_IrredenEngine.20.hold.json"
export TEST_CASE=bound
damaged=$($REBASE --auto 2>&1)
assert_contains "$damaged" "suite-freshness requests unreadable; they wait" "a damaged record is said"
assert_contains "$damaged" "engine#15: stale-check refresh admitted" "and the stale pass goes on"
rm -f "$pushes" "$FLEET_STATE_DIR"/suite-freshness/*.hold.json

# The same last look guards a stale-check refresh.
fresh_pass_state
export TEST_CASE=bound TEST_LATE_CHILD=21
before_a=$(remote_head feature-bound-a)
stale_child=$($REBASE --auto 2>&1)
assert_eq "$(remote_head feature-bound-a)" "$before_a" "a late child blocks a stale-check refresh too"
assert_contains "$stale_child" "#15: open child pull request(s) #21" "and is named"
unset TEST_LATE_CHILD

# The first commit and master edit the same line. The final head restores
# that line and adds a different file, so only the replay conflicts.
git -C "$AUTHOR" checkout -q -b replay-conflict master
echo intermediate > "$AUTHOR/base.txt"
git -C "$AUTHOR" commit -qam intermediate
git -C "$AUTHOR" checkout master -- base.txt
echo ours > "$AUTHOR/topic.txt"
git -C "$AUTHOR" add topic.txt
git -C "$AUTHOR" commit -qm topic
git -C "$AUTHOR" checkout -q master
original=$(git -C "$AUTHOR" rev-parse replay-conflict)
git -C "$AUTHOR" push -q origin replay-conflict:refs/heads/replay-conflict
git --git-dir="$REMOTE" update-ref refs/heads/feature-held "$original"
git --git-dir="$REMOTE" update-ref refs/heads/feature "$original"
fresh_pass_state
stale=$(TEST_CASE=green "$REBASE" --auto 2>&1)
assert_contains "$stale" "engine#7: rebase onto origin/master conflicts" "stale checks still require replay"
assert_eq "$(remote_head feature)" "$original" "stale checks never merge a replay conflict"

check_merge() {
    local before="$1" count="$2" tip after tree
    held_pass
    tip=$(remote_head master)
    tree=$(git --git-dir="$REMOTE" merge-tree --write-tree "$before" "$tip")
    "$REBASE" --auto >/dev/null 2>&1
    after=$(remote_head feature-held)
    assert_eq "$(git --git-dir="$REMOTE" show -s --format=%P "$after")" "$before $tip" \
        "refresh $count fast-forwards the held head with master as second parent"
    assert_eq "$(git --git-dir="$REMOTE" rev-parse "$after^{tree}")" "$tree" \
        "refresh $count pushes the exact merge tree"
    assert_eq "$(push_count)" "$count" "refresh $count counts once"
    assert_eq "$(jq -r '.failures.count // 0' "$pushes" | tr -d '\r')" 0 "refresh $count has no failures"
}
check_merge "$original" 1
check_merge "$(remote_head feature-held)" 2

git --git-dir="$REMOTE" update-ref refs/heads/feature-held "$original"
rm -f "$pushes"
held_pass
dry=$("$REBASE" --auto --dry-run 2>&1)
assert_contains "$dry" "clean merge" "dry run reports the fallback merge"
assert_held_unmoved "$original" "dry run leaves the replay conflict alone"
late=$(TEST_LATE_CHILD=21 "$REBASE" --auto 2>&1)
assert_contains "$late" "open child pull request(s) #21" "a late child stops the merge"
assert_held_unmoved "$original" "a late child keeps the old head"
assert_eq "$(push_count)" "" "dry run and late child consume no refresh"

# Rewinding to an ancestor would allow an unleased fast-forward.
rewind=$(git -C "$AUTHOR" rev-parse replay-conflict^)
race=$(TEST_REWIND="$rewind" "$REBASE" --auto 2>&1)
assert_contains "$race" "push refused" "the merge leases the exact held head"
assert_held_unmoved "$rewind" "the author's rewind survives the merge attempt"
git --git-dir="$REMOTE" update-ref refs/heads/feature-held "$original"
rm -f "$pushes"

# Snapshot the durable state at push entry and resume from that crash point.
held_pass
cat > "$ENGINE/.git/hooks/pre-push" <<'HOOK'
#!/usr/bin/env bash
cp "$TEST_PUSHES" "$TEST_PUSHES.at-push"
exit 1
HOOK
chmod +x "$ENGINE/.git/hooks/pre-push"
TEST_PUSHES="$pushes" "$REBASE" --auto >/dev/null 2>&1
rm -f "$ENGINE/.git/hooks/pre-push"
assert_held_unmoved "$original" "interruption at push leaves the old head"
if [[ -f "$pushes.at-push" ]]; then
    mv "$pushes.at-push" "$pushes"
fi
assert_eq "$(jq -r '.pending.from' "$pushes" | tr -d '\r')" "$original" "merge intent precedes push"

check_merge "$original" 1

# Give each refusal the same independent merge history, even on the control tree.
git -C "$AUTHOR" checkout -q replay-conflict
git -C "$AUTHOR" merge -q --no-edit master
merged=$(git -C "$AUTHOR" rev-parse HEAD)
git -C "$AUTHOR" push -q origin HEAD:refs/heads/merge-fixture
git -C "$AUTHOR" checkout -q master
git --git-dir="$REMOTE" update-ref refs/heads/feature-held "$merged"
refuse_merge() {
    local output
    rm -f "$pushes"
    output=$("$REBASE" --auto 2>&1)
    assert_contains "$output" "$1" "$2 is diagnosed"
    assert_held_unmoved "$merged" "$2 leaves the head alone"
    assert_eq "$(jq -r '.failures.count' "$pushes" | tr -d '\r')" 1 "$2 counts one failure"
}
rm -f "$memo_dir/engine-20"
hold_head "$merged"
refuse_merge "rebase range contains merge commits" "merge history already current"
echo theirs > "$AUTHOR/topic.txt"
git -C "$AUTHOR" add topic.txt
held_pass
refuse_merge "cannot cleanly merge" "conflicting merge"
echo 'topic.txt merge=union' > "$ENGINE/.git/info/attributes"
git -C "$ENGINE" merge-tree --write-tree "$merged" "$(remote_head master)" >/dev/null \
    && ok "unguarded union accepts the conflicting lines" || bad "union fixture still conflicts"
held_pass
refuse_merge "cannot cleanly merge" "union driver conflict"
rm -f "$ENGINE/.git/info/attributes"
echo ours > "$AUTHOR/topic.txt"
held_pass
refuse_merge "changed-file set drifted across merge" "merge dropping a changed file"

header=$($REBASE --help)
assert_absent "$header" "queued Actions work is used" "the header drops the queue gate"
assert_contains "$header" "FLEET_REBASE_STALE_REFRESH_MAX" "the header names the bound's variable"

summarize "fleet-rebase stale-check refresh tests"
