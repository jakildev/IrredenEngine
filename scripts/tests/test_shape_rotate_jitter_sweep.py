"""Tests for scripts/dev/shape-rotate-jitter-sweep: which gate judges which row.

Drives the real script with a stub ``cmake`` and a stub launcher that writes
synthetic crops with a chosen ``jitter_score``, so no engine binary or GPU is
needed. Everything is written inside a per-test temporary folder.
"""
import os
import re
import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

_SCRIPTS = Path(__file__).resolve().parent.parent
_SWEEP = _SCRIPTS / "dev" / "shape-rotate-jitter-sweep"
sys.path.insert(0, str(_SCRIPTS))

import render_metric_util  # noqa: E402

CROP = 80
BASE_LUMA = 140
SHOTS = 5

# A row whose luminance alternates by k scores 2k. The sweep scores the centred
# half of the crop, so `hot` of those CROP / 2 rows alternate by 3 and the rest
# by 2, which reaches any score in [4, 6] in steps of 0.05.
_ROI_ROWS = CROP // 2
_ROI_TOP = CROP // 4

_LAUNCHER = """#!/usr/bin/env bash
path=sdf
build=
while [ $# -gt 0 ]; do
    case "$1" in
        --build-dir) build="$2"; shift ;;
        --spin-shape-voxel) path=voxel ;;
    esac
    shift
done
cp "$CROPS_ROOT/$path"/*.png "$build/creations/demos/shape_debug/save_files/screenshots/"
"""


def _write_crops(folder: Path, score: float) -> None:
    folder.mkdir()
    hot = round(_ROI_ROWS * (score - 4.0) / 2.0)
    frames = []
    for lit in (0, 1):
        rows = bytearray()
        for y in range(CROP):
            swing = 3 if _ROI_TOP <= y < _ROI_TOP + hot else 2
            luma = BASE_LUMA + swing * lit
            rows += bytes((luma, luma, luma, 255)) * CROP
        frames.append(bytes(rows))
    for shot in range(SHOTS):
        render_metric_util.write_png(
            str(folder / f"screenshot_{shot:06d}__crop_center.png"),
            CROP, CROP, frames[shot % 2], 4)


def _write_executable(path: Path, body: str) -> None:
    path.write_text(body)
    path.chmod(0o755)


class PerPathGateTest(unittest.TestCase):
    def setUp(self):
        self.tmp = Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, self.tmp)

    def sweep(self, sdf: float, voxel: float, max_jitter: str | None = None):
        """Run one shape on both paths; return (sdf row, voxel row, exit, stdout).

        A row is its ``(jitter_score, verdict)``.
        """
        root = Path(tempfile.mkdtemp(dir=self.tmp))
        for path, score in (("sdf", sdf), ("voxel", voxel)):
            _write_crops(root / path, score)
        stubs = root / "bin"
        stubs.mkdir()
        _write_executable(stubs / "cmake", "#!/usr/bin/env bash\nexit 0\n")
        _write_executable(stubs / "launcher", _LAUNCHER)

        env = {k: v for k, v in os.environ.items() if k != "MAX_JITTER"}
        env.update(PATH=f"{stubs}{os.pathsep}{env['PATH']}",
                   FLEET_RUN=str(stubs / "launcher"), CROPS_ROOT=str(root),
                   RENDER="both", LOG_DIR=str(root))
        if max_jitter is not None:
            env["MAX_JITTER"] = max_jitter
        run = subprocess.run(
            ["bash", str(_SWEEP), str(root / "build"), "sphere", "8", str(SHOTS)],
            env=env, capture_output=True, text=True)

        rows = {path: (float(score), verdict) for path, score, verdict in re.findall(
            r"^\s+sphere\s+(sdf|voxel)\s.*\bjitter=(\S+).*\b(PASS|FAIL)\s*$",
            run.stdout, re.M)}
        self.assertEqual(set(rows), {"sdf", "voxel"}, run.stdout + run.stderr)
        return rows["sdf"], rows["voxel"], run.returncode, run.stdout

    def test_score_between_the_gates_passes_voxel_and_fails_sdf(self):
        sdf, voxel, code, _ = self.sweep(sdf=4.7, voxel=4.7)
        self.assertEqual((sdf, voxel, code), ((4.7, "FAIL"), (4.7, "PASS"), 1))

    def test_each_path_at_its_own_gate_exits_zero(self):
        sdf, voxel, code, _ = self.sweep(sdf=4.0, voxel=5.0)
        self.assertEqual((sdf, voxel, code), ((4.0, "PASS"), (5.0, "PASS"), 0))

    def test_voxel_row_over_its_gate_fails_the_sweep(self):
        sdf, voxel, code, _ = self.sweep(sdf=4.0, voxel=5.05)
        self.assertEqual((sdf, voxel, code), ((4.0, "PASS"), (5.05, "FAIL"), 1))

    def test_max_jitter_tightens_both_gates(self):
        sdf, voxel, code, _ = self.sweep(sdf=4.0, voxel=4.0, max_jitter="0.5")
        self.assertEqual((sdf, voxel, code), ((4.0, "FAIL"), (4.0, "FAIL"), 1))

    def test_max_jitter_loosens_both_gates(self):
        sdf, voxel, code, _ = self.sweep(sdf=5.5, voxel=5.5, max_jitter="6")
        self.assertEqual((sdf, voxel, code), ((5.5, "PASS"), (5.5, "PASS"), 0))

    def test_header_states_the_gate_of_each_path(self):
        self.assertIn("sdf=4.0 voxel=5.0", self.sweep(sdf=4.0, voxel=4.0)[3])
        self.assertIn("sdf=0.5 voxel=0.5",
                      self.sweep(sdf=4.0, voxel=4.0, max_jitter="0.5")[3])


if __name__ == "__main__":
    unittest.main()
