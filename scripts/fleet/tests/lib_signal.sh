# shellcheck shell=bash
# Signal helpers for suites. Source it; it runs nothing.

# with_default_signal <SIG> <cmd...> — execs <cmd> with <SIG> at its default
# disposition; call it in the background, where `$!` is then <cmd> itself, or in a
# subshell. A suite started with a signal ignored (fleet-jobs ignores HUP) passes
# that to every child, and bash cannot trap a signal ignored on entry.
with_default_signal() {
    exec python3 -c 'import os, signal, sys
signal.signal(getattr(signal, "SIG" + sys.argv[1]), signal.SIG_DFL)
os.execvp(sys.argv[2], sys.argv[2:])' "$@"
}
