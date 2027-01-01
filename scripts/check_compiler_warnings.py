"""Grade distinct GCC warning positions in a build log from the repository root."""

import argparse
import json
import os
import re
import subprocess
from collections import defaultdict
from pathlib import Path

WARNING = re.compile(r"(.+?):(\d+):(\d+): warning: .* \[(-W[^\]]+)\]$")
REPORT = "Compiler warning counts: "
TOTALS = "Compiler warnings: "
UNGRADED = {
    "-Wmaybe-uninitialized": "path reachability depends on inlining",
    "-Warray-bounds": "subscript ranges depend on constant propagation",
    "-Wstringop-overflow": "destination sizes depend on object size inference",
    "-Wstringop-overread": "source extents depend on object size inference",
    "-Wrestrict": "overlap depends on alias analysis",
    "-Wdangling-pointer": "lifetime analysis depends on visible callers",
    "-Wuse-after-free": "deallocation paths depend on inlining",
}


def positions(log):
    tracked = set(subprocess.check_output(["git", "ls-files", "-z"], text=True).split("\0"))
    found = defaultdict(set)
    for line in log:
        if ": warning: " in line and (match := WARNING.fullmatch(line.rstrip())):
            path, row, col, flag = match.groups()
            path = Path(os.path.relpath(path)).as_posix()
            if path in tracked:
                found[path, flag].add((int(row), int(col)))
    return found


def grade(found, baseline):
    counts = {}
    raised = new = graded = ungraded = 0
    for (path, flag), locations in sorted(found.items()):
        count = len(locations)
        # GCC prints some levelled options with a trailing '='.
        if flag.partition("=")[0] in UNGRADED:
            print(f"ungraded {path} {flag}: {count}")
            ungraded += count
            continue
        counts.setdefault(path, {})[flag] = count
        graded += count
        limit = baseline.get(path, {}).get(flag)
        if limit is not None and count <= limit:
            continue
        if limit is None:
            new += 1
        else:
            raised += 1
        # A count baseline cannot identify which of these positions was added.
        print(f"{path} {flag}: {limit or 0} -> {count}")
        for row, col in sorted(locations):
            print(f"  {path}:{row}:{col} [{flag}]")

    for path, flags in baseline.items():
        for flag, limit in flags.items():
            count = counts.get(path, {}).get(flag, 0)
            if count < limit:
                print(f"stale {path} {flag}: {limit} -> {count}")
    print(REPORT + json.dumps(counts, separators=(",", ":")))
    print(f"{TOTALS}{graded} graded, {ungraded} ungraded, {raised} raised counts, "
          f"{new} new file/flag pairs")
    return int(bool(raised or new))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--log", type=Path, required=True)
    parser.add_argument("--baseline", type=Path, required=True)
    args = parser.parse_args()
    with args.log.open(encoding="utf-8", errors="replace") as log:
        return grade(positions(log), json.loads(args.baseline.read_text()))


if __name__ == "__main__":
    raise SystemExit(main())
