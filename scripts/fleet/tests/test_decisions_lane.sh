#!/usr/bin/env bash
# Tests for fleet-decisions' reading of the auto-merge lane: which approved
# PRs it takes, and which need a person.
# Runs on test_decisions.sh's fixture.
#
# Covers:
#   - auto-merge lane reading: where the lane serves a repo, a PR it takes
#     is listed under "auto-merging" and leaves the headline count; one it
#     leaves alone (another account, a fork, an unreadable author, smoke
#     owed under FLEET_AUTOMERGE_SMOKE_DEBT=wait, red master) stays ready
#     with the reason; a kill switch or a repo outside the opt-in prints no
#     reading
#   - objective files: a PR that touches one, by either side of a rename, is
#     ready with the reason under every class list and ahead of a red master;
#     one whose file list is unreadable or incomplete is never the lane's; the
#     files are asked for once, and never with the lane off
#   - the owner's baseline permit: it is no reason to leave a PR to the owner,
#     and the lane takes the PR once baseline-edits is graded with it
#   - outside pull requests: one opened by another account or from a fork is
#     listed apart and counted, lane or no lane

set -uo pipefail

SCRIPT_DIR=$(cd "$(dirname "$0")/.." && pwd)
source "$(dirname "$0")/lib_preflight.sh"
# shellcheck source=scripts/fleet/tests/test_decisions.sh
source "$(dirname "$0")/test_decisions.sh"

# --- auto-merge lane reading and outside pull requests -------------------------------

# Every fixture PR shares the head of the default fixture's clean approved
# PR, which the default API fixtures read as green on every gate, so no CI
# hold stands between a row and the lane reading under test.
LANE_CONF="$TMP/fleet-home/fleet-up.conf"
AM_LEDGER="$TMP/fleet-home/logs/automerge-audit.log"
AM_CURSOR="$TMP/fleet-home/digest/automerge-cursor"
mkdir -p "$(dirname "$AM_LEDGER")" "$(dirname "$AM_CURSOR")"
decisions_source=$(cat "$FLEET_DECISIONS")
cat > "$TMP/lane-prs.json" << 'EOF'
[
  {"number": 401, "title": "render: lane takes this", "url": "u", "baseRefName": "master",
   "headRefOid": "aaaaaaaaa1010000000000000000000000000000",
   "author": {"login": "JakilDev"}, "isCrossRepository": false,
   "labels": [{"name": "fleet:approved"}]},
  {"number": 402, "title": "render: smoke still owed", "url": "u", "baseRefName": "master",
   "headRefOid": "aaaaaaaaa1010000000000000000000000000000",
   "author": {"login": "jakildev"}, "isCrossRepository": false,
   "labels": [{"name": "fleet:approved"}, {"name": "fleet:needs-windows-smoke"}]},
  {"number": 403, "title": "docs: a stranger's fix", "url": "u", "baseRefName": "master",
   "headRefOid": "aaaaaaaaa1010000000000000000000000000000",
   "author": {"login": "stranger"}, "isCrossRepository": true,
   "labels": [{"name": "fleet:approved"}]},
  {"number": 404, "title": "docs: a stranger's draft", "url": "u", "baseRefName": "master",
   "author": {"login": "other-person"}, "isCrossRepository": false, "labels": []},
  {"number": 405, "title": "engine: author field missing", "url": "u", "baseRefName": "master",
   "headRefOid": "aaaaaaaaa1010000000000000000000000000000",
   "labels": [{"name": "fleet:approved"}]},
  {"number": 406, "title": "engine: stack child", "url": "u", "baseRefName": "claude/400-parent",
   "headRefOid": "aaaaaaaaa4060000000000000000000000000000",
   "author": {"login": "jakildev"}, "isCrossRepository": false,
   "labels": [{"name": "fleet:approved"}]}
]
EOF
printf '[]\n' > "$TMP/lane-issues.json"
run_lane() {
    GH_STUB_ENGINE_PRS="${LANE_PRS:-$TMP/lane-prs.json}" GH_STUB_ENGINE_ISSUES="${LANE_ISSUES:-$TMP/lane-issues.json}" \
        run_decisions --repo=engine > /dev/null
    cat "$TMP/out.txt"
}
section_of() {
    printf '%s\n' "$1" | awk -v head="$2" 'index($0, head) == 1 {p=1; print; next} /^## /{p=0} p'
}

suite_record() {
    PYTHONPATH="$SCRIPT_DIR" python3 - "${FLEET_STATE_DIR:-$TMP/fleet-home/state}" "$@" << 'PYEOF'
import sys
from fleet_suite_freshness import Records

state, action = sys.argv[1:]
records = Records(state, "jakildev/IrredenEngine")
head = "aaaaaaaaa1010000000000000000000000000000"
if action == "answer":
    records.answer_hold(401, head)
elif action == "damage":
    records.hold_path(401).write_text("{", encoding="utf-8")
elif action == "clear":
    records.forget(401)
else:
    records.write_hold({
        "pr": 401, "head": "b" * 40 if action == "prior" else head,
        "reason": "master also changed fleet-common.sh", "refresh": action != "push",
        "owner": {"stack": "refresh the stack together: open child pull request(s) #6763",
                  "push": "push the branch to get a new suite run",
                  "prior": "refresh the stack together", "fleet": ""}[action],
    })
PYEOF
}

suite_record stack
rm -f "$LANE_CONF"
out=$(run_lane)
assert_absent "$out" "auto-merge lane" "with the lane off no PR carries a lane reading"
assert_absent "$out" "auto-merging" "with the lane off nothing is listed as auto-merging"
assert_contains "$out" "(5 ready to merge, 0 held)" "with the lane off every approved PR is the human's"
assert_contains "$out" "## Outside pull requests (2)" "outside pull requests are listed with the lane off"
outside=$(section_of "$out" "## Outside pull requests")
assert_contains "$outside" "engine PR #403  docs: a stranger's fix  [opened by stranger, from a fork]" "a fork PR names its author and origin"
assert_contains "$outside" "engine PR #404  docs: a stranger's draft  [opened by other-person, from a branch of this repository]" "another account's branch PR is outside too, approved or not"
assert_contains "$outside" "no fleet lane merges it: review and merge it yourself, or close it" "the outside row says whose move it is"
assert_absent "$outside" "#401" "the owner's PR, in any letter case, is not outside"
assert_absent "$outside" "#405" "a PR whose author this digest cannot read is not called outside"
lane_off_total=$(printf '%s\n' "$out" | head -1 | awk '{print $2}')

assert_absent "$out" "#6763" "lane off ignores the suite hold"
printf 'FLEET_AUTOMERGE_CLASSES=all\nFLEET_AUTOMERGE_TRIAL=off\n' > "$LANE_CONF"
out=$(run_lane)
assert_contains "$(section_of "$out" "## Merge queue: auto-merging")" "#401" "trial off bypasses the suite hold"
assert_absent "$out" "#6763" "trial off leaves no stack instruction"

printf 'FLEET_AUTOMERGE_CLASSES=all\n' > "$LANE_CONF"
out=$(run_lane)
assert_contains "$out" "(3 ready to merge, 1 held, 1 auto-merging)" "owner suite hold moves just its PR"
assert_eq "$(printf '%s\n' "$out" | head -1 | awk '{print $2}')" "$((lane_off_total - 1))" "one suite decision waits alongside the ready PRs"
held=$(section_of "$out" "## Merge queue: held")
assert_contains "$held" "engine PR #401" "the stale stack parent is held"
assert_contains "$held" "master also changed fleet-common.sh" "suite hold gives the shared path"
assert_contains "$held" "refresh the stack together: open child pull request(s) #6763" "suite hold gives the owner's stack action"
assert_absent "$held" "auto-merge lane merges" "no automatic merge promise on the held parent"
taking=$(section_of "$out" "## Merge queue: auto-merging")
assert_contains "$taking" "engine PR #402" "the other PR sharing this head stays automatic"
assert_absent "$taking" "#6763" "the stack action belongs only to the parent"

suite_record prior
held=$(section_of "$(run_lane)" "## Merge queue: held")
assert_contains "$held" "bbbbbbbbb: master also changed fleet-common.sh" "the reason belongs to the original head"
assert_contains "$held" "waiting for a green suite run on the current head" "a push still owes a green run"
assert_absent "$held" "refresh the stack" "a push does not ask for another refresh"
suite_record answer
assert_contains "$(section_of "$(run_lane)" "## Merge queue: auto-merging")" "#401" "the new head's answer clears the hold"
suite_record fleet
assert_contains "$(section_of "$(run_lane)" "## Merge queue: auto-merging")" "#401" "a fleet refresh asks nothing of the owner"
suite_record damage
out=$(run_lane)
assert_contains "$(section_of "$out" "## Merge queue: held")" "suite run hold unreadable" "damage is visible as a hold"
assert_contains "$(section_of "$out" "## Merge queue: auto-merging")" "#402" "damage leaves other PRs alone"
suite_record clear

printf 'FLEET_AUTOMERGE_CLASSES=all\n' > "$LANE_CONF"
out=$(run_lane)
assert_contains "$out" "(3 ready to merge, 0 held, 2 auto-merging)" "smoke debt does not keep a PR from the lane by default"
assert_absent "$out" "FLEET_AUTOMERGE_SMOKE_DEBT" "by default the lane names no smoke hold"

printf 'FLEET_AUTOMERGE_CLASSES=all\nFLEET_AUTOMERGE_SMOKE_DEBT=wait\n' > "$LANE_CONF"
out=$(run_lane)
assert_contains "$out" "(4 ready to merge, 0 held, 1 auto-merging)" "the headline splits off what the lane takes"
assert_eq "$(printf '%s\n' "$out" | head -1 | awk '{print $2}')" "$((lane_off_total - 1))" "a PR the lane takes is not waiting on the human"
taking=$(section_of "$out" "## Merge queue: auto-merging")
assert_contains "$taking" "## Merge queue: auto-merging (1)" "the auto-merging section carries its count"
assert_contains "$taking" "engine PR #401" "the owner's clean approved PR is the lane's"
assert_contains "$taking" "note: the auto-merge lane merges this once every check on the head is green" "the lane's row says when it merges"
ready_section=$(section_of "$out" "## Merge queue: ready")
assert_absent "$ready_section" "#401" "a PR the lane takes leaves the ready section"
assert_contains "$ready_section" "note: the auto-merge lane leaves this to you: smoke still owed (fleet:needs-windows-smoke; FLEET_AUTOMERGE_SMOKE_DEBT=wait)" "owed smoke is the lane's reason where it waits"
assert_contains "$ready_section" "note: fleet:needs-windows-smoke rides onto the merged PR as smoke debt (not a gate)" "the human's merge is still not gated on smoke"
assert_contains "$ready_section" "note: the auto-merge lane leaves this to you: opened by stranger, not a lane account (FLEET_AUTOMERGE_AUTHORS)" "another account is the lane's reason"
assert_contains "$ready_section" "note: the auto-merge lane leaves this to you: PR author unreadable" "an unreadable author is never the lane's"
assert_contains "$ready_section" "note: the auto-merge lane leaves this to you: base claude/400-parent (it waits for the retarget to master)" "a stack child waits for its retarget"

cat > "$AM_LEDGER" << 'EOF'
{"ts":"2026-10-21T14:00:00Z","event":"merge-failed","repo":"jakildev/IrredenEngine","pr":401,"head":"aaaaaaaaa1010000000000000000000000000000","error":"GraphQL: workflow update due to timeout;\nworkflows scope may be required"}
{"ts":"2026-10-21T14:01:00Z","event":"merge-failed","repo":"jakildev/IrredenEngine","pr":401,"head":"aaaaaaaaa1010000000000000000000000000000","error":"HTTP 502: upstream unavailable"}
EOF
printf '0\n' > "$AM_CURSOR"
printf 'FLEET_AUTOMERGE_CLASSES=all\n' > "$LANE_CONF"
out=$(run_lane)
assert_contains "$out" "(4 ready to merge, 0 held, 1 auto-merging)" "a refused head returns to the owner's headline count"
ready_section=$(section_of "$out" "## Merge queue: ready")
assert_contains "$ready_section" "engine PR #401" "a refused head is ready for the owner"
assert_contains "$ready_section" "GitHub refused the auto-merge lane: GraphQL: workflow update due to timeout; workflows scope may be required; merge this yourself" "the ready row carries GitHub's refusal text"
assert_absent "$(section_of "$out" "## Merge queue: auto-merging")" "#401" "a refused head is absent from auto-merging"
wc -c < "$AM_LEDGER" | tr -d ' ' > "$AM_CURSOR"
out=$(run_lane)
assert_contains "$(section_of "$out" "## Merge queue: ready")" "GitHub refused the auto-merge lane" "the refusal reading ignores the digest cursor"

printf 'FLEET_AUTOMERGE_CLASSES=rebless\n' > "$LANE_CONF"
out=$(run_lane)
assert_contains "$out" "GitHub refused the auto-merge lane" "a narrower lane still returns a refused PR to the owner"

cat > "$AM_LEDGER" << 'EOF'
{"ts":"2026-10-21T14:00:00Z","event":"merge-failed","repo":"jakildev/IrredenEngine","pr":401,"head":"bbbbbbbbb1010000000000000000000000000000","error":"older head refused"}
{"ts":"2026-10-21T14:01:00Z","event":"merge-failed","repo":"jakildev/IrredenEngine","pr":401,"head":"aaaaaaaaa1010000000000000000000000000000","error":"Post \"https://api.github.com/graphql\": EOF"}
EOF
printf 'FLEET_AUTOMERGE_CLASSES=all\n' > "$LANE_CONF"
out=$(run_lane)
assert_contains "$(section_of "$out" "## Merge queue: auto-merging")" "engine PR #401" "an older-head refusal and a lone transport failure do not displace the lane"

cat >> "$AM_LEDGER" << 'EOF'
{"ts":"2026-10-21T14:02:00Z","event":"merge-failed","repo":"jakildev/IrredenEngine","pr":401,"head":"aaaaaaaaa1010000000000000000000000000000","error":"current head refused"}
{"ts":"2026-10-21T14:03:00Z","event":"merge-pending","repo":"jakildev/IrredenEngine","pr":401,"head":"aaaaaaaaa1010000000000000000000000000000"}
EOF
out=$(run_lane)
assert_contains "$(section_of "$out" "## Merge queue: auto-merging")" "engine PR #401" "merge-pending after a refusal says the lane is working again"

# A refusal for want of the `workflows` permission: the fleet's until the lane
# records that the owner merges it, never GitHub's raw text.
WORKFLOW_REASON="edits a workflow file; the fleet's app may not merge it"
cat > "$AM_LEDGER" << 'EOF'
{"ts":"2026-10-21T14:00:00Z","event":"merge-failed","repo":"jakildev/IrredenEngine","pr":401,"head":"aaaaaaaaa1010000000000000000000000000000","error":"GraphQL: refusing to allow a GitHub App to create or update workflow `.github/workflows/x.yml` without `workflows` permission (mergePullRequest)"}
{"ts":"2026-10-21T14:01:00Z","event":"merge-failed","repo":"jakildev/IrredenEngine","pr":401,"head":"aaaaaaaaa1010000000000000000000000000000","error":"X Pull request jakildev/IrredenEngine#401 is not mergeable: the base branch policy prohibits the merge."}
EOF
out=$(run_lane)
taking=$(section_of "$out" "## Merge queue: auto-merging")
assert_contains "$taking" "engine PR #401" "a pending workflow update is the fleet's, not the owner's"
assert_contains "$taking" "the fleet updates this branch, then the auto-merge lane merges it" "the row says what the fleet does next"
assert_absent "$(section_of "$out" "## Merge queue: ready")" "#401" "a pending workflow update is not in the owner's list"
assert_absent "$out" "refusing to allow" "GitHub's workflow text is shown nowhere"
FLEET_STATE_DIR="$TMP/custom-state" suite_record push
out=$(FLEET_STATE_DIR="$TMP/custom-state" run_lane)
assert_contains "$(section_of "$out" "## Merge queue: held")" "push the branch to get a new suite run" "owner action in the configured state directory wins over a pending workflow update"
assert_absent "$out" "the fleet updates this branch" "no workflow update promise while the owner owes a run"
printf 'FLEET_AUTOMERGE_CLASSES=rebless\n' > "$LANE_CONF"
assert_contains "$(section_of "$(run_lane)" "## Merge queue: auto-merging")" "engine PR #401" "a pending update is the fleet's under a narrower class too"
printf 'FLEET_AUTOMERGE_CLASSES=all\n' > "$LANE_CONF"

cat >> "$AM_LEDGER" << 'EOF'
{"ts":"2026-10-21T14:02:00Z","event":"workflow-hold","repo":"jakildev/IrredenEngine","pr":401,"head":"aaaaaaaaa1010000000000000000000000000000","outcome":"owner","reason":"fixture"}
EOF
out=$(run_lane)
ready_section=$(section_of "$out" "## Merge queue: ready")
row="engine PR #401"
assert_eq "$(printf '%s\n' "$ready_section" | grep -cF "$row")" "1" "an owner outcome lists the PR once under the owner's merges"
assert_contains "$ready_section" "$WORKFLOW_REASON; merge this yourself" "the row gives the reason"
assert_absent "$ready_section" "base branch policy" "the later policy text is attributed to the hold"
assert_absent "$(section_of "$out" "## Merge queue: auto-merging")" "#401" "an owner outcome leaves the lane's list"

cat >> "$AM_LEDGER" << 'EOF'
{"ts":"2026-10-21T14:03:00Z","event":"workflow-hold-released","repo":"jakildev/IrredenEngine","pr":399,"files":[".github/workflows/x.yml"]}
EOF
out=$(run_lane)
taking=$(section_of "$out" "## Merge queue: auto-merging")
assert_contains "$taking" "engine PR #401" "a released head is the lane's again"
assert_contains "$taking" "note: the auto-merge lane merges this once every check on the head is green" "a released head carries no refusal"
rm -f "$AM_LEDGER" "$AM_CURSOR"

printf 'FLEET_AUTOMERGE_CLASSES=rebless\n' > "$LANE_CONF"
out=$(run_lane)
assert_absent "$out" "auto-merging" "without the all class this digest cannot say the lane takes a PR"
assert_contains "$out" "the auto-merge lane leaves this to you: opened by stranger" "a narrower lane still names what it leaves alone"

printf 'FLEET_AUTOMERGE_CLASSES=all\nFLEET_AUTOMERGE_AUTHORS="stranger"\n' > "$LANE_CONF"
out=$(run_lane)
assert_contains "$out" "the auto-merge lane leaves this to you: opened by JakilDev, not a lane account" "configured accounts replace the owner"
assert_contains "$out" "the auto-merge lane leaves this to you: head branch is in a fork" "a lane account's fork PR is still left alone"
assert_absent "$out" "auto-merging" "nothing is the lane's when the owner is not a lane account"
outside=$(section_of "$out" "## Outside pull requests")
assert_absent "$outside" "#401" "the repository owner is never outside, whatever the lane accounts"
assert_contains "$outside" "engine PR #403" "a lane account's fork PR is still outside"
assert_contains "$out" "## Outside pull requests (2)" "the lane accounts widen who is inside, never narrow it"

# The owner's baseline permit is the owner's approval, so it is no reason the
# lane leaves a PR alone. The baseline answer still has to be graded with it.
python3 - "$TMP/api-default.json" "$TMP/api-permit.json" "$TMP/permit-prs.json" << 'PYEOF'
import json
import sys

spec = json.load(open(sys.argv[1], encoding="utf-8"))
clean = "aaaaaaaaa1010000000000000000000000000000"
rows = []
for number, graded_with_label in ((427, 1), (428, 0)):
    head = f"aaaaaaaaa{number}0000000000000000000000000000"
    spec["runs"][head] = spec["runs"][clean]
    spec["statuses"][head] = {
        "context": "baseline-edits", "state": "SUCCESS",
        "description": f"b:master;l:{graded_with_label};r:{'1' * 40};c:{'2' * 40}"}
    spec["files"][str(number)] = ["engine/fixture.cpp"]
    rows.append({"number": number, "title": f"perf: permitted raise {number}", "url": "u",
                 "baseRefName": "master", "headRefOid": head,
                 "author": {"login": "jakildev"}, "isCrossRepository": False,
                 "labels": [{"name": "fleet:approved"}, {"name": "human:baseline-raise"}]})
json.dump(spec, open(sys.argv[2], "w", encoding="utf-8"))
json.dump(rows, open(sys.argv[3], "w", encoding="utf-8"))
PYEOF
python3 "$TMP/write_api.py" "$TMP/api-permit" "$TMP/api-permit.json"
printf 'FLEET_AUTOMERGE_CLASSES=all\n' > "$LANE_CONF"
out=$(GH_STUB_API="$TMP/api-permit" LANE_PRS="$TMP/permit-prs.json" run_lane)
taking=$(section_of "$out" "## Merge queue: auto-merging")
assert_contains "$taking" "engine PR #427" "a PR the owner permitted, graded with the permit, is the lane's"
assert_absent "$out" "blocked by label human:baseline-raise" "the owner's permit is not a label the lane refuses"
assert_absent "$out" "the auto-merge lane leaves this to you" "nothing leaves a permitted PR to the owner"
assert_absent "$taking" "#428" "a permitted PR whose baseline answer predates the permit is not the lane's yet"
assert_contains "$(section_of "$out" "## Merge queue: held")" "baseline-edits label input changed" "it waits for the baseline answer to be graded with the permit"

printf 'FLEET_AUTOMERGE_CLASSES=all\n' > "$LANE_CONF"
printf '%s\n' '[{"number": 490, "title": "master red: fleet-tests.yml", "url": "u", "body": "", "labels": [{"name": "fleet:master-red"}]}]' > "$TMP/lane-red-issues.json"
out=$(LANE_ISSUES="$TMP/lane-red-issues.json" run_lane)
assert_absent "$out" "auto-merging" "a red master pauses the lane"
assert_contains "$out" "note: the auto-merge lane is paused while master is red (#490): only a PR that closes it merges" "the paused row names the tracker"
printf '%s\n' '[{"number": 490, "title": "master red: fleet-tests.yml", "url": "u", "body": "<!-- fleet-master-ci workflow=fleet-tests.yml -->", "labels": [{"name": "fleet:master-red"}]}]' > "$TMP/lane-suite-red-issues.json"
lane_conf_before=$(<"$LANE_CONF")
out=$(LANE_ISSUES="$TMP/lane-suite-red-issues.json" run_lane)
assert_contains "$out" "and its trial adds no failure to red master (#490)" "a suite incident leaves the PR to the lane"
assert_absent "$out" "the auto-merge lane is paused" "a suite incident does not pause the lane"
printf 'FLEET_AUTOMERGE_MASTER_RED=hold\n' >> "$LANE_CONF"
out=$(LANE_ISSUES="$TMP/lane-suite-red-issues.json" run_lane)
assert_contains "$out" "the auto-merge lane is paused while master is red (#490)" "hold pauses the lane on a suite incident"
printf '%s\n' "$lane_conf_before" > "$LANE_CONF"

# An outside account's issue keeps its row and loses its text. The gh stub
# ignores --json, so the field request is pinned on the source as well.
printf '%s\n' '[{"number": 491, "title": "INJECTED title", "url": "u", "body": "INJECTED body", "author": {"login": "stranger", "is_bot": false}, "labels": [{"name": "fleet:needs-human"}]}]' > "$TMP/outside-issues.json"
opened_by() {  # <association>
    printf '[{"number": 491, "user": {"login": "stranger", "type": "User"}, "author_association": "%s"}]' "$1"
}
out=$(GH_STUB_OPEN_ISSUES_REST=$(opened_by NONE) LANE_ISSUES="$TMP/outside-issues.json" run_lane)
assert_absent "$out" "INJECTED" "an outside account's issue title is not printed"
assert_contains "$out" "issue #491  (withheld)" "the withheld issue keeps its row"
out=$(LANE_ISSUES="$TMP/outside-issues.json" run_lane)
assert_contains "$out" "issue #491  (withheld)" "an issue whose author cannot be read is withheld"
for association in MEMBER COLLABORATOR; do
    out=$(GH_STUB_OPEN_ISSUES_REST=$(opened_by "$association") LANE_ISSUES="$TMP/outside-issues.json" run_lane)
    assert_contains "$out" "issue #491  INJECTED title" "a $association's issue is printed"
done
assert_contains "$(<"$FLEET_DECISIONS")" "url,body,createdAt,updatedAt,author --limit 200" \
    "the issue query asks for the author"

# The lane exempts a PR that closes the tracker (the shared
# master_red_block_reason), so the digest lists it as the lane's. The gh stub
# ignores --json, so the field request is pinned on the source as well.
cat > "$TMP/lane-red-prs.json" << 'EOF'
[
  {"number": 411, "title": "fleet: fix the red master", "url": "u", "baseRefName": "master",
   "headRefOid": "aaaaaaaaa1010000000000000000000000000000",
   "author": {"login": "jakildev"}, "isCrossRepository": false,
   "labels": [{"name": "fleet:approved"}],
   "closingIssuesReferences": [{"number": 490, "repository": {"name": "IrredenEngine", "owner": {"login": "jakildev"}}}]},
  {"number": 412, "title": "game: closes the game's own 490", "url": "u", "baseRefName": "master",
   "headRefOid": "aaaaaaaaa1010000000000000000000000000000",
   "author": {"login": "jakildev"}, "isCrossRepository": false,
   "labels": [{"name": "fleet:approved"}],
   "closingIssuesReferences": [{"number": 490, "repository": {"name": "irreden", "owner": {"login": "jakildev"}}}]},
  {"number": 413, "title": "render: unrelated", "url": "u", "baseRefName": "master",
   "headRefOid": "aaaaaaaaa1010000000000000000000000000000",
   "author": {"login": "jakildev"}, "isCrossRepository": false,
   "labels": [{"name": "fleet:approved"}]}
]
EOF
cat > "$AM_LEDGER" << 'EOF'
{"ts":"2026-10-21T15:00:00Z","event":"merge-failed","repo":"jakildev/IrredenEngine","pr":413,"head":"aaaaaaaaa1010000000000000000000000000000","error":"GraphQL: current head refused"}
EOF
out=$(LANE_PRS="$TMP/lane-red-prs.json" LANE_ISSUES="$TMP/lane-red-issues.json" run_lane)
taking=$(section_of "$out" "## Merge queue: auto-merging")
assert_contains "$taking" "## Merge queue: auto-merging (1)" "only the tracker-closing PR is the lane's while master is red"
assert_contains "$taking" "engine PR #411" "a PR that closes the red-master tracker stays the lane's"
ready_section=$(section_of "$out" "## Merge queue: ready")
assert_absent "$ready_section" "#411" "the tracker-closing PR is not put back in the human queue"
assert_contains "$ready_section" "engine PR #412" "closing another repository's issue of the same number is no exemption"
assert_contains "$ready_section" "engine PR #413" "a PR that closes nothing stays paused"
assert_contains "$ready_section" "GitHub refused the auto-merge lane: GraphQL: current head refused" "a refused PR keeps GitHub's text while master is red"
assert_contains "$ready_section" "the auto-merge lane is paused while master is red" "the red-master reason stays beside the refusal"
printf '%s\n' '[{"number": 490, "title": "master red: fleet-tests.yml", "url": "u", "body": "<!-- fleet-master-ci workflow=fleet-tests.yml -->", "labels": [{"name": "fleet:master-red"}]}, {"number": 495, "title": "master red: engine-tests.yml", "url": "u", "body": "<!-- fleet-master-ci workflow=engine-tests.yml -->", "labels": [{"name": "fleet:master-red"}]}]' > "$TMP/lane-two-red-issues.json"
out=$(LANE_PRS="$TMP/lane-red-prs.json" LANE_ISSUES="$TMP/lane-two-red-issues.json" run_lane)
assert_contains "$(section_of "$out" "## Merge queue: auto-merging")" "engine PR #411" "a suite fix stays the lane's while another workflow's incident is open"
assert_contains "$out" "paused while master is red (#495): only a PR that closes it merges" "the paused row names the incident that holds it"
assert_contains "$decisions_source" "isCrossRepository,closingIssuesReferences --limit 200" \
    "the PR list requests the closing references the red-master exemption reads"
rm -f "$AM_LEDGER" "$AM_CURSOR"

# A PR that touches an objective file is the owner's merge under every class
# list. 422 shows one only as the old path of a rename; 424's file list is a
# 404 and 425's is shorter than the PR's own count.
python3 - "$TMP/lane-objective-prs.json" << 'EOF'
import json
import sys

titles = {421: "docs: move an objective row", 422: "docs: retire an objective",
          423: "docs: rename a near miss", 424: "engine: file list missing",
          425: "engine: file list cut short"}
with open(sys.argv[1], "w", encoding="utf-8") as f:
    json.dump([{"number": number, "title": title, "url": "u", "baseRefName": "master",
                "headRefOid": "aaaaaaaaa1010000000000000000000000000000",
                "author": {"login": "jakildev"}, "isCrossRepository": False,
                "labels": [{"name": "fleet:approved"}]} for number, title in titles.items()], f)
EOF
run_objective_lane() {
    LANE_PRS="$TMP/lane-objective-prs.json" run_lane
}
row_of() {  # <section> <number>: the PR's row and its sub-lines
    printf '%s\n' "$1" | awk -v row="engine PR #$2 " 'index($0, "PR #") {p = index($0, row)} p'
}
export GH_STUB_API_LOG="$TMP/api-reads"
file_reads() {
    grep -c '/pulls/4[0-9]*/files' "$GH_STUB_API_LOG"
}
LEFT="the auto-merge lane leaves this to you:"
for classes in all rebless "rebless docs ratchet all"; do
    printf 'FLEET_AUTOMERGE_CLASSES="%s"\n' "$classes" > "$LANE_CONF"
    : > "$GH_STUB_API_LOG"
    out=$(run_objective_lane)
    assert_eq "$(file_reads)" "5" "[$classes] each PR's files are asked for once"
    ready_section=$(section_of "$out" "## Merge queue: ready")
    taking=$(section_of "$out" "## Merge queue: auto-merging")
    assert_contains "$(row_of "$ready_section" 421)" "$LEFT docs/design/objectives/fixture.md is an objective file, which only the owner merges" "[$classes] an objective file is the owner's merge"
    assert_contains "$(row_of "$ready_section" 422)" "$LEFT docs/design/objectives/fixture-moved.md is an objective file, which only the owner merges" "[$classes] so is an objective renamed out of the directory"
    assert_contains "$(row_of "$ready_section" 424)" "$LEFT its changed files could not be read (GitHub listed 0 of ? changed files)" "[$classes] a missing file list is not the lane's"
    assert_contains "$(row_of "$ready_section" 425)" "$LEFT its changed files could not be read (GitHub listed 1 of 2 changed files)" "[$classes] an incomplete file list is not the lane's"
    for number in 421 422 424 425; do
        assert_absent "$taking" "#$number" "[$classes] #$number is not under auto-merging"
    done
    if [[ "$classes" == rebless ]]; then
        assert_contains "$out" "(5 ready to merge, 0 held)" "[$classes] every one is counted ready"
    else
        assert_contains "$out" "(4 ready to merge, 0 held, 1 auto-merging)" "[$classes] the four are counted ready"
        assert_contains "$taking" "engine PR #423" "[$classes] a near-miss path stays the lane's"
    fi
done
printf 'FLEET_AUTOMERGE_CLASSES=all\n' > "$LANE_CONF"
out=$(GH_STUB_API_FAIL_PATH=repos_jakildev_IrredenEngine_pulls_423_files_per_page_100 run_objective_lane)
assert_contains "$(row_of "$(section_of "$out" "## Merge queue: ready")" 423)" "$LEFT its changed files could not be read (gh api" "a failed file read is not the lane's"
out=$(LANE_ISSUES="$TMP/lane-red-issues.json" run_objective_lane)
ready_section=$(section_of "$out" "## Merge queue: ready")
assert_contains "$(row_of "$ready_section" 421)" "is an objective file" "a red master does not hide the objective reason"
assert_absent "$(row_of "$ready_section" 421)" "paused while master is red" "the row gives the reason that outlasts the red master"
assert_contains "$(row_of "$ready_section" 423)" "paused while master is red" "the ordinary PR carries the pause"
rm -f "$LANE_CONF"
: > "$GH_STUB_API_LOG"
out=$(run_objective_lane)
assert_eq "$(file_reads)" "0" "with the lane off no PR's files are read"
assert_contains "$out" "(5 ready to merge, 0 held)" "with the lane off the owner has every one"
unset GH_STUB_API_LOG
printf 'FLEET_AUTOMERGE_CLASSES=all\n' > "$LANE_CONF"

touch "$TMP/fleet-home/automerge.off"
out=$(run_lane)
assert_absent "$out" "auto-merge lane" "the kill switch silences every lane reading"
rm -f "$TMP/fleet-home/automerge.off"

printf 'FLEET_AUTOMERGE_CLASSES=all\nFLEET_AUTOMERGE_REPOS=game\n' > "$LANE_CONF"
out=$(run_lane)
assert_absent "$out" "auto-merge lane" "a repo outside the opt-in carries no lane reading"
rm -f "$LANE_CONF"

cat > "$TMP/fleet-home/feedback/.fix-log.jsonl" <<'EOF'
{"id":"fix-901","source_pass":"pass-a","outcome":"propose","status":"proposed","proposal":"owner must choose a rule","tracking_issue":null}
{"id":"fix-902","source_pass":"pass-a","outcome":"carried","proposal":"over-cap defect","tracking_issue":null}
{"id":"fix-903","source_pass":"pass-a","outcome":"file","proposal":"filed defect","tracking_issue":"https://example.test/issues/903"}
{"id":"fix-904","source_pass":"pass-b","outcome":"file","proposal":"same issue","tracking_issue":"https://example.test/issues/903"}
EOF
cat > "$TMP/fleet-home/feedback/.weekly-filed.jsonl" <<'EOF'
{"pass_id":"pass-a","row":"feedback-a","repo":"engine","url":"https://example.test/issues/903"}
{"pass_id":"pass-b","row":"feedback-b","repo":"engine","url":"https://example.test/issues/903"}
EOF
status=$(run_decisions --repo=engine)
out=$(cat "$TMP/out.txt")
assert_eq "$status" "0" "weekly-feedback rows run exits 0"
assert_contains "$out" "11 decision(s) waiting" "standing owner proposal is counted"
assert_contains "$out" "proposal fix-901: owner must choose a rule" "standing proposal is listed"
assert_absent "$out" "over-cap defect" "carried rows are not owner decisions"
filed_count=$(grep -c 'https://example.test/issues/903' "$TMP/out.txt")
assert_eq "$filed_count" "1" "a filed issue is shown once"
run_decisions --repo=engine > /dev/null
assert_absent "$(cat "$TMP/out.txt")" "https://example.test/issues/903" "a filed issue is omitted after its first digest"

assert_codex_unused

summarize "fleet-decisions lane-reading tests"
