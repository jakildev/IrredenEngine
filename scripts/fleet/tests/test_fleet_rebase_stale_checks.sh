#!/usr/bin/env bash
# End-to-end stale-check refresh and once-per-master memo coverage.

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
queued=0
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
        leave_queued_repo) queued=1 ;;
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
    printf '[{"number":%s,"createdAt":"2026-01-01T00:00:00Z","headRefName":"%s","headRefOid":"%s","baseRefName":"%s","mergeable":"MERGEABLE","labels":%s}%s]\n' "$pr" "$branch" "$head" "$base" "$labels" "$child"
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
    repos/jakildev/IrredenEngine/pulls\?state=open\&per_page=100*)
        printf '[{"number":%s}%s]\n' "$pr" "$child_census"
        ;;
    repos/jakildev/IrredenEngine/actions/runs\?status=queued*)
        printf '%s\n' "$queued"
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
    repos/jakildev/IrredenEngine/actions/runs\?head_sha=*\&per_page=100*)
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
    leave_resolving leave_reviewing leave_merge leave_queued_repo leave_inflight; do
    export TEST_CASE="$test_case"
    $REBASE --auto >/dev/null 2>&1
    leave_after=$(git --git-dir="$REMOTE" rev-parse refs/heads/feature-leave)
    assert_eq "$leave_after" "$leave_before" "$test_case leaves the head untouched"
done

summarize "fleet-rebase stale-check refresh tests"
