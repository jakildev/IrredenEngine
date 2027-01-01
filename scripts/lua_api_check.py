#!/usr/bin/env python3
"""Check tracked creation Lua against the generated engine API definitions.

Every tracked `.lua` file under `creations/` and `assets/` is read by LuaLS
(`lua-language-server --check`) with `engine/script/lua_definitions/` as its
library. Two of its diagnostics are findings: `undefined-global`, a global
neither the definitions nor the creation define, and `undefined-field`, a
field read from a value whose class the definitions declare, that has no such
field. A field read from any other value is not a finding: the definitions
carry few return types, so LuaLS takes what most API calls return for nil.

LuaLS resolves the value, through aliases and scopes, but its report does not
name the class. A root with an undefined field is therefore read a second
time, with every class in the definitions an alias of `any`. A field still
undefined then was not read from one of those classes.

One run covers one check root: a directory under `creations/demos/` or
`creations/editors/`, another directory under `creations/`, or `assets`. A
global one creation assigns therefore never hides a misspelling in another.
Each root is staged into a scratch workspace from `git ls-files`, so build
directories and untracked files are never read. A tracked `lua_definitions/`
directory inside a root joins that root's library.

LuaLS exits 0 with an empty report when a check aborts, so each workspace also
holds a canary file with one finding of each kind. A report without the ones
its definitions call for is an unreadable run, never a pass.

The tool and its archive hashes are pinned in `lua_api_check_tool.json`.
`--fetch DIR` downloads, verifies and unpacks the archive for this platform;
a check uses `lua-language-server` from PATH and refuses another version.

Baseline: `lua_api_check_baseline.json` maps a check root to the sorted tokens
(`<code>:<expression>`) it may hold: names a creation itself binds or registers.
A token no longer found is a notice. `--update-baseline` only removes tokens,
and writes nothing on a host without the pinned tool.

Usage:
  lua_api_check.py [--root DIR] [--update-baseline]
  lua_api_check.py --fetch DIR

Exit status: 0 clean, 1 findings, 2 the check could not run.
"""

from __future__ import annotations

import argparse
import hashlib
import json
import os
import platform
import re
import shutil
import subprocess
import sys
import tarfile
import tempfile
import urllib.parse
import urllib.request
from collections import defaultdict
from concurrent.futures import ThreadPoolExecutor
from dataclasses import dataclass
from pathlib import Path

REPO = Path(__file__).resolve().parents[1]
TOOL = "lua-language-server"
PIN_REL = "scripts/lua_api_check_tool.json"
BASELINE_REL = "scripts/lua_api_check_baseline.json"
DEFINITIONS_REL = "engine/script/lua_definitions"
TREES = ("creations", "assets")
# Trees whose every child directory is a creation of its own.
CREATION_PARENTS = (("creations", "demos"), ("creations", "editors"))
CODES = ("undefined-global", "undefined-field")
TOOL_TIMEOUT_SECONDS = 300

# Sorts after a creation's own files, which LuaLS reads in path order.
CANARY_NAME = "zzz_lua_api_check_canary.lua"
CANARY = "local _ = IREntity.luaApiCheckCanary\n_ = luaApiCheckCanary\n"
CANARY_FIELD = "undefined-field:IREntity.luaApiCheckCanary"
CANARY_GLOBAL = "undefined-global:luaApiCheckCanary"

CLASS = re.compile(r"^---@class (\S+).*", re.MULTILINE)
FIELD = re.compile(r"^---@field .*\n", re.MULTILINE)

REMEDY = (
    "Fix a misspelled name. Declare a name the creation itself binds or registers in a tracked "
    "lua_definitions/ directory inside the creation (docs/design/script-lua-binding-surface.md, "
    "Checking creation Lua)."
)


class CheckError(RuntimeError):
    """The check could not run, so it has no verdict."""


class ToolUnavailable(CheckError):
    """The pinned tool is not on this host."""


@dataclass(frozen=True, order=True)
class Finding:
    path: str
    line: int
    column: int
    token: str


def tracked(repo: Path, *pathspecs: str) -> list[str]:
    result = subprocess.run(
        ["git", "-C", str(repo), "ls-files", "-z", "--", *pathspecs],
        capture_output=True,
        text=True,
        check=False,
    )
    if result.returncode:
        raise CheckError(f"git ls-files failed: {result.stderr.strip()}")
    return sorted(
        rel for rel in result.stdout.split("\0") if rel.endswith(".lua") and (repo / rel).is_file()
    )


def check_root_of(rel: str) -> str:
    parts = Path(rel).parts
    if parts[0] != "creations":
        return parts[0]
    depth = 3 if parts[:2] in CREATION_PARENTS else 2
    return "/".join(parts[: min(depth, len(parts) - 1)])


def select(repo: Path, root: str | None) -> dict[str, list[str]]:
    if root is not None:
        files = tracked(repo, root)
        return {root: files} if files else {}
    roots: dict[str, list[str]] = defaultdict(list)
    for rel in tracked(repo, *TREES):
        roots[check_root_of(rel)].append(rel)
    return dict(sorted(roots.items()))


def load_pin(repo: Path) -> dict:
    return json.loads((repo / PIN_REL).read_text(encoding="utf-8"))


def locate_tool(pin: dict) -> str:
    tool = shutil.which(TOOL)
    if tool is None:
        raise ToolUnavailable(f"{TOOL} is not on PATH; --fetch DIR unpacks the pinned copy")
    result = subprocess.run(
        [tool, "--version"],
        capture_output=True,
        text=True,
        check=False,
        timeout=TOOL_TIMEOUT_SECONDS,
    )
    version = result.stdout.strip()
    if result.returncode or version != pin["version"]:
        raise ToolUnavailable(f"{tool} reports version {version!r}; the pin is {pin['version']!r}")
    return tool


def fetch(pin: dict, destination: Path) -> Path:
    key = f"{platform.system()}-{platform.machine()}".lower()
    asset = pin["platforms"].get(key)
    if asset is None:
        raise CheckError(f"no pinned {TOOL} archive for {key}")
    if destination.exists() and any(destination.iterdir()):
        raise CheckError(f"{destination} is not empty")
    with urllib.request.urlopen(asset["url"], timeout=TOOL_TIMEOUT_SECONDS) as response:
        archive = response.read()
    digest = hashlib.sha256(archive).hexdigest()
    if digest != asset["sha256"]:
        raise CheckError(f"{asset['url']}: SHA-256 is {digest}, the pin is {asset['sha256']}")
    destination.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryFile() as handle:
        handle.write(archive)
        handle.seek(0)
        with tarfile.open(fileobj=handle, mode="r:gz") as unpacked:
            unpacked.extractall(destination, filter="data")
    return destination / "bin"


def copy_files(repo: Path, files: list[str], destination: Path) -> None:
    for rel in files:
        target = destination / rel
        target.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(repo / rel, target)


def expression_at(line: str, start: int, end: int) -> str:
    """The dotted expression ending at a UTF-16 column range of `line`."""
    encoded = line.encode("utf-16-le")
    before = encoded[: start * 2].decode("utf-16-le")
    name = encoded[start * 2 : end * 2].decode("utf-16-le")
    chain = re.search(r"(?:[A-Za-z_]\w*\s*[.:]\s*)*$", before).group()
    return re.sub(r"\s", "", chain).replace(":", ".") + name


def copy_without_classes(library: Path, destination: Path) -> None:
    for path in library.rglob("*.lua"):
        target = destination / path.relative_to(library)
        target.parent.mkdir(parents=True, exist_ok=True)
        text = FIELD.sub("", path.read_text(encoding="utf-8"))
        target.write_text(CLASS.sub(r"---@alias \1 any", text), encoding="utf-8")


def read_report(report: Path, workspace: Path) -> set[Finding]:
    data = json.loads(report.read_text(encoding="utf-8"))
    findings = set()
    # LuaLS writes an empty object as `[]`.
    for uri, diagnostics in data.items() if isinstance(data, dict) else ():
        # The workspace name is unique, and holds no character a URI escapes.
        _, separator, rel = urllib.parse.unquote(uri).partition(f"/{workspace.name}/")
        if not separator:
            continue
        lines = (workspace / rel).read_text(encoding="utf-8").split("\n")
        for diagnostic in diagnostics:
            if diagnostic["code"] not in CODES:
                continue
            start, end = diagnostic["range"]["start"], diagnostic["range"]["end"]
            name = expression_at(lines[start["line"]], start["character"], end["character"])
            token = f"{diagnostic['code']}:{name}"
            findings.add(Finding(rel, start["line"] + 1, start["character"] + 1, token))
    return findings


def run_tool(
    tool: str, workspace: Path, libraries: list[Path], output: Path, canary: set[str]
) -> set[Finding]:
    """The findings in `workspace`, less the canary file's, which must be `canary`."""
    output.mkdir()
    config = output / "config.json"
    config.write_text(
        json.dumps(
            {
                "runtime.version": "LuaJIT",
                "workspace.library": [str(library) for library in libraries],
                "workspace.checkThirdParty": False,
                "diagnostics.neededFileStatus": {code: "Any!" for code in CODES},
            }
        ),
        encoding="utf-8",
    )
    report = output / "report.json"
    result = subprocess.run(
        [
            tool,
            f"--check={workspace}",
            "--check_format=json",
            f"--check_out_path={report}",
            "--checklevel=Warning",
            f"--configpath={config}",
            f"--logpath={output / 'log'}",
            f"--metapath={output / 'meta'}",
        ],
        capture_output=True,
        text=True,
        check=False,
        timeout=TOOL_TIMEOUT_SECONDS,
    )
    printed = (result.stdout + result.stderr).strip()
    if not report.is_file():
        raise CheckError(f"{TOOL} exited {result.returncode} with no report\n{printed}")
    findings = read_report(report, workspace)
    seen = {finding.token for finding in findings if finding.path == CANARY_NAME}
    if seen != canary:
        raise CheckError(
            f"{TOOL} exited {result.returncode}: the canary file must report "
            f"{', '.join(sorted(canary))}; it reported {', '.join(sorted(seen)) or 'nothing'}"
            f"\n{printed}"
        )
    return {finding for finding in findings if finding.path != CANARY_NAME}


def check_root(tool: str, repo: Path, files: list[str], scratch: Path) -> list[Finding]:
    with tempfile.TemporaryDirectory(dir=scratch, prefix="root_") as temp:
        private = Path(temp)
        workspace = Path(tempfile.mkdtemp(dir=private, prefix="workspace_"))
        own = [rel for rel in files if "lua_definitions" in Path(rel).parts]
        copy_files(repo, [rel for rel in files if rel not in own], workspace)
        (workspace / CANARY_NAME).write_text(CANARY, encoding="utf-8")
        libraries = [scratch / "library"]
        classless = [scratch / "classless"]
        if own:
            libraries.append(private / "library")
            classless.append(private / "classless")
            copy_files(repo, own, libraries[-1])
            copy_without_classes(libraries[-1], classless[-1])

        findings = run_tool(
            tool, workspace, libraries, private / "typed", {CANARY_FIELD, CANARY_GLOBAL}
        )
        fields = {finding for finding in findings if finding.token.startswith("undefined-field:")}
        if fields:
            findings -= fields & run_tool(
                tool, workspace, classless, private / "untyped", {CANARY_GLOBAL}
            )
    return sorted(findings)


def check(tool: str, repo: Path, roots: dict[str, list[str]]) -> dict[str, list[Finding]]:
    definitions = tracked(repo, DEFINITIONS_REL)
    if not definitions:
        raise CheckError(f"no tracked definitions under {DEFINITIONS_REL}")

    with tempfile.TemporaryDirectory(prefix="lua_api_check_") as temp:
        scratch = Path(temp).resolve()
        copy_files(repo, definitions, scratch / "library")
        copy_without_classes(scratch / "library", scratch / "classless")

        def run(root: str) -> list[Finding]:
            try:
                return check_root(tool, repo, roots[root], scratch)
            except (CheckError, subprocess.TimeoutExpired) as error:
                raise CheckError(f"{root}: {error}") from error

        with ThreadPoolExecutor(os.cpu_count()) as pool:
            return dict(zip(roots, pool.map(run, roots), strict=True))


def write_baseline(path: Path, baseline: dict[str, set[str]]) -> None:
    kept = {root: sorted(tokens) for root, tokens in sorted(baseline.items()) if tokens}
    path.write_text(json.dumps(kept, indent=1) + "\n", encoding="utf-8")


def grade(args: argparse.Namespace) -> int:
    repo = args.repo_root.resolve()
    try:
        tool = locate_tool(load_pin(repo))
    except ToolUnavailable as error:
        if not args.update_baseline:
            raise
        print(f"baseline not updated: {error}")
        return 0
    root = args.root and Path(os.path.relpath(args.root.resolve(), repo)).as_posix()
    roots = select(repo, root)
    if not roots:
        raise CheckError("no tracked Lua file to check")
    found = check(tool, repo, roots)

    baseline_path = repo / BASELINE_REL
    baseline = {
        name: set(tokens)
        for name, tokens in json.loads(baseline_path.read_text(encoding="utf-8")).items()
    }
    fresh = []
    stale = []
    for name in sorted(baseline.keys() | roots.keys()) if root is None else [root]:
        accepted = baseline.get(name, set())
        findings = found.get(name, [])
        fresh.extend(finding for finding in findings if finding.token not in accepted)
        stale.extend((name, token) for token in sorted(accepted - {f.token for f in findings}))

    for finding in fresh:
        print(f"{finding.path}:{finding.line}: {finding.token}")
    if fresh:
        print(REMEDY)
    if args.update_baseline:
        for name, token in stale:
            baseline[name].discard(token)
        write_baseline(baseline_path, baseline)
        print(f"baseline updated: {len(stale)} stale token(s) removed")
    else:
        for name, token in stale:
            print(f"notice: stale baseline token {token} under {name}")
    files = sum(map(len, roots.values()))
    total = sum(map(len, found.values()))
    print(
        f"Lua API check: {files} file(s) in {len(roots)} check root(s), "
        f"{len(fresh)} finding(s), {total - len(fresh)} baselined"
    )
    return 1 if fresh else 0


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.split("\n", 1)[0])
    parser.add_argument("--repo-root", type=Path, default=REPO, help=argparse.SUPPRESS)
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--root", type=Path, help="check this one directory as a check root")
    mode.add_argument(
        "--fetch", type=Path, metavar="DIR", help="unpack the pinned tool; print its bin directory"
    )
    parser.add_argument(
        "--update-baseline", action="store_true", help="drop stale tokens; never adds one"
    )
    args = parser.parse_args(argv)
    if args.fetch and args.update_baseline:
        parser.error("--fetch does not combine with --update-baseline")
    try:
        if args.fetch:
            print(fetch(load_pin(args.repo_root), args.fetch))
            return 0
        return grade(args)
    except (
        CheckError,
        LookupError,
        OSError,
        ValueError,
        subprocess.SubprocessError,
        tarfile.TarError,
    ) as error:
        print(f"lua_api_check.py: {type(error).__name__}: {error}", file=sys.stderr)
        return 2


if __name__ == "__main__":
    sys.exit(main())
