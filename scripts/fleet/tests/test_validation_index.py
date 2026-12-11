"""The validator index names every validator its area pages hold.

docs/agents/VALIDATION.md keeps the cross-cutting rows and an area table whose
lines list, verbatim, the first-column names of the rows on each
VALIDATION-<AREA>.md page beside it. Issues and plans cite validators by that
name, so a name on a page and not in the area table is unfindable from the
index, and a name in the area table with no row is a dead citation.

A creation whose sources print their own pass/fail verdict is a harness, and a
harness no validator row names is invisible to anyone looking for what proves a
change. `unindexed_verdict_targets` fails such a target by name unless a
validator row on any page names it or `VERDICT_ALLOWLIST` excuses it.
"""

import re
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

REPO = Path(__file__).resolve().parents[3]
DOCS = REPO / "docs/agents"
INDEX = DOCS / "VALIDATION.md"
INDEX_MAX_BYTES = 12_000
CITED_HEADINGS = (
    "## Harness dependency contract",
    "## Default-off features need a positive enabled-path test",
)
# target name -> why a verdict-printing creation is not a validator.
VERDICT_ALLOWLIST = {}
# What a creation's source says when it judges itself: a `PASSED` log line, a
# `result=PASS|FAIL` assertion line, or an exit code that is the failure count.
VERDICT = re.compile(r"\bPASSED\b|\bresult=PASS\b|\breturn\s+\w*[Ff]ailCount\b")
SOURCE_SUFFIXES = (".cpp", ".hpp", ".h", ".lua")
ADD_EXECUTABLE = re.compile(r"add_executable\(\s*([A-Za-z0-9_${}]+)")
if not INDEX.is_file():
    print("SKIP: docs/agents/VALIDATION.md absent", file=sys.stderr)
    sys.exit(3)

AREA_LINK = re.compile(r"^\[([^\]]+)\]\(([^)#]+)\)$")


def cells(line):
    return [c.strip() for c in line.strip().strip("|").split("|")]


def tables(text):
    """Each markdown table as (header cells, body rows of cells)."""
    out, current = [], None
    for line in text.splitlines():
        if not line.startswith("|"):
            current = None
            continue
        if current is None:
            current = (cells(line), [])
            out.append(current)
        elif not re.fullmatch(r"\|(\s*:?-+:?\s*\|)+", line.strip()):
            current[1].append(cells(line))
    return out


def validator_names(text):
    return [row[0] for header, rows in tables(text)
            if header[:1] == ["Validator"] for row in rows]


def area_table(text):
    """{page file name: [validator names]} from the index's area table."""
    found = [rows for header, rows in tables(text) if header[:1] == ["Page"]]
    if len(found) != 1:
        raise AssertionError(f"expected one area table (header `| Page |`), found {len(found)}")
    areas = {}
    for row in found[0]:
        match = AREA_LINK.match(row[0])
        if not match or match.group(1) != match.group(2):
            raise AssertionError(f"area row's first cell is not a [page](page) link: {row[0]!r}")
        areas[match.group(2)] = [n.strip() for n in row[-1].split(";") if n.strip()]
    return areas


def tracked_files(root):
    out = subprocess.run(["git", "ls-files", "-z", "--", "creations"], cwd=root,
                         capture_output=True, text=True, check=True).stdout
    return [p for p in out.split("\0") if p]


def validator_row_text(doc_texts):
    """Every markdown table line across the validation pages, as one string."""
    return "\n".join(line for text in doc_texts for line in text.splitlines()
                     if line.startswith("|"))


def unindexed_verdict_targets(root, rel_paths, doc_texts, allowlist):
    """[(target, evidence file)] for verdict-printing creations no row names.

    A creation is the first three path parts (`creations/<kind>/<name>`). Its
    targets are its literal `add_executable` names; a verdict-printing creation
    with no literal target is reported under its directory, since nothing can
    name it.
    """
    creations = {}
    for rel in rel_paths:
        parts = Path(rel).parts
        if len(parts) >= 4 and parts[0] == "creations":
            creations.setdefault("/".join(parts[:3]), []).append(rel)
    rows = validator_row_text(doc_texts)
    missing = []
    for directory, files in sorted(creations.items()):
        evidence = next((f for f in sorted(files) if f.endswith(SOURCE_SUFFIXES)
                         and VERDICT.search((Path(root) / f).read_text(errors="replace"))), None)
        if evidence is None:
            continue
        targets = sorted({m for f in files if Path(f).name == "CMakeLists.txt"
                          for m in ADD_EXECUTABLE.findall((Path(root) / f).read_text())
                          if not m.startswith("$")}) or [directory]
        for target in targets:
            if target in allowlist or re.search(rf"\b{re.escape(target)}\b", rows):
                continue
            missing.append((target, evidence))
    return missing


class ValidationIndex(unittest.TestCase):
    def setUp(self):
        self.text = INDEX.read_text()

    def test_index_fits_its_byte_budget(self):
        size = len(self.text.encode())
        self.assertLessEqual(size, INDEX_MAX_BYTES,
                             f"VALIDATION.md is {size} bytes, budget {INDEX_MAX_BYTES}")

    def test_cited_section_headings_stay_in_the_index(self):
        for heading in CITED_HEADINGS:
            with self.subTest(heading=heading):
                self.assertEqual(re.findall(f"^{re.escape(heading)}$", self.text, re.M),
                                 [heading])

    def test_every_area_page_is_listed(self):
        pages = sorted(p.name for p in DOCS.glob("VALIDATION-*.md"))
        self.assertEqual(sorted(area_table(self.text)), pages)

    def test_area_table_names_exactly_each_pages_validators(self):
        for page, listed in area_table(self.text).items():
            path = DOCS / page
            with self.subTest(page=page):
                self.assertTrue(path.is_file(), f"area table links a missing page {page}")
                on_page = validator_names(path.read_text())
                self.assertTrue(on_page, f"{page} has no validator table")
                for name in on_page:
                    self.assertIn(name, listed,
                                  f"{page} row {name!r} is missing from the index's area table")
                for name in listed:
                    self.assertIn(name, on_page,
                                  f"area table names {name!r}, which {page} has no row for")

    def test_no_validator_name_appears_twice(self):
        names = validator_names(self.text)
        for page in area_table(self.text):
            path = DOCS / page
            if path.is_file():
                names += validator_names(path.read_text())
        duplicates = sorted({n for n in names if names.count(n) > 1})
        self.assertEqual(duplicates, [])
        listed = [n for group in area_table(self.text).values() for n in group]
        self.assertEqual(sorted({n for n in listed if listed.count(n) > 1}), [])

    def test_every_verdict_printing_creation_is_named_by_a_validator_row(self):
        texts = [p.read_text() for p in [INDEX, *sorted(DOCS.glob("VALIDATION-*.md"))]]
        missing = unindexed_verdict_targets(REPO, tracked_files(REPO), texts, VERDICT_ALLOWLIST)
        self.assertEqual(
            missing, [],
            "creations print a pass/fail verdict but no docs/agents/VALIDATION*.md row names "
            "their target; add a row or a reasoned VERDICT_ALLOWLIST entry: "
            + ", ".join(f"{t} ({f})" for t, f in missing))

    def test_allowlist_entries_carry_a_reason_and_still_apply(self):
        paths = tracked_files(REPO)
        for target, reason in VERDICT_ALLOWLIST.items():
            with self.subTest(target=target):
                self.assertTrue(reason.strip(), f"{target} is allowlisted with no reason")
                self.assertTrue(
                    any(Path(p).name == "CMakeLists.txt"
                        and target in ADD_EXECUTABLE.findall((REPO / p).read_text())
                        for p in paths),
                    f"{target} is allowlisted but no tracked creation builds it")


class VerdictFixtures(unittest.TestCase):
    """The check on planted creations: unindexed fails by name, the rest pass."""

    def check(self, docs, allowlist=None, source="  IR_LOG_INFO(\"all PASSED\");\n"):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            demo = root / "creations/demos/fixture_harness"
            demo.mkdir(parents=True)
            (demo / "CMakeLists.txt").write_text("add_executable(IRFixtureHarness main.cpp)\n")
            (demo / "main.cpp").write_text("int main() {\n" + source + "  return 0;\n}\n")
            quiet = root / "creations/demos/quiet"
            quiet.mkdir()
            (quiet / "CMakeLists.txt").write_text("add_executable(IRQuiet main.cpp)\n")
            (quiet / "main.cpp").write_text("int main() { return 0; }\n")
            paths = [p.relative_to(root).as_posix() for p in root.rglob("*") if p.is_file()]
            return unindexed_verdict_targets(root, paths, docs, allowlist or {})

    def test_unindexed_harness_fails_and_names_its_target(self):
        found = self.check(["| Other | proves | `IRElsewhere` | none |"])
        self.assertEqual([t for t, _ in found], ["IRFixtureHarness"])
        self.assertTrue(found[0][1].endswith("fixture_harness/main.cpp"))

    def test_harness_named_in_a_row_passes(self):
        self.assertEqual(self.check(["| Harness | proves | `IRFixtureHarness --x` | none |"]), [])

    def test_prose_outside_a_table_row_does_not_index_it(self):
        self.assertEqual([t for t, _ in self.check(["Run IRFixtureHarness by hand."])],
                         ["IRFixtureHarness"])

    def test_a_name_that_only_contains_the_target_does_not_index_it(self):
        self.assertEqual([t for t, _ in self.check(["| H | p | `IRFixtureHarnessExtra` | none |"])],
                         ["IRFixtureHarness"])

    def test_allowlisted_harness_passes(self):
        self.assertEqual(self.check([], {"IRFixtureHarness": "interactive tool"}), [])

    def test_each_verdict_shape_counts(self):
        for source in ('  log("result=PASS");\n', "  return failCount;\n",
                       "  return g_failCount;\n"):
            with self.subTest(source=source):
                self.assertEqual([t for t, _ in self.check([], source=source)],
                                 ["IRFixtureHarness"])
        self.assertEqual(self.check([], source="  log(\"done\");\n"), [])


if __name__ == "__main__":
    unittest.main(verbosity=2)
