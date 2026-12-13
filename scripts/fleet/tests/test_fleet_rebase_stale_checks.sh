#!/usr/bin/env bash
# End-to-end stale-check refresh and once-per-master memo coverage.

set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "$0")/.." && pwd)"
source "$(dirname "$0")/lib_preflight.sh"
source "$(dirname "$0")/lib_assert.sh"
REBASE="$SCRIPT_DIR/fleet-rebase"

if [[ ! -f "$SCRIPT_DIR/fleet_gate_reader.py" ]]; then
    bad "shared stale-check reader is missing"
    bad "tier-0 stale-check refresh is missing"
    summarize "fleet-rebase stale-check refresh tests"
    exit
fi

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
export TEST_REMOTE="$REMOTE"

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
merge_parents='[{}]'
queued=0
if [[ "$test_case" == "suites" ]]; then
    pr=8
    branch=feature-suites
    master_conclusion=failure
elif [[ "$test_case" == leave_* ]]; then
    pr=9
    branch=feature-leave
    case "$test_case" in
        leave_green) head_conclusion=success ;;
        leave_red_unitemized) master_conclusion=failure ;;
        leave_identical) master_conclusion=failure ;;
        leave_older) master_created=2025-12-31T00:00:00Z ;;
        leave_native_child) base=feature-parent ;;
        leave_open_child)
            child=',{"number":10,"createdAt":"2026-01-01T01:00:00Z","headRefName":"child","headRefOid":"child-sha","baseRefName":"feature-leave","mergeable":"MERGEABLE","labels":[]}'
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
    printf 'OPEN\tmaster\tfleet:approved\n'
    exit 0
fi
if [[ "$1" == "pr" && "$2" == "list" ]]; then
    head=$(git --git-dir="$TEST_REMOTE" rev-parse "refs/heads/$branch")
    printf '[{"number":%s,"createdAt":"2026-01-01T00:00:00Z","headRefName":"%s","headRefOid":"%s","baseRefName":"%s","mergeable":"MERGEABLE","labels":%s}%s]\n' "$pr" "$branch" "$head" "$base" "$labels" "$child"
    exit 0
fi
[[ "$1" == "api" ]] || exit 2
path="$2"
case "$path" in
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
    repos/jakildev/IrredenEngine/actions/runs/100/jobs\?per_page=100*)
        printf '%s\n' '{"jobs":[{"id":300,"conclusion":"failure","steps":[{"conclusion":"failure"}]}]}'
        ;;
    repos/jakildev/IrredenEngine/actions/runs/200/jobs\?per_page=100*)
        printf '{"jobs":[{"id":301,"conclusion":"%s","steps":[{"conclusion":"%s"}]}]}\n' "$master_conclusion" "$master_conclusion"
        ;;
    repos/jakildev/IrredenEngine/check-runs/300/annotations\?per_page=100*)
        if [[ "$test_case" == leave_red_unitemized ]]; then
            printf '%s\n' '[]'
        elif [[ "$test_case" == leave_identical ]]; then
            printf '%s\n' '[{"title":"fleet-tests failed suites","message":"same.py@identity"}]'
        else
            printf '%s\n' '[{"title":"fleet-tests failed suites","message":"fixed.py@head"}]'
        fi
        ;;
    repos/jakildev/IrredenEngine/check-runs/301/annotations\?per_page=100*)
        if [[ "$test_case" == leave_red_unitemized ]]; then
            printf '%s\n' '[]'
        elif [[ "$test_case" == leave_identical ]]; then
            printf '%s\n' '[{"title":"fleet-tests failed suites","message":"same.py@identity"}]'
        else
            printf '%s\n' '[{"title":"fleet-tests failed suites","message":"other.py@master"}]'
        fi
        ;;
    *)
        printf 'unmodelled gh call: %s\n' "$*" >&2
        exit 2
        ;;
esac
GHEOF
chmod +x "$TMPROOT/bin/gh"
export PATH="$TMPROOT/bin:$PATH"

classified=$(python3 "$SCRIPT_DIR/fleet_gate_reader.py" classify \
    --repo jakildev/IrredenEngine)
assert_contains "$classified" '"eligible":true' "live classifier admits the stale head"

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
    leave_green leave_red_unitemized leave_identical leave_older \
    leave_native_child leave_open_child leave_skip leave_claim leave_amending \
    leave_resolving leave_reviewing leave_merge leave_queued_repo leave_inflight; do
    export TEST_CASE="$test_case"
    $REBASE --auto >/dev/null 2>&1
    leave_after=$(git --git-dir="$REMOTE" rev-parse refs/heads/feature-leave)
    assert_eq "$leave_after" "$leave_before" "$test_case leaves the head untouched"
done

summarize "fleet-rebase stale-check refresh tests"
