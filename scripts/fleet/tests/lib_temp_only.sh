# Fixtures for the suites that run fleet-clean --temp-only end to end:
# test_fleet_clean_temp_only.sh (what goes and what stays),
# test_fleet_clean_temp_only_schedule.sh (the dispatcher's schedule),
# test_fleet_clean_temp_only_writes.sh (a write while an item is judged),
# test_fleet_clean_temp_only_ownership.sh (dispatch evidence lost during a pass),
# test_fleet_clean_temp_only_resume.sh (a dispatch that resumes during one),
# test_fleet_clean_temp_only_resume_limit.sh (how long a session can be resumed)
# and test_fleet_clean_temp_only_resume_faults.sh (a session that cannot be ended).
# Sourced, never executed, after lib_assert.sh, with CLEAN, DISPATCHER and HELPER
# set.
#
# No fixture can set a change time back, so everything old is made first and the
# subject's clock is pinned two days past that moment. A dispatch is a record
# under the state dir plus the inventory the real helper takes; `began` sets
# the start the inventory carries. $root/bin holds a suite's PATH stubs.

root=$(cd "$(mktemp -d)" && pwd -P)
trap 'rm -rf "$root"; [[ -z "${holder:-}" ]] || kill "$holder" 2>/dev/null' EXIT
export HOME="$root/home" FLEET_ENGINE_ROOT="$root/src/IrredenEngine"
export FLEET_STATE_DIR="$root/state" FLEET_ALERTS_DIR="$root/alerts" FLEET_CONF="$root/conf"
export FLEET_SESSIONS_DIR="$root/sessions"
export FLEET_DISPATCHER_NOW_FILE="$root/now"
export GIT_AUTHOR_NAME=test GIT_AUTHOR_EMAIL=test@test GIT_COMMITTER_NAME=test GIT_COMMITTER_EMAIL=test@test
export GIT_CONFIG_NOSYSTEM=1
unset FLEET_GAME_ROOT FLEET_CLAIMS_DIR FLEET_RESERVATIONS_DIR FLEET_HEARTBEATS_DIR FLEET_CLEAN_TEMP_ROOT \
    FLEET_AUTO_CLEAN FLEET_AUTO_CLEAN_DAYS
ENGINE="$FLEET_ENGINE_ROOT"
TS="$root/agents/tmp"
RECORDS="$FLEET_STATE_DIR/dispatch"
mkdir -p "$HOME/.fleet" "$RECORDS" "$FLEET_SESSIONS_DIR" "$ENGINE" "$TS" "$root/bin"
touch "$FLEET_CONF"
real_git=$(command -v git)
real_python=$(command -v python3)

git init -q --bare -b master "$root/origin.git"
git clone -q "$root/origin.git" "$ENGINE" 2>/dev/null
printf 'build*/\n.claude/worktrees/\n' > "$ENGINE/.gitignore"
git -C "$ENGINE" add .gitignore
git -C "$ENGINE" -c commit.gpgsign=false commit -q -m init
git -C "$ENGINE" push -q origin master

exists() { [[ -e "$1" ]] && ok "$2" || { bad "$2"; printf '%s\n' "$out" | sed 's/^/        /'; }; }
gone() { [[ ! -e "$1" ]] && ok "$2" || { bad "$2"; printf '%s\n' "$out" | sed 's/^/        /'; }; }
cmake_build() { mkdir -p "$1"; echo cache > "$1/CMakeCache.txt"; }

# began <agent> <epoch> — a running dispatch whose inventory is what the temp
# dir holds now.
began() {
    local id
    id=$(python3 "$HELPER" take --root "$TS" --now "$2" | tr -d '\r')
    printf '{"role":"worker","pane":"%%1","agent":"%s","scratch_inventory":"%s"}\n' "$1" "$id" \
        > "$RECORDS/$1.json"
}
clean() {
    FLEET_CLEAN_NOW="$LATER" bash "$CLEAN" --temp-only --temp-scratch "$TS" --days "${DAYS:-1}" "$@" >"$root/out" 2>&1
    rc=$?
    out=$(tr -d '\r' < "$root/out")
}

NOW=$(date +%s)
LATER=$((NOW + 2 * 86400))
quarantined() { find "$TS" -path "*/.fleet-clean-aside.*/$1" -print 2>/dev/null; }

# The dispatcher cleans the fixture, with both volumes under the floor.
export FLEET_DISK_TEMP_ROOT="$TS"
export FLEET_DISK_READINGS_FILE="$root/disk"
echo '{"clones": [1, 100], "temp": [1, 100]}' > "$root/disk"
tick() { log=$("$DISPATCHER" --auto-clean-tick "$@" 2>&1 | tr -d '\r'); out="$log"; }
