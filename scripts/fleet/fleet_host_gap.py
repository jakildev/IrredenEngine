"""Host-local sleep accounting and per-host dispatcher beats."""

import json
import os
import platform
import shutil
import subprocess
import sys
import tempfile
import time
from datetime import datetime, timezone
from functools import lru_cache
from pathlib import Path

HOSTS = {"Darwin": "mac", "Linux": "linux", "Windows": "windows"}
QUIET = 300
NOTICE = "The watched dispatcher has been silent for 15 minutes. Check power and connectivity."


def read(path):
    try:
        value = json.loads(path.read_text(encoding="utf-8"))
        return value if isinstance(value, dict) else {}
    except (OSError, ValueError):
        return {}


def write_atomic(path, value):
    with tempfile.NamedTemporaryFile("w", dir=path.parent, delete=False) as tmp:
        json.dump(value, tmp)
    os.replace(tmp.name, path)


def utc(epoch):
    return datetime.fromtimestamp(epoch, timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ")


@lru_cache
def boot_id():
    try:
        if sys.platform == "darwin":
            return subprocess.check_output(
                ["sysctl", "-n", "kern.bootsessionuuid"],
                text=True, timeout=2, stderr=subprocess.DEVNULL,
            ).strip()
        if sys.platform == "linux":
            return Path("/proc/sys/kernel/random/boot_id").read_text().strip()
    except (OSError, subprocess.SubprocessError):
        pass
    return ""


def sleep_delta(record, wall, awake):
    # Clock sampling jitter must not continually restart the awake run.
    delta = wall - record["wall"] - (awake - record["awake"])
    return delta if delta > 0.05 else 0


def describe(gap):
    return f"{utc(gap['start'])} to {utc(gap['end'])} ({round(gap['seconds'])}s asleep)"


def tick(state, wall, awake, boot):
    path = state / "host-gap.json"
    rec = read(path)
    if rec.get("boot") != boot:
        rec = {
            "boot": boot,
            "wall": wall,
            "awake": awake,
            "since": awake,
            "sleeps": [],
            "last": rec.get("last"),
        }
    slept = sleep_delta(rec, wall, awake) if boot else 0
    if slept:
        rec["since"] = awake
        gap = rec.setdefault("open", {"start": rec["wall"], "seconds": 0})
        gap["end"] = wall
        gap["seconds"] += slept
        rec["sleeps"].append([wall, slept])
    elif "open" in rec and awake - rec["since"] >= QUIET:
        gap = rec.pop("open")
        if gap["seconds"] >= QUIET:
            rec["last"] = gap
            print("Fleet sleep gap", describe(gap), flush=True)
    rec.update(wall=wall, awake=awake)
    write_atomic(path, rec)
    return rec


def age(state, stamp, now, awake=None):
    rec = read(Path(state) / "host-gap.json")
    elapsed = now - stamp
    if not rec.get("boot") or rec["boot"] != boot_id():
        return elapsed
    if awake is None:
        awake = time.monotonic()
    slept = sum(seconds for end, seconds in rec["sleeps"] if end > stamp)
    return max(0, elapsed - slept - sleep_delta(rec, now, awake))


def own_host():
    return os.getenv("FLEET_TEST_HOST") or HOSTS.get(platform.system(), "unknown")


def watching():
    token = os.getenv("FLEET_WATCH_HOST")
    return token if token in HOSTS.values() and token != own_host() else None


def warn():
    if os.getenv("FLEET_WATCH_HOST") and not watching():
        print("fleet-up: invalid or local FLEET_WATCH_HOST, watch disabled", file=sys.stderr)
    if not shutil.which("pmset"):
        return
    try:
        battery = subprocess.check_output(["pmset", "-g", "batt"], text=True, timeout=5)
        if "InternalBattery" not in battery:
            return
        power = subprocess.check_output(["pmset", "-g"], text=True, timeout=5)
    except (OSError, subprocess.SubprocessError):
        return
    if "Battery Power" in battery or "SleepDisabled 1" not in " ".join(power.split()):
        print(
            "fleet-up: laptop may sleep. Use mains with lid open, or mains with external "
            "display, keyboard and mouse. Owner option: sudo pmset -a disablesleep 1 "
            "(undo with 0, never pack a running laptop in a bag).",
            file=sys.stderr,
        )


def git(*args, payload=None):
    root = os.getenv("FLEET_ENGINE_ROOT") or Path.home() / "src/IrredenEngine"
    return subprocess.run(
        ["git", "-C", root, *args],
        input=payload,
        text=True,
        capture_output=True,
        check=True,
        timeout=15,
    ).stdout.strip()


def ref(host):
    return "refs/fleet/beat/" + host


def remote_id(host):
    row = git("ls-remote", "--refs", "origin", ref(host))
    return row.split()[0] if row else ""


def read_beat(host):
    oid = remote_id(host)
    if not oid:
        return ""
    git("fetch", "--no-tags", "--no-write-fetch-head", "origin", oid)
    beat = git("cat-file", "blob", oid)
    stamp, status = beat.split()
    datetime.strptime(stamp, "%Y-%m-%dT%H:%M:%SZ")
    if status not in ("running", "stopped"):
        raise ValueError("invalid beat")
    return f"{stamp} {status}"


def due(state, rec, wall, awake):
    sent = read(state / "host-sent.json")
    if sent.get("status") != "running":
        return True
    return wall - sent["wall"] >= QUIET and (
        not rec["boot"] or (awake - rec["since"] >= QUIET and not sleep_delta(rec, wall, awake))
    )


def publish(state, status):
    host = own_host()
    if host not in HOSTS.values():
        return
    expected = remote_id(host)
    wall = time.time()
    if status == "running":
        rec = read(state / "host-gap.json")
        if (state / "host-stopping").exists() or not due(state, rec, wall, time.monotonic()):
            return
    oid = git("hash-object", "-w", "--stdin", payload=f"{utc(wall)} {status}\n")
    # A late writer cannot replace a newer stop or a subsequent start.
    git("push", f"--force-with-lease={ref(host)}:{expected}", "origin", f"{oid}:{ref(host)}")
    write_atomic(state / "host-sent.json", {"wall": wall, "status": status})


def notify(beat):
    import fleet_github
    from fleet_github_identity import current_identity

    issue = os.getenv("FLEET_WATCH_ISSUE", "")
    subprocess.run(
        [
            shutil.which("bash") or "bash",
            Path(__file__).with_name("fleet-notify"),
            "Fleet silent",
            NOTICE,
        ],
        timeout=15,
    )
    if issue.isdecimal() and current_identity() == "app":
        fleet_github.run(
            fleet_github.comment_args(
                "issue",
                issue,
                "--repo",
                "jakildev/IrredenEngine",
                "--body",
                f"{NOTICE} Last beat {beat}.",
            ),
            timeout=15,
            capture_output=True,
            once=True,
        )


def observe(state, host, beat, now):
    path = state / "host-watch.json"
    prev = read(path)
    if prev.get("host") != host or prev.get("beat") != beat:
        prev = {"host": host, "beat": beat, "since": now}
    if not 0 <= now - prev.get("seen", now) <= QUIET:
        prev["since"] = now
    prev["seen"] = now
    if beat.endswith(" running") and not prev.get("sent") and now - prev["since"] >= 900:
        notify(beat)
        prev["sent"] = True
    write_atomic(path, prev)


def health(state, now, host):
    rec = read(state / "host-gap.json")
    lines = [f"Sleep gap ({key}) {describe(rec[key])}" for key in ("last", "open") if rec.get(key)]
    if host in HOSTS.values() and host != own_host():
        watch = read(state / "host-watch.json")
        beat = watch.get("beat") if watch.get("host") == host else None
        age_text = "none"
        if beat:
            stamp, status = beat.split()
            sent = datetime.fromisoformat(stamp.replace("Z", "+00:00")).timestamp()
            age_text = f"{int(now - sent)}s ({status})"
        lines.append(f"Watched beat age {age_text}")
    return lines


def exchange(state, send, watch):
    # The OS releases the lock even if the dispatcher reloads or dies.
    with (state / "host-exchange.lock").open("a+") as lock:
        if os.name == "nt":
            import msvcrt

            msvcrt.locking(
                lock.fileno(), msvcrt.LK_LOCK if send == "stopped" else msvcrt.LK_NBLCK, 1
            )
        else:
            import fcntl

            fcntl.flock(lock, fcntl.LOCK_EX | (0 if send == "stopped" else fcntl.LOCK_NB))
        try:
            if send:
                publish(state, send)
        finally:
            if watch:
                observe(state, watch, read_beat(watch), time.time())


def main(args):
    state = Path(os.getenv("FLEET_STATE_DIR") or Path.home() / ".fleet/state")
    op = args[0]
    if op == "warn":
        warn()
    elif op == "age":
        print(int(age(state, float(args[1]), float(args[2]))))
    elif op == "stop":
        (state / "host-stopping").touch()
        exchange(state, "stopped", "")
    elif op == "exchange":
        exchange(state, *args[1:])
    elif op == "tick":
        wall, awake = time.time(), time.monotonic()
        rec = tick(state, wall, awake, boot_id())
        send = "running" if due(state, rec, wall, awake) else ""
        watch = watching() or ""
        if watch and wall - read(state / "host-poll.json").get("wall", 0) < 60:
            watch = ""
        elif watch:
            write_atomic(state / "host-poll.json", {"wall": wall})
        if send or watch:
            subprocess.Popen(
                [sys.executable, __file__, "exchange", send, watch],
                stdin=subprocess.DEVNULL,
                stdout=subprocess.DEVNULL,
                stderr=subprocess.DEVNULL,
                close_fds=True,
            )


if __name__ == "__main__":
    try:
        main(sys.argv[1:])
    except (OSError, subprocess.SubprocessError, ValueError):
        sys.exit(1)
