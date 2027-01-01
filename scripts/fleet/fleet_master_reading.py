#!/usr/bin/env python3
"""Read the fast fleet tier from an exact repository tree."""

from __future__ import annotations

import argparse
import datetime as dt
import json
import math
import os
import re
import shutil
import signal
import subprocess
import tempfile
import time
from pathlib import Path

ENGINE_REPO = "jakildev/IrredenEngine"
DEFAULT_DEADLINE_SECONDS = 300
FAST_MANIFEST = Path("scripts/fleet/tests/tier_fast.txt")
RUNNER = Path("scripts/fleet/tests/run_all.sh")
UNREAD_THRESHOLD = 3
FAIL_RE = re.compile(r"^FAIL  (?P<name>\S+) \((?P<kind>[^)\n]+)\)", re.MULTILINE)
FAILED_LIST_RE = re.compile(rf"^{re.escape(RUNNER.name)}: failed: (.+)$", re.MULTILINE)
PASS_RE = re.compile(r"^PASS  (\S+)", re.MULTILINE)


class MasterReadingError(RuntimeError):
    """An exact-tree reading could not be completed."""


def _repo_key(repository: str) -> str:
    return repository.replace("/", "_")


def _utc_now() -> str:
    return dt.datetime.now(dt.timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ")


def _write_atomic(path: Path, payload: dict | str) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    text = payload if isinstance(payload, str) else json.dumps(payload, sort_keys=True) + "\n"
    handle = tempfile.NamedTemporaryFile(
        mode="w", encoding="utf-8", dir=path.parent, delete=False
    )
    try:
        with handle:
            handle.write(text)
        os.replace(handle.name, path)
    finally:
        try:
            os.unlink(handle.name)
        except OSError:
            pass


def _remaining(deadline: float, clock) -> float:
    remaining = deadline - clock()
    if remaining <= 0:
        raise TimeoutError("master reading deadline expired")
    return remaining


def _descendant_pids(pid: int) -> list[int]:
    try:
        result = subprocess.run(
            ["ps", "-axo", "pid=,ppid="],
            capture_output=True,
            text=True,
            errors="replace",
            timeout=1,
            check=False,
        )
    except (OSError, subprocess.SubprocessError):
        return []
    children: dict[int, list[int]] = {}
    for line in result.stdout.splitlines():
        fields = line.split()
        if len(fields) != 2:
            continue
        child, parent = (int(field) for field in fields)
        children.setdefault(parent, []).append(child)
    descendants = []
    pending = list(children.get(pid, []))
    while pending:
        child = pending.pop()
        descendants.append(child)
        pending.extend(children.get(child, []))
    return descendants


def _kill_process_tree(process: subprocess.Popen) -> None:
    if os.name == "nt":
        try:
            subprocess.run(
                ["taskkill", "/PID", str(process.pid), "/T", "/F"],
                capture_output=True,
                timeout=2,
                check=False,
            )
        except (OSError, subprocess.SubprocessError):
            process.kill()
        return
    descendants = _descendant_pids(process.pid)
    for pid in [process.pid, *reversed(descendants)]:
        try:
            os.kill(pid, signal.SIGKILL)
        except ProcessLookupError:
            pass
    try:
        os.killpg(process.pid, signal.SIGKILL)
    except OSError:
        pass


def _run_process(args: list[str], cwd: Path, deadline: float, env: dict, clock=time.monotonic):
    timeout = _remaining(deadline, clock)
    process = subprocess.Popen(
        args,
        cwd=cwd,
        env=env,
        stdout=subprocess.PIPE,
        stderr=subprocess.PIPE,
        text=True,
        errors="replace",
        start_new_session=os.name != "nt",
    )
    try:
        stdout, stderr = process.communicate(timeout=timeout)
    except subprocess.TimeoutExpired as expired:
        _kill_process_tree(process)
        try:
            stdout, stderr = process.communicate(timeout=2)
        except subprocess.TimeoutExpired:
            stdout = expired.stdout or ""
            stderr = expired.stderr or ""
            if process.stdout is not None:
                process.stdout.close()
            if process.stderr is not None:
                process.stderr.close()
            try:
                process.wait(timeout=1)
            except subprocess.TimeoutExpired:
                process.kill()
        return subprocess.CompletedProcess(args, 124, stdout, stderr)
    return subprocess.CompletedProcess(args, process.returncode, stdout, stderr)


def _checked(result: subprocess.CompletedProcess, label: str) -> str:
    if result.returncode != 0:
        detail = (result.stderr or result.stdout or "").strip()[:300]
        raise MasterReadingError(f"{label}: exit {result.returncode}: {detail}")
    return (result.stdout or "").strip()


def _manifest_suites(path: Path) -> list[str]:
    return [
        line.strip()
        for line in path.read_text(encoding="utf-8").splitlines()
        if line.strip() and not line.lstrip().startswith("#")
    ]


def _failures(result: subprocess.CompletedProcess) -> list[tuple[str, str]]:
    text = f"{result.stdout or ''}\n{result.stderr or ''}"
    return [(match.group("name"), match.group("kind")) for match in FAIL_RE.finditer(text)]


def _listed_failures(result: subprocess.CompletedProcess) -> set[str]:
    """The names in the runner's closing list, which has every failed suite."""
    return set(" ".join(FAILED_LIST_RE.findall(result.stderr or "")).split())


def passed_suites(result: subprocess.CompletedProcess) -> list[str]:
    """The suites the runner says passed. Its exit status cannot tell: a run
    whose suites were all skipped exits 0 too."""
    return sorted(set(PASS_RE.findall(result.stdout or "")))


def run_suites(
    clone, suites, deadline, env, runner, clock
) -> tuple[str, list[str], list[str], str]:
    """`(verdict, failed, passed, error)` of a full tier or one named suite in
    a prepared checkout, each failure confirmed by a second run. A suite in
    neither list was skipped."""
    if not suites:
        return "not-applicable", [], [], ""
    command = [shutil.which("bash") or "bash", str(RUNNER)]
    if suites == _manifest_suites(clone / FAST_MANIFEST):
        command.extend(["--tier", "fast"])
    elif len(suites) == 1:
        command.extend(["--only", suites[0]])
    else:
        raise MasterReadingError("partial reads run exactly one suite at a time")
    # Serial merge checks share one deadline across the tier and all retries.
    env = {**env, "IR_SUITE_SLOTS": "0"}
    full = runner(command, clone, deadline, env, clock)
    failures = _failures(full)
    passed = passed_suites(full)
    if full.returncode == 0:
        return "green", [], passed, ""
    failed = sorted({name for name, _kind in failures})
    unusable = [f"{name} ({kind})" for name, kind in failures if not kind.startswith("exit ")]
    listed = _listed_failures(full)
    unusable += [
        f"{name} (not in both failure reports)"
        for name in sorted(listed.symmetric_difference(failed))
    ]
    if full.returncode != 1 or not failures or unusable:
        detail = f": {', '.join(unusable)}" if unusable else ""
        return "unread", failed, passed, f"runner did not produce a usable reading{detail}"
    confirmed = []
    for name in failed:
        timeout = max(1, min(30, math.ceil(_remaining(deadline, clock))))
        result = runner(
            [
                shutil.which("bash") or "bash",
                str(RUNNER),
                "--only",
                name,
                "--timeout",
                str(timeout),
            ],
            clone,
            deadline,
            env,
            clock,
        )
        rerun = _failures(result)
        if (
            result.returncode == 1
            and len(rerun) == 1
            and rerun[0][0] == name
            and rerun[0][1].startswith("exit ")
        ):
            confirmed.append(name)
    if confirmed == failed:
        return "red", failed, passed, ""
    return "unread", failed, passed, "runner did not produce a usable reading"


def reading_paths(fleet_root: Path, repository: str) -> tuple[Path, Path, Path]:
    root = Path(fleet_root) / "master-reading" / _repo_key(repository)
    return root / "clone", root / "records", root / "commits"


def read_commit_record(fleet_root: Path, repository: str, commit: str) -> dict | None:
    _clone, _records, commits = reading_paths(fleet_root, repository)
    path = commits / f"{commit}.json"
    try:
        payload = json.loads(path.read_text(encoding="utf-8"))
    except (OSError, ValueError):
        return None
    return payload if isinstance(payload, dict) else None


def read_tree_record(fleet_root: Path, repository: str, tree: str) -> dict | None:
    _clone, records, _commits = reading_paths(fleet_root, repository)
    try:
        payload = json.loads((records / f"{tree}.json").read_text(encoding="utf-8"))
    except (OSError, ValueError):
        return None
    return payload if isinstance(payload, dict) else None


def names_every_failure(record: dict) -> bool:
    """False for a red record that does not say its failure list is complete.
    Such a list may lack a suite that failed."""
    return record.get("verdict") != "red" or record.get("failures_complete") is True


def record_covers(record: dict | None, suites: list[str]) -> bool:
    """Whether a usable tree record answers every requested suite."""
    if not isinstance(record, dict) or record.get("verdict") not in {
        "green",
        "red",
        "not-applicable",
    } or not names_every_failure(record):
        return False
    if record.get("verdict") == "not-applicable":
        return not suites
    recorded = record.get("suites")
    return isinstance(recorded, list) and set(suites).issubset(recorded)


def write_tree_record(fleet_root: Path, repository: str, record: dict) -> None:
    """Publish one coverage-aware reading for a tree without a commit alias."""
    _clone, records, _commits = reading_paths(fleet_root, repository)
    _write_atomic(records / f"{record['tree']}.json", record)


def mark_delivered(fleet_root: Path, repository: str, commit: str, issue: int) -> dict:
    record = read_commit_record(fleet_root, repository, commit)
    if record is None:
        raise MasterReadingError(f"no reading record for {commit}")
    record["delivered_issue"] = int(issue)
    _clone, records, commits = reading_paths(fleet_root, repository)
    _write_atomic(records / f"{record['tree']}.json", record)
    _write_atomic(commits / f"{commit}.json", record)
    return record


def _publish_record(
    fleet_root: Path,
    repository: str,
    commit: str,
    tree: str,
    verdict: str,
    suites: list[str],
    failed_suites: list[str],
    elapsed: float,
    error: str = "",
    passed: list[str] | None = None,
) -> dict:
    record = {
        "repository": repository,
        "commit": commit,
        "tree": tree,
        "verdict": verdict,
        "suites": suites,
        "failed_suites": failed_suites,
        "passed_suites": passed or [],
        "failures_complete": verdict == "red",
        "elapsed_seconds": round(elapsed, 3),
        "attempted_at": _utc_now(),
        "delivered_issue": None,
    }
    if error:
        record["error"] = error[:500]
    _clone, _records, commits = reading_paths(fleet_root, repository)
    write_tree_record(fleet_root, repository, record)
    _write_atomic(commits / f"{commit}.json", record)
    return record


def fixture_passed(selected: dict) -> list[str]:
    """The suites a fixture's tier reading passed: all but the ones it lists
    as failed or skipped."""
    other = {*(selected.get("failed_suites") or []), *(selected.get("skipped_suites") or [])}
    return [str(name) for name in selected.get("suites") or [] if name not in other]


def fixture_reading(
    fixture_path: Path,
    fleet_root: Path,
    repository: str,
    commit: str,
) -> dict:
    try:
        fixture = json.loads(Path(fixture_path).read_text(encoding="utf-8"))
        selected = fixture.get(commit, fixture.get("default"))
        if not isinstance(selected, dict):
            raise ValueError("fixture has no commit or default reading")
        verdict = str(selected["verdict"])
        if verdict not in {"green", "red", "unread", "not-applicable"}:
            raise ValueError(f"invalid fixture verdict {verdict!r}")
        return _publish_record(
            fleet_root,
            repository,
            commit,
            str(selected.get("tree") or commit),
            verdict,
            [str(name) for name in selected.get("suites") or []],
            [str(name) for name in selected.get("failed_suites") or []],
            float(selected.get("elapsed_seconds") or 0),
            str(selected.get("error") or ""),
            fixture_passed(selected),
        )
    except (OSError, TypeError, ValueError, KeyError) as exc:
        return _publish_record(
            fleet_root,
            repository,
            commit,
            commit,
            "unread",
            [],
            [],
            0,
            f"fixture: {type(exc).__name__}: {exc}",
        )


def _prepare_clone(
    clone: Path,
    origin_url: str,
    commit: str,
    deadline: float,
    runner,
    env: dict,
    clock,
    reference_repo: Path | None,
) -> str:
    if not clone.exists():
        clone.parent.mkdir(parents=True, exist_ok=True)
        staging = clone.with_name(f"{clone.name}.provisioning")
        shutil.rmtree(staging, ignore_errors=True)
        clone_args = ["git", "clone", "--no-checkout", "--origin", "origin"]
        if reference_repo is not None:
            clone_args.extend(
                ["--reference-if-able", str(reference_repo), "--dissociate"]
            )
        clone_args.extend([origin_url, str(staging)])
        result = runner(
            clone_args,
            clone.parent,
            deadline,
            env,
            clock,
        )
        _checked(result, "clone")
        os.replace(staging, clone)
    _checked(
        runner(["git", "remote", "set-url", "origin", origin_url], clone, deadline, env, clock),
        "remote",
    )
    _checked(runner(["git", "fetch", "origin", commit], clone, deadline, env, clock), "fetch")
    try:
        (clone / ".git" / "index.lock").unlink()
    except FileNotFoundError:
        pass
    _checked(runner(["git", "reset", "--hard", commit], clone, deadline, env, clock), "reset")
    _checked(runner(["git", "clean", "-ffdx"], clone, deadline, env, clock), "clean")
    result = runner(["git", "rev-parse", "HEAD^{tree}"], clone, deadline, env, clock)
    return _checked(result, "tree")


def take_reading(
    repository: str,
    commit: str,
    origin_url: str,
    fleet_root: Path,
    *,
    deadline_seconds: float = DEFAULT_DEADLINE_SECONDS,
    runner=_run_process,
    clock=time.monotonic,
    env: dict | None = None,
    reference_repo: Path | None = None,
) -> dict:
    """Take or reuse the exact tree's fast-tier reading."""
    started = clock()
    publication_reserve = min(5.0, deadline_seconds * 0.05)
    deadline = started + deadline_seconds - publication_reserve
    clone, records, _commits = reading_paths(fleet_root, repository)
    child_env = dict(os.environ if env is None else env)
    tree = commit
    suites: list[str] = []
    try:
        tree = _prepare_clone(
            clone,
            origin_url,
            commit,
            deadline,
            runner,
            child_env,
            clock,
            reference_repo,
        )
        manifest = clone / FAST_MANIFEST
        suites = _manifest_suites(manifest) if manifest.is_file() else []
        prior = read_tree_record(fleet_root, repository, tree)
        if record_covers(prior, suites):
            reused = dict(prior, commit=commit)
            if prior.get("commit") != commit:
                reused["delivered_issue"] = None
            _clone, _records, commits = reading_paths(fleet_root, repository)
            _write_atomic(commits / f"{commit}.json", reused)
            return reused
        if not manifest.is_file():
            return _publish_record(
                fleet_root,
                repository,
                commit,
                tree,
                "not-applicable",
                [],
                [],
                clock() - started,
            )
        verdict, failed, passed, error = run_suites(
            clone, suites, deadline, child_env, runner, clock
        )
        return _publish_record(
            fleet_root,
            repository,
            commit,
            tree,
            verdict,
            suites,
            failed,
            clock() - started,
            error,
            passed,
        )
    except (MasterReadingError, OSError, TimeoutError, subprocess.SubprocessError) as exc:
        return _publish_record(
            fleet_root,
            repository,
            commit,
            tree,
            "unread",
            suites,
            [],
            clock() - started,
            f"{type(exc).__name__}: {exc}",
        )


def unread_streak(
    state_dir: Path, repository: str, commit: str, channel: str = "master-reading",
    *, incident: int | None = None,
) -> tuple[int, float]:
    """How many times in a row `commit` came back unread, and when last (epoch
    seconds); `(0, 0.0)` with no streak on it."""
    key = _streak_key(repository, incident)
    counter = Path(state_dir) / f"{channel}-unread" / f"{key}.json"
    try:
        saved = json.loads(counter.read_text(encoding="utf-8"))
        if saved["commit"] != commit:
            return 0, 0.0
        last = dt.datetime.fromisoformat(saved["updated_at"].replace("Z", "+00:00"))
        return int(saved["count"]), last.timestamp()
    except (OSError, ValueError, KeyError, TypeError):
        return 0, 0.0


def _streak_key(repository: str, incident: int | None) -> str:
    key = _repo_key(repository)
    return key if incident is None else f"{key}-{incident}"


def update_unread_streak(
    state_dir: Path,
    alerts_dir: Path,
    repository: str,
    commit: str,
    unread: bool,
    *,
    logger=print,
    threshold: int = UNREAD_THRESHOLD,
    channel: str = "master-reading",
    detail: str = "",
    incident: int | None = None,
) -> int:
    """Count consecutive unread attempts on `commit` in `channel`; `threshold`
    of them write one alert, with `detail` as its error line. A read one clears
    both. When supplied, the incident number scopes the streak within the repository."""
    key = _streak_key(repository, incident)
    counter = Path(state_dir) / f"{channel}-unread" / f"{key}.json"
    alert_tag = "fleet-automerge" if channel == "master-reading" else channel
    alert = Path(alerts_dir) / f"{alert_tag}-unread-{key}"
    if not unread:
        for path in (counter, alert):
            try:
                path.unlink()
            except OSError:
                pass
        return 0
    try:
        prior = json.loads(counter.read_text(encoding="utf-8"))
    except (OSError, ValueError):
        prior = {}
    count = int(prior.get("count") or 0) + 1 if prior.get("commit") == commit else 1
    try:
        _write_atomic(counter, {"commit": commit, "count": count, "updated_at": _utc_now()})
    except OSError:
        pass
    if count >= threshold:
        payload = (
            f"{channel} unread: {repository}@{commit}\n"
            f"repository={repository}\ncommit={commit}\ncount={count}\n"
            f"updated_at={_utc_now()}\n"
        ) + (f"error={detail}\n" if detail else "")
        try:
            _write_atomic(alert, payload)
        except OSError:
            pass
        if count == threshold:
            logger(
                f"{channel} for {repository}@{commit[:9]} is still unread after "
                f"{count} attempts; wrote {alert}"
            )
    return count


def origin_url(engine_root: Path, deadline_seconds: float = 30) -> str:
    deadline = time.monotonic() + deadline_seconds
    result = _run_process(
        ["git", "remote", "get-url", "origin"],
        Path(engine_root),
        deadline,
        dict(os.environ),
    )
    return _checked(result, "origin URL")


def reference_repository(engine_root: Path, deadline_seconds: float = 30) -> Path:
    deadline = time.monotonic() + deadline_seconds
    result = _run_process(
        ["git", "rev-parse", "--path-format=absolute", "--git-common-dir"],
        Path(engine_root),
        deadline,
        dict(os.environ),
    )
    return Path(_checked(result, "reference repository"))


def main(argv=None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--repo", default=ENGINE_REPO)
    parser.add_argument("--commit", required=True)
    parser.add_argument("--origin")
    parser.add_argument("--engine-root", type=Path, default=Path.cwd())
    parser.add_argument("--fleet-root", type=Path, default=Path.home() / ".fleet")
    parser.add_argument("--deadline", type=float, default=DEFAULT_DEADLINE_SECONDS)
    args = parser.parse_args(argv)
    source = args.origin or origin_url(args.engine_root)
    reference = reference_repository(args.engine_root)
    command_started = time.monotonic()
    reading = take_reading(
        args.repo,
        args.commit,
        source,
        args.fleet_root,
        deadline_seconds=args.deadline,
        reference_repo=reference,
    )
    print(
        f"verdict={reading['verdict']} commit={reading['commit']} "
        f"tree={reading['tree']} reading_wall={reading['elapsed_seconds']}s "
        f"command_wall={time.monotonic() - command_started:.3f}s"
    )
    return 0 if reading["verdict"] in {"green", "red", "not-applicable"} else 1


if __name__ == "__main__":
    raise SystemExit(main())
