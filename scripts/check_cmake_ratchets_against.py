#!/usr/bin/env python3
"""Grade CMake text ratchets against the measured base tree's tight values."""

from __future__ import annotations

import argparse
import os
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
CHECKS = (
    "run_header_using_directive_check.cmake",
    "run_common_cross_domain_include_check.cmake",
    "run_include_resolution_check.cmake",
    "run_commented_file_check.cmake",
)


def main(argv=None):
    parser = argparse.ArgumentParser()
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--against")
    mode.add_argument("--flat", action="store_true")
    args = parser.parse_args(argv)
    allow_raise = os.environ.get("RATCHET_ALLOW_BASELINE_RAISE") == "1"
    if args.flat or allow_raise:
        for name in CHECKS:
            checked = subprocess.run(
                ["cmake", f"-DPROJECT_ROOT={ROOT}", "-P", str(ROOT / "cmake" / name)],
                check=False)
            if checked.returncode:
                return checked.returncode
        return 0
    with tempfile.TemporaryDirectory(prefix="cmake-ratchet-base.") as directory:
        base = Path(directory) / "worktree"
        add = subprocess.run(
            ["git", "-C", str(ROOT), "worktree", "add", "--detach", str(base), args.against],
            check=False,
        )
        if add.returncode:
            return add.returncode
        try:
            tightened = subprocess.run(
                [
                    sys.executable,
                    str(ROOT / "scripts/tighten_cmake_ratchets.py"),
                    "--root",
                    str(base),
                ],
                cwd=base,
                check=False,
            )
            if tightened.returncode:
                return tightened.returncode
            for name in CHECKS:
                checked = subprocess.run(
                    [
                        "cmake",
                        f"-DPROJECT_ROOT={ROOT}",
                        f"-DRATCHET_BASELINE_ROOT={base}",
                        "-P",
                        str(ROOT / "cmake" / name),
                    ],
                    check=False,
                )
                if checked.returncode:
                    return checked.returncode
            return 0
        finally:
            subprocess.run(
                ["git", "-C", str(ROOT), "worktree", "remove", "--force", str(base)], check=False
            )


if __name__ == "__main__":
    sys.exit(main())
