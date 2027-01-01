"""Provider selection is independent of queue class and host capability."""

import argparse
import hashlib
import json
import os
import re
import subprocess
import sys
import tempfile
import time
from pathlib import Path

import fleet_decline
import fleet_gh_fallback
import fleet_github
import fleet_launch_admission as admission
from fleet_codex_usage import closed as codex_closed

RUNTIMES = ("claude", "codex")
REPO_SLUGS = {"engine": "jakildev/IrredenEngine", "game": "jakildev/irreden"}
CODEX_MODELS = {"fable": "gpt-6.3-astra", "opus": "gpt-6.3-astra", "sonnet": "gpt-6.2-sol"}
BATCH_ROLES = ("epic-steward", "design-answerer", "feedback-review", "triage",
               "platform-catchup")
CLAUDE_ONLY_BATCH_ROLES = ("platform-catchup",)
CODEX_BATCH_ROLES = tuple(role for role in BATCH_ROLES if role not in CLAUDE_ONLY_BATCH_ROLES)
ROLE_CLASSES = {"sonnet-reviewer": "sonnet", "opus-reviewer": "opus", "smoke-worker": "sonnet"}
# A review's class follows the PR, not the lane. The scout stamps each
# first-pass candidate with `review_class` from its changed paths (a core-area
# path reads "opus"), so a core PR gets one opus-class review that is final
# instead of a sonnet pass plus an opus recheck of the same surface.
# FLEET_REVIEW_FIRST_PASS_CLASS: "auto" (default) honours the stamp, "sonnet"
# or "opus" forces every first pass to that class. The opus lane is unchanged.
REVIEW_FIRST_PASS_POLICIES = ("auto", "sonnet", "opus")
# `route --explain`'s last field when a review runs on its author's provider.
REVIEW_FALLBACK = "codex-gate-closed"
TARGET_RECORDS = {
    "task": ("tasks_open",), "stack": ("tasks_open",),
    "plan": ("needs_plan",), "review": ("candidate_prs", "flagged_prs"),
    "planreview": ("plan_review",), "smoke": ("smoke_pending_prs",),
    "verdict-replay": ("candidate_prs",),
    "feedback": ("feedback_prs",), "conflict": ("semantic_conflict_prs",),
    "merge": ("merger_candidates",),
}


class DeclinedRuntimeWithheld(ValueError):
    """The routing policy requires the runtime named by a live sandbox decline."""


def atomic_json(path, data):
    path.parent.mkdir(parents=True, exist_ok=True)
    fd, temp = tempfile.mkstemp(prefix=path.name + ".", dir=path.parent)
    try:
        with os.fdopen(fd, "w") as stream:
            json.dump(data, stream)
            stream.write("\n")
            stream.flush()
            os.fsync(stream.fileno())
        os.replace(temp, path)
    finally:
        Path(temp).unlink(missing_ok=True)


def routing_problem(state, key, message=None):
    """Warn once, then maintain an alert after three identical route failures."""
    tag = hashlib.sha256(key.encode()).hexdigest()[:16]
    path = Path(state) / "runtime-problems" / (tag + ".json")
    alerts = Path(os.environ.get("FLEET_ALERTS_DIR", str(Path(state).parent / "alerts")))
    alert = alerts / ("fleet-runtime-" + tag)
    if message is None:
        path.unlink(missing_ok=True)
        alert.unlink(missing_ok=True)
        return
    previous = json.loads(path.read_text()) if path.exists() else {}
    count = previous.get("count", 0) + 1 if previous.get("reason") == message else 1
    data = dict(key=key, reason=message, count=count, observed_at=int(time.time()))
    atomic_json(path, data)
    if count >= 3:
        atomic_json(alert, data)
    if count in (1, 3):
        suffix = " (alert recorded)" if count == 3 else ""
        print(f"fleet-runtime: {key}: {message}{suffix}", file=sys.stderr)


PR_KINDS = {"review", "verdict-replay", "smoke", "feedback", "conflict", "merge"}
ISSUE_KINDS = {"task", "stack", "plan", "planreview"}
# An issue can sit in any open-issue slice while a record keyed on it is live
# (a `plan` target is a needs_plan row, never a task row), so issue kinds
# check the union: pruning a live record resets its count below the alert
# threshold.
ISSUE_FIELDS = ("tasks", "needs_plan", "plan_review")


def _live_fields(kind):
    return ("prs",) if kind in PR_KINDS else ISSUE_FIELDS


def _live_numbers(repo_state, kind):
    rows = []
    for field in _live_fields(kind):
        if field == "tasks":
            tasks = repo_state.get("tasks") or {}
            rows += [*(tasks.get("open") or []), *(tasks.get("in_progress") or []),
                     *(tasks.get("plan_gated") or [])]
        else:
            rows += repo_state.get(field) or []
    numbers = set()
    for row in rows:
        # tasks.plan_gated holds bare issue numbers, not issue records.
        n = row.get("number", row.get("issue", row.get("id", ""))) \
            if isinstance(row, dict) else row
        if n not in (None, ""):
            numbers.add(str(n).lstrip("#"))
    return numbers


def _parked_conflict(pr):
    labels = pr.get("labels")
    return (pr.get("mergeable") == "CONFLICTING" and isinstance(labels, list)
            and all(isinstance(label, str) for label in labels)
            and admission.merge_refusal(admission.without_claims(labels)) is not None)


def prune(state, alerts_dir=None):
    """Drop closed targets and merge routes for durably parked conflicts.

    A merged or closed target never routes again, so its record can never
    clear itself; `target_record` raising "target missing from projection"
    is the routing-time symptom of that fact, so re-derive liveness from
    state.json rather than trusting that any one reason string caused it.
    """
    state_dir = Path(state)
    alerts_dir = Path(alerts_dir or os.environ.get(
        "FLEET_ALERTS_DIR", str(state_dir.parent / "alerts")))
    try:
        snapshot = json.loads((state_dir / "state.json").read_text())
    except (OSError, ValueError):
        return []
    degraded = set(snapshot.get("degraded") or [])
    repos = snapshot.get("repos") or {}
    removed = []
    for path in sorted((state_dir / "runtime-problems").glob("*.json")):
        try:
            record = json.loads(path.read_text())
        except (OSError, ValueError):
            continue
        parts = (record.get("key") or "").split(":")
        if len(parts) < 4:
            continue
        kind, repo, number = parts[1], parts[2], parts[3]
        if (kind not in PR_KINDS and kind not in ISSUE_KINDS) or repo not in repos \
                or not number.isdigit():
            continue
        if any(f"{repo}.{field}" in degraded for field in _live_fields(kind)):
            continue
        if len(parts) == 4 and parts[:2] == ["route", "merge"]:
            prs = repos[repo].get("prs")
            if not isinstance(prs, list):
                continue
            if any(not isinstance(pr, dict) or not pr.get("number")
                   or (str(pr["number"]).lstrip("#") == number and not _parked_conflict(pr))
                   for pr in prs):
                continue
        elif number in _live_numbers(repos[repo], kind):
            continue
        path.unlink(missing_ok=True)
        (alerts_dir / ("fleet-runtime-" + path.stem)).unlink(missing_ok=True)
        removed.append(record.get("key"))
    return removed


def target_record(data, target):
    parts = target.split(":")
    if len(parts) not in (3, 4) or parts[0] not in TARGET_RECORDS:
        raise ValueError("unknown dispatch target")
    kind, repo, number = parts[:3]
    if repo not in ("engine", "game") or not number.isdigit() or int(number) < 1:
        raise ValueError("invalid dispatch target")
    for key in TARGET_RECORDS[kind]:
        for record in data.get(key) or []:
            n = str(record.get("number", record.get("issue", record.get("id", "")))).lstrip("#")
            if n == number and (record.get("repo") or "engine") == repo:
                return kind, record
    raise ValueError("target missing from projection")


def _balanced(available, target):
    # Stable across hosts and restarts; local counters would race or skew.
    index = int.from_bytes(hashlib.sha256(target.encode()).digest()[:4], "big")
    return available[index % len(available)]


def choose_runtime(kind, record, target, env, claude_gate="open", declined_runtime=None,
                   codex_gate="open", *, device_unavailable=False):
    return _select_runtime(kind, record, target, env, claude_gate, declined_runtime,
                           codex_gate, device_unavailable=device_unavailable)[0]


def _select_runtime(kind, record, target, env, claude_gate, declined_runtime, codex_gate,
                    review_claude_gate=None, *, device_unavailable=False):
    """The runtime for one target, and the reason when Codex unavailability
    sends a Claude-authored review back to Claude (else ""). `claude_gate` is the
    lane model's; `review_claude_gate`, the gate of the model this review runs
    at, decides only that fallback (default: `claude_gate`)."""
    available = sorted({x.strip() for x in env.get("FLEET_RUNTIMES", "claude").split(",")})
    if not available or any(x not in RUNTIMES for x in available):
        raise ValueError("FLEET_RUNTIMES must contain claude and/or codex")
    if claude_gate not in ("open", "closed"):
        raise ValueError("Claude gate must be open or closed")
    if codex_gate not in ("open", "closed"):
        raise ValueError("Codex gate must be open or closed")
    if review_claude_gate not in (None, "open", "closed"):
        raise ValueError("review Claude gate must be open or closed")
    labels = {x["name"] if isinstance(x, dict) else x for x in record.get("labels") or []}
    authors = [x for x in RUNTIMES if f"fleet:author-{x}" in labels]
    if len(authors) > 1:
        raise ValueError("conflicting author runtime labels")
    # `verdict-replay` is deliberately not a review here: it re-applies the
    # edge an existing review names and judges nothing, so it is never forced
    # onto the provider opposite the author.
    fixed = False
    review_may_fall_back = False
    if kind == "review" and env.get("FLEET_CROSS_PROVIDER_REVIEW", "1") == "1":
        # The author label is a preference: absent, any available provider reviews.
        chosen = ("claude" if authors == ["codex"] else "codex") if authors \
            else _balanced(available, target)
        fixed = bool(authors)
        gate_fixed = fixed
        # One direction only: a Codex-authored review waits for Claude. A Codex
        # pin does not choose a review's provider, it only holds this fallback.
        # A leftover cooldown can close the gate on a host without Codex; it waits.
        review_may_fall_back = authors == ["claude"] and "codex" in available \
            and "fleet:runtime-codex" not in labels
    else:
        pins = [x for x in RUNTIMES if f"fleet:runtime-{x}" in labels]
        if len(pins) > 1:
            raise ValueError("conflicting runtime pins")
        policy = env.get("FLEET_WORKER_RUNTIME", "balanced")
        if pins:
            chosen = pins[0]
            fixed = True
        elif kind in ("feedback", "conflict", "merge") and authors:
            chosen = authors[0]
        elif policy in RUNTIMES:
            chosen = policy
            fixed = True
        elif policy == "balanced":
            chosen = _balanced(available, target)
        else:
            raise ValueError("FLEET_WORKER_RUNTIME must be balanced, claude, or codex")
        # Whether a closed Claude gate holds a Claude choice instead of moving
        # it to Codex. Wider than `fixed`: a `claude` policy holds a target
        # author affinity sent to Claude, as `route_role` holds its roles.
        gate_fixed = fixed or policy == "claude"
    device_fallback = review_may_fall_back and device_unavailable
    if declined_runtime in RUNTIMES and not device_fallback:
        if fixed:
            if chosen == declined_runtime:
                raise DeclinedRuntimeWithheld(
                    f"withheld by {declined_runtime} decline memory")
        else:
            alternatives = [runtime for runtime in available if runtime != declined_runtime]
            if not alternatives:
                raise DeclinedRuntimeWithheld(
                    f"withheld by {declined_runtime} decline memory")
            chosen = _balanced(alternatives, target)
    # A closed Claude gate moves every unfixed Claude choice to Codex, until
    # the gate reopens; a Codex decline wins, so the target waits on Claude
    # instead of being offered to the provider that refused it.
    if chosen == "claude" and claude_gate == "closed" and "codex" in available \
            and not gate_fixed and declined_runtime != "codex":
        chosen = "codex"
    review_fallback = ""
    fallback_gate = (review_claude_gate or claude_gate) if review_may_fall_back else claude_gate
    if chosen == "codex" and (codex_gate == "closed" or device_fallback) and "claude" in available \
            and fallback_gate == "open" and declined_runtime != "claude" \
            and (review_may_fall_back or not gate_fixed):
        chosen = "claude"
        if review_may_fall_back:
            review_fallback = "codex-device-unavailable" if device_fallback else REVIEW_FALLBACK
    if chosen == declined_runtime:
        raise DeclinedRuntimeWithheld(f"withheld by {declined_runtime} decline memory")
    if chosen not in available:
        raise ValueError(f"required runtime {chosen} unavailable on this host")
    return chosen, review_fallback


def resolve_assignment(runtime, role, cls, model, effort, env, explicit_effort=None):
    if cls not in CODEX_MODELS:
        raise ValueError("unknown queue class")
    if runtime == "codex":
        model = env.get(f"FLEET_CODEX_MODEL_{cls.upper()}", CODEX_MODELS[cls])
        effort = explicit_effort or env.get(f"FLEET_CODEX_EFFORT_{cls.upper()}",
                                            "xhigh" if cls == "fable" else "medium")
        if role == "opus-reviewer" and not explicit_effort:
            effort = env.get("FLEET_CODEX_EFFORT_REVIEW", "high")
    if not re.fullmatch(r"[a-zA-Z0-9_.:/\[\]-]+", model):
        raise ValueError("invalid model identifier")
    if effort not in ("low", "medium", "high", "xhigh", "max"):
        raise ValueError("unsupported reasoning effort")
    return runtime, cls, model, effort


def review_class(role, cls, record, env):
    """The class a first-pass review runs at: the PR's `review_class` stamp
    under the default policy, a forced class under "sonnet"/"opus". Only the
    sonnet-reviewer lane is routed this way."""
    if role != "sonnet-reviewer":
        return cls
    policy = env.get("FLEET_REVIEW_FIRST_PASS_CLASS", "auto")
    if policy not in REVIEW_FIRST_PASS_POLICIES:
        raise ValueError("FLEET_REVIEW_FIRST_PASS_CLASS must be auto, sonnet, or opus")
    if policy != "auto":
        return policy
    stamped = record.get("review_class")
    return stamped if stamped in ("sonnet", "opus") else "opus"


def claude_assignment(kind, record, role, cls, model, env):
    """The class one target runs at, and its Claude model. Claude's model is the
    lane's, so a review routed to another class needs that class's model knob."""
    cls = cls or ROLE_CLASSES.get(role, "opus")
    routed = review_class(role, cls, record, env) if kind == "review" else cls
    if routed != cls:
        model = env.get(f"FLEET_MODEL_{routed.upper()}", "")
    return routed, model


def route(data, target, role, cls, model, effort, env, claude_gate="open", codex_gate="open"):
    return route_explained(data, target, role, cls, model, effort, env, claude_gate,
                           codex_gate)[0]


def route_explained(data, target, role, cls, model, effort, env, claude_gate="open",
                    codex_gate="open", review_claude_gate=None):
    """`route`'s assignment, and the review fallback behind it ("" when none)."""
    kind, record = target_record(data, target)
    parts = target.split(":")
    extra = parts[3] if len(parts) == 4 else None
    decline = fleet_decline.metadata(kind, record, role, extra)
    declined_runtime = decline.get("runtime") if decline and decline.get("class") == "sandbox" \
        else None
    runtime, review_fallback = _select_runtime(kind, record, target, env, claude_gate,
                                               declined_runtime, codex_gate,
                                               review_claude_gate,
                                               device_unavailable=bool(
                                                   decline and decline["device_unavailable"]))
    cls, claude_model = claude_assignment(kind, record, role, cls, model, env)
    if runtime == "claude":
        if kind == "review" and not claude_model:
            raise ValueError(f"FLEET_MODEL_{cls.upper()} is required for {cls}-class review")
        model = claude_model
    return (resolve_assignment(runtime, role, cls, model, effort, env, record.get("effort")),
            review_fallback)


def route_role(role, cls, model, effort, claude_gate, env, codex_gate="open"):
    if role not in BATCH_ROLES:
        raise ValueError("unknown target-less role")
    if claude_gate not in ("open", "closed"):
        raise ValueError("Claude gate must be open or closed")
    if codex_gate not in ("open", "closed"):
        raise ValueError("Codex gate must be open or closed")
    available = sorted({x.strip() for x in env.get("FLEET_RUNTIMES", "claude").split(",")})
    if not available or any(x not in RUNTIMES for x in available):
        raise ValueError("FLEET_RUNTIMES must contain claude and/or codex")
    if role in CLAUDE_ONLY_BATCH_ROLES:
        if "claude" not in available:
            raise ValueError("required runtime claude unavailable on this host")
        return resolve_assignment("claude", role, cls, model, effort, env)
    policy = env.get("FLEET_WORKER_RUNTIME", "balanced")
    if policy in RUNTIMES:
        runtime = policy
    elif policy == "balanced":
        runtime = "codex" if "codex" in available and (
            "claude" not in available or claude_gate == "closed") else "claude"
    else:
        raise ValueError("FLEET_WORKER_RUNTIME must be balanced, claude, or codex")
    if runtime == "codex" and codex_gate == "closed" and policy == "balanced" \
            and "claude" in available and claude_gate == "open":
        runtime = "claude"
    if runtime not in available:
        raise ValueError(f"required runtime {runtime} unavailable on this host")
    return resolve_assignment(runtime, role, cls, model, effort, env)


def resolve_repo(repo, state_dir=None):
    if "/" in repo:
        return repo
    if repo not in REPO_SLUGS:
        raise ValueError("repo must be engine, game, or owner/repo")
    state = Path(state_dir or os.environ.get("FLEET_STATE_DIR", Path.home() / ".fleet/state"))
    try:
        configured = json.loads((state / "repos.json").read_text())
    except (OSError, ValueError):
        configured = {}
    repos = configured.get("repos", configured)
    slug = repos.get(repo, REPO_SLUGS[repo]) if isinstance(repos, dict) else REPO_SLUGS[repo]
    return slug if isinstance(slug, str) and "/" in slug else REPO_SLUGS[repo]


def github_call(args):
    proc = fleet_github.run(args, capture_output=True, timeout=30)
    if proc.returncode == 0:
        return proc
    if not fleet_gh_fallback.is_refusal(proc.stderr):
        return proc
    try:
        fleet_gh_fallback.latch_refusal(fleet_gh_fallback.refusal_reason(args, proc.stderr))
    except OSError as exc:
        print(f"fleet-runtime: GraphQL refusal latch failed: {exc}", file=sys.stderr)
    try:
        stdout = fleet_gh_fallback.translate(args)
    except fleet_gh_fallback.Unmodeled:
        return proc
    except fleet_gh_fallback.RestFailed as exc:
        return subprocess.CompletedProcess(args, 1, b"", exc.stderr)
    return subprocess.CompletedProcess(args, 0, stdout, b"")


def stamp(pr, repo, runtime):
    if not pr.isdigit() or int(pr) < 1 or runtime not in RUNTIMES:
        raise ValueError("expected positive PR number and supported runtime")
    if os.environ.get("FLEET_ROLE", "") in ("sonnet-reviewer", "opus-reviewer", "smoke-worker"):
        raise ValueError("reviewers must not change author provenance")
    repo = resolve_repo(repo)
    other = "claude" if runtime == "codex" else "codex"
    args = ["pr", "edit", pr, "--repo", repo,
            "--remove-label", f"fleet:author-{other}",
            "--add-label", f"fleet:author-{runtime}"]
    proc = github_call(args)
    if proc.returncode != 0:
        raise subprocess.CalledProcessError(proc.returncode, args, proc.stdout, proc.stderr)


def ready(state):
    return not codex_closed(state)


def resume_route(path, env):
    """Restore a reserved Codex assignment without consulting a newer queue."""
    path = Path(path)
    if not path.exists():
        return None  # Legacy Claude reservations did not require a sidecar.
    data = json.loads(path.read_text())
    if data.get("runtime", "claude") == "claude":
        return None
    available = env.get("FLEET_RUNTIMES", "claude").split(",")
    if data.get("runtime") != "codex" or "codex" not in available:
        raise ValueError("reserved runtime unavailable")
    target = data.get("target", "")
    if not re.fullmatch(r"(?:task|plan|feedback|conflict|merge):(?:engine|game):[1-9][0-9]*"
                        r"|stack:(?:engine|game):[1-9][0-9]*:[1-9][0-9]*", target):
        raise ValueError("invalid reserved assignment")
    cls, model, effort = (data.get(key, "") for key in ("class", "model", "effort"))
    if cls not in CODEX_MODELS or effort not in ("low", "medium", "high", "xhigh", "max"):
        raise ValueError("invalid reserved class or effort")
    if not re.fullmatch(r"[a-zA-Z0-9_.:/\[\]-]+", model):
        raise ValueError("invalid reserved model")
    return "codex", cls, model, effort, target


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    subs = parser.add_subparsers(dest="command", required=True)
    p = subs.add_parser("route")
    for name in ("slice", "target", "role", "cls", "model", "effort"):
        p.add_argument(name)
    p.add_argument("claude_gate", nargs="?", choices=("open", "closed"), default="open")
    p.add_argument("codex_gate", nargs="?", choices=("open", "closed"), default="open")
    p.add_argument("--explain", action="store_true")
    p.add_argument("--review-claude-gate", choices=("open", "closed"),
                   help="gate of the Claude model this review runs at (default: claude_gate)")
    p = subs.add_parser("claude-model", help="print the model a target runs at on Claude")
    for name in ("slice", "target", "role", "cls", "model"):
        p.add_argument(name)
    p = subs.add_parser("route-role", help="select a provider for a target-less batch role")
    for name in ("role", "cls", "model", "effort", "claude_gate"):
        p.add_argument(name)
    p.add_argument("codex_gate", nargs="?", choices=("open", "closed"), default="open")
    p = subs.add_parser("stamp", help="record the provider that last authored this PR")
    p.add_argument("pr")
    p.add_argument("--repo", required=True)
    p.add_argument("--runtime", choices=RUNTIMES,
                   default=os.environ.get("FLEET_RUNTIME") or "claude")
    p = subs.add_parser("ready", help="check the Codex provider cooldown")
    p.add_argument("state")
    p = subs.add_parser("resume-route", help="restore a reserved provider assignment")
    p.add_argument("sidecar")
    p = subs.add_parser("prune", help="drop routing-problem records for targets no longer live")
    p.add_argument("state")
    args = parser.parse_args(argv)
    if hasattr(sys.stdout, "reconfigure"):
        sys.stdout.reconfigure(newline="\n")
    if args.command == "prune":
        for pruned_key in prune(args.state):
            print(f"fleet-runtime: pruned stale routing problem: {pruned_key}", file=sys.stderr)
        return 0
    state = os.environ.get("FLEET_STATE_DIR")
    key_subject = getattr(args, "target", getattr(args, "sidecar", getattr(args, "role", "")))
    key = args.command + ":" + key_subject
    try:
        if args.command == "resume-route":
            result = resume_route(args.sidecar, os.environ)
            if result is None:
                return 2
            if state:
                routing_problem(state, key)
            print(" ".join(result))
            return 0
        if args.command == "ready":
            return 0 if ready(args.state) else 1
        if args.command == "claude-model":
            kind, record = target_record(json.loads(Path(args.slice).read_text()), args.target)
            print(claude_assignment(kind, record, args.role, args.cls, args.model, os.environ)[1])
        elif args.command == "stamp":
            stamp(args.pr, args.repo, args.runtime)
        elif args.command == "route-role":
            result = route_role(args.role, args.cls, args.model, args.effort,
                                args.claude_gate, os.environ, args.codex_gate)
            if state:
                routing_problem(state, key)
            print(" ".join(result))
        else:
            data = json.loads(Path(args.slice).read_text())
            kind, record = target_record(data, args.target)
            result, review_fallback = route_explained(
                data, args.target, args.role, args.cls, args.model, args.effort,
                os.environ, args.claude_gate, args.codex_gate, args.review_claude_gate)
            if state:
                routing_problem(state, key)
            explanation = []
            if args.explain:
                raw_stamp = record.get("review_class", "missing") if kind == "review" else "na"
                explanation.append(str(raw_stamp))
                if review_fallback:
                    explanation.append(review_fallback)
            print(" ".join((*result, *explanation)))
    except (ValueError, OSError, subprocess.SubprocessError) as exc:
        if state and args.command in ("route", "route-role", "resume-route"):
            try:
                routing_problem(state, key, str(exc))
            except (OSError, ValueError):
                print(f"fleet-runtime: {exc}", file=sys.stderr)
        else:
            print(f"fleet-runtime: {exc}", file=sys.stderr)
        if args.command == "route" and isinstance(exc, DeclinedRuntimeWithheld):
            return 3
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
