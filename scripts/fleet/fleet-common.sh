#!/usr/bin/env bash
# fleet-common.sh — shared helpers sourced by fleet-build, fleet-run, and fleet-run-targets.
#
# Source of truth: scripts/fleet/fleet-common.sh in the engine repo.
# Installed to ~/bin/fleet-common.sh (as a symlink) by scripts/fleet/install.sh.
#
# Usage:
#   _FLEET_COMMON_SH="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/fleet-common.sh"
#   source "$_FLEET_COMMON_SH"
#
# Works whether the calling script is invoked directly from the repo or
# via a ~/bin symlink, because all fleet scripts are symlinked into the
# same directory and fleet-common.sh is also symlinked there.

# Authentication routing is independent of the dispatch/reservation identity
# used by fleet_claim_liveness.py. Never put a credential in a pane record.
fleet_select_github_identity() {
    local identity="${1:?missing GitHub identity}" token token_bin
    case "$identity" in
        user)
            unset GH_TOKEN GITHUB_TOKEN
            export FLEET_GH_IDENTITY=user
            ;;
        app)
            token_bin="${FLEET_GH_TOKEN_BIN:-$(dirname "${BASH_SOURCE[0]}")/fleet-gh-token}"
            token=$(FLEET_GH_IDENTITY=app "$token_bin") || return 1
            if [[ -n "$token" ]]; then
                export GH_TOKEN="$token" FLEET_GH_IDENTITY=app
            else
                fleet_select_github_identity user
            fi
            ;;
        *) echo "invalid GitHub identity: $identity" >&2; return 1 ;;
    esac
}

# detect_engine_root — walk up from the git root to find the directory
# that contains CMakePresets.json (handles linked worktrees where the
# git root is a nested .claude/worktrees/… path).
#
# Engine-root fallback convention: any fleet script that needs the engine
# root as a fallback must use `${FLEET_ENGINE_ROOT:-$HOME/src/IrredenEngine}`
# (as on the next line), never a bare `$HOME/src/IrredenEngine` — non-standard
# clone paths (e.g. the Windows fleet) override the location via
# FLEET_ENGINE_ROOT. Prefer sourcing this helper and calling
# detect_engine_root over hand-rolling the fallback.
detect_engine_root() {
    local root
    root=$(git rev-parse --show-toplevel 2>/dev/null || echo "${FLEET_ENGINE_ROOT:-$HOME/src/IrredenEngine}")
    if [[ ! -f "$root/CMakePresets.json" ]]; then
        if [[ -f "$root/../../CMakePresets.json" ]]; then
            root="$(cd "$root/../.." && pwd)"
        elif [[ -f "$root/../CMakePresets.json" ]]; then
            root="$(cd "$root/.." && pwd)"
        fi
    fi
    echo "$root"
}

# canonicalize_path_spelling — normalize a path to one spelling so the two ways
# the same directory is spelled on native Windows/MSYS2 compare equal in a plain
# string containment test. `git rev-parse --show-toplevel` yields a Windows drive
# path (C:/Users/<account>) while an MSYS2 shell's $PWD yields the POSIX drive
# form (/c/Users/<account>); byte-compared they differ, so a naive prefix check
# reports the scope as "outside" the engine root even when it is the same tree.
#
# Canonical form: /<lowercase-drive>/<rest> with forward slashes, e.g. both
# `C:/Users/<account>` and `/c/Users/<account>` map to `/c/Users/<account>`.
# An MSYS mount point is a third spelling it leaves alone: `/tmp/x` stays
# `/tmp/x` while git's `C:/msys64/tmp/x` becomes `/c/msys64/tmp/x`. Compare two
# paths git printed (`rev-parse --show-toplevel`, `--show-prefix`) instead.
# On macOS/Linux every path
# is returned byte-unchanged: no POSIX absolute path begins with a `<letter>:`
# drive, and the single-letter-top-dir branch only rewrites an UPPERCASE drive
# letter (`/C/…` → `/c/…`), a spelling MSYS2's realpath never emits and a real
# POSIX mount effectively never uses — so the transforms are inert off-Windows.
# Kept bash-3.2 compatible (tr, not ${var,,}) for the /bin/bash and MSYS2 hosts.
canonicalize_path_spelling() {
    local p=$1
    # Backslashes -> forward slashes.
    p=${p//\\//}
    if [[ $p =~ ^([A-Za-z]):(/.*)?$ ]]; then
        # drive-letter form (C:/Users/<account>, c:) -> /c/Users/<account>, /c
        local drive rest
        drive=$(printf '%s' "${BASH_REMATCH[1]}" | tr '[:upper:]' '[:lower:]')
        rest=${BASH_REMATCH[2]}
        printf '/%s%s' "$drive" "$rest"
        return 0
    fi
    if [[ $p =~ ^/([A-Z])(/.*)?$ ]]; then
        # uppercase POSIX drive form (/C/Users/<account>) -> /c/Users/<account>
        local drive2 rest2
        drive2=$(printf '%s' "${BASH_REMATCH[1]}" | tr '[:upper:]' '[:lower:]')
        rest2=${BASH_REMATCH[2]}
        printf '/%s%s' "$drive2" "$rest2"
        return 0
    fi
    printf '%s' "$p"
}

# canonicalize_mounted_path — canonicalize_path_spelling for an absolute path
# that may sit under an MSYS mount point. There the shell's /tmp/x and git's
# C:/msys64/tmp/x name one directory, and only the mount table joins them;
# cygpath reads it and names the drive path for both. Hosts without cygpath get
# canonicalize_path_spelling alone.
canonicalize_mounted_path() {
    local p=$1 native
    if command -v cygpath >/dev/null 2>&1 && native=$(cygpath -am "$p" 2>/dev/null); then
        p=$native
    fi
    canonicalize_path_spelling "$p"
}

# fleet_worktree_registered <dir> — succeed only when Git recognizes <dir>
# as a worktree rooted at that directory. A directory inside another checkout
# can make rev-parse succeed after its own .git file disappears, so the root
# name comparison is part of the registration contract.
FLEET_WORKTREE_ERROR=""
fleet_worktree_registered() {
    local dir="$1" toplevel output
    FLEET_WORKTREE_ERROR=""
    if ! output=$(git -C "$dir" rev-parse --show-toplevel 2>&1); then
        FLEET_WORKTREE_ERROR="${output%%$'\n'*}"
        [[ -n "$FLEET_WORKTREE_ERROR" ]] || FLEET_WORKTREE_ERROR="git could not resolve the worktree"
        return 1
    fi
    toplevel="${output%%$'\n'*}"
    if [[ "$(basename "$toplevel")" != "$(basename "$dir")" ]]; then
        FLEET_WORKTREE_ERROR="resolves to $toplevel, not $dir"
        return 1
    fi
    return 0
}

# --- Model-class defaults (single source of truth) --------------------------
# CLI tier ALIASES on purpose ("opus[1m]", never "claude-opus-4-8[1m]"): the
# claude CLI resolves an alias to the NEWEST model of that tier at launch, so
# a new Opus/Fable/Sonnet release reaches the fleet on its next iteration with
# no edit anywhere — alias strings carry no version, so they never rot. Pin an
# explicit ID via FLEET_MODEL_* (env or ~/.fleet/fleet-up.conf) to freeze a
# class. "[1m]" selects the 1M-context variant and composes with aliases;
# sonnet stays the 200K alias (the 1M beta is not covered for Sonnet on this
# plan — see fleet-up's model notes). Consumers: fleet-up (boot resolution +
# fable probe ladder), fleet-dispatcher (standalone defaults), solo-architect
# (standalone fable default). Their inline `:-` backstops repeat these alias
# strings for the common-missing case — version-free, so no sync burden.
FLEET_FABLE_CANDIDATES_DEFAULT=("fable[1m]" "fable" "opus[1m]")
FLEET_OPUS_CLASS_DEFAULT="opus[1m]"
FLEET_SONNET_CLASS_DEFAULT="sonnet"

# fleet_model_tag <model> — short human label for pane borders/logs, derived
# programmatically so a new release never needs a label-map edit:
#   claude-opus-4-8[1m] -> "opus 4.8 1m"    opus[1m] -> "opus 1m"
#   claude-sonnet-5     -> "sonnet 5"       sonnet   -> "sonnet"
# Unknown shapes pass through unchanged (label degrades to the raw id).
fleet_model_tag() {
    local t="${1#claude-}"
    t="${t/\[1m\]/ 1m}"
    if [[ "$t" =~ ^([a-z]+)-([0-9]+)-([0-9]+)(.*)$ ]]; then
        t="${BASH_REMATCH[1]} ${BASH_REMATCH[2]}.${BASH_REMATCH[3]}${BASH_REMATCH[4]}"
    elif [[ "$t" =~ ^([a-z]+)-([0-9]+)(.*)$ ]]; then
        t="${BASH_REMATCH[1]} ${BASH_REMATCH[2]}${BASH_REMATCH[3]}"
    fi
    printf '%s' "$t"
}

# --- install-symlink freshness ---------------------------------------------
# New fleet scripts / role slash-commands / ir-* tools merge to master, but a
# host's ~/bin symlinks are only (re)created by install.sh — so a tool added
# mid-run is `command not found` on first use. The scout keeps the main clone
# fresh via `git pull`, which bumps a file's mtime ONLY when it changes/adds it, so
# "any install source newer than the last install.sh pass" is exactly "a
# tool ~/bin has not linked yet". fleet-up (bring-up) and fleet-dispatch-wrap
# (per pane) call fleet_install_maybe_refresh before launching a claude.
#
# Overridable for tests: FLEET_INSTALL_STAMP, FLEET_INSTALL_LOCK.

# fleet_main_clone_root [root] — resolve the MAIN clone from a repo root that
# may be a linked worktree (a worktree's `.git` is a file, not a dir). Mirrors
# install.sh's worktree->main-clone resolution so the stale-check compares the
# symlink target the scout pulls into, never an ephemeral/reset worktree tree.
fleet_main_clone_root() {
    local root="${1:-}"
    [[ -n "$root" ]] || root="$(detect_engine_root)"
    if [[ -f "$root/.git" ]]; then
        local main
        main="$(git -C "$root" worktree list --porcelain 2>/dev/null \
            | awk '/^worktree /{print $2; exit}')"
        [[ -n "$main" && -d "$main" ]] && root="$main"
    fi
    printf '%s' "$root"
}

# fleet_install_stale [main-clone-root] — exit 0 (stale) when the stamp is
# missing or any symlinked source is newer than it; exit 1 (fresh) otherwise.
# `find -print -quit` short-circuits on the first newer file, so the fresh
# common path is a handful of sub-ms stat walks. `-type f` skips the dirs
# themselves (e.g. scripts/fleet/__pycache__, whose mtime bumps on every .pyc
# write and would false-positive). Name globs mirror what install.sh links:
# every top-level scripts/fleet file, ir-* under engine/tools/bin, role-*.md
# under the engine + game commands dirs.
fleet_install_stale() {
    local root="${1:-$(fleet_main_clone_root)}"
    local stamp="${FLEET_INSTALL_STAMP:-$HOME/.fleet/state/.install-stamp}"
    [[ -f "$stamp" ]] || return 0   # never installed / stamp cleared -> stale
    local hit dir
    if [[ -d "$root/scripts/fleet" ]]; then
        hit=$(find "$root/scripts/fleet" -maxdepth 1 -type f -newer "$stamp" -print -quit 2>/dev/null)
        if [[ -n "$hit" ]]; then return 0; fi
    fi
    if [[ -d "$root/engine/tools/bin" ]]; then
        hit=$(find "$root/engine/tools/bin" -maxdepth 1 -type f -name 'ir-*' -newer "$stamp" -print -quit 2>/dev/null)
        if [[ -n "$hit" ]]; then return 0; fi
    fi
    for dir in "$root/.claude/commands" "$root/creations/game/.claude/commands"; do
        [[ -d "$dir" ]] || continue
        hit=$(find "$dir" -maxdepth 1 -type f -name 'role-*.md' -newer "$stamp" -print -quit 2>/dev/null)
        if [[ -n "$hit" ]]; then return 0; fi
    done
    return 1
}

# fleet_install_refresh [main-clone-root] — run install.sh --no-zshrc to re-link
# ~/bin, then bump the stamp. The stamp is bumped REGARDLESS of install.sh's
# exit code (install.sh also stamps on success): a host that CANNOT symlink
# (the Windows native-symlink hard-exit) still advances the stamp, so it
# degrades to one warning per new-tool-merge instead of one per dispatch.
# Callers guard with fleet_install_stale, so this only fires on a real change.
fleet_install_refresh() {
    local root="${1:-$(fleet_main_clone_root)}"
    local stamp="${FLEET_INSTALL_STAMP:-$HOME/.fleet/state/.install-stamp}"
    local installer="$root/scripts/fleet/install.sh"
    if [[ -x "$installer" ]]; then
        # --no-zshrc: an automated refresh must never edit the user's ~/.zshrc.
        IRREDEN_INSTALL_SKIP_ZSHRC=1 "$installer" --no-zshrc \
            || echo "fleet: install.sh auto-refresh exited non-zero (see above)" >&2
    fi
    mkdir -p "$(dirname "$stamp")" 2>/dev/null || true
    touch "$stamp" 2>/dev/null || true
}

# --- Dispatch targets ---------------------------------------------------------
#
# A dispatch target names one item of one lane, `<kind>:<repo>:<N>[:<extra>]`
# (`stack` carries its base PR number as <extra>; `verdict-replay` re-applies
# the verdict edge a PR's existing current-head review names). The kind vocabulary and each
# kind's fleet-claim acquire/release pair live HERE, once: fleet-dispatcher
# takes the claim (claim_target), fleet-dispatch-wrap parses and exports the
# target (FLEET_DISPATCH_*), fleet_task_class.py produces the lines, and the
# role docs' kind tables (FLEET-RUNTIME.md § The dispatch target) mirror this
# table. Rationale: docs/agents/FLEET.md § "Who takes the claim".
#
# `merge` is the one CLAIMLESS kind: the merger takes no fleet-claim lock or
# label (role-merger.md — `--force-with-lease` is its concurrency control and
# `fleet:merger-cooldown` its per-PR marker), so its claim, release, and label
# arms are empty strings. The dispatcher's in-flight dispatch records are the
# dedup; the completion contract reads the merger's own durable marks
# (fleet_completion.py assess_merge).
declare -A FLEET_TARGET_CLAIM=(
    [task]=claim [stack]=claim
    [feedback]=amending-claim [conflict]=resolving-claim [plan]=planning-claim
    [review]=review-claim [planreview]=review-claim [smoke]=review-claim
    [verdict-replay]=review-claim
    [merge]=""
)
declare -A FLEET_TARGET_RELEASE=(
    [task]=release [stack]=release
    [feedback]=amending-release [conflict]=resolving-release [plan]=planning-release
    [review]=review-release [planreview]=review-release [smoke]=review-release
    [verdict-replay]=review-release
    [merge]=""
)
# The lane claim LABEL prefix each kind's claim writes (`<prefix><host>-<agent>`)
# — what fleet-claim's claim arms compose (task/stack: cmd_claim's
# `fleet:claim-`; the rest: their _cmd_pr_label_claim prefix). The
# dispatcher's completion contract hands the composed label to
# fleet_completion.py, so the python holds no kind vocabulary.
# test_fleet_common_targets.sh pins this table against the fleet-claim source.
declare -A FLEET_TARGET_LABEL=(
    [task]="fleet:claim-" [stack]="fleet:claim-" [feedback]="fleet:amending-"
    [conflict]="fleet:resolving-" [plan]="fleet:planning-"
    [review]="fleet:reviewing-" [planreview]="fleet:reviewing-" [smoke]="fleet:reviewing-"
    [verdict-replay]="fleet:reviewing-"
    [merge]=""
)

# Marker-vouched claims have no worktree reservation and no pane affinity.
# Once their owning iteration disappears, retaining the label can only block
# another pane from serving the lane.
fleet_target_releases_on_first_abandon() {
    local kind="$1"
    case "${FLEET_TARGET_LABEL[$kind]:-}" in
        fleet:reviewing-|fleet:resolving-|fleet:planning-) return 0 ;;
        *) return 1 ;;
    esac
}

# Claim-label namespaces that arbitrate as one mutex. The table is symmetric:
# a one-sided entry lets the unregistered lane co-win after both POSTs race.
declare -A FLEET_CLAIM_EXCLUDES=(
    [fleet:amending-]="fleet:reviewing- fleet:resolving- fleet:claim-"
    [fleet:resolving-]="fleet:reviewing- fleet:amending- fleet:claim-"
    [fleet:reviewing-]="fleet:amending- fleet:resolving-"
    [fleet:claim-]="fleet:amending- fleet:resolving-"
)

# How long the merger lane leaves a target that a live claim holds before it
# looks again. A released claim need not change the merger projection, so only
# this deadline is sure to bring the target back.
FLEET_MERGER_HELD_RETRY_SECONDS="${FLEET_MERGER_HELD_RETRY_SECONDS:-300}"
[[ "$FLEET_MERGER_HELD_RETRY_SECONDS" =~ ^[1-9][0-9]*$ ]] || FLEET_MERGER_HELD_RETRY_SECONDS=300

# Ask for one tier-0 merger pass in $2 seconds unless an earlier deadline is
# already pending. $1 = the fleet state dir. The dispatcher arms the trigger at
# the deadline.
fleet_defer_tier0() {
    local at existing staged pending="$1/merger-retry-at"
    at=$(( $(date +%s) + $2 ))
    existing=$(cat "$pending" 2>/dev/null || true)
    if [[ "$existing" =~ ^[0-9]+$ ]] && (( existing <= at )); then
        return 0
    fi
    mkdir -p "$1"
    staged=$(mktemp "$1/.merger-retry.XXXXXX") || return 1
    printf '%s\n' "$at" > "$staged"
    mv "$staged" "$pending"
}

# The dispatch identity a PRE-CLAIM carries. fleet-dispatcher
# takes a target's claim BEFORE fleet-dispatch-wrap mints the iteration's real
# FLEET_DISPATCH_ID, so the ownership record fleet-claim writes on the
# `feedback` (amending) and `task`/`stack` arms would otherwise be stamped with
# an EMPTY id — which fleet_claim_liveness.py reads as "no identity to compare",
# letting any later role's pane heartbeat vouch for the claim. The dispatcher
# exports this sentinel for the pre-claim call instead. For an amend it reads
# as "claimed, iteration launching" and vouches LIVE until the pre-claim grace
# expires, and never as a superseded (confirmed-dead) id; the role's own step-a
# re-acquire overwrites it with the minted id. Otherwise it is an id that
# matches no dispatch, so past the grace only the live dispatch record (or a
# reservation) keeps the claim. Deliberately not a uuid shape, so it can never
# collide with a minted id. keep in sync with fleet_claim_liveness.DEFAULT_PRECLAIM_ID
FLEET_PRECLAIM_DISPATCH_ID="preclaim"

# `task:engine:1969` -> `task-engine-1969`: the one per-target file key
# (dispatch counts, abandonment, decline memory, salvage, handoff).
fleet_target_key() { printf '%s\n' "${1//:/-}"; }

# The abandon pin: a first-abandoned target whose pane can resume it through
# its session sidecar holds that pane for exactly one re-dispatch of the same
# target (fleet-dispatcher handle_abandoned_target). One file per agent:
# line 1 the target, line 2 the write epoch, line 3 the abandoned role.
# keep in sync with fleet_claim_liveness.py (abandon-pin/<agent>)
fleet_abandon_pin_file() {
    printf '%s\n' "${FLEET_STATE_DIR:-$HOME/.fleet/state}/abandon-pin/$1"
}

# fleet_abandon_pin_target <agent> — print the pinned target; exit 1 when the
# agent has no pin.
fleet_abandon_pin_target() {
    local f line=""
    f=$(fleet_abandon_pin_file "$1")
    [[ -f "$f" ]] || return 1
    IFS= read -r line < "$f" || true
    line="${line%$'\r'}"
    [[ -n "$line" ]] || return 1
    printf '%s\n' "$line"
}

# The worktrees a pane basename owns — the engine one and its game twin —
# one per line, existing ones only. $1 = basename, $2 = engine root
# (detected when omitted).
fleet_pane_worktrees() {
    local base="$1" engine="${2:-}" wt
    [[ -n "$engine" ]] || engine="$(detect_engine_root)"
    for wt in "$engine/.claude/worktrees/$base" "$engine/creations/game/.claude/worktrees/$base"; do
        [[ -d "$wt" ]] && printf '%s\n' "$wt"
    done
    return 0
}

# Remove every intent-to-add gitlink from a worktree's index and print the
# removed paths, one per line. `git add --intent-to-add` records an untracked
# nested repository as a gitlink with no object, and while that entry stands
# `git diff HEAD` exits 128 on a nested repository that has no commit, so no
# patch of the worktree can be written. The directory itself is not touched.
# A staged submodule reads `A.`, never `.A`, so it is not matched.
# $1 = worktree.
fleet_drop_intent_gitlinks() {
    local path
    while IFS= read -r path; do
        git -C "$1" rm --cached --quiet -- "$path" >/dev/null 2>&1 && printf '%s\n' "$path"
    done < <(git -C "$1" status --porcelain=v2 2>/dev/null | tr -d '\r' \
        | sed -n 's/^1 \.A S[^ ]* [0-7]* [0-7]* [0-7]* [0-9a-f]* [0-9a-f]* //p')
    return 0
}

# fleet_parse_target <target> — split into FLEET_TARGET_KIND / _REPO / _NUM /
# _EXTRA. Exit 1 on anything malformed (unknown kind, a repo other than
# engine|game, a non-numeric N), with all four left EMPTY: a caller must never
# act on a partial parse (the dual-spelling lesson, scripts/fleet/CLAUDE.md).
fleet_parse_target() {
    FLEET_TARGET_KIND="" FLEET_TARGET_REPO="" FLEET_TARGET_NUM="" FLEET_TARGET_EXTRA=""
    local kind repo num extra
    IFS=: read -r kind repo num extra <<< "${1:-}"
    [[ -n "$kind" && -n "${FLEET_TARGET_CLAIM[$kind]+x}" ]] || return 1
    [[ "$repo" == engine || "$repo" == game ]] || return 1
    [[ "$num" =~ ^[0-9]+$ ]] || return 1
    FLEET_TARGET_KIND="$kind" FLEET_TARGET_REPO="$repo"
    FLEET_TARGET_NUM="$num" FLEET_TARGET_EXTRA="$extra"
}

# fleet_repo_ns <repo> — set FLEET_NS to fleet-claim's global namespace flag
# for <repo> (`--repo game`, which must precede the subcommand), or to nothing
# for engine. Expand it as ${FLEET_NS[@]+"${FLEET_NS[@]}"} — safe under `set -u`
# on every bash the fleet runs.
fleet_repo_ns() {
    FLEET_NS=()
    [[ "${1:-}" == game ]] && FLEET_NS=(--repo game)
    return 0
}

# fleet_release_assignment <target> <agent> — release the lane claim the
# dispatcher took under <agent> for a target that will not be worked:
# fleet-dispatcher's launch failed after a successful pre-claim, or
# fleet-dispatch-wrap resumed a prior session and discarded the fresh
# assignment. Best-effort by design: both callers sit on discard paths where
# a failed release only means the claim waits for its TTL reaper instead.
fleet_release_assignment() {
    local target="$1" agent="$2" pinned
    fleet_parse_target "$target" || return 0
    # A pin never outlives the claim it holds the pane for.
    if pinned=$(fleet_abandon_pin_target "$agent") && [[ "$pinned" == "$target" ]]; then
        rm -f "$(fleet_abandon_pin_file "$agent")"
    fi
    fleet_repo_ns "$FLEET_TARGET_REPO"
    local sub="${FLEET_TARGET_RELEASE[$FLEET_TARGET_KIND]}"
    # A claimless kind (`merge`) took nothing, so there is nothing to hand back.
    [[ -n "$sub" ]] || return 0
    if [[ "$sub" == release ]]; then
        # A task release takes no agent; it drops the FS lock, the claim
        # label, and the worktree reservation `claim` auto-wrote.
        fleet-claim ${FLEET_NS[@]+"${FLEET_NS[@]}"} release "$FLEET_TARGET_NUM" >/dev/null 2>&1 || true
    else
        fleet-claim ${FLEET_NS[@]+"${FLEET_NS[@]}"} "$sub" "$FLEET_TARGET_NUM" "$agent" >/dev/null 2>&1 || true
    fi
}

# fleet_mkdir_excl <path> — the exclusive-create primitive behind every fleet
# directory mutex. Exit 0 only when THIS call created <path>; nonzero, with the
# directory untouched, on contention or any other create failure (missing
# python3 included, so a broken host fails closed rather than unlocked).
#
# Deliberately not the external `mkdir` utility: uutils coreutils (Ubuntu
# 26.04's default /usr/bin/mkdir) can report success to both of two concurrent
# creators of one path. Python's os.mkdir is the bare mkdir(2) call, which the
# kernel makes exclusive, and it applies the caller's umask exactly as
# mkdir(1) does. Locks stay directories (not noclobber files, not flock, which
# macOS lacks) because callers keep owner tokens and holder pids inside them.
# The path travels via argv so MSYS converts it on native Windows.
# tests/test_fleet_mkdir_excl.sh races it and ratchets every production caller.
fleet_mkdir_excl() {
    if (( $# != 1 )) || [[ -z "$1" ]]; then
        echo "fleet_mkdir_excl: expected exactly one non-empty path" >&2
        return 2
    fi
    python3 -c '
import os, sys
try:
    os.mkdir(sys.argv[1])
except FileExistsError:
    sys.exit(1)
except OSError as e:
    sys.stderr.write("fleet_mkdir_excl: %s\n" % e)
    sys.exit(1)
' "$1"
}

# fleet_pid_lock_acquire <dir> [<pid>] — take a directory lock that records its
# holder's pid (default $$) and is broken only when that holder is dead. Exit 0
# = held by <pid>; 1 = held by a live process, or another contender is breaking
# it; 2 = no path. The lock holds `pid`, `started` (epoch seconds) and `token`
# (unique to this publication).
#
# The pid is inside the directory before the directory appears at <dir>: it is
# built under a private sibling name and renamed into place. Create-then-stamp
# is wrong here: its pid-less moment reads as an abandoned lock, and a second
# contender removes it and wins as well. rename(2) refuses a non-empty target,
# which every published lock is; on POSIX it does replace an EMPTY directory,
# which only a process that crashed mid-create under some other protocol leaves.
#
# Breaking is serialized per lock publication, on tickets
# <dir>.break-<identity>-<n> published the same way with the pid of the process
# that does the rename. A breaker takes ticket n+1 only past a ticket n whose
# holder is dead, so a live breaker keeps the right to break however long it is
# descheduled, and whether or not its caller survives; expiring it by age would
# let a successor replace the lock and the resumed breaker move the replacement
# aside. Under its ticket a breaker re-judges the holder and renames <dir> aside
# only if <dir> still carries the identity the ticket names. Tickets are
# removed once that publication is gone, and one re-created afterwards finds
# the identity changed and moves nothing. A pid-less <dir> is held until
# FLEET_PID_LOCK_GRACE_SECS old (default 30).
#
# Sets FLEET_PID_LOCK_BROKEN to the dead holder's pid ("none" when pid-less)
# when this call broke a stale lock, else empty. Test seams, each holding the
# caller at a point by creating <hold>/paused (its content the waiting pid,
# there from the moment the path exists) and waiting until it is removed (30 s
# at most): FLEET_PID_LOCK_PUBLISH_HOLD=<hold>
# pauses each lock publish stamped but not yet renamed (tickets excepted);
# FLEET_PID_LOCK_BREAK_HOLD=<hold> pauses a breaker holding its ticket, the
# identity verified, just before it renames <dir> aside.
# tests/test_fleet_pid_lock.sh drives it and races both paths.
fleet_pid_lock_acquire() {
    local dir="${1:-}" pid="${2:-$$}" holder
    FLEET_PID_LOCK_BROKEN=""
    if [[ -z "$dir" ]]; then
        echo "fleet_pid_lock_acquire: expected a lock path" >&2
        return 2
    fi
    _fleet_pid_lock_publish "$dir" "$pid" "${FLEET_PID_LOCK_PUBLISH_HOLD:-}" && return 0
    holder=$(cat "$dir/pid" 2>/dev/null || true)
    # Our own pid is this process (an exec'd image keeps it) or a dead
    # holder's pid recycled to us; either way nobody else holds the lock.
    [[ "${holder%$'\r'}" == "$pid" ]] && return 0
    _fleet_pid_lock_break_stale "$dir" || return 1
    _fleet_pid_lock_publish "$dir" "$pid" "${FLEET_PID_LOCK_PUBLISH_HOLD:-}"
}

# fleet_pid_lock_release <dir> <token> — remove only the publication whose
# token the caller observed after acquiring it. A renamed replacement is never
# removed, even when a process id has been recycled.
fleet_pid_lock_release() {
    if (( $# != 2 )) || [[ -z "$1" || -z "$2" ]]; then
        echo "fleet_pid_lock_release: expected a lock path and owner token" >&2
        return 2
    fi
    python3 -c '
import os, re, shutil, sys
lock, token = os.path.normpath(sys.argv[1]), sys.argv[2]
if not re.fullmatch(r"[A-Za-z0-9_]+", token):
    sys.exit(2)
try:
    with open(os.path.join(lock, "token")) as f:
        current = f.read().strip()
except OSError:
    sys.exit(1)
if current != token:
    sys.exit(1)
aside = "%s.release-%d" % (lock, os.getpid())
try:
    os.rename(lock, aside)
except OSError:
    sys.exit(1)
try:
    with open(os.path.join(aside, "token")) as f:
        moved = f.read().strip()
except OSError:
    moved = ""
if moved != token:
    try:
        os.rename(aside, lock)
    except OSError:
        pass
    sys.exit(1)
shutil.rmtree(aside)
' "$1" "$2"
}

# Shared by the identity reader and the break step: a lock's identity is its
# token, or its inode for a token-less directory another protocol left.
_FLEET_PID_LOCK_PY='
import os, re, sys, time
def identity(path):
    try:
        with open(os.path.join(path, "token")) as f:
            token = f.read().strip()
        if re.fullmatch(r"[A-Za-z0-9_]+", token):
            return "t" + token
    except FileNotFoundError:
        pass
    return "i%d" % os.stat(path).st_ino
def hold_at(hold):
    if not hold:
        return
    paused = os.path.join(hold, "paused")
    staged = "%s.%d" % (paused, os.getpid())
    with open(staged, "w") as f:
        f.write("%d\n" % os.getpid())
    os.replace(staged, paused)
    deadline = time.time() + 30
    while os.path.exists(paused) and time.time() < deadline:
        time.sleep(0.01)
'

# _fleet_pid_lock_publish <dir> <pid> [<hold>]
_fleet_pid_lock_publish() {
    python3 -c "$_FLEET_PID_LOCK_PY"'
import shutil, tempfile
lock, pid = os.path.normpath(sys.argv[1]), sys.argv[2]
parent, base = os.path.split(lock)
prefix = "." + base + ".init-"
try:
    tmp = tempfile.mkdtemp(prefix=prefix, dir=parent or ".")
except OSError as e:
    sys.stderr.write("fleet_pid_lock_acquire: %s\n" % e)
    sys.exit(1)
try:
    umask = os.umask(0)
    os.umask(umask)
    os.chmod(tmp, 0o777 & ~umask)
    token = os.path.basename(tmp)[len(prefix):]
    for name, value in (("pid", pid), ("started", str(int(time.time()))), ("token", token)):
        with open(os.path.join(tmp, name), "w", newline="\n") as f:
            f.write(value + "\n")
    hold_at(sys.argv[3] if len(sys.argv) > 3 else "")
    os.rename(tmp, lock)
except OSError:
    shutil.rmtree(tmp, ignore_errors=True)
    sys.exit(1)
' "$@"
}

# Prints <path>'s identity; exit 1 when it is gone.
_fleet_pid_lock_ident() {
    python3 -c "$_FLEET_PID_LOCK_PY"'
try:
    print(identity(sys.argv[1]))
except OSError:
    sys.exit(1)
' "$1" 2>/dev/null | tr -d '\r'
    (( PIPESTATUS[0] == 0 ))
}

# Prints <path>'s age in whole seconds, or a huge age when it is gone.
_fleet_pid_lock_age() {
    python3 -c '
import os, sys, time
try:
    print(max(0, int(time.time() - os.path.getmtime(sys.argv[1]))))
except OSError:
    print(2 ** 31)
' "$1" 2>/dev/null | tr -d '\r'
}

# _fleet_pid_lock_holder_alive <pid> — a sandbox denies the probe of a live
# process outside it, so only "no such process" reads as dead.
_fleet_pid_lock_holder_alive() {
    local denied
    denied=$(LC_ALL=C kill -0 "$1" 2>&1) || [[ "$denied" == *"not permitted"* ]]
}

# _fleet_pid_lock_stale <dir> <grace> — 0 when <dir>'s holder is dead, or it
# is pid-less and grace-old.
_fleet_pid_lock_stale() {
    local holder age
    holder=$(cat "$1/pid" 2>/dev/null || true)
    holder=${holder%$'\r'}
    if [[ -n "$holder" ]]; then
        ! _fleet_pid_lock_holder_alive "$holder"
    else
        age=$(_fleet_pid_lock_age "$1")
        [[ "$age" =~ ^[0-9]+$ ]] && (( age >= $2 ))
    fi
}

# _fleet_pid_lock_break_stale <dir> — 0 when <dir> is no longer the stale
# publication it was (broken here, or gone), so a publish may follow.
_fleet_pid_lock_break_stale() {
    local dir="$1" grace="${FLEET_PID_LOCK_GRACE_SECS:-30}"
    local ident out n holder k rc=0
    ident=$(_fleet_pid_lock_ident "$dir") || return 0
    _fleet_pid_lock_stale "$dir" "$grace" || return 1
    out=$(_fleet_pid_lock_break_ticketed "$dir" "$ident" "$grace") || rc=$?
    read -r n holder <<<"$out"
    # A ticket outlives a break that left the publication in place, so the
    # next contender passes over it only once its breaker is dead.
    (( rc == 0 || rc == 3 )) || return 1
    for (( k = 1; k <= ${n:-0}; k++ )); do
        rm -rf "$dir.break-$ident-$k"
    done
    (( rc == 0 )) && FLEET_PID_LOCK_BROKEN="${holder:-none}"
    return 0
}

# _fleet_pid_lock_break_ticketed <dir> <ident> <grace> — prints "<n> <holder>"
# (the ticket taken, the stale holder's pid) and exits 0 broken, 3 gone, 1 not
# broken. A subshell, so the pid stamped on its ticket is the process that
# execs into the rename: a ticket naming the caller would read as dead once the
# caller is killed, while the rename it fences could still run.
_fleet_pid_lock_break_ticketed() (
    dir="$1" ident="$2" grace="$3" me=$BASHPID n=1 max_tickets=32
    while :; do
        (( n > max_tickets )) && exit 1
        ticket="$dir.break-$ident-$n"
        _fleet_pid_lock_publish "$ticket" "$me" >/dev/null 2>&1 && break
        holder=$(cat "$ticket/pid" 2>/dev/null || true)
        holder=${holder%$'\r'}
        [[ -n "$holder" ]] || exit 1
        _fleet_pid_lock_holder_alive "$holder" && exit 1
        n=$((n + 1))
    done
    holder=$(cat "$dir/pid" 2>/dev/null || true)
    printf '%s %s\n' "$n" "${holder%$'\r'}"
    [[ "$(_fleet_pid_lock_ident "$dir")" == "$ident" ]] || exit 3
    _fleet_pid_lock_stale "$dir" "$grace" || exit 1
    exec >/dev/null python3 -c "$_FLEET_PID_LOCK_PY"'
import shutil
lock, ident = os.path.normpath(sys.argv[1]), sys.argv[2]
try:
    if identity(lock) != ident:
        sys.exit(3)
except OSError:
    sys.exit(3)
hold_at(sys.argv[3])
aside = "%s.stale-%d" % (lock, os.getpid())
try:
    os.rename(lock, aside)
except FileNotFoundError:
    sys.exit(3)
except OSError:
    sys.exit(1)
try:
    moved = identity(aside)
except OSError:
    moved = ""
if moved != ident:
    try:
        os.rename(aside, lock)
    except OSError:
        pass
    sys.exit(1)
shutil.rmtree(aside, ignore_errors=True)
' "$dir" "$ident" "${FLEET_PID_LOCK_BREAK_HOLD:-}"
)

# fleet_install_maybe_refresh [main-clone-root] — the guarded entry point both
# hooks call. Stale-check first (sub-ms common path); if stale, take an atomic
# directory lock (fleet_mkdir_excl, the primitive fleet-claim uses; NOT flock,
# absent on macOS) so
# concurrent pane dispatches don't race install.sh's `ln -sf` + stamp, re-check
# under the lock (double-checked locking — a peer may have just refreshed), and
# refresh. Never blocks dispatch: a crashed lock holder is stolen after 1 min,
# and a live holder is waited on only briefly before proceeding anyway.
fleet_install_maybe_refresh() {
    local root="${1:-$(fleet_main_clone_root)}"
    fleet_install_stale "$root" || return 0   # fresh -> zero work

    local lock="${FLEET_INSTALL_LOCK:-$HOME/.fleet/state/.install-refresh.lock}"
    local wait_secs="${FLEET_INSTALL_WAIT_SECS:-1}"
    local wait_max="${FLEET_INSTALL_WAIT_MAX:-12}"
    mkdir -p "$(dirname "$lock")" 2>/dev/null || true
    local waited=0
    while ! fleet_mkdir_excl "$lock" 2>/dev/null; do
        # Steal a lock a crashed holder left behind (install.sh finishes in a
        # couple seconds, so >1 min old means the holder died).
        if [[ -n "$(find "$lock" -maxdepth 0 -mmin +1 2>/dev/null)" ]]; then
            rmdir "$lock" 2>/dev/null || true
            continue
        fi
        # A live peer holds it. If its refresh already made us fresh, we're done.
        fleet_install_stale "$root" || return 0
        sleep "$wait_secs"
        waited=$((waited + 1))
        if (( waited >= wait_max )); then return 0; fi   # cap -> proceed, don't wedge dispatch
    done
    if fleet_install_stale "$root"; then
        fleet_install_refresh "$root"
    fi
    rmdir "$lock" 2>/dev/null || true
}

# --- Worktree settings -------------------------------------------------------

# worktree_tool_shell — print the shell a pane's Bash tool should run under, or
# nothing to leave the harness's own choice. The harness otherwise runs the host
# user's login shell; under zsh, unquoted variables do not split and "$V:h" is a
# history modifier, so bash-shaped commands misread without an error. Native
# Windows already uses Git Bash, and macOS's system bash 3.2 lacks what the
# fleet's commands assume.
worktree_tool_shell() {
    case "$(uname -s)" in
        MINGW*|MSYS*|CYGWIN*) return 0 ;;
    esac
    if (( BASH_VERSINFO[0] >= 4 )) && [[ "$BASH" == /* && -x "$BASH" ]]; then
        printf '%s\n' "$BASH"
    fi
}

# fleet_write_worktree_settings <engine-root> <game-root> [<blob>] — bring every
# fleet worktree's .claude/settings.local.json up to date with the engine clone's
# generator. With <blob>, the program is that object of the clone, so an edit to
# the file on disk cannot change what runs. Prints the absolute path of each
# worktree whose file changed. Non-zero when any could not be written; stderr
# names it.
fleet_write_worktree_settings() {
    local tool_shell statuses
    tool_shell="$(worktree_tool_shell)"
    if [[ -z "${3:-}" ]]; then
        python3 "$1/scripts/fleet/fleet_worktree_settings.py" \
            "$1" "$2" "$tool_shell" | tr -d '\r'
        return "${PIPESTATUS[0]}"
    fi
    git -C "$1" cat-file blob "$3" | python3 - "$1" "$2" "$tool_shell" | tr -d '\r'
    statuses=("${PIPESTATUS[@]}")
    # Python exits 0 on the empty program a failed read leaves it.
    (( statuses[1] == 0 )) || return "${statuses[1]}"
    return "${statuses[0]}"
}

# --- Persistent-daemon source surface + reload gate ------------------------
#
# The two persistent fleet daemons (fleet-dispatcher, bash; fleet-state-scout,
# python) bind their code once — bash parses a function body at exec, python
# binds modules at import — so a merged fix reaches their disk and never their
# memory. These two helpers back the tick-boundary self-reload that closes
# that gap; the daemons hash their own load-time source surface each tick and
# `exec` themselves when it moves. See docs/agents/FLEET-CACHE.md
# §"Daemon source staleness".

# _fleet_digest_stdin — one content digest of stdin, hex, whatever is
# installed. This is change detection, not crypto: cksum is a legitimate
# last resort because the only property required is "different bytes ⇒
# different string, same bytes ⇒ same string within one daemon lifetime".
_fleet_digest_stdin() {
    if command -v shasum >/dev/null 2>&1; then
        shasum -a 256 | awk '{print $1}'
    elif command -v sha256sum >/dev/null 2>&1; then
        sha256sum | awk '{print $1}'
    elif command -v cksum >/dev/null 2>&1; then
        cksum | awk '{print $1 "-" $2}'
    else
        return 1
    fi
}

# fleet_surface_hash <file>... — aggregate digest over the listed files.
#
# The digested stream is path-interleaved — `<basename>\n<digest-or-MISSING>\n`
# per entry, in the order given — so the hash moves when a file's CONTENT
# changes, when an entry is ADDED or REMOVED from the surface, and when a file
# APPEARS or DISAPPEARS on disk. That last case is why a missing file hashes to
# a distinct `MISSING` token rather than being skipped: fleet-dispatcher's
# surface includes $FLEET_CONF unconditionally, and an operator creating or
# deleting that conf is exactly as much a source change as editing it.
#
# Basenames rather than full paths keep the aggregate stable across install
# locations (repo checkout vs ~/bin symlink farm), which is what lets the
# scout publish its aggregate into state.json as a comparable revision.
#
# Prints the aggregate hex to stdout. Returns 1 if no digest tool exists, so
# a caller can degrade to "reload disabled" rather than to "surface never
# changes" (an empty-string hash would compare equal forever).
fleet_surface_hash() {
    local f digest stream=""
    for f in "$@"; do
        if [[ -f "$f" ]]; then
            digest="$(_fleet_digest_stdin <"$f")" || return 1
        else
            digest="MISSING"
        fi
        stream+="$(basename -- "$f")"$'\n'"$digest"$'\n'
    done
    printf '%s' "$stream" | _fleet_digest_stdin
}

# fleet_reload_gate <state-file> <max> <window-secs> — oscillation cap.
#
# Records this reload ATTEMPT in <state-file> (one epoch second per line,
# entries outside the window pruned), then reports whether the attempt count
# inside the window is still within <max>. Returns 0 to allow the reload, 1 to
# suppress it.
#
# <max> is the number of attempts PERMITTED per window: 3 allows three reloads
# and refuses the fourth, 1 allows one, 0 disables reloading. The attempt is
# counted before the comparison, so the comparison must be `<=` — a `<` spends
# one of the operator's permitted reloads and leaves `<max> 1` with none, with
# no runtime signal to distinguish that from a quiet source surface.
#
# A refused attempt is still recorded, so a source file that keeps moving holds
# the cap shut while the operator is mid-edit; the window drains from the last
# attempt, refused or not.
fleet_reload_gate() {
    local state_file="$1" max="$2" window="$3"
    local now cutoff count=0 kept="" ts
    now=$(date +%s 2>/dev/null) || return 0   # no clock -> don't block the reload
    cutoff=$((now - window))
    if [[ -f "$state_file" ]]; then
        while IFS= read -r ts; do
            [[ "$ts" =~ ^[0-9]+$ ]] || continue
            (( ts > cutoff )) || continue
            kept+="$ts"$'\n'
            count=$((count + 1))
        done <"$state_file"
    fi
    kept+="$now"$'\n'
    count=$((count + 1))
    mkdir -p "$(dirname "$state_file")" 2>/dev/null || true
    printf '%s' "$kept" >"$state_file" 2>/dev/null || true
    (( count <= max ))
}

# fleet_env_override_names — space-separated names of the fleet knobs
# (`FLEET_*`, plus the legacy `OPUS_MODEL` / `SONNET_MODEL`) exported in THIS
# process's environment.
#
# fleet-up calls it before resolving anything and hands the answer to the
# dispatcher's launch as FLEET_ENV_OVERRIDES. fleet-up exports every knob it
# resolved — from the conf, its defaults, or its model probe — under the knob's
# own name, so the dispatcher inherits a value it cannot tell apart from an
# operator's `export`.
# The list is that distinction: a knob it names is an override, and any other
# inherited knob is a resolution the dispatcher redoes from the conf. Without
# it a self-reload re-reads an edited conf and then lets the value that conf
# held at launch shadow it.
fleet_env_override_names() {
    local name names=()
    for name in $(compgen -e); do
        case "$name" in
            FLEET_*|OPUS_MODEL|SONNET_MODEL) names+=("$name") ;;
        esac
    done
    printf '%s' "${names[*]-}"
}

# fleet_native_pid_host — true where a pid written by a native Python daemon is
# a Windows pid, which bash's kill (MSYS pids) can neither see nor signal.
# FLEET_SCOUT_REAP_OSTYPE overrides the platform probe so every arm is testable
# from one host.
fleet_native_pid_host() {
    case "${FLEET_SCOUT_REAP_OSTYPE:-$OSTYPE}" in
        msys*|cygwin*) return 0 ;;
    esac
    return 1
}

# _fleet_path_identity <path> — one lowercase spelling per file: symlinks
# followed, so a scout started through ~/bin and the same scout after a
# self-reload (which execs the resolved path) compare equal.
_fleet_path_identity() {
    local p
    p=$(canonicalize_path_spelling "$1")
    [[ ! -e "$p" ]] || p=$(readlink -f "$p" 2>/dev/null || printf '%s' "$p")
    ! command -v cygpath >/dev/null 2>&1 || p=$(cygpath -m "$p")
    printf '%s' "$p" | tr '[:upper:]' '[:lower:]'
}

# _fleet_split_windows_argv <command line> — decode it into the caller's array
# `tokens` as the C runtime decodes it for a native process: a blank outside
# quotes ends an argument; 2n backslashes before a quote are n backslashes and
# the quote delimits; one more makes the quote text; any other backslash is
# text. The program name comes first and has no escapes. Fails, with the
# arguments before that point in `tokens`, at a quote left open and at a doubled
# quote inside quotes, which C runtimes read in different ways.
_fleet_split_windows_argv() {
    local rest arg="" started=0 quoted=0 slashes
    local program=$'^[ \t]*(([^ \t"]|"[^"]*")+)(.*)$' blanks=$'^[ \t]+'
    local bare=$'^[^ \t"\\\\]+' inside='^[^"\\]+' escape='^(\\+)("?)'
    tokens=()
    [[ "$1" =~ $program ]] || return 1
    tokens+=("${BASH_REMATCH[1]//\"/}")
    rest=${BASH_REMATCH[3]}
    while [[ -n "$rest" ]]; do
        if (( ! quoted )) && [[ "$rest" =~ $blanks ]]; then
            (( ! started )) || tokens+=("$arg")
            arg="" started=0
            rest=${rest:${#BASH_REMATCH[0]}}
            continue
        fi
        started=1
        if [[ "$rest" =~ $escape ]]; then
            slashes=${BASH_REMATCH[1]}
            rest=${rest:${#slashes}}
            if [[ -n "${BASH_REMATCH[2]}" ]]; then
                if (( ${#slashes} % 2 )); then
                    arg+=${slashes:0:${#slashes} / 2}'"'
                    rest=${rest:1}
                    continue
                fi
                slashes=${slashes:0:${#slashes} / 2}
            fi
            arg+=$slashes
        elif [[ "$rest" == '"'* ]]; then
            (( ! quoted )) || [[ "$rest" != '""'* ]] || return 1
            quoted=$((1 - quoted))
            rest=${rest:1}
        else
            (( quoted )) && [[ "$rest" =~ $inside ]] || [[ "$rest" =~ $bare ]]
            arg+=${BASH_REMATCH[0]}
            rest=${rest:${#BASH_REMATCH[0]}}
        fi
    done
    (( ! quoted )) || return 1
    (( ! started )) || tokens+=("$arg")
}

# fleet_scout_daemon_script <command line> — print the script path when the
# command line is a scout daemon's, `?` when it may be one but cannot be read
# with certainty, else fail. The options before the script follow CPython's own
# grammar: single letters that group, the last of which may take a value, and
# -c, -m or a lone `-` in place of a script. An option outside that grammar, or
# an argument that cannot be decoded, gives `?`, so a form nobody listed can
# neither select a process to stop nor hide a scout. Keep both functions in sync
# with split_windows_argv and is_scout_daemon_argv in fleet-health;
# test_fleet_up_scout_reap.sh runs the pairs over one list and checks them
# against a real interpreter.
fleet_scout_daemon_script() {
    local flags='[bBdEiIOPqRsStuvx]*' unquoted=${1//\"/} name script decoded=1 i=1
    local -a tokens=()
    # Windows finds the script under any case of its name.
    [[ "${unquoted,,}" == *fleet-state-scout* ]] || return 1
    _fleet_split_windows_argv "$1" || decoded=0
    name=${tokens[0]-}
    name=${name##*[\\/]}
    [[ "${name,,}" == python* ]] || return 1
    while [[ "${tokens[i]-}" == -?* ]]; do
        if [[ "${tokens[i]}" =~ ^-(${flags}[cmhV?]|-version$|-help) ]]; then
            return 1
        elif [[ "${tokens[i]}" =~ ^-(${flags}[WX]|-check-hash-based-pycs)$ ]]; then
            i=$((i + 2))
        elif [[ "${tokens[i]}" =~ ^-${flags}([WX].*)?$ ]]; then
            i=$((i + 1))
        elif [[ "${tokens[i]}" == -- ]]; then
            i=$((i + 1))
            break
        else
            printf '?'
            return 0
        fi
    done
    if (( i >= ${#tokens[@]} && ! decoded )); then
        printf '?'
        return 0
    fi
    script=${tokens[i]-}
    script=${script//\\//}
    name=${script##*/}
    [[ "${name,,}" == fleet-state-scout ]] || return 1
    for (( i++; i < ${#tokens[@]}; i++ )); do
        case "${tokens[i]}" in
            --once|--print-surface|--exit-with-parent|-h|--help) return 1 ;;
        esac
    done
    (( decoded )) || script='?'
    printf '%s' "$script"
}

# _fleet_windows_processes — `<windows pid> <creation time> <command line>` for
# every live process on the host, the command line only for a Python one, and `?`
# for a Python one whose command line Windows does not give, as it does for a
# process that is exiting or belongs to an elevated session. Line breaks become a
# space to keep one row per process; every other character stays, because two
# checkouts' paths may differ only in their spacing. Fails when the process table
# cannot be read, which is not the same as empty.
_fleet_windows_processes() {
    local table
    # shellcheck disable=SC2016  # PowerShell variables, not bash ones
    table=$(powershell -NoProfile -Command \
        '$ErrorActionPreference = "Stop"; Get-CimInstance Win32_Process -OperationTimeoutSec 20 | ForEach-Object { $born = 0; if ($_.CreationDate) { $born = $_.CreationDate.ToFileTimeUtc() }; $line = ""; if ($_.Name -like "python*") { $line = $_.CommandLine -replace "[\r\n]+", " "; if (-not $line) { $line = "?" } }; [string]$_.ProcessId + " " + $born + " " + $line }' \
        2>/dev/null) || return 1
    printf '%s\n' "${table//$'\r'/}"
}

# _fleet_stop_windows_process <windows pid> <creation time> — end that process
# and no other. Windows can hand the pid to a new process at any moment after
# the table was read, so the open handle comes first: it pins the pid, the
# creation time then proves whose it is, and Kill goes through the same handle.
_fleet_stop_windows_process() {
    # shellcheck disable=SC2016  # PowerShell variables, not bash ones
    powershell -NoProfile -Command "\$id = $1; \$born = $2; "'$ErrorActionPreference = "Stop"; $p = Get-Process -Id $id; if ($null -eq $p.Handle) { exit 1 }; $now = Get-CimInstance Win32_Process -Filter "ProcessId=$id" -OperationTimeoutSec 20; if ($null -eq $now -or $now.CreationDate.ToFileTimeUtc() -ne $born) { exit 1 }; $p.Kill()' \
        >/dev/null 2>&1
}

# _fleet_publish_pid_file <new-file> <pid-file> — move <new-file> to <pid-file>
# unless a scout has published there, in which case the scout's file stays and
# <new-file> goes. Fails, keeping <new-file>, when the move fails and no file is
# there. Each arm is one step that refuses an existing target, so no scout can
# publish in between; `mv -n` may look first and rename after. On Windows that
# is File.Move, because a hard link needs a filesystem that has them. The paths
# travel in the environment, which leaves nothing to quote.
_fleet_publish_pid_file() {
    local from="$1" to="$2"
    if ! fleet_native_pid_host; then
        ln "$from" "$to" 2>/dev/null || [[ -e "$to" ]] || return 1
        rm -f "$from"
        return 0
    fi
    if command -v cygpath >/dev/null 2>&1; then
        from=$(cygpath -w "$from")
        to=$(cygpath -w "$to")
    fi
    # shellcheck disable=SC2016  # PowerShell variables, not bash ones
    FLEET_MOVE_FROM="$from" FLEET_MOVE_TO="$to" powershell -NoProfile -Command \
        '$ErrorActionPreference = "Stop"; [System.IO.File]::Move($env:FLEET_MOVE_FROM, $env:FLEET_MOVE_TO)' \
        >/dev/null 2>&1 || [[ -e "$2" ]] || return 1
    rm -f "$1"
}

# fleet_pid_record <pid-file> — the file's content without the whitespace around
# it, or nothing when it cannot be read. Whitespace inside stays, and a NUL byte,
# which bash would drop from the captured text, reads as `?`: removing either
# would join two numbers into the pid of a process the file never named.
fleet_pid_record() {
    local record
    record=$(cat "$1" 2>/dev/null | LC_ALL=C tr '\000' '?' || true)
    record=${record#"${record%%[![:space:]]*}"}
    printf '%s' "${record%"${record##*[![:space:]]}"}"
}

# _fleet_drop_pid_file <pid-file> <pid> — remove the file if it still records
# <pid>; fail, leaving the file in place, when it records anything else. The
# rename takes the file before its content is read, so a scout that publishes
# its own pid meanwhile writes a new file, which is never touched. Windows
# refuses the rename while a writer has the file open; that is a failure too.
# A taken file that cannot be put back stays as <pid-file>.drop.$$, and every
# later call fails after trying again, so the caller reads the file afresh.
_fleet_drop_pid_file() {
    local pid_file="$1" pid="$2" taken="$1.drop.$$"
    if [[ -e "$taken" ]]; then
        _fleet_publish_pid_file "$taken" "$pid_file" || true
        return 1
    fi
    [[ -e "$pid_file" ]] || return 0
    mv -f "$pid_file" "$taken" 2>/dev/null || return 1
    if [[ "$(fleet_pid_record "$taken")" == "$pid" ]]; then
        rm -f "$taken"
        return 0
    fi
    _fleet_publish_pid_file "$taken" "$pid_file" || true
    return 1
}

# fleet_stop_windows_scouts <caller> <pid-file> <script> [<grace-polls>]
# Stop every scout daemon running <script>, and drop the pid file only once none
# is left and the pid it records is dead. The pid file never selects a process
# to stop: Windows recycles pids fast, and the file is shared by every checkout
# under this home, so it can name a stranger or another checkout's live scout.
# A scout that cannot be placed is not stopped either: one started by a relative
# path, which is relative to a directory or drive its command line does not give,
# or one whose command line cannot be read with certainty. A process is a pid and
# a creation time, and what one poll learned about it holds for the later ones, so
# a scout whose command line Windows stops giving is still that scout. A Python
# process that never gave one, whatever held its pid before, counts as a scout
# only when the pid file names it: any host may run others, and they must not
# stop every launch.
# The first <grace-polls> polls (a second apart, default 0) only watch, for a
# caller that has already asked the scout to exit; the next
# FLEET_SCOUT_STOP_POLLS (default 10) stop what remains. Every poll reads the
# table again because a self-reload replaces the process under a new pid.
# Returns 1 when a scout of this checkout may still be running: with the pid
# file naming a survivor when one outlives the polls, with the file naming a
# live process when a scout that cannot be placed is left, and with the file
# untouched when the process table cannot be read. Where the pid file cannot be
# written, the message names the file that holds the pid instead.
fleet_stop_windows_scouts() {
    local caller="$1" pid_file="$2" script="$3" grace="${4:-0}"
    local limit=$((grace + ${FLEET_SCOUT_STOP_POLLS:-10})) poll=0 announced=" "
    local want processes pid born known was cmdline found kind file_pid file_pid_alive survivor i
    local unpublished="$pid_file.drop.$$"
    local -a pids births unplaced
    local -A seen=()  # pid -> `<creation time> ours|unplaced|other`
    want=$(_fleet_path_identity "$script")
    while :; do
        # Read before the table: a pid written after it would look dead.
        file_pid=$(fleet_pid_record "$pid_file")
        if ! processes=$(_fleet_windows_processes); then
            echo "$caller: cannot read the Windows process table; a fleet-state-scout may still be running" >&2
            return 1
        fi
        pids=()
        births=()
        unplaced=()
        file_pid_alive=0
        while read -r pid born cmdline; do
            [[ "$pid" =~ ^[0-9]+$ && "$born" =~ ^[0-9]+$ ]] || continue
            [[ "$pid" != "$file_pid" ]] || file_pid_alive=1
            # Another creation time is another process, so nothing learned about
            # the pid holds for it. 0 means Windows gave none: that neither
            # clears a possible scout nor vouches for anything else.
            known=${seen[$pid]-}
            was=${known% *}
            if [[ "$known" == *" other" ]]; then
                (( born != 0 && born == was )) || known=""
            elif (( born != was && born != 0 && was != 0 )); then
                known=""
            fi
            if [[ -n "$cmdline" && "$cmdline" != "?" ]]; then
                kind=other
                if found=$(fleet_scout_daemon_script "$cmdline"); then
                    # One leading slash, either way round, is the root of whatever
                    # drive a native process is on; two are a share, except in
                    # //?/ and //./.
                    if [[ "$found" != [A-Za-z]:/* && "$found" != //[!/.?]* ]]; then
                        kind=unplaced
                    elif [[ "$(_fleet_path_identity "$found")" == "$want" ]]; then
                        kind=ours
                    fi
                fi
            elif [[ -n "$known" ]]; then
                born=$was
                kind=${known#* }
            elif [[ "$cmdline" == "?" && "$pid" == "$file_pid" ]]; then
                kind=unplaced
            else
                continue  # not a Python process; a fork for each is slow on MSYS
            fi
            seen[$pid]="$born $kind"
            case "$kind" in
                ours) pids+=("$pid"); births+=("$born") ;;
                unplaced) unplaced+=("$pid") ;;
            esac
        done <<<"$processes"
        if (( ${#pids[@]} == 0 && ${#unplaced[@]} == 0 )); then
            # The table was judged by the pid read before it. A pid published
            # since, or one held in a file that could not be put back, may be a
            # scout the table did not show as one, so only an unchanged record
            # ends the search.
            if (( ! file_pid_alive )); then
                ! _fleet_drop_pid_file "$pid_file" "$file_pid" || [[ -e "$pid_file" ]] || return 0
            elif [[ ! -e "$unpublished" && "$(fleet_pid_record "$pid_file")" == "$file_pid" ]]; then
                echo "$caller: left $pid_file; windows pid $file_pid is alive and is not this checkout's fleet-state-scout"
                return 0
            fi
        fi
        (( poll < limit )) || break
        if (( poll >= grace )); then
            (( ${#pids[@]} > 0 || ${#unplaced[@]} == 0 )) || break
            for (( i = 0; i < ${#pids[@]}; i++ )); do
                pid=${pids[i]}
                if [[ "$announced" != *" $pid "* ]]; then
                    echo "$caller: stopping fleet-state-scout (windows pid $pid)"
                    announced+="$pid "
                fi
                _fleet_stop_windows_process "$pid" "${births[i]}" || true
            done
        fi
        poll=$((poll + 1))
        sleep 1
    done
    survivor=""
    if (( ${#pids[@]} > 0 )); then
        echo "$caller: fleet-state-scout still running (windows pid ${pids[*]})" >&2
        [[ " ${pids[*]} " == *" $file_pid "* ]] || survivor=${pids[0]}
    fi
    if (( ${#unplaced[@]} > 0 )); then
        echo "$caller: left a fleet-state-scout whose command line does not show its checkout (windows pid ${unplaced[*]}); stop it by hand if it is this one's" >&2
        (( ${#pids[@]} > 0 || file_pid_alive )) || survivor=${unplaced[0]}
    fi
    if (( ${#pids[@]} == 0 && ${#unplaced[@]} == 0 )) && [[ ! -e "$unpublished" ]]; then
        echo "$caller: $pid_file is still being written; a fleet-state-scout may be starting" >&2
    fi
    if [[ -n "$survivor" ]] && _fleet_drop_pid_file "$pid_file" "$file_pid"; then
        printf '%s\n' "$survivor" > "$unpublished"
        _fleet_publish_pid_file "$unpublished" "$pid_file" || true
    fi
    if [[ -e "$unpublished" ]]; then
        echo "$caller: cannot write $pid_file; $unpublished names windows pid $(fleet_pid_record "$unpublished")" >&2
    else
        echo "$caller: $pid_file names windows pid $(fleet_pid_record "$pid_file")" >&2
    fi
    return 1
}
