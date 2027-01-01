#!/usr/bin/env python3
"""A setting written in fleet-up.conf reaches the program that reads it.

fleet-up and fleet-dispatcher run as written, under a BASH_ENV hook that
wraps `exit`: it records each script's final state, then runs more of that
script's own code there. fleet-up stops where it fetches the engine clone, so
the hook runs its scout launch step against a stub scout. The dispatcher's
children are recorded by a python3 stub.
"""

import concurrent.futures
import json
import os
import re
import shlex
import shutil
import subprocess
import sys
import tempfile
import time
import unittest
from pathlib import Path
from typing import NamedTuple

FLEET = Path(__file__).resolve().parents[1]
SAMPLE = FLEET / "fleet-up.conf.sample"
BASH = shutil.which("bash") or "bash"

# Fills its line: the sample's prose also writes `NAME=1` at the start of one.
ASSIGNMENT = re.compile(
    r"""^\s*#?\s*([A-Z][A-Z0-9_]*)=(?:"([^"]*)"|'([^']*)'|(\S*))\s*(?:#.*)?$""")

WATCH_SETTINGS = {
    "FLEET_RENDER_WATCH": "1",
    "FLEET_RENDER_WATCH_INTERVAL_SECS": "604800",
    "FLEET_RENDER_WATCH_PRESET": "linux-debug",
}

# The scout's usage-gate inputs, which the dispatcher reads from the conf too.
GATE_SETTINGS = {
    "FLEET_DISPATCHER_USAGE_STALE_SECONDS": "1234",
    "FLEET_DISPATCHER_RESET_GRACE_SECONDS": "567",
    "FLEET_DISPATCHER_USAGE_GATE": "0.51",
    "FLEET_DISPATCHER_USAGE_GATE_GITHUB_CORE": "0.52",
    "FLEET_DISPATCHER_USAGE_GATE_GITHUB_GRAPHQL": "0.53",
}

HOOK = r"""
case "${0##*/}" in
    fleet-up|fleet-dispatcher) ;;
    fleet-gh-token) date() { echo 1000; }; return 0 ;;
    *) return 0 ;;
esac
exit() {
    local rc="${1:-$?}"
    if (( BASH_SUBSHELL == 0 )); then
        unset -f exit
        printf '%s\n' "${ENGINE:-}" "${GAME:-}" > "$PROBE_DIR/roots"
        export -p > "$PROBE_DIR/exported"
        if [[ -f "$PROBE_DIR/drive.sh" ]]; then
            ( set +e; source "$PROBE_DIR/drive.sh"; echo end ) > "$PROBE_DIR/observed"
        fi
    fi
    builtin exit "$rc"
}
"""


# Starts the scout the way fleet-up does.
SCOUT_LAUNCH = """
reap_stale_scout() { return 0; }
scout_cmd=fleet-state-scout
SCOUT_STARTUP_TIMEOUT_SECONDS=1
_gh_daemon_env=()
source "$PROBE_DIR/launch.sh"
"""

# The daemon's first tick, up to the wait a failed sign-in ends it with.
FIRST_TICK = """
fleet_select_github_identity() { return 1; }
sleep() { exit 0; }
main
"""


def sample_settings(sample_text):
    """{name: example value} for every assignment the sample shows, live or commented."""
    settings = {}
    for line in sample_text.splitlines():
        match = ASSIGNMENT.match(line)
        if match:
            value = next((g for g in match.groups()[1:] if g), "")
            settings[match.group(1)] = value or "probe"
    return settings


def altered(value):
    """Another value of the same kind, so one of the two differs from any default."""
    try:
        return str(int(value) + 1)
    except ValueError:
        return f"{value}x"


def names_setting(code, name):
    """Whether shell code spells this setting out, or a prefix it looks settings up by."""
    return any(token == name or (token.endswith("_") and name.startswith(token))
               for token in set(re.findall(r"\b[A-Z][A-Z0-9_]+", code)))


def parse_env(path):
    env = {}
    for line in path.read_text(encoding="utf-8", errors="replace").splitlines():
        name, sep, value = line.partition("=")
        if sep:
            env[name] = value
    return env


# One idle pool pane, for the drives that launch into it.
TMUX_STUB = r"""
[ -n "$STUB_PANE" ] || exit 1
case "$1 $*" in
    list-panes*) echo '%1|pool|zsh' ;;
    *pane_current_path*) echo /nowhere/pool-1 ;;
    send-keys*) echo "$*" >> "$PROBE_DIR/sent.log" ;;
esac
"""

# Waits for its caller to be stopped, so a watchdog never fires under load.
SLEEP_STUB = r"""
echo "$1" >> "$PROBE_DIR/sleeps.log"
exec >/dev/null 2>&1
n=0
while [ $n -lt 200 ] && kill -0 $PPID; do /bin/sleep 0.05; n=$((n + 1)); done
"""


def write_stub(path, body):
    path.write_text("#!/bin/sh\n" + body, encoding="utf-8")
    path.chmod(0o755)


class Probe:
    """One hermetic host: a HOME, a conf and the stubs the programs see."""

    def __init__(self, root, settings, caller_env=None, fleet=FLEET):
        self.root = Path(root)
        self.fleet = Path(fleet)
        self.home = self.root / "home"
        self.stubs = self.root / "stubs"
        self.out = self.root / "out"
        state = self.home / ".fleet" / "state"
        for directory in (self.stubs, self.out, state):
            directory.mkdir(parents=True)
        (state / "state.json").touch()
        self.conf = self.home / ".fleet" / "fleet-up.conf"
        self.conf.write_text(
            "".join(f"{k}={shlex.quote(v)}\n" for k, v in settings.items()),
            encoding="utf-8")
        (self.out / "hook.sh").write_text(HOOK, encoding="utf-8")
        fleet_up = (self.fleet / "fleet-up").read_text(encoding="utf-8")
        for name, step in (
                ("launch.sh", r'^if \[\[ -z "\$scout_cmd" \]\]; then$.*?^fi$'),
                ("campaigns.sh", r'^FLEET_CAMPAIGNS=.*?(?=^if \[\[ -d "\$GAME/)')):
            text = re.search(step, fleet_up, re.M | re.S).group(0)
            (self.out / name).write_text(text + "\n", encoding="utf-8")
        write_stub(self.stubs / "fleet-state-scout",
                   'env > "$PROBE_DIR/scout.tmp" && mv "$PROBE_DIR/scout.tmp" '
                   '"$PROBE_DIR/scout.env"\n')
        write_stub(self.stubs / "python3",
                   'env > "$PROBE_DIR/child.env"\n'
                   'case "$1" in *fleet_host_gap.py) exit 0 ;; esac\n'
                   f'exec {shlex.quote(sys.executable)} "$@"\n')
        write_stub(self.stubs / "tmux", TMUX_STUB)
        write_stub(self.stubs / "claude", 'echo "$2" >> "$PROBE_DIR/claude.log"\n')
        write_stub(self.stubs / "sleep", SLEEP_STUB)
        write_stub(self.stubs / "openssl", 'cat >/dev/null; echo "$*"\n')
        write_stub(self.stubs / "curl", 'printf "%s\\n" "$@" > "$PROBE_DIR/observed"; exit 1\n')
        write_stub(self.stubs / "fleet-claim", 'echo "$*" >> "$PROBE_DIR/claims.log"; exit 1\n')
        for name in ("gh", "pgrep"):
            write_stub(self.stubs / name, "exit 1\n")
        self.env = {
            "HOME": str(self.home),
            "PATH": os.pathsep.join((str(self.stubs), "/usr/bin", "/bin")),
            "FLEET_CONF": str(self.conf),
            "BASH_ENV": str(self.out / "hook.sh"),
            "PROBE_DIR": str(self.out),
            "FLEET_LOAD_AVG": "0",
            "FLEET_DISK_MIN_GIB": "0",
            "FLEET_SESSION": "fleet-config-routes",
            **(caller_env or {}),
        }

    def _run(self, program, *argv, drive=""):
        if drive:
            (self.out / "drive.sh").write_text(drive, encoding="utf-8")
        return subprocess.run([BASH, str(self.fleet / program), *argv], env=self.env,
                              capture_output=True, text=True, timeout=60, check=False)

    def python(self, *argv):
        """A program's output, with this probe's own paths taken out."""
        result = subprocess.run([sys.executable, *map(str, argv)], env=self.env,
                                capture_output=True, text=True, timeout=60, check=False)
        return (result.stdout + result.stderr).replace(str(self.root), "")

    def fleet_up(self):
        """The environment the scout launches with."""
        result = self._run("fleet-up", drive=SCOUT_LAUNCH)
        scout_env = self.out / "scout.env"
        deadline = time.monotonic() + 20
        while not scout_env.exists():
            if time.monotonic() > deadline:
                raise AssertionError(f"the scout never launched:\n{result.stderr}")
            time.sleep(0.05)
        return parse_env(scout_env)

    def dispatcher(self):
        """The environment of the first child a daemon tick starts."""
        result = self._run("fleet-dispatcher", "--gate-status", "shared", drive=FIRST_TICK)
        child = self.out / "child.env"
        if not child.exists():
            raise AssertionError(f"the dispatcher ran no child:\n{result.stderr}")
        return parse_env(child)

    def drive(self, drive):
        """What the drive's program does with this conf."""
        argv = ("--gate-status", "shared") if drive.program == "fleet-dispatcher" else ()
        result = self._run(drive.program, *argv, drive=drive.script)
        observed = self.out / "observed"
        text = observed.read_text(encoding="utf-8") if observed.exists() else ""
        if not text or (drive.script and not text.endswith("end\n")):
            raise AssertionError(f"{drive.program} was not driven to its end:\n"
                                 f"{drive.script}\n{text}\n{result.stderr}")
        return text.replace(str(self.root), "")

    def roots(self):
        return (self.out / "roots").read_text(encoding="utf-8").splitlines()

    def exported(self):
        env = {}
        for line in (self.out / "exported").read_text(encoding="utf-8").splitlines():
            words = shlex.split(line)
            if len(words) == 3 and "=" in words[2]:
                name, _, value = words[2].partition("=")
                env[name] = value
        return env


class Case(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory(prefix="fleet-config-routes-")
        self.addCleanup(tmp.cleanup)
        self.tmp = Path(tmp.name).resolve()
        self.probes = 0

    def probe(self, settings, caller_env=None, fleet=FLEET):
        self.probes += 1
        return Probe(self.tmp / str(self.probes), settings, caller_env, fleet)


class ScoutLaunch(Case):
    def test_render_watch_settings_reach_the_scout(self):
        env = self.probe(WATCH_SETTINGS).fleet_up()
        self.assertEqual({k: env.get(k) for k in WATCH_SETTINGS}, WATCH_SETTINGS)
        self.assertEqual(env.get("FLEET_GH_ACTOR"), "scout")

    def test_omitted_settings_leave_the_watch_off(self):
        env = self.probe({}).fleet_up()
        self.assertEqual([k for k in WATCH_SETTINGS if k in env], [])
        self.assertEqual(env.get("FLEET_GH_ACTOR"), "scout")

    def test_usage_gate_settings_reach_the_scout(self):
        env = self.probe(GATE_SETTINGS).fleet_up()
        self.assertEqual({k: env.get(k) for k in GATE_SETTINGS}, GATE_SETTINGS)

    def test_a_blank_setting_reaches_the_scout_blank(self):
        env = self.probe(dict.fromkeys(GATE_SETTINGS, "")).fleet_up()
        self.assertEqual({k: env.get(k) for k in GATE_SETTINGS}, dict.fromkeys(GATE_SETTINGS, ""))

    def test_caller_environment_wins_over_the_conf(self):
        caller = {"FLEET_RENDER_WATCH": "0"}
        env = self.probe(WATCH_SETTINGS, caller).fleet_up()
        self.assertEqual(env.get("FLEET_RENDER_WATCH"), "0")
        self.assertEqual(env.get("FLEET_RENDER_WATCH_PRESET"), "linux-debug")


class ConfOnlySettings(Case):
    def test_first_pass_review_class_reaches_its_reader(self):
        env = self.probe({"FLEET_REVIEW_FIRST_PASS_CLASS": "sonnet"}).dispatcher()
        sys.path.insert(0, str(FLEET))
        self.addCleanup(sys.path.remove, str(FLEET))
        import fleet_runtime
        stamped = {"review_class": "opus"}
        self.assertEqual(
            fleet_runtime.review_class("sonnet-reviewer", "sonnet", stamped, env), "sonnet")

    def test_engine_root_reaches_both_programs(self):
        engine = str(self.tmp / "elsewhere")
        expected = [engine, f"{engine}/creations/game"]
        for name in ("fleet_up", "dispatcher"):
            with self.subTest(program=name):
                probe = self.probe({"FLEET_ENGINE_ROOT": engine})
                getattr(probe, name)()
                self.assertEqual(probe.roots(), expected)

    def test_caller_engine_root_wins_over_the_conf(self):
        engine = str(self.tmp / "from-env")
        for name in ("fleet_up", "dispatcher"):
            with self.subTest(program=name):
                probe = self.probe({"FLEET_ENGINE_ROOT": str(self.tmp / "from-conf")},
                                   {"FLEET_ENGINE_ROOT": engine})
                getattr(probe, name)()
                self.assertEqual(probe.roots()[0], engine)


class Drive(NamedTuple):
    """Program code that behaves differently for each of these settings.

    The script runs in the program's final state and prints what that code does.
    It must not name a setting: only the program may read the conf.
    """

    program: str
    settings: dict
    script: str = ""
    base: dict = {}


def worker_slice(model, count):
    tasks = [{"issue": f"#{n}", "model": model, "effort": None, "owner": "free",
              "blocked": False, "repo": "engine"} for n in range(1, count + 1)]
    body = json.dumps({"tasks_open": tasks, "feedback_prs": [], "needs_plan": []})
    return ('mkdir -p "$STATE_DIR/projections" "$DISPATCH_DIR" "$TRIGGERS_DIR"\n'
            f"echo '{body}' > \"$STATE_DIR/projections/worker.json\"\n")


APP_IDENTITY = {
    "FLEET_GH_APP_ID": "1", "FLEET_GH_APP_INSTALLATION_ID": "1",
    "FLEET_GH_APP_KEY_PATH": "/dev/null",
}

DRIVES = (
    Drive("fleet-dispatcher", {
        "FLEET_SMOKE_WORKER": "0", "FLEET_EPIC_STEWARD": "1", "FLEET_DESIGN_ANSWERER": "1",
        "FLEET_CATCHUP_ON_BOOT": "1", "FLEET_DISPATCH_ROLES": "worker",
        "FLEET_FEEDBACK_REVIEW": "1", "FLEET_TRIAGE": "1",
    }, """
mkdir -p "$TRIGGERS_DIR"
for role in "${ALL_DISPATCHABLE_ROLES[@]}"; do
    : > "$TRIGGERS_DIR/$role"
    echo "$role served: $(count_panes_reserved_for_other_roles none)"
    rm "$TRIGGERS_DIR/$role"
done
"""),
    Drive("fleet-dispatcher", {
        "FLEET_MODEL_FABLE": "probe-model", "FLEET_MODEL_OPUS": "probe-model",
        "FLEET_MODEL_SONNET": "probe-model", "FLEET_MODEL_MERGER": "probe-model",
        "FLEET_MODEL_OPUS_REVIEWER": "probe-model", "FLEET_MODEL_DESIGN_ANSWERER": "probe-model",
        "FLEET_MODEL_FABLE_FALLBACK": "probe-model", "FLEET_MODEL_FEEDBACK_REVIEW": "probe-model",
        "FLEET_EFFORT_WORKER": "low", "FLEET_EFFORT_OPUS_WORKER": "low",
        "FLEET_EFFORT_OPUS_REVIEWER": "low", "FLEET_EFFORT_MERGER": "low",
        "FLEET_EFFORT_SONNET_REVIEWER": "low", "FLEET_EFFORT_SMOKE_WORKER": "low",
        "FLEET_EFFORT_EPIC_STEWARD": "low", "FLEET_EFFORT_DESIGN_ANSWERER": "low",
        "FLEET_EFFORT_FEEDBACK_REVIEW": "low",
    }, """
for role in "${ALL_DISPATCHABLE_ROLES[@]}"; do build_dispatch_command "$role" pane-1; done
"""),
    Drive("fleet-dispatcher", {
        "FLEET_CAP_MODE": "strict", "FLEET_CONCURRENCY_SMOKE_WORKER": "3",
        "FLEET_CONCURRENCY_EPIC_STEWARD": "3", "FLEET_CONCURRENCY_DESIGN_ANSWERER": "3",
        "FLEET_CONCURRENCY_WORKER": "2", "FLEET_CONCURRENCY_OPUS_WORKER": "2",
        "FLEET_CONCURRENCY_SONNET_AUTHOR": "2", "FLEET_CONCURRENCY_SONNET_REVIEWER": "2",
        "FLEET_CONCURRENCY_OPUS_REVIEWER": "3", "FLEET_CONCURRENCY_MERGER": "3",
        "FLEET_CONCURRENCY_TRIAGE": "3", "FLEET_CONCURRENCY_FEEDBACK_REVIEW": "3",
    }, """
for role in "${ALL_DISPATCHABLE_ROLES[@]}"; do
    for active in 1 4; do
        role_dispatch_capacity "$role" "$active" 5
        echo "$role with $active running may start $DISPATCH_ROLE_HEADROOM more"
    done
done
"""),
    Drive("fleet-dispatcher", {"FLEET_CONCURRENCY_MODEL_FABLE": "0"},
          worker_slice("fable", 1) + """
resolve_worker_class worker
echo "class=$DISPATCH_CLASS defer=$DISPATCH_DEFER"
"""),
    Drive("fleet-dispatcher", {"FLEET_TARGET_DISPATCH_CAP": "2"}, """
DISPATCH_CLASS=opus
target_dispatch_note task:engine:1 2
claim_target task:engine:1 pool-1
echo "$CLAIM_TARGET_ERROR"
"""),
    Drive("fleet-dispatcher", {"FLEET_TARGET_DISPATCH_COUNT_TTL": "3000000000"}, """
target_dispatch_note task:engine:1 2
touch -t 202001010000 "$(target_dispatch_count_file task:engine:1)"
target_dispatch_count task:engine:1
"""),
    *(Drive("fleet-dispatcher", {name: value}, "usage_gate_status daemon\n",
            {other: set_ for other, set_ in APP_IDENTITY.items() if other != name})
      for name, value in APP_IDENTITY.items()),
    Drive("fleet-dispatcher", {
        "FLEET_DISPATCHER_USAGE_STALE_SECONDS": "10000",
        "FLEET_DISPATCHER_RESET_GRACE_SECONDS": "10000",
    }, """
mkdir -p "$USAGE_DIR"
export FLEET_USAGE_NOW=1000000
for window in '"observed_at": 995000' '"observed_at": 990000, "resetsAt": 995000'; do
    echo '{"rateLimitType": "five_hour", "utilization": 1, '"$window"'}' \\
        > "$USAGE_DIR/five_hour.json"
    usage_gate_status claude
done
"""),
    Drive("fleet-dispatcher", {"FLEET_DISPATCHER_USAGE_RETEST_SECONDS": "5000"}, """
mkdir -p "$USAGE_DIR"
echo '{"observed_at": 990000, "rateLimitType": "five_hour"}' > "$USAGE_DIR/five_hour.json"
export FLEET_USAGE_NOW=1000000
usage_retest_acquire "closed retest=available retest-record=five_hour.json" pane-1
echo "retest $?"
"""),
    Drive("fleet-dispatcher", {"FLEET_DISPATCH_MIN_GAP_SECONDS": "1000000"}, """
export STUB_PANE=1
mkdir -p "$TRIGGERS_DIR" "$DISPATCH_DIR"
: > "$TRIGGERS_DIR/epic-steward"
LAST_DISPATCH_EPOCH=$(( $(date +%s) - 1000 ))
dispatch_role epic-steward
echo "launched $LAST_ROLE_DISPATCH_COUNT"
"""),
    Drive("fleet-dispatcher", {"FLEET_DISPATCHER_CLAIM_SETTLE_SECONDS": "1000000"},
          worker_slice("opus", 3) + """
echo '{"class":"opus","dispatched_epoch":'$(( $(date +%s) - 1000 ))'}' > "$DISPATCH_DIR/pane-1.json"
DISPATCH_CLASS=sonnet CLAIM_WALK_REFUSAL_TOTAL=0
elect_next_class worker probe
echo "claimable $claim_headroom"
"""),
    *(Drive("fleet-dispatcher", {name: value}, """
unset BASH_ENV
export FLEET_DISK_TEMP_ROOT="$STATE_DIR/tmp"
mkdir -p "$FLEET_DISK_TEMP_ROOT" "$ENGINE"
git init -q "$ENGINE"
DISPATCH_MODE=live
auto_clean_tick
wait
grep -o 'stale after [0-9]*d' "$AUTO_CLEAN_DIR/last.log"
""", {other: "1" for other in ("FLEET_AUTO_CLEAN",) if other != name})
      for name, value in (("FLEET_AUTO_CLEAN", "1"), ("FLEET_AUTO_CLEAN_DAYS", "5"))),
    Drive("fleet-dispatcher", {"FLEET_DISPATCHER_CLAIM_REFUSE_TTL": "1000000"}, """
CLAIM_REFUSED_AT[probe]=$(( $(date +%s) - 1000 ))
claim_refusal_standing probe
echo "refusal standing $?"
"""),
    Drive("fleet-dispatcher", {"FLEET_DISPATCHER_CLAIM_ATTEMPTS_PER_TICK": "2"},
          worker_slice("opus", 5) + """
export STUB_PANE=1
: > "$TRIGGERS_DIR/worker"
dispatch_role worker
grep -c '^claim ' "$PROBE_DIR/claims.log"
"""),
    Drive("fleet-dispatcher", {"FLEET_DISPATCHER_RATE429_DELAY": "1000000"}, """
mkdir -p "$RATE_LIMIT_DIR"
echo $(( $(date +%s) - 1000 )) > "$RATE_LIMIT_DIR/pane-1.throttle.ts"
pane_in_rate_limit_cooldown pane-1
echo "cooling down $?"
"""),
    Drive("fleet-up", {"FLEET_BUILD_WORKERS": "7"}, "env | grep '^IR_FLEET_'\n"),
    Drive("fleet-up", {"FLEET_MODEL_PROBE": "0", "FLEET_MODEL_PROBE_TIMEOUT": "7"}, """
sort -u "$PROBE_DIR/claude.log" "$PROBE_DIR/sleeps.log"
"""),
    Drive("fleet-up", {"FLEET_CAMPAIGNS": "probe-campaign"}, """
mkdir -p "$ENGINE/docs/design/campaigns"
: > "$ENGINE/docs/design/campaigns/probe-campaign.md"
ensure_worktree() { echo "worktree $2"; }
migrate_legacy_worker_worktrees() { return 0; }
source "$PROBE_DIR/campaigns.sh"
"""),
    Drive("fleet-gh-token", {
        "FLEET_GH_APP_ID": "2", "FLEET_GH_APP_INSTALLATION_ID": "2",
        "FLEET_GH_APP_KEY_PATH": "/dev/zero",
    }, base=APP_IDENTITY),
)


# fleet-master-red's own question: is a revert due for this incident now?
REVERT_DUE = """
import importlib.machinery, importlib.util, json, sys
loader = importlib.machinery.SourceFileLoader("fleet_master_red", sys.argv[1])
red = importlib.util.module_from_spec(importlib.util.spec_from_loader(loader.name, loader))
sys.modules[loader.name] = red
loader.exec_module(red)
print(red.due(red.Paths(), json.loads(sys.argv[2]), int(sys.argv[3])))
"""


class SampleCoverage(Case):
    def conf_reader_outputs(self, settings):
        """What each program that parses the conf file itself does with this conf."""
        probe = self.probe(settings)
        issue = {"created_at": "2026-01-01T00:00:00Z"}
        half_hour_later = 1767227400
        runs = (
            (FLEET / "fleet-automerge", "--dry-run"),
            (FLEET / "fleet_decision_round.py", "--round-check"),
            ("-c", REVERT_DUE, FLEET / "fleet-master-red", json.dumps(issue), half_hour_later),
        )
        return [probe.python(*run) for run in runs]

    def driven(self, drives, fleet=FLEET):
        """{program: settings that change what it does}, for the drives given."""
        with concurrent.futures.ThreadPoolExecutor(8) as pool:
            def observe(drive, extra):
                return pool.submit(self.probe(drive.base | extra, fleet=fleet).drive, drive)

            runs = [(drive, observe(drive, {}), observe(drive, {}),
                     {name: observe(drive, {name: value})
                      for name, value in drive.settings.items()}) for drive in drives]
        effects = {}
        for drive, unset, again, by_name in runs:
            self.assertEqual(unset.result(), again.result(),
                             f"not repeatable, so it proves nothing:\n{drive.script}")
            effects.setdefault(drive.program, set()).update(
                name for name, run in by_name.items() if run.result() != unset.result())
        return effects

    def unrouted(self, sample_text, drives=DRIVES, fleet=FLEET):
        """Sample settings with no route: at all, to the dispatcher, or to a drive's program.

        The dispatcher re-reads the conf by itself, so a setting it names needs
        a route there even when fleet-up passes the same setting on. The name
        only asks for the proof; it is never the proof.
        """
        settings = sample_settings(sample_text)
        # The probe's own root must exist in no form the sample suggests.
        if "FLEET_ENGINE_ROOT" in settings:
            settings["FLEET_ENGINE_ROOT"] = str(self.tmp / "engine")

        def arrived(environments):
            """Settings whose value a child gets and does not get from an empty conf."""
            unset = environments({})
            return {name for values in (settings, {n: altered(v) for n, v in settings.items()})
                    for env, bare in zip(environments(values), unset)
                    for name, value in values.items()
                    if env.get(name) == value != bare.get(name)}

        def launch(values):
            up = self.probe(values, fleet=fleet)
            return up.fleet_up(), up.exported()

        launched = arrived(launch)
        dispatched = arrived(lambda values: [self.probe(values, fleet=fleet).dispatcher()])
        effects = self.driven(drives, fleet)
        code = "\n".join(
            line for line in (fleet / "fleet-dispatcher").read_text(encoding="utf-8").splitlines()
            if not line.lstrip().startswith("#"))
        named = {name for name in settings if names_setting(code, name)}
        failed = {name for drive in drives for name in drive.settings
                  if name not in effects[drive.program]}
        failed |= named - dispatched - effects.get("fleet-dispatcher", set())
        unproven = settings.keys() - launched - dispatched - set().union(*effects.values())
        unset = self.conf_reader_outputs({})
        return sorted(failed | {
            name for name in unproven if self.conf_reader_outputs({name: "1"}) == unset})

    def fleet_with(self, shell):
        """The fleet scripts, with a line added where each program loads the conf."""
        fleet = self.tmp / "fleet"
        fleet.mkdir()
        for path in FLEET.iterdir():
            (fleet / path.name).symlink_to(path)
        for name in ("fleet-up", "fleet-dispatcher"):
            text = (FLEET / name).read_text(encoding="utf-8")
            load = '    source "$FLEET_CONF"\n'
            self.assertEqual(text.count(load), 1)
            (fleet / name).unlink()
            (fleet / name).write_text(text.replace(load, f"{load}{shell}\n"), encoding="utf-8")
        return fleet

    def test_every_sample_setting_has_a_route(self):
        self.assertEqual(self.unrouted(SAMPLE.read_text(encoding="utf-8")), [])

    def test_only_an_assignment_that_fills_its_line_is_a_setting(self):
        self.assertEqual(sample_settings(
            "# FLEET_A=1\nFLEET_B='x y'  # note\n# FLEET_C=\n"
            "# FLEET_PROSE=1, a launch gets a\n# FLEET_PROSE=0 skips it\n"),
            {"FLEET_A": "1", "FLEET_B": "x y", "FLEET_C": "probe"})

    def test_an_unconsumed_setting_is_named(self):
        self.assertEqual(self.unrouted("# FLEET_SYNTHETIC=1\n", ()), ["FLEET_SYNTHETIC"])

    def test_a_route_to_the_scout_does_not_hide_a_lost_dispatcher_route(self):
        fleet = self.fleet_with(":")
        dispatcher = fleet / "fleet-dispatcher"
        text = dispatcher.read_text(encoding="utf-8")
        lost = {"FLEET_DISPATCHER_USAGE_STALE_SECONDS": "3600",
                "FLEET_DISPATCHER_RESET_GRACE_SECONDS": "600"}
        for name, default in lost.items():
            read = f'"${{{name}:-{default}}}"'
            self.assertEqual(text.count(read), 1)
            text = text.replace(read, default)
        dispatcher.write_text(text, encoding="utf-8")
        sample = "".join(f"# {name}=1234\n" for name in lost)
        gate = [drive for drive in DRIVES if lost.keys() <= drive.settings.keys()]
        self.assertEqual(self.unrouted(sample, gate, fleet), sorted(lost))
        self.assertEqual(self.unrouted(sample, gate), [])

    def test_only_a_setting_with_an_effect_is_routed(self):
        inert = (
            ': "${NAME:-}"',
            'if [[ "${NAME:-0}" == 1 ]]; then :; fi',
            'case "${NAME:-0}" in 1) true ;; esac',
            '(( ${NAME:-0} > 0 )) || true',
            'NAME="${NAME:-1}"',
            '_synthetic_copy="${NAME:-}"',
            'echo "synthetic: ${NAME:-}" >&2',
            'printf "%s" "${NAME:-}" | cat >/dev/null',
        )
        shell = [form.replace("NAME", f"FLEET_SYNTHETIC_{n}") for n, form in enumerate(inert)]
        shell.append('if [[ "${FLEET_SYNTHETIC_USED:-0}" == 1 ]]; then FLEET_CAP_MODE=strict; fi')
        names = [f"FLEET_SYNTHETIC_{n}" for n in range(len(inert))]
        settings = dict.fromkeys([*names, "FLEET_SYNTHETIC_USED"], "1")
        capacity = next(drive for drive in DRIVES if "FLEET_CAP_MODE" in drive.settings)
        self.assertEqual(
            self.unrouted("".join(f"# {name}=1\n" for name in settings),
                          [capacity._replace(settings=settings)],
                          self.fleet_with("\n".join(shell))),
            names)

    def test_drives_name_no_setting_and_cover_only_the_sample(self):
        documented = set(sample_settings(SAMPLE.read_text(encoding="utf-8")))
        for drive in DRIVES:
            self.assertEqual(set(drive.settings) - documented, set())
            self.assertEqual([name for name in documented if name in drive.script], [])

    def test_the_conf_reading_programs_are_driven(self):
        unset = self.conf_reader_outputs({})
        for program, name in enumerate((
                "FLEET_AUTOMERGE_HOLD_SECS", "FLEET_DECISION_ROUNDS",
                "FLEET_MASTER_RED_REVERT_MINS")):
            with self.subTest(setting=name):
                self.assertNotEqual(self.conf_reader_outputs({name: "1"})[program],
                                    unset[program])

    def test_every_setting_the_scout_reads_reaches_its_launch(self):
        settings = sample_settings(SAMPLE.read_text(encoding="utf-8"))
        scout = (FLEET / "fleet-state-scout").read_text(encoding="utf-8")
        read = sorted(
            name for name in settings
            if re.search(r'(?:environ(?:\.get)?|getenv)[(\[]\s*"%s"' % name, scout))
        self.assertIn("FLEET_RENDER_WATCH", read)
        env = self.probe({name: settings[name] for name in read}).fleet_up()
        self.assertEqual([name for name in read if env.get(name) != settings[name]], [])


if __name__ == "__main__":
    unittest.main()
