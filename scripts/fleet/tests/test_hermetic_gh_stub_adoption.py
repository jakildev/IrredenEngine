"""Ratchet: every bash test suite that stubs `gh` on PATH *and* invokes a
production subject reaching `gh` through Python `subprocess` must source
lib_hermetic.sh and call hermetic_poison_gh_env — the fail-closed backstop
for the native-Windows PATHEXT bypass documented in
scripts/fleet/CLAUDE.md's native-Windows PATHEXT rule.

The affected population is derived from the tree, not hand-listed: a
production script counts as a "python-gh subject" when it contains a
`subprocess.run([...` (or Popen/call/check_output) call whose first argument
is the literal `"gh"`, and a suite counts as a "PATH stub suite" when it
writes an executable file literally named `gh` under some directory it
prepends to PATH. A suite matching both is adoption-required.

KNOWN_SUBJECTS scopes the ratchet to the subjects whose python-reached `gh`
calls resolve through `shutil.which`. Every suite that names a subject keeps
the poison-env backstop even where its python-reached code path isn't the one
under test: fleet-claim reaches `gh` from embedded Python only through
`check_blockers` and `find-stackable-blockers`, and only
`test_fleet_claim_blockers.sh` and `test_fleet_claim_stackable_live_resolve.sh`
drive those paths, so only those two ship a python `gh` stub with a `gh.bat`
twin.
"""
import re
import unittest
from pathlib import Path

FLEET_DIR = Path(__file__).resolve().parent.parent
TESTS_DIR = FLEET_DIR / "tests"

GH_SUBPROCESS_RE = re.compile(r"subprocess\.(run|Popen|call|check_output)\(\s*\[?\s*[\"']gh[\"']")
# A fixed subject launches gh through the shared resolver (fleet_github)
# instead of passing the literal "gh" to each subprocess.run — match either
# shape.
GH_RESOLVED_RE = re.compile(r"""\bfleet_github\.(?:run|argv)\(""")
SOURCED_FILE_RE = re.compile(r"""^\s*(?:source|\.)\s.*/((?:lib|test)_\w+\.sh)["']?\s*$""", re.M)
HELPER_LIBS = {"lib_assert.sh", "lib_hermetic.sh", "lib_preflight.sh"}
GH_STUB_FILE_RE = re.compile(r"""["'][^"'\n]*[/\\]gh["']""")

# Scope of this pass's actual fix. See module docstring for why this isn't
# the full tree-wide subprocess-gh census.
KNOWN_SUBJECTS = [
    "fleet-claim",
    "fleet-queue-ingest",
    "fleet-decisions",
    "fleet-queue-backfill-model-labels",
]


def _subject_text(name):
    text = (FLEET_DIR / name).read_text(encoding="utf-8", errors="replace")
    if name == "fleet-decisions":
        text += (FLEET_DIR / "fleet_gate_reader.py").read_text(
            encoding="utf-8", errors="replace"
        )
    return text


def _suite_text(path):
    """The suite's source, with that of each shared fixture or suite it sources.

    The helper libraries are left out: a suite that sources lib_hermetic.sh
    has yet to call it.
    """
    text = path.read_text(encoding="utf-8", errors="replace")
    for name in sorted(set(SOURCED_FILE_RE.findall(text)) - HELPER_LIBS):
        # A suite can write a script that sources a file only its sandbox holds.
        if (TESTS_DIR / name).is_file():
            text += (TESTS_DIR / name).read_text(encoding="utf-8", errors="replace")
    return text


def _stub_suites():
    for f in sorted(TESTS_DIR.glob("test_*.sh")):
        text = _suite_text(f)
        if GH_STUB_FILE_RE.search(text):
            yield f, text


def _affected_suites():
    affected = {}
    for f, text in _stub_suites():
        hit = [s for s in KNOWN_SUBJECTS if s in text]
        if hit:
            affected[f] = (text, hit)
    return affected


class HermeticGhStubAdoption(unittest.TestCase):
    def test_known_subjects_are_present_in_the_tree(self):
        # A guard against the population silently going empty (e.g. a
        # rename) — see fleet-rules-sweep's zero-file-scope exit-2 rationale.
        for name in KNOWN_SUBJECTS:
            path = FLEET_DIR / name
            self.assertTrue(path.is_file(), f"subject {name} not found under {FLEET_DIR}")
            text = _subject_text(name)
            reaches_gh = GH_SUBPROCESS_RE.search(text) or GH_RESOLVED_RE.search(text)
            self.assertTrue(
                reaches_gh,
                f"{name} no longer reaches gh via subprocess — "
                "narrow or drop it from KNOWN_SUBJECTS",
            )

    def test_affected_suites_adopt_lib_hermetic(self):
        affected = _affected_suites()
        self.assertGreater(
            len(affected), 0,
            "zero suites matched the PATH-stub + known-subject population — "
            "the detection heuristic likely broke, not a real all-clear",
        )
        missing = []
        for f, (text, hit_subjects) in sorted(affected.items()):
            sources_helper = "lib_hermetic.sh" in text
            calls_helper = "hermetic_poison_gh_env" in text
            if not (sources_helper and calls_helper):
                missing.append((f.name, hit_subjects, sources_helper, calls_helper))
        if missing:
            lines = [
                f"  {name}: subjects={subjects} sources_lib_hermetic={sources} "
                f"calls_poison_fn={calls}"
                for name, subjects, sources, calls in missing
            ]
            self.fail(
                "suites stub gh on PATH and invoke a known python-gh subject "
                "but do not adopt lib_hermetic.sh's poison-env backstop:\n"
                + "\n".join(lines)
            )


if __name__ == "__main__":
    unittest.main()
