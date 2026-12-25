"""Sample per-thread CPU ticks for every process until stdin closes.

One JSON line per sample: monotonic and wall time, /proc/stat cpu totals, fork
count, and the threads whose tick count moved since the previous sample.
"""
import json
import os
import select
import sys
import time

INTERVAL = 0.4


def read(path):
    try:
        with open(path, "rb") as handle:
            return handle.read().decode("utf-8", "replace")
    except OSError:
        return ""


def threads():
    for pid in filter(str.isdigit, os.listdir("/proc")):
        try:
            tids = os.listdir(f"/proc/{pid}/task")
        except OSError:
            continue
        for tid in tids:
            text = read(f"/proc/{pid}/task/{tid}/stat")
            if not text:
                continue
            comm = text[text.index("(") + 1:text.rindex(")")]
            fields = text[text.rindex(")") + 2:].split()
            yield (pid, tid, fields[19]), comm, int(fields[11]) + int(fields[12])


def describe(pid):
    command = read(f"/proc/{pid}/cmdline").replace("\0", " ").strip()[:160]
    if command:
        return command
    return "[" + read(f"/proc/{pid}/comm").strip() + "]"


def main(out_path):
    previous, names = {}, {}
    with open(out_path, "w") as out:
        while True:
            stat = read("/proc/stat").splitlines()
            now = {"mono": time.monotonic(), "wall": time.time(),
                   "cpu": [int(v) for v in stat[0].split()[1:]],
                   "forks": next(int(line.split()[1]) for line in stat
                                 if line.startswith("processes"))}
            current, moved = {}, []
            for key, comm, ticks in threads():
                current[key] = ticks
                delta = ticks - previous.get(key, 0 if previous else ticks)
                if delta:
                    pid = key[0]
                    if pid not in names:
                        names[pid] = describe(pid)
                    moved.append([pid, key[1], comm, delta, names[pid]])
            now["moved"] = moved
            previous = current
            out.write(json.dumps(now) + "\n")
            out.flush()
            if select.select([sys.stdin], [], [], INTERVAL)[0]:
                return


if __name__ == "__main__":
    main(sys.argv[1])
