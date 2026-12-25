#!/usr/bin/env bash
# Tests for reconcile R12 when master never graded the base a red head tested.
#
#   between two green runs  the graded runs on both sides of the base decide: the
#                           head goes to its author with one comment naming the
#                           failed check and both runs
#   no answer               another pull request failed the suite in between, so
#                           the head waits; four hours after the failure it goes
#                           to its author with the reason, once per head
#
# Fixtures: lib_checks_red.sh. The rest of the handoff:
# test_fleet_claim_reconcile_checks_red.sh. Every placement of a failure is a row
# in test_fleet_checks_red.py.

set -euo pipefail
SCRIPT_DIR=$(cd "$(dirname "$0")/.." && pwd)
source "$(dirname "$0")/lib_preflight.sh"
source "$(dirname "$0")/lib_assert.sh"
FLEET_CLAIM="$SCRIPT_DIR/fleet-claim"
[[ -x "$FLEET_CLAIM" ]] || { echo "SKIP: fleet-claim not found at $FLEET_CLAIM" >&2; exit 3; }

TMPROOT=""; cleanup(){ [[ -n "$TMPROOT" && -d "$TMPROOT" ]] && rm -rf "$TMPROOT"; }
trap cleanup EXIT
TMPROOT=$(mktemp -d "${TMPDIR:-/tmp}/checks-red.XXXXXX")
source "$(dirname "$0")/lib_hermetic.sh"
hermetic_poison_gh_env "$TMPROOT"

source "$(dirname "$0")/lib_checks_red.sh"

echo "=== 1. a base master never graded, between two green runs ==="
arm "fleet:approved" red "$H1"
live "fleet:approved" "$H1" "$RED_BUILD"
failed_suites 701 "test_a.sh@1"
ungraded_base
out=$(reconcile --apply)
assert_contains "$out" "$R12_AUTHOR: head 111111111 failed linux-build; not red on master: test_a.sh" "the failure is the head's own"
assert_eq "$(labels_now)" "fleet:checks-red fleet:needs-fix" "the verdict moves"
assert_eq "$(edits)/$(commented)" "1/1" "with one edit and one comment"
body=$(comment_body 0)
assert_contains "$body" "\`linux-build\`: https://x.invalid/actions/runs/701/job/1" "the comment names the failed check"
assert_contains "$body" "https://github.com/$SLUG/actions/runs/8001" "and the graded run before the base"
assert_contains "$body" "https://github.com/$SLUG/actions/runs/9003" "and the one after it"
assert_eq "$(unmodelled)" "" "no unmodelled gh call"
assert_quiet "the same head, second pass"

echo "=== 2. the same base, and another pull request failed the suite there ==="
arm "fleet:approved" red "$H1"
live "fleet:approved" "$H1" "$RED_BUILD"
failed_suites 701 "test_a.sh@1"; failed_suites 9500 "test_a.sh@1"
ungraded_base; other_failure
FLEET_CHECKS_RED_NOW=$((BOUND - 1)) assert_quiet "one second before the bound"
assert_contains "$LAST_OUT" "the suites behind linux-build could not be read" "the pass says why"
out=$(FLEET_CHECKS_RED_NOW=$BOUND reconcile --apply)
assert_contains "$out" "$R12_AUTHOR: head 111111111 failed linux-build; not compared with master after 4 h" "at the bound the head is handed on"
assert_eq "$(labels_now)" "fleet:checks-red fleet:needs-fix" "to the author"
assert_eq "$(edits)/$(commented)" "1/1" "with one edit and one comment"
assert_contains "$(comment_body 0)" "Other pull requests that failed it: #5300" "which names the other pull request"
FLEET_CHECKS_RED_NOW=$((BOUND + 3600)) assert_quiet "an hour later"
set_labels --add-label fleet:approved --remove-label fleet:needs-fix
FLEET_CHECKS_RED_NOW=$((BOUND + 3600)) assert_quiet "the same head approved again"
assert_contains "$LAST_OUT" "already routed once" "the pass says why"

summarize "reconcile R12 ungraded base"
