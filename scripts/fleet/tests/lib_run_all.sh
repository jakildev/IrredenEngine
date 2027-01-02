# Shared fixture of the run_all.sh suites. Sourced, never executed; the name
# keeps it out of the test_*.sh glob. The suite sets SCRIPT_DIR to this
# directory first:
#
#     source "$SCRIPT_DIR/lib_run_all.sh"
#
# Provides RUNNER, SCRUB_LIB, TMPROOT, sandboxes holding a copy of the runner
# beside SYNTHETIC fixture suites, and readers for a run's result lines.

RUNNER="$SCRIPT_DIR/run_all.sh"
SCRUB_LIB="$SCRIPT_DIR/lib_scrub_env.sh"
source "$SCRIPT_DIR/lib_assert.sh"

if [[ ! -x "$RUNNER" ]]; then
    echo "test setup: run_all.sh not executable at $RUNNER" >&2
    exit 1
fi

TMPROOT=$(mktemp -d)
trap 'rm -rf "$TMPROOT"' EXIT

# Builds a sandbox dir holding a copy of the runner and of its helpers; caller
# adds fixtures.
new_sandbox() {  # $1 = sandbox name -> echoes the dir
    local d="$TMPROOT/$1"
    mkdir -p "$d"
    cp "$RUNNER" "$SCRUB_LIB" "$d/"
    chmod +x "$d/run_all.sh"
    [[ ! -f "$SCRIPT_DIR/suite_anchor.py" ]] || cp "$SCRIPT_DIR/suite_anchor.py" "$d/"
    echo "$d"
}

fixture_pass() { printf '#!/usr/bin/env bash\nexit 0\n' > "$1/test_$2.sh"; }
fixture_fail() { printf '#!/usr/bin/env bash\necho "boom in %s"\nexit 1\n' "$2" > "$1/test_$2.sh"; }
# exit 3 is the shared skip status — a distinct fixture so it's never
# confused with fixture_fail's ordinary failure.
fixture_skip() { printf '#!/usr/bin/env bash\necho "SKIP: %s subject missing" >&2\nexit 3\n' "$2" > "$1/test_$2.sh"; }

# Prints a directory that goes in front of PATH, with which a runner finds no anchor.
no_anchor_bin() {
    local no_anchor="$TMPROOT/no-anchor"
    mkdir "$no_anchor"
    printf '#!/bin/sh\nexit 1\n' > "$no_anchor/sandbox-exec"
    printf '#!/usr/bin/env bash\n[[ "$3" != lead && "$3" != own ]] || exit 1\nexec "%s" "$@"\n' \
        "$(command -v python3)" > "$no_anchor/python3"
    chmod +x "$no_anchor/"*
    echo "$no_anchor"
}

timeout_line() {  # $1 = run_all output -> the effective-timeout preamble line
    printf '%s\n' "$1" | grep -a '^run_all.sh: per-suite timeout'
}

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
# How many entries directory $1 holds, at any depth.
left_under() { find "$1" -mindepth 1 | wc -l | tr -d ' '; }
