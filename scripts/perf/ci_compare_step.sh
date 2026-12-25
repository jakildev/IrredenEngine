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
# commit's first parent and the head again on this runner, and the same checker
# grades that pair. A pair over the threshold can still be a slow stretch that
# fell on one side of it, so it is measured once more (--reproduce), and the
# regression is confirmed only for a cell over the threshold in both pairs. A
# stored comparison that is not over the threshold measures nothing more.
#
# The step exits 0 after any verdict and exports it to GITHUB_OUTPUT:
#   status=0  no regression, or a stored one this runner did not confirm or
#             did not reproduce
#   status=1  regression confirmed: one cell over the threshold in both pairs
#             (the workflow's "Fail check on regression" step turns this red)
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
#   MEASURE_PAIR   override the paired measurement; called with --confirm or
#                  --reproduce (tests shim this)
#   PAIR_DIR       where --confirm leaves its summary files; --reproduce leaves
#                  its own in ${PAIR_DIR}-again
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
MEASURE_PAIR="${MEASURE_PAIR:-python3 ${SCRIPT_DIR}/ci_pair.py}"
PAIR_DIR="${PAIR_DIR:-save_files/perf/paired}"
GH_BIN="${GH_BIN:-gh}"
COMMENT_ATTEMPTS="${COMMENT_ATTEMPTS:-3}"
COMMENT_RETRY_SLEEP="${COMMENT_RETRY_SLEEP:-5}"

BODY="${PERF_TMPDIR}/perf_comment_body.md"
STDERR="${PERF_TMPDIR}/perf_gate_stderr.txt"
COMMENT="${PERF_TMPDIR}/perf_comment.md"
IMPROVED_CELLS="${PERF_TMPDIR}/perf_improved_cells.txt"
PAIR_SECTIONS="${PERF_TMPDIR}/perf_pair_sections.md"
FIRST_PAIR_CELLS="${PERF_TMPDIR}/perf_first_pair_cells.txt"
SECOND_PAIR_CELLS="${PERF_TMPDIR}/perf_second_pair_cells.txt"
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

# measure_pair <ci_pair mode> <its output directory> <earlier head run> <heading> <cells file>
#
# Measure one base-and-head pair, grade it, append its section to PAIR_SECTIONS
# and write the cells over the threshold. Leaves the pair's head run in
# PAIR_RETURN_DIR. The checkout is back at the head commit when this returns.
measure_pair() {
  local mode="$1" pair_dir="$2" earlier_head="$3" heading="$4" cells="$5"
  # shellcheck disable=SC2086  # MEASURE_PAIR is an intentionally split command
  PAIR_BASE_REF="$FIRST_PARENT" PAIR_HEAD_DIR="$earlier_head" $MEASURE_PAIR "$mode" \
    || cannot_confirm "the paired measurement failed (${mode})"

  local dirs base_dir pair_status=0
  dirs=$(python3 -c '
import json, sys
_, base, head = json.load(open(sys.argv[1]))
print(base["directory"])
print(head["directory"])
' "${pair_dir}/provenance.json") || cannot_confirm "the paired measurement left no provenance (${mode})"
  { read -r base_dir; read -r PAIR_RETURN_DIR; } <<< "$dirs"

  local report="${pair_dir}/base-to-return-head.md" pair_stderr="${PERF_TMPDIR}/perf_pair_stderr.txt"
  rm -f "$cells"
  # shellcheck disable=SC2086  # CHECK_REGRESSION is an intentionally split command
  $CHECK_REGRESSION "$base_dir" "$PAIR_RETURN_DIR" ${ATTRIBUTION_ARGS[@]+"${ATTRIBUTION_ARGS[@]}"} \
    --regress-pct "$REGRESS_PCT" --improve-pct "$IMPROVE_PCT" \
    --regressed-cells-out "$cells" \
    > "$report" 2> "$pair_stderr" || pair_status=$?
  cat "$pair_stderr" >> "$STDERR"
  [[ $pair_status -lt 2 ]] || cannot_confirm "check_regression.py could not compare the pair (${mode}, exit ${pair_status})"
  if [[ $pair_status -eq 1 && ! -s "$cells" ]]; then
    cannot_confirm "check_regression.py named no cell for a pair over the threshold (${mode})"
  fi

  {
    echo ""
    echo "---"
    echo "## ${heading}"
    echo ""
    echo "The merge's first parent against the head measured again, back to back on this runner."
    echo ""
    # The stage and system tables stay in the run artifact.
    awk '/^## /{ skip = /^## (voxel cull|GPU |top CPU)/ } !skip && !/^# /' "$report"
    echo ""
    echo "### The head measured twice"
    echo ""
    cat "${pair_dir}/head-repeat-spread.md"
  } >> "$PAIR_SECTIONS" || cannot_confirm "the paired measurement left no repeat spread (${mode})"
}

cell_list() {
  awk '{ printf "%s`%s`", (NR > 1 ? ", " : ""), $0 }'
}

VERDICT_LINE=""
if [[ $STATUS -eq 1 || "${FORCE_PAIRS:-}" == "1" ]]; then
  STORED_STATUS=$STATUS
  STATUS=0
  [[ -n "$FIRST_PARENT" ]] || cannot_confirm "HEAD is not a two-parent merge, so there is no base to measure"
  # A head that read slower than its stored capture has shown no improvement.
  : > "$IMPROVED_CELLS"
  : > "$PAIR_SECTIONS"
  measure_pair --confirm "$PAIR_DIR" "$HEAD_DIR" "Same-runner confirmation" "$FIRST_PAIR_CELLS"
  if [[ ! -s "$FIRST_PAIR_CELLS" && "${FORCE_PAIRS:-}" != "1" ]]; then
    VERDICT_LINE=":white_check_mark: **Not confirmed** — the stored comparison is over ${REGRESS_PCT}%, but on this runner no graded cell is. The first same-runner pair decided, so the check is green."
  else
    measure_pair --reproduce "${PAIR_DIR}-again" "$PAIR_RETURN_DIR" "Second same-runner pair" "$SECOND_PAIR_CELLS"
    CONFIRMED_CELLS=$(grep -Fxf "$FIRST_PAIR_CELLS" "$SECOND_PAIR_CELLS" || [[ $? -eq 1 ]])
    if [[ -n "$CONFIRMED_CELLS" ]]; then
      STATUS=1
      VERDICT_LINE=":warning: **Regression detected** — over ${REGRESS_PCT}% on mean frame avg against the stored capture, and in both same-runner pairs on $(cell_list <<< "$CONFIRMED_CELLS"). Fix or justify before merging."
    else
      VERDICT_LINE=":white_check_mark: **Not reproduced** — the first same-runner pair is over ${REGRESS_PCT}% on $(cell_list < "$FIRST_PAIR_CELLS"), but no cell is over it in both pairs. The second pair decided, so the check is green."
    fi
    if [[ "${FORCE_PAIRS:-}" == "1" ]]; then
      VERDICT_LINE="PROOF HEAD, both pairs forced: stored status ${STORED_STATUS}; first pair over the threshold on [$(cell_list < "$FIRST_PAIR_CELLS")]; second pair on [$(cell_list < "$SECOND_PAIR_CELLS")]; both on [$(cell_list <<< "$CONFIRMED_CELLS")]; status ${STATUS}."
      echo "perf-gate: ${VERDICT_LINE}"
    fi
  fi
fi

# Prepend a header so the comment is self-describing
{
  echo "<!-- perf-gate -->"
  echo "## Perf gate"
  echo ""
  echo "Head host slug: \`${HEAD_SLUG:-(none)}\`"
  echo ""
  cat "$BODY"
  if [[ -n "$VERDICT_LINE" ]]; then
    cat "$PAIR_SECTIONS"
    echo ""
    echo "---"
    echo "$VERDICT_LINE"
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
