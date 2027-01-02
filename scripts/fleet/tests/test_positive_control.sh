#!/usr/bin/env bash
# Tests for fleet-positive-control: the two staged runs and the verdict drawn
# from them, the bash tally grammar, interpreter dispatch (.sh under bash, .py
# under python3), and the require_fleet_lib_dir guard's tree-wide adoption
# ratchet.
#
# A positive control stages a pre-fix tree and runs the new suite against it.
# Staging only the script under test leaves the fleet-* wrappers unable to
# find the fleet_*.py modules they dispatch to, so every invocation must
# abort on its own lib-dir preflight with no tally to copy into a PR body,
# rather than scoring the abort as an ordinary assertion failure.
#
# Purely local: no network, no ~/.fleet, no gh.

set -euo pipefail

SCRIPT_DIR=$(cd "$(dirname "$0")/.." && pwd)
source "$(dirname "$0")/lib_preflight.sh"
REPO_ROOT=$(cd "$SCRIPT_DIR/../.." && pwd)
WRAPPER="$SCRIPT_DIR/fleet-positive-control"
LIB_ASSERT="$SCRIPT_DIR/tests/lib_assert.sh"
LIB_PREFLIGHT="$SCRIPT_DIR/tests/lib_preflight.sh"

[[ -x "$WRAPPER" ]] || { echo "test setup: fleet-positive-control not found at $WRAPPER" >&2; exit 2; }

# shellcheck source=lib_assert.sh
source "$LIB_ASSERT"

TMPROOT=""
cleanup() {
    [[ -n "$TMPROOT" && -d "$TMPROOT" ]] && rm -rf "${TMPROOT:?}"
    return 0
}
trap cleanup EXIT

# The physical spelling, as git prints it. The symlinked one has its own case.
TMPROOT=$(cd "$(mktemp -d)" && pwd -P)
# shellcheck source=lib_hermetic.sh
source "$SCRIPT_DIR/tests/lib_hermetic.sh"
hermetic_poison_gh_env "$TMPROOT"

OUT=""
RC=0
run() { set +e; OUT=$("$@" 2>&1); RC=$?; set -e; }

# unpack_scripts <dir>: HEAD's scripts/fleet, unpacked into <dir> through a file.
# Never a pipe: macOS tar exits at the end-of-archive blocks, and a git still
# writing its padding dies of SIGPIPE, which pipefail turns into a suite abort.
unpack_scripts() {
    mkdir -p "$1"
    git -C "$REPO_ROOT" archive -o "$1.tar" HEAD scripts/fleet
    tar -x -f "$1.tar" -C "$1"
    rm -f "$1.tar"
}

# --- the guard: require_fleet_lib_dir ---------------------------------------
# Driven through a fresh bash that sources lib_assert with SCRIPT_DIR set, which
# exercises the preflight's SCRIPT_DIR belt against a tree other than its own
# location.
probe_guard() {
    local dir="$1" driver="$TMPROOT/driver.sh"
    cat > "$driver" <<DRIVER
set -euo pipefail
SCRIPT_DIR="$dir"
source "$LIB_ASSERT"
echo "REACHED-BODY"
summarize
DRIVER
    run bash "$driver"
}

echo "--- a partial stage (wrappers, no .py modules) aborts as a setup error ---"
PARTIAL="$TMPROOT/partial/scripts/fleet"
mkdir -p "$PARTIAL/tests"
cp "$SCRIPT_DIR/fleet-claim" "$PARTIAL/fleet-claim"
cp "$LIB_ASSERT" "$PARTIAL/tests/lib_assert.sh"
# lib_assert.sh sources lib_preflight.sh from beside itself, so a stage holding
# only the former is partial in a second, uninteresting way — stage both, so
# the missing-modules discriminator stays the thing under test.
cp "$LIB_PREFLIGHT" "$PARTIAL/tests/lib_preflight.sh"
probe_guard "$PARTIAL"
assert_eq "$RC" "2" "partial stage exits 2 (setup failure, not a result)"
assert_contains "$OUT" "test setup: incomplete fleet script tree" "the abort names itself as a setup failure"
assert_contains "$OUT" "fleet-positive-control" "the abort points at the wrapper that avoids this"
assert_absent "$OUT" "REACHED-BODY" "the suite body never runs on a partial stage"
# The whole point: no plausible-looking tally to copy into a PR body.
assert_absent "$OUT" "passed:" "a partial stage prints NO pass/fail tally"

echo "--- a complete stage runs normally ---"
COMPLETE="$TMPROOT/complete"
unpack_scripts "$COMPLETE"
probe_guard "$COMPLETE/scripts/fleet"
assert_eq "$RC" "0" "complete stage exits 0"
assert_contains "$OUT" "REACHED-BODY" "the suite body runs on a complete stage"

echo "--- a dir that is not a fleet script dir is left alone ---"
NOTFLEET="$TMPROOT/notfleet"
mkdir -p "$NOTFLEET"
touch "$NOTFLEET/some-file.txt"
probe_guard "$NOTFLEET"
assert_eq "$RC" "0" "non-fleet dir does not trip the guard"
assert_contains "$OUT" "REACHED-BODY" "non-fleet dir reaches the suite body"

echo "--- .py modules present with no wrappers is not a partial stage ---"
PYONLY="$TMPROOT/pyonly"
mkdir -p "$PYONLY"
touch "$PYONLY/fleet_branch_match.py"
probe_guard "$PYONLY"
assert_eq "$RC" "0" "modules-without-wrappers does not trip the guard"

echo "--- a stage carrying lib_assert.sh without lib_preflight.sh is a setup error ---"
HALF="$TMPROOT/halflib/scripts/fleet"
mkdir -p "$HALF/tests"
cp "$SCRIPT_DIR/fleet-claim" "$HALF/fleet-claim"
cp "$SCRIPT_DIR"/fleet_branch_match.py "$HALF/"
cp "$LIB_ASSERT" "$HALF/tests/lib_assert.sh"
cat > "$TMPROOT/halfdriver.sh" <<DRIVER
set -euo pipefail
source "$HALF/tests/lib_assert.sh"
echo "REACHED-BODY"
DRIVER
run bash "$TMPROOT/halfdriver.sh"
assert_eq "$RC" "2" "lib_assert without lib_preflight beside it exits 2"
assert_contains "$OUT" "lib_preflight.sh missing beside lib_assert.sh" "the abort names the missing half"
assert_absent "$OUT" "REACHED-BODY" "the driver body never runs"

# --- the guard reaches suites that reach it by neither route -----------------
# One suite per shape a SCRIPT_DIR-conditional guard inside lib_assert.sh could
# not see:
#
#   test_fleet_claim_model_gate.sh        never sources lib_assert.sh at all
#   test_fleet_queue_ingest_plan_race.sh  sources it two lines before assigning
#                                          SCRIPT_DIR
#
# A partial stage without the preflight prints a plausible-looking tally with
# nothing marking the run bogus, so the assertions below pin the abort AND the
# absence of any tally to copy.
echo "--- a partial stage aborts suites in both formerly-uncovered lanes ---"
LANE_COMPLETE="$TMPROOT/lanes-complete"
LANE_PARTIAL="$TMPROOT/lanes-partial"
unpack_scripts "$LANE_COMPLETE"
unpack_scripts "$LANE_PARTIAL"
rm -f "$LANE_PARTIAL"/scripts/fleet/fleet_*.py

for LANE_SUITE in test_fleet_claim_model_gate.sh test_fleet_queue_ingest_plan_race.sh; do
    run bash "$LANE_PARTIAL/scripts/fleet/tests/$LANE_SUITE"
    assert_eq "$RC" "2" "$LANE_SUITE: a partial stage exits 2, not a result"
    assert_contains "$OUT" "test setup: incomplete fleet script tree" "$LANE_SUITE: the abort names itself a setup failure"
    assert_absent "$OUT" "PASS:" "$LANE_SUITE: a partial stage prints NO tally"
    assert_absent "$OUT" "passed:" "$LANE_SUITE: ... in either tally spelling"
done

echo "--- a complete stage leaves both lanes running normally ---"
# The no-false-abort half. Only model-gate's tally is pinned: it is green on
# every host, whereas asserting a second suite's pass state here would couple
# this file to that suite's health rather than to the guard's behaviour.
run bash "$LANE_COMPLETE/scripts/fleet/tests/test_fleet_claim_model_gate.sh"
assert_eq "$RC" "0" "model-gate: a complete stage exits 0"
assert_absent "$OUT" "incomplete fleet script tree" "model-gate: the guard stays quiet on a complete stage"
assert_contains "$OUT" "FAIL: 0" "model-gate: a complete stage reports its truth tally"
assert_absent "$OUT" "PASS: 0" "model-gate: the truth tally is a real run, not an empty one"

run bash "$LANE_COMPLETE/scripts/fleet/tests/test_fleet_queue_ingest_plan_race.sh"
assert_absent "$OUT" "incomplete fleet script tree" "plan-race: the guard stays quiet on a complete stage"
assert_contains "$OUT" "9 passed, 0 failed" "plan-race: a complete stage reports its truth tally"

# --- the adoption ratchet ----------------------------------------------------
# A guard is worth exactly its reach, and an opt-in one reaches whoever
# remembered it: a suite that resolves a fleet-* wrapper without sourcing the
# preflight above it fails CI the same way a mis-staged run would.
#
# The hazard predicate matches any $VAR-rooted path resolving a fleet-* wrapper
# or fleet_*.py module, with intervening segments allowed. It is deliberately
# NOT anchored to "$SCRIPT_DIR/fleet-": the tree also carries
# $SCRIPT_DIR/../fleet-rules-sweep, so a matcher anchored to the dominant
# spelling rather than to the hazard itself would miss it.
HAZARD_RE='\$\{?[A-Za-z_][A-Za-z0-9_]*\}?[A-Za-z0-9_./-]*/fleet[-_]'
GUARD_RE='^[[:space:]]*(source|\.)[[:space:]].*lib_(preflight|assert)\.sh'

# preflight_adoption <file> — N/A | OK:<guard>:<hazard> | UNGUARDED:<hazard>
#                                 | LATE:<guard>:<hazard>
# Takes a path rather than scanning inline so the fixtures below can drive it
# directly: a ratchet with no positive control can go vacuous unnoticed, which
# is the same failure class as the hole it closes.
preflight_adoption() {
    local file="$1" hz gd
    hz=$(grep -nE "$HAZARD_RE" "$file" 2>/dev/null | head -1 | cut -d: -f1 || true)
    [[ -n "$hz" ]] || { echo "N/A"; return 0; }
    gd=$(grep -nE "$GUARD_RE" "$file" 2>/dev/null | head -1 | cut -d: -f1 || true)
    [[ -n "$gd" ]] || { echo "UNGUARDED:$hz"; return 0; }
    if (( gd < hz )); then echo "OK:$gd:$hz"; else echo "LATE:$gd:$hz"; fi
}

echo "--- the adoption ratchet's own positive control ---"
FIXDIR="$TMPROOT/ratchet"
mkdir -p "$FIXDIR"

cat > "$FIXDIR/unguarded.sh" <<'FIXTURE'
set -euo pipefail
SCRIPT_DIR=$(cd "$(dirname "$0")/.." && pwd)
FLEET_CLAIM="$SCRIPT_DIR/fleet-claim"
FIXTURE
assert_contains "$(preflight_adoption "$FIXDIR/unguarded.sh")" "UNGUARDED" \
    "a wrapper resolved with no preflight source anywhere is flagged"

# The spelling a $SCRIPT_DIR/fleet- anchored matcher would miss; it exists on
# master (test_fleet_rules_sweep.sh), so this is a live shape, not a hypothetical.
cat > "$FIXDIR/dotdot.sh" <<'FIXTURE'
set -euo pipefail
SCRIPT_DIR=$(cd "$(dirname "$0")" && pwd)
SWEEP="$SCRIPT_DIR/../fleet-rules-sweep"
FIXTURE
assert_contains "$(preflight_adoption "$FIXDIR/dotdot.sh")" "UNGUARDED" \
    "the \$SCRIPT_DIR/../fleet-* spelling is a hazard the ratchet sees"

cat > "$FIXDIR/late.sh" <<'FIXTURE'
set -euo pipefail
SCRIPT_DIR=$(cd "$(dirname "$0")/.." && pwd)
FLEET_CLAIM="$SCRIPT_DIR/fleet-claim"
source "$(dirname "$0")/lib_preflight.sh"
FIXTURE
assert_contains "$(preflight_adoption "$FIXDIR/late.sh")" "LATE" \
    "a preflight source BELOW the wrapper reference is flagged, not accepted"

cat > "$FIXDIR/adopted.sh" <<'FIXTURE'
set -euo pipefail
SCRIPT_DIR=$(cd "$(dirname "$0")/.." && pwd)
source "$(dirname "$0")/lib_preflight.sh"
FLEET_CLAIM="$SCRIPT_DIR/fleet-claim"
FIXTURE
assert_contains "$(preflight_adoption "$FIXDIR/adopted.sh")" "OK" \
    "the adopted shape passes — the ratchet is not flagging everything"

cat > "$FIXDIR/viaassert.sh" <<'FIXTURE'
set -euo pipefail
SCRIPT_DIR=$(cd "$(dirname "$0")/.." && pwd)
source "$(dirname "$0")/lib_assert.sh"
FLEET_CLAIM="$SCRIPT_DIR/fleet-claim"
FIXTURE
assert_contains "$(preflight_adoption "$FIXDIR/viaassert.sh")" "OK" \
    "sourcing lib_assert.sh above the reference satisfies it too (it pulls the preflight in)"

cat > "$FIXDIR/nohazard.sh" <<'FIXTURE'
set -euo pipefail
echo "this suite resolves no wrapper at all"
FIXTURE
assert_eq "$(preflight_adoption "$FIXDIR/nohazard.sh")" "N/A" \
    "a suite that resolves no wrapper is out of the ratchet's domain"

echo "--- every hazard-bearing suite in the tree has adopted the preflight ---"
UNADOPTED=()
for f in "$SCRIPT_DIR"/tests/test_*.sh; do
    VERDICT=$(preflight_adoption "$f")
    case "$VERDICT" in
        "N/A"|OK:*) ;;
        *) UNADOPTED+=("$(basename "$f") $VERDICT") ;;
    esac
done
if (( ${#UNADOPTED[@]} == 0 )); then
    ok "no suite resolves a fleet-* wrapper without the preflight above it"
else
    bad "no suite resolves a fleet-* wrapper without the preflight above it"
    echo "        add: source \"\$(dirname \"\$0\")/lib_preflight.sh\" after the SCRIPT_DIR assignment"
    printf '        %s\n' "${UNADOPTED[@]}"
fi

# --- the wrapper: fleet-positive-control ------------------------------------
echo "--- usage errors exit 2 ---"
run "$WRAPPER"
assert_eq "$RC" "2" "no arguments exits 2"
assert_contains "$OUT" "usage:" "no arguments prints usage"

run "$WRAPPER" "$SCRIPT_DIR/tests/test_positive_control.sh"
assert_eq "$RC" "2" "a missing ref exits 2"

run "$WRAPPER" "$TMPROOT/does-not-exist.sh" HEAD
assert_eq "$RC" "2" "a missing test file exits 2"
assert_contains "$OUT" "test file not found" "the missing-file error names the cause"

run "$WRAPPER" "$SCRIPT_DIR/tests/test_positive_control.sh" "definitely-not-a-ref-2713"
assert_eq "$RC" "2" "an unresolvable ref exits 2"
assert_contains "$OUT" "not a commit-ish" "the bad-ref error names the cause"

run "$WRAPPER" "$SCRIPT_DIR/tests/test_positive_control.sh" HEAD --bogus-flag
assert_eq "$RC" "2" "an unrecognized option is rejected, not ignored"
assert_contains "$OUT" "unknown option" "the rejected option names itself"

# Both spellings of --include reject an empty value identically — a diverging
# equals arm would let `--include=$UNSET_VAR` slip an empty string past
# downstream guards. scripts/fleet's CLAUDE.md makes this a standing rule.
run "$WRAPPER" "$SCRIPT_DIR/tests/test_positive_control.sh" HEAD --include
assert_eq "$RC" "2" "--include with no pathspec exits 2"
assert_contains "$OUT" "needs a pathspec" "the space form names the missing value"

run "$WRAPPER" "$SCRIPT_DIR/tests/test_positive_control.sh" HEAD --include=
assert_eq "$RC" "2" "--include= with an empty pathspec exits 2"
assert_contains "$OUT" "needs a pathspec" "the equals form names the missing value"

# --- the fixture repository ---------------------------------------------------
# The wrapper controls whichever repository it is run from, so the fixtures get
# a small one of their own: staging it costs nothing, and no fixture is written
# into the live tree. Each suite below is untracked there, which is the real
# new-test/old-code flow: the ref does not hold it, the working tree does.
#
# It stays under mktemp's own directory. On native Windows that is an MSYS mount
# point, which git and the shell spell differently, so every verdict below also
# shows the wrapper finding the suite inside its repository.
FIX="$TMPROOT/fixture"
FIX_TESTS="$FIX/scripts/fleet/tests"
mkdir -p "$FIX_TESTS" "$FIX/docs/agents" "$FIX/.github/workflows"
cp "$LIB_ASSERT" "$LIB_PREFLIGHT" "$FIX_TESTS/"
# The preflight calls fleet-* files with no module beside them a partial stage.
echo 'VALUE = 1' > "$FIX/scripts/fleet/fleet_fixture.py"
echo 'print("subject ran")' > "$FIX/scripts/subject.py"
echo '{"edges": []}' > "$FIX/docs/agents/fleet-state-machine.json"
echo 'A fixture document.' > "$FIX/docs/agents/FLEET.md"
echo 'name: one' > "$FIX/.github/workflows/one.yml"
fix_git() { git -C "$FIX" -c user.name=fixture -c user.email=fixture@invalid "$@"; }
fix_git init -q
fix_git add -A
fix_git commit -q -m "first"
echo 'name: two' > "$FIX/.github/workflows/two.yml"
fix_git add -A
fix_git commit -q -m "second"

# control <wrapper-arg>... — the wrapper, run from inside the fixture repo.
control() {
    set +e
    OUT=$(cd "$FIX" && "$WRAPPER" "$@" 2>&1)
    RC=$?
    set -e
}

echo "--- a suite that cannot distinguish the ref is reported VACUOUS ---"
VAC="$FIX_TESTS/test_zz_tmp_vacuous_2713.sh"
cat > "$VAC" <<'FIXTURE'
#!/usr/bin/env bash
set -euo pipefail
SCRIPT_DIR=$(cd "$(dirname "$0")/.." && pwd)
source "$(dirname "$0")/lib_assert.sh"
assert_eq "a" "a" "a tautology holds on any ref"
summarize
FIXTURE
chmod +x "$VAC"
control "$VAC" HEAD
assert_eq "$RC" "1" "a vacuous suite exits 1"
assert_contains "$OUT" "VACUOUS" "the vacuous verdict names itself"

echo "--- the suite is placed by the repository that holds it ---"
set +e
OUT=$(cd "$FIX/docs" && GIT_DIR="$FIX/.git" GIT_WORK_TREE="$FIX" \
    "$WRAPPER" "../scripts/fleet/tests/$(basename "$VAC")" HEAD 2>&1)
RC=$?
set -e
assert_eq "$RC" "1" "a relative path from a subdirectory reaches a verdict with GIT_DIR exported"

TOP_SUITE="$FIX/test_zz_tmp_top.sh"
printf 'echo "PASS: 1  FAIL: 0"\n' > "$TOP_SUITE"
control "$TOP_SUITE" HEAD
assert_eq "$RC" "1" "a suite at the top of the repo reaches a verdict"
rm -f "$TOP_SUITE"

# refused_as_outside <suite> <label>
refused_as_outside() {
    control "$1" HEAD
    assert_eq "$RC" "2" "$2 is refused"
    assert_contains "$OUT" "test file is outside the repo: $1" "... as outside the repo"
    assert_absent "$OUT" "  staged " "... before anything is staged"
}
mkdir -p "$TMPROOT/no-repo" "$FIX-sibling" "$FIX/nested"
git init -q "$FIX-sibling"
git init -q "$FIX/nested"
for dir in "$TMPROOT/no-repo" "$FIX-sibling" "$FIX/nested"; do cp "$VAC" "$dir/test_x.sh"; done
refused_as_outside "$TMPROOT/no-repo/test_x.sh" "a suite in no repository"
refused_as_outside "$FIX-sibling/test_x.sh" "a suite in a repository whose path starts with this one's"
refused_as_outside "$FIX/nested/test_x.sh" "a suite in another repository inside this one"
rm -rf "${FIX:?}/nested"

# A git that answers everything but the prefix lookup.
NO_PREFIX_BIN="$TMPROOT/no-prefix-bin"
mkdir -p "$NO_PREFIX_BIN"
cat > "$NO_PREFIX_BIN/git" <<STUB
#!/usr/bin/env bash
for arg in "\$@"; do [[ "\$arg" != --show-prefix ]] || exit 128; done
exec "$(command -v git)" "\$@"
STUB
chmod +x "$NO_PREFIX_BIN/git"
PATH="$NO_PREFIX_BIN:$PATH" control "$VAC" HEAD
assert_eq "$RC" "2" "a failed prefix lookup is a setup failure, not a verdict"
assert_contains "$OUT" "git cannot place the test file in the repo: $VAC" "... and names the suite"
assert_absent "$OUT" "  staged " "... before anything is staged"
rm -f "$VAC"

echo "--- a suite that does distinguish the ref is reported MEANINGFUL ---"
# The discriminator is an UNTRACKED marker: a ref's stage holds only tracked
# content, so it cannot contain the marker for any ref, while the working
# tree's stage does. That models "a file the fix adds" without asking what the
# ref happens to hold.
MEANMARK="$FIX/scripts/fleet/fleet-zz-tmp-added-by-fix-2713"
: > "$MEANMARK"
MEAN="$FIX_TESTS/test_zz_tmp_meaningful_2713.sh"
cat > "$MEAN" <<'FIXTURE'
#!/usr/bin/env bash
set -euo pipefail
SCRIPT_DIR=$(cd "$(dirname "$0")/.." && pwd)
source "$(dirname "$0")/lib_assert.sh"
if [[ -f "$SCRIPT_DIR/fleet-zz-tmp-added-by-fix-2713" ]]; then
    ok "the file the fix adds is present in this tree"
else
    bad "the file the fix adds is present in this tree"
fi
assert_eq "kept" "kept" "a non-regression assertion that holds on both refs"
summarize
FIXTURE
chmod +x "$MEAN"
control "$MEAN" HEAD
assert_eq "$RC" "0" "a meaningful suite exits 0"
assert_contains "$OUT" "MEANINGFUL: 1 of 2 cases fail only at HEAD" "the verdict reports the real counts"
assert_contains "$OUT" "(1 + 0 + 0 + 0 + 1 = 2, the full suite.)" "the PR-body line shows its own arithmetic"
assert_contains "$OUT" "For the PR body's test plan:" "the wrapper emits a copy-pasteable line"
rm -f "$MEAN" "$MEANMARK"

echo "--- --minimal stages scripts/fleet plus each --include ---"
# The marker gives each suite one case that tells the trees apart, so a run that
# reaches a verdict is MEANINGFUL with a count of exactly one.
FIXMARK="$FIX/scripts/fleet/fleet-zz-tmp-fixed"
: > "$FIXMARK"

# new_suite <name> — a fixture suite from stdin; prints its path.
new_suite() {
    local path="$FIX_TESTS/$1"
    cat > "$path"
    chmod +x "$path"
    printf '%s' "$path"
}

# The bash fixtures' shared opening: ROOT, the assert helpers, and planted(),
# the one case that only the fix makes pass.
FIXTURE_HEAD='#!/usr/bin/env bash
set -euo pipefail
SCRIPT_DIR=$(cd "$(dirname "$0")/.." && pwd)
ROOT=$(cd "$SCRIPT_DIR/../.." && pwd)
source "$(dirname "$0")/lib_assert.sh"
planted() { if [[ -f "$SCRIPT_DIR/fleet-zz-tmp-fixed" ]]; then ok "$1"; else bad "$1"; fi; }'

SUBJECT_SUITE=$(new_suite test_zz_subject.sh <<FIXTURE
$FIXTURE_HEAD
assert_contains "\$(python3 "\$ROOT/scripts/subject.py" 2>&1 || true)" "subject ran" "the subject runs"
planted "the fix is present"
summarize
FIXTURE
)
DATA_SUITE=$(new_suite test_zz_data.sh <<FIXTURE
$FIXTURE_HEAD
if [[ -f "\$ROOT/docs/agents/FLEET.md" ]]; then ok "has docs/agents/FLEET.md"; else bad "has docs/agents/FLEET.md"; fi
planted "the fix is present"
summarize
FIXTURE
)
WORKFLOW_SUITE=$(new_suite test_zz_workflow.py <<'FIXTURE'
import unittest
from pathlib import Path

FLEET = Path(__file__).parent.parent


class Control(unittest.TestCase):
    def test_reads_the_workflow(self):
        self.assertIn("one", (FLEET / "../../.github/workflows/one.yml").read_text())

    def test_the_fix_is_present(self):
        self.assertTrue((FLEET / "fleet-zz-tmp-fixed").is_file())


unittest.main()
FIXTURE
)

ln -s "$FIX" "$TMPROOT/link" 2>/dev/null || true
if [[ -L "$TMPROOT/link" ]]; then
    control "$TMPROOT/link/scripts/fleet/tests/test_zz_data.sh" HEAD
    assert_eq "$RC" "0" "a suite named through a symlink is inside the repo"
fi

# unstaged_case <label> <suite> <path> — the refusal, then the run it prescribes.
unstaged_case() {
    local label="$1" suite="$2" path="$3" line
    control "$suite" HEAD --minimal
    assert_eq "$RC" "2" "$label left off the stage is a setup failure"
    assert_contains "$OUT" "      $path" "$label: the refusal names the path"
    assert_contains "$OUT" "--minimal --include $path" "$label: ... and the --include to add"
    assert_absent "$OUT" "For the PR body" "$label: no line to paste"
    assert_absent "$OUT" "MEANINGFUL" "$label: no verdict"

    line=$(grep -F "fleet-positive-control ${suite#"$FIX"/} " <<<"$OUT" | tail -1 || true)
    local -a argv=()
    read -r -a argv <<<"$line"
    control "${argv[@]:1}"
    assert_eq "$RC" "0" "$label: the printed line reaches a verdict"
    assert_contains "$OUT" "MEANINGFUL: 1 of 2 cases fail only at HEAD" "$label: ... and only the planted case counts"
    assert_contains "$OUT" "staged only scripts/fleet + $path" "$label: the run reports what it staged"
}
unstaged_case "a scripts/ subject" "$SUBJECT_SUITE" "scripts/subject.py"
unstaged_case "a data file" "$DATA_SUITE" "docs/agents/FLEET.md"
unstaged_case "a workflow file" "$WORKFLOW_SUITE" ".github/workflows/one.yml"

# The equals arm must reach the same staged tree, not merely be accepted.
control "$DATA_SUITE" HEAD --minimal "--include=docs/agents/FLEET.md"
assert_eq "$RC" "0" "--include=<pathspec> runs the suite"
assert_contains "$OUT" "MEANINGFUL: 1 of 2 cases fail only at HEAD" "--include=<pathspec> stages the outside path identically"

control "$DATA_SUITE" HEAD --include docs/agents/FLEET.md
assert_eq "$RC" "0" "--include without --minimal is accepted"
assert_contains "$OUT" "staged the whole tree at HEAD" "... and adds nothing to the whole tree"
for minimal in "" --minimal; do
    control "$DATA_SUITE" HEAD ${minimal:+"$minimal"} --include docs/no-such-file
    assert_eq "$RC" "2" "an --include matching nothing at the ref is rejected ${minimal:-without --minimal}"
    assert_contains "$OUT" "matches: docs/no-such-file" "... and named"
done

echo "--- the whole tree is staged without being told ---"
READS_SUITE=$(new_suite test_zz_reads.sh <<FIXTURE
$FIXTURE_HEAD
assert_eq "\$(python3 "\$ROOT/scripts/subject.py")" "subject ran" "a scripts/ subject"
assert_contains "\$(cat "\$ROOT/docs/agents/fleet-state-machine.json")" "edges" "the state machine"
assert_eq "\$(ls "\$ROOT/.github/workflows" | wc -l | tr -d ' ')" "2" "the workflows"
assert_contains "\$(git -C "\$ROOT" ls-files)" "docs/agents/FLEET.md" "git ls-files"
planted "the fix is present"
summarize
FIXTURE
)
control "$READS_SUITE" HEAD
assert_eq "$RC" "0" "a suite reading outside scripts/fleet reaches a verdict with no flags"
assert_contains "$OUT" "MEANINGFUL: 1 of 5 cases fail only at HEAD" "every path it reads is on the stage"
assert_contains "$OUT" "        the fix is present" "the planted case is the one named"

echo "--- a suite that fails alike on both trees is not coverage ---"
# One case fails on an empty glob and the rest skip, and nothing names a path.
GLOB_SUITE=$(new_suite test_zz_glob.py <<'FIXTURE'
import unittest
from pathlib import Path


class Control(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        root = Path(__file__).resolve().parents[3]
        cls.workflows = sorted(path.name for path in root.glob(".github/workflows/*.yml"))

    def test_every_workflow_is_known(self):
        self.assertEqual(len(self.workflows), 2)

    def test_one(self):
        if not self.workflows:
            self.skipTest("no workflows")

    def test_two(self):
        if not self.workflows:
            self.skipTest("no workflows")


unittest.main()
FIXTURE
)
control "$GLOB_SUITE" HEAD --minimal
assert_eq "$RC" "1" "identical failing sets are VACUOUS"
assert_contains "$OUT" "VACUOUS: none of 3 cases" "the vacuous verdict counts the whole suite"
assert_contains "$OUT" "fails on the working tree too: 1" "the shared failure is under its own heading"
assert_absent "$OUT" "MEANINGFUL" "a shared failure is never called coverage"

# The stage root and temp names differ between the runs of one failure.
NAMES_SUITE=$(new_suite test_zz_names.sh <<FIXTURE
$FIXTURE_HEAD
T=\${TMPDIR:-/tmp}
OWN=\$(mktemp -u "\$T/own-prefix.XXXXXX")
bad "reads \$ROOT/docs/agents/FLEET.md"
bad "writes \$(mktemp -u)"
bad "writes \$OWN/out"
bad "error \"could not copy /srv/input to \$OWN/out\""
bad "finds nothing in \$T"
mktemp --version > /dev/null 2>&1 || true
DIR=\$(mktemp -d)
trap 'rmdir "\$DIR"' EXIT
bad "resolves \$(cd "\$DIR" && pwd -P)/out"
bad "converts \$(cygpath -m "\$DIR" 2>/dev/null || printf '%s' "\$DIR")/out"
bad "completes \$(cd "\$DIR" && printf '%s/%s' "\$PWD" "\$(mktemp -u relative.XXXXXX)")/out"
summarize
FIXTURE
)
control "$NAMES_SUITE" HEAD
assert_eq "$RC" "1" "names that differ only in a stage or temp path match"
assert_contains "$OUT" "fails on the working tree too: 8" "... all eight"

# The stage's own name, `old` or `new`, is what differs between the runs.
OUTSIDE_SUITE=$(new_suite test_zz_outside.sh <<FIXTURE
$FIXTURE_HEAD
T=\${TMPDIR:-/tmp}
bad "reads /mirror\$T/own.\${ROOT##*/}/out"
bad "reads \"/srv/a\\\\\" b=\$T/own.\${ROOT##*/}/out\""
MADE=\$(mktemp -u "\$T/made.XXXXXX")
bad "copies to /srv/data/\${MADE##*/}/out"
bad "moves to \$(cd "\$T" && mktemp -u relative.XXXXXX)/out"
summarize
FIXTURE
)
control "$OUTSIDE_SUITE" HEAD
assert_eq "$RC" "2" "names that differ in a path holding the temp root's text do not match"
for stage in "at the ref: old" "on the working tree: new"; do
    own="own.${stage#*: }/out"
    assert_contains "$OUT" "only ${stage%: *}: reads /mirror${TMPDIR:-/tmp}/$own" "... and the refusal gives the full name (${stage#*: })"
    assert_contains "$OUT" "only ${stage%: *}: reads \"/srv/a\\\" b=${TMPDIR:-/tmp}/$own\"" "... the quoted one too (${stage#*: })"
    copied="only ${stage%: *}: copies to /srv/data/made\.[A-Za-z0-9]{6}/out"
    assert_eq "$(grep -cE "$copied" <<< "$OUT" || true)" "1" "... and a temp file's name under another directory (${stage#*: })"
    moved="only ${stage%: *}: moves to relative\.[A-Za-z0-9]{6}/out"
    assert_eq "$(grep -cE "$moved" <<< "$OUT" || true)" "1" "... and a relative one (${stage#*: })"
done

# Two assertions, one failing on each tree, that differ only in the template or
# the call that made the temp name.
TEMPLATES_SUITE=$(new_suite test_zz_templates.sh <<FIXTURE
$FIXTURE_HEAD
DATA=\$(mktemp -d "\${TMPDIR:-/tmp}/fixture-data.XXXXXX")
trap 'rm -rf "\$DATA"' EXIT
ALPHA=\$(mktemp -u "\$DATA/alpha.XXXXXX")
BETA=\$(mktemp -u "\$DATA/beta.XXXXXX")
ONE=\$(mktemp -u)
TWO=\$(mktemp -u)
planted "writes \$ALPHA/out"
planted "writes \$ONE/out"
if [[ -f "\$SCRIPT_DIR/fleet-zz-tmp-fixed" ]]; then bad "writes \$BETA/out"; bad "writes \$TWO/out"
else ok "writes \$BETA/out"; ok "writes \$TWO/out"; fi
summarize
FIXTURE
)
control "$TEMPLATES_SUITE" HEAD
assert_eq "$RC" "2" "two assertions on two temp names are not one shared failure"
assert_absent "$OUT" "VACUOUS" "... so there is no verdict"
for only in "at the ref: writes .*/alpha\.<tmp>/out" "at the ref: writes .*/tmp\.<tmp 1 of 2>/out" \
    "on the working tree: writes .*/beta\.<tmp>/out" "on the working tree: writes .*/tmp\.<tmp 2 of 2>/out"; do
    assert_eq "$(grep -c "only $only" <<< "$OUT" || true)" "1" "the refusal lists: $only"
done

echo "--- a name that changes from run to run is refused, not counted ---"
# None of these names comes from the `mktemp` on the suite's PATH.
UNSTABLE_SUITE=$(new_suite test_zz_unstable.sh <<FIXTURE
$FIXTURE_HEAD
T=\${TMPDIR:-/tmp}
MKTEMP=\$(PATH=/usr/bin:/bin; command -v mktemp)
bad "writes \$("\$MKTEMP" -u "\$T/explicit.XXXXXX")/out"
bad "asks for \$T/own-\$\$/out"
bad "reads \$(python3 -c 'import tempfile; print(tempfile.mktemp())' | tr -d '\r')"
bad "fails the same way in every run"
summarize
FIXTURE
)
control "$UNSTABLE_SUITE" HEAD
assert_eq "$RC" "2" "a shared failure whose name varies is a setup failure"
assert_absent "$OUT" "MEANINGFUL" "... and is never called coverage"
for unstable in "writes " "asks for " "reads "; do
    assert_contains "$OUT" "only at the ref: $unstable" "the case '$unstable...' is named for the ref"
    assert_contains "$OUT" "only on the working tree: $unstable" "... and for the working tree"
done
assert_absent "$OUT" "only at the ref: fails the same way" "a case that matches is not"

# One assertion fails on both trees and its name varies at the ref alone.
HALF_STABLE_SUITE=$(new_suite test_zz_half_stable.sh <<FIXTURE
$FIXTURE_HEAD
if [[ -f "\$SCRIPT_DIR/fleet-zz-tmp-fixed" ]]; then bad "write check (stable)"
else bad "write check (\$\$)"; fi
summarize
FIXTURE
)
control "$HALF_STABLE_SUITE" HEAD
assert_eq "$RC" "2" "a name that varies at the ref alone is a setup failure too"
assert_absent "$OUT" "MEANINGFUL" "... and is never called coverage"

# The comparator alone. In a name, STAGE is each run's stage root, NAME text
# that differs between the runs, and MADE the last component of what
# `mktemp -d "/tmp/made by.XXXXXX"` gave out. INNER is the same for a file made in
# that directory, ROOTED for one made in the stage, and BARE for what
# `mktemp bare.XXXXXX` gave out in /srv/work.
COMPARE_DIR="$TMPROOT/compare"
mkdir -p "$COMPARE_DIR"
printf '/stage/old\n' > "$COMPARE_DIR/old.roots"
printf '/stage/new\n' > "$COMPARE_DIR/new.roots"
# write_made <side> <generated characters> — the record of those four calls, on a
# host where `pwd`, `pwd -P` and cygpath each spell /tmp in their own way.
write_made() {
    local made="made by.$2"
    printf '%s\t%s\t%s\t%s\t%s\n' \
        "/tmp/$made" /tmp /private/tmp C:/msys64/tmp "/tmp/made by.XXXXXX" \
        "/tmp/$made/in.$2" "/tmp/$made" "/private/tmp/$made" "C:/msys64/tmp/$made" "/tmp/$made/in.XXXXXX" \
        "/stage/$1/own.$2" "/stage/$1" "/stage/$1" "" "/stage/$1/own.XXXXXX" \
        "bare.$2" /srv/work /srv/work "" bare.XXXXXX \
        > "$COMPARE_DIR/$1.made"
}
write_made old x1Y2z3
write_made new p4Q5r6
# compare_names <name>... — runs that each fail every one of the names.
compare_names() {
    local name
    : > "$COMPARE_DIR/old.out"
    : > "$COMPARE_DIR/new.out"
    for name in "$@"; do
        name="  FAIL: $name"
        sed 's#STAGE#/stage/old#g; s#NAME#ownaaa#g; s#MADE#made by.x1Y2z3#g; s#INNER#in.x1Y2z3#g; s#ROOTED#own.x1Y2z3#g; s#BARE#bare.x1Y2z3#g' <<< "$name" >> "$COMPARE_DIR/old.out"
        sed 's#STAGE#/stage/new#g; s#NAME#ownbbb#g; s#MADE#made by.p4Q5r6#g; s#INNER#in.p4Q5r6#g; s#ROOTED#own.p4Q5r6#g; s#BARE#bare.p4Q5r6#g' <<< "$name" >> "$COMPARE_DIR/new.out"
    done
    run python3 "$SCRIPT_DIR/fleet_control_compare.py" compare --kind bash \
        --old-output "$COMPARE_DIR/old.out" --old-roots "$COMPARE_DIR/old.roots" --old-tally "$#,$#,0" \
        --new-output "$COMPARE_DIR/new.out" --new-roots "$COMPARE_DIR/new.roots" --new-tally "$#,$#,0" \
        --old-made "$COMPARE_DIR/old.made" --new-made "$COMPARE_DIR/new.made"
}
# The absolute path of what mktemp made is known in every spelling, and in a path
# built on it.
MATCHING=(
    'writes /tmp/MADE/out'
    'writes /private/tmp/MADE/out'
    'writes C:/msys64/tmp/MADE/out'
    'writes C:\msys64\tmp\MADE\out'
    'writes /c/msys64/tmp/MADE/out'
    'writes "/tmp/MADE"'
    'runs --out=/tmp/MADE/out'
    'error "could not copy /srv/input to /tmp/MADE/out"'
    'writes /tmp/MADE-cache/out'
    'writes /tmp/MADE/INNER/out'
    'writes C:\msys64\tmp\MADE\INNER'
    'writes STAGE/ROOTED/out'
    'writes /srv/work/BARE/out'
    'reads STAGE/docs'
)
compare_names "${MATCHING[@]}"
for line in "${MATCHING[@]}"; do
    line=${line//MADE/made by.<tmp>} line=${line//INNER/in.<tmp>} line=${line//ROOTED/own.<tmp>}
    line=${line//BARE/bare.<tmp>}
    assert_contains "$OUT" "both ${line//STAGE/<stage>}" "$line matches"
done
# None of these is the absolute path of something mktemp made, whatever text it
# shares with one.
DISTINCT=(
    'writes /srv/data/MADE/out'
    'writes D:/msys64/tmp/MADE/out'
    'writes C:/tmp/MADE/out'
    'writes ../tmp/MADE/out'
    'writes /mirror/tmp/MADE/out'
    'writes /var//tmp/MADE/out'
    'writes C:/work/output=/tmp/MADE/out'
    'writes "C:/work/My output=/tmp/MADE/out"'
    'writes "/srv/a\" b=/tmp/MADE/out"'
    'writes /srv/a\ /tmp/MADE/out'
    'writes /tmp/other/INNER/out'
    'writes /tmp/MADEx/out'
    'writes /tmp/xMADE/out'
    'writes MADE/out'
    'writes BARE/out'
    'writes ./BARE/out'
    'writes data/BARE/out'
    'writes /srv/data/BARE/out'
    'writes /srv/data/NAME/out'
    'writes /srv/tmp.srcsNAME/out'
    'writes /srv/tmpv1NAME/out'
    'writes /tmp/NAME/out'
    'writes /var//tmp/NAME/out'
    'writes C:/work/output=/tmp/NAME/out'
    'writes "C:/work/My output=/tmp/NAME/out"'
    'writes "/srv/a\" b=/tmp/NAME/out"'
    'writes STAGE/tmp/NAME'
)
compare_names "${DISTINCT[@]}"
for line in "${DISTINCT[@]}"; do
    kept=${line//NAME/ownaaa} kept=${kept//STAGE/<stage>} kept=${kept//INNER/in.x1Y2z3} kept=${kept//BARE/bare.x1Y2z3}
    assert_contains "$OUT" "only at the ref: ${kept//MADE/made by.x1Y2z3}" "$line keeps its full path"
    kept=${line//NAME/ownbbb} kept=${kept//STAGE/<stage>} kept=${kept//INNER/in.p4Q5r6} kept=${kept//BARE/bare.p4Q5r6}
    assert_contains "$OUT" "only on the working tree: ${kept//MADE/made by.p4Q5r6}" "... in both runs"
done

# label_of <name> [<mktemp argument>...] — what stands in a case for a name that
# mktemp gave out in /tmp.
label_of() {
    python3 - "$SCRIPT_DIR" "$@" <<'PY' | tr -d '\r'
import sys

sys.path.insert(0, sys.argv[1])
from fleet_control_compare import Volatile

made, *args = sys.argv[2:]
record = "\t".join([f"/tmp/{made}", "/tmp", "/tmp", "", *args])
print(Volatile([], record).mask(f"/tmp/{made}").removeprefix("/tmp/"))
PY
}
assert_eq "$(label_of alpha.x1Y2z3 -d alpha.XXXXXX)" "alpha.<tmp>" "the template's fixed text stays"
assert_eq "$(label_of alpha.x1Y2z3.log alpha.XXXXXX.log)" "alpha.<tmp>.log" "... after the generated characters too"
assert_eq "$(label_of alpha.x1Y2z3.log --suffix=.log alpha.XXXXXX)" "alpha.<tmp>.log" "... and from --suffix=<text>"
assert_eq "$(label_of alpha.x1Y2z3.log --suffix .log alpha.XXXXXX)" "alpha.<tmp>.log" "... and from --suffix <text>"
assert_eq "$(label_of tmp.x1Y2z3a4B5 -d)" "tmp.<tmp>" "a name made without a template"
assert_eq "$(label_of tmp.x1Y2z3a4B5 -p XXX)" "tmp.<tmp>" "... in a directory that reads like one"
assert_eq "$(label_of alpha.x1Y2z3a4 -d -t alpha)" "alpha<tmp>" "BSD -t <prefix>"
assert_eq "$(label_of alpha.XXXXXX.x1Y2z3a4 -t alpha.XXXXXX)" "alpha.XXXXXX<tmp>" "BSD -t <template>"
assert_eq "$(label_of alpha.x1Y2z3 -talpha)" "alpha.x1Y2z3" "a name no argument accounts for is not masked"

echo "--- the result separates the kinds ---"
KINDS_SUITE=$(new_suite test_zz_kinds.py <<'FIXTURE'
import unittest
from pathlib import Path

FIXED = (Path(__file__).parent.parent / "fleet-zz-tmp-fixed").is_file()


class Control(unittest.TestCase):
    def test_fixed_one(self):
        self.assertTrue(FIXED)

    def test_fixed_two(self):
        self.assertTrue(FIXED)

    def test_broken_everywhere(self):
        self.fail(f"a reason that differs: {FIXED}")

    @unittest.skip("never runs")
    def test_skipped(self):
        pass

    def test_passes(self):
        pass


unittest.main()
FIXTURE
)
control "$KINDS_SUITE" HEAD
assert_eq "$RC" "0" "a mixed suite is meaningful"
assert_contains "$OUT" "MEANINGFUL: 2 of 5 cases fail only at HEAD" "coverage is the ref-only cases"
assert_contains "$OUT" "fails on the working tree too: 1" "the shared failure is separate"
assert_contains "$OUT" "could not run at HEAD" "cases that could not run have a heading"
assert_contains "$(grep 'skipped at' <<<"$OUT" || true)" ": 1" "the skip is separate"
assert_contains "$OUT" "fails **2** of 5 cases" "the PR-body line carries the ref-only count"

KINDS_BASH=$(new_suite test_zz_kinds.sh <<FIXTURE
$FIXTURE_HEAD
planted "one name, twice"
planted "one name, twice"
bad "one name, twice"
bad "broken everywhere"
ok "kept"
summarize
FIXTURE
)
control "$KINDS_BASH" HEAD
assert_eq "$RC" "0" "a bash suite red on both trees still reaches a verdict"
assert_contains "$OUT" "MEANINGFUL: 2 of 5 cases fail only at HEAD" "a repeated name is counted, not collapsed"

SUBTESTS_SUITE=$(new_suite test_zz_subtests.py <<'FIXTURE'
import unittest
from pathlib import Path

FIXED = (Path(__file__).parent.parent / "fleet-zz-tmp-fixed").is_file()


class Control(unittest.TestCase):
    def test_table(self):
        for row in range(4):
            with self.subTest("row (of four)", row=row):
                self.assertTrue(FIXED)

    def test_passes(self):
        pass


unittest.main()
FIXTURE
)
control "$SUBTESTS_SUITE" HEAD
assert_eq "$RC" "0" "a suite with failing subtests is meaningful"
assert_contains "$OUT" "FAILED (failures=4)" "unittest itself counts four failures"
assert_contains "$OUT" "MEANINGFUL: 1 of 2 cases fail only at HEAD" "one method's subtests are one case"

echo "--- a case that could not run is not coverage ---"
IMPORT_SUITE=$(new_suite test_zz_import.py <<'FIXTURE'
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).parent.parent))
import fleet_zz_added_by_fix


class Control(unittest.TestCase):
    def test_value(self):
        self.assertEqual(fleet_zz_added_by_fix.VALUE, 2)


unittest.main()
FIXTURE
)
echo 'VALUE = 2' > "$FIX/scripts/fleet/fleet_zz_added_by_fix.py"
control "$IMPORT_SUITE" HEAD
assert_eq "$RC" "0" "a module that does not import at the ref counts as the ref failing"
assert_contains "$OUT" "MEANINGFUL: the suite could not be imported at HEAD" "... and says why"
assert_contains "$OUT" "ModuleNotFoundError: No module named 'fleet_zz_added_by_fix'" \
    "... quoting the exception"
assert_contains "$OUT" "No per-case count" "... claiming no per-case count"
assert_contains "$OUT" "For the PR body" "... with a line to paste"
assert_absent "$OUT" "fails only at HEAD" "... and no kinds"

# import_control <label> <module-level line> [<line appended to fleet_fixture.py>]
import_control() {
    local label="$1" line="$2" added="${3:-}" suite
    suite=$(new_suite test_zz_at_import.py <<FIXTURE
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).parent.parent))
import fleet_fixture

$line


class Control(unittest.TestCase):
    def test_passes(self):
        pass


unittest.main()
FIXTURE
)
    [[ -z "$added" ]] || echo "$added" >> "$FIX/scripts/fleet/fleet_fixture.py"
    control "$suite" HEAD
    fix_git checkout -q -- scripts/fleet/fleet_fixture.py
    rm -f "$suite"
}

import_control "attribute" "ADDED = fleet_fixture.ADDED" "ADDED = 1"
assert_eq "$RC" "0" "a symbol only the fix adds, read at import, is the ref failing"
assert_contains "$OUT" "AttributeError: module 'fleet_fixture' has no attribute 'ADDED'" \
    "... quoting the attribute"

import_control "name" "from fleet_fixture import ADDED" "ADDED = 1"
assert_eq "$RC" "0" "a name only the fix adds is the ref failing"
assert_contains "$OUT" "ImportError: cannot import name 'ADDED'" "... quoting the name"
assert_contains "$OUT" "<stage>/scripts/fleet/fleet_fixture.py" "... with the stage path masked"

import_control "other error" "if not hasattr(fleet_fixture, 'ADDED'): raise RuntimeError('old')" \
    "ADDED = 1"
assert_eq "$RC" "2" "any other exception at import is still a setup failure"
assert_contains "$OUT" "printed no tally at HEAD" "... on the stage it names"
assert_absent "$OUT" "For the PR body" "... with no line to paste"

import_control "shared abort" "ADDED = fleet_fixture.ADDED"
assert_eq "$RC" "2" "an abort both runs share is a setup failure"
assert_contains "$OUT" "printed no tally on the working tree" "... named on the working tree"

FAILING_AFTER=$(new_suite test_zz_import_then_fails.py <<'FIXTURE'
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).parent.parent))
import fleet_zz_added_by_fix


class Control(unittest.TestCase):
    def test_value(self):
        self.assertEqual(fleet_zz_added_by_fix.VALUE, 3)


unittest.main()
FIXTURE
)
control "$FAILING_AFTER" HEAD
assert_eq "$RC" "2" "an import abort is not coverage while the working tree fails"
assert_contains "$OUT" "the working tree does not pass" "... and says so"
assert_absent "$OUT" "For the PR body" "... with no line to paste"

CLASS_SUITE=$(new_suite test_zz_class.py <<'FIXTURE'
import unittest
from pathlib import Path

FIXED = (Path(__file__).parent.parent / "fleet-zz-tmp-fixed").is_file()


class NeedsTheFix(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        if not FIXED:
            raise RuntimeError("nothing to load")

    def test_one(self):
        pass

    def test_two(self):
        pass


class Control(unittest.TestCase):
    def test_passes(self):
        pass


unittest.main()
FIXTURE
)
control "$CLASS_SUITE" HEAD
assert_eq "$RC" "2" "a class fixture that raises at the ref is a setup failure"
assert_contains "$(grep 'could not run at HEAD' <<<"$OUT" || true)" ": 2" "the cases behind it could not run"
assert_contains "$OUT" "fails only at HEAD" "the kinds are still printed"
assert_absent "$OUT" "For the PR body" "there is no line to paste"

UNNAMED_SUITE=$(new_suite test_zz_unnamed.sh <<FIXTURE
$FIXTURE_HEAD
planted "the fix is present"
echo "  BAD: broken everywhere"; FAIL=\$((FAIL + 1))
summarize
FIXTURE
)
control "$UNNAMED_SUITE" HEAD
assert_eq "$RC" "2" "failures that cannot be matched by name are a setup failure"
assert_contains "$OUT" "cannot be matched by name" "... that says so"

FEWER_SUITE=$(new_suite test_zz_fewer.sh <<FIXTURE
$FIXTURE_HEAD
ok "kept"
[[ -f "\$SCRIPT_DIR/fleet-zz-tmp-fixed" ]] || bad "reported only when it fails"
summarize
FIXTURE
)
control "$FEWER_SUITE" HEAD
assert_eq "$RC" "2" "a failure the working tree never ran is a setup failure"
assert_contains "$OUT" "did not run on the working tree: 1" "... under its own heading"
assert_contains "$OUT" "the working tree ran 1 fewer case(s) than HEAD" "... and the diagnostic says why"
assert_absent "$OUT" "For the PR body" "... with no line to paste"

FEWER_MIXED=$(new_suite test_zz_fewer_mixed.sh <<FIXTURE
$FIXTURE_HEAD
planted "the fix is present"
planted "the fix is present here too"
[[ -f "\$SCRIPT_DIR/fleet-zz-tmp-fixed" ]] || bad "reported only when it fails"
summarize
FIXTURE
)
control "$FEWER_MIXED" HEAD
assert_eq "$RC" "0" "failures beyond the cases the working tree did not run are coverage"
assert_contains "$OUT" "MEANINGFUL: 2 of 3 cases fail only at HEAD" "... and only those are counted"
assert_contains "$OUT" "(2 + 0 + 1 + 0 + 0 = 3, the full suite.)" "... with the missing case in the arithmetic"

FEWER_CLASS=$(new_suite test_zz_fewer_class.py <<'FIXTURE'
import unittest
from pathlib import Path

FIXED = (Path(__file__).parent.parent / "fleet-zz-tmp-fixed").is_file()


class BreaksWithTheFix(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        if FIXED:
            raise RuntimeError("nothing to load")

    def test_one(self):
        self.fail("at the ref")

    def test_two(self):
        self.fail("at the ref")


class Control(unittest.TestCase):
    def test_passes(self):
        pass


unittest.main()
FIXTURE
)
control "$FEWER_CLASS" HEAD
assert_eq "$RC" "2" "a class fixture that raises on the working tree is a setup failure"
assert_contains "$OUT" "did not run on the working tree: 2" "... for each case behind it"
assert_absent "$OUT" "For the PR body" "... with no line to paste"

# mixed_suite <name> — classes from stdin beside one case only the fix makes
# pass and one that always passes.
mixed_suite() {
    {
        cat <<'FIXTURE'
import unittest
from pathlib import Path

FIXED = (Path(__file__).parent.parent / "fleet-zz-tmp-fixed").is_file()


class Control(unittest.TestCase):
    def test_fixed(self):
        self.assertTrue(FIXED)

    def test_passes(self):
        pass


class TwoCases(unittest.TestCase):
    def test_one(self):
        pass

    def test_two(self):
        pass


FIXTURE
        cat
        printf '\n\nunittest.main()\n'
    } | new_suite "$1"
}

SETUP_MIXED=$(mixed_suite test_zz_setup_mixed.py <<'FIXTURE'
class NeedsTheFix(TwoCases):
    @classmethod
    def setUpClass(cls):
        if not FIXED:
            raise RuntimeError("nothing to load")
FIXTURE
)
control "$SETUP_MIXED" HEAD
assert_eq "$RC" "0" "a setUpClass that raises at the ref does not void a failure beside it"
assert_contains "$OUT" "Ran 4 tests" "unittest leaves the cases behind it out of the ref's total"
assert_contains "$OUT" "(1 + 0 + 2 + 0 + 3 = 6, the full suite.)" "the kinds add up to the working tree's total"

TEARDOWN_MIXED=$(mixed_suite test_zz_teardown_mixed.py <<'FIXTURE'
class NeedsTheFix(TwoCases):
    @classmethod
    def tearDownClass(cls):
        if not FIXED:
            raise RuntimeError("nothing to unload")
FIXTURE
)
control "$TEARDOWN_MIXED" HEAD
assert_eq "$RC" "0" "a tearDownClass that raises at the ref does not void a failure beside it"
assert_contains "$OUT" "(1 + 0 + 0 + 0 + 5 = 6, the full suite.)" "the cases before it ran, so none is added"

TEARDOWN_ALONE=$(new_suite test_zz_teardown_alone.py <<'FIXTURE'
import unittest
from pathlib import Path

FIXED = (Path(__file__).parent.parent / "fleet-zz-tmp-fixed").is_file()


class Control(unittest.TestCase):
    @classmethod
    def tearDownClass(cls):
        if not FIXED:
            raise RuntimeError("nothing to unload")

    def test_passes(self):
        pass


unittest.main()
FIXTURE
)
control "$TEARDOWN_ALONE" HEAD
assert_eq "$RC" "2" "a teardown that raises with no failing case is a setup failure"
assert_contains "$OUT" "the teardown of __main__.Control raised only at the ref" "... that names the class"
assert_absent "$OUT" "VACUOUS" "... and is not called vacuous"

SETUP_BOTH=$(mixed_suite test_zz_setup_both.py <<'FIXTURE'
class BrokenEverywhere(TwoCases):
    @classmethod
    def setUpClass(cls):
        raise RuntimeError("nothing to load")
FIXTURE
)
control "$SETUP_BOTH" HEAD
assert_eq "$RC" "0" "a setUpClass that raises on both trees takes nothing off the ref-only count"
assert_contains "$OUT" "did not run on the working tree: 0" "... since the ref did not run its cases either"
assert_contains "$OUT" "(1 + 0 + 1 + 0 + 3 = 5, the full suite.)" "... and it is one case that could not run"

# The totals agree here, so only the names show which cases the tree never ran.
SETUP_SWAP=$(mixed_suite test_zz_setup_swap.py <<'FIXTURE'
class NeedsTheFix(TwoCases):
    @classmethod
    def setUpClass(cls):
        if not FIXED:
            raise RuntimeError("nothing to load")


class BreaksWithTheFix(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        if FIXED:
            raise RuntimeError("nothing to load")

    def test_one(self):
        self.fail("at the ref")

    def test_two(self):
        self.fail("at the ref")
FIXTURE
)
control "$SETUP_SWAP" HEAD
assert_eq "$RC" "0" "two classes hidden on opposite trees leave the real failure counted"
assert_contains "$OUT" "MEANINGFUL: 1 of 8 cases fail only at HEAD" "... and not the failures the tree never ran"
assert_contains "$OUT" "(1 + 0 + 4 + 0 + 3 = 8, the full suite.)" "... with both hidden pairs in the arithmetic"

NEWTALLY_SUITE=$(new_suite test_zz_newtally.sh <<FIXTURE
$FIXTURE_HEAD
if [[ -f "\$SCRIPT_DIR/fleet-zz-tmp-fixed" ]]; then echo "stopping early"; exit 3; fi
bad "a failure at the ref"
summarize
FIXTURE
)
control "$NEWTALLY_SUITE" HEAD
assert_eq "$RC" "2" "no tally on the working tree is a setup failure too"
assert_contains "$OUT" "printed no tally on the working tree" "the diagnostic names that stage"

echo "--- neither run touches the caller's tree ---"
WHERE_LOG="$TMPROOT/where.log"
: > "$WHERE_LOG"
WHERE_SUITE=$(new_suite test_zz_where.sh <<FIXTURE
$FIXTURE_HEAD
{ pwd -P; git rev-parse --show-toplevel; } >> "$WHERE_LOG"
assert_eq "\$(pwd -P)" "\$(git rev-parse --show-toplevel)/scripts/fleet/tests" "cwd is the suite's own directory"
assert_eq "\$(git rev-parse --show-toplevel)" "\$ROOT" "git's root is the suite's own root"
assert_eq "\$(git remote)" "" "the stage has no remote"
echo stray > "\$ROOT/stray-from-suite"
git rm -q --cached docs/agents/FLEET.md 2>/dev/null || git -C "\$ROOT" rm -q --cached docs/agents/FLEET.md
planted "the fix is present"
summarize
FIXTURE
)
before=$(fix_git status --porcelain; fix_git worktree list)
control "$WHERE_SUITE" HEAD
assert_contains "$OUT" "MEANINGFUL: 1 of 4 cases fail only at HEAD" "cwd and git root are the stage's in both runs"
assert_eq "$(sort -u "$WHERE_LOG" | wc -l | tr -d ' ')" "4" "the two runs used two different stages"
assert_absent "$(cat "$WHERE_LOG")" "$(cd "$FIX" && pwd -P)" "neither run saw the caller's tree"
assert_eq "$(fix_git status --porcelain; fix_git worktree list)" "$before" "the caller's status and worktrees are unchanged"
assert_eq "$(while IFS= read -r dir; do [[ ! -e "$dir" ]] || echo "$dir"; done < "$WHERE_LOG")" "" "both stages are removed"
fix_git checkout -q HEAD -- .

echo "--- each run gets an empty profile directory, never the caller's ---"
CALLER_PROFILE="$TMPROOT/caller-profile"
mkdir -p "$CALLER_PROFILE"
PROFILE_LOG="$TMPROOT/profile.log"
PROFILE_COUNTS="$TMPROOT/profile.counts"
: > "$PROFILE_LOG"
: > "$PROFILE_COUNTS"
# Only the ref's run writes a file there, as a suite does ahead of the fix for
# such a write. Both runs leave an empty directory tree, as a native tool can.
PROFILE_SUITE=$(new_suite test_zz_profile.sh <<FIXTURE
$FIXTURE_HEAD
echo "\$USERPROFILE" >> "$PROFILE_LOG"
find "\$USERPROFILE" -mindepth 1 | wc -l | tr -d ' ' >> "$PROFILE_COUNTS"
mkdir -p "\$USERPROFILE/AppData/Roaming"
[[ -f "\$SCRIPT_DIR/fleet-zz-tmp-fixed" ]] || echo row > "\$USERPROFILE/ledger.jsonl"
planted "the fix is present"
summarize
FIXTURE
)
set +e
OUT=$(cd "$FIX" && USERPROFILE="$CALLER_PROFILE" "$WRAPPER" "$PROFILE_SUITE" HEAD 2>&1)
RC=$?
set -e
assert_eq "$RC" "0" "a write into the profile directory leaves the exit status alone"
assert_contains "$OUT" "MEANINGFUL: 1 of 1 cases fail only at HEAD" "... and the tally"
assert_eq "$(sort -u "$PROFILE_COUNTS")" "0" "both runs start with an empty profile directory"
assert_eq "$(sort -u "$PROFILE_LOG" | wc -l | tr -d ' ')" "2" "each run has a profile directory of its own"
assert_absent "$(cat "$PROFILE_LOG")" "$CALLER_PROFILE" "neither run saw the caller's profile directory"
assert_eq "$(find "$CALLER_PROFILE" -mindepth 1 | wc -l | tr -d ' ')" "0" "the caller's profile directory gains nothing"
assert_contains "$OUT" "note: the suite wrote into its profile directory at HEAD" "the run that wrote is named"
assert_contains "$OUT" "      ledger.jsonl" "... with the file it wrote"
assert_absent "$OUT" "AppData" "a directory is not listed as a write"
assert_absent "$OUT" "its profile directory on the working tree" "a run that left only directories gets no note"
assert_eq "$(while IFS= read -r dir; do [[ ! -e "$dir" ]] || echo "$dir"; done < "$PROFILE_LOG")" "" "both profile directories are removed"

echo "--- the working-tree stage carries uncommitted state ---"
STATE_SUITE=$(new_suite test_zz_state.sh <<FIXTURE
$FIXTURE_HEAD
if [[ -e "\$ROOT/docs/agents/FLEET.md" ]]; then bad "deletion"; else ok "deletion"; fi
assert_eq "\$(cat "\$ROOT/scripts/subject.py")" "changed" "modification"
assert_contains "\$(git -C "\$ROOT" ls-files)" "docs/added" "a staged addition is in the index"
assert_absent "\$(git -C "\$ROOT" ls-files)" "fleet-zz-tmp-fixed" "an untracked file is not"
summarize
FIXTURE
)
rm -f "$FIX/docs/agents/FLEET.md"
echo changed > "$FIX/scripts/subject.py"
echo added > "$FIX/docs/added"
fix_git add docs/added
control "$STATE_SUITE" HEAD
assert_eq "$RC" "0" "a suite green only on the uncommitted tree is meaningful"
assert_contains "$OUT" "MEANINGFUL: 3 of 4 cases fail only at HEAD" "deletion, modification and staged addition all reach the stage"
fix_git rm -q -f docs/added
fix_git checkout -q HEAD -- .

echo "--- a staged rename reaches the working-tree stage's index ---"
fix_git config diff.renames copies
fix_git mv scripts/subject.py docs/renamed.py
assert_contains "$(fix_git status --short)" "R  scripts/subject.py -> docs/renamed.py" "git reads the fixture as a rename"
RENAME_SUITE=$(new_suite test_zz_rename.sh <<FIXTURE
$FIXTURE_HEAD
if [[ -e "\$ROOT/scripts/subject.py" ]]; then bad "the old path is gone"; else ok "the old path is gone"; fi
if [[ -f "\$ROOT/docs/renamed.py" ]]; then ok "the new path is there"; else bad "the new path is there"; fi
assert_eq "\$(git -C "\$ROOT" ls-files -s)" "$(fix_git ls-files -s)" "the index is the caller's"
assert_eq "kept" "kept" "holds on both"
summarize
FIXTURE
)
control "$RENAME_SUITE" HEAD
assert_eq "$RC" "0" "a suite green only on the staged rename is meaningful"
assert_contains "$OUT" "MEANINGFUL: 3 of 4 cases fail only at HEAD" "both paths and the whole index reach the stage"
fix_git config --unset diff.renames
fix_git rm -q -f docs/renamed.py
fix_git checkout -q HEAD -- .

echo "--- a depth-1 clone can be controlled ---"
git clone -q --depth 1 "file://$FIX" "$TMPROOT/shallow"
cp "$READS_SUITE" "$TMPROOT/shallow/scripts/fleet/tests/"
: > "$TMPROOT/shallow/scripts/fleet/fleet-zz-tmp-fixed"
set +e
OUT=$(cd "$TMPROOT/shallow" && "$WRAPPER" scripts/fleet/tests/test_zz_reads.sh HEAD 2>&1); RC=$?
set -e
assert_eq "$RC" "0" "a shallow clone stages both trees"
assert_contains "$OUT" "MEANINGFUL: 1 of 5 cases fail only at HEAD" "... with the same verdict"

echo "--- a signal stops the suite and removes the stages ---"
SIGNAL_TMP="$TMPROOT/signal-tmp"
SIGNAL_PID="$TMPROOT/signal.pid"
mkdir -p "$SIGNAL_TMP"
SIGNAL_SUITE=$(new_suite test_zz_signal.sh <<FIXTURE
echo \$\$ > "$SIGNAL_PID.new" && mv "$SIGNAL_PID.new" "$SIGNAL_PID"
sleep 60
FIXTURE
)
(cd "$FIX" && TMPDIR="$SIGNAL_TMP" exec "$WRAPPER" "$SIGNAL_SUITE" HEAD) > /dev/null 2>&1 &
WRAPPER_PID=$!
for _ in $(seq 1 300); do [[ ! -f "$SIGNAL_PID" ]] || break; sleep 0.1; done
SIGNAL_STAGES=$(ls -A "$SIGNAL_TMP")
kill -TERM "$WRAPPER_PID" 2>/dev/null || true
RC=0
wait "$WRAPPER_PID" || RC=$?
assert_eq "$RC" "143" "the wrapper exits with the signal's status"
assert_contains "$SIGNAL_STAGES" "fleet-control." "the stages were made under TMPDIR"
assert_eq "$(ls -A "$SIGNAL_TMP")" "" "no stage is left behind"
if [[ -f "$SIGNAL_PID" ]] && ! kill -0 "$(cat "$SIGNAL_PID")" 2>/dev/null; then
    ok "the suite was started, and stopped"
else
    bad "the suite was started, and stopped"
fi
rm -f "$FIX_TESTS"/test_zz_* "$FIXMARK" "$FIX/scripts/fleet/fleet_zz_added_by_fix.py"

echo "--- the live repository is staged whole and left alone ---"
# Other sessions add worktrees to a shared clone at any time, so the worktree
# check looks only for one under this run's own temp directory.
LIVE_TMP="$TMPROOT/live-tmp"
mkdir -p "$LIVE_TMP"
before=$(git -C "$REPO_ROOT" status --porcelain)
run env TMPDIR="$LIVE_TMP" "$WRAPPER" "$SCRIPT_DIR/tests/test_no_bare_bash_argv.py" HEAD
assert_eq "$RC" "1" "a suite already green at HEAD is VACUOUS against it"
assert_contains "$OUT" "fails on the working tree too: 0" "... and green on both stages"
assert_eq "$(git -C "$REPO_ROOT" status --porcelain)" "$before" "its status is unchanged"
assert_absent "$(git -C "$REPO_ROOT" worktree list)" "$LIVE_TMP" "no stage is registered as its worktree"
assert_eq "$(ls -A "$LIVE_TMP")" "" "... or left on disk"

echo "--- a lib_* helper the ref lacks is staged beside the suite ---"
# The helper is untracked, so no ref can hold it: without the copy-over the
# suite dies sourcing it and prints no tally. A helper the ref already carries
# (lib_assert.sh) must stay at the ref's version, so it is never listed.
HELPER="$FIX_TESTS/lib_zz_tmp_helper_2713.sh"
echo 'zz_helper_says() { echo "from the new helper"; }' > "$HELPER"
USES="$FIX_TESTS/test_zz_tmp_uses_helper_2713.sh"
cat > "$USES" <<'FIXTURE'
#!/usr/bin/env bash
set -euo pipefail
SCRIPT_DIR=$(cd "$(dirname "$0")/.." && pwd)
source "$(dirname "$0")/lib_assert.sh"
source "$(dirname "$0")/lib_zz_tmp_helper_2713.sh"
assert_eq "$(zz_helper_says)" "from the new helper" "the new helper is sourceable"
if [[ -f "$SCRIPT_DIR/fleet-zz-tmp-helper-mark-2713" ]]; then ok "fixed"; else bad "fixed"; fi
summarize
FIXTURE
chmod +x "$USES"
HELPMARK="$FIX/scripts/fleet/fleet-zz-tmp-helper-mark-2713"
: > "$HELPMARK"
control "$USES" HEAD
assert_eq "$RC" "0" "a suite sourcing a helper the ref lacks reaches a verdict"
assert_contains "$OUT" "MEANINGFUL: 1 of 2 cases fail only at HEAD" "the staged helper is the working tree's"
assert_contains "$OUT" "plus the working tree's scripts/fleet/tests/lib_zz_tmp_helper_2713.sh (absent at HEAD" \
    "the run names the helper it copied"
assert_absent "$(grep 'plus the working tree' <<<"$OUT" || true)" "lib_assert.sh" \
    "a helper the ref carries is not copied over"
rm -f "$USES" "$HELPER" "$HELPMARK"

echo "--- a suite that aborts before summarize is a setup failure, not a result ---"
NOTALLY="$FIX_TESTS/test_zz_tmp_notally_2713.sh"
cat > "$NOTALLY" <<'FIXTURE'
#!/usr/bin/env bash
set -euo pipefail
echo "dying before any tally"
exit 3
FIXTURE
chmod +x "$NOTALLY"
control "$NOTALLY" HEAD
assert_eq "$RC" "2" "no tally exits 2 rather than inventing a result"
assert_contains "$OUT" "printed no tally" "the no-tally error names the cause"
rm -f "$NOTALLY"

# --- interpreter dispatch: .sh under bash, .py under python3 ---------------
echo "--- a .py suite runs under python3 and reports a real verdict ---"
# Same untracked-marker discriminator as the bash MEANINGFUL fixture.
PYMARK="$FIX/scripts/fleet/fleet-zz-tmp-added-by-fix-2848"
: > "$PYMARK"
PYMEAN="$FIX_TESTS/test_zz_tmp_meaningful_2848.py"
cat > "$PYMEAN" <<'FIXTURE'
"""A docstring whose first prose line carries (parentheses) and "quotes".

That is the shape the shell choked on when this file was exec'd rather than
handed to python3 — the #2848 symptom, reproduced deliberately.
"""
import unittest
from pathlib import Path

_FLEET = Path(__file__).parent.parent


class Control(unittest.TestCase):
    def test_marker_the_fix_adds_is_present(self):
        self.assertTrue((_FLEET / "fleet-zz-tmp-added-by-fix-2848").is_file())

    def test_non_regression_holds_on_both_refs(self):
        self.assertEqual("kept", "kept")


unittest.main()
FIXTURE
control "$PYMEAN" HEAD
assert_eq "$RC" "0" "a meaningful .py suite exits 0"
assert_contains "$OUT" "Ran 2 tests" "the suite reaches python3 rather than the shell"
assert_absent "$OUT" "syntax error" "the shell never interprets the Python file (#2848)"
assert_contains "$OUT" "MEANINGFUL: 1 of 2 cases fail only at HEAD" "unittest's trailer is parsed into real counts"
assert_contains "$OUT" "(1 + 0 + 0 + 0 + 1 = 2, the full suite.)" "the PR-body line shows its own arithmetic"
rm -f "$PYMEAN" "$PYMARK"

echo "--- a .py suite that cannot distinguish the ref is reported VACUOUS ---"
PYVAC="$FIX_TESTS/test_zz_tmp_vacuous_2848.py"
cat > "$PYVAC" <<'FIXTURE'
import unittest


class Control(unittest.TestCase):
    def test_tautology_holds_on_any_ref(self):
        self.assertEqual("a", "a")


unittest.main()
FIXTURE
control "$PYVAC" HEAD
assert_eq "$RC" "1" "a vacuous .py suite exits 1"
assert_contains "$OUT" "VACUOUS" "the vacuous verdict names itself"
rm -f "$PYVAC"

echo "--- unittest's tally: errors are failures, skips and expected failures are not ---"
: > "$PYMARK"
PYMIX="$FIX_TESTS/test_zz_tmp_tally_2848.py"
cat > "$PYMIX" <<'FIXTURE'
import unittest
from pathlib import Path

FIXED = (Path(__file__).parent.parent / "fleet-zz-tmp-added-by-fix-2848").is_file()


class Control(unittest.TestCase):
    def test_pass_a(self):
        self.assertTrue(True)

    def test_pass_b(self):
        self.assertTrue(True)

    def test_plain_failure(self):
        self.assertTrue(FIXED)

    def test_error(self):
        if not FIXED:
            raise RuntimeError("an exception distinguishes the trees too")

    @unittest.skip("a skip neither passed nor failed")
    def test_skipped(self):
        pass

    @unittest.expectedFailure
    def test_expected_failure(self):
        self.assertEqual(1, 2)


unittest.main()
FIXTURE
control "$PYMIX" HEAD
# 6 ran: 1 failure + 1 error = 2 fail, 1 skip, and 3 pass (2 clean + the
# expected failure). `expected failures=` ends in the same word as `failures=`,
# so a needle without the wrapper's anchor scores that expected one as real.
assert_contains "$OUT" "MEANINGFUL: 2 of 6 cases fail only at HEAD" "an error counts with the failures, an expected failure does not"
assert_contains "$OUT" "(2 + 0 + 0 + 1 + 3 = 6, the full suite.)" "the PR-body line accounts for the skip instead of calling it a pass"
rm -f "$PYMIX"

echo "--- unittest's tally: an unexpected success counts with the failures ---"
PYUNEXP="$FIX_TESTS/test_zz_tmp_unexpected_2848.py"
cat > "$PYUNEXP" <<'FIXTURE'
import unittest
from pathlib import Path

FIXED = (Path(__file__).parent.parent / "fleet-zz-tmp-added-by-fix-2848").is_file()


class Control(unittest.TestCase):
    def test_pass(self):
        self.assertTrue(True)

    def test_plain_failure(self):
        self.assertTrue(FIXED)

    @unittest.expectedFailure
    def test_unexpectedly_passes(self):
        self.assertFalse(FIXED)


unittest.main()
FIXTURE
control "$PYUNEXP" HEAD
# 3 ran: 1 plain failure + 1 unexpected success (an expectedFailure test that
# passed anyway — a real distinction between the trees) = 2 fail, 1 pass.
# Exercises the `unittest_count 'unexpected successes' ...` branch.
assert_contains "$OUT" "MEANINGFUL: 2 of 3 cases fail only at HEAD" "an unexpected success counts with the failures"
rm -f "$PYUNEXP" "$PYMARK"

echo "--- a suite that runs zero assertions is a setup failure, not VACUOUS ---"
PYEMPTY="$FIX_TESTS/test_zz_tmp_empty_2848.py"
cat > "$PYEMPTY" <<'FIXTURE'
import unittest

unittest.main()
FIXTURE
control "$PYEMPTY" HEAD
assert_eq "$RC" "2" "zero assertions exits 2 rather than reporting a verdict"
assert_contains "$OUT" "reported 0 assertions" "the empty-run error names the cause"
assert_absent "$OUT" "VACUOUS" "an empty run never claims the suite failed to distinguish the refs"
rm -f "$PYEMPTY"

echo "--- the no-tally diagnostic names the interpreter it used ---"
PYABORT="$FIX_TESTS/test_zz_tmp_abort_2848.py"
cat > "$PYABORT" <<'FIXTURE'
import this_module_does_not_exist_2848

print(this_module_does_not_exist_2848)
FIXTURE
control "$PYABORT" HEAD
assert_eq "$RC" "2" "a .py suite that aborts before summarizing exits 2"
assert_contains "$OUT" "Ran as: python3" "the diagnostic names the interpreter, so a dispatch fault is legible"
assert_contains "$OUT" "an import or syntax error" "the diagnostic lists the causes rather than pinning it on staging"
rm -f "$PYABORT"

echo "--- an unsupported suite type names itself, not the staging ---"
WEIRD="$FIX_TESTS/test_zz_tmp_unsupported_2848.rb"
echo 'puts "never reached"' > "$WEIRD"
control "$WEIRD" HEAD
assert_eq "$RC" "2" "an unsupported suite type exits 2"
assert_contains "$OUT" "unsupported suite type" "the error names the suite type as the cause"
# The refusal lands before staging, so staging cannot be misread as the culprit.
assert_absent "$OUT" "  staged " "the refusal comes before staging, so staging is never implicated"
rm -f "$WEIRD"

# --- the bash tally grammar --------------------------------------------------
# `--parse-tally` is the single executor of the accepted tally grammar, shared
# with the population ratchet in test_suite_tally_forms.sh so there is one copy.
#
# This table IS the spec: a bespoke form outside it must fail here rather than
# silently becoming uncontrollable.
parse_tally() {
    local body="$1" f="$TMPROOT/tally.txt"
    printf '%s\n' "$body" > "$f"
    run "$WRAPPER" --parse-tally "$f"
}

echo "--- --parse-tally reads every accepted tally form ---"
parse_tally 'passed: 8  failed: 0'
assert_eq "$RC" "0" "summarize()'s bare form is accepted"
assert_eq "$OUT" "8 0" "summarize()'s bare form yields its counts"

parse_tally 'fleet-claim acquire tests: 25 passed, 0 failed'
assert_eq "$OUT" "25 0" "summarize()'s labelled form yields its counts"

# The extraction rule is "the last two integers on the line", so a label
# carrying its own number must not be mistaken for the pass count.
parse_tally 'T12 tests: 5 passed, 0 failed'
assert_eq "$OUT" "5 0" "a label with digits does not displace the count pair"

parse_tally 'PASS: 41  FAIL: 0'
assert_eq "$OUT" "41 0" "the bare legacy form is accepted"

parse_tally '  PASS: 9    FAIL: 0'
assert_eq "$OUT" "9 0" "the indented legacy form is accepted"

parse_tally 'PASS: 3    FAIL: 1'
assert_eq "$OUT" "3 1" "a wider run between the tokens is accepted"

parse_tally 'pass: 2  fail: 0'
assert_eq "$OUT" "2 0" "the lowercase legacy form is accepted"

parse_tally 'PASS=5 FAIL=0'
assert_eq "$OUT" "5 0" "the equals legacy form is accepted"

# `tail -1` is load-bearing: a suite prints fixture tallies mid-run and its own
# summary last. A reorder here would silently score a fixture's numbers.
parse_tally 'PASS: 1  FAIL: 1
passed: 7  failed: 0'
assert_eq "$OUT" "7 0" "the LAST tally-shaped line wins, not the first"

# 0/0 is a legal parse — the 0-assertion refusal belongs to the staged run, not
# to the grammar, and the ratchet's renderer depends on parsing any pair.
parse_tally 'PASS: 0  FAIL: 0'
assert_eq "$OUT" "0 0" "a zero tally parses; rejecting it is the run's job"

echo "--- --parse-tally rejects everything else, and says which kind of wrong ---"
# A suite that RAN and printed a tally must never be reported as one that
# aborted before summarizing.
parse_tally 'Passed=5 Failed=0'
assert_eq "$RC" "2" "a bespoke spelling exits 2"
assert_contains "$OUT" "does not recognize" "a bespoke spelling is named as unrecognized"
assert_contains "$OUT" "Passed=5 Failed=0" "the offending line is quoted back"
assert_absent "$OUT" "aborted before summarizing" "a suite that ran is never called a setup failure"

parse_tally 'PASS: 5
FAIL: 0'
assert_eq "$RC" "2" "counts split across two lines exit 2"
assert_contains "$OUT" "does not recognize" "a split tally is unrecognized, not a setup failure"
assert_contains "$OUT" "PASS: 5" "the split tally's first half is quoted back"
assert_contains "$OUT" "FAIL: 0" "the split tally's second half is quoted back"
assert_absent "$OUT" "aborted before summarizing" "a split tally never claims the suite aborted"

# Both halves on ONE line but in the reverse order: the same code path, with the
# two lookups landing on the same line. Pins that it is quoted once, and that
# reaching it does not abort the wrapper.
parse_tally 'FAIL: 0  PASS: 5'
assert_eq "$RC" "2" "a reversed one-line tally exits 2"
assert_contains "$OUT" "does not recognize" "a reversed one-line tally is unrecognized"
assert_eq "$(printf '%s\n' "$OUT" | grep -c 'FAIL: 0  PASS: 5')" "1" "the reversed line is quoted exactly once"

# run_all.sh's own summary shares summarize()'s word order; the `$` anchor is
# what keeps it out of the accepted set.
parse_tally 'run_all.sh: 3 suite(s) - 3 passed, 0 failed, 0 skipped'
assert_eq "$RC" "2" "run_all.sh's summary is not a suite tally"
assert_absent "$OUT" "aborted before summarizing" "a runner summary is unrecognized, not an abort"

: > "$TMPROOT/tally.txt"
run "$WRAPPER" --parse-tally "$TMPROOT/tally.txt"
assert_eq "$RC" "2" "an empty file exits 2"
assert_contains "$OUT" "printed no tally" "no tally at all is named as such"
assert_contains "$OUT" "aborted before summarizing" "no tally at all keeps the setup-failure text"
assert_absent "$OUT" "does not recognize" "no tally at all never claims an unreadable spelling"

# A suite that died mid-run still prints lib_assert's `ok:`/`PASS  T1` lines;
# those must not be mistaken for a tally, or the setup-failure arm is unreachable.
parse_tally 'T1: does the thing
  ok: it did the thing
bash: line 4: boom: command not found'
assert_eq "$RC" "2" "an aborted run with assertion output exits 2"
assert_contains "$OUT" "aborted before summarizing" "assertion output alone is not a tally"
assert_absent "$OUT" "does not recognize" "assertion output alone does not trip the unrecognized arm"

echo "--- --parse-tally's two argument spellings behave identically ---"
run "$WRAPPER" --parse-tally
assert_eq "$RC" "2" "--parse-tally with no file exits 2"
assert_contains "$OUT" "needs a file" "the space form names the missing value"

run "$WRAPPER" --parse-tally=
assert_eq "$RC" "2" "--parse-tally= with an empty file exits 2"
assert_contains "$OUT" "needs a file" "the equals form names the missing value"

printf 'PASS: 4  FAIL: 2\n' > "$TMPROOT/tally.txt"
run "$WRAPPER" "--parse-tally=$TMPROOT/tally.txt"
assert_eq "$OUT" "4 2" "the equals form reads the same file identically"

run "$WRAPPER" --parse-tally "$TMPROOT/does-not-exist.txt"
assert_eq "$RC" "2" "--parse-tally on a missing file exits 2"
assert_contains "$OUT" "file not found" "the missing-file error names the cause"
# No ref, no staging — the mode short-circuits before git rev-parse/mktemp, so a
# caller with no ref in hand (the ratchet) can use it.
assert_absent "$OUT" "  staged " "--parse-tally never stages anything"

# The two modes are exclusive; passing both means the caller misread one.
run "$WRAPPER" --parse-tally "$TMPROOT/tally.txt" "$SCRIPT_DIR/tests/test_positive_control.sh" HEAD
assert_eq "$RC" "2" "--parse-tally plus <test-file>/<ref> is refused, not silently ignored"
assert_contains "$OUT" "takes no" "the mode-mixing error names the cause"

run "$WRAPPER" --parse-tally "$TMPROOT/tally.txt" --include docs
assert_eq "$RC" "2" "--parse-tally plus --include is refused (nothing is staged)"

run "$WRAPPER" --parse-tally "$TMPROOT/tally.txt" --minimal
assert_eq "$RC" "2" "--parse-tally plus --minimal is refused too"

# --- own-tally suites reach a verdict end-to-end -----------------------------
# The grammar tables pin the parser; these pin the whole pipeline for a suite
# that never calls summarize.
echo "--- an own-tally suite that distinguishes the ref is reported MEANINGFUL ---"
OWNMARK="$FIX/scripts/fleet/fleet-zz-tmp-added-by-fix-2917"
: > "$OWNMARK"
OWNMEAN="$FIX_TESTS/test_zz_tmp_own_meaningful_2917.sh"
cat > "$OWNMEAN" <<'FIXTURE'
#!/usr/bin/env bash
set -euo pipefail
SCRIPT_DIR=$(cd "$(dirname "$0")/.." && pwd)
PASS=0; FAIL=0
if [[ -f "$SCRIPT_DIR/fleet-zz-tmp-added-by-fix-2917" ]]; then
    echo "  ok: the file the fix adds is present in this tree"; PASS=$((PASS + 1))
else
    echo "  BAD: the file the fix adds is present in this tree"; FAIL=$((FAIL + 1))
fi
echo "  ok: a non-regression assertion that holds on both refs"; PASS=$((PASS + 1))
echo "PASS: $PASS  FAIL: $FAIL"
FIXTURE
chmod +x "$OWNMEAN"
control "$OWNMEAN" HEAD
assert_eq "$RC" "0" "an own-tally suite reaches a verdict (was exit 2, no verdict)"
assert_contains "$OUT" "MEANINGFUL: 1 of 2 cases fail only at HEAD" "the own-tally verdict reports the real counts"
assert_contains "$OUT" "(1 + 0 + 0 + 0 + 1 = 2, the full suite.)" "the PR-body line shows its own arithmetic"
rm -f "$OWNMEAN" "$OWNMARK"

echo "--- an own-tally suite that cannot distinguish the ref is reported VACUOUS ---"
OWNVAC="$FIX_TESTS/test_zz_tmp_own_vacuous_2917.sh"
cat > "$OWNVAC" <<'FIXTURE'
#!/usr/bin/env bash
set -euo pipefail
PASS=0; FAIL=0
echo "  ok: a tautology holds on any ref"; PASS=$((PASS + 1))
  echo "  PASS: $PASS    FAIL: $FAIL"
FIXTURE
chmod +x "$OWNVAC"
control "$OWNVAC" HEAD
assert_eq "$RC" "1" "an own-tally vacuous suite exits 1"
assert_contains "$OUT" "VACUOUS: none of 1 cases" "the indented legacy form is read end-to-end"
rm -f "$OWNVAC"

echo "--- an own-tally suite that ran nothing is still a setup failure ---"
# The widening must not turn an empty run into a verdict: 0/0 parses, and the
# 0-assertion refusal is what stops it becoming "all 0 assertions pass".
OWNEMPTY="$FIX_TESTS/test_zz_tmp_own_empty_2917.sh"
cat > "$OWNEMPTY" <<'FIXTURE'
#!/usr/bin/env bash
set -euo pipefail
PASS=0; FAIL=0
echo "PASS: $PASS  FAIL: $FAIL"
FIXTURE
chmod +x "$OWNEMPTY"
control "$OWNEMPTY" HEAD
assert_eq "$RC" "2" "an own-tally 0/0 run exits 2 rather than reporting a verdict"
assert_contains "$OUT" "reported 0 assertions" "the empty-run error names the cause"
assert_absent "$OUT" "VACUOUS" "an empty own-tally run never claims the suite failed to distinguish"
rm -f "$OWNEMPTY"

echo "--- neither run inherits the pane's fleet variables ---"
# The fixture repository holds no dispatch wrapper, so the wrapper-assigned
# name can only be dropped by reading the set beside the tool.
SEEN="$TMPROOT/pane-env"
PANE_SUITE=$(new_suite test_zz_tmp_pane_env.sh <<FIXTURE
$FIXTURE_HEAD
fn=unset; declare -F gh >/dev/null && fn=set
echo "engine=\${FLEET_ENGINE_ROOT-unset} game=\${FLEET_GAME_ROOT-unset} identity=\${FLEET_GH_IDENTITY-unset}" \\
    "model=\${FLEET_ROLE_MODEL-unset} events=\${FLEET_GH_EVENT_ROOT-unset} gh=\$fn keep=\${UNRELATED_KEEP-unset}" \\
    >> "$SEEN"
ok "ran"
summarize
FIXTURE
)
set +e
OUT=$(
    gh() { :; }
    export -f gh
    export FLEET_ENGINE_ROOT="$TMPROOT/decoy" FLEET_GAME_ROOT="$TMPROOT/decoy/game" \
        FLEET_GH_IDENTITY=decoy FLEET_ROLE_MODEL=decoy FLEET_GH_EVENT_ROOT="$TMPROOT/decoy/events" \
        UNRELATED_KEEP=yes
    cd "$FIX" && "$WRAPPER" "$PANE_SUITE" HEAD 2>&1
)
RC=$?
set -e
assert_eq "$RC" "1" "the probe suite holds on both trees"
clean="engine=unset game=unset identity=unset model=unset events=unset gh=unset keep=yes"
assert_eq "$(cat "$SEEN" 2>/dev/null)" "$clean"$'\n'"$clean" \
    "the ref run and the working-tree run both start without them"
rm -f "$PANE_SUITE"

echo "--- a gh started past the suite's stub has no login and no reachable host ---"
SEEN="$TMPROOT/gh-env"
mkdir "$TMPROOT/past-stub" "$TMPROOT/live-gh-config"
: > "$TMPROOT/live-gh-config/hosts.yml"
cat > "$TMPROOT/past-stub/gh" <<FIXTURE
#!/usr/bin/env bash
echo "token=\${GH_TOKEN-unset} host=\${GH_HOST-unset} github=\${GITHUB_TOKEN-unset}" \\
    "entries=\$(ls -A "\${GH_CONFIG_DIR-/absent}" | wc -l | tr -d ' ')" >> "$SEEN"
FIXTURE
chmod +x "$TMPROOT/past-stub/gh"
ESCAPE_SUITE=$(new_suite test_zz_tmp_gh_escape.sh <<FIXTURE
$FIXTURE_HEAD
"$TMPROOT/past-stub/gh"
ok "ran"
summarize
FIXTURE
)
set +e
OUT=$(cd "$FIX" && GH_TOKEN=live GITHUB_TOKEN=live GH_HOST=github.com \
    GH_CONFIG_DIR="$TMPROOT/live-gh-config" "$WRAPPER" "$ESCAPE_SUITE" HEAD 2>&1)
RC=$?
set -e
assert_eq "$RC" "1" "the escaping suite holds on both trees"
poisoned="token=hermetic-test-invalid host=invalid.invalid github=unset entries=0"
assert_eq "$(cat "$SEEN" 2>/dev/null)" "$poisoned"$'\n'"$poisoned" \
    "the ref run and the working-tree run both start with gh poisoned"
rm -f "$ESCAPE_SUITE"

summarize "fleet-positive-control tests"
