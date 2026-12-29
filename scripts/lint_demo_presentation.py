#!/usr/bin/env python3
"""Enforce the demo presentation standard and ratchet tool debt."""

from __future__ import annotations

import argparse
import json
import os
import re
import subprocess
import sys
from pathlib import Path

import ratchet_against

REPO = Path(__file__).resolve().parents[1]
BASELINE_NAME = "lint_demo_presentation_baseline.json"
TIERS = {"showcase", "example", "fixture", "tool"}
RULES = {
    "showcase": tuple(f"R{number}" for number in range(2, 11)),
    "example": tuple(f"R{number}" for number in range(2, 12)),
    "fixture": (),
    "tool": ("R2", "R3", "R4", "R5", "R8"),
}
# The fleet launcher check treats a standalone quoted fleet-run as a launch.
HARNESS_NAMES = tuple(
    "render-verify gui-verify light-verify pipeline-verify cull-verify "
    "perf engine-tests fleet-run".split()
)
HARNESS_NAME = re.compile(rf"\b(?:{'|'.join(re.escape(name) for name in HARNESS_NAMES)})\b")
SOURCE_SUFFIXES = (".cpp", ".hpp", ".h", ".lua")
POLLED_KEY = re.compile(r"\b(?:IRInput::)?checkKeyMouseButton\s*\(")
COMMAND = re.compile(r"\bIRCommand::createCommand\s*\(")
CPP_NUMBER = re.compile(r"\b[0-9][\w.]*(?:'[A-Za-z0-9_][\w.]*)*")


class LintError(Exception):
    """The tree, baseline, or reference could not be read."""


def git_files(root: Path) -> list[str]:
    result = subprocess.run(
        ["git", "-C", str(root), "ls-files", "-z"],
        check=False,
        capture_output=True,
        text=True,
    )
    if result.returncode:
        raise LintError(result.stderr.strip() or "git ls-files failed")
    return [path for path in result.stdout.split("\0") if path]


def manifest_paths(paths: set[str]) -> list[str]:
    selected = []
    for path in paths:
        parts = Path(path).parts
        if len(parts) == 4 and parts[:2] == ("creations", "demos") and parts[-1] == "creation.json":
            selected.append(path)
        elif path in {
            "creations/editors/font_maker/creation.json",
            "creations/editors/voxel_editor/creation.json",
            "creations/launcher/creation.json",
        }:
            selected.append(path)
    return sorted(selected)


def current_texts(root: Path) -> dict[str, str]:
    paths = set(git_files(root))
    selected = set(manifest_paths(paths))
    for manifest in selected.copy():
        prefix = str(Path(manifest).parent) + "/"
        selected.update(
            path
            for path in paths
            if path.startswith(prefix)
            and (path.endswith(SOURCE_SUFFIXES)
                 or path.endswith("/config.lua")
                 or path.endswith("/test/references/manifest.json"))
            and "/test/" not in path.replace("/test/references/manifest.json", "")
        )
    texts = {path: (root / path).read_text(errors="replace") for path in selected}
    for path in paths:
        texts.setdefault(path, "")
    return texts


def ref_texts(root: Path, ref: str) -> dict[str, str]:
    files = ratchet_against.ref_files(root, ref)
    selected = set(manifest_paths(set(files)))
    for manifest in selected.copy():
        prefix = str(Path(manifest).parent) + "/"
        selected.update(
            path
            for path in files
            if path.startswith(prefix)
            and (path.endswith(SOURCE_SUFFIXES)
                 or path.endswith("/config.lua")
                 or path.endswith("/test/references/manifest.json"))
            and "/test/" not in path.replace("/test/references/manifest.json", "")
        )
    blobs = ratchet_against.read_blobs(root, (files[path] for path in selected))
    texts = {path: ratchet_against.decode(blobs[files[path]]) for path in selected}
    for path in files:
        texts.setdefault(path, "")
    return texts


def effective(target: dict, manifest: dict, key: str, default):
    return target[key] if key in target else manifest.get(key, default)


def source_entries(manifest_path: str, texts: dict[str, str]) -> list[tuple[str, str]]:
    prefix = str(Path(manifest_path).parent) + "/"
    return sorted(
        (path, text)
        for path, text in texts.items()
        if path.startswith(prefix) and path.endswith(SOURCE_SUFFIXES)
    )


def mask_comments_and_literals(text: str) -> str:
    masked = list(text)
    index = 0
    while index < len(text):
        if text.startswith("//", index):
            end = text.find("\n", index + 2)
            end = len(text) if end < 0 else end
        elif text.startswith("/*", index):
            found = text.find("*/", index + 2)
            end = len(text) if found < 0 else found + 2
        elif text.startswith('R"', index):
            delimiter_end = text.find("(", index + 2)
            if delimiter_end < 0:
                end = len(text)
            else:
                delimiter = text[index + 2 : delimiter_end]
                found = text.find(")" + delimiter + '"', delimiter_end + 1)
                end = len(text) if found < 0 else found + len(delimiter) + 2
        elif number := CPP_NUMBER.match(text, index):
            index = number.end()
            continue
        elif text[index] in ('"', "'"):
            quote = text[index]
            end = index + 1
            while end < len(text):
                if text[end] == "\\":
                    end += 2
                    continue
                end += 1
                if text[end - 1] == quote:
                    break
        else:
            index += 1
            continue
        for position in range(index, end):
            if masked[position] != "\n":
                masked[position] = " "
        index = end
    return "".join(masked)


def mask_lua_comments_and_literals(text: str) -> str:
    masked = list(text)
    index = 0
    while index < len(text):
        end = index
        if text.startswith("--", index):
            long_open = re.match(r"\[(=*)\[", text[index + 2 :])
            if long_open:
                closing = "]" + long_open.group(1) + "]"
                found = text.find(closing, index + 2 + long_open.end())
                end = len(text) if found < 0 else found + len(closing)
            else:
                found = text.find("\n", index + 2)
                end = len(text) if found < 0 else found
        else:
            long_open = re.match(r"\[(=*)\[", text[index:])
            if long_open:
                closing = "]" + long_open.group(1) + "]"
                found = text.find(closing, index + long_open.end())
                end = len(text) if found < 0 else found + len(closing)
            elif text[index] in ('"', "'"):
                quote = text[index]
                end = index + 1
                while end < len(text) and text[end] != "\n":
                    if text[end] == "\\":
                        end += 2
                        continue
                    end += 1
                    if text[end - 1] == quote:
                        break
        if end == index:
            index += 1
            continue
        for position in range(index, min(end, len(text))):
            if masked[position] != "\n":
                masked[position] = " "
        index = end
    return "".join(masked)


def mask_source(path: str, text: str) -> str:
    if path.endswith(".lua"):
        return mask_lua_comments_and_literals(text)
    return mask_comments_and_literals(text)


def call_arguments(text: str, opening: int, *, lua: bool = False) -> list[str] | None:
    pairs = {"(": ")", "[": "]", "{": "}"}
    stack = [")"]
    lua_blocks: list[str] = []
    argument_start = opening + 1
    arguments: list[str] = []
    index = opening + 1
    while index < len(text):
        character = text[index]
        if lua and (character.isalpha() or character == "_"):
            match = re.match(r"[A-Za-z_][A-Za-z0-9_]*", text[index:])
            if match is None:
                index += 1
                continue
            token = match.group(0)
            if token in {"function", "if"}:
                lua_blocks.append("end")
            elif token in {"for", "while"}:
                lua_blocks.append("await-do")
            elif token == "do":
                if lua_blocks and lua_blocks[-1] == "await-do":
                    lua_blocks[-1] = "end"
                else:
                    lua_blocks.append("end")
            elif token == "repeat":
                lua_blocks.append("until")
            elif token in {"end", "until"} and lua_blocks and lua_blocks[-1] == token:
                lua_blocks.pop()
            index += len(token)
            continue
        if character in pairs:
            stack.append(pairs[character])
        elif character in pairs.values():
            if not stack or character != stack[-1]:
                return None
            stack.pop()
            if not stack:
                final = text[argument_start:index].strip()
                if final or arguments:
                    arguments.append(final)
                return arguments
        elif character == "," and len(stack) == 1 and not lua_blocks:
            arguments.append(text[argument_start:index].strip())
            argument_start = index + 1
        index += 1
    return None


def r4_count(sources: list[tuple[str, str]]) -> int:
    unnamed_commands = 0
    polled_keys = 0
    for path, text in sources:
        masked = mask_source(path, text)
        lua = path.endswith(".lua")
        for match in COMMAND.finditer(masked):
            arguments = call_arguments(masked, match.end() - 1, lua=lua)
            if arguments is not None and len(arguments) < 7:
                unnamed_commands += 1
        for match in POLLED_KEY.finditer(masked):
            arguments = call_arguments(masked, match.end() - 1, lua=lua)
            key_expression = arguments[0] if arguments else ""
            if (
                arguments is not None
                and len(arguments) >= 2
                and "PRESSED" in arguments[1]
                and ("kKeyButton" in key_expression
                     or re.search(r"(?:^|[.>])key_?$", key_expression))
            ):
                polled_keys += 1
    return unnamed_commands + polled_keys


def source_count(sources: object, tracked: set[str]) -> int:
    if not isinstance(sources, list) or not 1 <= len(sources) <= 3:
        return 1
    for entry in sources:
        if (
            not isinstance(entry, dict)
            or not isinstance(entry.get("path"), str)
            or entry["path"] not in tracked
            or not isinstance(entry.get("note"), str)
            or not entry["note"]
        ):
            return 1
    return 0


def _has_presentation_suite(text: str) -> bool:
    """Whether a creation wires the presentation suite through its supported API."""
    cpp_suite = ("Presentation::renderSystems(" in text
                 and "Presentation::registerCommands(" in text)
    lua_suite = "IRCommand.registerSuite(IRCommand.Suite.PRESENTATION" in text
    return cpp_suite or (lua_suite and "Presentation::renderSystems(" in text)


_SETTING_CALLS = (
    # Each pattern with the argument count at which the call carries a description.
    (re.compile(r"\b(?:Settings::|IRSettings\.)registerBool\s*\("), 4),
    (re.compile(r"\b(?:Settings::|IRSettings\.)registerEnum\s*\("), 5),
    (re.compile(r"\b(?:Settings::|IRSettings\.)registerFloat\s*\("), 6),
)


def _call_count(
    sources: list[tuple[str, str]],
    pattern: re.Pattern[str],
    minimum_args: int,
    *,
    described: bool = False,
) -> int:
    """Count calls selected by ``pattern`` that lack the requested arguments.

    With ``described``, count the calls that have them instead.
    """
    count = 0
    for path, text in sources:
        masked = mask_source(path, text)
        for match in pattern.finditer(masked):
            arguments = call_arguments(masked, match.end() - 1, lua=path.endswith(".lua"))
            has_them = arguments is not None and len(arguments) >= minimum_args
            count += has_them == described
    return count


def _raw_string_literals(text: str) -> list[str]:
    """Extract ordinary literals after comments have been removed."""
    uncommented = re.sub(r"//[^\n]*|/\*.*?\*/", "", text, flags=re.S)
    return re.findall(r'"((?:\\.|[^"\\])*)"', uncommented)


def _config_text(creation: str, texts: dict[str, str]) -> str:
    return texts.get(f"{creation}/config.lua", "")


def _r10_unmet(creation: str, target: str, texts: dict[str, str], tracked: set[str]) -> int:
    path = f"{creation}/test/references/manifest.json"
    if path not in tracked:
        return 1
    try:
        manifest = json.loads(texts[path])
    except json.JSONDecodeError:
        return 1
    passes: list[tuple[dict, bool]] = []
    if manifest.get("target") == target and "demo_args" not in manifest:
        passes.append((manifest, False))
    for entry in manifest.get("extra_runs", []):
        if (isinstance(entry, dict) and entry.get("target") == target
                and entry.get("demo_args") == []):
            passes.append((entry, True))
    for entry, targeted in passes:
        if "default_view" not in entry.get("shots", []):
            continue
        structural = entry.get("structural", {})
        if isinstance(structural, dict) and structural.get("default_view"):
            return 0
        for backend in manifest.get("sweep_backends", []):
            reference = f"{creation}/test/references/{backend}/"
            if targeted:
                reference += f"{target}/"
            if reference + "default_view.png" in tracked:
                return 0
    return 1


def scan(
    texts: dict[str, str],
) -> tuple[dict[str, dict[str, int]], list[str], dict[str, str], set[str]]:
    tracked = set(texts)
    counts: dict[str, dict[str, int]] = {}
    hard_failures: list[str] = []
    target_creations: dict[str, str] = {}
    tools: set[str] = set()
    for manifest_path in manifest_paths(set(texts)):
        try:
            manifest = json.loads(texts[manifest_path])
        except json.JSONDecodeError as error:
            raise LintError(f"{manifest_path}: {error}") from error
        creation = str(Path(manifest_path).parent)
        source_files = source_entries(manifest_path, texts)
        sources_text = "\n".join(text for _, text in source_files)
        masked_sources = "\n".join(mask_source(path, text) for path, text in source_files)
        static_r4 = r4_count(source_files)
        for target in manifest.get("targets", []):
            name = target.get("name", "<unnamed>")
            tier = effective(target, manifest, "tier", None)
            target_creations[name] = creation
            if tier not in TIERS:
                hard_failures.append(f"{name}: R1 tier is not declared")
                continue
            if tier == "tool":
                tools.add(name)
            description = effective(target, manifest, "description", "")
            declared_sources = effective(target, manifest, "source", [])
            if tier == "fixture":
                if not (
                    isinstance(description, str)
                    and 80 <= len(description) <= 400
                    and HARNESS_NAME.search(description)
                ):
                    hard_failures.append(
                        f"{name}: R12 description must be 80-400 characters and name its harness"
                    )
                counts[name] = {}
                continue
            row: dict[str, int] = {}
            for rule in RULES[tier]:
                if rule == "R2":
                    valid_length = isinstance(description, str) and 80 <= len(description) <= 400
                    row[rule] = int(not valid_length)
                elif rule == "R4":
                    row[rule] = static_r4
                elif rule == "R9":
                    row[rule] = source_count(declared_sources, tracked)
                elif rule == "R11":
                    missing = source_count(declared_sources, tracked)
                    first = declared_sources[0]["path"] if not missing else ""
                    row[rule] = int(missing or not first.startswith(creation + "/"))
                elif rule == "R3":
                    banned = ("HelpOverlay::systems(", "PerfHud::systems(",
                              "System<HELP_OVERLAY>::create(",
                              "System<PERF_HUD>::create(",
                              "HelpOverlay::registerToggleCommand(",
                              "PerfHud::registerToggleCommand(")
                    row[rule] = int(not _has_presentation_suite(masked_sources)
                                    or any(token in masked_sources for token in banned))
                elif rule == "R5":
                    row[rule] = int(not any(token in masked_sources for token in (
                        "HoverHelp::set(", "HoverHelp::setSceneDefault(",
                        "IRGui.setHelp(", "IRGui.setSceneHelp("))
                        and not any(_call_count(source_files, pattern, minimum, described=True)
                                    for pattern, minimum in _SETTING_CALLS))
                elif rule == "R6":
                    row[rule] = int(not _has_presentation_suite(masked_sources)
                                    or "EscapeKey::CLOSE" in masked_sources
                                    or "EscapeKey::UNBOUND" in masked_sources
                                    or any(_call_count(source_files, pattern, minimum) > 0
                                           for pattern, minimum in _SETTING_CALLS))
                elif rule == "R7":
                    config = _config_text(creation, texts)
                    row[rule] = int(bool(re.search(
                        r"\b(?:start_recording_on_first_key_press|start_updates_on_first_key_press)\s*=\s*true\b",
                        config)))
                elif rule == "R8":
                    config = _config_text(creation, texts)
                    has_font = bool(re.search(r'\bgui_font\s*=\s*["\']builtin["\']', config))
                    has_size = bool(re.search(r"\bgui_font_size\s*=\s*12\b", config))
                    shorthand = re.compile(r"(?:T-\d+|PHASE\s+\d+|\bP\d+\b)")
                    row[rule] = int(not (has_font and has_size and "SCREEN_TEXT" in masked_sources)
                                    or any(shorthand.search(value)
                                           for value in _raw_string_literals(sources_text)))
                elif rule == "R10":
                    row[rule] = _r10_unmet(creation, name, texts, tracked)
            counts[name] = {rule: value for rule, value in row.items() if value > 0}
    return counts, hard_failures, target_creations, tools


def parse_baseline(text: str) -> dict[str, dict[str, int]]:
    try:
        data = json.loads(text)
    except json.JSONDecodeError as error:
        raise LintError(f"invalid baseline: {error}") from error
    if not isinstance(data, dict):
        raise LintError("baseline must be an object")
    for target, row in data.items():
        if not isinstance(target, str) or not isinstance(row, dict):
            raise LintError("baseline entries must map target names to objects")
        for rule, count in row.items():
            if not re.fullmatch(r"R(?:[2-9]|1[01])", rule) or type(count) is not int or count <= 0:
                raise LintError(f"invalid baseline entry {target}/{rule}")
    return data


def load_baseline(root: Path) -> tuple[dict[str, dict[str, int]], bool]:
    path = root / "scripts" / BASELINE_NAME
    if not path.exists():
        return {}, False
    return parse_baseline(path.read_text()), True


def failures(counts: dict[str, dict[str, int]], baseline: dict[str, dict[str, int]]) -> list[str]:
    result = []
    for target, row in sorted(counts.items()):
        for rule, count in sorted(row.items()):
            budget = baseline.get(target, {}).get(rule, 0)
            if count > budget:
                result.append(f"{target}: {rule}={count}, budget={budget}")
    return result


def report_flat(
    counts: dict[str, dict[str, int]], hard: list[str], baseline: dict[str, dict[str, int]],
    *, strict_failed: bool,
) -> int:
    for line in hard:
        print(line)
    exceeded = failures(counts, baseline)
    for line in exceeded:
        print(line)
    if strict_failed or hard or exceeded:
        return 1
    print(f"demo presentation: {len(counts)} target(s) meet presentation checks")
    return 0


def report_against(
    root: Path,
    ref: str,
    counts: dict[str, dict[str, int]],
    hard: list[str],
    baseline: dict[str, dict[str, int]],
    *,
    strict_failed: bool,
) -> int:
    base_counts, base_hard, _, base_tools = scan(ref_texts(root, ref))
    baseline_text = ratchet_against.ref_text(root, ref, f"scripts/{BASELINE_NAME}")
    base_rows = parse_baseline(baseline_text) if baseline_text is not None else {}
    base = {target: row for target, row in base_rows.items() if target in base_tools}
    raised: list[str] = []
    if baseline_text is not None:
        for target, row in sorted(baseline.items()):
            for rule, count in sorted(row.items()):
                before = base.get(target, {}).get(rule, 0)
                if count > before:
                    raised.append(f"baseline raises {target}/{rule}: {before} -> {count}")
    tight = (
        os.environ.get("RATCHET_TIGHT_BASE") == "1"
        and os.environ.get("RATCHET_ALLOW_BASELINE_RAISE") != "1"
    )
    introduced: list[str] = []
    inherited: list[str] = []
    for target, row in sorted(counts.items()):
        for rule, count in sorted(row.items()):
            head_budget = baseline.get(target, {}).get(rule, 0)
            before = None
            if target in base_tools:
                before = (
                    base_counts[target].get(rule, 0),
                    base.get(target, {}).get(rule, 0),
                )
            effective = ratchet_against.effective_budget(head_budget, before)
            excess = count - effective
            if excess <= 0:
                continue
            prior = max(before[0] - before[1], 0) if before else 0
            line = f"{target}: {rule}={count}, budget={head_budget}"
            (introduced if excess > prior else inherited).append(line)
    base_hard_set = set(base_hard)
    for line in hard:
        (inherited if line in base_hard_set else introduced).append(line)
    if raised:
        print("baseline raises:")
        for line in raised:
            print(line)
    if introduced or inherited:
        print("introduced:")
        for line in introduced:
            print(line)
        print("inherited:")
        for line in inherited:
            print(line)
    elif not strict_failed:
        print(f"demo presentation: {len(counts)} target(s) meet presentation checks")
    return 1 if strict_failed or introduced or (tight and raised) else 0


def update_baseline(
    root: Path,
    counts: dict[str, dict[str, int]],
    baseline: dict[str, dict[str, int]],
    existed: bool,
    hard: list[str],
) -> int:
    for line in hard:
        print(line, file=sys.stderr)
    raised = failures(counts, baseline) if existed else []
    if raised:
        print("refused to raise the demo presentation baseline:", file=sys.stderr)
        for line in raised:
            print(f"  {line}", file=sys.stderr)
    if hard or raised:
        return 1
    lowered = {target: row for target, row in sorted(counts.items()) if row}
    (root / "scripts" / BASELINE_NAME).write_text(json.dumps(lowered, indent=2) + "\n")
    print(f"baseline updated: {len(lowered)} target(s) retain presentation debt")
    return 0


def list_targets(
    counts: dict[str, dict[str, int]],
    hard: list[str],
    creations: dict[str, str],
    target: str | None,
    creation: str | None,
) -> int:
    hard_targets = {line.split(":", maxsplit=1)[0] for line in hard}
    names = sorted(counts)
    if target:
        names = [name for name in names if name == target]
    if creation:
        normalized = creation.rstrip("/")
        names = [name for name in names if creations[name] == normalized]
    if not names:
        print("no matching presentation targets", file=sys.stderr)
        return 2
    for name in names:
        row = counts[name]
        details = " ".join(f"{rule}={count}" for rule, count in sorted(row.items()))
        if name in hard_targets:
            details = "hard-failure" + (f" {details}" if details else "")
        print(f"{name}: {details or 'met'}")
    return 0


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--root", type=Path, default=REPO)
    parser.add_argument("--against", metavar="REF")
    parser.add_argument("--update-baseline", action="store_true")
    parser.add_argument("--list", action="store_true")
    group = parser.add_mutually_exclusive_group()
    group.add_argument("--target")
    group.add_argument("--creation")
    args = parser.parse_args(argv)
    if args.against and args.update_baseline:
        parser.error("--against does not combine with --update-baseline")
    if (args.target or args.creation) and not args.list:
        parser.error("--target and --creation require --list")
    root = args.root.resolve()
    try:
        texts = current_texts(root)
        counts, hard, creations, tools = scan(texts)
        baseline, existed = load_baseline(root)
        for target in sorted(baseline.keys() - tools):
            print(f"note: ignoring non-tool baseline row for {target}", file=sys.stderr)
        if args.list:
            return list_targets(counts, hard, creations, args.target, args.creation)
        strict = failures({name: row for name, row in counts.items() if name not in tools}, {})
        baseline = {target: row for target, row in baseline.items() if target in tools}
        if args.update_baseline:
            return update_baseline(
                root, {name: counts[name] for name in tools}, baseline, existed, strict + hard,
            )
        for line in strict:
            print(line, file=sys.stderr)
        budgeted = {name: row if name in tools else {} for name, row in counts.items()}
        # An over-budget tool can carry inherited debt; a showcase or example cannot.
        if args.against:
            return report_against(
                root, args.against, budgeted, hard, baseline, strict_failed=bool(strict),
            )
        return report_flat(budgeted, hard, baseline, strict_failed=bool(strict))
    except (LintError, OSError, ratchet_against.RefError) as error:
        print(f"cannot lint demo presentation: {error}", file=sys.stderr)
        return 2


if __name__ == "__main__":
    raise SystemExit(main())
