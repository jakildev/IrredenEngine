#!/usr/bin/env python3
"""Ratchet first-party include layering and unreachable engine headers.

`--against` prints a `::notice` for every baseline entry the head adds or
raises over the ref's baseline. Such growth requires the repository owner's
`human:baseline-raise` label.
"""

import argparse
import fnmatch
import json
import posixpath
import re
import subprocess
import sys
from collections import Counter, defaultdict, deque
from dataclasses import dataclass, field
from pathlib import Path

import ratchet_against

REPO = Path(__file__).resolve().parents[1]
LAYERS = REPO / "engine/layers.json"
BASELINE = Path(__file__).with_name("lint_include_layering_baseline.json")
CPP_SUFFIXES = {".h", ".hpp", ".cpp", ".cc", ".mm", ".inl", ".ipp", ".tpp"}
SOURCE_SUFFIXES = {".cpp", ".cc", ".mm"}
HEADER_SUFFIXES = CPP_SUFFIXES - SOURCE_SUFFIXES
SCOPES = ("engine/", "creations/", "test/", "tools/")
EXCLUDED = (
    "engine/render/third_party/metal-cpp/",
    "engine/render/include/glad/",
    "engine/render/src/gl_wrap/",
)
INCLUDE_RE = re.compile(r"^\s*#\s*include\s*([<\"])([^>\"]+)[>\"]", re.MULTILINE)
FORWARD_RE = re.compile(r"^// DEPRECATED — use <([^>]+)> instead\.\s*$")
COMMENT_OR_LITERAL_RE = re.compile(
    r'"(?:\\.|[^"\\\n])*"|\'(?:\\.|[^\'\\\n])*\'|//[^\n]*|/\*.*?\*/',
    re.DOTALL,
)


class ConfigError(Exception):
    pass


@dataclass
class Scan:
    files: int = 0
    resolved: int = 0
    unresolved: int = 0
    violations: Counter = field(default_factory=Counter)
    orphans: set = field(default_factory=set)
    forwarders: set = field(default_factory=set)
    forwarding_uses: Counter = field(default_factory=Counter)
    hard: set = field(default_factory=set)


def git_files():
    result = subprocess.run(
        ["git", "-C", str(REPO), "ls-files", "-z"],
        capture_output=True,
        check=True,
    )
    return [path.decode() for path in result.stdout.split(b"\0") if path]


def strip_comments(text):
    def replace(match):
        value = match.group(0)
        if value.startswith(('"', "'")):
            return value
        return "".join("\n" if char == "\n" else " " for char in value)

    return COMMENT_OR_LITERAL_RE.sub(replace, text)


def includes(text):
    return [(match.group(1), match.group(2)) for match in INCLUDE_RE.finditer(strip_comments(text))]


def _validate_layers(data):
    if not isinstance(data, dict) or not isinstance(data.get("layers"), list):
        raise ConfigError("layer file needs a layers array")
    names = set()
    modules = set()
    for layer in data["layers"]:
        if (
            not isinstance(layer, dict)
            or not isinstance(layer.get("name"), str)
            or not isinstance(layer.get("ordered"), bool)
            or not isinstance(layer.get("modules"), list)
        ):
            raise ConfigError("each layer needs name, ordered and modules")
        if layer["name"] in names or not all(isinstance(x, str) for x in layer["modules"]):
            raise ConfigError("layer and module names must be unique strings")
        names.add(layer["name"])
        for module in layer["modules"]:
            if module in modules:
                raise ConfigError(f"module appears twice: {module}")
            modules.add(module)
    for override in data.get("overrides", []):
        if (
            not isinstance(override, dict)
            or override.get("module") not in modules
            or not isinstance(override.get("globs"), list)
        ):
            raise ConfigError("override names an unknown module or malformed globs")
    return data


def load_layers():
    try:
        return _validate_layers(json.loads(LAYERS.read_text()))
    except (OSError, json.JSONDecodeError, ConfigError) as exc:
        raise ConfigError(f"malformed layer file {LAYERS.relative_to(REPO)}: {exc}") from exc


def _glob(path, pattern):
    return fnmatch.fnmatchcase(path, pattern) or fnmatch.fnmatchcase(
        path, pattern.replace("/**/", "/")
    )


class LayerMap:
    def __init__(self, data):
        self.overrides = data.get("overrides", [])
        self.positions = {}
        for layer_index, layer in enumerate(data["layers"]):
            for module_index, module in enumerate(layer["modules"]):
                self.positions[module] = (layer_index, module_index, layer["ordered"])

    def module(self, path, text=""):
        for override in self.overrides:
            if override.get("contains") and override["contains"] not in text:
                continue
            if any(_glob(path, pattern) for pattern in override["globs"]):
                return override["module"]
        matches = []
        for entry in self.positions:
            concrete = self._match(entry, path)
            if concrete is not None:
                matches.append((len(entry), entry, concrete))
        return max(matches)[2] if matches else None

    @staticmethod
    def _match(entry, path):
        if entry == "engine":
            parts = Path(path).parts
            return entry if (len(parts) == 2 or parts[:2] == ("engine", "include")) else None
        if entry == "creations/**" and path.startswith("creations/"):
            parts = Path(path).parts
            return "/".join(parts[:3] if len(parts) > 2 else parts[:2])
        if entry == "engine/prefabs/irreden/*" and path.startswith("engine/prefabs/irreden/"):
            parts = Path(path).parts
            return "/".join(parts[:4]) if len(parts) > 4 else None
        if "*" in entry:
            return entry if _glob(path, entry) else None
        return entry if path == entry or path.startswith(entry + "/") else None

    def position(self, module):
        if module.startswith("engine/prefabs/irreden/"):
            module = "engine/prefabs/irreden/*"
        elif module.startswith("creations/"):
            module = "creations/**"
        return self.positions[module]

    def violates(self, source, target):
        if source == target:
            return False
        source_layer, source_order, ordered = self.position(source)
        target_layer, target_order, _ = self.position(target)
        return target_layer > source_layer or (
            source_layer == target_layer and ordered and target_order > source_order
        )


def _roots(paths):
    roots = {"engine/prefabs", "engine/include", "engine", "creations/editors", "test"}
    for path in paths:
        parts = Path(path).parts
        if len(parts) >= 3 and parts[0] == "engine" and parts[2] == "include":
            roots.add("/".join(parts[:3]))
    return sorted(roots)


def _resolve(source, quote, spelling, paths, roots):
    if quote == '"':
        sibling = posixpath.normpath((Path(source).parent / spelling).as_posix())
        if sibling in paths:
            return [sibling]
    candidates = [posixpath.normpath((Path(root) / spelling).as_posix()) for root in roots]
    return sorted({candidate for candidate in candidates if candidate in paths})


def _forwarding_header(path, text, resolver):
    lines = text.splitlines()
    if not lines:
        return None
    marker = FORWARD_RE.match(lines[0])
    if not marker:
        return None
    remainder = strip_comments("\n".join(lines[1:])).strip()
    parsed = includes(remainder)
    if len(parsed) != 1 or len(INCLUDE_RE.sub("", remainder).strip()) != 0:
        return "malformed"
    quote, spelling = parsed[0]
    if spelling != marker.group(1):
        return "malformed"
    targets = resolver(path, quote, spelling)
    return targets[0] if len(targets) == 1 else "malformed"


def scan(texts, layer_map, forward_spellings=None):
    result = Scan()
    paths = set(texts)
    roots = _roots(paths)
    cpp = sorted(
        path
        for path in paths
        if Path(path).suffix in CPP_SUFFIXES
        and path.startswith(SCOPES)
        and not path.startswith(EXCLUDED)
    )
    result.files = len(cpp)
    if not cpp:
        raise ConfigError("zero including files in scope")
    modules = {}
    for path in cpp:
        module = layer_map.module(path, texts[path])
        if module is None and path.startswith("engine/"):
            directory = "/".join(Path(path).parts[:2])
            result.hard.add(f"unplaced engine directory: {directory} ({path})")
        modules[path] = module

    def resolver(source, quote, spelling):
        return _resolve(source, quote, spelling, paths, roots)

    forward_targets = {}
    for path in cpp:
        if Path(path).suffix not in HEADER_SUFFIXES:
            continue
        target = _forwarding_header(path, texts[path], resolver)
        if target is None:
            continue
        if target == "malformed":
            result.hard.add(f"malformed forwarding header: {path}")
            continue
        result.forwarders.add(path)
        forward_targets[path] = target
        source_module, target_module = modules[path], modules.get(target)
        if (
            source_module is None
            or target_module is None
            or not layer_map.violates(target_module, source_module)
        ):
            result.hard.add(f"forwarding header must target a lower layer: {path} -> {target}")

    if forward_spellings is None:
        forward_spellings = defaultdict(set)
        for source in cpp:
            for quote, spelling in includes(texts[source]):
                targets = resolver(source, quote, spelling)
                if len(targets) == 1 and targets[0] in result.forwarders:
                    forward_spellings[spelling].add(targets[0])

    graph = defaultdict(set)
    for source in cpp:
        source_module = modules[source]
        for quote, spelling in includes(texts[source]):
            if spelling in forward_spellings:
                result.forwarding_uses[source] += 1
            targets = resolver(source, quote, spelling)
            if not targets:
                if quote == '"' or spelling.startswith("irreden/"):
                    result.unresolved += 1
                continue
            if len(targets) > 1:
                result.hard.add(f"ambiguous include {source}: {spelling} -> {', '.join(targets)}")
                continue
            target = targets[0]
            result.resolved += 1
            graph[source].add(target)
            target_module = modules.get(target)
            if source_module and target_module and layer_map.violates(source_module, target_module):
                result.violations[f"{source_module} -> {target_module}"] += 1
            restricted_source = source.startswith("creations/") or source.startswith(
                "engine/prefabs/"
            )
            backend = re.search(r"^engine/[^/]+/include/irreden/[^/]+/(opengl|metal)/", target)
            private = re.match(r"^engine/[^/]+/src/", target)
            if restricted_source and (backend or private):
                result.hard.add(f"private/backend include: {source} -> {target}")

    reached = set()
    queue = deque(path for path in cpp if Path(path).suffix in SOURCE_SUFFIXES)
    while queue:
        path = queue.popleft()
        if path in reached:
            continue
        reached.add(path)
        queue.extend(graph[path] - reached)
    candidates = {
        path
        for path in cpp
        if path.startswith("engine/")
        and Path(path).suffix in HEADER_SUFFIXES
        and path not in result.forwarders
    }
    result.orphans = candidates - reached
    return result, forward_spellings


def working_texts():
    texts = {}
    for path in git_files():
        full = REPO / path
        if full.is_file() and Path(path).suffix in CPP_SUFFIXES:
            texts[path] = full.read_text(errors="replace")
    return texts


def ref_texts(ref):
    files = {
        path: oid
        for path, oid in ratchet_against.ref_files(REPO, ref).items()
        if Path(path).suffix in CPP_SUFFIXES
    }
    blobs = ratchet_against.read_blobs(REPO, files.values())
    return {path: ratchet_against.decode(blobs[oid]) for path, oid in files.items()}


def load_baseline(text=None):
    try:
        data = json.loads(BASELINE.read_text() if text is None else text)
    except (OSError, json.JSONDecodeError) as exc:
        raise ConfigError(f"malformed baseline: {exc}") from exc
    if not isinstance(data.get("violations"), dict) or not isinstance(data.get("orphans"), list):
        raise ConfigError("baseline needs violations and orphans")
    return data


def findings(scan_result, baseline, include_forwarding=False, include_stale=True):
    items = {}
    for pair, count in scan_result.violations.items():
        budget = baseline["violations"].get(pair, 0)
        items[f"edge: {pair}"] = (count, budget)
    if include_stale:
        for pair, budget in baseline["violations"].items():
            count = scan_result.violations.get(pair, 0)
            if count < budget:
                items[f"stale edge: {pair}"] = (1, 0)
    current_orphans = set(scan_result.orphans)
    baseline_orphans = set(baseline["orphans"])
    for path in current_orphans:
        items[f"orphan: {path}"] = (1, 1 if path in baseline_orphans else 0)
    if include_stale:
        for path in baseline_orphans - current_orphans:
            items[f"stale orphan: {path}"] = (1, 0)
    for item in scan_result.hard:
        items[f"hard: {item}"] = (1, 0)
    if include_forwarding:
        for path, count in scan_result.forwarding_uses.items():
            items[f"forwarding use: {path}"] = (count, 0)
    return items


def print_summary(result):
    print(
        f"files: {result.files}; resolved includes: {result.resolved}; "
        f"unresolved includes: {result.unresolved}"
    )
    print(
        f"violating module edges: {len(result.violations)} pair(s), "
        f"{sum(result.violations.values())} line(s)"
    )
    print(f"orphan headers: {len(result.orphans)}; forwarding headers: {len(result.forwarders)}")


def report_flat(result, baseline):
    print_summary(result)
    bad = findings(result, baseline, include_stale=False)
    all_findings = findings(result, baseline, include_stale=True)
    for key in sorted(set(all_findings) - set(bad)):
        print(f"notice: {key}; master tightening will remove it")
    offenders = [(key, count, budget) for key, (count, budget) in bad.items() if count > budget]
    for key, count, budget in sorted(offenders):
        if key.startswith("edge: "):
            print(f"{key}: {count}, baseline {budget}")
        else:
            print(key)
    if offenders:
        print("include layering findings; debt baselines are tightened on master", file=sys.stderr)
        return 1
    return 0


def update_baseline(result, baseline):
    refused = []
    updated_edges = {}
    for pair, count in sorted(result.violations.items()):
        budget = baseline["violations"].get(pair)
        if budget is None or count > budget:
            refused.append(f"edge {pair}: {budget or 0} -> {count}")
            if budget is not None:
                updated_edges[pair] = budget
        else:
            updated_edges[pair] = count
    old_orphans = set(baseline["orphans"])
    new_orphans = sorted(result.orphans)
    refused.extend(f"orphan {path}" for path in new_orphans if path not in old_orphans)
    safe_orphans = [path for path in new_orphans if path in old_orphans]
    BASELINE.write_text(
        json.dumps({"violations": updated_edges, "orphans": safe_orphans}, indent=2) + "\n"
    )
    print_summary(result)
    if refused:
        print("refused to add or raise baseline entries:", file=sys.stderr)
        for item in refused:
            print(f"  {item}", file=sys.stderr)
        return 1
    print(f"baseline updated: {len(updated_edges)} edge pair(s), {len(safe_orphans)} orphan(s)")
    return 0


def added_baseline_notices(rel, baseline, base_baseline):
    """One `::notice` per baseline entry the head adds or raises over the ref's."""
    notices = []
    for pair, count in baseline["violations"].items():
        old = base_baseline["violations"].get(pair, 0)
        if count > old:
            notices.append(f"::notice file={rel}::baseline raised: {pair}: {old} -> {count}")
    base_orphans = set(base_baseline["orphans"])
    notices.extend(
        f"::notice file={rel}::baseline orphan added: {path}"
        for path in baseline["orphans"]
        if path not in base_orphans
    )
    return sorted(notices)


def report_against(ref, head, baseline, layer_map, spellings):
    baseline_rel = BASELINE.resolve().relative_to(REPO.resolve()).as_posix()
    try:
        base_text = ratchet_against.ref_text(REPO, ref, baseline_rel)
        base_baseline = (
            load_baseline(base_text) if base_text is not None else {"violations": {}, "orphans": []}
        )
        base, _ = scan(ref_texts(ref), layer_map, spellings)
    except (ratchet_against.RefError, ConfigError) as exc:
        print(f"cannot measure {ref}: {exc}", file=sys.stderr)
        return 2
    print_summary(head)
    for notice in added_baseline_notices(baseline_rel, baseline, base_baseline):
        print(notice)
    head_items = findings(head, baseline, include_forwarding=True, include_stale=False)
    base_items = findings(base, base_baseline, include_forwarding=True, include_stale=False)
    introduced, inherited = ratchet_against.split(head_items, base_items)
    for heading, keys in (("introduced:", introduced), ("inherited:", inherited)):
        print(heading)
        for key in keys:
            print(key)
    return 1 if introduced else 0


def main(argv):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--update-baseline", action="store_true")
    parser.add_argument("--against", metavar="REF")
    args = parser.parse_args(argv)
    if args.update_baseline and args.against:
        parser.error("--update-baseline does not combine with --against")
    try:
        layer_map = LayerMap(load_layers())
        head, spellings = scan(working_texts(), layer_map)
        baseline = load_baseline()
    except ConfigError as exc:
        print(exc, file=sys.stderr)
        return 2
    if args.update_baseline:
        return update_baseline(head, baseline)
    if args.against:
        return report_against(args.against, head, baseline, layer_map, spellings)
    return report_flat(head, baseline)


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
