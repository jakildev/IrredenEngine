# Sourced by the runners and by direct bash suites. An inherited marker
# covers the entire nested run, even when the suite changes its lock root.
fleet_suite_enter() {
    [[ -z "${IR_SUITE_HELD:-}" && "${IR_SUITE_SLOTS:-}" != 0 ]] || return 0
    suite_tool="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/../../engine/tools/bin/ir-acquire"
    if [[ ! -f "$suite_tool" ]]; then
        if [[ -f "${suite_tool%/engine/tools/bin/*}/CMakePresets.json" ]]; then
            echo "warning: suite slot tool missing, running without a slot" >&2
        fi
        return 0
    fi
    export IR_SUITE_HELD=1
    fleet_suite_wait || exit 75
}

fleet_suite_wait() {
    local claim="${1:-}" started=$SECONDS next=0 reply bound holders pid
    pid=${BASHPID:-$(exec sh -c 'echo "$PPID"')}
    while :; do
        if [[ -n "$claim" && ( -e "$claim" || -e "$work/stopped" || -e "$work/stopping" ) ]]; then return 1; fi
        reply=$(bash "$suite_tool" suite "$pid" "$0" 2>/dev/null) || reply=error
        case "$reply" in
            held|off) suite_pool=$reply; return 0 ;;
            "busy "*) read -r _ bound holders <<< "$reply" ;;
            *) echo "warning: suite slot tool failed, running without a slot" >&2; return 0 ;;
        esac
        if [[ -z "$claim" && $((SECONDS - started)) -ge "$bound" ]]; then
            echo "suite slot wait expired after ${bound}s, no suite ran. Holders: $holders" >&2
            return 1
        fi
        if (( SECONDS >= next )); then
            echo "waiting for a suite slot. Holders: $holders" >&2
            next=$((SECONDS + 59))
        fi
        sleep 1
    done
}
