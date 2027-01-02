"""Model-free Codex account usage probe and routing gate."""

import argparse
import json
import os
import queue
import subprocess
import tempfile
import threading
import time
from pathlib import Path

from fleet_codex_host import codex_argv0

INTERVAL = 300
THRESHOLD = 95.0


def atomic_json(path, data):
    path = Path(path)
    path.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.NamedTemporaryFile("w", dir=path.parent, delete=False) as handle:
        json.dump(data, handle, separators=(",", ":"))
        handle.write("\n")
        temporary = Path(handle.name)
    temporary.replace(path)


def normalize(result, now=None, threshold=THRESHOLD):
    now = int(time.time() if now is None else now)
    if not isinstance(result, dict):
        raise ValueError("rate-limit result must be an object")
    bucket = result.get("rateLimitsByLimitId", {}).get("codex") or result.get("rateLimits")
    if not isinstance(bucket, dict):
        raise ValueError("rate-limit result has no Codex bucket")
    windows = {}
    for name in ("primary", "secondary"):
        window = bucket.get(name)
        if window is None:
            continue
        if not isinstance(window, dict):
            raise ValueError(f"{name} window must be an object or null")
        used = window.get("usedPercent")
        duration = window.get("windowDurationMins")
        reset = window.get("resetsAt")
        if not isinstance(used, (int, float)) or not isinstance(duration, int) \
                or not isinstance(reset, int):
            raise ValueError(f"malformed {name} window")
        windows[name] = {"used_percent": used, "window_minutes": duration,
                         "resets_at": reset}
    if not windows:
        raise ValueError("rate-limit result has no usage window")
    reached_type = bucket.get("rateLimitReachedType")
    ordinary = result.get("ordinaryUsageAllowed")
    reached = ordinary is False or bool(reached_type) \
        or any(window["used_percent"] >= threshold for window in windows.values())
    return {"windows": windows, "limit_reached": reached,
            "observed_at": now, "last_probe_at": now}


def _request(timeout, argv=None):
    env = os.environ.copy()
    env.pop("CODEX_API_KEY", None)
    env.pop("OPENAI_API_KEY", None)
    proc = subprocess.Popen(argv or [codex_argv0(), "app-server", "--stdio"],
                            stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                            stderr=subprocess.DEVNULL, env=env)
    requests = [
        {"id": 1, "method": "initialize",
         "params": {"clientInfo": {"name": "irreden-fleet", "version": "1"}}},
        {"method": "initialized", "params": {}},
        {"id": 2, "method": "account/rateLimits/read",
         "params": {"excludeResetCreditDetails": True, "supportsLunaReserve": False}},
    ]
    if proc.stdin is None or proc.stdout is None:
        raise OSError("Codex app-server pipes unavailable")
    for request in requests:
        proc.stdin.write((json.dumps(request) + "\n").encode())
    proc.stdin.flush()
    # A thread carries the deadline: a selector takes sockets alone on Windows,
    # never a child's pipe. None marks the end of the stream.
    lines = queue.Queue()

    def pump(stream=proc.stdout):
        try:
            for line in stream:
                lines.put(line)
        except (OSError, ValueError):
            pass
        lines.put(None)

    reader = threading.Thread(target=pump, daemon=True)
    reader.start()
    deadline = time.monotonic() + timeout
    try:
        while (remaining := deadline - time.monotonic()) > 0:
            try:
                line = lines.get(timeout=remaining)
            except queue.Empty:
                break
            if line is None:
                break
            message = json.loads(line)
            if message.get("id") == 2:
                if "result" not in message:
                    raise ValueError(f"rate-limit probe failed: {message.get('error')}")
                return message["result"]
        raise TimeoutError("Codex rate-limit probe timed out")
    finally:
        proc.terminate()
        try:
            proc.wait(timeout=2)
        except subprocess.TimeoutExpired:
            proc.kill()
            proc.wait()
        reader.join(timeout=2)
        proc.stdin.close()
        proc.stdout.close()


def paths(state):
    root = Path(state)
    return root / "codex-rate-limits.json", root / "codex-usage-wall.json"


def probe(state, now=None, force=False, transport=_request):
    now = int(time.time() if now is None else now)
    snapshot, latch = paths(state)
    attempt = Path(state) / "codex-rate-limit-probe.json"
    try:
        old = json.loads(snapshot.read_text())
    except (OSError, ValueError):
        old = {}
    try:
        last = json.loads(attempt.read_text()).get("last_probe_at", 0)
    except (OSError, ValueError):
        last = old.get("last_probe_at", 0)
    if not force and isinstance(last, int) and now - last < INTERVAL:
        return old
    atomic_json(attempt, {"last_probe_at": now})
    try:
        record = normalize(transport(15), now,
                           float(os.environ.get("FLEET_CODEX_USAGE_THRESHOLD", THRESHOLD)))
    except (OSError, ValueError, TimeoutError, subprocess.SubprocessError):
        return old
    atomic_json(snapshot, record)
    counter = Path(state) / "codex-usage-gate-count.json"
    alerts = Path(os.environ.get("FLEET_ALERTS_DIR", str(Path.home() / ".fleet/alerts")))
    alert = alerts / "codex-usage-gate"
    if record["limit_reached"]:
        try:
            count = int(json.loads(counter.read_text()).get("count", 0)) + 1
        except (OSError, ValueError, TypeError):
            count = 1
        atomic_json(counter, {"count": count, "observed_at": now})
        if count >= 6:
            alerts.mkdir(parents=True, exist_ok=True)
            resets = [window["resets_at"] for window in record["windows"].values()]
            temporary = alert.with_suffix(".tmp")
            temporary.write_text(f"Codex usage gate closed; reset={max(resets)}; probe={now}\n")
            temporary.replace(alert)
    else:
        latch.unlink(missing_ok=True)
        counter.unlink(missing_ok=True)
        alert.unlink(missing_ok=True)
    return record


def closed(state, now=None):
    now = time.time() if now is None else now
    snapshot, latch = paths(state)
    if latch.exists():
        return True
    try:
        record = json.loads(snapshot.read_text())
    except (OSError, ValueError):
        record = {}
    if record.get("limit_reached"):
        return True
    cooldown = Path(state) / "runtime-cooldown/codex.json"
    try:
        return json.loads(cooldown.read_text()).get("until", 0) > now
    except (OSError, ValueError):
        return False


def main(argv=None):
    parser = argparse.ArgumentParser()
    parser.add_argument("command", choices=("probe", "ready", "status"))
    parser.add_argument("state")
    parser.add_argument("--now", type=int)
    args = parser.parse_args(argv)
    if args.command == "probe":
        print(json.dumps(probe(args.state, args.now), sort_keys=True))
        return 0
    if args.command == "ready":
        return int(closed(args.state, args.now))
    snapshot, _ = paths(args.state)
    try:
        print(snapshot.read_text().strip())
    except OSError:
        print("{}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
