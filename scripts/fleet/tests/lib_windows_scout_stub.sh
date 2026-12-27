# A fake native-Windows process table for the scout-stop suites. Sourced,
# never executed — the name avoids the test_*.sh pattern so anything that
# globs for tests skips it.
#
#     install_windows_scout_stub <bin-dir>
#
# writes `powershell` and an instant `sleep` into <bin-dir>, for a subject run
# with FLEET_SCOUT_REAP_OSTYPE=msys and <bin-dir> first on PATH. On a host with
# no `cygpath` it writes one that mounts / at C:/, so a script in a temp dir has
# the drive spelling a native process shows; `-w` prints the path as it is, for
# the stub's own file move. `windows_path <path>` gives a row that spelling.
# The powershell stub reads its state from the environment:
#
#   PS_TABLE      file of `<pid> <command line>` rows, the live process table
#   PS_LOG        file every invocation is appended to, and `killed <pid>` for
#                 every process a call ended
#   PS_BROKEN     non-empty: the process query fails, as a wedged WMI does
#   PS_IMMORTAL   a pid that cannot be ended
#   PS_RELOAD     `<old> <new>`: stopping <old> finds it already replaced by the
#                 same command line under <new>, as a self-reload does
#   PS_EXITS      `<pid> <n>`: <pid> exits on its own before the n-th query
#   PS_RECYCLE    `<pid> <command line>`: <pid> exits once a query has listed
#                 it, and Windows gives its pid to a process with that command
#                 line
#   PS_UNREADABLE `<pid> <n> null|empty|bare`: from the n-th query on, Windows
#                 gives no command line for <pid>. `null` is what the caller's own
#                 query makes of that, `empty` a row that ends after the creation
#                 time, `bare` such a row without a creation time (0)
#   PS_PUBLISH    `<pid> <pid file>`: the scout <pid> writes its pid file while
#                 a query is running, after the caller has read the file
#   PS_MOVE_PUBLISH  a pid a scout writes to the target just before a file move
#   PS_MOVE_BROKEN   non-empty: a file move fails
#
# A row's creation time is derived from its command line, so a pid whose row
# changed is another process. The query answers with CRLF rows, as PowerShell
# does, after the `-replace` it asks for on the command line. The bare
# `Stop-Process -Id` call ends whatever holds the pid. A call the stub does not
# model fails closed.
windows_path() {
    if command -v cygpath >/dev/null 2>&1; then cygpath -m "$1"; else printf 'C:%s' "$1"; fi
}

install_windows_scout_stub() {
    local bin="${1:?install_windows_scout_stub requires a bin dir}"
    mkdir -p "$bin"
    cat > "$bin/powershell" <<'STUB'
#!/usr/bin/env bash
printf '%s\n' "$*" >> "$PS_LOG"
born() { printf '%s' "$1" | cksum | cut -d' ' -f1; }
drop_row() { sed "/^$1 /d" "$PS_TABLE" > "$PS_TABLE.new"; mv "$PS_TABLE.new" "$PS_TABLE"; }
end_process() {
    [[ "$1" != "${PS_IMMORTAL:-}" ]] || exit 1
    echo "killed $1" >> "$PS_LOG"
    if [[ -n "${PS_RELOAD:-}" && "$1" == "${PS_RELOAD% *}" ]]; then
        sed "s/^$1 /${PS_RELOAD#* } /" "$PS_TABLE" > "$PS_TABLE.new"
        mv "$PS_TABLE.new" "$PS_TABLE"
    else
        drop_row "$1"
    fi
}
case "$*" in
    *'Kill()'*)
        [[ "$*" =~ ^-NoProfile\ -Command\ \$id\ =\ ([0-9]+)\;\ \$born\ =\ ([0-9]+)\; ]] || exit 2
        pid=${BASH_REMATCH[1]} want=${BASH_REMATCH[2]}
        row=$(sed -n "s/^$pid //p" "$PS_TABLE")
        [[ -n "$row" && "$(born "$row")" == "$want" ]] || exit 1
        end_process "$pid"
        ;;
    *Get-CimInstance*)
        [[ -z "${PS_BROKEN:-}" ]] || exit 1
        [[ -z "${PS_PUBLISH:-}" ]] || printf '%s\n' "${PS_PUBLISH%% *}" > "${PS_PUBLISH#* }"
        queries=$(grep Get-CimInstance "$PS_LOG" | grep -vc 'Kill()')
        if [[ -n "${PS_EXITS:-}" ]]; then
            (( queries < ${PS_EXITS#* } )) || drop_row "${PS_EXITS% *}"
        fi
        read -r blank_pid blank_from blank_as <<<"${PS_UNREADABLE:-}"
        if [[ "$*" =~ ProcessId=([0-9]+) ]]; then
            sed -n "s/^${BASH_REMATCH[1]} //p" "$PS_TABLE"
        else
            while read -r pid row; do
                shown=$row since=$(born "$row")
                case "$*" in
                    *'-replace "[\r\n]+", " "'*) ;;  # a table row is one line
                    *'-replace "\s+", " "'*) shown=$(printf '%s' "$row" | tr -s '[:space:]' ' ') ;;
                    *-replace*) exit 2 ;;
                esac
                if [[ "$pid" == "$blank_pid" ]] && (( queries >= blank_from )); then
                    shown=""
                    [[ "$blank_as" != bare ]] || since=0
                    [[ "$blank_as" != null || "$*" != *'if (-not $line) { $line = "?" }'* ]] || shown="?"
                fi
                printf '%s %s %s\r\n' "$pid" "$since" "$shown"
            done < "$PS_TABLE"
        fi
        if [[ -n "${PS_RECYCLE:-}" ]] && grep -q "^${PS_RECYCLE%% *} " "$PS_TABLE"; then
            drop_row "${PS_RECYCLE%% *}"
            printf '%s\n' "$PS_RECYCLE" >> "$PS_TABLE"
        fi
        ;;
    *'[System.IO.File]::Move($env:FLEET_MOVE_FROM, $env:FLEET_MOVE_TO)'*)
        [[ -z "${PS_MOVE_PUBLISH:-}" ]] || printf '%s\n' "$PS_MOVE_PUBLISH" > "$FLEET_MOVE_TO"
        [[ -z "${PS_MOVE_BROKEN:-}" && ! -e "$FLEET_MOVE_TO" ]] || exit 1
        mv "$FLEET_MOVE_FROM" "$FLEET_MOVE_TO"
        ;;
    *Stop-Process*)
        [[ "$*" =~ -Id\ ([0-9]+)\ -Force ]] || exit 2
        end_process "${BASH_REMATCH[1]}"
        ;;
    *) echo "stub: unmodelled powershell call: $*" >&2; exit 2 ;;
esac
STUB
    if ! command -v cygpath >/dev/null 2>&1; then
        cat > "$bin/cygpath" <<'STUB'
#!/usr/bin/env bash
case "$1 $2" in
    "-w "*) printf '%s\n' "$2" ;;
    "-m /c/"*) printf 'C:/%s\n' "${2#/c/}" ;;
    "-m //"*) printf '%s\n' "$2" ;;
    "-m /"*) printf 'C:%s\n' "$2" ;;
    *) echo "stub: unmodelled cygpath call: $*" >&2; exit 2 ;;
esac
STUB
        chmod +x "$bin/cygpath"
    fi
    printf '#!/bin/sh\nexit 0\n' > "$bin/sleep"
    chmod +x "$bin/powershell" "$bin/sleep"
}
