"""fleet-health reads only the fleet dir it is pointed at and names the waste.

Fixture: the 2026-09-09 boot as the dispatcher, fleet-rebase, and scout logs
recorded it — four LLM merger iterations in eight minutes, every one a no-op,
each preceded by a tier-0 run whose llm_remaining counted human-owned PRs —
plus one Codex-attributed dispatch and a state.json with unstamped PRs.
"""

import datetime as dt
import io
import json
import os
import shutil
import subprocess
import sys
import tempfile
import time
import unittest
import uuid
from contextlib import contextmanager, redirect_stdout
from pathlib import Path
from types import SimpleNamespace
from unittest.mock import patch

SUBJECT = Path(__file__).resolve().parents[1] / "fleet-health"
if not SUBJECT.is_file():
    print("SKIP: fleet-health subject absent", file=sys.stderr)
    sys.exit(3)

import importlib.util  # noqa: E402

spec = importlib.util.spec_from_loader("fleet_health", loader=None)
fleet_health = importlib.util.module_from_spec(spec)
fleet_health.__file__ = str(SUBJECT)
exec(compile(SUBJECT.read_text(), str(SUBJECT), "exec"), fleet_health.__dict__)  # noqa: S102
fleet_github = fleet_health.fleet_github
sys.path.insert(0, str(SUBJECT.parent))
import fleet_host_load  # noqa: E402

try:
    import fleet_host_disk  # noqa: E402
except ImportError:
    fleet_host_disk = None

try:
    from fleet_perf_capture import write_capture_status  # noqa: E402
except ImportError:
    def write_capture_status(state_dir, value):
        (state_dir / "perf-capture-status.json").write_text(json.dumps(value))


GIB = 1 << 30


def _line(ts, source, msg):
    return f"[{ts} {source}] {msg}"


# The fixture's dispatcher boot. Every log line below sits on this day, so a
# window measured from real wall-clock now drifts off the fixture rather than
# tracking it. Tests exercising a relative --since derive their pinned clock
# from this instant instead of naming a date.
FIXTURE_BOOT = "2026-09-09T04:40:51Z"


def fixture_clock(hours):
    """An ISO-8601 instant `hours` after the fixture's dispatcher boot."""
    base = dt.datetime.fromisoformat(FIXTURE_BOOT.replace("Z", "+00:00"))
    return (base + dt.timedelta(hours=hours)).strftime("%Y-%m-%dT%H:%M:%SZ")


@contextmanager
def pinned_clock(instant):
    """Pin the report's notion of now for the duration of the block."""
    os.environ["FLEET_HEALTH_NOW"] = instant
    try:
        yield
    finally:
        os.environ.pop("FLEET_HEALTH_NOW", None)


@contextmanager
def pinned_timezone(name):
    previous = os.environ.get("TZ")
    os.environ["TZ"] = name
    time.tzset()
    try:
        yield
    finally:
        if previous is None:
            os.environ.pop("TZ", None)
        else:
            os.environ["TZ"] = previous
        time.tzset()


DISPATCHER_LOG = "\n".join([
    _line("2026-09-09T04:40:51Z", "dispatcher",
          "started (pid=61197, interval=10s, rearm=300s, "
          "timeout_cmd=gtimeout)"),
    _line("2026-09-09T04:40:53Z", "dispatcher",
          "merger: spawned tier-0 fleet-rebase (LLM pass only if it "
          "re-arms)"),
    _line("2026-09-09T04:40:53Z", "dispatcher", "dispatching epic-steward -> %28"),
    _line("2026-09-09T04:41:04Z", "dispatcher", "dispatching merger -> %30"),
    _line("2026-09-09T04:41:26Z", "dispatcher",
          "dispatching sonnet-reviewer -> %31 [target=review:engine:3103]"),
    _line("2026-09-09T04:43:41Z", "dispatcher",
          "dispatch for merger on %30 completed (pane returned to shell, "
          "outcome=no)"),
    _line("2026-09-09T04:44:17Z", "dispatcher",
          "dispatching worker -> %32 [class=opus effort=high "
          "target=conflict:engine:3081]"),
    _line("2026-09-09T04:44:17Z", "dispatcher",
          "merger: spawned tier-0 fleet-rebase (LLM pass only if it "
          "re-arms)"),
    _line("2026-09-09T04:44:28Z", "dispatcher", "dispatching merger -> %30"),
    _line("2026-09-09T04:45:20Z", "dispatcher",
          "dispatch for merger on %30 completed (pane returned to shell, "
          "outcome=no)"),
    _line("2026-09-09T04:45:53Z", "dispatcher",
          "dispatch for sonnet-reviewer on %31 completed (pane returned "
          "to shell, outcome=yes, target=review:engine:3103, "
          "verdict=finished)"),
    _line("2026-09-09T04:46:14Z", "dispatcher",
          "merger: spawned tier-0 fleet-rebase (LLM pass only if it "
          "re-arms)"),
    _line("2026-09-09T04:46:26Z", "dispatcher", "dispatching merger -> %31"),
    _line("2026-09-09T04:47:40Z", "dispatcher",
          "dispatch for merger on %31 completed (pane returned to shell, "
          "outcome=no)"),
    _line("2026-09-09T04:48:00Z", "dispatcher",
          "merger: spawned tier-0 fleet-rebase (LLM pass only if it "
          "re-arms)"),
    _line("2026-09-09T04:48:12Z", "dispatcher", "dispatching merger -> %31"),
    _line("2026-09-09T04:48:46Z", "dispatcher",
          "dispatch for merger on %31 completed (pane returned to shell, "
          "outcome=no)"),
    _line("2026-09-09T05:04:04Z", "dispatcher",
          "dispatching sonnet-reviewer -> %31 [target=review:game:900] "
          "runtime=codex"),
    _line("2026-09-09T05:07:31Z", "dispatcher",
          "dispatch for worker on %32 completed (pane returned to shell, "
          "outcome=yes, target=conflict:engine:3081, verdict=finished)"),
    _line("2026-09-09T05:08:30Z", "dispatcher",
          "dispatch for sonnet-reviewer on %31 completed (pane returned "
          "to shell, outcome=yes, target=review:game:900, "
          "verdict=finished, runtime=codex)"),
    _line("2026-09-09T05:09:00Z", "dispatcher",
          "worker: 3 consecutive dispatches claimed nothing "
          "(class=sonnet) — standing down; scout re-arms on new work"),
]) + "\n"

REBASE_LOG = """\
[2026-09-09T04:40:59Z fleet-rebase] done: attempted=2 cleared=1 merged=0 llm_remaining=5
[2026-09-09T04:40:59Z fleet-rebase] re-armed merger trigger for the LLM pass
[2026-09-09T04:44:21Z fleet-rebase] done: attempted=1 cleared=1 merged=0 llm_remaining=4
[2026-09-09T04:44:21Z fleet-rebase] re-armed merger trigger for the LLM pass
[2026-09-09T04:46:17Z fleet-rebase] done: attempted=1 cleared=1 merged=0 llm_remaining=5
[2026-09-09T04:46:17Z fleet-rebase] re-armed merger trigger for the LLM pass
[2026-09-09T04:48:04Z fleet-rebase] done: attempted=1 cleared=1 merged=0 llm_remaining=4
[2026-09-09T04:48:04Z fleet-rebase] re-armed merger trigger for the LLM pass
"""

SCOUT_LOG = """\
[2026-09-09T04:41:19Z state-scout] triggered: sonnet-reviewer
[2026-09-09T04:42:16Z state-scout] no triggers (all projections unchanged)
[2026-09-09T04:44:11Z state-scout] triggered: worker, merger
[2026-09-09T04:46:04Z state-scout] triggered: merger
[2026-09-09T04:47:58Z state-scout] triggered: queue-manager(claim-cleanup), merger, epic-steward
"""

STATE_JSON = {
    "generated_at": "2026-09-09T05:10:00Z",
    "repos": {
        "engine": {"prs": [
            {"number": 3081, "labels": ["fleet:semantic-conflict"], "mergeable": "CONFLICTING"},
            {"number": 3103, "labels": ["fleet:approved", "fleet:author-codex"],
             "mergeable": "MERGEABLE"},
        ]},
        "game": {"prs": [
            {"number": 901, "labels": [{"name": "fleet:approved"}], "mergeable": "MERGEABLE"},
        ]},
    },
}


# Four worker dispatches on one pane, after an earlier one that never logged a
# completion. The dispatcher reloads in place while the last of the four runs.
UNPAIRED_START = _line("2026-06-25T10:00:00Z", "dispatcher", "dispatching worker -> %0")
PAIRED_DISPATCHES = [
    _line(f"2026-12-26T{ts}Z", "dispatcher", msg)
    for ts, msg in (
        ("21:00:57", "dispatching worker -> %0"),
        ("21:09:11", "dispatch for worker on %0 completed (pane returned to "
                     "shell, outcome=yes, verdict=finished)"),
        ("21:22:26", "dispatching worker -> %0"),
        ("21:29:27", "dispatch for worker on %0 completed (pane returned to "
                     "shell, outcome=yes, verdict=finished)"),
        ("21:41:45", "dispatching worker -> %0"),
        ("21:47:41", "dispatch for worker on %0 completed (pane returned to "
                     "shell, outcome=yes, verdict=finished)"),
        ("22:34:54", "dispatching worker -> %0"),
        ("22:37:22", "started (pid=4242, interval=10s)"),
        ("22:56:19", "dispatch for worker on %0 completed (pane returned to "
                     "shell, outcome=yes, verdict=finished)"),
    )
]
PAIRED_SECONDS = [494, 421, 356, 1285]


def build_fleet_dir(root, conf="FLEET_RUNTIMES=\"claude,codex\"\nFLEET_CROSS_PROVIDER_REVIEW=1\n"):
    root = Path(root)
    (root / "logs").mkdir(parents=True)
    (root / "logs" / "dispatcher.log").write_text(DISPATCHER_LOG)
    (root / "logs" / "fleet-rebase.log").write_text(REBASE_LOG)
    (root / "logs" / "state-scout.log").write_text(SCOUT_LOG)
    state = root / "state"
    for d in ("dispatch", "empty-streak", "runtime-problems", "runtime-cooldown"):
        (state / d).mkdir(parents=True)
    (state / "dispatcher.pid").write_text(str(os.getpid()))
    (state / "scout.pid").write_text("999999999")
    (state / "dispatch-mode").write_text("live\n")
    (state / "state.json").write_text(json.dumps(STATE_JSON))
    (state / "empty-streak" / "merger__sonnet").write_text("1\n")
    # A pre-`runtime` record for a still-running epic-steward; its pool
    # sidecar names the provider.
    (state / "dispatch" / "pane-28.json").write_text(json.dumps({
        "role": "epic-steward", "pane": "%28", "class": "opus",
        "dispatched_at": "2026-09-09T04:40:53Z", "dispatched_epoch": 1788928853,
        "claim_marker": 1, "agent": "pool-1"}))
    (root / "sessions").mkdir()
    (root / "sessions" / "pool-1.session.json").write_text(json.dumps({
        "session_id": "x", "role": "epic-steward", "runtime": "claude",
        "created_epoch": 1788928853}))
    (root / "alerts").mkdir()
    (root / "alerts" / "witness-roster.stuck").write_text("roster=opus-architect count=4033\n")
    (root / "fleet-up.conf").write_text(conf)
    return root


class Env(unittest.TestCase):
    """Every path is derived from --fleet-dir; nothing reads the caller's ~/.fleet."""

    def setUp(self):
        self._saved = {k: os.environ.pop(k, None) for k in
                       ("FLEET_STATE_DIR", "FLEET_SESSIONS_DIR", "FLEET_ALERTS_DIR",
                        "FLEET_CONF", "FLEET_DIR", "FLEET_HEALTH_NOW",
                        "FLEET_PUBLIC_TEXT_TERM_FILE", "HOME", "TZ", "IR_LOCK_ROOT",
                        "XDG_RUNTIME_DIR")}
        os.environ["TZ"] = "UTC"
        if hasattr(time, "tzset"):
            time.tzset()
        self.tmp = tempfile.TemporaryDirectory()
        self.root = build_fleet_dir(Path(self.tmp.name) / "fleet")
        self.home = Path(self.tmp.name) / "home"
        self.home.mkdir()
        os.environ["HOME"] = str(self.home)
        os.environ["IR_LOCK_ROOT"] = str(Path(self.tmp.name) / "locks")
        # The process-table probe reads the live host; pin it to the healthy
        # reading so no fixture depends on what is running where the suite runs.
        self._probe = fleet_health.scout_process_count
        fleet_health.scout_process_count = lambda: 1
        # The worktree sweep reads the live clones; pin it to the clean reading.
        self._sweep = fleet_health.collect_worktree_leaks
        self._saved.update({k: os.environ.pop(k, None) for k in
                            ("FLEET_DISK_MIN_GIB", "FLEET_DISK_TEMP_ROOT", "FLEET_ENGINE_ROOT")})
        # The host's own volumes may be under the floor; pin both to a roomy one.
        self.volumes = {"clones": (100 * GIB, 200 * GIB), "temp": (100 * GIB, 200 * GIB)}
        self.measured = {}
        if fleet_host_disk:
            self._usage = fleet_host_disk.usage
            fleet_host_disk.usage = self.usage
        fleet_health.collect_worktree_leaks = lambda: {"leaks": [], "error": None}

    def tearDown(self):
        fleet_health.scout_process_count = self._probe
        fleet_health.collect_worktree_leaks = self._sweep
        if fleet_host_disk:
            fleet_host_disk.usage = self._usage
        self.tmp.cleanup()
        for k, v in self._saved.items():
            # Pop first: a test that pins one of these must not leak it into
            # the next test when the caller's environment had it unset.
            os.environ.pop(k, None)
            if v is not None:
                os.environ[k] = v
        if hasattr(time, "tzset"):
            time.tzset()

    def usage(self, name, path):
        self.measured[name] = path
        reading = self.volumes[name]
        if isinstance(reading, Exception):
            raise reading
        free, total = reading
        return free, total - free, total

    def run_report(self, *args):
        out = io.StringIO()
        with redirect_stdout(out):
            rc = fleet_health.main(["--fleet-dir", str(self.root), "--json", *args])
        return rc, json.loads(out.getvalue())

    def run_report_at(self, instant, *args):
        """run_report with the report's notion of now pinned to `instant`."""
        with pinned_clock(instant):
            return self.run_report(*args)

    def test_last_and_open_sleep_gaps(self):
        gap = {"start": 0, "end": 3600, "seconds": 3600}
        (self.root / "state/host-gap.json").write_text(json.dumps({"last": gap, "open": gap}))
        _, report = self.run_report()
        text = fleet_health.render_text(report)
        for key in ("last", "open"):
            self.assertIn(f"Sleep gap ({key}) 1970-01-01T00:00:00Z to 1970-01-01T01:00:00Z", text)

    def test_public_text_term_file_is_informational(self):
        rc, report = self.run_report()
        self.assertFalse(report["public_text_terms"]["configured"])
        self.assertFalse(any("public text" in warning for warning in report["warnings"]))
        text = fleet_health.render_text(report)
        self.assertIn("public text terms not configured", text)
        default_terms = self.home / ".fleet" / "public-text-terms"
        default_terms.parent.mkdir()
        default_terms.write_text("fixture\n")
        _rc, configured = self.run_report()
        self.assertTrue(configured["public_text_terms"]["configured"])
        self.assertEqual(configured["public_text_terms"]["path"], str(default_terms))

    def test_public_text_term_file_override_is_reported(self):
        override = Path(self.tmp.name) / "override-terms"
        override.write_text("fixture\n")
        os.environ["FLEET_PUBLIC_TEXT_TERM_FILE"] = str(override)

        _rc, report = self.run_report()

        self.assertTrue(report["public_text_terms"]["configured"])
        self.assertEqual(report["public_text_terms"]["path"], str(override))

    def test_performance_capture_status_renders_and_warns_for_a_whole_window(self):
        status = {
            "written_at": "2026-09-09T05:00:00Z",
            "waiting_count": 2,
            "oldest_label_at": "2026-09-09T03:00:00Z",
            "reason": "live-dispatches",
            "reason_value": "3",
            "last_idle_at": "2026-09-09T04:00:00Z",
            "whole_window_count": 1,
        }
        write_capture_status(self.root / "state", status)
        rc, report = self.run_report_at("2026-09-09T06:00:00Z")
        capture = report["perf_capture"]
        self.assertEqual(rc, 1)
        self.assertEqual(capture["waiting_count"], 2)
        self.assertEqual(capture["oldest_wait"], "3h")
        self.assertEqual(capture["age"], "60m")
        self.assertEqual(capture["last_idle"], "2026-09-09T04:00:00Z")
        text = fleet_health.render_text(report)
        self.assertIn("capture     owed=2 oldest=3h", text)
        self.assertIn("reason=live-dispatches reason-value=3", text)
        self.assertTrue(any("waited through a whole window" in item
                            for item in report["warnings"]))

        status["whole_window_count"] = 0
        write_capture_status(self.root / "state", status)
        _rc, later = self.run_report_at("2026-09-09T07:00:00Z")
        self.assertEqual(later["perf_capture"]["oldest_wait"], "4h")
        self.assertEqual(later["perf_capture"]["age"], "2h")
        self.assertFalse(any("performance capture lane" in item
                             for item in later["warnings"]))

    def test_performance_capture_zero_status_clears_warning(self):
        status_path = self.root / "state" / "perf-capture-status.json"
        status_path.write_text(json.dumps({
            "written_at": "2026-09-09T05:00:00Z",
            "waiting_count": 0,
            "oldest_label_at": None,
            "reason": None,
            "reason_value": None,
            "last_idle_at": "2026-09-09T04:00:00Z",
            "whole_window_count": 0,
        }))
        _rc, report = self.run_report_at("2026-09-09T06:00:00Z")
        self.assertEqual(report["perf_capture"]["oldest_wait"], "none")
        self.assertIn("reason=none reason-value=none", fleet_health.render_text(report))
        self.assertFalse(any("performance capture lane" in item
                             for item in report["warnings"]))


class HostLoad(Env):
    def test_live_load_without_record(self):
        with patch.object(fleet_host_load, "current", return_value=(None, 14, None)):
            _, report = self.run_report()
        self.assertIn("Host load (1m): unavailable cores=14", fleet_health.render_text(report))
        self.assertIn("Last hour: no load readings", fleet_health.render_text(report))
        self.assertEqual(report["host_load"]["gate"], "open")
        self.assertFalse((self.root / "state/host-load.json").exists())

    def test_hour_and_independent_warnings(self):
        host = fleet_host_load
        now = int(dt.datetime.fromisoformat(fixture_clock(2).replace("Z", "+00:00")).timestamp())
        record = self.root / "state/host-load.json"
        for gate, offered in (("open", 14), ("closed", 14), ("open", 6)):
            with self.subTest(gate=gate, offered=offered):
                closed = gate == "closed"
                load = 30 if closed else 3
                rows = [host.Reading(t, t, load, 14, offered, 28,
                                     high_since=now - 120 if closed else None,
                                     pressure_since=now - 60 if closed and t >= now - 60 else None,
                                     closed_since=now - 60 if closed and t >= now - 60 else None)
                        for t in (now - 120, now - 60, now)]
                rows[-1].offered = 14
                rows.insert(0, host.Reading(now - 3601, 0, 100, 14, 6, 28))
                record.write_text(json.dumps([vars(r) for r in rows]))
                before = record.read_bytes()
                with patch.object(host, "current", return_value=(load, 14, 14)):
                    _, report = self.run_report_at(fixture_clock(2))
                self.assertEqual(before, record.read_bytes())
                self.assertEqual(report["host_load"]["gate"], gate)
                hour = report["host_load"]["hour"]
                self.assertEqual((hour["median"], hour["maximum"]), (load, load))
                self.assertEqual(hour["high_share"], int(closed))
                self.assertEqual(hour["closed_seconds"], 60 if closed else 0)
                self.assertEqual(hour["longest_high_all_offered_seconds"], 120 if closed else 0)
                warnings = " ".join(report["warnings"])
                self.assertEqual("Host load gate closed" in warnings, closed)
                self.assertEqual("Cores withheld" in warnings, offered < 14)
                self.assertIn(f"cores=14 offered=14 gate={gate}", fleet_health.render_text(report))
                _, later = self.run_report_at(fixture_clock(4))
                self.assertEqual(later["host_load"]["hour"]["samples"], 0)


class HostDisk(Env):
    def disk_warnings(self, report):
        return [w for w in report["warnings"] if w.startswith("Disk low")]

    def setUp(self):
        super().setUp()
        self.clones = Path(self.tmp.name) / "clones"
        self.temp = Path(self.tmp.name) / "agents" / "tmp"
        self.clones.mkdir()
        self.temp.mkdir(parents=True)
        os.environ["FLEET_ENGINE_ROOT"] = str(self.clones)
        os.environ["FLEET_DISK_TEMP_ROOT"] = str(self.temp)

    def test_readings_of_separate_volumes(self):
        self.volumes = {"clones": (50 * GIB, 200 * GIB), "temp": (90 * GIB, 100 * GIB)}
        _, report = self.run_report()
        self.assertEqual(report["disk"], {
            "clones": {"path": self.clones.resolve().as_posix(), "free_bytes": 50 * GIB,
                       "total_bytes": 200 * GIB, "used_percent": 75.0,
                       "floor_bytes": 32 * GIB, "error": None},
            "temp": {"path": self.temp.resolve().as_posix(), "free_bytes": 90 * GIB,
                     "total_bytes": 100 * GIB, "used_percent": 10.0,
                     "floor_bytes": 32 * GIB, "error": None}})
        self.assertEqual(self.measured, {name: row["path"] for name, row in report["disk"].items()})
        self.assertEqual(self.disk_warnings(report), [])
        self.assertIn("Disk: clones 50.0 GiB free (75% used); temp 90.0 GiB free (10% used); "
                      "launch floor 32 GiB", fleet_health.render_text(report))

    def test_boundary_names_the_volume(self):
        at, below = (32 * GIB, 100 * GIB), (32 * GIB - 1, 100 * GIB)
        for volumes, named in (((at, at), []), ((below, at), ["clones"]), ((at, below), ["temp"]),
                               ((below, below), ["clones", "temp"])):
            with self.subTest(named=named):
                self.volumes = dict(zip(("clones", "temp"), volumes))
                rc, report = self.run_report()
                warnings = self.disk_warnings(report)
                self.assertEqual([w.split(": ")[1].split()[0] for w in warnings], named)
                for warning in warnings:
                    self.assertIn("floor 32 GiB", warning)
                    self.assertEqual(rc, 1)

    def test_unreadable_volume_warns(self):
        self.volumes["temp"] = PermissionError("no")
        _, report = self.run_report()
        self.assertIsNone(report["disk"]["temp"]["free_bytes"])
        self.assertEqual(len(self.disk_warnings(report)), 1)
        self.assertIn("cannot read the volume: PermissionError", self.disk_warnings(report)[0])
        self.assertIn("temp unreadable", fleet_health.render_text(report))

    def test_conf_floor(self):
        self.volumes["temp"] = (10 * GIB, 100 * GIB)
        for text, warned in (("10", False), ("10.5", True), ("0", False), ("many", True),
                             ("0 # disable admission", False), ("'0'  # off", False),
                             ("$((4 + 5))", False), ("9; FLEET_DISK_MIN_GIB=11", True),
                             ("${FLEET_DISK_MIN_GIB:-9}", False), ("", True)):
            with self.subTest(floor=text):
                (self.root / "fleet-up.conf").write_text(f"FLEET_DISK_MIN_GIB={text}\n")
                _, report = self.run_report()
                self.assertEqual(bool(self.disk_warnings(report)), warned)

    def test_conf_floor_wins_over_the_environment(self):
        self.volumes["temp"] = (10 * GIB, 100 * GIB)
        os.environ["FLEET_DISK_MIN_GIB"] = "11"
        for text, warned in (("FLEET_DISK_MIN_GIB=9 # GiB", False), ("OTHER=1", True)):
            with self.subTest(conf=text):
                (self.root / "fleet-up.conf").write_text(text + "\n")
                _, report = self.run_report()
                self.assertEqual(bool(self.disk_warnings(report)), warned)

    def test_test_seams_in_the_conf_are_ignored(self):
        (self.root / "fleet-up.conf").write_text("export FLEET_DISK_TEMP_ROOT=/\n")
        _, report = self.run_report()
        self.assertEqual(report["disk"]["temp"]["path"], self.temp.resolve().as_posix())

    def test_settings_that_cannot_be_read_warn(self):
        def failed(_conf):
            raise OSError("no shell")
        self.addCleanup(setattr, fleet_host_disk, "conf_settings", fleet_host_disk.conf_settings)
        fleet_host_disk.conf_settings = failed
        _, report = self.run_report()
        self.assertEqual(len(self.disk_warnings(report)), 2)
        self.assertIn("cannot read the settings: OSError: no shell", self.disk_warnings(report)[0])

    def test_clones_root_set_only_in_the_conf(self):
        self.addCleanup(os.environ.__setitem__, "HOME", os.environ.get("HOME", ""))
        os.environ["HOME"] = Path(self.tmp.name).as_posix()
        other = Path(self.tmp.name) / "other"
        other.mkdir()
        conf = self.root / "fleet-up.conf"
        for value in (f'"{other.as_posix()}"', '"$HOME/other"  # the data volume'):
            with self.subTest(conf=value):
                conf.write_text(f"echo noise\nFLEET_ENGINE_ROOT={value}\n")
                os.environ["FLEET_ENGINE_ROOT"] = str(self.clones)
                _, report = self.run_report()
                self.assertEqual(report["disk"]["clones"]["path"], self.clones.resolve().as_posix())
                del os.environ["FLEET_ENGINE_ROOT"]
                _, report = self.run_report()
                self.assertEqual(report["disk"]["clones"]["path"], other.resolve().as_posix())
                self.assertEqual(self.measured["clones"], other.resolve().as_posix())

    def test_live_probe_reads_this_host(self):
        free, used, total = self._usage("temp", str(self.temp))
        self.assertGreater(total, 0)
        self.assertLessEqual(free + used, total)


class Dispatches(Env):
    def test_window_defaults_to_the_dispatcher_boot(self):
        rc, rep = self.run_report()
        self.assertEqual(rep["window"]["since"], "2026-09-09T04:40:51Z")

    def test_merger_no_ops_are_counted_and_warned(self):
        rc, rep = self.run_report()
        merger = rep["roles"]["merger"]
        self.assertEqual((merger["dispatches"], merger["productive"], merger["no_op"]), (4, 0, 4))
        self.assertEqual(merger["targeted"], 0)
        self.assertIn("merger: 4 of 4 completed dispatches did no work", rep["warnings"])
        self.assertEqual(rc, 1)

    def test_productive_roles_do_not_warn(self):
        rc, rep = self.run_report()
        rev = rep["roles"]["sonnet-reviewer"]
        self.assertEqual((rev["productive"], rev["no_op"], rev["targeted"]), (2, 0, 2))
        self.assertFalse(any(w.startswith("sonnet-reviewer:") for w in rep["warnings"]))

    def test_noop_verdict_with_outcome_no_is_tallied_as_a_no_op(self):
        log = self.root / "logs" / "dispatcher.log"
        log.write_text(log.read_text() + "\n".join([
            _line("2026-09-09T05:08:35Z", "dispatcher",
                  "dispatching worker -> %33 [class=opus effort=high "
                  "target=review:engine:3110]"),
            _line("2026-09-09T05:08:45Z", "dispatcher",
                  "dispatch for worker on %33 completed (pane returned to "
                  "shell, outcome=no, target=review:engine:3110, "
                  "verdict=noop)"),
        ]) + "\n")
        rc, rep = self.run_report()
        worker = rep["roles"]["worker"]
        self.assertEqual((worker["dispatches"], worker["productive"], worker["no_op"]),
                         (2, 1, 1))

    def test_runtime_attribution(self):
        rc, rep = self.run_report()
        self.assertEqual(rep["roles"]["sonnet-reviewer"]["runtimes"], {"codex": 1, "unknown": 1})
        # Running iteration with a pre-`runtime` record: sidecar by agent name.
        self.assertEqual(rep["roles"]["epic-steward"]["runtimes"], {"claude": 1})
        self.assertEqual(rep["roles"]["epic-steward"]["running"], 1)
        live = rep["live"][0]
        self.assertEqual((live["pane"], live["runtime"]), ("%28", "claude"))
        self.assertEqual(rep["runtimes"]["dispatch_split"]["codex"], 1)

    def test_durations(self):
        rc, rep = self.run_report()
        self.assertEqual(rep["roles"]["merger"]["max_s"], 157)
        self.assertEqual(rep["roles"]["merger"]["no_op_median_s"], 63)

    def test_over_cap_launches_are_tallied_per_role(self):
        # An elastic-cap launch carries `over-cap=<cap>` after its target in
        # the same bracket; the target must still parse and the launch pair
        # normally with its completion.
        log = self.root / "logs" / "dispatcher.log"
        log.write_text(log.read_text() + "\n".join([
            _line("2026-09-09T05:05:00Z", "dispatcher",
                  "dispatching worker -> %33 [class=opus effort=high "
                  "target=task:engine:3110 over-cap=1] runtime=claude"),
            _line("2026-09-09T05:06:00Z", "dispatcher",
                  "dispatch for worker on %33 completed (pane returned to "
                  "shell, outcome=yes, target=task:engine:3110, "
                  "verdict=finished, runtime=claude)"),
        ]) + "\n")
        rc, rep = self.run_report()
        worker = rep["roles"]["worker"]
        self.assertEqual((worker["dispatches"], worker["over_cap"], worker["productive"]),
                         (2, 1, 2))
        over = [d for d in rep["dispatches"] if d["over_cap"]]
        self.assertEqual([(d["pane"], d["class"], d["target"], d["seconds"]) for d in over],
                         [("%33", "opus", "task:engine:3110", 60)])
        self.assertEqual(rep["roles"]["merger"]["over_cap"], 0)
        text = fleet_health.render_text(rep)
        self.assertIn("over-cap=1", text)
        self.assertNotIn("over-cap=0", text)


class UnpairedDispatches(Env):
    def report(self, lines, since="2026-12-26T20:00:00Z"):
        (self.root / "logs" / "dispatcher.log").write_text("\n".join(lines) + "\n")
        return self.run_report_at("2026-12-26T23:00:00Z", "--since", since)[1]

    def test_an_unpaired_start_leaves_later_pairing_alone(self):
        worker = self.report([UNPAIRED_START, *PAIRED_DISPATCHES])["roles"]["worker"]
        self.assertEqual(
            (worker["dispatches"], worker["productive"], worker["lost"],
             worker["median_s"], worker["max_s"]),
            (4, 4, 0, 458, 1285))

    def test_an_unpaired_start_inside_the_window_is_lost(self):
        rep = self.report([UNPAIRED_START, *PAIRED_DISPATCHES], since="2026-06-01T00:00:00Z")
        self.assertEqual(
            [(d["outcome"], d["seconds"]) for d in rep["dispatches"][1:]],
            [("yes", s) for s in PAIRED_SECONDS])
        self.assertEqual(rep["dispatches"][0]["outcome"], "lost")

    def test_only_the_open_dispatch_of_a_pane_reads_as_running(self):
        (self.root / "state" / "dispatch" / "pane-0.json").write_text(
            json.dumps({"role": "worker", "pane": "%0", "runtime": "claude"}))
        rep = self.report([
            UNPAIRED_START,
            _line("2026-12-26T22:00:00Z", "dispatcher", "dispatching worker -> %0"),
        ], since="2026-06-01T00:00:00Z")
        self.assertEqual([d["outcome"] for d in rep["dispatches"]], ["lost", "running"])

    def test_a_dispatch_of_another_role_ends_the_unpaired_one(self):
        rep = self.report([
            UNPAIRED_START,
            _line("2026-12-26T20:10:00Z", "dispatcher", "dispatching merger -> %0"),
            _line("2026-12-26T20:11:00Z", "dispatcher",
                  "dispatch for merger on %0 completed (pane returned to shell, "
                  "outcome=no)"),
            *PAIRED_DISPATCHES[:2],
        ])
        self.assertEqual(rep["roles"]["merger"]["max_s"], 60)
        self.assertEqual(rep["roles"]["worker"]["max_s"], 494)

    def test_a_completion_after_a_dispatcher_start_pairs_with_its_own_start(self):
        rep = self.report([UNPAIRED_START, *PAIRED_DISPATCHES[-3:]])
        self.assertEqual(
            [(d["outcome"], d["seconds"]) for d in rep["dispatches"]],
            [("yes", PAIRED_SECONDS[-1])])


class TriggersAndLadder(Env):
    def test_trigger_sources(self):
        rc, rep = self.run_report()
        self.assertEqual(rep["triggers"]["scout"]["merger"], 3)
        self.assertEqual(rep["triggers"]["scout"]["queue-manager"], 1)
        self.assertEqual(rep["triggers"]["tier0_spawns"], 4)
        self.assertEqual(rep["triggers"]["standdowns"], {"worker": 1})

    def test_merger_ladder_waste_is_named(self):
        rc, rep = self.run_report()
        self.assertEqual(rep["rebase"]["runs"], 4)
        self.assertEqual(rep["rebase"]["llm_rearms"], 4)
        self.assertEqual(rep["rebase"]["totals"]["llm_remaining"], 18)
        self.assertTrue(any(w.startswith("merger ladder: tier-0 re-armed the LLM pass 4x")
                            for w in rep["warnings"]), rep["warnings"])

    def test_ladder_warning_needs_both_halves(self):
        # Re-arms with a productive LLM iteration are not waste.
        log = self.root / "logs" / "dispatcher.log"
        log.write_text(log.read_text().replace(
            "on %31 completed (pane returned to shell, outcome=no)",
            "on %31 completed (pane returned to shell, outcome=yes)", 1))
        rc, rep = self.run_report()
        self.assertFalse(any(w.startswith("merger ladder") for w in rep["warnings"]))


class Runtimes(Env):
    def test_unstamped_prs_are_informational_under_cross_provider_review(self):
        rc, rep = self.run_report()
        self.assertEqual(rep["runtimes"]["open_prs_unstamped"], ["engine#3081", "game#901"])
        self.assertEqual(rep["runtimes"]["open_prs_stamped"], 1)
        self.assertFalse(any("fleet:author-*" in w for w in rep["warnings"]))
        self.assertFalse(any("unstamped" in w for w in rep["warnings"]))

    def test_unstamped_is_silent_without_codex(self):
        (self.root / "fleet-up.conf").write_text('FLEET_RUNTIMES="claude"\n')
        rc, rep = self.run_report()
        self.assertEqual(rep["runtimes"]["configured"], ["claude"])
        self.assertFalse(any("fleet:author-*" in w for w in rep["warnings"]))

    def test_routing_problems_and_gate_alerts_surface(self):
        (self.root / "state" / "runtime-problems" / "abc.json").write_text(json.dumps(
            {"key": "route:review:engine:3081", "reason": "unstamped PR", "count": 7}))
        (self.root / "alerts" / "dispatch-gate-sonnet-reviewer").write_text("reason=route-failed\n")
        rc, rep = self.run_report()
        self.assertIn("runtime routing problem: route:review:engine:3081: unstamped PR (x7)",
                      rep["warnings"])
        self.assertIn("standing dispatch-gate alert: dispatch-gate-sonnet-reviewer",
                      rep["warnings"])

    def test_sub_threshold_routing_problem_lists_without_warning(self):
        (self.root / "state" / "runtime-problems" / "def.json").write_text(json.dumps(
            {"key": "route:review:engine:3804", "reason": "unstamped PR", "count": 1}))
        rc, rep = self.run_report()
        self.assertFalse(any(w.startswith("runtime routing problem:") for w in rep["warnings"]))
        self.assertTrue(any(p["key"] == "route:review:engine:3804"
                            for p in rep["runtimes"]["problems"]))

    def test_codex_presence_is_the_adapters_lookup(self):
        # The desktop app installs the CLI on no PATH; the adapter still starts it.
        missing = "FLEET_RUNTIMES includes codex but no Codex CLI was found"
        lookup = fleet_health.fleet_codex_host
        with patch.object(lookup, "codex_executable", return_value="C:/app/codex.exe"), \
                patch.object(fleet_health.shutil, "which", return_value=None):
            rc, rep = self.run_report()
        self.assertTrue(rep["runtimes"]["codex_cli_found"])
        self.assertNotIn(missing, rep["warnings"])
        self.assertIn("codex CLI=found", fleet_health.render_text(rep))
        with patch.object(lookup, "codex_executable", return_value=None):
            rc, rep = self.run_report()
        self.assertFalse(rep["runtimes"]["codex_cli_found"])
        self.assertIn(missing, rep["warnings"])
        self.assertIn("codex CLI=NOT FOUND", fleet_health.render_text(rep))

    def test_codex_cooldown(self):
        (self.root / "state" / "runtime-cooldown" / "codex.json").write_text(
            json.dumps({"until": 4102444800}))
        rc, rep = self.run_report()
        self.assertEqual(rep["runtimes"]["codex_cooldown_until"], 4102444800)
        self.assertIn("codex provider is in cooldown", rep["warnings"])


MASTER_CI_SHA = "0123456789abcdef0123456789abcdef01234567"
MASTER_CI_URL = "https://example.invalid/runs/1"
MASTER_CI_CREATED = "2026-09-09T05:00:00Z"


def master_ci_alert(workflow, sha=MASTER_CI_SHA, created=MASTER_CI_CREATED):
    return (f"master CI red: {workflow}\nworkflow={workflow}\nsha={sha}\n"
            f"created_at={created}\nurl={MASTER_CI_URL}\n")


class MasterCiAlerts(Env):
    """The scout's red-master alert renders with the run's identity and warns."""

    def _write(self, workflow, text=None):
        (self.root / "alerts" / f"scout-master-ci-{workflow}").write_text(
            master_ci_alert(workflow) if text is None else text)

    def _text(self, instant):
        out = io.StringIO()
        with pinned_clock(instant), redirect_stdout(out):
            fleet_health.main(["--fleet-dir", str(self.root)])
        return out.getvalue()

    def test_red_workflow_reports_name_sha_age_and_url_and_warns_once(self):
        self._write("fleet-tests.yml")
        rc, rep = self.run_report_at("2026-09-09T07:00:00Z")
        red = [a["master_ci"] for a in rep["alerts"] if a.get("master_ci")]
        self.assertEqual(red, [{"workflow": "fleet-tests.yml", "sha": MASTER_CI_SHA,
                                "created_at": MASTER_CI_CREATED, "url": MASTER_CI_URL,
                                "run_age_s": 2 * 3600}])
        warned = [w for w in rep["warnings"] if w.startswith("master CI red:")]
        self.assertEqual(len(warned), 1, warned)
        self.assertIn("fleet-tests.yml", warned[0])
        self.assertIn(MASTER_CI_SHA[:9], warned[0])
        self.assertIn(MASTER_CI_URL, warned[0])
        self.assertEqual(rc, 1)

    def test_text_row_carries_workflow_sha_age_and_url(self):
        self._write("fleet-tests.yml")
        text = self._text("2026-09-09T07:00:00Z")
        row = next(line for line in text.splitlines() if "master CI red: fleet-tests.yml" in line
                   and "sha" in line)
        self.assertIn(MASTER_CI_SHA[:9], row)
        self.assertIn("2h", row)
        self.assertIn(MASTER_CI_URL, row)

    def test_each_red_workflow_warns_separately(self):
        self._write("fleet-tests.yml")
        self._write("ci.yml")
        _, rep = self.run_report_at("2026-09-09T07:00:00Z")
        warned = sorted(w for w in rep["warnings"] if w.startswith("master CI red:"))
        self.assertEqual(len(warned), 2, warned)
        self.assertIn("ci.yml", warned[0])
        self.assertIn("fleet-tests.yml", warned[1])

    def test_unparseable_master_ci_alert_stays_a_generic_row_without_a_warning(self):
        self._write("broken.yml", "master CI red: broken.yml\nsha=abc\n")
        _, rep = self.run_report_at("2026-09-09T07:00:00Z")
        row = next(a for a in rep["alerts"] if a["name"] == "scout-master-ci-broken.yml")
        self.assertIsNone(row["master_ci"])
        self.assertFalse(any(w.startswith("master CI red:") for w in rep["warnings"]))
        self.assertIn("scout-master-ci-broken.yml", self._text("2026-09-09T07:00:00Z"))

    def test_other_alerts_keep_the_generic_shape(self):
        _, rep = self.run_report()
        row = next(a for a in rep["alerts"] if a["name"] == "witness-roster.stuck")
        self.assertNotIn("master_ci", row)
        self.assertEqual(row["line"], "roster=opus-architect count=4033")
        self.assertFalse(any(w.startswith("master CI red:") for w in rep["warnings"]))


NOT_STARTING_ANNOTATION = ("The job was not started because recent account payments have "
                           "failed or your spending limit needs to be increased.")


class ActionsNotStartingAlerts(Env):
    """The scout's never-started alert warns with the repo, since and annotation."""

    def _write(self, repo, text):
        (self.root / "alerts" / f"scout-actions-not-starting-{repo}").write_text(text)

    def test_alert_warns_with_repo_since_and_the_quoted_annotation(self):
        self._write("game", "actions not starting repo=game since=2026-10-24T05:01:00Z "
                            f"annotation='{NOT_STARTING_ANNOTATION}'\n")
        rc, rep = self.run_report_at("2026-10-24T07:00:00Z")
        warned = [w for w in rep["warnings"] if w.startswith("actions not starting on")]
        self.assertEqual(warned, [
            "actions not starting on game since 2026-10-24T05:01:00Z: "
            f'"{NOT_STARTING_ANNOTATION}"'])
        row = next(a for a in rep["alerts"]
                   if a["name"] == "scout-actions-not-starting-game")
        self.assertEqual(row["actions_not_starting"]["repo"], "game")
        self.assertEqual(row["age_s"], 2 * 3600 - 60)
        self.assertEqual(rc, 1)

    def test_alert_missing_its_repo_stays_a_generic_row_without_a_warning(self):
        self._write("broken", "actions not starting since=2026-10-24T05:01:00Z "
                              f"annotation='{NOT_STARTING_ANNOTATION}'\n")
        _, rep = self.run_report_at("2026-10-24T07:00:00Z")
        row = next(a for a in rep["alerts"]
                   if a["name"] == "scout-actions-not-starting-broken")
        self.assertIsNone(row["actions_not_starting"])
        self.assertFalse(any(w.startswith("actions not starting") for w in rep["warnings"]))

    def test_other_alerts_carry_no_never_started_record(self):
        _, rep = self.run_report()
        row = next(a for a in rep["alerts"] if a["name"] == "witness-roster.stuck")
        self.assertNotIn("actions_not_starting", row)


class DispatchLivenessAlerts(Env):
    def test_alert_warns_with_lane_start_and_targets(self):
        path = self.root / "alerts" / "dispatch-liveness-worker"
        path.write_text(
            "lane=worker reason=idle-with-work since=2026-09-09T04:00:00Z "
            "dispatchable=1 withheld=1 targets=task:engine:4979,review:engine:42\n"
            "target=task:engine:4979 status=dispatchable\n"
            "target=review:engine:42 status=withheld reason='GPU lease held' "
            "expires_at=2026-09-09T06:00:00Z\n")
        rc, report = self.run_report_at("2026-09-09T05:00:00Z")
        row = next(item for item in report["alerts"]
                   if item["name"] == "dispatch-liveness-worker")
        self.assertEqual(row["dispatch_liveness"]["lane"], "worker")
        self.assertEqual([item["target"] for item in
                          row["dispatch_liveness"]["targets"]],
                         ["task:engine:4979", "review:engine:42"])
        warned = [item for item in report["warnings"]
                  if item.startswith("dispatch lane worker stalled")]
        self.assertEqual(warned, [
            "dispatch lane worker stalled since 2026-09-09T04:00:00Z: "
            "idle-with-work; targets=task:engine:4979,review:engine:42"])
        self.assertEqual(rc, 1)


AUTOMERGE_LEDGER = "\n".join([
    json.dumps({"ts": "2026-09-08T20:00:00Z", "event": "merge", "repo": "jakildev/IrredenEngine",
                "pr": 2900, "class": "rebless"}),
    json.dumps({"ts": "2026-09-09T05:00:00Z", "event": "merge", "repo": "jakildev/IrredenEngine",
                "pr": 3101, "class": "rebless", "head": "a" * 40}),
    json.dumps({"ts": "2026-09-09T05:00:02Z", "event": "audit-complete",
                "repo": "jakildev/IrredenEngine", "pr": 3101}),
    json.dumps({"ts": "2026-09-09T05:10:00Z", "event": "merge", "repo": "jakildev/IrredenEngine",
                "pr": 3102, "class": "rebless", "head": "b" * 40}),
    json.dumps({"ts": "2026-09-09T05:10:01Z", "event": "audit-error",
                "repo": "jakildev/IrredenEngine", "pr": 3102, "step": "comment"}),
    json.dumps({"ts": "2026-09-09T06:00:00Z", "event": "rollback", "repo": "jakildev/IrredenEngine",
                "pr": 3101, "revert_pr": 3110}),
    "not json",
]) + "\n"

AUTOMERGE_LOG = "\n".join([
    _line("2026-09-09T05:00:00Z", "fleet-automerge",
          "PR #3103: refused: blocked by label fleet:has-nits (class=auto:rebless)"),
    _line("2026-09-09T05:00:03Z", "fleet-automerge",
          "run complete: candidates=3 merged=1 enabled=rebless"),
    _line("2026-09-09T05:10:02Z", "fleet-automerge",
          "run complete: candidates=2 merged=1 enabled=rebless"),
]) + "\n"


class AutomergeLane(Env):
    def write_lane(self, ledger=AUTOMERGE_LEDGER, log=AUTOMERGE_LOG,
                   conf='FLEET_RUNTIMES="claude,codex"\nFLEET_AUTOMERGE_CLASSES="rebless"\n'):
        (self.root / "logs" / "automerge-audit.log").write_text(ledger)
        (self.root / "logs" / "fleet-automerge.log").write_text(log)
        (self.root / "fleet-up.conf").write_text(conf)

    def test_no_ledger_reads_off_and_quiet(self):
        rc, report = self.run_report()
        a = report["automerge"]
        self.assertEqual((a["enabled"], a["merges"], a["rollbacks"], a["partial_audits"]),
                         ([], 0, 0, []))
        self.assertFalse([w for w in report["warnings"] if "auto-merge" in w])

    def test_counts_inside_the_window_and_warns_on_rollback_and_partial_audit(self):
        self.write_lane()
        rc, report = self.run_report()
        a = report["automerge"]
        self.assertEqual(a["enabled"], ["rebless"])
        self.assertEqual(a["merges"], 2, "the 2026-09-08 merge predates the boot window")
        self.assertEqual([m["pr"] for m in a["merged_prs"]], [3101, 3102])
        self.assertEqual(a["rollbacks"], 1)
        self.assertEqual(a["partial_audits"], [{"repo": "engine", "pr": 3102}])
        self.assertEqual((a["runs"], a["refusals"]), (2, 1))
        self.assertEqual(rc, 1)
        self.assertTrue(any("1 rollback(s) of an auto-merged PR" in w for w in report["warnings"]))
        self.assertTrue(any("audit incomplete on #3102" in w for w in report["warnings"]))

    def test_clean_week_is_the_widening_bar(self):
        ledger = "\n".join(json.dumps(e) for e in (
            {"ts": "2026-09-09T05:00:00Z", "event": "merge", "repo": "jakildev/IrredenEngine",
             "pr": 3101, "class": "rebless"},
            {"ts": "2026-09-09T05:00:02Z", "event": "audit-complete",
             "repo": "jakildev/IrredenEngine", "pr": 3101})) + "\n"
        self.write_lane(ledger=ledger)
        rc, report = self.run_report()
        a = report["automerge"]
        self.assertEqual((a["merges"], a["rollbacks"], a["partial_audits"]), (1, 0, []))
        self.assertFalse([w for w in report["warnings"] if "auto-merge" in w])

    def test_incomplete_rollback_scan_blocks_the_widening_bar(self):
        ledger = "\n".join(json.dumps(e) for e in (
            {"ts": "2026-09-09T05:00:00Z", "event": "merge", "repo": "jakildev/IrredenEngine",
             "pr": 3101, "class": "rebless"},
            {"ts": "2026-09-09T05:00:02Z", "event": "audit-complete",
             "repo": "jakildev/IrredenEngine", "pr": 3101},
            {"ts": "2026-09-09T06:00:00Z", "event": "rollback-scan-incomplete",
             "repo": "jakildev/IrredenEngine", "read": 1000, "recorded": 0})) + "\n"
        self.write_lane(ledger=ledger)
        rc, report = self.run_report()
        a = report["automerge"]
        self.assertEqual((a["rollbacks"], a["rollback_scans_incomplete"]), (0, 1))
        self.assertEqual(rc, 1)
        self.assertTrue(any("1 rollback scan(s) hit the search ceiling" in w
                            for w in report["warnings"]))

    def test_audits_pair_per_repo(self):
        game = fleet_health.REPO_SLUGS["game"]
        ledger = "\n".join(json.dumps(e) for e in (
            {"ts": "2026-09-09T05:00:00Z", "event": "merge", "repo": "jakildev/IrredenEngine",
             "pr": 3101, "class": "rebless"},
            {"ts": "2026-09-09T05:00:02Z", "event": "audit-complete",
             "repo": "jakildev/IrredenEngine", "pr": 3101},
            {"ts": "2026-09-09T05:05:00Z", "event": "merge", "repo": game, "pr": 3101,
             "class": "rebless"},
            {"ts": "2026-09-09T05:05:01Z", "event": "audit-error", "repo": game, "pr": 3101,
             "step": "label"})) + "\n"
        both_partial = ledger.replace('"event": "audit-complete"', '"event": "audit-error"')
        self.write_lane(ledger=ledger, conf='FLEET_AUTOMERGE_CLASSES="rebless"\n'
                                             'FLEET_AUTOMERGE_REPOS="engine game"\n')
        rc, report = self.run_report()
        a = report["automerge"]
        self.assertEqual(a["repos"], ["engine", "game"])
        self.assertEqual(a["partial_audits"], [{"repo": "game", "pr": 3101}],
                         "the engine PR's audit-complete does not close the game PR's audit")
        self.assertEqual([m["repo"] for m in a["merged_prs"]], ["engine", "game"])
        out = io.StringIO()
        with redirect_stdout(out):
            fleet_health.main(["--fleet-dir", str(self.root)])
        self.assertIn("merged PR #3101 (rebless) in game at 2026-09-09T05:05:00Z", out.getvalue())
        self.write_lane(ledger=both_partial, conf='FLEET_AUTOMERGE_CLASSES="rebless"\n'
                                                   'FLEET_AUTOMERGE_REPOS="engine game"\n')
        rc, report = self.run_report()
        self.assertEqual(report["automerge"]["partial_audits"],
                         [{"repo": "engine", "pr": 3101}, {"repo": "game", "pr": 3101}],
                         "same-number audits in two repos are two partial audits")
        self.assertTrue(any("audit incomplete on #3101, game#3101" in w
                            for w in report["warnings"]))
        out = io.StringIO()
        with redirect_stdout(out):
            fleet_health.main(["--fleet-dir", str(self.root)])
        self.assertIn("partial-audits=2", out.getvalue())

    def test_text_section_names_the_lane(self):
        self.write_lane()
        out = io.StringIO()
        with redirect_stdout(out):
            fleet_health.main(["--fleet-dir", str(self.root)])
        text = out.getvalue()
        self.assertIn("## Auto-merge lane (tier-0 fleet-automerge)", text)
        self.assertIn("enabled=rebless  repos=engine  runs=2 refusals=1  merges=2 rollbacks=1 "
                      "partial-audits=1", text)
        self.assertIn("merged PR #3101 (rebless) at 2026-09-09T05:00:00Z", text)


class CloneFreshnessAlerts(Env):
    ALERT_TIME = "2026-10-19T05:38:34Z"

    def make_clean(self):
        for name in ("dispatcher.log", "fleet-rebase.log", "state-scout.log"):
            (self.root / "logs" / name).write_text(
                "[2026-09-09T04:40:51Z dispatcher] started (pid=1)\n"
                if name == "dispatcher.log" else "")
        (self.root / "state" / "scout.pid").write_text(str(os.getpid()))
        (self.root / "fleet-up.conf").write_text('FLEET_RUNTIMES="claude"\n')
        (self.root / "alerts" / "witness-roster.stuck").unlink()

    def write_alert(self, detail=""):
        root = self.root / "IrredenEngine"
        suffix = f" detail='{detail}'" if detail else ""
        (self.root / "alerts" / "clone-freshness-IrredenEngine").write_text(
            f"clone-freshness skip: host=mac root={root} branch=master reason=dirty "
            f"count=2014 since={self.ALERT_TIME} remedy='inspect git -C {root} status, "
            "then ship the changes on a branch or discard them, along with any untracked "
            f"file that origin/master adds; the advance then resumes by itself'{suffix}\n")
        return root

    def test_alert_warns_with_full_fields_and_since_age(self):
        self.make_clean()
        root = self.write_alert()
        rc, rep = self.run_report_at("2026-10-20T17:28:00Z")
        warning = next(w for w in rep["warnings"] if w.startswith(
            "main clone advance skipped:"))
        self.assertEqual(rc, 1)
        for expected in (f"root={root}", "reason=dirty", "count=2014",
                         f"since={self.ALERT_TIME}", "the advance then resumes by itself"):
            self.assertIn(expected, warning)
        alert = next(a for a in rep["alerts"] if a["name"].startswith("clone-freshness-"))
        self.assertEqual(fleet_health.fmt_age(alert["age_s"]), "35h")
        self.assertEqual(alert["clone_freshness"]["remedy"],
                         f"inspect git -C {root} status, then ship the changes on a "
                         "branch or discard them, along with any untracked file that "
                         "origin/master adds; the advance then resumes by itself")

    def test_multiple_quoted_fields_parse_and_detail_warns(self):
        self.make_clean()
        self.write_alert("engine/foo.hpp")
        rc, rep = self.run_report_at("2026-10-20T17:28:00Z")
        warning = next(w for w in rep["warnings"] if w.startswith(
            "main clone advance skipped:"))
        self.assertEqual(rc, 1)
        self.assertIn("detail=engine/foo.hpp", warning)
        self.assertIn("the advance then resumes by itself", warning)

    def test_no_alert_stays_clean(self):
        self.make_clean()
        rc, rep = self.run_report_at("2026-10-20T17:28:00Z")
        self.assertEqual(rc, 0)
        self.assertFalse(any(w.startswith("main clone advance skipped:")
                             for w in rep["warnings"]))


class DaemonsAndWindow(Env):
    @unittest.skipUnless(os.name == "nt", "native-Windows pid probe")
    def test_windows_pid_probe_reads_native_and_msys_pids(self):
        # A native pid (the test's own) and a dead one go through OpenProcess.
        self.assertTrue(fleet_health._windows_pid_alive(os.getpid()))
        self.assertFalse(fleet_health._windows_pid_alive(999999999))
        # A bash-written pid file holds the MSYS2 pid, which only that
        # runtime's ps can see; skip when no MSYS2 bash is installed.
        msys_bash = Path(sys.executable).parents[2] / "usr" / "bin" / "bash.exe"
        if not msys_bash.is_file():
            self.skipTest("no MSYS2 bash beside the interpreter")
        # The trailing `true` keeps bash from tail-exec'ing the sleep, so the
        # printed pid stays bash's own and the kill below really ends it.
        proc = subprocess.Popen([str(msys_bash), "-c", "echo $$; sleep 5; true"],
                                stdout=subprocess.PIPE, text=True)
        try:
            msys_pid = int(proc.stdout.readline().strip())
            self.assertTrue(fleet_health._windows_pid_alive(msys_pid))
        finally:
            proc.kill()
            proc.wait(timeout=30)
        # A hard-killed MSYS2 process keeps its table row for a while; the
        # probe must read the row's WINPID as dead rather than trust the row.
        self.assertFalse(fleet_health._windows_pid_alive(msys_pid))

    def test_dead_scout_pid_warns(self):
        rc, rep = self.run_report()
        self.assertTrue(rep["daemons"]["dispatcher"]["alive"])
        self.assertFalse(rep["daemons"]["scout"]["alive"])
        self.assertIn("state-scout is not running", rep["warnings"])

    def test_duplicate_scouts_warn(self):
        fleet_health.scout_process_count = lambda: 6
        rc, rep = self.run_report()
        self.assertEqual(rep["daemons"]["scout"]["processes"], 6)
        self.assertIn(
            "6 fleet-state-scout daemons are running (expected 1): "
            "a launch failed to reap its predecessor; stop the extras",
            rep["warnings"])
        out = io.StringIO()
        with redirect_stdout(out):
            fleet_health.main(["--fleet-dir", str(self.root)])
        self.assertRegex(out.getvalue(), r"scout +pid=999999999 DEAD processes=6")

    def test_single_scout_is_quiet(self):
        rc, rep = self.run_report()
        self.assertEqual(rep["daemons"]["scout"]["processes"], 1)
        self.assertFalse([w for w in rep["warnings"] if "fleet-state-scout daemons" in w])

    def test_unreadable_process_table_is_quiet(self):
        fleet_health.scout_process_count = lambda: None
        rc, rep = self.run_report()
        self.assertIsNone(rep["daemons"]["scout"]["processes"])
        self.assertFalse([w for w in rep["warnings"] if "fleet-state-scout daemons" in w])
        out = io.StringIO()
        with redirect_stdout(out):
            fleet_health.main(["--fleet-dir", str(self.root)])
        self.assertNotIn("processes=", out.getvalue())

    def test_scout_daemon_argv_matcher(self):
        m = fleet_health.is_scout_daemon_argv
        for argv in (
            r"C:\msys64\mingw64\bin\python3.exe C:/x/scripts/fleet/fleet-state-scout",
            "/usr/bin/python3 /home/<account>/scripts/fleet/fleet-state-scout",
            "python3 fleet-state-scout",
            '"C:\\Program Files\\Python\\python.exe" "C:\\x\\fleet-state-scout"',
            "/opt/homebrew/Frameworks/Python.framework/Versions/3.14/Resources/"
            "Python.app/Contents/MacOS/Python /x/scripts/fleet/fleet-state-scout",
            "/usr/bin/python3 /x/fleet-state-scout --interval 5",
            "/usr/bin/python3 -u /x/fleet-state-scout --interval=5",
            "/usr/bin/python3 -uX utf8 /x/fleet-state-scout",
            "/usr/bin/python3 --option-of-a-later-python /x/fleet-state-scout",
        ):
            self.assertTrue(m(argv), argv)
        for argv in (
            r"C:\msys64\usr\bin\env.exe python3 /c/x/scripts/fleet/fleet-state-scout",
            "/usr/bin/python3 /x/fleet-state-scout --print-surface",
            "/usr/bin/python3 /x/fleet-state-scout --once",
            "/usr/bin/python3 /x/fleet-state-scout --interval 1 --exit-with-parent",
            "bash /x/scripts/fleet/fleet-state-scout",
            "/usr/bin/python3 - /x/fleet-state-scout",
            "/usr/bin/python3 -uc pass /x/fleet-state-scout",
            "/usr/bin/python3 /x/tests/test_fleet-state-scout_probe.py",
        ):
            self.assertFalse(m(argv), argv)

    def test_since_accepts_durations_and_iso(self):
        rc, rep = self.run_report("--since", "2026-09-09T05:00:00Z")
        self.assertEqual(set(rep["roles"]), {"sonnet-reviewer"})
        # A duration is measured from now, so the arm only means anything with
        # now pinned relative to the fixture: seven hours after the boot puts
        # every logged dispatch inside a 1-day window on any calendar date.
        rc, rep = self.run_report_at(fixture_clock(7), "--since", "1d")
        self.assertIn("merger", rep["roles"])

    def test_relative_window_drops_the_fixture_once_the_clock_moves_past_it(self):
        # The standing positive control: the same "1d" that reaches the
        # fixture at boot+7h must stop reaching it at boot+48h.
        rc, rep = self.run_report_at(fixture_clock(48), "--since", "1d")
        self.assertNotIn("merger", rep["roles"])
        # The emptiness is also what a real clock produces, so assert the
        # window boundary itself — boot+48h minus a day is a value only the
        # injected clock can yield.
        self.assertEqual(rep["window"]["since"], fixture_clock(24))

    def test_bad_pinned_clock_is_a_usage_error(self):
        out = io.StringIO()
        with pinned_clock("yesterday"), redirect_stdout(out):
            rc = fleet_health.main(["--fleet-dir", str(self.root), "--json"])
        self.assertEqual(rc, 2)

    def test_bad_since_is_a_usage_error(self):
        out = io.StringIO()
        with redirect_stdout(out):
            rc = fleet_health.main(["--fleet-dir", str(self.root), "--since", "yesterday"])
        self.assertEqual(rc, 2)

    def test_clean_fleet_exits_zero(self):
        for name in ("dispatcher.log", "fleet-rebase.log", "state-scout.log"):
            (self.root / "logs" / name).write_text(
                "[2026-09-09T04:40:51Z dispatcher] started (pid=1)\n"
                if name == "dispatcher.log" else "")
        (self.root / "state" / "scout.pid").write_text(str(os.getpid()))
        (self.root / "fleet-up.conf").write_text('FLEET_RUNTIMES="claude"\n')
        rc, rep = self.run_report()
        self.assertEqual(rep["warnings"], [])
        self.assertEqual(rc, 0)

    def test_text_rendering_via_cli(self):
        env = {k: v for k, v in os.environ.items() if not k.startswith("FLEET_")}
        env["HOME"] = self.tmp.name
        res = subprocess.run([sys.executable, str(SUBJECT), "--fleet-dir", str(self.root)],
                             capture_output=True, text=True, env=env, timeout=30)
        self.assertEqual(res.returncode, 1, res.stderr)
        self.assertIn("## Merger ladder", res.stdout)
        self.assertIn("merger: 4 of 4 completed dispatches did no work", res.stdout)
        self.assertIn("witness-roster.stuck", res.stdout)


class PlanWait(Env):
    """Clock: the longest-waiting record was stamped exactly 9 h before NOW."""

    NOW = "2026-09-09T15:00:00Z"
    NINE_HOURS = 9 * 3600

    def setUp(self):
        super().setUp()
        def issue(number, since=None, *labels, blocked=False):
            row = {"number": number, "labels": ["fleet:needs-plan", *labels], "blocked": blocked}
            return dict(row, plannable_since=since) if since else row
        (self.root / "state" / "state.json").write_text(json.dumps({"repos": {
            "engine": {"needs_plan": [
                issue(70, "2026-09-09T13:00:00Z"),
                issue(80, "2026-09-09T06:00:00Z", "fleet:planning-mac-pool-3"),
                issue(90, blocked=True), issue(91, None, "fleet:needs-human")]},
            "game": {"needs_plan": [issue(7, "2026-09-09T14:00:00Z")]}}}))

    def report(self, bound=None):
        conf = 'FLEET_RUNTIMES="claude"\n'
        if bound is not None:
            conf += f"FLEET_PLAN_WAIT_BOUND_SECONDS={bound}\n"
        (self.root / "fleet-up.conf").write_text(conf)
        rc, rep = self.run_report_at(self.NOW)
        return rc, rep, [w for w in rep["warnings"] if w.startswith("planning wait")]

    def test_count_and_longest_wait_read_only_stamped_records(self):
        _, rep, _ = self.report()
        self.assertEqual(rep["plan_wait"], {"count": 3, "bound_s": 7200, "longest": {
            "issue": "engine#80", "wait_s": self.NINE_HOURS, "claimed": True}})
        self.assertIn("  plannable issues=3 longest=9h engine#80 (planning claim held) bound=2h\n",
                      fleet_health.render_text(rep))

    def test_warns_past_the_bound_and_not_at_or_under_it(self):
        rc, _, warnings = self.report(self.NINE_HOURS - 1)
        self.assertEqual((rc, len(warnings)), (1, 1))
        self.assertIn("engine#80 has been plannable for 9h", warnings[0])
        self.assertIn("3 issue(s) wait for a plan", warnings[0])
        for bound in (self.NINE_HOURS, self.NINE_HOURS + 1):
            self.assertEqual(self.report(bound)[2], [])

    def test_zero_bound_reports_without_warning(self):
        _, rep, warnings = self.report(0)
        self.assertEqual(warnings, [])
        self.assertEqual(rep["plan_wait"]["longest"]["issue"], "engine#80")
        self.assertIn("engine#80 (planning claim held) bound=off", fleet_health.render_text(rep))

    def test_a_non_integer_bound_reads_as_the_default(self):
        _, rep, warnings = self.report("2h")
        self.assertEqual((rep["plan_wait"]["bound_s"], len(warnings)), (7200, 1))

    def test_no_state_file_reads_empty(self):
        (self.root / "state" / "state.json").unlink()
        _, rep, warnings = self.report()
        self.assertEqual((rep["plan_wait"]["count"], rep["plan_wait"]["longest"], warnings),
                         (0, None, []))


class RenderWatchHealth(Env):

    def enable(self, interval=100):
        (self.root / "fleet-up.conf").write_text(
            f'FLEET_RUNTIMES="claude"\nFLEET_RENDER_WATCH=1\n'
            f'FLEET_RENDER_WATCH_INTERVAL_SECS={interval}\n')

    def record(self, generated, red=0, tracker=None):
        path = self.root / "state" / "render-verify-controls" / "macos-debug" / "a.json"
        path.parent.mkdir(parents=True)
        rows = [{"verdict": "FAIL" if index < red else "PASS"} for index in range(3)]
        value = {"commit": "a" * 40, "preset": "macos-debug",
                 "generated_at": generated, "rows": rows}
        if tracker is not None:
            value["tracker"] = tracker
        path.write_text(json.dumps(value))

    def test_red_and_three_interval_staleness_each_warn_with_pinned_clock(self):
        self.enable(interval=100)
        self.record("2026-09-09T04:00:00Z", red=2, tracker=77)
        _, report = self.run_report_at("2026-09-09T04:06:00Z")
        warnings = [row for row in report["warnings"] if row.startswith("render watch")]
        self.assertEqual(len(warnings), 2, warnings)
        self.assertIn("2 of 3 rows tracker=#77", warnings[0])
        self.assertIn("overdue", warnings[1])

    def test_failed_latest_sweep_warns(self):
        self.enable()
        for outcome, label in (("failed", "failed"), ("build-failed", "build failed")):
            with self.subTest(outcome=outcome):
                (self.root / "state" / "render-watch-status.json").write_text(json.dumps({
                    "commit": "b" * 40, "outcome": outcome, "reason": "no display",
                }))
                _, report = self.run_report_at("2026-09-09T04:06:00Z")
                self.assertIn(f"render watch {label} at bbbbbbbbb: no display",
                              report["warnings"])

    def launched(self, instant):
        marker = self.root / "state" / "seen-hashes" / "render-watch.last-run"
        marker.parent.mkdir(exist_ok=True)
        epoch = dt.datetime.fromisoformat(instant.replace("Z", "+00:00")).timestamp()
        marker.write_text(f"{int(epoch)}\n")

    def completed(self, instant):
        (self.root / "state" / "render-watch-status.json").write_text(json.dumps({
            "commit": "b" * 40, "outcome": "green", "completed_at": instant,
        }))

    def assert_watch_line(self, line, last_launch):
        _, report = self.run_report_at("2026-09-09T04:06:00Z")
        self.assertEqual(report["render_watch"]["last_launch_at"], last_launch)
        self.assertIn(f"## Render watch\n  {line}\n", fleet_health.render_text(report))

    def test_enabled_watch_shows_a_launch_with_no_sweep_result(self):
        self.enable()
        self.launched("2026-09-09T03:00:00Z")
        self.assert_watch_line(
            "on  last-launch=2026-09-09T03:00:00Z  last-completed=unknown outcome=unknown",
            "2026-09-09T03:00:00Z")

    def test_disabled_watch_reads_off(self):
        self.assert_watch_line(
            "off  last-launch=unknown  last-completed=unknown outcome=unknown", None)

    def test_unreadable_marker_reads_unknown(self):
        self.enable()
        (self.root / "state" / "seen-hashes").mkdir(exist_ok=True)
        (self.root / "state" / "seen-hashes" / "render-watch.last-run").write_text("soon\n")
        self.assert_watch_line(
            "on  last-launch=unknown  last-completed=unknown outcome=unknown", None)

    def test_completed_sweep_shows_without_a_launch_marker(self):
        self.enable()
        self.completed("2026-09-01T00:00:00Z")
        self.assert_watch_line(
            "on  last-launch=unknown  last-completed=2026-09-01T00:00:00Z outcome=green", None)

    def test_launch_newer_than_the_last_completed_sweep_shows_both(self):
        self.enable()
        self.completed("2026-09-01T00:00:00Z")
        self.launched("2026-09-08T00:00:00Z")
        self.assert_watch_line(
            "on  last-launch=2026-09-08T00:00:00Z  "
            "last-completed=2026-09-01T00:00:00Z outcome=green",
            "2026-09-08T00:00:00Z")


class DecisionRoundHealth(Env):

    def enable(self):
        (self.root / "fleet-up.conf").write_text(
            'FLEET_RUNTIMES="claude"\nFLEET_DECISION_ROUNDS=1\n')
        (self.root / "state" / "host-profile").write_text("full\n")

    def snapshot(self, checked_at, verdict="open", threshold_since=None, **fields):
        value = {
            **fields,
            "checked_at": checked_at,
            "verdict": verdict,
            "count": 4,
            "oldest": "2026-09-09T00:00:00Z",
            "largest_gate": 5,
            "thresholds": {"round_interval_seconds": 10800,
                           "check_interval_seconds": 7200,
                           "quiet_hours_local": [22, 8]},
        }
        if threshold_since is not None:
            value["threshold_met_since"] = threshold_since
        (self.root / "state" / "decision-round-check.json").write_text(json.dumps(value))

    def test_report_names_snapshot_metrics_and_last_round(self):
        self.enable()
        self.snapshot("2026-09-09T10:00:00Z", threshold_since="2026-09-09T10:00:00Z")
        (self.root / "state" / "decision-round.json").write_text(
            json.dumps({"opened_at": "2026-09-09T09:00:00Z"}))
        _, report = self.run_report_at("2026-09-09T11:00:00Z")
        decision = report["decision_rounds"]
        self.assertEqual(decision["count"], 4)
        self.assertEqual(decision["oldest_age_s"], 39600)
        self.assertEqual(decision["last_round"], "2026-09-09T09:00:00Z")
        text = fleet_health.render_text(report)
        self.assertIn("waiting=4 oldest=11h largest-gate=5", text)

    def test_due_and_stopped_checks_warn_after_two_intervals(self):
        self.enable()
        self.snapshot("2026-09-09T08:00:00Z", threshold_since="2026-09-09T08:00:00Z")
        _, report = self.run_report_at("2026-09-09T12:01:00Z")
        self.assertIn(
            "decision rounds: threshold has been met for more than two intervals without a round",
            report["warnings"],
        )
        self.assertIn("decision rounds: last check ran 4h ago (more than two intervals)",
                      report["warnings"])

    def test_quiet_hours_and_disabled_or_satellite_states_do_not_warn(self):
        if not hasattr(time, "tzset"):
            self.skipTest("process-local timezone selection is unavailable")
        self.enable()
        self.snapshot("2026-09-09T04:50:00Z", threshold_since="2026-09-09T04:50:00Z")
        with pinned_timezone("America/Los_Angeles"):
            _, report = self.run_report_at("2026-09-09T15:30:00Z")
        self.assertFalse(any(row.startswith("decision rounds:") for row in report["warnings"]))
        (self.root / "state" / "host-profile").write_text("satellite\n")
        _, satellite = self.run_report_at("2026-09-09T12:01:00Z")
        self.assertFalse(any(row.startswith("decision rounds:") for row in satellite["warnings"]))
        self.assertIn("not running on satellite profile", fleet_health.render_text(satellite))

    def test_recent_check_round_since_and_disabled_do_not_warn(self):
        self.enable()
        self.snapshot("2026-09-09T08:00:00Z", threshold_since="2026-09-09T08:00:00Z")
        _, recent = self.run_report_at("2026-09-09T11:59:00Z")
        self.assertFalse(any(row.startswith("decision rounds:") for row in recent["warnings"]))
        (self.root / "state" / "decision-round.json").write_text(
            json.dumps({"opened_at": "2026-09-09T10:30:00Z"}))
        _, round_since = self.run_report_at("2026-09-09T12:01:00Z")
        self.assertNotIn(
            "decision rounds: threshold has been met for more than two intervals without a round",
            round_since["warnings"],
        )
        (self.root / "fleet-up.conf").write_text('FLEET_RUNTIMES="claude"\n')
        _, disabled = self.run_report_at("2026-09-09T12:01:00Z")
        self.assertFalse(any(row.startswith("decision rounds:") for row in disabled["warnings"]))
        self.assertIn("(disabled)", fleet_health.render_text(disabled))

    def test_missing_or_damaged_snapshot_is_safe(self):
        self.enable()
        _, missing = self.run_report_at("2026-09-09T11:00:00Z")
        self.assertIn(
            "decision rounds: no check has run for more than two intervals", missing["warnings"]
        )
        (self.root / "state" / "decision-round-check.json").write_text("{")
        _, damaged = self.run_report_at("2026-09-09T11:00:00Z")
        self.assertIn("decision rounds: last check snapshot is unreadable", damaged["warnings"])
        self.assertIn("last check: unreadable", fleet_health.render_text(damaged))

        self.snapshot("2026-09-09T10:00:00Z")
        value = json.loads((self.root / "state" / "decision-round-check.json").read_text())
        value["thresholds"] = "damaged"
        (self.root / "state" / "decision-round-check.json").write_text(json.dumps(value))
        _, damaged_fields = self.run_report_at("2026-09-09T11:00:00Z")
        self.assertIn("decision rounds: last check snapshot is unreadable",
                      damaged_fields["warnings"])

        self.snapshot("2026-09-09T10:00:00")
        _, naive_time = self.run_report_at("2026-09-09T11:00:00Z")
        self.assertIn("decision rounds: last check snapshot is unreadable",
                      naive_time["warnings"])

    def test_missing_snapshot_uses_dispatcher_boot_not_report_window(self):
        self.enable()
        log = self.root / "logs" / "dispatcher.log"
        log.write_text(DISPATCHER_LOG + _line(
            "2026-09-09T10:30:00Z", "dispatcher", "started (pid=70000, interval=10s)") + "\n")
        _, young_boot = self.run_report_at("2026-09-09T11:00:00Z", "--since", "7d")
        self.assertFalse(any(row.startswith("decision rounds:")
                             for row in young_boot["warnings"]))

        log.write_text(DISPATCHER_LOG)
        _, narrow_window = self.run_report_at("2026-09-09T11:00:00Z", "--since", "1h")
        self.assertIn("decision rounds: no check has run for more than two intervals",
                      narrow_window["warnings"])

    def test_failed_read_keeps_threshold_warning(self):
        self.enable()
        self.snapshot("2026-09-09T12:00:00Z", verdict="error",
                      threshold_since="2026-09-09T08:00:00Z")
        _, report = self.run_report_at("2026-09-09T12:01:00Z")
        self.assertIn(
            "decision rounds: threshold has been met for more than two intervals without a round",
            report["warnings"],
        )

    def test_failed_check_warns_and_shows_the_last_full_count(self):
        self.enable()
        self.snapshot("2026-09-09T12:00:00Z", verdict="error",
                      reason="could not read: scout cache stale\nor missing",
                      counted_at="2026-09-09T10:00:00Z")
        _, report = self.run_report_at("2026-09-09T12:01:00Z")
        self.assertIn("decision rounds: last check failed: scout cache stale or missing",
                      report["warnings"])
        self.assertIn("last-check=2026-09-09T12:00:00Z verdict=error "
                      "counted=2026-09-09T10:00:00Z", fleet_health.render_text(report))

    def test_failed_read_without_threshold_does_not_warn(self):
        self.enable()
        self.snapshot("2026-09-09T12:00:00Z", verdict="error")
        _, report = self.run_report_at("2026-09-09T12:01:00Z")
        self.assertNotIn(
            "decision rounds: threshold has been met for more than two intervals without a round",
            report["warnings"],
        )


class WorktreeLeaks(Env):
    """A worktree outside the pool layout is a named warning; a clean sweep clears it."""

    def _git(self, repo, *args):
        subprocess.run(["git", "-C", str(repo), *args], check=True, capture_output=True,
                       env={**os.environ, "GIT_AUTHOR_NAME": "t", "GIT_AUTHOR_EMAIL": "t@t",
                            "GIT_COMMITTER_NAME": "t", "GIT_COMMITTER_EMAIL": "t@t"})

    def setUp(self):
        super().setUp()
        fleet_health.collect_worktree_leaks = self._sweep
        base = Path(self.tmp.name)
        self._env = {k: os.environ.get(k) for k in ("FLEET_ENGINE_ROOT", "FLEET_REBASE_SCRATCH")}
        self.engine = base / "engine"
        os.environ["FLEET_ENGINE_ROOT"] = str(self.engine)
        os.environ["FLEET_REBASE_SCRATCH"] = str(base / "rebase-scratch")
        origin = base / "origin.git"
        subprocess.run(["git", "init", "-q", "--bare", "-b", "master", str(origin)], check=True)
        subprocess.run(["git", "clone", "-q", str(origin), str(self.engine)], check=True,
                       capture_output=True)
        (self.engine / "readme.txt").write_text("init\n")
        self._git(self.engine, "add", "readme.txt")
        self._git(self.engine, "-c", "commit.gpgsign=false", "commit", "-q", "-m", "init")
        self._git(self.engine, "push", "-q", "origin", "master")
        self.leak = base / "leak-p1"

    def tearDown(self):
        for k, v in self._env.items():
            os.environ.pop(k, None)
            if v is not None:
                os.environ[k] = v
        super().tearDown()

    def test_a_leak_creates_a_named_warning_and_a_clean_sweep_removes_it(self):
        self._git(self.engine, "worktree", "add", "-q", "--detach", str(self.leak))
        rc, rep = self.run_report()
        self.assertEqual([lk["path"].endswith("leak-p1") for lk in rep["worktree_leaks"]["leaks"]],
                         [True])
        warned = [w for w in rep["warnings"] if w.startswith("worktree outside the pool layout:")]
        self.assertEqual(len(warned), 1, warned)
        self.assertIn("leak-p1", warned[0])
        self.assertEqual(rc, 1)
        out = io.StringIO()
        with redirect_stdout(out):
            fleet_health.main(["--fleet-dir", str(self.root)])
        self.assertIn("## Worktrees outside the pool layout", out.getvalue())

        self._git(self.engine, "worktree", "remove", "--force", str(self.leak))
        _, rep = self.run_report()
        self.assertEqual(rep["worktree_leaks"], {"leaks": [], "error": None})
        self.assertFalse(any("worktree outside" in w for w in rep["warnings"]), rep["warnings"])

    def test_pool_worktrees_do_not_warn(self):
        pool = self.engine / ".claude" / "worktrees" / "pool-1"
        pool.parent.mkdir(parents=True)
        self._git(self.engine, "worktree", "add", "-q", "--detach", str(pool))
        _, rep = self.run_report()
        self.assertEqual(rep["worktree_leaks"]["leaks"], [])

    def test_render_watch_owned_worktree_does_not_warn(self):
        watch = self.root / "render-watch" / "worktree"
        watch.parent.mkdir(parents=True)
        self._git(self.engine, "worktree", "add", "-q", "--detach", str(watch))
        _, rep = self.run_report()
        self.assertEqual(rep["worktree_leaks"]["leaks"], [])

    def test_an_unlistable_clone_warns_and_keeps_the_readable_leaks(self):
        self._git(self.engine, "worktree", "add", "-q", "--detach", str(self.leak))
        game = self.engine / "creations" / "game"
        game.mkdir(parents=True)
        (game / ".git").write_text(f"gitdir: {Path(self.tmp.name) / 'no-such-gitdir'}\n")
        rc, rep = self.run_report()
        self.assertEqual([lk["path"].endswith("leak-p1") for lk in rep["worktree_leaks"]["leaks"]],
                         [True])
        self.assertIn("[game]", rep["worktree_leaks"]["error"] or "")
        failed = [w for w in rep["warnings"] if w.startswith("fleet-worktree-sweep failed:")]
        self.assertEqual(len(failed), 1, rep["warnings"])
        self.assertIn("git worktree list failed", failed[0])
        self.assertTrue(any("leak-p1" in w for w in rep["warnings"]), rep["warnings"])
        self.assertEqual(rc, 1)
        out = io.StringIO()
        with redirect_stdout(out):
            fleet_health.main(["--fleet-dir", str(self.root)])
        self.assertIn("(sweep failed: [game]", out.getvalue())

    def test_a_failed_sweep_warns_instead_of_reading_clean(self):
        fleet_health.collect_worktree_leaks = self._sweep
        real_run = fleet_health.subprocess.run
        fleet_health.subprocess.run = lambda *a, **k: subprocess.CompletedProcess(
            a[0], 2, "", "boom")
        try:
            _, rep = self.run_report()
        finally:
            fleet_health.subprocess.run = real_run
        self.assertTrue(any(w.startswith("fleet-worktree-sweep failed: exit 2")
                            for w in rep["warnings"]), rep["warnings"])


GH_NOW = "2026-09-29T12:00:00Z"


def _epoch(iso):
    return dt.datetime.fromisoformat(iso.replace("Z", "+00:00")).timestamp()


class SessionParkers(Env):
    """A live dispatch, its lease, and real processes as the writers of its rows."""

    HELPER = SUBJECT.parents[2] / "engine/tools/lib/quiet_window.py"
    PANE_WARNING = "pane %6 (worker): no session parker at "

    def setUp(self):
        super().setUp()
        self.assertEqual(fleet_health.QUIET_WINDOW, self.HELPER)
        self.quiet = fleet_health.load_quiet_window()
        self.launched = int(time.time()) - 600
        self.wrapper = self.process()
        self.parker = self.process()
        self.call = self.process()
        self.slept = []
        # fleet-health's own name for the module: subprocess sleeps through the
        # shared one while it waits for a child.
        self.enterContext(patch.object(fleet_health, "time",
                                       SimpleNamespace(**{**vars(time), "sleep": self.recheck})))
        self.on_recheck = lambda: None
        self.dispatch()
        self.meta = self.lease()
        self.row(self.parker, session=True)
        self.row(self.call, session=False)

    def recheck(self, seconds):
        self.slept.append(seconds)
        self.on_recheck()

    def process(self):
        child = subprocess.Popen([sys.executable, "-c", "input()"], stdin=subprocess.PIPE)
        self.addCleanup(self.end, child)
        return child

    def end(self, child):
        child.kill()
        child.communicate()

    def dispatch(self, **values):
        (self.root / "state/dispatch/pane-6.json").write_text(json.dumps({
            "role": "worker", "pane": "%6", "class": "opus", "agent": "pool-5",
            "dispatched_epoch": self.launched, "wrapper_pid": self.wrapper.pid, **values}))

    def lease(self, tag="dispatch-1", **values):
        meta = {"id": uuid.uuid4().hex, "tag": tag, "holder_pid": self.wrapper.pid,
                "owner_token": "", "created_at": self.launched + 1.5, **values}
        self.quiet.atomic_json(self.quiet.lease_path(tag) / "lease.json", meta)
        return meta

    def row(self, child, session, meta=None, **values):
        meta = meta or self.meta
        self.quiet.atomic_json(
            self.quiet.parker_dir(self.quiet.lease_path(meta["tag"]), meta) / f"{child.pid}.json",
            {"pid": child.pid, "owner_token": str(child.pid) if os.name == "nt" else "",
             "start_time": self.quiet.process_start(child.pid, str(child.pid)) or 0,
             "session": session, "state": "busy", **values})

    def read(self):
        """The dispatch's state and its warnings, which JSON and text must agree on."""
        _, report = self.run_report()
        warned = [line for line in report["warnings"] if "session parker" in line]
        text = fleet_health.render_text(report)
        for line in warned:
            self.assertIn(f"  - {line}\n", text)
        self.assertEqual("missing at" in text, bool(warned))
        return [row["state"] for row in report["session_parkers"]], warned

    def assert_missing(self):
        before = dt.datetime.now(dt.timezone.utc).replace(microsecond=0)
        states, warned = self.read()
        self.assertEqual(states, ["missing"])
        self.assertEqual(len(warned), 1)
        self.assertTrue(warned[0].startswith(self.PANE_WARNING), warned[0])
        stamp = warned[0][len(self.PANE_WARNING):].split(";")[0]
        self.assertGreaterEqual(fleet_health.parse_ts(stamp), before)

    def test_running_parker_is_quiet(self):
        self.assertEqual(self.read(), (["running"], []))
        self.assertEqual(self.slept, [])

    def test_killed_parker_warns_beside_a_live_call_row(self):
        self.end(self.parker)
        self.assert_missing()

    def test_parker_that_removed_its_row_warns(self):
        for row in self.quiet.parker_dir(self.quiet.lease_path("dispatch-1"),
                                         self.meta).glob(f"{self.parker.pid}.json"):
            row.unlink()
        self.assert_missing()

    def test_reused_pid_is_not_the_parker(self):
        self.row(self.parker, session=True, start_time=1)
        self.assert_missing()

    def test_unstamped_row_does_not_vouch_for_its_pid(self):
        """Without a start stamp the pid may name another live process."""
        self.row(self.parker, session=True, start_time=0)
        self.assertEqual(self.read(), (["unread"], []))
        self.row(self.process(), session=True)
        self.assertEqual(self.read(), (["running"], []))

    def test_unstamped_row_of_an_ended_parker_warns(self):
        self.row(self.parker, session=True, start_time=0)
        self.end(self.parker)
        self.assert_missing()

    def test_row_of_an_earlier_lease_on_the_tag_is_not_the_parker(self):
        self.lease()
        self.assert_missing()

    def test_report_leaves_the_lease_and_its_rows_alone(self):
        self.end(self.parker)
        root = self.quiet.ROOT
        before = {path: path.stat().st_mtime_ns for path in root.rglob("*")}
        self.assert_missing()
        self.assertEqual({path: path.stat().st_mtime_ns for path in root.rglob("*")}, before)

    def test_teardown_is_quiet(self):
        """The parker ends first and the lease goes just after it."""
        self.end(self.parker)
        self.on_recheck = lambda: (self.quiet.lease_path("dispatch-1") / "lease.json").unlink()
        self.assertEqual(self.read(), (["unleased"], []))
        self.assertEqual(self.slept, [fleet_health.SESSION_PARKER_RECHECK_S])
        self.assertEqual(self.read(), (["unleased"], []))

    def test_ended_dispatch_is_quiet(self):
        self.end(self.parker)
        self.end(self.wrapper)
        self.assertEqual(self.read(), (["unleased"], []))

    def test_new_lease_gets_time_to_start_its_parker(self):
        self.end(self.parker)
        self.launched = int(time.time()) - 10
        self.dispatch()
        self.lease()
        self.assertEqual(self.read(), (["starting"], []))

    def test_unleased_dispatch_and_a_leftover_lease_are_quiet(self):
        self.end(self.parker)
        self.dispatch(dispatched_epoch=self.launched + 60)
        self.assertEqual(self.read(), (["unleased"], []))

    def test_unreadable_lease_is_listed_and_not_called_missing(self):
        damaged = [json.dumps({**self.meta, "id": value}) for value in (None, self.meta["id"][:-1])]
        for text in ("{", *damaged):
            with self.subTest(text=text):
                (self.quiet.lease_path("dispatch-1") / "lease.json").write_text(text)
                self.assertEqual(self.read(), (["unread"], []))

    def test_damaged_lease_of_another_dispatch_hides_nothing(self):
        """It sorts on either side of this dispatch's lease."""
        for tag in ("aaa-other", "zzz-other"):
            other = self.lease(tag, holder_pid=self.call.pid)
            for text in ("{", json.dumps({**other, "id": other["id"][:-1]})):
                with self.subTest(tag=tag, text=text):
                    (self.quiet.lease_path(tag) / "lease.json").write_text(text)
                    self.assertEqual(self.read(), (["running"], []))
        self.end(self.parker)
        self.assert_missing()

    def test_damaged_lease_may_be_the_one_not_found(self):
        self.lease("aaa-other", holder_pid=self.call.pid, id="short")
        (self.quiet.lease_path("dispatch-1") / "lease.json").unlink()
        self.assertEqual(self.read(), (["unread"], []))

    def test_record_without_a_wrapper_reads_no_lease(self):
        self.dispatch(wrapper_pid=0)
        with patch.object(fleet_health, "load_quiet_window", side_effect=AssertionError):
            self.assertEqual(self.read(), ([], []))

    def test_lock_root_matches_the_wrapper(self):
        """The wrapper's own block, against the reader's spelling of the same default."""
        wrapper = (SUBJECT.parent / "fleet-dispatch-wrap").read_text()
        block = wrapper[wrapper.index('if [[ -z "${IR_LOCK_ROOT:-}" ]]'):]
        block = block[:block.index("\nfi\n") + 4]
        bash = shutil.which("bash") or "bash"
        for env in ({"IR_LOCK_ROOT": "/fixture/locks"}, {"XDG_RUNTIME_DIR": "/fixture/run"},
                    {"USER": "fixture"}):
            with self.subTest(env=env), patch.dict(os.environ, env):
                for name in {"IR_LOCK_ROOT", "XDG_RUNTIME_DIR"} - env.keys():
                    os.environ.pop(name, None)
                said = subprocess.run([bash, "-c", block + 'printf %s "$IR_LOCK_ROOT"'],
                                      capture_output=True, text=True, check=True).stdout
                self.assertEqual(os.path.realpath(said),
                                 os.path.realpath(fleet_health.quiet_lock_root()))


class GitHubCommands(Env):
    """`--since 1h`: per-actor GitHub CLI attempts from fleet_github's events."""

    # (minutes before GH_NOW, actor env, gh argv tail)
    EVENTS = [
        (30, {"FLEET_ROLE": "worker", "FLEET_RUNTIME": "claude"}, ["pr", "view", "1"]),
        (29, {"FLEET_ROLE": "worker", "FLEET_RUNTIME": "claude"}, ["issue", "edit", "2"]),
        (20, {"FLEET_ROLE": "sonnet-reviewer"}, ["api", "graphql", "-f", "query=q"]),
        (19, {"FLEET_ROLE": "sonnet-reviewer"}, ["api", "repos/o/r/pulls?per_page=100"]),
        (10, {"FLEET_GH_ACTOR": "scout", "FLEET_ROLE": "worker"}, ["pr", "list"]),
        (9, {"FLEET_GH_ACTOR": "dispatcher"}, ["api", "-X", "PATCH", "repos/o/r/issues/3"]),
        (5, {}, ["auth", "token"]),
        (60, {"FLEET_ROLE": "worker"}, ["pr", "view", "4"]),       # window's first instant
        (61, {"FLEET_ROLE": "worker"}, ["pr", "view", "5"]),       # just outside
    ]

    def setUp(self):
        super().setUp()
        self.events = self.root / "state" / "gh-accounting"
        for minutes, env, args in self.EVENTS:
            fleet_github.record(args, {**env, "FLEET_GH_EVENT_ROOT": str(self.events)},
                                now=_epoch(GH_NOW) - minutes * 60)
        hour = next(p for p in self.events.iterdir() if p.is_dir())
        (hour / ".1-2-3.json.tmp").write_text('{"ts": "2026-09-29T11:59:00Z", "actor": "scout"')
        (hour / "torn.json").write_text('{"ts": "2026-09-29T11:59:00Z", "act')

    def test_one_hour_rows_are_exact(self):
        rc, rep = self.run_report_at(GH_NOW, "--since", "1h")
        rows = rep["github"]["rows"]
        z = dict.fromkeys(("graphql_read", "graphql_write", "graphql_api", "rest", "other"), 0)
        self.assertEqual(rows, {
            "worker": {**z, "graphql_read": 2, "graphql_write": 1, "total": 3},
            "sonnet-reviewer": {**z, "graphql_api": 1, "rest": 1, "total": 2},
            "scout": {**z, "graphql_read": 1, "total": 1},
            "dispatcher": {**z, "rest": 1, "total": 1},
            "unknown": {**z, "other": 1, "total": 1},
        })
        self.assertEqual(rep["github"]["totals"]["total"], 8)
        self.assertEqual(rep["github"]["units"], "gh CLI command attempts")

    def test_text_table_matches_json(self):
        _, rep = self.run_report_at(GH_NOW, "--since", "1h")
        out = io.StringIO()
        with pinned_clock(GH_NOW), redirect_stdout(out):
            fleet_health.main(["--fleet-dir", str(self.root), "--since", "1h"])
        text = out.getvalue()
        section = text.split("## GitHub CLI commands (attempts, not API points)\n", 1)[1]
        table = {}
        for line in section.splitlines()[1:]:
            if not line.startswith("  ") or line.startswith("  actor"):
                break
            name, *nums = line.split()
            table[name] = [int(n) for n in nums]
        keys = ("graphql_read", "graphql_write", "graphql_api", "rest", "other", "total")
        expect = {a: [r[k] for k in keys] for a, r in rep["github"]["rows"].items()}
        expect["(all)"] = [rep["github"]["totals"][k] for k in keys]
        self.assertEqual(table, expect)

    def test_window_edge_moves_with_the_clock(self):
        later = (dt.datetime.fromisoformat(GH_NOW.replace("Z", "+00:00"))
                 + dt.timedelta(minutes=31)).strftime("%Y-%m-%dT%H:%M:%SZ")
        _, rep = self.run_report_at(later, "--since", "1h")
        worker = rep["github"]["rows"]["worker"]
        self.assertEqual(worker["graphql_read"], 0, "the 30-minute read is one minute outside")
        self.assertEqual(worker["graphql_write"], 1, "the 29-minute write sits on the window start")
        self.assertEqual(worker["total"], 1)

    def test_accounting_off_is_named_not_empty(self):
        import shutil
        shutil.rmtree(self.events)
        _, rep = self.run_report_at(GH_NOW, "--since", "1h")
        self.assertFalse(rep["github"]["recording"])
        self.assertEqual(rep["github"]["rows"], {})
        out = io.StringIO()
        with pinned_clock(GH_NOW), redirect_stdout(out):
            fleet_health.main(["--fleet-dir", str(self.root), "--since", "1h"])
        self.assertIn("accounting is off", out.getvalue())


if __name__ == "__main__":
    unittest.main()
