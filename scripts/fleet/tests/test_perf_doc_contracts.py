"""Perf documentation keeps the host-class and grading-rule contract."""

import sys
import tempfile
import unittest
from pathlib import Path

REPO = Path(__file__).resolve().parents[3]
FLEET_TESTS_WORKFLOW = Path(".github/workflows/fleet-tests.yml")
DOCUMENT_TERMS = {
    Path("scripts/perf/README.md"): (
        "CLASS_MATCH_SCALE_FROM",
        "xeon-platinum-8573c",
    ),
    Path("docs/perf/README.md"): ("calibration-scaled",),
    Path("docs/agents/VALIDATION-PERF.md"): ("calibration-scaled",),
}

required_paths = (*DOCUMENT_TERMS, FLEET_TESTS_WORKFLOW)
missing_documents = [path for path in required_paths if not (REPO / path).is_file()]
if missing_documents:
    print(
        f"SKIP: perf documentation absent: {', '.join(map(str, missing_documents))}",
        file=sys.stderr,
    )
    sys.exit(3)


def contract_failures(root: Path) -> list[str]:
    failures = []
    for path, terms in DOCUMENT_TERMS.items():
        text = (root / path).read_text()
        failures.extend(f"{path}: missing {term}" for term in terms if term not in text)
    return failures


class PerfDocContracts(unittest.TestCase):
    def assert_missing_term(self, path: Path, term: str) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            fixture = Path(tmp)
            for document in DOCUMENT_TERMS:
                target = fixture / document
                target.parent.mkdir(parents=True, exist_ok=True)
                target.write_text((REPO / document).read_text())

            target = fixture / path
            text = target.read_text()
            self.assertIn(term, text)
            target.write_text(text.replace(term, ""))
            self.assertEqual(contract_failures(fixture), [f"{path}: missing {term}"])

    def test_repository_documents_satisfy_contract(self):
        self.assertEqual(contract_failures(REPO), [])

    def test_perf_docs_trigger_fleet_tests(self):
        workflow = (REPO / FLEET_TESTS_WORKFLOW).read_text()
        self.assertIn("- 'docs/perf/**'", workflow)

    def test_missing_class_match_table_name_fails(self):
        self.assert_missing_term(
            Path("scripts/perf/README.md"), "CLASS_MATCH_SCALE_FROM"
        )

    def test_missing_measured_host_class_fails(self):
        self.assert_missing_term(
            Path("scripts/perf/README.md"), "xeon-platinum-8573c"
        )

    def test_missing_perf_grading_rule_fails(self):
        self.assert_missing_term(Path("docs/perf/README.md"), "calibration-scaled")

    def test_missing_validation_grading_rule_fails(self):
        self.assert_missing_term(
            Path("docs/agents/VALIDATION-PERF.md"), "calibration-scaled"
        )


if __name__ == "__main__":
    unittest.main(verbosity=2)
