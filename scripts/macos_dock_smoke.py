#!/usr/bin/env python3
"""Check that an unattended engine launch never becomes a Dock application.

Needs macOS with a logged-in GUI session and a built demo. Launches the demo
through fleet-run once per unattended window mode while `lsappinfo listen`
records the LaunchServices event stream, and fails when an event for that
process announces "ApplicationType"="Foreground". Such a process gets a Dock
tile that outlives it. The state can last about a millisecond, so polling
`lsappinfo info` misses it and only the event stream shows it.

Usage: python3 scripts/macos_dock_smoke.py [--target IRShapeDebug]

Exit status: 0 every mode stayed off the Dock, 1 a mode announced Foreground,
2 a launch could not be graded.
"""

from __future__ import annotations

import argparse
import re
import signal
import subprocess
import sys
import tempfile
import time
from pathlib import Path
from typing import NamedTuple

REPO_ROOT = Path(__file__).resolve().parents[1]
FLEET_RUN = REPO_ROOT / "scripts" / "fleet" / "fleet-run"
LISTEN_COMMAND = ["/usr/bin/lsappinfo", "listen", "+all", "forever"]
UNATTENDED_MODES = ("background", "hidden", "offscreen")

LISTENER_SETTLE_SECONDS = 1.0
EXIT_EVENT_WAIT_SECONDS = 10.0
EXIT_EVENT = "kLSNotifyApplicationDeath"

_EVENT_LINE = re.compile(r"^Notification: (\w+) ")
_ASN = re.compile(r'"LSASN"=(ASN:0x[0-9a-f]+-0x[0-9a-f]+):')
_APPLICATION_TYPE = re.compile(r'"ApplicationType"="([^"]*)"')


class AppEvent(NamedTuple):
    name: str
    application_type: str | None


def launch_events(log: str, executable: str) -> list[AppEvent]:
    """Events in `log` of every process launched from the `executable` path.

    Only some events carry the path, so it selects the application serial
    numbers and those select the events.
    """
    lines = [line for line in log.splitlines() if _EVENT_LINE.match(line)]
    path_field = f'"CFBundleExecutablePath"="{executable}"'
    serials = {
        match.group(1) for line in lines if path_field in line and (match := _ASN.search(line))
    }
    events = []
    for line in lines:
        serial = _ASN.search(line)
        if serial is None or serial.group(1) not in serials:
            continue
        application_type = _APPLICATION_TYPE.search(line)
        events.append(
            AppEvent(
                _EVENT_LINE.match(line).group(1),
                application_type.group(1) if application_type else None,
            )
        )
    return events


def type_history(events: list[AppEvent]) -> list[str]:
    """Application types in announcement order, consecutive repeats folded."""
    history: list[str] = []
    for event in events:
        if event.application_type and history[-1:] != [event.application_type]:
            history.append(event.application_type)
    return history


def foreground_events(events: list[AppEvent]) -> list[str]:
    return [event.name for event in events if event.application_type == "Foreground"]


def has_exited(events: list[AppEvent]) -> bool:
    return any(event.name == EXIT_EVENT for event in events)


def launched_executable(run_output: str, target: str) -> str | None:
    """The executable path from ir-run's launch line."""
    match = re.search(rf"^ir-run: (/.*/{re.escape(target)}) --window-mode ", run_output, re.M)
    return match.group(1) if match else None


def record_launch(target: str, mode: str, frames: int, timeout: int) -> tuple[str, str]:
    """Run one launch under the event listener. Returns (run output, event log)."""
    with tempfile.NamedTemporaryFile(prefix="dock-smoke-", suffix=".log") as log_file:
        listener = subprocess.Popen(LISTEN_COMMAND, stdout=log_file, stderr=subprocess.STDOUT)
        try:
            time.sleep(LISTENER_SETTLE_SECONDS)
            run = subprocess.run(
                [
                    str(FLEET_RUN),
                    "--timeout",
                    str(timeout),
                    target,
                    "--window-mode",
                    mode,
                    "--exit-after-frames",
                    str(frames),
                ],
                cwd=REPO_ROOT,
                stdout=subprocess.PIPE,
                stderr=subprocess.STDOUT,
                text=True,
                errors="replace",
            )
            executable = launched_executable(run.stdout, target)
            deadline = time.monotonic() + EXIT_EVENT_WAIT_SECONDS
            while True:
                log = Path(log_file.name).read_text(errors="replace")
                if executable is None or has_exited(launch_events(log, executable)):
                    break
                if time.monotonic() >= deadline:
                    break
                time.sleep(0.2)
        finally:
            listener.terminate()
            listener.wait()
    return run.stdout, log


def grade(target: str, run_output: str, log: str) -> tuple[int, str]:
    """Exit status and verdict text for one launch."""
    executable = launched_executable(run_output, target)
    events = launch_events(log, executable) if executable else []
    history = " -> ".join(type_history(events)) or "none recorded"
    announced = foreground_events(events)
    if announced:
        return 1, f"FAIL types {history}; Foreground announced by {', '.join(announced)}"
    if "ir-run: RESULT=CLEAN " not in run_output:
        return 2, f"UNGRADED the launch did not exit cleanly; types {history}"
    if not has_exited(events):
        return 2, f"UNGRADED the event stream stops before the process exit; types {history}"
    return 0, f"PASS types {history}"


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--target", default="IRShapeDebug", help="built demo to launch")
    parser.add_argument("--frames", type=int, default=200, help="frames before the demo exits")
    parser.add_argument("--timeout", type=int, default=120, help="per-launch watchdog seconds")
    args = parser.parse_args()

    if sys.platform != "darwin":
        print("macos_dock_smoke: needs a macOS GUI session", file=sys.stderr)
        return 2

    # Unwinds through record_launch's finally, so no listener outlives the check.
    signal.signal(signal.SIGTERM, lambda signum, _frame: sys.exit(128 + signum))

    statuses = []
    for mode in UNATTENDED_MODES:
        run_output, log = record_launch(args.target, mode, args.frames, args.timeout)
        status, verdict = grade(args.target, run_output, log)
        print(f"{mode}: {verdict}", flush=True)
        if status == 2:
            print("\n".join(run_output.splitlines()[-15:]), flush=True)
        statuses.append(status)
    if 1 in statuses:
        return 1
    return max(statuses)


if __name__ == "__main__":
    sys.exit(main())
