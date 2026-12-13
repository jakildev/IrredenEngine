"""Keep native Metal coverage source cuts inside their producer functions."""

import importlib.util
import re
import sys
import unittest
from pathlib import Path

from shader_contract_helpers import extract_function

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "scripts/tests"))
SPEC = importlib.util.spec_from_file_location(
    "render_source_face_coverage_metal",
    ROOT / "scripts/render-source-face-coverage-metal.py")
COVERAGE = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(COVERAGE)

FUNCTION_OPENING = re.compile(
    r"\b(?:inline\s+)?(?:void|bool|uint|int|float|float[234])\s+\w+\s*"
    r"\([^;{}]*\)\s*\{")


class RenderSourceFaceCoverageMetalTest(unittest.TestCase):
    def test_indexed_tile_is_self_contained(self):
        for raw_bounds in (False, True):
            with self.subTest(raw_bounds=raw_bounds):
                indexed_tile = extract_function(COVERAGE.shader_source(raw_bounds), "indexedTile")
                body = indexed_tile[indexed_tile.index("{") + 1:]
                for producer_identifier in ("sunDepthBuf", "sunFrame", "faceIndex", "capacity"):
                    self.assertNotIn(producer_identifier, body)
                self.assertIsNone(FUNCTION_OPENING.search(body))
                self.assertIn("const float2 low=" if raw_bounds else
                              "const float determinant", body)
                self.assertIn("const bool fullCascade", body)
                self.assertIn("int2 first", body)
                self.assertIn("int2 last", body)


if __name__ == "__main__":
    unittest.main()
