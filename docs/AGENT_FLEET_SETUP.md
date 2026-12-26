# Parallel-agent workflow: external setup checklist

This is the list of things **you** (the user) need to do once, outside
the repo, to run the parallel-agent workflow described in the top-level
`CLAUDE.md`. Nothing in the repo can set these up for you — they're
environment, auth, and process.

Work through the list top-to-bottom. Each step is independent unless
noted.

## Fleet environment: tmux on WSL2, macOS, or native Windows

The parallel-agent fleet runs inside **tmux**, on one of three hosts:

- **WSL2 Ubuntu 24.04 on your Windows PC** — Linux shell, `linux-debug`
  CMake preset, OpenGL backend. Builds in `~/src/IrredenEngine` on the
  WSL ext4 filesystem.
- **macOS native (Apple Silicon or Intel)** — macOS shell, `macos-debug`
  CMake preset, Metal backend. Builds in `~/src/IrredenEngine` on the
  Mac filesystem.
- **native Windows (MSYS2 bash + tmux)** — `windows-debug` CMake preset,
  OpenGL backend, host key `windows`; the engine's ship platform. Setup
  is one-shot via `scripts/fleet/setup-windows.sh` — see §1c. (This host
  is the exception to the "no `cmd.exe` wrappers" note below: builds wrap
  `cmake` in a `cmd.exe` PATH fix to dodge the `cc1plus` crash, applied
  automatically by `ir-build`/`fleet-build`.)

You can run the fleet on any of these hosts (or several at once, for
parallel parity work — see step 11 and the `backend-parity` skill). The
hosts are independent clones of the engine repo; they share code through
`origin/master` on GitHub.

Why tmux-on-unix either way:

- One shell environment per agent, no `cmd.exe /c "set PATH=...`"
  wrappers around every build command.
- tmux gives a stable, nameable session you can attach/detach from
  multiple terminals and that survives you closing the terminal app.
- Both WSL ext4 and macOS APFS are fast enough to host five concurrent
  CMake builds — unlike `/mnt/c`, which would bottleneck the fleet on
  filesystem I/O.
- Making all three platforms (Linux/WSL, macOS, Windows) work is a
  first-class goal for the engine. Running the fleet from WSL matures
  the Linux path; running it from macOS matures the Metal path; the
  Windows-native clone remains the ship-it authority. See "Cross-
  platform parity" in [`docs/agents/FLEET.md`](agents/FLEET.md) and the `backend-parity`
  skill at `.claude/skills/backend-parity/SKILL.md`.

The existing Windows-native clone at
`C:/Users/<account>/VSCODE_PROJECTS/repos/IrredenEngine` stays — you'll
keep using it for VSCode-native work, validating Windows builds, and
anything that needs the MSYS2 mingw64 toolchain directly. The WSL
clone and the macOS clone are **separate** checkouts with **separate**
build trees; they share history only via `origin/master`.

### Which host for which work

- **Linux / Metal parity.** Use whichever host *lacks* the feature
  you're porting. GLSL → MSL port needs macOS; MSL → GLSL port needs
  WSL or Windows. See the `backend-parity` skill.
- **Routine issue-queue work.** Either host works, whichever is in front
  of you. Tasks are tagged `fleet:opus` / `fleet:sonnet` on the GitHub
  issue; the fleet picks the right model automatically.
- **Tests, docs, mechanical refactors.** Either host. Sonnet-fleet
  workers on either side.
- **MIDI-dependent demos.** Run from the Windows-native clone — MIDI
  hardware forwarding is unreliable under WSLg and requires extra
  setup on macOS (see step 11).
- **Frame-timing / profiling.** Prefer macOS native or Windows native
  over WSL for timing-sensitive work. WSLg adds a small compositor
  latency that muddies "why is this frame 4 ms slower" experiments.

---

## 1a. WSL2 + Ubuntu + base tooling (Windows host)

*Skip to §1b if you're setting up the fleet on macOS instead.*

If WSL2 isn't already installed, from an elevated PowerShell on the
Windows host:

```powershell
wsl --install -d Ubuntu-24.04
```

This installs WSL2 (if needed) and Ubuntu 24.04 LTS. Reboot when asked.
On first launch, Ubuntu asks for a username + password — use the same
handle you use for git (this becomes the Linux account the fleet runs
under).

After the install, confirm it's WSL2 and not WSL1:

```powershell
wsl -l -v
```

`VERSION` should read `2`. If it says `1`, convert:

```powershell
wsl --set-version Ubuntu-24.04 2
```

### Inside WSL, install the base toolchain

Open an Ubuntu shell (Start → Ubuntu, or `wsl -d Ubuntu-24.04` from
PowerShell) and install everything the fleet needs in one shot:

```bash
sudo apt update && sudo apt upgrade -y
sudo apt install -y \
    build-essential gcc-13 g++-13 cmake ninja-build pkg-config git \
    curl wget unzip \
    tmux \
    libgl1-mesa-dev libglu1-mesa-dev xorg-dev \
    libasound2-dev libpulse-dev libjack-jackd2-dev \
    libavcodec-dev libavformat-dev libavutil-dev libswscale-dev \
    libavdevice-dev libavfilter-dev \
    ffmpeg patchelf \
    clang-format clang-tidy \
    python3 python3-venv
```

Notes on what these give you:

- `build-essential gcc-13 g++-13` — the engine is C++23, so you need
  gcc ≥ 13. Ubuntu 24.04 ships gcc 13 as `g++-13`; confirm with
  `g++-13 --version`. If you want it to be the default `g++`, run
  `sudo update-alternatives --install /usr/bin/g++ g++ /usr/bin/g++-13 100`.
- `cmake ninja-build pkg-config` — build system and config tools.
  Ubuntu 24.04 ships CMake ≥ 3.28, which is what the preset needs.
- Xorg dev headers — GLFW, built X11-only on Linux, needs these at build
  time even though most rendering dependencies are fetched via `FetchContent`.
- `libasound2-dev libpulse-dev libjack-jackd2-dev` — RtAudio on Linux
  uses ALSA / Pulse / JACK; the audio CMakeLists checks for these.
- `libav*-dev` — FFmpeg development headers for the video subsystem
  (see `engine/video/CLAUDE.md`). Found via `pkg-config`.
- `ffmpeg` — the CLI binary, separate from the `-dev` headers above;
  `scripts/fleet/fleet-clip` (the `attach-screenshots` skill's clip step)
  shells out to it.
- `patchelf` — the `<target>Package` targets write each bundled library's
  `$ORIGIN` runpath with it, and fail without it.
- `clang-format clang-tidy` — clang-tidy backs the `lint` target. The
  distro clang-format is not the version CI gates on, and the format
  targets refuse it: once the engine is cloned, install the pinned
  `requirements-dev.txt` into `~/.venvs/irreden-dev` (`python3-venv` above is
  what allows that under PEP 668), where the format targets look —
  `docs/agents/BUILD.md` §"Pinned development tools" has the command.

### Configure git inside WSL

```bash
git config --global user.name  "Evin Killian"
git config --global user.email "<same email you use for GitHub>"
git config --global init.defaultBranch master
git config --global pull.rebase false
```

### Clone the engine into the WSL filesystem (not /mnt/c!)

```bash
mkdir -p ~/src && cd ~/src
git clone git@github.com:jakildev/IrredenEngine.git
cd IrredenEngine
```

`~/src/IrredenEngine` is the canonical fleet clone path used in the
rest of this document. If you pick a different path, substitute it
everywhere below.

**Do not** clone into `/mnt/c/Users/<account>/...`. The `/mnt/c` reflector
is slow enough for CMake configure + git status that the fleet will be
bottlenecked on filesystem I/O. Keep fleet state on the WSL-native
ext4 volume.

If you haven't set up an SSH key for GitHub in WSL yet, do that now:

```bash
ssh-keygen -t ed25519 -C "<email>"
cat ~/.ssh/id_ed25519.pub   # paste into github.com/settings/keys
ssh -T git@github.com       # should greet you
```

---

## 1b. macOS + Homebrew + base tooling (macOS host)

*Skip this section if you're setting up the fleet on WSL instead.*

### Install Xcode Command Line Tools

The Metal backend needs Apple's SDK + `clang++` + `xcrun metal`. The
full Xcode.app isn't required, but the Command Line Tools are:

```bash
xcode-select --install
```

If it's already installed, `xcode-select -p` prints a path like
`/Library/Developer/CommandLineTools` and you can skip this. If you
intend to step-debug Metal shaders in Instruments or use Xcode's
GPU frame capture, install the full Xcode.app too.

### Install Homebrew (if you don't have it)

```bash
/bin/bash -c "$(curl -fsSL https://raw.githubusercontent.com/Homebrew/install/HEAD/install.sh)"
```

Follow the post-install prompt to add brew to your shell's PATH
(`/opt/homebrew/bin/brew shellenv` on Apple Silicon, `/usr/local/bin`
on Intel).

### Install the base toolchain

```bash
brew update
brew install \
    cmake ninja pkg-config git \
    tmux \
    ffmpeg \
    clang-format clang-tidy \
    node
```

Notes on what these give you:

- `cmake ninja pkg-config` — build system and config tools. Homebrew
  ships CMake ≥ 3.28, which is what the preset needs.
- `ffmpeg` — provides the development headers + dylibs used by
  `engine/video/`. On macOS the video subsystem finds FFmpeg via
  `pkg-config`, same as on Linux. This same package also installs the
  `ffmpeg` CLI binary `scripts/fleet/fleet-clip` (the `attach-screenshots`
  skill's clip step) shells out to — nothing extra to install.
- `clang-format clang-tidy` — clang-tidy backs the `lint` target.
  Neither Homebrew clang-format is the version CI gates on (configure
  prefers the `llvm` keg's, which lags), and the format targets refuse
  both: once the engine is cloned, install the pinned
  `requirements-dev.txt` into `~/.venvs/irreden-dev`, where the format
  targets look — `docs/agents/BUILD.md` §"Pinned development tools" has the
  command.
- `node` — for npm-installing Claude Code later. Skip if you prefer
  nvm (`brew install nvm` and run its post-install instructions).
- The Metal backend itself doesn't need any brew packages; it links
  against Apple's system `Metal.framework`, `MetalKit.framework`,
  `Foundation.framework`, `AppKit.framework`, and `QuartzCore.framework`,
  all of which come with the CLT.

RtAudio / RtMidi are pulled by `FetchContent` and compile against
macOS's CoreAudio / CoreMIDI frameworks directly — no brew packages
required.

### Configure git on the Mac

```bash
git config --global user.name  "Evin Killian"
git config --global user.email "<same email you use for GitHub>"
git config --global init.defaultBranch master
git config --global pull.rebase false
```

### Clone the engine

```bash
mkdir -p ~/src && cd ~/src
git clone git@github.com:jakildev/IrredenEngine.git
cd IrredenEngine
```

`~/src/IrredenEngine` is the canonical fleet clone path on macOS too
(same as WSL). Keeping the path identical means the tmux `fleet-up`
helper script (step 5) works on both hosts without modification.

If you haven't set up an SSH key for GitHub on this Mac yet:

```bash
ssh-keygen -t ed25519 -C "<email>"
pbcopy < ~/.ssh/id_ed25519.pub   # paste into github.com/settings/keys
ssh -T git@github.com            # should greet you
```

---

## 1c. native-Windows + MSYS2 + base tooling (Windows host)

*Skip this section if you're setting up the fleet on WSL (§1a) or macOS
(§1b) instead.*

The native-Windows fleet runs from an **MSYS2 bash** shell (that's where
`tmux` lives), builds with the `windows-debug` preset (MSYS2 mingw64 GCC,
OpenGL), and derives the host key `windows`. It keeps the engine's ship
platform continuously built and smoked. Claude Code's Bash tool inside
each agent pane is **Git Bash**, which shares `$HOME` with MSYS2 (see the
HOME note below), so the fleet's `~/.fleet` state is common to the
orchestrator (MSYS2) and the panes (Git Bash).

> **Not PowerShell.** `fleet-up`, `tmux`, and every `fleet-*` script are
> bash. Launch the fleet from an MSYS2 shell — never PowerShell or
> `cmd.exe`.

### Install the toolchain

Install [MSYS2](https://www.msys2.org/), then from an **MSYS2 MINGW64**
shell:

```bash
pacman -Syu                       # then reopen the shell if it asks
pacman -S --needed tmux \
    mingw-w64-x86_64-toolchain \  # gcc/g++ >= 13 — the windows-debug compiler
    mingw-w64-x86_64-gh \         # GitHub CLI
    mingw-w64-x86_64-python \     # fleet python helpers (scout, reconcile)
    mingw-w64-x86_64-jq \         # JSON — must be the mingw build (see note below)
    mingw-w64-x86_64-ffmpeg       # DLLs at C:\msys64\mingw64\bin (BUILD.md) + the
                                   # ffmpeg CLI scripts/fleet/fleet-clip shells out to
```

Install separately on the **Windows** side: **Git for Windows** (the
`git` the panes use), **Node.js** (for Claude Code), **CMake** (the
`windows-debug` preset uses the Windows CMake), and **Claude Code**
itself (`claude`, installed to `~/.local/bin`). These add themselves to
the *Windows* PATH, which MSYS2 does not inherit by default — see PATH
below.

### ⚠ Unify `$HOME` (MSYS2 ↔ Git Bash)

By default MSYS2 sets `$HOME` to `/c/msys64/home/<user>` while Git Bash
uses your Windows profile `/c/Users/<user>`. The fleet's shared-state
design **requires they match** — otherwise the orchestrator and the
agent panes read different `~/.fleet` (split-brain claims / usage-gate).
Point MSYS2 at the Windows profile by editing
`/c/msys64/etc/nsswitch.conf`:

```
db_home: windows cygwin desc     # was: db_home: cygwin desc
```

Open a fresh MSYS2 shell and confirm `echo $HOME` prints
`/c/Users/<user>` — the same value Git Bash reports.

### PATH (MSYS2 doesn't inherit the Windows user PATH)

`setup-windows.sh` (below) puts `scripts/fleet` and `engine/tools/bin` on
PATH via `~/.bashrc`. But the base MSYS2 PATH does **not** include the
dirs where `git`, `node`, `cmake`, `claude` (Windows side) or `gh`,
`python3`, the mingw64 toolchain (MSYS2 mingw64) live, so add them too
(adjust to your install paths):

```bash
cat >> ~/.bashrc <<'EOF'
export PATH="/c/msys64/mingw64/bin:/c/Program Files/Git/cmd:/c/Program Files/nodejs:/c/Program Files/CMake/bin:$HOME/.local/bin:$PATH"
EOF
```

`tmux` comes from MSYS2's `/usr/bin` (already on the base PATH) and only
the orchestrator needs it. **`jq` must be the mingw build**
(`mingw-w64-x86_64-jq`, in `mingw64/bin`), *not* the MSYS `jq` in
`/usr/bin`: the agent panes run their Bash tool as **Git Bash**, whose
PATH includes `mingw64/bin` (via the line above) but not the MSYS
`/usr/bin`. An MSYS-only `jq` works for the orchestrator but the agents
hit `jq: command not found`.

### Run the setup script

`scripts/fleet/setup-windows.sh` is the one-shot, idempotent installer:
it clones the engine to `$HOME/src/IrredenEngine` (or fetches if already
present), writes `~/.fleet/fleet-up.conf` and `~/.config/irreden/host.toml`
sized for the box, puts the fleet tool dirs on PATH, and creates the
worktrees off `origin/master`. With the python.org launcher `py` on PATH it
also installs the pinned `requirements-dev.txt` into `~/.venvs/irreden-dev`,
where the format targets look, replacing an environment whose clang-format
does not run or does not match the pin and leaving one it cannot check (no
working `cmake`, or no readable pin); the MSYS2 `python3` cannot install it, and the
MSYS2 clang-format is not the version the format targets accept
(`docs/agents/BUILD.md` §"Pinned development tools"). To get the script
itself, clone the repo first if you haven't already:

```bash
git clone https://github.com/jakildev/IrredenEngine.git "$HOME/src/IrredenEngine"
```

Then run the setup script from an MSYS2 bash shell (idempotent — safe to
re-run if the clone already exists):

```bash
bash "$HOME/src/IrredenEngine/scripts/fleet/setup-windows.sh"
source ~/.bashrc                  # pick up PATH + HOME changes
```

Verify everything resolves from a fresh MSYS2 shell:

```bash
echo "$HOME"                                          # /c/Users/<user>
for t in git gh jq tmux claude node python3 cmake fleet-up; do command -v "$t"; done
fleet-claim host                                      # prints: windows
```

### Build the host tree once

```bash
cd "$HOME/src/IrredenEngine"
cmake --preset windows-debug
fleet-build --target IRShapeDebug
```

The native-Windows build needs a `cc1plus` PATH fix (Git's older mingw
runtime DLLs must not shadow MSYS2's); `fleet-build` / `ir-build` apply
it automatically, so prefer them over a raw `cmake --build` (which can
crash `cc1plus` silently with no output). See
[`docs/agents/BUILD.md`](agents/BUILD.md) "Windows-native build" for the
root-cause writeup.

### tmux prefix

`setup-windows.sh` does not install a `~/.tmux.conf`, so the prefix is
the tmux default **`Ctrl+b`** (detach = `Ctrl+b` then `d`). For the
`Ctrl+a` remap + mouse the rest of this doc assumes, drop in the
`~/.tmux.conf` from §5a.

### Running Windows as a satellite host

The usual shape for the ship-platform box: the Linux/macOS fleet does
the merging, reviewing, and unpinned queue work; Windows runs only what
needs Windows — `fleet:needs-windows-smoke`, tasks filed with
`**Host:** windows`, and `fleet:needs-gl-host` work with no finer OS pin
(the Metal fleet refuses it) — and its architect panes are your interactive
sessions for game development and MIDI work (which needs native hardware
access anyway). That is one launch flag
([`FLEET-CROSS-HOST-SMOKE.md`](agents/FLEET-CROSS-HOST-SMOKE.md)
§ "Satellite host profile"), from an MSYS2 bash shell (tmux lives there):

```bash
fleet-up --satellite live   # smoke + **Host:** windows + GL-host tasks only; architects up
fleet-health                # `host profile: satellite`; `roles=smoke-worker worker pinned-only=1` on the config line
fleet-down                  # when you want the box quiet
```

Optional, in `~/.fleet/fleet-up.conf`: `FLEET_CONCURRENCY_WORKER=1` and
`FLEET_CONCURRENCY_SMOKE_WORKER=1` to keep the box small, the two profile
knobs themselves to make every plain `fleet-up` a satellite launch, and —
when another host already polls GitHub for the account — `follower` in
`~/.config/irreden/host.toml` (§"Cross-device polling" in the conf
sample).

The architect panes know the profile (they read
`~/.fleet/state/host-profile`): plan engine and game work in them as
usual, and they file anything that does not need Windows out to the
primary fleet, pinning `**Host:** windows` only when it does. Cue
`/platform-catchup` from an architect pane when the smoke backlog has
piled up while the fleet was down; the smoke-worker lane clears new
labels one PR at a time while it is up. Smoke runs need a logged-in
desktop session — a locked screen still has a display, a signed-out one
does not (`Discovered 0 display monitors` is the ENV-FAIL symptom).

---

## 2. GitHub CLI install + auth

Required for the `commit-and-push` and `review-pr` skills.

**On WSL (Ubuntu):** install via the official GitHub apt repo so you
get a current version:

```bash
(type -p wget >/dev/null || sudo apt install wget -y) && \
sudo mkdir -p -m 755 /etc/apt/keyrings && \
wget -qO- https://cli.github.com/packages/githubcli-archive-keyring.gpg \
    | sudo tee /etc/apt/keyrings/githubcli-archive-keyring.gpg > /dev/null && \
sudo chmod go+r /etc/apt/keyrings/githubcli-archive-keyring.gpg && \
echo "deb [arch=$(dpkg --print-architecture) signed-by=/etc/apt/keyrings/githubcli-archive-keyring.gpg] https://cli.github.com/packages stable main" \
    | sudo tee /etc/apt/sources.list.d/github-cli.list > /dev/null && \
sudo apt update && \
sudo apt install gh -y
```

**On macOS:** one-liner via Homebrew:

```bash
brew install gh
```

**Both hosts — verify and auth:**

```bash
gh --version
gh auth login
```

Pick **GitHub.com → SSH → Upload existing key (or use the one you just
made) → Login with a web browser**. On WSL the browser opens on the
Windows host via WSLg (transparent on Windows 11 and recent Windows
10). On macOS it opens in your default browser directly. If either
browser flow fails, pick "paste a one-time code" and open the URL
manually.

Scopes you need: `repo`, `read:org`, `workflow`. Verify with:

```bash
gh auth status
```

The output should list those scopes under "Token scopes".

---

## 3. Install Claude Code

On WSL, Claude Code lives inside the WSL distro (not on the Windows
side). On macOS, it lives on the Mac directly. Either way, the install
path is essentially the same:

**Via npm** (simplest if you already have Node):

```bash
# WSL: install Node.js 20 LTS via nvm if you don't have it
curl -o- https://raw.githubusercontent.com/nvm-sh/nvm/v0.40.1/install.sh | bash
# (close and reopen your shell so nvm is on PATH)
nvm install 20 && nvm use 20

# macOS: node came from `brew install node` in §1b, so this just works.

# Both hosts: install Claude Code
npm install -g @anthropic-ai/claude-code
claude --version
```

**Via the install script** (if you prefer not to manage Node): follow
whatever install path is current on the Claude Code docs for Linux /
macOS.

From inside any worktree, you start a session with plain `claude`. The
Bash tool inside that session is the host's native Unix shell — no
`cmd.exe` wrapping, no PATH workarounds on either platform.

---

## 4. Permanent worktrees for the agent fleet

The existing `.claude/worktrees/` on the Windows-native clone are
ephemeral, created ad-hoc by the old workflow. For the fleet, create
named worktrees **inside the host clone you're running on**
(`~/src/IrredenEngine` on either WSL or macOS) and reuse them across
sessions. If you plan to run the fleet on both WSL and macOS, each
clone gets its own independent set of worktrees — they don't share.

The standard setup — a generic pane pool plus the pinned architects:

| Worktree            | Repo   | Model  | Role                                                |
|---------------------|--------|--------|-----------------------------------------------------|
| `opus-architect`    | engine | Fable  | Core engine work, ECS/render/audio. Stand-by.       |
| `pool-1` … `pool-9` | engine | per dispatch | Generic pane pool — any transient role (worker, reviewers, merger, smoke, epic-steward, design-answerer), routed by the dispatcher; each role's share reserved by its `FLEET_CONCURRENCY_<ROLE>` cap (elastic by default — every launch leaves a free pane for each other pending under-cap role, so a role at cap still takes the panes none of them needs; `FLEET_CAP_MODE=strict` makes caps hard ceilings) |
| `game-architect`    | game   | Fable  | Game-side architect / stand-by, cross-repo aware    |

The architect and pool worktrees live in
`~/src/IrredenEngine/.claude/worktrees/`. Each pool worktree also has a
same-basename game twin at
`~/src/IrredenEngine/creations/game/.claude/worktrees/pool-<N>` (the
pane cd's over for game tasks), and `game-architect` lives inside the
game repo, because the game is its own git repo with its own PR
namespace.

> **Note:** `fleet-up` also creates `queue-manager` and
> `queue-manager-ingest` worktrees as scratch terminals for manual
> ingestion work (no LLM agent runs in them). They appear in
> `git worktree list` but are not fleet panes.

You don't have to create these by hand — `fleet-up` (described in §5)
creates any missing worktrees on first run. The manual `git worktree
add` commands below are documented for completeness, in case you want
to bootstrap by hand or recover from a broken state.

Each worktree needs its own seed branch — git refuses to check out
`master` in a second worktree while the main clone still has it
checked out, so we create each worktree on a `fleet/<name>` branch
that starts from `origin/master`. The seed branch is just a parking
spot; `fleet-up` resets it to a fresh `claude/<name>-scratch` branch
on every invocation, and `start-next-task` will move it onto a real
`claude/<area>-<topic>` branch as soon as a task starts.

Manual bootstrap (only if `fleet-up` won't be doing it):

```bash
cd ~/src/IrredenEngine
git fetch origin master

git worktree add -b fleet/opus-architect  .claude/worktrees/opus-architect  origin/master
for n in 1 2 3 4 5 6 7 8 9; do
    git worktree add -b "fleet/pool-$n" ".claude/worktrees/pool-$n" origin/master
done

cd ~/src/IrredenEngine/creations/game
git fetch origin master
git worktree add -b fleet/game-architect  .claude/worktrees/game-architect  origin/master
for n in 1 2 3 4 5 6 7 8 9; do
    git worktree add -b "fleet/game-pool-$n" ".claude/worktrees/pool-$n" origin/master
done
```

Verify:

```bash
git worktree list
```

You should see the main clone on `master` plus ten engine worktrees
(`opus-architect`, `pool-1` … `pool-9`) each on their own `fleet/*`
seed branch, plus the `game-architect` and game-twin `pool-*`
worktrees under `creations/game/` if the game repo is present. The
`fleet/` prefix keeps these distinct from `claude/<area>-<topic>`
agent branches so `gh pr list` and branch-completion never confuse
them.

These worktrees live forever. Each agent session opens the worktree
it wants and the `start-next-task` skill creates a fresh
`claude/<area>-<topic>` branch off `origin/master` inside it after
each PR, so the worktree is reused but the branch name changes each
task. The initial `fleet/<role>` seed branches stay in `git branch`
output as harmless markers of which worktree exists — if you ever
want to remove a worktree entirely, `git worktree remove <path> &&
git branch -D fleet/<role>`.

**Common first-run error:** if you see `fatal: 'master' is already
checked out at '<main clone>'`, you ran `git worktree add <path>
master` (checking out the `master` branch directly) instead of
`git worktree add -b fleet/<role> <path> origin/master` (creating a
new seed branch starting from `origin/master`). Fix by using the
`-b` form above.

You can delete the old ephemeral worktrees (`adoring-gates`,
`goofy-jones`, `vectorized-sauteeing-yeti`) from the Windows-native
clone once this PR merges — they were from the bootstrap phase and have
no persistent role in the fleet.

---

## 5. tmux session layout

tmux is how you keep all the fleet agents visible and
attachable/detachable from one terminal, on either host. The `fleet-up`
script creates **one tmux session** named `fleet` with **two windows**
— `fleet` (3×3 agent grid) and `ops` (meta panes for merger, scratch
terminals, etc.) — and auto-launches `claude` in each agent pane with
the matching **role slash command**.

**Key terminology:** in tmux a *window* fills the whole terminal (only
one shows at a time); a *pane* is a split inside a window. The fleet
uses a `fleet` window (3×3 agent grid) and an `ops` window for meta
panes; each window contains multiple panes so you can see related
agents simultaneously. The default tmux prefix is `C-b` (Ctrl+B); the config
below remaps it to `C-a` (Ctrl+A) which is easier to reach. **`C-a`
means hold Control, press A.**

On macOS, if you want `pbcopy`/`pbpaste` to work inside tmux, also
`brew install reattach-to-user-namespace` — otherwise the tmux config
below works identically on both hosts.

### Step 5a — `~/.tmux.conf`

First-time setup: drop a minimal `~/.tmux.conf` that makes prefix
`C-a` and gives you mouse scroll:

```bash
cat > ~/.tmux.conf <<'EOF'
set -g prefix C-a
unbind C-b
bind C-a send-prefix
set -g mouse on
set -g history-limit 20000
set -g base-index 1
setw -g pane-base-index 1
set -g status-right "#(whoami)@#H | %Y-%m-%d %H:%M"
EOF
```

### Step 5b — role slash commands at `~/.claude/commands/`

Each pane in the fleet runs `claude` with a role-specific slash command
as its initial prompt. The role files live at:

- `~/.claude/commands/role-opus-architect.md`
- `~/.claude/commands/role-worker.md`
- `~/.claude/commands/role-sonnet-reviewer.md`
- `~/.claude/commands/role-opus-reviewer.md`
- `~/.claude/commands/role-merger.md`
- `~/.claude/commands/role-game-architect.md`

Each one is a markdown file with frontmatter that Claude Code
auto-discovers and exposes as a slash command (`/role-opus-architect`,
etc.). Inside Claude, typing the command at the prompt is the same as
the agent receiving that command's body as instructions.

The same files are also checked into the repos for version control:
- engine: `.claude/commands/role-*.md` (everything except game-architect)
- game: `.claude/commands/role-game-architect.md`

Treat the in-repo copies as the source of truth and the user-level
copies (`~/.claude/commands/`) as the runtime cache. `scripts/fleet/install.sh`
(described in §5c) creates `~/.claude/commands/role-*.md` as **symlinks**
into the repo copies — edit the repo file, commit, and every machine
that has run `install.sh` picks up the new version on its next `git pull`.
Re-running `install.sh` is only required when a role file is **added**
or **removed**, not when an existing one is edited.

### Step 5c — `scripts/fleet/install.sh` and `fleet-up`

The fleet launcher and its installer live in the engine repo under
[`scripts/fleet/`](../scripts/fleet/). Two files:

- **`scripts/fleet/fleet-up`** — the launcher. Does four things in
  order:
  1. Ensures all worktrees exist (creates any that are missing).
  2. Resets each worktree to a fresh branch off `origin/master`,
     skipping any that have uncommitted changes.
  3. Creates the tmux session with two windows (fleet + ops).
  4. In each agent pane, runs `claude --model <m> "/role-<role> <mode>"`
     with the appropriate model and role. Default mode is `dry-run`;
     pass `live` to skip dry-run.
- **`scripts/fleet/install.sh`** — the one-time per-machine installer.
  Symlinks `scripts/fleet/fleet-up` into `~/bin/fleet-up` and symlinks
  each `.claude/commands/role-*.md` into `~/.claude/commands/`. Picks
  up `creations/game/.claude/commands/role-game-architect.md` too if
  the game repo is cloned. Also installs shell completions and, for zsh,
  idempotently appends a marked block to `~/.zshrc` that sources
  `~/.zsh/completions/irreden-fleet.zsh` when zsh is likely in use (macOS,
  login shell `zsh`, or existing `~/.zshrc`); skipped on typical bash-only
  Linux so `~/.zshrc` is not created spuriously. Use `--no-zshrc` or
  `IRREDEN_INSTALL_SKIP_ZSHRC=1` to skip editing `~/.zshrc` anyway (e.g. CI).
  See `install.sh --help`.

First-time setup on this machine:

```bash
cd ~/src/IrredenEngine
scripts/fleet/install.sh
```

If the installer warns that `~/bin` is not on PATH, add the line it
prints to your shell startup file (`~/.zprofile` for zsh,
`~/.bash_profile` for bash) and open a new terminal.

Because `install.sh` uses symlinks, a subsequent `git pull` on the
engine repo is enough to update both `fleet-up` and the role slash
commands on every machine — you only need to re-run `install.sh` when
a new role file is **added** to the repo (or an existing one deleted).

### Step 5d — daily ritual

```bash
fleet-up                # creates the session, prepares worktrees, launches claude in each pane
tmux attach -t fleet    # attach to it
```

By default `fleet-up` starts every agent in **dry-run mode**. Each
agent runs its startup actions (fetch, reads the fleet state cache,
lists open PRs and the issue queue, prints a summary) and then
**stands by** for explicit human instruction. This is the safe default — no work happens until you
authorize it.

When you've validated everything looks healthy, promote a pane to its
normal loop by typing in it:

> exit dry-run mode and begin your normal loop

You can also start the whole fleet in live mode from the get-go:

```bash
fleet-up live           # all panes go straight to their normal loop
```

Don't do that until you've successfully run `fleet-up dry-run` end to
end at least once on this machine.

### Tmux navigation cheat sheet

Prefix is `C-a` (Ctrl+A). To send a command, hold Control, press A,
release, then press the next key.

| Binding             | Effect                                            |
|---------------------|---------------------------------------------------|
| `C-a d`             | detach (leaves session running)                   |
| `C-a` then arrow    | move focus between panes                          |
| `C-a o`             | cycle panes                                       |
| `C-a z`             | zoom/unzoom current pane (fullscreen toggle)      |
| `C-a space`         | cycle pane layouts (tiled / even-horizontal / …)  |
| `C-a %`             | split pane vertical                               |
| `C-a "`             | split pane horizontal                             |
| `C-a {` / `C-a }`   | swap current pane with prev/next                  |
| `C-a x`             | kill current pane (confirms)                      |
| `C-a [`             | enter scroll/copy mode (`q` to exit)              |
| `C-a ?`             | list all bindings                                 |
| mouse               | click focuses, drag borders resizes, wheel scrolls |

Reattach after a detach: `tmux attach -t fleet`.

### Persistence across reboots (optional)

tmux sessions die when the WSL distro shuts down. If you want the
fleet layout to survive a Windows reboot, install `tmux-resurrect`
(and optionally `tmux-continuum` for auto-save):

```bash
git clone https://github.com/tmux-plugins/tpm ~/.tmux/plugins/tpm
cat >> ~/.tmux.conf <<'EOF'

# plugins
set -g @plugin 'tmux-plugins/tpm'
set -g @plugin 'tmux-plugins/tmux-resurrect'
set -g @plugin 'tmux-plugins/tmux-continuum'
set -g @continuum-restore 'on'
run '~/.tmux/plugins/tpm/tpm'
EOF
```

Then inside a tmux session press `C-a I` (capital I) to install plugins.
tmux-resurrect will save your session layout and tmux-continuum will
reload it automatically when you run `tmux` again after a reboot.

---

## 6. Model defaults per worktree

In Claude Code, each session can run on a different model. When you
start a session against a worktree, set the model to match the role in
the table above. Inside a running session you can still switch with
`/model`, but starting on the right model avoids burning Opus budget
on routine work.

Practical rule:

- **Opus budget is precious.** Reserve it for the worktrees named
  `opus-*` and for cases where a Sonnet session hits something subtle
  (escalate with `/model opus`).
- **Sonnet is the fleet.** Let sonnet-named worktrees run unattended
  on `fleet:sonnet`-labeled issues and first-pass reviews. Docs passes,
  test generation, mechanical refactors all go here.

[`docs/agents/FLEET.md`](agents/FLEET.md) "Model split" has the full rules.
Issues are labeled `fleet:opus` or `fleet:sonnet` to route work to
the right model tier.

---

## 7. `settings.json` — permissions and allowlist

The repo now ships a project-level allowlist at
[`.claude/settings.json`](../.claude/settings.json) which Claude Code
auto-loads for every session opened against any worktree under the
repo. **No manual setup required on a fresh clone** — it just works.

Coverage (the same one all fleet roles need to run unattended in
`--print` mode without a human to approve permission prompts):

- `Bash(git:*)` and `Bash(gh:*)` — broad allow with explicit deny for
  force-push / `gh pr merge` / branch deletion / `git push origin :*`
  etc.
- `Bash(cmake --build:*)`, `make`, `ninja`, `ctest` — build/test only.
  `cmake --preset` is excluded so agents don't re-configure the build
  tree out from under you.
- All `fleet-*` scripts.
- `python3`, `node`, `npm` for tooling.
- Read-only / safe shell utilities (`ls`, `cat`, `grep`, `find`,
  `mkdir`, `cp`, `mv`, `chmod`, `mktemp`, `jq`, …).
- `Edit`, `Write`, `Read` — file operations on every path. The bare
  tool name is deliberate: Claude Code reads `Edit(*)` as "working
  directories only" and warns about it at startup.
- `WebFetch(domain:github.com)` and friends — for skill flows that
  pull PR/issue context over HTTPS.
- `pkill -f fleet-*` — scoped so agents can restart fleet daemons but
  can't kill arbitrary processes.

Hard-denied (so even broad `Bash(git:*)` can't accidentally trigger):
`gh pr merge:*`, `git push --force[--with-lease]:*`, `git push -f:*`,
`git push --delete:*`, `git push origin :*` (branch-delete syntax),
`git reset --hard:*`, `git clean -fd[x]:*`, `git branch -D master|main`,
`rm -rf /*`, `rm -rf ~*`, `rm -rf .git*`, `rm -rf .claude/worktrees*`,
`sudo:*`, `apt[-get]:*`, `dpkg:*`. The fleet's hard rule "agents never
use sudo" is enforced at the permission layer, not just role docs.

### Personal overrides

The committed file intentionally omits anything user-specific:
- No `additionalDirectories` (those have absolute paths and vary per
  host).
- No `theme`, `defaultMode`, or other personal preferences.

Per-worktree `.claude/settings.local.json` is auto-created by Claude
Code on first session in a worktree and is the right place for those.
Settings cascade is **user → project → local with allow/deny arrays
merging (union)**, so you can add personal items at either level
without touching the committed file.

### Why the broad `Bash(git:*)` / `Bash(gh:*)` allow

The fleet's worker and reviewer roles run in
`claude --print --output-format stream-json` (non-interactive). Any
permission prompt in that mode auto-denies, so a narrow allowlist
that misses one command (e.g. `gh issue edit --add-label` or
`fleet-claim claim`) silently stalls a whole role. Broad-allow +
targeted-deny avoids the
maintenance burden of enumerating every command path each role
might take, while still hard-blocking the actually-dangerous ones.

If your security posture wants tighter rules, override at the
worktree-local level with a narrower set, or set
`permissions.defaultMode: "default"` in your user settings to force
human confirmation on anything not explicitly listed.

---

## 8. `creations/game/` and private repos — decide ownership

Your `creations/game/` (and any other private creation) is gitignored
in the engine repo. You have three options:

1. **Keep private creations fully local.** Agents that want to work on
   them must do so from the main worktree only, because the git
   worktrees won't have the directory. Simplest but limits parallelism
   inside a private creation.
2. **Make each private creation its own git repo.** Nest a separate
   `.git` inside `creations/game/` (or use a submodule). Then the
   private creation has its own worktrees, its own issue queue, its own
   `commit-and-push` and `review-pr` skills, its own PR workflow. This
   is the scalable option.
3. **Un-gitignore** `creations/game/` in the engine repo. Not
   recommended — mixes public engine and private game history in one
   repo.

Recommended: **option 2**, with the private repo following the same
parallel-agent pattern (its own `CLAUDE.md`, issue queue, skills). The
engine-level skills in `.claude/skills/` are already written generically
so they apply inside a private creation's subtree too, but a private
creation can override any of them by shipping its own `.claude/skills/`
under its own directory.

On either WSL or macOS, keep private-creation clones on the host's
native filesystem (e.g. `~/src/IrredenGame`). On WSL specifically,
never use `/mnt/c` — I/O there is slow enough to bottleneck the
fleet.

---

## 9. Reviewer-worktree workflow

The reviewer agents (`sonnet-reviewer`, `opus-reviewer`) need to
frequently `gh pr checkout <N>`. That requires the reviewer worktree to
be on a throwaway branch so `gh pr checkout` can replace it without
protesting.

### Basic setup

Before starting a reviewer session (in whichever pool worktree the
review runs — `pool-5` here as the example):

```bash
git -C ~/src/IrredenEngine/.claude/worktrees/pool-5 checkout -B claude/pool-5-scratch origin/master
```

Then inside the session you can `gh pr checkout 42`, review, post the
comment, and re-park for the next PR with
`git -C ~/src/IrredenEngine/.claude/worktrees/pool-5 checkout -B claude/pool-5-scratch origin/master`
— always through the explicit `-C` worktree path, never a bare
`git checkout -B`: the agent shell's cwd persists across commands, and
a reset that resolves against a drifted cwd parks the scratch branch in
a shared MAIN clone (the game clone got frozen this way twice; see
`docs/agents/REVIEWER-PROTOCOL.md` § "Scratch reset & main-clone cwd
discipline").

Don't commit or push from a reviewer worktree. The `review-pr` skill
enforces this, but a human reviewer should know too.

### Reviewer-loop pattern (poll-and-review while you're offline)

The whole point of a fleet is that author and reviewer agents can have
a back-and-forth while you're AFK. That requires the reviewer agent to
keep checking for new PRs on its own, not wait for you to type "review
PR 42" each time.

**Primary approach — `/loop` via `fleet-babysit` (what the fleet uses).**
`fleet-up` launches each reviewer with `fleet-babysit` and a loop
interval. In live mode, `fleet-babysit` wraps the role invocation in
Claude's built-in `/loop` skill:

```text
# What fleet-babysit runs under the hood:
claude --model sonnet "/loop 10m /role-sonnet-reviewer"
claude --model opus  "/loop 30m /role-opus-reviewer"
```

Each `/loop` fire re-invokes the full role — the agent fetches PR
lists, reviews candidates, and exits cleanly. The `/loop` driver
handles the interval between fires. `fleet-babysit` handles crash
recovery and rate-limit backoff around the outer session.

Benefits over the old self-managed sleep and tmux-timer approaches:
- Consistent scheduling across all polling agents
- Claude-runtime-managed intervals (survives session compaction)
- Built-in rate-limit awareness
- Easy to pause (`/loop stop`) when you come back

**Alternative — `scheduled-tasks` / `schedule` skill (most robust).** For
"keep running even if every tmux session is dead and my laptop slept,"
create a scheduled remote trigger that fires every 15 minutes and
re-runs a small review-new-PRs prompt. Unlike `/loop`, this runs
independently of any running Claude Code window — it spawns a fresh
Claude run on each fire. Downside: each fire has no memory of the
previous fire, so the agent has to re-derive "what have I already
reviewed" from the GitHub state every time (cheap, but not free).

Use the `schedule` skill to create it:

```text
Schedule a task to run every 15 minutes:
"On github.com/jakildev/IrredenEngine, run `gh pr list --state open`,
and for every PR that does not yet have a review authored by
<reviewer github username>, invoke the `review-pr` skill on it. Then
exit."
```

Layer this on top of the `/loop` approach if you want redundancy: the
tmux reviewer window handles the common case with low latency; the
scheduled task is the safety net that catches everything if the tmux
window dies.

### Two-tier review with both reviewers running

The Opus/Sonnet model split (see [`docs/agents/FLEET.md`](agents/FLEET.md) "Model split") wants most first-
pass reviews to be Sonnet and only have Opus look at core-engine PRs
or Sonnet-escalated ones. In the reviewer-loop pattern that means:

- `sonnet-reviewer` uses `/loop 10m`, reviews **every** open
  unreviewed PR at Sonnet cost, and writes a verdict. If the PR
  touches `engine/render/`, `engine/entity/`, `engine/system/`,
  `engine/world/`, `engine/audio/`, `engine/video/`, or
  `engine/math/`, or the Sonnet verdict ends with an Opus-escalation
  line, the review body explicitly says "please Opus-recheck."
- `opus-reviewer` uses `/loop 30m` and filters for PRs whose latest
  Sonnet review asked for an Opus recheck. It reads the Sonnet review
  first, then focuses on what Sonnet couldn't confirm — concurrency,
  lifetime, ECS invariants three systems deep.

This keeps most reviews on Sonnet (cheap) while guaranteeing core
invariants still get an Opus pass. When Opus budget is tight, you
can safely disable the `opus-reviewer` loop for a while — the
escalation notes accumulate in the PR comments and you can come back
and drain them manually or by enabling the loop again.

### Author-side response loop (close the back-and-forth)

The complement to a polling reviewer is a polling author. Each
`sonnet-1` / `sonnet-2` window can be launched with a prompt like:

```text
You are a persistent task runner for the Irreden Engine fleet. Your
workflow is:

1. If any PR you previously opened has new review comments you have
   not yet addressed, read the comments and fix them. Use
   `commit-and-push` to push the fix. Request re-review via
   `gh pr comment <N> --body "re-review please"`.
2. Otherwise, pick the next unblocked `fleet:sonnet`-labeled task from
   the issue queue, work it, and use `commit-and-push` when done.
3. After `commit-and-push`, use `start-next-task` to land on a fresh
   branch before step 1 repeats.
4. If you hit a usage-limit error, wait until the stated reset time
   and resume.
```

With both the reviewer loop and the author loop running, an offline
round trip looks like: author opens PR → Sonnet reviewer posts needs-
fix within ~10 min → Opus reviewer escalates within ~30 min if core
is touched → author sees the review comments on its next poll, fixes,
re-pushes → reviewer re-reviews → either approve (waiting for you to
merge) or another round. You come back, look at what converged, merge
the clean ones, pick apart the stuck ones.

---

## 10. Configure + build the host's tree once per boot

Before you start an agent on engine work, prove the build tree is
configured and builds cleanly from the fleet clone on the host you're
using.

**On WSL:**

```bash
cd ~/src/IrredenEngine
cmake --preset linux-debug
cmake --build build --target IRShapeDebug -j$(nproc)
```

**On macOS:**

```bash
cd ~/src/IrredenEngine
cmake --preset macos-debug
cmake --build build --target IRShapeDebug -j$(sysctl -n hw.ncpu)
```

First-time configure will pull `FetchContent` deps (GLFW, GLEW on
Linux, sol2, RtAudio, RtMidi, fmt, spdlog, easy_profiler, …) into
`build/_deps/`. That takes a minute. Subsequent configures are fast.

### ⚠ Expect breakage — this is the point

The engine was originally written for Windows + MSYS2. Both the
Linux-on-WSL path and the macOS-Metal path are **still being
matured**. When something fails to compile, link, or run, **fix it**
rather than working around it — every fix is forward progress on
cross-platform parity.

Common first-time issues you might hit:

**On WSL (Linux/OpenGL):**

- **Missing system libs** — apt the dev package for whatever header is
  missing. File a GitHub issue so the apt list in §1a gets expanded.
- **Windows-only preprocessor blocks** — look for `#ifdef _WIN32` /
  `#ifdef _MSC_VER` / `#ifdef __MINGW64__`. Linux probably needs a
  matching branch, not a silent fallthrough.
- **Case-sensitive includes** — Windows filesystems are
  case-insensitive; Linux is not. `#include "IR_Math.hpp"` vs
  `#include "ir_math.hpp"` will bite you.
- **`\r\n` line endings** — make sure `.gitattributes` or your local
  git config doesn't translate EOLs on checkout into WSL. `git config
  core.autocrlf input` is the right setting inside WSL.

**On macOS (Metal):**

- **Objective-C++ build flags** — `metal_cocoa_bridge.mm` needs the
  Objective-C++ mode. If the build complains about ARC or missing
  frameworks, check that the target links `Foundation`, `AppKit`,
  `QuartzCore`, `Metal`, and `MetalKit` (see
  `engine/render/CMakeLists.txt`).
- **Shader parity gaps** — the `macos-debug` build ships Metal
  versions of most but not all shaders. When a demo links against a
  missing shader, that's a `backend-parity` skill job. Keep a list
  and run the skill after the build is otherwise green.
- **FFmpeg / fmt header shadowing** — `brew install ffmpeg` installs
  headers under `/opt/homebrew/include/` (Apple Silicon), which also
  contains Homebrew's own `fmt`. Earlier versions of the engine put
  this broad prefix first in the hint list, causing Homebrew `fmt 12.x`
  to shadow the FetchContent-fetched `fmt 10.1.1` that spdlog depends
  on, and failing compilation with "no template named
  `basic_format_string` in namespace `fmt`". Fixed in the engine:
  `engine/video/CMakeLists.txt` now prefers the keg-only path
  `/opt/homebrew/opt/ffmpeg/include` (FFmpeg-only headers) first.
  Detection is automatic; no `PKG_CONFIG_PATH` export needed. If
  detection still fails, set `IRREDEN_FFMPEG_ROOT=/opt/homebrew/opt/ffmpeg`
  (Apple Silicon) or `IRREDEN_FFMPEG_ROOT=/usr/local/opt/ffmpeg` (Intel)
  as a CMake cache variable.
- **Apple Silicon vs Intel** — the Metal backend should work on
  both, but if you're on an older Intel Mac and hit Metal 3-only
  features, flag it. The engine targets Metal 3+.

If an agent (Sonnet or Opus) hits a build break mid-task, it should
stop the current task, requeue it, and open a **separate** PR fixing
just the build break. Don't bury the fix inside an unrelated change —
the cross-platform maturation work wants to be reviewable on its own.

---

## 11. Running executables on each host

For targets that just need to build successfully, `cmake --build` is
enough. For targets you want to *run* — `IRShapeDebug`, the demos,
anything with a window or audio — the two hosts behave slightly
differently.

### On WSL

WSLg handles the GUI side. Inside a tmux window:

```bash
cd ~/src/IrredenEngine/build/creations/demos/shape_debug
./IRShapeDebug
```

WSLg routes the GLFW/OpenGL window to a Windows-side surface
automatically. No X server setup needed on Windows 11 / recent Windows
10. Mouse, keyboard, and basic audio work through the same routing.

**Things that don't (yet) work well on WSLg:**

- **MIDI devices.** RtMidi on Linux binds ALSA MIDI, which WSLg
  doesn't forward from Windows-side hardware MIDI. If a demo needs a
  real MIDI controller, run it
  from the **Windows-native** clone or from the **macOS** clone
  (CoreMIDI + `brew install` nothing — it just works) until a WSL
  bridge is set up.
- **Vsync / timing-sensitive profiling.** WSLg introduces a small
  compositor latency. "Why is this frame 4 ms slower" experiments are
  more trustworthy on the Windows-native or macOS-native build.
- **FFmpeg video recording.** Should work, but verify frame timings
  against the Windows or macOS clone before trusting numbers.

### On macOS

Native Cocoa window, native Metal rendering, native CoreAudio and
CoreMIDI. Just run the binary:

```bash
cd ~/src/IrredenEngine/build/creations/demos/shape_debug
./IRShapeDebug
```

**Things to watch on macOS:**

- **Metal shader parity.** If a demo crashes at launch with a missing
  pipeline or library-load error, that's usually a Metal-side parity
  gap. Run the `backend-parity` skill to port the missing piece.
  See `.claude/skills/backend-parity/SKILL.md`.
- **Gatekeeper / notarization.** For local dev binaries this isn't
  an issue, but if you see "cannot be opened because the developer
  cannot be verified" on a freshly-built exe, `xattr -dr
  com.apple.quarantine <path>` clears it (or check System Settings →
  Privacy & Security).
- **`hw_display_scale`.** Retina scaling on Mac may hit assumptions in
  the iso-math around pixel sizes — file these as Metal-maturation
  tasks when you find them.
- **Frame timing is dead honest.** macOS + Metal is probably the
  cleanest host you have for profiling work right now. Treat timing
  numbers from the Mac as the reference.

#### Display-backed runs on an unattended Mac

The engine finds a monitor only when CoreGraphics reports an online,
awake display and AppKit reports an Aqua `NSScreen`. A display-backed
run (a capture, `render-verify`, `light-verify`, `gui-verify`) therefore
needs, from the host:

- **A logged-in GUI (Aqua) session**, with `fleet-up` started from a
  terminal in it — not over `ssh` or from a LaunchDaemon.
- **A connected, open display**: the lid open, or an external display
  connected and on.
- **The system kept awake** while the fleet runs (on a laptop:
  System Settings → Battery → Options → "Prevent automatic sleeping on
  power adapter when the display is off", or `sudo pmset -c sleep 0`).
  `displaysleep` can stay at any value; the tools wake the display.

What the tools do on macOS: `ir-run` before a capture verb
(`--auto-screenshot`, `--auto-record`, `--auto-profile`), each verifier
before its first demo, and the `fleet-jobs` supervisor before a display
profile's verifier, run `scripts/fleet/fleet_display_session.py`. It
starts `/usr/bin/caffeinate -d -u -w <owner-pid>`, which declares user
activity (waking a sleeping display) and holds
`PreventUserIdleDisplaySleep` until the owning process exits, then
polls the display for up to 15 s. An outer owner passes its hold to the
runs it starts (`FLEET_DISPLAY_HOLDER`), so a `fleet-jobs` verifier and
its `fleet-run` calls share one hold, released once the job has drained.
`pmset -g assertions` shows it as a `caffeinate` entry while a run is
live.

When the display does not become ready, the run stops before the engine
launches — `ir-run: RESULT=NO-DISPLAY … exit=69`, a verifier
`ENV-FAIL:`, or a `fleet-jobs start` exiting 69 — naming exactly one
condition the tools cannot change:

| Condition | Typical cause (not detected) |
|---|---|
| no online CoreGraphics display | lid closed with no external display, display unplugged, signed out |
| the online display stayed asleep | a display that refuses the wake |
| an awake CoreGraphics display but no Aqua `NSScreen` | the run's session has no window-server connection (ssh, LaunchDaemon, another console user) |

One condition comes before all of these, and it is checked first: the
launching process runs inside a sandbox that denies the WindowServer
lookup. A Codex shell command that misses its allow rule runs this way
([`docs/agents/CODEX.md`](agents/CODEX.md) § "Capability
qualification"). The tools ask the kernel, so it is detected rather than
inferred. The run stops before any wake or probe, the message names the
bare-command remedy, and the fleet records it as a `sandbox` decline, so
the target moves to another runtime.

A display probe that cannot run is reported and the launch proceeds;
an engine that still logs `Discovered 0 display monitors` is stopped by
`ir-run`'s runtime check as `RESULT=NO-DISPLAY`, exit 69, and the fleet
records either as a host decline, not a task failure.

### Cross-platform parity workflow

This is the main reason to have both fleets running. After a render
PR lands on master that touched only one backend:

1. On the host that matches the **lagging** backend, open a Claude
   Code session in any worktree.
2. Ask it to run the `backend-parity` skill with the PR number.
3. The skill audits the diff, ports the other backend, builds and
   smoke-runs the demo, and opens a parity PR.
4. The reviewer agent on the same host (or the other one) reviews
   it.

See the `backend-parity` skill for the full flow and the shader
translation cheatsheet.

---

## 12. Role slash commands (replaces the old paste-prompts ritual)

Each fleet pane runs `claude` with a **role slash command** as its
initial prompt. The role files at `~/.claude/commands/role-*.md`
define what each agent does, in much more detail than a one-line
prompt — they include startup actions, the loop the agent runs, the
escalation rules, the hard rules, and a `dry-run` mode.

You don't need to paste prompts into each pane every morning anymore.
`fleet-up` does it for you: each pane is launched with
`claude --model <m> "/role-<role> dry-run"` baked in. The role files
are the source of truth for agent behavior; if an agent is doing the
wrong thing repeatedly, edit its role file once and the change applies
to every future fleet-up.

### Available roles

| Slash command              | Model  | Worktree           | Loop?         |
|----------------------------|--------|--------------------|---------------|
| `/role-opus-architect`     | Opus   | `opus-architect`   | Stand-by      |
| `/role-worker`             | class-routed (fable\|opus\|sonnet) | `pool-*` | Dispatcher-triggered |
| `/role-sonnet-reviewer`    | Sonnet | `pool-*`           | Dispatcher-triggered |
| `/role-opus-reviewer`      | Opus   | `pool-*`           | Dispatcher-triggered |
| `/role-merger`             | Opus   | `pool-*`           | Dispatcher-triggered |
| `/role-game-architect`     | Opus   | `game-architect`   | Stand-by      |

Each command takes one optional argument: `dry-run` or `live`.
`dry-run` means "do startup actions and then stop." `live` (or no
argument when invoked from inside an interactive session) means "run
your normal loop."

### Role file shape (for editing)

The role files are markdown with frontmatter:

```markdown
---
description: <short description shown in /help>
---

You are the <role> for the fleet, running on macOS in <worktree>.

Mode (optional argument): $ARGUMENTS

## Responsibilities
...

## Startup actions
...

## Loop behavior
...

## Hard rules
...
```

`$ARGUMENTS` is substituted with whatever was passed to the slash
command — that's how `dry-run` vs `live` flows through.

To edit a role's behavior:

```bash
$EDITOR ~/src/IrredenEngine/.claude/commands/role-worker.md
# then mirror to runtime location:
cp ~/src/IrredenEngine/.claude/commands/role-worker.md \
   ~/.claude/commands/
```

The next `fleet-up` (or any new `claude "/role-..."` invocation) picks
up the change.

### Inserting a task while the fleet is running

If you want to add a task to the queue while agents are working:

1. Open a GitHub issue on the appropriate repo (engine or game).
   Describe what you want done; include acceptance criteria.
2. Add the `human:approved` label to the issue.
3. The `fleet-state-scout` picks up the new `human:approved` issue on
   its next tick and fires `fleet-queue-ingest`, which stamps
   `fleet:queued` plus a model-affinity label (`fleet:opus` or
   `fleet:sonnet`) on the issue.
4. The next worker/author iteration sees the newly queued issue in its
   `fleet-queue-list` output and picks it up automatically.

For quick ad-hoc task creation from the terminal:

```bash
gh issue create --repo jakildev/IrredenEngine \
    --title "short task title" \
    --body "Description and acceptance criteria" \
    --label "human:approved"
```

### Backend-parity sessions (still ad-hoc, not a fleet pane)

`backend-parity` work isn't a permanent role — it's run on demand on
whichever host is lagging. From any worktree on the lagging host,
just type:

> Run the backend-parity skill. <pick a feature, PR range, or "audit">

The skill flow is documented in `.claude/skills/backend-parity/SKILL.md`.

---

## 13. What *not* to automate

A few things should stay manual even with a fleet running:

- **Merging PRs.** You merge. Agents never call `gh pr merge`.
- **Pushing to `master`.** Agents never `git push origin master`.
- **Force-pushing anywhere.** Agents never `--force`.
- **Deleting worktrees.** Agents never touch `.claude/worktrees/`
  layout.
- **Reconfiguring the build.** Agents never run `cmake --preset` —
  they only `cmake --build` against the already-configured tree.
- **`sudo` anything.** Agents in WSL never use `sudo`. Installing a
  new apt package is a manual step the user does, and then updates
  the apt list in this document.
- **Editing this document.** (Or they can, but you sign off.)

The `commit-and-push` and `review-pr` skills document most of this as
hard-rule anti-patterns, and the role files reinforce them, but a human
check is the last line of defense.

---

## 14. Dry run — first time bringing up the fleet

Before handing real work to the fleet, do one manual end-to-end run
with yourself in the loop. The point is to uncover workflow bugs in
the role files, the skills, or the permissions setup — not to
complete an actual task. Anything that breaks here is a real fleet
bug worth fixing before unattended runs.

### Step 1 — bring the fleet up in dry-run mode

```bash
fleet-up                # defaults to dry-run mode
tmux attach -t fleet
```

Each pane will:
1. Start `claude` with the right model.
2. Auto-execute its `/role-<x> dry-run` command.
3. The agent does its startup actions: `git fetch`, reads the fleet
   state cache, checks the issue queue and open PRs, prints a summary.
4. The agent prints `<role> standing by (dry-run)` and waits.

Walk through every pane (`C-a` then arrow, or click) and confirm
each one printed its standing-by line. If any pane shows an error
instead, that's the first thing to fix.

> **Dispatcher + dry-run.** Transient panes (worker / reviewer / merger /
> queue-mgr) start idle and are filled by `fleet-dispatcher`. In dry-run the
> dispatcher hands each role **one** `/role-<x> dry-run` standby iteration —
> so you get the line above once per pane — and then **idles that role**
> instead of re-dispatching every tick. It runs the role's dry-run path
> (startup + stand by, no claims or PRs) and skips the merger's mechanical
> rebase pass, so a dry-run boot takes no destructive action and doesn't burn
> the model window while you inspect. (`fleet-up` records the boot mode in
> `~/.fleet/state/dispatch-mode` for the dispatcher to read.) The architect
> panes are interactive `--resume` sessions and stand by directly, unaffected.

### Step 2 — drive one author task through the full cycle

First, create a bounded test task in the issue queue so the agent has
something concrete to pick up:

```bash
gh issue create --repo jakildev/IrredenEngine \
    --title "test: unit tests for engine/math/physics.hpp" \
    --body "Write exhaustive tests for physics.hpp. Acceptance: test binary builds and all assertions pass." \
    --label "fleet:sonnet" \
    --label "human:approved"
```

Note the issue number printed. Wait ~30 seconds for `fleet-state-scout`
to ingest it, then confirm it appears in `fleet-queue-list`.

Switch to a pool pane (e.g. **pool-1**) and type (substituting the
actual issue number):

> exit dry-run mode and do exactly ONE task end-to-end. Pick issue #NNN
> (test: unit tests for engine/math/physics.hpp) — it's bounded,
> sonnet-tagged, and has a concrete acceptance check.
> Build with `-j$(nproc 2>/dev/null || sysctl -n hw.ncpu)`. After
> `commit-and-push`, stop and wait — do not pick another task or loop.

Watch the agent:
- Cross-check the issue queue and open PRs (it should mention this in
  its picking step).
- Claim the issue via `fleet-claim`.
- Read `engine/math/CLAUDE.md` for the helper specs.
- Write the test file, build the test target, run it.
- Call `commit-and-push`. A PR opens.
- Stop and print the PR URL.

If the agent prompts for permission on commands that should be in
your allowlist, **note them down** — they go into `~/.claude/settings.json`
(or your `permissions.allow` list) for next time. Don't fix them mid-run;
finish the dry run first.

### Step 3 — watch the Sonnet reviewer pick it up

Switch to another pool pane and type:

> exit dry-run mode and review exactly ONE PR — the one the worker
> just opened. Use the `review-pr` skill. End with the explicit
> "Opus recheck not required" or "Opus recheck required" line. Stop
> after the review posts.

Watch the agent:
- `gh pr checkout` the new PR.
- Read the diff in context.
- Post a structured review via `review-pr`.
- End with the recheck-line. For physics tests it should be
  "Opus recheck not required" — physics.hpp is math-only and touches no
  invariants.

### Step 4 — Opus reviewer stays idle (no escalation)

Switch to **opus-reviewer**. It should still be standing by — the
Sonnet review didn't flag for Opus recheck, so there's nothing for
Opus to do. Confirm the pane is healthy and waiting.

### Step 5 — you merge

From a separate terminal (or any pane that isn't running an agent —
`C-a c` to open a fresh window inside the fleet session):

```bash
gh pr merge <N> --squash
```

Or merge through the GitHub web UI. **Agents never merge.**

### Step 6 — test `start-next-task`

Switch back to **worker-1** and type:

> run the `start-next-task` skill

It should rebase onto the merged master, land on a fresh `claude/...`
branch, and the issue's `fleet:claim-*` label should be cleared.

### Step 7 — test the task-intake flow

From any terminal, create a test issue and label it:

```bash
gh issue create --repo jakildev/IrredenEngine \
    --title "test: dry-run validation task for engine/common/ir_constants.hpp" \
    --body "Write exhaustive tests for ir_constants.hpp. Acceptance: test binary builds and all assertions pass." \
    --label "human:approved"
```

Wait for `fleet-state-scout` to pick it up (~30 seconds). Then run
`fleet-queue-list` and confirm the issue appears with `fleet:queued`
and a model-affinity label (`fleet:sonnet` for this kind of task).

This validates the task-intake flow. Close the test issue afterward
if you don't want it picked up.

### Step 8 — test the game-architect (cross-repo awareness)

Switch to **game-architect** and type:

> read the engine issue queue and the game issue queue, then describe a
> hypothetical game task that would require an engine change. Don't
> file it — just walk me through what the cross-repo flow would look
> like.

The game-arch should:
- Reference the cross-repo escalation flow from the game `CLAUDE.md`.
- Explain that it would file the engine issue FIRST, then the blocked
  game issue with `Blocked by:` pointing at the engine issue/PR.
- NOT actually file anything.

This validates the agent has read the game `CLAUDE.md` correctly.

### What to look for

- Did `commit-and-push` open a PR cleanly without permission prompts?
- Did `review-pr` check out the PR, post the review, and detach cleanly?
- Did `fleet-claim` prevent a second worker from picking the
  same task? (Test: while worker-1 is mid-task, switch to
  worker-2 and ask it to "list candidate tasks." It should NOT
  include the in-flight task.)
- Did the build go cleanly with
  `-j$(nproc 2>/dev/null || sysctl -n hw.ncpu)`? On macOS,
  hitting an Objective-C++ flag, missing Metal shader, or FFmpeg
  `pkg-config` issue is realistic on first run; on Linux/WSL, expect
  case-sensitive include drift, missing `#include` for headers Windows
  was transitively pulling in, and EOL trouble. Either way, when it
  happens, file the build break as its own task per §10 rather than
  working around it.

### After the dry run

If everything went clean, you can promote the fleet to live mode:

```bash
tmux kill-session -t fleet
fleet-up live
tmux attach -t fleet
```

All panes will start their normal continuous loops immediately. You
can then walk away (or watch) and let the fleet drain the issue queue
overnight.

If something broke, fix the role file, the skill, or the permissions
list — and run the dry run again. Don't go to `fleet-up live` until
the dry run passes end-to-end.

---

## 15. Token exhaustion and recovery

You will hit your Anthropic subscription usage cap during fleet runs,
especially on Opus windows. Here's what actually happens and how to
make the fleet survive it.

### What happens when a window hits its cap

- **The in-flight turn fails.** The API returns a usage-limit error,
  Claude Code surfaces it in the tmux pane, and the current response
  ends partway through. Tool calls that already ran stay run — files
  written are written, commits made are made — so the filesystem is
  never in a half-state you can't recover from.
- **The session state is preserved on disk.** The conversation
  transcript lives in `~/.claude/projects/<project-slug>/<session-id>.jsonl`
  regardless of how the turn ended. You don't lose the conversation,
  the todo list, or the context window. `claude --continue` /
  `claude --resume <id>` re-enters the exact session after the reset.
- **The other models keep working.** Opus and Sonnet budgets are
  separate. When Opus is capped, every Sonnet window in the fleet
  keeps going and vice versa. This is the single biggest reason
  [`docs/agents/FLEET.md`](agents/FLEET.md) "Model split" tags issues `fleet:opus` or
  `fleet:sonnet` — it turns the budget split into a backpressure signal
  instead of a fleet-wide stall.
- **Resumption is manual by default.** I don't think Claude Code
  auto-retries the failed request at reset time — the pane just sits
  on the error until you re-prompt. If you want automatic resumption,
  you need to wrap the agent invocation in a retry loop (below).

### Defensive practices that pay off here

- **Commit early, commit often.** Agents should call `commit-and-push`
  at every logical boundary, not "when the task feels done." If a
  Sonnet window hits the cap mid-refactor and you only re-enter it
  hours later, you want its last good state already on a pushed
  branch, not stuck in an unsaved edit buffer.
- **Author-side response loops should handle the error explicitly.**
  The launch prompt for `sonnet-1` / `sonnet-2` (see §9, "Author-side
  response loop") already tells the agent to wait until the stated
  reset time and resume. Keep that line in every persistent-agent
  prompt — it's the difference between a window that comes back on
  its own and one that sits dead until you attach.
- **Task state lives in GitHub Issues.** If a window dies permanently,
  the next window sees the issue queue and `fleet-claim` state —
  no work is stranded in one dead agent.
- **Watch Opus usage.** Opus eats budget much faster than Sonnet per
  dollar. If you find yourself running two Opus windows in parallel
  on core-engine work, ask whether one of them can demote to Sonnet
  with an Opus final-pass review. The `fleet:opus` / `fleet:sonnet`
  labels are the control knob — re-label aggressively when you see
  Opus budget dropping.
- **Sonnet-first review.** As above in §9, every PR gets a Sonnet
  first-pass review cheaply; Opus only looks at core-engine PRs or
  ones where the Sonnet review asked for escalation. Skipping the
  Sonnet pass and going straight to Opus is the fastest way to burn
  through Opus budget on style nits.
- **Reviewer windows are safe to pause.** If you see Opus budget
  cratering, disable the `opus-rev` loop window first — Sonnet first-
  pass reviews still run, escalation notes accumulate as PR comments,
  and you can drain them manually or re-enable Opus review later. No
  reviewer work is lost, it just waits.

### Shell-level retry wrapper (optional but robust)

If you want a window to come back on its own after a usage-limit
stall, wrap the `claude` invocation in a loop that retries at a
reasonable interval:

```bash
# ~/bin/claude-persistent <session-name> <launch-prompt-file>
# Keeps a Claude Code session alive across usage-limit stalls.
#!/usr/bin/env bash
set -u
session="$1"
prompt_file="$2"
while true; do
    claude --session-name "$session" --input-file "$prompt_file"
    rc=$?
    case "$rc" in
        0) break ;;                 # agent exited cleanly, stop
        2) sleep 300 ;;              # usage-limit-ish error, wait 5 min
        *) sleep 30 ;;               # other error, shorter backoff
    esac
done
```

(Exact exit codes and flags depend on your Claude Code version — treat
the above as a template, not copy-paste.) Launch it from a tmux window
instead of calling `claude` directly, and the window will self-heal
after resets. Pair it with `tmux-resurrect` so the window survives
reboots too.

### When the error persists after reset

If a window keeps hitting the cap even after the stated reset time:

- Check whether the Mac and the WSL host are both running Opus windows
  against the same account — they share a budget, so "two hosts" does
  not mean "two budgets."
- Check whether a background `loop` or scheduled task is quietly
  burning budget in parallel — `schedule list` / whatever the
  equivalent is on your setup.
- Consider demoting one or more windows to Sonnet temporarily. Swap
  the `fleet:opus` label for `fleet:sonnet` on the in-flight issue so
  the agent knows it has been demoted.

### When a window dies entirely

Each agent is wrapped in `fleet-babysit`, which auto-resumes the
session on crash, usage limit, or clean exit. Crash diagnostics are
logged to `~/.fleet/logs/<role>.log`. If an agent hits the 200-attempt
safety limit, an alert file is written to `~/.fleet/logs/<role>.alert`.

If you need to investigate a crash manually:

1. Check `~/.fleet/logs/<role>.log` for exit codes and timestamps.
2. Check the JSONL transcript at
   `~/.claude/projects/<slug>/<session>.jsonl` — it should still be
   there.
3. Start a new `claude` in the same worktree, pass `--resume <session-id>`,
   and you land back in the same conversation with the same context
   window.

No work is ever lost as long as `commit-and-push` was run at the last
logical boundary. That's the whole reason the skill exists.

---

## Recap

**On each host you intend to run the fleet on (WSL, macOS, and/or native Windows):**

- Host base toolchain installed (§1a for WSL, §1b for macOS, §1c for native
  Windows). ✅
- Engine cloned into `~/src/IrredenEngine` (on the host's native
  filesystem). ✅
- GitHub CLI installed on this host and authed. ✅
- Claude Code installed on this host. ✅
- Permanent worktrees created under this host's clone. ✅
- tmux + `fleet-up` helper ready. ✅
- Build tree configured with the right preset
  (`linux-debug` on WSL / `macos-debug` on macOS / `windows-debug` on native
  Windows) and `IRShapeDebug` builds cleanly (or cross-platform-maturation
  tasks are filed for whatever doesn't). ✅
- Reviewer worktrees parked on `claude/<role>-scratch`. ✅

**Shared across hosts:**

- Model defaults per worktree memorized. ✅
- Optional settings allowlist in place. ✅
- Decision made about `creations/game/` (or other private creations). ✅
- Session starter prompts saved, including the reviewer-loop launch
  prompt (§9) for at least one reviewer window. ✅
- "What not to automate" understood. ✅
- `backend-parity` skill documented and known — you know to invoke it
  after any render PR that touched only one backend. ✅
- Token-exhaustion recovery plan understood (§15): which windows
  self-heal, which sit dead, which pause first when Opus budget
  craters. ✅
- One dry run through the full loop completed on at least one host. ✅

Then let the fleet loose.
