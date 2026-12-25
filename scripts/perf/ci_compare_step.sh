#!/usr/bin/env bash
# ci_compare_step.sh — the perf gate's PR-path comparison, extracted from
# .github/workflows/perf-gate.yml so it is testable outside Actions.
#
# Baseline resolution belongs entirely to compare_perf_runs.py's
# resolve_baseline(): this script hands over the baseline ROOT and never
# inspects its layout. A bash-side layout test here would be a second,
# silently-drifting copy of that logic.
#
# A stored comparison over the threshold does not decide by itself: the stored
# capture came from another runner. ci_pair.py --confirm then measures the merge
# commit's first parent and the head again on this runner, the same checker
# grades that pair, and its verdict is the one exported. A stored comparison
# that is not over the threshold measures nothing more.
#
# The step exits 0 after any verdict and exports it to GITHUB_OUTPUT:
#   status=0  no regression, or a stored one the same runner did not confirm
#   status=1  regression confirmed on this runner (the workflow's "Fail check
#             on regression" step turns this red)
# Other exit codes:
#   >=2  a comparison or the confirmation could not be made — stderr is dumped
#        and the step goes red. No comment is posted: an infra failure must not
#        masquerade as a perf verdict. A comment over GitHub's length limit
#        ends the same way.
#     3  the comparison finished but the PR comment could not be posted after
#        COMMENT_ATTEMPTS tries (a transient GitHub API error outlasted the
#        retry). stderr names the comment post, not the comparison, as what
#        failed; a single failed post is retried, not fatal.
#
# Env:
#   BASELINE_ROOT  baseline root directory (may be empty/absent -> seed-new)
#   BASELINE_HISTORY  per-capture history root (<slug>/<commit>/); when set,
#                  the checker gates against the class-matched capture
#   HEAD_DIR       head perf run directory (must exist and be non-empty)
#   PR_NUMBER      pull request number to comment on
#   DEFAULT_BRANCH the repository's default branch; when set, the checker
#                  attributes an improvement against refs/remotes/origin/<it>
#                  with HEAD's first parent as the merge base (empty when
#                  HEAD is not a two-parent merge)
#   REGRESS_PCT    regression threshold, default 10
#   IMPROVE_PCT    improvement threshold, default 5
#   PERF_TMPDIR    where the comment/stderr artifacts land, default /tmp
#   CHECK_REGRESSION  override the checker invocation (tests shim this)
#   CONFIRM_PAIR   override the confirming measurement (tests shim this)
#   PAIR_DIR       where that measurement leaves its summary files
#   GH_BIN         override the gh binary (tests shim this)
#   COMMENT_ATTEMPTS  total tries for the PR comment post, default 3
#   COMMENT_RETRY_SLEEP  seconds between comment attempts, default 5

set -euo pipefail

# The group makes bash read the whole script before it runs any of it: the
# confirmation checks out other commits, this file with them.
{
SCRIPT_DIR="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"

BASELINE_ROOT="${BASELINE_ROOT:?BASELINE_ROOT is required}"
BASELINE_HISTORY="${BASELINE_HISTORY:-}"
DEFAULT_BRANCH="${DEFAULT_BRANCH:-}"
HEAD_DIR="${HEAD_DIR:?HEAD_DIR is required}"
PR_NUMBER="${PR_NUMBER:?PR_NUMBER is required}"
REGRESS_PCT="${REGRESS_PCT:-10}"
IMPROVE_PCT="${IMPROVE_PCT:-5}"
PERF_TMPDIR="${PERF_TMPDIR:-/tmp}"
CHECK_REGRESSION="${CHECK_REGRESSION:-python3 ${SCRIPT_DIR}/check_regression.py}"
CONFIRM_PAIR="${CONFIRM_PAIR:-python3 ${SCRIPT_DIR}/ci_pair.py --confirm}"
PAIR_DIR="${PAIR_DIR:-save_files/perf/paired}"
GH_BIN="${GH_BIN:-gh}"
COMMENT_ATTEMPTS="${COMMENT_ATTEMPTS:-3}"
COMMENT_RETRY_SLEEP="${COMMENT_RETRY_SLEEP:-5}"

BODY="${PERF_TMPDIR}/perf_comment_body.md"
STDERR="${PERF_TMPDIR}/perf_gate_stderr.txt"
COMMENT="${PERF_TMPDIR}/perf_comment.md"
IMPROVED_CELLS="${PERF_TMPDIR}/perf_improved_cells.txt"
PAIR_SECTION="${PERF_TMPDIR}/perf_pair_section.md"
COMMENT_MAX_CHARS=65536

if [[ ! -d "$HEAD_DIR" ]]; then
  echo "perf-gate: head run directory not found: '${HEAD_DIR}'" >&2
  exit 2
fi

# Echo the head slug on the PR path, read the same way the push path reads it:
# the hosted runner pool spans several CPU SKUs and a run whose SKU has no
# baseline is informational, so the log must say which SKU this run landed on.
HEAD_SLUG=$(python3 -c "
import json, sys
try:
    m = json.load(open(sys.argv[1]))
except Exception:
    m = {}
print((m.get('calibration') or {}).get('host_slug', ''))
" "${HEAD_DIR}/manifest.json")
echo "perf-gate: head host_slug=${HEAD_SLUG:-(none)}"

HISTORY_ARGS=()
if [[ -n "$BASELINE_HISTORY" ]]; then
  HISTORY_ARGS=(--baseline-history "$BASELINE_HISTORY")
fi

# HEAD is the PR merge ref: its first parent is the base tip the PR merged
# onto, never github.sha or the PR head.
read -r -a PARENTS <<< "$(git rev-list --parents -n 1 HEAD 2>/dev/null || true)"
FIRST_PARENT=""
if [[ ${#PARENTS[@]} -eq 3 ]]; then
  FIRST_PARENT="${PARENTS[1]}"
fi

ATTRIBUTION_ARGS=()
if [[ -n "$DEFAULT_BRANCH" ]]; then
  echo "perf-gate: attribution merge base=${FIRST_PARENT:-(none)} trunk=origin/${DEFAULT_BRANCH}"
  ATTRIBUTION_ARGS=(--attribution-base "$FIRST_PARENT"
                    --attribution-trunk "refs/remotes/origin/${DEFAULT_BRANCH}")
fi

STATUS=0
rm -f "$IMPROVED_CELLS"
# shellcheck disable=SC2086  # CHECK_REGRESSION is an intentionally split command
$CHECK_REGRESSION "$BASELINE_ROOT" "$HEAD_DIR" ${HISTORY_ARGS[@]+"${HISTORY_ARGS[@]}"} \
  ${ATTRIBUTION_ARGS[@]+"${ATTRIBUTION_ARGS[@]}"} \
  --regress-pct "$REGRESS_PCT" --improve-pct "$IMPROVE_PCT" \
  --improved-cells-out "$IMPROVED_CELLS" \
  > "$BODY" 2> "$STDERR" || STATUS=$?

if [[ $STATUS -ge 2 ]]; then
  echo "perf-gate: check_regression.py could not compare (exit ${STATUS}); failing the step." >&2
  cat "$STDERR" >&2
  exit "$STATUS"
fi

cannot_confirm() {
  echo "perf-gate: the stored comparison is over the threshold and could not be confirmed on this runner: $1" >&2
  cat "$STDERR" >&2
  exit 2
}

# Measure the pair, grade it, and leave the comment's section in PAIR_SECTION.
# The checkout is back at the head commit when ci_pair.py returns.
confirm_on_this_runner() {
  [[ -n "$FIRST_PARENT" ]] || cannot_confirm "HEAD is not a two-parent merge, so there is no base to measure"
  # shellcheck disable=SC2086  # CONFIRM_PAIR is an intentionally split command
  PAIR_BASE_REF="$FIRST_PARENT" PAIR_HEAD_DIR="$HEAD_DIR" $CONFIRM_PAIR \
    || cannot_confirm "the paired measurement failed"

  local dirs base_dir return_dir pair_status=0
  dirs=$(python3 -c '
import json, sys
_, base, head = json.load(open(sys.argv[1]))
print(base["directory"])
print(head["directory"])
' "${PAIR_DIR}/provenance.json") || cannot_confirm "the paired measurement left no provenance"
  { read -r base_dir; read -r return_dir; } <<< "$dirs"

  local report="${PAIR_DIR}/base-to-return-head.md" pair_stderr="${PERF_TMPDIR}/perf_pair_stderr.txt"
  # shellcheck disable=SC2086  # CHECK_REGRESSION is an intentionally split command
  $CHECK_REGRESSION "$base_dir" "$return_dir" ${ATTRIBUTION_ARGS[@]+"${ATTRIBUTION_ARGS[@]}"} \
    --regress-pct "$REGRESS_PCT" --improve-pct "$IMPROVE_PCT" \
    > "$report" 2> "$pair_stderr" || pair_status=$?
  cat "$pair_stderr" >> "$STDERR"
  [[ $pair_status -lt 2 ]] || cannot_confirm "check_regression.py could not compare the pair (exit ${pair_status})"

  {
    echo "---"
    echo "## Same-runner confirmation"
    echo ""
    echo "The merge's first parent against the head measured again, back to back on this runner."
    echo ""
    # The stage and system tables stay in the run artifact.
    awk '/^## /{ skip = /^## (voxel cull|GPU |top CPU)/ } !skip && !/^# /' "$report"
    echo ""
    echo "### The head measured twice"
    echo ""
    cat "${PAIR_DIR}/head-repeat-spread.md"
  } > "$PAIR_SECTION" || cannot_confirm "the paired measurement left no repeat spread"
  STATUS=$pair_status
  # A head that read slower than its stored capture has shown no improvement.
  : > "$IMPROVED_CELLS"
}

CONFIRMED=0
FORCED_LINE=""
if [[ $STATUS -eq 1 || "${FORCE_CONFIRMATION:-}" == "1" ]]; then
  STORED_STATUS=$STATUS
  confirm_on_this_runner
  CONFIRMED=1
  FORCED_LINE="PROOF HEAD, forced confirmation: stored status ${STORED_STATUS}, same-runner status ${STATUS}."
  echo "perf-gate: ${FORCED_LINE}"
  if [[ $STORED_STATUS -eq 0 ]]; then STATUS=0; fi
fi

# Prepend a header so the comment is self-describing
{
  echo "<!-- perf-gate -->"
  echo "## Perf gate"
  echo ""
  echo "Head host slug: \`${HEAD_SLUG:-(none)}\`"
  echo ""
  cat "$BODY"
  if [[ $CONFIRMED -eq 1 ]]; then
    echo ""
    echo "$FORCED_LINE"
    echo ""
    cat "$PAIR_SECTION"
    echo ""
    echo "---"
    if [[ $STATUS -eq 1 ]]; then
      echo ":warning: **Regression detected** — at least one cell regressed >${REGRESS_PCT}% on mean frame avg against the stored capture, and at least one did again on this runner. The same-runner comparison decided. Fix or justify before merging."
    else
      echo ":white_check_mark: **Not confirmed** — the stored comparison is over ${REGRESS_PCT}%, but on this runner no graded cell is. The same-runner comparison decided, so the check is green."
    fi
  fi
} > "$COMMENT"

COMMENT_CHARS=$(python3 -c 'import sys; print(len(open(sys.argv[1], encoding="utf-8").read()))' "$COMMENT")
if [[ $COMMENT_CHARS -gt $COMMENT_MAX_CHARS ]]; then
  echo "perf-gate: the comment is ${COMMENT_CHARS} characters, over GitHub's ${COMMENT_MAX_CHARS}; failing the step." >&2
  exit 2
fi

# The verdict is already computed; one transient API error (GraphQL 5xx) must
# not turn the check red with no verdict, so the post is retried a bounded
# number of times.
POSTED=0
for ((attempt = 1; attempt <= COMMENT_ATTEMPTS; attempt++)); do
  if "$GH_BIN" pr comment "$PR_NUMBER" --body-file "$COMMENT"; then
    POSTED=1
    break
  fi
  if ((attempt < COMMENT_ATTEMPTS)); then
    echo "perf-gate: PR comment post failed (attempt ${attempt}/${COMMENT_ATTEMPTS}); retrying in ${COMMENT_RETRY_SLEEP}s." >&2
    sleep "$COMMENT_RETRY_SLEEP"
  fi
done
if [[ $POSTED -eq 0 ]]; then
  echo "perf-gate: the comparison finished (exit ${STATUS}) but the PR comment post failed after ${COMMENT_ATTEMPTS} attempts; failing the step." >&2
  exit 3
fi

if [[ -n "${GITHUB_OUTPUT:-}" ]]; then
  echo "status=$STATUS" >> "$GITHUB_OUTPUT"
  echo "head_slug=$HEAD_SLUG" >> "$GITHUB_OUTPUT"
  if [[ -s "$IMPROVED_CELLS" ]]; then
    echo "improved=true" >> "$GITHUB_OUTPUT"
  else
    echo "improved=false" >> "$GITHUB_OUTPUT"
  fi
fi

exit 0
}
