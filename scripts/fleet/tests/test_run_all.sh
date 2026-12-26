#!/usr/bin/env bash
# Tests for run_all.sh — the runner that executes every fleet test suite in
# this directory.
#
# Hermetic: every case copies run_all.sh into a temp dir alongside SYNTHETIC
# fixture suites and runs it there. The runner discovers suites relative to
# its own dirname, so it never sees the real suites, never touches
# ~/.fleet, and never hits the network.
set -uo pipefail

SCRIPT_DIR=$(cd "$(dirname "$0")" && pwd)
RUNNER="$SCRIPT_DIR/run_all.sh"
source "$SCRIPT_DIR/lib_assert.sh"

if [[ ! -x "$RUNNER" ]]; then
    echo "test setup: run_all.sh not executable at $RUNNER" >&2
    exit 1
fi

TMPROOT=$(mktemp -d)
trap 'rm -rf "$TMPROOT"' EXIT

# Builds a sandbox dir holding a copy of the runner; caller adds fixtures.
new_sandbox() {  # $1 = sandbox name -> echoes the dir
    local d="$TMPROOT/$1"
    mkdir -p "$d"
    cp "$RUNNER" "$d/run_all.sh"
    chmod +x "$d/run_all.sh"
    echo "$d"
}

fixture_pass() { printf '#!/usr/bin/env bash\nexit 0\n' > "$1/test_$2.sh"; }
fixture_fail() { printf '#!/usr/bin/env bash\necho "boom in %s"\nexit 1\n' "$2" > "$1/test_$2.sh"; }
# exit 3 is the shared skip status — a distinct fixture so it's never
# confused with fixture_fail's ordinary failure.
fixture_skip() { printf '#!/usr/bin/env bash\necho "SKIP: %s subject missing" >&2\nexit 3\n' "$2" > "$1/test_$2.sh"; }

echo "T1: all-passing suites exit 0 and are counted"
d=$(new_sandbox t1)
fixture_pass "$d" alpha
fixture_pass "$d" beta
printf 'import sys\nsys.exit(0)\n' > "$d/test_gamma.py"
out=$(bash "$d/run_all.sh" 2>&1); rc=$?
assert_eq "$rc" "0" "T1 exit 0 when every suite passes"
assert_contains "$out" "3 suite(s) — 3 passed, 0 failed, 0 skipped" "T1 summary counts all three"
assert_contains "$out" "PASS  test_alpha.sh" "T1 per-suite PASS line"
assert_contains "$out" "PASS  test_gamma.py" "T1 .py suite ran under python3"

echo "T1b: a passing suite's EVIDENCE: lines reach the log; its other output does not"
d=$(new_sandbox t1b)
printf '#!/usr/bin/env bash\necho "chatter line"\necho "EVIDENCE: races=3 double=0"\nexit 0\n' \
    > "$d/test_evident.sh"
fixture_pass "$d" quiet
out=$(bash "$d/run_all.sh" 2>&1); rc=$?
assert_eq "$rc" "0" "T1b exit 0"
after_pass=$(awk '/^PASS  test_evident\.sh$/ { getline; print; exit }' <<<"$out")
assert_eq "$after_pass" "      | EVIDENCE: races=3 double=0" "T1b the evidence line follows its suite's PASS line"
assert_absent "$out" "chatter line" "T1b unmarked output of a passing suite stays dropped"
assert_contains "$out" "2 suite(s) — 2 passed, 0 failed, 0 skipped" "T1b tally unchanged by evidence lines"

echo "T2: one failing suite exits 1 and names the failure"
d=$(new_sandbox t2)
fixture_pass "$d" alpha
fixture_fail "$d" broken
out=$(bash "$d/run_all.sh" 2>&1); rc=$?
assert_eq "$rc" "1" "T2 exit 1 when a suite fails"
assert_contains "$out" "FAIL  test_broken.sh (exit 1)" "T2 FAIL line carries the exit code"
assert_contains "$out" "boom in broken" "T2 failing suite's output is echoed for triage"
assert_contains "$out" "1 passed, 1 failed, 0 skipped" "T2 summary counts the failure"
assert_contains "$out" "failed: test_broken.sh" "T2 names the failing suite"
assert_contains "$out" "::error title=fleet-tests failed suites::test_broken.sh@?" \
    "T2 the failed suite set is emitted as a check-run annotation; no failure line is unitemized"

echo "T3: a failing .py suite is caught too"
d=$(new_sandbox t3)
printf 'raise SystemExit(1)\n' > "$d/test_pybroken.py"
out=$(bash "$d/run_all.sh" 2>&1); rc=$?
assert_eq "$rc" "1" "T3 exit 1 on a failing python suite"
assert_contains "$out" "FAIL  test_pybroken.py" "T3 python failure reported"

echo "T4: lib_assert.sh is never executed as a suite"
d=$(new_sandbox t4)
fixture_pass "$d" alpha
printf '#!/usr/bin/env bash\nexit 9\n' > "$d/lib_assert.sh"
out=$(bash "$d/run_all.sh" 2>&1); rc=$?
assert_eq "$rc" "0" "T4 lib_assert.sh does not fail the run"
assert_absent "$out" "lib_assert" "T4 lib_assert.sh is not discovered"

echo "T5: --list prints suites without running them"
d=$(new_sandbox t5)
printf '#!/usr/bin/env bash\ntouch "%s/ran-marker"\nexit 0\n' "$d" > "$d/test_alpha.sh"
out=$(bash "$d/run_all.sh" --list 2>&1); rc=$?
assert_eq "$rc" "0" "T5 --list exits 0"
assert_contains "$out" "test_alpha.sh" "T5 --list names the suite"
assert_absent "$out" "PASS" "T5 --list does not report results"
if [[ -e "$d/ran-marker" ]]; then bad "T5 --list must not execute suites"; else ok "T5 --list executed nothing"; fi

echo "T6: --only filters, in both spellings"
d=$(new_sandbox t6)
fixture_pass "$d" alpha
fixture_fail "$d" broken
out=$(bash "$d/run_all.sh" --only alpha 2>&1); rc=$?
assert_eq "$rc" "0" "T6 --only alpha skips the failing suite"
assert_contains "$out" "1 suite(s) — 1 passed" "T6 --only narrows the set"
out=$(bash "$d/run_all.sh" --only=alpha 2>&1); rc=$?
assert_eq "$rc" "0" "T6 --only=alpha equals form behaves identically"

echo "T7: --only matching nothing is an error, not a vacuous pass"
d=$(new_sandbox t7)
fixture_pass "$d" alpha
out=$(bash "$d/run_all.sh" --only nosuchsuite 2>&1); rc=$?
assert_eq "$rc" "1" "T7 no match exits 1"
assert_contains "$out" "no suites matched" "T7 explains the empty selection"

echo "T8: usage errors exit 2"
d=$(new_sandbox t8)
fixture_pass "$d" alpha
out=$(bash "$d/run_all.sh" --bogus 2>&1); rc=$?
assert_eq "$rc" "2" "T8 unknown argument exits 2"
# Dual-spelling rule (scripts/fleet/CLAUDE.md): the equals arm must reject an
# empty value exactly as the space arm rejects a missing one.
out=$(bash "$d/run_all.sh" --only= 2>&1); rc=$?
assert_eq "$rc" "2" "T8 empty --only= rejected like a missing value"
out=$(bash "$d/run_all.sh" --only 2>&1); rc=$?
assert_eq "$rc" "2" "T8 --only with no value rejected"
out=$(bash "$d/run_all.sh" --timeout= 2>&1); rc=$?
assert_eq "$rc" "2" "T8 empty --timeout= rejected"
out=$(bash "$d/run_all.sh" --timeout abc 2>&1); rc=$?
assert_eq "$rc" "2" "T8 non-numeric --timeout rejected"

echo "T9: --help exits 0 and prints the usage block"
d=$(new_sandbox t9)
out=$(bash "$d/run_all.sh" --help 2>&1); rc=$?
assert_eq "$rc" "0" "T9 --help exits 0"
assert_contains "$out" "run_all.sh [--only <substring>]" "T9 --help prints usage"
assert_contains "$out" "Exit status:" "T9 --help reaches the end of the header"
# The header is sliced by shape, not a line range, so growing it can't leak
# code into the help text or truncate the block.
assert_absent "$out" "set -uo pipefail" "T9 --help stops before the code"
assert_absent "$out" "#!/usr/bin/env" "T9 --help omits the shebang"

echo "T10: a hung suite is killed by the per-suite timeout"
d=$(new_sandbox t10)
printf '#!/usr/bin/env bash\nsleep 30\n' > "$d/test_hang.sh"
if command -v timeout >/dev/null 2>&1 || command -v gtimeout >/dev/null 2>&1; then
    out=$(bash "$d/run_all.sh" --timeout 1 2>&1); rc=$?
    assert_eq "$rc" "1" "T10 a timed-out suite fails the run"
    assert_contains "$out" "timed out after 1s" "T10 timeout is reported distinctly"
else
    ok "T10 skipped — no timeout(1)/gtimeout(1) on this host"
fi

echo "T10b: the pure-bash fallback still bounds a hung suite with neither timeout(1) nor gtimeout(1) on PATH"
d=$(new_sandbox t10b)
# The foreground `sleep 30` would hold the runner's output capture open past
# the deadline if it outlived the suite shell. The background child has no
# hold on that capture, so it isolates the other half of the contract:
# signalling the suite's whole process tree.
printf '#!/usr/bin/env bash\nsleep 60 >/dev/null 2>&1 </dev/null &\necho $! > "%s/child.pid"\nsleep 30\n' "$d" > "$d/test_hang.sh"
SECONDS=0
out=$(RUN_ALL_NO_EXTERNAL_TIMEOUT=1 bash "$d/run_all.sh" --timeout 1 2>&1); rc=$?
elapsed=$SECONDS
assert_eq "$rc" "1" "T10b the fallback still fails the run on a hang"
assert_contains "$out" "timed out after 1s" "T10b the fallback reports the timeout the same way"
if [[ "$elapsed" -lt 10 ]]; then
    ok "T10b the fallback returns within the deadline plus grace, not the fixture's 30s"
else
    bad "T10b the fallback returns within the deadline plus grace, not the fixture's 30s (took ${elapsed}s)"
fi
child_pid=$(cat "$d/child.pid" 2>/dev/null)
if [[ -n "$child_pid" ]] && ! kill -0 "$child_pid" 2>/dev/null; then
    ok "T10b the fallback kills the suite's descendants, not just the suite shell"
else
    bad "T10b the fallback kills the suite's descendants, not just the suite shell (pid '$child_pid' alive)"
    [[ -n "$child_pid" ]] && kill "$child_pid" 2>/dev/null
fi

echo "T10c: the fallback passes a suite that finishes in time, without waiting out the timeout"
d=$(new_sandbox t10c)
fixture_pass "$d" alpha
fixture_fail "$d" broken
SECONDS=0
out=$(RUN_ALL_NO_EXTERNAL_TIMEOUT=1 bash "$d/run_all.sh" --timeout 20 2>&1); rc=$?
elapsed=$SECONDS
assert_contains "$out" "PASS  test_alpha.sh" "T10c a passing suite passes under the fallback"
assert_contains "$out" "FAIL  test_broken.sh (exit 1)" "T10c a failing suite keeps its own exit status under the fallback"
assert_contains "$out" "boom in broken" "T10c the fallback still captures the suite's output"
if [[ "$elapsed" -lt 10 ]]; then
    ok "T10c the fallback does not wait out the 20s timeout on suites that finished"
else
    bad "T10c the fallback does not wait out the 20s timeout on suites that finished (took ${elapsed}s)"
fi

echo "T10d: the fallback reports a timeout when its watcher stalls right after the signal"
d=$(new_sandbox t10d)
printf '#!/usr/bin/env bash\nsleep 30\n' > "$d/test_hang.sh"
out=$(
    kill() {
        builtin kill "$@"
        local status=$?
        [[ "$1" != "-TERM" ]] || sleep 1
        return "$status"
    }
    export -f kill
    RUN_ALL_NO_EXTERNAL_TIMEOUT=1 bash "$d/run_all.sh" --timeout 1 2>&1
); rc=$?
assert_eq "$rc" "1" "T10d a stalled watcher still fails the run"
assert_contains "$out" "timed out after 1s" "T10d a stalled watcher still reports the timeout"

echo "T11: --timeout 0 disables the guard"
d=$(new_sandbox t11)
fixture_pass "$d" alpha
out=$(bash "$d/run_all.sh" --timeout 0 2>&1); rc=$?
assert_eq "$rc" "0" "T11 --timeout 0 still runs suites"
assert_contains "$out" "1 passed" "T11 --timeout 0 reports normally"

# A suite whose subject under test is missing exits 3 (the shared skip
# status), not 0 — a vacuous run must never be folded into "passed".
echo "T12: a skipping suite (exit 3) is counted separately, not as a pass"
d=$(new_sandbox t12)
fixture_pass "$d" alpha
fixture_skip "$d" skippy
out=$(bash "$d/run_all.sh" 2>&1); rc=$?
assert_eq "$rc" "0" "T12 exit 0 — a skip alone does not fail the run"
assert_contains "$out" "2 suite(s) — 1 passed, 0 failed, 1 skipped" "T12 summary distinguishes skipped from passed"
assert_contains "$out" "SKIP  test_skippy.sh" "T12 per-suite SKIP line"
assert_contains "$out" "skipped: test_skippy.sh" "T12 names the skipped suite"
assert_absent "$out" "PASS  test_skippy.sh" "T12 skip is never reported as PASS"

echo "T13: a real failure still fails the run alongside a skip (negative control)"
d=$(new_sandbox t13)
fixture_fail "$d" broken
fixture_skip "$d" skippy
out=$(bash "$d/run_all.sh" 2>&1); rc=$?
assert_eq "$rc" "1" "T13 exit 1 — a skip must not mask a real failure"
assert_contains "$out" "0 passed, 1 failed, 1 skipped" "T13 summary counts failures and skips independently"
assert_contains "$out" "failed: test_broken.sh" "T13 still names the real failure"
annotation=$(printf '%s\n' "$out" | grep -a '^::error title=fleet-tests failed suites::')
assert_eq "$annotation" "::error title=fleet-tests failed suites::test_broken.sh@?" \
    "T13 a skipped suite is never annotated as failed"

# The runner sits one level under the wrapper in the real tree, so these two
# sandboxes nest it the same way. The wrapper is the REAL one: the scrub set is
# read from it, including a name assigned on an export continuation line.
WRAPPER="$SCRIPT_DIR/../fleet-dispatch-wrap"
new_nested_sandbox() {  # $1 = sandbox name -> echoes the tests dir
    local d="$TMPROOT/$1/tests"
    mkdir -p "$d"
    cp "$RUNNER" "$d/run_all.sh"
    cp "$WRAPPER" "$TMPROOT/$1/fleet-dispatch-wrap"
    echo "$d"
}
fixture_env_probe() {  # a suite that reports what it inherited, then fails
    printf '%s\n' '#!/usr/bin/env bash' \
        'echo "role=${FLEET_ROLE-unset} model=${FLEET_ROLE_MODEL-unset} number=${FLEET_DISPATCH_NUMBER-unset} keep=${UNRELATED_KEEP-unset}"' \
        'exit 1' > "$1/test_envprobe.sh"
}

echo "T14: the pane's FLEET_* exports never reach a suite"
if [[ -f "$WRAPPER" ]]; then
    d=$(new_nested_sandbox t14)
    fixture_env_probe "$d"
    out=$(FLEET_ROLE=worker FLEET_ROLE_MODEL=opus FLEET_DISPATCH_NUMBER=42 UNRELATED_KEEP=yes \
          bash "$d/run_all.sh" 2>&1); rc=$?
    assert_contains "$out" "role=unset model=unset number=unset" "T14 wrapper-exported names are scrubbed"
    assert_contains "$out" "keep=yes" "T14 unrelated environment is left alone"
else
    bad "T14 fleet-dispatch-wrap missing at $WRAPPER — the scrub set has no source"
fi

echo "T15: with no wrapper beside it the runner scrubs no wrapper-derived name (negative control)"
d=$(new_sandbox t15)
fixture_env_probe "$d"
out=$(FLEET_ROLE=worker FLEET_ROLE_MODEL=opus bash "$d/run_all.sh" 2>&1); rc=$?
assert_contains "$out" "role=worker model=opus" "T15 the scrub comes from the wrapper, not a blanket unset"

# The annotation token for suite $2 in run_all output $1.
suite_token() {
    printf '%s\n' "$1" | grep -a '^::error title=fleet-tests failed suites::' \
        | sed 's/^::error title=fleet-tests failed suites:://' | tr ' ' '\n' | grep -a "^$2@"
}
fixture_fail_lines() {  # $1 = dir, $2 = name, rest = lines the suite prints
    local d="$1" name="$2"
    shift 2
    { echo '#!/usr/bin/env bash'
      for line in "$@"; do printf 'echo %q\n' "$line"; done
      echo 'exit 1'; } > "$d/test_$name.sh"
}

echo "T16: a failed suite's identity is its failure lines, stable across runs"
d=$(new_sandbox t16a)
fixture_fail_lines "$d" item "  ok: fine in $d" "  FAIL: alpha broke"
printf '%s\n' 'import unittest' 'class T(unittest.TestCase):' \
    '    def test_x(self):' '        self.fail("x")' 'unittest.main()' > "$d/test_pyitem.py"
first=$(bash "$d/run_all.sh" 2>&1)
second=$(bash "$d/run_all.sh" 2>&1)
item_a=$(suite_token "$first" test_item.sh)
assert_contains "$item_a" "test_item.sh@" "T16 an itemized bash failure is annotated with an identity"
assert_absent "$item_a" "test_item.sh@?" "T16 a suite printing lib_assert FAIL lines is itemized"
py_a=$(suite_token "$first" test_pyitem.py)
assert_absent "$py_a" "test_pyitem.py@?" "T16 a unittest FAIL header is itemized"
assert_eq "$(suite_token "$second" test_item.sh) $(suite_token "$second" test_pyitem.py)" \
    "$item_a $py_a" "T16 the same failures give the same identity on a second run"

d=$(new_sandbox t16b)
fixture_fail_lines "$d" item "  ok: other output in $d" "  FAIL: alpha broke" "  FAIL: alpha broke"
assert_eq "$(suite_token "$(bash "$d/run_all.sh" 2>&1)" test_item.sh)" "$item_a" \
    "T16 only the distinct failure lines count, not the rest of the output"

d=$(new_sandbox t16c)
fixture_fail_lines "$d" item "  FAIL: alpha broke" "  FAIL: beta broke"
item_c=$(suite_token "$(bash "$d/run_all.sh" 2>&1)" test_item.sh)
assert_contains "$item_c" "test_item.sh@" "T16 a second failure is still itemized"
if [[ -n "$item_c" && "$item_c" != "$item_a" ]]; then
    ok "T16 a second failure in the same suite changes its identity"
else
    bad "T16 a second failure in the same suite changes its identity ($item_c vs $item_a)"
fi

d=$(new_sandbox t16d)
printf '#!/usr/bin/env bash\necho "  FAIL: alpha broke"\nsleep 30\n' > "$d/test_hang.sh"
if command -v timeout >/dev/null 2>&1 || command -v gtimeout >/dev/null 2>&1; then
    assert_eq "$(suite_token "$(bash "$d/run_all.sh" --timeout 1 2>&1)" test_hang.sh)" \
        "test_hang.sh@?" "T16 a timed-out suite is unitemized even with failure lines"
else
    ok "T16 timeout arm skipped — no timeout(1)/gtimeout(1) on this host"
fi
assert_eq "$(suite_token "$(RUN_ALL_NO_EXTERNAL_TIMEOUT=1 bash "$d/run_all.sh" --timeout 1 2>&1)" test_hang.sh)" \
    "test_hang.sh@?" "T16 the fallback timeout is unitemized too, regardless of host"

# Each pair below runs in ONE sandbox, rewriting the fixture between runs, so
# the suite path a traceback names is identical and only the detail differs.
assert_ids_differ() {  # $1 = id, $2 = other id, $3 = msg
    if [[ -n "$1" && "$1" != *@\? && "$1" != "$2" ]]; then ok "$3"; else bad "$3 ($1 vs $2)"; fi
}
unittest_fixture() {  # $1 = dir, $2 = the value compared with 1
    printf '%s\n' 'import unittest' 'class T(unittest.TestCase):' \
        '    def test_value(self):' "        self.assertEqual(1, $2)" 'unittest.main()' > "$1/test_pyval.py"
}
lib_assert_fixture() {  # $1 = dir, $2 = the actual value
    printf '%s\n' '#!/usr/bin/env bash' 'source "$(dirname "$0")/lib_assert.sh"' \
        "assert_eq \"$2\" 1 \"value matches\"" 'summarize "val"' > "$1/test_val.sh"
}

echo "T17: the identity carries the failure detail, not just the header"
d=$(new_sandbox t17a)
unittest_fixture "$d" 2
py_2=$(suite_token "$(bash "$d/run_all.sh" 2>&1)" test_pyval.py)
py_2b=$(suite_token "$(bash "$d/run_all.sh" 2>&1)" test_pyval.py)
unittest_fixture "$d" 3
py_3=$(suite_token "$(bash "$d/run_all.sh" 2>&1)" test_pyval.py)
assert_eq "$py_2b" "$py_2" "T17 one unittest assertion failing alike twice keeps its identity"
assert_ids_differ "$py_3" "$py_2" \
    "T17 the same unittest test failing a different assertEqual changes the identity"

d=$(new_sandbox t17b)
cp "$SCRIPT_DIR/lib_assert.sh" "$SCRIPT_DIR/lib_preflight.sh" "$d/"
lib_assert_fixture "$d" 2
val_2=$(suite_token "$(bash "$d/run_all.sh" 2>&1)" test_val.sh)
val_2b=$(suite_token "$(bash "$d/run_all.sh" 2>&1)" test_val.sh)
lib_assert_fixture "$d" 3
val_3=$(suite_token "$(bash "$d/run_all.sh" 2>&1)" test_val.sh)
assert_eq "$val_2b" "$val_2" "T17 one lib_assert failure repeated keeps its identity"
assert_ids_differ "$val_3" "$val_2" \
    "T17 one lib_assert message with a different actual value changes the identity"

d=$(new_sandbox t17c)
cat > "$d/test_tmp.sh" <<'EOF'
#!/usr/bin/env bash
t=$(mktemp -d); p=$(python3 -c 'import tempfile; print(tempfile.mkdtemp())')
echo "  FAIL: fixture dir unreadable"
echo "        in: $t and $p"
rm -rf "$t" "$p"
exit 1
EOF
tmp_a=$(suite_token "$(bash "$d/run_all.sh" 2>&1)" test_tmp.sh)
assert_eq "$(suite_token "$(bash "$d/run_all.sh" 2>&1)" test_tmp.sh)" "$tmp_a" \
    "T17 random mktemp/tempfile names in the detail do not change the identity"

d=$(new_sandbox t17d)
fixture_fail_lines "$d" item "  FAIL: alpha broke" "" "trailing $d $RANDOM"
assert_eq "$(suite_token "$(bash "$d/run_all.sh" 2>&1)" test_item.sh)" "$item_a" \
    "T17 output after the blank line closing a lib_assert block is not detail"

echo "T18: a RUN line is printed immediately before each suite, so a hang is diagnosable"
d=$(new_sandbox t18)
fixture_pass "$d" alpha
fixture_pass "$d" beta
out=$(bash "$d/run_all.sh" 2>&1)
assert_contains "$out" "RUN   test_alpha.sh" "T18 RUN line precedes alpha"
assert_contains "$out" "RUN   test_beta.sh" "T18 RUN line precedes beta"
run_line=$(printf '%s\n' "$out" | grep -n '^RUN   test_alpha.sh$' | head -1 | cut -d: -f1)
pass_line=$(printf '%s\n' "$out" | grep -n '^PASS  test_alpha.sh$' | head -1 | cut -d: -f1)
if [[ -n "$run_line" && -n "$pass_line" && "$run_line" -lt "$pass_line" ]]; then
    ok "T18 RUN line for a suite precedes that suite's own result line"
else
    bad "T18 RUN line for a suite precedes that suite's own result line (RUN@$run_line PASS@$pass_line)"
fi

timeout_line() {  # $1 = run_all output -> the effective-timeout preamble line
    printf '%s\n' "$1" | grep -a '^run_all.sh: per-suite timeout'
}

echo "T19: the default per-suite timeout follows FLEET_TEST_HOST; --timeout stays literal"
d=$(new_sandbox t19)
fixture_pass "$d" alpha
for pair in windows:360 linux:120 mac:120; do
    host=${pair%%:*} want=${pair#*:}
    out=$(FLEET_TEST_HOST=$host bash "$d/run_all.sh" 2>&1)
    assert_contains "$(timeout_line "$out")" "per-suite timeout ${want}s" \
        "T19 FLEET_TEST_HOST=$host defaults to ${want}s"
    out=$(FLEET_TEST_HOST=$host bash "$d/run_all.sh" --timeout 45 2>&1)
    assert_contains "$(timeout_line "$out")" "per-suite timeout 45s (--timeout" \
        "T19 --timeout 45 is literal under FLEET_TEST_HOST=$host"
done
out=$(FLEET_TEST_HOST=windows bash "$d/run_all.sh" 2>&1)
assert_eq "$(printf '%s\n' "$out" | head -n 1)" "$(timeout_line "$out")" \
    "T19 the preamble precedes the first RUN line"
assert_contains "$out" "1 passed" "T19 suites still run under the host default"
out=$(bash "$d/run_all.sh" --timeout 0 2>&1)
assert_contains "$(timeout_line "$out")" "disabled (--timeout 0)" "T19 --timeout 0 is reported as disabled"

# The uname stub answers with values on both sides of the split, so a run that
# ignored it and read the real host would fail one arm on every host.
echo "T20: with FLEET_TEST_HOST unset the default comes from uname -s"
stub_bin="$TMPROOT/t20-bin"
mkdir -p "$stub_bin"
printf '#!/usr/bin/env bash\necho "$STUB_UNAME"\n' > "$stub_bin/uname"
chmod +x "$stub_bin/uname"
for pair in MINGW64_NT-10.0-19045:360 MSYS_NT-10.0-19045:360 CYGWIN_NT-10.0-19045:360 \
            Linux:120 Darwin:120; do
    sys=${pair%%:*} want=${pair#*:}
    out=$(env -u FLEET_TEST_HOST PATH="$stub_bin:$PATH" STUB_UNAME="$sys" \
          bash "$d/run_all.sh" 2>&1)
    assert_contains "$(timeout_line "$out")" "per-suite timeout ${want}s" \
        "T20 uname -s $sys defaults to ${want}s"
done
out=$(FLEET_TEST_HOST=linux PATH="$stub_bin:$PATH" STUB_UNAME=MINGW64_NT-10.0-19045 \
      bash "$d/run_all.sh" 2>&1)
assert_contains "$(timeout_line "$out")" "per-suite timeout 120s" \
    "T20 FLEET_TEST_HOST outranks uname -s"

echo "T21: the clone-root variables never reach a suite, with or without the wrapper"
fixture_root_probe() {
    printf '%s\n' '#!/usr/bin/env bash' \
        'echo "engine=${FLEET_ENGINE_ROOT-unset} game=${FLEET_GAME_ROOT-unset} keep=${UNRELATED_KEEP-unset}"' \
        'exit 1' > "$1/test_rootprobe.sh"
}
decoy="$TMPROOT/t21-decoy"
if [[ -f "$WRAPPER" ]]; then
    d=$(new_nested_sandbox t21a)
    fixture_root_probe "$d"
    out=$(FLEET_ENGINE_ROOT="$decoy" FLEET_GAME_ROOT="$decoy/game" UNRELATED_KEEP=yes \
          bash "$d/run_all.sh" 2>&1)
    assert_contains "$out" "engine=unset game=unset keep=yes" "T21 scrubbed beside the wrapper"
else
    bad "T21 fleet-dispatch-wrap missing at $WRAPPER"
fi
d=$(new_sandbox t21b)
fixture_root_probe "$d"
out=$(FLEET_ENGINE_ROOT="$decoy" FLEET_GAME_ROOT="$decoy/game" UNRELATED_KEEP=yes \
      bash "$d/run_all.sh" 2>&1)
assert_contains "$out" "engine=unset game=unset keep=yes" "T21 scrubbed with no wrapper beside the runner"

echo "T22: a suite that mutates the host worktree fails with its filename"
d=$(new_sandbox t22)
git -C "$d" init -q
git -C "$d" config user.email fleet-test@example.invalid
git -C "$d" config user.name "Fleet Test"
printf 'baseline\n' > "$d/tracked"
git -C "$d" add run_all.sh tracked
git -C "$d" commit -qm "fixture"
printf '#!/usr/bin/env bash\nprintf mutation >> tracked\n' > "$d/test_mutator.sh"
out=$(bash "$d/run_all.sh" 2>&1); rc=$?
assert_eq "$rc" "1" "T22 host-worktree mutation fails the run"
assert_contains "$out" "FAIL  test_mutator.sh (mutated host worktree)" \
    "T22 mutation failure names the responsible suite"
assert_contains "$out" "failed: test_mutator.sh" \
    "T22 summary retains the responsible suite name"

echo "T23: live GitHub CLI accounting never reaches a suite"
fixture_gh_probe() {
    printf '%s\n' '#!/usr/bin/env bash' \
        'fn=none; declare -F gh >/dev/null && fn=function' \
        'echo "acct=${FLEET_GH_ACCOUNTING-unset} root=${FLEET_GH_EVENT_ROOT-unset} actor=${FLEET_GH_ACTOR-unset} fn=$fn keep=${UNRELATED_KEEP-unset}"' \
        'exit 1' > "$1/test_ghprobe.sh"
}
run_with_live_accounting() {  # $1 = runner
    (
        gh() { echo "live gh"; }
        export -f gh
        FLEET_GH_ACCOUNTING=1 FLEET_GH_EVENT_ROOT="$TMPROOT/live-events" FLEET_GH_ACTOR=scout \
            UNRELATED_KEEP=yes bash "$1" 2>&1
    )
}
d="$TMPROOT/t23a/tests"
mkdir -p "$d"
cp "$RUNNER" "$d/run_all.sh"
cp "$SCRIPT_DIR/../fleet_github.py" "$TMPROOT/t23a/fleet_github.py"
fixture_gh_probe "$d"
out=$(run_with_live_accounting "$d/run_all.sh")
assert_contains "$out" "acct=unset root=unset actor=unset fn=none keep=yes" \
    "T23 FLEET_GH_* names (read from fleet_github.py) and the gh function are scrubbed"
d=$(new_sandbox t23b)
fixture_gh_probe "$d"
out=$(run_with_live_accounting "$d/run_all.sh")
assert_contains "$out" "acct=1 root=$TMPROOT/live-events actor=scout fn=none" \
    "T23 negative control: without fleet_github.py beside it only the function is dropped"

# A sandbox that is a git checkout: `--jobs` above one runs suites in clones of
# the commit, so the caller adds fixtures and then calls commit_sandbox.
new_repo_sandbox() {  # $1 = sandbox name -> echoes the dir
    local d
    d=$(new_sandbox "$1")
    git -C "$d" init -q
    git -C "$d" config user.email fleet-test@example.invalid
    git -C "$d" config user.name "Fleet Test"
    printf 'baseline\n' > "$d/tracked"
    echo "$d"
}
commit_sandbox() { git -C "$1" add -A && git -C "$1" commit -qm "fixture"; }
annotation_of() { printf '%s\n' "$1" | grep -a '^::error title=fleet-tests failed suites::'; }
# Result lines in name order, without the wall times only a parallel run prints.
result_lines() {
    printf '%s\n' "$1" | grep -aE '^(PASS|FAIL|SKIP)  ' | sed -E 's/ \(wall [0-9]+s\)$//' | sort
}

echo "T24: four workers give the results one worker gives"
d=$(new_repo_sandbox t24)
fixture_pass "$d" alpha
fixture_skip "$d" skippy
printf '#!/usr/bin/env bash\necho "  FAIL: cannot read $0"\nexit 1\n' > "$d/test_broken.sh"
printf 'raise SystemExit("ERROR: " + __file__)\n' > "$d/test_pybroken.py"
printf '#!/usr/bin/env bash\nsleep 30\n' > "$d/test_hang.sh"
commit_sandbox "$d"
out_1=$(RUN_ALL_NO_EXTERNAL_TIMEOUT=1 bash "$d/run_all.sh" --jobs 1 --timeout 2 2>&1); rc_1=$?
out_4=$(RUN_ALL_NO_EXTERNAL_TIMEOUT=1 bash "$d/run_all.sh" --jobs=4 --timeout 2 2>&1); rc_4=$?
assert_eq "$rc_1 $rc_4" "1 1" "T24 the same exit status"
assert_eq "$(result_lines "$out_4")" "$(result_lines "$out_1")" "T24 the same result line for every suite"
assert_eq "$(result_lines "$out_4" | wc -l | tr -d ' ')" "5" "T24 one result line per suite"
assert_eq "$(annotation_of "$out_4")" "$(annotation_of "$out_1")" \
    "T24 the same annotation, although two failures print the path they ran from"
assert_contains "$(annotation_of "$out_4")" "test_broken.sh@" "T24 the annotation names a failed suite"
assert_absent "$(annotation_of "$out_4")" "test_broken.sh@?" "T24 its identity is read under four workers"
for summary in "$out_1" "$out_4"; do
    assert_contains "$summary" "5 suite(s) — 1 passed, 3 failed, 1 skipped" "T24 the same tally"
done
assert_eq "$(bash "$d/run_all.sh" --list --jobs 4)" "$(bash "$d/run_all.sh" --list)" \
    "T24 --list is the same with and without --jobs"
assert_absent "$out_1" "wall" "T24 one worker prints no wall time"
assert_absent "$out_1" "nproc" "T24 one worker prints no worker count"
assert_contains "$out_4" "4 worker(s)" "T24 the log gives the worker count"
if grep -qE '^run_all.sh: nproc [0-9]+, ' <<<"$out_4"; then ok "T24 the log gives nproc"; else bad "T24 the log gives nproc"; fi
if grep -qE '^FAIL  test_broken\.sh \(exit 1\) \(wall [0-9]+s\)$' <<<"$out_4"; then
    ok "T24 the wall time follows the closing bracket the master reading parses"
else
    bad "T24 the wall time follows the closing bracket the master reading parses"
fi
if grep -qE '1 skipped — wall [0-9]+s$' <<<"$out_4"; then ok "T24 the summary gives the total"; else bad "T24 the summary gives the total"; fi

echo "T25: --jobs usage errors, and the default timeout doubles"
for bad_jobs in 0 -1 two 1.5 ""; do
    bash "$d/run_all.sh" --jobs="$bad_jobs" >/dev/null 2>&1; rc=$?
    assert_eq "$rc" "2" "T25 --jobs='$bad_jobs' is a usage error"
done
bash "$d/run_all.sh" --jobs >/dev/null 2>&1; rc=$?
assert_eq "$rc" "2" "T25 --jobs with no value is a usage error"
bash "$d/run_all.sh" --check-reads >/dev/null 2>&1; rc=$?
assert_eq "$rc" "2" "T25 --check-reads needs clones to watch"
out=$(FLEET_TEST_HOST=linux bash "$d/run_all.sh" --jobs 2 --only alpha 2>&1)
assert_contains "$(timeout_line "$out")" "per-suite timeout 240s (default, doubled for --jobs)" "T25 the default doubles"
out=$(FLEET_TEST_HOST=linux bash "$d/run_all.sh" --jobs 2 --only alpha --timeout 45 2>&1)
assert_contains "$(timeout_line "$out")" "per-suite timeout 45s (--timeout)" "T25 --timeout stays literal"
printf 'edit\n' >> "$d/tracked"
out=$(bash "$d/run_all.sh" --jobs 2 2>&1); rc=$?
assert_eq "$rc" "2" "T25 a dirty checkout is refused: the clones would test something else"
assert_contains "$out" "uncommitted changes" "T25 the refusal says why"
out=$(bash "$d/run_all.sh" --jobs 1 --only alpha 2>&1); rc=$?
assert_eq "$rc" "0" "T25 one worker still accepts a dirty checkout"

echo "T25b: a suite beside others can still trap SIGINT"
d=$(new_repo_sandbox t25b)
printf '#!/usr/bin/env bash\ntrap "exit 0" INT\nkill -INT $$\nexit 1\n' > "$d/test_trap.sh"
fixture_pass "$d" alpha
commit_sandbox "$d"
assert_eq "$(result_lines "$(bash "$d/run_all.sh" --jobs 2 2>&1)")" "$(result_lines "$(bash "$d/run_all.sh" 2>&1)")" \
    "T25b two workers and one worker agree"

echo "T25c: each suite runs once where two racing mkdir calls can both succeed"
d=$(new_repo_sandbox t25c)
mkdir "$TMPROOT/t25c-bin"
printf '#!/bin/sh\n/bin/mkdir "$@" 2>/dev/null\nexit 0\n' > "$TMPROOT/t25c-bin/mkdir"
chmod +x "$TMPROOT/t25c-bin/mkdir"
for name in a b c d e f; do
    printf '#!/usr/bin/env bash\necho %s >> "$RUN_LOG"\nsleep 0.2\n' "$name" > "$d/test_$name.sh"
done
commit_sandbox "$d"
out=$(RUN_LOG="$TMPROOT/t25c-runs" PATH="$TMPROOT/t25c-bin:$PATH" bash "$d/run_all.sh" --jobs 4 2>&1)
assert_eq "$(sort "$TMPROOT/t25c-runs" | tr '\n' ' ')" "a b c d e f " "T25c no suite was claimed twice"

echo "T26: the suites in serial_suites.txt run alone, after the others"
d=$(new_repo_sandbox t26)
for name in par_a par_b par_c ser_a ser_b; do
    printf '#!/usr/bin/env bash\necho "start %s" >> "$ORDER_LOG"\nsleep 0.6\necho "end %s" >> "$ORDER_LOG"\n' \
        "$name" "$name" > "$d/test_$name.sh"
done
printf '# comment\n\ntest_ser_a.sh  reads the wall clock\ntest_ser_b.sh  # reads the wall clock\n' > "$d/serial_suites.txt"
commit_sandbox "$d"
out=$(ORDER_LOG="$TMPROOT/order" bash "$d/run_all.sh" --jobs 3 2>&1); rc=$?
assert_eq "$rc" "0" "T26 the run passes"
order=$(cat "$TMPROOT/order")
assert_eq "$(tail -n 4 "$TMPROOT/order" | tr '\n' ' ')" \
    "start ser_a end ser_a start ser_b end ser_b " "T26 listed suites come last and never overlap"
assert_eq "$(head -n 3 "$TMPROOT/order" | cut -d' ' -f1 | sort -u)" "start" \
    "T26 control: the unlisted suites did overlap"
printf 'test_ghost.sh  gone\n' > "$d/serial_suites.txt"
out=$(bash "$d/run_all.sh" --jobs 2 2>&1); rc=$?
assert_eq "$rc" "2" "T26 a name that is not a suite is an error"
assert_contains "$out" "names undiscovered suite 'test_ghost.sh'" "T26 it names the entry"
printf 'test_ser_a.sh\n' > "$d/serial_suites.txt"
out=$(bash "$d/run_all.sh" --jobs 2 2>&1); rc=$?
assert_eq "$rc" "2" "T26 a missing reason is an error"
assert_contains "$out" "gives no reason for 'test_ser_a.sh'" "T26 it names the entry with no reason"
assert_eq "$(bash "$RUNNER" --jobs 2 --list 2>&1)" "$(bash "$RUNNER" --list 2>&1)" \
    "T26 the committed serial list names discovered suites, each with a reason"
for name in test_quiet_window.sh test_ir_run_result_reporting.sh; do
    if grep -q "^$name " "$SCRIPT_DIR/serial_suites.txt"; then ok "T26 $name runs alone"; else bad "T26 $name runs alone"; fi
done

echo "T27: four workers still name the suite that changed its checkout"
for kind in head branch file; do
    d=$(new_repo_sandbox "t27$kind")
    case "$kind" in
        head)   mutation='git -c user.email=t@example.invalid -c user.name=T commit -q --allow-empty -m moved' ;;
        branch) mutation='git checkout -q -b elsewhere' ;;
        file)   mutation='printf mutation >> tracked' ;;
    esac
    for name in a_beside c_beside d_beside; do
        printf '#!/usr/bin/env bash\nsleep 1\n' > "$d/test_$name.sh"
    done
    printf '#!/usr/bin/env bash\n%s\n' "$mutation" > "$d/test_b_mutator.sh"
    fixture_pass "$d" z_late
    commit_sandbox "$d"
    before="$(git -C "$d" rev-parse HEAD) $(git -C "$d" symbolic-ref HEAD) $(git -C "$d" status --porcelain)"
    out=$(bash "$d/run_all.sh" --jobs 4 2>&1); rc=$?
    assert_eq "$rc" "1" "T27 $kind: the run fails"
    assert_contains "$out" "FAIL  test_b_mutator.sh (mutated host worktree)" "T27 $kind: the culprit is named"
    assert_eq "$(annotation_of "$out")" \
        "::error title=fleet-tests failed suites::test_b_mutator.sh@host-worktree-mutation" \
        "T27 $kind: the annotation holds the culprit alone"
    assert_contains "$out" "PASS  test_a_beside.sh" "T27 $kind: a suite beside it finishes and is not blamed"
    assert_absent "$out" "RUN   test_z_late.sh" "T27 $kind: no further suite starts"
    after="$(git -C "$d" rev-parse HEAD) $(git -C "$d" symbolic-ref HEAD) $(git -C "$d" status --porcelain)"
    assert_eq "$after" "$before" "T27 $kind: the checkout the clones came from is untouched"
done

echo "T28: a change to the original checkout fails the run with no suite blamed"
d=$(new_repo_sandbox t28)
printf '#!/usr/bin/env bash\nprintf mutation >> "$ORIGINAL/tracked"\n' > "$d/test_escape.sh"
commit_sandbox "$d"
out=$(ORIGINAL="$d" bash "$d/run_all.sh" --jobs 2 2>&1); rc=$?
assert_eq "$rc" "1" "T28 the run fails"
assert_contains "$out" "PASS  test_escape.sh" "T28 its own clone is clean"
assert_eq "$(annotation_of "$out")" \
    "::error title=fleet-tests failed suites::run_all.sh@host-worktree-mutation" "T28 the runner names itself"

echo "T29: --suites runs exactly the named suites"
d=$(new_sandbox t29)
for name in alpha alpha_two beta; do fixture_pass "$d" "$name"; done
printf 'test_beta.sh\ntest_alpha.sh\n' > "$TMPROOT/chosen"
assert_eq "$(bash "$d/run_all.sh" --suites "$TMPROOT/chosen" --list | tr '\n' ' ')" "test_alpha.sh test_beta.sh " \
    "T29 names match whole filenames"
out=$(bash "$d/run_all.sh" --suites="$TMPROOT/chosen" 2>&1); rc=$?
assert_contains "$out" "2 suite(s) — 2 passed" "T29 the equals form runs them"
printf 'test_alpha.sh\ntest_alph.sh\n' > "$TMPROOT/chosen"
out=$(bash "$d/run_all.sh" --suites "$TMPROOT/chosen" 2>&1); rc=$?
assert_eq "$rc" "2" "T29 an undiscovered name is an error, never dropped"
assert_contains "$out" "names undiscovered suite 'test_alph.sh'" "T29 the name is given"
: > "$TMPROOT/chosen"
bash "$d/run_all.sh" --suites "$TMPROOT/chosen" >/dev/null 2>&1; rc=$?
assert_eq "$rc" "2" "T29 an empty list is an error, not a vacuous pass"
bash "$d/run_all.sh" --suites "$TMPROOT/absent" >/dev/null 2>&1; rc=$?
assert_eq "$rc" "2" "T29 a missing list is an error"
bash "$d/run_all.sh" --suites= >/dev/null 2>&1; rc=$?
assert_eq "$rc" "2" "T29 an empty --suites= is an error"

echo "T30: a stopped --jobs run stops its suites and removes its clones"
d=$(new_repo_sandbox t30)
mkdir "$TMPROOT/t30tmp"
printf '#!/usr/bin/env bash\nsleep 60 &\necho $! > "$PID_FILE.part"\nmv "$PID_FILE.part" "$PID_FILE"\nwait\n' > "$d/test_long.sh"
commit_sandbox "$d"
TMPDIR="$TMPROOT/t30tmp" PID_FILE="$TMPROOT/t30pid" bash "$d/run_all.sh" --jobs 2 >/dev/null 2>&1 &
runner_pid=$!
for _ in $(seq 1 100); do [[ -s "$TMPROOT/t30pid" ]] && break; sleep 0.1; done
kill -TERM "$runner_pid"
wait "$runner_pid"; rc=$?
assert_eq "$rc" "143" "T30 the exit status is the signal's"
long_pid=$(cat "$TMPROOT/t30pid" 2>/dev/null)
if [[ -n "$long_pid" ]] && ! kill -0 "$long_pid" 2>/dev/null; then
    ok "T30 the running suite's child is gone"
else
    bad "T30 the running suite's child is gone (pid '$long_pid')"
    [[ -n "$long_pid" ]] && kill "$long_pid" 2>/dev/null
fi
assert_eq "$(ls "$TMPROOT/t30tmp")" "" "T30 no clone is left behind"

left_under() { find "$1" -mindepth 1 | wc -l | tr -d ' '; }
new_dir() { mkdir -p "$1" && (cd "$1" && pwd -P); }

echo "T31: every suite starts with USERPROFILE on an empty directory of the runner's"
d=$(new_repo_sandbox t31)
caller_profile=$(new_dir "$TMPROOT/t31-caller")
run_tmp=$(new_dir "$TMPROOT/t31-tmp")
printf '%s\n' '#!/usr/bin/env bash' \
    'echo "EVIDENCE: profile=$USERPROFILE entries=$(find "$USERPROFILE" -mindepth 1 | wc -l | tr -d " ")"' \
    '[[ -d "$USERPROFILE" ]]' > "$d/test_probe.sh"
commit_sandbox "$d"
# The three launch arms (the external timeout, the pure-bash one, none), then
# the external one again from a worker's clone.
for arm in external fallback untimed clone; do
    case "$arm" in
        external) out=$(USERPROFILE="$caller_profile" TMPDIR="$run_tmp" bash "$d/run_all.sh" 2>&1); rc=$? ;;
        fallback) out=$(USERPROFILE="$caller_profile" TMPDIR="$run_tmp" RUN_ALL_NO_EXTERNAL_TIMEOUT=1 \
                        bash "$d/run_all.sh" 2>&1); rc=$? ;;
        untimed)  out=$(USERPROFILE="$caller_profile" TMPDIR="$run_tmp" bash "$d/run_all.sh" --timeout 0 2>&1); rc=$? ;;
        clone)    out=$(USERPROFILE="$caller_profile" TMPDIR="$run_tmp" bash "$d/run_all.sh" --jobs 2 2>&1); rc=$? ;;
    esac
    assert_eq "$rc" "0" "T31 $arm: the probe suite passes"
    assert_contains "$out" "EVIDENCE: profile=$run_tmp/run-all." \
        "T31 $arm: the directory is the runner's own, under TMPDIR"
    assert_contains "$out" " entries=0" "T31 $arm: ... and it starts empty"
    assert_absent "$out" "profile=$caller_profile" "T31 $arm: the caller's USERPROFILE never reaches a suite"
    assert_eq "$(left_under "$run_tmp")" "0" "T31 $arm: nothing is left under TMPDIR when the runner exits"
done
assert_eq "$(left_under "$caller_profile")" "0" "T31 the caller's profile directory gains nothing"

# A native-Windows Python takes `~` from USERPROFILE; every other Python takes
# it from HOME, which no fixture moves into the runner's directory.
echo "T32: ~ in a .py suite never lands in the caller's profile directory"
d=$(new_sandbox t32)
printf '%s\n' 'import os' \
    'real = os.path.realpath' \
    'profile, home = real(os.environ["USERPROFILE"]), real(os.path.expanduser("~"))' \
    'print("EVIDENCE: tilde_is_callers=%s tilde_is_profile=%s listed=%d" % (' \
    '    home == real(os.environ["CALLER_PROFILE"]), home == profile, len(os.listdir(profile))))' \
    > "$d/test_pyprobe.py"
out=$(USERPROFILE="$caller_profile" CALLER_PROFILE="$caller_profile" bash "$d/run_all.sh" 2>&1); rc=$?
want=False
[[ "$(python3 -c 'import sys; print(sys.platform)' | tr -d '\r')" != "win32" ]] || want=True
assert_eq "$rc" "0" "T32 the python probe passes"
assert_contains "$out" "EVIDENCE: tilde_is_callers=False tilde_is_profile=$want listed=0" \
    "T32 ~ is the runner's empty directory where USERPROFILE decides it, and the caller's nowhere"

echo "T33: a suite that leaves a file in its profile directory fails as a profile write"
d=$(new_repo_sandbox t33)
caller_profile=$(new_dir "$TMPROOT/t33-caller")
run_tmp=$(new_dir "$TMPROOT/t33-tmp")
printf '%s\n' '#!/usr/bin/env bash' 'mkdir -p "$USERPROFILE/.fleet/reconcile"' \
    'echo row > "$USERPROFILE/.fleet/reconcile/ledger.jsonl"' 'echo "writer output"' 'exit 0' \
    > "$d/test_a_writer.sh"
printf '%s\n' '#!/usr/bin/env bash' \
    'echo "EVIDENCE: entries=$(find "$USERPROFILE" -mindepth 1 | wc -l | tr -d " ")"' 'exit 0' \
    > "$d/test_b_after.sh"
printf '%s\n' '#!/usr/bin/env bash' ': > "$USERPROFILE/.hidden"' 'exit 3' > "$d/test_c_skipwriter.sh"
printf '%s\n' '#!/usr/bin/env bash' ': > "$USERPROFILE/plain"' 'echo "boom"' 'exit 1' > "$d/test_d_failwriter.sh"
# What a native tool does to a profile directory it has not seen before.
printf '%s\n' '#!/usr/bin/env bash' 'mkdir -p "$USERPROFILE/AppData/Roaming"' 'exit 0' > "$d/test_e_dirsonly.sh"
commit_sandbox "$d"
out=$(USERPROFILE="$caller_profile" TMPDIR="$run_tmp" bash "$d/run_all.sh" 2>&1); rc=$?
assert_eq "$rc" "1" "T33 a profile write fails the run"
assert_contains "$out" "FAIL  test_a_writer.sh (wrote into the profile directory)" \
    "T33 a suite that exits 0 fails as a profile write"
assert_contains "$out" "      | profile directory: .fleet/reconcile/ledger.jsonl" "T33 the written path is named"
assert_contains "$out" "      | writer output" "T33 the suite's output is echoed for triage"
after_pass=$(awk '/^PASS  test_b_after\.sh$/ { getline; print; exit }' <<<"$out")
assert_eq "$after_pass" "      | EVIDENCE: entries=0" "T33 the next suite starts with an empty directory of its own"
assert_contains "$out" "FAIL  test_c_skipwriter.sh (wrote into the profile directory)" \
    "T33 the skip status does not excuse a write, and a dotfile counts"
assert_contains "$out" "FAIL  test_d_failwriter.sh (wrote into the profile directory)" \
    "T33 a failing suite that wrote is reported as a write"
assert_eq "$(grep -c '^      | profile directory: \.fleet' <<<"$out")" "1" \
    "T33 the file is listed, not the directories on the way to it"
assert_contains "$out" "PASS  test_e_dirsonly.sh" "T33 a suite that left only directories passes"
assert_contains "$out" "5 suite(s) — 2 passed, 3 failed, 0 skipped" "T33 each write is one failure; the run goes on"
assert_contains "$out" \
    "::error title=fleet-tests failed suites::test_a_writer.sh@profile-write test_c_skipwriter.sh@profile-write test_d_failwriter.sh@profile-write" \
    "T33 a profile write has an identity of its own"
out_4=$(USERPROFILE="$caller_profile" TMPDIR="$run_tmp" bash "$d/run_all.sh" --jobs 4 2>&1); rc=$?
assert_eq "$rc" "1" "T33 a profile write fails a run of four workers"
assert_eq "$(result_lines "$out_4")" "$(result_lines "$out")" "T33 four workers blame the same suites"
assert_eq "$(annotation_of "$out_4")" "$(annotation_of "$out")" "T33 ... with the same annotation"
assert_contains "$out_4" "      | EVIDENCE: entries=0" "T33 a suite beside a writer sees an empty directory"
assert_eq "$(left_under "$caller_profile")" "0" "T33 no write reaches the caller's profile directory"
assert_eq "$(left_under "$run_tmp")" "0" "T33 the written files go with the runner's directory"

echo "T34: a suite that pins its own USERPROFILE is not a profile write"
d=$(new_sandbox t34)
own_profile=$(new_dir "$TMPROOT/t34-own")
printf '%s\n' '#!/usr/bin/env bash' "export USERPROFILE='$own_profile'" ': > "$USERPROFILE/mine"' 'exit 0' \
    > "$d/test_pinned.sh"
out=$(bash "$d/run_all.sh" 2>&1); rc=$?
assert_eq "$rc" "0" "T34 the run passes"
assert_eq "$(left_under "$own_profile")" "1" "T34 the write went to the suite's own directory"

summarize "run_all.sh tests"
