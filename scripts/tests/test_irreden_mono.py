"""Tests for irreden_mono.py, the Irreden Mono strike generator and rule set.

The committed strikes under engine/data/fonts/irreden_mono are the font's
source of truth, so the rules run on them as parsed from disk: one distinct
glyph per character, every glyph inside its cell, mirror symmetry of the
symmetric letters, and a floor on how many pixels separate the glyph pairs
readers confuse. The generator is checked separately: its output satisfies
the same rules at every master and survives a BDF write and re-read.

Each rule has a mutation control, so a rule that stopped firing fails here.
"""

import json
import sys
import tempfile
import unittest
import warnings
from pathlib import Path

_SCRIPTS = Path(__file__).resolve().parent.parent
_STRIKES = _SCRIPTS.parent / "engine" / "data" / "fonts" / "irreden_mono"
sys.path.insert(0, str(_SCRIPTS))

import irreden_mono as mono  # noqa: E402


def master_for(file_name: str) -> mono.Master:
    return next(m for m in mono.MASTERS.values() if mono.strike_file_name(m) == file_name)


class CommittedStrikes(unittest.TestCase):
    def setUp(self):
        manifest = json.loads((_STRIKES / mono.MANIFEST_NAME).read_text(encoding="ascii"))
        self.entries = manifest["strikes"]
        self.manifest = manifest

    def test_manifest_lists_every_master_once(self):
        files = [entry["file"] for entry in self.entries]
        self.assertEqual(
            sorted(files), sorted(mono.strike_file_name(m) for m in mono.MASTERS.values())
        )
        self.assertEqual(len(files), 8)
        self.assertEqual(self.manifest["family"], "Irreden Mono")

    def test_manifest_sizes_and_weights_match_the_strikes(self):
        for entry in self.entries:
            with self.subTest(strike=entry["file"]):
                props, _ = mono.read_bdf(_STRIKES / entry["file"])
                self.assertEqual(entry["pixel_size"], props["PIXEL_SIZE"])
                self.assertIn(entry["weight"], ("regular", "bold"))

    def test_every_strike_satisfies_the_rules(self):
        for entry in self.entries:
            with self.subTest(strike=entry["file"]):
                m = master_for(entry["file"])
                props, font = mono.read_bdf(_STRIKES / entry["file"])
                self.assertEqual(len(font), 106)
                self.assertEqual(props["PIXEL_SIZE"], m.line)
                self.assertEqual(props["ADVANCE"], m.adv)
                self.assertEqual(mono.check_font(m, font), [])

    def test_reading_a_strike_closes_its_file(self):
        entry = self.entries[0]
        with warnings.catch_warnings(record=True) as caught:
            warnings.simplefilter("always", ResourceWarning)
            mono.read_bdf(_STRIKES / entry["file"])
        self.assertEqual([str(w.message) for w in caught], [])


class Generator(unittest.TestCase):
    def test_generated_strikes_satisfy_the_rules(self):
        for name, m in mono.MASTERS.items():
            with self.subTest(master=name):
                self.assertEqual(mono.check_font(m, mono.build(m)), [])

    def test_bdf_round_trip(self):
        with tempfile.TemporaryDirectory() as tmp:
            for name, m in mono.MASTERS.items():
                with self.subTest(master=name):
                    path = Path(tmp) / mono.strike_file_name(m)
                    mono.write_bdf(m, path)
                    self.assertEqual(mono.read_bdf(path)[1], mono.build(m))

    def test_body_and_stem_share_parity(self):
        for name, m in mono.MASTERS.items():
            with self.subTest(master=name):
                self.assertEqual((m.W - m.s) % 2, 0)

    def test_build_is_deterministic(self):
        for m in mono.MASTERS.values():
            self.assertEqual(mono.build(m), mono.build(m))


class RuleControls(unittest.TestCase):
    """Each rule fires on a strike edited to break it."""

    def setUp(self):
        self.m = mono.MASTERS["8"]
        _, self.font = mono.read_bdf(_STRIKES / mono.strike_file_name(self.m))
        self.assertEqual(mono.check_font(self.m, self.font), [])

    def findings(self, **edits) -> str:
        font = dict(self.font)
        font.update(edits)
        return "\n".join(mono.check_font(self.m, font))

    def test_duplicate_and_confusable_pair(self):
        text = self.findings(**{"0": self.font["O"]})
        self.assertIn("'O' repeats '0'", text)
        self.assertIn("'O' and '0' differ by 0 px", text)

    def test_duplicate_in_a_strike_file(self):
        source = _STRIKES / mono.strike_file_name(self.m)
        lines = source.read_text(encoding="ascii").split("\n")

        def bitmap_start(character: str) -> int:
            return lines.index("BITMAP", lines.index(f"ENCODING {ord(character)}")) + 1

        zero, letter_o = bitmap_start("0"), bitmap_start("O")
        lines[zero : zero + self.m.line] = lines[letter_o : letter_o + self.m.line]
        with tempfile.TemporaryDirectory() as tmp:
            copy = Path(tmp) / source.name
            copy.write_text("\n".join(lines), encoding="ascii")
            _, font = mono.read_bdf(copy)
        self.assertIn("'O' repeats '0'", "\n".join(mono.check_font(self.m, font)))

    def test_blank_glyph(self):
        self.assertIn("'A' is blank", self.findings(A=frozenset()))

    def test_pixel_outside_the_cell(self):
        outside = self.font["A"] | {(self.m.adv, 0)}
        self.assertIn("'A' leaves its cell", self.findings(A=frozenset(outside)))

    def test_asymmetric_letter(self):
        lopsided = self.font["T"] | {(0, 3)}
        self.assertIn("'T' is not mirror-symmetric", self.findings(T=frozenset(lopsided)))

    def test_missing_character(self):
        font = dict(self.font)
        del font["~"]
        self.assertIn("character set differs", "\n".join(mono.check_font(self.m, font)))

    def test_diff_reports_an_edited_glyph(self):
        with tempfile.TemporaryDirectory() as tmp:
            directory = Path(tmp)
            for m in mono.MASTERS.values():
                mono.write_bdf(m, directory / mono.strike_file_name(m))
            self.assertEqual(mono.diff_against(directory), [])
            target = directory / mono.strike_file_name(self.m)
            lines = target.read_text(encoding="ascii").split("\n")
            start = lines.index("BITMAP", lines.index("ENCODING 65")) + 1
            lines[start + 5] = "FC"
            target.write_text("\n".join(lines), encoding="ascii")
            self.assertEqual(mono.diff_against(directory), [f"{target.name}: 'A' differs"])


if __name__ == "__main__":
    unittest.main()
