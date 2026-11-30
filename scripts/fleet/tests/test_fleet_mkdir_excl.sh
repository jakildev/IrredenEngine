#!/usr/bin/env bash
# Tests for fleet_mkdir_excl (fleet-common.sh), the exclusive-create primitive
# behind every fleet directory mutex, plus a ratchet over its production callers.
#
#   R1  N synchronized two-contender races on fresh paths, BATCH in flight at
#       once: every race has exactly one winner and leaves the directory.
#   R2  a pre-existing path: both contenders lose; the directory and a file
#       inside it survive.
#   R3  control arms. (a) The same harness against the external `mkdir`
#       utility, logged and never asserted: its double-win count is
#       host-dependent (above zero under uutils coreutils, zero under GNU/BSD).
#       (b) Harness sensitivity, asserted on every host: a check-then-create
#       primitive must double-win somewhere, or R1's zero proves nothing.
#   R4  argument contract: no path, two paths, or an empty path exits 2.
#   A1  ratchet: zero executable `mkdir` commands without -p in production
#       shell sources under scripts/fleet/ (tests/ excluded).
#   A2  adoption census: each lock-taking script makes its expected number of
#       fleet_mkdir_excl / fleet_pid_lock_acquire acquisitions (the pid lock
#       is tests/test_fleet_pid_lock.sh's subject).
#   A3  scanner fidelity: A1's scanner fires on a production script with one
#       acquisition reverted to `mkdir`, and stays quiet on -p / comment /
#       os.mkdir lines.
#   L1  fleet-queue-ingest with no fleet-common.sh beside it refuses to run
#       (exit 1, no lock, seen-hash dropped) rather than locking via `mkdir`.
#       fleet-gh-token's equivalent is Case 9 of test_fleet_gh_token.sh.
#
# Knobs: FLEET_MKDIR_EXCL_RACES (default 3000; 500 on native Windows, where
# process spawn would push 3000 past run_all.sh's per-suite timeout),
# FLEET_MKDIR_EXCL_BATCH (default 16), FLEET_MKDIR_EXCL_SETTLE (seconds each
# batch's contenders get to reach the barrier, default 0.05).

set -euo pipefail

SCRIPT_DIR=$(cd "$(dirname "$0")/.." && pwd)
source "$(dirname "$0")/lib_preflight.sh"
source "$(dirname "$0")/lib_assert.sh"
HELPER="$SCRIPT_DIR/fleet-common.sh"

if [[ ! -f "$HELPER" ]]; then
    echo "SKIP: helper not found at $HELPER" >&2
    exit 3
fi
# shellcheck source=/dev/null
source "$HELPER"

case "${FLEET_TEST_HOST:-$(uname -s 2>/dev/null)}" in
    windows|MINGW*|MSYS*|CYGWIN*|Windows*) default_races=500 ;;
    *)                                     default_races=3000 ;;
esac
RACES="${FLEET_MKDIR_EXCL_RACES:-$default_races}"
BATCH="${FLEET_MKDIR_EXCL_BATCH:-16}"
SETTLE="${FLEET_MKDIR_EXCL_SETTLE:-0.05}"

TMPROOT=$(mktemp -d "${TMPDIR:-/tmp}/mkdir-excl.XXXXXX")
trap 'exec 3>&- 2>/dev/null || true; rm -rf "$TMPROOT"' EXIT

echo "fleet_mkdir_excl tests"
# EVIDENCE: lines are the ones run_all.sh keeps in the CI log on a pass.
echo "EVIDENCE: mkdir on PATH: $(command -v mkdir || echo none)"
echo "EVIDENCE: mkdir version: $(mkdir --version 2>/dev/null | head -1 || echo 'no --version (BSD mkdir)')"

_ext_mkdir() { mkdir "$1"; }
_check_then_create() { [[ -e "$1" ]] && return 1; mkdir -p "$1"; }

# run_races <primitive> <label> <count> — two-contender races, BATCH at a time.
# Contenders block on one read of a FIFO held open read-write, and the
# parent's single write releases a whole batch together. A contender that
# reaches the read late still finds its byte, so no race can hang.
# Sets RACE_SINGLE / RACE_DOUBLE / RACE_NONE / RACE_LOST_DIR / RACE_SECS.
run_races() {
    local prim="$1" label="$2" total="$3"
    local done_n=0 b=0 start=$SECONDS
    RACE_SINGLE=0 RACE_DOUBLE=0 RACE_NONE=0 RACE_LOST_DIR=0
    while (( done_n < total )); do
        local n=$(( total - done_n < BATCH ? total - done_n : BATCH ))
        local dir="$TMPROOT/$label/b$b" go="$TMPROOT/$label/go$b"
        mkdir -p "$dir"
        mkfifo "$go"
        exec 3<>"$go"
        local pids=() i
        for (( i = 0; i < n; i++ )); do
            ( read -r -n 1 -u 3 _; "$prim" "$dir/r$i" 2>/dev/null ) &
            pids+=($!)
            ( read -r -n 1 -u 3 _; "$prim" "$dir/r$i" 2>/dev/null ) &
            pids+=($!)
        done
        sleep "$SETTLE"
        printf '%*s' $(( 2 * n )) '' | tr ' ' x >&3
        for (( i = 0; i < n; i++ )); do
            local wins=0
            if wait "${pids[2 * i]}"; then wins=$((wins + 1)); fi
            if wait "${pids[2 * i + 1]}"; then wins=$((wins + 1)); fi
            case "$wins" in
                1) RACE_SINGLE=$((RACE_SINGLE + 1)) ;;
                2) RACE_DOUBLE=$((RACE_DOUBLE + 1)) ;;
                *) RACE_NONE=$((RACE_NONE + 1)) ;;
            esac
            if (( wins > 0 )) && [[ ! -d "$dir/r$i" ]]; then
                RACE_LOST_DIR=$((RACE_LOST_DIR + 1))
            fi
        done
        exec 3>&-
        rm -rf "$dir" "$go"
        done_n=$((done_n + n))
        b=$((b + 1))
    done
    RACE_SECS=$((SECONDS - start))
    echo "EVIDENCE: $label: races=$total single=$RACE_SINGLE double=$RACE_DOUBLE none=$RACE_NONE (batch $BATCH, ${RACE_SECS}s)"
}

# fifo_barrier_ok — the host can make a FIFO and hold it open read-write.
fifo_barrier_ok() {
    local probe="$TMPROOT/fifo-probe"
    mkfifo "$probe" 2>/dev/null || return 1
    ( exec 3<>"$probe" ) 2>/dev/null || return 1
    rm -f "$probe"
}

echo "== R1: $RACES two-contender races through fleet_mkdir_excl"
if ! declare -F fleet_mkdir_excl >/dev/null; then
    bad "R1: fleet_mkdir_excl is not defined by $HELPER"
elif ! fifo_barrier_ok; then
    echo "  (no read-write FIFO on this host; race arms R1-R3 not run)"
else
    run_races fleet_mkdir_excl helper "$RACES"
    assert_eq "$RACE_SINGLE" "$RACES" "R1: every race has exactly one winner"
    assert_eq "$RACE_DOUBLE" "0" "R1: no race has two winners"
    assert_eq "$RACE_NONE" "0" "R1: no race has zero winners"
    assert_eq "$RACE_LOST_DIR" "0" "R1: every won race leaves its directory"

    echo "== R2: pre-existing path"
    pre="$TMPROOT/pre"
    mkdir -p "$pre"
    : > "$pre/owner-token"
    fleet_mkdir_excl "$pre" 2>/dev/null & p1=$!
    fleet_mkdir_excl "$pre" 2>/dev/null & p2=$!
    losers=0
    if ! wait "$p1"; then losers=$((losers + 1)); fi
    if ! wait "$p2"; then losers=$((losers + 1)); fi
    assert_eq "$losers" "2" "R2: both contenders lose on an existing directory"
    if [[ -d "$pre" && -f "$pre/owner-token" ]]; then
        ok "R2: the existing directory and its contents are intact"
    else
        bad "R2: the existing directory or its owner token was disturbed"
    fi

    echo "== R3a: control arm — external mkdir through the same harness"
    run_races _ext_mkdir control "$RACES"
    echo "  R3a control: external mkdir double winners = $RACE_DOUBLE / $RACES (logged, not asserted)"

    echo "== R3b: harness sensitivity — a check-then-create primitive"
    run_races _check_then_create sensitivity 200
    if (( RACE_DOUBLE > 0 )); then
        ok "R3b: the harness overlaps contenders ($RACE_DOUBLE / 200 double wins on a racy primitive)"
    else
        bad "R3b: a check-then-create primitive never double-won; the barrier does not overlap contenders"
    fi
fi

echo "== R4: argument contract"
if declare -F fleet_mkdir_excl >/dev/null; then
    rc=0; fleet_mkdir_excl 2>/dev/null || rc=$?
    assert_eq "$rc" "2" "R4: no path exits 2"
    rc=0; fleet_mkdir_excl "$TMPROOT/a" "$TMPROOT/b" 2>/dev/null || rc=$?
    assert_eq "$rc" "2" "R4: two paths exit 2"
    rc=0; fleet_mkdir_excl "" 2>/dev/null || rc=$?
    assert_eq "$rc" "2" "R4: an empty path exits 2"
    if [[ ! -e "$TMPROOT/a" && ! -e "$TMPROOT/b" ]]; then
        ok "R4: a refused call creates nothing"
    else
        bad "R4: a refused call created a directory"
    fi
    rc=0; fleet_mkdir_excl "$TMPROOT/missing-parent/x" 2>/dev/null || rc=$?
    if (( rc != 0 )) && [[ ! -e "$TMPROOT/missing-parent" ]]; then
        ok "R4: a create error (missing parent) fails without creating the parent"
    else
        bad "R4: a create error returned $rc or created the parent"
    fi
else
    bad "R4: fleet_mkdir_excl is not defined by $HELPER"
fi

# scan <mode> <root> — mode `bare` prints every executable `mkdir` command
# without -p / --parents in the shell sources under <root> (tests/ pruned);
# mode `census` prints "<relpath> <n>" for each file making n
# command-position fleet_mkdir_excl / fleet_pid_lock_acquire calls.
scan() {
    python3 -I - "$@" <<'PY'
import os, re, sys

mode, root = sys.argv[1], sys.argv[2]
BARE = re.compile(r'(?:^|[\s;&|(!{`])mkdir(?=\s|$)')
PARENTS = re.compile(r'(?:^|\s)(?:-[A-Za-z]*p[A-Za-z]*|--parents)(?=\s|$)')
CALL = re.compile(
    r'(?:^|[;&|(]|\b(?:if|then|do|while|until|elif|else)\b|!)\s*(?:fleet_mkdir_excl|fleet_pid_lock_acquire)\s')


def is_shell(path):
    name = os.path.basename(path)
    if name.endswith('.sh'):
        return True
    if '.' in name:
        return False
    try:
        with open(path, 'rb') as f:
            first = f.readline()
    except OSError:
        return False
    return first.startswith(b'#!') and re.search(rb'\b(?:ba|z|da)?sh\b', first) is not None


for dirpath, dirnames, filenames in os.walk(root):
    dirnames[:] = sorted(d for d in dirnames if d not in ('tests', '__pycache__', '.git'))
    for name in sorted(filenames):
        path = os.path.join(dirpath, name)
        if not is_shell(path):
            continue
        rel = os.path.relpath(path, root).replace(os.sep, '/')
        calls = 0
        with open(path, encoding='utf-8', errors='replace') as f:
            for lineno, line in enumerate(f, 1):
                if line.lstrip().startswith('#'):
                    continue
                if mode == 'census':
                    calls += len(CALL.findall(line))
                    continue
                for m in BARE.finditer(line):
                    args = re.split(r'[;|&)]', line[m.end():], maxsplit=1)[0]
                    if not PARENTS.search(args):
                        print('%s:%d: %s' % (rel, lineno, line.strip()))
        if mode == 'census' and calls:
            print('%s %d' % (rel, calls))
PY
}

echo "== A1: no bare mkdir mutex in production sources"
offenders=$(scan bare "$SCRIPT_DIR")
if [[ -z "$offenders" ]]; then
    ok "A1: zero executable mkdir commands lacking -p under scripts/fleet/"
else
    bad "A1: executable mkdir without -p (acquire through fleet_mkdir_excl):"
    printf '%s\n' "$offenders" | sed 's/^/    /'
fi

echo "== A2: helper-backed acquisitions"
census=$(scan census "$SCRIPT_DIR")
printf '%s\n' "$census" | sed 's/^/    /'
expected="fleet-claim 3
fleet-common.sh 1
fleet-dispatcher 1
fleet-gh-token 1
fleet-queue-ingest 1
fleet-rebase 1"
assert_eq "$census" "$expected" "A2: every lock-taking script acquires through fleet_mkdir_excl / fleet_pid_lock_acquire"

echo "== A3: scanner fidelity"
fixture="$TMPROOT/scan-fixture"
mkdir -p "$fixture/tests"
if [[ -f "$SCRIPT_DIR/fleet-queue-ingest" ]]; then
    sed 's/fleet_mkdir_excl "\$LOCK_DIR"/mkdir "$LOCK_DIR"/' \
        "$SCRIPT_DIR/fleet-queue-ingest" > "$fixture/fleet-queue-ingest"
fi
cat > "$fixture/quiet.sh" <<'SH'
#!/usr/bin/env bash
mkdir -p "$STATE_DIR"
mkdir -pv "$a" "$b"
mkdir -m 700 -p "$c"
mkdir --parents "$d"
# mkdir "$LOCK" is how this used to be done
python3 -c 'import os,sys; os.mkdir(sys.argv[1])' "$e"
fleet_mkdir_excl "$f"
SH
cat > "$fixture/tests/fires-but-pruned.sh" <<'SH'
#!/usr/bin/env bash
mkdir "$LOCK"
SH
fixture_hits=$(scan bare "$fixture")
reverted=$(grep -c '^fleet-queue-ingest:' <<<"$fixture_hits" || true)
if (( reverted >= 1 )); then
    ok "A3: a reverted fleet-queue-ingest acquisition is caught ($reverted hit(s))"
else
    bad "A3: the scanner missed a reverted fleet-queue-ingest acquisition"
fi
assert_absent "$fixture_hits" "quiet.sh" "A3: -p / --parents / comment / os.mkdir lines stay quiet"
assert_absent "$fixture_hits" "fires-but-pruned" "A3: tests/ is outside the ratchet's scope"

echo "== L1: fleet-queue-ingest without fleet-common.sh"
lone="$TMPROOT/lone-ingest"
mkdir -p "$lone/home/.fleet/state/seen-hashes"
cp "$SCRIPT_DIR/fleet-queue-ingest" "$lone/fleet-queue-ingest"
: > "$lone/home/.fleet/state/seen-hashes/queue-manager-ingest"
rc=0
err=$(HOME="$lone/home" FLEET_QUEUE_INGEST_LOCK="$lone/ingest.lock" \
      bash "$lone/fleet-queue-ingest" 2>&1 >/dev/null) || rc=$?
assert_eq "$rc" "1" "L1: a missing lock primitive exits 1"
assert_contains "$err" "refusing to run unlocked" "L1: the refusal says why"
if [[ ! -e "$lone/ingest.lock" ]]; then
    ok "L1: no lock directory is created"
else
    bad "L1: a lock directory was created without the primitive"
fi
if [[ ! -e "$lone/home/.fleet/state/seen-hashes/queue-manager-ingest" ]]; then
    ok "L1: the seen-hash is dropped so the next scout tick retries"
else
    bad "L1: the seen-hash survived a refused run"
fi

summarize "fleet_mkdir_excl tests"
