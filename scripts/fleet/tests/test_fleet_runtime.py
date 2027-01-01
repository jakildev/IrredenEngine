"""Runtime selection must not change task identity or silently self-review."""

import io
import json
import shutil
import subprocess
import sys
import tempfile
import unittest
from contextlib import redirect_stdout
from pathlib import Path
from unittest.mock import patch

if not (Path(__file__).resolve().parents[1] / "fleet_runtime.py").is_file():
    print("SKIP: Codex adapter subject absent", file=sys.stderr)
    sys.exit(3)

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import fleet_runtime as runtime


class Routing(unittest.TestCase):
    def test_closed_codex_gate_moves_only_unfixed_choices(self):
        env = {"FLEET_RUNTIMES": "claude,codex", "FLEET_WORKER_RUNTIME": "codex"}
        self.assertEqual(runtime.choose_runtime("task", {}, "task:engine:1", env,
                                               codex_gate="closed"), "codex")
        balanced = {"FLEET_RUNTIMES": "claude,codex", "FLEET_WORKER_RUNTIME": "balanced"}
        codex_target = next(
            f"task:engine:{number}" for number in range(1, 100)
            if runtime.choose_runtime("task", {}, f"task:engine:{number}", balanced) == "codex")
        self.assertEqual(runtime.choose_runtime("task", {}, codex_target, balanced,
                                               codex_gate="closed"), "claude")
        self.assertEqual(runtime.choose_runtime("task", {}, codex_target, balanced,
                                               claude_gate="closed", codex_gate="closed"),
                         "codex")

    def test_closed_codex_gate_sends_a_claude_authored_review_to_claude(self):
        env = {"FLEET_RUNTIMES": "claude,codex", "FLEET_WORKER_RUNTIME": "balanced",
               "FLEET_CROSS_PROVIDER_REVIEW": "1"}
        claude, codex = ["fleet:author-claude"], ["fleet:author-codex"]
        cases = (
            ("codex closed", claude, env, "open", "closed", "claude"),
            ("codex open", claude, env, "open", "open", "codex"),
            ("pinned to codex", [*claude, "fleet:runtime-codex"], env,
             "open", "closed", "codex"),
            ("both closed", claude, env, "closed", "closed", "codex"),
            ("codex author, codex closed", codex, env, "open", "closed", "claude"),
            ("codex author, claude closed", codex, env, "closed", "open", "claude"),
            ("knob off", claude, {**env, "FLEET_CROSS_PROVIDER_REVIEW": "0",
                                  "FLEET_WORKER_RUNTIME": "claude"},
             "open", "closed", "claude"),
        )
        for name, labels, case_env, claude_gate, codex_gate, expected in cases:
            with self.subTest(name):
                self.assertEqual(runtime.choose_runtime(
                    "review", {"labels": labels}, "review:engine:2", case_env,
                    claude_gate, codex_gate=codex_gate), expected)

    def test_the_review_models_gate_decides_only_the_fallback(self):
        env = {"FLEET_RUNTIMES": "claude,codex", "FLEET_WORKER_RUNTIME": "balanced",
               "FLEET_CROSS_PROVIDER_REVIEW": "1", "FLEET_MODEL_OPUS": "opus"}
        off = {**env, "FLEET_CROSS_PROVIDER_REVIEW": "0"}
        claude = ["fleet:author-claude"]
        # (name, labels, env, lane gate, review-model gate, runtime, fallback)
        cases = (
            ("fallback, lane spent", claude, env, "closed", "open", "claude", True),
            ("fallback, review model spent", claude, env, "open", "closed", "codex", False),
            ("unstamped, lane spent", [], env, "closed", "open", "codex", False),
            ("unstamped, review model spent", [], env, "open", "closed", "claude", False),
            ("knob off, lane spent", claude, off, "closed", "open", "codex", False),
            ("knob off, review model spent", claude, off, "open", "closed", "claude", False),
        )
        with tempfile.TemporaryDirectory() as temp:
            path = Path(temp) / "slice.json"
            for name, labels, case_env, lane, review, expected, fallback in cases:
                path.write_text(json.dumps({"candidate_prs": [
                    {"number": 2, "labels": labels, "review_class": "opus"}]}))
                with self.subTest(name), \
                        patch.dict(runtime.os.environ, {
                            **case_env, "FLEET_STATE_DIR": temp, "FLEET_ALERTS_DIR": temp}), \
                        redirect_stdout(io.StringIO()) as output:
                    self.assertEqual(runtime.main(
                        ["route", str(path), "review:engine:2", "sonnet-reviewer", "",
                         "sonnet", "high", lane, "closed", "--explain",
                         "--review-claude-gate", review]), 0)
                    fields = output.getvalue().split()
                    self.assertEqual(fields[0], expected)
                    self.assertEqual("codex-gate-closed" in fields, fallback)

    def test_claude_only_host_never_falls_back(self):
        env = {"FLEET_RUNTIMES": "claude", "FLEET_CROSS_PROVIDER_REVIEW": "1"}
        for gate in ("open", "closed"):
            with self.subTest(gate=gate), \
                    self.assertRaisesRegex(ValueError, "codex unavailable on this host"):
                runtime.choose_runtime("review", {"labels": ["fleet:author-claude"]},
                                       "review:engine:2", env, codex_gate=gate)

    def test_claude_model_names_the_model_a_target_runs_at(self):
        slice_data = {
            "candidate_prs": [{"number": 1, "review_class": "opus"},
                              {"number": 2, "review_class": "sonnet"}],
            "feedback_prs": [{"number": 3}]}
        cases = (("review:engine:1", "sonnet-reviewer", "", "sonnet", "opus-knob"),
                 ("review:engine:2", "sonnet-reviewer", "", "lane-sonnet", "lane-sonnet"),
                 ("review:engine:1", "opus-reviewer", "", "lane-opus", "lane-opus"),
                 ("feedback:engine:3", "worker", "opus", "lane-opus", "lane-opus"))
        with tempfile.TemporaryDirectory() as temp:
            path = Path(temp) / "slice.json"
            path.write_text(json.dumps(slice_data))
            for target, role, cls, model, expected in cases:
                with self.subTest(target=target, role=role), \
                        patch.dict(runtime.os.environ, {
                            "FLEET_MODEL_OPUS": "opus-knob",
                            "FLEET_REVIEW_FIRST_PASS_CLASS": "auto"}), \
                        redirect_stdout(io.StringIO()) as output:
                    self.assertEqual(runtime.main(
                        ["claude-model", str(path), target, role, cls, model]), 0)
                    self.assertEqual(output.getvalue(), expected + "\n")

    def test_closed_codex_gate_holds_a_task_pinned_to_codex(self):
        env = {"FLEET_RUNTIMES": "claude,codex", "FLEET_WORKER_RUNTIME": "balanced"}
        self.assertEqual(runtime.choose_runtime(
            "task", {"labels": ["fleet:runtime-codex"]}, "task:engine:1", env,
            codex_gate="closed"), "codex")

    def test_review_fallback_never_overrides_a_sandbox_decline(self):
        env = {"FLEET_RUNTIMES": "claude,codex", "FLEET_CROSS_PROVIDER_REVIEW": "1"}
        record = {"labels": ["fleet:author-claude"]}
        self.assertEqual(runtime.choose_runtime(
            "review", record, "review:engine:2", env, declined_runtime="claude",
            codex_gate="closed"), "codex")
        with self.assertRaises(runtime.DeclinedRuntimeWithheld):
            runtime.choose_runtime("review", record, "review:engine:2", env,
                                   declined_runtime="codex", codex_gate="closed")

    def test_explain_reports_the_review_fallback_as_its_last_field(self):
        env = {"FLEET_RUNTIMES": "claude,codex", "FLEET_CROSS_PROVIDER_REVIEW": "1",
               "FLEET_MODEL_OPUS": "opus"}
        record = {"number": 2, "labels": ["fleet:author-claude"], "review_class": "opus"}
        with tempfile.TemporaryDirectory() as temp:
            path = Path(temp) / "slice.json"
            path.write_text(json.dumps({"candidate_prs": [record]}))
            args = ["route", str(path), "review:engine:2", "sonnet-reviewer", "", "sonnet",
                    "high", "open"]
            for gate, tail in (("closed", ["opus", "codex-gate-closed"]),
                               ("open", ["opus"])):
                with self.subTest(gate=gate), \
                        patch.dict(runtime.os.environ, {
                            **env, "FLEET_STATE_DIR": temp, "FLEET_ALERTS_DIR": temp}), \
                        redirect_stdout(io.StringIO()) as output:
                    self.assertEqual(runtime.main([*args, gate, "--explain"]), 0)
                    self.assertEqual(output.getvalue().split()[4:], tail)

    def test_targetless_role_routing(self):
        cases = (
            ({}, "epic-steward", "opus", "opus", "xhigh", "open",
             ("claude", "opus", "opus", "xhigh")),
            ({}, "epic-steward", "opus", "opus", "xhigh", "closed",
             ("codex", "opus", "gpt-6.3-astra", "medium")),
            ({"FLEET_CODEX_EFFORT_OPUS": "high"}, "epic-steward", "opus", "opus",
             "xhigh", "closed", ("codex", "opus", "gpt-6.3-astra", "high")),
            ({"FLEET_WORKER_RUNTIME": "claude"}, "epic-steward", "opus", "opus",
             "xhigh", "closed", ("claude", "opus", "opus", "xhigh")),
            ({"FLEET_WORKER_RUNTIME": "codex"}, "epic-steward", "opus", "opus",
             "xhigh", "open", ("codex", "opus", "gpt-6.3-astra", "medium")),
            ({"FLEET_RUNTIMES": "claude"}, "epic-steward", "opus", "opus", "xhigh",
             "closed", ("claude", "opus", "opus", "xhigh")),
            ({"FLEET_RUNTIMES": "codex"}, "epic-steward", "opus", "opus", "xhigh",
             "open", ("codex", "opus", "gpt-6.3-astra", "medium")),
            ({}, "design-answerer", "fable", "fable", "xhigh", "open",
             ("claude", "fable", "fable", "xhigh")),
            ({"FLEET_WORKER_RUNTIME": "codex"}, "design-answerer", "fable", "fable",
             "xhigh", "open", ("codex", "fable", "gpt-6.3-astra", "xhigh")),
            ({"FLEET_WORKER_RUNTIME": "codex"}, "triage", "opus", "opus",
             "high", "open", ("codex", "opus", "gpt-6.3-astra", "medium")),
            ({}, "platform-catchup", "opus", "opus", "high", "open",
             ("claude", "opus", "opus", "high")),
            ({}, "platform-catchup", "opus", "opus", "high", "closed",
             ("claude", "opus", "opus", "high")),
            ({"FLEET_WORKER_RUNTIME": "codex"}, "platform-catchup", "opus", "opus",
             "high", "closed", ("claude", "opus", "opus", "high")),
        )
        for overrides, role, cls, model, effort, gate, expected in cases:
            with self.subTest(role=role, gate=gate, overrides=overrides):
                env = {**self.env, **overrides}
                self.assertEqual(runtime.route_role(role, cls, model, effort, gate, env),
                                 expected)

        with self.assertRaisesRegex(ValueError, "unavailable"):
            runtime.route_role("epic-steward", "opus", "opus", "xhigh", "closed",
                               {"FLEET_RUNTIMES": "codex",
                                "FLEET_WORKER_RUNTIME": "claude"})
        with self.assertRaisesRegex(ValueError, "unavailable"):
            runtime.route_role("platform-catchup", "opus", "opus", "high", "open",
                               {"FLEET_RUNTIMES": "codex"})
        with self.assertRaisesRegex(ValueError, "target-less"):
            runtime.route_role("worker", "sonnet", "sonnet", "high", "closed", self.env)
        with self.assertRaisesRegex(ValueError, "class"):
            runtime.route_role("epic-steward", "unknown", "opus", "xhigh", "closed",
                               self.env)

    def test_targetless_role_executable(self):
        wrapper = Path(__file__).resolve().parents[1] / "fleet-runtime"
        bash = shutil.which("bash") or "bash"
        env = {**runtime.os.environ, **self.env}
        result = subprocess.run([bash, str(wrapper), "route-role", "epic-steward", "opus",
                                 "opus", "xhigh", "closed"], env=env,
                                capture_output=True, text=True, timeout=15)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(result.stdout.strip(), "codex opus gpt-6.3-astra medium")

    def test_route_diagnostic_escalates_reappears_and_clears(self):
        with tempfile.TemporaryDirectory() as temp:
            state = Path(temp) / "state"
            alerts = Path(temp) / "alerts"
            with patch.dict(runtime.os.environ, {"FLEET_ALERTS_DIR": str(alerts)}), \
                    patch.object(runtime.sys, "stderr", io.StringIO()) as log:
                for _ in range(3):
                    runtime.routing_problem(state, "review:engine:900", "unstamped")
                self.assertEqual(len(log.getvalue().splitlines()), 2)
                alert = next(alerts.iterdir())
                alert.unlink()
                runtime.routing_problem(state, "review:engine:900", "unstamped")
                self.assertEqual(json.loads(alert.read_text())["count"], 4)
                runtime.routing_problem(state, "review:engine:900")
                self.assertFalse(alert.exists())

    def test_wrapper_resume_preserves_provider_target_and_class(self):
        with tempfile.TemporaryDirectory() as temp:
            path = Path(temp) / "sidecar.json"
            data = dict(runtime="codex", target="task:engine:907", model="gpt-6-astra",
                        effort="xhigh", **{"class": "fable"})
            path.write_text(json.dumps(data))
            self.assertEqual(runtime.resume_route(path, self.env),
                             ("codex", "fable", "gpt-6-astra", "xhigh", "task:engine:907"))
            with self.assertRaisesRegex(ValueError, "unavailable"):
                runtime.resume_route(path, {"FLEET_RUNTIMES": "claude"})
            # Run the executable too, with no network or production-state access.
            wrapper = Path(__file__).resolve().parents[1] / "fleet-runtime"
            # Windows' CreateProcess searches System32 (the legacy WSL bash.exe
            # stub, a different filesystem namespace) before PATH, so a bare
            # "bash" can resolve to the wrong interpreter regardless of PATH
            # order; shutil.which walks PATH itself and finds the real
            # MSYS2/Git-Bash.
            bash = shutil.which("bash") or "bash"
            result = subprocess.run([bash, str(wrapper), "resume-route", str(path)],
                                    env={**runtime.os.environ, **self.env},
                                    capture_output=True, text=True, timeout=15)
            self.assertEqual(result.returncode, 0, result.stderr)
            self.assertEqual(result.stdout.strip(),
                             "codex fable gpt-6-astra xhigh task:engine:907")
            data["target"] = "task:engine:907;bad"
            path.write_text(json.dumps(data))
            with self.assertRaisesRegex(ValueError, "assignment"):
                runtime.resume_route(path, self.env)

    def setUp(self):
        self.env = {"FLEET_RUNTIMES": "claude,codex", "FLEET_CROSS_PROVIDER_REVIEW": "1"}

    def test_cross_review_both_directions(self):
        for author, reviewer in (("claude", "codex"), ("codex", "claude")):
            record = {"number": 901, "labels": [f"fleet:author-{author}"]}
            result = runtime.route({"flagged_prs": [record]}, "review:engine:901",
                                   "opus-reviewer", "", "opus", "high", self.env)
            self.assertEqual(result[0], reviewer)
            self.assertEqual(result[1], "opus")

    def test_first_pass_class_follows_the_pr(self):
        # The scout stamps a core-path PR `review_class: opus`; the sonnet
        # lane's first pass then runs at opus class (Codex resolves the model
        # from the class, Claude from FLEET_MODEL_OPUS) and is the final pass.
        def first_pass(data, number, model="sonnet", env=None, role="sonnet-reviewer"):
            cls = "opus" if role == "opus-reviewer" else ""
            return runtime.route(data, f"review:engine:{number}", role, cls, model,
                                 "high", env or self.env)

        core = {"number": 902, "labels": ["fleet:author-claude"], "review_class": "opus"}
        plain = {"number": 903, "labels": ["fleet:author-claude"], "review_class": "sonnet"}
        bare = {"number": 904, "labels": ["fleet:author-claude"]}
        data = {"candidate_prs": [core, plain, bare]}
        self.assertEqual(first_pass(data, 902), ("codex", "opus", "gpt-6.3-astra", "medium"))
        self.assertEqual(first_pass(data, 903)[1:3], ("sonnet", "gpt-6.2-sol"))
        self.assertEqual(first_pass(data, 904)[1], "opus",
                         "no stamp fails safe to opus class")
        # Claude side: a Codex-authored core PR holds until the class has a
        # model knob to name; it must never silently keep the Sonnet model.
        core_codex = {"number": 905, "labels": ["fleet:author-codex"], "review_class": "opus"}
        data = {"candidate_prs": [core_codex]}
        with self.assertRaisesRegex(ValueError, "FLEET_MODEL_OPUS"):
            first_pass(data, 905, "claude-sonnet-5")
        env = dict(self.env, FLEET_MODEL_OPUS="claude-opus-5[1m]")
        self.assertEqual(first_pass(data, 905, "claude-sonnet-5", env),
                         ("claude", "opus", "claude-opus-5[1m]", "high"))
        # The policy knob forces a class either way; the opus lane never routes.
        env = dict(self.env, FLEET_REVIEW_FIRST_PASS_CLASS="sonnet")
        self.assertEqual(first_pass({"candidate_prs": [core]}, 902, env=env)[1], "sonnet")
        env = dict(self.env, FLEET_REVIEW_FIRST_PASS_CLASS="opus")
        self.assertEqual(first_pass({"candidate_prs": [plain]}, 903, env=env)[1], "opus")
        flagged = {"flagged_prs": [dict(core, review_class="sonnet")]}
        self.assertEqual(first_pass(flagged, 902, "opus", env, role="opus-reviewer")[1],
                         "opus", "the opus lane keeps its class")
        env = dict(self.env, FLEET_REVIEW_FIRST_PASS_CLASS="fable")
        with self.assertRaisesRegex(ValueError, "FLEET_REVIEW_FIRST_PASS_CLASS"):
            first_pass({"candidate_prs": [core]}, 902, env=env)

    def test_verdict_replay_never_takes_the_cross_provider_review_arm(self):
        # A replay judges nothing, so the author's provider is not excluded,
        # and the PR's opus `review_class` stamp does not lift its class.
        record = {"number": 4483, "repo": "engine", "labels": ["fleet:author-codex"],
                  "review_class": "opus", "verdict_replay": True}
        data = {"candidate_prs": [record]}
        env = dict(self.env, FLEET_WORKER_RUNTIME="codex")
        self.assertEqual(runtime.choose_runtime("review", record, "review:engine:4483", env),
                         "claude")
        self.assertEqual(runtime.choose_runtime("verdict-replay", record,
                                                "verdict-replay:engine:4483", env), "codex")
        with patch.object(runtime, "review_class", side_effect=AssertionError("review arm")):
            routed = runtime.route(data, "verdict-replay:engine:4483", "sonnet-reviewer", "",
                                   "sonnet", "high", env)
        self.assertEqual(routed[:2], ("codex", "sonnet"))
        self.assertEqual(runtime.target_record(data, "verdict-replay:engine:4483"),
                         ("verdict-replay", record))
        self.assertIn("verdict-replay", runtime.PR_KINDS)

    def test_unstamped_review_falls_back_to_any_available_provider(self):
        picks = {runtime.choose_runtime("review", {}, f"review:engine:{n}", self.env)
                 for n in range(1, 100)}
        self.assertEqual(picks, {"claude", "codex"})
        for only in ("claude", "codex"):
            env = dict(self.env, FLEET_RUNTIMES=only)
            self.assertEqual(runtime.choose_runtime("review", {}, "review:engine:9", env), only)

    def test_unstamped_review_ignores_runtime_pins(self):
        record = {"labels": ["fleet:runtime-codex"]}
        picks = {runtime.choose_runtime("review", record, f"review:engine:{n}", self.env)
                 for n in range(1, 100)}
        self.assertEqual(picks, {"claude", "codex"})

    def test_stamped_review_with_no_opposite_provider_is_unavailable(self):
        self.env["FLEET_RUNTIMES"] = "claude"
        with self.assertRaisesRegex(ValueError, "unavailable"):
            runtime.choose_runtime("review", {"labels": ["fleet:author-claude"]},
                                   "review:engine:9", self.env)

    def test_balanced_is_stable_and_uses_both(self):
        values = [runtime.choose_runtime("task", {}, f"task:engine:{n}", self.env)
                  for n in range(1, 100)]
        self.assertEqual(set(values), {"claude", "codex"})
        self.env["FLEET_RUNTIMES"] = "codex,claude"
        self.assertEqual(values, [runtime.choose_runtime("task", {}, f"task:engine:{n}", self.env)
                                  for n in range(1, 100)])

    def test_sandbox_decline_steers_or_withholds_by_runtime_policy(self):
        record = {"issue": "#4402", "repo": "engine",
                  "updatedAt": "2026-10-16T00:00:00Z"}
        data = {"tasks_open": [record]}
        with tempfile.TemporaryDirectory() as temp:
            declined = Path(temp) / "declined"
            declined.mkdir()
            (declined / "task-engine-4402").write_text(
                f"{record['updatedAt']}\nSandbox policy rejects git push --force-with-lease\n"
                "worker\nruntime=codex\n")
            with patch.dict(runtime.os.environ, {"FLEET_STATE_DIR": temp}, clear=False):
                self.assertEqual(runtime.route(data, "task:engine:4402", "worker", "opus",
                                               "opus", "high", self.env)[0], "claude")
                with self.assertRaisesRegex(ValueError, "decline memory"):
                    runtime.route(data, "task:engine:4402", "worker", "opus", "opus",
                                  "high", {**self.env, "FLEET_WORKER_RUNTIME": "codex"})
                claude_pin = dict(record, labels=["fleet:runtime-claude"])
                self.assertEqual(runtime.route({"tasks_open": [claude_pin]},
                                               "task:engine:4402", "worker", "opus",
                                               "opus", "high", self.env)[0], "claude")

    def test_pin_and_class_are_independent(self):
        data = {"tasks_open": [{"id": "#905", "labels": ["fleet:runtime-codex"]}]}
        self.assertEqual(runtime.route(data, "task:engine:905", "worker", "fable",
                                       "fable", "high", self.env),
                         ("codex", "fable", "gpt-6.3-astra", "xhigh"))
        data["tasks_open"][0]["effort"] = "max"
        self.assertEqual(runtime.route(data, "task:engine:905", "worker", "fable",
                                       "fable", "high", self.env)[3], "max")

    def test_missing_target_and_conflicting_provenance_fail_closed(self):
        with self.assertRaises(ValueError):
            runtime.target_record({}, "task:engine:99")
        with self.assertRaises(ValueError):
            record = {"labels": ["fleet:author-claude", "fleet:author-codex"]}
            runtime.choose_runtime("review", record,
                                   "review:engine:99", self.env)

    def test_merge_target_resolves_against_merger_candidates(self):
        data = {"merger_candidates": [
            {"number": 77, "repo": "engine", "labels": ["fleet:author-codex"],
             "signal": "llm"},
            {"number": 77, "repo": "game", "labels": ["fleet:author-claude"],
             "signal": "needs-resolve"},
        ]}
        # The author's provider serves its own conflict while its gate is open.
        self.assertEqual(runtime.route(data, "merge:engine:77", "merger", "sonnet",
                                       "sonnet", "high", self.env)[0], "codex")
        self.assertEqual(runtime.route(data, "merge:game:77", "merger", "sonnet",
                                       "sonnet", "high", self.env)[0], "claude")
        self.assertEqual(runtime.route(data, "merge:game:77", "merger", "sonnet",
                                       "sonnet", "high", self.env, "closed")[0], "codex")
        # Author affinity alone is not a fixed choice: a closed gate moves it.
        feedback = {"feedback_prs": [data["merger_candidates"][1]]}
        self.assertEqual(runtime.route(feedback, "feedback:game:77", "worker", "opus",
                                       "opus", "high", self.env, "closed")[0], "codex")
        claude_only = {**self.env, "FLEET_RUNTIMES": "claude"}
        self.assertEqual(runtime.route(data, "merge:game:77", "merger", "sonnet",
                                       "sonnet", "high", claude_only, "closed")[0], "claude")
        with self.assertRaisesRegex(ValueError, "missing"):
            runtime.route({"prs": data["merger_candidates"]}, "merge:engine:77", "merger",
                          "sonnet", "sonnet", "high", self.env)

    def test_closed_claude_gate_moves_unfixed_targets_to_codex(self):
        claude_authored = ["fleet:author-claude"]
        cases = (
            ("task:engine:5858", "worker", {"tasks_open": [{"issue": "#5858"}]}),
            ("stack:engine:5858", "worker", {"tasks_open": [{"issue": "#5858"}]}),
            ("plan:engine:5858", "worker", {"needs_plan": [{"number": 5858}]}),
            ("feedback:engine:5863", "worker", {"feedback_prs": [
                {"number": 5863, "labels": claude_authored}]}),
            ("conflict:engine:5860", "worker", {"semantic_conflict_prs": [
                {"number": 5860, "labels": claude_authored}]}),
            ("review:engine:5860", "sonnet-reviewer",
             {"candidate_prs": [{"number": 5860}]}),
            ("merge:engine:5862", "merger", {"merger_candidates": [
                {"number": 5862, "labels": claude_authored}]}),
        )
        for target, role, data in cases:
            with self.subTest(target=target):
                self.assertEqual(runtime.route(data, target, role, "opus", "opus",
                                               "high", self.env, "open")[0], "claude")
                self.assertEqual(runtime.route(data, target, role, "opus", "opus",
                                               "high", self.env, "closed")[0], "codex")
        # Author affinity under a codex policy is still unfixed, so it moves too.
        feedback = cases[3][2]
        self.assertEqual(runtime.route(feedback, "feedback:engine:5863", "worker", "opus",
                                       "opus", "high",
                                       {**self.env, "FLEET_WORKER_RUNTIME": "codex"},
                                       "closed")[0], "codex")

    def test_closed_claude_gate_holds_fixed_choices(self):
        task = {"tasks_open": [{"issue": "#5858"}]}
        claude_policy = {**self.env, "FLEET_WORKER_RUNTIME": "claude"}
        cases = (
            ("task:engine:5858", "worker",
             {"tasks_open": [{"issue": "#5858", "labels": ["fleet:runtime-claude"]}]},
             self.env),
            ("task:engine:5858", "worker", task, claude_policy),
            ("feedback:engine:5863", "worker", {"feedback_prs": [
                {"number": 5863, "labels": ["fleet:author-claude"]}]}, claude_policy),
            ("merge:engine:5862", "merger", {"merger_candidates": [
                {"number": 5862, "labels": ["fleet:author-claude"]}]}, claude_policy),
            ("merge:engine:5863", "merger", {"merger_candidates": [
                {"number": 5863, "labels": ["fleet:runtime-claude"]}]}, self.env),
            ("review:engine:5861", "sonnet-reviewer", {"candidate_prs": [
                {"number": 5861, "labels": ["fleet:author-codex"]}]}, self.env),
            ("task:engine:5858", "worker", task, {**self.env, "FLEET_RUNTIMES": "claude"}),
        )
        for target, role, data, env in cases:
            with self.subTest(target=target, env=env, data=data):
                self.assertEqual(runtime.route(data, target, role, "opus", "opus",
                                               "high", env, "closed")[0], "claude")

    def test_codex_decline_beats_the_closed_gate_fall_over(self):
        record = {"issue": "#5858", "repo": "engine",
                  "updatedAt": "2026-12-13T00:00:00Z"}
        data = {"tasks_open": [record]}
        with tempfile.TemporaryDirectory() as temp:
            declined = Path(temp) / "declined"
            declined.mkdir()
            (declined / "task-engine-5858").write_text(
                f"{record['updatedAt']}\nSandbox policy rejects git push --force-with-lease\n"
                "worker\nruntime=codex\n")
            with patch.dict(runtime.os.environ, {"FLEET_STATE_DIR": temp}, clear=False):
                self.assertEqual(runtime.route(data, "task:engine:5858", "worker", "opus",
                                               "opus", "high", self.env, "closed")[0],
                                 "claude")

    def test_namespace_collision(self):
        data = {"candidate_prs": [{"number": 8, "repo": "engine"},
                                 {"number": 8, "repo": "game", "labels": ["fleet:author-codex"]}]}
        env = dict(self.env, FLEET_MODEL_OPUS="claude-opus-5[1m]")
        self.assertEqual(runtime.route(data, "review:game:8", "sonnet-reviewer", "",
                                       "sonnet", "high", env)[0], "claude")

    def test_cooldown_does_not_use_token_usage_as_quota(self):
        with tempfile.TemporaryDirectory() as temp:
            self.assertTrue(runtime.ready(temp))
            path = Path(temp) / "runtime-cooldown"
            path.mkdir()
            (path / "codex.json").write_text('{"until": 200}')
            with patch.object(runtime.time, "time", return_value=100):
                self.assertFalse(runtime.ready(temp))
            with patch.object(runtime.time, "time", return_value=201):
                self.assertTrue(runtime.ready(temp))

    def test_stamp_has_exact_provider_and_no_live_network(self):
        with patch.dict(runtime.os.environ, {}, clear=True), \
                patch.object(runtime.subprocess, "run") as run:
            run.return_value.returncode = 0
            run.return_value.stderr = b""
            runtime.stamp("123", "example/test", "codex")
            self.assertIn("fleet:author-codex", run.call_args.args[0])
            self.assertIn("fleet:author-claude", run.call_args.args[0])

    def test_stamp_resolves_repo_alias(self):
        with tempfile.TemporaryDirectory() as temp:
            state = Path(temp)
            (state / "repos.json").write_text(json.dumps({"game": "acme/game"}))
            with patch.dict(runtime.os.environ, {"FLEET_STATE_DIR": temp}, clear=True), \
                    patch.object(runtime.fleet_github, "run") as run:
                run.return_value = subprocess.CompletedProcess([], 0, b"", b"")
                runtime.stamp("123", "game", "codex")
            self.assertIn("acme/game", run.call_args.args[0])

    def test_stamp_refuses_each_reviewer_before_github(self):
        for role in ("sonnet-reviewer", "opus-reviewer", "smoke-worker"):
            with self.subTest(role=role), \
                    patch.dict(runtime.os.environ, {"FLEET_ROLE": role}, clear=True), \
                    patch.object(runtime.fleet_github, "run") as run:
                with self.assertRaisesRegex(ValueError, "reviewers"):
                    runtime.stamp("123", "engine", "codex")
                run.assert_not_called()

    def test_stamp_completes_graphql_refusal_through_rest(self):
        refusal = b"GraphQL: API rate limit already exceeded for user ID 1.\n"
        failed = subprocess.CompletedProcess([], 1, b"", refusal)
        with patch.dict(runtime.os.environ, {}, clear=True), \
                patch.object(runtime.fleet_github, "run", return_value=failed), \
                patch("fleet_gh_fallback.latch_refusal") as latch, \
                patch("fleet_gh_fallback.translate", return_value=b"url\n") as translate:
            runtime.stamp("123", "engine", "codex")
        latch.assert_called_once()
        translate.assert_called_once()


class Prune(unittest.TestCase):
    def _write_problem(self, state_dir, alerts_dir, key, count=1, with_alert=False):
        tag = runtime.hashlib.sha256(key.encode()).hexdigest()[:16]
        path = state_dir / "runtime-problems" / (tag + ".json")
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(json.dumps({"key": key, "reason": "x", "count": count}))
        if with_alert:
            alerts_dir.mkdir(parents=True, exist_ok=True)
            (alerts_dir / ("fleet-runtime-" + tag)).write_text(json.dumps(
                {"key": key, "reason": "x", "count": count}))
        return tag

    def _write_state(self, state_dir, repos, degraded=None):
        state_dir.mkdir(parents=True, exist_ok=True)
        data = {"repos": repos}
        if degraded is not None:
            data["degraded"] = degraded
        (state_dir / "state.json").write_text(json.dumps(data))

    def test_parked_conflict_requires_durable_refusal(self):
        held = "fleet:amending-mac-pool-3"
        pr = {"mergeable": "CONFLICTING", "labels": [held]}
        self.assertFalse(runtime._parked_conflict(pr))
        pr["labels"].append("fleet:design-proposed")
        self.assertTrue(runtime._parked_conflict(pr))
        self.assertFalse(runtime._parked_conflict(dict(pr, mergeable="UNKNOWN")))

    def test_missing_pr_slice_preserves_merge_route(self):
        with tempfile.TemporaryDirectory() as temp:
            state = Path(temp) / "state"
            alerts = Path(temp) / "alerts"
            self._write_problem(state, alerts, "route:merge:engine:81")
            self._write_state(state, {"engine": {}})
            self.assertEqual(runtime.prune(state, alerts), [])
            self._write_state(state, {"engine": {"prs": []}})
            self.assertEqual(runtime.prune(state, alerts), ["route:merge:engine:81"])

    def test_only_parked_merge_route_retires_on_healthy_snapshot(self):
        with tempfile.TemporaryDirectory() as temp:
            state = Path(temp) / "state"
            alerts = Path(temp) / "alerts"
            parked = "route:merge:engine:81"
            keys = [parked, "route:merge:game:81", "route:review:engine:81",
                    "route:merge:engine:82", "route:merge:engine:83"]
            tags = {key: self._write_problem(state, alerts, key, count=7, with_alert=True)
                    for key in keys}
            conflict = {"number": 81, "mergeable": "CONFLICTING", "labels": []}
            repos = {"engine": {"prs": [
                dict(conflict, labels=["fleet:gated"]),
                dict(conflict, number=82, labels=["fleet:amending-mac-pool-3"]),
                {"number": 83, "mergeable": "CONFLICTING"},
            ]}, "game": {"prs": [conflict]}}
            self._write_state(state, repos, degraded=["engine.prs"])
            self.assertEqual(runtime.prune(state, alerts), [])
            self._write_state(state, repos)
            self.assertEqual(runtime.prune(state, alerts), [parked])
            self.assertEqual(runtime.prune(state, alerts), [])
            for key, tag in tags.items():
                for path in (state / "runtime-problems" / (tag + ".json"),
                             alerts / ("fleet-runtime-" + tag)):
                    if key == parked:
                        self.assertFalse(path.exists())
                    else:
                        self.assertEqual(json.loads(path.read_text())["count"], 7)

    def test_closed_target_removes_both_files_open_target_survives(self):
        with tempfile.TemporaryDirectory() as temp:
            state_dir = Path(temp) / "state"
            alerts_dir = Path(temp) / "alerts"
            self._write_state(state_dir, {
                "engine": {"prs": [{"number": 900}], "tasks": {"open": [], "in_progress": [],
                                                                "plan_gated": []}},
            })
            closed_tag = self._write_problem(state_dir, alerts_dir,
                                             "route:review:engine:901", count=7, with_alert=True)
            open_tag = self._write_problem(state_dir, alerts_dir,
                                           "route:review:engine:900", count=7, with_alert=True)
            removed = runtime.prune(state_dir, alerts_dir)
            self.assertEqual(removed, ["route:review:engine:901"])
            self.assertFalse((state_dir / "runtime-problems" / (closed_tag + ".json")).exists())
            self.assertFalse((alerts_dir / ("fleet-runtime-" + closed_tag)).exists())
            self.assertTrue((state_dir / "runtime-problems" / (open_tag + ".json")).exists())
            self.assertTrue((alerts_dir / ("fleet-runtime-" + open_tag)).exists())

    def test_issue_kind_checked_against_open_task_lists(self):
        with tempfile.TemporaryDirectory() as temp:
            state_dir = Path(temp) / "state"
            alerts_dir = Path(temp) / "alerts"
            self._write_state(state_dir, {
                "engine": {"prs": [], "tasks": {"open": [{"number": 3851}],
                                                "in_progress": [], "plan_gated": []}},
            })
            self._write_problem(state_dir, alerts_dir, "route:task:engine:3851", count=3)
            closed_tag = self._write_problem(state_dir, alerts_dir,
                                             "route:task:engine:9", count=3)
            removed = runtime.prune(state_dir, alerts_dir)
            self.assertEqual(removed, ["route:task:engine:9"])
            self.assertFalse((state_dir / "runtime-problems" / (closed_tag + ".json")).exists())

    def test_plan_gated_bare_numbers_keep_issue_kind_live(self):
        with tempfile.TemporaryDirectory() as temp:
            state_dir = Path(temp) / "state"
            alerts_dir = Path(temp) / "alerts"
            self._write_state(state_dir, {
                "engine": {"prs": [], "tasks": {"open": [], "in_progress": [],
                                                "plan_gated": [700]}},
            })
            gated_tag = self._write_problem(state_dir, alerts_dir,
                                            "route:task:engine:700", count=3)
            self._write_problem(state_dir, alerts_dir, "route:task:engine:9", count=3)
            removed = runtime.prune(state_dir, alerts_dir)
            self.assertEqual(removed, ["route:task:engine:9"])
            self.assertTrue((state_dir / "runtime-problems" / (gated_tag + ".json")).exists())

    def test_plan_kinds_checked_against_planning_slices(self):
        with tempfile.TemporaryDirectory() as temp:
            state_dir = Path(temp) / "state"
            alerts_dir = Path(temp) / "alerts"
            self._write_state(state_dir, {
                "engine": {"prs": [], "tasks": {"open": [], "in_progress": [], "plan_gated": []},
                           "needs_plan": [{"number": 3540}], "plan_review": [{"number": 3541}]},
            })
            plan_tag = self._write_problem(state_dir, alerts_dir, "route:plan:engine:3540",
                                           count=3, with_alert=True)
            review_tag = self._write_problem(state_dir, alerts_dir,
                                             "route:planreview:engine:3541", count=3)
            self._write_problem(state_dir, alerts_dir, "route:plan:engine:9", count=3)
            removed = runtime.prune(state_dir, alerts_dir)
            self.assertEqual(removed, ["route:plan:engine:9"])
            self.assertTrue((state_dir / "runtime-problems" / (plan_tag + ".json")).exists())
            self.assertTrue((alerts_dir / ("fleet-runtime-" + plan_tag)).exists())
            self.assertTrue((state_dir / "runtime-problems" / (review_tag + ".json")).exists())

    def test_degraded_planning_slice_holds_issue_kinds(self):
        with tempfile.TemporaryDirectory() as temp:
            state_dir = Path(temp) / "state"
            alerts_dir = Path(temp) / "alerts"
            self._write_state(state_dir, {
                "engine": {"prs": [], "tasks": {"open": [], "in_progress": [], "plan_gated": []},
                           "needs_plan": [], "plan_review": []},
            }, degraded=["engine.needs_plan"])
            tag = self._write_problem(state_dir, alerts_dir, "route:plan:engine:3540", count=3)
            removed = runtime.prune(state_dir, alerts_dir)
            self.assertEqual(removed, [])
            self.assertTrue((state_dir / "runtime-problems" / (tag + ".json")).exists())

    def test_degraded_slice_is_left_untouched(self):
        with tempfile.TemporaryDirectory() as temp:
            state_dir = Path(temp) / "state"
            alerts_dir = Path(temp) / "alerts"
            self._write_state(state_dir, {
                "engine": {"prs": [], "tasks": {"open": [], "in_progress": [], "plan_gated": []}},
            }, degraded=["engine.prs"])
            tag = self._write_problem(state_dir, alerts_dir, "route:review:engine:901", count=3)
            removed = runtime.prune(state_dir, alerts_dir)
            self.assertEqual(removed, [])
            self.assertTrue((state_dir / "runtime-problems" / (tag + ".json")).exists())


if __name__ == "__main__":
    unittest.main()
