"""Owner-run macOS launch qualification. Run from an idle, built worktree.

This harness needs interactive host approval. Never add it to the fleet policy.
It exercises fixed commands under the generated worker decisions, independently
of personal approvals. Paired drivers use the same tree for launch checks only.
"""

import argparse
import ctypes
import json
import os
import re
import shlex
import shutil
import subprocess
import sys
import time
from contextlib import contextmanager, nullcontext
from pathlib import Path

import fleet_codex_policy as policy
from fleet_codex_host import codex_argv0

ROOT = Path(__file__).resolve().parents[2]
SHAPE = Path("build/creations/demos/shape_debug")
GPU = "ir-acquire gpu -- "
GUARD = "ir-acquire --quiet-guard benchmark -- "
LAUNCH_FAILURE = re.compile(
    r"NO-DISPLAY|No Metal device|Metal device unavailable|ir-acquire: timeout|RESULT=LOCK-FAILED",
    re.I)


def commands(output, parent_release="build-release", parent_commit="HEAD"):
    shot = "IRShapeDebug --auto-screenshot 10"
    yield "build", "fleet-build --target IRShapeDebug IRVoxelEditor IRLightingEmissive"
    yield "tests", "fleet-run IrredenEngineTest"
    for name, flags in (("screenshot", ""), ("tree", "--build-dir build "),
                        ("timeout", "--timeout 120 "), ("env", "--env IR_SHAPE_PROBE=1 "),
                        ("release", "--release ")):
        yield name, f"fleet-run {flags}{shot}"
    yield "capture", "fleet-run IRShapeDebug --auto-record 10"
    yield "save", "fleet-run IRChunkStreamingSmoke --auto-screenshot 10"
    yield "audio", "fleet-run IRAudioPlayback --exit-after-frames 10"
    yield "lua", "fleet-run IRLuaSteering --auto-screenshot 150"
    yield "midi", f"fleet-run --build-dir {output}/midi IRAudioPlayback --exit-after-frames 10"
    yield "compiler", "python3 scripts/metal-shader-compile.py"
    yield "gpu", GPU + "fleet-run " + shot
    yield "guard", GUARD + "fleet-run IRPerfGrid --auto-profile 30"
    yield "dock", "python3 scripts/macos_dock_smoke.py --frames 30"
    yield "package", "python3 scripts/package-smoke.py --target IRShapeDebug"
    for name, target in (("render", "--target IRShapeDebug --extra-run default_view"),
                         ("gui", "IRVoxelEditor"),
                         ("light", "--target IRLightingEmissive")):
        args = f"{target} --no-build"
        yield name, f"python3 scripts/{name}-verify.py {args}"
        yield name + "-job", f"fleet-jobs start {name}-verify -- {args}"
    yield "collision", ("fleet-run --build-dir build-release --timeout 600 "
                        "IRCollisionOverlapDemo --response-stress --worker-threads -1 "
                        "--auto-profile 600")
    yield "coverage", (GPU + "python3 scripts/render-source-face-coverage-metal.py "
                       f"--output {output}/coverage")
    for driver, options in (
        ("sun_hierarchy_probe", "--self-test --spatial"),
        ("sun_hierarchy_build_probe", ""),
        ("sun_query_probe", "--validate-only"),
    ):
        command = f"{GPU}python3 scripts/perf/{driver}.py --output {output}/{driver}"
        yield driver, f"{command} {options}".strip()
    for driver, options in (
        ("chunk_gate_controls", "--dry-run --tree build"),
        ("million_controls", "--dry-run --tree build"),
        ("rotation_controls", "--dry-run --suite motion"),
        ("capacity_envelope", "--dry-run --platform macos-metal --backend metal "
                              "--hardware probe --power-thermal-state diagnostic"),
        ("repeat_profile", "--target IRPerfGrid --repeats 1 -- --auto-profile 60"),
        ("collider_controls", "--release --cell response-n1000-m0-dynamic-wauto --repeats 2"),
        ("box_shadow_controls", "--rounds 1"),
        ("cross_axis_contact_ao_timing", f"--parent-build {parent_release} "
                                         "--head-build build-release "
                                         f"--parent-commit {parent_commit} "
                                         "--head-commit HEAD --frames 60"),
        ("grid_capacity_controls", f"--parent-build {parent_release} --head-build build-release "
                                   "--rounds 1 --frames 800"),
        ("sdf_controls", "--quiet-guard --rounds 1 --frames 60 --suite baseline "
                         "--case direct-yaw0-shadows-on-timing-on"),
        ("sun_depth_slab_capture", "--cases lower --no-tracks"),
        ("sun_depth_slab_timing", "--baseline build --head build "
                                  "--pairs 2 --cells perf-grid-zoom1"),
        ("surface_lighting_controls", "--rounds 1 --frames 120 --case cardinal-zoom1-overlap0"),
        ("timing_controls", "--rounds 1 --frames 60 --pose low"),
    ):
        yield driver, f"python3 scripts/perf/{driver}.py --output {output}/{driver} {options}"
    yield "stage_capture", ("python3 scripts/perf/stage_capture.py --base . --head . "
                            f"--config probe --rounds 1 --frames 60 --out {output}/stage")
    yield "sun_record_loss_stability", ("python3 scripts/perf/sun_record_loss_stability.py "
                                        f"capture perfgrid-64 --raw {output}/loss")
    yield "perf_grid_matrix", "bash scripts/perf/perf_grid_matrix.sh --quick --frames 30"
    yield "math", f"bash scripts/perf/run_math_bench.sh --out {output}/math.json"
    yield "ci_gate", "python3 scripts/perf/ci_gate.py matrix --label probe"
    yield "ci_pair", "python3 scripts/perf/ci_pair.py"


@contextmanager
def midi_source(directory):
    """Expose one silent input for the lifetime of the demo, even on a hardware-free host."""
    framework = "/System/Library/Frameworks"
    cf = ctypes.CDLL(f"{framework}/CoreFoundation.framework/CoreFoundation")
    midi = ctypes.CDLL(f"{framework}/CoreMIDI.framework/CoreMIDI")
    cf.CFStringCreateWithCString.restype = ctypes.c_void_p
    label = f"IrredenProbe-{os.getpid()}"
    name = ctypes.c_void_p(cf.CFStringCreateWithCString(None, label.encode(), 0x08000100))
    client = ctypes.c_uint32()
    endpoint = ctypes.c_uint32()
    try:
        status = midi.MIDIClientCreate(name, None, None, ctypes.byref(client))
        if not status:
            status = midi.MIDISourceCreate(client, name, ctypes.byref(endpoint))
        if status:
            raise OSError(f"CoreMIDI virtual source failed ({status})")
        stage_midi(directory, label)
        yield
    finally:
        if client.value:
            midi.MIDIClientDispose(client)
        cf.CFRelease(name)


def stage_midi(directory, label):
    # Open an input without sending MIDI or changing the built demo.
    shutil.copytree("build/creations/demos/audio_playback", directory)
    script = directory / "scripts/audio_demo.lua"
    with script.open("a") as stream:
        stream.write(f"""
if IRAudio.openMidiIn("{label}") then
    print("MIDI input opened")
else
    print("No accessible MIDI input")
end
""")


def launch(argv, rules):
    decision = subprocess.run(
        [codex_argv0(), "execpolicy", "check", "--rules", str(rules), "--", *argv],
        capture_output=True, text=True, check=True, timeout=15)
    verdict = json.loads(decision.stdout).get("decision")
    if verdict == "allow":
        return argv
    if verdict is not None:
        raise ValueError(f"policy decision: {verdict}")
    return [codex_argv0(), "sandbox", "-c", 'sandbox_mode="workspace-write"', "--", *argv]


def failure(name, code, log, started):
    if name in ("lua", "midi", "audio"):
        for line in log.splitlines():
            if "[run-verdict] FAIL" in line or "Exception during Lua script loading" in line:
                return line
    if code:
        lines = [line for line in log.splitlines() if line.strip()]
        for line in reversed(lines):
            if LAUNCH_FAILURE.search(line) or re.search(
                    r"not permitted|no pane:|ENV-FAIL|STALE-BUILD", line, re.I):
                return line
        return lines[-1] if lines else f"exit {code}"
    for row, marker in (("audio", "AudioPlayback: file playback engine up"),
                        ("midi", "MIDI input opened"), ("guard", "QUIET=guarded")):
        if name == row and marker not in log:
            if "No accessible MIDI input" in log:
                return "No accessible MIDI input"
            return f"missing {marker}"
    artifacts = {"screenshot": (SHAPE, "save_files/screenshots/*.png"),
                 "capture": (SHAPE, "**/*.mp4"),
                 "save": (Path("build/creations/demos/chunk_streaming_smoke"),
                          "save_files/chunk_smoke/**/*")}
    if name in artifacts:
        base, pattern = artifacts[name]
        if not any(p.is_file() and p.stat().st_size and p.stat().st_mtime_ns >= started
                   for p in base.glob(pattern)):
            return f"no fresh {pattern}"
    return ""


def probe(name, command, directory):
    log = directory / f"{name}.log"
    try:
        env = os.environ.copy()
        report = directory / "quiet.txt"
        if name == "guard":
            env["IR_QUIET_REPORT_FILE"] = str(report)
        if name == "ci_pair":
            if os.environ.get("GITHUB_ACTIONS"):
                return "ref switching is outside the probe scope"
            env.update(PAIR_BASE_REF="HEAD", PAIR_HEAD_DIR=str(directory))
        source = midi_source(directory / "midi") if name == "midi" else nullcontext()
        argv = launch(shlex.split(command), directory / "worker.rules")
        started = time.time_ns()
        with source, log.open("w") as stream:
            result = subprocess.run(argv, env=env, stdout=stream, stderr=subprocess.STDOUT)
            if not result.returncode and name.endswith("-job"):
                job = re.search(r"^started (\S+)", log.read_text(), re.M)
                if not job:
                    return "missing job ID"
                result = subprocess.run(["fleet-jobs", "wait", job[1]], stdout=stream,
                                        stderr=subprocess.STDOUT)
        text = log.read_text(errors="replace")
        if name == "guard" and report.is_file():
            text += "\nQUIET=" + report.read_text().lower()
        if result.returncode:
            for child in (directory / name).rglob("*.log"):
                for line in child.read_text(errors="replace").splitlines():
                    if LAUNCH_FAILURE.search(line):
                        return line
        return failure(name, result.returncode, text, started)
    except (OSError, ValueError, subprocess.SubprocessError) as exc:
        return str(exc)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path, help="new directory for logs and probe captures")
    parser.add_argument("--only", nargs="+", choices=dict(commands("output")))
    parser.add_argument("--replay", type=Path, help="use worker.rules from a previous run")
    parser.add_argument("--parent-release", default="build-release",
                        help="distinct Release tree for paired comparisons")
    parser.add_argument("--parent-commit", default="HEAD", help="revision of the parent build")
    args = parser.parse_args()
    if sys.platform != "darwin" or Path.cwd() != ROOT:
        parser.error("run at the root of the macOS checkout")
    directory = args.output.resolve()
    directory.mkdir(parents=True)
    rules = ((args.replay / "worker.rules").read_text() if args.replay
             else policy.rules(ROOT, "worker"))
    (directory / "worker.rules").write_text(rules)
    os.environ["PATH"] = str(ROOT / "scripts/fleet") + os.pathsep + os.environ["PATH"]
    blocked = False
    for name, command in commands(shlex.quote(str(directory)), shlex.quote(args.parent_release),
                                  shlex.quote(args.parent_commit)):
        if args.only and name not in args.only:
            continue
        reason = probe(name, command, directory)
        blocked |= bool(reason)
        row = dict(name=name, command=command, status="blocked" if reason else "ran", reason=reason)
        with (directory / "results.jsonl").open("a") as stream:
            print(json.dumps(row), file=stream)
        print(name, row["status"], reason, flush=True)
    return int(blocked)


if __name__ == "__main__":
    sys.exit(main())
