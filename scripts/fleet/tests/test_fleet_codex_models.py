#!/usr/bin/env python3
"""Hermetic coverage for the Codex model catalog decision check."""

import json
import os
import subprocess
import sys
import tempfile
import unittest
from datetime import datetime, timedelta, timezone
from pathlib import Path

SCRIPT_DIR = Path(__file__).resolve().parent
FLEET_DIR = SCRIPT_DIR.parent
SUBJECT = FLEET_DIR / "fleet_codex_models.py"
sys.path.insert(0, str(FLEET_DIR))

import fleet_runtime  # noqa: E402

models = None
if SUBJECT.exists():
    import fleet_codex_models as models  # noqa: E402

NOW = datetime(2026, 12, 25, 12, tzinfo=timezone.utc)


def row(slug, visibility="list", priority=1):
    return {"slug": slug, "visibility": visibility, "priority": priority}


def catalog(*rows):
    return json.dumps({"models": list(rows)})


class StubCodex:
    def __init__(self, live, bundled=None, failure=None):
        self.live = live
        self.bundled = bundled or catalog(row("gpt-5.0-astra"))
        self.failure = failure
        self.calls = []

    def __call__(self, args, env):
        self.calls.append((tuple(args), dict(env)))
        if self.failure == "missing":
            raise FileNotFoundError("codex not found")
        if self.failure == "nonzero" and args == ["debug", "models"]:
            return subprocess.CompletedProcess(args, 2, "", "failed")
        if args == ["debug", "models"]:
            return subprocess.CompletedProcess(args, 0, self.live, "")
        if args == ["debug", "models", "--bundled"]:
            return subprocess.CompletedProcess(args, 0, self.bundled, "")
        return subprocess.CompletedProcess(args, 0, "codex-cli 9.9.9\n", "")


class CodexModelsTest(unittest.TestCase):
    def setUp(self):
        self.assertIsNotNone(models, "fleet_codex_models.py is absent at the control ref")
        self.temp = tempfile.TemporaryDirectory()
        self.home = Path(self.temp.name) / "fleet"
        (self.home / "state").mkdir(parents=True)
        self.base_env = {
            "PATH": os.environ.get("PATH", ""),
            "FLEET_RUNTIMES": "claude,codex",
            "FLEET_CODEX_MODEL_FABLE": "gpt-6-astra",
            "FLEET_CODEX_MODEL_OPUS": "gpt-5.6-sol",
            "FLEET_CODEX_MODEL_SONNET": "gpt-5.6-terra",
        }
        self.live = catalog(
            row("gpt-6.3-astra", priority=1),
            row("gpt-6.2-astra", "hide", 0),
            row("gpt-6-astra", priority=7),
            row("gpt-6.2-sol", priority=3),
            row("gpt-5.6-sol", "hide", 10),
            row("gpt-6.1-terra", priority=5),
            row("gpt-reserve", priority=0),
        )

    def tearDown(self):
        self.temp.cleanup()

    def check(self, stub=None, now=NOW, env=None):
        return models.check(self.home, env or self.base_env, now, stub or StubCodex(self.live))

    def test_hidden_absent_and_outranked_classes_each_name_best_listed_model(self):
        result = self.check()
        found = {item["class"]: item for item in result["findings"]}
        self.assertEqual(set(found), {"fable", "opus", "sonnet"})
        self.assertEqual((found["fable"]["reason"], found["fable"]["best_model"]),
                         ("outranked at priority 7", "gpt-6.3-astra"))
        self.assertEqual((found["opus"]["reason"], found["opus"]["best_model"]),
                         ("visibility is hide", "gpt-6.2-sol"))
        self.assertEqual((found["sonnet"]["reason"], found["sonnet"]["best_model"]),
                         ("absent from the catalog", "gpt-6.1-terra"))
        self.assertNotIn("gpt-6.2-astra", {item["best_model"] for item in found.values()})
        self.assertEqual({item["age_days"] for item in found.values()}, {0})

    def test_best_models_have_no_findings(self):
        env = {**self.base_env,
               "FLEET_CODEX_MODEL_FABLE": "gpt-6.3-astra",
               "FLEET_CODEX_MODEL_OPUS": "gpt-6.2-sol",
               "FLEET_CODEX_MODEL_SONNET": "gpt-6.1-terra"}
        self.assertEqual(self.check(env=env)["findings"], [])

    def test_model_tied_on_the_best_priority_is_not_outranked(self):
        env = {**self.base_env,
               "FLEET_CODEX_MODEL_FABLE": "gpt-6.3-astra",
               "FLEET_CODEX_MODEL_OPUS": "gpt-6.2-sol",
               "FLEET_CODEX_MODEL_SONNET": "gpt-6.1-terra"}
        tied = catalog(
            row("gpt-6.3-astra", priority=1), row("gpt-6.1-sol", priority=3),
            row("gpt-6.2-sol", priority=3), row("gpt-6.1-terra", priority=5))
        self.assertEqual(self.check(StubCodex(tied), env=env)["findings"], [])

    def test_resolution_is_unchanged_while_every_class_has_a_finding(self):
        def resolved():
            return [fleet_runtime.resolve_assignment(
                "codex", "worker", cls, "unused", "medium", self.base_env)
                for cls in models.CLASSES]

        conf = self.home / "fleet-up.conf"
        conf.write_text("FLEET_CODEX_MODEL_OPUS=gpt-5.6-sol\n", encoding="utf-8")
        env_before, conf_before, before = dict(self.base_env), conf.read_bytes(), resolved()
        for now in (NOW, NOW + timedelta(hours=1)):
            result = self.check(now=now)
            self.assertEqual({item["class"] for item in result["findings"]},
                             set(models.CLASSES))
            self.assertEqual(resolved(), before)
        self.assertEqual((self.base_env, conf.read_bytes()), (env_before, conf_before))
        self.assertEqual({path.relative_to(self.temp.name).as_posix()
                          for path in Path(self.temp.name).rglob("*") if path.is_file()},
                         {"fleet/fleet-up.conf", "fleet/state/codex-models.json"})

    def test_conf_override_is_used_when_process_does_not_override_it(self):
        (self.home / "fleet-up.conf").write_text(
            "FLEET_RUNTIMES=claude,codex\nFLEET_CODEX_MODEL_OPUS=gpt-5.6-sol\n",
            encoding="utf-8")
        env = {"PATH": os.environ.get("PATH", ""),
               "FLEET_CODEX_MODEL_FABLE": "gpt-6.3-astra",
               "FLEET_CODEX_MODEL_SONNET": "gpt-6.1-terra"}
        result = self.check(env=env)
        self.assertEqual(len(result["findings"]), 1)
        self.assertEqual((result["findings"][0]["class"], result["findings"][0]["source"]),
                         ("opus", "FLEET_CODEX_MODEL_OPUS"))

    def test_missing_nonzero_bad_json_and_bundled_catalog_fail_quiet(self):
        cases = [
            StubCodex(self.live, failure="missing"),
            StubCodex(self.live, failure="nonzero"),
            StubCodex("not json"),
            StubCodex(self.live, bundled=self.live),
        ]
        for index, stub in enumerate(cases):
            with self.subTest(index=index):
                home = self.home / str(index)
                (home / "state").mkdir(parents=True)
                result = models.check(home, self.base_env, NOW, stub)
                self.assertEqual(result["findings"], [])
                self.assertTrue(result["cue"].startswith(
                    "Codex model catalog check could not run:"))

    def test_claude_only_host_starts_no_cli_and_ignores_old_record(self):
        stub = StubCodex(self.live)
        models.atomic_json(self.home / "state" / "codex-models.json", {
            "attempted_at": models.iso_time(NOW), "rows": json.loads(self.live)["models"],
            "failure": None,
        })
        result = models.check(self.home, {"FLEET_RUNTIMES": "claude"}, NOW, stub)
        self.assertEqual((result["findings"], result["cue"], stub.calls), ([], None, []))

    def test_attempt_is_once_per_day_after_success_and_failure(self):
        success = StubCodex(self.live)
        self.check(success)
        self.check(success, NOW + timedelta(hours=23, minutes=59))
        self.assertEqual(len(success.calls), 3)
        self.check(success, NOW + timedelta(hours=24))
        self.assertEqual(len(success.calls), 6)

        failed_home = self.home / "failed"
        (failed_home / "state").mkdir(parents=True)
        failed = StubCodex(self.live, failure="nonzero")
        models.check(failed_home, self.base_env, NOW, failed)
        models.check(failed_home, self.base_env,
                     NOW + timedelta(hours=23, minutes=59), failed)
        self.assertEqual(len(failed.calls), 1)
        models.check(failed_home, self.base_env, NOW + timedelta(hours=24), failed)
        self.assertEqual(len(failed.calls), 2)

    def test_dispatch_reads_stored_finding_without_starting_cli_or_writing(self):
        self.check()
        state = self.home / "state" / "codex-models.json"
        before = state.read_bytes()
        stub = StubCodex(self.live)
        due = NOW + timedelta(hours=24)
        result = self.check(stub, due, {**self.base_env, "FLEET_DISPATCH_ID": "dispatch"})
        self.assertEqual(len(result["findings"]), 3)
        self.assertEqual(stub.calls, [])
        self.assertEqual(state.read_bytes(), before)
        self.check(stub, due)
        self.assertEqual(len(stub.calls), 3, "the same read outside a dispatch was due")

    def test_answer_hides_only_matching_identity_and_new_best_returns(self):
        env = {**self.base_env,
               "FLEET_CODEX_MODEL_FABLE": "gpt-6.3-astra",
               "FLEET_CODEX_MODEL_SONNET": "gpt-6.1-terra"}
        first = self.check(env=env)["findings"]
        self.assertEqual([item["class"] for item in first], ["opus"])
        ledger = self.home / "decisions" / "ledger.jsonl"
        ledger.parent.mkdir(parents=True)
        ledger.write_text(json.dumps({
            "outcome": "answered",
            "item": {"repo": "host", "kind": "codex-model",
                     "identity": first[0]["identity"]},
            "model": "gpt-6.2-sol",
        }) + "\n", encoding="utf-8")
        self.assertEqual(self.check(now=NOW + timedelta(hours=1), env=env)["findings"], [])

        changed = catalog(
            row("gpt-6.3-astra", priority=1), row("gpt-6-astra", priority=7),
            row("gpt-6.4-sol", priority=1), row("gpt-6.2-sol", priority=3),
            row("gpt-5.6-sol", "hide", 10), row("gpt-6.1-terra", priority=5),
        )
        returned = self.check(StubCodex(changed), NOW + timedelta(days=1), env)["findings"]
        self.assertEqual([item["identity"] for item in returned], ["opus:gpt-6.4-sol"])

    def test_keep_answer_lapses_on_its_date_with_age_restarted(self):
        env = {**self.base_env,
               "FLEET_CODEX_MODEL_FABLE": "gpt-6.3-astra",
               "FLEET_CODEX_MODEL_SONNET": "gpt-6.1-terra"}
        finding = self.check(env=env)["findings"][0]
        ledger = self.home / "decisions" / "ledger.jsonl"
        ledger.parent.mkdir(parents=True)
        ledger.write_text(json.dumps({
            "outcome": "answered",
            "item": {"repo": "host", "kind": "codex-model",
                     "identity": finding["identity"]},
            "keep_until": "2026-12-27",
        }) + "\n", encoding="utf-8")
        self.assertEqual(self.check(now=datetime(2026, 12, 26, tzinfo=timezone.utc),
                                    env=env)["findings"], [])
        returned = self.check(now=datetime(2026, 12, 27, tzinfo=timezone.utc), env=env)
        self.assertEqual(returned["findings"][0]["first_seen"], "2026-12-27T00:00:00Z")


if __name__ == "__main__":
    unittest.main()
