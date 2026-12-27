#!/usr/bin/env bash
# fleet-clone-freshness.sh — keep the main clone's checked-out master current so
# scout / ingest / fleet-claim run the *current* fleet-script code, not a stale
# working tree.
#
# Every fleet script is invoked through a ~/bin symlink that resolves to the
# main clone's working tree (~/src/IrredenEngine/scripts/fleet/), and scout and
# fleet-claim import their python parsers from that same tree (FLEET_LIB_DIR).
# fleet-up fetches + resets the *worktrees* to origin/master but never
# fast-forwards the main clone's own checked-out master, so without this a
# merged fleet-script fix stays inert until someone pulls by hand. Issue
# *bodies* are read live via gh; only the parser/script CODE goes stale.
#
# Source of truth: scripts/fleet/fleet-clone-freshness.sh in the engine repo.
# Installed to ~/bin/fleet-clone-freshness.sh (as a symlink) by
# scripts/fleet/install.sh — it must be symlinked alongside the other fleet
# scripts so the by-dir source pattern resolves through the ~/bin symlink, the
# same way fleet-common.sh does.
#
# Usage (bash consumers — fleet-up / fleet-dispatcher / fleet-claim):
#   source "$FLEET_LIB_DIR/fleet-clone-freshness.sh"          # FLEET_LIB_DIR is symlink-resolved
#   # or, where only the ~/bin sibling is known (fleet-up):
#   source "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/fleet-clone-freshness.sh"
#
# The scout is python and deliberately does NOT source this — it computes the
# same freshness with a tiny inline `git rev-parse` (no new imported module; the
# scout's module resolution is fragile).
#
# Entry points:
#   clone_behind_count <repo_root>  — echo how many commits master is behind
#                                     origin/master (0 if equal/ahead/unknown).
#                                     rev-parse only, NEVER fetches.
#   assert_clone_fresh  <repo_root>  — return 1 + loud stderr if behind; else 0.
#                                     rev-parse only, NEVER fetches.
#   advance_main_clone  <repo_root>  — guarded, rate-limited fetch + ff-only
#                                     advance of an on-master clone with no
#                                     tracked modifications, or whose only
#                                     modifications are a half-applied
#                                     fast-forward (_heal_half_applied_ff).
#                                     Never resets --hard; never switches branches
#                                     except one self-heal case: a clean tree
#                                     parked on the fleet's scratch namespace
#                                     (claude/*-scratch) with no unique commits
#                                     is provably junk from a role's cwd drift,
#                                     so it is put back on master and the ref
#                                     dropped. Every other park — including a
#                                     clean, pushed claude/* feature branch,
#                                     which is exactly what a live Cursor
#                                     session looks like — is left alone and
#                                     escalated instead.
#   restore_main_clone_to_master <repo_root>
#                                   — fleet-up-time stronger variant: returns a
#                                     clone parked off-master (PR branch from a
#                                     cursor session, reviewer scratch leftover,
#                                     detached HEAD) to master when no tracked
#                                     WIP is at risk, then ff-advances. Never
#                                     touches a tree with tracked modifications,
#                                     a half-applied fast-forward excepted.
#
# Env:
#   FLEET_SKIP_CLONE_FRESHNESS=1  — disable the assert_clone_fresh claim gate
#                                   (the claim test harness sets this; also an
#                                   operator escape hatch).
#   FLEET_STATE_DIR               — where the per-repo rate-limit sentinel and
#                                   the persistent-skip counter live (defaults
#                                   to ~/.fleet/state).
#   FLEET_ALERTS_DIR              — where the escalation alert file is dropped
#                                   (defaults to ~/.fleet/alerts, same
#                                   convention as fleet-rebase).
#   FLEET_FRESHNESS_SKIP_ESCALATE_N
#                                 — consecutive identical skips before the one
#                                   loud line + alert file (default 15).

# clone_behind_count <repo_root>
# How many commits the clone's local master is behind its tracked
# origin/master. rev-parse / rev-list only — no fetch. 0 on any ambiguity
# (missing refs, diverged, ahead) so callers treat "unknown" as "fresh".
clone_behind_count() {
    local root="$1"
    [[ -d "$root/.git" ]] || { echo 0; return 0; }
    local local_head origin_head
    local_head="$(git -C "$root" rev-parse --verify --quiet refs/heads/master 2>/dev/null || true)"
    origin_head="$(git -C "$root" rev-parse --verify --quiet refs/remotes/origin/master 2>/dev/null || true)"
    if [[ -z "$local_head" || -z "$origin_head" || "$local_head" == "$origin_head" ]]; then
        echo 0
        return 0
    fi
    local behind
    behind="$(git -C "$root" rev-list --count master..origin/master 2>/dev/null || echo 0)"
    echo "${behind:-0}"
}

# assert_clone_fresh <repo_root>
# Fail-loud freshness gate for the claim path. rev-parse only (no fetch — relies
# on the origin/master ref that fleet-up / the dispatcher already fetched). When
# the clone is behind, refuse with a precise remedy so a stale parser can't
# silently false-grant a claim whose blocker it failed to see.
assert_clone_fresh() {
    local root="$1"
    # Opt-out: FLEET_SKIP_CLONE_FRESHNESS=1 disables the gate. Used by the claim
    # test harness (which points at the real, possibly-stale main clone but does
    # not care about its freshness) and available as an operator escape hatch.
    if [[ -n "${FLEET_SKIP_CLONE_FRESHNESS:-}" && "${FLEET_SKIP_CLONE_FRESHNESS}" != "0" ]]; then
        return 0
    fi
    local behind
    behind="$(clone_behind_count "$root")"
    if [[ "${behind:-0}" -gt 0 ]]; then
        echo "fleet-claim: main clone ($root) is $behind commit(s) behind origin/master —" >&2
        echo "             its fleet scripts/parsers are stale, so a blocker could be" >&2
        echo "             missed (silent false-grant). Refusing the claim. Advance with:" >&2
        echo "               git -C $root merge --ff-only origin/master   (or rerun fleet-up)" >&2
        return 1
    fi
    return 0
}

# --- persistent-skip escalation ----------------------------------------------
# advance_main_clone runs unattended on every dispatcher tick, so a guard that
# skips keeps skipping — and a repeating stderr line is not a signal anyone
# reads. Count consecutive identical skips; at the Nth emit one loud line and
# drop a flat alert file (the durable signal), then go quiet until the
# condition clears.
#
# Counter: ${FLEET_STATE_DIR:-~/.fleet/state}/.<repo_tag>-freshness-skip
#          one line, "<count> <first_seen_epoch> <reason>|<branch>"
# Alert:   ${FLEET_ALERTS_DIR:-~/.fleet/alerts}/clone-freshness-<repo_tag>
#          one printf'd key=value line, the same flat shape as fleet-rebase's
#          fleet-rebase-hung-lock.
# Every state write is best-effort: a read-only $HOME must never break the
# advance path, and every helper here returns 0 for `set -e` callers.

# Consecutive warn-eligible skips before escalating. Warn-eligible ticks run
# ~1/min (the 60s fetch sentinel gates the rest), so 15 ≈ 15 min of continuous
# skip — sized under the 30-min whole-fleet claim freeze this exists to catch,
# which an hour-scale threshold would have missed entirely.
_freshness_escalate_n() {
    local n="${FLEET_FRESHNESS_SKIP_ESCALATE_N:-15}"
    if [[ ! "$n" =~ ^[0-9]+$ ]] || (( n < 1 )); then
        n=15
    fi
    echo "$n"
}

_freshness_counter_path() {
    echo "${FLEET_STATE_DIR:-$HOME/.fleet/state}/.$(basename "$1")-freshness-skip"
}

_freshness_alert_path() {
    echo "${FLEET_ALERTS_DIR:-$HOME/.fleet/alerts}/clone-freshness-$(basename "$1")"
}

# _freshness_iso8601 <epoch>
# BSD (macOS) spells it `date -r`, GNU spells it `date -d @…`; -r on GNU tries
# to stat a file and fails, so the chain lands on the right one either way.
_freshness_iso8601() {
    date -u -r "$1" '+%Y-%m-%dT%H:%M:%SZ' 2>/dev/null \
        || date -u -d "@$1" '+%Y-%m-%dT%H:%M:%SZ' 2>/dev/null \
        || echo "$1"
}

# _freshness_warn <repo_root> <reason>|<branch> <message> [<detail>]
# Emit a skip warning, escalating-then-quieting on repetition. Same key as the
# last tick → increment; a different key → restart the count, since a changed
# condition is news again. A non-empty <detail> (kept out of the key, so a
# changing detail does not restart the count) rides on the alert line as
# detail='…', minus any single quote: fleet_alerts.parse_fields ends the field
# at the first one.
_freshness_warn() {
    local root="$1" key="$2" msg="$3" detail="${4:-}"
    local counter n now count first prev_key
    counter="$(_freshness_counter_path "$root")"
    n="$(_freshness_escalate_n)"
    now="$(date +%s)"

    count=0
    first="$now"
    prev_key=""
    if [[ -f "$counter" ]]; then
        read -r count first prev_key < "$counter" 2>/dev/null || true
    fi
    [[ "${count:-}" =~ ^[0-9]+$ ]] || count=0
    [[ "${first:-}" =~ ^[0-9]+$ ]] || first="$now"
    if [[ "${prev_key:-}" != "$key" ]]; then
        count=0
        first="$now"
    fi
    count=$(( count + 1 ))

    mkdir -p "$(dirname "$counter")" 2>/dev/null || true
    printf '%s %s %s\n' "$count" "$first" "$key" > "$counter" 2>/dev/null || true

    # Below the threshold: the ordinary per-tick warn, no alert yet.
    if (( count < n )); then
        echo "$msg" >&2
        return 0
    fi

    local alert reason branch since remedy detail_field=""
    [[ -n "$detail" ]] && detail_field=" detail='${detail//\'/}'"
    alert="$(_freshness_alert_path "$root")"
    reason="${key%%|*}"
    branch="${key#*|}"
    since="$(_freshness_iso8601 "$first")"
    if [[ "$reason" == dirty ]]; then
        remedy="inspect git -C $root status, then ship the changes on a branch or discard them, along with any untracked file that origin/master adds; the advance then resumes by itself"
    else
        remedy="git -C $root checkout master && git -C $root merge --ff-only origin/master  (or rerun fleet-up)"
    fi
    # stderr goes quiet after the one loud escalation, so the alert is the only
    # standing signal — hence rewritten every tick past N, not stamped once at
    # it. Write-once would freeze count= at the escalation instant, and would
    # let a human triaging the alerts inbox silence a still-live condition
    # forever (warns stay suppressed, so nothing recreates the file). Only the
    # flat one-line alert artifact is shared with fleet-rebase's
    # `fleet-rebase-hung-lock`; the counter/quiet cycle around it is
    # this function's own.
    if (( count == n )); then
        echo "$msg" >&2
        echo "fleet-clone-freshness: ESCALATION — $root has skipped its advance $count consecutive times (reason=$reason branch='$branch') since $since. Wrote $alert. Remedy: $remedy. Suppressing further identical warns until the condition clears." >&2
    fi
    mkdir -p "$(dirname "$alert")" 2>/dev/null || true
    printf "clone-freshness skip: host=%s root=%s branch=%s reason=%s count=%s since=%s remedy='%s'%s\n" \
        "$(hostname 2>/dev/null || echo '?')" "$root" "$branch" "$reason" "$count" "$since" "$remedy" "$detail_field" \
        > "$alert" 2>/dev/null || true
    return 0
}

# _freshness_all_clear <repo_root>
# The condition cleared (advanced, or already current on master): drop the
# counter and any alert file so the next persistent skip escalates from scratch.
_freshness_all_clear() {
    rm -f "$(_freshness_counter_path "$1")" "$(_freshness_alert_path "$1")" 2>/dev/null || true
    return 0
}

# _tracked_dirty_lines <repo_root>
# Porcelain lines for tracked modifications only (staged or not). Untracked
# files never count: `git merge --ff-only` and `git checkout` refuse on their
# own if an incoming commit would overwrite one, and stray junk (a __pycache__,
# a 0-byte `=`, .review-body.md) is routine in a fleet clone. The one predicate
# behind advance_main_clone's guard 2 and restore_main_clone_to_master. Empty
# output when clean. Returns 1 when `git status` itself fails: an unreadable
# tree is not a clean one, so both callers skip rather than mutate.
_tracked_dirty_lines() {
    local porcelain
    porcelain="$(git -C "$1" status --porcelain 2>/dev/null)" || return 1
    [[ -n "$porcelain" ]] || return 0
    printf '%s\n' "$porcelain" | grep -v '^??' || true
}

# _git_error_line
# Filter: the first `error:` / `fatal:` line of git's stderr, else its first
# non-empty line. Callers run git under LC_ALL=C so the prefixes are untranslated.
_git_error_line() {
    tr -d '\r' | awk '
        /^(error|fatal):/ { print; found = 1; exit }
        NF && first == "" { first = $0 }
        END { if (!found && first != "") print first }'
}

# --- half-applied fast-forward -----------------------------------------------
# `git merge --ff-only` writes the working tree, then the index, then the ref.
# Interrupted after the files, it leaves HEAD and the index at the old commit
# under the new commit's files: tracked-dirty to every guard, and refused by a
# second merge. The tree holds nothing but an upstream commit, so moving HEAD
# and the index to that commit is the advance a healthy tick would have made.

# _half_applied_target <repo_root> <head>
# Echo the upstream commit whose files the working tree holds while HEAD and
# the index are still at <head>; return 1 when there is none. Reads only: the
# scratch index and objects live in a temp dir. Any git failure means no match.
#
# With the index equal to HEAD, the tree equals commit C exactly when the
# tracked changes are the non-added entries of `diff-tree HEAD C` and every file
# C adds is present with C's content. One diff-tree process filters every
# candidate on the first half, because this runs each dispatcher tick for as
# long as someone has live work in the clone.
_half_applied_target() (
    root="$1" head="$2" git_dir="$1/.git"
    [[ "$(git -C "$root" symbolic-ref --quiet HEAD 2>/dev/null)" == refs/heads/master ]] || return 1
    [[ ! -e "$git_dir/index.lock" ]] || return 1
    for op in MERGE_HEAD CHERRY_PICK_HEAD REVERT_HEAD sequencer rebase-merge rebase-apply; do
        [[ ! -e "$git_dir/$op" ]] || return 1
    done
    git -C "$root" diff-index --cached --quiet "$head" 2>/dev/null || return 1

    tmp="$(mktemp -d "${TMPDIR:-/tmp}/fleet-half-applied.XXXXXX" 2>/dev/null)" || return 1
    trap 'rm -rf "$tmp"' EXIT

    # Newest first: when two candidates both fit, the later one leaves fewer
    # untracked files for the fast-forward to trip on.
    git -C "$root" log --no-show-signature --first-parent --format='%H %T' "$head..refs/remotes/origin/master" \
        2>/dev/null | tr -d '\r' > "$tmp/commits"
    [[ "${PIPESTATUS[0]}" == 0 && -s "$tmp/commits" ]] || return 1
    head_tree="$(git -C "$root" rev-parse --verify --quiet "$head^{tree}" 2>/dev/null)" || return 1

    # `add -u` into a scratch index yields the worktree's blob ids and modes the
    # way git itself would record them (line endings, symlinks, core.fileMode).
    # -p: git rereads a file whose saved time is not older than the index file's.
    # In a newer copy, a same-size rewrite within that second reads as unchanged.
    mkdir -p "$tmp/objects" && cp -p "$git_dir/index" "$tmp/index" 2>/dev/null || return 1
    (
        export GIT_INDEX_FILE="$tmp/index" GIT_OBJECT_DIRECTORY="$tmp/objects" \
            GIT_ALTERNATE_OBJECT_DIRECTORIES="$git_dir/objects"
        git -C "$root" add -u 2>/dev/null \
            && git -C "$root" diff-index --cached --raw --no-renames --no-abbrev "$head" \
                > "$tmp/dirty" 2>/dev/null
    ) || return 1

    # core.fileMode=false hides an executable-bit change from the worktree side,
    # so the commit side has to forget it too.
    ignore_x=0
    [[ "$(git -C "$root" config --type=bool --get core.fileMode 2>/dev/null)" == false ]] && ignore_x=1
    awk -v head="$head_tree" '{ print head, $2 }' "$tmp/commits" \
        | git -C "$root" diff-tree --stdin -r --raw --no-renames --no-abbrev > "$tmp/diffs" 2>/dev/null
    [[ "${PIPESTATUS[1]}" == 0 ]] || return 1
    LC_ALL=C awk -v ignore_x="$ignore_x" '
        # The raw diff line, or "" for a change this clone cannot see.
        function visible(line,    modes, f) {
            if (!ignore_x) return line
            modes = substr(line, 1, 14)          # ":<old mode> <new mode>"
            gsub(/100755/, "100644", modes)
            line = modes substr(line, 15)
            split(line, f, " ")
            return (f[1] == ":" f[2] && f[3] == f[4]) ? "" : line
        }
        function flush() { if (tree != "" && !extra && seen == wanted) print commit[tree] }
        { sub(/\r$/, "") }
        part == "commits" { if (!($2 in commit)) commit[$2] = $1; next }
        part == "dirty"   { line = visible($0); if (line != "") { want[line]; wanted++ }; next }
        /^[^:]/           { flush(); tree = $2; seen = extra = 0; next }
        $5 ~ /^A/         { next }
        { line = visible($0); if (line == "") next; if (line in want) seen++; else extra = 1 }
        END { flush() }
    ' part=commits "$tmp/commits" part=dirty "$tmp/dirty" part=diffs "$tmp/diffs" \
        > "$tmp/matches" || return 1

    while read -r candidate; do
        git -C "$root" merge-base --is-ancestor "$head" "$candidate" 2>/dev/null || continue
        # An index holding only the files the candidate adds: git compares them
        # with the worktree natively, and a missing one reads as deleted.
        rm -f "$tmp/added"
        git -C "$root" diff-tree -r --raw --no-renames --no-abbrev --diff-filter=A "$head" "$candidate" \
            > "$tmp/adds" 2>/dev/null || continue
        LC_ALL=C awk '{ mode = $2; blob = $4; sub(/^[^\t]*\t/, ""); print mode " " blob "\t" $0 }' "$tmp/adds" \
            | GIT_INDEX_FILE="$tmp/added" git -C "$root" update-index --index-info 2>/dev/null || continue
        GIT_INDEX_FILE="$tmp/added" git -C "$root" update-index -q --refresh >/dev/null 2>&1 || true
        GIT_INDEX_FILE="$tmp/added" git -C "$root" diff-files --quiet 2>/dev/null || continue
        echo "$candidate"
        return 0
    done < "$tmp/matches"
    return 1
)

# _heal_half_applied_ff <repo_root>
# Finish a half-applied fast-forward by moving HEAD and the index to the commit
# the files already hold. Writes no working-tree file. Returns 0 after a heal
# (one stderr line). Returns 1 with nothing changed otherwise, echoing git's
# reason when it was the reset that refused. A fast-forward that stopped partway
# through its file writes is not healed: finishing it would overwrite files, and
# a session that copied one upstream file by hand looks the same.
_heal_half_applied_ff() {
    local root="$1" head target err
    head="$(git -C "$root" rev-parse --verify --quiet HEAD 2>/dev/null)" || return 1
    target="$(_half_applied_target "$root" "$head")" || return 1
    # Matching the tree takes seconds, long enough for a session to switch
    # branches, stage or commit. The reset would move that branch, drop that
    # staging or take master backwards.
    [[ "$(git -C "$root" symbolic-ref --quiet HEAD 2>/dev/null)" == refs/heads/master ]] || return 1
    git -C "$root" diff-index --cached --quiet "$head" 2>/dev/null || return 1
    [[ "$(git -C "$root" rev-parse --verify --quiet HEAD 2>/dev/null)" == "$head" ]] || return 1
    if ! err="$(LC_ALL=C git -C "$root" reset --mixed --quiet "$target" 2>&1 >/dev/null)"; then
        printf '%s\n' "$err" | _git_error_line
        return 1
    fi
    echo "fleet-clone-freshness: $root held a half-applied fast-forward (HEAD and index at ${head:0:9}, files already at ${target:0:9}) — self-healed by moving master to ${target:0:9}; no file written." >&2
    return 0
}

# advance_main_clone <repo_root>
# Guarded, rate-limited fast-forward of the main clone's master. Safe on the
# shared main checkout: advances ONLY when the clone is on branch master, has no
# tracked modifications, and master is a strict pure-ancestor of origin/master
# (i.e. a real fast-forward). Any guard miss → skip + warn, never mutate —
# except the scratch-namespace self-heal in guard 1 (see comment there) and the
# half-applied fast-forward in guard 2 (_heal_half_applied_ff). Mirrors
# fleet-up's reset_worktree dirty-guard idiom. Always returns 0 so a `set -e`
# caller is never aborted by a skipped advance.
advance_main_clone() {
    local root="$1"
    [[ -d "$root/.git" ]] || return 0

    # Rate-limit: at most one fetch per repo per 60s, so the dispatcher loop can
    # call this every tick without hammering the remote.
    local repo_tag sentinel now last
    repo_tag="$(basename "$root")"
    sentinel="${FLEET_STATE_DIR:-$HOME/.fleet/state}/.${repo_tag}-clone-advanced"
    mkdir -p "$(dirname "$sentinel")" 2>/dev/null || true
    now="$(date +%s)"
    if [[ -f "$sentinel" ]]; then
        last="$(cat "$sentinel" 2>/dev/null || echo 0)"
        if [[ "${last:-0}" =~ ^[0-9]+$ ]] && (( now < last + 60 )); then
            return 0
        fi
    fi
    git -C "$root" fetch origin master --quiet 2>/dev/null || true
    echo "$now" > "$sentinel" 2>/dev/null || true

    # Guard 1: must be on branch master (never touch a checked-out feature
    # branch — agents occasionally check one out in the shared main clone).
    # Exception: the fleet's scratch namespace, claude/*-scratch — the pool
    # worktrees' per-iteration scratch refs (claude/pool-<N>-scratch, its
    # claude/game-pool-<N>-scratch twin, the legacy claude/<role>-reviewer-scratch).
    # A scratch ref only ever belongs in .claude/worktrees/*, so one parked HERE
    # is junk left by a role whose shell cwd drifted into the main clone, and it
    # freezes master (blocking every claim on this repo via assert_clone_fresh)
    # until fixed. Self-heal: clean tree AND a HEAD already contained by
    # origin/master (no unique commits, so the ref holds nothing) → back to
    # master, drop the junk ref, fall through to the normal advance.
    #
    # Everything else is left alone and escalated via the skip counter instead —
    # INCLUDING a clean claude/* branch whose HEAD is pushed. "Recoverable" is
    # not "idle": FLEET.md rule 1 puts Cursor / ad-hoc sessions on
    # claude/<area>-<topic>, and commit-and-push leaves exactly that session
    # clean-and-pushed while the human sits on the PR. Healing it would send
    # their next commit to master (violating rule 1) or split the slice across
    # two PRs, with no notice the human ever sees. Proving git loses nothing is
    # a different invariant from proving no session is using the checkout; only
    # the scratch namespace establishes the latter.
    local branch dirty checkout_failed_msg ref_note
    branch="$(git -C "$root" rev-parse --abbrev-ref HEAD 2>/dev/null || echo '?')"
    if [[ "$branch" != "master" ]]; then
        dirty="$(git -C "$root" status --porcelain 2>/dev/null || echo SKIP)"
        checkout_failed_msg="fleet-clone-freshness: $root parked on '$branch' but 'git checkout master' failed — master is FROZEN and every claim on this repo will be refused until a human fixes it (git -C $root checkout master)."
        if [[ "$branch" == claude/*-scratch && -z "$dirty" ]] \
            && git -C "$root" merge-base --is-ancestor HEAD origin/master 2>/dev/null; then
            if git -C "$root" checkout master --quiet 2>/dev/null; then
                # The delete is best-effort: `branch -D` refuses a ref another
                # worktree holds (claude/pool-<N>-scratch is exactly that) or
                # one whose refs/heads entry a killed git process left locked.
                # The freeze is already cleared by then, so report which of the
                # two happened rather than claiming a delete git refused — the
                # operator reading this mid-outage acts on the ref.
                if git -C "$root" branch -D "$branch" --quiet 2>/dev/null; then
                    ref_note="deleted the junk branch"
                else
                    ref_note="left the junk branch in place (delete refused — a worktree holds it or the ref is locked)"
                fi
                echo "fleet-clone-freshness: $root was parked on scratch branch '$branch' (clean tree, no unique commits) — self-healed back to master and $ref_note." >&2
                branch=master
            else
                _freshness_warn "$root" "checkout-failed|$branch" "$checkout_failed_msg"
                return 0
            fi
        else
            _freshness_warn "$root" "parked|$branch" "fleet-clone-freshness: $root is on '$branch' (not master) — skipping advance. master is FROZEN and every claim on this repo will be refused until it is put back (git -C $root checkout master)."
            return 0
        fi
    fi
    # Guard 2: no tracked modifications (never clobber uncommitted work).
    # Untracked files do not block — see _tracked_dirty_lines.
    if ! dirty="$(_tracked_dirty_lines "$root")"; then
        _freshness_warn "$root" "status-failed|master" "fleet-clone-freshness: 'git status' failed in $root — tracked-WIP state unknown, skipping advance."
        return 0
    fi
    local heal_err
    if [[ -n "$dirty" ]] && ! heal_err="$(_heal_half_applied_ff "$root")"; then
        local dirty_path heal_note=""
        dirty_path="$(printf '%s\n' "$dirty" | head -n1 | cut -c4-)"
        [[ -n "$heal_err" ]] && heal_note=" Repair of a half-applied fast-forward was refused: $heal_err"
        _freshness_warn "$root" "dirty|master" "fleet-clone-freshness: $root has uncommitted changes (first tracked path: $dirty_path) — skipping advance.$heal_note" "$dirty_path${heal_err:+; repair refused: $heal_err}"
        return 0
    fi
    # Guard 3 + the ff itself live in the shared tail. The second arg opts this
    # (unattended, every-tick) path into skip counting; the fleet-up one-shot
    # deliberately does not count.
    _ff_advance_to_origin_master "$root" count
    return 0
}

# _ff_merge <repo_root>
# ff-only merge of origin/master. On refusal, echo git's reason and return 1.
_ff_merge() {
    local err
    if err="$(LC_ALL=C git -C "$1" merge --ff-only origin/master --quiet 2>&1 >/dev/null)"; then
        return 0
    fi
    printf '%s\n' "$err" | _git_error_line
    return 1
}

# _ff_advance_to_origin_master <repo_root> [count_skips]
# Shared tail of advance_main_clone / restore_main_clone_to_master: guarded
# ff-only advance of an on-master clone whose origin/master ref is current
# (callers own the fetch). Diverged or up-to-date → no-op. Always returns 0.
#
# count_skips (non-empty) routes BOTH warns this tail can emit — diverged and
# ff-refused — through the escalate-then-quiet counter, and clears it on a
# healthy pass; unset, the tail just warns and keeps no state. Only
# advance_main_clone passes it: restore_main_clone_to_master is a fleet-up
# one-shot, so counting there would double-count or spuriously clear.
_ff_advance_to_origin_master() {
    local root="$1" count_skips="${2:-}"
    if ! git -C "$root" merge-base --is-ancestor master origin/master 2>/dev/null; then
        local diverged_msg="fleet-clone-freshness: $root master has diverged from origin/master — skipping advance (human fixup needed)."
        if [[ -n "$count_skips" ]]; then
            _freshness_warn "$root" "diverged|master" "$diverged_msg"
        else
            echo "$diverged_msg" >&2
        fi
        return 0
    fi
    local behind
    behind="$(git -C "$root" rev-list --count master..origin/master 2>/dev/null || echo 0)"
    if [[ "${behind:-0}" -le 0 ]]; then
        # Already current (or ahead — left to the human): a healthy pass.
        if [[ -n "$count_skips" ]]; then
            _freshness_all_clear "$root"
        fi
        return 0
    fi
    # ff-only refuses on its own rather than clobber a tracked modification
    # that overlaps the incoming commits; a disjoint dirty tree advances fine.
    # A half-applied fast-forward that only added files has no tracked change
    # for the callers' dirty gate to see: it surfaces here, as a refusal over
    # the untracked files.
    local merge_err
    if merge_err="$(_ff_merge "$root")" \
        || { _heal_half_applied_ff "$root" >/dev/null && merge_err="$(_ff_merge "$root")"; }; then
        echo "fleet-clone-freshness: advanced $root master by $behind commit(s) to origin/master." >&2
        if [[ -n "$count_skips" ]]; then
            _freshness_all_clear "$root"
        fi
    else
        # A refusal is USUALLY a concurrent git op that the next tick resolves —
        # but not always, and the exception is silent: a stale .git/index.lock
        # (any git process killed mid-op, routine for fleet roles) refuses
        # ff-only forever while `status --porcelain` still reads clean, so
        # guard 2 passes and this branch is reached every tick. Count it —
        # reaching N is exactly what discriminates the transient case (which
        # never gets there) from a wedged clone whose every claim
        # assert_clone_fresh is refusing. Never all-clear here: nothing
        # advanced.
        merge_err="${merge_err:-git gave no reason}"
        local refused_msg="fleet-clone-freshness: ff-only advance of $root refused — leaving as-is. git: $merge_err"
        if [[ -n "$count_skips" ]]; then
            _freshness_warn "$root" "ff-refused|master" "$refused_msg" "$merge_err"
        else
            echo "$refused_msg" >&2
        fi
    fi
    return 0
}

# restore_main_clone_to_master <repo_root>
# fleet-up-time restore: get the shared main clone back onto an up-to-date
# master before the fleet starts. A clone parked off-master (a cursor session's
# PR branch, a stranded reviewer scratch branch, a detached HEAD) freezes the
# local master ref while origin advances, and assert_clone_fresh then refuses
# every claim — a silent whole-fleet stall. advance_main_clone
# deliberately never switches branches (it runs unattended every dispatcher
# tick); this variant runs at the one moment branch-switching is safe to want,
# with WIP protection:
#   - tracked modifications anywhere (staged or not) → never touch, warn loudly.
#     Untracked files don't block: `git checkout` refuses on its own if one
#     would be overwritten, and stray junk files (0-byte `=`, .review-body.md)
#     are routine in a fleet clone. A failing `git status` counts as dirty.
#     One exception: a half-applied fast-forward is finished first, since it
#     holds no WIP (_heal_half_applied_ff).
#   - off-master + clean → checkout master.
#   - then ff-advance master to origin/master (fetch is the caller's job at
#     fleet-up; a cheap refresh here keeps standalone use correct).
# Always returns 0 — a skipped restore must not abort a `set -e` fleet-up; the
# warning + the claim gate's own refusal are the signal.
restore_main_clone_to_master() {
    local root="$1"
    [[ -d "$root/.git" ]] || return 0

    local tracked_dirty
    if ! tracked_dirty="$(_tracked_dirty_lines "$root")"; then
        echo "fleet-clone-freshness: 'git status' failed in $root — tracked-WIP state unknown, leaving it alone. Claims stay blocked until it is readable, clean and on master; rerun fleet-up after fixing it." >&2
        return 0
    fi

    local branch
    branch="$(git -C "$root" rev-parse --abbrev-ref HEAD 2>/dev/null || echo '?')"

    # Tracked WIP wins over the restore on EITHER path (parked branch or already
    # on master). This must gate before the ff-advance below: _ff_advance's
    # ff-only refuses only when the incoming commits *overlap* the dirty files —
    # a disjoint dirty tree on master would otherwise be advanced silently
    # underneath uncommitted work, contradicting the "never touch, warn loudly"
    # invariant documented above.
    local heal_err
    if [[ -n "$tracked_dirty" ]] && ! heal_err="$(_heal_half_applied_ff "$root")"; then
        echo "fleet-clone-freshness: $root has tracked modifications on '$branch' — leaving it alone (live WIP wins). Claims stay blocked until it is clean and on master; commit or ship the WIP, then rerun fleet-up.${heal_err:+ Repair of a half-applied fast-forward was refused: $heal_err}" >&2
        return 0
    fi

    if [[ "$branch" != "master" ]]; then
        if git -C "$root" checkout master --quiet 2>/dev/null; then
            echo "fleet-clone-freshness: $root returned to master (was on '$branch', no tracked WIP)." >&2
        else
            echo "fleet-clone-freshness: $root checkout master failed (was on '$branch') — leaving as-is (human fixup needed)." >&2
            return 0
        fi
    fi

    git -C "$root" fetch origin master --quiet 2>/dev/null || true
    _ff_advance_to_origin_master "$root"
    return 0
}
