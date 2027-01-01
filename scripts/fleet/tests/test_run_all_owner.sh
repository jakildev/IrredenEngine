#!/usr/bin/env bash
# Tests for run_all.sh: the `owner` anchor, which ties a suite's processes to it inside a macOS sandbox.
#
# Hermetic: every case runs a copy of run_all.sh beside SYNTHETIC fixture
# suites in a temp dir, as test_run_all.sh does. Every run refuses the mark, so
# the cases run on a Mac outside a sandbox too.
set -uo pipefail

SCRIPT_DIR=$(cd "$(dirname "$0")" && pwd)
source "$SCRIPT_DIR/lib_preflight.sh"
# shellcheck source=scripts/fleet/tests/lib_run_all.sh
source "$SCRIPT_DIR/lib_run_all.sh"
# shellcheck source=scripts/fleet/tests/lib_run_all_processes.sh
source "$SCRIPT_DIR/lib_run_all_processes.sh"
# shellcheck source=scripts/fleet/tests/lib_run_all_leftovers.sh
source "$SCRIPT_DIR/lib_run_all_leftovers.sh"

if [[ "$(uname -s)" != Darwin ]]; then
    echo "T49: not run: only macOS has this anchor"
    ok "the anchor is for another host"
    summarize "run_all.sh owner anchor tests"
    exit
fi

mkdir "$TMPROOT/no-mark"
printf '#!/bin/sh\nexit 1\n' > "$TMPROOT/no-mark/sandbox-exec"
chmod +x "$TMPROOT/no-mark/sandbox-exec"
export PATH="$TMPROOT/no-mark:$PATH"
NO_ANCHOR="no process anchor on this host"
INCOMPLETE="cleanup incomplete: processes this suite started may still run"
NO_TABLE="stopped without a full process table"

# Puts a helper in sandbox $1 that is the real one with the fault $ANCHOR_FAULT.
# The faults leave the runner's own look for an anchor alone, but for `incapable`.
write_fault_tool() {
    mv "$1/suite_anchor.py" "$1/real_anchor.py"
    cat > "$1/suite_anchor.py" <<'EOF'
import os, sys, time
import real_anchor as real
fault, verb, arguments = os.environ.get("ANCHOR_FAULT", ""), sys.argv[1], sys.argv[2:]
of_suite = any("/owned/" in argument for argument in arguments)
bystander, ghost = int(os.environ.get("BYSTANDER", "0")), 4999999
responsible_for = real.responsible_for

def fail(*_, **__):
    raise OSError("injected")

def no_library():
    raise AttributeError("injected")

def answer(special, value):
    def lookup(libc, pid):
        return value() if pid == special else responsible_for(libc, pid)
    real.responsible_for = lookup

if fault == "incapable" and verb in ("own", "owner"):
    real.system_library = no_library
elif verb == "own" and of_suite:
    if fault == "no-spawn":
        real.system_library = no_library
elif verb == "owner" and of_suite:
    me = os.getpid()
    if fault == "not-own":
        answer(me, lambda: 1)
    elif fault == "claimed":
        answer(bystander, lambda: me)
    elif fault == "unreadable":
        answer(bystander, fail)
    elif fault == "short-list":
        real.all_pids = lambda libc: [bystander]
    elif fault == "no-identity":
        real.identity_of = lambda libc, pid: None
    elif fault == "unpublished":
        real.publish = fail
    elif fault == "no-leader":
        os.posix_spawnp = fail
    elif fault == "slow":
        open(os.environ["TREE_DIR"] + "/ready", "w").close()
        time.sleep(60)
elif verb == "owned" and of_suite:
    if fault in ("fails-twice", "always-fails"):
        with open(os.environ["TREE_DIR"] + "/failures", "a+") as log:
            log.seek(0)
            if fault == "always-fails" or len(log.read()) < 2:
                log.write("x")
                sys.exit(1)
    elif fault == "stale-record":
        real.identity_of = lambda libc, pid: f"{pid}/0.000000"
    elif fault in ("unkillable", "ends-midway"):
        root = int(open(arguments[0]).read().partition("/")[0])
        # Process 1 is in every table, and is looked up after the owner.
        answer(*(ghost, lambda: root) if fault == "unkillable" else (1, lambda: os.kill(root, 9)))
elif verb == "table" and fault == "unkillable":
    print(ghost, 1, ghost, "S 00:01 Mon Jan  1 00:00:00 2024 will-not-end")
sys.exit(real.main(sys.argv[1:]))
EOF
}

# What still runs of sandbox $1's runners: a shell of one has the path of the
# runner or of its helper in its arguments, and the helper has its own.
helpers_of() {
    python3 -B "$SCRIPT_DIR/suite_anchor.py" table \
        | SANDBOX="$1" awk 'index($0, ENVIRON["SANDBOX"] "/run_all.sh") || index($0, ENVIRON["SANDBOX"] "/suite_anchor.py")'
}
# Runs sandbox $d with fault $1 and the runner arguments after it. Sets out, rc,
# lines, and left: what the suites started and had running when the run ended.
run_with() {
    local fault="$1" role pid
    shift
    out=$(TMPDIR="$TREE_DIR/tmp" ANCHOR_FAULT="$fault" BYSTANDER="$bystander" bash "$d/run_all.sh" "$@" 2>&1); rc=$?
    lines=$(result_lines "$out")
    left=$(tree_running)
}
started() { grep -cE '^[a-z]+ [0-9]' "$TREE_DIR/pids"; }

d=$(new_repo_sandbox owner)
write_fault_tool "$d"
write_leftover_suite "$d/test_leaves.sh" 0
mkdir "$d/fixture"
cp "$tree_repo/fixture/tree-late" "$d/fixture/"
commit_sandbox "$d"

echo "T49: a suite whose owner cannot be told from another process does not start"
faults=0
for fault in no-spawn not-own claimed unreadable short-list no-identity unpublished no-leader; do
    faults=$((faults + 1))
    tree_env "$d" "admission-$fault"
    start_bystander
    run_with "$fault" --timeout 60
    assert_eq "$rc:$lines" "1:FAIL  test_leaves.sh (exit 1)" "T49 $fault: the suite fails"
    assert_contains "$out" "      | the suite was not started: it has no process anchor: " "T49 $fault: the result block says why"
    assert_absent "$out" "$INCOMPLETE" "T49 $fault: ... and does not speak of processes left"
    assert_eq "$(started)" "0" "T49 $fault: the suite did not run"
    assert_absent "$out" "$NO_ANCHOR" "T49 $fault: the run does not fall back to no anchor"
    assert_eq "$(helpers_of "$d")" "" "T49 $fault: no helper is left"
    end_bystander "T49 $fault:"
done
assert_eq "$faults" "8" "T49 control: every fault ran"
tree_env "$d" incapable
start_bystander
run_with incapable --timeout 60
tree_survivors >/dev/null
assert_contains "${out%%RUN *}" "$NO_ANCHOR" "T49 a host that cannot give an owner has no anchor, and the run says so"
assert_eq "$rc:$lines:$(started)" "0:PASS  test_leaves.sh:2" "T49 ... and runs the suite"
end_bystander "T49 incapable:"
# Every program of this run is part of macOS, and those do pass the link on, so
# only the look at the owner itself refuses it.
mkdir "$TMPROOT/macos-python"
printf '#!/bin/sh\nexec /usr/bin/python3 "$@"\n' > "$TMPROOT/macos-python/python3"
chmod +x "$TMPROOT/macos-python/python3"
tree_env "$d" macos-python
out=$(PATH="$TMPROOT/no-mark:$TMPROOT/macos-python:/usr/bin:/bin" /bin/bash "$d/run_all.sh" --timeout 60 2>&1); rc=$?
tree_survivors >/dev/null
assert_contains "${out%%RUN *}" "$NO_ANCHOR" "T49 the Python that macOS ships is no owner: programs of others would leave it"
assert_eq "$rc:$(result_lines "$out")" "0:PASS  test_leaves.sh" "T49 ... and the suite runs"

echo "T50: a suite passes only once its owner's processes could be told and were gone"
# $1 = fault, $2 = the result, $3 = a line of the result block, or none. Extra
# arguments go to the runner.
reading_case() {
    local fault="$1" want="$2" note="$3"
    shift 3
    tree_env "$d" "reading-${fault:-none}-$#"
    start_bystander
    run_with "$fault" --timeout 60 "$@"
    tree_survivors >/dev/null
    assert_eq "$rc:$lines" "$want" "T50 ${fault:-no fault} $*: the result"
    assert_absent "$out" "$NO_ANCHOR" "T50 ${fault:-no fault} $*: control: there is an anchor"
    assert_eq "$(started)" "2" "T50 ${fault:-no fault} $*: control: the suite left a job and a detached process"
    if [[ -n "$note" ]]; then
        assert_contains "$out" "$INCOMPLETE" "T50 $fault $*: the result block says what may be left"
        assert_contains "$out" "$note" "T50 $fault $*: ... and why"
    else
        assert_eq "$left" "" "T50 ${fault:-no fault} $*: both were gone when the run ended"
    fi
    assert_eq "$(helpers_of "$d")" "" "T50 ${fault:-no fault} $*: no helper is left"
    end_bystander "T50 ${fault:-no fault} $*:"
}
passes="0:PASS  test_leaves.sh" incomplete="1:FAIL  test_leaves.sh (cleanup incomplete)"
reading_case "" "$passes" ""
reading_case "" "$passes" "" --jobs 2
reading_case fails-twice "$passes" ""
assert_eq "$(cat "$TREE_DIR/failures")" "xx" "T50 control: two readings failed"
reading_case always-fails "$incomplete" "the process table could not be read"
reading_case stale-record "$incomplete" "the process table could not be read"
reading_case ends-midway "$incomplete" "the process table could not be read"
# The helper's table, which the fault adds a process to, is read where ps fails.
no_ps="$TMPROOT/no-ps"
mkdir "$no_ps"
printf '#!/bin/sh\nexit 1\n' > "$no_ps/ps"
chmod +x "$no_ps/ps"
PATH="$no_ps:$PATH" reading_case unkillable "$incomplete" "will-not-end"

echo "T51: a suite whose owner was killed is ended and reported"
lost=$(new_repo_sandbox lost-owner)
write_fault_tool "$lost"
cat > "$lost/test_lost.sh" <<'EOF'
#!/usr/bin/env bash
echo "suite $$" >> "$TREE_DIR/pids"
sleep 60 &
echo "job $!" >> "$TREE_DIR/pids"
end_owner() {
    IFS=/ read -r owner _ < "$(echo "$TMPDIR"/run-all.*/owned/test_lost.sh/owner)"
    kill -KILL "$owner" && echo "killed" > "$TREE_DIR/owner"
}
case "$LOSE_OWNER" in
    now) end_owner ;;
    on-stop) trap end_owner TERM; : > "$TREE_DIR/ready" ;;
esac
while :; do sleep 0.2; done
EOF
fixture_pass "$lost" next
mkdir "$lost/fixture"
cp "$tree_repo/fixture/tree-late" "$lost/fixture/"
printf 'test_next.sh goes after the other\n' > "$lost/serial_suites.txt"
commit_sandbox "$lost"
d="$lost"
export LOSE_OWNER=now
for arm in timed untimed jobs; do
    case "$arm" in
        timed)   run_args=(--timeout 600) ;;
        untimed) run_args=(--timeout 0) ;;
        jobs)    run_args=(--jobs 2 --timeout 600) ;;
    esac
    tree_env "$d" "lost-$arm"
    start_bystander
    run_with "" "${run_args[@]}"
    tree_survivors >/dev/null
    assert_eq "$(cat "$TREE_DIR/owner" 2>/dev/null)" "killed" "T51 $arm: control: the suite ended its owner"
    assert_eq "$rc:$lines" $'1:FAIL  test_lost.sh (exit 137)\nPASS  test_next.sh' \
        "T51 $arm: the suite fails, and the next one runs"
    assert_contains "$out" "$INCOMPLETE" "T51 $arm: the result block says that processes may still run"
    assert_eq "$left" "" "T51 $arm: the suite's group is gone"
    assert_eq "$(helpers_of "$d")" "" "T51 $arm: no helper is left"
    end_bystander "T51 $arm:"
done

# Starts sandbox $d's runner with fault $1 and the arguments after it, sends it
# TERM once the fixture is up, and sets rc and out.
stop_with() {
    local fault="$1" runner_pid i
    shift
    TMPDIR="$TREE_DIR/tmp" ANCHOR_FAULT="$fault" BYSTANDER="$bystander" bash "$d/run_all.sh" "$@" \
        > "$TREE_DIR/runner.out" 2>&1 &
    runner_pid=$!
    for (( i = 0; i < 600; i++ )); do [[ ! -e "$TREE_DIR/ready" ]] || break; sleep 0.1; done
    kill -TERM "$runner_pid"
    wait "$runner_pid" 2>/dev/null; rc=$?
    out=$(cat "$TREE_DIR/runner.out")
}
echo "T52: a stop leaves nothing, whether the owner is not ready yet or is killed meanwhile"
export LOSE_OWNER=on-stop
for arm in serial jobs; do
    run_args=(--timeout 600)
    [[ "$arm" == serial ]] || run_args+=(--jobs 2)
    tree_env "$d" "stop-lost-$arm"
    start_bystander
    stop_with "" "${run_args[@]}"
    assert_eq "$rc:$(cat "$TREE_DIR/owner" 2>/dev/null)" "143:killed" "T52 $arm: the owner was killed during the stop"
    # The stop says so, or the worker that lost the suite does before it ends.
    if [[ "$out" == *"$NO_TABLE"* || ( "$arm" == jobs && "$out" == *"$INCOMPLETE"* ) ]]; then
        ok "T52 $arm: the run says what it could not check"
    else
        bad "T52 $arm: the run says what it could not check ($out)"
    fi
    assert_eq "$(tree_survivors)" "" "T52 $arm: the suite is gone"
    assert_eq "$(helpers_of "$d")" "" "T52 $arm: no helper is left"
    end_bystander "T52 $arm:"

    tree_env "$d" "stop-slow-$arm"
    start_bystander
    stop_with slow "${run_args[@]}"
    assert_eq "$rc:$(started)" "143:0" "T52 $arm: a stop before the owner is ready starts no suite"
    assert_absent "$out" "$NO_TABLE" "T52 $arm: ... and shows that nothing was left"
    assert_eq "$(helpers_of "$d")" "" "T52 $arm: ... and no helper is"
    end_bystander "T52 $arm, no owner yet:"
done

echo "T53: a suite that ends leaves the processes of the suite beside it alone"
d=$(new_repo_sandbox beside)
# The first suite leaves its processes once the second one's detached process
# runs. The second waits until they are gone, and then looks for its own.
write_leftover_suite "$d/test_a.sh" 0
sed -i.bak '2s|^|until [[ -e "$TREE_DIR/beside" ]]; do sleep 0.05; done\n|' "$d/test_a.sh"
cat > "$d/test_b.sh" <<EOF
#!/usr/bin/env bash
own=\$(python3 -B "$SCRIPT_DIR/suite_anchor.py" stray)
echo "beside \$own" > "\$TREE_DIR/beside"
gone() {
    [[ "\$(grep -cE '^(job|detached) ' "\$TREE_DIR/pids")" -eq 2 ]] || return 1
    while read -r role pid; do ! kill -0 "\$pid" 2>/dev/null || return 1; done < "\$TREE_DIR/pids"
}
for (( i = 0; i < 400; i++ )); do ! gone || break; sleep 0.05; done
gone && kill -0 "\$own"
EOF
rm "$d/test_a.sh.bak"
mkdir "$d/fixture"
cp "$tree_repo/fixture/tree-late" "$d/fixture/"
commit_sandbox "$d"
tree_env "$d" beside
start_bystander
run_with "" --jobs 2 --timeout 60
cat "$TREE_DIR/beside" >> "$TREE_DIR/pids"
assert_eq "$rc:$lines" $'0:PASS  test_a.sh\nPASS  test_b.sh' "T53 the second suite still had its process"
assert_eq "$(tree_survivors)" "" "T53 every process of both is gone after the run"
assert_eq "$(helpers_of "$d")" "" "T53 no helper is left"
end_bystander "T53"

echo "T54: a process started as its own responsible process is the suite's only by its other links"
d=$(new_repo_sandbox nested)
cat > "$d/test_nested.sh" <<EOF
#!/usr/bin/env bash
mkdir "\$TREE_DIR/nested"
if [[ "\$NESTED" == held ]]; then
    python3 -B "$SCRIPT_DIR/suite_anchor.py" own "\$TREE_DIR/nested" sleep 60 &
    echo "held \$!" >> "\$TREE_DIR/pids"
    until [[ -e "\$TREE_DIR/nested/owner" ]]; do sleep 0.05; done
    wait
else
    stray=\$(python3 -B "$SCRIPT_DIR/suite_anchor.py" own "\$TREE_DIR/nested" python3 -B "$SCRIPT_DIR/suite_anchor.py" stray)
    echo "stray \$stray" >> "\$TREE_DIR/pids"
fi
EOF
mkdir "$d/fixture"
cp "$tree_repo/fixture/tree-late" "$d/fixture/"
commit_sandbox "$d"
tree_env "$d" nested-held
start_bystander
NESTED=held run_with "" --timeout 4
assert_eq "$(started):$left" "1:" "T54 one whose parent still runs is ended with the suite"
assert_absent "$out" "$INCOMPLETE" "T54 ... and the cleanup was shown"
tree_survivors >/dev/null
end_bystander "T54 held:"
tree_env "$d" nested-stray
start_bystander
NESTED=stray run_with "" --timeout 60
assert_eq "$rc:$lines" "0:PASS  test_nested.sh" "T54 one that lost its parent is not found: the suite passes"
assert_eq "$left" "stray $(tree_pid stray)" "T54 ... and it still runs"
tree_survivors >/dev/null
end_bystander "T54 stray:"

summarize "run_all.sh owner anchor tests"
