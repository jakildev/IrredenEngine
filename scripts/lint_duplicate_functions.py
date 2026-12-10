#!/usr/bin/env python3
"""Ratchet duplicate function bodies against a shrink-only baseline."""

import argparse
import bisect
import json
import re
import subprocess
import sys
from dataclasses import dataclass
from pathlib import Path

import ratchet_against

REPO = Path(__file__).resolve().parents[1]
BASELINE = Path(__file__).with_name("lint_duplicate_functions_baseline.json")
ROOTS = ("engine/", "creations/", "test/", "tools/")
CXX_SUFFIXES = {".cpp", ".cc", ".hpp", ".h", ".inl", ".tpp", ".mm"}
GLSL_SUFFIXES = {".glsl"}
METAL_SUFFIXES = {".metal"}
CONTROL_NAMES = {"if", "for", "while", "switch", "catch"}
IDENTIFIER = re.compile(r"[A-Za-z_]\w*")


@dataclass(frozen=True)
class Function:
    path: str
    name: str
    family: str
    backend: str
    lines: int
    exact_key: str
    blind_key: str

    @property
    def member(self):
        return f"{self.path}:{self.name}"


@dataclass(frozen=True)
class Cluster:
    kind: str
    count: int
    members: tuple[str, ...]


def tracked_files():
    result = subprocess.run(
        ["git", "-C", str(REPO), "ls-files", "-z", *ROOTS],
        capture_output=True,
        check=True,
    ).stdout
    return [path.decode(errors="replace") for path in result.split(b"\0") if path]


def file_kind(path):
    parts = Path(path).parts
    if "third_party" in parts:
        return None
    suffix = Path(path).suffix.lower()
    if suffix in CXX_SUFFIXES:
        return "cxx", "cxx"
    if suffix in GLSL_SUFFIXES:
        return "shader", "glsl"
    if suffix in METAL_SUFFIXES:
        return "shader", "metal"
    return None


def population(paths):
    return [path for path in paths if path.startswith(ROOTS) and file_kind(path)]


def _consume_literal(text, start):
    quote = text[start]
    i = start + 1
    while i < len(text):
        if text[i] == "\\":
            i += 2
            continue
        i += 1
        if text[i - 1] == quote:
            break
    return i


def _consume_raw_string(text, start):
    opening = text.find("(", start + 2, start + 20)
    if opening < 0:
        return None
    delimiter = text[start + 2:opening]
    if any(char.isspace() or char in "\\()" for char in delimiter):
        return None
    closing = text.find(")" + delimiter + '"', opening + 1)
    return len(text) if closing < 0 else closing + len(delimiter) + 2


def select_preprocessor_branches(text):
    output = []
    stack = []
    active = True
    for line in text.splitlines(keepends=True):
        directive = re.match(r"\s*#\s*(if|ifdef|ifndef|elif|else|endif)\b(.*)", line)
        if directive:
            command, expression = directive.groups()
            if command in {"if", "ifdef", "ifndef"}:
                parent = active
                take_first = not (command == "if" and expression.strip() == "0")
                stack.append((parent, take_first))
                active = parent and take_first
            elif command in {"elif", "else"} and stack:
                parent, took_branch = stack[-1]
                active = parent and not took_branch
                stack[-1] = (parent, True)
            elif command == "endif" and stack:
                active = stack.pop()[0]
            output.append("\n" if line.endswith("\n") else "")
        elif active:
            output.append(line)
        else:
            output.append("\n" if line.endswith("\n") else "")
    return "".join(output)


def strip_comments_and_mask_literals(text):
    text = select_preprocessor_branches(text)
    clean = list(text)
    structure = list(text)
    spans = []
    i = 0
    while i < len(text):
        if text.startswith("//", i):
            end = text.find("\n", i + 2)
            end = len(text) if end < 0 else end
            for pos in range(i, end):
                clean[pos] = structure[pos] = " "
            i = end
            continue
        if text.startswith("/*", i):
            end = text.find("*/", i + 2)
            end = len(text) if end < 0 else end + 2
            for pos in range(i, end):
                if text[pos] != "\n":
                    clean[pos] = structure[pos] = " "
            i = end
            continue
        raw_start = i if text.startswith('R"', i) else None
        if raw_start is not None:
            end = _consume_raw_string(text, i)
            if end is not None:
                spans.append((i, end))
                for pos in range(i, end):
                    if text[pos] != "\n":
                        structure[pos] = " "
                i = end
                continue
        digit_separator = (
            text[i] == "'"
            and i + 1 < len(text)
            and text[i + 1].isalnum()
            and re.search(r"(?:0[xX][0-9A-Fa-f]+|[0-9][0-9A-Za-z]*)$", text[:i])
        )
        if text[i] in "\"'" and not digit_separator:
            end = _consume_literal(text, i)
            spans.append((i, end))
            for pos in range(i, end):
                if text[pos] != "\n":
                    structure[pos] = " "
            i = end
            continue
        i += 1
    return "".join(clean), "".join(structure), spans


def _matching_open(text, close, opening, closing):
    depth = 0
    for pos in range(close, -1, -1):
        if text[pos] == closing:
            depth += 1
        elif text[pos] == opening:
            depth -= 1
            if depth == 0:
                return pos
    return None


def _function_name(structure, brace, family="cxx"):
    close = structure.rfind(")", 0, brace)
    if close < 0:
        return None
    suffix = structure[close + 1:brace]
    if ";" in suffix or "{" in suffix or "}" in suffix or re.search(r"(?m)^\s*#", suffix):
        return None
    if family == "shader" and suffix.strip():
        return None
    opening = _matching_open(structure, close, "(", ")")
    if opening is None:
        return None
    prefix_end = opening
    while prefix_end and structure[prefix_end - 1].isspace():
        prefix_end -= 1
    prefix = structure[max(0, prefix_end - 120):prefix_end]
    match = re.search(r"(?:operator\s*(?:\[\]|\(\)|[^\s(]+)|~?[A-Za-z_]\w*)$", prefix)
    if not match:
        return None
    name = re.sub(r"\s+", "", match.group(0))
    if name in CONTROL_NAMES:
        return None
    if name in {"TEST", "TEST_F", "TEST_P", "TYPED_TEST", "TYPED_TEST_P"}:
        arguments = IDENTIFIER.findall(structure[opening + 1:close])
        if arguments:
            name += "." + ".".join(arguments)
    return name


def _blind_body(body, literal_spans, body_start, body_end):
    pieces = []
    cursor = 0
    first = bisect.bisect_left(literal_spans, (body_start,))
    for start, end in literal_spans[first:]:
        if start >= body_end:
            break
        start -= body_start
        end -= body_start
        if end <= 0 or start >= len(body):
            continue
        start = max(start, 0)
        end = min(end, len(body))
        pieces.append(IDENTIFIER.sub("I", body[cursor:start]))
        pieces.append(body[start:end])
        cursor = end
    pieces.append(IDENTIFIER.sub("I", body[cursor:]))
    return re.sub(r"\s+", "", "".join(pieces))


def extract_functions(path, text):
    kind = file_kind(path)
    if kind is None:
        return [], []
    family, backend = kind
    clean, structure, literals = strip_comments_and_mask_literals(text)
    functions = []
    errors = []
    stack = []
    for pos, char in enumerate(structure):
        if char == "{":
            stack.append(pos)
            continue
        if char != "}":
            continue
        if not stack:
            continue
        opening = stack.pop()
        name = _function_name(structure, opening, family)
        if name is None:
            continue
        body = clean[opening + 1:pos]
        lines = sum(bool(line.strip()) for line in body.splitlines())
        exact_key = re.sub(r"\s+", "", body)
        blind_key = _blind_body(body, literals, opening + 1, pos)
        functions.append(Function(path, name, family, backend, lines, exact_key, blind_key))
    unmatched_functions = sum(
        _function_name(structure, opening, family) is not None for opening in stack
    )
    if unmatched_functions:
        errors.append(f"{path}: {unmatched_functions} function body brace(s) did not close")
    return functions, errors


def scan_texts(texts):
    functions = []
    errors = []
    counts = {"cxx": 0, "glsl": 0, "metal": 0}
    for path, text in texts.items():
        kind = file_kind(path)
        if kind is None:
            continue
        counts[kind[1]] += 1
        found, failures = extract_functions(path, text)
        functions.extend(found)
        errors.extend(failures)
    clusters, twins = make_clusters(functions)
    return clusters, counts, twins, errors


def _groups(functions, key_name, minimum_lines):
    groups = {}
    for function in functions:
        if function.lines < minimum_lines:
            continue
        key = (function.family, getattr(function, key_name))
        groups.setdefault(key, []).append(function)
    return groups


def _cluster(functions, kind):
    paths = {function.path for function in functions}
    if len(paths) < 2:
        return None, False
    if functions[0].family == "shader":
        by_backend = {
            backend: len({function.path for function in functions if function.backend == backend})
            for backend in ("glsl", "metal")
        }
        count = max(by_backend.values())
        if count == 1 and all(by_backend.values()):
            return None, True
    else:
        count = len(paths)
    members = tuple(sorted({function.member for function in functions}))
    return Cluster(kind, count, members), False


def make_clusters(functions):
    exact = []
    twins = 0
    exact_member_sets = set()
    for group in _groups(functions, "exact_key", 6).values():
        cluster, skipped = _cluster(group, "exact")
        twins += int(skipped)
        if skipped:
            exact_member_sets.add(tuple(sorted({function.member for function in group})))
        if cluster:
            exact.append(cluster)
            exact_member_sets.add(cluster.members)
    blind = []
    for group in _groups(functions, "blind_key", 10).values():
        members = tuple(sorted({function.member for function in group}))
        if members in exact_member_sets:
            continue
        cluster, skipped = _cluster(group, "blind")
        if skipped:
            twins += 1
        if cluster and cluster.members not in exact_member_sets:
            blind.append(cluster)
    return sorted(exact + blind, key=lambda cluster: (cluster.kind, cluster.members)), twins


def scan_tree():
    paths = population(tracked_files())
    texts = {}
    for path in paths:
        disk_path = REPO / path
        if disk_path.is_file() and not disk_path.is_symlink():
            texts[path] = disk_path.read_text(errors="replace")
    return scan_texts(texts)


def scan_ref(ref):
    files = {
        path: oid
        for path, oid in ratchet_against.ref_files(REPO, ref).items()
        if path.startswith(ROOTS) and file_kind(path)
    }
    blobs = ratchet_against.read_blobs(REPO, files.values())
    texts = {path: ratchet_against.decode(blobs[oid]) for path, oid in files.items()}
    baseline_text = ratchet_against.ref_text(REPO, ref, BASELINE.relative_to(REPO).as_posix())
    baseline = json.loads(baseline_text) if baseline_text is not None else []
    return (*scan_texts(texts), baseline)


def load_baseline():
    if not BASELINE.exists():
        return []
    data = json.loads(BASELINE.read_text())
    if not isinstance(data, list):
        raise ValueError("baseline root must be a list")
    return data


def write_baseline(clusters):
    entries = [
        {"kind": cluster.kind, "count": cluster.count, "members": list(cluster.members)}
        for cluster in clusters
    ]
    BASELINE.write_text(json.dumps(entries, indent=2) + "\n")


def match_clusters(clusters, baseline):
    candidates = []
    for cluster_index, cluster in enumerate(clusters):
        cluster_members = set(cluster.members)
        for entry_index, entry in enumerate(baseline):
            overlap = len(cluster_members & set(entry["members"]))
            if overlap:
                candidates.append(
                    (overlap, cluster.kind == entry["kind"], cluster_index, entry_index)
                )
    matches = {}
    used_entries = set()
    for _, _, cluster_index, entry_index in sorted(candidates, reverse=True):
        if cluster_index not in matches and entry_index not in used_entries:
            matches[cluster_index] = entry_index
            used_entries.add(entry_index)
    stale = [index for index in range(len(baseline)) if index not in used_entries]
    return matches, stale


def assess(clusters, baseline):
    matches, stale = match_clusters(clusters, baseline)
    offenders = []
    lower = []
    for index, cluster in enumerate(clusters):
        entry_index = matches.get(index)
        budget = baseline[entry_index]["count"] if entry_index is not None else 0
        if cluster.count > budget:
            offenders.append((cluster, budget, "new" if entry_index is None else "raised"))
        elif cluster.count < budget:
            lower.append((cluster, budget))
    return matches, stale, offenders, lower


def row_key(members):
    return "\0".join(sorted(members))


def ratchet_rows(clusters, baseline):
    matches, stale, offenders, _ = assess(clusters, baseline)
    rows = {}
    details = {}
    for cluster, budget, reason in offenders:
        key = row_key(cluster.members)
        rows[key] = (cluster.count, budget)
        details[key] = (cluster, budget, reason)
    for entry_index in stale:
        entry = baseline[entry_index]
        key = row_key(entry["members"])
        rows[key] = (1, 0)
        details[key] = (entry, 0, "stale")
    return rows, details, matches


def print_summary(counts, clusters, twins):
    exact = sum(cluster.kind == "exact" for cluster in clusters)
    blind = sum(cluster.kind == "blind" for cluster in clusters)
    print(
        f"read {counts['cxx']} C++, {counts['glsl']} GLSL and {counts['metal']} Metal "
        f"file(s); found {exact} exact and {blind} blind cluster(s); "
        f"skipped {twins} backend twin(s)"
    )


def print_offender(detail, prefix=""):
    item, budget, reason = detail
    if reason == "stale":
        members = item["members"]
        print(f"{prefix}stale baseline entry ({item['kind']}, budget {item['count']}):")
    else:
        members = item.members
        print(f"{prefix}{reason} {item.kind} cluster: count {item.count}, budget {budget}:")
    for member in members:
        print(f"  {member}")


def update_baseline(clusters, baseline):
    matches, stale, offenders, _ = assess(clusters, baseline)
    if offenders:
        print("refused to add or raise baseline entries:", file=sys.stderr)
        for detail in offenders:
            print_offender(detail, prefix="  ")
        return 1
    updated = []
    for cluster_index, entry_index in sorted(matches.items(), key=lambda item: item[1]):
        cluster = clusters[cluster_index]
        updated.append(
            {"kind": cluster.kind, "count": cluster.count, "members": list(cluster.members)}
        )
    BASELINE.write_text(json.dumps(updated, indent=2) + "\n")
    print(f"baseline updated: {len(updated)} cluster(s), dropped {len(stale)} stale entry(s)")
    return 0


def report_against(ref, clusters, baseline):
    try:
        base_clusters, base_counts, base_twins, base_errors, base_baseline = scan_ref(ref)
    except (ratchet_against.RefError, json.JSONDecodeError, ValueError) as error:
        print(f"cannot measure {ref}: {error}", file=sys.stderr)
        return 2
    if not sum(base_counts.values()) or base_errors:
        for error in base_errors:
            print(error, file=sys.stderr)
        print(f"cannot measure {ref}: zero-file or unparseable scope", file=sys.stderr)
        return 2
    for entry in baseline:
        matches = [
            (len(set(entry["members"]) & set(base_entry["members"])), base_entry)
            for base_entry in base_baseline
        ]
        overlap, prior = max(matches, default=(0, None), key=lambda item: item[0])
        if not overlap:
            first_path = entry["members"][0].split(":", 1)[0]
            print(
                f"::notice file={first_path}::baseline added: {entry['kind']} "
                f"count {entry['count']}"
            )
        elif entry["count"] > prior["count"]:
            first_path = entry["members"][0].split(":", 1)[0]
            print(
                f"::notice file={first_path}::baseline raised: {prior['count']} -> "
                f"{entry['count']}"
            )
    head_rows, head_details, _ = ratchet_rows(clusters, baseline)
    base_rows, _, _ = ratchet_rows(base_clusters, base_baseline)
    introduced, inherited = ratchet_against.split(head_rows, base_rows)
    for key in introduced:
        detail = head_details[key]
        item = detail[0]
        member = item["members"][0] if detail[2] == "stale" else item.members[0]
        print(f"::notice file={member.split(':', 1)[0]}::duplicate function {detail[2]}")
    for heading, keys in (("introduced", introduced), ("inherited", inherited)):
        print(f"{heading}:")
        for key in keys:
            print_offender(head_details[key], prefix="  ")
    print_summary(base_counts, base_clusters, base_twins)
    return 1 if introduced else 0


def main(argv):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--update-baseline", action="store_true")
    parser.add_argument("--against", metavar="REF")
    args = parser.parse_args(argv)
    if args.against and args.update_baseline:
        parser.error("--against does not combine with --update-baseline")
    try:
        baseline = load_baseline()
    except (json.JSONDecodeError, ValueError) as error:
        print(f"cannot read baseline: {error}", file=sys.stderr)
        return 2
    clusters, counts, twins, errors = scan_tree()
    print_summary(counts, clusters, twins)
    if not sum(counts.values()):
        print("duplicate-function scope contains zero files", file=sys.stderr)
        return 2
    if errors:
        for error in errors:
            print(error, file=sys.stderr)
        return 2
    if args.update_baseline:
        return update_baseline(clusters, baseline)
    if args.against:
        return report_against(args.against, clusters, baseline)
    _, stale, offenders, lower = assess(clusters, baseline)
    for detail in offenders:
        print_offender(detail)
    for entry_index in stale:
        print_offender((baseline[entry_index], 0, "stale"))
    for cluster, budget in lower:
        print(f"baseline can lower: {cluster.kind} count {budget} -> {cluster.count}")
    if offenders or stale:
        return 1
    print(f"ok: {len(clusters)} duplicate cluster(s) within baseline")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
