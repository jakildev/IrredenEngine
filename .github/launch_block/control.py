"""Hosted control: does a slow-frame block follow the first launch of a fresh link?

A: relink, launch zoom 1.  B: the same file again.  C: relink, zoom 4, then zoom 1.
D: relink, wait 45 s, launch zoom 1.  All with a warm shader cache.
"""
import json
import subprocess
import sys
import time
from pathlib import Path

ROOT = Path.cwd()
TARGET = "IRPerfGrid"
BINARY = ROOT / "build/creations/demos/perf_grid" / TARGET
REPORT = BINARY.parent / "save_files/profile_report.txt"
OUT = ROOT / "save_files/perf/launch-block"
SAMPLER = Path(__file__).with_name("sampler.py")


def relink():
    BINARY.unlink(missing_ok=True)
    started = time.time()
    subprocess.run(["cmake", "--build", "build", "--target", TARGET, "--parallel", "4"],
                   check=True)
    if not BINARY.exists():
        raise SystemExit("relink produced no binary")
    return {"link_started": started, "link_ended": time.time()}


def launch(name, zoom, link, frames=60, sample=True):
    REPORT.unlink(missing_ok=True)
    sampler = None
    if sample:
        sampler = subprocess.Popen([sys.executable, str(SAMPLER), str(OUT / f"{name}.jsonl")],
                                   stdin=subprocess.PIPE)
        time.sleep(1.5)
    started = time.time()
    with open(OUT / f"{name}.log", "w") as log:
        process = subprocess.Popen(
            ["fleet-run", "--timeout", "300", TARGET, "--auto-profile", str(frames),
             "--zoom", str(zoom), "--subdivision-mode", "full", "--base-subdivisions", "1"],
            stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        for line in process.stdout:
            log.write(f"{time.time():.3f} {line}")
        status = process.wait()
    ended = time.time()
    if sampler:
        sampler.stdin.close()
        sampler.wait(timeout=30)
    (OUT / f"{name}.txt").write_bytes(REPORT.read_bytes())
    record = {"name": name, "zoom": zoom, "sampled": sample, "started": started,
              "ended": ended, "exit": status, **link}
    with open(OUT / "launches.jsonl", "a") as handle:
        handle.write(json.dumps(record) + "\n")
    print(record, flush=True)


def main():
    OUT.mkdir(parents=True)
    with open(OUT / "host.txt", "w") as host:
        for command in ("lscpu", "ps -eo pid,ppid,ni,pcpu,comm,args --sort=-pcpu",
                        "systemctl list-units --type=service --state=running --no-pager",
                        "systemctl list-timers --all --no-pager"):
            host.write(f"$ {command}\n")
            host.flush()
            subprocess.run(command.split(), stdout=host, stderr=subprocess.STDOUT)
    link = relink()
    launch("warm-zoom1", 1, link)
    launch("warm-zoom4", 4, link, frames=10)
    for index in (1, 2, 3, 4):
        sample = index != 3
        link = relink()
        launch(f"A{index}", 1, link, sample=sample)
        launch(f"B{index}", 1, link, sample=sample)
        if index <= 2:
            link = relink()
            launch(f"C{index}-first-zoom4", 4, link, frames=40)
            launch(f"C{index}-second-zoom1", 1, link)
    link = relink()
    time.sleep(45)
    launch("D1", 1, link)


if __name__ == "__main__":
    main()
