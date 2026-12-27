# A fake native-Windows process table for the scout-stop suites. Sourced,
# never executed — the name avoids the test_*.sh pattern so anything that
# globs for tests skips it.
#
#     install_windows_scout_stub <bin-dir>
#
# writes `powershell` and an instant `sleep` into <bin-dir>, for a subject run
# with FLEET_SCOUT_REAP_OSTYPE=msys and <bin-dir> first on PATH. The stub reads
# its state from the environment:
#
#   PS_TABLE      file of `<pid> <command line>` rows, the live process table
#   PS_LOG        file every invocation is appended to
#   PS_BROKEN     non-empty: the process query fails, as a wedged WMI does
#   PS_IMMORTAL   a pid Stop-Process cannot end
#   PS_RELOAD     `<old> <new>`: stopping <old> finds it already replaced by the
#                 same command line under <new>, as a self-reload does
#   PS_EXITS      `<pid> <n>`: <pid> exits on its own before the n-th query
#
# The query answers with CRLF rows, as PowerShell does. A call it does not
# model fails closed.
install_windows_scout_stub() {
    local bin="${1:?install_windows_scout_stub requires a bin dir}"
    mkdir -p "$bin"
    cat > "$bin/powershell" <<'STUB'
#!/usr/bin/env bash
printf '%s\n' "$*" >> "$PS_LOG"
drop_row() { sed "/^$1 /d" "$PS_TABLE" > "$PS_TABLE.new"; mv "$PS_TABLE.new" "$PS_TABLE"; }
case "$*" in
    *Get-CimInstance*)
        [[ -z "${PS_BROKEN:-}" ]] || exit 1
        if [[ -n "${PS_EXITS:-}" ]]; then
            queries=$(grep -c Get-CimInstance "$PS_LOG")
            (( queries < ${PS_EXITS#* } )) || drop_row "${PS_EXITS% *}"
        fi
        if [[ "$*" =~ ProcessId=([0-9]+) ]]; then
            sed -n "s/^${BASH_REMATCH[1]} //p" "$PS_TABLE"
        else
            sed 's/$/\r/' "$PS_TABLE"
        fi
        ;;
    *Stop-Process*)
        [[ "$*" =~ -Id\ ([0-9]+)\ -Force ]] || exit 2
        pid=${BASH_REMATCH[1]}
        [[ "$pid" != "${PS_IMMORTAL:-}" ]] || exit 1
        if [[ -n "${PS_RELOAD:-}" && "$pid" == "${PS_RELOAD% *}" ]]; then
            sed "s/^$pid /${PS_RELOAD#* } /" "$PS_TABLE" > "$PS_TABLE.new"
            mv "$PS_TABLE.new" "$PS_TABLE"
        else
            drop_row "$pid"
        fi
        ;;
    *) echo "stub: unmodelled powershell call: $*" >&2; exit 2 ;;
esac
STUB
    printf '#!/bin/sh\nexit 0\n' > "$bin/sleep"
    chmod +x "$bin/powershell" "$bin/sleep"
}
