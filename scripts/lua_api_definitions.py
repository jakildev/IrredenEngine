#!/usr/bin/env python3
"""Generate LuaLS definitions from an Irreden Engine Lua API dump.

Dump schema version 1 is JSON with ``schema: 1`` and a ``globals`` table
node. Nodes have ``kind`` set to ``table``, ``function``, ``integer``,
``number``, ``string``, ``boolean``, ``enum``, or ``usertype``. Tables map
``members`` to child nodes, enums map names to integer values, and usertypes
list the sol2 storage keys visible on their instances.
"""

from __future__ import annotations

import argparse
import copy
import json
import re
import sys
from pathlib import Path

IDENTIFIER = re.compile(r"^[A-Za-z_][A-Za-z0-9_]*$")
CPP_NON_CODE = re.compile(
    r'//[^\n]*|/\*.*?\*/|R"\(.*?\)"|"(?:\\.|[^"\\])*"|\'(?:\\.|[^\'\\])*\'',
    re.DOTALL,
)


def load_dump(path: Path) -> dict:
    data = json.loads(path.read_text(encoding="utf-8"))
    if data.get("schema") != 1:
        raise ValueError(f"{path}: unsupported schema {data.get('schema')!r}")
    globals_node = data.get("globals")
    if not isinstance(globals_node, dict) or globals_node.get("kind") != "table":
        raise ValueError(f"{path}: globals must be a table node")
    return data


def subtract_node(node: dict, baseline: dict | None) -> dict | None:
    if baseline is None or node.get("kind") != baseline.get("kind"):
        return copy.deepcopy(node)
    kind = node["kind"]
    if kind == "table":
        baseline_members = baseline.get("members", {})
        members = {
            name: delta
            for name, child in sorted(node.get("members", {}).items())
            if (
                delta := subtract_node(child, baseline_members.get(name))
            )
            is not None
        }
        return {"kind": "table", "members": members} if members else None
    if kind == "enum":
        members = {
            name: value
            for name, value in sorted(node.get("members", {}).items())
            if baseline.get("members", {}).get(name) != value
        }
        return {"kind": "enum", "members": members} if members else None
    if kind == "usertype":
        old = set(baseline.get("members", []))
        members = sorted(set(node.get("members", [])) - old)
        return {"kind": "usertype", "members": members} if members else None
    return None


def lua_key(parent: str, name: str) -> str:
    if IDENTIFIER.fullmatch(name):
        return f"{parent}.{name}" if parent else name
    return f"{parent}[{json.dumps(name)}]" if parent else f"_G[{json.dumps(name)}]"


def emit_node(node: dict, expression: str, type_name: str, lines: list[str]) -> None:
    kind = node["kind"]
    if kind == "function":
        if IDENTIFIER.fullmatch(expression.rsplit(".", 1)[-1]):
            lines.append(f"function {expression}(...) end")
        else:
            lines.append(f"{expression} = function(...) end")
        return
    if kind in {"integer", "number", "string", "boolean"}:
        lines.extend((f"---@type {kind}", f"{expression} = nil"))
        return
    if kind == "enum":
        lines.append(f"---@enum {type_name}")
        lines.append(f"{expression} = {{")
        for name, value in sorted(node.get("members", {}).items()):
            key = name if IDENTIFIER.fullmatch(name) else f"[{json.dumps(name)}]"
            lines.append(f"    {key} = {value},")
        lines.append("}")
        return
    if kind == "usertype":
        members = sorted(set(node.get("members", [])))
        lines.append(f"---@class {type_name}")
        for member in members:
            if member == "new":
                continue
            field = member if IDENTIFIER.fullmatch(member) else f"[{json.dumps(member)}]"
            lines.append(f"---@field {field} any")
        lines.append(f"{expression} = {{}}")
        if "new" in members:
            lines.extend(
                (
                    f"---@return {type_name}",
                    f"function {expression}.new(...) end",
                )
            )
        return
    if kind != "table":
        raise ValueError(f"unknown node kind {kind!r}")
    lines.append(f"{expression} = {{}}")
    for name, child in sorted(node.get("members", {}).items()):
        lines.append("")
        child_expression = lua_key(expression, name)
        child_type = f"{type_name}.{name}"
        emit_node(child, child_expression, child_type, lines)


def output_name(global_name: str) -> str:
    safe = re.sub(r"[^A-Za-z0-9_.-]", "_", global_name)
    return f"{safe}.lua"


def render_definitions(data: dict, baseline: dict | None = None) -> dict[str, str]:
    node = data["globals"]
    if baseline is not None:
        node = subtract_node(node, baseline["globals"])
        if node is None:
            return {}
    rendered: dict[str, str] = {}
    owners: dict[str, str] = {}
    for name, child in sorted(node.get("members", {}).items()):
        filename = output_name(name)
        if filename in owners:
            raise ValueError(
                f"global names {owners[filename]!r} and {name!r} map to {filename!r}"
            )
        owners[filename] = name
        lines = ["---@meta", ""]
        emit_node(child, lua_key("", name), name, lines)
        rendered[filename] = "\n".join(lines).rstrip() + "\n"
    return rendered


def validate_luarc(path: Path, output_directory: Path) -> list[str]:
    data = json.loads(path.read_text(encoding="utf-8"))
    diagnostics = data.get("diagnostics", {})
    errors = []
    if "diagnostics.globals" in data or "globals" in diagnostics:
        errors.append(f"{path}: diagnostics.globals must be absent")
    expected = output_directory.as_posix()
    libraries = data.get("workspace.library", data.get("workspace", {}).get("library", []))
    if expected not in libraries:
        errors.append(f"{path}: workspace.library is missing {expected!r}")
    return errors


def check_outputs(expected: dict[str, str], output_directory: Path) -> list[str]:
    actual_names = {path.name for path in output_directory.glob("*.lua")}
    expected_names = set(expected)
    errors = [
        f"unexpected generated file: {name}"
        for name in sorted(actual_names - expected_names)
    ]
    errors.extend(
        f"missing generated file: {name}"
        for name in sorted(expected_names - actual_names)
    )
    for name in sorted(actual_names & expected_names):
        if (output_directory / name).read_text(encoding="utf-8") != expected[name]:
            errors.append(f"generated file differs: {name}")
    return errors


def write_outputs(expected: dict[str, str], output_directory: Path) -> None:
    output_directory.mkdir(parents=True, exist_ok=True)
    for path in output_directory.glob("*.lua"):
        content = path.read_text(encoding="utf-8")
        generated = content.startswith("---@meta")
        if path.name in expected and not generated:
            raise ValueError(f"refusing to overwrite non-generated Lua file: {path}")
        if path.name not in expected and generated:
            path.unlink()
    for name, content in expected.items():
        (output_directory / name).write_text(content, encoding="utf-8")


def binder_inventory(repo_root: Path) -> tuple[set[str], set[str], str]:
    script_root = repo_root / "engine/script"
    functions: set[str] = set()
    pattern = re.compile(
        r"\b(?:inline\s+)?void\s+(?:(?:LuaScript::)?(bind[A-Za-z0-9_]+))\s*"
        r"\(\s*(?:(?:IRScript::)?LuaScript\s*&)?",
        re.MULTILINE,
    )
    call_sources = []
    for path in sorted((*script_root.rglob("*.hpp"), *script_root.rglob("*.cpp"))):
        text = path.read_text(encoding="utf-8")
        definitions = []
        for match in pattern.finditer(text):
            delimiter = re.search(r"[;{]", text[match.end() :])
            if delimiter is None or delimiter.group() != "{":
                continue
            functions.add(match.group(1))
            definitions.append(match.span())
        if path.name == "lua_script.cpp":
            for start, end in reversed(definitions):
                text = text[:start] + " " * (end - start) + text[end:]
            call_sources.append(text)
    headers = {
        path.relative_to(repo_root).as_posix()
        for path in (repo_root / "engine/prefabs").rglob("*_lua.hpp")
    }
    return functions, headers, "\n".join(call_sources)


def missing_binders(repo_root: Path, dump_source: Path) -> list[str]:
    source = dump_source.read_text(encoding="utf-8")
    functions, headers, script_calls = binder_inventory(repo_root)
    call_source = CPP_NON_CODE.sub("", f"{source}\n{script_calls}")
    missing = [
        f"binder function not called by dump target: {name}"
        for name in sorted(functions)
        if re.search(rf"\b{re.escape(name)}\s*\(", call_source) is None
    ]
    missing.extend(
        f"binding header not included by dump target: {header}"
        for header in sorted(headers)
        if header not in source and header.removeprefix("engine/prefabs/") not in source
    )
    return missing


def parse_args(argv: list[str]) -> argparse.Namespace:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("dump", type=Path)
    parser.add_argument("--out", required=True, type=Path)
    parser.add_argument("--baseline", type=Path)
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--luarc", type=Path, default=Path(".luarc.json"))
    parser.add_argument("--binder-source", type=Path)
    parser.add_argument("--repo-root", type=Path, default=Path("."))
    return parser.parse_args(argv)


def main(argv: list[str] | None = None) -> int:
    args = parse_args(sys.argv[1:] if argv is None else argv)
    try:
        data = load_dump(args.dump)
        baseline = load_dump(args.baseline) if args.baseline else None
        expected = render_definitions(data, baseline)
        if not args.check:
            write_outputs(expected, args.out)
            return 0
        errors = check_outputs(expected, args.out)
        errors.extend(validate_luarc(args.luarc, args.out))
        if args.binder_source:
            errors.extend(missing_binders(args.repo_root, args.binder_source))
        if errors:
            print("Lua API definitions are stale:", file=sys.stderr)
            for error in errors:
                print(f"  {error}", file=sys.stderr)
            return 1
        print(f"Lua API definitions are current ({len(expected)} files)")
        return 0
    except (OSError, ValueError, json.JSONDecodeError) as error:
        print(f"lua_api_definitions.py: {error}", file=sys.stderr)
        return 2


if __name__ == "__main__":
    raise SystemExit(main())
