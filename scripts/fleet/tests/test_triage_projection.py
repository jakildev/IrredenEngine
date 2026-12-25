"""Trusted untriaged fetch and the autonomous triage projection."""

import importlib.machinery
import importlib.util
import unittest
from pathlib import Path
from unittest import mock

SCOUT = Path(__file__).parent.parent / "fleet-state-scout"
if not SCOUT.is_file():
    raise SystemExit("SKIP: fleet-state-scout absent")
loader = importlib.machinery.SourceFileLoader("fleet_state_scout", str(SCOUT))
spec = importlib.util.spec_from_loader("fleet_state_scout", loader)
scout = importlib.util.module_from_spec(spec)
loader.exec_module(scout)


def issue(number, *, association="OWNER", labels=(), pull=False):
    row = {
        "number": number,
        "title": f"issue {number}",
        "labels": [{"name": label} for label in labels],
        "user": {"login": "author", "type": "User"},
        "author_association": association,
        "created_at": f"2026-12-{number:02d}T00:00:00Z",
        "updated_at": f"2026-12-{number:02d}T01:00:00Z",
    }
    if pull:
        row["pull_request"] = {}
    return row


class TrustedFetch(unittest.TestCase):
    def test_trusted_unlabeled_rows_only(self):
        rows = [
            issue(1, association="OWNER"),
            issue(2, association="MEMBER"),
            issue(3, association="COLLABORATOR"),
            issue(4, association="NONE"),
            issue(5, labels=("fleet:task",)),
            issue(6, pull=True),
        ]
        with mock.patch.object(scout, "_rest_list", return_value=rows):
            fetched = scout.fetch_untriaged("owner/repo")
        self.assertEqual([row["number"] for row in fetched], [1, 2, 3])

    def test_unreadable_fetch_fails_closed(self):
        with mock.patch.object(scout, "_rest_list", return_value=None):
            self.assertIsNone(scout.fetch_untriaged("owner/repo"))


class Projection(unittest.TestCase):
    def test_projection_and_slice_are_engine_only_and_oldest_first(self):
        engine = [
            {"number": n, "title": f"issue {n}", "labels": [],
             "createdAt": f"2026-12-{n:02d}T00:00:00Z", "updatedAt": str(n)}
            for n in range(1, 12)
        ]
        state = {"repos": {"engine": {"untriaged": engine},
                           "game": {"untriaged": [{"number": 99}]}}}
        with mock.patch.dict(scout.os.environ, {"FLEET_TRIAGE": "1"}):
            projected = scout.project_triage(state)
            sliced = scout.slice_triage(state)
        self.assertEqual([row["issue"] for row in projected], list(range(1, 12)))
        self.assertEqual([row["number"] for row in sliced["issues"]], list(range(1, 11)))
        self.assertEqual(sliced["triggers"], projected)
        self.assertNotIn(99, [row["issue"] for row in projected])

        state["repos"]["engine"]["untriaged"] = engine[10:]
        with mock.patch.dict(scout.os.environ, {"FLEET_TRIAGE": "1"}):
            remainder = scout.slice_triage(state)
        self.assertEqual([row["number"] for row in remainder["issues"]], [11])

    def test_zero_input_has_no_trigger(self):
        state = {"repos": {"engine": {"untriaged": []}}}
        with mock.patch.dict(scout.os.environ, {"FLEET_TRIAGE": "1"}):
            self.assertEqual(scout.project_triage(state), [])
            self.assertEqual(scout.slice_triage(state), {"issues": [], "triggers": []})

    def test_non_designated_host_has_no_projection_or_slice(self):
        state = {"repos": {"engine": {"untriaged": [
            {"number": 1, "title": "one", "labels": [], "updatedAt": "1"}
        ]}}}
        with mock.patch.dict(scout.os.environ, {"FLEET_TRIAGE": "0"}):
            self.assertEqual(scout.project_triage(state), [])
            self.assertEqual(scout.slice_triage(state), {"issues": [], "triggers": []})


if __name__ == "__main__":
    unittest.main(verbosity=2)
