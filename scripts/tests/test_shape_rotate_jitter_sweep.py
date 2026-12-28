"""Tests for scripts/dev/shape-rotate-jitter-sweep: which gate judges which row,
and that each captured row reaches the metric. The handoff to the metric is
tested on scripts/dev/canvas-stress-rotate-jitter-sweep too.

Drives the real scripts with a stub ``cmake`` and a stub launcher that writes
synthetic crops with a chosen ``jitter_score``, so no engine binary or GPU is
needed. Everything is written inside a per-test temporary folder.
"""
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

_SCRIPTS = Path(__file__).resolve().parent.parent
_SHAPE_SWEEP = "shape-rotate-jitter-sweep"
_CANVAS_SWEEP = "canvas-stress-rotate-jitter-sweep"
sys.path.insert(0, str(_SCRIPTS))

import render_metric_util  # noqa: E402

CROP = 80
BASE_LUMA = 140
SHOTS = 5

# A bare "bash" argv resolves to the WSL launcher on native Windows.
_BASH = shutil.which("bash") or "bash"
_SHOT_DIR = Path("creations/demos/shape_debug/save_files/screenshots")
_WINDOWS_COMMAND_LINE_LIMIT = 32767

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
cp "$CROPS_ROOT/$path"/*.png "$build"/creations/demos/*/save_files/screenshots/
"""

# Runs the sweep's inline scorer with an interpreter path that cannot start the
# metric on the sdf row.
_UNSTARTABLE_SDF_METRIC = """\
import os, sys
if os.environ["RPATH"] == "sdf":
    sys.executable = os.path.join(os.environ["CROPS_ROOT"], "no-such-python")
exec(compile(sys.stdin.read(), "<sweep>", "exec"))
"""

# Runs the sweep's inline scorer, and the whole of OTHER_SWEEP just before its
# metric starts.
_OTHER_SWEEP_BEFORE_METRIC = """\
import json, os, subprocess, sys
run = subprocess.run
other = json.loads(os.environ["OTHER_SWEEP"])
def run_after_other(argv, **kwargs):
    env = {**os.environ, **other["env"], "OTHER_SWEEP": "null"}
    print(run(other["argv"], env=env, capture_output=True, text=True).stdout, flush=True)
    return run(argv, **kwargs)
if other:
    subprocess.run = run_after_other
exec(compile(sys.stdin.read(), "<sweep>", "exec"))
"""


def _crop_name(shot: int) -> str:
    return f"screenshot_{shot:06d}__crop_center.png"


def _write_crops(folder: Path, score: float, shots: int = SHOTS) -> None:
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
    for shot in range(shots):
        render_metric_util.write_png(
            str(folder / _crop_name(shot)), CROP, CROP, frames[shot % 2], 4)


def _write_executable(path: Path, body: str) -> None:
    path.write_bytes(body.encode())
    path.chmod(0o755)


def _sweep_argv(sweep: str, build: Path, shots: int, scripts: Path = _SCRIPTS) -> list[str]:
    framing = {_SHAPE_SWEEP: ("sphere", "8"), _CANVAS_SWEEP: ("0", "0.2618")}[sweep]
    return [_BASH, str(scripts / "dev" / sweep), str(build), *framing, str(shots)]


class _SweepTestCase(unittest.TestCase):
    def setUp(self):
        self.tmp = Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, self.tmp)

    def _root(self) -> Path:
        """A fresh run folder holding the stub ``cmake`` and launcher."""
        root = Path(tempfile.mkdtemp(dir=self.tmp))
        stubs = root / "bin"
        stubs.mkdir()
        _write_executable(stubs / "cmake", "#!/usr/bin/env bash\nexit 0\n")
        _write_executable(stubs / "launcher", _LAUNCHER)
        return root

    def _stub_python(self, root: Path, shim_source: str) -> dict:
        """Make the sweep's ``python3`` run ``shim_source``; return the env it needs."""
        shim = root / "shim.py"
        shim.write_text(shim_source)
        _write_executable(root / "bin" / "python3",
                          '#!/usr/bin/env bash\nexec "$REAL_PYTHON" "$SHIM"\n')
        return {"REAL_PYTHON": sys.executable, "SHIM": str(shim)}

    def _run(self, root: Path, argv: list[str], extra_env: dict):
        stubs = root / "bin"
        env = {k: v for k, v in os.environ.items() if k != "MAX_JITTER"}
        env.update(PATH=f"{stubs}{os.pathsep}{env['PATH']}",
                   FLEET_RUN=str(stubs / "launcher"), CROPS_ROOT=str(root),
                   RENDER="both", LOG_DIR=str(root))
        env.update(extra_env)
        return subprocess.run(argv, env=env, capture_output=True, text=True)


class PerPathGateTest(_SweepTestCase):
    def sweep(self, sdf: float, voxel: float, max_jitter: str | None = None):
        """Run one shape on both paths; return (sdf row, voxel row, exit, stdout).

        A row is its ``(jitter_score, verdict)``.
        """
        root = self._root()
        for path, score in (("sdf", sdf), ("voxel", voxel)):
            _write_crops(root / path, score)
        env = {} if max_jitter is None else {"MAX_JITTER": max_jitter}
        run = self._run_sweep(root, root / "build", SHOTS, env)

        rows = self._scored_rows(run)
        self.assertEqual(set(rows), {"sdf", "voxel"}, run.stdout + run.stderr)
        return rows["sdf"], rows["voxel"], run.returncode, run.stdout

    def _run_sweep(self, root: Path, build: Path, shots: int, extra_env: dict):
        return self._run(root, _sweep_argv(_SHAPE_SWEEP, build, shots), extra_env)

    def _scored_rows(self, run) -> dict:
        return {path: (float(score), verdict) for path, score, verdict in re.findall(
            r"^\s+sphere\s+(sdf|voxel)\s.*\bjitter=(\S+).*\b(PASS|FAIL)\s*$",
            run.stdout, re.M)}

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

    def test_crop_paths_longer_than_a_windows_command_line_are_scored(self):
        root = self._root()
        # Deep enough to need few crops, shallow enough to stay under MAX_PATH.
        build = root / ("d" * 60) / "build"
        path_length = len(str(build / _SHOT_DIR / _crop_name(0)))
        shots = _WINDOWS_COMMAND_LINE_LIMIT // path_length + 2
        self.assertGreater(shots * path_length, _WINDOWS_COMMAND_LINE_LIMIT)
        _write_crops(root / "sdf", 4.0, shots)

        run = self._run_sweep(root, build, shots, {"RENDER": "sdf"})

        self.assertEqual(self._scored_rows(run), {"sdf": (4.0, "PASS")},
                         run.stdout + run.stderr)
        self.assertIn(f"frames={shots} ", run.stdout)
        self.assertEqual(run.returncode, 0)

    def test_metric_that_cannot_start_fails_its_row_and_the_sweep_goes_on(self):
        root = self._root()
        for path in ("sdf", "voxel"):
            _write_crops(root / path, 4.0)

        run = self._run_sweep(root, root / "build", SHOTS,
                              self._stub_python(root, _UNSTARTABLE_SDF_METRIC))

        output = run.stdout + run.stderr
        self.assertRegex(run.stdout, r"(?m)^\s+sphere\s+sdf\s+METRIC ERROR \(not started\)",
                         output)
        self.assertEqual(self._scored_rows(run), {"voxel": (4.0, "PASS")}, output)
        self.assertNotIn("Traceback", output)
        self.assertEqual(run.returncode, 1)


class LogDirTest(_SweepTestCase):
    """What each sweep does with LOG_DIR, on a run that scores one row."""

    def _run_one_row(self, root: Path, argv: list[str], log_dir: str, **env):
        return self._run(root, argv, {"RENDER": "sdf", "LOG_DIR": log_dir, **env})

    def _passed_frame_counts(self, run) -> list[int]:
        return [int(count) for count in re.findall(
            r"\bframes=(\d+) .*\bPASS\s*$", run.stdout, re.M)]

    def _scripts_beside_a_dash_named_folder(self) -> tuple[Path, str]:
        """A copy of the sweeps, and the name of a folder in the root they run from."""
        root = Path(tempfile.mkdtemp(dir=self.tmp))
        scripts = root / "scripts"
        (scripts / "dev").mkdir(parents=True)
        for sweep in (_SHAPE_SWEEP, _CANVAS_SWEEP):
            shutil.copy(_SCRIPTS / "dev" / sweep, scripts / "dev")
        for module in _SCRIPTS.glob("render*.py"):
            shutil.copy(module, scripts)
        (root / "-logs").mkdir()
        return scripts, "-logs"

    def test_sweeps_that_share_a_log_dir_score_their_own_frames(self):
        for sweep in (_SHAPE_SWEEP, _CANVAS_SWEEP):
            with self.subTest(sweep=sweep):
                root, other = self._root(), self._root()
                _write_crops(root / "sdf", 4.0, 5)
                _write_crops(other / "sdf", 4.0, 3)
                logs = self.tmp / f"logs-{sweep}"
                logs.mkdir()
                other_sweep = {"argv": _sweep_argv(sweep, other / "build", 3),
                               "env": {"CROPS_ROOT": str(other)}}

                run = self._run_one_row(
                    root, _sweep_argv(sweep, root / "build", 5), str(logs),
                    OTHER_SWEEP=json.dumps(other_sweep),
                    **self._stub_python(root, _OTHER_SWEEP_BEFORE_METRIC))

                self.assertEqual(self._passed_frame_counts(run), [3, 5],
                                 run.stdout + run.stderr)
                self.assertEqual({entry.suffix for entry in logs.iterdir()}, {".log"})

    def test_log_dir_that_starts_with_a_dash(self):
        scripts, log_dir = self._scripts_beside_a_dash_named_folder()
        for sweep in (_SHAPE_SWEEP, _CANVAS_SWEEP):
            root = self._root()
            _write_crops(root / "sdf", 4.0)
            argv = _sweep_argv(sweep, root / "build", SHOTS, scripts)
            with self.subTest(sweep=sweep, capture="ok"):
                run = self._run_one_row(root, argv, log_dir)
                self.assertEqual(self._passed_frame_counts(run), [SHOTS],
                                 run.stdout + run.stderr)
            with self.subTest(sweep=sweep, capture="failed"):
                _write_executable(root / "bin" / "launcher",
                                  "#!/usr/bin/env bash\necho no display\nexit 1\n")
                run = self._run_one_row(root, argv, log_dir)
                self.assertRegex(run.stdout, r"RUN FAILED.*\s+no display",
                                 run.stdout + run.stderr)


if __name__ == "__main__":
    unittest.main()
