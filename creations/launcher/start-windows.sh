#!/usr/bin/env bash
# Irreden.cmd sets the checkout as cwd and puts its tools first on PATH.
set -eu
branch=$(git symbolic-ref --short refs/remotes/origin/HEAD 2>/dev/null || echo origin/master)
current=$(git branch --show-current)
if [[ -z ${IRREDEN_OFFLINE:-} && -n $current && origin/$current == "$branch" ]]; then
    if changes=$(git status --porcelain) && [[ -z $changes ]]; then
        # A pinned launch must still work without network access or a prompt.
        if GIT_TERMINAL_PROMPT=0 GCM_INTERACTIVE=never GIT_SSH_COMMAND="ssh -o BatchMode=yes -o ConnectTimeout=5" \
            git -c http.lowSpeedLimit=100 -c http.lowSpeedTime=5 fetch --no-tags origin "$current"; then
            if [[ $(git branch --show-current) == "$current" ]] &&
                changes=$(git status --porcelain) && [[ -z $changes ]]; then
                git merge --ff-only "refs/remotes/$branch" || echo "Keeping local revision (cannot fast-forward)."
            fi
        else
            echo "Update unavailable. Using local checkout."
        fi
    else
        echo "Local changes present. Skipping automatic update."
    fi
fi

stamp=build/launcher-revision
revision=$(git rev-parse HEAD)
if [[ ! -f build/creations/launcher/IRLauncher.exe || ! -f $stamp || $(cat "$stamp") != "$revision" ]]; then
    ir-build --target IRLauncher
    printf '%s\n' "$revision" > "$stamp"
fi
exec ir-run IRLauncher --window-mode normal
