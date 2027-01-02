#!/usr/bin/env bash
# Tests for setup-windows.sh's pane-git prerequisite.
#
# setup-windows.sh runs in MSYS2 bash, whose own `git` is MSYS2's pacman git;
# the agent panes run Git Bash and resolve Git for Windows' git. The fixture
# models that split: the MSYS2-side `git` stub on PATH is new (2.46.0), while
# the fake Git Bash resolves whatever the pane fixture puts first — including
# a `~/.bashrc` that prepends an older git, the documented Windows .bashrc
# shape. Setup must grade the pane's git through fleet-pr-overlap's floor and
# stop before cloning, writing config, or editing ~/.bashrc.
#
# Hermetic: a sandbox copy of setup-windows.sh (+ fleet-pr-overlap dependencies), a temp
# HOME and FLEET_CLONE, and stubs for every prerequisite tool.

set -uo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
source "$SCRIPT_DIR/lib_assert.sh"

SETUP_SRC="$SCRIPT_DIR/../setup-windows.sh"
OVERLAP_SRC="$SCRIPT_DIR/../fleet-pr-overlap"
PIN_CHECKER_SRC="$SCRIPT_DIR/../../../cmake/ir_clang_format_pin.cmake"
for subject in "$SETUP_SRC" "$OVERLAP_SRC" "$PIN_CHECKER_SRC"; do
    if [[ ! -f "$subject" ]]; then
        echo "SKIP: subject not found: $subject" >&2
        exit 3
    fi
done

TMPROOT="$(mktemp -d "${TMPDIR:-/tmp}/setup-windows-git.XXXXXX")"
cleanup() { rm -rf "$TMPROOT"; }
trap cleanup EXIT
REAL_BASH="$BASH"

STUB="$TMPROOT/stub-bin"
MSYS_GIT_LOG="$TMPROOT/msys-git.log"
mkdir -p "$STUB"
for tool in tmux jq claude pgrep ruff; do
    printf '#!/usr/bin/env bash\nexit 0\n' > "$STUB/$tool"
done
printf '#!/usr/bin/env bash\necho MINGW64_NT-10.0-19045\n' > "$STUB/uname"
cat > "$STUB/git" <<EOF
#!/usr/bin/env bash
printf '%s\n' "\$*" >> "$MSYS_GIT_LOG"
[[ "\${1:-}" == "--version" ]] && echo "git version 2.46.0"
exit 0
EOF
chmod +x "$STUB"/*

# The soft-dependency fixture: PATH is exactly $BARE, $PYBIN and $CMAKEBIN, so a
# host ruff, clang-format or py can't leak in. $BARE holds the prerequisite stubs
# minus ruff, a symlink farm of the real tools the script runs, and pacman/pipx
# stubs that log every call (pacman exits $STUB_PACMAN_RC). $PYBIN holds the
# python.org launcher stub alone, so a case can run without one: it logs its
# call, exits $STUB_PY_RC, and leaves a logging Scripts/python.exe in the
# environment it was asked to make. $CMAKEBIN holds the host's own cmake alone,
# because setup grades an environment with the clone's pin checker; it is told
# the host is Windows, as the uname stub tells setup, and exits $STUB_CMAKE_RC
# when a case sets one.
BARE="$TMPROOT/bare-bin"
PYBIN="$TMPROOT/py-bin"
CMAKEBIN="$TMPROOT/cmake-bin"
INSTALL_LOG="$TMPROOT/install.log"
PYTHON_ABS="$(command -v python3)"
mkdir -p "$BARE"
for tool in tmux jq claude pgrep git uname; do cp "$STUB/$tool" "$BARE/$tool"; done
for tool in cat chmod dirname grep head mkdir sed tr; do ln -s "$(command -v "$tool")" "$BARE/$tool"; done
ln -s "$REAL_BASH" "$BARE/bash"
cat > "$BARE/pacman" <<EOF
#!$REAL_BASH
printf 'pacman %s\n' "\$*" >> "$INSTALL_LOG"
exit "\${STUB_PACMAN_RC:-0}"
EOF
cat > "$BARE/pipx" <<EOF
#!$REAL_BASH
printf 'pipx %s\n' "\$*" >> "$INSTALL_LOG"
exit 0
EOF
mkdir -p "$PYBIN"
cat > "$PYBIN/py" <<STUB
#!$REAL_BASH
printf 'py %s\n' "\$*" >> "$INSTALL_LOG"
[[ "\${STUB_PY_RC:-0}" == 0 ]] || exit "\$STUB_PY_RC"
venv="\${@: -1}"
mkdir -p "\$venv/Scripts"
{
    echo '#!$REAL_BASH'
    echo 'printf "venv-python %s\n" "\$*" >> "$INSTALL_LOG"'
} > "\$venv/Scripts/python.exe"
chmod +x "\$venv/Scripts/python.exe"
STUB
chmod +x "$BARE/pacman" "$BARE/pipx" "$PYBIN/py"
mkdir -p "$CMAKEBIN"
if CMAKE_ABS="$(command -v cmake)"; then
    cat > "$CMAKEBIN/cmake" <<EOF
#!$REAL_BASH
[[ -z "\${STUB_CMAKE_RC:-}" ]] || exit "\$STUB_CMAKE_RC"
exec "$CMAKE_ABS" -DCMAKE_HOST_WIN32=1 "\$@"
EOF
    chmod +x "$CMAKEBIN/cmake"
fi

# make_git <dir> <version-output> — a pane-side git that only answers --version.
make_git() {
    mkdir -p "$1"
    printf '#!%s\n[[ "${1:-}" == "--version" ]] && echo "%s"\nexit 0\n' "$REAL_BASH" "$2" > "$1/git"
    chmod +x "$1/git"
}

# A fake Git Bash: runs the probe script (its last argument) under the real
# bash with PATH limited to the pane fixture's bin dir, the way a pane's
# login shell sees Git for Windows first.
make_git_bash() {  # make_git_bash <path> <pane-bin>
    mkdir -p "$(dirname "$1")"
    cat > "$1" <<EOF
#!$REAL_BASH
script="\${@: -1}"
PATH="$2" exec "$REAL_BASH" --norc --noprofile -c "\$script"
EOF
    chmod +x "$1"
}

# run_case <name> [--no-overlap] [--floor X.Y] [--bare [--no-py | --no-cmake] | --over-host]
#          [--codex-lookup <file>] [VAR=val...] -- <setup args...>
# --over-host puts the launcher and cmake stubs ahead of the host's PATH, for a
# case that needs no tool to be missing: native Windows cannot run the symlink
# farm --bare is made of.
# --codex-lookup stages <file> as the Codex lookup in place of the real one.
# FLEET_CODEX_BIN names a file that does not exist unless a case sets it, so
# no case finds, or starts, a Codex CLI installed on the host.
run_case() {
    local name="$1"; shift
    local sandbox="$TMPROOT/$name" copy_overlap=1 floor="" path="$STUB:$PATH" envs=()
    local codex_lookup=""
    while [[ $# -gt 0 && "$1" != "--" ]]; do
        case "$1" in
            --no-overlap) copy_overlap=0 ;;
            --codex-lookup) codex_lookup="$2"; shift ;;
            --bare) path="$BARE:$PYBIN:$CMAKEBIN"; envs+=("FLEET_SETUP_PYTHON=$PYTHON_ABS") ;;
            --no-py) path="$BARE:$CMAKEBIN" ;;
            --no-cmake) path="$BARE:$PYBIN" ;;
            --over-host) path="$PYBIN:$CMAKEBIN:$STUB:$PATH" ;;
            --floor) floor="$2"; shift ;;
            *) envs+=("$1") ;;
        esac
        shift
    done
    shift
    mkdir -p "$sandbox/scripts" "$sandbox/home"
    cp "$SETUP_SRC" "$sandbox/scripts/setup-windows.sh"
    if (( copy_overlap )); then
        cp "$OVERLAP_SRC" "$sandbox/scripts/fleet-pr-overlap"
        cp "$SCRIPT_DIR/../fleet_blocked_by.py" "$sandbox/scripts/fleet_blocked_by.py"
        cp "$SCRIPT_DIR/../fleet_branch_match.py" "$sandbox/scripts/fleet_branch_match.py"
        cp "$SCRIPT_DIR"/../fleet_{github,gh_fallback,github_identity,label_guard,runtime,launch_admission,decline,codex_usage,codex_host}.py "$sandbox/scripts/"
        cp "$SCRIPT_DIR/../fleet_trust.py" "$sandbox/scripts/fleet_trust.py"
        [[ -n "$codex_lookup" ]] && cp "$codex_lookup" "$sandbox/scripts/fleet_codex_host.py"
        # perl, not `sed -i`: BSD sed takes the expression as a backup suffix
        # and leaves the floor unchanged, so the floor cases pass vacuously.
        [[ -n "$floor" ]] && FLOOR="$floor" perl -pi -e \
            's/^MERGE_TREE_MIN_VERSION = .*/MERGE_TREE_MIN_VERSION = "$ENV{FLOOR}"/' \
            "$sandbox/scripts/fleet-pr-overlap"
    fi
    [[ -f "$TMPROOT/bashrc.$name" ]] && cp "$TMPROOT/bashrc.$name" "$sandbox/home/.bashrc"
    : > "$MSYS_GIT_LOG"
    : > "$INSTALL_LOG"
    OUT="$(env PATH="$path" HOME="$sandbox/home" FLEET_CLONE="$sandbox/clone" \
        FLEET_GIT_BASH="$sandbox/git-bash/bin/bash.exe" FLEET_CODEX_BIN="$sandbox/no-codex" \
        ${envs[@]+"${envs[@]}"} \
        "$REAL_BASH" "$sandbox/scripts/setup-windows.sh" "$@" 2>&1 | tr -d '\r')"
    RC=$?
    SANDBOX="$sandbox"
}

assert_no_mutation() {  # assert_no_mutation <label> <bashrc-before-or-empty>
    local label="$1" before="$2" after=""
    [[ -f "$SANDBOX/home/.bashrc" ]] && after="$(cat "$SANDBOX/home/.bashrc")"
    assert_eq "$after" "$before" "$label: ~/.bashrc untouched"
    [[ ! -e "$SANDBOX/home/.fleet" && ! -e "$SANDBOX/home/.config" ]] \
        && ok "$label: no fleet-up.conf / host.toml written" || bad "$label: config written"
    [[ ! -e "$SANDBOX/clone" ]] && ok "$label: no clone created" || bad "$label: clone dir created"
    assert_absent "$(cat "$MSYS_GIT_LOG")" "clone" "$label: no git clone"
    assert_absent "$(cat "$MSYS_GIT_LOG")" "fetch" "$label: no git fetch"
}

PANE_NEW="$TMPROOT/pane-new"   # what Git Bash finds before ~/.bashrc
PANE_OLD="$TMPROOT/pane-old"   # what ~/.bashrc puts first
make_git "$PANE_NEW" "git version 2.46.0.windows.1"
make_git "$PANE_OLD" "git version 2.34.1.windows.1"
OLD_RC="export PATH=\"$PANE_OLD:\$PATH\""

echo "1. the incident host: MSYS2 git new, pane git 2.34.1.windows.1 via ~/.bashrc"
printf '%s\n' "$OLD_RC" > "$TMPROOT/bashrc.too_old"
make_git_bash "$TMPROOT/too_old/git-bash/bin/bash.exe" "$PANE_NEW"
run_case too_old --
[[ "$RC" != "0" ]] && ok "setup exits non-zero" || bad "setup accepted the incident host (rc=0)"
assert_contains "$OUT" "$PANE_OLD/git" "names the pane git binary"
assert_contains "$OUT" "2.34.1.windows.1" "names the installed pane version"
assert_contains "$OUT" ">= 2.38" "names the floor"
assert_contains "$OUT" "Update Git for Windows" "remedy: update Git for Windows"
assert_absent "$OUT" "2.46.0" "does not grade the MSYS2 git"
assert_no_mutation "too_old" "$OLD_RC"

echo "2. pane git at the floor passes --check without writing"
make_git "$TMPROOT/pane-floor" "git version 2.38.0.windows.1"
printf '%s\n' "export PATH=\"$TMPROOT/pane-floor:\$PATH\"" > "$TMPROOT/bashrc.at_floor"
make_git_bash "$TMPROOT/at_floor/git-bash/bin/bash.exe" "$PANE_NEW"
run_case at_floor -- --check
assert_eq "$RC" "0" "setup --check exits 0"
assert_contains "$OUT" "ok: pane git git version 2.38.0.windows.1" "reports the pane git it graded"
assert_contains "$OUT" "nothing written" "--check says it wrote nothing"
assert_no_mutation "at_floor" "export PATH=\"$TMPROOT/pane-floor:\$PATH\""

echo "3. distinct prerequisite diagnostics"
make_git_bash "$TMPROOT/no_python/git-bash/bin/bash.exe" "$PANE_NEW"
run_case no_python FLEET_SETUP_PYTHON=ir-no-such-python -- --check
[[ "$RC" != "0" ]] && ok "missing python: non-zero" || bad "missing python: rc=0"
assert_contains "$OUT" "MISSING: ir-no-such-python" "missing python is named"
assert_no_mutation "no_python" ""

make_git_bash "$TMPROOT/no_overlap/git-bash/bin/bash.exe" "$PANE_NEW"
run_case no_overlap --no-overlap -- --check
[[ "$RC" != "0" ]] && ok "missing overlap script: non-zero" || bad "missing overlap script: rc=0"
assert_contains "$OUT" "fleet-pr-overlap — run setup-windows.sh from a full engine checkout" \
    "missing overlap script is named"

run_case no_git_bash --
[[ "$RC" != "0" ]] && ok "missing Git Bash: non-zero" || bad "missing Git Bash: rc=0"
assert_contains "$OUT" "MISSING: Git Bash at" "missing Git Bash is named"
assert_no_mutation "no_git_bash" ""

mkdir -p "$TMPROOT/pane-empty"
make_git_bash "$TMPROOT/no_pane_git/git-bash/bin/bash.exe" "$TMPROOT/pane-empty"
run_case no_pane_git --
[[ "$RC" != "0" ]] && ok "missing pane git: non-zero" || bad "missing pane git: rc=0"
assert_contains "$OUT" "MISSING: git on the Git Bash PATH" "missing pane git is named"
assert_no_mutation "no_pane_git" ""

make_git "$TMPROOT/pane-garbled" "not a version string"
make_git_bash "$TMPROOT/unreadable/git-bash/bin/bash.exe" "$TMPROOT/pane-garbled"
run_case unreadable --
[[ "$RC" != "0" ]] && ok "unreadable version: non-zero" || bad "unreadable version: rc=0"
assert_contains "$OUT" "could not read the pane git version" "unreadable version is its own diagnostic"
assert_contains "$OUT" "not a version string" "unreadable diagnostic quotes the reading"
assert_absent "$OUT" "an old git" "unreadable is not reported as too old"
assert_no_mutation "unreadable" ""

echo "4. the floor has one owner"
assert_eq "$(grep -c '2\.38' "$SETUP_SRC")" "0" "setup-windows.sh carries no copy of the floor"
printf '%s\n' "$OLD_RC" > "$TMPROOT/bashrc.lowered_floor"
make_git_bash "$TMPROOT/lowered_floor/git-bash/bin/bash.exe" "$PANE_NEW"
run_case lowered_floor --floor 2.30 -- --check
assert_eq "$RC" "0" "lowering fleet-pr-overlap's floor admits 2.34.1 — setup reads the floor from it"
make_git_bash "$TMPROOT/raised_floor/git-bash/bin/bash.exe" "$PANE_NEW"
printf '%s\n' "export PATH=\"$TMPROOT/pane-floor:\$PATH\"" > "$TMPROOT/bashrc.raised_floor"
run_case raised_floor --floor 2.40 -- --check
[[ "$RC" != "0" ]] && ok "raising the floor rejects 2.38.0 — same single owner" || bad "raised floor ignored"
assert_contains "$OUT" ">= 2.40" "the printed floor follows fleet-pr-overlap"

echo "5. soft dependencies install only after every check, never under --check"
printf '%s\n' "$OLD_RC" > "$TMPROOT/bashrc.soft_too_old"
make_git_bash "$TMPROOT/soft_too_old/git-bash/bin/bash.exe" "$PANE_NEW"
run_case soft_too_old --bare --
[[ "$RC" != "0" ]] && ok "missing soft tools + old pane git: non-zero" || bad "old pane git accepted (rc=0)"
assert_contains "$OUT" "missing (soft): ruff" "missing ruff is reported"
assert_contains "$OUT" "not checked (soft): pinned clang-format" \
    "with no clone to read the pin from, the formatter is reported unchecked"
assert_eq "$(cat "$INSTALL_LOG")" "" "rejected host: no installer ran"
assert_no_mutation "soft_too_old" "$OLD_RC"

make_git_bash "$TMPROOT/soft_check/git-bash/bin/bash.exe" "$PANE_NEW"
run_case soft_check --bare -- --check
assert_eq "$RC" "0" "missing soft tools: --check exits 0"
assert_contains "$OUT" "nothing written" "--check says it wrote nothing"
assert_eq "$(cat "$INSTALL_LOG")" "" "--check: no installer ran"
assert_no_mutation "soft_check" ""

# seed_pin_file <case> — the stub git clones nothing, so the pin file the
# environment installs from, and the checker that reads it, are put where the
# clone would hold them.
seed_pin_file() {
    mkdir -p "$TMPROOT/$1/clone/cmake"
    echo "clang-format==99.0.0" > "$TMPROOT/$1/clone/requirements-dev.txt"
    cp "$PIN_CHECKER_SRC" "$TMPROOT/$1/clone/cmake/"
}

# seed_formatter <case> <version, or "broken"> [<layout>] — a formatter in the
# case's developer environment. A broken one fails the way a console-script
# launcher does once its interpreter has been replaced.
seed_formatter() {
    local bin="$TMPROOT/$1/home/.venvs/irreden-dev/${3:-Scripts/clang-format.exe}"
    mkdir -p "$(dirname "$bin")"
    if [[ "$2" == broken ]]; then
        printf '#!%s\necho "ModuleNotFoundError: clang_format" >&2\nexit 1\n' "$REAL_BASH" > "$bin"
    else
        printf '#!%s\necho "clang-format version %s"\n' "$REAL_BASH" "$2" > "$bin"
    fi
    chmod +x "$bin"
}

make_git_bash "$TMPROOT/soft_install/git-bash/bin/bash.exe" "$PANE_NEW"
seed_pin_file soft_install
run_case soft_install --bare FLEET_CPU_BUDGET=8 FLEET_ROLES=pool-1 --
assert_eq "$RC" "0" "full run with missing soft tools exits 0"
assert_contains "$(cat "$INSTALL_LOG")" "pacman -S --needed --noconfirm mingw-w64-x86_64-ruff" \
    "full run installs ruff via pacman"
assert_absent "$(cat "$INSTALL_LOG")" "clang-tools-extra" \
    "the MSYS2 clang-format, which the pin refuses, is not installed"
assert_contains "$(cat "$INSTALL_LOG")" "py -3 -m venv --clear $SANDBOX/home/.venvs/irreden-dev" \
    "full run rebuilds the environment with the python.org interpreter"
assert_contains "$(cat "$INSTALL_LOG")" \
    "venv-python -m pip install --quiet -r $SANDBOX/clone/requirements-dev.txt" \
    "and installs the clone's pins with the environment's own interpreter"
assert_contains "$OUT" "ok: installed the pinned clang-format and ruff" "the install is reported"
clone_line="$(printf '%s\n' "$OUT" | grep -n 'Fleet clone at' | cut -d: -f1)"
pinned_line="$(printf '%s\n' "$OUT" | grep -n 'installed the pinned clang-format' | cut -d: -f1)"
[[ -n "$clone_line" && -n "$pinned_line" ]] && (( clone_line < pinned_line )) \
    && ok "the pinned install follows the clone, which holds the pin file" \
    || bad "pinned install not after the clone (clone line '$clone_line', install line '$pinned_line')"
assert_absent "$(cat "$INSTALL_LOG")" "pipx" "pacman success: no pipx fallback"
gate_line="$(printf '%s\n' "$OUT" | grep -n 'ok: pane git' | cut -d: -f1)"
install_line="$(printf '%s\n' "$OUT" | grep -n 'installed ruff via pacman' | cut -d: -f1)"
[[ -n "$gate_line" && -n "$install_line" ]] && (( gate_line < install_line )) \
    && ok "the install follows the pane-git gate" \
    || bad "install not after the gate (gate line '$gate_line', install line '$install_line')"

make_git_bash "$TMPROOT/soft_pipx/git-bash/bin/bash.exe" "$PANE_NEW"
run_case soft_pipx --bare STUB_PACMAN_RC=1 FLEET_CPU_BUDGET=8 FLEET_ROLES=pool-1 --
assert_eq "$RC" "0" "pacman failing: full run still exits 0"
assert_contains "$(cat "$INSTALL_LOG")" "pipx install ruff" "pacman failing: ruff falls back to pipx"
assert_contains "$OUT" "installed ruff via pipx" "pipx install is reported"

if [[ -n "$CMAKE_ABS" ]]; then
    make_git_bash "$TMPROOT/pinned_present/git-bash/bin/bash.exe" "$PANE_NEW"
    seed_pin_file pinned_present
    seed_formatter pinned_present 99.0.0
    run_case pinned_present --bare FLEET_CPU_BUDGET=8 FLEET_ROLES=pool-1 --
    assert_eq "$RC" "0" "a formatter that matches the clone's pin: full run exits 0"
    assert_contains "$OUT" "ok: pinned clang-format" "the environment's formatter is reported ready"
    assert_absent "$(cat "$INSTALL_LOG")" "py -3" "and the environment is not rebuilt"

    # assert_rebuilt <case> <what is wrong> [VAR=val...] — a full run over the
    # case's seeded environment does not call it ready, and replaces it.
    assert_rebuilt() {
        local name="$1" label="$2"; shift 2
        make_git_bash "$TMPROOT/$name/git-bash/bin/bash.exe" "$PANE_NEW"
        seed_pin_file "$name"
        run_case "$name" --bare FLEET_CPU_BUDGET=8 FLEET_ROLES=pool-1 "$@" --
        assert_eq "$RC" "0" "$label: full run exits 0"
        assert_absent "$OUT" "ok: pinned clang-format" "$label: not reported ready"
        assert_contains "$(cat "$INSTALL_LOG")" \
            "py -3 -m venv --clear $SANDBOX/home/.venvs/irreden-dev" "$label: the environment is rebuilt"
    }
    seed_formatter pinned_broken broken
    assert_rebuilt pinned_broken "a launcher that cannot start"
    seed_formatter pinned_stale 98.7.6
    assert_rebuilt pinned_stale "a formatter at another version"
    seed_formatter pinned_shadowed 99.0.0
    seed_formatter pinned_shadowed 98.7.6 bin/clang-format.exe
    assert_rebuilt pinned_shadowed "a stale formatter in the layout a format run tries first"
    seed_formatter pinned_override broken
    seed_formatter pinned_override 99.0.0 elsewhere/clang-format
    assert_rebuilt pinned_override "a matching CLANG_FORMAT_BIN beside a broken launcher" \
        "CLANG_FORMAT_BIN=$TMPROOT/pinned_override/home/.venvs/irreden-dev/elsewhere/clang-format"

    make_git_bash "$TMPROOT/pinned_check/git-bash/bin/bash.exe" "$PANE_NEW"
    seed_pin_file pinned_check
    seed_formatter pinned_check broken
    tree_listing() { (cd "$TMPROOT/pinned_check" && find home clone | sort && cat home/.venvs/irreden-dev/Scripts/*); }
    tree_before="$(tree_listing)"
    run_case pinned_check --bare -- --check
    assert_eq "$RC" "0" "a launcher that cannot start: --check exits 0"
    assert_contains "$OUT" "missing or unusable (soft): pinned clang-format" "--check reports the formatter as unusable"
    assert_eq "$(cat "$INSTALL_LOG")" "" "--check over a broken launcher: no installer ran"
    assert_eq "$(tree_listing)" "$tree_before" "--check: home and clone are left as they were"
else
    echo "SKIP: the cases that grade a formatter need cmake, which runs the pin checker" >&2
fi

# assert_kept <case> <why there is no verdict> <run_case args...> — a full run
# over the case's seeded clone and environment (a usable formatter, unless the
# case seeded its own) claims nothing about the environment and leaves every
# file of it in place.
assert_kept() {
    local name="$1" label="$2" before; shift 2
    make_git_bash "$TMPROOT/$name/git-bash/bin/bash.exe" "$PANE_NEW"
    [[ -d "$TMPROOT/$name/home/.venvs" ]] || seed_formatter "$name" 99.0.0
    venv_listing() { (cd "$TMPROOT/$name/home/.venvs" && find . | sort && cat irreden-dev/Scripts/*); }
    before="$(venv_listing)"
    run_case "$name" "$@" FLEET_CPU_BUDGET=8 FLEET_ROLES=pool-1 --
    assert_eq "$RC" "0" "$label: full run exits 0"
    assert_contains "$OUT" "not checked (soft): pinned clang-format" "$label: reported unchecked"
    assert_contains "$OUT" "WARN: left as it is" "$label: says the environment was left"
    assert_absent "$OUT" "ok: pinned clang-format" "$label: not reported ready"
    assert_absent "$(cat "$INSTALL_LOG")" "py -3" "$label: the environment is not rebuilt"
    assert_eq "$(venv_listing)" "$before" "$label: its files are left as they were"
}
seed_pin_file ungraded_no_cmake
assert_kept ungraded_no_cmake "no cmake" --bare --no-cmake
seed_pin_file ungraded_broken_cmake
assert_kept ungraded_broken_cmake "a cmake that cannot start" --over-host STUB_CMAKE_RC=127
seed_pin_file ungraded_no_checker
rm "$TMPROOT/ungraded_no_checker/clone/cmake/ir_clang_format_pin.cmake"
assert_kept ungraded_no_checker "a clone with no pin checker" --over-host
seed_pin_file ungraded_bad_pin
echo "clang-format==" > "$TMPROOT/ungraded_bad_pin/clone/requirements-dev.txt"
assert_kept ungraded_bad_pin "a pin with no version" --over-host
seed_pin_file ungraded_only_ruff
echo "clang-format==" > "$TMPROOT/ungraded_only_ruff/clone/requirements-dev.txt"
seed_formatter ungraded_only_ruff 99.0.0 Scripts/ruff.exe
assert_kept ungraded_only_ruff "a pin with no version, and tools but no formatter" --over-host
seed_pin_file ungraded_bad_checker
echo 'message(FATAL_ERROR "unrelated")' > "$TMPROOT/ungraded_bad_checker/clone/cmake/ir_clang_format_pin.cmake"
assert_kept ungraded_bad_checker "a checker that fails on its own account" --over-host

make_git_bash "$TMPROOT/ungraded_no_env/git-bash/bin/bash.exe" "$PANE_NEW"
seed_pin_file ungraded_no_env
run_case ungraded_no_env --bare --no-cmake FLEET_CPU_BUDGET=8 FLEET_ROLES=pool-1 --
assert_eq "$RC" "0" "no cmake and no environment: full run exits 0"
assert_contains "$OUT" "ok: installed the pinned clang-format and ruff" \
    "no cmake and no environment: there is nothing to lose, so the tools are installed"

make_git_bash "$TMPROOT/pinned_failed/git-bash/bin/bash.exe" "$PANE_NEW"
seed_pin_file pinned_failed
run_case pinned_failed --bare STUB_PY_RC=1 FLEET_CPU_BUDGET=8 FLEET_ROLES=pool-1 --
assert_eq "$RC" "0" "the python.org interpreter failing: full run still exits 0"
assert_contains "$OUT" "WARN: pinned tools not installed" "a failed install warns"
assert_absent "$(cat "$INSTALL_LOG")" "venv-python" "and pip is not run in an environment that was not made"

make_git_bash "$TMPROOT/pinned_no_clone/git-bash/bin/bash.exe" "$PANE_NEW"
run_case pinned_no_clone --bare FLEET_CPU_BUDGET=8 FLEET_ROLES=pool-1 --
assert_eq "$RC" "0" "no pin file in the clone: full run still exits 0"
assert_contains "$OUT" "requirements-dev.txt not found" "the missing pin file is named"
assert_absent "$(cat "$INSTALL_LOG")" "py -3" "and no environment is made without it"

make_git_bash "$TMPROOT/pinned_no_py/git-bash/bin/bash.exe" "$PANE_NEW"
seed_pin_file pinned_no_py
run_case pinned_no_py --bare --no-py FLEET_CPU_BUDGET=8 FLEET_ROLES=pool-1 --
assert_eq "$RC" "0" "no python.org interpreter: full run still exits 0"
assert_contains "$OUT" "they need the python.org interpreter (py)" "the host is told what to install"
assert_absent "$OUT" "installed the pinned clang-format" "and no install is claimed"

case "$(uname -s)" in
    MINGW*|MSYS*|CYGWIN*)
        # CMake cannot launch the bash stubs above on native Windows, where
        # every environment they seed reads as unusable. The real formatter
        # and a file that is no program stand in, against this tree's own pin.
        # shellcheck source=lib_clang_format_pin.sh
        source "$SCRIPT_DIR/lib_clang_format_pin.sh"
        ENGINE_ROOT="$(cd "$SCRIPT_DIR/../../.." && pwd)"
        if resolve_pinned_clang_format "$ENGINE_ROOT"; then
            for name in native_ready native_broken; do
                make_git_bash "$TMPROOT/$name/git-bash/bin/bash.exe" "$PANE_NEW"
                mkdir -p "$TMPROOT/$name/home/.venvs/irreden-dev/Scripts"
            done
            cp "$CF_BIN" "$TMPROOT/native_ready/home/.venvs/irreden-dev/Scripts/clang-format.exe"
            : > "$TMPROOT/native_broken/home/.venvs/irreden-dev/Scripts/clang-format.exe"
            run_case native_ready "FLEET_CLONE=$ENGINE_ROOT" -- --check
            assert_eq "$RC" "0" "native Windows, the pinned formatter: --check exits 0"
            assert_contains "$OUT" "ok: pinned clang-format" "native Windows: it is reported ready"
            run_case native_broken "FLEET_CLONE=$ENGINE_ROOT" -- --check
            assert_eq "$RC" "0" "native Windows, a launcher that cannot start: --check exits 0"
            assert_contains "$OUT" "missing or unusable (soft): pinned clang-format" \
                "native Windows: it is reported unusable"
            assert_absent "$OUT" "ok: pinned clang-format" "native Windows: and not as ready"
        else
            echo "SKIP: the native-Windows formatter cases need the pinned clang-format — $CF_SKIP_REASON" >&2
        fi
        ;;
esac

echo "6. usage"
run_case bad_arg -- --bogus
assert_eq "$RC" "2" "an unknown argument is a usage error"

echo "7. the Codex CLI is started only when the lookup judged it"
# The version query runs the CLI as the fleet user. CODEX_CLI records every
# start; LOOKUP stands in for fleet_codex_host.py and answers --executable
# alone, with the status, path and reason a case gives it. It prints the path
# whatever the status, which the real lookup never does: setup must go by the
# status. The real one's statuses are pinned in test_fleet_codex_host.py.
CODEX_CLI="$TMPROOT/codex-cli/codex"
CODEX_LOG="$TMPROOT/codex-cli.log"
mkdir -p "$(dirname "$CODEX_CLI")"
cat > "$CODEX_CLI" <<EOF
#!$REAL_BASH
printf '%s\n' "\$*" >> "$CODEX_LOG"
echo "codex-cli 9.9.9-test"
EOF
chmod +x "$CODEX_CLI"
LOOKUP="$TMPROOT/stand-in-lookup.py"
cat > "$LOOKUP" <<'EOF'
import os
import sys


def codex_argv0(environ=None):
    """The name setup's other tools import from the module this stands in for."""
    raise AssertionError("a setup case resolved a Codex CLI to start")


if __name__ == "__main__":
    if sys.argv[1:] != ["--executable"]:
        sys.exit(f"stand-in lookup: unexpected arguments {sys.argv[1:]}")
    status = int(os.environ["STUB_LOOKUP_STATUS"])
    print(os.environ["STUB_LOOKUP_PATH"])
    if status == 2:
        print(os.environ["STUB_LOOKUP_REASON"], file=sys.stderr)
    sys.exit(status)
EOF
codex_starts() { grep -c . "$CODEX_LOG" || true; }
REFUSAL="fleet_codex_host: the Codex CLI would run as the fleet user, and another Windows account can change it; this CLI was not started"

run_codex_case() {  # run_codex_case <name> <lookup status>
    make_git_bash "$TMPROOT/$1/git-bash/bin/bash.exe" "$PANE_NEW"
    : > "$CODEX_LOG"
    run_case "$1" --codex-lookup "$LOOKUP" "STUB_LOOKUP_STATUS=$2" \
        "STUB_LOOKUP_PATH=$CODEX_CLI" "STUB_LOOKUP_REASON=$REFUSAL" -- --check
}

run_codex_case codex_judged 0
assert_eq "$RC" "0" "a judged CLI: --check exits 0"
assert_contains "$OUT" "ok: codex (codex-cli 9.9.9-test, " "a judged CLI: its version is reported"
assert_eq "$(cat "$CODEX_LOG")" "--version" "a judged CLI: started once, for its version"

run_codex_case codex_refused 2
assert_eq "$RC" "0" "a refused CLI: --check exits 0, Codex is optional"
assert_eq "$(codex_starts)" "0" "a refused CLI: never started"
assert_contains "$OUT" "WARN: codex is installed, and this host will not start it" \
    "a refused CLI: the refusal is reported"
assert_contains "$OUT" "$REFUSAL" "a refused CLI: the lookup's reason is shown"
assert_absent "$OUT" "ok: codex" "a refused CLI: not reported ready"
assert_absent "$OUT" "codex-cli 9.9.9-test" "a refused CLI: no version was read"

run_codex_case codex_absent 1
assert_eq "$RC" "0" "no CLI: --check exits 0"
assert_eq "$(codex_starts)" "0" "no CLI: nothing started, whatever the lookup printed"
assert_contains "$OUT" "note: codex not found" "no CLI: reported as not found"

# A lookup that cannot run at all is neither a judged CLI nor a refusal.
run_codex_case codex_crashed 70
assert_eq "$(codex_starts)" "0" "a lookup that failed: nothing started"
assert_contains "$OUT" "note: codex not found" "a lookup that failed: reported as not found"

# The real lookup. Off Windows a CLI is started as found. Where the lookup's
# own Python is a Windows one it reads access lists, so the CLI is first opened
# to every account: a setup that started what was merely found would start it.
make_git_bash "$TMPROOT/codex_real/git-bash/bin/bash.exe" "$PANE_NEW"
: > "$CODEX_LOG"
if [[ "$(python3 -c 'import os; print(os.name)' | tr -d '\r')" == nt ]]; then
    python3 -c 'import subprocess, sys
subprocess.run(["icacls", sys.argv[1], "/grant", "*S-1-1-0:(M)"], check=True,
               capture_output=True, timeout=30)' "$(cygpath -w "$CODEX_CLI")"
    run_case codex_real "FLEET_CODEX_BIN=$CODEX_CLI" -- --check
    assert_eq "$(codex_starts)" "0" "the real lookup, a CLI every account can change: never started"
    assert_contains "$OUT" "this CLI was not started" "the real lookup: its reason is shown"
    # WD is how an access list spells "every account".
    [[ "$OUT" =~ \((.*,\ )?WD(,\ .*)?\)\;\ this\ CLI\ was\ not\ started ]] \
        && ok "the real lookup: the account that can change it is named" \
        || bad "the real lookup: the account that can change it is not named"
    assert_absent "$OUT" "ok: codex" "the real lookup: the CLI is not reported ready"
else
    run_case codex_real "FLEET_CODEX_BIN=$CODEX_CLI" -- --check
    assert_contains "$OUT" "ok: codex (codex-cli 9.9.9-test, $CODEX_CLI)" \
        "the real lookup, off Windows: the CLI it found is reported"
    assert_eq "$(cat "$CODEX_LOG")" "--version" "the real lookup, off Windows: one start"
fi

make_git_bash "$TMPROOT/codex_none/git-bash/bin/bash.exe" "$PANE_NEW"
: > "$CODEX_LOG"
run_case codex_none -- --check
assert_contains "$OUT" "note: codex not found" "the real lookup, no CLI installed: not found"
assert_eq "$(codex_starts)" "0" "the real lookup, no CLI installed: nothing started"

summarize "setup-windows pane-git prerequisite tests"
