#!/usr/bin/env python3
"""Ban the C++ features gcc 13 accepts and Apple clang rejects.

Linux is the only host with CI, so a feature that compiles on the Linux
compiler and fails on macOS is green on every check a pull request sees and
breaks the macOS build after merge. `docs/design/cpp-feature-matrix.md`
section 4a lists them; `scripts/cpp_portability_traps.json` is that list as
data, and this lint reads nothing else for what to find. There is no baseline:
the tree has no use of any of them, so every finding fails.

A detection is one of three kinds:

  header         an `#include` directive naming the header
  tokens         a token sequence in code (`views :: chunk` matches
                 `std::views::chunk` and `std::ranges::views::chunk`, not
                 `views::chunk_by`)
  constant_math  a call of a namespaced math function in a constant
                 evaluation: a `constexpr` / `constinit` variable's
                 initializer or a `static_assert` condition. The same call in
                 runtime code, in a `constexpr` function's body, after
                 `if constexpr`, or inside a lambda body in an initializer is
                 not constant-evaluated there and does not fire.

Population: git-tracked files under the data file's scope roots with its
C/C++/Objective-C++ extensions, minus every path with a `third_party`
component. Comments and string, character and raw-string literals are blanked
first (`lint_comment_refs.slash_code`), so prose naming a feature never fires.

Known limits: a lambda invoked in a constant initializer
(`constexpr auto k = [] { return std::sqrt(2.0f); }();`), a constant
evaluation reached through a call of the project's own `constexpr` function,
and a namespace alias (`namespace rv = std::views;`) are not followed; a
`constexpr` function declaration without a body reads like a parenthesised
initializer, so a math call in its default argument fires.

Exit 0: no finding. Exit 1: at least one, printed as `file:line: feature`.
Exit 2: the data file is invalid, the scope holds no file, or `--against`'s
ref cannot be read.

`--against <ref>` also scans `ref`'s tree with the current data and reports
only what this tree introduced: a (file, feature) pair whose occurrence count
rose. The run exits 1 only on an introduced finding.
"""
import argparse
import bisect
import json
import re
import subprocess
import sys
from pathlib import Path

import ratchet_against
from lint_comment_refs import slash_code

REPO = Path(__file__).resolve().parents[1]
DATA = Path(__file__).resolve().with_name("cpp_portability_traps.json")
DETECTION_KINDS = ("header", "tokens", "constant_math")

TOKEN_RE = re.compile(r"[A-Za-z_]\w*|\d[\w.']*|::|->|\S")
IDENT_RE = re.compile(r"[A-Za-z_]\w*")
INCLUDE_RE = re.compile(r"[ \t]*#[ \t]*include\b")
HEADER_RE = re.compile(r"#\s*include\s*[<\"]\s*([^>\"\s]+)\s*[>\"]")
OPENERS = {"(": ")", "[": "]", "{": "}"}
CLOSERS = set(OPENERS.values())
# Operators whose parenthesised operand is part of a declarator's type, not a
# parameter list: `constexpr decltype(x) k = ...`.
TYPE_OPERATORS = {"decltype", "sizeof", "alignof", "alignas", "noexcept", "typeof"}


class DataError(Exception):
    """The data file is missing, unparsable, or breaks its schema."""


class Traps:
    """The data file, validated and indexed for scanning."""

    def __init__(self, data):
        if not isinstance(data, dict):
            raise DataError("top level must be an object")
        scope = data.get("scope")
        if not isinstance(scope, dict):
            raise DataError("`scope` must be an object")
        self.roots = _strings(scope.get("roots"), "scope.roots")
        self.extensions = set(_strings(scope.get("extensions"), "scope.extensions"))
        self.excluded = _string(scope.get("excluded_component"), "scope.excluded_component")
        features = data.get("features")
        if not isinstance(features, list) or not features:
            raise DataError("`features` must be a non-empty list")
        self.names = []
        self.headers = {}
        self.sequences = {}
        self.math = {}
        for i, feature in enumerate(features):
            where = f"features[{i}]"
            if not isinstance(feature, dict):
                raise DataError(f"{where} must be an object")
            name = _string(feature.get("name"), f"{where}.name")
            if name in self.names:
                raise DataError(f"{where}: duplicate name {name!r}")
            self.names.append(name)
            _strings(feature.get("fails_on"), f"{where}.fails_on")
            detect = feature.get("detect")
            if not isinstance(detect, list) or not detect:
                raise DataError(f"{where}.detect must be a non-empty list")
            for j, alt in enumerate(detect):
                self._index(alt, name, f"{where}.detect[{j}]")
        self.namespaces = set()
        if self.math:
            self.namespaces = set(_strings(data.get("constant_math_namespaces"),
                                           "constant_math_namespaces"))

    def _index(self, alt, name, where):
        if not isinstance(alt, dict) or len(alt) != 1 or next(iter(alt)) not in DETECTION_KINDS:
            raise DataError(f"{where} must be an object with exactly one of {DETECTION_KINDS}")
        kind, value = next(iter(alt.items()))
        if kind == "header":
            header = _string(value, where)
            if not re.fullmatch(r"[\w./]+", header):
                raise DataError(f"{where}: header {header!r} is not a bare header name")
            self.headers[header] = name
        elif kind == "tokens":
            seq = tuple(_string(value, where).split())
            if [m.group() for m in TOKEN_RE.finditer(" ".join(seq))] != list(seq):
                raise DataError(f"{where}: {value!r} is not a space-separated token sequence")
            self.sequences.setdefault(seq[0], []).append((seq, name))
        else:
            for fn in _strings(value, where):
                if not IDENT_RE.fullmatch(fn):
                    raise DataError(f"{where}: {fn!r} is not an identifier")
                self.math[fn] = name

    def covers(self, rel):
        parts = rel.split("/")
        return (rel.startswith(tuple(self.roots)) and self.excluded not in parts[:-1]
                and Path(rel).suffix in self.extensions)


def _string(value, where):
    if not isinstance(value, str) or not value.strip():
        raise DataError(f"`{where}` must be a non-empty string")
    return value


def _strings(value, where):
    if not isinstance(value, list) or not value:
        raise DataError(f"`{where}` must be a non-empty list of strings")
    return [_string(v, f"{where}[]") for v in value]


def load_traps(path=DATA):
    try:
        data = json.loads(Path(path).read_text())
    except (OSError, ValueError) as e:
        raise DataError(f"cannot read {path}: {e}") from e
    return Traps(data)


def _match_close(toks, k):
    """Index of the bracket closing the opener at toks[k]; the last token's
    index when it is never closed."""
    depth = 0
    for i in range(k, len(toks)):
        t = toks[i][0]
        if t in OPENERS:
            depth += 1
        elif t in CLOSERS:
            depth -= 1
            if depth == 0:
                return i
    return len(toks) - 1


def _statement_end(toks, k):
    """Index of the `;` ending the statement that continues at toks[k], or of
    the closer of a bracket the statement sits inside."""
    i = k
    while i < len(toks):
        t = toks[i][0]
        if t in OPENERS:
            i = _match_close(toks, i) + 1
            continue
        if t == ";" or t in CLOSERS:
            return i
        i += 1
    return len(toks)


def _initializer(toks, j):
    """`(start, end)` token span of the initializer of the variable declared
    after a `constexpr` / `constinit` at toks[j - 1], or None when the
    declaration is a function, an operator, or has no initializer."""
    k = j
    while k < len(toks):
        t = toks[k][0]
        if t == "operator" or t == ";" or t in CLOSERS:
            return None
        if t in TYPE_OPERATORS and k + 1 < len(toks) and toks[k + 1][0] == "(":
            k = _match_close(toks, k + 1) + 1
            continue
        if t == "[":
            k = _match_close(toks, k) + 1
            continue
        if t in ("=", "{", "("):
            if k == j:
                return None
            if t == "=":
                return k + 1, _statement_end(toks, k + 1)
            close = _match_close(toks, k)
            if t == "(" and (close + 1 >= len(toks) or toks[close + 1][0] not in (";", ",")):
                return None
            return k + 1, close
        k += 1
    return None


def constant_spans(toks):
    """Token spans evaluated as constant expressions: `constexpr` and
    `constinit` variable initializers and `static_assert` arguments."""
    spans = []
    for i, (t, _) in enumerate(toks):
        if t == "static_assert" and i + 1 < len(toks) and toks[i + 1][0] == "(":
            spans.append((i + 2, _match_close(toks, i + 1)))
        elif t in ("constexpr", "constinit"):
            # `() constexpr` specifies a lambda or function, whose body runs
            # later. (`if constexpr (` needs no case: a declaration names
            # something before its first bracket.)
            if i and toks[i - 1][0] == ")":
                continue
            span = _initializer(toks, i + 1)
            if span:
                spans.append(span)
    return spans


def _lambda_bodies(toks, start, end):
    """Token indices inside lambda bodies within [start, end): a lambda is
    defined in an initializer, not run by it."""
    hidden = set()
    i = start
    while i < end:
        if toks[i][0] == "[" and (i == start or _opens_expression(toks[i - 1][0])):
            k = _match_close(toks, i) + 1
            while k < end and toks[k][0] not in ("{", ";", ",", ")", "}"):
                k = _match_close(toks, k) + 1 if toks[k][0] in ("(", "[") else k + 1
            if k < end and toks[k][0] == "{":
                close = _match_close(toks, k)
                hidden.update(range(k, close + 1))
                i = close + 1
                continue
        i += 1
    return hidden


def _opens_expression(prev):
    """Whether a `[` after token `prev` starts a lambda rather than a
    subscript, which follows an operand."""
    return not (prev[0].isalnum() or prev[0] == "_" or prev in (")", "]", "}", ">"))


class Scanner:
    def __init__(self, traps):
        self.traps = traps

    def scan_text(self, text):
        """Findings as sorted `(line, feature, matched text)`."""
        code = slash_code(text)
        starts = [0] + [m.end() for m in re.finditer("\n", code)]

        def line_of(pos):
            return bisect.bisect_right(starts, pos)

        found = set()
        raw_lines = text.split("\n")
        for n, line in enumerate(code.split("\n"), 1):
            if INCLUDE_RE.match(line):
                m = HEADER_RE.search(raw_lines[n - 1])
                if m and m.group(1) in self.traps.headers:
                    found.add((n, self.traps.headers[m.group(1)], f"<{m.group(1)}>"))

        toks = [(m.group(), m.start()) for m in TOKEN_RE.finditer(code)]
        for i, (t, pos) in enumerate(toks):
            for seq, feature in self.traps.sequences.get(t, ()):
                if tuple(x for x, _ in toks[i:i + len(seq)]) == seq:
                    found.add((line_of(pos), feature, "".join(seq)))

        if self.traps.math:
            for start, end in constant_spans(toks):
                hidden = _lambda_bodies(toks, start, end)
                for i in range(start, min(end, len(toks) - 3)):
                    ns, sep, fn, call = (x for x, _ in toks[i:i + 4])
                    if (ns in self.traps.namespaces and sep == "::" and fn in self.traps.math
                            and call in ("(", "<") and i not in hidden
                            and (i == 0 or toks[i - 1][0] != "::")):
                        found.add((line_of(toks[i][1]), self.traps.math[fn],
                                   f"{ns}::{fn} in a constant evaluation"))
        return sorted(found)


def tracked_files(root):
    out = subprocess.run(["git", "-C", str(root), "ls-files", "-z"],
                         capture_output=True, text=True, check=True).stdout
    return [p for p in out.split("\0") if p]


def scan_tree(root, scanner):
    """`(files scanned, {rel: findings})` for the working tree's tracked
    files."""
    files = [rel for rel in tracked_files(root) if scanner.traps.covers(rel)]
    results = {}
    for rel in files:
        try:
            text = (Path(root) / rel).read_text(errors="replace")
        except OSError:
            continue
        hits = scanner.scan_text(text)
        if hits:
            results[rel] = hits
    return len(files), results


def scan_ref(root, ref, scanner):
    """`(files scanned, {rel: findings})` for `ref`'s tree."""
    files = {rel: oid for rel, oid in ratchet_against.ref_files(root, ref).items()
             if scanner.traps.covers(rel)}
    blobs = ratchet_against.read_blobs(root, files.values())
    results = {}
    for rel, oid in files.items():
        hits = scanner.scan_text(ratchet_against.decode(blobs[oid]))
        if hits:
            results[rel] = hits
    return len(files), results


def _counts(results):
    counts = {}
    for rel, hits in results.items():
        for _, feature, _ in hits:
            counts[(rel, feature)] = counts.get((rel, feature), 0) + 1
    return counts


def print_findings(results, keys=None):
    for rel in sorted(results):
        for line, feature, what in results[rel]:
            if keys is None or (rel, feature) in keys:
                print(f"{rel}:{line}: {feature} ({what})")


def main(argv):
    ap = argparse.ArgumentParser(description=__doc__.split("\n", 1)[0])
    ap.add_argument("--against", metavar="REF",
                    help="report and fail only on findings this tree introduced relative "
                         "to REF's tree")
    ap.add_argument("--root", default=str(REPO), help=argparse.SUPPRESS)
    ap.add_argument("--data", default=str(DATA), help=argparse.SUPPRESS)
    args = ap.parse_args(argv)
    try:
        scanner = Scanner(load_traps(args.data))
    except DataError as e:
        print(f"invalid data file: {e}", file=sys.stderr)
        return 2
    total, results = scan_tree(args.root, scanner)
    print(f"cpp-portability: scanned {total} file(s) for "
          f"{len(scanner.traps.names)} feature(s)")
    if total == 0:
        print("no file in scope: the population is empty, which is never a pass",
              file=sys.stderr)
        return 2

    if args.against:
        try:
            base_total, base = scan_ref(args.root, args.against, scanner)
        except ratchet_against.RefError as e:
            print(f"cannot measure {args.against}: {e}", file=sys.stderr)
            return 2
        print(f"cpp-portability: scanned {base_total} file(s) at {args.against}")
        introduced, inherited = ratchet_against.split(
            {key: (n, 0) for key, n in _counts(results).items()},
            {key: (n, 0) for key, n in _counts(base).items()})
        if inherited:
            print(f"{len(inherited)} inherited (file, feature) pair(s) already on "
                  f"{args.against}, not reported", file=sys.stderr)
        if not introduced:
            return 0
        print("introduced:")
        print_findings(results, set(introduced))
        _advise(len(introduced))
        return 1

    if not results:
        return 0
    print_findings(results)
    _advise(sum(len(h) for h in results.values()))
    return 1


def _advise(n):
    print(f"\n{n} use(s) of a C++ feature that gcc 13 accepts and Apple clang "
          "rejects: the macOS build breaks after merge. Use a portable "
          "alternative (docs/design/cpp-feature-matrix.md section 4a).",
          file=sys.stderr)


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
