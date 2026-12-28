"""Check built creation executables for unresolved Mach-O imports without launching them."""

from __future__ import annotations

import argparse
import os
import subprocess
from collections.abc import Iterator
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

from package_walk import MACOS_WALK_SCRIPT, report_failures, run_report_walk


def check_candidate(path: Path) -> list[str] | None:
    try:
        kind = subprocess.run(
            ["file", "-E", "-b", str(path)], check=True, capture_output=True, text=True
        ).stdout
        if "Mach-O" not in kind or "executable" not in kind:
            return None
        walk = run_report_walk("cmake", MACOS_WALK_SCRIPT, "OTOOL=otool", path)
        return report_failures(walk, "dependencies")
    except subprocess.CalledProcessError as error:
        return [f"{error}: {error.stderr.strip()}"]
    except (OSError, RuntimeError) as error:
        return [str(error)]


def candidates(root: Path) -> Iterator[Path]:
    def raise_error(error: OSError) -> None:
        raise error

    for directory, dirs, files in os.walk(root, onerror=raise_error):
        dirs[:] = [
            d for d in dirs if d not in {"CMakeFiles", "assets", "data", "shaders", "scripts"}
        ]
        for name in files:
            path = Path(directory) / name
            if path.is_file() and os.access(path, os.X_OK):
                yield path


def scan(build_dir: Path) -> int:
    root = build_dir.resolve() / "creations"
    checked = failed = 0
    try:
        paths = sorted(candidates(root))
        with ThreadPoolExecutor(max_workers=6) as pool:
            for path, errors in zip(paths, pool.map(check_candidate, paths)):
                if errors is None:
                    continue
                checked += 1
                if errors:
                    failed += 1
                    print(f"FAIL {path}: {'; '.join(errors)}")
                else:
                    print(f"OK {path}")
    except OSError as error:
        print(f"FAIL {error}")
        failed += 1
    if not checked:
        print(f"No Mach-O executables checked under {root}")
    print(f"checked={checked} failed={failed}")
    return int(not checked or failed > 0)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--build-dir", type=Path, default=Path("build"))
    raise SystemExit(scan(parser.parse_args().build_dir))
