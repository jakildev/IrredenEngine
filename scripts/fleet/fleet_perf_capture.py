"""Validated requests and durable state for the idle performance-capture lane."""

from __future__ import annotations

import dataclasses
import hashlib
import importlib.util
import json
import os
import re
import shutil
import subprocess
import sys
import time
from datetime import datetime, timedelta, timezone
from pathlib import Path, PurePath, PureWindowsPath
from typing import Any, Callable, Sequence

LABEL = "fleet:needs-perf-capture"
FENCE_RE = re.compile(r"```fleet-perf-capture\s*\n(.*?)\n```", re.DOTALL)
SHA_RE = re.compile(r"[0-9a-f]{40}")
NAME_RE = re.compile(r"[a-z][a-z0-9_-]{0,31}")
TARGET_RE = re.compile(r"IR[A-Za-z0-9]+")
PLACEHOLDER_RE = re.compile(r"\{([a-z][a-z0-9_-]*)\.(checkout|build)\}")
SHELL_RE = re.compile(r"[;&|`$<>\r\n]|\\[rn0]|[\x00-\x1f\x7f]")
QUIET_GUARD_FLAG = "--quiet-guard"
MAX_TIMEOUT_SECONDS = 24 * 60 * 60
REPORT_PART_BYTES = 55_000


class RequestError(ValueError):
    pass


@dataclasses.dataclass(frozen=True)
class Checkout:
    name: str
    commit: str
    ref: str
    build: str
    targets: tuple[str, ...]


@dataclasses.dataclass(frozen=True)
class CaptureRequest:
    version: int
    tool: str
    checkouts: tuple[Checkout, ...]
    args: tuple[str, ...]
    timeout_seconds: int
    canonical: str
    request_hash: str


@dataclasses.dataclass(frozen=True)
class ToolSpec:
    module_name: str
    output_flag: str
    report_name: str
    placeholders: frozenset[str]
    acquisition: str


TOOL_REGISTRY = {
    "scripts/perf/stage_capture.py": ToolSpec(
        "stage_capture", "--out", "report.md", frozenset({"checkout", "build"}), "tool"
    ),
    "scripts/perf/collider_controls.py": ToolSpec(
        "collider_controls", "--output", "summary.md", frozenset({"build"}), "fleet-run"
    ),
    "scripts/perf/million_controls.py": ToolSpec(
        "million_controls", "--output", "summary.md", frozenset({"build"}), "fleet-run"
    ),
    "scripts/perf/repeat_profile.py": ToolSpec(
        "repeat_profile", "--output", "summary.md", frozenset({"build"}), "fleet-run"
    ),
}
REQUEST_KEYS = frozenset({"version", "tool", "checkouts", "args", "timeout_seconds"})
CHECKOUT_KEYS = frozenset({"name", "commit", "ref", "build", "targets"})


def _strict_keys(value: dict[str, Any], expected: frozenset[str], context: str) -> None:
    missing = expected - value.keys()
    unknown = value.keys() - expected
    if missing or unknown:
        details = []
        if missing:
            details.append("missing " + ", ".join(sorted(missing)))
        if unknown:
            details.append("unknown " + ", ".join(sorted(unknown)))
        raise RequestError(f"{context}: {'; '.join(details)}")


def _is_absolute(text: str) -> bool:
    return PurePath(text).is_absolute() or PureWindowsPath(text).is_absolute()


def _validate_arg(text: Any, request: CaptureRequest | None = None) -> str:
    if not isinstance(text, str) or not text:
        raise RequestError("each argument must be a non-empty string")
    if SHELL_RE.search(text):
        raise RequestError("an argument contains shell/control syntax")
    if _is_absolute(text):
        raise RequestError("a literal absolute path is not allowed")
    if ".." in PurePath(text.replace("\\", "/")).parts:
        raise RequestError("parent-directory traversal is not allowed")
    if text.split("=", 1)[0] in {"--out", "--output"}:
        raise RequestError("the capture runner owns the output argument")
    # The tools' parsers accept an unambiguous prefix of an option as the option.
    flag = text.split("=", 1)[0]
    if flag.startswith("--q") and QUIET_GUARD_FLAG.startswith(flag):
        raise RequestError("the capture lane never raises the quiet guard")
    placeholders = PLACEHOLDER_RE.findall(text)
    if "{" in text or "}" in text:
        if not placeholders or PLACEHOLDER_RE.fullmatch(text) is None:
            raise RequestError(f"path placeholders must occupy one whole argument: {text!r}")
    if request is not None:
        names = {checkout.name for checkout in request.checkouts}
        spec = TOOL_REGISTRY[request.tool]
        for name, kind in placeholders:
            if name not in names:
                raise RequestError(f"placeholder names unknown checkout {name!r}")
            if kind not in spec.placeholders:
                raise RequestError(f"{request.tool} does not accept {kind} placeholders")
    return text


def parse_request(body: str) -> CaptureRequest:
    matches = FENCE_RE.findall(body)
    if len(matches) != 1:
        raise RequestError("body must contain exactly one fleet-perf-capture fence")
    try:
        raw = json.loads(matches[0])
    except json.JSONDecodeError as error:
        raise RequestError(f"capture block is not strict JSON: {error.msg}") from error
    if not isinstance(raw, dict):
        raise RequestError("capture block must be a JSON object")
    _strict_keys(raw, REQUEST_KEYS, "request")
    if raw["version"] != 1 or isinstance(raw["version"], bool):
        raise RequestError("version must be the integer 1")
    tool = raw["tool"]
    if tool not in TOOL_REGISTRY:
        raise RequestError(f"tool is not allowlisted: {tool!r}")
    timeout = raw["timeout_seconds"]
    if (
        isinstance(timeout, bool)
        or not isinstance(timeout, int)
        or not 1 <= timeout <= MAX_TIMEOUT_SECONDS
    ):
        raise RequestError(f"timeout_seconds must be in 1..{MAX_TIMEOUT_SECONDS}")
    if not isinstance(raw["checkouts"], list) or not raw["checkouts"]:
        raise RequestError("checkouts must be a non-empty array")
    checkouts = []
    names = set()
    for index, item in enumerate(raw["checkouts"]):
        if not isinstance(item, dict):
            raise RequestError(f"checkout {index} must be an object")
        _strict_keys(item, CHECKOUT_KEYS, f"checkout {index}")
        name = item["name"]
        if not isinstance(name, str) or NAME_RE.fullmatch(name) is None or name in names:
            raise RequestError(f"checkout {index} has an invalid or duplicate name")
        names.add(name)
        commit = item["commit"]
        if not isinstance(commit, str) or SHA_RE.fullmatch(commit) is None:
            raise RequestError(f"checkout {name!r} needs a full lowercase 40-hex commit")
        ref = item["ref"]
        if not isinstance(ref, str) or not ref:
            raise RequestError(f"checkout {name!r} needs a ref selector")
        build = item["build"]
        if build not in {"debug", "release"}:
            raise RequestError(f"checkout {name!r} build must be debug or release")
        targets = item["targets"]
        if (
            not isinstance(targets, list)
            or not targets
            or any(
                not isinstance(target, str) or TARGET_RE.fullmatch(target) is None
                for target in targets
            )
            or len(set(targets)) != len(targets)
        ):
            raise RequestError(f"checkout {name!r} targets must be unique IR target names")
        checkouts.append(Checkout(name, commit, ref, build, tuple(targets)))
    if not isinstance(raw["args"], list):
        raise RequestError("args must be a string array")
    canonical = json.dumps(raw, sort_keys=True, separators=(",", ":"), ensure_ascii=True)
    request = CaptureRequest(
        1,
        tool,
        tuple(checkouts),
        tuple(_validate_arg(arg) for arg in raw["args"]),
        timeout,
        canonical,
        hashlib.sha256(canonical.encode()).hexdigest(),
    )
    for arg in request.args:
        _validate_arg(arg, request)
    return request


def parse_github_time(value: str) -> datetime:
    return datetime.fromisoformat(value.replace("Z", "+00:00"))


def authorize_revision(
    *,
    created_at: str,
    last_edited_at: str | None,
    label_applied_at: str,
    labels: Sequence[str],
) -> None:
    """Whether the label was applied to the body as it now stands. Settled
    before the body is parsed: a parse error quotes the body in the fleet's own
    comment."""
    if LABEL not in labels:
        raise RequestError(f"{LABEL} is no longer present")
    revision = parse_github_time(last_edited_at or created_at)
    applied = parse_github_time(label_applied_at)
    if applied <= revision:
        raise RequestError("capture label must be removed and reapplied after the latest body edit")


def validate_ref_selector(
    kind: str,
    number: int,
    selector: str,
    *,
    resolve_pr_base: Callable[[int], str] | None = None,
) -> str:
    if kind == "pr":
        if selector == "pr-head":
            return f"refs/pull/{number}/head"
        if selector == "pr-base":
            if resolve_pr_base is None:
                raise RequestError("pr-base requires the declaring PR's resolved base branch")
            return f"refs/heads/{resolve_pr_base(number)}"
        raise RequestError("PR checkout refs must be pr-head or pr-base")
    if selector == "master":
        return "refs/heads/master"
    match = re.fullmatch(r"pr:([1-9][0-9]*):(head|base)", selector)
    if match is None:
        raise RequestError("issue checkout refs must be master or pr:<number>:head|base")
    pr_number, side = match.groups()
    if resolve_pr_base is None:
        raise RequestError("issue PR selectors require the resolved open PR base branch")
    base = resolve_pr_base(int(pr_number))
    if side == "base":
        return f"refs/heads/{base}"
    return f"refs/pull/{pr_number}/head"


def fetch_reachable_commit(
    repository: Path,
    checkout: Checkout,
    *,
    item_kind: str,
    item_number: int,
    trusted_ref: str | None = None,
    run: Callable[..., subprocess.CompletedProcess[str]] = subprocess.run,
) -> str:
    trusted_ref = trusted_ref or validate_ref_selector(item_kind, item_number, checkout.ref)
    ref_key = hashlib.sha256(
        f"{item_kind}:{item_number}:{checkout.name}:{trusted_ref}".encode()
    ).hexdigest()[:16]
    private_ref = f"refs/fleet/perf-capture/{os.getpid()}/{ref_key}"
    try:
        run(
            [
                "git",
                "-C",
                str(repository),
                "fetch",
                "--quiet",
                "origin",
                f"+{trusted_ref}:{private_ref}",
            ],
            check=True,
            capture_output=True,
            text=True,
        )
        tip = run(
            ["git", "-C", str(repository), "rev-parse", private_ref],
            check=True,
            capture_output=True,
            text=True,
        ).stdout.strip()
        ancestor = run(
            ["git", "-C", str(repository), "merge-base", "--is-ancestor", checkout.commit, tip],
            check=False,
            capture_output=True,
            text=True,
        )
        if ancestor.returncode != 0:
            raise RequestError(
                f"{checkout.commit} is not reachable from declared ref {checkout.ref}"
            )
        return tip
    finally:
        run(
            ["git", "-C", str(repository), "update-ref", "-d", private_ref],
            check=False,
            capture_output=True,
            text=True,
        )


def tool_result_contract(
    request: CaptureRequest, argv: Sequence[str]
) -> tuple[str, frozenset[int]]:
    spec = TOOL_REGISTRY[request.tool]
    if request.tool == "scripts/perf/collider_controls.py" and "--rule4-master-build-dir" in argv:
        return "rule4.md", frozenset({0, 2})
    return spec.report_name, frozenset({0})


def substitute_args(request: CaptureRequest, roots: dict[str, dict[str, Path]]) -> list[str]:
    result = []
    for arg in request.args:
        match = PLACEHOLDER_RE.fullmatch(arg)
        result.append(str(roots[match.group(1)][match.group(2)]) if match else arg)
    return result


def _load_tool(engine_root: Path, spec: ToolSpec) -> Any:
    perf_dir = engine_root / "scripts" / "perf"
    path = perf_dir / f"{spec.module_name}.py"
    perf_path = str(perf_dir)
    if perf_path not in sys.path:
        sys.path.insert(0, perf_path)
    module_spec = importlib.util.spec_from_file_location(f"fleet_capture_{spec.module_name}", path)
    if module_spec is None or module_spec.loader is None:
        raise RequestError(f"cannot load trusted parser for {spec.module_name}")
    module = importlib.util.module_from_spec(module_spec)
    sys.modules[module_spec.name] = module
    module_spec.loader.exec_module(module)
    return module


def validate_tool_args(
    request: CaptureRequest,
    engine_root: Path,
    substituted_args: list[str],
    output_dir: Path,
) -> list[str]:
    spec = TOOL_REGISTRY[request.tool]
    argv = [spec.output_flag, str(output_dir), *substituted_args]
    module = _load_tool(engine_root, spec)
    try:
        parsed = module.parse_args(argv)
    except SystemExit as error:
        raise RequestError(f"{request.tool} rejected its arguments") from error
    except Exception as error:
        usage_error = getattr(module, "UsageError", ())
        if usage_error and isinstance(error, usage_error):
            raise RequestError(f"{request.tool} rejected its arguments: {error}") from error
        raise
    allowed_paths = {Path(value) for value in substituted_args if _is_absolute(value)}
    allowed_paths.add(output_dir)
    values = (
        vars(parsed).values()
        if hasattr(parsed, "__dict__")
        else dataclasses.asdict(parsed).values()
    )
    for value in values:
        path_values = value if isinstance(value, (list, tuple)) else (value,)
        for path_value in path_values:
            if isinstance(path_value, Path) and path_value not in allowed_paths:
                raise RequestError(f"{request.tool} accepted an undeclared path argument")
    return argv


def atomic_json(path: Path, value: dict[str, Any]) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    temporary = path.with_name(f".{path.name}.{os.getpid()}.tmp")
    temporary.write_text(json.dumps(value, sort_keys=True, indent=2) + "\n")
    os.replace(temporary, path)


def live_dispatches(dispatch_dir: Path) -> list[str]:
    active = []
    if not dispatch_dir.exists():
        return active
    for path in dispatch_dir.glob("*.json"):
        try:
            record = json.loads(path.read_text())
            pid = int(record["wrapper_pid"])
            if pid == 0:
                active.append(path.stem)
                continue
            if pid > 0:
                os.kill(pid, 0)
                active.append(path.stem)
        except PermissionError:
            active.append(path.stem)
        except (OSError, KeyError, ValueError, TypeError, json.JSONDecodeError):
            continue
    return sorted(active)


def capture_window_minutes(window: str) -> tuple[int, int]:
    try:
        start_text, end_text = window.split("-", 1)
        start_hour, start_minute = (int(part) for part in start_text.split(":"))
        end_hour, end_minute = (int(part) for part in end_text.split(":"))
    except (ValueError, TypeError) as error:
        raise RequestError("FLEET_CAPTURE_WINDOW must be HH:MM-HH:MM") from error
    if not (
        0 <= start_hour <= 23
        and 0 <= start_minute <= 59
        and 0 <= end_hour <= 24
        and 0 <= end_minute <= 59
        and (end_hour < 24 or end_minute == 0)
    ):
        raise RequestError("capture window contains an invalid clock time")
    start = start_hour * 60 + start_minute
    end = end_hour * 60 + end_minute
    if not (0 <= start < end <= 24 * 60):
        raise RequestError("capture window must be a same-day increasing interval")
    return start, end


def within_window(now: datetime, window: str, timeout_seconds: int) -> bool:
    start, end = capture_window_minutes(window)
    minute = now.hour * 60 + now.minute
    return start <= minute and minute * 60 + now.second + timeout_seconds <= end * 60


def idle_ready(idle_since: float, now: float, required_seconds: int) -> bool:
    return required_seconds >= 0 and now - idle_since >= required_seconds


def whole_windows_waited(label_at: datetime, now: datetime, window: str) -> int:
    """Count completed same-day capture windows after a request was labelled."""
    start_minute, end_minute = capture_window_minutes(window)
    count = 0
    day = label_at.astimezone(now.tzinfo).date()
    while day <= now.date():
        midnight = datetime.combine(day, datetime.min.time(), tzinfo=now.tzinfo)
        start = midnight + timedelta(minutes=start_minute)
        end = midnight + timedelta(minutes=end_minute)
        if label_at <= start and end <= now:
            count += 1
        day += timedelta(days=1)
    return count


def read_capture_status(state_dir: Path) -> dict[str, Any]:
    try:
        value = json.loads((state_dir / "perf-capture-status.json").read_text())
    except (OSError, json.JSONDecodeError):
        return {}
    return value if isinstance(value, dict) else {}


def write_capture_status(state_dir: Path, value: dict[str, Any]) -> None:
    atomic_json(state_dir / "perf-capture-status.json", value)


def redact_report(text: str, replacements: dict[Path, str]) -> str:
    redacted = text
    for path, placeholder in sorted(
        replacements.items(), key=lambda item: len(str(item[0])), reverse=True
    ):
        redacted = redacted.replace(str(path), placeholder)
    home = str(Path.home())
    if home in redacted or re.search(r"(?:^|[\s`'(])/(?:Users|home|private|tmp)/", redacted):
        raise RequestError("report still contains a local path after redaction")
    return redacted


def report_parts(
    report: str,
    *,
    request_hash: str,
    label_event: str,
    attempt: int,
    host_lines: Sequence[str],
    limit: int = REPORT_PART_BYTES,
) -> list[str]:
    prefix = [
        f"<!-- fleet-perf-capture:{request_hash}:event-{label_event}:"
        f"attempt-{attempt}:part-{{part}} -->",
        f"Performance capture `{request_hash[:12]}` attempt {attempt}.",
        *host_lines,
        "",
    ]
    chunks = []
    remaining = report
    while remaining:
        budget = max(1, limit - len("\n".join(prefix).encode()) - 64)
        encoded = remaining.encode()
        if len(encoded) <= budget:
            chunk, remaining = remaining, ""
        else:
            cut = encoded[:budget].decode(errors="ignore").rfind("\n")
            if cut < 1:
                cut = len(encoded[:budget].decode(errors="ignore"))
            chunk, remaining = remaining[:cut], remaining[cut:].lstrip("\n")
        chunks.append(chunk)
    total = len(chunks) or 1
    if not chunks:
        chunks = [""]
    return [
        "\n".join(line.format(part=index) for line in prefix)
        + f"Part {index}/{total}.\n\n"
        + chunk.rstrip()
        + "\n"
        for index, chunk in enumerate(chunks, 1)
    ]


def comment_marker(body: str) -> str:
    first = body.splitlines()[0] if body else ""
    if not re.fullmatch(
        r"<!-- fleet-perf-capture:[0-9a-f]+:event-[0-9a-f]+:"
        r"attempt-[12]:part-[1-9][0-9]* -->",
        first,
    ):
        raise RequestError("capture comment has no valid idempotency marker")
    return first


def missing_report_parts(parts: Sequence[str], existing_comments: Sequence[str]) -> list[str]:
    existing = {line for body in existing_comments for line in body.splitlines()[:1]}
    return [part for part in parts if comment_marker(part) not in existing]


def request_root(capture_root: Path, kind: str, number: int, request_hash: str) -> Path:
    return capture_root / "owed" / f"{kind}-{number}" / request_hash


def prune_terminal(
    capture_root: Path, now: float | None = None, retention_seconds: int = 604800
) -> None:
    threshold = (time.time() if now is None else now) - retention_seconds
    owed = capture_root / "owed"
    if not owed.exists():
        return
    for state_path in owed.glob("*/*/state.json"):
        try:
            state = json.loads(state_path.read_text())
            terminal_at = float(state["terminal_at"])
        except (OSError, KeyError, TypeError, ValueError, json.JSONDecodeError):
            continue
        if state.get("terminal") and terminal_at <= threshold:
            shutil.rmtree(state_path.parent)


def acquisition_layer(tool: str) -> str:
    return TOOL_REGISTRY[tool].acquisition


def utc_now() -> str:
    return datetime.now(timezone.utc).isoformat().replace("+00:00", "Z")
