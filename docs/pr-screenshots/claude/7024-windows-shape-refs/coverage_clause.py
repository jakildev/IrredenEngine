"""Coverage re-bless clause: run widths and exact colour locality.

Usage: coverage_clause.py <worktree> <w> <border> <parent-dir> <head-dir> [row...]
Every horizontal run of changed pixels must be w wide, and every changed pixel's new RGB
must occur in the parent within the (2w+1)^2 window centred on it. Exact, no tolerance.
"""
import importlib.util
import sys
from collections import Counter
from pathlib import Path


def load_reader(worktree):
    spec = importlib.util.spec_from_file_location("rc", Path(worktree) / "scripts/render-compare.py")
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module.read_png


def main():
    worktree, w, border = sys.argv[1], int(sys.argv[2]), int(sys.argv[3])
    parent_root, head_root, rows = Path(sys.argv[4]), Path(sys.argv[5]), sys.argv[6:]
    read_png = load_reader(worktree)
    rows = rows or sorted(p.relative_to(parent_root).as_posix() for p in parent_root.rglob("*.png"))
    failed, total, total_hits, moved = 0, 0, 0, 0
    print("| Row | Changed | Run widths | New in parent window | Old in head window |")
    print("|---|---:|---|---:|---:|")
    for row in rows:
        width, height, bpp, a = read_png(str(parent_root / row))
        width_b, height_b, bpp_b, b = read_png(str(head_root / row))
        if (width, height, bpp) != (width_b, height_b, bpp_b):
            print(f"{row}: size or format differs")
            return 2
        a, b, stride = bytes(a), bytes(b), width * bpp
        if a == b:
            continue
        moved += 1

        def px(data, x, y):
            at = y * stride + x * bpp
            return data[at:at + 3]

        runs, hits, back, changed, misses = Counter(), 0, 0, 0, []
        for y in range(height):
            if a[y * stride:(y + 1) * stride] == b[y * stride:(y + 1) * stride]:
                continue
            xs = [x for x in range(width) if px(a, x, y) != px(b, x, y)]
            start = prev = None
            for x in xs + [None]:
                if prev is not None and x != prev + 1:
                    runs[prev - start + 1] += 1
                    start = x
                elif prev is None:
                    start = x
                prev = x
            for x in xs:
                if not (border <= x < width - border and border <= y < height - border):
                    continue
                changed += 1
                window = [(u, v) for v in range(max(0, y - w), min(height, y + w + 1))
                          for u in range(max(0, x - w), min(width, x + w + 1))]
                new, old = px(b, x, y), px(a, x, y)
                if any(px(a, u, v) == new for u, v in window):
                    hits += 1
                else:
                    misses.append((x, y))
                back += any(px(b, u, v) == old for u, v in window)
        total, total_hits = total + changed, total_hits + hits
        print(f"| `{row}` | {changed} | {dict(sorted(runs.items()))} | {hits} | {back} |")
        if misses:
            print(f"  misses: {misses[:12]}")
        failed += bool(misses) or set(runs) != {w}
    print(f"{moved} moved rows, {total_hits} of {total} changed pixels found, {failed} rows failing")
    return 1 if failed or not moved else 0


raise SystemExit(main())
