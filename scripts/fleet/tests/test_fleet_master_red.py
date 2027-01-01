"""Hermetic replays for fleet-master-red, which names the merge that broke master.

GitHub is a fake at fleet_github.run that raises on a call it does not model.
Master's history is a real repository under the case's temp root. Suite
readings come from an injected reader that raises unless the case scripts it,
and the revert cases run a tiny local suite runner against both trees.
"""

import datetime as dt
import importlib.machinery
import importlib.util
import json
import os
import re
import subprocess
import sys
import tempfile
import threading
import unittest
from pathlib import Path
from unittest.mock import patch

FLEET = Path(__file__).resolve().parents[1]
SUBJECT = FLEET / "fleet-master-red"
if not SUBJECT.is_file():
    print("SKIP: fleet-master-red subject absent", file=sys.stderr)
    sys.exit(3)
sys.path.insert(0, str(FLEET))
_loader = importlib.machinery.SourceFileLoader("fleet_master_red", str(SUBJECT))
_spec = importlib.util.spec_from_loader("fleet_master_red", _loader)
master_red = importlib.util.module_from_spec(_spec)
_loader.exec_module(master_red)
master_ci = master_red.master_ci
master_reading = master_red.master_reading
from test_fleet_github import make_gh  # noqa: E402

SUITES = ("test_registry.py", "test_paths.sh")
INCIDENT = 900
NOW = 1_800_000_000
FLEET_APP = {"user": {"login": "fleet-mac[bot]", "type": "Bot"},
             "performed_via_github_app": {"owner": {"login": "jakildev"}}}


# A `gh` that reports the identity and tokens of its own process.
IDENTITY_BODY = r'''
import os
print(os.environ.get("FLEET_GH_IDENTITY", "-"),
      *("set" if os.environ.get(k) else "-" for k in ("GH_TOKEN", "GITHUB_TOKEN")))
'''


def _done(value):
    return subprocess.CompletedProcess([], 0, stdout=json.dumps(value), stderr="")


class FakeGitHub:
    """The incident, its comments, and the hosted runs on master."""

    def __init__(self):
        self.issues, self.comments, self.runs, self.writes = [], [], {}, []
        self.next_id = 5000

    def add_comment(self, body):
        self.comments.append({"id": self.next_id, "body": body, **FLEET_APP})
        self.next_id += 1

    def add_run(self, sha, run_id, conclusion, failed=(), skipped_job=False, skipped=(),
                absent=()):
        self.runs[sha] = {
            "id": run_id, "status": "completed", "conclusion": conclusion,
            "created_at": "2026-12-24T03:46:00Z", "failed": list(failed),
            "skipped_job": skipped_job, "log": self.job_log(failed, skipped, absent),
        }

    @staticmethod
    def job_log(failed, skipped, absent):
        """run_all.sh's output as a job log gives it; none when `skipped` is None.
        The log does not mention an `absent` suite."""
        if skipped is None:
            return None
        passed = [name for name in (*SUITES, "test_validation_index.py", "test_other.py")
                  if name not in {*failed, *skipped, *absent}]
        lines = [f"PASS  {name} (wall 1s)" for name in passed]
        lines.append(f"run_all.sh: {len(passed) + len(failed) + len(skipped)} suite(s) \u2014 "
                     f"{len(passed)} passed, {len(failed)} failed, {len(skipped)} skipped "
                     "\u2014 wall 826s")
        if skipped:
            lines.append(f"run_all.sh: skipped: {' '.join(skipped)}")
        return "".join(f"2026-12-24T03:46:00.2780668Z {line}\n" for line in lines)

    def _run_by_id(self, run_id):
        return next(run for run in self.runs.values() if run["id"] == run_id)

    def __call__(self, args, **_kwargs):
        args = list(args)
        if args[:2] == ["issue", "comment"]:
            body = Path(args[args.index("--body-file") + 1]).read_text(encoding="utf-8")
            self.add_comment(body)
            self.writes.append("comment")
            return _done("")
        if args[:2] == ["api", "--method"]:
            comment_id = int(args[3].rsplit("/", 1)[1])
            row = next((row for row in self.comments if row["id"] == comment_id), None)
            if row is None:
                return subprocess.CompletedProcess(args, 1, stdout="", stderr="HTTP 404")
            if args[2] == "DELETE":
                self.comments.remove(row)
                self.writes.append("delete")
                return _done("")
            assert args[2] == "PATCH", args
            field = args[args.index("-F") + 1]
            assert field.startswith("body=@"), field
            row["body"] = Path(field[len("body=@"):]).read_text(encoding="utf-8")
            self.writes.append("edit")
            return _done({})
        endpoint = args[-1]
        if len(args) == 2 and endpoint.endswith("/logs"):
            log = self._run_by_id(int(endpoint.split("/")[-2]))["log"]
            if log is None:
                return subprocess.CompletedProcess(args, 1, stdout="", stderr="HTTP 410")
            return subprocess.CompletedProcess(args, 0, stdout=log, stderr="")
        paged = args[:3] == ["api", "--paginate", "--slurp"]
        if args[0] == "api" and (paged or len(args) == 2):
            answer = self.read(endpoint)
            return _done([answer] if paged else answer)
        raise AssertionError(f"unexpected call: {args}")

    def read(self, endpoint):
        path, _, query = endpoint.partition("?")
        path = path.removeprefix("repos/jakildev/IrredenEngine").strip("/")
        if path == "":
            return {"default_branch": "master"}
        if path == "issues" and "labels=fleet:master-red" in query and (
                "state=open" in query or "state=all" in query):
            return self.issues
        if path == f"issues/{INCIDENT}/comments":
            return self.comments
        if path.startswith("actions/workflows/"):
            rows = [{**run, "head_sha": sha} for sha, run in self.runs.items()]
            if "head_sha=" in query:
                sha = query.split("head_sha=")[1].split("&")[0]
                rows = [row for row in rows if row["head_sha"] == sha]
            return {"workflow_runs": rows}
        if path.startswith("actions/runs/"):
            run = self._run_by_id(int(path.split("/")[2]))
            jobs = [{"id": run["id"], "name": "fleet-tests", "conclusion": run["conclusion"],
                     "steps": [{"name": "run", "conclusion": run["conclusion"]}]}]
            if run["skipped_job"]:
                jobs.append({"id": 1, "name": "suites", "conclusion": "skipped"})
            return {"jobs": jobs}
        if path.startswith("check-runs/"):
            run = self._run_by_id(int(path.split("/")[1]))
            return [{"title": master_ci.SUITES_ANNOTATION_TITLE,
                     "message": " ".join(f"{name}@1" for name in run["failed"])}]
        raise AssertionError(f"unexpected read: {endpoint}")


class ReplayCase(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        self.origin = self.root / "origin"
        self.git("init", "-q", "-b", "master", str(self.origin), cwd=self.root)
        self.sha = {}
        self.github = FakeGitHub()
        self.suite_calls = []
        self.suite_answers = {}
        self.suite_skips = {}
        self.suite_absent = {}
        env = patch.dict(os.environ, {
            "HOME": str(self.root), "FLEET_ENGINE_ROOT": str(self.root / "engine"),
        })
        env.start()
        self.addCleanup(env.stop)
        for name in ("FLEET_STATE_DIR", "FLEET_ALERTS_DIR", "FLEET_PUBLIC_TEXT_TERM_FILE"):
            os.environ.pop(name, None)

    def git(self, *args, cwd=None):
        return subprocess.run(
            ["git", "-c", "user.name=fleet test", "-c", "user.email=fleet-test@invalid", *args],
            cwd=cwd or self.origin, check=True, capture_output=True, text=True).stdout.strip()

    def merge(self, number, title="a change"):
        self.git("commit", "-q", "--allow-empty", "-m", f"{title} (#{number})")
        self.sha[number] = self.git("rev-parse", "HEAD")

    def open_incident(self, number, run_id, workflow="fleet-tests.yml", failed=SUITES):
        """The incident as the scout opens it from a red hosted run on one merge."""
        self.github.add_run(self.sha[number], run_id, "failure", failed)
        run = {"databaseId": run_id, "headSha": self.sha[number],
               "url": f"https://example.invalid/runs/{run_id}"}
        details = {"failed_jobs": ["fleet-tests"],
                   "failed_suites": [f"{name}@1" for name in failed]}
        self.github.issues = [{
            "number": INCIDENT, "state": "open", "user": FLEET_APP["user"],
            "body": master_ci._tracker_body(workflow, run, details)}]
        self.git("clone", "-q", str(self.origin), str(self.root / "engine"), cwd=self.root)

    def read_suites(self, commit, suites, _seconds):
        self.suite_calls.append(commit)
        self.assertEqual(sorted(suites), sorted(SUITES))
        if commit not in self.suite_answers:
            raise master_red.Unread("no scripted suite reading")
        failed = self.suite_answers[commit]
        skipped = self.suite_skips.get(commit, ())
        absent = self.suite_absent.get(commit, ())
        answers = {name: "fail" if name in failed else "skip" if name in skipped
                   else "absent" if name in absent else "pass" for name in suites}
        for name, value in answers.items():
            master_red.fleet_trial_merge._record_suite(
                self.root / ".fleet", master_ci.ENGINE_REPO, commit, None, name, value)
        return answers

    def run_tool(self, now=NOW):
        seconds = now if now is not None else master_red.now_seconds()
        stamp = dt.datetime.fromtimestamp(seconds, dt.timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ")
        with patch.object(master_ci.fleet_github, "run", self.github), \
                patch.object(master_reading, "_utc_now", lambda: stamp), \
                patch.object(master_red, "log", lambda _message: None):
            return master_red.run_auto(master_red.Paths(), self.read_suites, now=now)

    def on_other_host(self, now=NOW):
        """A whole pass by a host with its own state directory."""
        with patch.dict(os.environ, {"FLEET_STATE_DIR": str(self.root / "other-state")}):
            return self.run_tool(now)

    def section(self):
        self.assertEqual(len(self.github.comments), 1)
        return self.github.comments[0]["body"]

    def assert_culprit(self, number):
        body = self.section()
        self.assertIn(f"<!-- fleet-master-red culprit={self.sha[number]} -->", body)
        self.assertIn(f"**Culprit:** #{number} ", body)

    def assert_not_isolated(self):
        self.assertIn("<!-- fleet-master-red culprit=none -->", self.section())
        self.assertIn("The culprit is not isolated yet", self.section())

    def last_reads(self, run):
        """`run()` with GitHub's calls noted: for each write, its first two words
        and the commit whose hosted runs were listed right before it, or that
        call when it was another one."""
        github, calls = self.github, []

        def noted(args, **kwargs):
            calls.append(" ".join(args))
            return github(args, **kwargs)

        with patch.object(self, "github", noted):
            self.assertEqual(run(), 0)
        return [(" ".join(call.split()[:2]),
                 before.split("head_sha=")[1].split("&")[0] if "head_sha=" in before else before)
                for before, call in zip(calls, calls[1:])
                if call.startswith(("issue ", "pr create", "api --method"))]

    def candidates(self):
        return [line.split()[1] for line in self.section().split("Candidates, ")[1].splitlines()
                if line.startswith("- ")]


class FirstBreak(ReplayCase):
    """2026-12-24 03:46 UTC: the breaking merge's hosted run was cancelled."""

    def setUp(self):
        super().setUp()
        self.merge(6240)
        self.merge(6257, "fleet: check that suites are registered")
        self.merge(6245, "fleet: add a suite for @someone")
        self.merge(6256, "docs: an unrelated change")
        self.github.add_run(self.sha[6257], 1, "success")
        self.github.add_run(self.sha[6245], 2, "cancelled")
        self.open_incident(6256, 3)

    def script_suites(self):
        self.suite_answers = {self.sha[6257]: [], self.sha[6245]: ["test_registry.py"],
                              self.sha[6256]: ["test_registry.py"]}

    def test_hosted_readings_alone_leave_two_candidates(self):
        self.assertEqual(self.run_tool(), 0)
        self.assert_not_isolated()
        self.assertEqual(self.candidates(), ["#6245", "#6256"])
        self.assertIn("last green reading, #6257 ", self.section())

    def test_host_readings_name_the_breaking_merge(self):
        self.script_suites()
        self.assertEqual(self.run_tool(), 0)
        self.assert_culprit(6245)
        self.assertIn("- Red on that merge: fleet-host suite run: `test_registry.py`",
                      self.section())
        self.assertIn("- Green on its first parent: fleet-host suite run\n", self.section())
        self.assertIn("`fleet: add a suite for @someone`", self.section())

    def test_a_second_pass_writes_nothing(self):
        self.script_suites()
        self.run_tool()
        self.assertEqual(self.run_tool(), 0)
        self.assertEqual(self.github.writes, ["comment"])

    def test_the_host_reader_answers_from_the_lanes_named_suite_records(self):
        self.script_suites()
        for sha, failed in self.suite_answers.items():
            for name in SUITES:
                master_red.fleet_trial_merge._record_suite(
                    self.root / ".fleet", master_ci.ENGINE_REPO, sha, None, name,
                    "fail" if name in failed else "pass")
        with patch.object(self, "read_suites", None), \
                patch.object(master_reading, "_run_process", side_effect=AssertionError), \
                patch.object(master_reading, "origin_url", lambda _root: "unused"), \
                patch.object(master_reading, "reference_repository", lambda _root: None):
            self.assertEqual(self.run_tool(), 0)
        self.assert_culprit(6245)

    def record_suites(self, readings):
        for number, answers in readings.items():
            for name in SUITES:
                master_red.fleet_trial_merge._record_suite(
                    self.root / ".fleet", master_ci.ENGINE_REPO, self.sha[number], None, name,
                    answers.get(name, "pass"))

    def test_a_hang_names_the_culprit_when_the_hosted_run_fails_the_suite_too(self):
        """Two candidates: the suite passes on the first and hangs on the second,
        where the red hosted run names it."""
        self.record_suites({6245: {}, 6256: {SUITES[0]: "timeout"}})
        hosted = self.github.runs[self.sha[6256]]
        with patch.object(self, "read_suites", None), \
                patch.object(master_reading, "_run_process", side_effect=AssertionError), \
                patch.object(master_reading, "origin_url", lambda _root: "unused"), \
                patch.object(master_reading, "reference_repository", lambda _root: None):
            for conclusion, failed in (("cancelled", SUITES), ("failure", SUITES[1:])):
                hosted.update(conclusion=conclusion, failed=list(failed))
                self.assertEqual(self.run_tool(), 0)
                self.assert_not_isolated()
            self.assertEqual(self.candidates(), ["#6245", "#6256"])
            hosted.update(conclusion="failure", failed=list(SUITES))
            self.assertEqual(self.run_tool(), 0)
        self.assert_culprit(6256)
        self.assertIn(f"- Red on that merge: fleet-host suite run: `{SUITES[0]}` (timed out on "
                      "this host, and hosted run 3 fails it too)\n", self.section())
        self.assertIn("- Green on its first parent: fleet-host suite run\n", self.section())

    def test_a_hosted_rerun_during_the_search_names_nobody(self):
        """The hosted run that confirms the hang starts again while the search
        reads the first parent."""
        self.record_suites({6245: {}, 6256: {SUITES[0]: "timeout"}})
        read = master_red.fleet_trial_merge.read_suites

        def rerun(repository, commit, *args, **kwargs):
            answer = read(repository, commit, *args, **kwargs)
            if commit == self.sha[6245] and self.sha[6256] in asked:
                self.github.runs[self.sha[6256]].update(status="in_progress", conclusion=None)
            asked.append(commit)
            return answer

        asked = []
        with patch.object(self, "read_suites", None), \
                patch.object(master_red.fleet_trial_merge, "read_suites", rerun), \
                patch.object(master_red, "search_suites", lambda _base, candidates, reader: [
                    reader(merge["sha"]) for merge in reversed(candidates)]), \
                patch.object(master_reading, "origin_url", lambda _root: "unused"), \
                patch.object(master_reading, "reference_repository", lambda _root: None):
            self.assertEqual(self.run_tool(), 0)
        self.assertEqual(asked, [self.sha[6256], self.sha[6245]])
        self.assert_not_isolated()

    def hung_candidate(self):
        """The suite passes on the first candidate and hangs on the second, with
        no reader but the records. Returns the hosted run that fails it there."""
        self.record_suites({6245: {}, 6256: {SUITES[0]: "timeout"}})
        for patcher in (patch.object(self, "read_suites", None),
                        patch.object(master_reading, "_run_process", side_effect=AssertionError),
                        patch.object(master_reading, "origin_url", lambda _root: "unused"),
                        patch.object(master_reading, "reference_repository", lambda _root: None)):
            patcher.start()
            self.addCleanup(patcher.stop)
        return self.github.runs[self.sha[6256]]

    def test_a_hosted_rerun_while_the_thread_is_read_posts_no_culprit(self):
        run, read, reads = self.hung_candidate(), master_ci._comments, []

        def rerun(number):
            answer = read(number)
            reads.append(number)
            if len(reads) == 2:
                run.update(status="in_progress", conclusion=None)
            return answer

        with patch.object(master_ci, "_comments", rerun):
            self.assertEqual(self.run_tool(), 1)
        self.assertEqual((len(reads), self.github.writes), (2, []))
        run.update(status="completed", conclusion="failure")
        self.assertEqual(self.run_tool(), 0)
        self.assert_culprit(6256)

    def cites_no_hang_replaced_after(self, owner, name, last, named=()):
        """Another reader replaces the hang with a pass or a plain failure as call
        `last` of `name` returns, though the hosted run still fails the suite. That
        pass names the culprit only for a reading in `named`, and it and the next
        one cite the plain failure, not the hang."""
        self.hung_candidate()
        read = getattr(owner, name)
        for value in ("pass", "fail"):
            self.record_suites({6256: {SUITES[0]: "timeout"}})
            self.github.comments.clear()
            reads = []

            def replaced(*args, value=value, reads=reads):
                answer = read(*args)
                reads.append(name)
                if len(reads) == last:
                    self.record_suites({6256: {SUITES[0]: value}})
                return answer

            with self.subTest(value=value):
                with patch.object(owner, name, replaced):
                    self.run_tool()
                self.assertEqual(len(reads), last)
                posted = str(self.github.comments)
                self.assertEqual(f"culprit={self.sha[6256]}" in posted, value in named)
                self.assertNotIn("timed out", posted)
        self.run_tool()
        self.assert_culprit(6256)
        self.assertIn(f"- Red on that merge: fleet-host suite run: `{SUITES[0]}`\n",
                      self.section())

    def test_a_hang_replaced_during_the_search_is_not_cited(self):
        self.cites_no_hang_replaced_after(master_red, "search_suites", 1, named=("fail",))

    def test_a_hang_replaced_while_the_thread_is_read_is_not_cited(self):
        self.cites_no_hang_replaced_after(master_ci, "_comments", 2)

    def test_a_hang_whose_new_record_is_lost_is_not_cited(self):
        """The search has just read the hang. Its record goes as the search ends, or
        as the thread is read before the section is written."""
        run = self.hung_candidate()
        for owner, name, last in ((master_red, "search_suites", 1), (master_ci, "_comments", 2)):
            for status in ("completed", "in_progress"):
                with self.subTest(name, status=status):
                    self.record_suites({6256: {SUITES[0]: "timeout"}})
                    read, reads = getattr(owner, name), []

                    def lost(*args, read=read, reads=reads, last=last, status=status):
                        answer = read(*args)
                        reads.append(name)
                        if len(reads) == last:
                            master_red.fleet_trial_merge._suite_record_path(
                                self.root / ".fleet", master_ci.ENGINE_REPO, self.sha[6256],
                                None, SUITES[0]).unlink()
                            run.update(status=status, conclusion=(
                                "failure" if status == "completed" else None))
                        return answer

                    with patch.object(owner, name, lost):
                        self.run_tool()
                    self.assertGreaterEqual(len(reads), last)
                    self.assertFalse([row for row in self.github.comments
                                      if "**Culprit:**" in row["body"]])
                    run.update(status="completed", conclusion="failure")
        self.record_suites({6256: {SUITES[0]: "timeout"}})
        self.assertEqual(self.run_tool(), 0)
        self.assert_culprit(6256)

    def test_the_hosted_run_is_the_last_thing_read_before_the_section_is_written(self):
        self.hung_candidate()
        self.assertEqual(self.last_reads(self.run_tool), [("issue comment", self.sha[6256])])
        self.github.comments[0]["body"] = self.section().replace(
            f"culprit={self.sha[6256]}", "culprit=none")
        self.assertEqual(self.last_reads(self.run_tool), [("api --method", self.sha[6256])])
        self.assert_culprit(6256)

    def test_a_spare_section_is_deleted_after_the_section_is_written(self):
        """This host's spare section arrives while the suites run, behind another
        host's search that names nobody."""
        self.on_other_host()
        self.script_suites()
        read = self.read_suites
        spare = re.sub("writer=[^ ]+", f"writer={master_ci.writer_id(master_red.Paths().state)}",
                       self.section())

        def arrives(*args):
            if len(self.github.comments) == 1:
                self.github.add_comment(spare)
            return read(*args)

        with patch.object(self, "read_suites", arrives):
            self.assertEqual(self.run_tool(), 0)
        self.assertEqual(self.github.writes, ["comment", "comment", "delete"])
        self.on_other_host()
        self.assert_culprit(6245)

    def test_the_lane_and_the_search_start_an_expired_hang_once(self):
        """The two tools hold different locks, and share the record of a suite."""
        loader = importlib.machinery.SourceFileLoader(
            "fleet_automerge", str(FLEET / "fleet-automerge"))
        spec = importlib.util.spec_from_loader("fleet_automerge", loader)
        lane = importlib.util.module_from_spec(spec)
        loader.exec_module(lane)
        trial, tip = master_red.fleet_trial_merge, self.sha[6256]
        self.github.runs[tip]["conclusion"] = "cancelled"
        with patch.object(master_reading, "_utc_now", lambda: "2026-12-24T01:00:00Z"):
            self.record_suites({6256: {SUITES[0]: "timeout"}})
        started, second, answers = [], threading.Event(), []

        def hung(_clone, suite, *_args):
            started.append(suite)
            if len(started) == 2:
                second.set()
            second.wait(1)
            return trial.TIMEOUT

        def lane_reads():
            lane.host_suites(lane.Paths(), master_red.REPO, tip, [SUITES[0]], take=True)

        def search_reads():
            master_red.read_suites_on_host(master_red.Paths(), tip, [SUITES[0]], 60)

        def reads(reader):
            try:
                reader()
            except (lane.GhError, master_red.Unread) as exc:
                answers.append(str(exc))

        with patch.object(master_ci.fleet_github, "run", self.github), \
                patch.object(trial, "_read_suite", hung), \
                patch.object(master_reading, "origin_url", lambda _root: str(self.origin)), \
                patch.object(master_reading, "_utc_now", lambda: "2026-12-24T02:00:00Z"):
            threads = [threading.Thread(target=reads, args=(reader,))
                       for reader in (lane_reads, search_reads)]
            for thread in threads:
                thread.start()
            for thread in threads:
                thread.join()
        self.assertEqual(started, [SUITES[0]])
        self.assertEqual(["it timed out on this host" in answer for answer in answers], [True] * 2)

    def test_a_search_reads_in_its_own_clone(self):
        self.script_suites()
        used = []

        def prepare(clone, *_args):
            used.append(clone)
            raise master_red.fleet_trial_merge.TrialMergeError("no checkout in this case")
        with patch.object(self, "read_suites", None), \
                patch.object(master_reading, "_prepare_clone", prepare), \
                patch.object(master_reading, "origin_url", lambda _root: "unused"), \
                patch.object(master_reading, "reference_repository", lambda _root: None):
            self.assertEqual(self.run_tool(), 0)
        fleet = self.root / ".fleet"
        lane, _records, _commits = master_reading.reading_paths(fleet, master_ci.ENGINE_REPO)
        self.assertEqual(used, [fleet / "master-red" / "clone"])
        self.assertNotIn(lane, used)

    def test_a_narrowing_reading_edits_the_same_comment(self):
        self.run_tool()
        self.run_tool()
        self.assertEqual(self.github.writes, ["comment"])
        self.github.add_run(self.sha[6245], 2, "failure", SUITES)
        self.assertEqual(self.run_tool(), 0)
        self.assertEqual(self.github.writes, ["comment", "edit"])
        self.assertEqual(self.candidates(), ["#6245"])
        self.assert_culprit(6245)

    def test_a_named_culprit_survives_the_loss_of_the_local_readings(self):
        self.script_suites()
        self.run_tool()
        self.suite_answers = {}
        self.assertEqual(self.run_tool(), 0)
        self.assertEqual(self.github.writes, ["comment"])
        self.assert_culprit(6245)

    def test_a_green_run_with_a_skipped_job_does_not_bound_the_range(self):
        self.github.add_run(self.sha[6257], 1, "success", skipped_job=True)
        self.github.add_run(self.sha[6240], 4, "success")
        self.run_tool()
        self.assertEqual(self.candidates(), ["#6257", "#6245", "#6256"])

    def test_a_hosted_green_that_skipped_a_failed_suite_does_not_bound_the_range(self):
        self.github.add_run(self.sha[6240], 4, "success", skipped=["test_other.py"])
        for skipped in (["test_other.py", SUITES[1]], None):
            with self.subTest(skipped=skipped):
                self.github.add_run(self.sha[6257], 1, "success", skipped=skipped)
                self.run_tool()
                self.assertEqual(self.candidates(), ["#6257", "#6245", "#6256"])
        self.github.add_run(self.sha[6257], 1, "success", skipped=["test_other.py"])
        self.run_tool()
        self.assertEqual(self.candidates(), ["#6245", "#6256"])

    def test_a_host_green_bounds_the_range_only_when_it_covers_the_suites(self):
        def record(suites, skipped=()):
            master_reading._publish_record(
                self.root / ".fleet", master_ci.ENGINE_REPO, self.sha[6245], "tree", "green",
                suites, [], 1.0, passed=[name for name in suites if name not in skipped])
        record(["test_other.py"])
        self.run_tool()
        self.assertEqual(self.candidates(), ["#6245", "#6256"])
        record([*SUITES, "test_other.py"], skipped=SUITES[:1])
        self.run_tool()
        self.assertEqual(self.candidates(), ["#6245", "#6256"])
        record([*SUITES, "test_other.py"])
        self.run_tool()
        self.assertEqual(self.candidates(), ["#6256"])
        self.assert_not_isolated()

    def local_reading(self, number, verdict):
        """A reading of the whole tier that this host has on record."""
        failed, passed = ([], SUITES) if verdict == "green" else (SUITES, [])
        master_reading._publish_record(
            self.root / ".fleet", master_ci.ENGINE_REPO, self.sha[number], "tree", verdict,
            list(SUITES), list(failed), 1.0, passed=list(passed))

    def test_a_host_green_and_a_hosted_red_name_nobody(self):
        """The two readings are of different places, so this host reads both merges."""
        self.local_reading(6245, "green")
        for on_merge in ([], ["test_registry.py"]):
            with self.subTest(on_merge=on_merge):
                self.suite_calls.clear()
                self.suite_answers = {self.sha[6245]: [], self.sha[6256]: on_merge}
                self.assertEqual(self.run_tool(), 0)
                self.assertEqual(set(self.suite_calls), {self.sha[6245], self.sha[6256]})
                if on_merge:
                    self.assert_culprit(6256)
                    self.assertIn("- Green on its first parent: fleet-host suite run\n",
                                  self.section())
                else:
                    self.assert_not_isolated()
                    self.assertIn("do not go from green to red", self.section())

    def test_a_host_red_and_a_hosted_green_name_nobody(self):
        self.local_reading(6245, "red")
        self.assertEqual(self.run_tool(), 0)
        self.assertEqual(self.candidates(), ["#6245"])
        self.assert_not_isolated()

    def test_a_hosted_pair_is_named_where_this_host_reads_green(self):
        self.github.add_run(self.sha[6245], 2, "success")
        for number in (6245, 6256):
            self.local_reading(number, "green")
        self.assertEqual(self.run_tool(), 0)
        self.assert_culprit(6256)
        self.assertIn("- Green on its first parent: hosted run 2", self.section())
        self.assertEqual(self.suite_calls, [])

    def test_two_recorded_readings_of_this_host_name_the_merge(self):
        self.local_reading(6257, "green")
        self.local_reading(6245, "red")
        self.assertEqual(self.run_tool(), 0)
        self.assert_culprit(6245)
        self.assertEqual(self.suite_calls, [])

    def test_a_host_red_on_the_incident_pairs_only_with_its_own_hosts_green(self):
        self.github.runs[self.sha[6257]]["conclusion"] = "cancelled"
        self.local_reading(6257, "green")
        evidence = master_ci._host_evidence("fleet-tests.yml", {
            "commit": self.sha[6245], "failed_suites": list(SUITES)}, "red")
        own = master_ci.writer_id(master_red.Paths().state)
        for writer in ("f" * 12, own):
            with self.subTest(own=writer == own):
                self.github.comments.clear()
                self.github.add_comment(master_ci._signed(evidence, writer))
                self.assertEqual(self.run_tool(), 0)
                self.github.comments.pop(0)
                self.assertEqual(self.candidates(), ["#6245"])
                if writer == own:
                    self.assert_culprit(6245)
                else:
                    self.assert_not_isolated()

    def test_a_failure_another_host_read_is_not_this_hosts_evidence(self):
        """This host's comment also lists what another host read as failed there.
        Beside this host's green on the first parent, only its own failures count."""
        self.github.runs[self.sha[6245]]["conclusion"] = "cancelled"
        self.local_reading(6257, "green")
        self.suite_answers = {self.sha[number]: [] for number in (6257, 6245, 6256)}
        red = {"commit": self.sha[6245], "verdict": "red", "suites": [*SUITES, "test_other.py"]}
        for own in (["test_other.py"], ["test_other.py", SUITES[0]]):
            with self.subTest(own=own):
                self.github.comments.clear()
                self.github.add_comment(master_ci._signed(master_ci._host_evidence(
                    "fleet-tests.yml", dict(red, failed_suites=[SUITES[1]]), "red"), "f" * 12))
                self.deliver(dict(red, failed_suites=own))
                self.assertIn(f"`{SUITES[1]}`", self.github.comments[1]["body"])
                self.assertEqual(self.run_tool(), 0)
                del self.github.comments[:2]
                self.assertEqual(self.candidates(), ["#6245"])
                if SUITES[0] in own:
                    self.assert_culprit(6245)
                    self.assertIn(f"- Red on that merge: fleet-host reading: `{SUITES[0]}`\n",
                                  self.section())
                else:
                    self.assert_not_isolated()

    def deliver(self, reading):
        """This host tells one reading of master, as the merge lane does."""
        paths = master_red.Paths()
        with patch.object(master_ci.fleet_github, "run", self.github), \
                patch.object(master_ci, "_compare_status", self.compare):
            update = master_ci.apply_host_reading(
                "fleet-tests.yml", reading, paths.engine_root, paths.alerts)
        self.assertTrue(update.applied)

    def compare(self, base, head):
        if base == head:
            return "identical"
        order = self.git("rev-list", "--reverse", "master").split()
        return "ahead" if order.index(base) < order.index(head) else "behind"

    def test_a_red_on_other_suites_is_not_this_break(self):
        self.github.add_run(self.sha[6245], 2, "failure", ["test_other.py"])
        self.run_tool()
        self.assertEqual(self.candidates(), ["#6245", "#6256"])

    def test_suites_green_on_every_candidate_name_nobody(self):
        self.suite_answers = {self.sha[number]: [] for number in (6257, 6245, 6256)}
        self.run_tool()
        self.assert_not_isolated()
        self.assertIn("do not go from green to red", self.section())

    def test_a_skipped_suite_on_the_first_parent_names_nobody(self):
        self.suite_answers = {self.sha[6257]: [], self.sha[6245]: [],
                              self.sha[6256]: ["test_registry.py"]}
        self.suite_skips = {self.sha[6245]: ["test_registry.py"]}
        self.assertEqual(self.run_tool(), 0)
        self.assert_not_isolated()
        self.assertIn("no usable reading", self.section())
        self.assertNotIn("Green on its first parent", self.section())

    def test_a_suite_the_first_parent_does_not_have_names_nobody(self):
        """The merge that adds a failing suite has a parent without it, which
        shows no pass. The section says so, and the search is not repeated as unread."""
        self.script_suites()
        self.suite_absent = {self.sha[6257]: ["test_registry.py"]}
        self.assertEqual(self.run_tool(), 0)
        self.assert_not_isolated()
        self.assertIn("first fail on #6245 ", self.section())
        self.assertIn("does not have `test_registry.py`", self.section())
        self.assertNotIn("Green on its first parent", self.section())
        self.assertEqual(list((self.root / ".fleet").glob("state/*-unread/*")), [])
        self.assertEqual(self.run_tool(), 0)
        self.assertEqual(self.github.writes, ["comment"])

    def test_an_absent_suite_that_does_not_fail_on_the_merge_hides_no_culprit(self):
        self.script_suites()
        for number in (6257, 6245):
            self.suite_absent[self.sha[number]] = ["test_paths.sh"]
        self.assertEqual(self.run_tool(), 0)
        self.assert_culprit(6245)

    def test_a_failed_suite_is_red_beside_a_skipped_one(self):
        self.script_suites()
        self.suite_skips = {self.sha[6245]: ["test_paths.sh"]}
        self.assertEqual(self.run_tool(), 0)
        self.assert_culprit(6245)

    def test_an_unread_search_backs_off_then_retries_hourly(self):
        alert = self.root / ".fleet" / "alerts" / "fleet-master-red-unread-jakildev_IrredenEngine"
        for _tick in range(master_red.SEARCH_ATTEMPTS):
            self.assertFalse(alert.exists())
            self.run_tool()
        self.assertTrue(alert.exists())
        calls = len(self.suite_calls)
        self.run_tool(NOW + master_red.SEARCH_RETRY_SECONDS - 1)
        self.assertEqual(len(self.suite_calls), calls)
        self.script_suites()
        self.run_tool(NOW + master_red.SEARCH_RETRY_SECONDS)
        self.assert_culprit(6245)
        self.assertFalse(alert.exists())

    def test_a_second_run_on_the_host_stands_down(self):
        with master_ci.tool_lock(master_red.PROG, master_red.Paths().state):
            self.assertEqual(self.run_tool(), 0)
        self.assertEqual(self.github.writes, [])
        self.assertEqual(self.run_tool(), 0)
        self.assertEqual(self.github.writes, ["comment"])

    def test_an_unreadable_run_writes_nothing(self):
        def failing(args, **kwargs):
            if "actions/workflows" in args[-1]:
                return subprocess.CompletedProcess(args, 1, stdout="", stderr="HTTP 502")
            return self.github(args, **kwargs)
        with patch.object(master_ci.fleet_github, "run", failing), \
                patch.object(master_red, "log", lambda _message: None):
            self.assertEqual(
                master_red.run_auto(master_red.Paths(), self.read_suites, now=NOW), 1)
        self.assertEqual(self.github.writes, [])

    def overlap(self, first_answers, second_answers):
        """The other host's whole pass runs inside this host's first suite read."""
        self.suite_answers = first_answers
        plain, other_ran = self.read_suites, []

        def read(commit, suites, seconds):
            if not other_ran:
                other_ran.append(True)
                self.suite_answers = second_answers
                self.assertEqual(self.on_other_host(), 0)
                self.suite_answers = first_answers
            return plain(commit, suites, seconds)
        with patch.object(self, "read_suites", read):
            self.assertEqual(self.run_tool(), 0)
        self.assertTrue(other_ran)

    def test_two_overlapping_searches_end_with_one_section(self):
        self.script_suites()
        named = self.suite_answers
        for first, second in ((named, {}), ({}, named), (named, named), ({}, {})):
            with self.subTest(first=bool(first), second=bool(second)):
                self.github.comments.clear()
                self.overlap(first, second)
                standing = master_ci._culprit_posts(self.github.comments)[0]
                self.assertEqual(standing["culprit"],
                                 self.sha[6245] if first or second else None)
                self.suite_answers = {}
                self.on_other_host()
                self.run_tool()
                self.assertEqual(self.section(), standing["body"])

    def test_a_comment_that_quotes_the_marker_is_left_alone(self):
        quote = "The tool wrote:\n\n<!-- fleet-master-red culprit=none -->\n"
        self.github.add_comment(quote)
        self.script_suites()
        self.assertEqual(self.run_tool(), 0)
        self.assertEqual(self.github.writes, ["comment"])
        self.assertEqual(self.github.comments.pop(0)["body"], quote)
        self.assert_culprit(6245)

    def test_a_culprit_another_host_named_stands_without_a_search(self):
        self.script_suites()
        self.on_other_host()
        self.suite_calls.clear()
        self.assertEqual(self.run_tool(), 0)
        self.assertEqual((self.suite_calls, self.github.writes), ([], ["comment"]))

    def test_a_culprit_is_named_beside_another_hosts_open_search(self):
        self.on_other_host()
        self.script_suites()
        self.assertEqual(self.run_tool(), 0)
        self.assertEqual(self.github.writes, ["comment", "comment"])
        self.on_other_host()
        self.assertEqual(self.github.writes, ["comment", "comment", "delete"])
        self.assert_culprit(6245)


class Killed(BaseException):
    """The host died; nothing in the subject may handle it."""


class Host(threading.Thread):
    """One host publishing a section. It stops before each GitHub call until it
    is stepped. It may edit and delete only the comments it signed."""

    def __init__(self, github, writer, culprit):
        super().__init__(daemon=True)
        self.github, self.writer = github, writer
        self.body = f"<!-- fleet-master-red culprit={culprit} -->\nread by {writer}\n"
        self.go, self.parked = threading.Semaphore(0), threading.Semaphore(0)
        self.done = False
        self.fault = self.error = None

    def run(self):
        try:
            master_ci.put_culprit_section(INCIDENT, self.body, Path("."), self.writer)
        except BaseException as exc:
            self.error = exc
        finally:
            self.done = True
            self.parked.release()

    def call(self, args, **kwargs):
        self.parked.release()
        self.go.acquire()
        if self.fault == "death":
            raise Killed
        if self.fault == "refusal":
            return subprocess.CompletedProcess(args, 1, stdout="", stderr="HTTP 502")
        if args[:2] == ["api", "--method"]:
            comment_id = int(args[3].rsplit("/", 1)[1])
            for row in self.github.comments:
                if row["id"] == comment_id:
                    assert f"writer={self.writer} " in row["body"], "touched another host's post"
        return self.github(args, **kwargs)

    def begin(self):
        self.start()
        self.parked.acquire()

    def step(self, fault=None):
        self.fault = fault
        self.go.release()
        self.parked.acquire()


class TwoPublishers(unittest.TestCase):
    """Every order of the GitHub calls of two hosts, and a fault at each. After
    every call, a culprit that was once named is still named."""

    WRITERS = ("aa", "bb", "cc")
    # Two hosts can disagree, so each names its own.
    NAMED = ("1234567", "7654321")

    def setUp(self):
        for target, name, value in (
                (master_ci.fleet_github, "run",
                 lambda args, **kwargs: threading.current_thread().call(list(args), **kwargs)),
                (master_ci, "_public_text", lambda _body, _root: None)):
            patcher = patch.object(target, name, value)
            patcher.start()
            self.addCleanup(patcher.stop)

    def step(self, github, host, fault=None):
        named = any(self.sections(github))
        host.step(fault)
        self.assertTrue(any(self.sections(github)) or not named, "a named culprit was lost")

    def play(self, standing, culprits, order, fault=None):
        """Step the hosts in `order`, then to their ends, the first one first.
        `fault` is `(kind, host, calls it completes)`. Returns the choices there
        were."""
        github = FakeGitHub()
        if standing:
            github.add_comment("<!-- fleet-master-red culprit=none -->\n"
                               f"<!-- fleet-master-red writer={standing} -->\n")
        hosts = [Host(github, writer, culprit)
                 for writer, culprit in zip(self.WRITERS, culprits, strict=False)]
        for host in hosts:
            host.begin()
        choices, calls = [], [0, 0]
        while not all(host.done for host in hosts):
            live = [index for index in (0, 1) if not hosts[index].done]
            index = order[len(choices)] if len(choices) < len(order) else live[0]
            choices.append((index, live))
            hit = fault and fault[1:] == (index, calls[index])
            calls[index] += 1
            self.step(github, hosts[index], fault[0] if hit else None)
        for host in hosts:
            self.assertIsInstance(host.error, (type(None), master_ci.MasterCiError, Killed))
        return github, hosts, choices

    def orders(self, standing, culprits):
        """Each complete order once, by depth-first search over the choices."""
        pending = [[]]
        while pending:
            prefix = pending.pop()
            github, hosts, choices = self.play(standing, culprits, prefix)
            taken = [index for index, _live in choices]
            for place in range(len(prefix), len(choices)):
                pending += [[*taken[:place], other] for other in choices[place][1]
                            if other != taken[place]]
            yield github, hosts, taken

    def sections(self, github):
        return [row["culprit"] for row in master_ci._culprit_posts(github.comments)]

    def next_passes(self, github, culprits):
        """One later pass of every host; the third one never finds a culprit."""
        for writer, culprit in zip(self.WRITERS, (*culprits, "none"), strict=True):
            host = Host(github, writer, culprit)
            host.begin()
            while not host.done:
                self.step(github, host)
            self.assertIsNone(host.error)

    def cases(self):
        for standing in (None, *self.WRITERS):
            for first in (self.NAMED[0], "none"):
                for second in (self.NAMED[1], "none"):
                    yield standing, (first, second)

    def assert_one_section(self, github, culprits, state):
        found = [name for name in culprits if name != "none"]
        (section,) = self.sections(github)
        self.assertIn(section, found or [None], state)

    def test_every_order_ends_with_one_section_after_a_pass_of_each_host(self):
        for standing, culprits in self.cases():
            played = 0
            for github, hosts, order in self.orders(standing, culprits):
                played += 1
                state = (standing, culprits, order)
                self.assertEqual([host.error for host in hosts], [None, None], state)
                self.assertEqual(any(self.sections(github)), culprits != ("none", "none"), state)
                if standing is None and (culprits[0] == "none") == (culprits[1] == "none"):
                    self.assertEqual(len(self.sections(github)), 1, state)
                self.next_passes(github, culprits)
                self.assert_one_section(github, culprits, state)
            self.assertGreater(played, 1)

    def test_a_death_or_a_refused_call_loses_nothing_and_is_repaired(self):
        for standing, culprits in self.cases():
            orders = [taken for _github, _hosts, taken in self.orders(standing, culprits)]
            places = {(tuple(order[:place]), order[:place].count(0))
                      for order in orders for place, host in enumerate(order) if host == 0}
            for order, calls in sorted(places):
                for kind, error in (("death", Killed), ("refusal", master_ci.MasterCiError)):
                    github, hosts, _choices = self.play(
                        standing, culprits, [*order, 0], (kind, 0, calls))
                    self.assertIsInstance(hosts[0].error, error)
                    self.next_passes(github, culprits)
                    self.assert_one_section(github, culprits, (standing, culprits, order, kind))


class SecondBreak(ReplayCase):
    """2026-12-24 16:33 UTC: green and red on adjacent merges."""

    def test_one_candidate_is_the_culprit_and_no_suite_runs(self):
        self.merge(6429)
        self.merge(6350)
        self.github.add_run(self.sha[6429], 1, "success")
        self.open_incident(6350, 2, failed=["test_validation_index.py"])
        self.assertEqual(self.run_tool(), 0)
        self.assertEqual(self.candidates(), ["#6350"])
        self.assert_culprit(6350)
        self.assertIn("- Green on its first parent: hosted run 1", self.section())
        self.assertIn("- Red on that merge: hosted run 2: `test_validation_index.py`",
                      self.section())
        self.assertEqual(self.suite_calls, [])

    def test_a_green_parent_run_that_skipped_the_suite_names_nobody(self):
        self.parent_run_without_a_pass(skipped=["test_registry.py"])

    def test_a_green_parent_run_that_does_not_report_the_suite_names_nobody(self):
        self.parent_run_without_a_pass(absent=["test_registry.py"])

    def parent_run_without_a_pass(self, **log):
        self.merge(6400)
        self.merge(6429)
        self.merge(6350)
        self.github.add_run(self.sha[6400], 3, "success")
        self.github.add_run(self.sha[6429], 1, "success", **log)
        self.open_incident(6350, 2)
        self.assertEqual(self.run_tool(), 0)
        self.assert_not_isolated()
        self.assertEqual(self.candidates(), ["#6429", "#6350"])
        self.suite_answers = {self.sha[6400]: [], self.sha[6429]: [],
                              self.sha[6350]: ["test_registry.py"]}
        self.assertEqual(self.run_tool(), 0)
        self.assert_culprit(6350)
        self.assertIn("- Green on its first parent: fleet-host suite run\n", self.section())


class NotIsolated(ReplayCase):
    def test_another_workflow_with_two_candidates_runs_no_suite(self):
        for number in (10, 11, 12):
            self.merge(number)
        self.github.add_run(self.sha[10], 1, "success")
        self.open_incident(12, 2, workflow="ratchet-tree.yml", failed=[])
        self.assertEqual(self.run_tool(), 0)
        self.assert_not_isolated()
        self.assertEqual(self.candidates(), ["#11", "#12"])
        self.assertEqual(self.suite_calls, [])

    def test_no_green_reading_in_reach_runs_no_suite(self):
        self.merge(10)
        self.merge(11)
        self.open_incident(11, 2)
        self.run_tool()
        self.assert_not_isolated()
        self.assertIn("with no green reading found before them", self.section())
        self.assertEqual(self.suite_calls, [])


class RevertHub(FakeGitHub):
    def __init__(self):
        super().__init__()
        self.pulls = []
        self.culprit_labels = []
        self.closed = {6245: [81, 82]}
        self.tasks = {n: {"state": "closed", "labels": [{"name": name} for name in
                      ("fleet:queued", "fleet:in-progress", "fleet:claim-mac-pool-2")],
                      "comments": []} for n in self.closed[6245]}

    def read(self, endpoint):
        path = endpoint.split("?")[0].split("/")[-1]
        if path == "pulls":
            if "state=open" in endpoint:
                return [pr for pr in self.pulls if pr["state"] == "open"]
            return [pr for pr in self.pulls if f":{pr['branch']}&" in endpoint]
        if path == "comments" and f"/{INCIDENT}/" not in endpoint:
            return self.tasks[int(endpoint.split("/")[-2])]["comments"]
        if path == "6245" and "/issues/" in endpoint:
            return {"labels": [{"name": name} for name in self.culprit_labels]}
        if path.isdigit() and "/issues/" in endpoint:
            return self.issues[0] if int(path) == INCIDENT else self.tasks[int(path)]
        if path == "issues":
            return [issue for issue in self.issues if issue["state"] == "open"]
        return super().read(endpoint)

    def __call__(self, args, **kwargs):
        verb = args[:2]
        if verb == ["pr", "view"]:
            assert args[3:] == ["--repo", master_red.REPO, "--json", "closingIssuesReferences"]
            return _done({"closingIssuesReferences": [
                {"number": n} for n in self.closed[int(args[2])]]})
        if verb == ["pr", "create"]:
            assert args[2:6] == ["--repo", master_red.REPO, "--base", "master"]
            assert args[6::2] == ["--head", "--title", "--body-file"]
            self.pulls.append({"number": 901, "branch": args[7], "title": args[9],
                               "body": Path(args[11]).read_text(encoding="utf-8"),
                               "state": "open", "merged_at": None, "labels": [],
                               "head": {"repo": {"full_name": master_red.REPO}},
                               "user": {"login": master_ci.fleet_trust.FLEET_OWNER}})
            self.writes.append("create")
            return _done("")
        if verb == ["pr", "close"]:
            assert args[2:6] == ["901", "--repo", master_red.REPO, "--comment"]
            self.pulls[0].update(state="closed", comment=args[6])
            self.writes.append("close")
            return _done("")
        if args[0] == "issue" and int(args[2]) in self.tasks:
            task = self.tasks[int(args[2])]
            assert args[3:5] == ["--repo", master_red.REPO]
            if args[1] == "edit":
                assert args[5] == "--remove-label"
                task["labels"] = [row for row in task["labels"]
                                  if row["name"] not in args[6].split(",")]
            elif args[1] == "reopen":
                task["state"] = "open"
            else:
                assert args[1] == "comment" and args[5] == "--body-file"
                task["comments"].append({"body": Path(args[6]).read_text(encoding="utf-8"),
                                         **FLEET_APP})
            self.writes.append(args[1])
            return _done("")
        return super().__call__(args, **kwargs)


class Revert(ReplayCase):
    def setUp(self):
        super().setUp()
        self.github = RevertHub()
        os.environ.update(master_red.fleet_trial_merge.TRIAL_IDENTITY)
        os.environ.pop("FLEET_TRIAL_MERGE_FIXTURE", None)
        self.tests = self.origin / master_reading.RUNNER.parent
        self.tests.mkdir(parents=True)
        (self.tests / "run_all.sh").write_text(
            'file="scripts/fleet/tests/$2"\n'
            'if grep -q fail "$file" || { grep -q dependent "$file" && test -f broken; }; then '
            'echo "FAIL  $2 (exit 1)"; exit 1; fi\n'
            'if grep -q skip "$file"; then exit 0; fi\necho "PASS  $2"\n', encoding="utf-8")
        self.change(6257, "pass")
        (self.tests / SUITES[1]).write_text("dependent", encoding="utf-8")
        self.change(6245, "fail")
        self.github.add_run(self.sha[6257], 1, "success", absent=SUITES[1:])
        self.open_incident(6245, 2, failed=SUITES[:1])
        self.issue = self.github.issues[0]
        self.issue["created_at"] = self.github.runs[self.sha[6245]]["created_at"]
        self.opened = dt.datetime.fromisoformat(
            self.issue["created_at"].replace("Z", "+00:00")).timestamp()
        self.ledger = self.root / ".fleet/logs/automerge-audit.log"
        self.ledger.parent.mkdir(parents=True)
        self.event = {"event": "merge", "repo": master_red.REPO, "pr": 6245,
                      "merge_sha": self.sha[6245]}
        self.ledger.write_text(json.dumps(self.event) + "\n", encoding="utf-8")
        self.conf = self.root / ".fleet/fleet-up.conf"
        self.conf.touch()
        self.tick(1)
        self.github.writes.clear()

    def change(self, number, reading, suite=SUITES[0]):
        (self.tests / suite).write_text(reading + "\n", encoding="utf-8")
        self.git("add", ".")
        self.merge(number)

    def tick(self, minutes=61, status=0):
        now = self.opened + 60 * minutes
        with patch.dict(os.environ, {"FLEET_MASTER_RED_NOW": str(now)}):
            self.assertEqual(self.run_tool(now=None), status)

    def refused(self, message):
        self.tick()
        self.assertEqual(self.github.writes, ["comment"])
        self.assertIn(message, self.github.comments[-1]["body"])
        self.tick()
        self.assertEqual(self.github.writes, ["comment"])

    def test_proposal(self):
        self.tick()
        self.assertEqual(self.github.writes, ["create"])
        pr, = self.github.pulls
        self.assertEqual(pr["title"], 'Revert "a change (#6245)"')
        self.assertTrue(master_red.mc.reverts(pr["body"], master_red.REPO, 6245))
        self.assertFalse(master_red.mc.reverts(pr["body"], master_red.REPO, 624))
        self.assertIn("Closes #900", pr["body"])
        self.assertIn("fail → pass", pr["body"])
        self.assertEqual(self.git("rev-parse", "master"), self.sha[6245])
        self.assertEqual(self.git("rev-parse", pr["branch"] + "^{tree}"),
                         self.git("rev-parse", self.sha[6257] + "^{tree}"))
        self.github.writes.clear()
        self.refused("already open")

    def test_the_revert_opens_as_the_user_and_the_rest_as_the_daemon(self):
        launch, hub, seen = master_ci.fleet_github.run, self.github, {}
        gh_dir = Path(make_gh(self.root / "identity", IDENTITY_BODY)).parent

        def through_a_child(args, **kwargs):
            child = launch(args, env=kwargs.get("env"), capture_output=True, text=True, timeout=60)
            seen.setdefault(tuple(args[:2]), set()).add(child.stdout.strip())
            return hub(args, **kwargs)

        daemon = {"PATH": f"{gh_dir}{os.pathsep}{os.environ['PATH']}", "FLEET_GH_IDENTITY": "app",
                  "GH_TOKEN": "ghs_SYNTHETIC", "GITHUB_TOKEN": "ghs_SYNTHETIC"}
        with patch.dict(os.environ, daemon), patch.object(self, "github", through_a_child):
            for name in master_ci.fleet_github.ACCOUNTING_ENV:
                os.environ.pop(name, None)
            self.tick()
        self.assertEqual(hub.writes, ["create"])
        self.assertEqual(seen.pop(("pr", "create")), {"user - -"})
        self.assertEqual(set().union(*seen.values()), {"app set set"})

    def test_other_host_named_our_merge(self):
        self.github.comments.clear()
        self.assertEqual(self.on_other_host(self.opened + 60), 0)
        self.assert_culprit(6245)
        self.github.writes.clear()
        self.tick()
        self.assertEqual(self.github.writes, ["create"])

    def test_another_host_merged(self):
        self.ledger.unlink()
        self.github.culprit_labels.append("fleet:auto-merged")
        self.tick()
        self.assertEqual(self.github.writes, [])

    def test_partial_green_leaves_other_failures(self):
        red = dict(conclusion="red", failed_suites=SUITES, commit="a", repeat=False,
                   source="host", post=1)
        green = dict(red, conclusion="green", failed_suites=SUITES[:1], commit="b", post=2)
        later = dict(red, failed_suites=["test_other.py"], commit="c", post=3)
        with patch.object(master_ci, "_compare_status", return_value="ahead"):
            self.assertEqual(master_red.incident_suites([green, red, later]),
                             ["test_other.py", SUITES[1]])
        with patch.object(master_ci, "_compare_status", return_value="behind"):
            self.assertEqual(master_red.incident_suites([red, green]), sorted(SUITES))

    def test_bound(self):
        self.tick(59)
        self.tick(60)
        self.conf.write_text("FLEET_MASTER_RED_REVERT_MINS=0", encoding="utf-8")
        self.tick(600)
        self.assertEqual(self.github.writes, [])
        self.conf.write_text("FLEET_MASTER_RED_REVERT_MINS=59", encoding="utf-8")
        self.tick(60)
        self.assertEqual(self.github.writes, ["create"])

    def test_no_single_culprit(self):
        self.github.runs.pop(self.sha[6257])
        self.github.comments.clear()
        self.tick(1)
        self.assert_not_isolated()
        self.assertEqual(len(self.candidates()), 2)
        self.github.writes.clear()
        self.refused("no single culprit")

    def test_outside_ledger(self):
        self.ledger.unlink()
        self.refused("ledger")

    def test_incomplete_ledger(self):
        with self.ledger.open("a", encoding="utf-8") as handle:
            handle.write('{"event":"rollback"')
        self.tick(status=1)
        self.assertEqual(self.github.writes, [])

    def test_rolled_back(self):
        with self.ledger.open("a", encoding="utf-8") as handle:
            handle.write(json.dumps(dict(self.event, event="rollback")) + "\n")
        self.refused("ledger")

    def test_conflict(self):
        self.change(6256, "different")
        self.refused("conflicts")

    def test_no_change(self):
        (self.tests / SUITES[1]).unlink()
        self.change(6256, "pass")
        self.refused("makes no change")

    def test_tip_green(self):
        with patch.object(master_red, "trial_reading", return_value={SUITES[0]: "pass"}):
            self.refused("cannot be shown")

    def test_later_failure(self):
        self.change(6256, "fail", "test_other.py")
        self.github.add_comment(master_ci._evidence(
            "fleet-tests.yml", {"databaseId": 3, "headSha": self.sha[6256], "url": "url"},
            {"failed_suites": ["test_other.py"]}, "red"))
        self.refused("test_other.py still fail")

    def test_approved_fix(self):
        self.github.closed[33] = [INCIDENT]
        self.github.pulls.append({"number": 33, "title": "fix", "state": "open",
                                  "labels": [{"name": "fleet:approved"}]})
        self.refused("approved fix")
        self.github.pulls[0]["labels"].clear()
        self.tick()
        self.assertEqual(self.github.writes[-1], "create")

    def test_skipped(self):
        with patch.object(master_red, "trial_reading",
                          side_effect=[{SUITES[0]: result} for result in ("fail", "skip") * 2]):
            self.refused("test_registry.py skipped")

    def test_tip_skip(self):
        with patch.object(master_red, "trial_reading",
                          side_effect=[{SUITES[0]: result} for result in ("skip", "pass") * 2]):
            self.refused("test_registry.py skipped")

    def break_added_suite(self):
        (self.origin / "broken").touch()
        self.git("add", ".")
        self.merge(6256)
        self.github.add_comment(master_ci._evidence(
            "fleet-tests.yml", {"databaseId": 3, "headSha": self.sha[6256], "url": "url"},
            {"failed_suites": [SUITES[1]]}, "red"))

    def test_absent(self):
        self.break_added_suite()
        self.tick()
        self.assertIn("fail → absent", self.github.pulls[0]["body"])

    def test_resume_reverted_tree(self):
        self.break_added_suite()
        trial = master_red.fleet_trial_merge
        read = trial._read_suite
        calls = []

        def interrupt(clone, suite, *args):
            calls.append(suite)
            if len(calls) == 4:
                raise trial.TrialMergeError("deadline expired")
            return read(clone, suite, *args)

        with patch.object(trial, "_read_suite", interrupt):
            self.tick(status=1)
            self.assertEqual(self.github.writes, [])
            self.assertEqual(calls, sorted(SUITES) * 2)
            with patch.dict(os.environ, {"GIT_COMMITTER_DATE": "2027-01-01T00:00:00Z",
                                         "GIT_AUTHOR_DATE": "2027-01-01T00:00:00Z"}):
                self.tick()
        self.assertEqual(calls[4:], [sorted(SUITES)[1]])
        self.assertEqual(self.github.writes, ["create"])

    def hang(self, *where):
        """The failed suite hangs on master's tip, and on the reverted tree when
        `where` has it. Returns the commits a suite was started on."""
        trial = master_red.fleet_trial_merge
        started, read = [], trial._read_suite

        def hung(clone, suite, *args):
            commit = self.git("rev-parse", "HEAD", cwd=clone)
            started.append("tip" if commit == self.sha[6245] else "reverted")
            return trial.TIMEOUT if started[-1] in where else read(clone, suite, *args)
        patcher = patch.object(trial, "_read_suite", hung)
        patcher.start()
        self.addCleanup(patcher.stop)
        return started

    def test_a_hang_on_the_tip_the_hosted_run_confirms(self):
        started = self.hang("tip")
        self.tick()
        self.assertEqual((self.github.writes, started), (["create"], ["tip", "reverted"]))
        pr, = self.github.pulls
        self.assertIn(f"- `{SUITES[0]}` (timed out on this host, and hosted run 2 fails it too) "
                      "fail → pass\n", pr["body"])

    def test_a_hang_on_the_tip_no_hosted_run_confirms(self):
        started = self.hang("tip")
        run = self.github.runs[self.sha[6245]]
        run["conclusion"] = "cancelled"
        for minutes, runs in ((61, 1), (120, 1), (122, 2)):
            self.tick(minutes, status=1)
            self.assertEqual((self.github.writes, started), ([], ["tip"] * runs), minutes)
        run["conclusion"] = "failure"
        self.tick(182)
        self.assertEqual((self.github.writes, started), (["create"], ["tip"] * 2 + ["reverted"]))

    def test_a_hosted_rerun_during_the_trial_opens_nothing(self):
        self.hang("tip")
        check = master_red.check_readings

        def rerun(*args):
            self.github.runs[self.sha[6245]].update(status="in_progress", conclusion=None)
            return check(*args)

        with patch.object(master_red, "check_readings", rerun):
            self.tick(status=1)
        self.assertEqual(self.github.writes, [])

    def test_a_hang_whose_new_record_is_lost_opens_nothing(self):
        """The trial's own record of the tip's hang goes right after the suites ran,
        or during the push, whatever the hosted run says from then on. The next pass
        reads the tip again."""
        started, run = self.hang("tip"), self.github.runs[self.sha[6245]]
        check, minutes = master_red.check_readings, 61

        def lose(status):
            record, = (self.root / ".fleet/state/master-red-reverts/trials").glob(
                f"*/*/trial-merge/*/suites/{self.sha[6245]}.*")
            record.unlink()
            run.update(status=status, conclusion="failure" if status == "completed" else None)

        def checked(*args):
            lose(status)
            return check(*args)

        for status in ("completed", "in_progress"):
            for name, losing in (
                    ("the trial", patch.object(master_red, "check_readings", checked)),
                    ("the push", self.during_the_push(lambda status=status: lose(status)))):
                with self.subTest(name, status=status), losing:
                    self.tick(minutes, status=1)
                    self.assertEqual(self.github.writes, [])
                run.update(status="completed", conclusion="failure")
                minutes += 1
        self.tick(minutes)
        self.assertEqual(self.github.writes, ["create"])
        self.assertIn("hosted run 2 fails it too) fail → pass\n", self.github.pulls[0]["body"])
        self.assertEqual(started, ["tip", "reverted"] + ["tip"] * 4)

    def test_a_hosted_rerun_during_the_last_reads_opens_nothing(self):
        self.hang("tip")
        pending = master_red.pending_fix
        calls = []

        def rerun(*args):
            calls.append(args)
            if len(calls) == 2:
                self.github.runs[self.sha[6245]].update(status="in_progress", conclusion=None)
            return pending(*args)

        with patch.object(master_red, "pending_fix", rerun):
            self.tick(status=1)
        self.assertEqual((len(calls), self.github.writes), (2, []))
        self.assertEqual(self.git("branch", "--list", "fleet/*"), "")

    def test_a_hosted_rerun_during_the_push_opens_nothing(self):
        self.hang("tip")
        run, git = self.github.runs[self.sha[6245]], master_red._git

        def rerun(root, *args, **kwargs):
            answer = git(root, *args, **kwargs)
            if args[0] == "push":
                run.update(status="in_progress", conclusion=None)
            return answer

        with patch.object(master_red, "_git", rerun):
            self.tick(status=1)
        self.assertEqual(self.github.writes, [])
        self.assertEqual(list((self.root / ".fleet/state/master-red-reverts").glob("*.json")), [])
        pushed = self.git("branch", "--list", "fleet/*")
        self.assertTrue(pushed)
        run.update(status="completed", conclusion="failure")
        self.tick(62)
        self.assertEqual(self.github.writes, ["create"])
        self.assertEqual(self.git("branch", "--list", "fleet/*"), pushed)

    def test_the_hosted_run_is_the_last_thing_read_before_the_revert_opens(self):
        self.hang("tip")

        def tick():
            self.tick()
            return 0

        self.assertEqual(self.last_reads(tick), [("pr create", self.sha[6245])])

    def hung_culprit(self):
        """A later merge is master's tip, and the culprit's evidence is a hang that
        hosted run 2 confirms. Returns that run and the evidence."""
        self.change(6300, "pass", "test_other.py")
        self.git("fetch", "-q", "origin", cwd=self.root / "engine")
        row, run = self.github.comments[0], self.github.runs[self.sha[6245]]
        label = f"`{SUITES[0]}` (timed out on this host, and hosted run 2 fails it too)"
        row["body"] = row["body"].replace(f"hosted run 2: `{SUITES[0]}`",
                                          f"fleet-host suite run: {label}")
        self.assertIn(label, row["body"])
        return run, label

    def test_a_revert_that_cites_two_hosted_runs_opens_while_both_agree_at_once(self):
        """Either run starts again right after any one GitHub call between the push
        and the pull request, or is too old for the listing that shows both."""
        culprit, label = self.hung_culprit()
        self.github.add_run(self.sha[6300], 3, "failure", SUITES[:1])
        tip = self.github.runs[self.sha[6300]]
        trial = master_red.fleet_trial_merge
        read = trial._read_suite

        def hung(clone, suite, *args):
            at_tip = self.git("rev-parse", "HEAD", cwd=clone) == self.sha[6300]
            return trial.TIMEOUT if at_tip else read(clone, suite, *args)

        git, github = master_red._git, self.github
        calls, change = [], [None, 0]

        def pushed(root, *args, **kwargs):
            answer = git(root, *args, **kwargs)
            if args[0] == "push":
                calls.append("push")
            return answer

        def noted(args, **kwargs):
            answer = github(args, **kwargs)
            if calls:
                calls.append(" ".join(args))
                if len(calls) - 1 == change[1]:
                    change[0].update(status="in_progress", conclusion=None)
            return answer

        with patch.object(master_red, "update_incident"), \
                patch.object(trial, "_read_suite", hung), \
                patch.object(master_red, "_git", pushed), patch.object(self, "github", noted):
            minutes, at = 61, 0
            for run in (culprit, tip):
                at = 0
                while True:
                    at += 1
                    calls.clear()
                    change[:] = run, at
                    self.tick(minutes, status=1)
                    self.assertEqual(github.writes, [], calls)
                    run.update(status="completed", conclusion="failure")
                    minutes += 1
                    if "head_sha" not in calls[-1] and "/runs?" in calls[-1]:
                        break
            self.assertGreater(at, 2)
            calls.clear()
            change[:] = None, 0
            row = github.runs.pop(self.sha[6245])
            self.assertEqual(row, culprit)
            self.tick(minutes, status=1)
            self.assertEqual(github.writes, [])
            github.runs[self.sha[6245]] = row
            self.tick(minutes + 1)
        self.assertEqual(github.writes, ["create"])
        self.assertIn(label, github.pulls[0]["body"])
        self.assertIn("hosted run 3 fails it too", github.pulls[0]["body"])

    def test_a_revert_repeats_no_hang_the_culprits_hosted_run_withdrew(self):
        run, label = self.hung_culprit()
        with patch.object(master_red, "update_incident"):
            run["conclusion"] = "cancelled"
            self.tick(status=1)
            self.assertEqual(self.github.writes, [])
            run["conclusion"] = "failure"
            self.tick(62)
        self.assertEqual(self.github.writes, ["create"])
        self.assertIn(label, self.github.pulls[0]["body"])

    def record_culprit(self, value):
        master_red.fleet_trial_merge._record_suite(
            self.root / ".fleet", master_red.REPO, self.sha[6245], None, SUITES[0], value)

    def test_a_revert_repeats_no_hang_replaced_on_record(self):
        self.hung_culprit()
        with patch.object(master_red, "update_incident"):
            for minutes, value in ((61, "pass"), (62, "fail")):
                self.record_culprit(value)
                self.tick(minutes, status=1)
                self.assertEqual(self.github.writes, [], value)
            self.record_culprit("timeout")
            self.tick(63)
        self.assertEqual(self.github.writes, ["create"])

    def test_a_hang_replaced_during_the_push_opens_nothing(self):
        self.hung_culprit()
        git = master_red._git
        with patch.object(master_red, "update_incident"):
            for minutes, value in ((61, "pass"), (62, "fail")):
                self.record_culprit("timeout")

                def replaced(root, *args, value=value, **kwargs):
                    answer = git(root, *args, **kwargs)
                    if args[0] == "push":
                        self.record_culprit(value)
                    return answer

                with patch.object(master_red, "_git", replaced):
                    self.tick(minutes, status=1)
                self.assertEqual(self.github.writes, [], value)
                self.assertTrue(self.git("branch", "--list", "fleet/*"))

    def test_a_revert_repeats_no_hang_whose_record_is_damaged(self):
        """A record that is gone leaves the section's word for it. A damaged one may
        have replaced the hang."""
        self.hung_culprit()
        self.record_culprit("timeout")
        record = master_red.fleet_trial_merge._suite_record_path(
            self.root / ".fleet", master_red.REPO, self.sha[6245], None, SUITES[0])
        with patch.object(master_red, "update_incident"):
            record.write_text("{", encoding="utf-8")
            self.tick(61, status=1)
            self.assertEqual(self.github.writes, [])
            record.unlink()
            self.tick(62)
        self.assertEqual(self.github.writes, ["create"])

    def test_a_revert_repeats_another_hosts_hang_whatever_this_host_read(self):
        """The section is another host's, so its hang is in that host's records."""
        _run, label = self.hung_culprit()
        row = self.github.comments[0]
        row["body"], count = re.subn("writer=[^ ]+", "writer=feedfacecafe", row["body"])
        self.assertEqual(count, 1)
        self.record_culprit("fail")
        self.tick()
        self.assertEqual(self.github.writes, ["create"])
        self.assertIn(label, self.github.pulls[0]["body"])

    def test_a_revert_repeats_no_evidence_the_section_dropped_during_the_trial(self):
        """Another host's section names the same culprit by a plain failure once the
        suites have run here."""
        _run, label = self.hung_culprit()
        row, check = self.github.comments[0], master_red.check_readings
        row["body"] = re.sub("writer=[^ ]+", "writer=feedfacecafe", row["body"])

        def edited(*args):
            row["body"] = row["body"].replace(label, f"`{SUITES[0]}`")
            return check(*args)

        with patch.object(master_red, "check_readings", edited):
            self.tick()
        self.assertEqual(self.github.writes, [])
        self.tick(62)
        self.assertEqual(self.github.writes, ["create"])
        self.assertNotIn("timed out", self.github.pulls[0]["body"])

    def during_the_push(self, change):
        """A patch that calls `change()` right after the branch is pushed."""
        git = master_red._git

        def pushed(root, *args, **kwargs):
            answer = git(root, *args, **kwargs)
            if args[0] == "push":
                change()
            return answer

        return patch.object(master_red, "_git", pushed)

    def test_a_section_another_host_edits_during_the_push_opens_nothing(self):
        """The culprit stays the same and hosted run 2 still names the suite."""
        _run, label = self.hung_culprit()
        row = self.github.comments[0]
        row["body"] = re.sub("writer=[^ ]+", "writer=feedfacecafe", row["body"])

        def edited():
            row["body"] = row["body"].replace(label, f"`{SUITES[0]}`")

        with self.during_the_push(edited):
            self.tick()
        self.assertEqual(self.github.writes, [])
        pushed = self.git("branch", "--list", "fleet/*")
        self.assertTrue(pushed)
        self.tick(62)
        self.assertEqual(self.github.writes, ["create"])
        self.assertNotIn("timed out", self.github.pulls[0]["body"])
        self.assertEqual(self.git("branch", "--list", "fleet/*"), pushed)

    def test_a_spare_section_is_not_deleted_between_the_push_and_the_request(self):
        """This host signed a spare section during the push. The other host edits
        the standing one as the spare is deleted."""
        _run, label = self.hung_culprit()
        row, github = self.github.comments[0], self.github
        mine = row["body"]
        row["body"] = re.sub("writer=[^ ]+", "writer=feedfacecafe", mine)

        def answer(args, **kwargs):
            done = github(args, **kwargs)
            if args[:3] == ["api", "--method", "DELETE"]:
                row["body"] = row["body"].replace(label, f"`{SUITES[0]}`")
            return done

        with self.during_the_push(lambda: github.add_comment(mine)), \
                patch.object(self, "github", answer):
            self.tick()
        self.assertEqual(github.writes, ["create"])
        self.assertIn(label, row["body"])
        self.assertIn(label, github.pulls[0]["body"])
        self.tick(62)
        self.assertEqual(github.writes[:2], ["create", "delete"])
        self.assertEqual(master_ci._culprit_posts(github.comments),
                         master_ci._culprit_posts([row]))

    def test_nothing_the_trial_was_judged_by_may_change_during_the_push(self):
        fix = {"number": 33, "title": "fix", "state": "open", "branch": "fix",
               "labels": [{"name": "fleet:approved"}]}
        self.github.closed[33] = [INCIDENT]
        ledger = self.ledger.read_text(encoding="utf-8")
        rollback = json.dumps(dict(self.event, event="rollback")) + "\n"
        section = self.github.comments[0]
        body = section["body"]
        changes = {
            "incident closed": (lambda: self.issue.update(state="closed"),
                                lambda: self.issue.update(state="open"), []),
            "another failure told": (
                lambda: self.github.add_comment(master_ci._evidence(
                    "fleet-tests.yml", {"databaseId": 3, "headSha": self.sha[6245], "url": "url"},
                    {"failed_suites": ["test_other.py"]}, "red")),
                lambda: self.github.comments.pop(), []),
            "section gone": (self.github.comments.clear,
                             lambda: self.github.comments.append(section), []),
            "section signed by another host": (
                lambda: section.update(body=re.sub("writer=[^ ]+", "writer=feedfacecafe", body)),
                lambda: section.update(body=body), []),
            "merge rolled back": (
                lambda: self.ledger.write_text(ledger + rollback, encoding="utf-8"),
                lambda: self.ledger.write_text(ledger, encoding="utf-8"), []),
            "proposals disabled": (
                lambda: self.conf.write_text("FLEET_MASTER_RED_REVERT_MINS=0", encoding="utf-8"),
                lambda: self.conf.write_text("", encoding="utf-8"), []),
            "fix approved": (lambda: self.github.pulls.append(fix),
                             self.github.pulls.clear, ["comment"]),
            "tip moved": (lambda: self.merge(6300), lambda: None, []),
        }
        for minutes, (name, (change, restore, writes)) in enumerate(changes.items(), 61):
            with self.subTest(name), self.during_the_push(change):
                self.tick(minutes)
                self.assertEqual(self.github.writes, writes)
            restore()
            self.github.writes.clear()
        self.tick(70)
        self.assertEqual(self.github.writes, ["create"])

    def test_the_hosted_run_is_the_same_before_and_after_the_last_read_of_the_section(self):
        self.hang("tip")
        github, calls = self.github, []

        def noted(args, **kwargs):
            calls.append(" ".join(args))
            return github(args, **kwargs)

        with patch.object(self, "github", noted):
            self.tick()
        self.assertEqual(github.writes, ["create"])
        last = max(at for at, call in enumerate(calls) if f"/{INCIDENT}/comments" in call)
        create = max(at for at, call in enumerate(calls) if call.startswith("pr create"))
        self.assertEqual(create, last + 2, calls[last:])
        for around in (calls[:last], calls[last:create]):
            self.assertTrue(any(f"head_sha={self.sha[6245]}" in call for call in around))

    def test_a_hang_on_the_reverted_tree(self):
        self.hang("tip", "reverted")
        self.tick(status=1)
        self.assertEqual(self.github.writes, [])

    def test_rejected_revert_stays_closed_even_on_new_tip(self):
        self.tick()
        self.github.pulls[0]["state"] = "closed"
        self.merge(6256)
        self.tick()
        self.tick()
        self.assertEqual(self.github.writes, ["create"])

    def test_corrupt_record_does_not_stop_culprit_search(self):
        self.github.comments.clear()
        pending = master_red.Paths().pending
        pending.mkdir(parents=True)
        (pending / "bad.json").write_text("{", encoding="utf-8")
        self.tick(1)
        self.assert_culprit(6245)
        self.assertTrue((pending / "bad.invalid").exists())

    def test_unread_then_retry(self):
        with patch.object(master_red, "trial_reading", side_effect=master_red.Unread()):
            self.tick(status=1)
        self.assertEqual(self.github.writes, [])
        self.tick()
        self.assertEqual(self.github.writes, ["create"])

    def pending_record(self, incident, pr):
        head = self.sha[6245]
        branch = f"fleet/revert-{pr}-{incident}-{head[:12]}"
        path = master_red.Paths().pending / f"{incident}-{pr}-{head}.json"
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(json.dumps({"branch": branch, "incident": incident, "pr": pr,
                                    "readings": ""}), encoding="utf-8")
        return path, branch

    def test_a_failed_followup_blocks_only_its_incident(self):
        first, first_branch = self.pending_record(101, 12)
        second, second_branch = self.pending_record(102, 13)
        for pr, branch, merged_at in ((12, first_branch, "2026-12-24T05:00:00Z"),
                                      (13, second_branch, None)):
            self.github.pulls.append({
                "branch": branch, "body": f"Reverts {master_red.REPO}#{pr}",
                "number": 800 + pr, "state": "closed", "merged_at": merged_at,
            })
        incidents = [
            {"issue": dict(self.issue, number=number), "workflow": master_red.SUITE_WORKFLOW}
            for number in (101, 102, INCIDENT)
        ]
        real_propose = master_red.propose
        original_glob = Path.glob
        with patch.object(master_ci, "open_incidents", return_value=incidents), \
                patch.object(master_red, "update_incident"), \
                patch.object(master_red, "restore_issues",
                             side_effect=master_ci.MasterCiError("cannot reopen issue")), \
                patch.object(master_red, "propose", side_effect=lambda paths, row, now:
                             real_propose(paths, row, now) if row["issue"]["number"] == INCIDENT
                             else None) as propose, \
                patch.object(Path, "glob", autospec=True) as glob:
            glob.side_effect = lambda path, pattern: iter((first, second)) if (
                path == first.parent and pattern == "*.json") else original_glob(path, pattern)
            self.tick(status=1)
        self.assertTrue(first.exists())
        self.assertFalse(second.exists())
        self.assertTrue((second.parent / "102-13.closed").exists())
        self.assertEqual([call.args[1]["issue"]["number"] for call in propose.call_args_list],
                         [102, INCIDENT])
        self.assertEqual(self.github.writes, ["create"])

    def test_only_a_confirmed_missing_pull_for_a_closed_incident_is_discarded(self):
        path, branch = self.pending_record(INCIDENT, 12)
        self.tick(minutes=1)
        self.assertTrue(path.exists())
        self.issue["state"] = "closed"
        original_read = self.github.read

        def unread_listing(endpoint):
            if branch in endpoint:
                raise master_ci.MasterCiError("pull listing unavailable")
            return original_read(endpoint)

        with patch.object(self.github, "read", side_effect=unread_listing):
            self.tick(status=1)
        self.assertTrue(path.exists())
        self.github.pulls.append({"branch": branch, "body": "", "state": "closed"})
        self.tick()
        self.assertTrue(path.exists())
        self.github.pulls.clear()
        self.tick()
        self.assertFalse(path.exists())
        self.assertFalse(list(path.parent.glob("*.closed")))

    def test_only_a_repository_branch_or_the_owner_blocks_a_revert(self):
        competing = {
            "branch": "competing", "title": 'Revert "a change"',
            "body": f"Reverts {master_red.REPO}#6245", "state": "open", "labels": [],
            "head": {"repo": {"full_name": master_red.REPO}},
            "user": {"login": "outside[bot]", "type": "Bot"},
        }
        self.github.pulls.append(competing)
        with patch.object(master_ci.fleet_github, "run", self.github):
            self.assertIsNotNone(master_red.pending_fix(INCIDENT, 6245))
            competing["head"]["repo"] = {"full_name": "outside/fork"}
            competing["user"]["login"] = master_ci.fleet_trust.FLEET_OWNER
            self.assertIsNotNone(master_red.pending_fix(INCIDENT, 6245))
        competing["user"]["login"] = "outside[bot]"
        self.tick()
        self.assertEqual(self.github.writes, ["create"])
        self.github.pulls.pop()
        competing["head"]["repo"] = None
        with patch.object(master_ci.fleet_github, "run", self.github):
            self.assertIsNone(master_red.pending_fix(INCIDENT, 6245))

    def test_unread_trial_backs_off_across_tips_and_clears_after_a_reading_or_closure(self):
        paths = master_red.Paths()
        key = f"jakildev_IrredenEngine-{INCIDENT}"
        streak = paths.state / "fleet-master-red-trial-unread" / f"{key}.json"
        alert = paths.alerts / f"fleet-master-red-trial-unread-{key}"
        with patch.object(master_red, "trial_reading", side_effect=master_red.Unread()) as trial:
            for minutes in (61, 62, 63):
                self.assertFalse(alert.exists())
                self.tick(minutes, status=1)
            self.assertTrue(alert.exists())
            self.assertEqual(trial.call_count, 3)
            self.merge(6256)
            self.tick(122)
            self.assertEqual(trial.call_count, 3)
            self.assertEqual(self.github.writes, [])
            self.tick(123, status=1)
            self.assertEqual(trial.call_count, 4)
            self.tick(182)
            self.assertEqual(trial.call_count, 4)
        self.tick(183)
        self.assertFalse(streak.exists())
        self.assertFalse(alert.exists())
        self.assertEqual(self.github.writes, ["create"])

        self.github.pulls[0]["head"]["repo"] = None
        self.github.pulls[0]["user"]["login"] = "outside[bot]"
        with patch.object(master_red, "trial_reading",
                          side_effect=[{SUITES[0]: "fail"}, master_red.Unread()] * 3):
            for minutes in (184, 185, 186):
                self.tick(minutes, status=1)
        self.assertTrue(streak.exists())
        self.assertTrue(alert.exists())
        self.issue["state"] = "closed"
        self.tick(187)
        self.assertFalse(streak.exists())
        self.assertFalse(alert.exists())

    def test_moot(self):
        self.tick()
        self.issue["state"] = "closed"
        self.tick()
        self.tick()
        self.assertEqual(self.github.writes, ["create", "close"])
        self.assertIn("#900", self.github.pulls[0]["comment"])

    def test_merged(self):
        self.tick()
        self.github.pulls[0].update(state="closed", merged_at="2026-12-24T05:00:00Z")
        self.issue["state"] = "closed"
        self.tick()
        for task in self.github.tasks.values():
            self.assertEqual(task["state"], "open")
            self.assertEqual(task["labels"], [{"name": "fleet:queued"}])
            self.assertIn("fail → pass", task["comments"][0]["body"])
        self.github.writes.clear()
        self.tick()
        self.assertEqual(self.github.writes, [])


class DaemonPolicy(unittest.TestCase):
    def test_both_daemons_are_forbidden(self):
        import fleet_codex_policy

        tree = FLEET.parents[1]
        for role in ("worker", "merger", *fleet_codex_policy.REVIEW_ROLES):
            rules = fleet_codex_policy.rules(tree, role).splitlines()
            forms = [line for line in rules if "fleet-automerge" in line]
            self.assertEqual(len(forms), 7)
            for line in forms:
                self.assertIn('decision="forbidden"', line)
                self.assertIn(line.replace("fleet-automerge", "fleet-master-red"), rules)


class Bisection(unittest.TestCase):
    def test_every_break_position_is_named_with_both_readings(self):
        chain = [{"sha": f"c{index}"} for index in range(13)]
        for breaking in range(1, len(chain)):
            with self.subTest(breaking=breaking):
                readings = {}

                def read(sha, breaking=breaking, readings=readings):
                    verdict = "red" if int(sha[1:]) >= breaking else "green"
                    reading = {"verdict": verdict, "source": sha,
                               "failed": {"x"} if verdict == "red" else set(),
                               "passed": set() if verdict == "red" else {"x"}}
                    readings[sha] = {"host": reading}
                    return reading

                master_red.search_suites(chain[0], chain[1:], read)
                culprit, evidence = master_red.name_culprit(chain[0], chain[1:], readings)
                self.assertEqual(culprit, chain[breaking])
                self.assertEqual(evidence, (f"c{breaking}", f"c{breaking - 1}"))
                self.assertLessEqual(len(readings), 6)


class DispatcherChain(unittest.TestCase):
    def test_the_tool_follows_the_auto_merge_pass_in_the_background_chain(self):
        text = (FLEET / "fleet-dispatcher").read_text(encoding="utf-8")
        chain = text[text.index("nohup bash -c 'if command -v fleet-ratchet-tighten"):]
        chain = chain[:chain.index("2>&1 &")]
        merge = chain.index("fleet-automerge --auto")
        named = chain.index("fleet-master-red --auto")
        self.assertLess(merge, named)
        self.assertLess(named, chain.index("exec fleet-rebase"))


if __name__ == "__main__":
    unittest.main()
