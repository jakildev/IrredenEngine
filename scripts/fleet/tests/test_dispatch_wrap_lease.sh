#!/usr/bin/env bash
# fleet-dispatch-wrap starts no runtime until its quiet-window lease is registered.
#
# The real wrapper, lock tool and hold, each case on a lock root of its own. A
# registration fails inside a hold in one way per case; a runtime started
# without a lease would work through a hold that reads GUARDED.

set -uo pipefail

SCRIPT_DIR=$(cd "$(dirname "$0")" && pwd)
REPO_ROOT=$(cd "$SCRIPT_DIR/../../.." && pwd)
source "$SCRIPT_DIR/lib_assert.sh"
WRAP="$REPO_ROOT/scripts/fleet/fleet-dispatch-wrap"

TMP_ROOT=$(mktemp -d "${TMPDIR:-/tmp}/dispatch-wrap-lease.XXXXXX")
cleanup() {
    local pids
    pids=$(jobs -p)
    [[ -z "$pids" ]] || kill $pids 2>/dev/null
    wait 2>/dev/null
    rm -rf "$TMP_ROOT"
}
trap cleanup EXIT
source "$SCRIPT_DIR/lib_hermetic.sh"
hermetic_poison_gh_env "$TMP_ROOT"

for name in $(compgen -e FLEET_) $(compgen -e IR_QUIET_); do unset "$name"; done
export HOME="$TMP_ROOT/home" FLEET_ENGINE_ROOT="$TMP_ROOT/no-clone"
export IR_HOST_TOML="$TMP_ROOT/no-host.toml"
export IR_QUIET_LINGER=0 IR_QUIET_MAX=120 IR_QUIET_DRAIN=45
export IR_QUIET_SETTLE_CPU=.3 IR_QUIET_SETTLE_SAMPLE=.25
mkdir -p "$HOME" "$TMP_ROOT/bin" "$TMP_ROOT/faulty"

for tool in tmux fleet-claim fleet-gh-token fleet-runtime; do
    printf '#!/usr/bin/env bash\nexit 0\n' > "$TMP_ROOT/bin/$tool"
done
printf '#!/usr/bin/env bash\ncat >/dev/null\n' > "$TMP_ROOT/bin/fleet-claude-stream"
cat > "$TMP_ROOT/bin/git" <<'SH'
#!/usr/bin/env bash
[[ "$*" == *"rev-parse --show-toplevel"* ]] && pwd
[[ "$*" != *"rev-parse --is-inside-work-tree"* ]]
SH
cat > "$TMP_ROOT/bin/claude" <<'SH'
#!/usr/bin/env bash
echo "lease=${FLEET_QUIET_LEASE_ID:-none}" >> "$CASE/started"
SH
chmod +x "$TMP_ROOT/bin"/*
export PATH="$TMP_ROOT/bin:$REPO_ROOT/engine/tools/bin:$REPO_ROOT/scripts/fleet:$PATH"

# A lease creation fails as <case>/fault says, `<file> <error|killed> <count>`:
# at the write of that file, that many times.
cat > "$TMP_ROOT/faulty/sitecustomize.py" <<'PY'
import errno
import os
import pathlib
import sys

if "lease-create" in sys.orig_argv:
    case = pathlib.Path(os.environ["CASE"])
    real_replace = os.replace

    def faulty_replace(source, destination, **kwargs):
        name, kind, count = (case / "fault").read_text().split()
        fired = case / "fired"
        done = len(fired.read_text().splitlines()) if fired.exists() else 0
        if pathlib.Path(destination).name == name and done < int(count):
            with fired.open("a") as handle:
                handle.write("fired\n")
            if kind == "killed":
                os._exit(137)
            raise OSError(errno.EIO, "injected")
        return real_replace(source, destination, **kwargs)

    os.replace = faulty_replace
PY

# wait_until <seconds> <command...>
wait_until() {
    local deadline=$(( SECONDS + $1 ))
    shift
    until "$@"; do
        (( SECONDS < deadline )) || return 1
        sleep .05
    done
}

lease_or_runtime() {
    [[ -f "$CASE/started" ]] || compgen -G "$IR_LOCK_ROOT/quiet/leases/*/lease.json" >/dev/null
}
failed_times() { [[ -f "$CASE/fired" ]] && (( $(grep -c . "$CASE/fired") >= $1 )); }
left() { ! kill -0 "$1" 2>/dev/null; }

# case_dispatch <name> <file> <error|killed> <count> — a dispatch inside a hold.
# Its creation fails <count> times. With three or more, the hold ends before the
# last failure, and the alert is read there.
case_dispatch() {
    export CASE="$TMP_ROOT/$1"
    export IR_LOCK_ROOT="$CASE/locks" FLEET_STATE_DIR="$CASE/state"
    export FLEET_SESSIONS_DIR="$CASE/sessions" FLEET_ALERTS_DIR="$CASE/alerts"
    mkdir -p "$CASE/worker-1" "$IR_LOCK_ROOT" "$FLEET_STATE_DIR"
    echo "$2 $3 $4" > "$CASE/fault"
    IR_QUIET_REPORT_FILE="$CASE/report" ir-acquire --quiet-guard benchmark -- \
        sh -c "touch '$CASE/held'; until [ -f '$CASE/release' ]; do sleep .05; done" \
        >"$CASE/bench.out" 2>&1 &
    local bench=$!
    wait_until 60 test -f "$CASE/held"
    # Its stderr is open but cannot be opened again, as under a sandbox that
    # refuses /dev/stderr.
    ( cd "$CASE/worker-1" && exec 2>"$CASE/stderr" && chmod 000 "$CASE/stderr" \
        && PYTHONPATH="$TMP_ROOT/faulty" exec "$WRAP" pane-1 sonnet high worker "" live ) &
    local wrapper=$!
    if (( $4 >= 3 )); then
        wait_until 60 failed_times "$(( $4 - 1 ))"
        wait_until 10 test -s "$CASE/alerts/quiet-lease-worker-1"
        cp "$CASE/alerts/quiet-lease-worker-1" "$CASE/alert" 2>/dev/null
    else
        wait_until 60 lease_or_runtime
        # A runtime that the wrapper launches beside its lease starts in this time.
        sleep 1.5
    fi
    [[ ! -f "$CASE/started" ]] || echo yes > "$CASE/started-inside"
    touch "$CASE/release"
    wait "$bench"
    echo "$?" > "$CASE/hold-rc"
    if wait_until 60 left "$wrapper"; then
        wait "$wrapper"
        echo "$?" > "$CASE/rc"
    else
        kill "$wrapper"
    fi
    chmod 600 "$CASE/stderr"
}

read_case() { cat "$TMP_ROOT/$1" 2>/dev/null; }

CASE_PIDS=()
for spec in "clean none error 0" "mark last-lease.json error 1" "lease lease.json error 1" \
        "killed last-lease.json killed 1" "lasting last-lease.json error 4"; do
    # shellcheck disable=SC2086
    case_dispatch $spec &
    CASE_PIDS+=("$!")
done
wait "${CASE_PIDS[@]}"

for spec in "clean:0:a registration that lands" "mark:1:one failed write of the last lease's mark" \
        "lease:1:one failed write of the lease" "killed:1:a registration killed once" \
        "lasting:4:a registration that fails for the whole hold"; do
    IFS=: read -r name count title <<< "$spec"
    echo "A dispatch inside a hold: $title"
    [[ -f "$TMP_ROOT/$name/held" ]] && ok "$name: the hold began" || bad "$name: no hold: $(read_case "$name/bench.out")"
    assert_eq "$(read_case "$name/fired" | grep -c .)" "$count" "$name: the fault fired $count times"
    assert_eq "$(read_case "$name/started-inside")" "" "$name: no runtime starts inside the hold"
    assert_eq "$(read_case "$name/rc")" "0" "$name: the wrapper ends by itself"
    started=$(read_case "$name/started")
    [[ "$started" =~ ^lease=[0-9a-f]{32}$ ]] && ok "$name: the runtime starts once, with its lease" \
        || bad "$name: started: '$started'"
    [[ ! -e "$TMP_ROOT/$name/alerts/quiet-lease-worker-1" ]] && ok "$name: no alert is left" \
        || bad "$name: an alert is left"
    [[ "$name" != lasting ]] || continue
    assert_eq "$(read_case "$name/hold-rc")" "76" "$name: the hold exits 76"
    assert_contains "$(read_case "$name/report")" "lease-created" "$name: the finish names the lease"
    assert_absent "$(read_case "$name/stderr")" "could not register" "$name: nothing is reported"
done

echo "What a lasting failure says"
assert_contains "$(read_case lasting/alert)" "pane=worker-1" "the alert names the pane"
assert_eq "$(read_case lasting/stderr | grep -c 'worker-1 could not register')" "1" "one line says that the launch waits"
assert_contains "$(read_case lasting/stderr)" "injected" "the error itself is shown, where stderr cannot be opened again"

summarize "fleet-dispatch-wrap lease registration"
