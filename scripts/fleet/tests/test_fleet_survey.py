"""Tests for fleet-survey, the deterministic half of the fleet-survey skill.

Hermetic: the scout cache, the issue and PR listings, the usage samples and
the dispatcher log are all fixtures; no gh, no git. The cases pin the
partitions a human acts on:

  - a queued task shadowed by a merged PR with no open PR is a ghost, not
    claimable; the same task with an open PR is in flight
  - a host pin on another OS (or a GL pin on a Metal host) is pinned away
  - a blocker line that mentions the issue's own number never blocks it on itself
  - a park whose named issues all closed reads as lifted; one naming a ghost
    reads as parked on a delivered issue; one naming a needs-human issue
    waits on the human; an unparsable park is malformed
  - a wip PR with no owner label is stranded; a claim label vouches for it;
    design-unblocked is a pending resume
  - a fleet:task issue with no approval label is the approval gap, epic
    children first; approved, parked and epic issues stay out
  - an epic whose only unchecked children are ghosts or closed is close-out
    ready; one with an open child is not
  - the untriaged predicate is "no fleet:/human: label"
  - idle ticks count only after the last dispatch line
  - `--repo` takes engine, game or all and nothing else; a repo named
    outright that the cache does not carry is an error, while `all` skips it

Import the script via importlib because it has no .py extension.
"""
import contextlib
import copy
import importlib.machinery
import importlib.util
import io
import json
import os
import sys
import tempfile
import unittest
from datetime import datetime, timezone
from pathlib import Path
from unittest import mock

_SCRIPT = Path(__file__).parent.parent / "fleet-survey"
_loader = importlib.machinery.SourceFileLoader("fleet_survey", str(_SCRIPT))
_spec = importlib.util.spec_from_loader("fleet_survey", _loader)
_mod = importlib.util.module_from_spec(_spec)
_loader.exec_module(_mod)

_SCOUT = Path(__file__).parent.parent / "fleet-state-scout"
_scout_loader = importlib.machinery.SourceFileLoader("fleet_state_scout", str(_SCOUT))
_scout_spec = importlib.util.spec_from_loader("fleet_state_scout", _scout_loader)
_scout = importlib.util.module_from_spec(_scout_spec)
_scout_loader.exec_module(_scout)

NOW = datetime(2026, 10, 7, 4, 50, tzinfo=timezone.utc)


def labels(*names):
    return [{"name": n} for n in names]


def task(num, **kw):
    row = {"id": f"#{num}", "issue": f"#{num}", "title": f"task {num}", "model": "opus",
           "owner": "free", "blocked": False, "blocked_by": "(none)", "needs_host": None,
           "needs_gl_host": False, "updatedAt": "2026-10-07T04:40:00Z"}
    row.update(kw)
    return row


STATE = {
    "generated_at": "2026-10-07T04:49:00Z",
    "repos": {"engine": {"tasks": {
        "open": [
            task(100),
            task(101, shadow_merged_pr={"number": 900, "mergedAt": "2026-10-06T00:00:00Z"}),
            task(102, shadow_merged_pr={"number": 901}, inflight_pr={"number": 950}),
            task(103, needs_host="windows"),
            task(104, needs_gl_host=True),
            task(105, needs_host="mac"),
            task(109, needs_gl_host=True, backend_symmetric=True),
            task(106, blocked=True, blocked_by="#101"),
            task(108, blocked=False, has_open_blocker=True,
                 blocked_by="#102, jakildev/other#5"),
        ],
        "in_progress": [task(107, owner="pool-3")],
    }}},
}

ISSUES = [
    {"number": 100, "title": "claimable", "labels": labels("fleet:queued", "human:approved")},
    {"number": 101, "title": "ghost", "labels": labels("fleet:queued", "fleet:agent-approved")},
    {"number": 102, "title": "in flight", "labels": labels("fleet:queued")},
    {"number": 103, "title": "windows", "labels": labels("fleet:queued")},
    {"number": 104, "title": "gl", "labels": labels("fleet:queued")},
    {"number": 105, "title": "mac", "labels": labels("fleet:queued")},
    {"number": 106, "title": "blocked", "labels": labels("fleet:queued", "fleet:blocked")},
    {"number": 107, "title": "in progress", "labels": labels("fleet:queued", "fleet:in-progress")},
    {"number": 108, "title": "stack-blocked", "labels": labels("fleet:queued")},
    {"number": 109, "title": "symmetric gl", "labels": labels("fleet:queued")},
    {"number": 200, "title": "needs human", "labels": labels("fleet:task", "fleet:needs-human")},
    {"number": 201, "title": "unapproved standalone", "labels": labels("fleet:task"),
     "body": "**Model:** opus\n"},
    {"number": 202, "title": "unapproved child", "labels": labels("fleet:task"),
     "body": "**Model:** opus\n**Part of epic:** #300\n"},
    {"number": 203, "title": "approved", "labels": labels("fleet:task", "human:approved")},
    {"number": 300, "title": "epic open child", "labels": labels("fleet:epic"),
     "body": "## Children\n- [x] #299\n- [ ] #202\n"},
    {"number": 301, "title": "epic ghost remainder", "labels": labels("fleet:epic"),
     "body": "## Children\r\n- [X] #299\r\n- [ ] #101\r\n- [ ] #998\r\n"},
    {"number": 302, "title": "epic in-flight child", "labels": labels("fleet:epic"),
     "body": "## Children\n- [ ] #102\n"},
    {"number": 204, "title": "child linked only by a closing ref", "labels": labels("fleet:task"),
     "body": "**Part of epic:** #303\n"},
    {"number": 303, "title": "epic child in flight on a hand-named branch",
     "labels": labels("fleet:epic"), "body": "## Children\n- [ ] #204\n"},
    {"number": 205, "title": "child closed by a qualified ref", "labels": labels("fleet:task"),
     "body": "**Part of epic:** #304\n"},
    {"number": 206, "title": "child named by a cross-repo ref", "labels": labels("fleet:task"),
     "body": "**Part of epic:** #304\n"},
    {"number": 304, "title": "epic with qualified and cross-repo refs",
     "labels": labels("fleet:epic"), "body": "## Children\n- [ ] #205\n- [ ] #206\n"},
    {"number": 400, "title": "untriaged idea", "labels": []},
]

PRS = [
    {"number": 950, "title": "in flight for 102", "headRefName": "claude/102-thing",
     "labels": labels("fleet:wip", "fleet:claim-mac-pool-1"), "mergeable": "MERGEABLE",
     "body": "Closes #102"},
    {"number": 951, "title": "lifted park", "headRefName": "claude/110-x",
     "labels": labels("fleet:wip", "fleet:awaiting-infra"), "mergeable": "CONFLICTING",
     "body": "Closes #110\nParked-until: #998, #999\n"},
    {"number": 952, "title": "park on ghost", "headRefName": "claude/111-x",
     "labels": labels("fleet:wip", "fleet:awaiting-infra"), "mergeable": "MERGEABLE",
     "body": "Parked-until: #101\n"},
    {"number": 953, "title": "park on needs-human", "headRefName": "claude/112-x",
     "labels": labels("fleet:wip", "fleet:awaiting-infra"), "mergeable": "MERGEABLE",
     "body": "Parked-until: #200\n"},
    {"number": 954, "title": "park legit", "headRefName": "claude/113-x",
     "labels": labels("fleet:wip", "fleet:awaiting-infra"), "mergeable": "MERGEABLE",
     "body": "old line\nParked-until: #997\nparked-until: #100 (the real one)\n"},
    {"number": 955, "title": "park malformed", "headRefName": "claude/114-x",
     "labels": labels("fleet:wip", "fleet:awaiting-infra"), "mergeable": "MERGEABLE",
     "body": "parked behind #100 in prose\n"},
    {"number": 956, "title": "stranded", "headRefName": "claude/115-x",
     "labels": labels("fleet:wip", "fleet:author-codex"), "mergeable": "CONFLICTING",
     "body": ""},
    {"number": 957, "title": "resume pending", "headRefName": "claude/116-x",
     "labels": labels("fleet:wip", "fleet:design-unblocked"), "mergeable": "MERGEABLE",
     "body": ""},
    {"number": 958, "title": "design blocked", "headRefName": "claude/117-x",
     "labels": labels("fleet:wip", "fleet:design-blocked"), "mergeable": "MERGEABLE",
     "body": ""},
    {"number": 959, "title": "steward parked", "headRefName": "claude/118-x",
     "labels": labels("fleet:wip", "fleet:design-proposed"), "mergeable": "MERGEABLE",
     "body": ""},
    {"number": 960, "title": "hand-named branch", "headRefName": "feature/no-number-here",
     "labels": labels("fleet:claim-mac-pool-3"), "mergeable": "MERGEABLE",
     "body": "Some prose, then\n\nCloses #204\n"},
    {"number": 961, "title": "qualified same-repo ref", "headRefName": "feature/also-no-number",
     "labels": labels("fleet:claim-mac-pool-4"), "mergeable": "MERGEABLE",
     "body": "Closes jakildev/IrredenEngine#205\n"},
    {"number": 962, "title": "cross-repo ref only", "headRefName": "feature/other-repo",
     "labels": labels("fleet:claim-mac-pool-5"), "mergeable": "MERGEABLE",
     "body": "Closes jakildev/irreden#206\n"},
    {"number": 963, "title": "park on an open PR", "headRefName": "claude/119-x",
     "labels": labels("fleet:awaiting-infra"), "mergeable": "MERGEABLE",
     "body": "Parked-until: #964\n"},
    {"number": 964, "title": "open PR that is itself parked", "headRefName": "claude/120-x",
     "labels": labels("fleet:awaiting-infra"), "mergeable": "MERGEABLE",
     "body": "Parked-until: #100\n"},
    {"number": 965, "title": "park on a merged PR", "headRefName": "claude/121-x",
     "labels": labels("fleet:awaiting-infra"), "mergeable": "MERGEABLE",
     "body": "Parked-until: #899\n"},
    {"number": 966, "title": "park on the other repo's issue", "headRefName": "claude/122-x",
     "labels": labels("fleet:awaiting-infra"), "mergeable": "MERGEABLE",
     "body": "Parked-until: irreden#5\nParked-until: #100\n"},
]

# The game repo's listing, for the cross-repo park: #5 is open there, nothing
# else is.
GAME_ISSUES = [
    {"number": 5, "title": "engine entry the game PR waits on",
     "labels": labels("fleet:task", "human:approved", "fleet:queued")},
]
GAME_PRS = []

LOG = """\
[2026-10-06T22:00:00Z dispatcher] worker: no candidate could be claimed (class=sonnet)
[2026-10-06T22:40:31Z dispatcher] dispatching opus-reviewer -> %0 [target=review:game:487]
[2026-10-06T22:50:00Z dispatcher] worker: class=opus has no claimable candidate left
[2026-10-06T22:55:00Z dispatcher] worker: class=opus has no claimable candidate left
[2026-10-06T23:00:00Z dispatcher] usage gate closed:github_graphql[user] missing or stale
"""


class FleetSurveyFixture(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.tmp = tempfile.TemporaryDirectory()
        usage = Path(cls.tmp.name) / "usage"
        usage.mkdir()
        (usage / "github-app-graphql.json").write_text(json.dumps(
            {"utilization": 0.31, "used": 1558, "remaining": 3442,
             "interval_points_per_minute": 45.2, "identity": "app", "observed_at": 200}))
        (usage / "github-graphql.json").write_text(json.dumps(
            {"utilization": 0.01, "used": 79, "identity": "app", "observed_at": 100}))
        cls.log = Path(cls.tmp.name) / "dispatcher.log"
        cls.log.write_text(LOG)
        state_dir = Path(cls.tmp.name) / "state"
        (state_dir / "declined").mkdir(parents=True)
        cls.state_dir = state_dir
        cls.decline_file = state_dir / "declined" / "task-engine-101"
        cls.decline_text = ("2026-10-07T04:40:00Z\n"
                            "[delivered-by #900] implementation already merged\nworker\n"
                            "shadow_merged_pr=900\n")

    @classmethod
    def tearDownClass(cls):
        cls.tmp.cleanup()

    def setUp(self):
        self.decline_file.write_text(self.decline_text)
        self.alerts = Path(self.tmp.name) / "alerts"
        self.alerts.mkdir(exist_ok=True)
        for path in self.alerts.glob("clone-freshness-*"):
            path.unlink()

    def run_survey(self, host="mac", state=STATE, with_game=False):
        issues, prs = {"engine": ISSUES}, {"engine": PRS}
        if with_game:
            # The game repo joins the scout cache (an empty queue) and the
            # listings, as a `--repo all` run on a two-repo host carries it.
            state = copy.deepcopy(state)
            state["repos"]["game"] = {"tasks": {"open": [], "in_progress": []}}
            issues["game"], prs["game"] = GAME_ISSUES, GAME_PRS
        with mock.patch.dict(os.environ, {"FLEET_STATE_DIR": str(self.state_dir)}):
            return _mod.survey(state, issues, prs, host,
                               Path(self.tmp.name) / "usage", self.log,
                               alerts_dir=self.alerts, now=NOW)

    def test_overdue_waits(self):
        path = self.state_dir / "waits.json"
        self.addCleanup(path.unlink)
        directory = self.state_dir / "issues" / "engine"
        directory.mkdir(parents=True, exist_ok=True)
        for number, ages in ((5, [5]), (7, [5, 7])):
            body = ("declined: worker/opus @linux-pool-8 [wait-run 123] hosted CI\n"
                    + "fleet-wait " + json.dumps([f"task:engine:{number}", []]))
            detail = dict(labels=[], comments=[
                dict(author={"login": "jakildev"}, body=body, id=str(age),
                     createdAt=datetime.fromtimestamp(NOW.timestamp() - age * 3600,
                                                      timezone.utc).isoformat())
                for age in ages])
            _scout.fleet_trust.mark_screened(detail)
            (directory / f"{number}.json").write_text(json.dumps(detail))
        state = {"repos": {"engine": {"tasks": {"open": [task(5), task(7)]}}}}
        with mock.patch.object(_scout, "ISSUES_DIR", directory.parent), \
                mock.patch.object(_scout, "conditional_get",
                                  return_value=(False, '{"status":"queued"}')) as get:
            waits = _scout.decline_waits(state, NOW.timestamp())
            self.assertEqual(get.call_count, 1)
        path.write_text(json.dumps([wait for wait in waits if wait["held"]]))
        report = self.run_survey()
        self.assertEqual([w["target"] for w in report["overdue_waits"]], ["task:engine:7"])
        self.assertIn("task:engine:7 worker waiting 7.0h on run 123", _mod.render(report))

    def write_clone_alert(self, name="IrredenEngine"):
        root = Path(self.tmp.name) / name
        (self.alerts / f"clone-freshness-{name}").write_text(
            f"clone-freshness skip: host=mac root={root} branch=master reason=dirty "
            "count=2014 since=2026-10-19T05:38:34Z "
            f"remedy='inspect git -C {root} status, then ship the changes on a branch or "
            "discard them, along with any untracked file that origin/master adds; the "
            "advance then resumes by itself'\n")


class Dispatch(FleetSurveyFixture):
    def test_cache_age_reads_generated_at_and_fails_closed(self):
        self.assertEqual(_mod.cache_age_seconds(STATE, NOW), 60)
        self.assertGreater(_mod.cache_age_seconds({}, NOW), _mod.STALE_CACHE_S)
        self.assertGreater(_mod.cache_age_seconds({"generated_at": "garbage"}, NOW),
                           _mod.STALE_CACHE_S)

    def test_idle_ticks_count_after_the_last_dispatch(self):
        d = self.run_survey()["dispatch"]
        self.assertEqual(d["last_dispatch"], "2026-10-06T22:40:31Z")
        self.assertEqual(d["idle_ticks"], 2)
        self.assertIn("usage gate closed", d["usage_gate"])
        self.assertEqual(d["cache_age_s"], 60)
        self.assertEqual(d["pools"]["github-app-graphql"]["used"], 1558)

    def test_usage_gate_reports_the_latest_transition(self):
        transitions = (
            (
                ("[2026-10-06T23:00:00Z dispatcher] usage gate closed:"
                 "github_graphql[user] missing or stale\n"
                 "[2026-10-06T23:05:00Z dispatcher] usage gate re-opened "
                 "(open:github[user]); resuming dispatch\n"),
                "  usage gate: open since 2026-10-06T23:05:00Z",
                "usage gate re-opened (open:github[user]); resuming dispatch",
            ),
            (
                ("[2026-10-06T23:00:00Z dispatcher] usage gate re-opened "
                 "(open:github[user]); resuming dispatch\n"
                 "[2026-10-06T23:05:00Z dispatcher] usage gate closed:"
                 "github_graphql[user] missing or stale; deferring all dispatches\n"),
                ("  usage gate: closed since 2026-10-06T23:05:00Z: "
                 "github_graphql[user] missing or stale; deferring all dispatches"),
                ("usage gate closed:github_graphql[user] missing or stale; "
                 "deferring all dispatches"),
            ),
            (
                ("[2026-10-06T23:00:00Z dispatcher] usage gate closed:"
                 "github_graphql[user] missing or stale; deferring all dispatches\n"
                 "[2026-10-06T23:05:00Z dispatcher] claude usage gate re-opened "
                 "(open:five_hour util=10%); Claude dispatch resumes\n"),
                ("  usage gate: closed since 2026-10-06T23:00:00Z: "
                 "github_graphql[user] missing or stale; deferring all dispatches"),
                ("usage gate closed:github_graphql[user] missing or stale; "
                 "deferring all dispatches"),
            ),
        )
        for index, (log, expected_text, expected_event) in enumerate(transitions):
            log_path = Path(self.tmp.name) / "gate-transition.log"
            log_path.write_text(log)
            report = _mod.survey(STATE, {"engine": ISSUES}, {"engine": PRS}, "mac",
                                 Path(self.tmp.name) / "usage", log_path,
                                 alerts_dir=self.alerts, now=NOW)
            text = _mod.render(report)
            self.assertIn(expected_text, text)
            if index == 0:
                self.assertNotIn("closed since", text)
            self.assertTrue(report["dispatch"]["usage_gate"].endswith(expected_event))

    def stale_state(self, fresh=False, with_game=True):
        state = copy.deepcopy(STATE)
        state["clone_freshness"] = {"behind": 5, "fresh": fresh}
        state["repos"]["engine"]["path"] = str(Path(self.tmp.name) / "IrredenEngine")
        if with_game:
            state["repos"]["game"] = {"path": str(Path(self.tmp.name) / "game"),
                                       "tasks": {"open": [], "in_progress": []}}
        return state

    def test_stale_engine_clone_gates_both_repos_and_json(self):
        state = self.stale_state()
        self.write_clone_alert()
        report = self.run_survey(state=state, with_game=True)
        text = _mod.render(report)
        gate = report["dispatch"]["claim_gate"]
        self.assertEqual(gate["reason"], "dirty (5 behind)")
        self.assertIn("task claims refused:", text)
        self.assertIn("since 2026-10-19T05:38:34Z", text)
        self.assertIn("claimable_here (3) (gated: main clone stale)", text)
        self.assertIn("claimable_here (0) (gated: main clone stale)", text)
        self.assertEqual(report["repos"]["engine"]["queue"]["gated"], "main clone stale")
        self.assertEqual(report["repos"]["game"]["queue"]["gated"], "main clone stale")

    def test_stale_without_alert_uses_fail_safe_defaults(self):
        report = self.run_survey(state=self.stale_state(), with_game=True)
        gate = report["dispatch"]["claim_gate"]
        self.assertEqual((gate["reason"], gate["since"], gate["remedy"]),
                         ("5 behind", "?", "rerun fleet-up"))

    def test_current_clone_lists_alert_without_gating(self):
        root = Path(self.tmp.name) / "IrredenEngine"
        (self.alerts / "clone-freshness-IrredenEngine").write_text(
            f"clone-freshness skip: host=mac root={root} branch=master reason=dirty "
            "count=2014 since=2026-10-19T05:38:34Z "
            f"remedy='inspect git -C {root} status, then ship the changes on a branch or "
            "discard them, along with any untracked file that origin/master adds; the "
            "advance then resumes by itself'\n")
        report = self.run_survey(state=self.stale_state(fresh=True), with_game=True)
        self.assertIsNone(report["dispatch"]["claim_gate"])
        self.assertNotIn("gated", report["repos"]["engine"]["queue"])
        self.assertIn("main clone advance skipped:", _mod.render(report))

    def test_game_alert_never_gates_a_current_engine_clone(self):
        self.write_clone_alert("game")
        report = self.run_survey(state=self.stale_state(fresh=True), with_game=True)
        self.assertIsNone(report["dispatch"]["claim_gate"])
        self.assertIn(str(Path(self.tmp.name) / "game"), _mod.render(report))

    def test_missing_freshness_key_has_no_gate(self):
        report = self.run_survey(state=STATE)
        self.assertIsNone(report["dispatch"]["claim_gate"])
        self.assertNotIn("gated", report["repos"]["engine"]["queue"])


class Queue(FleetSurveyFixture):
    def ids(self, bucket, host="mac"):
        return [r["id"] for r in self.run_survey(host)["repos"]["engine"]["queue"][bucket]]

    def test_partition_on_a_metal_host(self):
        self.assertEqual(self.ids("claimable_here"), ["#100", "#105", "#109"])
        self.assertEqual(self.ids("ghost"), ["#101"])
        self.assertEqual(self.ids("in_flight"), ["#102"])
        self.assertEqual(self.ids("pinned_away"), ["#103", "#104"])
        self.assertEqual(self.ids("blocked"), ["#106", "#108"])

    def test_runtime_policy_falls_back_to_conf_without_overriding_env(self):
        home = Path(self.tmp.name) / "runtime-conf"
        home.mkdir(exist_ok=True)
        (home / "fleet-up.conf").write_text(
            'FLEET_RUNTIMES="claude,codex"\nFLEET_WORKER_RUNTIME=balanced\n')
        resolved = _mod.survey_runtime_env(home, {})
        self.assertEqual(resolved["FLEET_RUNTIMES"], "claude,codex")
        self.assertEqual(resolved["FLEET_WORKER_RUNTIME"], "balanced")
        forced = _mod.survey_runtime_env(home, {"FLEET_WORKER_RUNTIME": "claude"})
        self.assertEqual(forced["FLEET_WORKER_RUNTIME"], "claude")

    def test_resolved_open_blocker_is_reported_blocked(self):
        rows = self.run_survey()["repos"]["engine"]["queue"]["blocked"]
        stacked = next(r for r in rows if r["id"] == "#108")
        self.assertEqual(stacked["blocked_by"], "#102, jakildev/other#5")
        self.assertEqual(self.ids("in_progress"), ["#107"])

    def test_unresolvable_blocker_ref_renders_as_such_not_as_blocked_by(self):
        state = copy.deepcopy(STATE)
        row = next(t for t in state["repos"]["engine"]["tasks"]["open"]
                   if t["id"] == "#106")
        row["blocked_by"] = "#4753"
        row["blocked_by_unresolvable"] = "#4753"
        report = self.run_survey(state=state)
        blocked = next(r for r in report["repos"]["engine"]["queue"]["blocked"]
                       if r["id"] == "#106")
        self.assertEqual(blocked["blocked_by_unresolvable"], "#4753")
        line = next(ln for ln in _mod.render(report).splitlines() if "#106" in ln)
        self.assertIn("blocked (unresolvable ref #4753)", line)
        self.assertNotIn("by #4753", line)
        # Rows without the field keep the plain form.
        plain = next(ln for ln in _mod.render(self.run_survey()).splitlines()
                     if ln.strip().startswith("#106"))
        self.assertIn("by #101", plain)

    def test_blocker_impacts_names_open_dependents(self):
        ghosts = {101: {"shadow_pr": 900}}
        self.assertEqual(_mod.blocker_impacts({
            106: {"body": "**Blocked by:** #101, jakildev/other#5"},
            107: {"body": "**Blocked by:** #999"},
        }, ghosts), {101: [106]})

    def test_a_blocker_line_naming_the_issue_itself_never_blocks_it(self):
        # The scout resolves the raw value; the survey partitions what it wrote.
        quoted = ("#3686 (PR #4204 edits the same files: component_entity_canvas.hpp "
                  "for #4195, fog_of_war.hpp for #4197; land after it)")
        row = task(4197, blocked_by=quoted)
        scout_state = {"repos": {"engine": {
            "tasks": {"open": [row], "in_progress": []},
            "closed_fleet_queued": [{"number": 3686}, {"number": 4195}],
            "recent_merged_prs": [{"number": 4204}],
        }}}
        _scout.resolve_blocked_by(scout_state)
        state = {"generated_at": STATE["generated_at"],
                 "repos": {"engine": {"tasks": scout_state["repos"]["engine"]["tasks"]}}}
        queue = self.run_survey(state=state)["repos"]["engine"]["queue"]
        self.assertEqual([r["id"] for r in queue["claimable_here"]], ["#4197"])
        self.assertEqual(queue["blocked"], [])

    def test_a_still_open_blocker_is_reported_without_the_own_number(self):
        row = task(4197, blocked_by="#3686 (lands first; it also mentions #4197)")
        scout_state = {"repos": {"engine": {
            "tasks": {"open": [row], "in_progress": []},
            "closed_fleet_queued": [], "recent_merged_prs": [],
        }}}
        with mock.patch.object(_scout, "_resolve_ref_satisfied", return_value=False):
            _scout.resolve_blocked_by(scout_state)
        state = {"generated_at": STATE["generated_at"],
                 "repos": {"engine": {"tasks": scout_state["repos"]["engine"]["tasks"]}}}
        blocked = self.run_survey(state=state)["repos"]["engine"]["queue"]["blocked"]
        self.assertEqual([(r["id"], r["blocked_by"]) for r in blocked],
                         [("#4197", "#3686")])

    def test_blocker_impacts_never_names_an_issue_as_its_own_dependent(self):
        ghosts = {101: {"shadow_pr": 900}}
        self.assertEqual(_mod.blocker_impacts({
            101: {"body": "**Blocked by:** #101 (itself)"},
            106: {"body": "**Blocked by:** #101"},
        }, ghosts), {101: [106]})

    def test_direct_dependents_cover_blockers_parks_epics_and_pr_bases(self):
        issues = {
            10: {"body": ""},
            11: {"body": "**Blocked by:** #10"},
            12: {"body": "**Part of epic:** #10"},
            13: {"body": ""},
        }
        prs = {
            20: {"body": "Closes #13", "headRefName": "codex/20-parent",
                 "baseRefName": "master"},
            21: {"body": "", "headRefName": "codex/21-child",
                 "baseRefName": "codex/20-parent"},
            22: {"body": "Parked-until: #10", "headRefName": "codex/22-park",
                 "baseRefName": "master"},
        }
        impacts = _mod.dependent_impacts(issues, prs, "engine")
        self.assertEqual(impacts["issue:10"], [
            {"kind": "issue", "number": 11},
            {"kind": "issue", "number": 12},
            {"kind": "pr", "number": 22},
        ])
        self.assertEqual(impacts["pr:20"], [
            {"kind": "pr", "number": 21},
        ])
        self.assertEqual(impacts["issue:13"], [])

    def test_pr_inherits_dependents_of_each_issue_it_closes(self):
        issues = {10: {"body": ""}}
        issues.update({number: {"body": "**Blocked by:** #10"}
                       for number in range(11, 16)})
        prs = {
            20: {"body": "Closes #10", "headRefName": "codex/20-gate",
                 "baseRefName": "master"},
        }
        impacts = _mod.dependent_impacts(issues, prs, "engine")
        self.assertEqual(impacts["pr:20"], [
            {"kind": "issue", "number": number} for number in range(11, 16)
        ])
        self.assertEqual(len(impacts["issue:10"]), 5)

    def test_a_gl_host_claims_the_gl_pin_and_loses_the_mac_pin(self):
        self.assertEqual(self.ids("claimable_here", "linux"), ["#100", "#104", "#109"])
        self.assertEqual(self.ids("pinned_away", "linux"), ["#103", "#105"])

    def test_contradictory_pins_print_both_needs_on_every_host(self):
        # A macOS pin plus a GL need is refused by every host, so a
        # bare "needs mac" on the macOS host itself reads as a routing fact.
        state = copy.deepcopy(STATE)
        state["repos"]["engine"]["tasks"]["open"].append(
            task(110, needs_host="mac", needs_gl_host=True))
        for host in ("mac", "linux", "windows"):
            report = self.run_survey(host, state=state)
            rows = {r["id"]: r for r in report["repos"]["engine"]["queue"]["pinned_away"]}
            self.assertEqual(rows["#110"]["needs"], "mac + gl-host", host)
            self.assertEqual(rows["#110"]["claimable_on"], "no host", host)
            self.assertIn("#110", _mod.render(report))
            self.assertIn("needs mac + gl-host — claimable on no host", _mod.render(report))
        # A plain pin is still a routing fact, printed as one need.
        rows = {r["id"]: r for r in self.run_survey("linux", state=state)
                ["repos"]["engine"]["queue"]["pinned_away"]}
        self.assertEqual(rows["#105"]["needs"], "mac")
        self.assertNotIn("claimable_on", rows["#105"])

    def test_ghost_row_names_the_merged_pr(self):
        ghost = self.run_survey()["repos"]["engine"]["queue"]["ghost"][0]
        self.assertEqual(ghost["shadow_pr"], 900)
        self.assertEqual(ghost["reason"], "implementation already merged")

    def test_blocked_shadow_is_blocked_instead_of_ghost(self):
        state = copy.deepcopy(STATE)
        shadowed = state["repos"]["engine"]["tasks"]["open"][1]
        shadowed.update({"has_open_blocker": True, "blocked_by": "#4904"})
        report = self.run_survey(state=state)
        queue = report["repos"]["engine"]["queue"]
        self.assertNotIn("#101", [row["id"] for row in queue["ghost"]])
        self.assertNotIn("#101", [row["id"] for row in queue["declined"]])
        blocked = next(row for row in queue["blocked"] if row["id"] == "#101")
        self.assertEqual(blocked["blocked_by"], "#4904")
        rendered = _mod.render(report)
        self.assertIn("ghost (0)", rendered)
        self.assertIn("blocked (3)", rendered)
        self.assertIn("#101  task 101  by #4904", rendered)

    def test_ghost_requires_a_decline_but_not_a_fresh_row_shadow(self):
        self.decline_file.unlink()
        queue = self.run_survey()["repos"]["engine"]["queue"]
        self.assertEqual(queue["ghost"], [])
        self.assertIn("#101", [row["id"] for row in queue["claimable_here"]])

        self.decline_file.write_text(self.decline_text)
        state = copy.deepcopy(STATE)
        state["repos"]["engine"]["tasks"]["open"][1].pop("shadow_merged_pr")
        ghost = self.run_survey(state=state)["repos"]["engine"]["queue"]["ghost"][0]
        self.assertEqual(ghost["shadow_pr"], 900)

    def test_host_scoped_decline_is_not_a_ghost(self):
        self.decline_file.write_text(
            "2026-10-07T04:40:00Z\n"
            "Remaining work requires fleet:needs-gl-host evidence\n"
            "worker\nshadow_merged_pr=900\n")
        queue = self.run_survey()["repos"]["engine"]["queue"]
        self.assertEqual(queue["ghost"], [])
        self.assertIn("#101", [row["id"] for row in queue["declined"]])

    def test_declined_partition_and_runtime_scoped_sandbox_routability(self):
        state = copy.deepcopy(STATE)
        task = next(row for row in state["repos"]["engine"]["tasks"]["open"]
                    if row["id"] == "#100")
        task["updatedAt"] = "2026-10-07T04:40:00Z"
        path = self.state_dir / "declined" / "task-engine-100"
        path.write_text(f"{task['updatedAt']}\nalready merged\nworker\nruntime=codex\n")
        try:
            queue = self.run_survey(state=state)["repos"]["engine"]["queue"]
            self.assertEqual([row["id"] for row in queue["declined"]], ["#100"])
            self.assertNotIn("#100", [row["id"] for row in queue["claimable_here"]])
            self.assertLessEqual(len(queue["declined"][0]["reason"]), 80)
            text = _mod.render(self.run_survey(state=state))
            self.assertIn("declined (1)", text)
            self.assertIn("runtime=codex", text)

            path.write_text(f"{task['updatedAt']}\nSandbox policy rejects git push\n"
                            "worker\nruntime=codex\n")
            with mock.patch.dict(os.environ, {"FLEET_RUNTIMES": "claude,codex",
                                              "FLEET_WORKER_RUNTIME": "balanced"}):
                queue = self.run_survey(state=state)["repos"]["engine"]["queue"]
            self.assertIn("#100", [row["id"] for row in queue["claimable_here"]])
        finally:
            path.unlink(missing_ok=True)


class Parks(FleetSurveyFixture):
    def verdicts(self):
        return {r["pr"]: r["verdict"] for r in self.run_survey()["repos"]["engine"]["parks"]}

    def test_each_park_shape_gets_its_verdict(self):
        v = self.verdicts()
        self.assertTrue(v[951].startswith("lifted"))
        self.assertTrue(v[952].startswith("parked on a delivered issue"))
        self.assertTrue(v[953].startswith("waits on a human"))
        self.assertTrue(v[954].startswith("legit"))
        self.assertTrue(v[955].startswith("malformed"))
        self.assertNotIn(950, v)

    def test_every_parked_until_line_counts(self):
        # One blocker per line is a park on all of them; the earlier line is
        # not inert history. The first blocker is closed and the second open,
        # so the park stands.
        row = next(r for r in self.run_survey()["repos"]["engine"]["parks"] if r["pr"] == 954)
        self.assertEqual(row["parked_until"], [997, 100])
        self.assertEqual(row["issues"], {997: "not open", 100: "open"})
        self.assertTrue(row["verdict"].startswith("legit"))

    def test_a_cross_repo_blocker_is_judged_in_its_own_repo_when_surveyed(self):
        row = next(r for r in self.run_survey(with_game=True)["repos"]["engine"]["parks"]
                   if r["pr"] == 966)
        self.assertEqual(row["parked_until"], [100])
        self.assertEqual(row["parked_until_foreign"], ["jakildev/irreden#5"])
        self.assertEqual(row["issues"], {100: "open"})
        self.assertEqual(row["foreign"], {"jakildev/irreden#5": "open"})
        self.assertEqual(row["verdict"], "legit: named issue still open")

    def test_a_cross_repo_blocker_in_an_unsurveyed_repo_reads_as_open(self):
        # Fail closed: the run that fetched only the engine cannot see the
        # game issue, so the park is reported standing and says why.
        row = next(r for r in self.run_survey()["repos"]["engine"]["parks"] if r["pr"] == 966)
        self.assertEqual(row["foreign"],
                         {"jakildev/irreden#5": "other repo, not surveyed here "
                                                 "(reconcile R8 asks it live)"})
        self.assertEqual(row["verdict"], "legit: named issue still open")

    def test_render_lists_the_cross_repo_blocker_with_its_slug(self):
        text = _mod.render(self.run_survey(with_game=True))
        self.assertIn("      jakildev/irreden#5: open", text)

    def test_ghost_park_names_the_shadowing_pr(self):
        row = next(r for r in self.run_survey()["repos"]["engine"]["parks"] if r["pr"] == 952)
        self.assertEqual(row["issues"][101], "ghost (shadowed by PR #900)")


    def test_a_park_naming_an_open_pr_is_legit_and_shows_that_prs_park_state(self):
        parks = self.run_survey()["repos"]["engine"]["parks"]
        row = next(r for r in parks if r["pr"] == 963)
        self.assertEqual(row["issues"], {964: "open PR, itself parked"})
        self.assertEqual(row["verdict"], "legit: named PR still open")
        self.assertEqual(
            next(r for r in parks if r["pr"] == 964)["verdict"], "legit: named issue still open")

    def test_a_park_naming_a_merged_pr_reads_as_closed(self):
        row = next(r for r in self.run_survey()["repos"]["engine"]["parks"] if r["pr"] == 965)
        self.assertEqual(row["issues"], {899: "not open"})
        self.assertTrue(row["verdict"].startswith("lifted"))


class Stranded(FleetSurveyFixture):
    def test_only_unvouched_or_resume_pending_wip_is_listed(self):
        rows = {r["pr"]: r["state"] for r in self.run_survey()["repos"]["engine"]["stranded"]}
        self.assertEqual(set(rows), {956, 957})
        self.assertTrue(rows[956].startswith("stranded"))
        self.assertTrue(rows[957].startswith("resume pending"))

    def _with_cached_prs(self, *prs):
        state = copy.deepcopy(STATE)
        state["repos"]["engine"]["prs"] = list(prs)
        return state

    def test_a_reviewed_but_unverdicted_pr_is_listed_with_its_review_time(self):
        cached = {"number": 4483, "title": "re-bless four refs", "mergeable": "MERGEABLE",
                  "labels": ["fleet:author-claude"], "updatedAt": "2026-10-17T20:03:38Z",
                  "fleet_review_at": "2026-10-17T20:02:57Z", "verdict_event_at": ""}
        settled = dict(cached, number=4484, verdict_event_at="2026-10-17T20:03:12Z")
        unread = dict(cached, number=4485, verdict_event_at=None)
        report = self.run_survey(state=self._with_cached_prs(cached, settled, unread))
        rows = {r["pr"]: r for r in report["repos"]["engine"]["stranded"]}
        self.assertEqual(set(rows), {956, 957, 4483})
        self.assertEqual(rows[4483]["reviewed_at"], "2026-10-17T20:02:57Z")
        self.assertIn("verdict-replay pending", rows[4483]["state"])
        self.assertIn("PR #4483  reviewed 2026-10-17T20:02:57Z, no verdict since",
                      _mod.render(report))
        # The verdict event catching up removes the row.
        caught_up = dict(cached, verdict_event_at="2026-10-21T00:00:00Z")
        report = self.run_survey(state=self._with_cached_prs(caught_up))
        self.assertNotIn(4483, {r["pr"] for r in report["repos"]["engine"]["stranded"]})


class ApprovalGap(FleetSurveyFixture):
    def test_unapproved_tasks_with_epic_children_first(self):
        rows = self.run_survey()["repos"]["engine"]["approval_gap"]
        self.assertEqual([(r["issue"], r["epic"]) for r in rows],
                         [(202, 300), (204, 303), (205, 304), (206, 304), (201, None)])


class Epics(FleetSurveyFixture):
    def test_close_out_ready_only_when_nothing_open_remains(self):
        rows = {r["epic"]: r for r in self.run_survey()["repos"]["engine"]["epics"]}
        self.assertFalse(rows[300]["close_out_ready"])
        self.assertEqual(rows[300]["left"], {202: "open"})
        self.assertTrue(rows[301]["close_out_ready"])
        self.assertEqual(rows[301]["left"],
                         {101: "ghost (shadowed by PR #900)", 998: "closed, box unchecked"})
        self.assertFalse(rows[302]["close_out_ready"])
        self.assertEqual(rows[302]["left"], {102: "in flight: PR #950"})

    def test_a_body_closing_ref_links_a_pr_on_a_hand_named_branch(self):
        rows = {r["epic"]: r for r in self.run_survey()["repos"]["engine"]["epics"]}
        self.assertEqual(rows[303]["left"], {204: "in flight: PR #960"})
        self.assertFalse(rows[303]["close_out_ready"])

    def test_a_qualified_own_repo_ref_links_and_a_cross_repo_ref_does_not(self):
        rows = {r["epic"]: r for r in self.run_survey()["repos"]["engine"]["epics"]}
        self.assertEqual(rows[304]["left"], {205: "in flight: PR #961", 206: "open"})


class Untriaged(FleetSurveyFixture):
    def test_predicate_is_no_fleet_or_human_label(self):
        self.assertEqual(self.run_survey()["repos"]["engine"]["untriaged"], [400])


class OutsideAccounts(FleetSurveyFixture):
    OUTSIDER = {"login": "stranger", "is_bot": False}

    def survey_with(self, *numbers, association="NONE"):
        issues = [dict(issue, author=self.OUTSIDER) if issue["number"] in numbers else issue
                  for issue in copy.deepcopy(ISSUES)]
        rest = [{"number": n, "user": {"login": "stranger", "type": "User"},
                 "author_association": association} for n in numbers]

        def reader(slug):
            self.assertEqual(slug, "jakildev/IrredenEngine")
            return {_mod.fleet_trust.OPEN_ISSUES: rest}.__getitem__

        with mock.patch.object(sys.modules[__name__], "ISSUES", issues), \
                mock.patch.object(_mod.fleet_github, "rest_reader", reader):
            return self.run_survey()

    def test_a_members_or_collaborators_issue_reads_as_the_owners(self):
        expected = self.run_survey()
        for association in ("MEMBER", "COLLABORATOR"):
            self.assertEqual(self.survey_with(202, 301, 400, association=association), expected)

    def test_an_outside_issue_is_neither_approvable_nor_untriaged(self):
        report = self.survey_with(202, 400)
        engine = report["repos"]["engine"]
        self.assertNotIn(202, [row["issue"] for row in engine["approval_gap"]])
        self.assertEqual(engine["untriaged"], [])
        self.assertNotIn("unapproved child", _mod.render(report))

    def test_an_outside_epic_names_no_children(self):
        rows = {r["epic"]: r for r in self.survey_with(301)["repos"]["engine"]["epics"]}
        self.assertEqual((rows[301]["title"], rows[301]["children"]), ("(withheld)", 0))
        self.assertFalse(rows[301]["close_out_ready"])

    def test_an_outside_child_still_reads_as_open(self):
        rows = {r["epic"]: r for r in self.survey_with(202)["repos"]["engine"]["epics"]}
        self.assertEqual(rows[300]["left"], {202: "open"})
        self.assertFalse(rows[300]["close_out_ready"])

    def test_the_live_listing_asks_for_the_author(self):
        self.assertIn("author", _mod.ISSUE_FIELDS.split(","))


class ParkParserDriftGuard(unittest.TestCase):
    def test_survey_and_reconcile_share_the_parser(self):
        survey_source = _SCRIPT.read_text(encoding="utf-8")
        source = (Path(__file__).parent.parent / "fleet-claim").read_text(encoding="utf-8")
        self.assertIn("fleet_branch_match.parked_until_refs", survey_source)
        self.assertIn("parked_until_refs", source)


class Render(FleetSurveyFixture):
    def test_render_mentions_every_section(self):
        text = _mod.render(self.run_survey())
        for needle in ("## Dispatch", "## engine: queue", "ghost (1)", "## engine: parks",
                       "## engine: stranded wip", "## engine: approval gap", "## engine: epics",
                       "close-out ready", "## engine: untriaged (1)", "fleet-triage-sweep"):
            self.assertIn(needle, text)


class Cli(FleetSurveyFixture):
    """main() on the live-fetch path, with gh replaced by a seam that fails closed."""

    @classmethod
    def setUpClass(cls):
        super().setUpClass()
        cls.state_path = Path(cls.tmp.name) / "state.json"
        cls.state_path.write_text(json.dumps(STATE))

    def fake_gh(self, args):
        self.gh_calls.append(args)
        if args[:2] == ["issue", "list"]:
            return ISSUES
        if args[:2] == ["pr", "list"]:
            return PRS
        raise AssertionError(f"unmodelled gh call: {args}")

    def run_main(self, *argv):
        self.gh_calls = []
        out, err = io.StringIO(), io.StringIO()
        full = [*argv, "--allow-stale", "--state", str(self.state_path), "--host", "mac",
                "--usage-dir", str(Path(self.tmp.name) / "usage"), "--log", str(self.log)]
        with mock.patch.object(_mod, "gh_json", side_effect=self.fake_gh), \
                contextlib.redirect_stdout(out), contextlib.redirect_stderr(err):
            try:
                code = _mod.main(full)
            except SystemExit as exc:
                code = exc.code
        return code, out.getvalue(), err.getvalue()

    def fetched_slugs(self):
        return sorted({args[args.index("--repo") + 1] for args in self.gh_calls})

    def test_an_unknown_repo_is_refused_before_any_report(self):
        code, out, err = self.run_main("--repo", "bogus")
        self.assertEqual(code, 2)
        self.assertEqual(out, "")
        self.assertIn("--repo", err)
        self.assertIn("bogus", err)
        self.assertEqual(self.gh_calls, [])

    def test_a_named_repo_fetches_only_that_repo(self):
        code, out, _ = self.run_main("--repo", "engine")
        self.assertEqual(code, 0)
        self.assertIn("## engine: queue", out)
        self.assertEqual(self.fetched_slugs(), ["jakildev/IrredenEngine"])

    def test_all_skips_a_repo_the_cache_does_not_carry(self):
        code, out, _ = self.run_main("--repo", "all")
        self.assertEqual(code, 0)
        self.assertIn("## engine: queue", out)
        self.assertNotIn("## game:", out)
        self.assertEqual(self.fetched_slugs(), ["jakildev/IrredenEngine"])

    def test_a_named_repo_missing_from_the_cache_is_an_error(self):
        code, out, err = self.run_main("--repo", "game")
        self.assertEqual(code, 2)
        self.assertEqual(out, "")
        self.assertIn("no game repo", err)
        self.assertEqual(self.gh_calls, [])

    def test_json_cli_carries_claim_gate_from_explicit_alerts_dir(self):
        state = copy.deepcopy(STATE)
        state["clone_freshness"] = {"behind": 5, "fresh": False}
        state["repos"]["engine"]["path"] = str(Path(self.tmp.name) / "IrredenEngine")
        self.state_path.write_text(json.dumps(state))
        self.write_clone_alert()
        try:
            code, out, err = self.run_main("--repo", "engine", "--json", "--alerts-dir",
                                           str(self.alerts))
        finally:
            self.state_path.write_text(json.dumps(STATE))
        self.assertEqual((code, err), (0, ""))
        report = json.loads(out)
        self.assertEqual(report["dispatch"]["claim_gate"]["behind"], 5)
        self.assertEqual(report["repos"]["engine"]["queue"]["gated"],
                         "main clone stale")


if __name__ == "__main__":
    unittest.main()
