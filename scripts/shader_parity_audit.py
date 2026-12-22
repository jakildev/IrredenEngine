#!/usr/bin/env python3
"""Guard: every GLSL shader has a Metal counterpart, and every Metal one a GLSL.

The render backends are meant to stay interchangeable
(`docs/design/objectives/backend-parity.md`), so a shader added to one backend
has to arrive on the other or say why not. Pairing is presence only: it pairs
files, it never compares their contents.

The tree keeps a prefix on one side of the pairing and drops it on the other:

    c_X.glsl            <-> metal/c_X.metal      compute stage
    ir_X.glsl           <-> metal/ir_X.metal     include, written twice (a twin)
    ir_X.glsl           <-  metal/*.metal        include, shared (see below)
    v_X.glsl, f_X.glsl  <-> metal/X.metal        raster pair, bundled in MSL
    g_X.glsl            <-> metal/X.metal        geometry stage, same form

A raster `.metal` file bundles the vertex and fragment stage, so it needs at
least one of `v_X` / `f_X` / `g_X`; a lone `f_X` is legitimate.

A file with no counterpart is either a gap or a deliberate asymmetry.
`parity_allowlist.json` records the deliberate ones in `entries`, one per
unpaired file: `stem` (the file's own stem), `side` (`glsl` or `metal`, the
side that holds the file), `kind`, and `reason`. `kind` is `by-design` when
the counterpart is bundled or co-located, or `deferred` when the port is still
owed; a deferred entry also carries `follow_up`, the issue that owes it. An
entry that no longer matches an unpaired file is itself a failure, so the list
cannot outlive the asymmetry it excuses.

Shared includes (`docs/design/single-source-shaders.md`). A GLSL file that a
Metal file includes as `../X.glsl`, or that such a file includes in turn, is
compiled by both backends and is *shared*; it is paired by that include. No
rule reads a Metal twin's text to classify a file. The ratchet:

- A shared file fails when its Metal twin reappears, when it includes a
  twinned file, or when it uses a word in `MSL_ONLY_RESERVED` outside a
  comment.
- A `.metal` file that includes any `../*.glsl` includes `PRELUDE` on an
  earlier line of the same file, never inside a preprocessor conditional other
  than the file's outer include guard: the runtime include resolver expands a
  file once per program and does not evaluate `#if`, so a prelude dropped by a
  false branch is never expanded.
- No `.metal` file other than the prelude uses a name in `GLSL_TYPE_NAMES`
  outside a comment.
Generated programs (`docs/design/single-source-shaders.md` § "Migration
path"). `generated_metal.json` beside the GLSL names each program whose Metal
source the build writes from GLSL: `name` (the Metal stem) and `stages`, each
a `glsl` file and its generator `args`. Such a program has no Metal file, and
its stages are paired by the row. A row fails when its hand-written Metal file
still exists (the loader would never compile it), when a stage names a GLSL
file the tree lacks, or when a stage's name does not map to the program's.

- Every `ir_X` pair still written twice needs a `twins` entry (`stem`, `kind`,
  `reason`, `follow_up` for a deferral, optional `blocker`); a stale entry
  fails. With `--against <ref>`, a twin the ref's tree does not hold fails
  unless its `blocker` is confirmed in the GLSL text (`BLOCKER_FORMS`); each
  confirmed one prints a `twin added:` line. The ratchet governs files, not
  functions: a helper appended to a twinned include is not caught.

Exit 0: clean. Exit 1: at least one failure. Exit 2: the shader tree or the
`--against` ref cannot be read.
"""

import argparse
import json
import re
import sys
from pathlib import Path

import ratchet_against

REPO = Path(__file__).resolve().parents[1]
DEFAULT_ROOT = REPO / "engine/render/src/shaders"
DEFAULT_ALLOWLIST = DEFAULT_ROOT / "parity_allowlist.json"
# Read from the shader root, where the build reads it (cmake/ir_functions.cmake,
# irreden_add_generated_metal).
GENERATED_MANIFEST = "generated_metal.json"

SAME_NAME_PREFIXES = ("c_", "ir_")
RASTER_PREFIXES = ("v_", "f_", "g_")
KINDS = ("by-design", "deferred")
SIDES = ("glsl", "metal")
FOLLOW_UP = re.compile(r"^(?:[\w.-]+/[\w.-]+)?#[0-9]+$")
PRELUDE = "ir_glsl_dialect"

# Words Metal reserves and GLSL 4.60 does not, so a GLSL compiler accepts them
# as identifiers and Metal rejects them. The union across MSL versions: a word
# one version does not reserve costs only a rename.
MSL_QUALIFIERS = (
    "device", "constant", "thread", "threadgroup", "threadgroup_imageblock",
    "ray_data", "object_data", "kernel", "vertex", "fragment",
)
# C++14 keywords and alternative tokens GLSL 4.60 neither uses nor reserves.
# The ones GLSL reserves (`class`, `inline`, ...) fail the GLSL compile first;
# cmake/run_glsl_reserved_word_check.cmake owns them.
CPP14_WORDS_GLSL_LACKS = (
    "alignas", "alignof", "and", "and_eq", "auto", "bitand", "bitor", "catch",
    "char", "char16_t", "char32_t", "compl", "constexpr", "const_cast",
    "decltype", "delete", "dynamic_cast", "explicit", "export", "friend",
    "mutable", "new", "noexcept", "not", "not_eq", "nullptr", "operator", "or",
    "or_eq", "private", "protected", "register", "reinterpret_cast", "signed",
    "static_assert", "static_cast", "thread_local", "throw", "try", "typeid",
    "typename", "virtual", "wchar_t", "xor", "xor_eq",
)
MSL_ONLY_RESERVED = frozenset(MSL_QUALIFIERS + CPP14_WORDS_GLSL_LACKS)

GLSL_TYPE_NAMES = frozenset(
    [f"{p}vec{n}" for p in ("", "i", "u", "b") for n in (2, 3, 4)]
    + [f"mat{n}" for n in (2, 3, 4)]
)

# What a new twin may name as the reason it cannot be shared yet: a resource
# identifier the file uses, or a construct the prelude cannot spell.
BLOCKER_FORMS = (
    "resource:<identifier>", "construct:out", "construct:inout",
    "construct:global-const", "construct:struct-constructor",
)

COMMENT = re.compile(r"//[^\n]*|/\*.*?\*/", re.DOTALL)
WORD = re.compile(r"[A-Za-z_]\w*")
QUOTED_INCLUDE = re.compile(r'^[ \t]*#[ \t]*include[ \t]*"([^"]+)"', re.MULTILINE)
SHARED_INCLUDE = re.compile(r"^\.\./([^/]+)\.glsl$")


def glsl_expected_metal(stem):
    """Return the Metal stem a GLSL stem pairs with, or None if unrecognised."""
    if stem.startswith(SAME_NAME_PREFIXES):
        return stem
    for prefix in RASTER_PREFIXES:
        if stem.startswith(prefix) and len(stem) > len(prefix):
            return stem[len(prefix):]
    return None


def metal_expected_glsl(stem):
    """Return the GLSL stems that satisfy a Metal stem; any one is enough."""
    if stem.startswith(SAME_NAME_PREFIXES):
        return [stem]
    return [prefix + stem for prefix in RASTER_PREFIXES]


def strip_comments(text):
    """`text` with each comment blanked, newlines kept so line numbers hold."""
    return COMMENT.sub(lambda m: re.sub(r"[^\n]", " ", m.group()), text)


def words(text):
    return set(WORD.findall(strip_comments(text)))


def include_lines(text):
    """`[(line, name, conditional)]` for each quoted include. `conditional` is
    True inside an `#if`/`#ifdef`/`#ifndef` block other than the file's outer
    include guard: an `#ifndef X` that is the first directive, `#define X` the
    second, and whose matching `#endif` is the last."""
    lines = strip_comments(text).split("\n")
    bodies = [(i, re.sub(r"^#\s*", "", line.strip())) for i, line in enumerate(lines)
              if line.strip().startswith("#")]
    stack, found, guard_closed_at = [], [], None
    for k, (i, body) in enumerate(bodies):
        if body.startswith("if"):
            stack.append(k)
        elif body.startswith("endif") and stack:
            if stack.pop() == 0:
                guard_closed_at = k
        include = re.match(r'include\s*"([^"]+)"', body)
        if include:
            found.append((i + 1, include.group(1), tuple(stack)))
    guard = re.match(r"ifndef\s+(\w+)$", bodies[0][1]) if bodies else None
    is_guard = (guard is not None and len(bodies) > 1
                and guard_closed_at == len(bodies) - 1
                and re.match(r"define\s+" + re.escape(guard.group(1)) + r"\b",
                             bodies[1][1]) is not None)
    return [(line, name, any(k != 0 or not is_guard for k in open_at))
            for line, name, open_at in found]


def load_rows(rows, where_prefix, keyed_by_side):
    """Validate allowlist rows; return ({key: row}, [problem, ...])."""
    problems, entries = [], {}
    for index, row in enumerate(rows):
        where = f"{where_prefix} {index}"
        if not isinstance(row, dict):
            problems.append(f"{where}: not an object")
            continue
        stem, side = row.get("stem"), row.get("side")
        where = (f"{where_prefix} {index} ({side}:{stem})" if keyed_by_side
                 else f"{where_prefix} {index} ({stem})")
        if not isinstance(stem, str) or not stem:
            problems.append(f"{where}: missing stem")
            continue
        if keyed_by_side and side not in SIDES:
            problems.append(f"{where}: side must be one of {SIDES}")
            continue
        if row.get("kind") not in KINDS:
            problems.append(f"{where}: kind must be one of {KINDS}")
        reason = row.get("reason")
        if not isinstance(reason, str) or not reason.strip():
            problems.append(f"{where}: reason is empty")
        if row.get("kind") == "deferred":
            follow_up = row.get("follow_up")
            if not isinstance(follow_up, str) or not FOLLOW_UP.match(follow_up):
                problems.append(
                    f"{where}: a deferral needs follow_up, an issue reference like #123"
                )
        key = (side, stem) if keyed_by_side else stem
        if key in entries:
            problems.append(f"{where}: duplicate entry")
        entries[key] = row
    return entries, problems


def load_allowlist(path):
    """Return ({(side, stem): entry}, {stem: twin entry}, [problem, ...])."""
    try:
        raw = json.loads(Path(path).read_text())
    except (OSError, ValueError) as err:
        return {}, {}, [f"allowlist {path}: unreadable ({err})"]
    rows = raw.get("entries") if isinstance(raw, dict) else None
    twin_rows = raw.get("twins", []) if isinstance(raw, dict) else None
    if not isinstance(rows, list) or not isinstance(twin_rows, list):
        return {}, {}, [
            f"allowlist {path}: top level must be {{\"entries\": [...], \"twins\": [...]}}"
        ]
    entries, problems = load_rows(rows, "allowlist entry", keyed_by_side=True)
    twins, twin_problems = load_rows(twin_rows, "twins entry", keyed_by_side=False)
    return entries, twins, problems + twin_problems


def load_generated(root):
    """Return ({program name: [glsl stage stem, ...]}, [problem, ...]) from the
    generated-program manifest under `root`. A tree with no manifest generates
    nothing."""
    path = Path(root) / GENERATED_MANIFEST
    if not path.exists():
        return {}, []
    try:
        raw = json.loads(path.read_text())
    except (OSError, ValueError) as err:
        return {}, [f"{GENERATED_MANIFEST}: unreadable ({err})"]
    rows = raw.get("programs") if isinstance(raw, dict) else None
    if not isinstance(rows, list):
        return {}, [f'{GENERATED_MANIFEST}: top level must be {{"programs": [...]}}']
    programs, problems = {}, []
    for index, row in enumerate(rows):
        name = row.get("name") if isinstance(row, dict) else None
        where = f"{GENERATED_MANIFEST} program {index} ({name})"
        if not isinstance(name, str) or not name:
            problems.append(f"{where}: missing name")
            continue
        if name in programs:
            problems.append(f"{where}: duplicate program")
            continue
        stages = row.get("stages")
        if not isinstance(stages, list) or not stages:
            problems.append(f"{where}: stages must be a non-empty list")
            continue
        stems = []
        for stage in stages:
            glsl = stage.get("glsl") if isinstance(stage, dict) else None
            args = stage.get("args") if isinstance(stage, dict) else None
            if not isinstance(glsl, str) or not glsl.endswith(".glsl") or "/" in glsl:
                problems.append(f"{where}: each stage needs glsl, a .glsl file name")
            elif not isinstance(args, list) or not all(isinstance(a, str) for a in args):
                problems.append(f"{where}: stage {glsl} needs args, a list of strings")
            else:
                stems.append(glsl[:-len(".glsl")])
        if len(stems) == len(stages):
            programs[name] = stems
    return programs, problems


def resource_names(glsl_texts):
    """Identifiers the GLSL tree declares as a GPU resource: opaque uniforms,
    uniform and buffer blocks (name, instance, and the members of a block with
    no instance name), and `shared` variables."""
    names = set()
    for text in glsl_texts:
        code = strip_comments(text)
        names.update(re.findall(
            r"\buniform\s+(?:\w+\s+)*?(?:[iu]?sampler\w*|[iu]?image\w*|atomic_uint)\s+(\w+)",
            code))
        names.update(re.findall(r"\bshared\s+\w+\s+(\w+)", code))
        for block, members, instance in re.findall(
                r"\b(?:uniform|buffer)\s+(\w+)\s*\{([^}]*)\}\s*(\w*)", code):
            names.add(block)
            if instance:
                names.add(instance)
            else:
                names.update(re.findall(r"(\w+)\s*(?:\[[^\]]*\]\s*)*;", members))
    return names


def blocker_confirmed(blocker, text, resources, structs):
    """True when `blocker` names something the GLSL `text` really contains."""
    code = strip_comments(text)
    if not isinstance(blocker, str):
        return False
    if blocker.startswith("resource:"):
        name = blocker[len("resource:"):]
        return name in resources and name in set(WORD.findall(code))
    params = " ".join(re.findall(r"\b\w+\s+\w+\s*\(([^()]*)\)\s*\{", code))
    if blocker == "construct:out":
        return re.search(r"(?<!in)\bout\s+\w", params) is not None
    if blocker == "construct:inout":
        return re.search(r"\binout\s+\w", params) is not None
    if blocker == "construct:global-const":
        depth = 0
        for line in code.split("\n"):
            if depth == 0 and re.match(r"\s*const\b", line):
                return True
            depth += line.count("{") - line.count("}")
        return False
    if blocker == "construct:struct-constructor":
        return any(re.search(r"(?<![\w.])" + re.escape(s) + r"\s*\(", code) for s in structs)
    return False


def audit(root, allowlist_path, base_twins=None):
    """Return `(failures, counts)`. `counts` holds glsl, metal, allowlisted,
    shared, twins, compute_twin_entries, generated and `added` (the confirmed
    `twin added:` lines). With `base_twins` (the set of `ir_` and `c_` stems the
    base tree writes twice), a declared twin outside it needs a confirmed
    blocker."""
    root = Path(root)
    metal_dir = root / "metal"
    if not root.is_dir() or not metal_dir.is_dir():
        raise FileNotFoundError(f"no shader tree at {root} (expected metal/ below it)")
    glsl_text = {p.stem: p.read_text(errors="replace") for p in root.glob("*.glsl")}
    metal_text = {p.stem: p.read_text(errors="replace") for p in metal_dir.glob("*.metal")}
    glsl, metal = set(glsl_text), set(metal_text)
    allow, twin_entries, failures = load_allowlist(allowlist_path)
    programs, manifest_problems = load_generated(root)
    failures += manifest_problems

    generated_stems, generated = set(), 0
    for name, stems in sorted(programs.items()):
        problems = []
        if name in metal:
            problems.append(
                f"generated program {name}: metal/{name}.metal still exists; delete the "
                "hand-written file, which the loader no longer compiles"
            )
        for stem in stems:
            if stem not in glsl:
                problems.append(
                    f"generated program {name}: names {stem}.glsl, which does not exist")
            elif stem.startswith("g_") or glsl_expected_metal(stem) != name:
                problems.append(
                    f"generated program {name}: {stem}.glsl is not a stage of metal/{name}.metal")
        failures += problems
        if not problems:
            generated += 1
            generated_stems.update(stems)

    roots = set()
    for stem, text in sorted(metal_text.items()):
        includes = include_lines(text)
        prelude_at = [line for line, name, _ in includes if name == f"{PRELUDE}.metal"]
        for line, name, conditional in includes:
            if name == f"{PRELUDE}.metal" and conditional:
                failures.append(
                    f"metal/{stem}.metal:{line}: the prelude include is inside a "
                    "preprocessor conditional; include it unconditionally"
                )
            shared = SHARED_INCLUDE.match(name)
            if not shared:
                continue
            if shared.group(1) not in glsl:
                failures.append(f"metal/{stem}.metal:{line}: includes {name}, which does not exist")
                continue
            roots.add(shared.group(1))
            if not any(at < line for at in prelude_at):
                failures.append(
                    f"metal/{stem}.metal:{line}: includes {name} without "
                    f'#include "{PRELUDE}.metal" on an earlier line'
                )
        if stem != PRELUDE:
            for name in sorted(words(text) & GLSL_TYPE_NAMES):
                failures.append(
                    f"metal/{stem}.metal: uses the GLSL type name {name}; only "
                    f"metal/{PRELUDE}.metal spells it"
                )

    for stem in sorted(roots & metal):
        failures.append(
            f"re-twinned shared include: metal/{stem}.metal exists while a Metal file "
            f"includes ../{stem}.glsl; delete the twin"
        )
    shared, pending = set(), sorted(roots - metal)
    while pending:
        stem = pending.pop()
        if stem in shared:
            continue
        shared.add(stem)
        for line, name, _ in include_lines(glsl_text[stem]):
            child = name[:-len(".glsl")] if name.endswith(".glsl") else None
            if child is None or child not in glsl:
                failures.append(f"shared include {stem}.glsl:{line}: includes {name}, "
                                "which is not a GLSL file beside it")
            elif child in metal:
                failures.append(f"shared include {stem}.glsl:{line}: includes {name}, "
                                f"which is twinned as metal/{child}.metal")
            else:
                pending.append(child)
    for stem in sorted(shared):
        for word in sorted(words(glsl_text[stem]) & MSL_ONLY_RESERVED):
            failures.append(f"shared include {stem}.glsl: uses {word}, which Metal reserves")

    unpaired = set()
    for stem in sorted(glsl):
        expected = glsl_expected_metal(stem)
        if expected is None:
            failures.append(
                f"unrecognised shader name {stem}.glsl: expected a c_, ir_, v_, f_ or g_ prefix"
            )
        elif expected not in metal and stem not in shared and stem not in generated_stems:
            unpaired.add(("glsl", stem))
            if ("glsl", stem) not in allow:
                failures.append(
                    f"missing Metal counterpart: {stem}.glsl -> metal/{expected}.metal"
                )
    for stem in sorted(metal):
        candidates = metal_expected_glsl(stem)
        if not any(c in glsl for c in candidates):
            unpaired.add(("metal", stem))
            if ("metal", stem) not in allow:
                names = " or ".join(f"{c}.glsl" for c in candidates)
                failures.append(
                    f"missing GLSL counterpart: metal/{stem}.metal -> {names}"
                )
    for side, stem in sorted(set(allow) - unpaired):
        failures.append(
            f"stale allowlist entry {side}:{stem}: the file is paired or gone, remove the entry"
        )

    twins = {s for s in glsl & metal if s.startswith("ir_")}
    compute_twins = {s for s in glsl & metal if s.startswith("c_")}
    declared_twins = {s for s in twin_entries if s.startswith("ir_")}
    declared_compute_twins = {s for s in twin_entries if s.startswith("c_")}
    for stem in sorted(set(twin_entries) - declared_twins - declared_compute_twins):
        failures.append(
            f"twins entry {stem}: stem must start with ir_ or c_")
    for stem in sorted(twins - declared_twins):
        failures.append(
            f"twin without an entry: {stem} is written in GLSL and Metal; share it, or add a "
            "twins entry (by-design, or deferred with follow_up)"
        )
    for stem in sorted(declared_twins - twins):
        failures.append(
            f"stale twins entry {stem}: it is no longer written twice, remove the entry")
    for stem in sorted(declared_compute_twins):
        if stem in programs:
            failures.append(
                f"conflicting twins entry {stem}: the stem has a generated-program manifest row")
        elif stem not in compute_twins:
            failures.append(
                f"stale twins entry {stem}: it is no longer written twice, remove the entry")

    added = []
    if base_twins is not None:
        resources = resource_names(glsl_text.values())
        structs = set(re.findall(r"\bstruct\s+(\w+)",
                                 strip_comments("\n".join(glsl_text.values()))))
        declared = (twins & declared_twins) | (compute_twins & declared_compute_twins)
        for stem in sorted(declared - set(base_twins)):
            blocker = twin_entries[stem].get("blocker")
            if blocker_confirmed(blocker, glsl_text[stem], resources, structs):
                added.append(f"twin added: {stem} ({blocker})")
            else:
                failures.append(
                    f"twin {stem} is new against the base and names no blocker the GLSL text "
                    f"confirms (blocker {blocker!r}; forms: {', '.join(BLOCKER_FORMS)})"
                )

    counts = {"glsl": len(glsl), "metal": len(metal), "allowlisted": len(unpaired & set(allow)),
              "shared": len(shared), "twins": len(twins),
              "compute_twin_entries": len(compute_twins & declared_compute_twins),
              "generated": generated,
              "added": added}
    return failures, counts


def twins_at_ref(root, ref):
    """The `ir_` and `c_` stems the tree at `ref` holds in both dialects."""
    root = Path(root).resolve()
    top = Path(ratchet_against._git(root, "rev-parse", "--show-toplevel").decode().strip())
    rel = root.relative_to(top.resolve()).as_posix()
    prefix = "" if rel == "." else re.escape(rel) + "/"
    stems = {}
    for path in ratchet_against.ref_files(top, ref):
        match = re.fullmatch(prefix + r"(metal/)?((?:ir_|c_)[^/]+)\.(glsl|metal)", path)
        if match and bool(match.group(1)) == (match.group(3) == "metal"):
            stems.setdefault(match.group(2), set()).add(match.group(3))
    return {stem for stem, sides in stems.items() if len(sides) == 2}


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("--shader-root", default=str(DEFAULT_ROOT))
    parser.add_argument("--allowlist", default=str(DEFAULT_ALLOWLIST))
    parser.add_argument("--against", metavar="REF",
                        help="fail a twin the ref's tree does not hold unless its blocker "
                             "is confirmed")
    parser.add_argument("--update-baseline", action="store_true",
                        help="drop stale declaration rows; never add one")
    args = parser.parse_args(argv)
    try:
        base = twins_at_ref(args.shader_root, args.against) if args.against else None
        failures, counts = audit(args.shader_root, args.allowlist, base)
    except (FileNotFoundError, ratchet_against.RefError, ValueError) as err:
        print(f"shader_parity_audit: {err}", file=sys.stderr)
        return 2
    stale = [line for line in failures
             if line.startswith("stale allowlist entry") or line.startswith("stale twins entry")]
    failures = [line for line in failures if line not in stale]
    if args.update_baseline:
        if failures:
            for line in failures:
                print(line)
            return 1
        data = json.loads(Path(args.allowlist).read_text())
        stale_entries = set()
        stale_twins = set()
        for line in stale:
            match = re.match(r"stale allowlist entry ([^:]+):([^:]+):", line)
            if match:
                stale_entries.add((match.group(1), match.group(2)))
            match = re.match(r"stale twins entry ([^:]+):", line)
            if match:
                stale_twins.add(match.group(1))
        data["entries"] = [row for row in data.get("entries", [])
                           if (row.get("side"), row.get("stem")) not in stale_entries]
        data["twins"] = [row for row in data.get("twins", [])
                         if row.get("stem") not in stale_twins]
        Path(args.allowlist).write_text(json.dumps(data, indent=2) + "\n")
        print(f"baseline updated: dropped {len(stale_entries) + len(stale_twins)} stale row(s)")
        return 0
    for line in failures + [f"notice: {line}; master tightening owns stale entries"
                            for line in stale] + counts["added"]:
        print(line)
    if failures:
        print(
            f"shader_parity_audit: {len(failures)} problem(s). Port or share the missing side, "
            "or add an entry (kind by-design, or deferred with follow_up) to "
            "engine/render/src/shaders/parity_allowlist.json."
        )
        return 1
    summary = (f"shader_parity_audit: clean, {counts['glsl']} glsl and {counts['metal']} metal "
               f"files, {counts['allowlisted']} allowlisted, {counts['shared']} shared, "
               f"{counts['twins']} twins, {counts['compute_twin_entries']} compute-twin entries, "
               f"{counts['generated']} generated")
    if base is not None:
        summary += f", {len(counts['added'])} added against {args.against}"
    print(summary)
    return 0


if __name__ == "__main__":
    sys.exit(main())
