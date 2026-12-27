#!/usr/bin/env bash
# test_worktree_settings_refresh.sh — a change to the worktree settings
# generator on origin/master reaches the fleet worktrees through a running
# dispatcher.
#
# The E2E arms run a real fleet-dispatcher in a sandbox HOME over a fixture
# clone with a local bare origin, push generator revisions to that origin, and
# read the settings files, the log and the alert back:
#
#   - a merged revision rewrites each worktree's file to exactly what fleet-up's
#     Step 3 writes there, keeps a person's entries, and logs one line per file
#   - ticks without a new revision leave bytes and modification times alone
#   - a clone that is briefly behind raises no alert; one with an uncommitted
#     generator edit rewrites nothing, says so once, and holds an alert until
#     the edit is gone
#
# Step 3 is run from fleet-up's own text, so a second generator there would
# show. The unit arms drive the generator's read and write edges with a patched
# clock, saves during the merge and on both sides of the file exchange, and a
# failing exchange. They drive the
# dispatcher's own refresh block with a stubbed git and generator, for the miss
# counting no E2E arm reaches, and with an edit that lands right after the
# content check.
#
# The generator is a missing file at a ref that predates it. Every arm then
# fails as an assertion, so a positive control still gets a full tally.

set -uo pipefail
SCRIPT_DIR=$(cd "$(dirname "$0")" && pwd)
source "$SCRIPT_DIR/lib_preflight.sh"
FLEET_DIR=$(cd "$SCRIPT_DIR/.." && pwd)
source "$SCRIPT_DIR/lib_assert.sh"

DISPATCHER="$FLEET_DIR/fleet-dispatcher"
FLEET_UP="$FLEET_DIR/fleet-up"
COMMON="$FLEET_DIR/fleet-common.sh"
GENERATOR_PATH="scripts/fleet/fleet_worktree_settings.py"
for subject in "$DISPATCHER" "$FLEET_UP" "$COMMON"; do
    if [[ ! -f "$subject" ]]; then
        echo "SKIP: subject under test not found: $subject" >&2
        exit 3
    fi
done

TMPROOT=""
DISP_PID=""
stop_dispatcher() {
    [[ -n "$DISP_PID" ]] || return 0
    kill -TERM "$DISP_PID" 2>/dev/null
    wait "$DISP_PID" 2>/dev/null
    DISP_PID=""
}
cleanup() {
    stop_dispatcher
    [[ -n "$TMPROOT" && -d "$TMPROOT" ]] && rm -rf "$TMPROOT"
    return 0
}
trap cleanup EXIT
# The physical path: git prints it, and the settings hold absolute paths.
TMPROOT=$(cd "$(mktemp -d "${TMPDIR:-/tmp}/fleet-settings-refresh.XXXXXX")" && pwd -P)

# ======================================================================
# Fixture: bare origin, the fleet's main clone, and an author's clone
# ======================================================================
export GIT_CONFIG_GLOBAL=/dev/null
ORIGIN="$TMPROOT/origin.git"
ENGINE_FIX="$TMPROOT/engine"
# The spelling a native-Windows python prints, so logged paths compare equal.
if command -v cygpath >/dev/null 2>&1; then ENGINE_FIX=$(cygpath -m "$ENGINE_FIX"); fi
GAME_FIX="$ENGINE_FIX/creations/game"
AUTHOR="$TMPROOT/author"
SANDBOX_HOME="$TMPROOT/home"
ALERT="$SANDBOX_HOME/.fleet/alerts/dispatch-worktree-settings"
ADVANCE_MARKER="$SANDBOX_HOME/.fleet/state/.engine-clone-advanced"
mkdir -p "$SANDBOX_HOME/.fleet/state" "$SANDBOX_HOME/.fleet/logs"

fixture_git() {
    git -c user.name=fixture -c user.email=fixture@example.invalid \
        -c commit.gpgsign=false -c core.autocrlf=false "$@"
}

# set_park <generator-file> <seconds> — the hook change a revision carries.
set_park() {
    python3 - "$1" "$2" <<'PY'
import re, sys
from pathlib import Path
path = Path(sys.argv[1])
text = path.read_text(encoding="utf-8")
path.write_bytes(re.sub(r"--park-seconds \d+", f"--park-seconds {sys.argv[2]}", text).encode())
PY
}

# merge_revision <seconds> — put a generator revision on origin/master.
merge_revision() {
    set_park "$AUTHOR/$GENERATOR_PATH" "$1"
    fixture_git -C "$AUTHOR" commit --quiet -am "park $1"
    fixture_git -C "$AUTHOR" push --quiet origin master
}

fixture_git init --quiet --bare -b master "$ORIGIN"
fixture_git init --quiet -b master "$AUTHOR"
fixture_git -C "$AUTHOR" remote add origin "$ORIGIN"
mkdir -p "$AUTHOR/scripts/fleet"
if [[ -f "$FLEET_DIR/fleet_worktree_settings.py" ]]; then
    cp "$FLEET_DIR/fleet_worktree_settings.py" "$AUTHOR/$GENERATOR_PATH"
else
    echo '# --park-seconds 0' >"$AUTHOR/$GENERATOR_PATH"
fi
set_park "$AUTHOR/$GENERATOR_PATH" 101
fixture_git -C "$AUTHOR" add "$GENERATOR_PATH"
fixture_git -C "$AUTHOR" commit --quiet -m "park 101"
fixture_git -C "$AUTHOR" push --quiet origin master
fixture_git clone --quiet "$ORIGIN" "$ENGINE_FIX"

HAND="$ENGINE_FIX/.claude/worktrees/pool-1"
CURRENT="$ENGINE_FIX/.claude/worktrees/queue-manager"
CAMPAIGN="$ENGINE_FIX/.claude/worktrees/campaign-demo"
GAME_POOL="$GAME_FIX/.claude/worktrees/pool-1"
GAME_ARCH="$GAME_FIX/.claude/worktrees/game-architect"
WORKTREES=("$HAND" "$CURRENT" "$CAMPAIGN" "$GAME_POOL" "$GAME_ARCH")
mkdir -p "${WORKTREES[@]}"
settings_of() { echo "$1/.claude/settings.local.json"; }

STEP3="$TMPROOT/step3.sh"
{
    printf 'set -euo pipefail\nENGINE=%q\nGAME=%q\nFLEET_CAMPAIGN_SLUGS=(demo)\nsource %q\n' \
        "$ENGINE_FIX" "$GAME_FIX" "$COMMON"
    sed -n '/^# Step 3: write per-worktree/,/^# Step 3b:/p' "$FLEET_UP"
} >"$STEP3"
start_path() { HOME="$SANDBOX_HOME" "$BASH" "$STEP3"; }

# park_of <worktree> — the seconds its quiet-wait hook carries, or "none".
park_of() {
    grep -o -- '--park-seconds [0-9]*' "$(settings_of "$1")" 2>/dev/null \
        | awk '{print $2}' | grep . || echo none
}
parks() { local wt; for wt in "${WORKTREES[@]}"; do park_of "$wt"; done | sort -u | tr '\n' ' '; }

# stamps — path, modification time and digest of every settings file.
stamps() {
    local wt files=()
    for wt in "${WORKTREES[@]}"; do files+=("$(settings_of "$wt")"); done
    python3 - "${files[@]}" <<'PY'
import hashlib, os, sys
for path in sys.argv[1:]:
    data = open(path, "rb").read() if os.path.exists(path) else b""
    stamp = os.stat(path).st_mtime_ns if data else 0
    print(path, stamp, hashlib.sha256(data).hexdigest())
PY
}

# save_settings <dir> / restore_settings <dir> — all files with their records, by index.
record_of() { echo "$1/.claude/.settings.local.json.refresh"; }
save_settings() {
    local i; mkdir -p "$1"
    for i in "${!WORKTREES[@]}"; do
        cp "$(settings_of "${WORKTREES[$i]}")" "$1/$i"
        cp "$(record_of "${WORKTREES[$i]}")" "$1/$i.record"
    done
}
restore_settings() {
    local i
    for i in "${!WORKTREES[@]}"; do
        cp "$1/$i" "$(settings_of "${WORKTREES[$i]}")"
        cp "$1/$i.record" "$(record_of "${WORKTREES[$i]}")"
    done
}

echo "T1: the start path writes every fleet worktree, the campaign one included"
start_path
assert_eq "$(for wt in "${WORKTREES[@]}"; do [[ -s "$(settings_of "$wt")" ]] && echo y; done | wc -l | tr -d ' ')" \
    "${#WORKTREES[@]}" "T1a: Step 3 wrote ${#WORKTREES[@]} settings files"
assert_eq "$(parks)" "101 " "T1b: ...with the generator on the clone's disk"

# A person's entries, then a second pass so the file is in the generator's form.
python3 - "$(settings_of "$HAND")" <<'PY'
import json, sys
path = sys.argv[1]
with open(path, encoding="utf-8") as f:
    settings = json.load(f)
settings["permissions"]["allow"].append("Bash(hand-allow:*)")
settings["permissions"]["deny"] = ["Bash(hand-deny:*)"]
settings["permissions"]["ask"] = ["Bash(hand-ask:*)"]
settings["hooks"]["Stop"] = [{"hooks": [{"type": "command", "command": "echo hand-hook"}]}]
settings["env"]["HAND_ENV"] = "kept"
settings["disableAllHooks"] = True
with open(path, "w", encoding="utf-8") as f:
    json.dump(settings, f)
PY
start_path
save_settings "$TMPROOT/seed"

# ======================================================================
# E2E
# ======================================================================
source "$SCRIPT_DIR/lib_daemon_reload.sh"
stage_daemon_sandbox "$FLEET_DIR"
printf '#!/usr/bin/env bash\nexec "%s" "$@"\n' "$(command -v git)" >"$TMPROOT/bin/git"
DLOG="$TMPROOT/dispatcher.log"
TICKS="$TMPROOT/ticks.log"
WAIT_LIMIT=15
ESCALATE_N=8

wait_ticks() {
    local want=$(( $(ticks_of "$TICKS" 1) + $1 )) waited=0
    while (( $(ticks_of "$TICKS" 1) < want && waited < $1 * 3 + WAIT_LIMIT )); do
        sleep 1
        waited=$((waited + 1))
    done
    (( $(ticks_of "$TICKS" 1) >= want ))
}
wait_park() {
    local waited=0
    while [[ "$(parks)" != "$1 " ]]; do
        (( waited < WAIT_LIMIT )) || return 1
        sleep 1
        waited=$((waited + 1))
    done
}
refreshed_lines() { grep -c "worktree settings refreshed: $1\$" "$DLOG"; }
withheld_lines() { grep -c "worktree settings not refreshed" "$DLOG"; }
hold_advance() { date +%s >"$ADVANCE_MARKER"; }
allow_advance() { rm -f "$ADVANCE_MARKER"; }
alert_state() { if [[ -f "$ALERT" ]]; then echo present; else echo absent; fi; }

env -i HOME="$SANDBOX_HOME" PATH="$SANDBOX_PATH" FLEET_ENGINE_ROOT="$ENGINE_FIX" \
    GIT_CONFIG_GLOBAL=/dev/null FLEET_DISPATCHER_INTERVAL=1 \
    FLEET_SETTINGS_ESCALATE_N="$ESCALATE_N" \
    FLEET_TICK_LOG="$TICKS" FLEET_DAEMON_LOG="$DLOG" \
    "$BASH" "$STAGE/fleet-dispatcher" >"$DLOG" 2>&1 &
DISP_PID=$!
if wait_ticks 2; then
    ok "T2a: the sandboxed dispatcher ticks"
else
    bad "T2a: the sandboxed dispatcher ticks"
    tail -15 "$DLOG" | sed 's/^/          | /'
fi

assert_eq "$(grep -c "worktree settings refreshed" "$DLOG")" "0" \
    "T2b: a boot over current files rewrites none"

echo "T3: a merged hook change reaches every worktree"
# One worktree already holds the next revision's bytes, so nothing changes there.
set_park "$(settings_of "$CURRENT")" 102
merge_revision 102
allow_advance
wait_park 102
assert_eq "$(parks)" "102 " "T3a: every file carries the merged hook command"
wait_ticks 1
save_settings "$TMPROOT/refreshed"
settled=$(stamps)
hand_file=$(<"$(settings_of "$HAND")")
assert_contains "$hand_file" "Bash(hand-allow:*)" "T3b: a hand-added allow rule is still there"
assert_contains "$hand_file" "Bash(hand-deny:*)" "T3c: a hand-added deny rule is still there"
assert_contains "$hand_file" "Bash(hand-ask:*)" "T3d: a hand-added ask rule is still there"
assert_contains "$hand_file" "echo hand-hook" "T3e: a hand-added hook is still there"
assert_contains "$hand_file" "HAND_ENV" "T3f: a hand-added environment entry is still there"
assert_absent "$hand_file" "disableAllHooks" "T3g: a switch that turns the guards off is not kept"
for wt in "$HAND" "$CAMPAIGN" "$GAME_POOL" "$GAME_ARCH"; do
    assert_eq "$(refreshed_lines "$wt")" "1" "T3h: one log line names ${wt#"$ENGINE_FIX/"}"
done
assert_eq "$(refreshed_lines "$CURRENT")" "0" "T3i: a worktree already up to date is not named"

echo "T4: ticks without a new revision write nothing"
before_ticks=$(ticks_of "$TICKS" 1)
wait_ticks 3
ran=$(( $(ticks_of "$TICKS" 1) - before_ticks ))
if (( ran >= 3 )); then ok "T4a: two further ticks completed"; else bad "T4a: two further ticks completed (saw $ran)"; fi
assert_eq "$(stamps)" "$settled" "T4b: bytes and modification times are unchanged"

echo "T5: a clone that is briefly behind raises no alert"
merge_revision 103
hold_advance
fixture_git -C "$ENGINE_FIX" fetch --quiet origin master
wait_ticks 3
assert_eq "$(parks)" "102 " "T5a: nothing is written while the clone is behind"
allow_advance
wait_park 103
assert_eq "$(parks)" "103 " "T5b: the refresh follows once the clone advances"
assert_eq "$(alert_state) $(withheld_lines)" "absent 0" "T5c: no alert file and no warning"

echo "T6: an uncommitted generator edit never reaches a worktree"
set_park "$ENGINE_FIX/$GENERATOR_PATH" 999
merge_revision 104
allow_advance
wait_ticks $((ESCALATE_N + 3))
assert_eq "$(parks)" "103 " "T6a: no file changes while the edit is there"
assert_eq "$(withheld_lines)" "1" "T6b: the reason is logged once over $((ESCALATE_N + 3)) ticks"
assert_contains "$(cat "$ALERT" 2>/dev/null)" "reason=clone-differs" "T6c: the alert file names the reason"
fixture_git -C "$ENGINE_FIX" checkout --quiet -- "$GENERATOR_PATH"
allow_advance
wait_park 104
wait_ticks 1
assert_eq "$(parks)" "104 " "T6d: the refresh runs after the edit is reverted"
assert_eq "$(withheld_lines) $(alert_state)" "1 absent" "T6e: ...and it clears the alert it raised"
stop_dispatcher

echo "T7: the refresh and the start path write the same bytes"
fixture_git -C "$ENGINE_FIX" checkout --quiet HEAD~2
restore_settings "$TMPROOT/seed"
set_park "$(settings_of "$CURRENT")" 102
start_path
for i in "${!WORKTREES[@]}"; do
    if cmp -s "$TMPROOT/refreshed/$i" "$(settings_of "${WORKTREES[$i]}")" \
        && [[ "$(park_of "${WORKTREES[$i]}")" == 102 ]]; then
        ok "T7: ${WORKTREES[$i]#"$ENGINE_FIX/"}"
    else
        bad "T7: ${WORKTREES[$i]#"$ENGINE_FIX/"}"
        diff "$TMPROOT/refreshed/$i" "$(settings_of "${WORKTREES[$i]}")" | head -10
    fi
done

# ======================================================================
# Unit: the generator's read and write edges
# ======================================================================
# generator_case <python> — run against the generator as `g`, with `path` a
# settings file in a fresh worktree directory `root` and the arguments `rest`.
generator_case() {
    python3 -B - "$FLEET_DIR" "$(mktemp -d "$TMPROOT/unit.XXXXXX")" "$1" <<'PY' 2>&1 | tr -d '\r'
import json, os, sys
sys.path.insert(0, sys.argv[1])
import fleet_worktree_settings as g
root = sys.argv[2]
folder = os.path.join(root, ".claude")
os.makedirs(folder)
path = os.path.join(folder, "settings.local.json")
rest = ("/repo", root, "/eng", "")
def put(text):
    with open(path, "w", encoding="utf-8") as f:
        f.write(text)
def get():
    with open(path, encoding="utf-8") as f:
        return f.read()
def conflicts():
    return sorted(name for name in os.listdir(folder) if ".conflict-" in name)
def files():
    # Without the record, unless it names an exchange that is not over, and without
    # kept conflicts, each of which has its line on stderr.
    names = [name for name in os.listdir(folder) if name not in conflicts()]
    record = ".settings.local.json.refresh"
    if record in names:
        with open(os.path.join(folder, record), encoding="utf-8") as f:
            if json.load(f)["temporary"] is None:
                names.remove(record)
    return names
exec(sys.argv[3])
PY
}

echo "T8: a file caught half-written is read again"
assert_eq "$(generator_case '
whole = json.dumps({"permissions": {"allow": ["Bash(hand-allow:*)"]}})
put(whole[:30])
g.time.sleep = lambda seconds: put(whole)
g.refresh(path, *rest)
print("Bash(hand-allow:*)" in json.loads(get())["permissions"]["allow"])
')" "True" "T8a: the rule missing from the first read survives"
assert_eq "$(generator_case '
naps = []
put("{not json")
g.time.sleep = naps.append
g.refresh(path, *rest)
print(len(naps) == 2 * (g.PARSE_ATTEMPTS - 1), json.loads(get())["permissions"]["defaultMode"])
')" "True auto" "T8b: a file that stays malformed, live and once displaced, gets the baseline after the last attempt"

assert_eq "$(generator_case '
put(json.dumps({"permissions": {"allow": ["Bash(old-allow:*)"]}}))
newer = json.dumps({"permissions": {"allow": ["Bash(old-allow:*)"], "deny": ["Bash(late-deny:*)"]}})
real, renders = g.render, []
def save_during_merge(*args):
    renders.append(1)
    if len(renders) == 1:
        put(newer)
    return real(*args)
g.render = save_during_merge
changed = g.refresh(path, *rest)
permissions = json.loads(get())["permissions"]
print(changed, permissions.get("deny"), permissions["defaultMode"], files())
')" "True ['Bash(late-deny:*)'] auto ['settings.local.json']" \
    "T8c: a deny rule saved after a successful read survives, and the file is still refreshed"
assert_eq "$(generator_case '
real = g.render
def first_save(*args):
    if not os.path.exists(path):
        put(json.dumps({"env": {"LATE": "kept"}}))
    return real(*args)
g.render = first_save
g.refresh(path, *rest)
print(json.loads(get())["env"].get("LATE"))
')" "kept" "T8d: so does a file that did not exist at the read"
assert_eq "$(generator_case '
sys.stderr = open(os.devnull, "w")
real, renders = g.render, []
def always_saving(*args):
    renders.append(1)
    put(json.dumps({"env": {"SAVE": str(len(renders))}}))
    return real(*args)
g.render = always_saving
try:
    g.refresh(path, *rest)
    print("replaced")
except OSError:
    print(len(renders) == g.MERGE_ATTEMPTS)
g.render = real
g.refresh(path, *rest)
print(json.loads(get())["env"]["SAVE"] == str(len(renders)), files(), len(conflicts()) == len(renders) - 1)
')" "True
True ['settings.local.json'] True" \
    "T8e: a file saved on every attempt counts as a failure, and the next run has the last save and kept the others"

echo "T8f-T8o: a save at the replacement boundary"
# boundary_case <python> — `at_exchange` maps the number of a file exchange to
# what happens right before it, when every check ahead of it has been made, and
# `after_exchange` to what happens right after it. LAYOUT=displaced puts the old
# file where the Windows call puts it, by the two renames that call stands for.
LAYOUT=""
boundary_case() {
    generator_case '
put(json.dumps({"permissions": {"allow": ["Bash(old-allow:*)"]}}))
def save(name, by_rename):
    text = json.dumps({"permissions": {"deny": [name]}})
    if by_rename:
        beside = os.path.join(root, "save")
        with open(beside, "w", encoding="utf-8") as f:
            f.write(text)
        os.replace(beside, path)
    else:
        put(text)
def result():
    return json.loads(get())["permissions"].get("deny"), "hooks" in json.loads(get()), files()
def displace(source, target):
    os.rename(target, source + ".displaced")
    os.rename(source, target)
real = displace if "'"$LAYOUT"'" else g._exchange
calls, at_exchange, after_exchange = [], {}, {}
def exchange(source, target):
    calls.append(1)
    number = len(calls)
    at_exchange.get(number, lambda: None)()
    real(source, target)
    after_exchange.get(number, lambda: None)()
g._exchange = exchange
'"$1"
}
for by_rename in True False; do
    assert_eq "$(boundary_case '
at_exchange[1] = lambda: save("late", '"$by_rename"')
print(g.refresh(path, *rest), *result())
')" "True ['late'] True ['settings.local.json']" \
        "T8f: a save right before the exchange survives (by rename: $by_rename)"
done
assert_eq "$(boundary_case '
at_exchange[1] = lambda: save("first", True)
at_exchange[2] = lambda: save("second", True)
print(g.refresh(path, *rest), *result())
')" "True ['first', 'second'] True ['settings.local.json']" \
    "T8g: two saves that did not see each other both survive"
assert_eq "$(boundary_case '
def begin():
    writer = open(path, "w", encoding="utf-8")
    def finish(seconds):
        writer.write(json.dumps({"permissions": {"deny": ["slow"]}}))
        writer.close()
    g.time.sleep = finish
at_exchange[1] = begin
print(g.refresh(path, *rest), *result())
')" "True ['slow'] True ['settings.local.json']" \
    "T8h: a save in place that begins before the exchange and ends after it survives"
assert_eq "$(boundary_case '
at_exchange[1] = lambda: os.unlink(path)
print(g.refresh(path, *rest), *result())
')" "True None True ['settings.local.json']" "T8i: a file deleted right before the exchange is generated anew"
assert_eq "$(boundary_case '
os.unlink(path)
move = g._move_to_new
def first_save(source, target):
    g._move_to_new = move
    save("late", True)
    move(source, target)
g._move_to_new = first_save
print(g.refresh(path, *rest), *result())
')" "True ['late'] True ['settings.local.json']" "T8j: a file created right before its first write survives"

# A writer that holds the file open and has not written yet leaves no trace in its
# bytes. `opened()` starts one, `finish(writer)` completes its save.
open_writer_case() {
    boundary_case '
def opened():
    return open(path, "r+", encoding="utf-8")
def finish(writer, name="held"):
    writer.write(json.dumps({"permissions": {"deny": [name]}}))
    writer.truncate()
    writer.close()
def attempt():
    try:
        return g.refresh(path, *rest)
    except OSError as error:
        return "deferred" if "still open" in str(error) else repr(error)
g.CLOSE_RETRY_SECONDS = 0.01
'"$1"
}
assert_eq "$(open_writer_case '
writer = opened()
print(attempt(), len(calls), files())
finish(writer)
print(attempt(), *result())
')" "deferred 0 ['settings.local.json']
True ['held'] True ['settings.local.json']" \
    "T8k: a writer that opened the file before the refresh and writes after it keeps its save"
assert_eq "$(open_writer_case '
writers = []
at_exchange[1] = lambda: writers.append(opened())
print(attempt(), len(calls), len(files()))
finish(writers[0])
print(attempt(), *result())
')" "deferred 1 3
True ['held'] True ['settings.local.json']" \
    "T8l: so does one that opened it right before the exchange"
assert_eq "$(open_writer_case '
writer = opened()
g.time.sleep = lambda seconds: writer.close()
print(attempt(), *result())
')" "True None True ['settings.local.json']" "T8m: a file closed without a save is refreshed in the same run"
assert_eq "$(open_writer_case '
writers = []
at_exchange[1] = after_exchange[1] = lambda: writers.append(opened())
print(attempt())
finish(writers[0], "one")
print(attempt())
finish(writers[1], "two")
print(attempt(), *result())
')" "deferred
deferred
True ['one', 'two'] True ['settings.local.json']" \
    "T8n: with a writer on each side of the exchange, a later run keeps both saves"
assert_eq "$(open_writer_case '
handles = []
at_exchange[1] = lambda: handles.append(opened())
after_exchange[1] = lambda: handles.append(open(path, encoding="utf-8"))
print(attempt())
finish(handles[0])
handles[1].close()
print(attempt(), *result())
')" "deferred
True ['held'] True ['settings.local.json']" \
    "T8o: so does one after a writer on the old file and a reader on the new one"

echo "T8p-T8ax: a file that an unfinished exchange left behind"
for LAYOUT in "" displaced; do
echo "  layout: ${LAYOUT:-of this system}"
# leftover_case <python> — `interrupt(settings)` ends a refresh of a numbered file
# like a kill right after its exchange, with `settings` saved in the displaced file
# by an editor that had loaded it. No file is open
# elsewhere here, and the lookup is slow on macOS, so only the case that has a
# writer makes it.
leftover_case() {
    boundary_case '
has_open_writer, g._has_open_writer = g._has_open_writer, lambda name: False
def displaced_file():
    return [os.path.join(folder, name) for name in files() if name.endswith((".tmp", ".displaced"))][0]
def interrupt(settings=None):
    put(json.dumps({"permissions": {"allow": ["Bash(old-allow:*)"], "ask": ["old-ask"]}, "env": {"OLD": "1"}}))
    g.refresh(path, "/before", *rest[1:])
    number = json.loads(get())["env"][g.VERSION_ENTRY]
    def stop():
        if settings is not None:
            with open(displaced_file(), "w", encoding="utf-8") as f:
                f.write(settings.replace("NUMBER", number))
        raise KeyboardInterrupt
    after_exchange[len(calls) + 1] = stop
    try:
        g.refresh(path, *rest)
    except KeyboardInterrupt:
        print("interrupted", len(files()))
def kept():
    settings = json.loads(get())
    permissions = settings["permissions"]
    return "Bash(old-allow:*)" in permissions["allow"], permissions.get("deny"), permissions.get("ask"), settings["env"].get("OLD"), files()
'"$1"
}
assert_eq "$(leftover_case '
interrupt(json.dumps({"permissions": {"deny": ["late"], "ask": ["old-ask"]}, "env": {"OLD": "2", "FLEET_SETTINGS_VERSION": "NUMBER"}}))
print(g.refresh(path, *rest), *kept())
')" "interrupted 3
True False ['late'] ['old-ask'] 2 ['settings.local.json']" \
    "T8p: what a save added, removed and changed in it reaches the live file"
assert_eq "$(leftover_case '
interrupt()
settings = json.loads(get())
settings["permissions"]["allow"].remove("Bash(old-allow:*)")
settings["permissions"]["ask"].append("new-ask")
settings["env"]["OLD"] = "3"
put(json.dumps(settings))
print(g.refresh(path, *rest), *kept())
')" "interrupted 3
True False None ['old-ask', 'new-ask'] 3 ['settings.local.json']" \
    "T8q: without a save in it, later edits of the live file stand"
assert_eq "$(leftover_case '
interrupt("{not json")
g.PARSE_RETRY_SECONDS = 0
print(g.refresh(path, *rest), *kept())
')" "interrupted 3
True True None ['old-ask'] 1 ['settings.local.json']" \
    "T8r: malformed content in it removes nothing from the live file"
assert_eq "$(leftover_case '
interrupt(json.dumps({"permissions": {"deny": ["late"]}, "env": {"FLEET_SETTINGS_VERSION": "NUMBER"}}))
publish = g._publish
def fail(*args, **options):
    raise OSError("no space")
g._publish = fail
try:
    g.refresh(path, *rest)
except OSError as error:
    print(error, len(files()))
g._publish = publish
print(g.refresh(path, *rest), *kept())
')" "interrupted 3
no space 3
True False ['late'] None None ['settings.local.json']" \
    "T8s: it stays until its save has been written"
assert_eq "$(leftover_case '
interrupt("{}")
print(g.refresh(path, *rest), *kept())
')" "interrupted 3
True False None None None ['settings.local.json']" \
    "T8t: a save of an empty object in it clears the entries of the live file"

# late_case <python> — a left-over file holds the save `late`. `edit(changes)`
# updates the live file the way a person would, after or during a recovery.
late_case() {
    leftover_case '
def late(name="late"):
    interrupt(json.dumps({"permissions": {"allow": ["Bash(old-allow:*)"], "ask": ["old-ask"], "deny": [name]}, "env": {"OLD": "1", "FLEET_SETTINGS_VERSION": "NUMBER"}}))
def edit(deny=None, **env):
    settings = json.loads(get())
    settings["permissions"].pop("deny", None)
    if deny:
        settings["permissions"]["deny"] = deny
    settings["env"].update(env)
    put(json.dumps(settings))
def stopped(module, name, call, ahead):
    # Ends the next refresh at the given call of a function, like a kill.
    real_function, seen = getattr(module, name), []
    def stop(*args):
        seen.append(1)
        if len(seen) == call and ahead:
            raise KeyboardInterrupt
        value = real_function(*args)
        if len(seen) == call:
            raise KeyboardInterrupt
        return value
    setattr(module, name, stop)
    try:
        g.refresh(path, *rest)
        print("not stopped")
    except KeyboardInterrupt:
        print("stopped", json.loads(get())["permissions"].get("deny") if os.path.exists(path) else "no file")
    setattr(module, name, real_function)
def retry():
    g.refresh(path, *rest)
    print(*kept())
late()
'"$1"
}
assert_eq "$(late_case '
stopped(g, "_exchange", 1, False)
edit()
retry()
')" "interrupted 3
stopped ['late']
True None ['old-ask'] 1 ['settings.local.json']" \
    "T8u: a recovered save that was removed before the interrupted run is retried stays removed"
assert_eq "$(late_case '
os.unlink(path)
stopped(g, "_move_to_new", 1, False)
edit()
retry()
')" "interrupted 3
stopped ['late']
False None None None ['settings.local.json']" \
    "T8v: ...also where the recovery had to create the live file"
assert_eq "$(late_case '
stopped(g, "_exchange", 1, True)
edit(NEW="1")
retry()
print(json.loads(get())["env"]["NEW"])
')" "interrupted 3
stopped None
True ['late'] ['old-ask'] 1 ['settings.local.json']
1" "T8w: a recovery interrupted right before its exchange still applies the save"
assert_eq "$(late_case '
at_exchange[len(calls) + 1] = lambda: edit(["newer"])
retry()
')" "interrupted 3
True ['late', 'newer'] ['old-ask'] 1 ['settings.local.json']" \
    "T8x: a save during the recovery keeps both"
assert_eq "$(late_case '
g.CLOSE_RETRY_SECONDS = 0
g._has_open_writer = has_open_writer
writer = open(path, "r+", encoding="utf-8")
for _ in range(3):
    try:
        g.refresh(path, *rest)
    except OSError as error:
        print(error.strerror, len(files()))
writer.close()
retry()
')" "interrupted 3
still open in another process 3
still open in another process 3
still open in another process 3
True ['late'] ['old-ask'] 1 ['settings.local.json']" \
    "T8y: a recovery that has to wait keeps one copy of the save, however often it is retried"
assert_eq "$(late_case '
sys.stderr = open(os.devnull, "w")
at_exchange[len(calls) + 1] = lambda: edit(BEFORE="1", BOTH="before", LIVE="before")
after_exchange[len(calls) + 1] = lambda: edit(AFTER="1", LIVE="after")
retry()
env = json.loads(get())["env"]
print(*(env.get(name) for name in ("BEFORE", "AFTER", "BOTH", "LIVE")), len(conflicts()))
')" "interrupted 3
True None ['old-ask'] 1 ['settings.local.json']
1 1 before after 1" \
    "T8z: saves on both sides of a recovery's exchange both survive, and a removal after it stands"
# Every step that changes the disk is once the last one that ran. `late` is then
# removed where it has reached the live file, and has to reach it where it has not.
assert_eq "$(late_case '
import shutil
template = os.path.join(root, "template")
shutil.copytree(folder, template)
record_file = os.path.join(folder, ".settings.local.json.refresh")
with open(record_file, encoding="utf-8") as f:
    record = json.load(f)
steps = [(os, "replace"), (os, "rename"), (os, "unlink"), (os, "chmod"), (g, "_exchange")]
originals = [getattr(module, name) for module, name in steps]
def run(last):
    count = []
    def wrap(function):
        def step(*args, **options):
            if len(count) == last:
                raise KeyboardInterrupt
            value = function(*args, **options)
            count.append(1)
            return value
        return step
    for (module, name), function in zip(steps, originals):
        setattr(module, name, wrap(function))
    try:
        g.refresh(path, *rest)
        return True
    except KeyboardInterrupt:
        return False
    finally:
        for (module, name), function in zip(steps, originals):
            setattr(module, name, function)
wrong, last, applied = [], 0, set()
while True:
    shutil.rmtree(folder)
    shutil.copytree(template, folder)
    # The published file is the live one, and its copy has another inode.
    record["inode"] = os.stat(path).st_ino
    with open(record_file, "w", encoding="utf-8") as f:
        json.dump(record, f)
    finished = run(last)
    live = json.loads(get()) if os.path.exists(path) else None
    was_applied = live is not None and "deny" in live["permissions"]
    applied.add(was_applied)
    if live is not None:
        edit(NEW="1")
    g.refresh(path, *rest)
    settings = json.loads(get())
    seen = settings["permissions"].get("deny"), settings["env"].get("OLD"), settings["env"].get("NEW"), len(files())
    want = None if was_applied else ["late"], "1", None if live is None else "1", 1
    if seen != want:
        wrong.append((last, seen, want))
    if finished:
        break
    last += 1
print(wrong, last > 4, sorted(applied))
')" "interrupted 3
[] True [False, True]" \
    "T8aa: a recovery that ends after any of its steps applies the save exactly once"
# A save may leave the old file with the very bytes the exchange is about to publish.
assert_eq "$(late_case '
def draft():
    with open(displaced_file(), encoding="utf-8") as f:
        return f.read()
at_exchange[len(calls) + 1] = lambda: put(draft())
after_exchange[len(calls) + 1] = lambda: edit(AFTER="1")
retry()
print(json.loads(get())["env"]["AFTER"])
')" "interrupted 3
True None ['old-ask'] 1 ['settings.local.json']
1" "T8ac: a removal after the exchange stands when the old file equals the new one"
assert_eq "$(late_case '
g.CLOSE_RETRY_SECONDS = 0
g._has_open_writer = has_open_writer
def begin():
    global writer, text
    with open(displaced_file(), encoding="utf-8") as f:
        text = f.read()
    writer = open(path, "r+", encoding="utf-8")
    writer.write(text)
    writer.truncate()
    writer.flush()
at_exchange[len(calls) + 1] = begin
try:
    g.refresh(path, *rest)
    print("settled")
except OSError as error:
    print(error.strerror)
settings = json.loads(text)
settings["env"]["HELD"] = "1"
writer.seek(0)
writer.write(json.dumps(settings))
writer.truncate()
writer.close()
retry()
print(json.loads(get())["env"].get("HELD"))
')" "interrupted 3
still open in another process
True ['late'] ['old-ask'] 1 ['settings.local.json']
1" "T8ad: a writer that holds an old file equal to the new one keeps its later save"
assert_eq "$(late_case '
g.PARSE_RETRY_SECONDS = 0
put("{not json")
retry()
')" "interrupted 3
True ['late'] ['old-ask'] 1 ['settings.local.json']" \
    "T8ae: a live file that is malformed during a recovery removes nothing"
assert_eq "$(late_case '
stopped(os, "replace", 1, False)
retry()
')" "interrupted 3
stopped None
True ['late'] ['old-ask'] 1 ['settings.local.json']" \
    "T8af: an interrupt right after the record is written keeps the file it names"
# An editor that loaded the file ahead of a recovery saves its own copy later on.
# `loaded` holds what it read.
stale_case() {
    late_case '
loaded = []
def load():
    loaded.append(json.loads(get()))
def save_loaded(by_rename=True, without=None, name="EDITOR"):
    settings = json.loads(json.dumps(loaded[-1]))
    settings["env"][name] = "1"
    if without:
        del settings["env"][without]
    target = os.path.join(root, "save") if by_rename else path
    with open(target, "w", encoding="utf-8") as f:
        f.write(json.dumps(settings))
    if by_rename:
        os.replace(target, path)
def env(*names):
    print(*(json.loads(get())["env"].get(name) for name in names))
'"$1"
}
for by_rename in True False; do
    assert_eq "$(stale_case '
at_exchange[len(calls) + 1] = load
after_exchange[len(calls) + 1] = lambda: save_loaded('"$by_rename"')
retry()
env("EDITOR")
')" "interrupted 3
True ['late'] ['old-ask'] 1 ['settings.local.json']
1" "T8ag: a save made from the version before the recovery drops no recovered entry (by rename: $by_rename)"
done
assert_eq "$(stale_case '
load()
retry()
save_loaded(without="OLD")
print(json.loads(get())["permissions"].get("deny"))
retry()
env("EDITOR")
retry()
')" "interrupted 3
True ['late'] ['old-ask'] 1 ['settings.local.json']
None
True ['late'] ['old-ask'] None ['settings.local.json']
1
True ['late'] ['old-ask'] None ['settings.local.json']" \
    "T8ah: one that lands after the run is over is merged by the next run, its removal included"
assert_eq "$(stale_case '
load()
retry()
edit(["late"], NEWER="1")
g.refresh(path, "/other", *rest[1:])
save_loaded()
retry()
env("EDITOR", "NEWER")
')" "interrupted 3
True ['late'] ['old-ask'] 1 ['settings.local.json']
True ['late'] ['old-ask'] 1 ['settings.local.json']
1 1" "T8ai: so is one made from the version before the last"
assert_eq "$(stale_case '
retry()
settings = json.loads(get())
del settings["env"]["FLEET_SETTINGS_VERSION"]
del settings["env"]["OLD"]
put(json.dumps(settings))
retry()
put("{}")
retry()
')" "interrupted 3
True ['late'] ['old-ask'] 1 ['settings.local.json']
True ['late'] ['old-ask'] 1 ['settings.local.json']
False None None None ['settings.local.json']" \
    "T8aj: a save without a number removes nothing, and an empty one clears the entries"
# Three editors that loaded the same version. A refresh publishes each save before
# the next one is made. The third save still holds the entry that the second one
# removed, and nothing shows whether its writer put it back.
for by_rename in True False; do
    assert_eq "$(stale_case '
retry()
load()
g.refresh(path, "/other", *rest[1:])
save_loaded('"$by_rename"', name="FIRST")
g.refresh(path, *rest)
env("FIRST", "SECOND")
save_loaded('"$by_rename"', without="OLD", name="SECOND")
retry()
env("FIRST", "SECOND")
save_loaded('"$by_rename"', name="THIRD")
retry()
env("FIRST", "SECOND", "THIRD")
')" "interrupted 3
True ['late'] ['old-ask'] 1 ['settings.local.json']
1 None
True ['late'] ['old-ask'] None ['settings.local.json']
1 1
True ['late'] ['old-ask'] 1 ['settings.local.json']
1 1 1" "T8ak: saves made from one version all survive the refreshes between them (by rename: $by_rename)"
done
assert_eq "$(stale_case '
retry()
load()
edit(["late"], FIRST="1")
g.refresh(path, "/other", *rest[1:])
save_loaded(name="SECOND")
retry()
env("FIRST", "SECOND")
')" "interrupted 3
True ['late'] ['old-ask'] 1 ['settings.local.json']
True ['late'] ['old-ask'] 1 ['settings.local.json']
1 1" "T8al: so does one that the refresh finds under the number that it replaces"
# The same two editors, with the second save right before the exchange of the refresh
# that has read the first one. Its number is the one of the content just read, which
# its writer may or may not have seen: what is missing from it stays, and what it
# holds is there afterwards.
for by_rename in True False; do
    assert_eq "$(stale_case '
retry()
load()
edit(["late"], FIRST="1")
at_exchange[len(calls) + 1] = lambda: save_loaded('"$by_rename"', without="OLD", name="SECOND")
print(g.refresh(path, "/other", *rest[1:]))
print(*kept())
env("FIRST", "SECOND")
')" "interrupted 3
True ['late'] ['old-ask'] 1 ['settings.local.json']
True
True ['late'] ['old-ask'] None ['settings.local.json']
1 1" "T8ap: ...and one that lands right before the exchange (by rename: $by_rename)"
done
assert_eq "$(stale_case '
retry()
edit(["late"], FIRST="1")
def remove():
    settings = json.loads(get())
    settings["env"].pop("FIRST")
    put(json.dumps(settings))
at_exchange[len(calls) + 1] = remove
g.refresh(path, "/other", *rest[1:])
env("FIRST")
remove()
retry()
env("FIRST")
')" "interrupted 3
True ['late'] ['old-ask'] 1 ['settings.local.json']
1
True ['late'] ['old-ask'] 1 ['settings.local.json']
None" "T8aq: a new entry removed at that moment by a writer that saw it comes back once, and its next removal stands"
assert_eq "$(stale_case '
retry()
load()
edit(["late"], FIRST="1")
retry()
edit(["late"])
settings = json.loads(get())
del settings["env"]["FIRST"]
put(json.dumps(settings))
retry()
env("FIRST")
')" "interrupted 3
True ['late'] ['old-ask'] 1 ['settings.local.json']
True ['late'] ['old-ask'] 1 ['settings.local.json']
True ['late'] ['old-ask'] 1 ['settings.local.json']
None" "T8ar: a removal after a refresh that found the entry and had nothing else to do stands at once"
assert_eq "$(stale_case '
retry()
load()
settings = json.loads(get())
del settings["env"]["OLD"]
put(json.dumps(settings))
at_exchange[len(calls) + 1] = save_loaded
g.refresh(path, "/other", *rest[1:])
print(*kept())
settings = json.loads(get())
del settings["env"]["OLD"]
put(json.dumps(settings))
retry()
save_loaded(name="LATER")
retry()
env("EDITOR", "LATER")
')" "interrupted 3
True ['late'] ['old-ask'] 1 ['settings.local.json']
True ['late'] ['old-ask'] 1 ['settings.local.json']
True ['late'] ['old-ask'] None ['settings.local.json']
True ['late'] ['old-ask'] 1 ['settings.local.json']
1 1" "T8as: an entry removed and put back under one number is there, before the exchange and after it"
assert_eq "$(boundary_case '
put(json.dumps({"env": {"OLD": "1", "FIRST": "1"}}))
at_exchange[1] = lambda: put(json.dumps({"env": {"OLD": "1", "SECOND": "1"}}))
g.refresh(path, *rest)
print(*(json.loads(get())["env"].get(name) for name in ("OLD", "FIRST", "SECOND")))
')" "1 1 1" "T8at: two saves of a file without a number, on both sides of the read, both survive"
assert_eq "$(boundary_case '
put(json.dumps({"env": {"OLD": "1"}}))
first, second = json.loads(get()), json.loads(get())
g.refresh(path, *rest)
for settings, name in ((first, "FIRST"), (second, "SECOND")):
    settings["env"][name] = "1"
    put(json.dumps(settings))
    g.refresh(path, *rest)
print(*(json.loads(get())["env"].get(name) for name in ("OLD", "FIRST", "SECOND")))
')" "1 1 1" "T8am: so do two made from the file that had no number yet"
# Two saves that disagree on one value. Without a number the file cannot show which
# writer set it, so the later save stands and both are kept.
conflict_case() {
    stale_case '
sys.stderr = sys.stdout
def save_env(by_rename=True, **env):
    target = os.path.join(root, "save") if by_rename else path
    with open(target, "w", encoding="utf-8") as f:
        f.write(json.dumps({"env": env}))
    if by_rename:
        os.replace(target, path)
def both(name="LOCAL"):
    with open(os.path.join(folder, conflicts()[-1]), encoding="utf-8") as f:
        sides = json.load(f)
    print("kept", *(sides[side]["env"].get(name) for side in ("replaced", "saved")))
for name in os.listdir(folder):
    os.unlink(os.path.join(folder, name))
'"$1" | sed -e 1d -e 's,/.*\.conflict-.*,CONFLICT,'
}
for by_rename in True False; do
    assert_eq "$(conflict_case '
save_env(LOCAL="after")
at_exchange[len(calls) + 1] = lambda: save_env('"$by_rename"', LOCAL="before", OTHER="1")
print(g.refresh(path, *rest))
env("LOCAL", "OTHER")
both()
print(g.refresh(path, *rest), g.refresh(path, "/other", *rest[1:]), len(conflicts()))
')" "conflict: two saves disagree on a value, both are in CONFLICT
True
before 1
kept after before
False True 1" "T8au: a first refresh that finds another value in a second save keeps and reports both (by rename: $by_rename)"
done
assert_eq "$(conflict_case '
save_env(LOCAL="1")
g.refresh(path, *rest)
save_env(LOCAL="2", FLEET_ASSIGNED_WORKTREE="/else", CLAUDE_CODE_SHELL="/bin/zsh")
g.refresh(path, *rest)
env("LOCAL")
both()
save_env(LOCAL="2", FLEET_ASSIGNED_WORKTREE="/else")
g.refresh(path, *rest)
print(len(conflicts()))
')" "conflict: two saves disagree on a value, both are in CONFLICT
2
kept 1 2
1" "T8av: so does a later save without a number, and a value that the fleet sets is no conflict"
assert_eq "$(conflict_case '
save_env(LOCAL="0")
g.refresh(path, *rest)
load()
def save_value(value, **more):
    settings = json.loads(json.dumps(loaded[-1]))
    settings["env"].update(LOCAL=value, **more)
    put(json.dumps(settings))
save_value("1")
at_exchange[len(calls) + 1] = lambda: save_value("0", FIRST="1")
g.refresh(path, "/other", *rest[1:])
env("LOCAL", "FIRST")
save_value("0", SECOND="1")
g.refresh(path, *rest)
env("LOCAL", "FIRST", "SECOND")
print(len(conflicts()))
load()
save_value("0")
g.refresh(path, *rest)
env("LOCAL")
load()
save_value("2")
g.refresh(path, "/other", *rest[1:])
save_value("3")
g.refresh(path, *rest)
env("LOCAL")
both()
')" "1 1
1 1 1
0
0
conflict: two saves disagree on a value, both are in CONFLICT
3
kept 2 3" "T8aw: with a number, a save that holds the published value changes nothing, and two new values are a conflict"
assert_eq "$(conflict_case '
save_env(LOCAL="after")
at_exchange[len(calls) + 1] = lambda: save_env(LOCAL="before")
publish, publishes = g._publish, []
def stop(*args, **options):
    publishes.append(1)
    if len(publishes) == 2:
        raise KeyboardInterrupt
    publish(*args, **options)
g._publish = stop
try:
    g.refresh(path, *rest)
except KeyboardInterrupt:
    print("interrupted")
print(g.refresh(path, *rest), len(conflicts()))
env("LOCAL")
')" "conflict: two saves disagree on a value, both are in CONFLICT
interrupted
True 1
before" "T8ax: a run that ends before it can publish the later value reports the conflict once"
assert_eq "$(stale_case '
retry()
load()
edit(["late"], NEWER="1")
for number in range(g.VERSIONS_KEPT + 1):
    g.refresh(path, f"/other-{number}", *rest[1:])
for name in ("FIRST", "SECOND"):
    save_loaded(without="OLD", name=name)
    retry()
env("FIRST", "SECOND", "NEWER")
')" "interrupted 3
True ['late'] ['old-ask'] 1 ['settings.local.json']
True ['late'] ['old-ask'] 1 ['settings.local.json']
True ['late'] ['old-ask'] 1 ['settings.local.json']
1 1 1" "T8an: saves made from a version that is no longer kept add, and remove nothing"
assert_eq "$(stale_case '
retry()
load()
os.unlink(os.path.join(folder, ".settings.local.json.refresh"))
for name in ("FIRST", "SECOND"):
    save_loaded(name=name)
    retry()
env("FIRST", "SECOND")
print(g.refresh(path, *rest))
')" "interrupted 3
True ['late'] ['old-ask'] 1 ['settings.local.json']
True ['late'] ['old-ask'] 1 ['settings.local.json']
True ['late'] ['old-ask'] 1 ['settings.local.json']
1 1
False" "T8ao: so do saves made from a version whose record is gone"
done
LAYOUT=""
assert_eq "$(LAYOUT=displaced; leftover_case '
interrupt(json.dumps({"permissions": {"deny": ["late"]}, "env": {"OLD": "1"}}))
print(displaced_file().endswith(".tmp.displaced"))
')" "interrupted 3
True" "T8ab: the displaced layout is the one these cases ran on"

echo "T9: a file is replaced in one step"
assert_eq "$(generator_case '
put("{}")
def refuse(source, target):
    json.loads(open(source, encoding="utf-8").read())
    raise PermissionError("held open")
g._exchange = refuse
try:
    g.refresh(path, *rest)
    print("no exchange")
except PermissionError:
    print(get(), files())
')" "{} ['settings.local.json']" \
    "T9a: a failed exchange leaves the old bytes and no temporary file"
for base in /repo /other; do
    assert_eq "$(generator_case '
put("{}")
g.refresh(path, *rest)
own = os.path.join(folder, ".settings.local.json.fleet-1-2.tmp")
for name in (own, own + g.DISPLACED_SUFFIX, own + g.RECORD_SUFFIX):
    open(name, "w").close()
others = [
    os.path.join(folder, f".settings.local.json.{name}") for name in (
        "backup.tmp.bak", "1-2.tmp", "fleet-1-2.tmp.bak", "fleet-1-2.tmp.refresh.bak",
        "fleet-1-2-3.tmp", "fleet-mine.tmp",
    )
]
for name in others:
    open(name, "w").close()
save = json.loads(get())
save["permissions"]["deny"] = ["late"]
draft = os.path.join(folder, ".settings.local.json.editor.tmp")
with open(draft, "w", encoding="utf-8") as f:
    json.dump(save, f)
    f.flush()
    print(g.refresh(path, "'"$base"'", *rest[1:]))
os.replace(draft, path)
g.refresh(path, "'"$base"'", *rest[1:])
print(json.loads(get())["permissions"]["deny"], [name for name in others if not os.path.exists(name)])
print(len(files()) == 1 + len(others))
')" "$([[ "$base" == /other ]] && echo True || echo False)
['late'] []
True" "T9l: only the fleet's own leftovers are deleted, not an editor's draft or a backup (read root: $base)"
done
if [[ "$(uname -s)" != MINGW* && "$(uname -s)" != MSYS* ]]; then
    assert_eq "$(generator_case '
os.umask(0o022)
g.refresh(path, *rest)
fresh = oct(os.stat(path).st_mode & 0o777)
os.chmod(path, 0o600)
g.refresh(path, "/other", *rest[1:])
print(fresh, oct(os.stat(path).st_mode & 0o777))
')" "0o644 0o600" "T9b: a new file is 0644 and an existing one keeps its mode"
    # private_case <python> — the folder is looked at before every line the generator
    # runs, so a file that others can read for a moment only is seen as well. `exposed`
    # has the kinds of file in which they could read a value named SECRET.
    private_case() {
        conflict_case '
os.umask(0o022)
seen, readable, exposed = set(), set(), set()
def look(*_):
    for name in os.listdir(folder):
        try:
            with open(os.path.join(folder, name), encoding="utf-8") as f:
                mode, text = os.fstat(f.fileno()).st_mode & 0o777, f.read()
        except FileNotFoundError:
            continue
        kind = next(
            (kind for kind in (".tmp.refresh", ".tmp", ".conflict-", ".refresh") if kind in name),
            "live",
        )
        seen.add(kind)
        if mode & 0o077:
            readable.add(kind)
            if "SECRET" in text:
                exposed.add(kind)
    return look
def trace(frame, *_):
    return look if frame.f_code.co_filename == g.__file__ else None
def refresh(*arguments):
    sys.settrace(trace)
    try:
        return g.refresh(*arguments)
    finally:
        sys.settrace(None)
        look()
def mode():
    return oct(os.stat(path).st_mode & 0o777)
'"$1"
    }
    for by_rename in True False; do
        assert_eq "$(private_case '
save_env(LOCAL="after")
os.chmod(path, 0o600)
def save():
    save_env('"$by_rename"', LOCAL="before")
    os.chmod(path, 0o600)
at_exchange[len(calls) + 1] = save
print(refresh(path, *rest), mode())
print(sorted(seen), sorted(readable))
')" "conflict: two saves disagree on a value, both are in CONFLICT
True 0o600
['.conflict-', '.refresh', '.tmp', '.tmp.refresh', 'live'] []" \
            "T9c: nothing beside a private file is readable by others at any moment (by rename: $by_rename)"
    done
    for by_rename in True False; do
        assert_eq "$(private_case '
save_env(LOCAL="1")
def save():
    if '"$by_rename"':
        save_env(LOCAL="1", SECRET="1")
    os.chmod(path, 0o600)
at_exchange[len(calls) + 1] = save
refresh(path, *rest)
env("SECRET")
print(mode(), [kind for kind in sorted(readable) if kind not in ("live", ".tmp")])
')" "$([[ "$by_rename" == True ]] && echo 1 || echo None)
0o600 []" "T9d: a file made private right before the exchange stays private (saved as well: $by_rename)"
    done
    assert_eq "$(private_case '
save_env(LOCAL="1")
os.chmod(path, 0o600)
def save():
    save_env(LOCAL="1", SECRET="1")
    os.chmod(path, 0o600)
at_exchange[len(calls) + 1] = save
after_exchange[len(calls) + 1] = lambda: os.unlink(path)
print(refresh(path, *rest), mode(), sorted(readable))
env("SECRET")
')" "True 0o600 []
1" "T9e: so does a save whose live file was deleted before it was merged"
    for LAYOUT in "" displaced; do
        layout="layout: ${LAYOUT:-of this system}"
        assert_eq "$(private_case '
save_env(SECRET="1")
os.chmod(path, 0o600)
render = g.render
def replaced(*arguments):
    g.render = render
    save_env(PUBLIC="1")
    return render(*arguments)
g.render = replaced
print(refresh(path, *rest), mode(), sorted(exposed))
env("SECRET", "PUBLIC")
')" "True 0o600 []
1 1" "T9f: a value read from a private file stays private when a readable save replaces that file ($layout)"
        for text in '{"env": {"LOCAL": "1", "SECRET": "1"}}' ''; do
            assert_eq "$(private_case '
save_env(LOCAL="1")
g._has_open_writer = has_open_writer
def begin():
    writer = open(path, "r+", encoding="utf-8")
    def finish(_):
        g.time.sleep = lambda seconds: None
        os.fchmod(writer.fileno(), 0o600)
        writer.write("""'"$text"'""")
        writer.close()
    g.time.sleep = finish
at_exchange[len(calls) + 1] = begin
print(refresh(path, *rest), mode(), sorted(exposed))
env("SECRET")
')" "True 0o600 []
$([[ -n "$text" ]] && echo 1 || echo None)" \
                "T9g: so does a file that its writer makes private after the exchange (saved: ${text:-nothing}, $layout)"
        done
        assert_eq "$(private_case '
save_env(LOCAL="1")
g._has_open_writer = has_open_writer
g.CLOSE_RETRY_SECONDS = 0.01
def begin():
    global writer
    writer = open(path, "r+", encoding="utf-8")
    os.chmod(path, 0o600)
at_exchange[len(calls) + 1] = begin
try:
    refresh(path, *rest)
except OSError as error:
    print(error.strerror, mode())
writer.close()
')" "still open in another process 0o600" \
            "T9h: the live file does not wait for the writer to become private ($layout)"
        assert_eq "$(private_case '
save_env(LOCAL="1")
refresh(path, *rest)
load()
os.chmod(path, 0o600)
edit(SECRET="1")
refresh(path, *rest)
save_loaded()
print(refresh(path, *rest), mode(), sorted(exposed))
env("SECRET", "EDITOR")
')" "True 0o600 []
1 1" "T9i: a private value that a readable save from an older version lacks stays private ($layout)"
        assert_eq "$(private_case '
save_env(LOCAL="1")
refresh(path, *rest)
load()
edit(SECRET="1")
refresh(path, *rest)
os.chmod(path, 0o600)
exposed.clear()
print(refresh(path, *rest))
save_loaded()
print(refresh(path, *rest), mode(), sorted(exposed))
env("SECRET", "EDITOR")
')" "False
True 0o600 []
1 1" "T9j: ...also when the file was made private between two refreshes ($layout)"
    done
    LAYOUT=""
    # The refresh finds a file that gives others too much, and right before it changes
    # the mode, the writer saves a private value: in a new file, or in the same one.
    for by_rename in True False; do
        assert_eq "$(private_case '
save_env(LOCAL="1")
os.chmod(path, 0o640)
refresh(path, *rest)
os.chmod(path, 0o644)
real, saves = {name: getattr(os, name) for name in ("chmod", "fchmod")}, []
def late(name):
    def change(*arguments):
        if not saves:
            saves.append(1)
            save_env('"$by_rename"', SECRET="1")
            real["chmod"](path, 0o600)
        real[name](*arguments)
    return change
for name in real:
    setattr(os, name, late(name))
print(refresh(path, *rest), len(saves), mode(), sorted(exposed))
env("SECRET")
')" "False 1 0o600 []
1" "T9k: so does a value saved while the file is being closed to others (by rename: $by_rename)"
    done
fi

echo "T10: one worktree that cannot be written does not stop the others"
assert_eq "$(generator_case '
for name in ("pool-1", "pool-2", "pool-3"):
    os.makedirs(f"{root}/.claude/worktrees/{name}")
real = g._move_to_new
def flaky(source, target):
    if "pool-2" in target:
        raise PermissionError("held open")
    real(source, target)
g._move_to_new = flaky
sys.stderr = sys.stdout
status = g.main([root, f"{root}/none", ""])
print("status", status)
' | sed 's,.*/pool,pool,')" "pool-1
pool-2: held open
pool-3
status 1" "T10a: the others are written, the failure is named, and the exit status is 1"
assert_eq "$(generator_case '
os.makedirs(f"{root}/.claude/worktrees/pool-1")
sys.stderr = sys.stdout
with g._only_run(root):
    print(g.main([root, f"{root}/none", ""]), os.listdir(f"{root}/.claude/worktrees/pool-1"))
print(g.main([root, f"{root}/none", ""]))
' | sed 's,^/.*/pool,pool,; s,: .*holds the lock.*,: locked,')" "worktree settings: locked
1 []
pool-1
0" "T10b: a second run at the same time writes nothing and fails"

echo "T11: the dispatcher's miss counting"
REFRESH_BLOCK="$TMPROOT/refresh-block.sh"
sed -n '/^# --- Worktree settings refresh/,/^release_dispatcher_lock() {$/p' "$DISPATCHER" \
    | sed '$d' >"$REFRESH_BLOCK"
# block_case <bash> — source the refresh block over stubs, then run <bash>.
# MERGED and DISK are the two blob ids; GEN_RC is the generator's status.
block_case() {
    ENGINE="$TMPROOT" GAME="$TMPROOT/none" STATE_DIR="$TMPROOT" \
        FLEET_ALERTS_DIR="$TMPROOT/unit-alerts" "$BASH" -c '
set -euo pipefail
POLL_INTERVAL_SECONDS=${POLL:-10}
MERGED=a DISK=a GEN_RC=0
git() { case "$3" in rev-parse) echo "$MERGED" ;; hash-object) echo "$DISK" ;; esac; }
fleet_write_worktree_settings() { echo "cannot write pool-2" >&2; return "$GEN_RC"; }
log() { echo "log: $*"; }
ticks() { local i; for (( i = 0; i < $1; i++ )); do refresh_worktree_settings; done; }
alert() { cat "$FLEET_ALERTS_DIR/dispatch-worktree-settings" 2>/dev/null || echo "no alert"; }
source "$1"
eval "$2"' _ "$REFRESH_BLOCK" "$1" 2>&1
}
assert_eq "$(for poll in 10 1 300; do POLL=$poll block_case 'echo "$SETTINGS_ESCALATE_N"'; done | tr '\n' ' ')" \
    "18 180 2 " "T11a: the default threshold is 180 s of ticks, and never the first tick"
assert_eq "$(FLEET_SETTINGS_ESCALATE_N=0 block_case 'echo "$SETTINGS_ESCALATE_N"')" "18" \
    "T11b: a threshold that is not a positive integer falls back to the default"
export FLEET_SETTINGS_ESCALATE_N=3
out=$(block_case 'GEN_RC=1; ticks 2; alert; ticks 3; alert; GEN_RC=0; ticks 1; alert')
assert_eq "$(printf '%s\n' "$out" | grep -c '^log: ')" "1" "T11c: a failing generator is logged once"
assert_contains "$out" "count=5 detail='exit 1: cannot write pool-2'" \
    "T11d: ...and the alert carries the count and the generator's own words"
assert_eq "$(printf '%s\n' "$out" | grep -c '^no alert$')" "2" \
    "T11e: no alert below the threshold, and none after a success"
out=$(block_case 'ticks 1; MERGED=b; ticks 4; alert; MERGED=a; ticks 1; alert')
assert_eq "$(printf '%s\n' "$out" | sed 's/ count.*//' | tail -2)" \
    "worktree settings not refreshed: reason=clone-differs
no alert" "T11f: a withheld change that is reverted on master clears its alert"
out=$(block_case 'MERGED=; ticks 2; MERGED=b; ticks 2; alert')
assert_eq "$out" "no alert" "T11g: a different reason starts the count again"
# Two files; a run that fails has written the first one only.
out=$(block_case '
fleet_write_worktree_settings() {
    echo "$MERGED" >"$STATE_DIR/first"
    (( GEN_RC == 0 )) || return "$GEN_RC"
    echo "$MERGED" >"$STATE_DIR/second"
}
written() { echo "$(<"$STATE_DIR/first") $(<"$STATE_DIR/second")"; }
ticks 1; written
MERGED=b DISK=b GEN_RC=1; ticks 1; written
MERGED=a DISK=a GEN_RC=0; ticks 1; written')
assert_eq "$out" "a a
b a
a a" "T11h: a revision that reached some files and was then reverted on master is undone"
for GEN_RC in 0 1; do
    out=$(block_case '
fleet_write_worktree_settings() { printf "conflict: both in X\r\ncannot write pool-2\n" >&2; return '"$GEN_RC"'; }
ticks 1')
    assert_eq "$out" "log: worktree settings conflict: both in X" \
        "T11i: a conflict is logged at once, and nothing else the generator says (exit $GEN_RC)"
done
unset FLEET_SETTINGS_ESCALATE_N

echo "T12: the content that was checked is the content that runs"
fixture_git -C "$ENGINE_FIX" checkout --quiet master
restore_settings "$TMPROOT/seed"
export -f set_park
# The clone's file is edited as soon as its content check has been answered.
out=$(HOME="$SANDBOX_HOME" ENGINE="$ENGINE_FIX" GAME="$GAME_FIX" STATE_DIR="$TMPROOT" \
    FLEET_ALERTS_DIR="$TMPROOT/unit-alerts" "$BASH" -c '
set -euo pipefail
POLL_INTERVAL_SECONDS=10
source "$1"
source "$2"
log() { echo "log: $*"; }
git() {
    command git "$@" || return
    [[ "$3" != hash-object ]] || set_park "$ENGINE/$WORKTREE_SETTINGS_SOURCE" 999
}
refresh_worktree_settings' _ "$COMMON" "$REFRESH_BLOCK" 2>&1)
assert_contains "$(<"$ENGINE_FIX/$GENERATOR_PATH")" "--park-seconds 999" \
    "T12a: the edit landed after the check"
assert_eq "$(parks)" "104 " "T12b: every file carries the merged hook command, not the edit"
assert_eq "$(printf '%s\n' "$out" | grep -c '^log: worktree settings refreshed: ')" "${#WORKTREES[@]}" \
    "T12c: the refresh completed for every worktree"
if ("$BASH" -c 'source "$1"; fleet_write_worktree_settings "$2" "$3" "$4"' _ \
    "$COMMON" "$ENGINE_FIX" "$GAME_FIX" 0000000000000000000000000000000000000000) >/dev/null 2>&1; then
    bad "T12d: a blob that cannot be read is a failure"
else
    ok "T12d: a blob that cannot be read is a failure"
fi

summarize "worktree settings refresh"
