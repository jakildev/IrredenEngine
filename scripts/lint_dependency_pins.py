#!/usr/bin/env python3
"""Check FetchContent pins and the dependency pages that document them.

Every `FetchContent_Declare` in a CMake file the tree carries must fetch an
immutable revision: a release tag or a full commit hash on `GIT_TAG` (never a
branch name, and a hash without `GIT_SHALLOW`), or a `URL` archive of a fixed
ref checked by `URL_HASH`. `UPDATE_DISCONNECTED` is rejected outright.

A `GIT_TAG` that names a variable is legal only for a declaration in
`USER_OVERRIDES`. Its checked-in default must still resolve to one immutable
pin: a literal `set()` of that variable, or a sibling declaration of the same
dependency with a literal pin.

Each dependency maps through `PAGES` to one page under docs/text/dependencies/
whose `**Version:**` line names that pin. `VENDORED` does the same for a
checked-in library with a version header. Every page except the template has
exactly one link from README.md.

Exit status: 0 clean, 1 findings, 2 the tree could not be read.
"""

import argparse
import re
import subprocess
import sys
from dataclasses import dataclass, field
from pathlib import Path

PAGES_DIR = "docs/text/dependencies"
TEMPLATE_PAGE = "template.md"
README = "README.md"

# FetchContent declaration name -> its page under PAGES_DIR.
PAGES = {
    "Catch2": "catch2.md",
    "easy_profiler": "easy_profiler.md",
    "enkiTS_src": "enkits.md",
    "fmt": "fmt.md",
    "glfw": "glfw.md",
    "glm": "glm.md",
    "googletest": "googletest.md",
    "luajit_src": "luajit.md",
    "miniaudio": "miniaudio.md",
    "rtaudio": "rtaudio.md",
    "rtmidi": "rtmidi.md",
    "sol2": "sol2.md",
    "spdlog": "spdlog.md",
    "stbimage": "stb_image.md",
}

# Declaration name -> the one variable its GIT_TAG may name instead of a pin.
USER_OVERRIDES = {
    "enkiTS_src": "IR_ENKITS_GIT_REF",
    "luajit_src": "_luajit_git_tag",
}

# Page -> (checked-in header, macro prefix of its _MAJOR/_MINOR/_PATCH defines).
VENDORED = {
    "metal-cpp.md": (
        "engine/render/third_party/metal-cpp/Metal/MTLVersion.hpp",
        "METALCPP_VERSION",
    ),
}

MOVING_REFS = {"master", "main", "develop", "development", "dev", "trunk", "head", "latest"}
FULL_HASH = re.compile(r"[0-9a-f]{40}")
ABBREVIATED_HASH = re.compile(r"[0-9a-f]{7,39}")
COMMIT_PREFIX = re.compile(r"[0-9a-fA-F]{7,40}")
VARIABLE_REF = re.compile(r"\$\{([A-Za-z0-9_]+)\}")
ARCHIVE_REF = re.compile(r"/archive/(?:refs/tags/)?([^/]+?)\.(?:tar\.gz|tgz|tar\.bz2|tar\.xz|zip)$")
DECLARE = re.compile(r"\bFetchContent_Declare\s*\(", re.IGNORECASE)
SET_CALL = re.compile(r"\bset\s*\(", re.IGNORECASE)
VERSION_LINE = re.compile(r"\*\*Version:\*\*(.*)$", re.MULTILINE)
README_LINK = re.compile(r"\]\(/?" + re.escape(PAGES_DIR) + r"/([^)#\s]+)\)")
VERSION_TOKEN = re.compile(r"[A-Za-z0-9][A-Za-z0-9._+-]*")
KEYWORDS = {
    "GIT_REPOSITORY",
    "GIT_TAG",
    "GIT_SHALLOW",
    "URL",
    "URL_HASH",
    "URL_MD5",
    "UPDATE_DISCONNECTED",
    "SOURCE_DIR",
    "DOWNLOAD_EXTRACT_TIMESTAMP",
    "EXCLUDE_FROM_ALL",
    "SYSTEM",
    "OVERRIDE_FIND_PACKAGE",
    "FIND_PACKAGE_ARGS",
    "PATCH_COMMAND",
    "GIT_PROGRESS",
    "GIT_SUBMODULES",
}


@dataclass
class Pin:
    value: str
    is_commit: bool
    where: str


@dataclass
class Declaration:
    name: str
    path: str
    line: int
    args: dict[str, list[str]] = field(default_factory=dict)

    @property
    def where(self) -> str:
        return f"{self.path}:{self.line}"

    def value(self, keyword: str) -> str | None:
        values = self.args.get(keyword)
        return values[0] if values else None


def strip_comments(text: str) -> str:
    """Blank CMake line comments, keeping offsets and quoted strings intact."""
    out, quoted, in_comment = [], False, False
    i = 0
    while i < len(text):
        c = text[i]
        if in_comment:
            if c == "\n":
                in_comment = False
                out.append(c)
            else:
                out.append(" ")
        elif quoted:
            out.append(c)
            if c == "\\" and i + 1 < len(text):
                out.append(text[i + 1])
                i += 1
            elif c == '"':
                quoted = False
        elif c == '"':
            quoted = True
            out.append(c)
        elif c == "#":
            in_comment = True
            out.append(" ")
        else:
            out.append(c)
        i += 1
    return "".join(out)


def call_arguments(text: str, open_paren: int) -> list[str] | None:
    """The arguments of the call whose `(` sits at `open_paren`; None if unbalanced."""
    tokens, current, depth, quoted = [], [], 1, False
    i = open_paren + 1
    while i < len(text):
        c = text[i]
        if quoted:
            if c == "\\" and i + 1 < len(text):
                current.append(text[i + 1])
                i += 2
                continue
            if c == '"':
                quoted = False
            else:
                current.append(c)
        elif c == '"':
            quoted = True
        elif c == "(":
            depth += 1
            current.append(c)
        elif c == ")":
            depth -= 1
            if depth == 0:
                if current:
                    tokens.append("".join(current))
                return tokens
            current.append(c)
        elif c.isspace():
            if current:
                tokens.append("".join(current))
                current = []
        else:
            current.append(c)
        i += 1
    return None


def parse_declarations(text: str, path: str, problems: list[str]) -> list[Declaration]:
    code = strip_comments(text)
    found = []
    for match in DECLARE.finditer(code):
        line = code.count("\n", 0, match.start()) + 1
        tokens = call_arguments(code, match.end() - 1)
        if not tokens:
            problems.append(
                f"{path}:{line}: FetchContent_Declare is unbalanced or names no dependency"
            )
            continue
        decl = Declaration(tokens[0], path, line)
        keyword = None
        for token in tokens[1:]:
            if token in KEYWORDS:
                keyword = token
                decl.args.setdefault(keyword, [])
            elif keyword is not None:
                decl.args[keyword].append(token)
        found.append(decl)
    return found


def literal_sets(text: str, variable: str) -> list[str]:
    """Values of `set(<variable> <literal>)` calls that are neither empty, cached nor derived."""
    code = strip_comments(text)
    values = []
    for match in SET_CALL.finditer(code):
        tokens = call_arguments(code, match.end() - 1)
        if not tokens or tokens[0] != variable or len(tokens) < 2:
            continue
        if "CACHE" in tokens or "PARENT_SCOPE" in tokens or "${" in tokens[1] or not tokens[1]:
            continue
        values.append(tokens[1])
    return values


def is_moving(ref: str) -> bool:
    lowered = ref.lower()
    return lowered in MOVING_REFS or lowered.startswith(("origin/", "refs/heads/"))


def literal_pin(decl: Declaration, problems: list[str]) -> Pin | None:
    """The pin a declaration with no variable GIT_TAG fetches, reporting every policy breach."""
    if "UPDATE_DISCONNECTED" in decl.args:
        problems.append(f"{decl.where}: {decl.name}: UPDATE_DISCONNECTED is not allowed")
    if "GIT_REPOSITORY" in decl.args:
        tag = decl.value("GIT_TAG")
        if tag is None:
            problems.append(
                f"{decl.where}: {decl.name}: no GIT_TAG, so it fetches the remote's default branch"
            )
            return None
        return git_tag_pin(decl, tag, decl.where, problems)
    if "URL" in decl.args:
        url = decl.value("URL") or ""
        if not decl.value("URL_HASH"):
            problems.append(f"{decl.where}: {decl.name}: URL archive has no URL_HASH")
        ref = ARCHIVE_REF.search(url)
        if ref is None:
            problems.append(f"{decl.where}: {decl.name}: cannot read a pinned ref from URL {url}")
            return None
        if is_moving(ref.group(1)):
            problems.append(
                f"{decl.where}: {decl.name}: URL archive of moving ref '{ref.group(1)}'"
            )
            return None
        return Pin(ref.group(1), bool(FULL_HASH.fullmatch(ref.group(1))), decl.where)
    problems.append(f"{decl.where}: {decl.name}: neither GIT_REPOSITORY nor URL")
    return None


def git_tag_pin(decl: Declaration, tag: str, where: str, problems: list[str]) -> Pin | None:
    if is_moving(tag):
        problems.append(f"{where}: {decl.name}: GIT_TAG '{tag}' is a branch, not an immutable pin")
        return None
    if ABBREVIATED_HASH.fullmatch(tag):
        problems.append(
            f"{where}: {decl.name}: GIT_TAG '{tag}' is an abbreviated hash; pin the full commit"
        )
        return None
    is_commit = bool(FULL_HASH.fullmatch(tag))
    if is_commit and (decl.value("GIT_SHALLOW") or "").upper() in {"TRUE", "ON", "YES", "1"}:
        problems.append(f"{where}: {decl.name}: a commit hash cannot be fetched with GIT_SHALLOW")
    return Pin(tag, is_commit, where)


def resolve_pins(
    declarations: list[Declaration], sources: dict[str, str], problems: list[str]
) -> dict[str, Pin]:
    """One effective default pin per dependency name."""
    by_name: dict[str, list[Declaration]] = {}
    for decl in declarations:
        by_name.setdefault(decl.name, []).append(decl)

    pins = {}
    for name, decls in sorted(by_name.items()):
        candidates, overrides = [], []
        for decl in decls:
            tag = decl.value("GIT_TAG")
            variable = VARIABLE_REF.fullmatch(tag) if tag else None
            if variable is None:
                if tag is not None and "${" in tag:
                    problems.append(
                        f"{decl.where}: {name}: GIT_TAG '{tag}' mixes a variable into the pin"
                    )
                    continue
                pin = literal_pin(decl, problems)
                if pin is not None:
                    candidates.append(pin)
                continue
            if "UPDATE_DISCONNECTED" in decl.args:
                problems.append(f"{decl.where}: {name}: UPDATE_DISCONNECTED is not allowed")
            if USER_OVERRIDES.get(name) != variable.group(1):
                problems.append(
                    f"{decl.where}: {name}: GIT_TAG names ${{{variable.group(1)}}}, which is not "
                    f"its registered user override; pin a tag or full commit"
                )
                continue
            overrides.append((decl, variable.group(1)))

        for decl, variable in overrides:
            defaults = [
                (path, value)
                for path, text in sources.items()
                for value in literal_sets(text, variable)
            ]
            for path, value in defaults:
                pin = git_tag_pin(decl, value, f"{path} (set {variable})", problems)
                if pin is not None:
                    candidates.append(pin)
            if not defaults and not candidates:
                problems.append(
                    f"{decl.where}: {name}: override ${{{variable}}} has no checked-in default pin "
                    f"(no literal set() and no sibling declaration)"
                )

        distinct = {pin.value for pin in candidates}
        if len(distinct) > 1:
            listed = ", ".join(f"{pin.value} at {pin.where}" for pin in candidates)
            problems.append(
                f"{decls[0].where}: {name}: declarations disagree on the pin ({listed})"
            )
        elif candidates:
            pins[name] = candidates[0]
    return pins


def normalize_tag(value: str) -> str:
    return value[1:] if value[:1] in {"v", "V"} and value[1:2].isdigit() else value


def version_names_pin(version: str, pin: Pin) -> bool:
    tokens = VERSION_TOKEN.findall(version)
    if pin.is_commit:
        return any(COMMIT_PREFIX.fullmatch(t) and pin.value.startswith(t.lower()) for t in tokens)
    return bool(tokens) and normalize_tag(tokens[0]) == normalize_tag(pin.value)


def page_version(root: Path, page: str, problems: list[str]) -> str | None:
    path = root / PAGES_DIR / page
    if not path.is_file():
        problems.append(f"{PAGES_DIR}/{page}: page is missing")
        return None
    versions = VERSION_LINE.findall(path.read_text(encoding="utf-8"))
    if len(versions) != 1:
        problems.append(
            f"{PAGES_DIR}/{page}: expected one **Version:** line, found {len(versions)}"
        )
        return None
    return versions[0].strip()


def check_pages(root: Path, declared: set[str], pins: dict[str, Pin], problems: list[str]) -> None:
    for name, pin in sorted(pins.items()):
        page = PAGES.get(name)
        if page is None:
            problems.append(
                f"{pin.where}: {name}: no page mapping; add it to PAGES and write its page"
            )
            continue
        version = page_version(root, page, problems)
        if version is not None and not version_names_pin(version, pin):
            problems.append(
                f"{PAGES_DIR}/{page}: Version '{version}' does not name {name}'s pin "
                f"{pin.value} ({pin.where})"
            )
    for name in sorted(set(PAGES) - declared):
        problems.append(f"PAGES maps '{name}', which no FetchContent_Declare fetches")
    seen: dict[str, str] = {}
    for name, page in sorted(PAGES.items()):
        if page in seen:
            problems.append(f"PAGES maps both '{seen[page]}' and '{name}' to {page}")
        seen[page] = name

    for page, (header, prefix) in sorted(VENDORED.items()):
        header_path = root / header
        if not header_path.is_file():
            problems.append(f"{header}: vendored version header is missing")
            continue
        text = header_path.read_text(encoding="utf-8")
        parts = [
            re.search(rf"#define\s+{prefix}_{part}\s+(\d+)", text)
            for part in ("MAJOR", "MINOR", "PATCH")
        ]
        if not all(parts):
            problems.append(f"{header}: no {prefix}_MAJOR/_MINOR/_PATCH defines")
            continue
        vendored = ".".join(part.group(1) for part in parts)
        version = page_version(root, page, problems)
        if version is not None and not version_names_pin(version, Pin(vendored, False, header)):
            problems.append(
                f"{PAGES_DIR}/{page}: Version '{version}' does not name {vendored} ({header})"
            )


def check_readme(root: Path, problems: list[str]) -> int:
    links: dict[str, int] = {}
    for target in README_LINK.findall((root / README).read_text(encoding="utf-8")):
        links[target] = links.get(target, 0) + 1
    pages = sorted(p.name for p in (root / PAGES_DIR).glob("*.md") if p.name != TEMPLATE_PAGE)
    for page in pages:
        if links.get(page, 0) != 1:
            problems.append(
                f"{README}: expected one link to {PAGES_DIR}/{page}, found {links.get(page, 0)}"
            )
    for target in sorted(set(links) - set(pages)):
        problems.append(f"{README}: links {PAGES_DIR}/{target}, which is not a dependency page")
    return len(pages)


def cmake_sources(root: Path) -> dict[str, str] | None:
    try:
        listed = subprocess.run(
            ["git", "-C", str(root), "ls-files", "-z", "-co", "--exclude-standard"],
            capture_output=True,
            check=True,
            text=True,
        ).stdout
    except (OSError, subprocess.CalledProcessError):
        return None
    sources = {}
    for rel in listed.split("\0"):
        name = rel.rsplit("/", 1)[-1]
        if name == "CMakeLists.txt" or name.endswith(".cmake"):
            path = root / rel
            if path.is_file():
                sources[rel] = path.read_text(encoding="utf-8", errors="replace")
    return sources


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument(
        "--root",
        type=Path,
        default=Path(__file__).resolve().parent.parent,
        help="repository root (default: this script's repository)",
    )
    args = parser.parse_args(argv)
    root = args.root.resolve()

    sources = cmake_sources(root)
    if not sources:
        print(
            f"lint_dependency_pins: no tracked CMake files under {root} (not a git checkout?)",
            file=sys.stderr,
        )
        return 2
    if not (root / README).is_file() or not (root / PAGES_DIR).is_dir():
        print(
            f"lint_dependency_pins: {README} or {PAGES_DIR}/ is missing under {root}",
            file=sys.stderr,
        )
        return 2

    problems: list[str] = []
    declarations = []
    for path, text in sorted(sources.items()):
        declarations.extend(parse_declarations(text, path, problems))
    if not declarations:
        print(
            f"lint_dependency_pins: no FetchContent_Declare in {len(sources)} CMake file(s)",
            file=sys.stderr,
        )
        return 2
    pins = resolve_pins(declarations, sources, problems)
    check_pages(root, {decl.name for decl in declarations}, pins, problems)
    page_count = check_readme(root, problems)

    for problem in problems:
        print(problem, file=sys.stderr)
    files = len({decl.path for decl in declarations})
    print(
        f"lint_dependency_pins: {len(declarations)} declaration(s) of {len(pins)} "
        f"pinned dependency(ies) "
        f"in {files} file(s), {page_count} page(s): {'FAIL' if problems else 'OK'}"
    )
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
