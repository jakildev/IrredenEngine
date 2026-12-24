"""Tests for _parse_epic_checklist() in fleet-state-scout (#1664).

The umbrella body's `## Children` checklist is the epic-steward's
membership source of truth. The parser must read every `- [ ] #N` /
`- [x] #N` row (first ref per row wins, bold-wrapped refs included)
and ignore everything else — a stray `#N` in prose adopted as a child
would corrupt rollup/closeout for the whole epic.
"""
import importlib.machinery
import importlib.util
import unittest
from pathlib import Path

_SCRIPT = Path(__file__).parent.parent / "fleet-state-scout"
_loader = importlib.machinery.SourceFileLoader("fleet_state_scout", str(_SCRIPT))
_spec = importlib.util.spec_from_loader("fleet_state_scout", _loader)
_mod = importlib.util.module_from_spec(_spec)
_loader.exec_module(_mod)
_parse_epic_checklist = _mod._parse_epic_checklist


def _row(number, checked, *partial_prs):
    return {"number": number, "checked": checked, "partial_prs": list(partial_prs)}


class BasicRows(unittest.TestCase):
    def test_unchecked_row(self):
        self.assertEqual(_parse_epic_checklist("- [ ] #1662 — P1: docs"),
                         [_row(1662, False)])

    def test_checked_lower_x(self):
        self.assertEqual(_parse_epic_checklist("- [x] #1663 — P2"),
                         [_row(1663, True)])

    def test_checked_upper_x(self):
        self.assertEqual(_parse_epic_checklist("- [X] #1664 — P3"),
                         [_row(1664, True)])

    def test_document_order_preserved(self):
        body = "- [x] #3 done\n- [ ] #1 first\n- [ ] #2 second"
        self.assertEqual([e["number"] for e in _parse_epic_checklist(body)],
                         [3, 1, 2])


class RefExtraction(unittest.TestCase):
    def test_bold_wrapped_ref(self):
        self.assertEqual(_parse_epic_checklist("- [x] **#1527 — mechanism**"),
                         [_row(1527, True)])

    def test_first_ref_per_row_wins(self):
        self.assertEqual(_parse_epic_checklist("- [ ] #10 supersedes #11 and #12"),
                         [_row(10, False)])

    def test_indented_sub_bullet_counts(self):
        self.assertEqual(_parse_epic_checklist("  - [ ] #99 nested child"),
                         [_row(99, False)])


class NonRowsIgnored(unittest.TestCase):
    def test_prose_ref_ignored(self):
        self.assertEqual(_parse_epic_checklist("Blocked by #123, see also #124."),
                         [])

    def test_plain_bullet_ignored(self):
        self.assertEqual(_parse_epic_checklist("- #124 plain bullet, no checkbox"),
                         [])

    def test_refless_checkbox_does_not_swallow_next_line(self):
        # `[ \t]` after the box (not `\s`) keeps the match on one line — a
        # ref-less checkbox row must not pair with a `#N` from the next line.
        self.assertEqual(_parse_epic_checklist("- [ ] refless row\n#55 next line"),
                         [])

    def test_empty_and_none_bodies(self):
        self.assertEqual(_parse_epic_checklist(""), [])
        self.assertEqual(_parse_epic_checklist(None), [])


class PartialMarkers(unittest.TestCase):
    """`<!-- fleet-partial-pr:N -->` on the child's own row is the only
    spelling that records a partial merge."""

    def test_markers_are_collected_sorted_and_deduped(self):
        self.assertEqual(
            _parse_epic_checklist(
                "- [ ] #10 — part one <!-- fleet-partial-pr:31 -->"
                " <!-- fleet-partial-pr:30 --> <!-- fleet-partial-pr:31 -->\n"
                "- [x] #11 <!-- fleet-partial-pr:32 -->\r\n"),
            [_row(10, False, 30, 31), _row(11, True, 32)])

    def test_prose_and_near_misses_do_not_count(self):
        for tail in ("see #30", "PR #30 merged", "<!-- fleet-partial-pr:#30 -->",
                     "fleet-partial-pr:30"):
            with self.subTest(tail):
                self.assertEqual(_parse_epic_checklist(f"- [ ] #10 {tail}"),
                                 [_row(10, False)])

    def test_marker_on_another_line_belongs_to_no_row(self):
        self.assertEqual(
            _parse_epic_checklist("- [ ] #10\n<!-- fleet-partial-pr:30 -->\n- [ ] #11"),
            [_row(10, False), _row(11, False)])


class RealUmbrellaShape(unittest.TestCase):
    def test_epic_1661_children_section_shape(self):
        body = (
            "## Scope\n\nA new autonomous role, see #1600 for context.\n\n"
            "## Children\n\n"
            "- [ ] #1662 — P1: canonical protocol, role-sharing doc\n"
            "- [ ] #1663 — P2: steward claim class\n"
            "- [x] #1664 — P3: scout epic fetch, projection + slice\n\n"
            "## Closing criteria\n\n- All seven children merged.\n"
        )
        self.assertEqual(_parse_epic_checklist(body), [
            _row(1662, False),
            _row(1663, False),
            _row(1664, True),
        ])


if __name__ == "__main__":
    unittest.main()
