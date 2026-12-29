"""Read fleet suites from a pull request merged onto master's exact tip.

`take_trial` reads the whole fast tier of the merged tree. `read_suites` reads
named suites, inside the tier or not, on a commit or on a merged tree. The two
keep separate records, so a few suites never pass for a tree's full reading.
"""

from __future__ import annotations

import datetime as dt
import json
import math
import os
import re
import shutil
import subprocess
import time
import urllib.parse
from pathlib import Path

import fleet_master_ci
import fleet_master_reading as reading

DEFAULT_DEADLINE_SECONDS = 300
PASS = "pass"
FAIL = "fail"
SKIP = "skip"
ABSENT = "absent"
SUITE_READINGS = (PASS, FAIL, SKIP, ABSENT)
# What a record says of a suite that hung on this host. It is no reading: a busy
# host makes a healthy suite slow. `_settled` turns it into FAIL, or raises.
TIMEOUT = "timeout"
# The time a named suite gets. Below the budget, so the runner reports a hang
# itself, and above what a healthy suite takes on a loaded host.
SUITE_LIMIT_SECONDS = 180
# What the runner keeps of the budget to report a suite it stopped.
REPORT_SECONDS = 10
# How long a recorded timeout stands before the suite is run again.
TIMEOUT_RETRY_SECONDS = 3600
# For the trial commit alone: a suite that reads the Git identity has to answer
# as it does in the hosted run and in the reading after a merge.
TRIAL_IDENTITY = {
    "GIT_AUTHOR_NAME": "fleet trial merge",
    "GIT_AUTHOR_EMAIL": "fleet-trial@invalid",
    "GIT_COMMITTER_NAME": "fleet trial merge",
    "GIT_COMMITTER_EMAIL": "fleet-trial@invalid",
}


class TrialMergeError(RuntimeError):
    """A trial tree or its collision could not be read."""


def _checked(result: subprocess.CompletedProcess, label: str) -> str:
    try:
        return reading._checked(result, label)
    except reading.MasterReadingError as exc:
        raise TrialMergeError(str(exc)) from exc


def _child_env(env):
    child_env = dict(os.environ if env is None else env)
    child_env.pop("GH_TOKEN", None)
    child_env.pop("GITHUB_TOKEN", None)
    return child_env


def _checkout_tree(clone, tree, parents, deadline, env, runner, clock):
    commit_args = ["git", "commit-tree", tree, "-m", "trial merge"]
    for parent in parents:
        commit_args.extend(["-p", parent])
    synthetic = _checked(
        runner(commit_args, clone, deadline, {**env, **TRIAL_IDENTITY}, clock), "trial commit"
    )
    _checked(
        runner(["git", "reset", "--hard", synthetic], clone, deadline, env, clock),
        "trial checkout",
    )
    _checked(
        runner(["git", "clean", "-ffdx"], clone, deadline, env, clock),
        "trial clean",
    )


def _read_suites(clone, suites, deadline, env, runner, clock):
    started = clock()
    verdict, failed, passed, error = reading.run_suites(
        clone, suites, deadline, env, runner, clock
    )
    result = {
        "verdict": verdict,
        "suites": list(suites),
        "failed_suites": failed,
        "passed_suites": passed,
        "failures_complete": verdict == "red",
        "elapsed_seconds": round(clock() - started, 3),
    }
    if error:
        result["error"] = error
    return result


def _tree_for(clone, head, tip, deadline, env, runner, clock):
    result = runner(
        ["git", "merge-tree", "--write-tree", tip, head],
        clone,
        deadline,
        env,
        clock,
    )
    return _checked(result, "merge tree").splitlines()[0].strip()


def _prepare(repository, head, tip, origin_url, fleet_root, deadline, env, runner, clock,
             reference_repo, clone=None):
    if clone is None:
        clone, _records, _commits = reading.reading_paths(fleet_root, repository)
    reading._prepare_clone(
        clone,
        origin_url,
        tip,
        deadline,
        runner,
        env,
        clock,
        reference_repo,
    )
    if head:
        _checked(runner(["git", "fetch", "origin", head], clone, deadline, env, clock),
                 "head fetch")
    return clone


def _trial_index_path(fleet_root, repository, head, tip):
    key = repository.replace("/", "_")
    return Path(fleet_root) / "trial-merge" / key / f"{head}.{tip}.json"


def read_trial(fleet_root: Path, repository: str, head: str, tip: str) -> dict | None:
    try:
        index = json.loads(
            _trial_index_path(fleet_root, repository, head, tip).read_text(encoding="utf-8")
        )
    except (OSError, ValueError):
        return None
    tree = index.get("tree") if isinstance(index, dict) else None
    record = reading.read_tree_record(fleet_root, repository, str(tree or ""))
    if record is None or not reading.names_every_failure(record):
        return None
    return dict(record, head=head, tip=tip)


def _write_trial_index(fleet_root, repository, head, tip, tree):
    reading._write_atomic(
        _trial_index_path(fleet_root, repository, head, tip),
        {"repository": repository, "head": head, "tip": tip, "tree": tree},
    )


def take_trial(
    repository: str,
    head: str,
    tip: str,
    origin_url: str,
    fleet_root: Path,
    *,
    deadline_seconds: float = DEFAULT_DEADLINE_SECONDS,
    runner=reading._run_process,
    clock=time.monotonic,
    env: dict | None = None,
    reference_repo: Path | None = None,
) -> dict:
    """Take or reuse the full fast-tier reading of one head-on-tip tree."""
    started = clock()
    fixture_path = os.environ.get("FLEET_TRIAL_MERGE_FIXTURE")
    if fixture_path:
        try:
            fixture = json.loads(Path(fixture_path).read_text(encoding="utf-8"))
            selected = fixture.get(f"{head}:{tip}", fixture.get("default"))
            if not isinstance(selected, dict):
                raise ValueError("fixture has no head/tip or default reading")
            verdict = str(selected["verdict"])
            if verdict not in {"green", "red", "unread", "not-applicable"}:
                raise ValueError(f"invalid fixture verdict {verdict!r}")
            tree = str(selected.get("tree") or f"tree-{head[:8]}-{tip[:8]}")
            record = {
                "repository": repository,
                "commit": head,
                "tree": tree,
                "head": head,
                "tip": tip,
                "verdict": verdict,
                "suites": [str(name) for name in selected.get("suites") or []],
                "failed_suites": [
                    str(name) for name in selected.get("failed_suites") or []
                ],
                "passed_suites": reading.fixture_passed(selected),
                "failures_complete": verdict == "red",
                "elapsed_seconds": float(selected.get("elapsed_seconds") or 0),
                "attempted_at": reading._utc_now(),
                "delivered_issue": None,
            }
            if selected.get("error"):
                record["error"] = str(selected["error"])
            if selected.get("collision_commit"):
                key = search_key(head, tip, record["failed_suites"])
                record["collision_searches"] = {
                    key: {"commit": str(selected["collision_commit"])}
                }
            reading.write_tree_record(fleet_root, repository, record)
            _write_trial_index(fleet_root, repository, head, tip, tree)
            return record
        except (OSError, TypeError, ValueError, KeyError) as exc:
            return {
                "repository": repository,
                "commit": head,
                "tree": "",
                "head": head,
                "tip": tip,
                "verdict": "unread",
                "suites": [],
                "failed_suites": [],
                "elapsed_seconds": 0.0,
                "error": f"fixture: {type(exc).__name__}: {exc}",
            }
    deadline = started + deadline_seconds - min(5.0, deadline_seconds * 0.05)
    child_env = _child_env(env)
    tree = ""
    suites = []
    try:
        clone = _prepare(
            repository, head, tip, origin_url, fleet_root, deadline, child_env, runner, clock,
            reference_repo,
        )
        tree = _tree_for(clone, head, tip, deadline, child_env, runner, clock)
        manifest = clone / reading.FAST_MANIFEST
        suites = reading._manifest_suites(manifest) if manifest.is_file() else []
        prior = reading.read_tree_record(fleet_root, repository, tree)
        if reading.record_covers(prior, suites):
            _write_trial_index(fleet_root, repository, head, tip, tree)
            return dict(prior, head=head, tip=tip, reused=True)
        _checkout_tree(clone, tree, [tip, head], deadline, child_env, runner, clock)
        result = _read_suites(clone, suites, deadline, child_env, runner, clock)
    except (
        OSError,
        TimeoutError,
        subprocess.SubprocessError,
        reading.MasterReadingError,
        TrialMergeError,
    ) as exc:
        result = {
            "verdict": "unread",
            "suites": suites,
            "failed_suites": [],
            "elapsed_seconds": round(clock() - started, 3),
            "error": f"{type(exc).__name__}: {exc}",
        }
    result["elapsed_seconds"] = round(clock() - started, 3)
    record = {
        "repository": repository,
        "commit": head,
        "tree": tree or f"unread-{head}-{tip}",
        "head": head,
        "tip": tip,
        "delivered_issue": None,
        "attempted_at": reading._utc_now(),
        **result,
    }
    if tree:
        reading.write_tree_record(fleet_root, repository, record)
        _write_trial_index(fleet_root, repository, head, tip, tree)
    return record


def search_key(head: str, tip: str, failed_suites: list[str]) -> str:
    """Names one collision search in a tree record's `collision_searches`."""
    return " ".join([head, tip, *sorted(failed_suites)])


def find_collision(
    repository: str,
    head: str,
    tip: str,
    failed_suites: list[str],
    origin_url: str,
    fleet_root: Path,
    *,
    deadline_seconds: float = DEFAULT_DEADLINE_SECONDS,
    runner=reading._run_process,
    clock=time.monotonic,
    env: dict | None = None,
    reference_repo: Path | None = None,
) -> str | None:
    """Return the first master commit that makes the failed suites red, if any."""
    if not failed_suites:
        raise TrialMergeError("red trial named no failed suites")
    started = clock()
    deadline = started + deadline_seconds - min(5.0, deadline_seconds * 0.05)
    child_env = _child_env(env)
    clone = _prepare(
        repository, head, tip, origin_url, fleet_root, deadline, child_env, runner, clock,
        reference_repo,
    )
    base = _checked(
        runner(["git", "merge-base", head, tip], clone, deadline, child_env, clock),
        "merge base",
    )
    commits = _checked(
        runner(
            ["git", "rev-list", "--first-parent", "--reverse", f"{base}..{tip}"],
            clone,
            deadline,
            child_env,
            clock,
        ),
        "first-parent history",
    ).splitlines()
    if not commits:
        raise TrialMergeError("master has no first-parent commits after the merge base")

    def fails(candidate):
        tree = _tree_for(clone, head, candidate, deadline, child_env, runner, clock)
        _checkout_tree(clone, tree, [candidate, head], deadline, child_env, runner, clock)
        for suite in failed_suites:
            if not (clone / reading.RUNNER.parent / suite).is_file():
                continue
            result = _read_suites(clone, [suite], deadline, child_env, runner, clock)
            if result["verdict"] == "unread":
                raise TrialMergeError(
                    f"collision search could not read {suite}: "
                    f"{result.get('error') or 'no usable reading'}"
                )
            if result["verdict"] == "red":
                return True
        return False

    if fails(base):
        return None

    low, high = 0, len(commits) - 1
    while low < high:
        middle = (low + high) // 2
        if fails(commits[middle]):
            high = middle
        else:
            low = middle + 1
    if not fails(commits[low]):
        raise TrialMergeError("failed suites did not reproduce on master's tip")
    return commits[low]


def _read_suite(clone, suite, deadline, env, runner, clock):
    """One of SUITE_READINGS or TIMEOUT for one suite of a prepared checkout,
    else what went wrong. A failure counts only when a second run repeats it.
    TIMEOUT takes the runner's own report of a run that had the whole
    SUITE_LIMIT_SECONDS, or of the repeat of a failure, whatever time that had."""
    if not (clone / reading.RUNNER.parent / suite).is_file():
        return ABSENT
    for attempt in range(2):
        left = math.floor(reading._remaining(deadline, clock)) - REPORT_SECONDS
        timeout = max(1, min(SUITE_LIMIT_SECONDS, left))
        result = runner(
            [shutil.which("bash") or "bash", str(reading.RUNNER), "--only", suite,
             "--timeout", str(timeout)],
            clone, deadline, env, clock,
        )
        if result.returncode == 0:
            value = PASS if suite in reading.passed_suites(result) else SKIP
            return value if attempt == 0 else f"it failed once, then read {value}"
        failures = reading._failures(result)
        if result.returncode == 1 and failures == [(suite, f"timed out after {timeout}s")]:
            if attempt or timeout == SUITE_LIMIT_SECONDS:
                return TIMEOUT
            return f"it timed out after the {timeout}s that were left of its {SUITE_LIMIT_SECONDS}s"
        if (result.returncode != 1 or [name for name, _kind in failures] != [suite]
                or not failures[0][1].startswith("exit ")):
            return f"the runner exited {result.returncode} without one plain failure"
    return FAIL


def _suite_record_path(fleet_root, repository, commit, head, suite):
    """One file per suite: the merge lane and the master-red search read the same
    commits at the same time under different locks, and a shared file would lose
    one writer's readings."""
    key = repository.replace("/", "_")
    tree = f"{head}.{commit}" if head else commit
    name = f"{tree}.{urllib.parse.quote(suite, safe='')}.json"
    return Path(fleet_root) / "trial-merge" / key / "suites" / name


def _suite_record(fleet_root, repository, commit, head, suite):
    try:
        record = json.loads(
            _suite_record_path(fleet_root, repository, commit, head, suite)
            .read_text(encoding="utf-8")
        )
    except (OSError, ValueError):
        return {}
    return record if isinstance(record, dict) else {}


def _record_suite(fleet_root, repository, commit, head, suite, value):
    reading._write_atomic(
        _suite_record_path(fleet_root, repository, commit, head, suite),
        {
            "repository": repository,
            "commit": commit,
            "head": head,
            "suite": suite,
            "reading": value,
            "attempted_at": reading._utc_now(),
        },
    )


def _timeout_stands(fleet_root, repository, commit, head, suite):
    """Whether the recorded timeout is too recent for the suite to run again."""
    record = _suite_record(fleet_root, repository, commit, head, suite)
    try:
        now, then = (dt.datetime.fromisoformat(stamp.replace("Z", "+00:00"))
                     for stamp in (reading._utc_now(), record["attempted_at"]))
        return 0 <= (now - then).total_seconds() < TIMEOUT_RETRY_SECONDS
    except (AttributeError, KeyError, TypeError, ValueError):
        return False


def _reading_lock(fleet_root, repository, commit, head, suite, wait_seconds):
    """One reader of a suite on a tree at a time, whichever tool it runs for."""
    record = _suite_record_path(fleet_root, repository, commit, head, suite)
    return fleet_master_ci.tool_lock(
        f"{record.parent.parent.name}.{record.stem}", Path(fleet_root) / "state", wait_seconds)


def _where(commit, head):
    return f"{head[:9]} on {commit[:9]}" if head else commit[:9]


def _settled(suite, value, hosted, commit, head):
    """`value` as one of SUITE_READINGS. A timeout is a failure when `hosted`
    answers for the suite, and otherwise no usable reading."""
    if value != TIMEOUT:
        return value
    if hosted is not None and hosted(suite):
        return FAIL
    raise TrialMergeError(
        f"no usable reading of {suite} on {_where(commit, head)}: it timed out on this host, "
        "and no hosted run of that commit fails it")


def _recorded_suites(fleet_root, repository, commit, suites, head):
    """What the records say of `suites`: SUITE_READINGS values, or TIMEOUT."""
    known = {
        name: value
        for name in suites
        if (value := _suite_record(fleet_root, repository, commit, head, name).get("reading"))
        in (*SUITE_READINGS, TIMEOUT)
    }
    tier = (
        read_trial(fleet_root, repository, head, commit)
        if head
        else reading.read_commit_record(fleet_root, repository, commit)
    )
    if reading.record_covers(tier, []):
        known.update(dict.fromkeys(tier.get("passed_suites") or [], PASS))
        known.update(dict.fromkeys(tier.get("failed_suites") or [], FAIL))
    return {name: known[name] for name in suites if name in known}


def _answered_suites(fleet_root, repository, commit, suites, hosted, head):
    """`(what the records say of the suites, {suite: its hosted run or None})`, with
    `hosted` asked only when one of them hung. Asking takes time, in which another
    reader can replace a record, so the records are read after the last answer."""
    known = _recorded_suites(fleet_root, repository, commit, suites, head)
    if hosted is None or TIMEOUT not in known.values():
        return known, {}
    # Of every suite: one of the others can have hung by the second look.
    runs = {name: hosted(name) for name in suites}
    return _recorded_suites(fleet_root, repository, commit, suites, head), runs


def _on_record(fleet_root, repository, commit, suite, hosted, head):
    """What the records answer for `suite`, or None when it has to be run.
    TrialMergeError while a timeout that `hosted` does not answer for is too
    recent for another run."""
    known, runs = _answered_suites(fleet_root, repository, commit, [suite], hosted, head)
    value = known.get(suite)
    try:
        return value and _settled(suite, value, runs.get, commit, head)
    except TrialMergeError:
        if _timeout_stands(fleet_root, repository, commit, head, suite):
            raise
        return None


def known_suites(
    fleet_root: Path, repository: str, commit: str, suites: list[str], *,
    head: str | None = None, hosted=None,
) -> dict[str, str]:
    """`{suite: one of SUITE_READINGS}` for each of `suites` that a record
    already answers on `commit`, or on `head` merged onto it. A tier reading
    answers only for the suites it says passed or failed.

    `hosted(suite)` names the hosted run of exactly `commit` that fails the
    suite, or is None; a merged tree has no hosted run, so it goes without. A
    recorded timeout is a failure while `hosted` answers for it. Otherwise it
    raises TrialMergeError, however old it is: the suite was read, and hung."""
    known, runs = _answered_suites(fleet_root, repository, commit, suites, hosted, head)
    return {name: _settled(name, value, runs.get, commit, head) for name, value in known.items()}


def known_failures(
    fleet_root: Path, repository: str, commit: str, suites: list[str], hosted,
) -> dict[str, str | None]:
    """`{suite: the hosted run that confirms its hang, or None for a plain
    failure}` for each of `suites` that the records fail on `commit`. One look at
    the records, after the last answer of `hosted`, gives all of it, so a hang never
    passes for a plain failure. TrialMergeError when no record answers for one of
    them, or `hosted` does not for a hang."""
    known, runs = _answered_suites(fleet_root, repository, commit, suites, hosted, None)
    unread = [name for name in suites if name not in known]
    if unread:
        raise TrialMergeError(
            f"no reading on record answers for {', '.join(unread)} on {commit[:9]}")
    return {name: runs[name] if value == TIMEOUT else None for name, value in known.items()
            if _settled(name, value, runs.get, commit, None) == FAIL}


def replaced_failures(
    fleet_root: Path, repository: str, commit: str, cited: dict[str, str], *,
    kept: bool = False,
) -> list[str]:
    """The suites of `cited`, `{suite: FAIL or TIMEOUT}` as a text says of
    `commit`, that the records now answer otherwise. A hang that became a plain
    failure is among them, and so is a suite whose record gives no reading. A
    suite without a record is one only when the caller says they were `kept`."""
    known = _recorded_suites(fleet_root, repository, commit, list(cited), None)
    return sorted(
        name for name, value in cited.items()
        if (known[name] != value if name in known
            else kept or _suite_record_path(fleet_root, repository, commit, None, name).exists()))


def timeout_label(suite: str, run: str | None) -> str:
    """`suite`, with where its failure comes from when it hung here and the
    hosted `run` fails it too."""
    return f"{suite} (timed out on this host, and {run} fails it too)" if run else suite


def labelled_timeouts(text: str) -> dict[str, str]:
    """`{suite: run}` for each `timeout_label` of a suite in backticks in `text`."""
    return dict(re.findall(
        r"`([^`]+)` \(timed out on this host, and (hosted run \d+) fails it too\)", text))


def read_suites(
    repository: str,
    commit: str,
    suites: list[str],
    origin_url: str,
    fleet_root: Path,
    *,
    head: str | None = None,
    hosted=None,
    deadline_seconds: float = DEFAULT_DEADLINE_SECONDS,
    runner=reading._run_process,
    clock=time.monotonic,
    env: dict | None = None,
    reference_repo: Path | None = None,
    clone: Path | None = None,
) -> dict[str, str]:
    """`{suite: one of SUITE_READINGS}` for every one of `suites` on `commit`,
    or on `head` merged onto it. Raises TrialMergeError when any of them has no
    usable reading; the ones read before it are kept for the next call. `clone`
    is a caller's own checkout to read in, instead of the merge lane's.
    `hosted` is as in `known_suites`. A timeout it does not answer for is run
    again once TIMEOUT_RETRY_SECONDS have passed, and costs no run before. A
    suite that another reader is running is waited for, inside the deadline, and
    its record then answers here too."""
    def on_record(name):
        return _on_record(fleet_root, repository, commit, name, hosted, head)

    known = {name: value for name in suites if (value := on_record(name))}
    missing = [name for name in suites if name not in known]
    if not missing:
        return known
    deadline = clock() + deadline_seconds
    fixture_path = os.environ.get("FLEET_TRIAL_MERGE_FIXTURE")
    if fixture_path:
        fixture = json.loads(Path(fixture_path).read_text(encoding="utf-8"))
        rows = (fixture.get("suites") or {}).get(f"{head}:{commit}" if head else commit) or {}

        def read(suite):
            return str(rows.get(suite))
    else:
        child_env = _child_env(env)
        clone = _prepare(
            repository, head, commit, origin_url, fleet_root, deadline, child_env,
            runner, clock, reference_repo, clone,
        )
        if head:
            tree = _tree_for(clone, head, commit, deadline, child_env, runner, clock)
            _checkout_tree(clone, tree, [commit, head], deadline, child_env, runner, clock)

        def read(suite):
            return _read_suite(clone, suite, deadline, child_env, runner, clock)
    for suite in missing:
        unusable = f"no usable reading of {suite} on {_where(commit, head)}"
        try:
            with _reading_lock(fleet_root, repository, commit, head, suite, deadline - clock()):
                known[suite] = on_record(suite)
                if known[suite] is None:
                    value = read(suite)
                    if value not in (*SUITE_READINGS, TIMEOUT):
                        raise TrialMergeError(f"{unusable}: {value}")
                    _record_suite(fleet_root, repository, commit, head, suite, value)
                    known[suite] = _settled(suite, value, hosted, commit, head)
        except fleet_master_ci.LockHeld as exc:
            raise TrialMergeError(f"{unusable}: another run on this host still reads it") from exc
    return known
