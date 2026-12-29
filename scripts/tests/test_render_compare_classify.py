"""Exercise opt-in spatial classification in render-compare."""

import importlib.util
import io
import json
import struct
import subprocess
import sys
import tempfile
import unittest
import zlib
from contextlib import redirect_stdout
from pathlib import Path
from unittest.mock import patch

SCRIPTS = Path(__file__).resolve().parents[1]
SPEC = importlib.util.spec_from_file_location(
    "render_compare", SCRIPTS / "render-compare.py"
)
rc = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(rc)


def patterned_pixels(width, height, bpp):
    return bytes(
        ((x * 37 + y * 71 + channel * 83) % 256)
        for y in range(height)
        for x in range(width)
        for channel in range(bpp)
    )


def translated_pixels(reference, width, height, bpp, dx, dy):
    actual = bytearray(width * height * bpp)
    for y in range(height):
        for x in range(width):
            source_x = min(max(x + dx, 0), width - 1)
            source_y = min(max(y + dy, 0), height - 1)
            source = (source_y * width + source_x) * bpp
            target = (y * width + x) * bpp
            actual[target:target + bpp] = reference[source:source + bpp]
    return bytes(actual)


class RenderCompareClassifyTest(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)

    def write_pair(self, actual, reference, width=64, height=64, bpp=3):
        actual_path = self.root / "actual.png"
        reference_path = self.root / "reference.png"
        rc.write_png(str(actual_path), width, height, actual, bpp)
        rc.write_png(str(reference_path), width, height, reference, bpp)
        return actual_path, reference_path

    def classify(self, actual, reference, *, bpp=3, tolerance=0):
        actual_path, reference_path = self.write_pair(
            actual, reference, bpp=bpp
        )
        return rc.compare(
            str(actual_path),
            str(reference_path),
            per_pixel_tol=tolerance,
            classify=True,
        )

    def test_translation_reports_measured_sign_for_rgb(self):
        reference = patterned_pixels(64, 64, 3)
        actual = translated_pixels(reference, 64, 64, 3, -1, -1)

        result = self.classify(actual, reference)

        self.assertEqual(result["difference_class"], "shift")
        self.assertEqual(result["shift"], [-1, -1])

    def test_changed_patch_is_local_for_rgba(self):
        reference = patterned_pixels(64, 64, 4)
        actual = bytearray(reference)
        for y in range(4, 12):
            for x in range(4, 12):
                offset = (y * 64 + x) * 4
                actual[offset:offset + 4] = bytes((255, 0, 255, 255))

        result = self.classify(bytes(actual), reference, bpp=4)

        self.assertEqual(result["difference_class"], "local")
        self.assertNotIn("shift", result)

    def test_frame_wide_delta_is_global(self):
        reference = bytes([40]) * (64 * 64 * 3)
        actual = bytes([50]) * (64 * 64 * 3)

        result = self.classify(actual, reference, tolerance=8)

        self.assertEqual(result["difference_class"], "global")

    def test_identical_pair_is_identical(self):
        pixels = patterned_pixels(64, 64, 3)

        result = self.classify(pixels, pixels)

        self.assertEqual(result["difference_class"], "identical")
        self.assertNotIn("shift", result)

    def test_equal_files_report_what_a_full_comparison_reports(self):
        for bpp in (3, 4):
            pixels = patterned_pixels(32, 32, bpp)
            actual, reference = self.write_pair(pixels, pixels, width=32, height=32, bpp=bpp)
            for classify in (False, True):
                with self.subTest(bpp=bpp, classify=classify):
                    with patch.object(rc, "read_png", side_effect=AssertionError("full decode")):
                        equal_files = rc.compare(str(actual), str(reference), classify=classify)
                    # Bytes after IEND change the file and not the image.
                    padded = self.root / "padded.png"
                    padded.write_bytes(actual.read_bytes() + b"padding")
                    self.assertEqual(
                        equal_files, rc.compare(str(padded), str(reference), classify=classify)
                    )

    def test_equal_files_obey_the_thresholds_of_a_full_comparison(self):
        pixels = patterned_pixels(16, 16, 3)
        actual, reference = self.write_pair(pixels, pixels, width=16, height=16)
        # Bytes after IEND change the file and not the image.
        padded = self.root / "padded.png"
        padded.write_bytes(actual.read_bytes() + b"padding")
        cases = {
            "defaults": ([], 0),
            "strictest passing": (["--per-pixel-tol", "0", "--threshold-match-pct", "100",
                                   "--threshold-max-delta", "0", "--threshold-psnr", "inf"], 0),
            "max delta": (["--threshold-max-delta", "-1"], 1),
            "match pct": (["--threshold-match-pct", "100.1"], 1),
            "psnr": (["--threshold-psnr", "nan"], 1),
            "tolerance": (["--per-pixel-tol", "-1"], 1),
        }
        for name, (options, expected) in cases.items():
            with self.subTest(name):
                outcomes = []
                for capture in (actual, padded):
                    diff = self.root / "diff.png"
                    diff.unlink(missing_ok=True)
                    out = io.StringIO()
                    with redirect_stdout(out):
                        code = rc._main([str(capture), str(reference), "--json", "--classify",
                                         "--diff-out", str(diff), *options])
                    outcomes.append((code, json.loads(out.getvalue()),
                                     diff.read_bytes() if diff.exists() else None))
                self.assertEqual(outcomes[0], outcomes[1])
                self.assertEqual(outcomes[0][0], expected)
                self.assertEqual(outcomes[0][2] is not None, expected == 1)

    def test_equal_unreadable_files_are_rejected_as_a_decode_rejects_them(self):
        def chunk(ctype, body):
            return struct.pack(">I", len(body)) + ctype + body + struct.pack(
                ">I", zlib.crc32(ctype + body))

        def png(rows, depth=8, color=2, interlace=0):
            header = struct.pack(">IIBBBBB", 2, 2, depth, color, 0, 0, interlace)
            return (rc.PNG_SIGNATURE + chunk(b"IHDR", header)
                    + chunk(b"IDAT", zlib.compress(rows)) + chunk(b"IEND", b""))

        row = bytes(7)
        files = {
            "empty": b"",
            "signature only": rc.PNG_SIGNATURE,
            "no pixel data": rc.PNG_SIGNATURE + chunk(b"IHDR", bytes(13)),
            "truncated": png(row * 2)[:50],
            "missing row": png(row),
            "unknown filter": png(row + b"\x05" + row[1:]),
            "depth": png(row * 2, depth=16),
            "color type": png(row * 2, color=0),
            "interlaced": png(row * 2, interlace=1),
        }
        actual, reference = self.root / "actual.png", self.root / "reference.png"
        for name, content in files.items():
            with self.subTest(name):
                actual.write_bytes(content)
                reference.write_bytes(content)
                with self.assertRaises(Exception) as decode:
                    rc.read_png(str(actual))
                with self.assertRaises(type(decode.exception)) as compared:
                    rc.compare(str(actual), str(reference))
                self.assertEqual(str(compared.exception), str(decode.exception))

    def test_within_tolerance_pair_is_identical(self):
        reference = bytes([40]) * (64 * 64 * 3)
        actual = bytes([45]) * (64 * 64 * 3)

        result = self.classify(actual, reference, tolerance=8)

        self.assertEqual(result["difference_class"], "identical")

    def test_shape_mismatch_is_global(self):
        actual = self.root / "actual.png"
        reference = self.root / "reference.png"
        rc.write_png(str(actual), 32, 64, bytes(32 * 64 * 3), 3)
        rc.write_png(str(reference), 64, 64, bytes(64 * 64 * 3), 3)

        result = rc.compare(str(actual), str(reference), classify=True)

        self.assertEqual(result["difference_class"], "global")

    def test_cli_default_contract_and_opt_in_output(self):
        reference = patterned_pixels(64, 64, 3)
        actual = translated_pixels(reference, 64, 64, 3, -1, -1)
        actual_path, reference_path = self.write_pair(actual, reference)
        command = [sys.executable, str(SCRIPTS / "render-compare.py"),
                   str(actual_path), str(reference_path), "--json"]

        default = subprocess.run(command, capture_output=True, text=True)
        classified = subprocess.run(
            command + ["--classify"], capture_output=True, text=True
        )

        self.assertEqual(default.returncode, 1)
        self.assertEqual(classified.returncode, 1)
        self.assertEqual(
            set(json.loads(default.stdout)),
            {"pass", "match_pct", "max_delta", "psnr_db", "reason"},
        )
        self.assertEqual(json.loads(classified.stdout)["shift"], [-1, -1])

        out = io.StringIO()
        with redirect_stdout(out):
            rc._main([str(actual_path), str(reference_path), "--classify"])
        self.assertIn("difference: shift(-1,-1)", out.getvalue())


if __name__ == "__main__":
    unittest.main()
