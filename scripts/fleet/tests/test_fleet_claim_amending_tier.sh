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
# label set, not on the calls that led there. The interleavings are forced
# through the stub: a call named by STUB_GATE marks its arrival and waits. A
# stall right before a claim record is published or removed has no gh call to
# gate, so `mv` and `rm` stubs park there under STUB_RECORD_GATE=<verb>.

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
# refuses --remove-label for a verdict tier; `relook` refuses every label read
# of a claim after its first.
# STUB_GATE: `head` parks a read that asks for headRefOid, `judge` one that
# follows an earlier such read, `claim` parks the removal of an amending label,
# `tier` that of a verdict tier, each until $STUB_DATA/open-<gate> exists.
# STUB_WARN: every call also writes a diagnostic to stderr.
# STUB_URL: the url a `pr view` reports.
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
    staged = "%s.%d" % (path(repo, number), os.getpid())
    with open(staged, "w") as fh:
        json.dump(pr, fh)
    os.replace(staged, path(repo, number))


def gate(name):
    if os.environ.get("STUB_GATE") != name:
        return
    open(os.path.join(data, "arrived-" + name), "w").close()
    for _ in range(3000):
        if os.path.exists(os.path.join(data, "open-" + name)):
            return
        time.sleep(0.01)
    print("gh stub: timed out at gate " + name, file=sys.stderr)
    sys.exit(65)


def names(pr):
    return [{"name": label} for label in pr["labels"]]


if os.environ.get("STUB_WARN"):
    print("gh stub: a new release is available", file=sys.stderr)
verb = argv[:2]
repo = opt("--repo", "jakildev/IrredenEngine")
if verb in (["pr", "view"], ["issue", "view"]):
    number, fields = argv[2], opt("--json", "")
    if fail == "head" and "headRefOid" in fields:
        sys.exit(1)
    if "headRefOid" in fields:
        gate("head")
        if os.path.exists(os.path.join(data, "looked")):
            gate("judge")
    if verb == ["issue", "view"]:
        viewed = os.path.join(data, "viewed-" + os.environ.get("FLEET_DISPATCH_ID", ""))
        if fail == "relook" and os.path.exists(viewed):
            sys.exit(1)
        open(viewed, "w").close()
    pr = load(repo, number)
    full = {"state": "OPEN", "body": "", "labels": names(pr), "headRefOid": pr["head"],
            "url": os.environ.get("STUB_URL", "https://github.com/%s/pull/%s" % (repo, number))}
    if "headRefOid" in fields:
        open(os.path.join(data, "looked"), "w").close()
    jq = opt("--jq")
    if jq is None:
        print(json.dumps({field: full[field] for field in fields.split(",")}))
    elif jq == ".labels[].name":
        print("\n".join(pr["labels"]))
    else:
        unmodelled()
elif verb in (["pr", "edit"], ["issue", "edit"]):
    if (opt("--remove-label") or "").startswith("fleet:amending-"):
        gate("claim")
    if opt("--remove-label") in TIERS:
        gate("tier")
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
cat > "$STUB_BIN/rm" <<'SH'
#!/usr/bin/env bash
verb="${0##*/}"
if [[ "${STUB_RECORD_GATE:-}" == "$verb" && "${!#}" == "$FLEET_AMEND_SNAPSHOTS_DIR"/*.json ]]; then
    : > "$STUB_DATA/arrived-record"
    for ((tick = 0; tick < 3000; tick++)); do
        [[ -e "$STUB_DATA/open-record" ]] && break
        sleep 0.01
    done
fi
exec "/bin/$verb" "$@"
SH
cp "$STUB_BIN/rm" "$STUB_BIN/mv"
chmod +x "$STUB_BIN/gh" "$STUB_BIN/rm" "$STUB_BIN/mv"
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
add_label() { pr_edit "$ENGINE_PR" "'$1' in pr['labels'] or pr['labels'].append('$1')"; }
claim() {  # [<dispatch-id>]   the first claim of a case; a refusal voids the case
    FLEET_DISPATCH_ID="${1:-D1}" "$FLEET_CLAIM" amending-claim "$PR" "$AGENT" >/dev/null 2>&1 \
        || bad "setup: amending-claim was refused"
}
# A claim this agent already holds. Unchecked: with the tier gone, the live
# tier gate refuses it.
reacquire() { FLEET_DISPATCH_ID="$1" "$FLEET_CLAIM" amending-claim "$PR" "$AGENT" >/dev/null 2>&1 || true; }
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
baseline() {  # the record's dispatch id, head and labels
    python3 -c 'import json, sys
d = json.load(open(sys.argv[1]))
print(d.get("dispatch_id"), d.get("head"), " ".join(sorted(d.get("labels", []))))' "$SNAP" 2>&1 | tr -d '\r'
}
expire_lock() {
    python3 -c 'import os, sys, time; os.utime(sys.argv[1], (time.time() - 3600,) * 2)' \
        "$FLEET_AMEND_SNAPSHOTS_DIR/$PR.lock" 2>/dev/null
}
await() {  # <file> [<ticks of 10 ms>]
    local tick
    for ((tick = 0; tick < ${2:-3000}; tick++)); do
        [[ -e "$1" ]] && return 0
        sleep 0.01
    done
    return 1
}
# A re-acquire by dispatch D3 that arrives while this agent's release is parked
# at <gate>, under STUB_FAIL=<fail>; <agent> makes it another pane's first
# claim. Sets reacquire_rc.
reacquire_during_release() {  # <gate> [<fail>] [<agent>]
    STUB_GATE="$1" "$FLEET_CLAIM" amending-release "$PR" "$AGENT" >/dev/null 2>&1 &
    local release_pid=$!
    await "$STUB_DATA/arrived-$1" || bad "setup: the release never reached gate $1"
    ( rc=0
      STUB_FAIL="${2:-}" FLEET_DISPATCH_ID=D3 "$FLEET_CLAIM" amending-claim "$PR" "${3:-$AGENT}" \
          >/dev/null 2>&1 || rc=$?
      printf '%s\n' "$rc" > "$TMPROOT/reacquire.part"
      mv "$TMPROOT/reacquire.part" "$STUB_DATA/reacquire.rc" ) &
    local claim_pid=$!
    await "$STUB_DATA/viewed-D3" || bad "setup: the re-acquire never read the labels"
    # Long enough for a re-acquire that does not wait for the release to finish.
    await "$STUB_DATA/reacquire.rc" 200 || true
    : > "$STUB_DATA/open-$1"
    wait "$release_pid" "$claim_pid" || true
    reacquire_rc=$(cat "$STUB_DATA/reacquire.rc")
}
removal_order() { tr -d '\r' < "$STUB_DATA/removed.log" 2>/dev/null | tr '\n' ' '; }

echo "=== an unanswered pass keeps the tier ==="
arm fleet:needs-fix
claim; clear_default >/dev/null; release >/dev/null
assert_eq "$(labels)" "fleet:needs-fix" "release with no push"

arm fleet:needs-fix
claim; clear_default >/dev/null; sweep >/dev/null
assert_eq "$(labels)" "fleet:needs-fix" "sweep of a superseded owner"

arm fleet:needs-fix
claim; clear_default >/dev/null
printf 'D2\n' > "$FLEET_STATE_DIR/dispatch-current/$AGENT"
STUB_LABEL_AGE=7200 "$FLEET_CLAIM" reconcile --apply --repo jakildev/IrredenEngine >/dev/null 2>&1
assert_eq "$(labels)" "fleet:needs-fix" "reconcile R10 of a superseded owner"

# The pre-claim, the session's own re-acquire, then the dispatcher releasing
# from outside the paused session.
arm fleet:needs-fix
claim preclaim; reacquire D1; clear_default >/dev/null
env -u FLEET_DISPATCH_ID "$FLEET_CLAIM" amending-release "$PR" "$AGENT" >/dev/null 2>&1
assert_eq "$(labels)" "fleet:needs-fix" "release after a usage pause"

arm human:needs-fix
claim; clear_default >/dev/null; release >/dev/null
assert_eq "$(labels)" "human:needs-fix" "human:needs-fix"

arm human:blocker
claim; clear_default >/dev/null; release >/dev/null
assert_eq "$(labels)" "human:blocker" "human:blocker"

arm fleet:approved fleet:has-nits
claim; clear_default >/dev/null; release >/dev/null
assert_eq "$(labels)" "fleet:approved fleet:has-nits" "fleet:has-nits beside fleet:approved"

arm fleet:needs-fix fleet:changes-made
claim; clear_default >/dev/null; release >/dev/null
assert_eq "$(labels)" "fleet:changes-made fleet:needs-fix" \
    "a re-review label that was already on at the claim is no answer"

echo "=== unknown keeps the tier and says why ==="
arm fleet:needs-fix
claim; clear_default >/dev/null; push
out=$(STUB_FAIL=head release)
assert_eq "$(labels)" "fleet:needs-fix" "the head read fails at release"
assert_contains "$out" "the live head and labels could not be read" "the release names the failed read"

arm fleet:needs-fix
STUB_FAIL=head claim; clear_default >/dev/null; push
out=$(release)
assert_eq "$(labels)" "fleet:needs-fix" "the head read failed at the claim"
assert_contains "$out" "no head and labels to compare" "the release names the incomplete record"

arm fleet:needs-fix
claim; rm -f "$SNAP"; push
out=$(release)
assert_eq "$(labels)" "fleet:needs-fix" "no claim record"
assert_contains "$out" "no record of the claim" "the release names the missing record"

arm fleet:needs-fix
claim; push
pr_edit "$ENGINE_PR" "pr['labels'].remove('$CLAIM_LABEL')"
out=$(release)
assert_eq "$(labels)" "fleet:needs-fix" "a claim that lost its label may have a newer verdict under it"
assert_contains "$out" "$CLAIM_LABEL is no longer on the PR" "the release names the lost label"

arm fleet:needs-fix
claim; push
out=$("$FLEET_CLAIM" amending-release "$PR" pool-9 2>&1)
assert_contains "$out" "the claim record belongs to $CLAIM_LABEL" "another agent's release names the owner"
assert_eq "$(labels)" "$CLAIM_LABEL fleet:needs-fix" "another agent's release touches no tier"
assert_eq "$(ls "$FLEET_AMEND_SNAPSHOTS_DIR")" "$PR.json" "another agent's release leaves the owner's record"
release >/dev/null
assert_eq "$(labels)" "" "the owner's own release still settles"

# Both fleet repositories use one record path per PR number.
arm fleet:needs-fix
claim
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
claim; push
out=$(STUB_FAIL=remove release)
assert_eq "$(labels)" "fleet:needs-fix" "a refused tier removal still releases the claim"
assert_contains "$out" "WARN could not remove 'fleet:needs-fix'" "the release names the refused removal"
assert_eq "$(ls -A "$FLEET_ORPHANS_DIR")" "" "a refused tier removal is not queued for replay"

echo "=== the release is one section under the amend lock ==="
arm fleet:needs-fix
claim; push
before=$(cat "$SNAP")
mkdir "$FLEET_AMEND_SNAPSHOTS_DIR/$PR.lock"
: > "$FLEET_AMEND_SNAPSHOTS_DIR/$PR.lock/owner-other"
out=$(FLEET_AMEND_LOCK_WAIT_SECS=0 release); rc=$?
assert_eq "$rc" 1 "a release that cannot take the lock fails"
assert_eq "$(labels)" "$CLAIM_LABEL fleet:needs-fix" "it leaves the claim label and the tier"
assert_eq "$(cat "$SNAP" 2>&1)" "$before" "it leaves the claim record"
assert_contains "$out" "amending-release refused on PR#$PR" "it says so"
rm -rf "$FLEET_AMEND_SNAPSHOTS_DIR/$PR.lock"
release >/dev/null
assert_eq "$(labels)" "" "the retry settles and releases"
assert_eq "$(ls -A "$FLEET_AMEND_SNAPSHOTS_DIR")" "" "the retry leaves no record, intent or lock"

arm fleet:needs-fix
claim; push
printf '{"pr":%s,"repo":"jakildev/IrredenEngine","label":"%s","pid":%s}\n' "$PR" "$CLAIM_LABEL" "$$" \
    > "$FLEET_AMEND_SNAPSHOTS_DIR/$PR.sweep-other"
release >/dev/null; rc=$?
assert_eq "$rc" 1 "a release fails while a stalled holder's removal is in flight"
assert_eq "$(labels)" "$CLAIM_LABEL fleet:needs-fix" "that release touches no label"

arm fleet:needs-fix
claim; reacquire_during_release claim
assert_eq "$reacquire_rc" 0 "a re-acquire during an unanswered release succeeds"
assert_eq "$(labels)" "$CLAIM_LABEL fleet:needs-fix" "that re-acquire holds the claim label once both are done"
assert_eq "$(baseline)" "D3 h0 $CLAIM_LABEL fleet:needs-fix" "that re-acquire has its own record"

arm fleet:needs-fix
claim; push; reacquire_during_release tier
assert_eq "$reacquire_rc" 1 "a re-acquire during an answered release finds no tier and is refused"
assert_eq "$(labels)" "" "that re-acquire leaves no claim label"

arm fleet:needs-fix
claim; push; reacquire_during_release tier "" pool-9
assert_eq "$reacquire_rc" 1 "another pane's claim during an answered release is refused too"
assert_eq "$(labels)" "" "that claim leaves no label"

arm fleet:needs-fix
claim; push; reacquire_during_release tier relook
assert_eq "$reacquire_rc" 1 "a re-acquire that cannot read the labels after an answered release is refused"
assert_eq "$(labels)" "" "it posts no claim label onto the cleared PR"

arm fleet:needs-fix
claim; before=$(cat "$SNAP")
STUB_FAIL=relook reacquire D3
assert_eq "$(cat "$SNAP" 2>&1)" "$before" "an incumbent that cannot read the labels under the lock stamps nothing"
assert_eq "$(labels)" "$CLAIM_LABEL fleet:needs-fix" "it leaves the claim and the tier as they were"

# D3, of the same pane, steals the expired lock while <command> is parked right
# before its last write to the claim record. Sets successor_rc.
steal_before_record_write() {  # <mv|rm> <command>...
    local verb="$1"; shift
    STUB_RECORD_GATE="$verb" "$@" >/dev/null 2>&1 &
    local stalled_pid=$!
    await "$STUB_DATA/arrived-record" || bad "setup: the holder never reached its record $verb"
    expire_lock
    successor_rc=0
    FLEET_DISPATCH_ID=D3 "$FLEET_CLAIM" amending-claim "$PR" "$AGENT" >"$TMPROOT/successor.out" 2>&1 \
        || successor_rc=$?
    : > "$STUB_DATA/open-record"
    wait "$stalled_pid" || true
    assert_contains "$(cat "$TMPROOT/successor.out")" "stealing amend lock" "setup: the successor took the expired lock"
}

arm fleet:needs-fix
claim; steal_before_record_write rm "$FLEET_CLAIM" amending-release "$PR" "$AGENT"
assert_eq "$successor_rc" 1 "a successor is refused until the release has removed its record"
assert_eq "$(labels)" "fleet:needs-fix" "it leaves no claim label"
claim D4
assert_eq "$(baseline)" "D4 h0 $CLAIM_LABEL fleet:needs-fix" "the next claim succeeds and keeps its record"
assert_eq "$(ls -A "$FLEET_AMEND_SNAPSHOTS_DIR")" "$PR.json" "neither run leaves a lock or an intent"

arm fleet:needs-fix
claim; steal_before_record_write mv env FLEET_DISPATCH_ID=D2 "$FLEET_CLAIM" amending-claim "$PR" "$AGENT"
assert_eq "$successor_rc" 1 "a successor is refused until a stalled claim has published its record"

arm fleet:needs-fix
steal_before_record_write mv env FLEET_DISPATCH_ID=D2 "$FLEET_CLAIM" amending-claim "$PR" "$AGENT"
assert_eq "$(labels)" "fleet:needs-fix" "a first claim that lost its lock there takes its own label off"
assert_eq "$(ls -A "$FLEET_AMEND_SNAPSHOTS_DIR")" "" "and its own record"

echo "=== a claim whose lock is stolen during the baseline read publishes nothing ==="
arm fleet:needs-fix
( rc=0
  STUB_GATE=head FLEET_DISPATCH_ID=D1 "$FLEET_CLAIM" amending-claim "$PR" "$AGENT" >"$TMPROOT/loser.out" 2>&1 || rc=$?
  printf '%s\n' "$rc" > "$TMPROOT/loser.rc" ) &
loser_pid=$!
await "$STUB_DATA/arrived-head" || bad "setup: the first claim never read its baseline"
expire_lock
claim D2
successor=$(cat "$SNAP" 2>&1)
: > "$STUB_DATA/open-head"
wait "$loser_pid"
assert_eq "$(cat "$TMPROOT/loser.rc")" 1 "the claim that lost its lock fails"
assert_eq "$(baseline)" "D2 h0 $CLAIM_LABEL fleet:needs-fix" "the successor's record stands"
assert_eq "$(cat "$SNAP" 2>&1)" "$successor" "the successor's record is untouched"
assert_eq "$(labels)" "$CLAIM_LABEL fleet:needs-fix" "the successor keeps its claim label"
assert_eq "$(ls -A "$FLEET_AMEND_SNAPSHOTS_DIR")" "$PR.json" "the losing claim leaves no staged record"

echo "=== a named clear is a disposition ==="
arm fleet:needs-fix
claim
"$CLEAR" "$PR" --repo jakildev/IrredenEngine --labels fleet:needs-fix >/dev/null 2>&1
release >/dev/null
assert_eq "$(labels)" "" "no push, tier cleared with --labels"

echo "=== a tier added during the pass is a new verdict ==="
arm fleet:needs-fix
claim; clear_default >/dev/null; push; add_label human:needs-fix
release >/dev/null
assert_eq "$(labels)" "human:needs-fix" "only the tier the claim recorded comes off"

echo "=== an answered pass leaves no tier ==="
arm fleet:needs-fix
claim; clear_default >/dev/null; push; add_label fleet:changes-made
release >/dev/null
assert_eq "$(labels)" "fleet:changes-made" "pushed and handed back"
order=$(removal_order)
assert_eq "$order" "fleet:needs-fix $CLAIM_LABEL " "the tier comes off before the claim label"

arm fleet:needs-fix
claim; clear_default >/dev/null; push; sweep >/dev/null
assert_eq "$(labels)" "" "pushed, then swept"

arm fleet:needs-fix
claim; clear_default >/dev/null; push; reacquire D3
assert_eq "$(baseline)" "D3 h0 $CLAIM_LABEL fleet:needs-fix" "a re-acquire takes the record and keeps the first baseline"
release >/dev/null
assert_eq "$(labels)" "" "pushed, re-acquired, then released"

arm fleet:needs-fix
claim; clear_default >/dev/null; add_label fleet:changes-made
release >/dev/null
assert_eq "$(labels)" "fleet:changes-made" "no push, handed back with fleet:changes-made"

arm human:needs-fix human:blocker fleet:needs-fix
claim; clear_default >/dev/null; push; add_label fleet:changes-made
release >/dev/null
assert_eq "$(labels)" "fleet:changes-made" "every tier the claim recorded comes off"

echo "=== a new claim takes a new baseline ==="
arm fleet:needs-fix
claim; push; release >/dev/null
add_label fleet:needs-fix
claim D4; clear_default >/dev/null; release >/dev/null
assert_eq "$(labels)" "fleet:needs-fix" "a push of the previous claim does not answer the next verdict"

echo "=== fleet-pr-clear-feedback-labels, default set ==="
arm fleet:needs-fix fleet:design-unblocked
claim
out=$(clear_default); rc=$?
assert_eq "$rc" 0 "keeping a tier exits 0"
assert_eq "$(labels)" "$CLAIM_LABEL fleet:needs-fix" "fleet:design-unblocked still comes off"
assert_contains "$out" "kept 1 label(s) on PR #$PR: fleet:needs-fix (no push and no re-review request" \
    "the output names the kept tier and the reason"

arm fleet:needs-fix
claim
out=$(STUB_FAIL=head clear_default)
assert_eq "$(labels)" "$CLAIM_LABEL fleet:needs-fix" "a failed read keeps the tier"
assert_contains "$out" "the live head and labels could not be read" "the output names the failed read"

arm fleet:needs-fix
claim; push; clear_default >/dev/null
assert_eq "$(labels)" "$CLAIM_LABEL" "an answered tier comes off"

arm fleet:needs-fix
claim; push; add_label human:needs-fix
out=$(clear_default)
assert_eq "$(labels)" "$CLAIM_LABEL human:needs-fix" "an answered pass clears only the tier the claim recorded"
assert_contains "$out" "human:needs-fix (not on the PR when the claim began)" "the output names the newer tier"

arm fleet:needs-fix
claim; rm -f "$SNAP"
out=$(clear_default)
assert_eq "$(labels)" "$CLAIM_LABEL fleet:needs-fix" "a live claim with no record here keeps the tier"
assert_contains "$out" "$CLAIM_LABEL is on the PR and this host has no record" "the output names the claim"

arm fleet:needs-fix
claim
pr_edit "$GAME_PR" "pr['labels'] = ['fleet:needs-fix', '$CLAIM_LABEL']"
"$CLEAR" "$PR" --repo jakildev/irreden >/dev/null 2>&1
assert_eq "$(labels "$GAME_PR")" "$CLAIM_LABEL fleet:needs-fix" \
    "a live claim whose record is for the other repository keeps the tier"

arm fleet:needs-fix
claim; push
pr_edit "$ENGINE_PR" "pr['labels'][pr['labels'].index('$CLAIM_LABEL')] = 'fleet:amending-linux-pool-7'"
clear_default >/dev/null
assert_eq "$(labels)" "fleet:amending-linux-pool-7 fleet:needs-fix" "another claim's live label keeps the tier"

arm fleet:needs-fix
clear_default >/dev/null
assert_eq "$(labels)" "" "with no claim anywhere the default set clears"

arm fleet:needs-fix
( unset GH_REPO; "$CLEAR" "$PR" ) >/dev/null 2>&1
assert_eq "$(labels)" "" "without --repo it clears where gh points"

arm fleet:needs-fix
STUB_URL="https://github.com/someone/else/pull/$PR" "$CLEAR" "$PR" --repo someone/else >/dev/null 2>&1
assert_eq "$(labels)" "fleet:needs-fix" "setup: a pull request elsewhere is not this one"
pr_edit "$STUB_DATA/someone_else_$PR.json" 'pr["labels"] = ["fleet:needs-fix"]'
"$CLEAR" "$PR" --repo someone/else >/dev/null 2>&1
assert_eq "$(labels "$STUB_DATA/someone_else_$PR.json")" "" "outside the fleet repositories no claim is asked"

arm fleet:needs-fix
claim
out=$(STUB_URL="no address" clear_default)
assert_eq "$(labels)" "$CLAIM_LABEL fleet:needs-fix" "an unreadable repository keeps the tier"
assert_contains "$out" "kept 1 label(s)" "the output says so"

arm fleet:approved fleet:has-nits
claim
out=$(STUB_WARN=1 clear_default)
assert_eq "$(labels)" "$CLAIM_LABEL fleet:approved fleet:has-nits" "a successful read with a warning keeps an unanswered tier"
assert_contains "$out" "no push and no re-review request" "the warning is not taken for an answer"

arm fleet:needs-fix
claim; push
STUB_WARN=1 clear_default >/dev/null
assert_eq "$(labels)" "$CLAIM_LABEL" "a warning does not keep an answered tier"

echo "=== the default clear is one section under the amend lock ==="
# Start the default clear with <gate> armed and wait until it is parked there.
park_clear() {  # <gate>
    rm -f "$STUB_DATA/looked"
    STUB_GATE="$1" "$CLEAR" "$PR" --repo jakildev/IrredenEngine >"$TMPROOT/clear.out" 2>&1 &
    clear_pid=$!
    await "$STUB_DATA/arrived-$1" || bad "setup: the clear never reached gate $1"
}
resume_clear() {  # <gate>
    : > "$STUB_DATA/open-$1"
    wait "$clear_pid" || true
}

arm fleet:needs-fix
claim; park_clear head; release >/dev/null; resume_clear head
assert_eq "$(labels)" "fleet:needs-fix" "a claim released without a push during the clear keeps its tier"
assert_contains "$(cat "$TMPROOT/clear.out")" "the claim or the labels changed" "the output says why"

# The claim's label is gone already, so only its record shows that it was there.
arm fleet:needs-fix
claim; pr_edit "$ENGINE_PR" "pr['labels'].remove('$CLAIM_LABEL')"
park_clear head; release >/dev/null; resume_clear head
assert_eq "$(labels)" "fleet:needs-fix" "so does a claim that had only its record left"

arm fleet:needs-fix
claim; push; park_clear head; release >/dev/null
add_label fleet:needs-fix; claim D4
pr_edit "$ENGINE_PR" 'pr["head"] = "h2"'; resume_clear head
assert_eq "$(labels)" "$CLAIM_LABEL fleet:needs-fix" "a clear left over from an earlier claim leaves the next claim's tier"

arm fleet:needs-fix
claim; push; park_clear tier
FLEET_AMEND_LOCK_WAIT_SECS=0 release >/dev/null; rc=$?
assert_eq "$rc" 1 "a release waits for a clear that is removing a tier"
expire_lock
release >/dev/null; rc=$?
assert_eq "$rc" 1 "a release that steals the clear's expired lock is refused"
rc=0; FLEET_DISPATCH_ID=D4 "$FLEET_CLAIM" amending-claim "$PR" "$AGENT" >/dev/null 2>&1 || rc=$?
assert_eq "$rc" 1 "so is the next claim"
resume_clear tier
release >/dev/null
assert_eq "$(labels)" "" "the clear and the release both finish"
assert_eq "$(ls -A "$FLEET_AMEND_SNAPSHOTS_DIR")" "" "neither leaves a record, intent or lock"

arm fleet:needs-fix
claim; push; park_clear judge
rm -rf "$FLEET_AMEND_SNAPSHOTS_DIR/$PR.lock"; resume_clear judge
assert_eq "$(labels)" "$CLAIM_LABEL fleet:needs-fix" "a clear that lost its lock removes nothing"
assert_contains "$(cat "$TMPROOT/clear.out")" "the amend lock was stolen" "it says so"

# Another host's claim leaves no record here; its label is all there is to see.
arm fleet:needs-fix fleet:amending-linux-pool-7
mkdir "$FLEET_AMEND_SNAPSHOTS_DIR/$PR.lock"
"$CLEAR" "$PR" --repo jakildev/IrredenEngine >"$TMPROOT/clear.out" 2>&1 &
clear_pid=$!
await "$STUB_DATA/looked" || bad "setup: the clear never looked at the PR"
pr_edit "$ENGINE_PR" "pr['labels'].remove('fleet:amending-linux-pool-7')"
rm -rf "$FLEET_AMEND_SNAPSHOTS_DIR/$PR.lock"
wait "$clear_pid" || true
assert_eq "$(labels)" "fleet:needs-fix" "another host's claim that ends during the clear keeps its tier"

arm fleet:needs-fix
claim; push
mkdir "$FLEET_AMEND_SNAPSHOTS_DIR/$PR.lock"
out=$(FLEET_AMEND_LOCK_WAIT_SECS=0 clear_default); rc=$?
rm -rf "$FLEET_AMEND_SNAPSHOTS_DIR/$PR.lock"
assert_eq "$rc $(labels)" "0 $CLAIM_LABEL fleet:needs-fix" "a clear that cannot take the lock removes nothing"
assert_contains "$out" "holds the amend lock" "it names the lock"

summarize "verdict tier across an amend claim"
