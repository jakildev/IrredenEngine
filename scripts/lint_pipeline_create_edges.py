#!/usr/bin/env python3
"""Re-derive the lit suite's create-order edges from the stage headers.

`kCreateEdges` in `pipeline_suite_registry.hpp` lists every pair of
`kWorldRender` rows where the consumer's `System<N>::create()` looks up a named
resource that the provider's `create()` makes. `getNamedResource` asserts on a
miss in a debug build and is undefined in release, so the table's
`static_assert` (every provider runs ahead of its consumer) is only as good as
the table. This lint reads each row's `create()` body as text:

- a provider makes `createNamedResource<T>("Name", ...)`;
- a consumer reads `getNamedResource<T>("Name")` (`getNamedResourceOrNull` is
  a supported absence, not an edge).

Every derived pair must be in `kCreateEdges`, and every table pair must still
be derived. A resource no row's `create()` makes (the render manager's, or one
a stage creates lazily) is not an edge.

Usage:
  lint_pipeline_create_edges.py [--root DIR]

Exit codes:
  0 - the table and the headers agree
  1 - they disagree; each edge is named with its resources
  2 - the registry, a table, or a row's `System<N>` header was not found
"""

from __future__ import annotations

import argparse
import re
import sys
from pathlib import Path

REPO = Path(__file__).resolve().parent.parent
REGISTRY = Path("engine/prefabs/irreden/render/pipeline_suite_registry.hpp")
HEADER_ROOT = Path("engine/prefabs")

ROW = re.compile(r"\{\s*IRSystem::(\w+)\s*,\s*(?:true|false)\s*\}")
EDGE = re.compile(r"\{\s*IRSystem::(\w+)\s*,\s*IRSystem::(\w+)\s*\}")
CREATE = re.compile(r"\bcreateNamedResource\s*<[^<>]*>\s*\(\s*\"([^\"]+)\"")
LOOKUP = re.compile(r"\bgetNamedResource\s*<[^<>]*>\s*\(\s*\"([^\"]+)\"")
CREATE_FN = re.compile(r"\bstatic\s+(?:IRSystem::)?SystemId\s+create\s*\(")


class LintError(Exception):
    """A structural problem: the lint cannot read what it checks."""


def strip_comments(text: str) -> str:
    """Blank out `//` and `/* */` comments, keeping string literals and offsets."""
    out = []
    i = 0
    n = len(text)
    while i < n:
        c = text[i]
        if c in "\"'":
            j = i + 1
            while j < n and text[j] != c:
                j += 2 if text[j] == "\\" else 1
            out.append(text[i:j + 1])
            i = j + 1
        elif text.startswith("//", i):
            j = text.find("\n", i)
            j = n if j < 0 else j
            out.append(" " * (j - i))
            i = j
        elif text.startswith("/*", i):
            j = text.find("*/", i + 2)
            j = n if j < 0 else j + 2
            out.append(re.sub(r"[^\n]", " ", text[i:j]))
            i = j
        else:
            out.append(c)
            i += 1
    return "".join(out)


def matching(text: str, start: int, opening: str, closing: str) -> int:
    """Index just past the bracket that closes the one at `start`."""
    depth = 0
    i = start
    while i < len(text):
        c = text[i]
        if c in "\"'":
            j = i + 1
            while j < len(text) and text[j] != c:
                j += 2 if text[j] == "\\" else 1
            i = j + 1
            continue
        if c == opening:
            depth += 1
        elif c == closing:
            depth -= 1
            if depth == 0:
                return i + 1
        i += 1
    raise LintError(f"unbalanced {opening}{closing} from offset {start}")


def table_body(text: str, name: str) -> str:
    match = re.search(rf"\b{name}\s*\[\s*\]\s*=\s*\{{", text)
    if not match:
        raise LintError(f"{REGISTRY} has no `{name}[] = {{...}}` table")
    end = matching(text, match.end() - 1, "{", "}")
    return text[match.end():end - 1]


def read_registry(root: Path) -> tuple[list[str], set[tuple[str, str]]]:
    path = root / REGISTRY
    if not path.is_file():
        raise LintError(f"registry not found: {path}")
    text = strip_comments(path.read_text())
    rows = ROW.findall(table_body(text, "kWorldRender"))
    edges = set(EDGE.findall(table_body(text, "kCreateEdges")))
    if not rows:
        raise LintError(f"{REGISTRY}: kWorldRender has no rows")
    return rows, edges


def create_bodies(root: Path, rows: list[str]) -> dict[str, tuple[Path, str]]:
    """Each row's `System<N>::create()` body, comment-stripped."""
    wanted = set(rows)
    found: dict[str, tuple[Path, str]] = {}
    spec = re.compile(r"\bstruct\s+(?:IRSystem::)?System\s*<\s*(?:IRSystem::)?(\w+)\s*>\s*\{")
    for header in sorted((root / HEADER_ROOT).rglob("*.hpp")):
        raw = header.read_text(errors="replace")
        if "struct" not in raw or "System" not in raw:
            continue
        text = strip_comments(raw)
        for match in spec.finditer(text):
            name = match.group(1)
            if name not in wanted:
                continue
            struct_end = matching(text, match.end() - 1, "{", "}")
            fn = CREATE_FN.search(text, match.end(), struct_end)
            if not fn:
                raise LintError(f"{header.relative_to(root)}: System<{name}> has no create()")
            params_end = matching(text, fn.end() - 1, "(", ")")
            body_start = text.index("{", params_end)
            body_end = matching(text, body_start, "{", "}")
            found[name] = (header.relative_to(root), text[body_start:body_end])
    missing = [row for row in rows if row not in found]
    if missing:
        raise LintError(
            "no System<N> header under " + str(HEADER_ROOT) + " for: " + ", ".join(missing)
        )
    return found


def derive_edges(bodies: dict[str, tuple[Path, str]]) -> dict[tuple[str, str], set[str]]:
    owners: dict[str, set[str]] = {}
    for name, (_, body) in bodies.items():
        for resource in CREATE.findall(body):
            owners.setdefault(resource, set()).add(name)
    edges: dict[tuple[str, str], set[str]] = {}
    for consumer, (_, body) in bodies.items():
        for resource in LOOKUP.findall(body):
            for provider in owners.get(resource, ()):
                if provider != consumer:
                    edges.setdefault((provider, consumer), set()).add(resource)
    return edges


def check(root: Path) -> list[str]:
    rows, table = read_registry(root)
    bodies = create_bodies(root, rows)
    derived = derive_edges(bodies)
    problems = []
    for provider, consumer in sorted(set(derived) - table):
        resources = ", ".join(sorted(derived[(provider, consumer)]))
        problems.append(
            f"{bodies[consumer][0]}: {consumer}'s create() looks up {resources}, which "
            f"{provider}'s create() makes; kCreateEdges has no {{{provider}, {consumer}}} edge"
        )
    for provider, consumer in sorted(table - set(derived)):
        problems.append(
            f"{REGISTRY}: kCreateEdges lists {{{provider}, {consumer}}}, but {consumer}'s "
            f"create() looks up no named resource {provider}'s create() makes"
        )
    return problems


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--root", type=Path, default=REPO, help="repository root")
    args = parser.parse_args(argv)
    try:
        problems = check(args.root)
    except LintError as error:
        print(f"lint_pipeline_create_edges: {error}", file=sys.stderr)
        return 2
    for problem in problems:
        print(problem)
    if problems:
        print(f"lint_pipeline_create_edges: {len(problems)} disagreement(s)", file=sys.stderr)
        return 1
    rows, table = read_registry(args.root)
    print(f"lint_pipeline_create_edges: {len(table)} edges over {len(rows)} rows agree")
    return 0


if __name__ == "__main__":
    sys.exit(main())
