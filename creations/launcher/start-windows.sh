#!/usr/bin/env bash
# Irreden.cmd sets the checkout as cwd and puts its tools first on PATH.
set -eu

sync_sources() {
    local branch current changes previous
    branch=$(git symbolic-ref --short refs/remotes/origin/HEAD 2>/dev/null || echo origin/master)
    current=$(git branch --show-current)
    previous=$(git rev-parse HEAD)
    if [[ -n ${IRREDEN_OFFLINE:-} ]]; then
        sync_status="Offline mode. Using the local checkout."
    elif [[ -z $current || origin/$current != "$branch" ]]; then
        sync_status="Switch to the default branch to pull updates."
    elif ! changes=$(git status --porcelain) || [[ -n $changes ]]; then
        sync_status="Local changes present. Skipping source update."
    elif ! GIT_TERMINAL_PROMPT=0 GCM_INTERACTIVE=never GIT_SSH_COMMAND="ssh -o BatchMode=yes -o ConnectTimeout=5" \
        git -c http.lowSpeedLimit=100 -c http.lowSpeedTime=5 fetch --no-tags origin "$current"; then
        sync_status="Source update unavailable. Using the local checkout."
    elif [[ $(git branch --show-current) != "$current" || $(git rev-parse HEAD) != "$previous" ]] ||
        ! changes=$(git status --porcelain) || [[ -n $changes ]]; then
        sync_status="Checkout changed during fetch. Skipping source update."
    else
        if ! git merge --ff-only "refs/remotes/$branch"; then
            sync_status="Cannot fast-forward. Keeping the local revision."
        elif [[ $(git rev-parse HEAD) == "$previous" ]]; then
            sync_status="No incoming source updates."
        else
            sync_status="Pulled $current to $(git rev-parse --short HEAD)."
        fi
    fi
    echo "$sync_status"
}

stamp=build/launcher-revision
status_file="build/launcher-source-$$.status"
trap 'rm -f "$status_file"' EXIT
while :; do
    sync_sources
    revision=$(git rev-parse HEAD)
    if [[ ! -f build/creations/launcher/IRLauncher.exe || ! -f $stamp || $(cat "$stamp") != "$revision" ]]; then
        ir-build --target IRLauncher
        printf '%s\n' "$revision" > "$stamp"
    fi

    printf 'mode=windows\nstate=current\nreason=%s\n' "$sync_status" > "$status_file"
    rc=0
    IR_SUPERVISOR_STATUS="$status_file" ir-run IRLauncher --window-mode normal --supervised || rc=$?
    # IRLauncher exits with 86 after the user requests an update.
    [[ $rc == 86 ]] || exit "$rc"
done
