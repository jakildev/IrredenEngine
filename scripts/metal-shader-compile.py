#!/usr/bin/env python3
"""Run the headless Metal shader compiler through the fleet launcher."""

from __future__ import annotations

import argparse
import subprocess
import sys
from pathlib import Path


def run_validator(shader_dir: Path | None) -> int:
    command = ["fleet-run", "--timeout", "300", "IRMetalShaderCompile"]
    if shader_dir is not None:
        command.extend(["--shader-dir", str(shader_dir)])
    result = subprocess.run(command, capture_output=True, text=True, check=False)
    if result.stdout:
        print(result.stdout, end="")
    if result.stderr:
        print(result.stderr, end="", file=sys.stderr)
    return result.returncode


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(
        description="Compile every top-level Metal shader through the runtime loader."
    )
    parser.add_argument("--shader-dir", type=Path)
    args = parser.parse_args(argv)
    return run_validator(args.shader_dir)


if __name__ == "__main__":
    raise SystemExit(main())
