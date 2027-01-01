# lib_scrub_env.sh — the environment names a fleet test suite must not inherit.
# Sourced by run_all.sh and fleet-positive-control, so both start a suite alike.
#
#   set_scrub_args <fleet-dir>   sets the array `scrub_args` to `env -u`
#                                arguments, reading the names from <fleet-dir>'s
#                                fleet-dispatch-wrap and fleet_github.py
#
# fleet-dispatch-wrap exports FLEET_* into each dispatched pane, and a subject
# that reads one would verdict on the pane instead of the fixture. The clone
# roots are named whether or not the wrapper is there: a subject that mutates
# the clone they name (fleet-rebase's scratch worktree) would otherwise reach a
# live clone from a suite that pinned only HOME. GitHub CLI accounting (the
# FLEET_GH_* names and the exported `gh` function) goes too: with it live, a
# subject's gh call would write an event into the fleet's real event root.

set_scrub_args() {  # $1 = the scripts/fleet directory
    local name dispatch_wrap="$1/fleet-dispatch-wrap" gh_accounting="$1/fleet_github.py"
    scrub_args=(-u FLEET_ENGINE_ROOT -u FLEET_GAME_ROOT -u FLEET_GH_IDENTITY)
    if [[ -f "$dispatch_wrap" ]]; then
        while IFS= read -r name; do
            [[ -n "$name" ]] && scrub_args+=(-u "$name")
        done < <(grep -oE '(^|[^A-Za-z0-9_])FLEET_[A-Z0-9_]+=' "$dispatch_wrap" \
                     | sed -E 's/^[^F]*//; s/=$//' | sort -u)
    fi
    scrub_args+=(-u 'BASH_FUNC_gh%%')
    # A Python that starts in the C locale exports these to the program it becomes.
    for name in LC_CTYPE __CF_USER_TEXT_ENCODING; do
        [[ -n "${!name+set}" ]] || scrub_args+=(-u "$name")
    done
    if [[ -f "$gh_accounting" ]]; then
        while IFS= read -r name; do
            [[ -n "$name" ]] && scrub_args+=(-u "$name")
        done < <(grep -oE '^ENV_[A-Z_]+ = "FLEET_GH_[A-Z0-9_]+"' "$gh_accounting" \
                     | sed -E 's/^[^"]*"//; s/"$//' | sort -u)
    fi
}
