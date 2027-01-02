"""Model-free detection of outdated Codex model assignments."""

import json
import os
import platform
import re
import subprocess
import tempfile
from datetime import date, datetime, timezone
from pathlib import Path

import fleet_merge_class
import fleet_runtime
from fleet_codex_host import codex_argv0

CHECK_INTERVAL_SECONDS = 24 * 60 * 60
CODEX_TIMEOUT_SECONDS = 30
MODEL_RE = re.compile(r"^gpt-[0-9]+(?:\.[0-9]+)*-([a-z]+)$")
CLASSES = ("fable", "opus", "sonnet")


def iso_time(value):
    return value.astimezone(timezone.utc).isoformat().replace("+00:00", "Z")


def parse_time(value):
    if not value:
        return None
    parsed = datetime.fromisoformat(str(value).replace("Z", "+00:00"))
    if parsed.tzinfo is None:
        parsed = parsed.replace(tzinfo=timezone.utc)
    return parsed


def utc_date(value):
    """The date a keep answer is accepted and lapses against, on every host."""
    return value.astimezone(timezone.utc).date()


def host_key(system=None):
    name = (system or platform.system()).lower()
    if name == "darwin":
        return "mac"
    if name.startswith(("win", "msys", "mingw", "cygwin")):
        return "windows"
    return "linux"


def runtime_env(fleet_home, base_env=None):
    env = dict(os.environ if base_env is None else base_env)
    conf_path = Path(fleet_home) / "fleet-up.conf"
    try:
        conf = fleet_merge_class.parse_conf_text(conf_path.read_text(encoding="utf-8"))
    except OSError:
        conf = {}
    names = ["FLEET_RUNTIMES"] + [f"FLEET_CODEX_MODEL_{cls.upper()}" for cls in CLASSES]
    for name in names:
        if name not in env and conf.get(name) is not None:
            env[name] = conf[name]
    return env


def atomic_json(path, value):
    path = Path(path)
    path.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.NamedTemporaryFile("w", encoding="utf-8", dir=path.parent,
                                     prefix=f".{path.name}.", delete=False) as handle:
        json.dump(value, handle, indent=2, sort_keys=True)
        handle.write("\n")
        temporary = Path(handle.name)
    os.replace(temporary, path)


def read_json(path):
    try:
        value = json.loads(Path(path).read_text(encoding="utf-8"))
    except (OSError, ValueError):
        return {}
    return value if isinstance(value, dict) else {}


def catalog_rows(payload):
    models = payload.get("models") if isinstance(payload, dict) else None
    if not isinstance(models, list) or not models:
        raise ValueError("catalog JSON has no models array")
    rows = []
    for model in models:
        if not isinstance(model, dict):
            raise ValueError("catalog model is not an object")
        slug = model.get("slug")
        visibility = model.get("visibility")
        priority = model.get("priority")
        if not isinstance(slug, str) or not isinstance(visibility, str) \
                or not isinstance(priority, int):
            raise ValueError("catalog model is missing slug, visibility, or priority")
        rows.append({"slug": slug, "visibility": visibility, "priority": priority})
    return sorted(rows, key=lambda row: (row["slug"], row["visibility"], row["priority"]))


def _codex(args, env):
    child_env = dict(env)
    child_env.pop("CODEX_API_KEY", None)
    child_env.pop("OPENAI_API_KEY", None)
    return subprocess.run([codex_argv0(env), *args], capture_output=True, text=True, check=False,
                          timeout=CODEX_TIMEOUT_SECONDS, env=child_env)


def _read_catalog(env, runner=_codex):
    live = runner(["debug", "models"], env)
    if live.returncode != 0:
        raise OSError("codex debug models exited non-zero")
    bundled = runner(["debug", "models", "--bundled"], env)
    if bundled.returncode != 0:
        raise OSError("codex debug models --bundled exited non-zero")
    try:
        live_rows = catalog_rows(json.loads(live.stdout))
        bundled_rows = catalog_rows(json.loads(bundled.stdout))
    except json.JSONDecodeError as exc:
        raise ValueError("codex debug models returned unexpected JSON") from exc
    if live_rows == bundled_rows:
        raise OSError("catalog matches the bundled fallback; check Codex login and network")
    version = runner(["--version"], env)
    if version.returncode != 0 or not version.stdout.strip():
        raise OSError("codex --version exited non-zero")
    return live_rows, " ".join(version.stdout.split())


def _family(slug):
    match = MODEL_RE.fullmatch(slug)
    return match.group(1) if match else None


def _resolved_models(env):
    models = {}
    for cls in CLASSES:
        _, _, model, _ = fleet_runtime.resolve_assignment(
            "codex", "worker", cls, "unused", "medium", env)
        source = (f"FLEET_CODEX_MODEL_{cls.upper()}"
                  if f"FLEET_CODEX_MODEL_{cls.upper()}" in env else "CODEX_MODELS")
        models[cls] = (model, source)
    return models


def _findings(rows, env):
    by_slug = {row["slug"]: row for row in rows}
    listed = {}
    for row in rows:
        family = _family(row["slug"])
        if family and row["visibility"] == "list":
            listed.setdefault(family, []).append(row)
    findings = []
    for cls, (model, source) in _resolved_models(env).items():
        family = _family(model)
        if not family:
            raise ValueError(f"{source} has an invalid dated Codex model for {cls}")
        candidates = sorted(listed.get(family, []), key=lambda row: row["priority"])
        best = candidates[0]["slug"] if candidates else None
        current = by_slug.get(model)
        if current and current["visibility"] == "list" \
                and current["priority"] <= candidates[0]["priority"]:
            continue
        if current is None:
            reason = "absent from the catalog"
        elif current["visibility"] != "list":
            reason = f"visibility is {current['visibility']}"
        else:
            reason = f"outranked at priority {current['priority']}"
        replacement = best or "none"
        findings.append({
            "class": cls,
            "model": model,
            "source": source,
            "best_model": best,
            "reason": reason,
            "identity": f"{cls}:{replacement}",
        })
    return findings


def _ledger_answers(path):
    answers = {}
    try:
        lines = Path(path).read_text(encoding="utf-8").splitlines()
    except OSError:
        return answers
    for line in lines:
        try:
            row = json.loads(line)
        except json.JSONDecodeError:
            continue
        item = row.get("item") or {}
        if row.get("outcome") != "answered" or item.get("kind") != "codex-model":
            continue
        identity = item.get("identity")
        if identity:
            answers[identity] = row
    return answers


def _visible_findings(findings, first_seen, ledger_path, now):
    answers = _ledger_answers(ledger_path)
    visible = []
    today = utc_date(now)
    for finding in findings:
        identity = finding["identity"]
        answer = answers.get(identity, {})
        if answer.get("model"):
            continue
        keep_until = answer.get("keep_until")
        if keep_until:
            try:
                until = date.fromisoformat(keep_until)
            except ValueError:
                until = today
            if today < until:
                continue
            first_seen[identity] = f"{until.isoformat()}T00:00:00Z"
        first_seen.setdefault(identity, iso_time(now))
        visible.append({**finding, "first_seen": first_seen[identity]})
    return visible


def check(fleet_home, base_env=None, now=None, runner=_codex):
    fleet_home = Path(fleet_home)
    env = runtime_env(fleet_home, base_env)
    runtimes = {value.strip() for value in env.get("FLEET_RUNTIMES", "claude").split(",")}
    if "codex" not in runtimes:
        return {"findings": [], "cue": None, "record": {}}
    now = now or datetime.now(timezone.utc)
    if now.tzinfo is None:
        now = now.replace(tzinfo=timezone.utc)
    state_path = fleet_home / "state" / "codex-models.json"
    record = read_json(state_path)
    attempted = parse_time(record.get("attempted_at"))
    due = attempted is None or (now - attempted).total_seconds() >= CHECK_INTERVAL_SECONDS
    in_dispatch = bool(env.get("FLEET_DISPATCH_ID"))
    if due and not in_dispatch:
        first_seen = record.get("first_seen") if isinstance(record.get("first_seen"), dict) else {}
        record = {
            "attempted_at": iso_time(now),
            "host": host_key(),
            "rows": record.get("rows", []),
            "version": record.get("version"),
            "failure": "catalog read did not finish",
            "first_seen": first_seen,
        }
        atomic_json(state_path, record)
        try:
            rows, version = _read_catalog(env, runner)
            record.update({"rows": rows, "version": version, "failure": None})
        except (OSError, ValueError, subprocess.SubprocessError, subprocess.TimeoutExpired) as exc:
            record["failure"] = str(exc)
        atomic_json(state_path, record)
    if record.get("failure"):
        return {"findings": [],
                "cue": f"Codex model catalog check could not run: {record['failure']}",
                "record": record}
    if not record.get("rows"):
        return {"findings": [],
                "cue": "Codex model catalog check could not run: no stored catalog reading",
                "record": record}
    try:
        findings = _findings(record.get("rows", []), env)
    except ValueError as exc:
        return {"findings": [], "cue": f"Codex model catalog check could not run: {exc}",
                "record": record}
    first_seen = dict(record.get("first_seen", {})) \
        if isinstance(record.get("first_seen"), dict) else {}
    visible = _visible_findings(
        findings, first_seen, fleet_home / "decisions" / "ledger.jsonl", now)
    if first_seen != record.get("first_seen") and not in_dispatch:
        record["first_seen"] = first_seen
        atomic_json(state_path, record)
    for finding in visible:
        first_seen_at = parse_time(finding["first_seen"])
        finding.update({"host": record.get("host") or host_key(),
                        "version": record.get("version") or "unknown",
                        "age_days": max(0, int((now - first_seen_at).total_seconds()
                                               // 86400))})
    return {"findings": visible, "cue": None, "record": record}
