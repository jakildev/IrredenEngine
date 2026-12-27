#!/usr/bin/env bash
# Tests for ir-launcher's managed macOS app: its bundle across source updates,
# whose bundles and checkouts it leaves alone, and what a failed refresh runs.

set -uo pipefail

SCRIPT_DIR=$(cd "$(dirname "$0")/.." && pwd)
source "$(dirname "$0")/lib_preflight.sh"
# shellcheck source=scripts/fleet/tests/lib_ir_launcher.sh
source "$(dirname "$0")/lib_ir_launcher.sh"

# --- T12: managed macOS app -------------------------------------------------------------
echo "T12: managed macOS app is stable across source updates"
new_fixture "app path with spaces"
touch "$STUB_FIX/uname-darwin"
setup_remote
launch_relative --install-app
assert_eq "$RC" "0" "relative --install-app succeeds on macOS"
APP="$HOME/Applications/Irreden.app"
if [[ -x "$APP/Contents/MacOS/Irreden" && -f "$APP/Contents/Resources/Irreden.icns" ]]; then
    ok "the installed bundle has an executable and icon"
else
    bad "the installed bundle is incomplete"
fi
assert_contains "$(cat "$APP/Contents/Info.plist")" \
    '<key>CFBundleIdentifier</key><string>dev.jakil.irreden.launcher</string>' \
    "the bundle has the stable identifier"
assert_contains "$(cat "$APP/Contents/MacOS/Irreden")" "$R/engine/tools/bin/ir-launcher" \
    "the wrapper records the absolute spaced checkout path"
HASH1=$(bundle_text_hash)
launch --install-app
assert_eq "$RC" "0" "reinstalling the managed app succeeds"
assert_eq "$(bundle_text_hash)" "$HASH1" "identical inputs reproduce the managed text files"
set_codes 0
launch_app_bare_path
assert_eq "$RC" "0" "the installed app restores build tools under Finder's bare PATH"
OLD=$(current)
advance_remote "revision B"
set_codes settle86 0
B0=$(builds)
launch_app
assert_eq "$RC" "0" "the Dock entry follows a clean default branch update"
assert_eq "$(status_field "$STUB_FIX/settled" state)" "ready" "the open window is told the update is ready"
assert_contains "$(nth_launch 1)" "ver=v1" "the launch opens the installed copy first"
assert_eq "$(( $(builds) - B0 ))" "1" "the update builds once; exit 86 reopens without another build"
NEW=$(current)
[[ "$NEW" != "$OLD" ]] && ok "the source revision change installs a new launcher" \
    || bad "the launcher did not refresh after the source update"
assert_contains "$(nth_launch 2)" "ver=v2 irkv=written-by-v1 session=set-in-launch-1" \
    "the updated launcher keeps the settings, those written while it built included"
assert_eq "$(git -C "$R" rev-parse HEAD)" "$(git --git-dir="$REMOTE" rev-parse master)" \
    "the clean default branch fast-forwards to the remote tip"
assert_eq "$(bundle_text_hash)" "$HASH1" "the app path, identity and managed text survive the update"
launch --uninstall-app
assert_eq "$RC" "0" "--uninstall-app removes the managed app"
[[ ! -e "$APP" ]] && ok "the managed app is removed" || bad "the managed app remains"
[[ -d "$R/build-launcher" && -d "$R/.git" ]] && ok "uninstall retains checkout and launcher state" \
    || bad "uninstall removed retained state"

# --- T13: app safety and fallback -------------------------------------------------------
echo "T13: app ownership, platform, source-preservation and fallback arms"
new_fixture app-guards
mkdir -p "$HOME/Applications/Irreden.app"
echo foreign > "$HOME/Applications/Irreden.app/foreign"
touch "$STUB_FIX/uname-darwin"
launch --install-app
[[ "$RC" != "0" ]] && ok "install refuses a foreign bundle" || bad "install replaced a foreign bundle"
launch --uninstall-app
[[ "$RC" != "0" ]] && ok "uninstall refuses a foreign bundle" || bad "uninstall removed a foreign bundle"
assert_eq "$(cat "$HOME/Applications/Irreden.app/foreign")" "foreign" \
    "foreign bundle bytes remain untouched"
rm -rf "$HOME/Applications/Irreden.app"
rm -f "$STUB_FIX/uname-darwin"
touch "$STUB_FIX/uname-linux"
launch --install-app
[[ "$RC" != "0" ]] && ok "install explicitly refuses non-macOS" || bad "install ran on non-macOS"
launch --uninstall-app
[[ "$RC" != "0" ]] && ok "uninstall explicitly refuses non-macOS" || bad "uninstall ran on non-macOS"

new_fixture app-preserve
touch "$STUB_FIX/uname-darwin"
setup_remote
launch --install-app
set_codes settle
launch_app
BASE_CURRENT=$(current)
advance_remote "dirty remote"
echo local > "$R/untracked-local"
STATE_BEFORE=$(snapshot_git_state)
set_codes settle
launch_app
assert_eq "$(snapshot_git_state)" "$STATE_BEFORE" \
    "untracked work preserves the branch, HEAD, index, worktree and local refs"
assert_eq "$(current)" "$BASE_CURRENT" "untracked work keeps the installed launcher"
rm "$R/untracked-local"
echo local >> "$R/CMakePresets.json"
STATE_BEFORE=$(snapshot_git_state)
set_codes settle
launch_app
assert_eq "$(snapshot_git_state)" "$STATE_BEFORE" \
    "tracked modifications preserve the branch, HEAD, index, worktree and local refs"
assert_eq "$(current)" "$BASE_CURRENT" "tracked modifications keep the installed launcher"
git -C "$R" restore CMakePresets.json
git -C "$R" checkout -qb topic
STATE_BEFORE=$(snapshot_git_state)
set_codes settle
launch_app
assert_eq "$(snapshot_git_state)" "$STATE_BEFORE" \
    "another branch preserves the branch, HEAD, index, worktree and local refs"
git -C "$R" checkout -q master
git -C "$R" checkout -q --detach
STATE_BEFORE=$(snapshot_git_state)
set_codes settle
launch_app
assert_eq "$(snapshot_git_state)" "$STATE_BEFORE" \
    "detached HEAD preserves the branch, HEAD, index, worktree and local refs"
git -C "$R" checkout -q master
set_codes settle
launch_app
UPDATED=$(current)
git -C "$R" config user.name fixture
git -C "$R" config user.email fixture@example.invalid
echo local-divergence > "$R/local-only"
git -C "$R" add local-only
git -C "$R" commit -qm "local divergence"
advance_remote "remote divergence"
STATE_BEFORE=$(snapshot_git_state)
set_codes settle
launch_app
assert_eq "$(snapshot_git_state)" "$STATE_BEFORE" \
    "non-fast-forward history preserves the branch, HEAD, index, worktree and local refs"
assert_eq "$(current)" "$UPDATED" "divergence keeps the previously installed launcher"

new_fixture app-fallback
touch "$STUB_FIX/uname-darwin"
setup_remote
launch --install-app
set_codes settle
launch_app
OLD=$(current)
OLD_HEAD=$(git -C "$R" rev-parse HEAD)
git -C "$R" remote set-url origin "$TMP/missing-remote"
set_codes settle
launch_app
assert_eq "$RC" "0" "an unavailable remote still launches offline"
assert_eq "$(git -C "$R" rev-parse HEAD)" "$OLD_HEAD" "offline launch leaves source unchanged"
assert_eq "$(current)" "$OLD" "offline launch keeps the selected installation"
git -C "$R" remote set-url origin "$REMOTE"
advance_remote "build failure revision"
touch "$STUB_FIX/build-fail"
set_codes settle
launch_app
assert_eq "$RC" "0" "a failed refresh build falls back to the selected launcher"
assert_eq "$(current)" "$OLD" "failed refresh does not select a partial runtime"
assert_eq "$(status_field "$STUB_FIX/settled" state) $(status_field "$STUB_FIX/settled" log)" \
    "failed build-launcher/update.log" "failed refresh exposes the actionable update log"
assert_eq "$(status_field "$STUB_FIX/settled" installed)" "$OLD_HEAD" \
    "failed refresh names the installed revision"

new_fixture app-first-fail
touch "$STUB_FIX/uname-darwin" "$STUB_FIX/build-fail"
setup_remote
launch --install-app
launch_app
[[ "$RC" != "0" ]] && ok "first app launch reports a failed initial build" \
    || bad "first app launch hid the failed initial build"
[[ ! -e "$INST/current" ]] && ok "first-use failure selects no partial runtime" \
    || bad "first-use failure selected a runtime"

assert_no_launcher_left

summarize "ir-launcher app tests"
