#!/usr/bin/env bash
# Tests for fleet-gh-token — mint/cache of a GitHub App installation token.
#
# curl is stubbed via a PATH shim (records its args so the JWT payload can be
# inspected, and emits a canned "<body>\n<code>" response the script parses the
# same way it parses a real curl `-w '\n%{http_code}'` run). openssl runs for
# real against a throwaway RSA key, so the JWT is genuinely signed and the
# payload-shape assertions exercise the real construction path — no live GitHub
# credentials needed.
#
# Covers: unconfigured guarded-empty, cache hit (no mint), cache miss (mint +
# cache write), JWT payload shape (iss + 10-min window), stale-margin boundary
# (re-mint inside / serve outside), the lock stale-owner cleanup, live-owner
# and fresh pid-less fallback paths, and the key-permission latch and alert
# (`stat` stubbed to read the mode from a fixture, `OSTYPE` pinned per case).

set -euo pipefail

# A fleet pane exports `user`, which makes the subject exit before every case.
unset FLEET_GH_IDENTITY

SCRIPT_DIR=$(cd "$(dirname "$0")/.." && pwd)
source "$(dirname "$0")/lib_preflight.sh"
GHT="$SCRIPT_DIR/fleet-gh-token"
[[ -x "$GHT" ]] || { echo "test setup: fleet-gh-token not executable at $GHT" >&2; exit 1; }

source "$(dirname "$0")/lib_assert.sh"

TMPROOT=$(mktemp -d)
cleanup() { [[ -n "$TMPROOT" && -d "$TMPROOT" ]] && rm -rf "$TMPROOT"; }
trap cleanup EXIT
assert_no_path() { [[ -e "$1" ]] && bad "$2" || ok "$2"; }

# --- throwaway RSA signing key + isolated conf/state ---
KEY="$TMPROOT/app-key.pem"
openssl genrsa -out "$KEY" 2048 >/dev/null 2>&1
chmod 600 "$KEY"
EMPTY_CONF="$TMPROOT/nonexistent.conf"   # deliberately absent → never sourced
export FLEET_ALERTS_DIR="$TMPROOT/alerts"   # no case may write a live alert

APP_ID="123456"
INSTALL_ID="7891011"

# curl PATH shim: dump args (for JWT extraction), then emit the canned response.
mkdir -p "$TMPROOT/bin"
cat > "$TMPROOT/bin/curl" <<'SH'
#!/usr/bin/env bash
printf '%s\n' "$@" > "$CURL_STUB_ARGS"
printf '%s\n%s' "$CURL_STUB_BODY" "${CURL_STUB_CODE:-201}"
SH
chmod +x "$TMPROOT/bin/curl"

# Run the script "configured" against an isolated state dir. LOCK_TRIES (shell
# var, inherited by the command-substitution subshell) tunes the retry budget so
# the contention path doesn't burn a real ~10s wait.
LOCK_TRIES=""
run_ght() {
    FLEET_UP_CONF="$EMPTY_CONF" \
    FLEET_STATE_DIR="$1" \
    FLEET_GH_APP_ID="$APP_ID" \
    FLEET_GH_APP_INSTALLATION_ID="$INSTALL_ID" \
    FLEET_GH_APP_KEY_PATH="$KEY" \
    FLEET_GH_TOKEN_LOCK_TRIES="${LOCK_TRIES:-50}" \
    PATH="$TMPROOT/bin:$PATH" \
    "$GHT"
}
write_cache() { # write_cache <state-dir> <token> <seconds-from-now>
    python3 - "$1/gh-app-token.json" "$2" "$3" <<'PY'
import json, sys, time
path, token, delta = sys.argv[1], sys.argv[2], int(sys.argv[3])
json.dump({"token": token, "expires_at": time.time() + delta}, open(path, "w"))
PY
}

echo "fleet-gh-token tests"

# --- Case 1: unconfigured → prints nothing, exit 0 (guarded-empty) ---
sd="$TMPROOT/s1"; mkdir -p "$sd"
set +e
out=$(env -u FLEET_GH_APP_ID -u FLEET_GH_APP_INSTALLATION_ID -u FLEET_GH_APP_KEY_PATH \
      FLEET_UP_CONF="$EMPTY_CONF" FLEET_STATE_DIR="$sd" PATH="$TMPROOT/bin:$PATH" \
      "$GHT" 2>/dev/null); rc=$?
set -e
assert_eq "$out" "" "unconfigured -> prints nothing"
assert_eq "$rc" "0" "unconfigured -> exit 0"

# --- Case 2: cache hit (fresh) → serves cache, never mints ---
sd="$TMPROOT/s2"; mkdir -p "$sd"
write_cache "$sd" "ghs_CACHED" 100000
export CURL_STUB_ARGS="$TMPROOT/args_c2"
export CURL_STUB_BODY='{"token":"ghs_SHOULDNOTMINT","expires_at":"2099-01-01T00:00:00Z"}'
rm -f "$CURL_STUB_ARGS"
set +e; out=$(run_ght "$sd" 2>/dev/null); rc=$?; set -e
assert_eq "$out" "ghs_CACHED" "cache hit -> serves cached token"
assert_eq "$rc" "0" "cache hit -> exit 0"
assert_no_path "$CURL_STUB_ARGS" "cache hit -> no mint (curl not called)"

# --- Case 3: cache miss → mints, writes cache, and the JWT is well-formed ---
sd="$TMPROOT/s3"; mkdir -p "$sd"
export CURL_STUB_ARGS="$TMPROOT/args_c3"
export CURL_STUB_BODY='{"token":"ghs_MINTED","expires_at":"2099-01-01T00:00:00Z"}'
rm -f "$CURL_STUB_ARGS"
set +e; out=$(run_ght "$sd" 2>/dev/null); rc=$?; set -e
assert_eq "$out" "ghs_MINTED" "cache miss -> mints and prints token"
assert_eq "$rc" "0" "cache miss -> exit 0"
cached=$(python3 -c "import json,sys;print(json.load(open(sys.argv[1]))['token'])" "$sd/gh-app-token.json")
assert_eq "$cached" "ghs_MINTED" "cache miss -> writes minted token to cache"
want_epoch=$(python3 -c "import calendar,time;print(calendar.timegm(time.strptime('2099-01-01T00:00:00Z','%Y-%m-%dT%H:%M:%SZ')))")
got_epoch=$(python3 -c "import json,sys;print(json.load(open(sys.argv[1]))['expires_at'])" "$sd/gh-app-token.json")
assert_eq "$got_epoch" "$want_epoch" "cache miss -> stores parsed epoch expiry"
# JWT shape from the recorded Authorization header.
jwt=$(grep -m1 '^Authorization: Bearer ' "$CURL_STUB_ARGS" | sed 's/^Authorization: Bearer //')
[[ -n "$jwt" ]] && ok "mint sends an Authorization: Bearer JWT" || bad "no Bearer JWT in curl args"
claims=$(python3 - "$jwt" <<'PY'
import sys, json, base64
seg = sys.argv[1].split('.')[1]
seg += '=' * (-len(seg) % 4)
d = json.loads(base64.urlsafe_b64decode(seg))
print(d['iss'], d['exp'] - d['iat'])
PY
)
assert_eq "${claims% *}" "$APP_ID" "JWT iss == App id"
assert_eq "${claims#* }" "600" "JWT exp-iat == 600s (10-min GitHub max)"

# --- Case 4: stale-margin boundary ---
sd="$TMPROOT/s4"; mkdir -p "$sd"
export CURL_STUB_ARGS="$TMPROOT/args_c4"
export CURL_STUB_BODY='{"token":"ghs_REMINTED","expires_at":"2099-01-01T00:00:00Z"}'
write_cache "$sd" "ghs_STALE" 100   # inside the 300s margin → treat as miss
rm -f "$CURL_STUB_ARGS"
set +e; out=$(run_ght "$sd" 2>/dev/null); set -e
assert_eq "$out" "ghs_REMINTED" "inside stale margin -> re-mints"
write_cache "$sd" "ghs_FRESH" 400   # outside the 300s margin → serve cache
rm -f "$CURL_STUB_ARGS"
set +e; out=$(run_ght "$sd" 2>/dev/null); set -e
assert_eq "$out" "ghs_FRESH" "outside stale margin -> serves cache"
assert_no_path "$CURL_STUB_ARGS" "outside stale margin -> no mint"

# --- Case 5: lock held by a dead owner → cleaned up, then mints ---
sd="$TMPROOT/s5"; mkdir -p "$sd"
export CURL_STUB_ARGS="$TMPROOT/args_c5"
export CURL_STUB_BODY='{"token":"ghs_AFTERCLEAN","expires_at":"2099-01-01T00:00:00Z"}'
mkdir -p "$sd/gh-app-token.lock"
dead=999999; while kill -0 "$dead" 2>/dev/null; do dead=$((dead + 1)); done
echo "$dead" > "$sd/gh-app-token.lock/pid"
rm -f "$CURL_STUB_ARGS"
set +e; out=$(run_ght "$sd" 2>/dev/null); rc=$?; set -e
assert_eq "$out" "ghs_AFTERCLEAN" "stale-owner lock -> cleaned and mints"
assert_eq "$rc" "0" "stale-owner lock -> exit 0"
assert_no_path "$sd/gh-app-token.lock" "stale-owner lock -> lock released at exit"

# --- Case 6: lock held by a LIVE owner → fall back to still-valid cache, no mint ---
sd="$TMPROOT/s6"; mkdir -p "$sd"
export CURL_STUB_ARGS="$TMPROOT/args_c6"
export CURL_STUB_BODY='{"token":"ghs_SHOULDNOTMINT2","expires_at":"2099-01-01T00:00:00Z"}'
mkdir -p "$sd/gh-app-token.lock"
echo "$$" > "$sd/gh-app-token.lock/pid"      # this shell — definitely alive
write_cache "$sd" "ghs_WITHINMARGIN" 100      # inside margin but still real-valid
rm -f "$CURL_STUB_ARGS"
LOCK_TRIES=2
set +e; out=$(run_ght "$sd" 2>/dev/null); rc=$?; set -e
LOCK_TRIES=""
assert_eq "$out" "ghs_WITHINMARGIN" "live-owner contention -> serves still-valid cache"
assert_eq "$rc" "0" "live-owner contention -> exit 0"
assert_no_path "$CURL_STUB_ARGS" "live-owner contention -> no mint"

# --- Case 6b: a FRESH pid-less lock (a minter mid-publish) → held, never broken ---
sd="$TMPROOT/s6b"; mkdir -p "$sd"
export CURL_STUB_ARGS="$TMPROOT/args_c6b"
export CURL_STUB_BODY='{"token":"ghs_SHOULDNOTMINT4","expires_at":"2099-01-01T00:00:00Z"}'
mkdir -p "$sd/gh-app-token.lock"; : > "$sd/gh-app-token.lock/started"
write_cache "$sd" "ghs_PIDLESS" 100
rm -f "$CURL_STUB_ARGS"
LOCK_TRIES=2
set +e; out=$(run_ght "$sd" 2>/dev/null); rc=$?; set -e
LOCK_TRIES=""
assert_eq "$out" "ghs_PIDLESS" "fresh pid-less lock -> serves still-valid cache"
assert_no_path "$CURL_STUB_ARGS" "fresh pid-less lock -> no mint"
[[ -d "$sd/gh-app-token.lock" ]] && ok "fresh pid-less lock -> left in place" \
    || bad "fresh pid-less lock -> broken"

# --- Case 7: group/other-readable signing key → warns on stderr, still serves ---
sd="$TMPROOT/s7"; mkdir -p "$sd"
LOOSE_KEY="$TMPROOT/loose-key.pem"
cp "$KEY" "$LOOSE_KEY"; chmod 644 "$LOOSE_KEY"
write_cache "$sd" "ghs_WARNKEY" 100000        # cache hit → no mint needed
export CURL_STUB_ARGS="$TMPROOT/args_c7"
export CURL_STUB_BODY='{"token":"x","expires_at":"2099-01-01T00:00:00Z"}'
rm -f "$CURL_STUB_ARGS"
set +e
err=$(FLEET_UP_CONF="$EMPTY_CONF" FLEET_STATE_DIR="$sd" \
      FLEET_GH_APP_ID="$APP_ID" FLEET_GH_APP_INSTALLATION_ID="$INSTALL_ID" \
      FLEET_GH_APP_KEY_PATH="$LOOSE_KEY" PATH="$TMPROOT/bin:$PATH" \
      OSTYPE=linux-gnu "$GHT" 2>&1 >/dev/null); rc=$?
set -e
assert_eq "$rc" "0" "loose-perm key -> still exit 0 (warn, not fail)"
case "$err" in *"group/other-readable"*) ok "loose-perm key -> warns on stderr";; *) bad "loose-perm key -> missing warning: [$err]";; esac

# --- Case 8: any argument -> usage on stderr, exit 2, stdout empty, never mints ---
for arg in --help -h bogus; do
    sd="$TMPROOT/s8"; rm -rf "$sd"; mkdir -p "$sd"
    write_cache "$sd" "ghs_MUSTNOTPRINT" 100000   # a live cache a leak would serve
    export CURL_STUB_ARGS="$TMPROOT/args_c8"
    export CURL_STUB_BODY='{"token":"ghs_MUSTNOTMINT","expires_at":"2099-01-01T00:00:00Z"}'
    rm -f "$CURL_STUB_ARGS"
    set +e
    out=$(FLEET_UP_CONF="$EMPTY_CONF" FLEET_STATE_DIR="$sd" \
          FLEET_GH_APP_ID="$APP_ID" FLEET_GH_APP_INSTALLATION_ID="$INSTALL_ID" \
          FLEET_GH_APP_KEY_PATH="$KEY" PATH="$TMPROOT/bin:$PATH" \
          "$GHT" "$arg" 2>"$TMPROOT/err8"); rc=$?
    set -e
    assert_eq "$out" "" "arg '$arg' -> stdout empty"
    assert_eq "$rc" "2" "arg '$arg' -> exit 2"
    case "$(cat "$TMPROOT/err8")" in *usage:*) ok "arg '$arg' -> usage on stderr";; *) bad "arg '$arg' -> no usage on stderr";; esac
    assert_no_path "$CURL_STUB_ARGS" "arg '$arg' -> no mint"
done

# --- Case 9: no fleet-common.sh beside the script -> refuses the lock at once ---
# A lone copy cannot load fleet_mkdir_excl. It must skip the 50 x 0.2 s retry
# loop entirely (default tries left in force), serve the still-valid cache, and
# never mint unlocked.
sd="$TMPROOT/s9"; mkdir -p "$sd" "$TMPROOT/lone"
cp "$GHT" "$TMPROOT/lone/fleet-gh-token"
export CURL_STUB_ARGS="$TMPROOT/args_c9"
export CURL_STUB_BODY='{"token":"ghs_SHOULDNOTMINT3","expires_at":"2099-01-01T00:00:00Z"}'
write_cache "$sd" "ghs_NOLIB" 100             # inside margin but still real-valid
rm -f "$CURL_STUB_ARGS"
GHT_REPO="$GHT"; GHT="$TMPROOT/lone/fleet-gh-token"
started=$SECONDS
set +e; out=$(run_ght "$sd" 2>/dev/null); rc=$?; set -e
elapsed=$((SECONDS - started))
GHT="$GHT_REPO"
assert_eq "$out" "ghs_NOLIB" "no lock primitive -> serves still-valid cache"
assert_eq "$rc" "0" "no lock primitive -> exit 0"
assert_no_path "$CURL_STUB_ARGS" "no lock primitive -> no unlocked mint"
assert_no_path "$sd/gh-app-token.lock" "no lock primitive -> no lock directory created"
(( elapsed < 5 )) && ok "no lock primitive -> skips the retry loop (${elapsed}s)" \
    || bad "no lock primitive -> took ${elapsed}s (retry loop ran)"

# --- Case 10: the key-permission latch and alert ---
# The stub answers only the GNU spelling the subject tries first. An empty mode
# fixture makes it fail, as does the BSD fallback, so no mode is read.
mkdir -p "$TMPROOT/statbin"
cat > "$TMPROOT/statbin/stat" <<'SH'
#!/usr/bin/env bash
[[ $# -eq 3 && "$1" == -c && "$2" == '%a' && -e "$3" ]] || exit 1
mode=""
read -r mode < "$STAT_STUB_MODE" || true
[[ -n "$mode" ]] || exit 1
printf '%s\n' "$mode"
SH
chmod +x "$TMPROOT/statbin/stat"
export STAT_STUB_MODE="$TMPROOT/mode"
export CURL_STUB_ARGS="$TMPROOT/args_c10"
export CURL_STUB_BODY='{"token":"x","expires_at":"2099-01-01T00:00:00Z"}'
PERM_ERR="$TMPROOT/perm.err"

new_perm_case() { # new_perm_case <name> — fresh state and alerts directories
    psd="$TMPROOT/perm-$1"
    pad="$psd/alerts"
    record="$psd/gh-app-token.key-perms"
    alert="$pad/gh-token-key-perms"
    mkdir -p "$psd"
    write_cache "$psd" "ghs_PERM" 100000
}

# run_perms <ostype> <mode> <calls> — sets WARNINGS, OTHER_ERR (stderr lines
# that are not the warning) and BAD_CALLS (calls without exit 0 plus the token).
run_perms() {
    local i out rc
    printf '%s\n' "$2" > "$STAT_STUB_MODE"
    : > "$PERM_ERR"
    BAD_CALLS=0
    for (( i = 0; i < $3; i++ )); do
        rc=0
        out=$(FLEET_UP_CONF="$EMPTY_CONF" FLEET_STATE_DIR="$psd" FLEET_ALERTS_DIR="$pad" \
              FLEET_GH_APP_ID="$APP_ID" FLEET_GH_APP_INSTALLATION_ID="$INSTALL_ID" \
              FLEET_GH_APP_KEY_PATH="$KEY" PATH="$TMPROOT/statbin:$TMPROOT/bin:$PATH" \
              OSTYPE="$1" "$GHT" 2>>"$PERM_ERR") || rc=$?
        [[ "$rc" == 0 && "$out" == ghs_PERM ]] || BAD_CALLS=$((BAD_CALLS + 1))
    done
    WARNINGS=$(grep -c 'group/other-readable' "$PERM_ERR" || true)
    OTHER_ERR=$(grep -vc 'group/other-readable' "$PERM_ERR" || true)
}
alert_line() { [[ -f "$alert" ]] && head -n 1 "$alert" || true; }

for ostype in msys cygwin; do
    new_perm_case "$ostype"
    run_perms "$ostype" 644 20
    assert_eq "$WARNINGS" "0" "$ostype, 644 x20 -> no warning"
    assert_eq "$BAD_CALLS" "0" "$ostype -> every call serves the token"
    assert_no_path "$alert" "$ostype -> no alert"
done

new_perm_case latch
run_perms linux-gnu 644 20
assert_eq "$WARNINGS" "1" "644 x20 -> one warning"
assert_eq "$BAD_CALLS" "0" "644 x20 -> every call serves the token"
assert_contains "$(alert_line)" "since=20" "alert carries since="
assert_contains "$(alert_line)" "mode=644 path='$KEY'" "alert carries the mode, then the quoted path"
run_perms linux-gnu 600 1
assert_eq "$WARNINGS" "0" "healed to 600 -> no warning"
assert_no_path "$alert" "healed to 600 -> alert removed"
assert_no_path "$record" "healed to 600 -> record removed"
run_perms linux-gnu 644 20
assert_eq "$WARNINGS" "1" "widened again x20 -> one warning"
[[ -f "$alert" ]] && ok "widened again -> alert present" || bad "widened again -> no alert"

new_perm_case discarded
printf '644\n' > "$STAT_STUB_MODE"
FLEET_UP_CONF="$EMPTY_CONF" FLEET_STATE_DIR="$psd" FLEET_ALERTS_DIR="$pad" \
    FLEET_GH_APP_ID="$APP_ID" FLEET_GH_APP_INSTALLATION_ID="$INSTALL_ID" \
    FLEET_GH_APP_KEY_PATH="$KEY" PATH="$TMPROOT/statbin:$TMPROOT/bin:$PATH" \
    OSTYPE=linux-gnu "$GHT" >/dev/null 2>&1 || true
[[ -f "$alert" ]] && ok "stderr discarded -> alert still present" || bad "stderr discarded -> no alert"

new_perm_case blocked-alerts
: > "$pad"   # the alerts directory path is a regular file
run_perms linux-gnu 644 2
(( WARNINGS >= 1 )) && ok "unwritable alerts dir -> warns" || bad "unwritable alerts dir -> silent"
assert_eq "$OTHER_ERR" "0" "unwritable alerts dir -> no other stderr"
assert_eq "$BAD_CALLS" "0" "unwritable alerts dir -> exit 0, token on stdout"

new_perm_case lost-alert
run_perms linux-gnu 644 1
printf '2000-01-01T00:00:00Z 644 %s\n' "$KEY" > "$record"
rm -f "$alert"
run_perms linux-gnu 644 1
assert_eq "$WARNINGS" "0" "record without alert -> quiet"
assert_contains "$(alert_line)" "since=2000-01-01T00:00:00Z" "record without alert -> alert rewritten from the record"

new_perm_case lost-record
run_perms linux-gnu 644 1
rm -f "$record"
run_perms linux-gnu 600 1
assert_eq "$WARNINGS" "0" "alert without record, healthy -> quiet"
assert_no_path "$alert" "alert without record, healthy -> alert removed"

new_perm_case garbage
printf 'not a record\n' > "$record"
run_perms linux-gnu 644 2
assert_eq "$WARNINGS" "1" "garbage record -> one warning"
assert_eq "$BAD_CALLS" "0" "garbage record -> exit 0, token on stdout"
[[ -f "$alert" ]] && ok "garbage record -> alert present" || bad "garbage record -> no alert"

new_perm_case record-dir
mkdir -p "$record"
run_perms linux-gnu 644 2
(( WARNINGS >= 1 )) && ok "record is a directory -> warns" || bad "record is a directory -> silent"
assert_eq "$OTHER_ERR" "0" "record is a directory -> no other stderr"
assert_eq "$BAD_CALLS" "0" "record is a directory -> exit 0, token on stdout"

new_perm_case remode
run_perms linux-gnu 644 1
run_perms linux-gnu 640 2
assert_eq "$WARNINGS" "1" "644 then 640 x2 -> one new warning"
assert_contains "$(alert_line)" "mode=640" "644 then 640 -> alert names 640"

new_perm_case no-mode
run_perms linux-gnu 644 1
run_perms linux-gnu "" 1
assert_eq "$WARNINGS" "0" "stat fails -> quiet"
[[ -f "$alert" ]] && ok "stat fails -> alert kept" || bad "stat fails -> alert cleared"

summarize "fleet-gh-token tests"
