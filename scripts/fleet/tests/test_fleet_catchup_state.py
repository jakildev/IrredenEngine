"""fleet-catchup-state: run selection, the owner lease, the engine commit a
run is built on, record validation, atomic writes, and merge-commit coverage.

Hermetic: every case has its own temporary HOME, the clock is passed with
--now, and coverage runs against a repository the case builds.
"""

import importlib.machinery
import importlib.util
import json
import os
import subprocess
import sys
import tempfile
import time
import unittest
from datetime import datetime, timedelta, timezone
from pathlib import Path
from unittest import mock

SUBJECT = Path(__file__).resolve().parents[1] / "fleet-catchup-state"
REPO, HOST = "EngineFixture", "windows-x86_64"
OLD, NEW = "a" * 40, "b" * 40
ENGINE_OLD, ENGINE_NEW = "e" * 40, "f" * 40
T0 = datetime(2026, 1, 5, 12, 0, tzinfo=timezone.utc)
ITEMS = ("DemoOne", "DemoTwo", "parity:DemoOne")


def at(**delta):
    return (T0 + timedelta(**delta)).isoformat()


class Case(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name).resolve()
        self.home = self.root / "home"
        self.home.mkdir()
        self.runs = self.home / ".fleet" / "platform-catchup" / "runs"
        self.env = {key: value for key, value in os.environ.items()
                    if not key.startswith("GIT_")}
        self.env.update(HOME=str(self.home), GIT_CONFIG_GLOBAL=os.devnull,
                        GIT_CONFIG_NOSYSTEM="1")

    def argv(self, *args):
        return [sys.executable, str(SUBJECT), *map(str, args)]

    def run_tool(self, *args, code=0):
        done = subprocess.run(self.argv(*args), env=self.env, cwd=self.root,
                              capture_output=True, timeout=60)
        out, err = done.stdout.decode(), done.stderr.decode()
        self.assertEqual(done.returncode, code, f"{args}\n{out}{err}")
        self.assertNotIn("Traceback", err)
        self.assertNotIn("\r", out)
        return out if code == 0 else err

    def start(self, master=OLD, owner="pane-a", now=None, items=ITEMS, engine=None, code=0):
        out = self.run_tool("start", "--repo", REPO, "--host-tag", HOST, "--master", master,
                            "--owner", owner, "--now", now or at(),
                            *(("--engine", engine) if engine else ()),
                            *[part for item in items for part in ("--item", item)], code=code)
        return dict(line.split("=", 1) for line in out.splitlines()) if code == 0 else out

    def write(self, verb, *args, owner="pane-a", now=None, master=OLD, engine=None, code=0):
        return self.run_tool(verb, "--state", self.path(master, engine), "--owner", owner,
                             "--now", now or at(minutes=1), *args, code=code)

    def path(self, master=OLD, engine=None):
        pair = f"-{engine[:12]}" if engine else ""
        return self.runs / f"{REPO}-{HOST}-{master[:12]}{pair}.json"

    def state(self, master=OLD, engine=None):
        return json.loads(self.path(master, engine).read_text(encoding="utf-8"))

    def plant(self, master=OLD, engine=None, **changes):
        state = {"master": master, "phase": "run", "owner": "pane-a", "updated_at": at(),
                 "batches": 0, "results": {}, "remaining": list(ITEMS), **changes}
        if engine:
            state.setdefault("engine", engine)
        self.runs.mkdir(parents=True, exist_ok=True)
        self.path(master, engine).write_text(json.dumps(state), encoding="utf-8")
        return self.path(master, engine).read_bytes()


class Start(Case):
    def test_creates_a_fresh_run(self):
        report = self.start()
        self.assertEqual(report, {"result": "created", "master": OLD,
                                  "state": self.path().as_posix()})
        self.assertEqual(self.state(), {
            "master": OLD, "phase": "build", "owner": "pane-a", "updated_at": at(),
            "batches": 0, "results": {}, "remaining": list(ITEMS)})

    def test_a_new_run_needs_a_work_list(self):
        self.assertIn("--item", self.start(items=(), code=2))
        self.assertFalse(self.path().exists())

    def test_the_same_owner_resumes_and_renews_the_lease(self):
        self.start()
        self.write("record", "DemoOne", "run", "pass")
        report = self.start(now=at(minutes=10), items=())
        self.assertEqual(report["result"], "resumed")
        self.assertEqual(self.state()["updated_at"], at(minutes=10))
        self.assertEqual(self.state()["remaining"], ["DemoTwo", "parity:DemoOne"])
        self.assertIn("pane-a", self.start(owner="pane-b", now=at(minutes=24), code=1))

    def test_another_owner_is_refused_inside_fifteen_minutes(self):
        self.start()
        before = self.path().read_bytes()
        error = self.start(owner="pane-b", now=at(minutes=14, seconds=59), code=1)
        self.assertIn("pane-a", error)
        self.assertEqual(self.path().read_bytes(), before)

    def test_another_owner_takes_over_at_fifteen_minutes(self):
        self.start()
        self.assertEqual(self.start(owner="pane-b", now=at(minutes=15))["result"], "took-over")
        self.assertEqual(self.state()["owner"], "pane-b")
        self.assertIn("pane-b", self.write("record", "DemoOne", "run", "pass",
                                           now=at(minutes=16), code=1))

    def test_an_unfinished_run_wins_over_a_newer_commit(self):
        self.start()
        report = self.start(master=NEW, now=at(hours=72))
        self.assertEqual(report, {"result": "resumed", "master": OLD,
                                  "state": self.path().as_posix()})
        self.assertFalse(self.path(NEW).exists())

    def test_an_older_run_is_abandoned_only_past_seventy_two_hours(self):
        self.start()
        self.assertEqual(self.start(master=NEW, now=at(hours=72, seconds=1))["result"], "created")
        self.assertEqual(self.state()["phase"], "abandoned")
        self.assertEqual(self.state()["remaining"], list(ITEMS))
        self.assertEqual(self.state(NEW)["phase"], "build")

    def test_a_stale_run_at_the_fetched_commit_resumes(self):
        self.start()
        self.write("record", "DemoOne", "run", "pass")
        self.assertEqual(self.start(now=at(hours=100))["result"], "resumed")
        self.assertEqual(self.state()["results"], {"DemoOne": {"run": "pass"}})

    def test_an_abandoned_run_at_the_fetched_commit_starts_fresh(self):
        self.plant(phase="abandoned", results={"DemoOne": {"run": "pass"}})
        self.assertEqual(self.start(now=at(hours=1))["result"], "created")
        self.assertEqual(self.state()["results"], {})

    def test_a_finished_run_is_reported_to_any_owner_unchanged(self):
        before = self.plant(phase="done", remaining=[], results={"DemoOne": {"run": "pass"}})
        report = self.start(owner="pane-b", now=at(minutes=1), items=())
        self.assertEqual(report["result"], "done")
        self.assertEqual(self.path().read_bytes(), before)

    def test_records_of_another_repo_or_host_are_not_selected(self):
        self.start()
        for repo, host in ((REPO, "macos-arm64"), ("Other", HOST)):
            out = self.run_tool("start", "--repo", repo, "--host-tag", host, "--master", NEW,
                                "--owner", "pane-b", "--now", at(), "--item", "DemoOne")
            self.assertIn("result=created", out)

    def test_two_unfinished_runs_fail_closed_naming_both(self):
        files = [self.plant(OLD), self.plant(NEW)]
        error = self.start(master="c" * 40, code=2)
        self.assertIn(self.path(OLD).name, error)
        self.assertIn(self.path(NEW).name, error)
        self.assertEqual([self.path(OLD).read_bytes(), self.path(NEW).read_bytes()], files)
        self.assertEqual(len(list(self.runs.glob("*.json"))), 2)

    def test_two_unfinished_runs_fail_closed_at_any_age(self):
        stale = at(hours=-73)
        for first, second, master in ((stale, stale, "c" * 40), (stale, at(), "c" * 40),
                                      (stale, at(), NEW), (stale, stale, NEW)):
            with self.subTest(first=first, second=second, master=master):
                files = [self.plant(OLD, updated_at=first), self.plant(NEW, updated_at=second)]
                error = self.start(master=master, code=2)
                self.assertIn(self.path(OLD).name, error)
                self.assertIn(self.path(NEW).name, error)
                self.assertEqual([self.path(OLD).read_bytes(), self.path(NEW).read_bytes()], files)
                self.assertEqual(len(list(self.runs.glob("*.json"))), 2)

    def test_an_untrustworthy_record_fails_closed_naming_the_file(self):
        for changes in (
                {"updated_at": at(minutes=5)}, {"updated_at": "2026-01-05T12:00:00"},
                {"updated_at": "yesterday"}, {"updated_at": 5}, {"phase": "paused"},
                {"batches": True}, {"owner": ""}, {"remaining": ["DemoOne", "DemoOne"]},
                {"remaining": ["smoke:DemoOne"]}, {"results": {"DemoOne": {"run": "ok"}}},
                {"results": {"DemoOne": {"smoke": "pass"}}}, {"host": HOST},
                {"phase": "done"}):
            with self.subTest(changes=changes):
                before = self.plant(**changes)
                self.assertIn(self.path().name, self.start(master="c" * 40, code=2))
                self.assertEqual(self.path().read_bytes(), before)
                self.assertEqual(len(list(self.runs.glob("*.json"))), 1)

    def test_a_record_renamed_to_another_commit_fails_closed(self):
        self.plant(NEW)
        os.replace(self.path(NEW), self.path(OLD))
        self.assertIn("does not match the file name", self.start(code=2))

    def test_truncated_json_and_a_bad_file_name_fail_closed(self):
        self.runs.mkdir(parents=True)
        for name in (self.path().name, f"{REPO}-{HOST}-abc.json"):
            with self.subTest(name=name):
                (self.runs / name).write_text('{"master": "a', encoding="utf-8")
                self.assertIn(name, self.start(code=2))
                (self.runs / name).unlink()

    def test_a_z_suffixed_time_is_read(self):
        self.plant(updated_at="2026-01-05T12:00:00Z")
        self.assertIn("pane-a", self.start(owner="pane-b", now=at(minutes=14), code=1))

    def test_malformed_arguments_are_usage_errors(self):
        good = {"--repo": REPO, "--host-tag": HOST, "--master": OLD, "--owner": "pane-a",
                "--item": "DemoOne", "--now": at()}
        for option, value in (("--repo", "../x"), ("--host-tag", "windows"),
                              ("--master", OLD[:12]), ("--owner", "a\nb"),
                              ("--item", "parity:"), ("--now", "2026-01-05T12:00:00")):
            with self.subTest(option=option):
                pairs = {**good, option: value}.items()
                self.run_tool("start", *[part for pair in pairs for part in pair], code=2)
        self.assertEqual(list(self.runs.glob("*.json")), [])


class EnginePair(Case):
    """A repo that builds on the engine: a run is its own commit and the engine's."""

    def test_a_run_on_an_engine_commit_is_named_and_reported_for_the_pair(self):
        report = self.start(engine=ENGINE_OLD)
        pair = self.path(OLD, ENGINE_OLD)
        self.assertEqual(pair.name, f"{REPO}-{HOST}-{'a' * 12}-{'e' * 12}.json")
        self.assertEqual(report, {"result": "created", "master": OLD, "engine": ENGINE_OLD,
                                  "state": pair.as_posix()})
        self.assertEqual(self.state(OLD, ENGINE_OLD)["engine"], ENGINE_OLD)
        self.assertFalse(self.path().exists())

    def test_a_finished_run_answers_only_for_its_own_engine_commit(self):
        before = self.plant(engine=ENGINE_OLD, phase="done", remaining=[])
        report = self.start(engine=ENGINE_NEW, now=at(minutes=1))
        self.assertEqual(report["result"], "created")
        self.assertEqual(report["engine"], ENGINE_NEW)
        self.assertEqual(self.state(OLD, ENGINE_NEW)["phase"], "build")
        self.assertEqual(self.path(OLD, ENGINE_OLD).read_bytes(), before)
        again = self.start(engine=ENGINE_OLD, now=at(minutes=2), items=())
        self.assertEqual(again, {"result": "done", "master": OLD, "engine": ENGINE_OLD,
                                 "state": self.path(OLD, ENGINE_OLD).as_posix()})
        self.assertEqual(self.state(OLD, ENGINE_NEW)["phase"], "abandoned")

    def test_a_run_with_no_engine_commit_and_one_with_it_do_not_answer_for_each_other(self):
        self.plant(engine=ENGINE_OLD, phase="done", remaining=[])
        self.assertEqual(self.start(now=at(minutes=1)),
                         {"result": "created", "master": OLD, "state": self.path().as_posix()})
        self.write("record", "DemoOne", "run", "pass", now=at(minutes=2))
        self.assertNotIn("engine", self.state())
        self.plant(NEW, phase="done", remaining=[])
        self.assertEqual(self.start(NEW, engine=ENGINE_OLD, now=at(minutes=3))["result"],
                         "created")
        self.assertEqual(self.state()["phase"], "abandoned")

    def test_an_unfinished_run_on_another_engine_commit_is_abandoned_past_the_lease(self):
        self.start(engine=ENGINE_OLD)
        before = self.path(OLD, ENGINE_OLD).read_bytes()
        error = self.start(owner="pane-b", engine=ENGINE_NEW,
                           now=at(minutes=14, seconds=59), code=1)
        self.assertIn("pane-a", error)
        self.assertEqual(self.path(OLD, ENGINE_OLD).read_bytes(), before)
        self.assertFalse(self.path(OLD, ENGINE_NEW).exists())
        report = self.start(owner="pane-b", engine=ENGINE_NEW, now=at(minutes=15))
        self.assertEqual(report["result"], "created")
        self.assertEqual(self.state(OLD, ENGINE_OLD)["phase"], "abandoned")
        self.assertEqual(self.state(OLD, ENGINE_OLD)["remaining"], list(ITEMS))
        self.assertEqual(self.state(OLD, ENGINE_NEW)["owner"], "pane-b")

    def test_a_renewal_that_names_another_engine_commit_abandons_the_owners_run(self):
        self.start(engine=ENGINE_OLD)
        self.assertIn("--item", self.start(engine=ENGINE_NEW, now=at(minutes=1),
                                           items=(), code=2))
        self.assertEqual(self.state(OLD, ENGINE_OLD)["phase"], "build")
        self.assertEqual(self.start(engine=ENGINE_NEW, now=at(minutes=2))["result"], "created")
        self.assertEqual(self.state(OLD, ENGINE_OLD)["phase"], "abandoned")

    def test_an_older_repo_commit_on_the_same_engine_commit_still_wins(self):
        self.start(engine=ENGINE_OLD)
        report = self.start(NEW, engine=ENGINE_OLD, now=at(hours=72))
        self.assertEqual(report, {"result": "resumed", "master": OLD, "engine": ENGINE_OLD,
                                  "state": self.path(OLD, ENGINE_OLD).as_posix()})
        self.assertFalse(self.path(NEW, ENGINE_OLD).exists())

    def test_a_record_that_disagrees_with_its_name_or_engine_fails_closed(self):
        self.plant(engine=ENGINE_OLD)
        os.replace(self.path(OLD, ENGINE_OLD), self.path(OLD, ENGINE_NEW))
        self.assertIn("does not match the file name", self.start(engine=ENGINE_NEW, code=2))
        os.replace(self.path(OLD, ENGINE_NEW), self.path())
        self.assertIn("does not match the file name", self.start(code=2))
        self.path().unlink()
        pair = self.path(OLD, ENGINE_OLD)
        for engine in ("e" * 12, 7, None):
            with self.subTest(engine=engine):
                self.plant(engine=ENGINE_OLD)
                pair.write_text(json.dumps({**self.state(OLD, ENGINE_OLD), "engine": engine}),
                                encoding="utf-8")
                before = pair.read_bytes()
                self.assertIn("engine is not a full commit id",
                              self.start(engine=ENGINE_OLD, code=2))
                self.assertEqual(pair.read_bytes(), before)

    def test_the_writers_and_show_work_on_a_run_with_an_engine_commit(self):
        state = self.start(engine=ENGINE_OLD, items=("DemoOne",))["state"]
        self.write("record", "DemoOne", "run", "pass", engine=ENGINE_OLD)
        self.assertIn("phase=sweep", self.write("batch-end", engine=ENGINE_OLD))
        listed = self.run_tool("show", "--repo", REPO, "--host-tag", HOST).splitlines()
        self.assertEqual(len(listed), 1)
        self.assertIn(f"master={OLD} engine={ENGINE_OLD} ", listed[0])
        self.assertIn("phase=done", self.write("done", engine=ENGINE_OLD))
        shown = json.loads(self.run_tool("show", "--state", state))
        self.assertEqual(list(shown)[:2], ["master", "engine"])
        self.assertEqual(shown["engine"], ENGINE_OLD)

    def test_a_malformed_engine_argument_is_a_usage_error(self):
        for engine in ("e" * 12, "HEAD"):
            with self.subTest(engine=engine):
                self.start(engine=engine, code=2)
        self.assertEqual(list(self.runs.glob("*.json")), [])


class Writers(Case):
    def test_record_stores_the_result_and_drops_only_that_item(self):
        self.start()
        self.write("record", "DemoTwo", "run", "crash")
        self.assertEqual(self.state()["remaining"], ["DemoOne", "parity:DemoOne"])
        self.write("record", "DemoOne", "parity", "red", now=at(minutes=2))
        self.assertEqual(self.state()["remaining"], ["DemoOne"])
        self.assertEqual(self.state()["results"],
                         {"DemoTwo": {"run": "crash"}, "DemoOne": {"parity": "red"}})
        self.assertEqual(self.state()["updated_at"], at(minutes=2))

    def test_a_build_ok_keeps_the_work_and_a_failure_removes_it(self):
        self.start()
        self.write("record", "DemoOne", "build", "ok")
        self.assertEqual(self.state()["remaining"], list(ITEMS))
        self.write("record", "DemoOne", "build", "failed")
        self.assertEqual(self.state()["remaining"], ["DemoTwo"])
        self.assertIn("already failed", self.write("record", "DemoOne", "build", "ok", code=1))
        self.assertEqual(self.state()["results"]["DemoOne"], {"build": "failed"})

    def test_a_build_result_needs_no_work_item(self):
        self.start()
        self.write("record", "BuildOnly", "build", "ok")
        self.assertEqual(self.state()["results"], {"BuildOnly": {"build": "ok"}})

    def test_results_outside_the_schema_are_refused(self):
        self.start()
        before = self.path().read_bytes()
        for args, code in ((("DemoOne", "run", "ok"), 2), (("DemoOne", "build", "pass"), 2),
                           (("DemoOne", "smoke", "pass"), 2),
                           (("parity:DemoOne", "parity", "green"), 2),
                           (("DemoThree", "run", "pass"), 1),
                           (("DemoTwo", "parity", "green"), 1)):
            with self.subTest(args=args):
                self.write("record", *args, code=code)
        self.assertEqual(self.path().read_bytes(), before)

    def test_every_writer_refuses_another_owner(self):
        self.plant(remaining=[])
        before = self.path().read_bytes()
        for args in (("record", "DemoOne", "build", "ok"), ("batch-end",), ("done",)):
            with self.subTest(verb=args[0]):
                self.assertIn("pane-a", self.write(*args, owner="pane-b", now=at(hours=1), code=1))
        self.assertEqual(self.path().read_bytes(), before)

    def test_every_writer_refuses_a_finished_run(self):
        for phase in ("done", "abandoned"):
            before = self.plant(phase=phase, remaining=[])
            for args in (("record", "DemoOne", "build", "ok"), ("batch-end",), ("done",)):
                with self.subTest(phase=phase, verb=args[0]):
                    self.assertIn(phase, self.write(*args, code=1))
            self.assertEqual(self.path().read_bytes(), before)

    def test_every_writer_refuses_a_record_from_the_future(self):
        before = self.plant(remaining=[], updated_at=at(minutes=5))
        for args in (("record", "DemoOne", "build", "ok"), ("batch-end",), ("done",)):
            with self.subTest(verb=args[0]):
                self.assertIn("future", self.write(*args, code=2))
        self.assertEqual(self.path().read_bytes(), before)

    def test_batch_end_counts_and_moves_the_phase(self):
        self.start(items=("DemoOne",))
        self.assertEqual(self.write("batch-end"), "remaining=1\nbatches=1\nphase=run\n")
        self.write("record", "DemoOne", "run", "pass")
        self.assertEqual(self.write("batch-end"), "remaining=0\nbatches=2\nphase=sweep\n")
        self.assertEqual((self.state()["batches"], self.state()["phase"]), (2, "sweep"))

    def test_done_needs_an_empty_work_list(self):
        self.start(items=("DemoOne",))
        self.assertIn("DemoOne", self.write("done", code=1))
        self.assertEqual(self.state()["phase"], "build")
        self.write("record", "DemoOne", "run", "no-verdict")
        self.write("done")
        self.assertEqual(self.state()["phase"], "done")

    def test_a_state_path_outside_the_run_directory_is_refused(self):
        before = self.plant(remaining=[])
        outside = self.root / self.path().name
        os.replace(self.path(), outside)
        paths = [outside, self.runs / ".." / outside.name, self.runs / "notes.json"]
        if os.name != "nt":
            # A sound record under the right name, stored somewhere else.
            self.path().symlink_to(outside)
            paths.append(self.path())
        for path in paths:
            with self.subTest(path=path):
                self.assertIn("not a run record", self.run_tool(
                    "batch-end", "--state", path, "--owner", "pane-a", "--now", at(), code=2))
        self.assertEqual(outside.read_bytes(), before)


class Durability(Case):
    def load(self):
        loader = importlib.machinery.SourceFileLoader("fleet_catchup_state", str(SUBJECT))
        module = importlib.util.module_from_spec(
            importlib.util.spec_from_loader(loader.name, loader))
        # The loader would leave a cache directory beside the fleet scripts.
        with mock.patch.object(sys, "dont_write_bytecode", True):
            loader.exec_module(module)
        return module

    def test_a_failed_write_leaves_the_old_record_and_no_temporary_file(self):
        self.start()
        before = self.path().read_bytes()
        module = self.load()
        state = module.read_state(self.path())
        state["batches"] = 9
        for name in ("fsync", "replace"):
            with self.subTest(fails=name):
                def interrupted(*_):
                    # The target is whole at every point before the replace.
                    self.assertEqual(self.path().read_bytes(), before)
                    raise KeyboardInterrupt
                with mock.patch.object(module.os, name, interrupted), \
                        self.assertRaises(KeyboardInterrupt):
                    module.write_state(self.path(), state)
                self.assertEqual(self.path().read_bytes(), before)
                self.assertEqual(sorted(p.name for p in self.runs.iterdir()),
                                 [".lock", self.path().name])
        module.write_state(self.path(), state)
        self.assertEqual(self.state()["batches"], 9)

    def test_a_writer_waiting_on_a_takeover_does_not_restore_the_old_owner(self):
        self.start()
        module = self.load()
        with mock.patch.dict(os.environ, {"HOME": str(self.home)}), module.run_lock():
            late = subprocess.Popen(
                self.argv("record", "--state", self.path(), "--owner", "pane-a",
                          "--now", at(minutes=16), "DemoOne", "run", "pass"),
                env=self.env, stdout=subprocess.DEVNULL, stderr=subprocess.PIPE)
            time.sleep(1)
            self.assertIsNone(late.poll(), "the writer did not wait for the lock")
            module.write_state(self.path(), {**self.state(), "owner": "pane-b",
                                             "updated_at": at(minutes=16)})
        error = late.communicate(timeout=60)[1].decode()
        self.assertEqual(late.returncode, 1, error)
        self.assertIn("pane-b", error)
        self.assertEqual((self.state()["owner"], self.state()["results"]), ("pane-b", {}))

    def test_parallel_records_lose_no_result(self):
        targets = [f"Demo{index}" for index in range(8)]
        self.start(items=targets)
        writers = [subprocess.Popen(
            self.argv("record", "--state", self.path(), "--owner", "pane-a",
                      "--now", at(minutes=1), target, "run", "pass"),
            env=self.env, stdout=subprocess.DEVNULL) for target in targets]
        self.assertEqual([writer.wait(timeout=60) for writer in writers], [0] * len(targets))
        self.assertEqual(sorted(self.state()["results"]), targets)
        self.assertEqual(self.state()["remaining"], [])


class Readers(Case):
    def test_show_prints_the_record_and_leaves_the_file_alone(self):
        before = self.plant()
        shown = self.run_tool("show", "--state", self.path())
        self.assertEqual(json.loads(shown), json.loads(before))
        self.assertEqual(self.path().read_bytes(), before)

    def test_show_lists_only_unfinished_runs(self):
        self.assertEqual(self.run_tool("show", "--repo", REPO, "--host-tag", HOST), "")
        self.plant(NEW, phase="done", remaining=[])
        self.plant(OLD)
        lines = self.run_tool("show", "--repo", REPO, "--host-tag", HOST).splitlines()
        self.assertEqual(len(lines), 1)
        for part in ("phase=run", "remaining=3", "owner=pane-a", f"master={OLD}",
                     f"state={self.path().as_posix()}"):
            self.assertIn(part, lines[0])

    def test_show_takes_one_form(self):
        for args in ((), ("--repo", REPO), ("--state", self.path(), "--repo", REPO,
                                           "--host-tag", HOST)):
            with self.subTest(args=args):
                self.assertIn("show takes", self.run_tool("show", *args, code=2))

    def git(self, *args):
        return subprocess.run(["git", "-C", str(self.root / "clone"), *args], env=self.env,
                              check=True, capture_output=True, text=True).stdout.strip()

    def commit(self, message):
        self.git("-c", "user.name=fixture", "-c", "user.email=fixture@example.invalid",
                 "commit", "-q", "--allow-empty", "-m", message)
        return self.git("rev-parse", "HEAD")

    def test_covered_answers_from_the_run_commit(self):
        (self.root / "clone").mkdir()
        self.git("init", "-q")
        merged = self.commit("merged")
        master = self.commit("master")
        self.git("checkout", "-q", "--detach", merged)
        side = self.commit("side")
        before = self.plant(master)

        def covered(commit, code, repo_dir=self.root / "clone"):
            return self.run_tool("covered", "--state", self.path(master),
                                 "--repo-dir", repo_dir, commit, code=code)

        covered(merged, 0)
        covered(master, 0)
        covered(side, 1)
        self.assertIn("git merge-base failed", covered("d" * 40, 2))
        self.assertIn("git merge-base failed", covered(merged, 2, self.root / "absent"))
        self.assertIn("merge commit", covered("HEAD", 2))
        self.assertEqual(self.path(master).read_bytes(), before)


if __name__ == "__main__":
    unittest.main()
