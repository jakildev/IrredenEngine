#!/usr/bin/env python3
"""Run the Khronos reference front end over every top-level GLSL program.

The front end is `glslangValidator` in its OpenGL mode (no `-V` / `-G`), one
invocation per program. Each program's flattened source is written to a
scratch file named `<stem>.<stage>`, the stage (`comp` / `vert` / `frag` /
`geom`) taken from the `c_` / `v_` / `f_` / `g_` prefix, so the front end
reads the stage from the extension. Stdin is not used: glslang 16.2 refuses
`-S <stage> --stdin` in that order.

Program selection and `#include` flattening are `shader-compile-verify.py`'s
(`select_programs`, `resolve_includes`), loaded rather than copied, so the
front end reads the same text the engine hands the driver.

Usage:
  glsl_front_end_lint.py [--shader-dir DIR] [--front-end PATH]

Exit codes:
  0 — the front end accepted every program
  1 — it rejected at least one; each is named with the front end's messages
  2 — no program found, or the front end is missing or will not run
"""

from __future__ import annotations

import argparse
import importlib.machinery
import importlib.util
import os
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

SCRIPTS = Path(__file__).resolve().parent
DEFAULT_SHADER_DIR = SCRIPTS.parent / "engine/render/src/shaders"
FRONT_END = "glslangValidator"
MAX_MESSAGE_LINES = 20


def _load_shader_compile_verify():
    name = "shader_compile_verify"
    loader = importlib.machinery.SourceFileLoader(name, str(SCRIPTS / "shader-compile-verify.py"))
    module = importlib.util.module_from_spec(importlib.util.spec_from_loader(name, loader))
    loader.exec_module(module)
    return module


_scv = _load_shader_compile_verify()
STAGE_BY_PREFIX = {**_scv.STAGE_BY_PREFIX, "g_": "geom"}


def stage_for(name: str) -> str | None:
    return next((stage for prefix, stage in STAGE_BY_PREFIX.items()
                 if name.startswith(prefix)), None)


def front_end_command(front_end: str, source_file: str) -> list[str]:
    return [front_end, source_file]


def front_end_version(front_end: str) -> str:
    result = subprocess.run([front_end, "--version"], capture_output=True, text=True,
                            check=False)
    lines = (result.stdout + result.stderr).strip().splitlines()
    if result.returncode != 0 or not lines:
        raise OSError(f"`{front_end} --version` exited {result.returncode}")
    return lines[0].strip()


def messages(output: str, source_file: Path) -> list[str]:
    """The front end's diagnostic lines, the scratch directory stripped from
    paths and the file-name banner dropped."""
    prefix = f"{source_file.parent}{os.sep}"
    lines = (line.rstrip().replace(prefix, "") for line in output.splitlines())
    return [line for line in lines if line.strip() and line.strip() != source_file.name]


def check_program(front_end: str, path: Path, scratch: Path) -> list[str] | None:
    """None when the front end accepts `path`, else its messages."""
    stage = stage_for(path.name)
    if stage is None:
        return [f"no stage prefix ({', '.join(STAGE_BY_PREFIX)})"]
    source_file = scratch / f"{path.stem}.{stage}"
    source_file.write_text(_scv.resolve_includes(path), encoding="utf-8")
    result = subprocess.run(front_end_command(front_end, str(source_file)),
                            capture_output=True, text=True, check=False)
    if result.returncode == 0:
        return None
    return (messages(result.stdout + result.stderr, source_file)
            or [f"exit {result.returncode}, no message"])


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(
        description="Compile every top-level GLSL program with glslangValidator.")
    parser.add_argument("--shader-dir", type=Path, default=DEFAULT_SHADER_DIR,
                        help="shader tree to read (default: engine/render/src/shaders)")
    parser.add_argument("--front-end", default=FRONT_END,
                        help="front end executable (default: %(default)s on PATH)")
    args = parser.parse_args(argv)

    front_end = shutil.which(args.front_end)
    if front_end is None:
        print(f"glsl_front_end_lint: {args.front_end} not found", file=sys.stderr)
        return 2
    try:
        version = front_end_version(front_end)
    except OSError as error:
        print(f"glsl_front_end_lint: {error}", file=sys.stderr)
        return 2
    programs = _scv.select_programs(args.shader_dir)
    if not programs:
        print(f"glsl_front_end_lint: no top-level programs in {args.shader_dir}",
              file=sys.stderr)
        return 2

    command = " ".join(front_end_command(Path(front_end).name, "<stem>.<stage>"))
    print(f"{version} | {command}")
    rejected = []
    with tempfile.TemporaryDirectory(prefix="glsl-front-end-") as scratch:
        for path in programs:
            found = check_program(front_end, path, Path(scratch))
            if found is None:
                continue
            rejected.append(path.name)
            print(f"FAIL {path.name}", flush=True)
            for line in found[:MAX_MESSAGE_LINES]:
                print(f"  {line}")
    print(f"GLSL front end: {len(programs) - len(rejected)}/{len(programs)}"
          + (f"; rejected: {', '.join(rejected)}" if rejected else ""))
    return 1 if rejected else 0


if __name__ == "__main__":
    sys.exit(main())
