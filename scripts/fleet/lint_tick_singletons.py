#!/usr/bin/env python3
"""Ratchet: a prefab system's `tick` / `endTick` may not gain a call to a
helper that hides an `IREntity::singleton*<...>` or `findSingleton<...>` lookup.

`.claude/rules/cpp-ecs-smells.md` bans the singleton family inside `tick` and
`endTick` (resolve it once in `beginTick` and cache it) and detects the
literal `(singleton(OrNull|Entity|EntityOrNull)?|findSingleton)<` spelling.
Prefab headers wrap that call in one-line accessors
(`IRPrefab::Layout::getLayout`), which the regex cannot see, so a per-entity
singleton lookup behind a wrapper passes review. This lint follows the
wrappers.

Population: tracked `*.hpp` files under `engine/prefabs/`.

- A *direct wrapper* is a function whose whole body is one `return`
  statement whose expression contains `IREntity::singleton`,
  `singletonOrNull`, `singletonEntity`, `singletonEntityOrNull` or
  `findSingleton` followed by `<`. The expression may go on past the call
  (`...().theme_`) but holds no brace, so a `create()` returning
  `createSystem(..., [] { ... })` is not a wrapper.
- A *forwarding wrapper* is a function whose whole body is one `return`
  statement calling a direct wrapper (`getNode` returning
  `getLayout().nodes_[idx]`). Exactly one forwarding layer is followed; a
  deeper or multi-statement helper is an unbounded call-graph question and
  stays out of scope.
- A *site* is a call that resolves to a wrapper from inside a `tick` or
  `endTick` member function body in a `system_*.hpp` header. `beginTick` and
  every other method are not scanned. Two calls in one body are two sites.

Wrappers are identified by their namespace- and class-qualified name plus
their arity range, so two helpers named `state` in different namespaces, or
two overloads of one name with different arities, never collide. A call
resolves by C++-style outward lookup from the calling body's scopes, plus
the header's `using namespace` directives, namespace aliases and
`using`-declarations (taken file-wide). Comments, string and character
literals and preprocessor lines are masked before anything is parsed, so a
commented example creates neither a wrapper nor a call.

The baseline (`lint_tick_singletons_baseline.json`) holds, per system header,
the number of sites it may carry (`count`) and which they are (`sites`, a
`<system>::<tick> -> <wrapper>` string to its multiplicity). A header absent
from it has a budget of 0.

Exit 0: every system header is at its budget; stale entries are notices for the
master-side tightener. Exit 1: a header is above its budget (each site prints
as `path:line: System<X>::tick calls W`, with `via` naming the direct wrapper
behind a forwarding one). Exit 2: the scan found no wrapper or no system header
(it read nothing, so a pass would mean nothing), or the `--against` ref cannot
be read.

`--update-baseline` rewrites entries at or below the current count and drops
cleared ones; it refuses (exit 1) to raise an entry or add a new nonzero one.
The master-side ratchet job owns that update. A deliberate raise requires the
repository owner's `human:baseline-raise` label.

`--against <ref>` also scans `ref`'s tree against the baseline committed at
`ref` and splits the over-budget headers with `ratchet_against.split` into
the ones this tree introduced and the ones it inherited. The run exits 1 only
on an introduced finding.

Every run prints how many headers, wrappers and system headers it read.
"""

import argparse
import json
import re
import subprocess
import sys
from collections import Counter, namedtuple
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import ratchet_against  # noqa: E402

REPO = Path(__file__).resolve().parents[2]
BASELINE = Path(__file__).resolve().with_name("lint_tick_singletons_baseline.json")
SCAN_ROOT = "engine/prefabs/"
TICK_NAMES = ("tick", "endTick")

SINGLETON_RE = re.compile(
    r"\bIREntity\s*::\s*(?:singleton(?:OrNull|Entity|EntityOrNull)?|findSingleton)\s*<"
)
RETURN_BODY_RE = re.compile(r"\s*return\b(.*);\s*", re.DOTALL)
CALL_RE = re.compile(r"(?<![\w.:])(?<!->)((?:\w+\s*::\s*)*)(\w+)\s*\(")
USING_NS_RE = re.compile(r"\busing\s+namespace\s+((?:\w+\s*::\s*)*\w+)\s*;")
NS_ALIAS_RE = re.compile(r"\bnamespace\s+(\w+)\s*=\s*((?:\w+\s*::\s*)*\w+)\s*;")
USING_DECL_RE = re.compile(r"\busing\s+((?:\w+\s*::\s*)+)(\w+)\s*;")
NAMESPACE_RE = re.compile(r"(?:inline\s+)?namespace\s*((?:\w+\s*::\s*)*\w+)?")
ACCESS_RE = re.compile(r"^(?:(?:public|private|protected)\s*:(?!:)\s*)+")
TRAILING_QUAL_RE = re.compile(
    r"(?:\s+|(?<=\)))(?:const|noexcept|override|final|mutable|volatile|&&|&)\s*$"
)
NAME_BEFORE_PAREN_RE = re.compile(
    r"((?:[A-Za-z_]\w*(?:\s*<[^<>()]*>)?\s*::\s*)*~?[A-Za-z_]\w*)\s*$"
)
CLOSE = {"(": ")", "[": "]", "{": "}"}
RAW_STRING_RE = re.compile(r'([^()\\\s"]{0,16})\(')
RAW_PREFIX_RE = re.compile(r"(?<![\w])(?:u8|[uUL])?R$")

Function = namedtuple("Function", "name scopes classes params body start line")
Wrapper = namedtuple("Wrapper", "qualname min_arity max_arity path line via")
Site = namedtuple("Site", "path line system tick wrapper via")


def mask(text):
    """`text` with comments, string and character literals and preprocessor
    lines blanked to spaces; newlines and every other character keep their
    offset, so braces and line numbers survive."""
    out = list(text)
    n, i = len(text), 0

    def blank(a, b):
        for k in range(a, b):
            if out[k] != "\n":
                out[k] = " "

    line_start = True
    while i < n:
        c = text[i]
        if line_start and c == "#":
            j = i
            while j < n and text[j] != "\n":
                if text[j] == "\\" and j + 1 < n and text[j + 1] == "\n":
                    j += 1
                elif text.startswith("/*", j):
                    end = text.find("*/", j + 2)
                    j = n - 1 if end < 0 else end + 1
                j += 1
            blank(i, j)
            i = j
            continue
        if c == "\n":
            line_start = True
            i += 1
            continue
        if not c.isspace():
            line_start = False
        if text.startswith("//", i):
            j = text.find("\n", i)
            j = n if j < 0 else j
            blank(i, j)
            i = j
        elif text.startswith("/*", i):
            j = text.find("*/", i + 2)
            j = n if j < 0 else j + 2
            blank(i, j)
            i = j
        elif c == '"':
            raw = RAW_STRING_RE.match(text, i + 1)
            if raw and RAW_PREFIX_RE.search(text, max(0, i - 4), i):
                end = text.find(")" + raw.group(1) + '"', raw.end())
                j = n if end < 0 else end + len(raw.group(1)) + 2
            else:
                j = _literal_end(text, i, '"')
            blank(i, j)
            i = j
        elif c == "'":
            k = i
            while k > 0 and (text[k - 1].isalnum() or text[k - 1] == "_"):
                k -= 1
            if text[k:i] in ("", "L", "u", "U", "u8"):
                j = _literal_end(text, i, "'")
                blank(i, j)
                i = j
            else:
                i += 1  # digit separator: 1'000
        else:
            i += 1
    return "".join(out)


def _literal_end(text, i, quote):
    j = i + 1
    while j < len(text) and text[j] != quote and text[j] != "\n":
        j += 2 if text[j] == "\\" else 1
    return min(j + 1, len(text))


def match_close(text, i):
    """Index of the bracket closing the one at `i` (masked text)."""
    stack = [CLOSE[text[i]]]
    j = i + 1
    while j < len(text):
        c = text[j]
        if c in CLOSE:
            stack.append(CLOSE[c])
        elif c in ")]}":
            if c == stack[-1]:
                stack.pop()
                if not stack:
                    return j
            elif c == "}" and "}" in stack:
                while stack and stack[-1] != "}":
                    stack.pop()
                stack.pop()
                if not stack:
                    return j
        j += 1
    return len(text) - 1


def top_level(text):
    """`text` with every bracketed group's contents blanked, brackets kept."""
    out, depth = [], 0
    for c in text:
        if c in "([{":
            out.append(c if depth == 0 else " ")
            depth += 1
        elif c in ")]}":
            depth = max(depth - 1, 0)
            out.append(c if depth == 0 else " ")
        else:
            out.append(c if depth == 0 else " ")
    return "".join(out)


def split_args(text):
    """Top-level comma-separated pieces of `text` (a parameter or argument
    list without its parentheses); angle brackets count as nesting."""
    pieces, depth, angle, cur = [], 0, 0, []
    for c in text:
        if c in "([{":
            depth += 1
        elif c in ")]}":
            depth -= 1
        elif c == "<" and depth == 0:
            angle += 1
        elif c == ">" and depth == 0 and angle:
            angle -= 1
        if c == "," and depth == 0 and angle == 0:
            pieces.append("".join(cur))
            cur = []
        else:
            cur.append(c)
    pieces.append("".join(cur))
    return [p.strip() for p in pieces] if any(p.strip() for p in pieces) else []


def arity_range(params):
    parts = split_args(params)
    if parts == ["void"]:
        return 0, 0
    if parts and parts[-1].endswith("..."):
        return len(parts) - 1, float("inf")
    required = sum(1 for p in parts if "=" not in top_level(p))
    return required, len(parts)


def qual(text):
    return tuple(s for s in re.split(r"\s*::\s*", text.strip()) if s)


def classify(header):
    """`(kind, name, params)` for the text in front of a `{` at namespace or
    class scope: `namespace`, `class`, `function` (name may be None for a
    lambda) or `other` (a brace initializer, an enum body)."""
    h = " ".join(header.split())
    h = ACCESS_RE.sub("", h)
    h = re.sub(r"\[\[[^\]]*\]\]", "", h).strip()
    m = NAMESPACE_RE.fullmatch(h)
    if m:
        return "namespace", qual(m.group(1) or ""), None
    if h == "extern":
        return "namespace", (), None
    flat = top_level(h)
    colon = re.search(r"\)[^()]*?(?<!:):(?!:)", flat)
    if colon:  # constructor initializer list
        h, flat = h[: colon.start() + 1], flat[: colon.start() + 1]
    arrow = re.search(r"\)\s*->", flat)
    if arrow:
        h, flat = h[: arrow.start() + 1], flat[: arrow.start() + 1]
    while True:
        h2 = TRAILING_QUAL_RE.sub("", h).rstrip()
        h2 = re.sub(r"\bnoexcept\s*\([^()]*\)\s*$", "", h2).rstrip()
        if h2 == h:
            break
        h = h2
    flat = top_level(h)
    if h.endswith(")"):
        open_at = flat.rindex("(")
        name = NAME_BEFORE_PAREN_RE.search(h[:open_at])
        if not name or re.search(r"\b(?:struct|class|union|enum)\s*$", h[:open_at]):
            return "function", None, None
        return "function", qual(name.group(1)), h[open_at + 1 : -1]
    if re.search(r"\benum\b", flat) or "=" in flat:
        return "other", None, None
    m = re.search(
        r"\b(?:struct|class|union)\s+(?:alignas\s*\([^()]*\)\s*)?"
        r"([A-Za-z_][\w:]*(?:\s*<.*?>)?)",
        h,
    )
    if m:
        return "class", (re.sub(r"\s+", "", m.group(1)),), None
    return "other", None, None


def parse_functions(masked):
    """Every function body defined at namespace or class scope, with the
    namespace and class scopes around it. A body is taken whole: lambdas and
    local classes inside it belong to it."""
    funcs, scopes, kinds = [], [], []
    i, seg = 0, 0
    n = len(masked)
    while i < n:
        c = masked[i]
        if c == ";":
            seg = i + 1
        elif c == "(" or c == "[":
            i = match_close(masked, i)
        elif c == "{":
            kind, name, params = classify(masked[seg:i])
            if kind in ("namespace", "class"):
                scopes.append(name)
                kinds.append(kind)
                seg = i + 1
            else:
                end = match_close(masked, i)
                if kind == "function":
                    if name:
                        outer = tuple(s for scope in scopes for s in scope)
                        classes = tuple(
                            s for scope, k in zip(scopes, kinds) if k == "class" for s in scope
                        )
                        funcs.append(
                            Function(
                                name[-1],
                                outer + name[:-1],
                                classes + name[:-1],
                                params,
                                masked[i + 1 : end],
                                i + 1,
                                masked.count("\n", 0, i) + 1,
                            )
                        )
                    seg = end + 1
                i = end
        elif c == "}":
            if scopes:
                scopes.pop()
                kinds.pop()
            seg = i + 1
        i += 1
    return funcs


class Header:
    """One parsed header: its functions and the lookup aids it declares."""

    def __init__(self, path, text):
        self.path = path
        self.masked = mask(text)
        self.functions = parse_functions(self.masked)
        self.usings = [qual(m.group(1)) for m in USING_NS_RE.finditer(self.masked)]
        self.aliases = {m.group(1): qual(m.group(2)) for m in NS_ALIAS_RE.finditer(self.masked)}
        self.using_decls = {
            m.group(2): qual(m.group(1)) + (m.group(2),)
            for m in USING_DECL_RE.finditer(self.masked)
        }

    def calls(self, fn, wrappers):
        """`(offset in body, wrapper)` for every call in `fn`'s body that
        resolves to one of `wrappers` (`{short name: [Wrapper]}`)."""
        body = re.sub(r"(?<![\w:])::(?=\s*\w)", "  ", fn.body)
        found = []
        for m in CALL_RE.finditer(body):
            name = m.group(2)
            if name not in wrappers:
                continue
            args = split_args(body[m.end() : match_close(body, m.end() - 1)])
            w = self.resolve(qual(m.group(1)), name, len(args), fn.scopes, wrappers[name])
            if w:
                found.append((m.start(2), w))
        return found

    def resolve(self, qualifier, name, arity, scopes, candidates):
        if qualifier and qualifier[0] in self.aliases:
            qualifier = self.aliases[qualifier[0]] + qualifier[1:]
        tried = []
        if not qualifier and name in self.using_decls:
            tried.append(self.using_decls[name])
        prefixes = [scopes[:k] for k in range(len(scopes), -1, -1)]
        tried += [p + qualifier + (name,) for p in prefixes]
        tried += [p + u + qualifier + (name,) for u in self.usings for p in prefixes]
        for full in tried:
            for w in candidates:
                if w.qualname == full and w.min_arity <= arity <= w.max_arity:
                    return w
        return None


def by_name(wrappers):
    index = {}
    for w in wrappers:
        index.setdefault(w.qualname[-1], []).append(w)
    return index


def single_return(body):
    m = RETURN_BODY_RE.fullmatch(body)
    if not m or ";" in top_level(m.group(1)) or "{" in m.group(1):
        return None
    return m.group(1)


def discover(headers):
    """Direct wrappers, then one layer of forwarding wrappers over them."""
    direct = []
    for h in headers:
        for fn in h.functions:
            expr = single_return(fn.body)
            if expr is not None and SINGLETON_RE.search(expr):
                lo, hi = arity_range(fn.params)
                direct.append(Wrapper(fn.scopes + (fn.name,), lo, hi, h.path, fn.line, None))
    index, known = by_name(direct), {w.qualname for w in direct}
    forwarding = []
    for h in headers:
        for fn in h.functions:
            if fn.scopes + (fn.name,) in known or single_return(fn.body) is None:
                continue
            hits = h.calls(fn, index)
            if hits:
                lo, hi = arity_range(fn.params)
                forwarding.append(
                    Wrapper(fn.scopes + (fn.name,), lo, hi, h.path, fn.line, hits[0][1].qualname)
                )
    return direct, forwarding


def is_system_header(rel):
    return rel.startswith(SCAN_ROOT) and Path(rel).name.startswith("system_")


def scan(texts):
    """`(sites, stats)` for `{path: text}`, the population's headers."""
    headers = [Header(rel, text) for rel, text in sorted(texts.items())]
    direct, forwarding = discover(headers)
    index = by_name(direct + forwarding)
    sites, ticks = [], 0
    systems = [h for h in headers if is_system_header(h.path)]
    for h in systems:
        for fn in h.functions:
            if fn.name not in TICK_NAMES or not fn.classes:
                continue
            ticks += 1
            for offset, w in h.calls(fn, index):
                line = h.masked.count("\n", 0, fn.start + offset) + 1
                sites.append(
                    Site(
                        h.path,
                        line,
                        "::".join(fn.classes),
                        fn.name,
                        "::".join(w.qualname),
                        w.via and "::".join(w.via),
                    )
                )
    stats = {
        "headers": len(headers),
        "direct": len(direct),
        "direct_headers": len({w.path for w in direct}),
        "forwarding": len(forwarding),
        "systems": len(systems),
        "ticks": ticks,
    }
    return sites, stats


def site_key(site):
    return f"{site.system}::{site.tick} -> {site.wrapper}"


def tally(sites):
    """`{path: {"count": N, "sites": {key: multiplicity}}}`."""
    out = {}
    for s in sites:
        entry = out.setdefault(s.path, {"count": 0, "sites": Counter()})
        entry["count"] += 1
        entry["sites"][site_key(s)] += 1
    return {
        rel: {"count": e["count"], "sites": dict(sorted(e["sites"].items()))}
        for rel, e in sorted(out.items())
    }


def tracked_texts():
    out = subprocess.run(
        ["git", "-C", str(REPO), "ls-files", "-z", "--", SCAN_ROOT],
        capture_output=True,
        text=True,
        check=True,
    ).stdout
    texts = {}
    for rel in out.split("\0"):
        path = REPO / rel
        if rel.endswith(".hpp") and path.is_file() and not path.is_symlink():
            texts[rel] = path.read_text(errors="replace")
    return texts


def scan_tree():
    return scan(tracked_texts())


def scan_ref(ref):
    """`(sites, stats, baseline)` for `ref`'s tree and the baseline committed
    there."""
    files = {
        rel: oid
        for rel, oid in ratchet_against.ref_files(REPO, ref).items()
        if rel.startswith(SCAN_ROOT) and rel.endswith(".hpp")
    }
    blobs = ratchet_against.read_blobs(REPO, files.values())
    sites, stats = scan({rel: ratchet_against.decode(blobs[oid]) for rel, oid in files.items()})
    text = ratchet_against.ref_text(REPO, ref, BASELINE.relative_to(REPO).as_posix())
    return sites, stats, json.loads(text) if text is not None else {}


def load_baseline(path=None):
    path = BASELINE if path is None else path
    return json.loads(path.read_text()) if path.exists() else {}


def write_baseline(sites, path=None):
    path = BASELINE if path is None else path
    path.write_text(json.dumps(tally(sites) if isinstance(sites, list) else sites, indent=1) + "\n")


def budgets(baseline):
    return {rel: int(entry["count"]) for rel, entry in baseline.items()}


def measure(sites, baseline):
    """`{path: (count, budget)}` over every header with a site or an entry."""
    counts = Counter(s.path for s in sites)
    budget = budgets(baseline)
    return {rel: (counts.get(rel, 0), budget.get(rel, 0)) for rel in set(counts) | set(budget)}


def stale(measured):
    return sorted(rel for rel, (count, budget) in measured.items() if budget > count)


def describe(site):
    via = f" (via {site.via})" if site.via else ""
    return f"{site.path}:{site.line}: {site.system}::{site.tick} calls {site.wrapper}{via}"


def print_stats(stats, sites):
    print(
        f"read {stats['headers']} header(s) under {SCAN_ROOT}: {stats['direct']} direct "
        f"wrapper(s) in {stats['direct_headers']} header(s), {stats['forwarding']} "
        f"forwarding wrapper(s); {stats['systems']} system header(s), {stats['ticks']} "
        f"tick/endTick bod(ies); {len(sites)} wrapper call(s) in "
        f"{len({s.path for s in sites})} system header(s)"
    )


def report(over, stale_paths, sites, measured, heading=None):
    if heading:
        print(heading)
    for rel in over:
        count, budget = measured[rel]
        print(f"{rel}: {count} wrapper call(s) in tick/endTick, budget {budget}")
        for s in sites:
            if s.path == rel:
                print(f"  {describe(s)}")
    for rel in stale_paths:
        count, budget = measured[rel]
        print(f"{rel}: stale baseline entry, budget {budget} but {count} call(s) found")


FIX_HINT = (
    "Resolve the singleton once in beginTick and cache it "
    "(.claude/rules/cpp-ecs-smells.md); a cleared site is recorded by running "
    "`python3 scripts/fleet/lint_tick_singletons.py --update-baseline` in the "
    "same change."
)


def main(argv):
    ap = argparse.ArgumentParser(description=__doc__.split("\n", 1)[0])
    ap.add_argument(
        "--update-baseline",
        action="store_true",
        help="lower or drop entries to match the tree; never raises or adds one",
    )
    ap.add_argument(
        "--against",
        metavar="REF",
        help="split findings into those introduced relative to REF's tree and "
        "those inherited from it; exit 1 only on an introduced one",
    )
    args = ap.parse_args(argv)
    if args.against and args.update_baseline:
        ap.error("--against does not combine with --update-baseline")

    sites, stats = scan_tree()
    print_stats(stats, sites)
    if not stats["direct"] or not stats["systems"]:
        print(
            f"empty population: no wrapper or no system header under {SCAN_ROOT}; "
            "the scan read nothing, so a pass would mean nothing",
            file=sys.stderr,
        )
        return 2
    baseline = load_baseline()
    measured = measure(sites, baseline)

    if args.update_baseline:
        return update(sites, baseline, measured)

    over = sorted(rel for rel, (count, budget) in measured.items() if count > budget)
    stale_paths = stale(measured)
    if args.against:
        try:
            base_sites, _, base_baseline = scan_ref(args.against)
        except ratchet_against.RefError as e:
            print(f"cannot measure {args.against}: {e}", file=sys.stderr)
            return 2
        base = measure(base_sites, base_baseline)
        introduced, inherited = ratchet_against.split(measured, base)
        base_stale = set(stale(base))
        new_stale = [rel for rel in stale_paths if rel not in base_stale]
        old_stale = [rel for rel in stale_paths if rel in base_stale]
        if introduced or inherited or stale_paths:
            report(introduced, new_stale, sites, measured, "introduced:")
            report(inherited, old_stale, sites, measured, "inherited:")
        if new_stale:
            print(
                f"\nnotice: {len(new_stale)} stale baseline entr(y/ies); master "
                "tightening will remove them"
            )
        if introduced:
            print(f"\nintroduced relative to {args.against}. {FIX_HINT}", file=sys.stderr)
            return 1
        if inherited or old_stale:
            print(f"\ninherited from {args.against}, not worsened here.", file=sys.stderr)
        else:
            print("ok: every system header at its budget")
        return 0

    if stale_paths:
        report([], stale_paths, sites, measured)
        print(
            f"notice: {len(stale_paths)} stale baseline entr(y/ies); master tightening "
            "will remove them"
        )
    if over:
        report(over, [], sites, measured)
        print(f"\n{FIX_HINT}", file=sys.stderr)
        return 1
    print(
        f"ok: every system header at its budget ({sum(budgets(baseline).values())} "
        "baselined call(s))"
    )
    return 0


def update(sites, baseline, measured):
    current = tally(sites)
    raised = sorted(rel for rel, (count, budget) in measured.items() if count > budget)
    merged = {}
    for rel, (count, _) in sorted(measured.items()):
        if rel in raised:
            if rel in baseline:
                merged[rel] = baseline[rel]
        elif count:
            merged[rel] = current[rel]
    write_baseline(merged)
    if raised:
        print("refused to raise or add a budget for:", file=sys.stderr)
        for rel in raised:
            count, budget = measured[rel]
            print(f"  {rel}: {budget} -> {count}", file=sys.stderr)
        return 1
    print(
        f"baseline updated: {len(merged)} system header(s), "
        f"{sum(e['count'] for e in merged.values())} call(s)"
    )
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
