#!/usr/bin/env python3
"""A setting written in fleet-up.conf reaches the program that reads it.

fleet-up and fleet-dispatcher run as written, under a BASH_ENV hook that
wraps `exit` to record each script's final state. fleet-up stops at its tmux or
claude check, so the hook then runs its own scout launch step against a stub
scout. The dispatcher's children are recorded by a python3 stub.
"""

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

FLEET = Path(__file__).resolve().parents[1]
FLEET_UP = FLEET / "fleet-up"
DISPATCHER = FLEET / "fleet-dispatcher"
SAMPLE = FLEET / "fleet-up.conf.sample"
BASH = shutil.which("bash") or "bash"

ASSIGNMENT = re.compile(
    r"""^\s*#?\s*([A-Z][A-Z0-9_]*)=(?:"([^"]*)"|'([^']*)'|(\S*))""")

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

# The shell programs that source the conf.
SOURCING_PROGRAMS = ("fleet-up", "fleet-dispatcher", "fleet-gh-token")

HOOK = r"""
case "${0##*/}" in
    fleet-up|fleet-dispatcher) ;;
    *) return 0 ;;
esac
exit() {
    local rc="${1:-$?}"
    if (( BASH_SUBSHELL == 0 )); then
        unset -f exit
        printf '%s\n' "${ENGINE:-}" "${GAME:-}" > "$PROBE_DIR/roots"
        export -p > "$PROBE_DIR/exported"
        if [[ "${0##*/}" == fleet-up ]]; then
            reap_stale_scout() { return 0; }
            scout_cmd=fleet-state-scout
            SCOUT_STARTUP_TIMEOUT_SECONDS=1
            _gh_daemon_env=()
            source "$PROBE_DIR/launch.sh" >/dev/null
        fi
    fi
    builtin exit "$rc"
}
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


def parse_env(path):
    env = {}
    for line in path.read_text(encoding="utf-8", errors="replace").splitlines():
        name, sep, value = line.partition("=")
        if sep:
            env[name] = value
    return env


def write_stub(path, body):
    path.write_text("#!/bin/sh\n" + body, encoding="utf-8")
    path.chmod(0o755)


class Probe:
    """One hermetic host: a HOME, a conf and the stubs both programs see."""

    def __init__(self, root, settings, caller_env=None):
        self.root = Path(root)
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
        launch = re.search(r'^if \[\[ -z "\$scout_cmd" \]\]; then$.*?^fi$',
                           FLEET_UP.read_text(encoding="utf-8"), re.M | re.S)
        (self.out / "launch.sh").write_text(launch.group(0) + "\n", encoding="utf-8")
        write_stub(self.stubs / "fleet-state-scout",
                   'env > "$PROBE_DIR/scout.tmp" && mv "$PROBE_DIR/scout.tmp" '
                   '"$PROBE_DIR/scout.env"\n')
        write_stub(self.stubs / "python3",
                   'env > "$PROBE_DIR/child.env"\n'
                   f'exec {shlex.quote(sys.executable)} "$@"\n')
        write_stub(self.stubs / "gh", "exit 1\n")
        self.env = {
            "HOME": str(self.home),
            "PATH": os.pathsep.join((str(self.stubs), "/usr/bin", "/bin")),
            "FLEET_CONF": str(self.conf),
            "BASH_ENV": str(self.out / "hook.sh"),
            "PROBE_DIR": str(self.out),
            **(caller_env or {}),
        }

    def _run(self, *argv):
        return subprocess.run([BASH, *argv], env=self.env, capture_output=True,
                              text=True, timeout=60, check=False)

    def python(self, *argv):
        """A program's output, with this probe's own paths taken out."""
        result = subprocess.run([sys.executable, *map(str, argv)], env=self.env,
                                capture_output=True, text=True, timeout=60, check=False)
        return (result.stdout + result.stderr).replace(str(self.root), "")

    def fleet_up(self):
        """The environment the scout launches with."""
        result = self._run(str(FLEET_UP))
        scout_env = self.out / "scout.env"
        deadline = time.monotonic() + 20
        while not scout_env.exists():
            if time.monotonic() > deadline:
                raise AssertionError(f"the scout never launched:\n{result.stderr}")
            time.sleep(0.05)
        return parse_env(scout_env)

    def dispatcher(self):
        """The environment the dispatcher's children get."""
        result = self._run(str(DISPATCHER), "--gate-status", "shared")
        child = self.out / "child.env"
        if not child.exists():
            raise AssertionError(f"the dispatcher ran no child:\n{result.stderr}")
        return parse_env(child)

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

    def probe(self, settings, caller_env=None):
        self.probes += 1
        return Probe(self.tmp / str(self.probes), settings, caller_env)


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


QUOTED = r"""(?:"(?:[^"\\]|\\.)*"|'[^']*')"""
SEPARATOR = re.compile(rf"({QUOTED})|\s*(?:;+|&&|\|\||(?<!\S)(?:then|do|else)(?!\S))\s*")
SHELL_ASSIGNMENT = re.compile(
    r"\s*(?:(?:local|readonly|declare|typeset)\s+(?:-\w+\s+)*)?"
    rf"([A-Za-z_]\w*)(?:\[[^]]*\])?\+?=(?:\(.*\)|(?:{QUOTED}|[^\s\"'])*)\s*$")
ARRAY_OPEN = re.compile(r"\s*(?:\w+\s+(?:-\w+\s+)*)?([A-Za-z_]\w*)\+?=\(\s*$")
# Statements that use no value: no-ops, removals, and messages to the terminal.
INERT = re.compile(
    r"\s*(?::|true|unset|(?:echo|printf|log)\b(?!\s+-v)(?!.*(?:\||>(?!\s*&2))))(?=\s|$)")


def shell_statements(text):
    """(statement, the array it is an element of or None), heredocs and comments dropped."""
    heredoc = array = None
    for line in text.replace("\\\n", " ").splitlines():
        if heredoc:
            heredoc = None if line.strip() == heredoc else heredoc
            continue
        line = re.sub(r"(?:^|\s)#(?:\s.*)?$", "", line)
        opened = re.search(r"(?<!<)<<-?\s*[\"']?([A-Za-z_]\w*)", line)
        heredoc = opened and opened.group(1)
        if array:
            if line.strip() == ")":
                array = None
            else:
                yield line, array
            continue
        start = ARRAY_OPEN.match(line)
        if start:
            array = start.group(1)
            continue
        for statement in SEPARATOR.sub(lambda m: m.group(1) or "\n", line).split("\n"):
            yield statement, None


def consumed_after_sourcing(text):
    """Names whose value a shell program uses below the line that sources the conf.

    An assignment only passes a value on, so its inputs count when the assigned
    name does. A default, a no-op or a message uses nothing.
    """
    source = re.search(r'^\s*source "\$(?:FLEET_)?CONF"$', text, re.M)
    feeds, used = {}, set()
    for statement, array in shell_statements(text[source.end():]):
        if INERT.match(statement):
            continue
        names = set(re.findall(r"\$\{?[#!]?([A-Za-z_]\w*)", statement))
        if "((" in statement:
            names |= set(re.findall(r"[A-Za-z_]\w*", statement))
        assigned = SHELL_ASSIGNMENT.match(statement)
        target = array or (assigned and assigned.group(1))
        if target:
            feeds.setdefault(target, set()).update(names)
        else:
            used |= names
    pending = list(used)
    while pending:
        fresh = feeds.get(pending.pop(), set()) - used
        used |= fresh
        pending.extend(fresh)
    return used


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

    def unrouted(self, sample_text, extra_shell=""):
        settings = sample_settings(sample_text)
        # The probe's own root must exist in no form the sample suggests.
        if "FLEET_ENGINE_ROOT" in settings:
            settings["FLEET_ENGINE_ROOT"] = str(self.tmp / "engine")
        consumed = set()
        for program in SOURCING_PROGRAMS:
            text = (FLEET / program).read_text(encoding="utf-8")
            consumed |= consumed_after_sourcing(f"{text}\n{extra_shell}\n")
        up = self.probe(settings)
        arrived = [up.fleet_up(), up.exported(), self.probe(settings).dispatcher()]
        missing = sorted(
            name for name, value in settings.items()
            if name not in consumed and not any(env.get(name) == value for env in arrived))
        unset = self.conf_reader_outputs({})
        return [name for name in missing if self.conf_reader_outputs({name: "1"}) == unset]

    def test_every_sample_setting_has_a_route(self):
        self.assertEqual(self.unrouted(SAMPLE.read_text(encoding="utf-8")), [])

    def test_an_unconsumed_setting_is_named(self):
        sample = "# FLEET_SYNTHETIC=1\n"
        self.assertEqual(self.unrouted(sample), ["FLEET_SYNTHETIC"])
        self.assertEqual(self.unrouted(sample, ': "${FLEET_SYNTHETIC:-}"'), ["FLEET_SYNTHETIC"])

    def test_a_reference_that_uses_nothing_is_not_a_route(self):
        for reference in (
                ': "${FLEET_SYNTHETIC:-}"',
                '# uses "$FLEET_SYNTHETIC"',
                'FLEET_SYNTHETIC="${FLEET_SYNTHETIC:-1}"',
                '_synthetic_copy="$FLEET_SYNTHETIC"',
                'if true; then _synthetic_copy="$FLEET_SYNTHETIC"; fi',
                '_synthetic_list=(\n    "$FLEET_SYNTHETIC"\n)',
                'echo "synthetic: $FLEET_SYNTHETIC" >&2',
                "unset FLEET_SYNTHETIC",
                'cat <<EOF >/dev/null\n$FLEET_SYNTHETIC\nEOF'):
            with self.subTest(reference=reference):
                self.assertNotIn("FLEET_SYNTHETIC",
                                 consumed_after_sourcing(f'source "$CONF"\n{reference}\n'))

    def test_a_reference_that_uses_the_value_is_a_route(self):
        for reference in (
                'if [[ "${FLEET_SYNTHETIC:-0}" == 1 ]]; then',
                '_synthetic_copy="${FLEET_SYNTHETIC:-1}"\n(( _synthetic_copy > 0 ))',
                'FLEET_SYNTHETIC="$FLEET_SYNTHETIC" run-something'):
            with self.subTest(reference=reference):
                self.assertIn("FLEET_SYNTHETIC",
                              consumed_after_sourcing(f'source "$CONF"\n{reference}\n'))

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
