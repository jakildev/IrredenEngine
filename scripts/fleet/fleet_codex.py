"""Codex CLI transport for transient fleet iterations or an interactive architect."""

import argparse
import contextlib
import json
import os
import re
import shlex
import subprocess
import sys
import tempfile
import time
from pathlib import Path

from fleet_codex_doctor import check_cli, probe, probe_display, probe_shell
from fleet_codex_host import (
    WINDOWS_PATHEXT,
    is_windows,
    launch_environment,
    posix_path,
    powershell_literal,
    protected_paths,
    require_codex,
    resolve_bash,
)
from fleet_codex_policy import check, prepare
from fleet_dispatch_scratch import Unknown, resuming
from fleet_runtime import CODEX_BATCH_ROLES as BATCH_ROLES
from fleet_runtime import CODEX_MODELS, atomic_json
from fleet_task_class import merged_refs_brief_from

ROOT = Path(__file__).resolve().parents[2]
ROLES = ("worker", "sonnet-reviewer", "opus-reviewer", "smoke-worker", "merger",
         *BATCH_ROLES, "opus-architect")
# Roles that launch demos. Reviewers and batch roles do not need a display, so
# a missing display must not cool Codex down for them.
DISPLAY_ROLES = ("worker", "smoke-worker", "opus-architect")


# Codex reads `timeout`, whose default is this value; it ignores `timeoutSec`.
# A hook that reaches it is killed and its call runs, so the park ends first.
QUIET_HOOK_TIMEOUT_SECONDS = 600
QUIET_PARK_SECONDS = 540
QUIET_WAIT_GUIDANCE = (
    ' "Script running" with empty polls may mean a benchmark quiet window. '
    "Keep waiting on the same call in long intervals. Silence alone is no reason "
    "to cancel, repeat, probe, report runner failure, decline or end the turn. "
    "If the quiet hook explicitly says the call was not run, issue it again."
)
# Each clause is a reading from a supervised session on the native Windows host.
WINDOWS_SHELL_GUIDANCE = (
    " This host is native Windows: your command tool is PowerShell, not Bash. "
    "The fleet tools (fleet-*, ir-*, gh) are PowerShell commands here; call each by its "
    "bare name, one command per call. A pipe, `;`, redirection, unquoted comma list or "
    "bare `--` drops the call's permission rule, and it then runs as a sandbox account "
    "that has no GitHub login and no SSH key: quote a comma list ('state,title') and a "
    "separator (ir-acquire gpu '--' fleet-run ...), and issue a second call instead of "
    "chaining. Quote an argument that starts with @ ('@me'), or it "
    "arrives empty. PowerShell reports only exit 0 or 1; a fleet tool that "
    "exits with another status prints `[exit status N]` as its last line. Run Bash syntax "
    "from a role or skill file as bash -c '<command>', and a repository script named by "
    "path as bash <path> or python3 <path>: PowerShell starts nothing for an "
    "extensionless script path and still reports exit 0."
)


def quiet_hook_command():
    owner = os.environ.get("IR_QUIET_OWNER", "")
    lock_root = os.environ.get("IR_LOCK_ROOT", "")
    entries = [ROOT / "engine/tools/bin", ROOT / "scripts/fleet"]
    hook_path = ROOT / "scripts/fleet/fleet-quiet-wait"
    if os.name == "nt":
        # Codex runs a hook through PowerShell on this host, which reads neither
        # a `NAME=value command` line nor an extensionless script.
        bash = resolve_bash()
        # The native Python is in neither system directory of the Bash runtime.
        entries += [Path(sys.executable).parent, Path(bash).parent]
        # Without PATHEXT PowerShell opens an `.exe` as a document: it starts
        # Bash detached and returns at once, and the hook would gate nothing.
        assignments = "; ".join(
            f"$env:{name} = {powershell_literal(value)}"
            for name, value in (("IR_QUIET_OWNER", owner), ("IR_LOCK_ROOT", lock_root),
                                ("PATH", ";".join(map(str, entries))),
                                ("PATHEXT", WINDOWS_PATHEXT)))
        return (f"{assignments}; & {powershell_literal(bash)} "
                f"{powershell_literal(posix_path(hook_path))} --park-seconds {QUIET_PARK_SECONDS}")
    path = ":".join([*map(posix_path, entries), "/usr/bin", "/bin"])
    values = {
        "IR_QUIET_OWNER": owner,
        "IR_LOCK_ROOT": lock_root,
        "PATH": path,
    }
    environment = " ".join(
        f"{name}={shlex.quote(value)}" for name, value in values.items()
    )
    hook = shlex.quote(str(hook_path))
    return f"{environment} {hook} --park-seconds {QUIET_PARK_SECONDS}"


def quiet_hook_override():
    command = json.dumps(quiet_hook_command())
    return (
        "hooks.PreToolUse=[{hooks=[{type=\"command\","
        f"command={command},timeout={QUIET_HOOK_TIMEOUT_SECONDS}}}]}}]"
    )


def register_quiet_runtime(pid):
    """Name the Codex process to its quiet-window lease, which stops it for a hold.

    The hook gates a call, not the runtime: a call that returns inside a hold,
    or a hook that reaches its bound there, hands the model a turn, and that
    turn is work. A failed registration leaves the session as the hook alone
    holds it.
    """
    owner = os.environ.get("IR_QUIET_OWNER")
    if not owner or not os.environ.get("IR_LOCK_ROOT"):
        return
    # `ir-acquire --quiet-lease <tag> runtime <pid>` runs this helper; the
    # extensionless front-end is not something native-Windows Python can launch.
    helper = ROOT / "engine/tools/lib/quiet_window.py"
    try:
        subprocess.run([sys.executable, str(helper), "lease-runtime", owner, "--pid", str(pid)],
                       check=False, timeout=30, stdin=subprocess.DEVNULL,
                       stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    except (OSError, subprocess.SubprocessError):
        pass


def prompt(role, mode, target, model, effort, worktree=None, brief=""):
    if role not in ROLES or mode not in ("live", "dry-run", "review-only"):
        raise ValueError("unsupported Codex role or mode")
    role_path = (worktree or ROOT) / ".claude" / "commands" / f"role-{role}.md"
    if not role_path.is_file():
        raise ValueError(f"missing role instructions: {role_path}")
    signature = (
        f"This launch uses model {model} at {effort} effort. Sign every plan, review, "
        f"pull request, and issue comment exactly — {role} (Codex, {model}, {effort}); "
        "use this launch-supplied model ID and never guess it. "
        "A review carries that line above its `Reviewed by` footer and keeps the footer. "
    )
    if role == "opus-architect":
        return (f"Read AGENTS.md, docs/agents/CODEX.md, and {role_path}. "
                f"You are the human-driven Codex architect. {signature}"
                "Read the rendering skills linked from CODEX.md and inspect current open PRs "
                "before proposing work. Wait for the human to choose the rendering problem. "
                "Do not claim queue work or start implementation without a concrete assignment.")
    if role in BATCH_ROLES:
        if target:
            raise ValueError("Codex batch roles require an empty dispatch target")
        return (
            f"Read AGENTS.md and docs/agents/CODEX.md, then {role_path}. "
            f"Execute that role in {mode} mode. Runtime is codex, not Claude. "
            "This role has no dispatch target; run its cached-projection batch pass exactly as "
            "the role file describes, claiming only through that file's own claim etiquette. "
            "Follow FLEET-RUNTIME.md's completion contract. Read the complete issue/PR threads. "
            "Use the available Codex tools for referenced Claude tool names. "
            f"{signature}"
            "Preserve human merge authority. "
            "A permissions failure is a blocked operation: report the exact command and "
            "reason through the completion contract; do not repeatedly retry it. "
            "Finish the assigned workflow and return a final response so this iteration exits."
        )
    provenance = "" if role == "merger" else (
        "For every PR you create or amend, run fleet-pr-stamp <PR> "
        "--repo <engine|game|owner/repo> "
        "--runtime codex after pushing and before requesting review. "
    )
    return (
        f"Read AGENTS.md and docs/agents/CODEX.md, then {role_path}. "
        f"Execute that role in {mode} mode. Runtime is codex, not Claude. "
        f"Your assigned target is {target or 'the human-driven architect conversation'}. "
        f"{brief + ' ' if brief else ''}"
        "Follow FLEET-RUNTIME.md's target and completion contracts. "
        "Do not discover or claim a different item. Read the complete issue/PR thread. "
        "Use the available Codex tools for referenced Claude tool names. "
        f"{provenance}"
        f"{signature}"
        "Preserve human merge authority. "
        "A permissions failure is a blocked operation: report the exact command and "
        "reason through the completion contract; do not repeatedly retry it. "
        "For a blocked macOS launch, preserve NO-DISPLAY or No Metal device verbatim "
        "in the decline reason so the dispatcher can route the target to Claude. "
        "Finish the assigned workflow and return a final response so this iteration exits."
    )


def command(model, effort, worktree, writable, task_prompt, resume="", interactive=False,
            allow_quiet_hook=True):
    if effort not in ("low", "medium", "high", "xhigh", "max"):
        raise ValueError("unsupported Codex effort")
    args = ["codex"]
    if not interactive:
        args += ["exec"]
    args += ["-m", model, "-c", f'model_reasoning_effort="{effort}"',
             "-c", 'approval_policy="on-request"' if interactive else 'approval_policy="never"',
             "-c", 'sandbox_mode="workspace-write"',
             "-c", "sandbox_workspace_write.network_access=true",
             "-c", 'forced_login_method="chatgpt"',
             "-c", "sandbox_workspace_write.writable_roots=" + json.dumps(writable)]
    if not interactive and allow_quiet_hook and os.environ.get("IR_QUIET_OWNER"):
        args += ["--dangerously-bypass-hook-trust", "-c", quiet_hook_override()]
        task_prompt += QUIET_WAIT_GUIDANCE
    if not interactive:
        args += ["--json"]
    if resume:
        args += ["resume", resume]
    else:
        args += ["-C", str(worktree)]
    if not (interactive and resume):
        args += [task_prompt]
    return args


def unexpected_codex_paths(worktree):
    root = Path(worktree) / ".codex"
    if root.is_symlink() or (root.exists() and not root.is_dir()):
        return [root]
    if not root.exists():
        return []
    allowed = {
        Path("rules"): lambda path: path.is_dir() and not path.is_symlink(),
        Path("rules/fleet.rules"): lambda path: path.is_file() and not path.is_symlink(),
    }
    return [
        path for path in sorted(root.rglob("*"))
        if path.relative_to(root) not in allowed
        or not allowed[path.relative_to(root)](path)
    ]


def _git_dirs(checkout):
    """(per-worktree gitdir, common gitdir) for a checkout, both absolute.

    The sandbox carves every `.git` path out of a writable root as read-only
    unless an explicit root names that exact path, and for a linked worktree
    it resolves the `.git` pointer file and protects the resolved gitdir
    (`.git/worktrees/<name>`) too. Listing only the common dir therefore
    still leaves `index.lock` / `FETCH_HEAD` unwritable — every git write
    from the worktree fails with "Operation not permitted" — so both
    directories are named explicitly.
    """
    out = subprocess.run(["git", "-C", str(checkout), "rev-parse", "--path-format=absolute",
                          "--absolute-git-dir", "--git-common-dir"],
                         check=True, capture_output=True, text=True, timeout=10).stdout.splitlines()
    if len(out) != 2 or not all(out):
        raise ValueError(f"expected worktree and common Git directories for {checkout}")
    return tuple(str(Path(path).resolve()) for path in out)


def writable_roots(worktree, state):
    gitdir, common = _git_dirs(worktree)
    roots = [str(worktree), gitdir, common, str(state)]
    for name in ("sessions", "reservations", "claims", "molecules", "locks",
                 "feedback", "plans", "logs", "alerts", "heartbeats",
                 "iteration-summaries", "amend-snapshots", "orphans", "handoff"):
        key = "FLEET_" + name.upper().replace("-", "_") + "_DIR"
        roots.append(str(Path(os.environ.get(key) or str(Path.home() / ".fleet" / name)).resolve()))
    for key in ("FLEET_CODEX_SIDECAR",):
        if os.environ.get(key):
            roots.append(str(Path(os.environ[key]).resolve().parent))
    cache = Path(os.environ.get("XDG_CACHE_HOME") or str(Path.home() / ".cache"))
    roots.append(str((cache / "irreden").resolve()))
    roots.append(str((cache / "gh").resolve()))
    if os.environ.get("IRREDEN_BUILD_DIR"):
        roots.append(str(Path(os.environ["IRREDEN_BUILD_DIR"]).resolve()))
    if os.environ.get("IR_LOCK_ROOT"):
        roots.append(str(Path(os.environ["IR_LOCK_ROOT"]).resolve()))
    elif os.environ.get("XDG_RUNTIME_DIR"):
        roots.append(str(Path(os.environ["XDG_RUNTIME_DIR"]) / "irreden/locks"))
    # The worker's downstream twin is its only other editable source checkout.
    twin = Path(common).parent / "creations/game/.claude/worktrees" / worktree.name
    if twin.is_dir():
        roots.append(str(twin.resolve()))
        roots.extend(_git_dirs(twin))
        # ir_default_build_dir puts a creation's build outside its source tree.
        roots.append(str((Path(common).parent / f"build-game-{worktree.name}").resolve()))
    return list(dict.fromkeys(roots))


def observe(event, sidecar, state, model):
    kind = event.get("type")
    if kind == "thread.started":
        sid = event.get("thread_id", "")
        if not re.fullmatch(r"[a-zA-Z0-9_-]+", sid):
            raise ValueError("invalid Codex thread ID")
        data = json.loads(sidecar.read_text()) if sidecar.exists() else {}
        data.update(session_id=sid, runtime="codex")
        atomic_json(sidecar, data)
    elif kind == "item.completed":
        item = event.get("item", {})
        if item.get("type") == "agent_message":
            print(item.get("text", ""), flush=True)
    elif kind == "turn.completed":
        atomic_json(state / "codex-usage" / (sidecar.stem + ".json"),
                    {"model": model, "observed_at": int(time.time()),
                     "usage": event.get("usage", {})})
    if kind in ("error", "turn.failed"):
        detail = event.get("error", event.get("message", event))
        message = json.dumps(detail)
        print(f"codex: {message}", file=sys.stderr, flush=True)
        return True
    return False


def session_cli(roots):
    """The CLI this session starts, for its checks and its launch alike."""
    found = require_codex()
    return check_cli(found, roots) if is_windows() else found


def preflight_blocked(state, worktree, kind, exc):
    """Record a launch this host is not fit for and return its exit status.

    The dispatcher already respects the provider cooldown and the wrapper
    preserves resumable sessions for exit 2. Fail before spending a model
    iteration discovering the same host defect.
    """
    atomic_json(state / "runtime-cooldown/codex.json",
                {"until": int(time.time()) + 900, "kind": kind,
                 "worktree": str(worktree), "reason": str(exc)})
    print(f"fleet-codex: preflight blocked; no model launched: {exc}", file=sys.stderr)
    return 2


def run(args):
    worktree = Path.cwd().resolve()
    if worktree.parent.name != "worktrees" or worktree.parent.parent.name != ".claude":
        raise ValueError("Codex fleet sessions require a dedicated fleet worktree")
    state = Path(os.environ.get("FLEET_STATE_DIR") or str(Path.home() / ".fleet/state")).resolve()
    if args.doctor:
        roots = writable_roots(worktree, state)
        cli = session_cli(roots)
        policy = prepare(worktree, args.role)
        count = check(policy, args.role, cli)
        checks = probe(worktree, roots, cli)
        report = {"policy_checks": count, "sandbox_writes": checks, "displays": probe_display()}
        if is_windows():
            env = launch_environment(os.environ)
            report["shell"] = probe_shell(worktree, roots, env,
                                          protected_paths(env, cli), cli)
        print(json.dumps(report, indent=2))
        return 0
    if args.prepare or args.check:
        cli = session_cli(writable_roots(worktree, state)) if args.check else None
        policy = prepare(worktree, args.role)
        if args.check:
            print(f"fleet-codex: {check(policy, args.role, cli)} command-policy checks passed")
        else:
            print(policy)
        return 0
    target = os.environ.get("FLEET_DISPATCH_TARGET", "")
    if args.role in BATCH_ROLES and target:
        raise ValueError("Codex batch roles require an empty dispatch target")
    if args.role not in (*BATCH_ROLES, "opus-architect") and not target:
        raise ValueError("Codex transient session requires an explicit dispatch target")
    sidecar = Path(os.environ.get("FLEET_CODEX_SIDECAR", str(state / "codex-architect.json")))
    unexpected = unexpected_codex_paths(worktree)
    if unexpected and not args.interactive and os.environ.get("IR_QUIET_OWNER"):
        paths = ", ".join(str(path) for path in unexpected)
        print(f"fleet-codex: quiet hook disabled; unexpected Codex configuration: {paths}",
              file=sys.stderr)
    brief = "" if args.resume else merged_refs_brief_from(state / "state.json", target)
    task_prompt = prompt(args.role, args.mode, target, args.model, args.effort, worktree, brief)
    if is_windows():
        task_prompt += WINDOWS_SHELL_GUIDANCE
    roots = writable_roots(worktree, state)
    argv = command(args.model, args.effort, worktree, roots, task_prompt,
                   args.resume, args.interactive,
                   allow_quiet_hook=not unexpected)
    if args.print_launch:
        print(json.dumps(argv))
        return 0
    try:
        argv[0] = session_cli(roots)
    except (ValueError, OSError) as exc:
        if args.interactive or not is_windows():
            raise
        return preflight_blocked(state, worktree, "shell", exc)
    prepare(worktree, args.role)
    env = launch_environment(dict(os.environ, FLEET_RUNTIME="codex", FLEET_ROLE=args.role,
                                  FLEET_ASSIGNED_WORKTREE=str(worktree)))
    if not args.interactive:
        checks = [("permissions", lambda: probe(worktree, roots, argv[0]))]
        if is_windows():
            checks.append(("shell", lambda: probe_shell(
                worktree, roots, env, protected_paths(env, argv[0]), argv[0])))
        if args.role in DISPLAY_ROLES:
            checks.append(("display", probe_display))
        for kind, check_host in checks:
            try:
                check_host()
            except (ValueError, OSError, subprocess.SubprocessError) as exc:
                return preflight_blocked(state, worktree, kind, exc)
    # Saved CLI subscription login is intentional; never inherit an API billing override.
    env.pop("CODEX_API_KEY", None)
    env.pop("OPENAI_API_KEY", None)
    if args.interactive:
        return subprocess.call(argv, env=env)
    log_dir = state / "codex-events"
    log_dir.mkdir(parents=True, exist_ok=True)
    failed = False
    completed = False
    failure_messages = []
    with (log_dir / f"{sidecar.stem}-{time.time_ns()}.jsonl").open("w") as log, \
            tempfile.TemporaryFile(mode="w+") as errors:
        if lease_id := env.pop("FLEET_QUIET_LEASE_ID", ""):
            helper = ROOT / "engine/tools/lib/quiet_window.py"
            try:
                subprocess.run([sys.executable, str(helper), "launch",
                                env["IR_QUIET_OWNER"], lease_id], check=False)
            except OSError as exc:
                print(f"fleet-codex: quiet launch stamp unavailable: {exc}", file=sys.stderr)
        try:
            # `codex exec` appends piped standard input to its prompt and reads it to
            # the end first: an inherited pipe that never closes starts no session.
            with resuming(sidecar, int(time.time())) if args.resume else contextlib.nullcontext():
                proc = subprocess.Popen(argv, env=env, stdin=subprocess.DEVNULL,
                                        stdout=subprocess.PIPE, stderr=errors, text=True)
        except Unknown as exc:
            print(f"fleet-codex: resume not recorded; no model launched: {exc}", file=sys.stderr)
            if args.resume_note:
                Path(args.resume_note).write_text("")
            return 1
        register_quiet_runtime(proc.pid)
        try:
            for line in proc.stdout:
                log.write(line)
                log.flush()
                try:
                    event = json.loads(line)
                except json.JSONDecodeError:
                    print(line, end="", file=sys.stderr)
                    continue
                completed = completed or event.get("type") == "turn.completed"
                if event.get("type") in ("error", "turn.failed"):
                    detail = event.get("error", event.get("message", event))
                    failure_messages.append(json.dumps(detail))
                failed = observe(event, sidecar, state, args.model) or failed
            rc = proc.wait()
            errors.seek(0)
            stderr = errors.read()
            if stderr:
                print(stderr, end="", file=sys.stderr)
                if rc:
                    failure_messages.append(stderr)
                    failed = observe({"type": "error", "message": stderr},
                                     sidecar, state, args.model) or failed
        finally:
            if proc.poll() is None:
                proc.terminate()
                try:
                    proc.wait(timeout=10)
                except subprocess.TimeoutExpired:
                    proc.kill()
                    proc.wait()
    ended_failed = bool(rc or (failed and not completed))
    if not completed and ended_failed:
        message = "\n".join(failure_messages)
        explicit = re.search(r"(?:hit|reached|exceeded).{0,40}(?:usage|rate)[ _-]?limit|"
                             r"usage limit|quota (?:exceeded|blocked|limit)",
                             message, re.I)
        throttle = re.search(r"(?:last status:\s*)?429 Too Many Requests", message, re.I)
        if explicit or throttle:
            quota_flag = os.environ.get("FLEET_QUOTA_FLAG")
            if quota_flag:
                Path(quota_flag).touch()
            atomic_json(state / "runtime-cooldown" / "codex.json",
                        {"until": int(time.time()) + 900,
                         "kind": "usage" if explicit else "429", "reason": message})
            if explicit:
                atomic_json(state / "codex-usage-wall.json",
                            {"observed_at": int(time.time()), "reason": "explicit-refusal"})
    return rc or int(failed or not completed)


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--role", choices=ROLES, default="opus-architect")
    parser.add_argument("--model", default=CODEX_MODELS["fable"])
    parser.add_argument("--effort", default="xhigh")
    parser.add_argument("--mode", default="live")
    parser.add_argument("--resume", default="")
    parser.add_argument("--resume-note", default="",
                        help="file to empty when the resume is not started because its time "
                             "cannot be recorded; Codex may exit with any status")
    parser.add_argument("--interactive", action="store_true")
    parser.add_argument("--print-launch", action="store_true")
    parser.add_argument("--prepare", action="store_true",
                        help="write this worktree's role permissions")
    parser.add_argument("--check", action="store_true", help="prepare and verify command decisions")
    parser.add_argument("--doctor", action="store_true",
                        help="check policy and actual sandbox writes without a model call")
    try:
        return run(parser.parse_args(argv))
    except (ValueError, OSError, subprocess.SubprocessError) as exc:
        print(f"fleet-codex: {exc}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())
