#!/usr/bin/env bash
# Tests for the Windows launcher shortcut: the tracked icon and the script that
# writes it, the installer and the windowed starter it compiles, Irreden.cmd,
# and the icon resource of a built IRLauncher.exe.
#
# Hermetic: the installer runs only against scratch Programs and install
# folders, and only after the suite has read both folder parameters in its
# source. An installer without them writes the user's own Start menu, so it is
# a failed case and is never run.
#
# The icon cases run on every host. The rest need Windows, PowerShell and the
# .NET Framework compiler; without them the suite prints a note and passes.
#
# Nothing is drawn on screen unless IR_LAUNCHER_SHORTCUT_ONSCREEN asks:
#   stub      the starter's notice and failure windows, driven by stub tools
#   launcher  this checkout's built launcher through a scratch shortcut; the
#             start rebuilds a stale IRLauncher and waits for the host gpu lock
#   all       both
# IR_LAUNCHER_SHORTCUT_CAPTURES names a folder that receives a picture of each
# of those windows.

set -uo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
source "$SCRIPT_DIR/lib_assert.sh"

REPO_ROOT="$(cd "$SCRIPT_DIR/../../.." && pwd)"
INSTALLER="$REPO_ROOT/creations/launcher/install-shortcut.ps1"
STARTER="$REPO_ROOT/creations/launcher/windows-starter.cs"
ICON="$REPO_ROOT/creations/launcher/irreden.ico"
ICON_TOOL="$REPO_ROOT/scripts/launcher-icon.py"
HELPER="$SCRIPT_DIR/lib_launcher_shortcut.ps1"
APPLICATION_ID="dev.jakil.irreden.launcher"
if [[ ! -f "$INSTALLER" ]]; then
    echo "SKIP: subject not found: $INSTALLER" >&2
    exit 3
fi

TMPROOT="$(mktemp -d "${TMPDIR:-/tmp}/launcher-shortcut.XXXXXX")"
cleanup() { rm -rf "$TMPROOT"; }
trap cleanup EXIT

check() {  # check <message> <command...>: one case, passed when the command succeeds
    local message="$1"
    shift
    if "$@"; then ok "$message"; else bad "$message"; fi
}

# ---------------------------------------------------------------------------
# The tracked icon, on every host
# ---------------------------------------------------------------------------

icon_check() { python3 "$ICON_TOOL" --check "$@" 2>&1 | tr -d '\r'; }

icon_cases() {
    local out rc size
    echo "== the tracked icon =="
    check "the icon and the script that writes it are tracked" test -f "$ICON" -a -f "$ICON_TOOL"
    [[ -f "$ICON" && -f "$ICON_TOOL" ]] || return 0

    out="$(icon_check)"
    rc=$?
    assert_eq "$rc" 0 "the tracked icon matches a fresh conversion of the logo"
    out=" $(grep -m1 '^frames:' <<< "$out" | cut -d: -f2-) "
    for size in 16 32 48 256; do
        assert_contains "$out" " $size " "the tracked icon has a $size px frame"
    done

    # Controls: the check reads pixels and frames, not the file's presence.
    python3 - "$REPO_ROOT/scripts" "$TMPROOT/other.png" <<'PY'
import sys

sys.path.insert(0, sys.argv[1])
from render_metric_util import write_png

write_png(sys.argv[2], 256, 256, bytes([40, 90, 200, 255]) * 256 * 256, 4)
PY
    python3 "$ICON_TOOL" --source "$TMPROOT/other.png" --icon "$TMPROOT/other.ico" >/dev/null 2>&1
    out="$(icon_check --icon "$TMPROOT/other.ico")"
    rc=$?
    assert_eq "$rc" 1 "an icon made from another image fails the check"
    assert_contains "$out" "px frame differs from the logo" "the failed check names a differing frame"

    python3 - "$ICON" "$TMPROOT/short.ico" <<'PY'
import struct
import sys

data = bytearray(open(sys.argv[1], "rb").read())
struct.pack_into("<H", data, 4, struct.unpack_from("<H", data, 4)[0] - 1)
open(sys.argv[2], "wb").write(data)
PY
    out="$(icon_check --icon "$TMPROOT/short.ico")"
    rc=$?
    assert_eq "$rc" 1 "an icon with a frame dropped fails the check"
    assert_contains "$out" "no 256 px frame" "the failed check names the missing frame"
}

# ---------------------------------------------------------------------------
# Windows plumbing
# ---------------------------------------------------------------------------

CSC=""

windows_ready() {
    local windir framework
    case "$(uname -s)" in
        MINGW*|MSYS*|CYGWIN*) ;;
        *)
            echo "note: not Windows; the installer, starter and executable cases did not run"
            return 1
            ;;
    esac
    if ! command -v powershell.exe >/dev/null 2>&1 || ! command -v cygpath >/dev/null 2>&1; then
        echo "note: no powershell.exe or cygpath; the installer and starter cases did not run"
        return 1
    fi
    windir="$(cygpath -u "${WINDIR:-${SYSTEMROOT:-C:\\Windows}}")"
    for framework in Framework64 Framework; do
        if [[ -f "$windir/Microsoft.NET/$framework/v4.0.30319/csc.exe" ]]; then
            CSC="$windir/Microsoft.NET/$framework/v4.0.30319/csc.exe"
            return 0
        fi
    done
    echo "note: no .NET Framework csc.exe; the installer and starter cases did not run"
    return 1
}

powershell_file() {
    powershell.exe -NoProfile -NonInteractive -ExecutionPolicy Bypass -File "$@" 2>&1 | tr -d '\r'
}

helper() { powershell_file "$(cygpath -w "$HELPER")" "$@"; }

field() {  # field <name> <key=value lines>
    grep -m1 "^$1=" <<< "$2" | cut -d= -f2-
}

# The environment that makes <dir> the only place Irreden.cmd looks for Git.
# A 64-bit child takes its ProgramFiles from ProgramW6432, whatever its parent
# set ProgramFiles to.
program_folders() {  # <dir>
    local dir_w
    mkdir -p "$1"
    dir_w="$(cygpath -w "$1")"
    printf 'ProgramFiles=%s;ProgramW6432=%s;LocalAppData=%s' "$dir_w" "$dir_w" "$dir_w"
}

# The folder parameters are what keeps a run out of the user's own Start menu.
installer_takes_folders() {  # <installer>
    grep -Eq '^[[:space:]]*\[string\]\$ProgramsFolder[[:space:]]*=' "$1" &&
        grep -Eq '^[[:space:]]*\[string\]\$InstallFolder[[:space:]]*=' "$1"
}

# A checkout holding only what a start reads: Irreden.cmd, the launcher's
# start scripts, and stub build and run tools.
make_checkout() {  # <dir>
    local dir="$1" file
    mkdir -p "$dir/creations/launcher" "$dir/engine/tools/bin"
    cp "$REPO_ROOT/Irreden.cmd" "$dir/"
    for file in "$INSTALLER" "$STARTER" "$ICON" "$REPO_ROOT/creations/launcher/start-windows.sh"; do
        [[ ! -f "$file" ]] || cp "$file" "$dir/creations/launcher/"
    done
    # cmd.exe can lose a label in a script whose lines end in a bare LF, and a
    # checkout gives this file CRLF ends.
    sed -i 's/\r$//; s/$/\r/' "$dir/Irreden.cmd"
    printf '#!/usr/bin/env bash\nexit 0\n' > "$dir/engine/tools/bin/ir-run"
    stub_build "$dir" 'exit 0'
}

stub_build() {  # <checkout> <body>
    printf '#!/usr/bin/env bash\nmkdir -p build\n%s\n' "$2" > "$1/engine/tools/bin/ir-build"
}

# ---------------------------------------------------------------------------
# The installer and Irreden.cmd, with nothing on screen
# ---------------------------------------------------------------------------

CHECKOUT="$TMPROOT/checkout"
INSTALLED=0

installer_cases() {
    local out rc link programs_w install_w checkout_w
    echo "== the installer, against scratch folders =="
    check "the installer takes its Programs and install folders as parameters" \
        installer_takes_folders "$INSTALLER"
    installer_takes_folders "$INSTALLER" || return 0

    make_checkout "$CHECKOUT"
    programs_w="$(cygpath -w "$TMPROOT/Programs")"
    install_w="$(cygpath -w "$TMPROOT/Install")"
    checkout_w="$(cygpath -w "$CHECKOUT")"
    out="$(powershell_file "$checkout_w\\creations\\launcher\\install-shortcut.ps1" \
        -ProgramsFolder "$programs_w" -InstallFolder "$install_w")"
    rc=$?
    assert_eq "$rc" 0 "the installer succeeds against scratch folders"
    if [[ "$rc" -ne 0 ]]; then
        printf '%s\n' "$out" | sed 's/^/          | /'
        return 0
    fi
    INSTALLED=1
    assert_contains "$out" "Pin to taskbar" "the installer prints the pin steps"

    link="$(helper -Mode ReadLink -Link "$programs_w\\Irreden.lnk")"
    assert_eq "$(field target "$link")" "$install_w\\Irreden.exe" \
        "the shortcut targets the starter in the install folder"
    check "the installer compiled that starter" test -f "$TMPROOT/Install/Irreden.exe"
    assert_eq "$(field icon "$link")" "$install_w\\irreden.ico,0" \
        "the shortcut's icon is the install folder's icon file"
    check "that icon file is the tracked icon" cmp -s "$TMPROOT/Install/irreden.ico" "$ICON"
    assert_eq "$(field arguments "$link")" "\"$checkout_w\"" \
        "the shortcut passes its checkout to the starter"
    assert_eq "$(field working_directory "$link")" "$install_w" \
        "the shortcut starts in the install folder"
    assert_eq "$(field window_style "$link")" "1" "the shortcut opens a normal window"
    assert_eq "$(field application_id "$link")" "$APPLICATION_ID" \
        "the shortcut carries the launcher's application id"
    assert_eq "$(python3 "$ICON_TOOL" --groups "$TMPROOT/Install/Irreden.exe" | tr -d '\r')" "1" \
        "the starter holds the icon as a resource"
    check "the starter sets the same application id" grep -qF "\"$APPLICATION_ID\"" "$STARTER"
    check "the launcher's config names the same application id" \
        grep -qF "application_id = \"$APPLICATION_ID\"" "$REPO_ROOT/creations/launcher/config.lua"

    # The upgrade: the Programs folder already holds a shortcut of the old shape.
    rm -f "$TMPROOT/Programs/Irreden.lnk"
    helper -Mode WriteLegacyLink -Link "$programs_w\\Irreden.lnk" -Script "$checkout_w\\Irreden.cmd"
    out="$(powershell_file "$checkout_w\\creations\\launcher\\install-shortcut.ps1" \
        -ProgramsFolder "$programs_w" -InstallFolder "$install_w")"
    assert_eq "$?" 0 "an install over a shortcut of the old shape succeeds"
    link="$(helper -Mode ReadLink -Link "$programs_w\\Irreden.lnk")"
    assert_eq "$(field target "$link")" "$install_w\\Irreden.exe" "that install retargets the shortcut"
    assert_eq "$(field window_style "$link")" "1" "that install resets the minimized window style"
    assert_eq "$(field icon "$link")" "$install_w\\irreden.ico,0" "that install replaces the stock icon"
    assert_eq "$(field application_id "$link")" "$APPLICATION_ID" \
        "that install gives the shortcut the application id"
    check "a second install leaves one starter and no partial file" \
        test -f "$TMPROOT/Install/Irreden.exe" -a ! -e "$TMPROOT/Install/Irreden.exe.new"
}

run_by_hand() {  # <environment>
    helper -Mode RunByHand -Script "$(cygpath -w "$CHECKOUT/Irreden.cmd")" -Environment "$1"
}

cmd_cases() {
    local text paused quiet out install_line probe_line
    echo "== Irreden.cmd =="
    [[ -d "$CHECKOUT" ]] || make_checkout "$CHECKOUT"
    text="$(tr -d '\r' < "$REPO_ROOT/Irreden.cmd")"
    # Windows PowerShell's default policy on a client system refuses -File.
    assert_contains "$text" "-ExecutionPolicy Bypass -File" \
        "the install arm passes an execution policy"
    install_line="$(grep -n -m1 -e '--install' <<< "$text" | cut -d: -f1)"
    probe_line="$(grep -n -m1 -F 'Git\bin\bash.exe' <<< "$text" | cut -d: -f1)"
    check "the install arm is taken before the Git probe" \
        test "${install_line:-0}" -gt 0 -a "${install_line:-0}" -lt "${probe_line:-0}"

    paused="$(run_by_hand "$(program_folders "$TMPROOT/empty")")"
    quiet="$(run_by_hand "$(program_folders "$TMPROOT/empty");IRREDEN_NO_PAUSE=1")"
    assert_contains "$paused" "Install Git for Windows to run Irreden." \
        "run by hand without Git, Irreden.cmd says what to install"
    assert_contains "$paused" "exit=1" "run by hand without Git, Irreden.cmd fails"
    assert_contains "$quiet" "Install Git for Windows to run Irreden." \
        "with IRREDEN_NO_PAUSE the message is still printed"
    # The pause prompt is in the system's language, so count lines instead.
    assert_eq "$(($(grep -c . <<< "$paused") - $(grep -c . <<< "$quiet")))" "1" \
        "a failed start pauses by hand, and IRREDEN_NO_PAUSE takes the pause away"

    # A start script that dies of a missing DLL exits with a negative code,
    # which `if errorlevel 1` reads as success.
    mkdir -p "$TMPROOT/git/Git/bin"
    printf 'static class Crash { static int Main() { return -1073741515; } }\n' \
        > "$TMPROOT/crash.cs"
    "$CSC" -nologo "-out:$(cygpath -w "$TMPROOT/git/Git/bin/bash.exe")" \
        "$(cygpath -w "$TMPROOT/crash.cs")" >/dev/null 2>&1
    out="$(run_by_hand "$(program_folders "$TMPROOT/git");IRREDEN_NO_PAUSE=1")"
    assert_contains "$out" "exit=-1073741515" "a negative exit code is a failed start"
}

# ---------------------------------------------------------------------------
# The executable's icon resource
# ---------------------------------------------------------------------------

executable_cases() {
    local exe="$REPO_ROOT/build/creations/launcher/IRLauncher.exe" groups
    echo "== the launcher executable =="
    if [[ ! -f "$exe" || ! -f "$ICON_TOOL" ]]; then
        echo "note: no build at build/creations/launcher; the executable's icon was not checked"
        return 0
    fi
    groups="$(python3 "$ICON_TOOL" --groups "$exe" | tr -d '\r')"
    echo "  icon groups in build/creations/launcher/IRLauncher.exe: ${groups:-unreadable}"
    check "the built IRLauncher.exe holds an icon group" test "${groups:-0}" -ge 1
}

# ---------------------------------------------------------------------------
# On screen, only when asked
# ---------------------------------------------------------------------------

watch() {  # watch <case> <helper arguments...>
    local name="$1" capture=()
    shift
    if [[ -n "${IR_LAUNCHER_SHORTCUT_CAPTURES:-}" ]]; then
        mkdir -p "$IR_LAUNCHER_SHORTCUT_CAPTURES/$name"
        capture=(-CaptureFolder "$(cygpath -w "$IR_LAUNCHER_SHORTCUT_CAPTURES/$name")")
    fi
    helper -Mode Watch "$@" ${capture[@]+"${capture[@]}"}
}

show() { printf '%s\n' "$1" | sed 's/^/    | /'; }

glob_matches() { compgen -G "$1" >/dev/null; }

fails() { ! "$@"; }

# The summary of a start whose up window was its only window in every sample
# from the end of the notice's grace period through the one at the boundary.
held_up() {  # <summary line>
    [[ "$1" == *" up=1 up_windows=1 up_others=0 up_least=1 "* && "$1" == *" up_boundary=1 "* ]]
}

# Control: the counter has to see the console that a cmd.exe target opens, or
# its zero for the starter means nothing. Returns 1 when there is no desktop
# to draw on.
counter_sees_a_console() {
    local out legacy_w
    echo "== on screen: the window counter =="
    legacy_w="$(cygpath -w "$TMPROOT/Programs")\\Legacy.lnk"
    git -C "$CHECKOUT" init -q
    git -C "$CHECKOUT" -c user.name=suite -c user.email=suite@example.invalid \
        commit -q --allow-empty -m "scratch checkout"
    stub_build "$CHECKOUT" 'echo "stub build"; sleep 3'
    helper -Mode WriteLegacyLink -Link "$legacy_w" -Script "$(cygpath -w "$CHECKOUT/Irreden.cmd")"
    out="$(watch legacy -Link "$legacy_w" -Environment "IRREDEN_OFFLINE=1" -TimeoutSeconds 40)"
    show "$out"
    if grep -q '^desktop=0' <<< "$out"; then
        echo "note: no interactive desktop; the on-screen cases did not run"
        return 1
    fi
    assert_contains "$out" "summary consoles=1 " \
        "control: a cmd.exe shortcut opens one console window, and the counter sees it"
}

# StubLauncher.exe: a program whose window is up for STUB_WINDOW_MS and which
# exits at STUB_EXIT_MS, both counted from the window's first showing.
make_stub_launcher() {
    cat > "$TMPROOT/stub-launcher.cs" <<'CS'
using System;
using System.Windows.Forms;

static class StubLauncher
{
    static void After(string variable, EventHandler action)
    {
        Timer timer = new Timer();
        timer.Interval = int.Parse(Environment.GetEnvironmentVariable(variable));
        timer.Tick += action;
        timer.Start();
    }

    [STAThread]
    static void Main()
    {
        Form form = new Form();
        form.Text = "stub launcher";
        form.Shown += delegate
        {
            After("STUB_WINDOW_MS", delegate { form.Hide(); });
            After("STUB_EXIT_MS", delegate { Application.Exit(); });
        };
        Application.Run(form);
    }
}
CS
    "$CSC" -nologo -target:winexe "-out:$(cygpath -w "$TMPROOT/StubLauncher.exe")" \
        "$(cygpath -w "$TMPROOT/stub-launcher.cs")" >/dev/null 2>&1
}

watch_stub_launcher() {  # <case> <window ms> <exit ms>
    watch "$1" -Link "$(cygpath -w "$TMPROOT/StubLauncher.exe")" -UpProcess StubLauncher \
        -UpSeconds 5 -Environment "STUB_WINDOW_MS=$2;STUB_EXIT_MS=$3" -TimeoutSeconds 40
}

# Controls: the up check has to fail a window that is gone before the
# boundary, or its pass for the launcher means nothing.
up_check_controls() {
    local out summary
    echo "== on screen: the up check =="
    make_stub_launcher
    out="$(watch_stub_launcher stub-stays 8000 8000)"
    show "$out"
    summary="$(grep '^summary ' <<< "$out")"
    check "control: a window that stays past the boundary passes the up check" held_up "$summary"

    out="$(watch_stub_launcher stub-exits 1200 1200)"
    show "$out"
    summary="$(grep '^summary ' <<< "$out")"
    assert_contains "$summary" " up=1 " "control: the counter finds a window that is up for 1.2 s"
    assert_contains "$summary" " up_boundary=0 " \
        "control: a start that ends 1.2 s in has no sample at the boundary"
    check "control: a start that ends 1.2 s in fails the up check" fails held_up "$summary"

    out="$(watch_stub_launcher stub-hides 1200 8000)"
    show "$out"
    summary="$(grep '^summary ' <<< "$out")"
    assert_contains "$summary" " up_least=0 " \
        "control: a window that leaves 1.2 s in is missing from a counted sample"
    assert_contains "$summary" " up_boundary=1 " \
        "control: the start of that window is sampled at the boundary"
    check "control: a window that leaves 1.2 s in fails the up check" fails held_up "$summary"
}

stub_cases() {
    local out link_w programs_w install_w checkout_w log_w drain_ms
    echo "== on screen: the starter with stub tools =="
    programs_w="$(cygpath -w "$TMPROOT/Programs")"
    install_w="$(cygpath -w "$TMPROOT/Install")"
    checkout_w="$(cygpath -w "$CHECKOUT")"
    link_w="$programs_w\\Irreden.lnk"
    log_w="Log: $install_w\\start-"

    # A slow start: the notice follows the build, a second start opens no
    # second notice, and an install replaces the running starter.
    # The stub colors its lines as the real build does.
    stub_build "$CHECKOUT" \
        'for step in 1 2 3 4 5 6 7 8 9 10; do printf "\033[32mstub build step %s\033[0m\n" $step; sleep 1.5; done'
    (
        sleep 3
        powershell_file "$checkout_w\\creations\\launcher\\install-shortcut.ps1" \
            -ProgramsFolder "$programs_w" -InstallFolder "$install_w" > "$TMPROOT/reinstall.out"
        echo "$?" > "$TMPROOT/reinstall.rc"
    ) &
    out="$(watch slow -Link "$link_w" -Environment "IRREDEN_OFFLINE=1" -SecondStartAt 9 \
        -TimeoutSeconds 60)"
    wait
    show "$out"
    assert_contains "$out" "summary consoles=0 " "a slow start opens no console window"
    assert_contains "$out" "Starting Irreden | stub build step" \
        "a slow start shows a notice with the build's newest line"
    assert_contains "$out" "second_start=1" "the case started the shortcut a second time"
    assert_contains "$out" " starter_windows=1 " "a second start opens no second notice"
    assert_absent "$out" "Log: " "a start that succeeds shows no failure message"
    assert_contains "$out" " ended=1" "the starter exits when the start does"
    assert_eq "$(cat "$TMPROOT/reinstall.rc" 2>/dev/null)" "0" \
        "an install succeeds while the starter is running"
    check "that install moved the running starter aside" \
        glob_matches "$TMPROOT/Install/Irreden.exe.old-*"

    stub_build "$CHECKOUT" 'echo "stub build: cannot compile main_lua.cpp"; exit 1'
    out="$(watch failing-build -Link "$link_w" -Environment "IRREDEN_OFFLINE=1" -TimeoutSeconds 40)"
    show "$out"
    assert_contains "$out" "summary consoles=0 " "a failing build opens no console window"
    assert_contains "$out" "Irreden could not start" "a failing build shows a failure message"
    assert_contains "$out" "stub build: cannot compile main_lua.cpp" \
        "the failure message holds the build's own text"
    assert_contains "$out" "$log_w" "the failure message names the log"

    # A user's close of the notice after the build has failed and before the
    # starter has said so. The starter handles its child's exit one drain after
    # seeing it, so a close within half a drain of the exit is inside that wait.
    drain_ms="$(grep -m1 -oE 'DrainMs = [0-9]+' "$STARTER" | tr -dc '0-9')"
    stub_build "$CHECKOUT" \
        'echo "stub build: linking"; sleep 5; echo "stub build: cannot link IRLauncher"; exit 3'
    out="$(watch closed-notice -Link "$link_w" -Environment "IRREDEN_OFFLINE=1" \
        -CloseNoticeWithinMs "$((${drain_ms:-0} / 2))" -TimeoutSeconds 40)"
    show "$out"
    assert_contains "$out" "Starting Irreden | stub build: linking" \
        "a slow failing build shows a notice"
    assert_contains "$out" "drain_close=1 " \
        "the case closes that notice between the build's exit and the starter's report of it"
    assert_contains "$out" "Irreden could not start" \
        "a notice closed in that interval gives way to the failure message"
    assert_contains "$out" "stub build: cannot link IRLauncher" \
        "that message holds the build's own text"
    assert_contains "$out" "$log_w" "that message names the log"
    assert_eq "$(field exit "$out")" "3" "the starter exits with the failed start's code"

    out="$(watch no-git -Link "$link_w" -TimeoutSeconds 40 \
        -Environment "IRREDEN_OFFLINE=1;$(program_folders "$TMPROOT/empty")")"
    show "$out"
    assert_contains "$out" "summary consoles=0 " "a start without Git opens no console window"
    assert_contains "$out" "Install Git for Windows to run Irreden." \
        "without Git the failure message says what to install"
    assert_contains "$out" "$log_w" "without Git the failure message names the log"

    mv "$CHECKOUT" "$CHECKOUT.moved"
    out="$(watch moved-checkout -Link "$link_w" -TimeoutSeconds 40)"
    mv "$CHECKOUT.moved" "$CHECKOUT"
    show "$out"
    assert_contains "$out" "summary consoles=0 " "a moved checkout opens no console window"
    assert_contains "$out" "no longer there" "a moved checkout shows a failure message"
    assert_contains "$out" "$checkout_w" "that message names the checkout it looked for"
}

launcher_case() {
    local out summary link programs_w install_w log reported
    echo "== on screen: this checkout's launcher =="
    if [[ ! -f "$REPO_ROOT/build/creations/launcher/IRLauncher.exe" ]]; then
        echo "note: no IRLauncher build (fleet-build --target IRLauncher); the launcher case did not run"
        return 0
    fi
    programs_w="$(cygpath -w "$TMPROOT/real/Programs")"
    install_w="$(cygpath -w "$TMPROOT/real/Install")"
    out="$(powershell_file "$(cygpath -w "$INSTALLER")" \
        -ProgramsFolder "$programs_w" -InstallFolder "$install_w")"
    assert_eq "$?" 0 "the installer succeeds for this checkout, against scratch folders"
    # Offline, so the start never moves this checkout; the run ends by itself.
    out="$(watch launcher -Link "$programs_w\\Irreden.lnk" -UpProcess IRLauncher -UpSeconds 5 \
        -Environment "IRREDEN_OFFLINE=1;FLEET_RUN_DEFAULT_TIMEOUT=20" -TimeoutSeconds 1800)"
    show "$out"
    summary="$(grep '^summary ' <<< "$out")"
    # The counter has to find the launcher before its count means anything.
    assert_contains "$summary" " up=1 " "the counter finds the launcher's window in the start"
    assert_contains "$summary" "summary consoles=0 " "starting the launcher opens no console window"
    check "once the launcher is up, its window is the only one of the start for 5 s" \
        held_up "$summary"
    log="$(cat "$TMPROOT/real/Install"/start-*.log 2>/dev/null | tr -d '\r')"
    reported="$(grep -m1 -o 'Application id: [^ ]*' <<< "$log" | cut -d' ' -f3)"
    link="$(helper -Mode ReadLink -Link "$programs_w\\Irreden.lnk")"
    assert_eq "$reported" "$(field application_id "$link")" \
        "the launcher reports the application id its shortcut carries"
}

onscreen_cases() {
    local mode="${IR_LAUNCHER_SHORTCUT_ONSCREEN:-}"
    case "$mode" in
        "")
            echo "note: the on-screen cases did not run (IR_LAUNCHER_SHORTCUT_ONSCREEN=stub|launcher|all)"
            return 0
            ;;
        stub|launcher|all) ;;
        *)
            bad "IR_LAUNCHER_SHORTCUT_ONSCREEN is stub, launcher or all"
            return 0
            ;;
    esac
    if [[ "$INSTALLED" -ne 1 ]]; then
        bad "the on-screen cases have an installed starter to run"
        return 0
    fi
    counter_sees_a_console || return 0
    up_check_controls
    [[ "$mode" == launcher ]] || stub_cases
    [[ "$mode" == stub ]] || launcher_case
}

icon_cases
if windows_ready; then
    installer_cases
    cmd_cases
    executable_cases
    onscreen_cases
fi

summarize "launcher shortcut tests"
