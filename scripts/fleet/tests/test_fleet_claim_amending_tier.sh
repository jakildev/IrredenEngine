#!/usr/bin/env bash
# Tests for the verdict tier across an amend claim: fleet:needs-fix,
# fleet:has-nits, human:needs-fix and human:blocker stay on the PR until the
# fix pass has answered them, however the claim ends.
#
#   unanswered   the head did not move and no re-review label was added: the
#                tier is on after a release, a sweep, or reconcile R10
#   answered     a moved head or an added re-review label: the tier comes off
#                before the claim label does
#   unknown      no comparable record, a failed read, another claim's record:
#                the tier stays and the output says why
#
# The real fleet-claim and fleet-pr-clear-feedback-labels run over a gh stub
# that keeps each PR's head and labels, so every assertion is on the final
# label set, not on the calls that led there.

set -uo pipefail
SCRIPT_DIR=$(cd "$(dirname "$0")/.." && pwd)
source "$(dirname "$0")/lib_preflight.sh"
source "$(dirname "$0")/lib_assert.sh"
FLEET_CLAIM="$SCRIPT_DIR/fleet-claim"
CLEAR="$SCRIPT_DIR/fleet-pr-clear-feedback-labels"
for subject in "$FLEET_CLAIM" "$CLEAR"; do
    [[ -x "$subject" ]] || { echo "SKIP: $subject not found" >&2; exit 3; }
done

TMPROOT=""
cleanup() { [[ -n "$TMPROOT" && -d "$TMPROOT" ]] && rm -rf "$TMPROOT"; }
trap cleanup EXIT
TMPROOT=$(mktemp -d "${TMPDIR:-/tmp}/fleet-amend-tier.XXXXXX")
source "$(dirname "$0")/lib_hermetic.sh"
hermetic_poison_gh_env "$TMPROOT"

unset FLEET_DISPATCH_ID FLEET_DISPATCH_TARGET FLEET_DISPATCH_KIND FLEET_ROLE_MODEL \
    FLEET_CLAIM_FLAG FLEET_CLAIM_STALE_SECS FLEET_CLAIM_CROSSHOST_STALE_SECS
export HOME="$TMPROOT/home"
export FLEET_ENGINE_ROOT="$TMPROOT/engine"
export FLEET_CLAIMS_DIR="$TMPROOT/claims"
export FLEET_RESERVATIONS_DIR="$TMPROOT/reservations"
export FLEET_HEARTBEATS_DIR="$TMPROOT/heartbeats"
export FLEET_STATE_DIR="$TMPROOT/state"
export FLEET_ORPHANS_DIR="$TMPROOT/orphans"
export FLEET_AMEND_SNAPSHOTS_DIR="$TMPROOT/snapshots"
export FLEET_TEST_HOST=mac
export FLEET_CLAIM_NO_SLEEP=1
export FLEET_SKIP_CLONE_FRESHNESS=1

export STUB_DATA="$TMPROOT/data"
STUB_BIN="$TMPROOT/bin"
mkdir -p "$HOME" "$FLEET_ENGINE_ROOT" "$STUB_BIN"

# STUB_FAIL: `head` refuses every read that asks for headRefOid; `remove`
# refuses --remove-label for a verdict tier.
cat > "$STUB_BIN/gh" <<'PY'
#!/usr/bin/env python3
import json, os, sys, time

data = os.environ["STUB_DATA"]
fail = os.environ.get("STUB_FAIL", "")
argv = sys.argv[1:]
TIERS = ("human:needs-fix", "human:blocker", "fleet:needs-fix", "fleet:has-nits")


def unmodelled():
    print("gh stub: unmodelled call: " + " ".join(argv), file=sys.stderr)
    sys.exit(64)


def opt(name, default=None):
    return argv[argv.index(name) + 1] if name in argv else default


def path(repo, number):
    return os.path.join(data, repo.replace("/", "_") + "_" + number + ".json")


def load(repo, number):
    try:
        with open(path(repo, number)) as fh:
            return json.load(fh)
    except OSError:
        print("gh stub: no such PR " + repo + "#" + number, file=sys.stderr)
        sys.exit(1)


def store(repo, number, pr):
    with open(path(repo, number), "w") as fh:
        json.dump(pr, fh)


def names(pr):
    return [{"name": label} for label in pr["labels"]]


verb = argv[:2]
repo = opt("--repo", "jakildev/IrredenEngine")
if verb in (["pr", "view"], ["issue", "view"]):
    number, fields = argv[2], opt("--json", "")
    if fail == "head" and "headRefOid" in fields:
        sys.exit(1)
    pr = load(repo, number)
    full = {"state": "OPEN", "body": "", "labels": names(pr), "headRefOid": pr["head"],
            "url": "https://github.com/%s/pull/%s" % (repo, number)}
    jq = opt("--jq")
    if jq is None:
        print(json.dumps({field: full[field] for field in fields.split(",")}))
    elif jq == ".labels[].name":
        print("\n".join(pr["labels"]))
    elif jq == ".url, .labels[].name":
        print("\n".join([full["url"]] + pr["labels"]))
    else:
        unmodelled()
elif verb in (["pr", "edit"], ["issue", "edit"]):
    pr = load(repo, argv[2])
    for flag, value in zip(argv, argv[1:]):
        if flag == "--remove-label":
            if value not in pr["labels"] or (fail == "remove" and value in TIERS):
                sys.exit(1)
            pr["labels"].remove(value)
            with open(os.path.join(data, "removed.log"), "a") as fh:
                fh.write(value + "\n")
        elif flag == "--add-label" and value not in pr["labels"]:
            pr["labels"].append(value)
    store(repo, argv[2], pr)
elif verb == ["pr", "list"]:
    rows = []
    for name in sorted(os.listdir(data)):
        prefix = repo.replace("/", "_") + "_"
        if name.startswith(prefix) and name.endswith(".json"):
            number = name[len(prefix):-len(".json")]
            pr = load(repo, number)
            rows.append({"number": int(number), "labels": names(pr), "headRefName": "x",
                         "body": "", "updatedAt": "2026-01-01T00:00:00Z"})
    print(json.dumps(rows))
elif verb == ["issue", "list"]:
    print("[]")
elif argv[:1] == ["api"] and "/issues/" in argv[1]:
    parts = argv[1].split("?")[0].split("/")
    repo, number, leaf = "/".join(parts[1:3]), parts[4], parts[5]
    pr = load(repo, number)
    if leaf == "events":
        age = int(os.environ.get("STUB_LABEL_AGE", "0"))
        print(time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime(time.time() - age)))
    elif leaf == "labels":
        posted = [a[len("labels[]="):] for a in argv if a.startswith("labels[]=")]
        for label in posted:
            if label not in pr["labels"]:
                pr["labels"].append(label)
        if posted:
            store(repo, number, pr)
        print(json.dumps([names(pr)] if "--slurp" in argv else names(pr)))
    else:
        unmodelled()
elif argv[:1] == ["repo"]:
    sys.exit(1)
else:
    unmodelled()
PY
printf '@python3 "%%~dp0gh" %%*\r\n' > "$STUB_BIN/gh.bat"
chmod +x "$STUB_BIN/gh"
export PATH="$STUB_BIN:$SCRIPT_DIR:$PATH"

PR=804
AGENT=pool-2
CLAIM_LABEL="fleet:amending-mac-$AGENT"
SNAP="$FLEET_AMEND_SNAPSHOTS_DIR/$PR.json"
ENGINE_PR="$STUB_DATA/jakildev_IrredenEngine_$PR.json"
GAME_PR="$STUB_DATA/jakildev_irreden_$PR.json"

pr_edit() {  # <file> <python statement over pr>
    python3 -c '
import json, sys
try:
    pr = json.load(open(sys.argv[1]))
except OSError:
    pr = {"head": "h0", "labels": []}
exec(sys.argv[2])
json.dump(pr, open(sys.argv[1], "w"))' "$1" "$2"
}
arm() {  # <label>...   a fresh PR at head h0 carrying the labels
    rm -rf "$STUB_DATA" "$FLEET_CLAIMS_DIR" "$FLEET_RESERVATIONS_DIR" "$FLEET_HEARTBEATS_DIR" \
        "$FLEET_STATE_DIR" "$FLEET_ORPHANS_DIR" "$FLEET_AMEND_SNAPSHOTS_DIR"
    mkdir -p "$STUB_DATA" "$FLEET_CLAIMS_DIR" "$FLEET_RESERVATIONS_DIR" "$FLEET_HEARTBEATS_DIR" \
        "$FLEET_STATE_DIR/dispatch" "$FLEET_STATE_DIR/dispatch-current" "$FLEET_ORPHANS_DIR" \
        "$FLEET_AMEND_SNAPSHOTS_DIR"
    local label
    pr_edit "$ENGINE_PR" 'pass'
    for label in "$@"; do pr_edit "$ENGINE_PR" "pr['labels'].append('$label')"; done
    unset STUB_FAIL STUB_LABEL_AGE
}
push()      { pr_edit "$ENGINE_PR" 'pr["head"] = "h1"'; }
add_label() { pr_edit "$ENGINE_PR" "pr['labels'].append('$1')"; }
claim()     { FLEET_DISPATCH_ID="${1:-D1}" "$FLEET_CLAIM" amending-claim "$PR" "$AGENT" 2>&1 \
                  || bad "setup: amending-claim was refused"; }
clear_default() { "$CLEAR" "$PR" --repo jakildev/IrredenEngine 2>&1; }
release()   { "$FLEET_CLAIM" amending-release "$PR" "$AGENT" 2>&1; }
# The worktree has since launched D2, and the label is past every grace.
sweep() {
    printf 'D2\n' > "$FLEET_STATE_DIR/dispatch-current/$AGENT"
    STUB_LABEL_AGE=7200 "$FLEET_CLAIM" cleanup --gh --repo jakildev/IrredenEngine 2>&1
}
labels() {
    python3 -c 'import json, sys; print(" ".join(sorted(json.load(open(sys.argv[1]))["labels"])))' \
        "${1:-$ENGINE_PR}" | tr -d '\r'
}
removal_order() { tr -d '\r' < "$STUB_DATA/removed.log" 2>/dev/null | tr '\n' ' '; }

echo "=== an unanswered pass keeps the tier ==="
arm fleet:needs-fix
claim >/dev/null; clear_default >/dev/null; release >/dev/null
assert_eq "$(labels)" "fleet:needs-fix" "release with no push"

arm fleet:needs-fix
claim >/dev/null; clear_default >/dev/null; sweep >/dev/null
assert_eq "$(labels)" "fleet:needs-fix" "sweep of a superseded owner"

arm fleet:needs-fix
claim >/dev/null; clear_default >/dev/null
printf 'D2\n' > "$FLEET_STATE_DIR/dispatch-current/$AGENT"
STUB_LABEL_AGE=7200 "$FLEET_CLAIM" reconcile --apply --repo jakildev/IrredenEngine >/dev/null 2>&1
assert_eq "$(labels)" "fleet:needs-fix" "reconcile R10 of a superseded owner"

# The pre-claim, the session's own re-acquire, then the dispatcher releasing
# from outside the paused session.
arm fleet:needs-fix
claim preclaim >/dev/null; claim D1 >/dev/null; clear_default >/dev/null
env -u FLEET_DISPATCH_ID "$FLEET_CLAIM" amending-release "$PR" "$AGENT" >/dev/null 2>&1
assert_eq "$(labels)" "fleet:needs-fix" "release after a usage pause"

arm human:needs-fix
claim >/dev/null; clear_default >/dev/null; release >/dev/null
assert_eq "$(labels)" "human:needs-fix" "human:needs-fix"

arm human:blocker
claim >/dev/null; clear_default >/dev/null; release >/dev/null
assert_eq "$(labels)" "human:blocker" "human:blocker"

arm fleet:approved fleet:has-nits
claim >/dev/null; clear_default >/dev/null; release >/dev/null
assert_eq "$(labels)" "fleet:approved fleet:has-nits" "fleet:has-nits beside fleet:approved"

arm fleet:needs-fix fleet:changes-made
claim >/dev/null; clear_default >/dev/null; release >/dev/null
assert_eq "$(labels)" "fleet:changes-made fleet:needs-fix" \
    "a re-review label that was already on at the claim is no answer"

echo "=== unknown keeps the tier and says why ==="
arm fleet:needs-fix
claim >/dev/null; clear_default >/dev/null; push
out=$(STUB_FAIL=head release)
assert_eq "$(labels)" "fleet:needs-fix" "the head read fails at release"
assert_contains "$out" "the live head and labels could not be read" "the release names the failed read"

arm fleet:needs-fix
STUB_FAIL=head claim >/dev/null; clear_default >/dev/null; push
out=$(release)
assert_eq "$(labels)" "fleet:needs-fix" "the head read failed at the claim"
assert_contains "$out" "no head and labels to compare" "the release names the incomplete record"

arm fleet:needs-fix
claim >/dev/null; rm -f "$SNAP"; push
out=$(release)
assert_eq "$(labels)" "fleet:needs-fix" "no claim record"
assert_contains "$out" "no record of the claim" "the release names the missing record"

arm fleet:needs-fix
claim >/dev/null; push
pr_edit "$ENGINE_PR" "pr['labels'].remove('$CLAIM_LABEL')"
out=$(release)
assert_eq "$(labels)" "fleet:needs-fix" "a claim that lost its label may have a newer verdict under it"
assert_contains "$out" "$CLAIM_LABEL is no longer on the PR" "the release names the lost label"

arm fleet:needs-fix
claim >/dev/null; push
out=$("$FLEET_CLAIM" amending-release "$PR" pool-9 2>&1)
assert_contains "$out" "the claim record belongs to $CLAIM_LABEL" "another agent's release names the owner"
assert_eq "$(labels)" "$CLAIM_LABEL fleet:needs-fix" "another agent's release touches no tier"
assert_eq "$(ls "$FLEET_AMEND_SNAPSHOTS_DIR")" "$PR.json" "another agent's release leaves the owner's record"
release >/dev/null
assert_eq "$(labels)" "" "the owner's own release still settles"

# Both fleet repositories use one record path per PR number.
arm fleet:needs-fix
claim >/dev/null
pr_edit "$GAME_PR" "pr['labels'] = ['fleet:needs-fix', '$CLAIM_LABEL']; pr['head'] = 'g1'"
out=$("$FLEET_CLAIM" --repo game amending-release "$PR" "$AGENT" 2>&1)
assert_eq "$(labels "$GAME_PR")" "fleet:needs-fix" "a record for the other repository"
assert_contains "$out" "the claim record is for jakildev/IrredenEngine" "the release names the record's repository"

arm fleet:needs-fix fleet:amending-linux-pool-2
printf '{"pr":%s,"agent":"pool-2","acquired_epoch":1,"dispatch_id":"D1","repo":"jakildev/IrredenEngine","head":"h9","labels":["fleet:needs-fix"]}\n' \
    "$PR" > "$SNAP"
STUB_LABEL_AGE=90000 "$FLEET_CLAIM" cleanup --gh --repo jakildev/IrredenEngine >/dev/null 2>&1
assert_eq "$(labels)" "fleet:needs-fix fleet:sweep-cooldown" "another host's label is never settled here"

arm fleet:needs-fix
claim >/dev/null; push
out=$(STUB_FAIL=remove release)
assert_eq "$(labels)" "fleet:needs-fix" "a refused tier removal still releases the claim"
assert_contains "$out" "WARN could not remove 'fleet:needs-fix'" "the release names the refused removal"
assert_eq "$(ls -A "$FLEET_ORPHANS_DIR")" "" "a refused tier removal is not queued for replay"

echo "=== a named clear is a disposition ==="
arm fleet:needs-fix
claim >/dev/null
"$CLEAR" "$PR" --repo jakildev/IrredenEngine --labels fleet:needs-fix >/dev/null 2>&1
release >/dev/null
assert_eq "$(labels)" "" "no push, tier cleared with --labels"

echo "=== a tier added during the pass is a new verdict ==="
arm fleet:needs-fix
claim >/dev/null; clear_default >/dev/null; push; add_label human:needs-fix
release >/dev/null
assert_eq "$(labels)" "human:needs-fix" "only the tier the claim recorded comes off"

echo "=== an answered pass leaves no tier ==="
arm fleet:needs-fix
claim >/dev/null; clear_default >/dev/null; push; add_label fleet:changes-made
release >/dev/null
assert_eq "$(labels)" "fleet:changes-made" "pushed and handed back"
order=$(removal_order)
assert_eq "$order" "fleet:needs-fix $CLAIM_LABEL " "the tier comes off before the claim label"

arm fleet:needs-fix
claim >/dev/null; clear_default >/dev/null; push; sweep >/dev/null
assert_eq "$(labels)" "" "pushed, then swept"

arm fleet:needs-fix
claim >/dev/null; clear_default >/dev/null; push; claim D3 >/dev/null
release >/dev/null
assert_eq "$(labels)" "" "pushed, re-acquired, then released"

arm fleet:needs-fix
claim >/dev/null; clear_default >/dev/null; add_label fleet:changes-made
release >/dev/null
assert_eq "$(labels)" "fleet:changes-made" "no push, handed back with fleet:changes-made"

arm human:needs-fix human:blocker fleet:needs-fix
claim >/dev/null; clear_default >/dev/null; push; add_label fleet:changes-made
release >/dev/null
assert_eq "$(labels)" "fleet:changes-made" "every tier the claim recorded comes off"

echo "=== a new claim takes a new baseline ==="
arm fleet:needs-fix
claim >/dev/null; push; release >/dev/null
add_label fleet:needs-fix
claim D4 >/dev/null; clear_default >/dev/null; release >/dev/null
assert_eq "$(labels)" "fleet:needs-fix" "a push of the previous claim does not answer the next verdict"

echo "=== fleet-pr-clear-feedback-labels, default set ==="
arm fleet:needs-fix fleet:design-unblocked
claim >/dev/null
out=$(clear_default); rc=$?
assert_eq "$rc" 0 "keeping a tier exits 0"
assert_eq "$(labels)" "$CLAIM_LABEL fleet:needs-fix" "fleet:design-unblocked still comes off"
assert_contains "$out" "kept 1 label(s) on PR #$PR: fleet:needs-fix (no push and no re-review request" \
    "the output names the kept tier and the reason"

arm fleet:needs-fix
claim >/dev/null
out=$(STUB_FAIL=head clear_default)
assert_eq "$(labels)" "$CLAIM_LABEL fleet:needs-fix" "a failed read keeps the tier"
assert_contains "$out" "the live head and labels could not be read" "the output names the failed read"

arm fleet:needs-fix
claim >/dev/null; push; clear_default >/dev/null
assert_eq "$(labels)" "$CLAIM_LABEL" "an answered tier comes off"

arm fleet:needs-fix
clear_default >/dev/null
assert_eq "$(labels)" "" "with no claim on record the default set clears"

summarize "verdict tier across an amend claim"
