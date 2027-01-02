#!/usr/bin/env bash
# setup-windows.sh — one-shot, idempotent native-Windows fleet host setup.
#
# Configures a Windows machine to run the Irreden Engine fleet (host key
# `windows`, OpenGL via the windows-debug preset). Run from an **MSYS2 bash**
# shell (the one place tmux lives) — NOT from PowerShell/cmd or Cygwin.
# Claude Code's Bash tool is Git Bash; both share $HOME, so the fleet's
# ~/.fleet state is common to orchestration (MSYS2) and the agent panes
# (Git Bash).
#
# What it does (all idempotent — safe to re-run):
#   1. Checks prerequisites (git, tmux, jq, claude, python3, MSYS2 mingw64
#      toolchain, and the git a Git Bash pane runs — see below). `--check`
#      stops here, before anything is installed or written. A full run then
#      installs the soft dependencies best-effort: ruff here, and the pinned
#      clang-format and ruff into ~/.venvs/irreden-dev once the clone exists.
#   2. Clones the engine to a DEDICATED fleet clone (default $HOME/src/
#      IrredenEngine — kept separate from any interactive dev clone so fleet
#      branch-resets / worktrees don't churn the clone you edit in), or fetches
#      if it already exists.
#   3. Writes ~/.fleet/fleet-up.conf and ~/.config/irreden/host.toml sized for
#      this box (CPU budget left for a co-resident WSL fleet, if any).
#   4. Puts the clone's scripts/fleet + engine/tools/bin on PATH via ~/.bashrc
#      (no Developer Mode needed — the scripts resolve their siblings from their
#      real location; Developer-Mode users can run install.sh for ~/bin symlinks
#      instead).
#   5. Creates the fleet worktrees off origin/master (the panes fleet-up drives).
#
# IMPORTANT: the native-Windows build fixes (ir-build cc1plus PATH wrap,
# ir-run .exe/DLL handling, LuaJIT libluajit.a) must be on `master` before the
# worktrees can build. Run this AFTER those land on master.
#
# Override any default via env, e.g.:
#   FLEET_CLONE=/c/work/IrredenEngine FLEET_CPU_BUDGET=32 bash setup-windows.sh
# Full override set (useful when cloning from a fork or a non-default MSYS2 path):
#   FLEET_REPO_URL=git@github.com:yourfork/IrredenEngine.git \
#   IR_MSYS2_MINGW_DIR=/c/msys2/mingw64/bin \
#   FLEET_GIT_BASH="/d/Git/bin/bash.exe" FLEET_SETUP_PYTHON=python \
#   FLEET_CLONE=/c/work/IrredenEngine FLEET_CPU_BUDGET=32 bash setup-windows.sh
#
# The pane git check: MSYS2 does not inherit the Windows PATH, so this shell's
# own `git` is MSYS2's pacman git, while the agent panes run Git Bash and
# resolve Git for Windows' git — a separate install that can be years older.
# The check therefore asks a Git Bash login shell (with the current ~/.bashrc,
# before step 4 edits it) which git it resolves and hands that version to
# `fleet-pr-overlap --check-git-version`, which owns the floor.
#
# Source of truth: scripts/fleet/setup-windows.sh in the engine repo.

set -euo pipefail

CHECK_ONLY=0
case "${1:-}" in
    --check) CHECK_ONLY=1 ;;
    "") ;;
    *) echo "usage: setup-windows.sh [--check]" >&2; exit 2 ;;
esac

SETUP_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
FLEET_GIT_BASH="${FLEET_GIT_BASH:-/c/Program Files/Git/bin/bash.exe}"
FLEET_SETUP_PYTHON="${FLEET_SETUP_PYTHON:-python3}"

FLEET_CLONE="${FLEET_CLONE:-$HOME/src/IrredenEngine}"
REPO_URL="${FLEET_REPO_URL:-git@github.com:jakildev/IrredenEngine.git}"
# CPU budget for builds. "auto" = all logical cores (nproc). This host runs the
# Windows fleet alone (not co-running with the WSL fleet), so use the whole box.
# Set a number to cap it if that ever changes (e.g. FLEET_CPU_BUDGET=16).
FLEET_CPU_BUDGET="${FLEET_CPU_BUDGET:-auto}"
FLEET_BUILD_WORKERS="${FLEET_BUILD_WORKERS:-4}"
# Engine fleet worktrees fleet-up drives (kept in sync with fleet-up's
# worktree list): the generic pane pool (pool-1..pool-9, any transient role)
# plus the pinned architect and queue-manager scratch worktrees.
# Game-repo worktrees are created by fleet-up itself when creations/game exists.
# STORAGE: each worktree's source is ~250 MB; once it compiles, its build/ tree
# is ~4-5 GB — the full list below grows to ~25-55 GB of build trees over time.
# On a tight disk, trim it: FLEET_ROLES="pool-1 pool-2".
FLEET_ROLES="${FLEET_ROLES:-opus-architect pool-1 pool-2 pool-3 pool-4 pool-5 pool-6 pool-7 pool-8 pool-9 queue-manager queue-manager-ingest}"

say() { printf '\n== %s ==\n' "$*"; }

# --- 1. Prerequisites -------------------------------------------------------
say "Checking prerequisites"
missing=0
for tool in git tmux jq claude; do
    if command -v "$tool" >/dev/null 2>&1; then
        echo "  ok: $tool ($(command -v "$tool"))"
    else
        echo "  MISSING: $tool — install with: pacman -S $tool   (claude: its own installer)" >&2
        missing=1
    fi
done
# Codex is optional: a host without it runs Claude alone. The adapter's own
# lookup answers, because the desktop app installs the CLI off PATH. It is
# read from beside this script: the fleet clone may not exist yet.
#
# The version query starts the CLI as this user, so it runs only the path
# `--executable` printed with status 0: a CLI no other Windows account can
# change. Status 2 is an installed CLI the lookup refused, and starts nothing.
codex_lookup="$SETUP_DIR/fleet_codex_host.py"
codex_bin="" codex_status=1
if [[ -f "$codex_lookup" ]]; then
    codex_bin="$("$FLEET_SETUP_PYTHON" "$codex_lookup" --executable 2>/dev/null)" \
        && codex_status=0 || codex_status=$?
    codex_bin="${codex_bin%$'\r'}"
fi
if [[ "$codex_status" == 0 && -n "$codex_bin" ]]; then
    codex_version="$("$codex_bin" --version 2>/dev/null | head -n 1 | tr -d '\r')"
    echo "  ok: codex (${codex_version:-version unknown}, $codex_bin) — qualify it: docs/agents/CODEX-WINDOWS.md"
elif [[ "$codex_status" == 2 ]]; then
    codex_refusal="$("$FLEET_SETUP_PYTHON" "$codex_lookup" --executable 2>&1 >/dev/null | tr -d '\r')" || true
    echo "  WARN: codex is installed, and this host will not start it — it dispatches Claude only" >&2
    echo "        ${codex_refusal:-the lookup gave no reason}" >&2
    echo "        fix the access named above, then re-run: docs/agents/CODEX-WINDOWS.md" >&2
else
    echo "  note: codex not found — this host dispatches Claude only"
fi
if [[ ! -x "${IR_MSYS2_MINGW_DIR:-/c/msys64/mingw64/bin}/g++.exe" ]] \
    && [[ ! -x /c/msys64/mingw64/bin/c++.exe ]]; then
    echo "  WARN: MSYS2 mingw64 toolchain not found at /c/msys64/mingw64/bin" >&2
    echo "        install with: pacman -S mingw-w64-x86_64-toolchain" >&2
fi
# pgrep ships in procps-ng, not the MSYS2 base install. fleet-dispatcher's
# busy-pane guard (pane_has_running_wrapper) depends on it: tmux reports the
# pane shell ("bash") while fleet-dispatch-wrap runs its claude pipeline, so
# pgrep is the ONLY signal that an iteration is mid-flight. Without it every
# busy pane looks idle — the dispatcher logs phantom completions, pollutes
# the empty-exit streak accounting, and re-dispatches into live iterations
# (observed on the first native-Windows fleet boot).
if ! command -v pgrep >/dev/null 2>&1; then
    echo "  MISSING: pgrep — install with: pacman -S procps-ng" >&2
    missing=1
fi
# Soft dependencies: needed for local gates, not to run the fleet. Only
# detected here; the install runs after every hard check passes and after the
# `--check` exit, so neither a rejected host nor `--check` is ever mutated.
# ruff lints the fleet Python surface (scripts/fleet/); clang-format backs
# `fleet-build --target format-changed` (commit-and-push step 3), which
# refuses any version but the one requirements-dev.txt pins. PyPI ships that
# one as a wheel for the python.org interpreter (`py`) and not for the MSYS2
# one, and the MSYS2 clang-format package is whatever MSYS2 ships.
install_ruff=0
PINNED_VENV="$HOME/.venvs/irreden-dev"
PIN_CHECKER="$FLEET_CLONE/cmake/ir_clang_format_pin.cmake"

# Grades the environment's formatter the way a format run from the clone would:
# the clone's own checker finds it, runs it, and matches its version to the
# clone's pin. A launcher can exist and not start, so existence proves nothing.
# Returns 0 when the checker accepts it and 1 when the checker refuses it, which
# it says by printing the command that replaces the environment. Any other
# outcome is no verdict: returns 2 and sets UNGRADED_WHY. Writes nothing,
# bytecode included, because `--check` calls it.
UNGRADED_WHY=""
grade_pinned_formatter() {
    local verdict
    if [[ ! -f "$PIN_CHECKER" ]]; then
        UNGRADED_WHY="the pin is read from the clone, which has no $PIN_CHECKER"
        return 2
    fi
    if ! cmake --version >/dev/null 2>&1; then
        UNGRADED_WHY="cmake, which runs the pin checker, does not run; install with: pacman -S mingw-w64-x86_64-cmake"
        return 2
    fi
    verdict="$(CLANG_FORMAT_BIN="" PYTHONDONTWRITEBYTECODE=1 cmake -P "$PIN_CHECKER" 2>&1)" && return 0
    [[ "$verdict" == *"py -3 -m venv --clear"* ]] && return 1
    UNGRADED_WHY="the pin checker failed before it judged a formatter; to see why: cmake -P $PIN_CHECKER"
    return 2
}

if command -v ruff >/dev/null 2>&1; then
    echo "  ok: ruff ($(command -v ruff))"
else
    echo "  missing (soft): ruff — setup installs it: pacman -S mingw-w64-x86_64-ruff, else pipx" >&2
    install_ruff=1
fi
pinned_grade=0
grade_pinned_formatter || pinned_grade=$?
if (( pinned_grade == 2 )); then
    echo "  not checked (soft): pinned clang-format — $UNGRADED_WHY" >&2
elif (( pinned_grade == 0 )); then
    echo "  ok: pinned clang-format ($PINNED_VENV)"
elif command -v py >/dev/null 2>&1; then
    echo "  missing or unusable (soft): pinned clang-format — setup installs it into $PINNED_VENV" >&2
else
    echo "  missing or unusable (soft): pinned clang-format — needs the python.org interpreter (py);" >&2
    echo "        install Python from python.org and re-run" >&2
fi
case "$(uname -s)" in
    MINGW*|MSYS*) : ;;
    *) echo "  ERROR: not a Windows MSYS2/Git-Bash shell (uname=$(uname -s))." >&2; exit 1 ;;
esac

# The git a Git Bash pane resolves, graded by fleet-pr-overlap's own floor.
check_pane_git() {
    local overlap="$SETUP_DIR/fleet-pr-overlap" probe pane_git pane_version verdict rc
    if ! command -v "$FLEET_SETUP_PYTHON" >/dev/null 2>&1; then
        echo "  MISSING: $FLEET_SETUP_PYTHON — needed to grade the pane git (and by the fleet's" >&2
        echo "           Python tools); install with: pacman -S mingw-w64-x86_64-python" >&2
        return 1
    fi
    if [[ ! -f "$overlap" ]]; then
        echo "  MISSING: $overlap — run setup-windows.sh from a full engine checkout" >&2
        echo "           (it grades the pane git with its sibling fleet-pr-overlap)." >&2
        return 1
    fi
    if [[ ! -x "$FLEET_GIT_BASH" ]]; then
        echo "  MISSING: Git Bash at $FLEET_GIT_BASH — the agent panes run it." >&2
        echo "           Install Git for Windows (https://git-scm.com/download/win)," >&2
        echo "           or point FLEET_GIT_BASH at its bin/bash.exe." >&2
        return 1
    fi
    probe="$("$FLEET_GIT_BASH" -lc '[ -f ~/.bashrc ] && . ~/.bashrc >/dev/null 2>&1
        printf "IRPANEGIT=%s\n" "$(command -v git)"
        command -v git >/dev/null 2>&1 && printf "IRPANEVER=%s\n" "$(git --version 2>&1)"' \
        2>/dev/null | tr -d '\r')" || true
    pane_git="$(printf '%s\n' "$probe" | sed -n 's/^IRPANEGIT=//p' | head -1)"
    pane_version="$(printf '%s\n' "$probe" | sed -n 's/^IRPANEVER=//p' | head -1)"
    if [[ -z "$pane_git" ]]; then
        echo "  MISSING: git on the Git Bash PATH ($FLEET_GIT_BASH -l with ~/.bashrc)." >&2
        echo "           Install or repair Git for Windows (https://git-scm.com/download/win)." >&2
        return 1
    fi
    rc=0
    verdict="$("$FLEET_SETUP_PYTHON" "$overlap" --check-git-version "$pane_version" 2>&1 | tr -d '\r')" || rc=$?
    case "$rc" in
        0)
            echo "  ok: pane git $pane_version ($pane_git)"
            return 0 ;;
        1)
            echo "  ERROR: the Git Bash panes run an old git ($pane_git):" >&2
            printf '%s\n' "$verdict" | sed 's/^/           /' >&2
            echo "           Update Git for Windows (https://git-scm.com/download/win, or" >&2
            echo "           'winget upgrade Git.Git'), open a new Git Bash, and re-run." >&2
            echo "           Do not put MSYS2's git or /usr/bin on the Git Bash PATH: the two" >&2
            echo "           installs carry different msys-2.0.dll runtimes." >&2
            return 1 ;;
        *)
            echo "  ERROR: could not read the pane git version ($pane_git):" >&2
            printf '%s\n' "$verdict" | sed 's/^/           /' >&2
            echo "           Run '$pane_git --version' in Git Bash; repair Git for Windows if it fails." >&2
            return 1 ;;
    esac
}
check_pane_git || missing=1
(( missing == 0 )) || { echo "Fix the prerequisites above, then re-run." >&2; exit 1; }
if (( CHECK_ONLY )); then
    say "Prerequisites ok (--check: nothing written)"
    exit 0
fi

# --- 1b. Soft dependencies (best-effort) -----------------------------------
if (( install_ruff )); then
    say "Installing soft dependencies"
fi
if (( install_ruff )); then
    if pacman -S --needed --noconfirm mingw-w64-x86_64-ruff >/dev/null 2>&1; then
        echo "  ok: installed ruff via pacman"
    elif command -v pipx >/dev/null 2>&1 && pipx install ruff >/dev/null 2>&1; then
        echo "  ok: installed ruff via pipx"
    else
        echo "  WARN: ruff not installed — 'ruff check scripts/fleet/' (the fleet" >&2
        echo "        Python lint) won't run locally. Try: pacman -S mingw-w64-x86_64-ruff" >&2
    fi
fi

# --- 2. Dedicated fleet clone ----------------------------------------------
say "Fleet clone at $FLEET_CLONE"
if [[ -d "$FLEET_CLONE/.git" ]]; then
    echo "  exists — fetching origin"
    git -C "$FLEET_CLONE" fetch origin --quiet
else
    echo "  cloning $REPO_URL"
    mkdir -p "$(dirname "$FLEET_CLONE")"
    git clone "$REPO_URL" "$FLEET_CLONE"
fi

# --- 2b. Pinned development tools (best-effort) -----------------------------
# After the clone: the pin and its checker live in it. --clear replaces an
# environment whose formatter is absent, at another version, or cannot start.
# It empties the environment before pip runs, so one that could not be graded
# is left alone: its tools may work, and a failed install would lose them.
say "Pinned development tools in $PINNED_VENV"
pinned_grade=0
grade_pinned_formatter || pinned_grade=$?
if (( pinned_grade == 0 )); then
    echo "  ok: the formatter matches the clone's pin"
elif (( pinned_grade == 2 )) && [[ -e "$PINNED_VENV" ]]; then
    echo "  WARN: left as it is, not checked — $UNGRADED_WHY" >&2
elif [[ ! -f "$FLEET_CLONE/requirements-dev.txt" ]]; then
    echo "  WARN: $FLEET_CLONE/requirements-dev.txt not found — pinned tools not installed" >&2
elif ! command -v py >/dev/null 2>&1; then
    echo "  WARN: pinned tools not installed — they need the python.org interpreter (py);" >&2
    echo "        install Python from python.org and re-run" >&2
elif py -3 -m venv --clear "$PINNED_VENV" >/dev/null 2>&1 \
        && "$PINNED_VENV/Scripts/python.exe" -m pip install --quiet \
            -r "$FLEET_CLONE/requirements-dev.txt" >/dev/null 2>&1; then
    echo "  ok: installed the pinned clang-format and ruff"
else
    echo "  WARN: pinned tools not installed — 'fleet-build --target format-changed'" >&2
    echo "        prints the command to run by hand" >&2
fi

# --- 3. Config files --------------------------------------------------------
say "Writing ~/.fleet/fleet-up.conf and ~/.config/irreden/host.toml"
mkdir -p "$HOME/.fleet" "$HOME/.config/irreden"
cat > "$HOME/.fleet/fleet-up.conf" <<EOF
# native-Windows fleet host — generated by setup-windows.sh (edit freely).
FLEET_ENGINE_ROOT="$FLEET_CLONE"
FLEET_BUILD_WORKERS=$FLEET_BUILD_WORKERS
EOF
cat > "$HOME/.config/irreden/host.toml" <<EOF
# native-Windows fleet host CPU/build coordination — generated by setup-windows.sh.
# budget "auto" = all logical cores (nproc); this host runs the fleet alone.
[cpu]
budget = $FLEET_CPU_BUDGET

[concurrency]
workers = $FLEET_BUILD_WORKERS
queue_timeout_seconds = 600

[fleet]
# Centralized cross-device polling (#1394 Q2). "leader" polls GitHub and serves
# its ~/.fleet/state bundle to followers on the LAN; "follower" consumes the
# leader's bundle over the LAN instead of calling gh (set leader_host to the
# leader's LAN address/hostname). Exactly ONE host per GitHub account should be
# the leader; a single-host fleet is a leader. The leader opens one inbound TCP
# port (poll_port) on the LAN.
poll_role = "leader"
poll_port = 8477
# poll_role = "follower"
# leader_host = "192.168.1.10"   # required on a follower
EOF
if [[ "$FLEET_CPU_BUDGET" == "auto" ]]; then
    echo "  cpu budget=auto (nproc=$(nproc))  workers=$FLEET_BUILD_WORKERS  (per_build_max=$(( $(nproc) / FLEET_BUILD_WORKERS )))"
else
    echo "  cpu budget=$FLEET_CPU_BUDGET  workers=$FLEET_BUILD_WORKERS  (per_build_max=$(( FLEET_CPU_BUDGET / FLEET_BUILD_WORKERS )))"
fi

# --- 4. PATH (idempotent ~/.bashrc block) ----------------------------------
say "Putting fleet tool dirs on PATH (~/.bashrc)"
marker="# IRREDEN_ENGINE: fleet tool dirs"
# Idempotent + repointing: drop any prior marked block (marker line + its
# following export), then append a fresh one targeting this FLEET_CLONE — so a
# re-run with a different FLEET_CLONE moves PATH instead of stacking entries.
if [[ -f "$HOME/.bashrc" ]] && grep -qF "$marker" "$HOME/.bashrc"; then
    sed -i "\\|$marker|,+2d" "$HOME/.bashrc"
    echo "  removed previous fleet PATH block"
fi
cat >> "$HOME/.bashrc" <<EOF
$marker (setup-windows.sh; no Developer-Mode symlinks needed)
export PATH="$FLEET_CLONE/scripts/fleet:$FLEET_CLONE/engine/tools/bin:\$PATH"

EOF
echo "  set fleet tool dirs on PATH — run 'source ~/.bashrc' or open a new shell"

# --- 5. Fleet worktrees -----------------------------------------------------
# fleet-up creates/repairs these itself, but pre-creating them off origin/master
# makes the first launch fast and lets a build smoke-test run before going live.
say "Creating fleet worktrees off origin/master"
git -C "$FLEET_CLONE" fetch origin master --quiet
for role in $FLEET_ROLES; do
    wt="$FLEET_CLONE/.claude/worktrees/$role"
    branch="claude/$role-scratch"
    if git -C "$FLEET_CLONE" worktree list --porcelain | grep -qF "worktree $wt"; then
        echo "  exists: $role"
        continue
    fi
    if git -C "$FLEET_CLONE" worktree add --force -B "$branch" "$wt" origin/master >/dev/null 2>&1; then
        echo "  created: $role -> $branch"
    else
        echo "  WARN: could not create worktree for $role (fleet-up will create it on launch)" >&2
    fi
done

say "Done"
cat <<EOF
Next:
  1. source ~/.bashrc            # pick up the fleet tool dirs on PATH
  2. cd "$FLEET_CLONE"
  3. fleet-up dry-run            # creates the tmux 'fleet' session (agents stand by)
  4. tmux attach -t fleet        # watch; type to take a pane out of dry-run
  5. fleet-up live               # when ready for the real loop
Tear down any time with: fleet-down
EOF
