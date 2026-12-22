#!/usr/bin/env python3
"""Tighten the four cheap CMake text ratchets in the current tree."""

from __future__ import annotations

import argparse
import subprocess
import sys
from pathlib import Path

DEFAULT_ROOT = Path(__file__).resolve().parent.parent
CHECKS = (
    "run_header_using_directive_check.cmake",
    "run_common_cross_domain_include_check.cmake",
    "run_include_resolution_check.cmake",
    "run_commented_file_check.cmake",
)


def main(argv=None):
    parser = argparse.ArgumentParser()
    parser.add_argument("--root", type=Path, default=DEFAULT_ROOT)
    args = parser.parse_args(argv)
    root = args.root.resolve()
    for name in CHECKS:
        proc = subprocess.run(
            [
                "cmake",
                f"-DPROJECT_ROOT={root}",
                "-DUPDATE_RATCHET_BASELINES=ON",
                "-P",
                str(DEFAULT_ROOT / "cmake" / name),
            ],
            check=False,
        )
        if proc.returncode:
            return proc.returncode
    return 0


if __name__ == "__main__":
    sys.exit(main())
