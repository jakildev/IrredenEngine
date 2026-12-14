#!/usr/bin/env python3
"""Check FetchContent pins and the dependency pages that document them.

Every `FetchContent_Declare` in a CMake file the tree carries must fetch an
immutable revision: a release tag or a full commit hash on `GIT_TAG` (never a
branch name, and a hash without `GIT_SHALLOW`), or a `URL` archive of a fixed
ref checked by `URL_HASH`. `UPDATE_DISCONNECTED` is rejected outright.

Every pin field is a whole variable reference whose literal value lives in
`cmake/ir_dependency_pins.cmake`. A `GIT_TAG` that names a registered user
override is the sole exception; its checked-in default must resolve through
the manifest or a sibling declaration.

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
MANIFEST = "cmake/ir_dependency_pins.cmake"

# FetchContent declaration name -> its page under PAGES_DIR.
PAGES = {
    "Catch2": "catch2.md",
    "easy_profiler": "easy_profiler.md",
    "enkiTS_src": "enkits.md",
    "fmt": "fmt.md",
    "glfw": "glfw.md",
    "glm": "glm.md",
    "glslang": "glslang.md",
    "googletest": "googletest.md",
    "luajit_src": "luajit.md",
    "miniaudio": "miniaudio.md",
    "rtaudio": "rtaudio.md",
    "rtmidi": "rtmidi.md",
    "sol2": "sol2.md",
    "spdlog": "spdlog.md",
    "spirv_cross": "spirv-cross.md",
    "stbimage": "stb_image.md",
}

# Declaration name -> the one variable its GIT_TAG may name instead of a pin.
USER_OVERRIDES = {
    "enkiTS_src": "IR_ENKITS_GIT_REF",
    "luajit_src": "_luajit_git_tag",
}

# Manifest suffix -> (page, checked-in header, macro prefix). A None page means
# the vendored upstream is recorded but intentionally has no dependency page.
VENDORED = {
    "METAL_CPP": (
        "metal-cpp.md",
        "engine/render/third_party/metal-cpp/Metal/MTLVersion.hpp",
        "METALCPP_VERSION",
    ),
    "GLAD": ("glad.md", None, None),
    "GLCOREARB": (None, None, None),
}

MOVING_REFS = {"master", "main", "develop", "development", "dev", "trunk", "head", "latest"}
FULL_HASH = re.compile(r"[0-9a-f]{40}")
ABBREVIATED_HASH = re.compile(r"[0-9a-f]{7,39}")
COMMIT_PREFIX = re.compile(r"[0-9a-fA-F]{7,40}")
VARIABLE_REF = re.compile(r"\$\{([A-Za-z0-9_]+)\}")
ARCHIVE_REF = re.compile(r"/archive/(?:refs/tags/)?([^/]+?)\.(?:tar\.gz|tgz|tar\.bz2|tar\.xz|zip)$")
DECLARE = re.compile(r"\bFetchContent_Declare\s*\(", re.IGNORECASE)
SET_CALL = re.compile(r"\bset\s*\(", re.IGNORECASE)
PIN_ASSIGNMENT = re.compile(r"\b(?:set|unset)\s*\(", re.IGNORECASE)
MANIFEST_SET = re.compile(r'^\s*set\s*\(\s*([A-Za-z0-9_]+)\s+(?:"([^"]*)"|([^\s()]+))\s*\)\s*$')
VENDORED_VAR = re.compile(r"IR_VENDORED_(.+)_(SOURCE|VERSION)$")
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
PIN_FIELDS = {"GIT_REPOSITORY", "GIT_TAG", "URL", "URL_HASH", "URL_MD5"}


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
    arg_lines: dict[str, list[int]] = field(default_factory=dict)

    @property
    def where(self) -> str:
        return f"{self.path}:{self.line}"

    def value(self, keyword: str) -> str | None:
        values = self.args.get(keyword)
        return values[0] if values else None

    def value_where(self, keyword: str, index: int) -> str:
        return f"{self.path}:{self.arg_lines[keyword][index]}"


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


def call_argument_tokens(text: str, open_paren: int) -> list[tuple[str, int]] | None:
    """Argument values and offsets for the call whose `(` sits at `open_paren`."""
    tokens, current, depth, quoted = [], [], 1, False
    token_start = None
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
            if token_start is None:
                token_start = i
        elif c == "(":
            if token_start is None:
                token_start = i
            depth += 1
            current.append(c)
        elif c == ")":
            depth -= 1
            if depth == 0:
                if current:
                    tokens.append(("".join(current), token_start))
                return tokens
            current.append(c)
        elif c.isspace():
            if current:
                tokens.append(("".join(current), token_start))
                current = []
                token_start = None
        else:
            if token_start is None:
                token_start = i
            current.append(c)
        i += 1
    return None


def call_arguments(text: str, open_paren: int) -> list[str] | None:
    """The arguments of the call whose `(` sits at `open_paren`; None if unbalanced."""
    tokens = call_argument_tokens(text, open_paren)
    return None if tokens is None else [value for value, _ in tokens]


def parse_declarations(text: str, path: str, problems: list[str]) -> list[Declaration]:
    code = strip_comments(text)
    found = []
    for match in DECLARE.finditer(code):
        line = code.count("\n", 0, match.start()) + 1
        tokens = call_argument_tokens(code, match.end() - 1)
        if not tokens:
            problems.append(
                f"{path}:{line}: FetchContent_Declare is unbalanced or names no dependency"
            )
            continue
        decl = Declaration(tokens[0][0], path, line)
        keyword = None
        for token, offset in tokens[1:]:
            if token in KEYWORDS:
                keyword = token
                decl.args.setdefault(keyword, [])
                decl.arg_lines.setdefault(keyword, [])
            elif keyword is not None:
                decl.args[keyword].append(token)
                decl.arg_lines[keyword].append(code.count("\n", 0, offset) + 1)
        found.append(decl)
    return found


def set_values(text: str, variable: str) -> list[str]:
    """Non-cache values assigned to one variable."""
    code = strip_comments(text)
    values = []
    for match in SET_CALL.finditer(code):
        tokens = call_arguments(code, match.end() - 1)
        if not tokens or tokens[0] != variable or len(tokens) < 2:
            continue
        if "CACHE" in tokens or "PARENT_SCOPE" in tokens or not tokens[1]:
            continue
        values.append(tokens[1])
    return values


def parse_manifest(text: str, problems: list[str]) -> tuple[dict[str, str], dict[str, str]]:
    values: dict[str, str] = {}
    locations: dict[str, str] = {}
    for line_no, line in enumerate(text.splitlines(), 1):
        if not line.strip() or line.lstrip().startswith("#"):
            continue
        match = MANIFEST_SET.fullmatch(line)
        if match is None:
            problems.append(f"{MANIFEST}:{line_no}: expected one literal set() or a comment")
            continue
        name = match.group(1)
        value = match.group(2) if match.group(2) is not None else match.group(3)
        if not name.startswith(("IR_PIN_", "IR_VENDORED_")) or "${" in value or not value:
            problems.append(f"{MANIFEST}:{line_no}: {name}: manifest rows must be literal pin data")
            continue
        if name in values:
            problems.append(f"{MANIFEST}:{line_no}: {name}: duplicate manifest row")
            continue
        values[name] = value
        locations[name] = f"{MANIFEST}:{line_no}"
    return values, locations


def check_manifest_reassignments(sources: dict[str, str], problems: list[str]) -> None:
    for path, text in sorted(sources.items()):
        if path == MANIFEST:
            continue
        code = strip_comments(text)
        for match in PIN_ASSIGNMENT.finditer(code):
            tokens = call_arguments(code, match.end() - 1)
            if not tokens or not tokens[0].startswith(("IR_PIN_", "IR_VENDORED_")):
                continue
            line = code.count("\n", 0, match.start()) + 1
            problems.append(
                f"{path}:{line}: {tokens[0]}: manifest variables cannot be reassigned "
                f"outside {MANIFEST}"
            )


def resolve_declaration_fields(
    declarations: list[Declaration],
    manifest: dict[str, str],
    used: set[str],
    problems: list[str],
) -> list[Declaration]:
    resolved = []
    for decl in declarations:
        copy = Declaration(
            decl.name,
            decl.path,
            decl.line,
            {key: list(values) for key, values in decl.args.items()},
            {key: list(lines) for key, lines in decl.arg_lines.items()},
        )
        for keyword in PIN_FIELDS & copy.args.keys():
            for index, value in enumerate(copy.args[keyword]):
                variable = VARIABLE_REF.fullmatch(value)
                registered_override = (
                    variable and USER_OVERRIDES.get(decl.name) == variable.group(1)
                )
                if keyword == "GIT_TAG" and index == 0 and registered_override:
                    continue
                where = decl.value_where(keyword, index)
                if variable is None:
                    problems.append(
                        f"{where}: {decl.name}: {keyword} must be a whole ${{VAR}} "
                        f"set by {MANIFEST}"
                    )
                    continue
                name = variable.group(1)
                if name not in manifest:
                    problems.append(
                        f"{where}: {decl.name}: {keyword} names ${{{name}}}, "
                        f"which {MANIFEST} does not set"
                    )
                    continue
                used.add(name)
                copy.args[keyword][index] = manifest[name]
        resolved.append(copy)
    return resolved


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
    declarations: list[Declaration],
    sources: dict[str, str],
    manifest: dict[str, str],
    used: set[str],
    problems: list[str],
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
                for value in set_values(text, variable)
            ]
            resolved_default = False
            for path, value in defaults:
                default_variable = VARIABLE_REF.fullmatch(value)
                if default_variable:
                    default_name = default_variable.group(1)
                    if default_name not in manifest:
                        continue
                    used.add(default_name)
                    value = manifest[default_name]
                else:
                    problems.append(
                        f"{path} (set {variable}): literal override default must live in {MANIFEST}"
                    )
                resolved_default = True
                pin = git_tag_pin(decl, value, f"{path} (set {variable})", problems)
                if pin is not None:
                    candidates.append(pin)
            if not resolved_default and not candidates:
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


def check_pages(
    root: Path,
    declared: set[str],
    pins: dict[str, Pin],
    manifest: dict[str, str],
    locations: dict[str, str],
    problems: list[str],
) -> None:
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

    vendored_rows: dict[str, dict[str, str]] = {}
    for name, value in manifest.items():
        match = VENDORED_VAR.fullmatch(name)
        if match:
            vendored_rows.setdefault(match.group(1), {})[match.group(2)] = value
    for suffix in sorted(set(vendored_rows) - set(VENDORED)):
        row = f"IR_VENDORED_{suffix}_SOURCE"
        problems.append(f"{locations.get(row, MANIFEST)}: {suffix}: no VENDORED table entry")
    for suffix, (page, header, prefix) in sorted(VENDORED.items()):
        rows = vendored_rows.get(suffix, {})
        for row_kind in ("SOURCE", "VERSION"):
            if row_kind not in rows:
                problems.append(f"{MANIFEST}: VENDORED entry {suffix} has no {row_kind} row")
        if "VERSION" not in rows:
            continue
        vendored = rows["VERSION"]
        if page is not None:
            version = page_version(root, page, problems)
            page_matches = suffix == "GLAD" and version == vendored
            if suffix != "GLAD" and version is not None:
                location = locations[f"IR_VENDORED_{suffix}_VERSION"]
                page_matches = version_names_pin(version, Pin(vendored, False, location))
            if version is not None and not page_matches:
                problems.append(
                    f"{PAGES_DIR}/{page}: Version '{version}' does not match manifest value "
                    f"'{vendored}' (IR_VENDORED_{suffix}_VERSION at "
                    f"{locations['IR_VENDORED_' + suffix + '_VERSION']})"
                )
        if header is None:
            continue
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
        header_version = ".".join(part.group(1) for part in parts)
        if vendored != header_version:
            problems.append(
                f"{locations['IR_VENDORED_' + suffix + '_VERSION']}: value '{vendored}' "
                f"does not match {header_version} ({header})"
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
            ["git", "-C", str(root), "ls-files", "-z"],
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
    if MANIFEST not in sources:
        print(f"lint_dependency_pins: {MANIFEST} is missing or untracked", file=sys.stderr)
        return 2
    manifest, locations = parse_manifest(sources[MANIFEST], problems)
    check_manifest_reassignments(sources, problems)
    declarations = []
    for path, text in sorted(sources.items()):
        declarations.extend(parse_declarations(text, path, problems))
    if not declarations:
        print(
            f"lint_dependency_pins: no FetchContent_Declare in {len(sources)} CMake file(s)",
            file=sys.stderr,
        )
        return 2
    used: set[str] = set()
    resolved = resolve_declaration_fields(declarations, manifest, used, problems)
    pins = resolve_pins(resolved, sources, manifest, used, problems)
    for name in sorted(set(manifest) - used):
        if name.startswith("IR_PIN_"):
            problems.append(f"{locations[name]}: {name}: manifest pin is not read by a declaration")
    check_pages(root, {decl.name for decl in declarations}, pins, manifest, locations, problems)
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
