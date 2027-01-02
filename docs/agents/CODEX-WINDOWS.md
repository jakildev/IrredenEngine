# Codex on a native Windows host

What differs from [`CODEX.md`](CODEX.md) when the fleet host is native
Windows (MSYS2). The adapter hides most of it; this page is for reading a
failed command and for qualifying a host.

## How commands run

Codex on Windows runs every model command, and every hook, as
`powershell.exe -Command <text>` (Windows PowerShell 5.1). No configuration
key selects another shell. Three consequences follow.

**A Bash script is not a command to PowerShell.** It resolves an extensionless
script on `PATH` (`fleet-claim`, the `gh` accounting wrapper) or named by path,
starts nothing, prints nothing and reports exit 0. So the launcher writes one
`<tool>.ps1` per fleet tool and puts their directory first on the session's
`PATH` ([`fleet_codex_host.py`](../../scripts/fleet/fleet_codex_host.py)). A
shim hands its arguments to MSYS2 Bash out of band, so quotes, commas, `&` and
globs arrive as typed, and Bash runs the real tool. `python3 <path>` and
`bash <path>` work unchanged.

**The sandbox is a second Windows account.** A command that matches an `allow`
rule in the generated policy runs as the fleet's own user, with its GitHub
login and SSH key. Any other command runs as the local account
`CodexSandboxOnline`. A `gh` 401 inside a session therefore means the command
lost its rule, not that the host lost its login. These shapes lose it:

| Shape | Example | Write it as |
|---|---|---|
| A pipe, `;` or a redirection | `fleet-claim list \| Select-Object -First 3` | one bare command a call |
| An unquoted comma list | `gh pr view 12 --json state,title` | `--json 'state,title'` |
| A bare `--` | `ir-acquire gpu -- fleet-run IRShapeDebug` | `ir-acquire gpu '--' fleet-run IRShapeDebug` |
| Bash syntax | `FOO=1 fleet-build …`, `a && b` | `bash -c '<command>'`, which runs sandboxed |

`forbidden` rules hold under PowerShell: `git clean -n` is refused by policy.

What the sandbox account can do, measured with `codex sandbox`:

| Works | Does not |
|---|---|
| Local `git` on the checkout (`merge-base`, `grep`, `blame`) | A remote over SSH: no key, no `known_hosts` |
| `python3 scripts/…`, `bash scripts/fleet/tests/run_all.sh --only …` | An authenticated `gh` call, or any call on the private repository |
| Writing the checkout and the writable roots; `mktemp` | `mkdir -p` of a path under the fleet user's home, so a bare `ir-acquire` |

Two rule groups exist only on Windows for that reason
([`fleet_codex_policy.py`](../../scripts/fleet/fleet_codex_policy.py)): the
`gh` commands in `WINDOWS_GH`, and the leased `ir-acquire … -- fleet-run` and
driver rules that macOS needs for its display. `gh api` is allowed whole,
because a prefix rule cannot tell a read from a write: the REST and GraphQL
writes that [`CODEX.md` § Command guards](CODEX.md#command-guards) lists as
residual are residual here too. `gh pr checkout` gets no rule on any host:
`fleet-pr-checkout-detached` is the checkout.

An `allow` rule runs two kinds of code as the fleet user. The fleet's own
tools serve every session, so they come from a checkout the sandbox account
cannot write. A session's worktree is writable by design and runs through
named routes only: what `fleet-build` compiles, what `fleet-run` starts, and
the display drivers that `worktree_routes` declares. A lint, a suite or an
ad-hoc script has no rule and stays sandboxed.

**Exit codes above 1 are flattened.** `powershell.exe -Command` reports every
failure as 1. A shim prints `[exit status N]` on stderr when the tool exited
with N above 1, so a role that branches on a tool's code (2 usage, 3 skipped,
69 no display) reads that line.

PowerShell parses a shim's arguments before the tool sees them:

- Quote an argument that starts with `@` (`--author '@me'` arrives empty
  unquoted) and one of the form `-name:value`, which arrives split in two.
- The first bare `--` is put back where it was typed, so the tool still sees
  it, but the call has lost its rule by then: the shim prints one line on
  stderr saying to quote it. After an array splat (`@list`) it cannot be put
  back, and the tool sees no separator.
- A shim reads no pipeline input.
- One call carries 24000 bytes of arguments, each counted with one terminator.
  A longer call is refused before the tool starts, with `[exit status 2]`.

The launch prompt carries these rules for the model
(`WINDOWS_SHELL_GUIDANCE` in [`fleet_codex.py`](../../scripts/fleet/fleet_codex.py)).

## What the launcher does differently

- **Finds the CLI itself.** `FLEET_CODEX_BIN` when set, else `codex.exe` on
  `PATH`, else the newest `codex.exe` under
  `%LOCALAPPDATA%\OpenAI\Codex\bin\`, where the desktop app installs it. The
  dispatcher asks the same lookup whether one is installed
  (`fleet_codex_host.py --present`, which prints no path), so a host with only
  the desktop app is a Codex host.
- **Keeps the shims where the sandbox cannot write.** They live in
  `~/.fleet/codex-shims/<id>`, one directory per tool checkout, so a launch
  from a second checkout never repoints a running session. An allowed command
  runs its shim and tool as the fleet user; a shim the sandbox account could
  rewrite would hand that account the fleet user's login.
- **Registers the quiet-window hook in PowerShell syntax.** It sets
  `IR_QUIET_OWNER`, `IR_LOCK_ROOT`, `PATH` and `PATHEXT`, then runs
  `fleet-quiet-wait` through Bash. The POSIX form fails to parse there and
  would gate nothing.
- **Creates every writable root before the launch.** The sandbox account
  cannot create a root whose parent it may not write.
- **Checks the CLI before anything starts it.** The launch, `--doctor` and
  `--check` refuse a CLI inside a writable root, and one that an account
  other than the fleet user, the system or an administrator can change. The
  second part reads the access lists of the file, its folder and each folder
  above, and runs no program. A `FLEET_CODEX_BIN` override is checked like
  any other CLI. Every later check and the launch use the path this one
  returned, with its links resolved.
- **Starts no other CLI anywhere.** The usage probe, the model-catalog check,
  the qualification harness and the version query of `setup-windows.sh` start
  only a CLI that passed the same access-list reading
  (`startable_codex` in [`fleet_codex_host.py`](../../scripts/fleet/fleet_codex_host.py);
  `--executable` from a shell). With no CLI found they start nothing: Windows
  would look for a bare `codex` in the current directory first, which a
  session can write.
- **Adds a `shell` preflight.** Inside the sandbox, under the session's own
  token, it asks Windows for each right that changes a path of
  [the protected set](#what-the-launch-check-covers), one right to an open, and
  writes nothing. For every file: write, append, change attributes, delete or
  rename, rewrite the access list, take ownership. For each of their folders:
  add a file, add a folder, delete what it holds, and the last three. For each
  folder above those: all but the two additions. It then runs one shim. The
  launch passes only if Windows refuses every right and the tool's own output
  comes back. A right Windows grants fails it by name; an answer that is
  neither (a path that is gone, a file another process holds) fails it as
  undecided. The list of paths reaches the probe on standard input, so its
  command line does not grow with a checkout, and the probe answers how many
  files and folders it asked about: fewer than the launcher listed fails the
  launch.

A launch that fails either check records the usual 15-minute Codex cooldown.
The two read differently on purpose. An access list can grant the sandbox
account's group a right that a session's own token is still refused (the main
clone's did on the qualified host), and a folder can grant the deletion of a
file whose own list grants nothing, so the tools are judged by asking under
that token. The CLI runs that trial, so it has to pass the stricter reading
first.

## What the launch check covers

On macOS the sandbox's writes stop at the writable roots. On Windows they stop
where the host's access lists stop, so each launch confirms that those lists
refuse the session's token on the code the launcher installs or names. The set
is these five lines and nothing else:

- every shim in the session's shim directory;
- the three paths a shim names: Bash, the helper and the tool;
- every file under `scripts/fleet` (its `tests/` left out), `engine/tools/bin`,
  `engine/tools/lib` and `engine/tools/py`;
- the Codex CLI the launch starts;
- the folders that hold those files, the shim home, the desktop builds folder
  when the CLI is a desktop build, and each folder above them.

It catches a tool checkout, a shim home, a Bash or a CLI that sits where the
sandbox account can write. It does not cover, and claims nothing about:

- what a session writes in its worktree and runs through the build, the run
  and the driver routes;
- the git directories a session can write, whose `config` and `hooks/` the
  allowed `git` commands read as the fleet user (#7229);
- what a named program loads by itself: Bash's libraries and startup files,
  the interpreter a tool's first line asks for, the programs a tool starts by
  name;
- the rest of the checkout.

So the check confirms where a named set of files sits on the host. It is not a
proof that the sandbox account cannot reach the fleet user's GitHub login. The
posture is the one [`CODEX.md` § Host setup and rollout](CODEX.md#host-setup-and-rollout)
records for every host: command rules "are not a security boundary against
arbitrary programs holding the same GitHub credentials; GitHub branch
protection stays the merge boundary, and enabling a Codex worker accepts that
posture." The second account on Windows is how Codex builds its sandbox there,
not a boundary the fleet promises.

## Host setup

1. Install Codex (the desktop app is enough) and sign in with ChatGPT:
   `codex login status` from an MSYS2 shell, or from the app.
2. Open the main engine clone in Codex once and trust it.
3. PowerShell must be allowed to run local scripts for every account: an
   effective execution policy of `RemoteSigned` or looser at `LocalMachine`
   scope. `Restricted` there stops every shim.
4. Keep the clone the fleet's tools run from under the fleet user's profile.
   A checkout in a folder every local account can write (`C:\msys64\tmp`)
   fails the `shell` preflight, and a CLI below `C:\msys64` is refused before
   it starts.
5. `scripts/fleet/setup-windows.sh` reports the CLI it will start and its
   version, or the account and path that made it refuse the one installed.
   Run it from an MSYS2 shell that Windows started: MSYS2's Bash started from
   Git Bash loses `LOCALAPPDATA`, and the lookup then reports no CLI.
6. From a dedicated worktree: `fleet-codex --role worker --check`, then
   `fleet-codex --role worker --doctor`. On Windows the doctor also prints a
   `shell` row.
7. Enable dispatch as in [`CODEX.md` § Enabling mixed-provider dispatch](CODEX.md#enabling-mixed-provider-dispatch).

## Qualification on Windows

The rows of [`CODEX.md` § Capability qualification](CODEX.md#capability-qualification),
as they read on a Windows host. "Fleet user" means the command matched a rule.

| Workflow | Runs as | Qualify with |
|---|---|---|
| Checkout, branch, index | fleet user for the listed `git` verbs, else sandbox | `--doctor`; `git fetch origin master --dry-run` |
| Claims and shutdown | fleet user | `fleet-claim list`; an assigned iteration's claim and release |
| Build and tests | fleet user | `fleet-build --target IRShapeDebug`; the suite's test command |
| Screenshots | fleet user | `ir-acquire gpu '--' fleet-run --timeout 40 IRShapeDebug --auto-screenshot`, then `view_image` on a frame |
| GitHub | fleet user | `gh auth status`; `fleet-issue view <N>`; `gh pr view <N> --json 'state,title'` |
| Skills and helpers | sandbox | read the named `SKILL.md`; `python3 scripts/…` |
