#!/usr/bin/env bash
# Reject retired GitHub Action majors everywhere workflows can name them.

set -uo pipefail

SCRIPT_DIR=$(cd "$(dirname "$0")/../../.." && pwd)
source "$(dirname "$0")/lib_preflight.sh"
# shellcheck source=lib_assert.sh
source "$(dirname "$0")/lib_assert.sh"

WORKFLOWS_DIR="$SCRIPT_DIR/.github/workflows"
legacy_checkout=4
legacy_setup_python=5
legacy_upload_artifact=4
legacy_ruff=3
legacy_paths_filter=3
FORBIDDEN_ACTION_MAJORS="(actions/checkout@v${legacy_checkout}|actions/setup-python@v${legacy_setup_python}|actions/upload-artifact@v${legacy_upload_artifact}|astral-sh/ruff-action@v${legacy_ruff}|dorny/paths-filter@v${legacy_paths_filter})([^0-9]|$)"

legacy_action_hits() {
    grep -rnE --include="*.yml" --include="*.yaml" \
        -e "$FORBIDDEN_ACTION_MAJORS" "$1"
}

echo "T0: the real workflow directory is non-empty and free of retired action majors"
workflow_count=$(find "$WORKFLOWS_DIR" -type f \( -name '*.yml' -o -name '*.yaml' \) \
    | wc -l | tr -d ' ')
if [[ "$workflow_count" -gt 0 ]]; then
    ok "scanned $workflow_count workflow file(s)"
else
    bad "workflow directory contains no YAML files"
fi

real_hits=$(legacy_action_hits "$WORKFLOWS_DIR")
assert_eq "$real_hits" "" "no workflow names a retired action major"

echo "T1: fixture proves the detector rejects the retired checkout major"
FIXTURE_DIR=$(mktemp -d "${TMPDIR:-/tmp}/action-major-ratchet.XXXXXX")
trap 'rm -rf "$FIXTURE_DIR"' EXIT
printf '%s\n' 'steps:' "  - uses: actions/checkout@v${legacy_checkout}" > "$FIXTURE_DIR/legacy.yml"
fixture_hits=$(legacy_action_hits "$FIXTURE_DIR")
assert_contains "$fixture_hits" "actions/checkout@v${legacy_checkout}" \
    "control fires: retired checkout major is reported"

summarize "action-major ratchet"
